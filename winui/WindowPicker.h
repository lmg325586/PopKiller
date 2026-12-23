#pragma once
#include <windows.h>
#include <commctrl.h>
#include <functional>
#include <string>
#include <cstring>
#include "PopupBlocker.h"

#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "user32.lib")

// 选窗器：不再创建全屏覆盖窗口（会触发系统全屏应用检测，导致任务栏与勿扰模式来回切换），
// 改用低级鼠标/键盘钩子跟踪指针，仅用一个目标大小的置顶高亮框提示当前窗口。
// 点击模式：左键点选目标；拖动模式：按住按钮拖到目标后松开。右键或 ESC 取消。
namespace WindowPicker
{
    struct PickResult
    {
        std::wstring exe;
        std::wstring processPath;
        std::wstring title;
        std::wstring className;
        HWND hwnd{};
    };

    namespace detail
    {
        inline HWND FrameHwnd{};
        inline HWND CrossHwnd{};
        inline HWND TargetHwnd{};
        inline HWND PendingHwnd{};
        inline HHOOK MouseHook{};
        inline HHOOK KeyHook{};
        inline bool DragMode = false;   // 拖动模式：松开左键即选中
        inline bool CrossPainted = false;
        inline constexpr int kCrossSize = 40;   // 跟随光标的十字准星窗口边长（物理像素）
        inline std::function<void(PickResult)> OnPicked;

