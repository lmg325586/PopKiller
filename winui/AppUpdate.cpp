#include "pch.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "AppUpdate.h"
#include "ReleaseDownload.h"
#include "VersionInfo.h"
#include <future>
#include <iterator>
#include <thread>

namespace AppUpdate
{
    namespace
    {
        constexpr Version Current{ POPKILLER_VERSION_NUMBER };

        std::wstring Wide(std::string const& value) { return { value.begin(), value.end() }; }

        std::wstring CacheRoot()
        {
            if (IsProcessElevated()) {
                auto program = InstallLayout::InstalledProgram();
                if (!InstallLayout::ProtectedLayout() || !InstallLayout::SecureProgram(program)) return {};
                return program + L"\\Updates";
            }
            wchar_t local[MAX_PATH]{};
            if (FAILED(::SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, local)))
                return {};
            return std::wstring(local) + L"\\PopKiller\\Updates";
        }

        bool EnsureDirectory(std::wstring const& path)
        {
            if (!::CreateDirectoryW(path.c_str(), nullptr) && ::GetLastError() != ERROR_ALREADY_EXISTS)
                return false;
            DWORD attributes = ::GetFileAttributesW(path.c_str());
            return attributes != INVALID_FILE_ATTRIBUTES &&
                (attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) == FILE_ATTRIBUTE_DIRECTORY;
        }

        std::wstring NewStage()
        {
            auto root = CacheRoot();
            if (root.empty() || !EnsureDirectory(Directory(root)) || !EnsureDirectory(root)) return {};
            if (IsProcessElevated() && !InstallLayout::SetAcl(root, true)) return {};
            GUID id{};
            wchar_t name[40]{};
            if (FAILED(::CoCreateGuid(&id)) || !::StringFromGUID2(id, name, static_cast<int>(std::size(name)))) return {};
            auto stage = root + L"\\" + name;
            if (!::CreateDirectoryW(stage.c_str(), nullptr)) return {};
            if (IsProcessElevated() && !InstallLayout::SetAcl(stage, true)) {
                ::RemoveDirectoryW(stage.c_str());
                return {};
            }
            return stage;
        }

        void RemoveOldStages()
        {
            auto root = CacheRoot();
            if (root.empty()) return;
            for (auto const& path : { Directory(root), root })
            {
                DWORD attributes = ::GetFileAttributesW(path.c_str());
                if (attributes == INVALID_FILE_ATTRIBUTES ||
                    (attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) != FILE_ATTRIBUTE_DIRECTORY)
                    return;
            }
            WIN32_FIND_DATAW entry{};
            HANDLE search = ::FindFirstFileW((root + L"\\{????????" L"-????" L"-????" L"-????" L"-????????????}").c_str(), &entry);
            if (search == INVALID_HANDLE_VALUE) return;
            auto now = Now();
            do
            {
                auto time = ((uint64_t{entry.ftLastWriteTime.dwHighDateTime} << 32) |
                    entry.ftLastWriteTime.dwLowDateTime) / 10'000'000;
                if ((entry.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) ==
                    FILE_ATTRIBUTE_DIRECTORY && time <= now && now - time >= CheckInterval)
                    DiscardStage(root + L"\\" + entry.cFileName);
            } while (::FindNextFileW(search, &entry));
            ::FindClose(search);
        }

