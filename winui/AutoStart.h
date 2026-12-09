#pragma once
#include "InstallLayout.h"
#include <taskschd.h>
#include <shellapi.h>
#include <objbase.h>
#include <oleauto.h>
#include <string>
#include <string_view>
#include <vector>
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "uuid.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "taskschd.lib")

namespace AutoStart
{
    inline const wchar_t* RunKeyPath = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run";
    inline const wchar_t* ApprovedPath = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run";
    inline const wchar_t* ValueName = L"PopKiller";

    inline std::wstring GetExePathQuoted(std::wstring const& path)
    {
        return std::wstring(L"\"") + path + L"\" --autostart";
    }

    inline bool NormalEnabled()
    {
        HKEY hKeyRun{};
        if (::RegOpenKeyExW(HKEY_CURRENT_USER, RunKeyPath, 0, KEY_READ, &hKeyRun) != ERROR_SUCCESS)
            return false;
        bool exists = (::RegQueryValueExW(hKeyRun, ValueName, nullptr, nullptr, nullptr, nullptr) == ERROR_SUCCESS);
        ::RegCloseKey(hKeyRun);
        if (!exists) return false;

        HKEY hApproved{};
        if (::RegOpenKeyExW(HKEY_CURRENT_USER, ApprovedPath, 0, KEY_READ, &hApproved) == ERROR_SUCCESS)
        {
            BYTE data[12]{};
            DWORD dataSize = sizeof(data);
            DWORD type = 0;
            if (::RegQueryValueExW(hApproved, ValueName, nullptr, &type, data, &dataSize) == ERROR_SUCCESS)
            {
                ::RegCloseKey(hApproved);
                return !(data[0] == 0x01 || data[0] == 0x03);
            }
            ::RegCloseKey(hApproved);
        }
        return true;
    }

    inline bool EnableAutoStart(std::wstring const& path = GetSelfPath())
    {
        HKEY hKey{};
        if (::RegCreateKeyExW(HKEY_CURRENT_USER, RunKeyPath, 0, nullptr, 0, KEY_SET_VALUE,
            nullptr, &hKey, nullptr) != ERROR_SUCCESS)
        {
            return false;
        }
        std::wstring exePath = GetExePathQuoted(path);
        LONG result = ::RegSetValueExW(hKey, ValueName, 0, REG_SZ,
            reinterpret_cast<const BYTE*>(exePath.c_str()),
            static_cast<DWORD>((exePath.size() + 1) * sizeof(wchar_t)));
        ::RegCloseKey(hKey);
        if (result != ERROR_SUCCESS)
        {
            return false;
        }

        HKEY hApproved{};
        if (::RegOpenKeyExW(HKEY_CURRENT_USER, ApprovedPath, 0, KEY_SET_VALUE, &hApproved) == ERROR_SUCCESS)
        {
            ::RegDeleteValueW(hApproved, ValueName);
            ::RegCloseKey(hApproved);
        }
        return true;
    }

    inline bool DisableAutoStart()
    {
        HKEY hKey{};
        LONG status = ::RegOpenKeyExW(HKEY_CURRENT_USER, RunKeyPath, 0, KEY_SET_VALUE, &hKey);
        if (status == ERROR_FILE_NOT_FOUND) return true;
        if (status != ERROR_SUCCESS) return false;
        LONG result = ::RegDeleteValueW(hKey, ValueName);
        ::RegCloseKey(hKey);
        return (result == ERROR_SUCCESS || result == ERROR_FILE_NOT_FOUND);
    }

    enum class StartupMode { Off, Normal, Administrator };
    enum class Result { Success, Failed, Cancelled, DifferentUser, Unprotected, SchedulerUnavailable };
    inline constexpr wchar_t TaskPrefix[] = L"PopKiller.Logon.";

