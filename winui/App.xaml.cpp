#include "pch.h"
#include "App.xaml.h"
#include "AppUpdate.h"
#include "MainWindow.xaml.h"
#include "TrayIcon.h"
#include "PopupBlocker.h"
#include "AutoStart.h"
#include "AppTheme.h"
#include "CrashpadReport.h"
#include <winrt/Microsoft.Windows.AppLifecycle.h>
#include <winrt/Microsoft.Windows.AppNotifications.h>
#include <shellapi.h>
#include <sstream>

using namespace winrt;
using namespace Microsoft::UI::Xaml;
using namespace winrt::Microsoft::Windows::AppLifecycle;
using namespace winrt::Microsoft::Windows::AppNotifications;

namespace
{
    constexpr ULONG_PTR kToastCopyData = 0x504B544F;

    // 百分号解码（%xx，按 UTF-8）：通知/协议里的参数可能被编码（如空格→%20）。
    // 对未编码字符串为无操作；'+' 不转空格（exe 名可能含 '+'）。
    std::wstring UrlDecode(std::wstring const& s)
    {
        auto hexv = [](wchar_t c) -> int {
            if (c >= L'0' && c <= L'9') return c - L'0';
            if (c >= L'a' && c <= L'f') return c - L'a' + 10;
            if (c >= L'A' && c <= L'F') return c - L'A' + 10;
            return -1;
            };
        std::string bytes;
        bytes.reserve(s.size());
        for (size_t i = 0; i < s.size(); ++i) {
            wchar_t c = s[i];
            if (c == L'%' && i + 2 < s.size()) {
                int hi = hexv(s[i + 1]), lo = hexv(s[i + 2]);
                if (hi >= 0 && lo >= 0) { bytes.push_back(static_cast<char>((hi << 4) | lo)); i += 2; continue; }
            }
            if (c < 0x80) { bytes.push_back(static_cast<char>(c)); }
            else {
                char buf[8]{};
                int n = ::WideCharToMultiByte(CP_UTF8, 0, &c, 1, buf, sizeof(buf), nullptr, nullptr);
                if (n > 0) bytes.append(buf, n);
            }
        }
        return PopupBlocker::Utf8ToWString(bytes);
    }

    void RegisterToastProtocol()
    {
        std::wstring exePath = GetSelfPath();
        if (exePath.empty()) return;
        std::wstring cmd = L"\"" + exePath + L"\" \"%1\"";
        const wchar_t* protoName = L"URL:PopKiller Protocol";

        HKEY root{};
        if (::RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Classes\\popkiller",
            0, nullptr, 0, KEY_WRITE, nullptr, &root, nullptr) != ERROR_SUCCESS) return;

        ::RegSetKeyValueW(root, nullptr, nullptr, REG_SZ, protoName,
            static_cast<DWORD>((wcslen(protoName) + 1) * sizeof(wchar_t)));
        ::RegSetKeyValueW(root, nullptr, L"URL Protocol", REG_SZ, L"", sizeof(wchar_t));

