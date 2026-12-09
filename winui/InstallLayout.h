#pragma once
#include "Win32Support.h"
#include <aclapi.h>
#include <sddl.h>
#include <iterator>
#include <memory>
#include <vector>
#include <type_traits>

namespace InstallLayout
{
    inline constexpr wchar_t InstallKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\PopKiller_is1";
    inline constexpr wchar_t ProductKey[] = L"Software\\PopKiller";
    inline constexpr wchar_t ProgramFolder[] = L"Program";

    inline std::wstring ReadInstallString(const wchar_t* key, const wchar_t* value)
    {
        HKEY raw{};
        if (::RegOpenKeyExW(HKEY_LOCAL_MACHINE, key, 0, KEY_QUERY_VALUE | KEY_WOW64_64KEY, &raw) != ERROR_SUCCESS) return {};
        std::unique_ptr<std::remove_pointer_t<HKEY>, decltype(&::RegCloseKey)> opened(raw, ::RegCloseKey);
        DWORD bytes{};
        if (::RegGetValueW(opened.get(), nullptr, value, RRF_RT_REG_SZ, nullptr, nullptr, &bytes) != ERROR_SUCCESS ||
            bytes < sizeof(wchar_t) || bytes > 65536) return {};
        std::wstring result(bytes / sizeof(wchar_t), L'\0');
        if (::RegGetValueW(opened.get(), nullptr, value, RRF_RT_REG_SZ, nullptr, result.data(), &bytes) != ERROR_SUCCESS)
            return {};
        result.resize(wcslen(result.c_str()));
        while (!result.empty() && result.back() == L'\\') result.pop_back();
        return result;
    }

    inline std::wstring Parent(std::wstring const& path)
    {
        auto i = path.find_last_of(L"\\/");
        return i == path.npos ? L"" : path.substr(0, i);
    }

