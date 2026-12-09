#pragma once
#include <windows.h>
#include <string>

// 取自身 exe 完整路径（循环扩容，绝不因 MAX_PATH 截断）；失败返回空串
inline std::wstring GetSelfPath()
{
    DWORD cap = MAX_PATH;
    for (;;)
    {
        std::wstring buf(static_cast<size_t>(cap), L'\0');
        DWORD n = ::GetModuleFileNameW(nullptr, buf.data(), cap);
        if (n == 0) return {};
        if (n < cap) { buf.resize(n); return buf; }
        if (cap >= 0x10000) return {};
        cap *= 2;
    }
}

// 当前进程是否以管理员权限（提升令牌）运行
inline bool IsProcessElevated()
{
    HANDLE tok = nullptr;
    if (!::OpenProcessToken(::GetCurrentProcess(), TOKEN_QUERY, &tok)) return false;
    TOKEN_ELEVATION te{};
    DWORD n = 0;
    bool elevated = ::GetTokenInformation(tok, TokenElevation, &te, sizeof(te), &n) && te.TokenIsElevated;
    ::CloseHandle(tok);
    return elevated;
}
