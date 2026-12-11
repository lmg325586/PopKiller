#include <windows.h>
#include <shellapi.h>
#include <objbase.h>
#include "../winui/UpdateFiles.h"
#include "../winui/AutoStart.h"

using namespace AppUpdate;

namespace
{
    struct Request
    {
        HANDLE parent{};
        HANDLE ready{};
        HANDLE start{};
        std::wstring version;
        Version number{};
        uint64_t size{};
        std::string digest;
        bool tray{};
    };

    std::optional<Request> ReadRequest()
    {
        int count{};
        std::unique_ptr<wchar_t*, decltype(&::LocalFree)> args(
            ::CommandLineToArgvW(::GetCommandLineW(), &count), ::LocalFree);
        if (!args || count != 8) return {};
        auto values = args.get();
        for (int index : { 1, 2, 3, 5 })
        {
            std::wstring_view value(values[index]);
            if (value.empty() || value.size() > 18 || value.find_first_not_of(L"0123456789") != value.npos)
                return {};
        }
        std::wstring version(values[4]), hash(values[6]), mode(values[7]);
        if (version.find_first_not_of(L"0123456789.") != version.npos ||
            hash.find_first_not_of(L"0123456789abcdef") != hash.npos ||
            (mode != L"tray" && mode != L"window")) return {};
        auto narrow = [](std::wstring const& wide) {
            std::string text;
            text.reserve(wide.size());
            for (wchar_t c : wide) text.push_back(static_cast<char>(c));
            return text;
        };
        auto parsed = ParseVersion(narrow(version));
        auto digest = narrow(hash);
        auto size = std::stoull(values[5]);
        if (!parsed || !ValidDigest(digest) || !size || size > MaxInstallerSize) return {};
        return Request{ reinterpret_cast<HANDLE>(std::stoull(values[1])),
            reinterpret_cast<HANDLE>(std::stoull(values[2])),
            reinterpret_cast<HANDLE>(std::stoull(values[3])),
            std::move(version), *parsed, size, std::move(digest), mode == L"tray" };
    }

    std::wstring ParentPath(HANDLE process)
    {
        std::wstring path(32768, L'\0');
        DWORD size = static_cast<DWORD>(path.size());
        if (!::QueryFullProcessImageNameW(process, 0, path.data(), &size)) return {};
        path.resize(size);
        return path;
    }