    inline bool Equal(std::wstring const& a, std::wstring const& b)
    {
        return ::CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE) == CSTR_EQUAL;
    }

    inline std::wstring Root()
    {
        if (ReadInstallString(ProductKey, L"Installer") != L"Inno") return {};
        return ReadInstallString(InstallKey, L"InstallLocation");
    }

    inline bool ProtectedLayout()
    {
        return ReadInstallString(ProductKey, L"ProgramLayout") == ProgramFolder;
    }

    inline std::wstring InstalledProgram()
    {
        auto root = Root();
        if (!root.empty() && ProtectedLayout()) root += L"\\Program";
        return root;
    }

    inline bool IsTrustedSid(PSID sid)
    {
        if (!sid) return false;
        if (::IsWellKnownSid(sid, WinLocalSystemSid) || ::IsWellKnownSid(sid, WinBuiltinAdministratorsSid)) return true;
        PSID installer{};
        if (!::ConvertStringSidToSidW(L"S-1-5-80-956008885-3418522649-1831038044-1853292631-2271478464", &installer))
            return false;
        bool result = ::EqualSid(sid, installer) != FALSE;
        ::LocalFree(installer);
        return result;
    }

    inline bool SecureObject(std::wstring const& path, DWORD writeRights)
    {
        auto attrs = ::GetFileAttributesW(path.c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_REPARSE_POINT)) return false;
        PSID owner{};
        PACL acl{};
        PSECURITY_DESCRIPTOR raw{};
        if (::GetNamedSecurityInfoW(path.c_str(), SE_FILE_OBJECT,
            OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION, &owner, nullptr, &acl, nullptr, &raw) != ERROR_SUCCESS)
            return false;
        std::unique_ptr<void, decltype(&::LocalFree)> descriptor(raw, ::LocalFree);
        if (!acl || !IsTrustedSid(owner)) return false;
        for (DWORD i = 0; i < acl->AceCount; ++i) {
            void* entry{};
            if (!::GetAce(acl, i, &entry)) return false;
            auto header = static_cast<ACE_HEADER*>(entry);
            if (header->AceFlags & INHERIT_ONLY_ACE) continue;
            switch (header->AceType) {
            case ACCESS_DENIED_ACE_TYPE: break;
            case ACCESS_ALLOWED_ACE_TYPE: {
                auto ace = static_cast<ACCESS_ALLOWED_ACE*>(entry);
                if ((ace->Mask & writeRights) && !IsTrustedSid(&ace->SidStart)) return false;
                break;
            }
            default: return false;
            }
        }
        return true;
    }

    inline constexpr DWORD ReplaceRights = DELETE | WRITE_DAC | WRITE_OWNER | FILE_DELETE_CHILD |
        FILE_WRITE_ATTRIBUTES | FILE_WRITE_EA | GENERIC_ALL | GENERIC_WRITE | MAXIMUM_ALLOWED;
    inline constexpr DWORD WriteRights = ReplaceRights | FILE_WRITE_DATA | FILE_APPEND_DATA;

    inline bool SafeParents(std::wstring path)
    {
        if (path.size() <= 3 || path[1] != L':' || path[2] != L'\\' ||
            path.find(L':', 2) != path.npos || path.back() == L'.' || path.back() == L' ') return false;
        wchar_t canonical[32768]{};
        if (!::GetFullPathNameW(path.c_str(), static_cast<DWORD>(std::size(canonical)), canonical, nullptr) ||
            !Equal(path, canonical)) return false;
        auto volume = path.substr(0, 3);
        if (::GetDriveTypeW(volume.c_str()) != DRIVE_FIXED) return false;
        for (auto parent = Parent(path); parent.size() > 2; parent = Parent(parent))
            if (!SecureObject(parent, ReplaceRights)) return false;
        return SecureObject(volume, ReplaceRights);
    }

    inline bool SecureProgram(std::wstring const& program)
    {
        return !program.empty() && SafeParents(program) && SecureObject(program, WriteRights) &&
            SecureObject(program + L"\\winui.exe", WriteRights) &&
            SecureObject(program + L"\\PopKiller.Update.exe", WriteRights);
    }

    inline bool SetAcl(std::wstring const& path, bool inherit)
    {
        auto attrs = ::GetFileAttributesW(path.c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_REPARSE_POINT)) return false;
        PSECURITY_DESCRIPTOR raw{};
        auto sddl = inherit ? L"O:BAD:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;OICI;GRGX;;;BU)" :
            L"O:BAD:P(A;;FA;;;SY)(A;;FA;;;BA)(A;;GRGX;;;BU)";
        if (!::ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl, SDDL_REVISION_1, &raw, nullptr))
            return false;
        std::unique_ptr<void, decltype(&::LocalFree)> descriptor(raw, ::LocalFree);
        PSID owner{};
        BOOL defaulted{}, present{};
        PACL acl{};
        if (!::GetSecurityDescriptorOwner(raw, &owner, &defaulted) ||
            !::GetSecurityDescriptorDacl(raw, &present, &acl, &defaulted) || !present || !acl) return false;
        auto handle = ::CreateFileW(path.c_str(), READ_CONTROL | WRITE_DAC | WRITE_OWNER | FILE_READ_ATTRIBUTES,
            FILE_SHARE_READ | FILE_SHARE_WRITE,
            nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (handle == INVALID_HANDLE_VALUE) return false;
        BY_HANDLE_FILE_INFORMATION info{};
        DWORD status = ERROR_SUCCESS;
        if (!::GetFileInformationByHandle(handle, &info)) status = ::GetLastError();
        else if ((info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ||
            (!(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && info.nNumberOfLinks != 1))
            status = ERROR_NOT_SUPPORTED;
        else
            status = ::SetSecurityInfo(handle, SE_FILE_OBJECT,
                OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION,
                owner, nullptr, acl, nullptr);
        ::CloseHandle(handle);
        ::SetLastError(status);
        return status == ERROR_SUCCESS;
    }

    inline bool SealTree(std::wstring const& directory, bool topLevel = true)
    {
        if (!SetAcl(directory, true)) return false;
        WIN32_FIND_DATAW item{};
        HANDLE scan = ::FindFirstFileW((directory + L"\\*").c_str(), &item);
        if (scan == INVALID_HANDLE_VALUE) return ::GetLastError() == ERROR_FILE_NOT_FOUND;
        bool success = true;
        do {
            if (wcscmp(item.cFileName, L".") == 0 || wcscmp(item.cFileName, L"..") == 0) continue;
            if (topLevel && Equal(item.cFileName, L"Updates")) continue;
            auto path = directory + L"\\" + item.cFileName;
            success = (item.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ?
                SealTree(path, false) : SetAcl(path, false);
        } while (success && ::FindNextFileW(scan, &item));
        DWORD end = ::GetLastError();
        ::FindClose(scan);
        return success && end == ERROR_NO_MORE_FILES;
    }

    inline int Prepare(std::wstring const& root)
    {
        if (!IsProcessElevated()) return 10;
        if (!SafeParents(root)) return 11;
        auto program = root + L"\\Program";
        bool upgrading = Equal(Root(), root);
        bool usingProtected = upgrading && ProtectedLayout();
        if (usingProtected) return SecureProgram(program) ? 0 : 12;
        DWORD programAttributes = ::GetFileAttributesW(program.c_str());
        if (programAttributes != INVALID_FILE_ATTRIBUTES) {
            // Reuse an empty protected payload directory left by an interrupted install.
            if (!SecureObject(root, WriteRights) || !SecureObject(program, WriteRights) ||
                (programAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) return 13;
            WIN32_FIND_DATAW item{};
            auto scan = ::FindFirstFileW((program + L"\\*").c_str(), &item);
            if (scan == INVALID_HANDLE_VALUE) return ::GetLastError() == ERROR_FILE_NOT_FOUND ? 0 : 13;
            bool empty = true;
            do { if (wcscmp(item.cFileName, L".") && wcscmp(item.cFileName, L"..")) { empty = false; break; } }
            while (::FindNextFileW(scan, &item));
            ::FindClose(scan);
            return empty ? 0 : 13;
        }

        if (!upgrading) {
            WIN32_FIND_DATAW item{};
            auto scan = ::FindFirstFileW((root + L"\\*").c_str(), &item);
            if (scan != INVALID_HANDLE_VALUE) {
                bool empty = true;
                do { if (wcscmp(item.cFileName, L".") && wcscmp(item.cFileName, L"..")) { empty = false; break; } }
                while (::FindNextFileW(scan, &item));
                ::FindClose(scan);
                if (!empty) return 14;
            }
        }
        if (::GetFileAttributesW(root.c_str()) == INVALID_FILE_ATTRIBUTES &&
            !::CreateDirectoryW(root.c_str(), nullptr)) return 15;
        if (!SetAcl(root, true)) return 100 + static_cast<int>(::GetLastError());
        if (!SecureObject(root, WriteRights)) return 17;
        if (!::CreateDirectoryW(program.c_str(), nullptr)) return 18;
        if (!SetAcl(program, true)) return 19;
        // The previous setup granted writes by inheritance. Keep legacy data readable after
        // replacing the root ACL, without following links or touching unrelated files.
        for (auto name : { L"rules.json", L"rules.json.bak", L"winui.ini", L"labels.json", L"blocklog.txt", L"crash.log" }) {
            auto path = root + L"\\" + name;
            if (::GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) SetAcl(path, false);
        }
        auto logs = root + L"\\logs";
        if (::GetFileAttributesW(logs.c_str()) != INVALID_FILE_ATTRIBUTES) SealTree(logs, false);
        return 0;
    }
}
