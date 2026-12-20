#pragma once

#include <windows.h>
#include <bcrypt.h>
#include <winhttp.h>
#include <array>
#include <memory>
#include <string>
#include <vector>

namespace WinHttpSupport
{
    using HttpHandle = std::unique_ptr<void, decltype(&::WinHttpCloseHandle)>;

    inline HttpHandle OpenSession(const wchar_t* agent, int timeout)
    {
        HttpHandle session(::WinHttpOpen(agent, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
            WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0), ::WinHttpCloseHandle);
        if (!session)
            session.reset(::WinHttpOpen(agent, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
        if (session && !::WinHttpSetTimeouts(session.get(), 5000, timeout, timeout, timeout))
        {
            DWORD error = ::GetLastError();
            session.reset();
            ::SetLastError(error);
        }
        return session;
    }

    // WinHTTP 不读每用户的系统代理（Windows 设置 / Clash 之类只写 WinINET 的代理项），
    // 这里显式套用当前用户的 IE/WinINET 代理，否则开了代理的用户会直连 GitHub 超时。
    inline void ApplySystemProxy(HINTERNET session, const wchar_t* probeUrl)
    {
        WINHTTP_CURRENT_USER_IE_PROXY_CONFIG ie{};
        if (!::WinHttpGetIEProxyConfigForCurrentUser(&ie)) return;
        if (ie.lpszProxy) {
            WINHTTP_PROXY_INFO info{};
            info.dwAccessType = WINHTTP_ACCESS_TYPE_NAMED_PROXY;
            info.lpszProxy = ie.lpszProxy;
            info.lpszProxyBypass = ie.lpszProxyBypass;
            ::WinHttpSetOption(session, WINHTTP_OPTION_PROXY, &info, sizeof(info));
        }
        else if (probeUrl && (ie.fAutoDetect || ie.lpszAutoConfigUrl)) {
            WINHTTP_AUTOPROXY_OPTIONS opts{};
            opts.dwAutoDetectFlags = ie.fAutoDetect ? (WINHTTP_AUTO_DETECT_TYPE_DHCP | WINHTTP_AUTO_DETECT_TYPE_DNS_A) : 0;
            opts.lpszAutoConfigUrl = ie.lpszAutoConfigUrl;
            opts.dwFlags = (ie.fAutoDetect ? WINHTTP_AUTOPROXY_AUTO_DETECT : 0) |
                (ie.lpszAutoConfigUrl ? WINHTTP_AUTOPROXY_CONFIG_URL : 0);
            opts.fAutoLogonIfChallenged = TRUE;
            WINHTTP_PROXY_INFO info{};
            if (::WinHttpGetProxyForUrl(session, probeUrl, &opts, &info)) {
                ::WinHttpSetOption(session, WINHTTP_OPTION_PROXY, &info, sizeof(info));
                if (info.lpszProxy) ::GlobalFree(info.lpszProxy);
                if (info.lpszProxyBypass) ::GlobalFree(info.lpszProxyBypass);
            }
        }
        if (ie.lpszAutoConfigUrl) ::GlobalFree(ie.lpszAutoConfigUrl);
        if (ie.lpszProxy) ::GlobalFree(ie.lpszProxy);
        if (ie.lpszProxyBypass) ::GlobalFree(ie.lpszProxyBypass);
    }

    inline bool EnableTls12(HINTERNET session)
    {
        DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
        return ::WinHttpSetOption(session, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols)) != FALSE;
    }

    class Sha256
    {
    public:
        Sha256()
        {
            if (::BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0) return;
            DWORD length{}, written{};
            if (::BCryptGetProperty(algorithm, BCRYPT_OBJECT_LENGTH,
                reinterpret_cast<PUCHAR>(&length), sizeof(length), &written, 0) < 0) return;
            object.resize(length);
            if (::BCryptCreateHash(algorithm, &hash, object.data(), length, nullptr, 0, 0) < 0)
                hash = nullptr;
        }

        Sha256(Sha256 const&) = delete;
        Sha256& operator=(Sha256 const&) = delete;
        ~Sha256()
        {
            if (hash) ::BCryptDestroyHash(hash);
            if (algorithm) ::BCryptCloseAlgorithmProvider(algorithm, 0);
        }

        bool Add(void const* data, ULONG length) const
        {
            return hash && ::BCryptHashData(hash, static_cast<PUCHAR>(const_cast<void*>(data)), length, 0) >= 0;
        }

        std::string Finish() const
        {
            std::array<UCHAR, 32> digest{};
            if (!hash || ::BCryptFinishHash(hash, digest.data(), static_cast<ULONG>(digest.size()), 0) < 0) return {};
            constexpr char hex[] = "0123456789abcdef";
            std::string value;
            for (auto byte : digest)
            {
                value.push_back(hex[byte >> 4]);
                value.push_back(hex[byte & 15]);
            }
            return value;
        }

    private:
        BCRYPT_ALG_HANDLE algorithm{};
        BCRYPT_HASH_HANDLE hash{};
        std::vector<UCHAR> object;
    };
}