    std::wstring Apply(Request const& request, std::wstring const& stage, std::wstring const& target)
    {
        auto current = FileVersion(target);
        if (!IsInstalledExecutable(target, InstalledExecutable()) || !current || *current >= request.number)
            return L"当前安装已变更，更新已取消。";

        auto package = stage + L"\\" + PackageName;
        // Hold the verified file and its directory against replacement through the elevation handoff.
        auto directory = ::CreateFileW(stage.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE,
            nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (directory == INVALID_HANDLE_VALUE) return L"无法锁定更新缓存，请重试。";
        Handle pinnedDirectory(directory);
        auto locked = OpenFile(package, GENERIC_READ, FILE_SHARE_READ);
        if (!VerifyPackage(locked.get(), request.size, request.digest) || FileVersion(package) != request.number)
            return L"安装前校验失败，请重新下载安装包。";

        std::wstring parameters = L"/POPKILLERUPDATE /VERYSILENT /SP- /SUPPRESSMSGBOXES "
            L"/NORESTART /RESTARTEXITCODE=3010 /DIR=\"" + InstallLayout::Root() + L"\"";
        SHELLEXECUTEINFOW setup{};
        setup.cbSize = sizeof(setup);
        setup.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
        setup.lpVerb = L"runas";
        setup.lpFile = package.c_str();
        setup.lpParameters = parameters.c_str();
        setup.lpDirectory = stage.c_str();
        setup.nShow = SW_SHOWNORMAL;
        if (!::ShellExecuteExW(&setup))
        {
            DWORD error = ::GetLastError();
            if (error == ERROR_CANCELLED) return L"已取消管理员授权。可在设置中重试更新。";
            return L"无法启动安装程序（错误 " + std::to_wstring(error) + L"）。";
        }
        Handle installer(setup.hProcess);
        DWORD exitCode{};
        if (!installer || ::WaitForSingleObject(installer.get(), INFINITE) != WAIT_OBJECT_0 ||
            !::GetExitCodeProcess(installer.get(), &exitCode))
            return L"无法确认安装结果，请检查当前版本。";
        if (exitCode == 3010)
        {
            WriteNumber(L"RetryInstallAfter", UINT64_MAX);
            return L"更新需要重启 Windows 才能完成。请在方便时重启。";
        }
        if (exitCode == 8) return L"Windows 需要先重启。重启后可在设置中重新安装更新。";
        if (exitCode != 0)
            return L"安装失败（退出码 " + std::to_wstring(exitCode) + L"）。可在设置中重试。";
        if (FileVersion(target) != request.number)
            return L"安装结束后未能确认新版本。请检查安装目录。";
        return L"已更新到 PopKiller " + request.version + L"。";
    }

    void Relaunch(std::wstring const& target, bool tray)
    {
        auto command = L"\"" + target + L"\"" + (tray ? L" --autostart" : L"");
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION process{};
        if (::CreateProcessW(target.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr,
            Directory(target).c_str(), &startup, &process))
        {
            ::CloseHandle(process.hThread);
            ::CloseHandle(process.hProcess);
        }
    }

    int Run()
    {
        auto request = ReadRequest();
        if (!request) return 1;
        Handle parent(request->parent), ready(request->ready), start(request->start);
        auto target = InstalledExecutable();
        auto current = FileVersion(target);
        if (!IsInstalledExecutable(ParentPath(parent.get()), target) || !current || *current >= request->number)
            return 1;

        auto stage = Directory(GetSelfPath());
        auto com = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        if (FAILED(com)) return 1;
        Handle mutex(::CreateMutexW(nullptr, FALSE, UpdateMutex));
        if (!mutex || ::GetLastError() == ERROR_ALREADY_EXISTS || !::SetEvent(ready.get()) ||
            ::WaitForSingleObject(start.get(), 10'000) != WAIT_OBJECT_0)
        {
            ::CoUninitialize();
            return 1;
        }
        if (::WaitForSingleObject(parent.get(), 300'000) != WAIT_OBJECT_0)
        {
            WriteString(L"Result", L"等待 PopKiller 退出超时，可在设置中重试更新。");
            ::CoUninitialize();
            return 1;
        }

        WriteString(L"AttemptVersion", request->version);
        WriteNumber(L"RetryInstallAfter", Now() + CheckInterval);
        std::wstring result;
        try { result = Apply(*request, stage, target); }
        catch (...) { result = L"更新过程中发生错误，可在设置中重试。"; }
        WriteString(L"Result", result);
        DiscardStage(stage);
        mutex.reset();
        Relaunch(target, request->tray);
        ::CoUninitialize();
        return 0;
    }
}

namespace
{
    std::optional<int> RunStartupCommand()
    {
        int argc{};
        std::unique_ptr<wchar_t*, decltype(&::LocalFree)> argv(
            ::CommandLineToArgvW(::GetCommandLineW(), &argc), ::LocalFree);
        if (!argv || argc < 1) return 1;
        auto args = argv.get();
        auto root = InstallLayout::Root();
        auto program = InstallLayout::InstalledProgram();
        if (argc == 2 && wcscmp(args[1], L"--ordinary-autostart") == 0)
            return !program.empty() && InstallLayout::Equal(GetSelfPath(), program + L"\\PopKiller.Update.exe") &&
                AutoStart::EnableAutoStart(program + L"\\winui.exe") == ERROR_SUCCESS ? 0 : 1;
        if (argc == 2 && wcscmp(args[1], L"--remove-autostart") == 0)
            return IsProcessElevated() && InstallLayout::Equal(GetSelfPath(), program + L"\\PopKiller.Update.exe") &&
                AutoStart::RemoveInstalledTasks(program) ? 0 : 1;
        if (argc == 3 && wcscmp(args[1], L"--prepare-install") == 0)
            return InstallLayout::Prepare(args[2]);
        if (argc == 3 && wcscmp(args[1], L"--seal-install") == 0) {
            std::wstring directory(args[2]);
            auto files = directory + L"\\Program";
            return IsProcessElevated() && InstallLayout::SafeParents(files) &&
                InstallLayout::SecureObject(files, InstallLayout::WriteRights) &&
                InstallLayout::SealTree(files) && InstallLayout::SecureProgram(files) &&
                InstallLayout::SetAcl(directory + L"\\winui.exe", false) ? 0 : 1;
        }
        if (argc == 4 && wcscmp(args[1], L"--set-autostart") == 0) {
            std::wstring_view mode(args[2]);
            if (mode != L"0" && mode != L"1" && mode != L"2") return 1;
            auto result = AutoStart::ApplyElevated(static_cast<AutoStart::StartupMode>(mode[0] - L'0'), args[3]);
            return static_cast<int>(AutoStart::HelperExitCode(result));
        }
        return {};
    }
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int)
{
    try { if (auto command = RunStartupCommand()) return *command; return Run(); }
    catch (...) { return 1; }
}