        HKEY cmdKey{};
        if (::RegCreateKeyExW(root, L"shell\\open\\command", 0, nullptr, 0, KEY_WRITE,
            nullptr, &cmdKey, nullptr) == ERROR_SUCCESS)
        {
            ::RegSetKeyValueW(cmdKey, nullptr, nullptr, REG_SZ, cmd.c_str(),
                static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t)));
            ::RegCloseKey(cmdKey);
        }
        ::RegCloseKey(root);
    }

    void ActivateFirstInstance(std::wstring const* toastPayload = nullptr, bool bringToFront = true)
    {
        std::wstring self = GetSelfPath();
        auto pos = self.find_last_of(L"\\/");
        if (pos != std::wstring::npos) self = self.substr(pos + 1);

        DWORD selfPid = ::GetCurrentProcessId();
        struct Ctx { std::wstring const* self; DWORD selfPid; HWND found; };
        Ctx ctx{ &self, selfPid, nullptr };

        ::EnumWindows([](HWND hwnd, LPARAM lp) -> BOOL {
            Ctx& c = *reinterpret_cast<Ctx*>(lp);
            DWORD pid{};
            ::GetWindowThreadProcessId(hwnd, &pid);
            if (pid == 0 || pid == c.selfPid) return TRUE;
            HANDLE h = ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
            if (!h) return TRUE;
            WCHAR p[MAX_PATH]{};
            DWORD sz = MAX_PATH;
            bool same = false;
            if (::QueryFullProcessImageNameW(h, 0, p, &sz)) {
                std::wstring ep(p);
                auto pos2 = ep.find_last_of(L"\\/");
                if (pos2 != std::wstring::npos) ep = ep.substr(pos2 + 1);
                same = ::_wcsicmp(ep.c_str(), c.self->c_str()) == 0;
            }
            ::CloseHandle(h);
            if (same) { c.found = hwnd; return FALSE; }
            return TRUE;
            }, reinterpret_cast<LPARAM>(&ctx));

        if (!ctx.found) return;

        if (toastPayload) {
            if (bringToFront) {
                ::PostMessageW(ctx.found, TrayIcon::WM_TRAYICON, 0, WM_LBUTTONDBLCLK);
            }

            COPYDATASTRUCT cds{};
            cds.dwData = kToastCopyData;
            cds.cbData = static_cast<DWORD>((toastPayload->size() + 1) * sizeof(wchar_t));
            cds.lpData = const_cast<wchar_t*>(toastPayload->c_str());
            ::SendMessageW(ctx.found, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&cds));
        }
        else {
            ::PostMessageW(ctx.found, TrayIcon::WM_TRAYICON, 0, WM_LBUTTONDBLCLK);
        }

        if (!bringToFront) return;

        ::Sleep(200);

        if (::IsIconic(ctx.found)) {
            ::ShowWindow(ctx.found, SW_RESTORE);
        }

        HWND fg = ::GetForegroundWindow();
        DWORD fgThread = fg ? ::GetWindowThreadProcessId(fg, nullptr) : 0;
        DWORD cur = ::GetCurrentThreadId();
        if (fgThread && fgThread != cur) {
            ::AttachThreadInput(cur, fgThread, TRUE);
            ::BringWindowToTop(ctx.found);
            ::SetForegroundWindow(ctx.found);
            ::AttachThreadInput(cur, fgThread, FALSE);
        }
        else {
            ::SetForegroundWindow(ctx.found);
        }
        ::FlashWindow(ctx.found, FALSE);
    }
}

namespace winrt::winui::implementation
{
    App::App()
    {
        CrashpadReport::Init();

        DarkMode::Init();

        UnhandledException([](IInspectable const&, UnhandledExceptionEventArgs const& e)
            {
                auto message = e.Message();
#if defined _DEBUG && !defined DISABLE_XAML_GENERATED_BREAK_ON_UNHANDLED_EXCEPTION
                if (IsDebuggerPresent()) __debugbreak();
#endif
                e.Handled(true);   // 阻止 XAML 再次抛出/递归
                // 记录转储与日志后结束进程：不再停留在未响应状态
                CrashpadReport::ReportFatal(message.empty() ? L"XAML 未处理异常" : std::wstring(message));
            });
    }

