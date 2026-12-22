#pragma once
#include <windows.h>
#include <commctrl.h>
#include <functional>
#include <string>
#include <cstring>
#include "PopupBlocker.h"

#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "user32.lib")

namespace WindowPicker
{
    struct PickResult
    {
        std::wstring exe;
        std::wstring processPath;
        std::wstring title;
        std::wstring className;
        HWND hwnd{};   // 供调用方复算启发式/ML 判定；选择结束后窗口可能已销毁，仅作候选查询
    };

    namespace detail
    {
        inline HWND OverlayHwnd{};
        inline HWND FrameHwnd{};
        inline HWND TargetHwnd{};
        inline ULONGLONG StartTick = 0;
        inline std::function<void(PickResult)> OnPicked;
        inline bool DragMode = false;   // 按住拖动选取：松开即选中，不做点击时长过滤

        inline LRESULT CALLBACK FrameProc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
        {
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

        inline LRESULT CALLBACK OverlayProc(HWND h, UINT msg, WPARAM wp, LPARAM lp);

        inline void EnsureOverlay()
        {
            if (OverlayHwnd) return;
            WNDCLASSW wc{};
            wc.lpfnWndProc = OverlayProc;
            wc.hInstance = ::GetModuleHandleW(nullptr);
            wc.lpszClassName = L"WinuiPickerOverlay";
            wc.hCursor = ::LoadCursorW(nullptr, IDC_CROSS);
            ::RegisterClassW(&wc);
            int x = ::GetSystemMetrics(SM_XVIRTUALSCREEN);
            int y = ::GetSystemMetrics(SM_YVIRTUALSCREEN);
            int w = ::GetSystemMetrics(SM_CXVIRTUALSCREEN);
            int hh = ::GetSystemMetrics(SM_CYVIRTUALSCREEN);
            OverlayHwnd = ::CreateWindowExW(
                WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_LAYERED,
                L"WinuiPickerOverlay", nullptr, WS_POPUP,
                x, y, w, hh, nullptr, nullptr, wc.hInstance, nullptr);
            // 使用稍高的透明度（10），确保鼠标命中且视觉上几乎不可见
            ::SetLayeredWindowAttributes(OverlayHwnd, 0, 10, LWA_ALPHA);
        }

        inline void Teardown(bool commit)
        {
            HWND t = TargetHwnd;
            TargetHwnd = nullptr;
            DragMode = false;
            if (OverlayHwnd) {
                ::UnregisterHotKey(OverlayHwnd, 1);  // 即使注册失败也无害
                ::ReleaseCapture();                  // 释放鼠标捕获
            }
            if (FrameHwnd) ::ShowWindow(FrameHwnd, SW_HIDE);
            if (OverlayHwnd) ::ShowWindow(OverlayHwnd, SW_HIDE);
            if (commit && t && OnPicked)
            {
                PickResult r;
                r.exe = PopupBlocker::detail::GetProcessName(t);
                r.processPath = PopupBlocker::detail::GetProcessPath(t);
                r.title = PopupBlocker::detail::GetTitle(t);
                r.className = PopupBlocker::detail::GetClass(t);
                r.hwnd = t;
                OnPicked(r);
            }
        }

        inline LRESULT CALLBACK OverlayProc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
        {
            switch (msg)
            {
            case WM_MOUSEMOVE:
            {
                POINT pt{};
                ::GetCursorPos(&pt);

                // 短暂隐藏自身以查询下方的窗口
                ::ShowWindow(h, SW_HIDE);
                HWND t = ::ChildWindowFromPointEx(::GetDesktopWindow(), pt,
                    CWP_SKIPINVISIBLE | CWP_SKIPTRANSPARENT);
                ::ShowWindow(h, SW_SHOWNA);

                // 排除自身和框架窗口
                if (t == FrameHwnd || t == h) t = TargetHwnd;
                // 本进程窗口与桌面不作为目标（拖动起点在本程序的按钮上）
                if (t)
                {
                    DWORD pid = 0;
                    ::GetWindowThreadProcessId(t, &pid);
                    HWND root = ::GetAncestor(t, GA_ROOT);
                    if (pid == ::GetCurrentProcessId() || !root ||
                        root == ::GetDesktopWindow() || root == ::GetShellWindow())
                        t = nullptr;
                }
                if (t != TargetHwnd)
                {
                    TargetHwnd = t;
                    MoveFrame();
                }
                return 0;
            }

            // 使用右键抬起，避免因窗口短暂隐藏而丢失消息
            case WM_RBUTTONUP:
                Teardown(false);
                return 0;

            case WM_LBUTTONUP:
                if (DragMode)
                    Teardown(TargetHwnd != nullptr);   // 拖动模式：松开即选中，没拖到窗口则取消
                else if (::GetTickCount64() - StartTick > 200)
                    Teardown(true);
                return 0;

            case WM_HOTKEY:
                Teardown(false);
                return 0;

            case WM_KEYDOWN:
                if (wp == VK_ESCAPE) Teardown(false);
                return 0;

            default:
                return ::DefWindowProcW(h, msg, wp, lp);
            }
        }
    }

    inline void Start(HWND /*mainHwnd*/, std::function<void(PickResult)> cb, bool drag = false)
    {
        detail::OnPicked = std::move(cb);
        if (detail::OverlayHwnd && ::IsWindowVisible(detail::OverlayHwnd)) return;
        // 拖动模式要求左键仍按住；否则多半是快速点击，不进入选窗
        if (drag && !(::GetAsyncKeyState(VK_LBUTTON) & 0x8000)) return;

        detail::EnsureFrame();
        detail::EnsureOverlay();
        if (!detail::OverlayHwnd) return;

        // 注册 ESC 全局热键，并检查是否成功
        if (!::RegisterHotKey(detail::OverlayHwnd, 1, 0, VK_ESCAPE))
        {
            // 注册失败时的备选方案：可以依赖 WM_KEYDOWN（需焦点）
            OutputDebugStringW(L"RegisterHotKey(ESC) failed!\n");
        }

        detail::TargetHwnd = nullptr;
        detail::DragMode = drag;
        detail::StartTick = ::GetTickCount64();

        ::ShowWindow(detail::OverlayHwnd, SW_SHOW);
        ::SetForegroundWindow(detail::OverlayHwnd);
        ::SetFocus(detail::OverlayHwnd);

        // 捕获鼠标，确保右键/左键消息可靠送达
        ::SetCapture(detail::OverlayHwnd);
    }

    inline void Cancel()
    {
        detail::Teardown(false);
    }
}