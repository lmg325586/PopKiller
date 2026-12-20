#pragma once

#include "UpdateFiles.h"

namespace AppUpdate
{
    struct CheckResult
    {
        std::optional<Release> release;
        std::wstring error;
        uint64_t retryUntil{};
    };

    inline std::wstring HttpError(DWORD error)
    {
        switch (error)
        {
        case ERROR_WINHTTP_NAME_NOT_RESOLVED:
        case ERROR_WINHTTP_CANNOT_CONNECT:
            return L"无法连接 GitHub，请检查网络。";
        case ERROR_WINHTTP_TIMEOUT:
            return L"连接 GitHub 超时。";
        case ERROR_WINHTTP_SECURE_FAILURE:
        case ERROR_WINHTTP_SECURE_CHANNEL_ERROR:
        case ERROR_WINHTTP_SECURE_CERT_DATE_INVALID:
        case ERROR_WINHTTP_SECURE_INVALID_CA:
        case ERROR_WINHTTP_SECURE_CERT_CN_INVALID:
            return L"HTTPS 连接失败，请检查系统时间、TLS 1.2 和根证书。";
        default:
            return L"无法访问 GitHub（WinHTTP " + std::to_wstring(error) + L"）。";
        }
    }

    struct HttpResponse
    {
        WinHttpSupport::HttpHandle connection{ nullptr, ::WinHttpCloseHandle };
        WinHttpSupport::HttpHandle request{ nullptr, ::WinHttpCloseHandle };
        DWORD status{};
        DWORD winError{};   // 失败时记下 WinHTTP 错误码，供调用方判断能否重试

        std::wstring Header(DWORD query, const wchar_t* name = WINHTTP_HEADER_NAME_BY_INDEX) const
        {
            DWORD bytes{};
            ::WinHttpQueryHeaders(request.get(), query, name, nullptr, &bytes, WINHTTP_NO_HEADER_INDEX);
            if (!bytes || bytes > 32768) return {};
            std::wstring value(bytes / sizeof(wchar_t), L'\0');
            if (!::WinHttpQueryHeaders(request.get(), query, name, value.data(), &bytes, WINHTTP_NO_HEADER_INDEX))
                return {};
            value.resize(bytes / sizeof(wchar_t));
            return value;
        }
    };

    inline bool Get(HINTERNET session, std::wstring const& url, const wchar_t* headers,
        HttpResponse& response, std::wstring& error, bool asset)
    {
        URL_COMPONENTSW parts{};
        parts.dwStructSize = sizeof(parts);
        parts.dwHostNameLength = parts.dwUrlPathLength = parts.dwExtraInfoLength =
            parts.dwUserNameLength = parts.dwPasswordLength = static_cast<DWORD>(-1);
        if (!::WinHttpCrackUrl(url.c_str(), 0, 0, &parts) || parts.nScheme != INTERNET_SCHEME_HTTPS ||
            parts.nPort != INTERNET_DEFAULT_HTTPS_PORT || !parts.dwHostNameLength || !parts.dwUrlPathLength ||
            parts.dwUserNameLength || parts.dwPasswordLength ||
            url.find_first_of(L"#\r\n") != std::wstring::npos)
        {
            error = L"GitHub 返回了无效的 HTTPS 下载地址。";
            return false;
        }
        std::wstring host(parts.lpszHostName, parts.dwHostNameLength);
        std::wstring path(parts.lpszUrlPath, parts.dwUrlPathLength);
        bool allowed = asset ?
            ((host == L"github.com" && path.rfind(L"/" + std::wstring(Repo) + L"/releases/download/", 0) == 0) ||
                host == L"release-assets.githubusercontent.com" || host == L"objects.githubusercontent.com" ||
                host == L"github-releases.githubusercontent.com") :
            host == L"api.github.com";
        if (!allowed)
        {
            error = L"GitHub 下载重定向到了未经识别的服务器。";
            return false;
        }
        if (parts.dwExtraInfoLength) path.append(parts.lpszExtraInfo, parts.dwExtraInfoLength);
        response.connection.reset(::WinHttpConnect(session, host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0));
        if (!response.connection)
        {
            response.winError = ::GetLastError();
            error = HttpError(response.winError);
            return false;
        }
        response.request.reset(::WinHttpOpenRequest(response.connection.get(), L"GET", path.c_str(),
            nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE | WINHTTP_FLAG_ESCAPE_DISABLE));
        DWORD redirects = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
        DWORD bytes = sizeof(response.status);
        if (!response.request ||
            !::WinHttpSetOption(response.request.get(), WINHTTP_OPTION_REDIRECT_POLICY, &redirects, sizeof(redirects)) ||
            !::WinHttpSendRequest(response.request.get(), headers, headers ? static_cast<DWORD>(-1) : 0,
                WINHTTP_NO_REQUEST_DATA, 0, 0, 0) || !::WinHttpReceiveResponse(response.request.get(), nullptr) ||
            !::WinHttpQueryHeaders(response.request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                WINHTTP_HEADER_NAME_BY_INDEX, &response.status, &bytes, WINHTTP_NO_HEADER_INDEX))
        {
            response.winError = ::GetLastError();
            error = HttpError(response.winError);
            return false;
        }
        return true;
    }

