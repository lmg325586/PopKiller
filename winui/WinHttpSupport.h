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
        HttpHandle session(::WinHttpOpen(agent, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
            WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0), ::WinHttpCloseHandle);
        if (session && !::WinHttpSetTimeouts(session.get(), timeout, timeout, timeout, timeout))
        {
            DWORD error = ::GetLastError();
            session.reset();
            ::SetLastError(error);
        }
        return session;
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
