#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include "vendor/json.hpp"

namespace AppUpdate
{
    using Version = std::array<unsigned, 4>;
    inline constexpr uint64_t MaxInstallerSize = 512ull * 1024 * 1024;
    inline constexpr wchar_t Repo[] = L"lmg325586/PopKiller";
    inline constexpr char RepoA[] = "lmg325586/PopKiller";
    inline constexpr wchar_t TagPrefix[] = L"Beta-";
    inline constexpr wchar_t AssetPrefix[] = L"PopKiller-Beta";
    inline constexpr wchar_t ReleasesPage[] = L"https://github.com/lmg325586/PopKiller/releases";

    inline std::optional<Version> ParseVersion(std::string_view text)
    {
        Version version{};
        size_t part = 0;
        for (;;)
        {
            auto dot = text.find('.');
            auto digits = text.substr(0, dot);
            if (digits.empty() || digits.size() > 5 || (digits.front() == '0' && digits.size() > 1))
                return {};
            unsigned number = 0;
            for (char digit : digits)
            {
                if (digit < '0' || digit > '9') return {};
                number = number * 10 + (digit - '0');
            }
            if (number > 65535) return {};
            version[part++] = number;
            if (dot == text.npos) return part >= 2 ? std::optional<Version>(version) : std::nullopt;
            if (part == version.size()) return {};
            text.remove_prefix(dot + 1);
        }
    }

    inline bool ValidDigest(std::string_view digest)
    {
        return digest.size() == 64 && digest.find_first_not_of("0123456789abcdef") == digest.npos;
    }

    struct Release
    {
        Version number{};
        std::string version;
        std::string digest;
        uint64_t size{};

        std::wstring TagPage() const
        {
            return std::wstring(ReleasesPage) + L"/tag/" + Tag();
        }

        std::wstring DownloadUrl() const
        {
            return std::wstring(ReleasesPage) + L"/download/" + Tag() + L"/" + AssetName();
        }

        // 本仓库的发布标签与安装包命名：Beta-0.11.2 / PopKiller-Beta0.11.2-x64-setup.exe
        std::wstring Tag() const { return std::wstring(TagPrefix) + std::wstring(version.begin(), version.end()); }
        std::wstring AssetName() const { return std::wstring(AssetPrefix) + std::wstring(version.begin(), version.end()) + L"-x64-setup.exe"; }

        bool CanVerify() const { return ValidDigest(digest) && size > 0 && size <= MaxInstallerSize; }
    };

    // Pages are ordered by GitHub creation date, so compare numeric versions across all pages.
    inline bool ReadReleasePage(std::string_view body, Version current, std::optional<Release>& best)
    {
        using nlohmann::json;
        auto data = json::parse(body.begin(), body.end(), nullptr, false);
        if (!data.is_array()) return false;
        for (auto const& entry : data)
        {
            if (!entry.is_object()) continue;
            auto draft = entry.find("draft");
            auto tag = entry.find("tag_name");
            auto assets = entry.find("assets");
            if (draft == entry.end() || *draft != false || tag == entry.end() || !tag->is_string() ||
                assets == entry.end() || !assets->is_array())
                continue;
            auto const& label = tag->get_ref<std::string const&>();
            constexpr std::string_view prefix = "Beta-";
            if (label.size() <= prefix.size() || label.compare(0, prefix.size(), prefix) != 0) continue;
            std::string version = label.substr(prefix.size());
            auto number = ParseVersion(version);
            if (!number || *number <= current || (best && *number < best->number)) continue;

            auto name = "PopKiller-Beta" + version + "-x64-setup.exe";
            auto url = "https://github.com/" + std::string(RepoA) + "/releases/download/" + label + "/" + name;
            for (auto const& asset : *assets)
            {
                if (!asset.is_object() || !asset.contains("name") || asset["name"] != name ||
                    !asset.contains("state") || asset["state"] != "uploaded" ||
                    !asset.contains("browser_download_url") || asset["browser_download_url"] != url)
                    continue;
                Release release{ *number, version, {}, 0 };
                auto digest = asset.find("digest");
                if (digest != asset.end() && digest->is_string())
                {
                    auto const& value = digest->get_ref<std::string const&>();
                    if (value.compare(0, 7, "sha256:") == 0 && ValidDigest(std::string_view(value).substr(7)))
                        release.digest = value.substr(7);
                }
                auto size = asset.find("size");
                if (size != asset.end() && size->is_number_unsigned())
                    release.size = size->get<uint64_t>();
                if (!best || *number > best->number || (!best->CanVerify() && release.CanVerify()))
                    best = std::move(release);
            }
        }
        return true;
    }
}
