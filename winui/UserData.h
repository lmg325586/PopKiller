#pragma once
#include "InstallLayout.h"
#include <shlobj.h>

namespace UserData
{
    inline std::wstring ProgramDirectory()
    {
        return InstallLayout::Parent(GetSelfPath());
    }

    inline bool IsProtectedInstall()
    {
        return InstallLayout::ProtectedLayout() &&
            InstallLayout::Equal(ProgramDirectory(), InstallLayout::InstalledProgram());
    }

    inline bool EnsureDirectory(std::wstring const& path)
    {
        if (!::CreateDirectoryW(path.c_str(), nullptr) && ::GetLastError() != ERROR_ALREADY_EXISTS) return false;
        auto attributes = ::GetFileAttributesW(path.c_str());
        return attributes != INVALID_FILE_ATTRIBUTES &&
            (attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) == FILE_ATTRIBUTE_DIRECTORY;
    }

    struct CloseHandle { void operator()(HANDLE file) const { ::CloseHandle(file); } };
    using Handle = std::unique_ptr<void, CloseHandle>;

    // 打开文件并拒绝符号链接/硬链接，避免数据文件被链接到别处
    inline Handle PinFile(std::wstring const& path, DWORD disposition)
    {
        DWORD access = disposition == OPEN_ALWAYS ? GENERIC_READ | GENERIC_WRITE : GENERIC_READ;
        auto file = ::CreateFileW(path.c_str(), access, FILE_SHARE_READ | FILE_SHARE_WRITE,
            nullptr, disposition, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
        if (file == INVALID_HANDLE_VALUE) return {};
        Handle pin(file);
        BY_HANDLE_FILE_INFORMATION info{};
        if (!::GetFileInformationByHandle(file, &info) || info.nNumberOfLinks != 1 ||
            (info.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY))) return {};
        return pin;
    }

    inline bool PlainFile(std::wstring const& path)
    {
        return static_cast<bool>(PinFile(path, OPEN_EXISTING));
    }

    inline bool CopyMissing(std::wstring const& from, std::wstring const& to)
    {
        DWORD existing = ::GetFileAttributesW(to.c_str());
        if (existing != INVALID_FILE_ATTRIBUTES) return PlainFile(to);
        if (!PlainFile(from)) {
            auto flags = ::GetFileAttributesW(from.c_str());
            DWORD error = ::GetLastError();
            return flags == INVALID_FILE_ATTRIBUTES && (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND);
        }
        if (::CopyFileW(from.c_str(), to.c_str(), TRUE)) return true;
        return ::GetLastError() == ERROR_FILE_EXISTS && PlainFile(to);
    }

    // 受保护安装的数据目录：%LOCALAPPDATA%\PopKiller\data；首次启动从旧安装目录迁移运行期文件
    inline std::wstring const& Directory()
    {
        static auto const directory = [] {
            if (!IsProtectedInstall()) return ProgramDirectory();
            wchar_t local[MAX_PATH]{};
            if (FAILED(::SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, local)))
                return std::wstring{};
            auto product = std::wstring(local) + L"\\PopKiller";
            auto data = product + L"\\data";
            if (!EnsureDirectory(product) || !EnsureDirectory(data)) return std::wstring{};
            auto done = data + L"\\.migrated";
            if (PlainFile(done)) return data;

            auto legacy = InstallLayout::Root();
            for (auto name : { L"rules.json", L"rules.json.bak", L"winui.ini", L"labels.json", L"blocklog.txt", L"crash.log" })
                if (!CopyMissing(legacy + L"\\" + name, data + L"\\" + name)) return std::wstring{};

            HANDLE marker = ::CreateFileW(done.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (marker != INVALID_HANDLE_VALUE) ::CloseHandle(marker);
            else if (!PlainFile(done)) return std::wstring{};
            return data;
        }();
        return directory;
    }

    inline bool Initialize()
    {
        if (!Directory().empty()) return true;
        ::MessageBoxW(nullptr, L"无法迁移或打开 PopKiller 数据目录。原有文件已保留，请检查数据目录后重新启动。",
            L"PopKiller", MB_OK | MB_ICONERROR);
        return false;
    }

    inline std::wstring Path(const wchar_t* name)
    {
        auto const& data = Directory();
        return data.empty() ? L"" : data + L"\\" + name;
    }

    // 模型和日志/规则一样放数据目录；数据目录里还没有模型时，从程序目录自带的 StaticML 复制一份。
    // 便携/旧布局的数据目录就是程序目录，源和目标是同一处，直接跳过。
    inline std::wstring ModelDirectory()
    {
        auto const& data = Directory();
        if (data.empty()) return L"";
        auto target = data + L"\\StaticML";
        EnsureDirectory(target);
        auto source = ProgramDirectory() + L"\\StaticML";
        if (!InstallLayout::Equal(source, target)) {
            for (auto name : { L"popup_rf.onnx", L"popup_lr.onnx", L"popup_models.json" })
                CopyMissing(source + L"\\" + name, target + L"\\" + name);
        }
        return target;
    }
}
