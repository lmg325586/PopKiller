#pragma once

#include <shlobj.h>
#include <winver.h>
#include "InstallLayout.h"
#include "UpdateMetadata.h"
#include "WinHttpSupport.h"

namespace AppUpdate
{
    inline constexpr wchar_t RegistryKey[] = L"Software\\PopKiller\\Updates";
    inline constexpr wchar_t HelperName[] = L"PopKiller.Update.exe";
    inline constexpr wchar_t PackageName[] = L"setup.exe";
    inline constexpr wchar_t UpdateMutex[] = L"Local\\PopKiller.Update";
    inline constexpr uint64_t CheckInterval = 24 * 60 * 60;

    struct CloseHandle
    {
        void operator()(HANDLE handle) const { ::CloseHandle(handle); }
    };
    using Handle = std::unique_ptr<void, CloseHandle>;

    inline Handle OpenFile(std::wstring const& path, DWORD access, DWORD share, DWORD disposition = OPEN_EXISTING)
    {
        HANDLE file = ::CreateFileW(path.c_str(), access, share, nullptr, disposition,
            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
        return Handle(file == INVALID_HANDLE_VALUE ? nullptr : file);
    }

    inline bool Installing()
    {
        return static_cast<bool>(Handle(::OpenMutexW(SYNCHRONIZE, FALSE, UpdateMutex)));
    }

    inline uint64_t Now()
    {
        FILETIME time{};
        ::GetSystemTimeAsFileTime(&time);
        return ((uint64_t{time.dwHighDateTime} << 32) | time.dwLowDateTime) / 10'000'000;
    }

    inline uint64_t ReadNumber(const wchar_t* name, uint64_t fallback = 0)
    {
        uint64_t number{};
        DWORD bytes = sizeof(number);
        return ::RegGetValueW(HKEY_CURRENT_USER, RegistryKey, name, RRF_RT_REG_QWORD,
            nullptr, &number, &bytes) == ERROR_SUCCESS ? number : fallback;
    }

    inline bool WriteNumber(const wchar_t* name, uint64_t number)
    {
        return ::RegSetKeyValueW(HKEY_CURRENT_USER, RegistryKey, name, REG_QWORD, &number, sizeof(number)) == ERROR_SUCCESS;
    }

    inline std::wstring ReadString(HKEY root, const wchar_t* key, const wchar_t* name, DWORD view = 0)
    {
        HKEY opened{};
        if (::RegOpenKeyExW(root, key, 0, KEY_QUERY_VALUE | view, &opened) != ERROR_SUCCESS) return {};
        std::unique_ptr<std::remove_pointer_t<HKEY>, decltype(&::RegCloseKey)> registry(opened, ::RegCloseKey);
        DWORD bytes{};
        if (::RegGetValueW(registry.get(), nullptr, name, RRF_RT_REG_SZ, nullptr, nullptr, &bytes) != ERROR_SUCCESS ||
            bytes < sizeof(wchar_t) || bytes > 65536) return {};
        std::wstring value(bytes / sizeof(wchar_t), L'\0');
        if (::RegGetValueW(registry.get(), nullptr, name, RRF_RT_REG_SZ, nullptr, value.data(), &bytes) != ERROR_SUCCESS)
            return {};
        value.resize(wcslen(value.c_str()));
        return value;
    }

    inline bool WriteString(const wchar_t* name, std::wstring const& value)
    {
        return ::RegSetKeyValueW(HKEY_CURRENT_USER, RegistryKey, name, REG_SZ, value.c_str(),
            static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
    }

    inline std::wstring Directory(std::wstring const& path)
    {
        return path.substr(0, path.find_last_of(L"\\/"));
    }

    inline std::wstring InstalledExecutable()
    {
        auto program = InstallLayout::InstalledProgram();
        return program.empty() ? L"" : program + L"\\winui.exe";
    }

    inline std::wstring FinalPath(std::wstring const& path)
    {
        auto file = OpenFile(path, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE);
        if (!file) return {};
        DWORD required = ::GetFinalPathNameByHandleW(file.get(), nullptr, 0, FILE_NAME_NORMALIZED);
        if (!required || required > 32768) return {};
        std::wstring result(required, L'\0');
        DWORD length = ::GetFinalPathNameByHandleW(file.get(), result.data(), required, FILE_NAME_NORMALIZED);
        if (!length || length >= required) return {};
        result.resize(length);
        return result;
    }

    inline bool IsInstalledExecutable(std::wstring const& path, std::wstring const& installed)
    {
        auto actual = FinalPath(path);
        auto registered = FinalPath(installed);
        return !actual.empty() && !registered.empty() &&
            ::CompareStringOrdinal(actual.c_str(), -1, registered.c_str(), -1, TRUE) == CSTR_EQUAL;
    }

    inline std::optional<Version> FileVersion(std::wstring const& path)
    {
        DWORD unused{};
        DWORD bytes = ::GetFileVersionInfoSizeW(path.c_str(), &unused);
        if (!bytes) return {};
        std::vector<BYTE> buffer(bytes);
        if (!::GetFileVersionInfoW(path.c_str(), 0, bytes, buffer.data())) return {};
        void* data{};
        UINT length{};
        if (!::VerQueryValueW(buffer.data(), L"\\", &data, &length) || length < sizeof(VS_FIXEDFILEINFO)) return {};
        auto const& info = *static_cast<VS_FIXEDFILEINFO const*>(data);
        if (info.dwSignature != VS_FFI_SIGNATURE) return {};
        return Version{ HIWORD(info.dwFileVersionMS), LOWORD(info.dwFileVersionMS),
            HIWORD(info.dwFileVersionLS), LOWORD(info.dwFileVersionLS) };
    }

    inline bool VerifyPackage(HANDLE file, uint64_t size, std::string const& digest)
    {
        LARGE_INTEGER length{};
        if (!file || size == 0 || size > MaxInstallerSize || !ValidDigest(digest) ||
            !::GetFileSizeEx(file, &length) || static_cast<uint64_t>(length.QuadPart) != size)
            return false;
        WinHttpSupport::Sha256 hash;
        char buffer[65536];
        for (;;)
        {
            DWORD read{};
            if (!::ReadFile(file, buffer, sizeof(buffer), &read, nullptr)) return false;
            if (!read) return hash.Finish() == digest;
            if (!hash.Add(buffer, read)) return false;
        }
    }

    inline void DiscardStage(std::wstring const& directory)
    {
        if (directory.empty()) return;
        ::DeleteFileW((directory + L"\\" + PackageName).c_str());
        ::DeleteFileW((directory + L"\\" + HelperName).c_str());
        ::RemoveDirectoryW(directory.c_str());
    }
}
