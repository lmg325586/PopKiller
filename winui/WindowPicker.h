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
        inline HWND TargetHwnd{};
        inline HWND PendingHwnd{};
        inline HHOOK MouseHook{};
        inline HHOOK KeyHook{};
        inline bool DragMode = false;   // 拖动模式：松开左键即选中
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
            if (t && OnPicked && FrameHwnd)
            {
                PendingHwnd = t;
                ::PostMessageW(FrameHwnd, WM_APP + 1, 0, 0);
            }
        }

        inline void UpdateTarget(POINT pt)
        {
            HWND t = ::WindowFromPoint(pt);
            if (t)
            {
                HWND root = ::GetAncestor(t, GA_ROOT);
                if (root) t = root;
                if (t == FrameHwnd || t == ::GetDesktopWindow() || t == ::GetShellWindow())
                    t = nullptr;
            }
            if (t)
            {
                DWORD pid = 0;
                ::GetWindowThreadProcessId(t, &pid);
                if (pid == ::GetCurrentProcessId()) t = nullptr;   // 本进程窗口（含拖动起点）不作目标
            }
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

        detail::TargetHwnd = nullptr;
        detail::DragMode = drag;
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