    inline WinHttpSupport::HttpHandle UpdateSession(std::wstring& error)
    {
        auto session = WinHttpSupport::OpenSession(L"PopKiller-Update", 15000);
        if (!session) error = HttpError(::GetLastError());
        else if (!WinHttpSupport::EnableTls12(session.get()))
        {
            error = L"系统无法启用 TLS 1.2，请检查 Windows 更新和 TLS 设置。";
            session.reset();
        }
        else WinHttpSupport::ApplySystemProxy(session.get(), L"https://api.github.com/");
        return session;
    }

    // 连接被重置/超时/握手失败等瞬时网络问题值得重试；HTTP 状态码错误、证书错误不重试
    inline bool Retryable(DWORD error)
    {
        switch (error)
        {
        case ERROR_WINHTTP_TIMEOUT:
        case ERROR_WINHTTP_NAME_NOT_RESOLVED:
        case ERROR_WINHTTP_CANNOT_CONNECT:
        case ERROR_WINHTTP_CONNECTION_ERROR:
        case ERROR_WINHTTP_SECURE_FAILURE:
        case ERROR_WINHTTP_SECURE_CHANNEL_ERROR:
            return true;
        default:
            return false;
        }
    }

    inline uint64_t RateLimitRetry(HttpResponse const& response)
    {
        auto delay = response.Header(WINHTTP_QUERY_RETRY_AFTER);
        auto remaining = response.Header(WINHTTP_QUERY_CUSTOM, L"X-RateLimit-Remaining");
        if (response.status != 429 && (response.status != 403 || (remaining != L"0" && delay.empty())))
            return 0;
        auto now = Now();
        if (!delay.empty() && delay.size() <= 5 && delay.find_first_not_of(L"0123456789") == delay.npos)
            return now + (std::max)(1ull, std::stoull(delay));
        auto reset = response.Header(WINHTTP_QUERY_CUSTOM, L"X-RateLimit-Reset");
        if (remaining == L"0" && !reset.empty() && reset.size() <= 10 && reset.find_first_not_of(L"0123456789") == reset.npos)
        {
            uint64_t until = std::stoull(reset) + 11'644'473'600ull;
            if (until > now && until - now <= 86400) return until;
        }
        return now + 60;
    }