        bool StartHelper(std::wstring const& stage, Release const& release, bool inTray)
        {
            if (IsProcessElevated() && (!InstallLayout::SafeParents(stage) ||
                !InstallLayout::SecureObject(stage, InstallLayout::WriteRights))) return false;
            auto source = Directory(GetSelfPath()) + L"\\" + HelperName;
            auto helper = stage + L"\\" + HelperName;
            if (!::CopyFileW(source.c_str(), helper.c_str(), TRUE)) return false;

            SECURITY_ATTRIBUTES security{ sizeof(security), nullptr, TRUE };
            Handle ready(::CreateEventW(&security, TRUE, FALSE, nullptr));
            Handle start(::CreateEventW(&security, TRUE, FALSE, nullptr));
            HANDLE parentRaw{};
            if (!ready || !start || !::DuplicateHandle(::GetCurrentProcess(), ::GetCurrentProcess(),
                ::GetCurrentProcess(), &parentRaw, PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, TRUE, 0))
                return false;
            Handle parent(parentRaw);
            HANDLE handles[]{ parent.get(), ready.get(), start.get() };

            SIZE_T bytes{};
            ::InitializeProcThreadAttributeList(nullptr, 1, 0, &bytes);
            if (!bytes) return false;
            auto freeMemory = [](void* value) { ::HeapFree(::GetProcessHeap(), 0, value); };
            std::unique_ptr<void, decltype(freeMemory)> storage(::HeapAlloc(::GetProcessHeap(), 0, bytes), freeMemory);
            auto list = static_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.get());
            if (!list || !::InitializeProcThreadAttributeList(list, 1, 0, &bytes)) return false;
            auto deleteList = [](LPPROC_THREAD_ATTRIBUTE_LIST value) { ::DeleteProcThreadAttributeList(value); };
            std::unique_ptr<std::remove_pointer_t<LPPROC_THREAD_ATTRIBUTE_LIST>, decltype(deleteList)> attributes(list, deleteList);
            if (!::UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                handles, sizeof(handles), nullptr, nullptr)) return false;

            auto command = L"\"" + helper + L"\"";
            for (auto handle : handles) command += L" " + std::to_wstring(reinterpret_cast<ULONG_PTR>(handle));
            command += L" " + Wide(release.version) + L" " + std::to_wstring(release.size) + L" " + Wide(release.digest);
            command += inTray ? L" tray" : L" window";
            STARTUPINFOEXW startup{};
            startup.StartupInfo.cb = sizeof(startup);
            startup.lpAttributeList = list;
            PROCESS_INFORMATION process{};
            if (!::CreateProcessW(helper.c_str(), command.data(), nullptr, nullptr, TRUE, EXTENDED_STARTUPINFO_PRESENT,
                nullptr, stage.c_str(), &startup.StartupInfo, &process)) return false;
            Handle child(process.hProcess);
            Handle thread(process.hThread);
            HANDLE wait[]{ ready.get(), child.get() };
            return ::WaitForMultipleObjects(static_cast<DWORD>(std::size(wait)), wait, FALSE, 2000) == WAIT_OBJECT_0 &&
                ::SetEvent(start.get());
        }

        template<typename Task>
        auto RunInBackground(Task task)
        {
            std::packaged_task<typename std::invoke_result<Task>::type()> work(std::move(task));
            auto result = work.get_future();
            std::thread(std::move(work)).detach();
            return result;
        }

        template<typename T>
        bool Ready(std::future<T>& task)
        {
            return task.valid() && task.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
        }

        struct State
        {
            bool installed{};
            bool automatic{};
            bool manualUpdate{};
            bool pendingInstall{};
            bool launched{};
            uint64_t lastCheck{};
            uint64_t limitedUntil{};
            ULONGLONG notifyAfter{};
            std::optional<Release> available;
            std::wstring status = L"等待检查更新。";
            std::wstring result;
            std::wstring stage;
            std::wstring notified;
            std::wstring attempted;
            std::future<CheckResult> check;
            std::future<std::wstring> download;

            bool Busy() const { return check.valid() || download.valid() || launched; }
            bool CanInstall() const { return installed && available && available->CanVerify(); }

            void Check()
            {
                if (Busy() || pendingInstall || Now() < limitedUntil) return;
                lastCheck = Now();
                WriteNumber(L"LastCheck", lastCheck);
                try
                {
                    check = RunInBackground([] { return QueryReleases(Current); });
                    status = L"正在检查更新…";
                }
                catch (...) { status = L"无法启动更新检查，请重试。"; }
            }

            void Download(bool manual)
            {
                auto version = Wide(available->version);
                if (pendingInstall)
                {
                    manualUpdate = manual;
                    status = L"安装包已校验，正在准备安装…";
                    return;
                }
                attempted = version;
                stage = NewStage();
                if (stage.empty())
                {
                    status = L"无法创建本地更新缓存，请检查目录权限。";
                    return;
                }
                try
                {
                    download = RunInBackground([release = *available, path = stage + L"\\" + PackageName] {
                        return DownloadPackage(release, path);
                    });
                    manualUpdate = manual;
                    status = L"正在下载并校验 PopKiller " + version + L"…";
                    result.clear();
                    WriteString(L"Result", L"");
                }
                catch (...)
                {
                    DiscardStage(stage);
                    stage.clear();
                    status = L"无法启动安装包下载，请重试。";
                }
            }

            void FinishCheck()
            {
                CheckResult reply;
                try { reply = check.get(); }
                catch (...) { reply.error = L"更新检查失败，请重试。"; }
                limitedUntil = reply.retryUntil;
                if (!reply.error.empty())
                {
                    status = std::move(reply.error);
                    // An unsuccessful check must not authorize a previously discovered release.
                    available.reset();
                    return;
                }
                available = std::move(reply.release);
                attempted.clear();
                if (!available) status = L"当前已是最新版。";
                else
                {
                    status = L"发现新版本 " + Wide(available->version) + L"。";
                    if (!available->CanVerify()) status += L"安装包缺少有效的校验信息，可查看发布页。";
                }
            }
        };

        State& GetState()
        {
            static State state;
            return state;
        }
    }

    void Start()
    {
        auto& state = GetState();
        state.installed = IsInstalledExecutable(GetSelfPath(), InstalledExecutable());
        state.automatic = state.installed && ReadNumber(L"Automatic") == 1;
        state.lastCheck = ReadNumber(L"LastCheck");
        auto now = Now();
        if (state.lastCheck && state.lastCheck <= now && now - state.lastCheck < CheckInterval)
            state.status = L"每天自动检查，也可立即手动检查。";
        state.result = ReadString(HKEY_CURRENT_USER, RegistryKey, L"Result");
        RemoveOldStages();
    }

    bool InstallationInProgress() { return Installing(); }

    bool Tick(bool inTray, std::function<bool(std::wstring const&)> const& notify)
    {
        auto& state = GetState();
        if (Ready(state.check)) state.FinishCheck();
        if (state.available && ::GetTickCount64() >= state.notifyAfter)
        {
            auto version = Wide(state.available->version);
            auto key = L"Notified-" + version;
            if (state.notified != version)
            {
                if (ReadNumber(key.c_str()) != 0) state.notified = version;
                else if (notify(version))
                {
                    state.notified = version;
                    WriteNumber(key.c_str(), 1);
                }
                else state.notifyAfter = ::GetTickCount64() + 60'000;
            }
        }

        if (Ready(state.download))
        {
            std::wstring error;
            try { error = state.download.get(); }
            catch (...) { error = L"安装包下载失败，请重试。"; }
            if (error.empty())
            {
                state.pendingInstall = true;
                state.status = state.automatic ? L"安装包已校验，隐藏到托盘后将安装。" :
                    L"安装包已校验，可点击「立即更新」安装。";
            }
            else
            {
                state.status = std::move(error);
                DiscardStage(state.stage);
                state.stage.clear();
            }
        }
        if (state.pendingInstall && (state.manualUpdate || (state.automatic && inTray)))
        {
            state.pendingInstall = false;
            if (StartHelper(state.stage, *state.available, inTray))
            {
                state.launched = true;
                return true;
            }
            DiscardStage(state.stage);
            state.stage.clear();
            state.status = L"无法启动更新助手，请重试或打开发布页下载安装。";
        }
        if (state.Busy()) return false;

        auto now = Now();
        if ((!state.lastCheck || state.lastCheck > now || now - state.lastCheck >= CheckInterval) && now >= state.limitedUntil)
        {
            CheckNow();
            return false;
        }
        if (state.pendingInstall) return false;
        if (state.automatic && inTray && state.CanInstall())
        {
            auto version = Wide(state.available->version);
            if (state.attempted != version)
            {
                auto previous = ReadString(HKEY_CURRENT_USER, RegistryKey, L"AttemptVersion");
                auto retry = ReadNumber(L"RetryInstallAfter");
                if (version != previous || (retry != UINT64_MAX && now >= retry))
                    state.Download(false);
                else state.attempted = version;
            }
        }
        return false;
    }

    void CheckNow()
    {
        auto& state = GetState();
        if (state.pendingInstall)
        {
            DiscardStage(state.stage);
            state.stage.clear();
            state.pendingInstall = false;
        }
        state.Check();
    }

    void UpdateNow()
    {
        auto& state = GetState();
        if (state.Busy() || !state.available) return;
        if (state.CanInstall()) state.Download(true);
        else OpenReleasePage();
    }

    void OpenReleasePage()
    {
        auto& state = GetState();
        auto url = state.available ? state.available->TagPage() : std::wstring(ReleasesPage);
        if (reinterpret_cast<INT_PTR>(::ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) <= 32)
            state.status = L"无法打开浏览器，请访问项目的 GitHub Releases 页面。";
    }

    void SetAutomatic(bool enabled)
    {
        auto& state = GetState();
        if (!state.installed) return;
        if (!WriteNumber(L"Automatic", enabled ? 1 : 0))
        {
            state.status = L"无法保存自动更新设置。";
            return;
        }
        state.automatic = enabled;
        if (!enabled && state.pendingInstall && !state.manualUpdate)
            state.status = L"安装包已校验，可点击「立即更新」安装。";
    }

    View GetView()
    {
        auto const& state = GetState();
        return { std::wstring(APP_VERSION_STRING), state.status, state.result,
            state.CanInstall() || (state.installed && !state.available) ? L"立即更新" : L"打开发布页",
            state.installed, state.automatic,
            !state.Busy() && Now() >= state.limitedUntil,
            !state.Busy() && state.available.has_value() };
    }
}