        inline void PaintFrame()
        {
            RECT rc{};
            ::GetClientRect(FrameHwnd, &rc);
            int w = rc.right, h = rc.bottom;
            if (w <= 0 || h <= 0) return;

            HDC dcScreen = ::GetDC(nullptr);
            HDC dcMem = ::CreateCompatibleDC(dcScreen);
            BITMAPINFO bi{};
            bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bi.bmiHeader.biWidth = w;
            bi.bmiHeader.biHeight = -h;
            bi.bmiHeader.biPlanes = 1;
            bi.bmiHeader.biBitCount = 32;
            bi.bmiHeader.biCompression = BI_RGB;
            void* bits = nullptr;
            HBITMAP bmp = ::CreateDIBSection(dcScreen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
            if (!bmp || !bits)
            {
                if (bmp) ::DeleteObject(bmp);
                ::DeleteDC(dcMem);
                ::ReleaseDC(nullptr, dcScreen);
                return;
            }
            HGDIOBJ old = ::SelectObject(dcMem, bmp);

            ::memset(bits, 0, static_cast<size_t>(w) * h * 4);
            DWORD* px = static_cast<DWORD*>(bits);
            const int t = 3;
            const DWORD blue = (255u << 24) | (215u << 16) | (120u << 8) | 0u;
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                    if (y < t || y >= h - t || x < t || x >= w - t)
                        px[y * w + x] = blue;

            RECT wr{};
            ::GetWindowRect(FrameHwnd, &wr);
            POINT dst{ wr.left, wr.top };
            SIZE size{ w, h };
            POINT src{ 0, 0 };
            BLENDFUNCTION bf{ AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
            ::UpdateLayeredWindow(FrameHwnd, dcScreen, &dst, &size, dcMem, &src, 0, &bf, ULW_ALPHA);

            ::SelectObject(dcMem, old);
            ::DeleteObject(bmp);
            ::DeleteDC(dcMem);
            ::ReleaseDC(nullptr, dcScreen);
        }

        inline void MoveFrame()
        {
            if (!TargetHwnd) { ::ShowWindow(FrameHwnd, SW_HIDE); return; }
            RECT r{};
            ::GetWindowRect(TargetHwnd, &r);
            ::SetWindowPos(FrameHwnd, HWND_TOPMOST,
                r.left - 3, r.top - 3,
                (r.right - r.left) + 6, (r.bottom - r.top) + 6,
                SWP_SHOWWINDOW | SWP_NOACTIVATE);
            PaintFrame();
        }

        inline void EnsureCross()
        {
            if (CrossHwnd) return;
            WNDCLASSW wc{};
            wc.lpfnWndProc = ::DefWindowProcW;
            wc.hInstance = ::GetModuleHandleW(nullptr);
            wc.lpszClassName = L"WinuiPickerCross";
            ::RegisterClassW(&wc);
            CrossHwnd = ::CreateWindowExW(
                WS_EX_TOOLWINDOW | WS_EX_TOPMOST |
                WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE,
                L"WinuiPickerCross", nullptr, WS_POPUP | WS_DISABLED,
                0, 0, kCrossSize, kCrossSize, nullptr, nullptr, wc.hInstance, nullptr);
        }

        inline void PaintCross()
        {
            const int s = kCrossSize, c = s / 2;
            HDC dcScreen = ::GetDC(nullptr);
            HDC dcMem = ::CreateCompatibleDC(dcScreen);
            BITMAPINFO bi{};
            bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bi.bmiHeader.biWidth = s;
            bi.bmiHeader.biHeight = -s;
            bi.bmiHeader.biPlanes = 1;
            bi.bmiHeader.biBitCount = 32;
            bi.bmiHeader.biCompression = BI_RGB;
            void* bits = nullptr;
            HBITMAP bmp = ::CreateDIBSection(dcScreen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
            if (!bmp || !bits)
            {
                if (bmp) ::DeleteObject(bmp);
                ::DeleteDC(dcMem);
                ::ReleaseDC(nullptr, dcScreen);
                return;
            }
            HGDIOBJ old = ::SelectObject(dcMem, bmp);

            ::memset(bits, 0, static_cast<size_t>(s) * s * 4);
            DWORD* px = static_cast<DWORD*>(bits);
            const DWORD accent = (255u << 24) | (215u << 16) | (120u << 8) | 0u;
            const DWORD outline = (200u << 24);   // 黑色描边，半透明（预乘 alpha，黑色 RGB 为 0）
            auto rect = [&](int x0, int y0, int x1, int y1, DWORD col)
            {
                for (int y = y0; y <= y1; ++y)
                    for (int x = x0; x <= x1; ++x)
                        if (x >= 0 && x < s && y >= 0 && y < s) px[y * s + x] = col;
            };
            // 先描边再画主体：十字中心留空，两横两竖各 4 段
            rect(c - 18, c - 2, c + 18, c + 2, outline);
            rect(c - 2, c - 18, c + 2, c + 18, outline);
            rect(c - 5, c - 4, c + 5, c + 4, 0);   // 清空中心区域
            rect(c - 4, c - 5, c + 4, c + 5, 0);
            rect(c - 17, c - 1, c - 5, c + 1, accent);
            rect(c + 5, c - 1, c + 17, c + 1, accent);
            rect(c - 1, c - 17, c + 1, c - 5, accent);
            rect(c - 1, c + 5, c + 1, c + 17, accent);

            RECT wr{};
            ::GetWindowRect(CrossHwnd, &wr);
            POINT dst{ wr.left, wr.top };
            SIZE size{ s, s };
            POINT src{ 0, 0 };
            BLENDFUNCTION bf{ AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
            ::UpdateLayeredWindow(CrossHwnd, dcScreen, &dst, &size, dcMem, &src, 0, &bf, ULW_ALPHA);

            ::SelectObject(dcMem, old);
            ::DeleteObject(bmp);
            ::DeleteDC(dcMem);
            ::ReleaseDC(nullptr, dcScreen);
        }

        inline void MoveCross(POINT pt)
        {
            if (!CrossHwnd) return;
            ::SetWindowPos(CrossHwnd, HWND_TOPMOST,
                pt.x - kCrossSize / 2, pt.y - kCrossSize / 2, kCrossSize, kCrossSize,
                SWP_NOACTIVATE | SWP_SHOWWINDOW);
            if (!CrossPainted) { PaintCross(); CrossPainted = true; }
        }

        inline void DeliverPending()
        {
            HWND t = PendingHwnd;
            PendingHwnd = nullptr;
            if (!t || !OnPicked) return;

            PickResult r;
            r.exe = PopupBlocker::detail::GetProcessName(t);
            r.processPath = PopupBlocker::detail::GetProcessPath(t);
            r.title = PopupBlocker::detail::GetTitle(t);
            r.className = PopupBlocker::detail::GetClass(t);
            r.hwnd = t;
            auto cb = OnPicked;
            cb(r);
        }

        inline LRESULT CALLBACK FrameProc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
        {
            if (msg == WM_APP + 1) { DeliverPending(); return 0; }
            return ::DefWindowProcW(h, msg, wp, lp);
        }

        inline void EnsureFrame()
        {
            if (FrameHwnd) return;
            WNDCLASSW wc{};
            wc.lpfnWndProc = FrameProc;
            wc.hInstance = ::GetModuleHandleW(nullptr);
            wc.lpszClassName = L"WinuiPickerFrame";
            ::RegisterClassW(&wc);
            FrameHwnd = ::CreateWindowExW(
                WS_EX_TOOLWINDOW | WS_EX_TOPMOST |
                WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE,
                L"WinuiPickerFrame", nullptr, WS_POPUP | WS_DISABLED,
                0, 0, 0, 0, nullptr, nullptr, wc.hInstance, nullptr);
        }

        // 结束选取：在钩子回调里只做摘钩/隐藏高亮，结果经 WM_APP+1 投递回消息循环再回调，
        // 避免在低级钩子回调中直接操作 XAML。
        inline void Finish(bool commit)
        {
            HWND t = commit ? TargetHwnd : nullptr;
            TargetHwnd = nullptr;
            DragMode = false;
            if (MouseHook) { ::UnhookWindowsHookEx(MouseHook); MouseHook = nullptr; }
            if (KeyHook) { ::UnhookWindowsHookEx(KeyHook); KeyHook = nullptr; }
            if (FrameHwnd) ::ShowWindow(FrameHwnd, SW_HIDE);
            if (CrossHwnd) ::ShowWindow(CrossHwnd, SW_HIDE);
            if (t && OnPicked && FrameHwnd)
            {
                PendingHwnd = t;
                ::PostMessageW(FrameHwnd, WM_APP + 1, 0, 0);
            }
        }

        inline bool IsPickerTarget(HWND h, POINT pt)
        {
            if (!h || !::IsWindowVisible(h) || ::IsIconic(h) || !::IsWindowEnabled(h)) return false;
            if (h == FrameHwnd || h == CrossHwnd || h == ::GetDesktopWindow() || h == ::GetShellWindow()) return false;
            LONG ex = ::GetWindowLongW(h, GWL_EXSTYLE);
            if (ex & WS_EX_TRANSPARENT) return false;   // 点击穿透窗口
            RECT r{};
            if (!::GetWindowRect(h, &r)) return false;
            if (pt.x < r.left || pt.x >= r.right || pt.y < r.top || pt.y >= r.bottom) return false;
            DWORD pid = 0;
            ::GetWindowThreadProcessId(h, &pid);
            if (!pid || pid == ::GetCurrentProcessId()) return false;   // 本进程窗口（含拖动起点）不作目标
            return !PopupBlocker::detail::IsInfraWindow(h);   // 与启发式硬过滤同源：跳过拖影/提示/IME/遮罩/启动画面/游戏覆盖层
        }

        inline HWND FindTargetAtPoint(POINT pt)
        {
            HWND hit = ::WindowFromPoint(pt);
            if (hit)
            {
                HWND root = ::GetAncestor(hit, GA_ROOT);
                if (root) hit = root;
            }
            if (hit && IsPickerTarget(hit, pt)) return hit;

            // 命中基础设施/自身/桌面：按其下 Z 序找第一个有效窗口，让悬停在提示/阴影上也能落到真实弹窗
            for (HWND h = ::GetTopWindow(nullptr); h; h = ::GetWindow(h, GW_HWNDNEXT))
            {
                if (IsPickerTarget(h, pt)) return h;
            }
            return nullptr;
        }

        inline void UpdateTarget(POINT pt)
        {
            HWND hit = ::WindowFromPoint(pt);
            if (hit)
            {
                HWND root = ::GetAncestor(hit, GA_ROOT);
                if (root) hit = root;
            }
            if (hit == TargetHwnd) return;   // 悬停窗口未变：跳过后续检查（含进程/基础设施判定）

            HWND t = FindTargetAtPoint(pt);
            if (t != TargetHwnd)
            {
                TargetHwnd = t;
                MoveFrame();
            }
        }

        inline LRESULT CALLBACK MouseProc(int nCode, WPARAM wp, LPARAM lp)
        {
            if (nCode == HC_ACTION)
            {
                auto const* ms = reinterpret_cast<MSLLHOOKSTRUCT const*>(lp);
                switch (wp)
                {
                case WM_MOUSEMOVE:
                    UpdateTarget(ms->pt);
                    MoveCross(ms->pt);
                    break;
                case WM_LBUTTONDOWN:
                    if (!DragMode)
                    {
                        UpdateTarget(ms->pt);
                        Finish(TargetHwnd != nullptr);
                        return 1;   // 吞掉本次点击，避免激活/点击目标窗口
                    }
                    break;
                case WM_LBUTTONUP:
                    if (DragMode)
                    {
                        UpdateTarget(ms->pt);
                        Finish(TargetHwnd != nullptr);
                        // 不吞抬起事件：让本程序窗口正常结束指针捕获
                    }
                    break;
                case WM_RBUTTONDOWN:
                case WM_RBUTTONUP:
                    Finish(false);
                    return 1;
                }
            }
            return ::CallNextHookEx(nullptr, nCode, wp, lp);
        }

        inline LRESULT CALLBACK KeyProc(int nCode, WPARAM wp, LPARAM lp)
        {
            if (nCode == HC_ACTION && (wp == WM_KEYDOWN || wp == WM_SYSKEYDOWN))
            {
                auto const* ks = reinterpret_cast<KBDLLHOOKSTRUCT const*>(lp);
                if (ks->vkCode == VK_ESCAPE)
                {
                    Finish(false);
                    return 1;
                }
            }
            return ::CallNextHookEx(nullptr, nCode, wp, lp);
        }
    }

    inline void Start(HWND /*mainHwnd*/, std::function<void(PickResult)> cb, bool drag = false)
    {
        detail::OnPicked = std::move(cb);
        if (detail::MouseHook) return;
        // 拖动模式要求左键仍按住；否则多半是快速点击，不进入选窗
        if (drag && !(::GetAsyncKeyState(VK_LBUTTON) & 0x8000)) return;

        detail::EnsureFrame();
        if (!detail::FrameHwnd) return;
        detail::EnsureCross();

        detail::TargetHwnd = nullptr;
        detail::DragMode = drag;
        POINT cur{};
        if (::GetCursorPos(&cur)) detail::MoveCross(cur);
        HINSTANCE inst = ::GetModuleHandleW(nullptr);
        detail::MouseHook = ::SetWindowsHookExW(WH_MOUSE_LL, detail::MouseProc, inst, 0);
        detail::KeyHook = ::SetWindowsHookExW(WH_KEYBOARD_LL, detail::KeyProc, inst, 0);
        if (!detail::MouseHook)
        {
            if (detail::KeyHook) { ::UnhookWindowsHookEx(detail::KeyHook); detail::KeyHook = nullptr; }
            detail::DragMode = false;
        }
    }

    inline void Cancel()
    {
        detail::Finish(false);
    }
}
