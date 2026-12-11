#pragma once
#include "UserData.h"
#include "InstallLayout.h"
#include <taskschd.h>
#include <shellapi.h>
#include <objbase.h>
#include <oleauto.h>
#include <functional>
#include <string>
#include <string_view>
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

    inline LSTATUS ReadRunValue(bool& present)
    {
        present = false;
        HKEY key{};
        auto status = ::RegOpenKeyExW(HKEY_CURRENT_USER, RunKeyPath, 0, KEY_QUERY_VALUE, &key);
        if (status == ERROR_SUCCESS) {
            status = ::RegQueryValueExW(key, ValueName, nullptr, nullptr, nullptr, nullptr);
            ::RegCloseKey(key);
        }
        present = status == ERROR_SUCCESS;
        return status == ERROR_FILE_NOT_FOUND ? ERROR_SUCCESS : status;
    }

    inline bool NormalEnabled()
    {
        bool present{};
        if (ReadRunValue(present) != ERROR_SUCCESS || !present) return false;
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

    inline LSTATUS EnableAutoStart(std::wstring const& path = GetSelfPath())
    {
        HKEY hKey{};
        auto status = ::RegCreateKeyExW(HKEY_CURRENT_USER, RunKeyPath, 0, nullptr, 0, KEY_SET_VALUE,
            nullptr, &hKey, nullptr);
        if (status != ERROR_SUCCESS) return status;
        std::wstring exePath = GetExePathQuoted(path);
        LONG result = ::RegSetValueExW(hKey, ValueName, 0, REG_SZ,
            reinterpret_cast<const BYTE*>(exePath.c_str()),
            static_cast<DWORD>((exePath.size() + 1) * sizeof(wchar_t)));
        ::RegCloseKey(hKey);
        if (result != ERROR_SUCCESS) return result;

        HKEY hApproved{};
        if (::RegOpenKeyExW(HKEY_CURRENT_USER, ApprovedPath, 0, KEY_SET_VALUE, &hApproved) == ERROR_SUCCESS)
        {
            ::RegDeleteValueW(hApproved, ValueName);
            ::RegCloseKey(hApproved);
        }
        return ERROR_SUCCESS;
    }

    inline LSTATUS DisableAutoStart()
    {
        HKEY hKey{};
        LONG status = ::RegOpenKeyExW(HKEY_CURRENT_USER, RunKeyPath, 0, KEY_SET_VALUE, &hKey);
        if (status == ERROR_FILE_NOT_FOUND) return ERROR_SUCCESS;
        if (status != ERROR_SUCCESS) return status;
        LONG result = ::RegDeleteValueW(hKey, ValueName);
        ::RegCloseKey(hKey);
        return result == ERROR_FILE_NOT_FOUND ? ERROR_SUCCESS : result;
    }

    enum class StartupMode { Off, Normal, Administrator };
    enum class Step : DWORD {
        Success, HelperExit, Cancelled, DifferentUser, Unprotected, Scheduler,
        ReadTask, RegisterTask, VerifyTask, RemoveTask, RegisterWarning, ReadRun, WriteRun, RemoveRun,
        UserIdentity, Launch, Wait, ReadExit, ConfirmMode,
        ComInitialization, TaskAccount, TaskDefinition, TaskPermissions, NativeRegistration, UnmanagedTask
    };

    enum class NativeStage : DWORD { Unknown, Definition, Serialization, XmlFile, Launch, Wait, Exit, Readback };

    inline wchar_t const* NativeStageName(NativeStage stage)
    {
        switch (stage) {
        case NativeStage::Definition: return L"构建任务定义";
        case NativeStage::Serialization: return L"生成任务 XML";
        case NativeStage::XmlFile: return L"写入任务 XML";
        case NativeStage::Launch: return L"启动 schtasks.exe";
        case NativeStage::Wait: return L"等待 schtasks.exe";
        case NativeStage::Exit: return L"检查 schtasks.exe 退出结果";
        case NativeStage::Readback: return L"回读注册后的任务";
        default: return L"注册任务";
        }
    }

    struct Result
    {
        Step step = Step::Success;
        DWORD code{};
        NativeStage nativeStage{};
        explicit operator bool() const { return step == Step::Success; }
    };

    inline bool IsTaskError(Step step)
    {
        return (step >= Step::Scheduler && step <= Step::RemoveTask) ||
            (step >= Step::ComInitialization && step <= Step::TaskPermissions);
    }

    inline DWORD HelperExitCode(Result result)
    {
        if (!result.code) return static_cast<DWORD>(result.step);
        if (result.step == Step::NativeRegistration) {
            // Keep the raw process status, including the Win32, HRESULT and NTSTATUS forms.
            if (result.code & 0x3FC00000u) return result.code;
            return (static_cast<DWORD>(result.step) << 27) |
                (static_cast<DWORD>(result.nativeStage) << 22) |
                (result.code & 0x003FFFFFu) | ((result.code & 0xC0000000u) >> 5);
        }
        // Helper stages occupy five bits. Task Scheduler failure HRESULTs use
        // the sign bit plus the 27-bit facility/code payload.
        constexpr DWORD payload = 0x07FFFFFF;
        const DWORD expected = IsTaskError(result.step) ? 0x80000000 : 0;
        if ((result.code & ~payload) != expected) return result.code;
        return (static_cast<DWORD>(result.step) << 27) | (result.code & payload);
    }

    inline Result ReadHelperResult(DWORD exitCode)
    {
        if (exitCode <= static_cast<DWORD>(Step::RemoveRun) ||
            (exitCode >= static_cast<DWORD>(Step::ComInitialization) && exitCode <= static_cast<DWORD>(Step::UnmanagedTask)))
            return { static_cast<Step>(exitCode) };
        auto step = static_cast<Step>(exitCode >> 27);
        if (step == Step::NativeRegistration)
            return { step, (exitCode & 0x003FFFFFu) | ((exitCode & 0x06000000u) << 5),
                static_cast<NativeStage>((exitCode >> 22) & 7u) };
        if (IsTaskError(step) || (step >= Step::RegisterWarning && step <= Step::RemoveRun)) {
            auto code = exitCode & 0x07FFFFFF;
            return { step, code | (IsTaskError(step) ? 0x80000000u : 0u) };
        }
        return { Step::HelperExit, exitCode };
    }
    inline constexpr wchar_t TaskPrefix[] = L"PopKiller.Logon.";
    inline constexpr wchar_t TaskDescription[] = L"PopKiller managed administrator startup";
    inline constexpr std::wstring_view NativeTaskDescription = L"PopKiller administrator startup ";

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
        String() = default;
        explicit String(std::wstring const& value) : text(::SysAllocString(value.c_str())) {}
        ~String() { ::SysFreeString(text); }
        String(String const&) = delete;
        operator BSTR() const { return text; }
        BSTR* Receive() { return &text; }
    private:
        BSTR text{};
    };

    struct Scheduler
    {
        HRESULT init = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        HRESULT status = init;
        Step failure = Step::ComInitialization;
        ITaskService* service{};
        ITaskFolder* folder{};

        explicit Scheduler(bool elevatedHelper = false)
        {
            if (FAILED(init) && init != RPC_E_CHANGED_MODE) return;
            if (elevatedHelper) {
                status = ::CoInitializeSecurity(nullptr, -1, nullptr, nullptr, RPC_C_AUTHN_LEVEL_PKT_PRIVACY,
                    RPC_C_IMP_LEVEL_IMPERSONATE, nullptr, EOAC_NONE, nullptr);
                if (FAILED(status)) return;
            }
            failure = Step::Scheduler;
            status = ::CoCreateInstance(CLSID_TaskScheduler, nullptr, CLSCTX_INPROC_SERVER,
                IID_ITaskService, reinterpret_cast<void**>(&service));
            if (FAILED(status)) return;
            VARIANT empty{};
            status = service->Connect(empty, empty, empty, empty);
            if (SUCCEEDED(status)) status = service->GetFolder(String(L"\\"), &folder);
        }
        ~Scheduler()
        {
            if (folder) folder->Release();
            if (service) service->Release();
            if (SUCCEEDED(init)) ::CoUninitialize();
        }
        Scheduler(Scheduler const&) = delete;
    };

    inline bool TaskMissing(HRESULT hr) { return hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND); }

    inline HRESULT FindTask(ITaskFolder* folder, std::wstring const& sid, IRegisteredTask** task)
    {
        return folder->GetTask(String(TaskPrefix + sid), task);
    }

    inline std::wstring AccountName(std::wstring const& sid)
    {
        PSID raw{};
        if (!::ConvertStringSidToSidW(sid.c_str(), &raw)) return {};
        std::unique_ptr<void, decltype(&::LocalFree)> accountSid(raw, ::LocalFree);
        SID_NAME_USE use{};
        DWORD nameLength{}, domainLength{};
        ::LookupAccountSidW(nullptr, accountSid.get(), nullptr, &nameLength, nullptr, &domainLength, &use);
        if (::GetLastError() != ERROR_INSUFFICIENT_BUFFER) return sid;
        std::wstring name(nameLength, L'\0'), domain(domainLength, L'\0');
        if (!::LookupAccountSidW(nullptr, accountSid.get(), name.data(), &nameLength, domain.data(), &domainLength, &use))
            return sid;
        name.resize(std::wcslen(name.c_str()));
        domain.resize(std::wcslen(domain.c_str()));
        return domain.empty() ? name : domain + L"\\" + name;
    }

    inline HRESULT CheckAccount(BSTR account, std::wstring const& expectedSid)
    {
        if (!account || !*account) return S_FALSE;
        if (InstallLayout::Equal(account, expectedSid)) return S_OK;
        PSID raw{};
        if (!::ConvertStringSidToSidW(expectedSid.c_str(), &raw)) return HRESULT_FROM_WIN32(::GetLastError());
        std::unique_ptr<void, decltype(&::LocalFree)> sid(raw, ::LocalFree);
        SID_NAME_USE use{};
        DWORD bytes{}, domainLength{};
        ::LookupAccountNameW(nullptr, account, nullptr, &bytes, nullptr, &domainLength, &use);
        if (::GetLastError() != ERROR_INSUFFICIENT_BUFFER) return HRESULT_FROM_WIN32(::GetLastError());
        std::vector<BYTE> resolved(bytes);
        std::wstring domain(domainLength, L'\0');
        if (!::LookupAccountNameW(nullptr, account, resolved.data(), &bytes, domain.data(), &domainLength, &use))
            return HRESULT_FROM_WIN32(::GetLastError());
        return ::EqualSid(sid.get(), resolved.data()) ? S_OK : S_FALSE;
    }

    inline HRESULT CheckAction(ITaskDefinition* definition, std::wstring const& executable)
    {
        IActionCollection* rawActions{};
        auto status = definition->get_Actions(&rawActions);
        if (FAILED(status)) return status;
        auto actions = Adopt(rawActions);
        LONG count{};
        status = actions->get_Count(&count);
        if (FAILED(status)) return status;
        if (count != 1) return S_FALSE;
        IAction* rawAction{};
        status = actions->get_Item(1, &rawAction);
        if (FAILED(status)) return status;
        auto action = Adopt(rawAction);
        IExecAction* rawExec{};
        status = action->QueryInterface(IID_IExecAction, reinterpret_cast<void**>(&rawExec));
        if (status == E_NOINTERFACE) return S_FALSE;
        if (FAILED(status)) return status;
        auto exec = Adopt(rawExec);
        BSTR path{};
        status = exec->get_Path(&path);
        bool same = SUCCEEDED(status) && path && InstallLayout::Equal(path, executable);
        ::SysFreeString(path);
        if (FAILED(status)) return status;
        if (!same) return S_FALSE;
        BSTR arguments{};
        status = exec->get_Arguments(&arguments);
        same = SUCCEEDED(status) && arguments && std::wstring_view(arguments) == L"--autostart";
        ::SysFreeString(arguments);
        return FAILED(status) ? status : (same ? S_OK : S_FALSE);
    }

    inline HRESULT CheckTaskDescription(ITaskDefinition* definition)
    {
        IRegistrationInfo* raw{};
        auto status = definition->get_RegistrationInfo(&raw);
        if (FAILED(status)) return status;
        auto info = Adopt(raw);
        String description;
        status = info->get_Description(description.Receive());
        if (FAILED(status)) return status;
        if (!description) return S_FALSE;
        std::wstring_view value(static_cast<BSTR>(description));
        if (value == TaskDescription) return S_OK;
        if (value.size() != NativeTaskDescription.size() + 38 || value.substr(0, NativeTaskDescription.size()) != NativeTaskDescription)
            return S_FALSE;
        auto identifier = value.substr(NativeTaskDescription.size());
        GUID guid{};
        return identifier.front() == L'{' && identifier.back() == L'}' &&
            SUCCEEDED(::IIDFromString(identifier.data(), &guid)) ? S_OK : S_FALSE;
    }

    inline HRESULT CheckLogonTrigger(ITaskDefinition* definition, std::wstring const& sid)
    {
        ITriggerCollection* rawTriggers{};
        auto status = definition->get_Triggers(&rawTriggers);
        if (FAILED(status)) return status;
        auto triggers = Adopt(rawTriggers);
        LONG count{};
        status = triggers->get_Count(&count);
        if (FAILED(status) || count != 1) return FAILED(status) ? status : S_FALSE;
        ITrigger* rawTrigger{};
        status = triggers->get_Item(1, &rawTrigger);
        if (FAILED(status)) return status;
        auto trigger = Adopt(rawTrigger);
        ILogonTrigger* rawLogon{};
        status = trigger->QueryInterface(IID_ILogonTrigger, reinterpret_cast<void**>(&rawLogon));
        if (status == E_NOINTERFACE) return S_FALSE;
        if (FAILED(status)) return status;
        auto logon = Adopt(rawLogon);
        VARIANT_BOOL enabled{};
        status = logon->get_Enabled(&enabled);
        if (FAILED(status) || !enabled) return FAILED(status) ? status : S_FALSE;
        String user;
        status = logon->get_UserId(user.Receive());
        return FAILED(status) ? status : CheckAccount(user, sid);
    }

    inline HRESULT CheckTask(IRegisteredTask* task, std::wstring const& executable, std::wstring const& sid,
        bool requireEnabled = true)
    {
        if (requireEnabled) {
            VARIANT_BOOL enabled{};
            auto status = task->get_Enabled(&enabled);
            if (FAILED(status)) return status;
            if (!enabled) return S_FALSE;
        }
        ITaskDefinition* raw{};
        auto status = task->get_Definition(&raw);
        if (FAILED(status)) return status;
        auto definition = Adopt(raw);
        status = CheckTaskDescription(definition.get());
        if (status != S_OK) return status;
        status = CheckAction(definition.get(), executable);
        if (status != S_OK) return status;
        IPrincipal* rawPrincipal{};
        status = definition->get_Principal(&rawPrincipal);
        if (FAILED(status)) return status;
        auto principal = Adopt(rawPrincipal);
        TASK_RUNLEVEL_TYPE runLevel{};
        status = principal->get_RunLevel(&runLevel);
        if (FAILED(status)) return status;
        TASK_LOGON_TYPE logonType{};
        status = principal->get_LogonType(&logonType);
        if (FAILED(status)) return status;
        if (runLevel != TASK_RUNLEVEL_HIGHEST || logonType != TASK_LOGON_INTERACTIVE_TOKEN) return S_FALSE;
        String user;
        status = principal->get_UserId(user.Receive());
        if (FAILED(status)) return status;
        status = CheckAccount(user, sid);
        return status == S_OK ? CheckLogonTrigger(definition.get(), sid) : status;
    }

    inline HRESULT CheckTaskPermissions(IRegisteredTask* task, std::wstring const& sid);

    inline StartupMode Mode(Result* taskStatus = nullptr)
    {
        if (taskStatus) *taskStatus = {};
        auto program = InstallLayout::InstalledProgram();
        auto sid = UserSid();
        if (!sid.empty() && InstallLayout::ProtectedLayout() &&
            InstallLayout::Equal(GetSelfPath(), program + L"\\winui.exe")) {
            Scheduler scheduler;
            IRegisteredTask* raw{};
            if (!scheduler.folder) {
                if (taskStatus) *taskStatus = { scheduler.failure, static_cast<DWORD>(scheduler.status) };
            } else {
                auto found = FindTask(scheduler.folder, sid, &raw);
                if (SUCCEEDED(found)) {
                    auto task = Adopt(raw);
                    auto checked = CheckTask(task.get(), GetSelfPath(), sid);
                    if (checked == S_OK && CheckTaskPermissions(task.get(), sid) == S_OK) return StartupMode::Administrator;
                    if (FAILED(checked) && taskStatus)
                        *taskStatus = { Step::VerifyTask, static_cast<DWORD>(checked) };
                } else if (!TaskMissing(found) && taskStatus) {
                    *taskStatus = { Step::ReadTask, static_cast<DWORD>(found) };
                }
            }
        }
        return NormalEnabled() ? StartupMode::Normal : StartupMode::Off;
    }

    inline HRESULT CheckTaskPermissions(IRegisteredTask* task, std::wstring const& sid)
    {
        String sddl;
        auto status = task->GetSecurityDescriptor(OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION, sddl.Receive());
        if (FAILED(status)) return status;
        PSECURITY_DESCRIPTOR raw{};
        if (!::ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl, SDDL_REVISION_1, &raw, nullptr))
            return HRESULT_FROM_WIN32(::GetLastError());
        std::unique_ptr<void, decltype(&::LocalFree)> descriptor(raw, ::LocalFree);
        PSID owner{}, rawSid{};
        PACL dacl{};
        BOOL present{}, defaulted{};
        if (!::GetSecurityDescriptorOwner(descriptor.get(), &owner, &defaulted) ||
            !::GetSecurityDescriptorDacl(descriptor.get(), &present, &dacl, &defaulted) ||
            !::ConvertStringSidToSidW(sid.c_str(), &rawSid)) return HRESULT_FROM_WIN32(::GetLastError());
        std::unique_ptr<void, decltype(&::LocalFree)> reader(rawSid, ::LocalFree);
        if (!InstallLayout::IsTrustedSid(owner) || !present || !dacl) return E_ACCESSDENIED;

        DWORD readAccess{};
        for (DWORD i = 0; i < dacl->AceCount; ++i) {
            void* entry{};
            if (!::GetAce(dacl, i, &entry)) return HRESULT_FROM_WIN32(::GetLastError());
            auto header = static_cast<ACE_HEADER*>(entry);
            if (header->AceFlags & INHERIT_ONLY_ACE) continue;
            if (header->AceType != ACCESS_ALLOWED_ACE_TYPE) return E_ACCESSDENIED;
            auto ace = static_cast<ACCESS_ALLOWED_ACE*>(entry);
            if (InstallLayout::IsTrustedSid(&ace->SidStart)) continue;
            if (!::EqualSid(&ace->SidStart, reader.get()) || (ace->Mask & ~(FILE_GENERIC_READ | GENERIC_READ)))
                return E_ACCESSDENIED;
            readAccess |= ace->Mask;
        }
        return (readAccess & GENERIC_READ) || (readAccess & FILE_GENERIC_READ) == FILE_GENERIC_READ
            ? S_OK : E_ACCESSDENIED;
    }

    inline HRESULT DefineLogonTrigger(ITaskDefinition* definition, BSTR user)
    {
        ITriggerCollection* rawTriggers{};
        auto status = definition->get_Triggers(&rawTriggers);
        if (FAILED(status)) return status;
        auto triggers = Adopt(rawTriggers);
        ITrigger* rawTrigger{};
        status = triggers->Create(TASK_TRIGGER_LOGON, &rawTrigger);
        if (FAILED(status)) return status;
        auto trigger = Adopt(rawTrigger);
        ILogonTrigger* rawLogon{};
        status = trigger->QueryInterface(IID_ILogonTrigger, reinterpret_cast<void**>(&rawLogon));
        if (FAILED(status)) return status;
        auto logon = Adopt(rawLogon);
        status = logon->put_Enabled(VARIANT_TRUE);
        if (SUCCEEDED(status)) status = logon->put_UserId(user);
        return status;
    }

    struct TaskAction
    {
        std::wstring executable;
        std::wstring arguments{};
        std::wstring workingDirectory{};
    };

    inline HRESULT DefineExecAction(ITaskDefinition* definition, BSTR principalId, TaskAction const& command)
    {
        IActionCollection* rawActions{};
        auto status = definition->get_Actions(&rawActions);
        if (FAILED(status)) return status;
        auto actions = Adopt(rawActions);
        status = actions->put_Context(principalId);
        if (FAILED(status)) return status;
        IAction* rawAction{};
        status = actions->Create(TASK_ACTION_EXEC, &rawAction);
        if (FAILED(status)) return status;
        auto action = Adopt(rawAction);
        IExecAction* rawExec{};
        status = action->QueryInterface(IID_IExecAction, reinterpret_cast<void**>(&rawExec));
        if (FAILED(status)) return status;
        auto exec = Adopt(rawExec);
        status = exec->put_Path(String(command.executable));
        if (SUCCEEDED(status) && !command.arguments.empty()) status = exec->put_Arguments(String(command.arguments));
        if (SUCCEEDED(status) && !command.workingDirectory.empty())
            status = exec->put_WorkingDirectory(String(command.workingDirectory));
        return status;
    }

    inline Result DefineDisabledTask(Scheduler const& scheduler, BSTR account, TASK_RUNLEVEL_TYPE runLevel,
        TaskAction const& command, ITaskDefinition** output)
    {
        String principalId(L"PopKillerUser");
        if (!account || !*account) return { Step::TaskAccount, static_cast<DWORD>(E_INVALIDARG) };

        ITaskDefinition* rawDefinition{};
        auto status = scheduler.service->NewTask(0, &rawDefinition);
        if (FAILED(status)) return { Step::TaskDefinition, static_cast<DWORD>(status) };
        auto definition = Adopt(rawDefinition);
        IPrincipal* rawPrincipal{};
        status = definition->get_Principal(&rawPrincipal);
        if (FAILED(status)) return { Step::TaskDefinition, static_cast<DWORD>(status) };
        auto principal = Adopt(rawPrincipal);
        status = principal->put_UserId(account);
        if (FAILED(status)) return { Step::TaskAccount, static_cast<DWORD>(status) };
        status = principal->put_Id(principalId);
        if (SUCCEEDED(status)) status = principal->put_LogonType(TASK_LOGON_INTERACTIVE_TOKEN);
        if (SUCCEEDED(status)) status = principal->put_RunLevel(runLevel);
        if (FAILED(status)) return { Step::TaskDefinition, static_cast<DWORD>(status) };

        ITaskSettings* rawSettings{};
        status = definition->get_Settings(&rawSettings);
        if (FAILED(status)) return { Step::TaskDefinition, static_cast<DWORD>(status) };
        auto settings = Adopt(rawSettings);
        status = settings->put_Compatibility(TASK_COMPATIBILITY_V2);
        if (SUCCEEDED(status)) status = settings->put_Enabled(VARIANT_FALSE);
        if (SUCCEEDED(status)) status = settings->put_MultipleInstances(TASK_INSTANCES_IGNORE_NEW);
        if (SUCCEEDED(status)) status = settings->put_DisallowStartIfOnBatteries(VARIANT_FALSE);
        if (SUCCEEDED(status)) status = settings->put_StopIfGoingOnBatteries(VARIANT_FALSE);
        if (SUCCEEDED(status)) status = settings->put_ExecutionTimeLimit(String(L"PT0S"));
        if (SUCCEEDED(status)) status = DefineLogonTrigger(definition.get(), account);
        if (SUCCEEDED(status)) status = DefineExecAction(definition.get(), principalId, command);
        if (FAILED(status)) return { Step::TaskDefinition, static_cast<DWORD>(status) };
        *output = definition.release();
        return {};
    }

    inline std::wstring StartupTaskAcl(std::wstring const& sid)
    {
        return L"O:BAD:P(A;;FA;;;SY)(A;;FA;;;BA)(A;;FR;;;" + sid + L")";
    }

    inline HRESULT CreateDisabledTask(ITaskFolder* folder, std::wstring const& name, ITaskDefinition* definition,
        BSTR account, BSTR acl, IRegisteredTask** registered)
    {
        VARIANT user{}, empty{}, security{};
        if (account) {
            user.vt = VT_BSTR;
            user.bstrVal = account;
        }
        LONG flags = TASK_CREATE;
        if (acl) {
            security.vt = VT_BSTR;
            security.bstrVal = acl;
            flags |= TASK_DONT_ADD_PRINCIPAL_ACE;
        }
        return folder->RegisterTaskDefinition(String(name), definition, flags,
            user, empty, TASK_LOGON_INTERACTIVE_TOKEN, security, registered);
    }

    inline bool CanUseNativeTaskRegistration()
    {
        auto ntdll = ::GetModuleHandleW(L"ntdll.dll");
        if (!ntdll) return false;
        using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
        auto versionQuery = reinterpret_cast<RtlGetVersionFn>(::GetProcAddress(ntdll, "RtlGetVersion"));
        OSVERSIONINFOW version{};
        version.dwOSVersionInfoSize = sizeof(version);
        return versionQuery && versionQuery(&version) == 0 && version.dwMajorVersion >= 10;
    }

    struct TemporaryTaskXml
    {
        std::wstring path;
        bool created{};
        ~TemporaryTaskXml() { if (created) ::DeleteFileW(path.c_str()); }
    };

    using TaskTrace = std::function<void(wchar_t const*, DWORD)>;

    inline DWORD TraceTask(TaskTrace const& trace, wchar_t const* operation, DWORD code)
    {
        if (trace) trace(operation, code);
        return code;
    }

    inline Result ImportTaskXml(std::wstring const& name, std::wstring const& path,
        TaskTrace const& trace = {}, STARTUPINFOEXW* capture = nullptr)
    {
        wchar_t directory[MAX_PATH]{};
        auto length = ::GetSystemDirectoryW(directory, static_cast<UINT>(std::size(directory)));
        if (!length) return { Step::NativeRegistration, ::GetLastError(), NativeStage::Launch };
        if (length >= std::size(directory))
            return { Step::NativeRegistration, ERROR_INSUFFICIENT_BUFFER, NativeStage::Launch };
        auto executable = std::wstring(directory) + L"\\schtasks.exe";
        auto command = L"\"" + executable + L"\" /Create /TN \"\\" + name +
            L"\" /XML \"" + path + L"\" /HRESULT";
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION process{};
        auto flags = capture ? CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT : CREATE_NO_WINDOW;
        BOOL started = ::CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr, capture != nullptr,
            flags, nullptr, directory, capture ? &capture->StartupInfo : &startup, &process);
        auto launchCode = TraceTask(trace, L"启动 schtasks.exe", started ? ERROR_SUCCESS : ::GetLastError());
        if (!started) return { Step::NativeRegistration, launchCode, NativeStage::Launch };

        UserData::Handle running(process.hProcess), thread(process.hThread);
        auto wait = ::WaitForSingleObject(running.get(), 12000);
        if (wait != WAIT_OBJECT_0) {
            auto error = wait == WAIT_FAILED ? ::GetLastError() : ERROR_TIMEOUT;
            if (::TerminateProcess(running.get(), error)) ::WaitForSingleObject(running.get(), 2000);
            return { Step::NativeRegistration, TraceTask(trace, L"等待 schtasks.exe", error), NativeStage::Wait };
        }
        TraceTask(trace, L"等待 schtasks.exe", ERROR_SUCCESS);
        DWORD code{};
        if (!::GetExitCodeProcess(running.get(), &code))
            return { Step::NativeRegistration, TraceTask(trace, L"读取 schtasks.exe 退出码", ::GetLastError()), NativeStage::Exit };
        TraceTask(trace, L"schtasks.exe 退出码", code);
        return code ? Result{ Step::NativeRegistration, code, NativeStage::Exit } : Result{};
    }

    inline Result BuildNativeTaskXml(Scheduler const& scheduler, std::wstring const& sid,
        TaskAction const& command, std::wstring const& marker, std::wstring& output, TaskTrace const& trace = {})
    {
        // Use a SID and keep the task disabled until the normal security and action checks pass.
        String account(sid), acl(StartupTaskAcl(sid));
        if (!account || !acl) return { Step::NativeRegistration, ERROR_OUTOFMEMORY, NativeStage::Definition };
        ITaskDefinition* rawDefinition{};
        auto result = DefineDisabledTask(scheduler, account, TASK_RUNLEVEL_HIGHEST, command, &rawDefinition);
        TraceTask(trace, L"构建任务定义", result.code);
        if (!result) return { Step::NativeRegistration, result.code, NativeStage::Definition };
        auto definition = Adopt(rawDefinition);

        IRegistrationInfo* rawInfo{};
        auto status = definition->get_RegistrationInfo(&rawInfo);
        TraceTask(trace, L"读取任务注册信息", static_cast<DWORD>(status));
        if (FAILED(status)) return { Step::NativeRegistration, static_cast<DWORD>(status), NativeStage::Serialization };
        auto info = Adopt(rawInfo);
        status = info->put_Description(String(marker));
        TraceTask(trace, L"设置任务描述", static_cast<DWORD>(status));
        if (FAILED(status)) return { Step::NativeRegistration, static_cast<DWORD>(status), NativeStage::Serialization };
        VARIANT security{};
        security.vt = VT_BSTR;
        security.bstrVal = acl;
        status = info->put_SecurityDescriptor(security);
        TraceTask(trace, L"设置任务安全描述符", static_cast<DWORD>(status));
        if (FAILED(status)) return { Step::NativeRegistration, static_cast<DWORD>(status), NativeStage::Serialization };
        String xml;
        status = definition->get_XmlText(xml.Receive());
        TraceTask(trace, L"序列化任务 XML", static_cast<DWORD>(status));
        if (FAILED(status)) return { Step::NativeRegistration, static_cast<DWORD>(status), NativeStage::Serialization };
        if (!xml) return { Step::NativeRegistration, ERROR_INVALID_DATA, NativeStage::Serialization };
        auto serialized = std::wstring_view(static_cast<BSTR>(xml));
        auto access = L"<SecurityDescriptor>" + std::wstring(static_cast<BSTR>(acl)) + L"</SecurityDescriptor>";
        if (serialized.find(access) == std::wstring_view::npos)
            return { Step::NativeRegistration, ERROR_INVALID_SECURITY_DESCR, NativeStage::Serialization };
        output.assign(serialized);
        return {};
    }

    inline Result WriteNativeTaskXml(TemporaryTaskXml& temporary, std::wstring const& xml, TaskTrace const& trace = {})
    {
        auto handle = ::CreateFileW(temporary.path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
            FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (handle == INVALID_HANDLE_VALUE)
            return { Step::NativeRegistration, TraceTask(trace, L"创建任务 XML 文件", ::GetLastError()), NativeStage::XmlFile };
        UserData::Handle file(handle);
        temporary.created = true;
        auto content = std::wstring(1, L'\uFEFF') + xml;
        auto bytes = static_cast<DWORD>(content.size() * sizeof(wchar_t));
        DWORD written{};
        BOOL wrote = ::WriteFile(file.get(), content.data(), bytes, &written, nullptr);
        auto code = TraceTask(trace, L"写入 UTF-16 任务 XML", !wrote ? ::GetLastError() :
            (written == bytes ? ERROR_SUCCESS : ERROR_WRITE_FAULT));
        return code ? Result{ Step::NativeRegistration, code, NativeStage::XmlFile } : Result{};
    }

    inline HRESULT ReadImportedTask(ITaskFolder* folder, std::wstring const& name, std::wstring const& marker,
        IRegisteredTask** registered, TaskTrace const& trace = {})
    {
        IRegisteredTask* rawTask{};
        auto status = folder->GetTask(String(name), &rawTask);
        TraceTask(trace, L"回读已注册任务", static_cast<DWORD>(status));
        auto task = Adopt(rawTask);
        if (FAILED(status)) return status;
        if (!task) return E_UNEXPECTED;

        ITaskDefinition* rawDefinition{};
        status = task->get_Definition(&rawDefinition);
        TraceTask(trace, L"回读任务定义", static_cast<DWORD>(status));
        auto definition = Adopt(rawDefinition);
        if (FAILED(status)) return status;
        IRegistrationInfo* rawInfo{};
        status = definition->get_RegistrationInfo(&rawInfo);
        auto info = Adopt(rawInfo);
        if (FAILED(status)) return status;
        String description;
        status = info->get_Description(description.Receive());
        if (SUCCEEDED(status) && (!description || marker != static_cast<BSTR>(description)))
            status = HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
        TraceTask(trace, L"核对本次任务的描述标识", static_cast<DWORD>(status));
        if (FAILED(status)) return status;
        *registered = task.release();
        return S_OK;
    }

    inline Result RegisterNativeTask(Scheduler const& scheduler, std::wstring const& sid,
        std::wstring const& program, IRegisteredTask** registered, bool& created)
    {
        GUID guid{};
        wchar_t identifier[39]{};
        auto status = ::CoCreateGuid(&guid);
        if (FAILED(status)) return { Step::NativeRegistration, static_cast<DWORD>(status), NativeStage::Definition };
        if (!::StringFromGUID2(guid, identifier, static_cast<int>(std::size(identifier))))
            return { Step::NativeRegistration, ERROR_INVALID_DATA, NativeStage::Definition };
        auto marker = std::wstring(NativeTaskDescription) + identifier;
        std::wstring xml;
        auto result = BuildNativeTaskXml(scheduler, sid, { program + L"\\winui.exe", L"--autostart" }, marker, xml);
        if (!result) return result;

        // The installation path and its parents were verified by the elevated entry point.
        TemporaryTaskXml temporary{ program + L"\\startup-" + identifier + L".xml" };
        result = WriteNativeTaskXml(temporary, xml);
        if (!result) return result;

        auto name = TaskPrefix + sid;
        result = ImportTaskXml(name, temporary.path);
        status = ReadImportedTask(scheduler.folder, name, marker, registered);
        created = SUCCEEDED(status);
        if (!result) return result;
        if (!created) return { Step::NativeRegistration, static_cast<DWORD>(status), NativeStage::Readback };
        return {};
    }

    inline Result RegisterDisabledTask(Scheduler const& scheduler, std::wstring const& sid,
        std::wstring const& program, IRegisteredTask** registered, bool& created)
    {
        String account(AccountName(sid)), acl(StartupTaskAcl(sid));
        if (!acl) return { Step::RegisterTask, static_cast<DWORD>(E_OUTOFMEMORY) };
        ITaskDefinition* rawDefinition{};
        // The absolute executable path is sufficient. Omitting WorkingDirectory avoids an extra
        // path validation at registration, and PopKiller resolves its files independently.
        auto result = DefineDisabledTask(scheduler, account, TASK_RUNLEVEL_HIGHEST,
            { program + L"\\winui.exe", L"--autostart" }, &rawDefinition);
        if (!result) return result;
        auto definition = Adopt(rawDefinition);
        IRegistrationInfo* rawInfo{};
        auto status = definition->get_RegistrationInfo(&rawInfo);
        if (FAILED(status)) return { Step::TaskDefinition, static_cast<DWORD>(status) };
        auto info = Adopt(rawInfo);
        status = info->put_Description(String(TaskDescription));
        if (FAILED(status)) return { Step::TaskDefinition, static_cast<DWORD>(status) };
        status = CreateDisabledTask(scheduler.folder, TaskPrefix + sid, definition.get(), account, acl, registered);
        created = SUCCEEDED(status);
        if (status == E_FAIL && !*registered && CanUseNativeTaskRegistration()) {
            IRegisteredTask* rawExisting{};
            auto found = FindTask(scheduler.folder, sid, &rawExisting);
            auto existing = Adopt(rawExisting);
            if (TaskMissing(found) && !existing)
                return RegisterNativeTask(scheduler, sid, program, registered, created);
        }
        if (FAILED(status)) return { Step::RegisterTask, static_cast<DWORD>(status) };
        if (status != S_OK) return { Step::RegisterWarning, static_cast<DWORD>(status) };
        return {};
    }

    inline Result ApplyElevated(StartupMode mode, std::wstring const& sid)
    {
        if (sid.empty() || sid != UserSid()) return { Step::DifferentUser };
        auto program = InstallLayout::InstalledProgram();
        if (!IsProcessElevated() || !InstallLayout::ProtectedLayout() || !InstallLayout::SecureProgram(program) ||
            !InstallLayout::Equal(GetSelfPath(), program + L"\\PopKiller.Update.exe")) return { Step::Unprotected };
        Scheduler scheduler(true);
        if (!scheduler.folder) return { scheduler.failure, static_cast<DWORD>(scheduler.status) };
        auto taskName = String(TaskPrefix + sid);
        IRegisteredTask* raw{};
        auto found = FindTask(scheduler.folder, sid, &raw);
        auto task = Adopt(raw);
        if (FAILED(found) && !TaskMissing(found)) return { Step::ReadTask, static_cast<DWORD>(found) };

        if (task) {
            auto status = CheckTask(task.get(), program + L"\\winui.exe", sid, false);
            if (FAILED(status)) return { Step::VerifyTask, static_cast<DWORD>(status) };
            if (status == S_FALSE || CheckTaskPermissions(task.get(), sid) != S_OK) {
                if (mode == StartupMode::Administrator) return { Step::UnmanagedTask };
                task.reset();
            }
        }

        if (mode == StartupMode::Administrator) {
            bool created{};
            bool reenabled{};
            auto rollback = [&](Result error) -> Result {
                if (created) {
                    auto removed = scheduler.folder->DeleteTask(taskName, 0);
                    if (FAILED(removed) && !TaskMissing(removed)) return { Step::RemoveTask, static_cast<DWORD>(removed) };
                } else if (reenabled) {
                    auto status = task->put_Enabled(VARIANT_FALSE);
                    if (FAILED(status)) return { Step::VerifyTask, static_cast<DWORD>(status) };
                }
                return error;
            };

            if (!task) {
                IRegisteredTask* registered{};
                auto result = RegisterDisabledTask(scheduler, sid, program, &registered, created);
                task.reset(registered);
                if (!result) return rollback(result);
            }
            auto status = task ? CheckTask(task.get(), program + L"\\winui.exe", sid, false) : E_UNEXPECTED;
            if (status != S_OK)
                return rollback({ Step::VerifyTask, static_cast<DWORD>(FAILED(status) ? status : HRESULT_FROM_WIN32(ERROR_INVALID_DATA)) });
            status = CheckTaskPermissions(task.get(), sid);
            if (FAILED(status)) return rollback({ Step::TaskPermissions, static_cast<DWORD>(status) });

            VARIANT_BOOL enabled{};
            status = task->get_Enabled(&enabled);
            if (FAILED(status) || (created && enabled))
                return rollback({ Step::VerifyTask, static_cast<DWORD>(FAILED(status) ? status : E_UNEXPECTED) });
            if (!enabled) {
                status = task->put_Enabled(VARIANT_TRUE);
                if (FAILED(status)) return rollback({ Step::VerifyTask, static_cast<DWORD>(status) });
                reenabled = !created;
                status = task->get_Enabled(&enabled);
                if (FAILED(status) || !enabled)
                    return rollback({ Step::VerifyTask, static_cast<DWORD>(FAILED(status) ? status : E_UNEXPECTED) });
            }

            auto removed = DisableAutoStart();
            if (removed != ERROR_SUCCESS) return rollback({ Step::RemoveRun, static_cast<DWORD>(removed) });
            return {};
        }
        bool hadNormal = NormalEnabled();
        if (mode == StartupMode::Normal && !hadNormal) {
            auto status = EnableAutoStart(program + L"\\winui.exe");
            if (status != ERROR_SUCCESS) return { Step::WriteRun, static_cast<DWORD>(status) };
        }
        if (mode == StartupMode::Off) {
            auto status = DisableAutoStart();
            if (status != ERROR_SUCCESS) return { Step::RemoveRun, static_cast<DWORD>(status) };
        }
        if (!task) return {};
        auto hr = scheduler.folder->DeleteTask(taskName, 0);
        if (FAILED(hr) && !TaskMissing(hr)) {
            if (mode == StartupMode::Normal && !hadNormal) DisableAutoStart();
            if (mode == StartupMode::Off && hadNormal) EnableAutoStart(program + L"\\winui.exe");
            return { Step::RemoveTask, static_cast<DWORD>(hr) };
        }
        return {};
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
            String name;
            if (FAILED(task->get_Name(name.Receive())) || !name) continue;
            std::wstring_view taskName(static_cast<BSTR>(name));
            if (taskName.rfind(TaskPrefix, 0) != 0) continue;
            std::wstring sid(taskName.substr(std::size(TaskPrefix) - 1));
            if (CheckTask(task.get(), program + L"\\winui.exe", sid, false) == S_OK &&
                CheckTaskPermissions(task.get(), sid) == S_OK) {
                auto removed = scheduler.folder->DeleteTask(name, 0);
                ok &= SUCCEEDED(removed) || TaskMissing(removed);
            }
        }
        return ok;
    }

    inline Result ConfigureElevated(StartupMode mode, HWND owner, bool& started)
    {
        auto program = InstallLayout::InstalledProgram();
        if (!InstallLayout::ProtectedLayout() || !InstallLayout::Equal(GetSelfPath(), program + L"\\winui.exe") ||
            !InstallLayout::SecureProgram(program)) return { Step::Unprotected };
        auto sid = UserSid();
        if (sid.empty()) return { Step::UserIdentity };
        auto helper = program + L"\\PopKiller.Update.exe";
        auto params = L"--set-autostart " + std::to_wstring(static_cast<int>(mode)) + L" " + sid;
        SHELLEXECUTEINFOW info{};
        info.cbSize = sizeof(info);
        info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
        info.hwnd = owner;
        info.lpVerb = L"runas";
        info.lpFile = helper.c_str();
        info.lpParameters = params.c_str();
        info.lpDirectory = program.c_str();
        info.nShow = SW_HIDE;
        if (!::ShellExecuteExW(&info)) {
            auto error = ::GetLastError();
            return { error == ERROR_CANCELLED ? Step::Cancelled : Step::Launch, error };
        }
        started = true;
        if (!info.hProcess) return { Step::ReadExit, ERROR_INVALID_HANDLE };
        UserData::Handle process(info.hProcess);
        auto wait = ::WaitForSingleObject(process.get(), 30000);
        if (wait != WAIT_OBJECT_0)
            return { Step::Wait, wait == WAIT_FAILED ? ::GetLastError() : wait };
        DWORD code{};
        if (!::GetExitCodeProcess(process.get(), &code)) return { Step::ReadExit, ::GetLastError() };
        return ReadHelperResult(code);
    }

    inline std::wstring Message(Result result)
    {
        std::wstring message;
        switch (result.step) {
        case Step::Success: return {};
        case Step::Cancelled: return L"已取消管理员授权。";
        case Step::DifferentUser: return L"请使用当前登录账户授权。此账户需要具备管理员权限。";
        case Step::Unprotected: return L"管理员自启需要由安装器保护的程序目录。此目录可使用普通自启。";
        case Step::UnmanagedTask: return L"已存在同名计划任务。请在 Windows 任务计划程序中管理该任务。";
        case Step::ComInitialization: message = L"无法初始化任务计划程序的 COM 安全设置。"; break;
        case Step::Scheduler: message = L"无法连接 Windows 任务计划程序。"; break;
        case Step::ReadTask: message = L"无法读取 PopKiller 的管理员自启任务。"; break;
        case Step::TaskAccount: message = L"无法为管理员自启任务绑定当前登录账户。"; break;
        case Step::TaskDefinition: message = L"无法建立 PopKiller 的管理员自启任务定义。"; break;
        case Step::RegisterTask: message = L"Windows 任务计划程序未能注册 PopKiller 的管理员自启任务。"; break;
        case Step::NativeRegistration:
            if (result.nativeStage == NativeStage::Exit)
                message = L"管理员自启任务注册命令（schtasks.exe）执行失败。";
            else
                message = std::wstring(L"COM 注册失败（0x80004005）。失败阶段为") +
                    NativeStageName(result.nativeStage) + L"。";
            break;
        case Step::RegisterWarning: message = L"任务计划程序未能确认管理员自启任务可以正常运行。"; break;
        case Step::VerifyTask: message = L"无法确认管理员自启任务的权限或启动配置。"; break;
        case Step::TaskPermissions: message = L"无法确认管理员自启任务的访问权限。"; break;
        case Step::RemoveTask: message = L"无法删除 PopKiller 的管理员自启任务。"; break;
        case Step::ReadRun: message = L"无法读取注册表中的普通自启设置。"; break;
        case Step::WriteRun: message = L"无法写入注册表中的普通自启设置。"; break;
        case Step::RemoveRun: message = L"无法移除注册表中的普通自启项。"; break;
        case Step::UserIdentity: message = L"无法识别当前登录账户。"; break;
        case Step::Launch: message = L"无法启动管理员自启设置助手。"; break;
        case Step::Wait:
            message = result.code == WAIT_TIMEOUT ? L"管理员自启设置助手响应超时。" : L"等待管理员自启设置助手时出错。";
            break;
        case Step::ReadExit: message = L"无法读取管理员自启设置助手的执行结果。"; break;
        case Step::ConfirmMode: message = L"无法确认新的开机自启设置已生效。"; break;
        default: message = L"管理员自启设置助手异常退出。"; break;
        }
        if (result.code) {
            wchar_t code[16]{};
            ::swprintf_s(code, L"0x%08lX", result.code);
            message += L" 错误码 ";
            message += code;
        }
        if (result.code == static_cast<DWORD>(E_FAIL) && (result.step == Step::RegisterTask ||
            (result.step == Step::NativeRegistration && result.nativeStage == NativeStage::Exit)))
            message += L"。360 安全卫士可能拦截创建计划任务，请查看安全软件中同一时间的拦截记录。";
        return message;
    }

    struct Change
    {
        StartupMode mode;
        Result result;
    };

    inline Result ConfirmMode(StartupMode desired)
    {
        Result taskStatus;
        auto current = Mode(&taskStatus);
        if (!taskStatus) return taskStatus;
        bool hasRunValue{};
        auto status = ReadRunValue(hasRunValue);
        if (status != ERROR_SUCCESS) return { Step::ReadRun, static_cast<DWORD>(status) };
        if (current == desired && hasRunValue == (desired == StartupMode::Normal)) return {};
        return { Step::ConfirmMode };
    }

    inline Change SetMode(StartupMode desired, HWND owner)
    {
        Result result;
        auto previous = Mode(&result);
        if (result && previous != desired) {
            if (previous == StartupMode::Administrator || desired == StartupMode::Administrator) {
                bool started{};
                result = ConfigureElevated(desired, owner, started);
                if (started && (result || result.step == Step::ReadExit || result.step == Step::Wait)) {
                    auto confirmed = ConfirmMode(desired);
                    if (result || confirmed) result = confirmed;
                }
            } else {
                auto normal = desired == StartupMode::Normal;
                auto status = normal ? EnableAutoStart() : DisableAutoStart();
                if (status != ERROR_SUCCESS)
                    result = { normal ? Step::WriteRun : Step::RemoveRun, static_cast<DWORD>(status) };
                else
                    result = ConfirmMode(desired);
            }
        }
        // shortcut: 失败原因只回给 UI 弹窗，未写诊断日志（fork 的 ExceptionLog 未合并），排查时需要再加
        return { result ? desired : previous, result };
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
        Result taskStatus;
        if (Mode(&taskStatus) == StartupMode::Normal && taskStatus) EnableAutoStart();
    }
}