    void App::OnLaunched([[maybe_unused]] LaunchActivatedEventArgs const& e)
    {
        // 更新助手正在安装：让出位置，装完后由助手重新拉起
        if (AppUpdate::InstallationInProgress())
        {
            Exit();
            return;
        }

        std::wstring action, exeParam;
        int argc = 0;
        LPWSTR* argv = ::CommandLineToArgvW(::GetCommandLineW(), &argc);
        if (argv) {
            for (int i = 1; i < argc; ++i) {
                std::wstring arg = argv[i];
                if (arg.find(L"popkiller://") == 0) {
                    auto q = arg.find(L'?');
                    if (q == std::wstring::npos) continue;
                    arg = arg.substr(q + 1);
                }
                else if (arg.find(L"action=") != 0) continue;

                std::wstringstream ss(arg);
                std::wstring item;
                while (std::getline(ss, item, L'&')) {
                    auto eq = item.find(L'=');
                    if (eq == std::wstring::npos) continue;
                    std::wstring key = item.substr(0, eq);
                    std::wstring val = item.substr(eq + 1);
                    if (key == L"action") action = UrlDecode(val);
                    else if (key == L"exe") exeParam = UrlDecode(val);
                }
            }
            ::LocalFree(argv);
        }
        bool isToastActivation = !action.empty();

        m_keyInstance = AppInstance::FindOrRegisterForKey(L"PopKiller_Main");
        if (!m_keyInstance.IsCurrent())
        {
            if (isToastActivation) {
                std::wstring payload = action + L"|" + exeParam;
                ActivateFirstInstance(&payload, action == L"log" || action == L"update");
            }
            else {
                ActivateFirstInstance();
            }
            Exit();
            return;
        }

        // 数据目录必须可用：受保护安装时为 %LOCALAPPDATA%\PopKiller\data，并在此处完成旧数据迁移
        if (!UserData::Initialize()) { Exit(); return; }

        AutoStart::SyncPath();

        RegisterToastProtocol();

        bool isAutoStart = std::wstring(::GetCommandLineW()).find(L"--autostart") != std::wstring::npos;

        window = make<MainWindow>();

        // 注册 Windows 通知激活：unpackaged 应用必须显式 Register，
        // 并订阅运行中点击通知的 NotificationInvoked。
        //
        // 注意：self-contained + unpackaged 下 AppSDK 2.x 存在已知缺陷
        // （Register() 因缺少 Microsoft.WindowsAppRuntime.Insights.Resource.dll
        //   抛 0x8007007E / wil::ResultException，见 WindowsAppSDK #6774）。
        // 这里按 best-effort 处理：失败不阻断启动，仅失去"按钮点击激活"，
        // Toast 本身仍能正常显示；待 AppSDK 修复或改用非 self-contained 后可恢复。
        try
        {
            AppNotificationManager::Default().NotificationInvoked({ this, &App::OnNotificationInvoked });
            AppNotificationManager::Default().Register();

            // 应用未运行时由通知启动：激活参数从 AppInstance 获取
            if (auto activated = AppInstance::GetCurrent().GetActivatedEventArgs();
                activated.Kind() == ExtendedActivationKind::AppNotification)
            {
                if (auto nargs = activated.Data().try_as<AppNotificationActivatedEventArgs>())
                    HandleNotification(nargs);
            }
        }
        catch (...)
        {
            // 失败不阻断启动，仅失去按钮点击激活；Toast 显示不受影响。
            OutputDebugStringW(L"[PopKiller] 通知激活注册失败，已忽略\n");
        }

        if (isToastActivation) {
            std::wstring a = action, x = exeParam;
            window.DispatcherQueue().TryEnqueue([a, x]() {
                if (a == L"log" || a == L"update") {
                    if (auto w = winrt::winui::implementation::App::window) {
                        if (auto mw = w.try_as<winui::MainWindow>()) {
                            winrt::get_self<winrt::winui::implementation::MainWindow>(mw)
                                ->NavigateToTag(a == L"log" ? L"BlockLog" : L"Settings");
                        }
                    }
                }
                else if (a == L"whitelist" && !x.empty()) {
                    PopupBlocker::AddWhitelistExe(x);
                }
                });
        }

        if (isAutoStart)
        {
            TrayIcon::HideToTray();
        }
        else
        {
            window.Activate();
        }
    }

    void App::OnNotificationInvoked(AppNotificationManager const&, AppNotificationActivatedEventArgs const& args)
    {
        HandleNotification(args);
    }

    void App::HandleNotification(AppNotificationActivatedEventArgs const& args)
    {
        auto input = args.Arguments();
        std::wstring action = input.HasKey(L"action") ? UrlDecode(std::wstring(input.Lookup(L"action"))) : std::wstring{};
        std::wstring exe = input.HasKey(L"exe") ? UrlDecode(std::wstring(input.Lookup(L"exe"))) : std::wstring{};
        if (action.empty()) return;

        if (!App::window) return;
        App::window.DispatcherQueue().TryEnqueue([action, exe]()
            {
                auto w = winrt::winui::implementation::App::window;
                if (!w) return;

                // 应用在托盘时窗口被 SW_HIDE、内容区已被清空；只 Activate 不会把窗口显示出来，
                // 而选中项本来就是日志页时也不会触发 SelectionChanged，内容区会一直空白。
                // 先走托盘还原：显示窗口、移除托盘图标、恢复背景并强制重建当前页。
                if (TrayIcon::Visible)
                {
                    TrayIcon::Restore();
                }

                w.Activate();

                if (action == L"log")
                {
                    if (auto mw = w.try_as<winrt::winui::MainWindow>())
                    {
                        winrt::get_self<winrt::winui::implementation::MainWindow>(mw)
                            ->NavigateToTag(L"BlockLog");
                    }
                }
                else if (action == L"whitelist" && !exe.empty())
                {
                    PopupBlocker::AddWhitelistExe(exe);
                }
            });
    }
}