    inline std::wstring UserSid()
    {
        HANDLE token{};
        if (!::OpenProcessToken(::GetCurrentProcess(), TOKEN_QUERY, &token)) return {};
        DWORD size{};
        ::GetTokenInformation(token, TokenUser, nullptr, 0, &size);
        std::vector<BYTE> bytes(size);
        BOOL read = size && ::GetTokenInformation(token, TokenUser, bytes.data(), size, &size);
        ::CloseHandle(token);
        LPWSTR value{};
        if (!read || !::ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(bytes.data())->User.Sid, &value)) return {};
        std::wstring sid(value);
        ::LocalFree(value);
        return sid;
    }

    template<typename T> auto Adopt(T* pointer)
    {
        auto release = [](T* value) { value->Release(); };
        return std::unique_ptr<T, decltype(release)>(pointer, release);
    }

    class String
    {
    public:
        explicit String(std::wstring const& value) : text(::SysAllocString(value.c_str())) {}
        ~String() { ::SysFreeString(text); }
        String(String const&) = delete;
        operator BSTR() const { return text; }
    private:
        BSTR text;
    };

    struct Scheduler
    {
        HRESULT init = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        ITaskFolder* folder{};

        Scheduler()
        {
            if (FAILED(init) && init != RPC_E_CHANGED_MODE) return;
            ITaskService* raw{};
            if (FAILED(::CoCreateInstance(CLSID_TaskScheduler, nullptr, CLSCTX_INPROC_SERVER,
                IID_ITaskService, reinterpret_cast<void**>(&raw)))) return;
            auto service = Adopt(raw);
            VARIANT empty{};
            if (SUCCEEDED(service->Connect(empty, empty, empty, empty)))
                service->GetFolder(String(L"\\"), &folder);
        }
        ~Scheduler()
        {
            if (folder) folder->Release();
            if (SUCCEEDED(init)) ::CoUninitialize();
        }
        Scheduler(Scheduler const&) = delete;
    };

    inline bool TaskMissing(HRESULT hr) { return hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND); }

    inline HRESULT FindTask(ITaskFolder* folder, std::wstring const& sid, IRegisteredTask** task)
    {
        return folder->GetTask(String(TaskPrefix + sid), task);
    }

    inline std::wstring XmlText(std::wstring const& text)
    {
        std::wstring result;
        for (auto c : text) {
            if (c == L'&') result += L"&amp;";
            else if (c == L'<') result += L"&lt;";
            else if (c == L'>') result += L"&gt;";
            else result += c;
        }
        return result;
    }

    inline bool HasAction(IRegisteredTask* task, std::wstring const& executable)
    {
        ITaskDefinition* rawDefinition{};
        if (FAILED(task->get_Definition(&rawDefinition))) return false;
        auto definition = Adopt(rawDefinition);
        IActionCollection* rawActions{};
        if (FAILED(definition->get_Actions(&rawActions))) return false;
        auto actions = Adopt(rawActions);
        LONG count{};
        if (FAILED(actions->get_Count(&count)) || count != 1) return false;
        IAction* rawAction{};
        if (FAILED(actions->get_Item(1, &rawAction))) return false;
        auto action = Adopt(rawAction);
        IExecAction* rawExec{};
        if (FAILED(action->QueryInterface(IID_IExecAction, reinterpret_cast<void**>(&rawExec)))) return false;
        auto exec = Adopt(rawExec);
        BSTR path{};
        HRESULT result = exec->get_Path(&path);
        bool same = SUCCEEDED(result) && path && InstallLayout::Equal(path, executable);
        ::SysFreeString(path);
        return same;
    }

    inline StartupMode Mode(bool* taskReadable = nullptr)
    {
        if (taskReadable) *taskReadable = true;
        auto program = InstallLayout::InstalledProgram();
        auto sid = UserSid();
        if (!sid.empty() && InstallLayout::ProtectedLayout() &&
            InstallLayout::Equal(GetSelfPath(), program + L"\\winui.exe")) {
            Scheduler scheduler;
            IRegisteredTask* raw{};
            auto status = scheduler.folder ? FindTask(scheduler.folder, sid, &raw) : E_FAIL;
            if (SUCCEEDED(status)) {
                auto task = Adopt(raw);
                VARIANT_BOOL enabled{};
                status = task->get_Enabled(&enabled);
                if (SUCCEEDED(status) && enabled && HasAction(task.get(), GetSelfPath()))
                    return StartupMode::Administrator;
            }
            if (taskReadable && FAILED(status) && !TaskMissing(status)) *taskReadable = false;
        }
        return NormalEnabled() ? StartupMode::Normal : StartupMode::Off;
    }

    inline bool RegisterTask(ITaskFolder* folder, std::wstring const& sid, std::wstring const& program)
    {
        auto path = XmlText(program + L"\\winui.exe");
        auto xml = LR"(<Task version="1.2" xmlns="http://schemas.microsoft.com/windows/2004/02/mit/task">)"
            L"<Triggers><LogonTrigger><Enabled>true</Enabled><UserId>" + sid + L"</UserId></LogonTrigger></Triggers>"
            LR"(<Principals><Principal id="PopKillerUser"><UserId>)" + sid +
            L"</UserId><LogonType>InteractiveToken</LogonType><RunLevel>HighestAvailable</RunLevel></Principal></Principals>"
            L"<Settings><MultipleInstancesPolicy>IgnoreNew</MultipleInstancesPolicy>"
            L"<DisallowStartIfOnBatteries>false</DisallowStartIfOnBatteries>"
            L"<StopIfGoingOnBatteries>false</StopIfGoingOnBatteries>"
            L"<ExecutionTimeLimit>PT0S</ExecutionTimeLimit></Settings>"
            LR"(<Actions Context="PopKillerUser"><Exec><Command>)" + path +
            L"</Command><Arguments>--autostart</Arguments><WorkingDirectory>" + XmlText(program) +
            L"</WorkingDirectory></Exec></Actions></Task>";
        String user(sid), acl(L"O:BAD:P(A;;FA;;;SY)(A;;FA;;;BA)(A;;FR;;;" + sid + L")");
        VARIANT principal{}, password{}, security{};
        principal.vt = VT_BSTR;
        principal.bstrVal = user;
        security.vt = VT_BSTR;
        security.bstrVal = acl;
        IRegisteredTask* raw{};
        auto hr = folder->RegisterTask(String(TaskPrefix + sid), String(xml),
            TASK_CREATE_OR_UPDATE | TASK_DONT_ADD_PRINCIPAL_ACE, principal, password,
            TASK_LOGON_INTERACTIVE_TOKEN, security, &raw);
        auto registered = Adopt(raw);
        VARIANT_BOOL enabled{};
        return SUCCEEDED(hr) && registered && SUCCEEDED(registered->get_Enabled(&enabled)) && enabled &&
            HasAction(registered.get(), program + L"\\winui.exe");
    }

    inline Result ApplyElevated(StartupMode mode, std::wstring const& sid)
    {
        if (sid.empty() || sid != UserSid()) return Result::DifferentUser;
        auto program = InstallLayout::InstalledProgram();
        if (!IsProcessElevated() || !InstallLayout::ProtectedLayout() || !InstallLayout::SecureProgram(program) ||
            !InstallLayout::Equal(GetSelfPath(), program + L"\\PopKiller.Update.exe")) return Result::Unprotected;
        Scheduler scheduler;
        if (!scheduler.folder) return Result::SchedulerUnavailable;
        auto taskName = String(TaskPrefix + sid);
        if (mode == StartupMode::Administrator) {
            if (!RegisterTask(scheduler.folder, sid, program)) return Result::Failed;
            if (DisableAutoStart()) return Result::Success;
            scheduler.folder->DeleteTask(taskName, 0);
            return Result::Failed;
        }
        bool hadNormal = NormalEnabled();
        if (mode == StartupMode::Normal && !hadNormal) {
            if (!EnableAutoStart(program + L"\\winui.exe")) return Result::Failed;
        }
        if (mode == StartupMode::Off && hadNormal && !DisableAutoStart()) return Result::Failed;
        auto hr = scheduler.folder->DeleteTask(taskName, 0);
        if (FAILED(hr) && !TaskMissing(hr)) {
            if (mode == StartupMode::Normal && !hadNormal) DisableAutoStart();
            if (mode == StartupMode::Off && hadNormal) EnableAutoStart(program + L"\\winui.exe");
            return Result::Failed;
        }
        return Result::Success;
    }

    inline bool RemoveInstalledTasks(std::wstring const& program)
    {
        Scheduler scheduler;
        if (!scheduler.folder) return false;
        IRegisteredTaskCollection* raw{};
        if (FAILED(scheduler.folder->GetTasks(TASK_ENUM_HIDDEN, &raw))) return false;
        auto tasks = Adopt(raw);
        LONG count{};
        if (FAILED(tasks->get_Count(&count))) return false;
        bool ok = true;
        for (LONG i = count; i > 0; --i) {
            VARIANT index{};
            index.vt = VT_I4;
            index.lVal = i;
            IRegisteredTask* item{};
            if (FAILED(tasks->get_Item(index, &item))) { ok = false; continue; }
            auto task = Adopt(item);
            BSTR name{};
            if (SUCCEEDED(task->get_Name(&name)) && name &&
                std::wstring_view(name).rfind(TaskPrefix, 0) == 0 && HasAction(task.get(), program + L"\\winui.exe"))
                ok &= SUCCEEDED(scheduler.folder->DeleteTask(name, 0));
            ::SysFreeString(name);
        }
        return ok;
    }

    inline Result SetMode(StartupMode mode, HWND owner)
    {
        bool taskReadable{};
        auto previous = Mode(&taskReadable);
        if (!taskReadable) return Result::SchedulerUnavailable;
        if (previous == mode) return Result::Success;
        if (previous != StartupMode::Administrator && mode != StartupMode::Administrator)
            return (mode == StartupMode::Normal ? EnableAutoStart() : DisableAutoStart()) ? Result::Success : Result::Failed;

        auto program = InstallLayout::InstalledProgram();
        if (!InstallLayout::ProtectedLayout() || !InstallLayout::Equal(GetSelfPath(), program + L"\\winui.exe") ||
            !InstallLayout::SecureProgram(program)) return Result::Unprotected;
        auto helper = program + L"\\PopKiller.Update.exe";
        auto params = L"--set-autostart " + std::to_wstring(static_cast<int>(mode)) + L" " + UserSid();
        SHELLEXECUTEINFOW info{};
        info.cbSize = sizeof(info);
        info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
        info.hwnd = owner;
        info.lpVerb = L"runas";
        info.lpFile = helper.c_str();
        info.lpParameters = params.c_str();
        info.lpDirectory = program.c_str();
        info.nShow = SW_HIDE;
        if (!::ShellExecuteExW(&info))
            return ::GetLastError() == ERROR_CANCELLED ? Result::Cancelled : Result::Failed;
        if (!info.hProcess) return Result::Failed;
        DWORD code{};
        bool complete = ::WaitForSingleObject(info.hProcess, 30000) == WAIT_OBJECT_0 &&
            ::GetExitCodeProcess(info.hProcess, &code);
        ::CloseHandle(info.hProcess);
        return complete && code <= static_cast<DWORD>(Result::SchedulerUnavailable)
            ? static_cast<Result>(code) : Result::Failed;
    }

    inline wchar_t const* Message(Result result)
    {
        switch (result) {
        case Result::Cancelled: return L"已取消管理员授权。";
        case Result::DifferentUser: return L"请使用当前登录账户授权。此账户需要具备管理员权限。";
        case Result::Unprotected: return L"管理员自启需要由安装器保护的程序目录。此目录可使用普通自启。";
        case Result::SchedulerUnavailable: return L"无法连接 Windows 任务计划程序。";
        default: return L"无法修改开机自启设置。";
        }
    }

    inline UINT RestoreMessage()
    {
        static UINT const message = ::RegisterWindowMessageW(L"PopKiller.ShowExistingWindow");
        return message;
    }

    inline void AllowRestoreMessage(HWND hwnd)
    {
        if (auto message = RestoreMessage())
            ::ChangeWindowMessageFilterEx(hwnd, message, MSGFLT_ALLOW, nullptr);
    }

    inline void SyncPath()
    {
        bool taskReadable{};
        if (Mode(&taskReadable) == StartupMode::Normal && taskReadable) EnableAutoStart();
    }
}