    inline CheckResult QueryReleases(Version current)
    {
        CheckResult result;
        auto session = UpdateSession(result.error);
        if (!session) return result;

        auto deadline = ::GetTickCount64() + 60'000;
        constexpr wchar_t headers[] = L"Accept: application/vnd.github+json";
        for (unsigned page = 1; page <= 50; ++page)
        {
            auto url = L"https://api.github.com/repos/" + std::wstring(Repo) + L"/releases?per_page=30&page=" + std::to_wstring(page);
            HttpResponse response;
            std::string body;
            std::wstring pageError;
            for (int attempt = 0; ; ++attempt)
            {
                // 连接 api.github.com 可能被中间网络直接重置，重试几次通常能过
                if (attempt) ::Sleep(300u * static_cast<DWORD>(attempt));
                response = HttpResponse{};
                body.clear();
                if (!Get(session.get(), url, headers, response, pageError, false))
                {
                    if (attempt < 3 && Retryable(response.winError)) continue;
                    result.error = pageError;
                    return result;
                }
                if (response.status != 200) break;
                bool readOk = true;
                char buffer[16384];
                for (;;)
                {
                    if (::GetTickCount64() >= deadline)
                    {
                        result.error = L"读取 GitHub 发布列表超时。";
                        return result;
                    }
                    DWORD read{};
                    if (!::WinHttpReadData(response.request.get(), buffer, sizeof(buffer), &read))
                    {
                        response.winError = ::GetLastError();
                        pageError = HttpError(response.winError);
                        readOk = false;
                        break;
                    }
                    if (!read) break;
                    if (body.size() + read > 8 * 1024 * 1024)
                    {
                        result.error = L"GitHub 发布列表超过大小上限。";
                        return result;
                    }
                    body.append(buffer, read);
                }
                if (readOk) break;
                if (attempt < 3 && Retryable(response.winError)) continue;
                result.error = pageError;
                return result;
            }
            if (response.status != 200)
            {
                result.retryUntil = RateLimitRetry(response);
                result.error = result.retryUntil ? L"GitHub 限制了更新请求，请稍后重试。" :
                    L"GitHub 返回 HTTP " + std::to_wstring(response.status) + L"。";
                return result;
            }
            if (!ReadReleasePage(body, current, result.release))
                return { {}, L"无法解析 GitHub 发布列表。" };
            if (response.Header(WINHTTP_QUERY_CUSTOM, L"Link").find(L"rel=\"next\"") == std::wstring::npos)
                return result;
        }
        return { {}, L"GitHub 发布列表超过可检查的页数。" };
    }

    inline std::wstring DownloadPackage(Release const& release, std::wstring const& path)
    {
        if (!release.CanVerify()) return L"发行版缺少有效的安装包校验信息。";
        std::wstring error;
        auto session = UpdateSession(error);
        if (!session) return error;
        auto url = release.DownloadUrl();
        auto deadline = ::GetTickCount64() + 600'000;
        for (unsigned redirects = 0; redirects <= 4; ++redirects)
        {
            HttpResponse response;
            for (int attempt = 0; ; ++attempt)
            {
                if (attempt) ::Sleep(300u * static_cast<DWORD>(attempt));
                response = HttpResponse{};
                if (Get(session.get(), url, WINHTTP_NO_ADDITIONAL_HEADERS, response, error, true)) break;
                if (attempt < 3 && Retryable(response.winError)) continue;
                return error;
            }
            if (response.status == 301 || response.status == 302 || response.status == 303 ||
                response.status == 307 || response.status == 308)
            {
                url = response.Header(WINHTTP_QUERY_LOCATION);
                continue;
            }
            if (response.status != 200)
                return L"安装包下载失败（HTTP " + std::to_wstring(response.status) + L"）。";

            auto file = OpenFile(path, GENERIC_WRITE, 0, CREATE_NEW);
            if (!file) return L"无法在本地缓存中创建安装包。";
            uint64_t size = 0;
            char buffer[65536];
            for (;;)
            {
                if (::GetTickCount64() >= deadline) return L"安装包下载超时。";
                DWORD read{}, written{};
                if (!::WinHttpReadData(response.request.get(), buffer, sizeof(buffer), &read))
                    return HttpError(::GetLastError());
                if (!read) break;
                size += read;
                if (size > release.size) return L"安装包大小与 GitHub 记录不一致。";
                if (!::WriteFile(file.get(), buffer, read, &written, nullptr) || written != read)
                    return L"无法写入安装包，请检查磁盘空间和权限。";
            }
            if (size != release.size) return L"安装包下载不完整。";
            file.reset();
            file = OpenFile(path, GENERIC_READ, FILE_SHARE_READ);
            if (!VerifyPackage(file.get(), release.size, release.digest))
                return L"安装包 SHA-256 校验失败。";
            if (FileVersion(path) != release.number) return L"安装包版本与发行标签不一致。";
            return {};
        }
        return L"GitHub 安装包重定向次数过多。";
    }
}
