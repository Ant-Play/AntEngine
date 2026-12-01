#include "AssetImporter.h"
#include "GameBuild.h"
#include "IO/NativeIoPath.h"
#include "Serialization/Json.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <stdexcept>

namespace Ant::GameBuild
{
    namespace fs = std::filesystem;

    namespace
    {
        std::optional<std::array<unsigned, 3>> Version(std::string_view text)
        {
            std::array<unsigned, 3> version{};
            for (std::size_t i = 0; i < version.size(); ++i)
            {
                const auto sep = text.find('.');
                const auto item = text.substr(0, sep);
                const auto parsed =
                    std::from_chars(item.data(), item.data() + item.size(), version[i]);
                if (item.empty() || parsed.ec != std::errc{} ||
                    parsed.ptr != item.data() + item.size())
                    return std::nullopt;
                if (i + 1 == version.size())
                    return sep == text.npos ? std::optional(version) : std::nullopt;
                if (sep == text.npos)
                    return std::nullopt;
                text.remove_prefix(sep + 1);
            }
            return std::nullopt;
        }
    } // namespace

    std::vector<std::pair<std::string, fs::path>> PrivateRuntimeFiles(const fs::path& dotnetRoot,
                                                                      const fs::path& runtimeConfig)
    {
        const auto text = Asset::ReadAssetSourceFile(Core::ToNativeIoPath(runtimeConfig));
        if (!text)
            throw std::runtime_error(text.GetError());
        const auto json = Json::Parse(text.GetValue(), "managed runtime configuration");
        if (!json)
            throw std::runtime_error("could not read managed runtime framework");
        const auto& framework = json.GetValue()
                                    .GetObject()
                                    .at("runtimeOptions")
                                    .GetObject()
                                    .at("framework")
                                    .GetObject();
        if (framework.at("name").GetString() != "Microsoft.NETCore.App")
            throw std::runtime_error("private deployment requires Microsoft.NETCore.App");
        const auto expected = Version(framework.at("version").GetString());
        if (!expected)
            throw std::runtime_error("unsupported framework version");
        const auto root = fs::canonical(Core::ToNativeIoPath(fs::absolute(dotnetRoot)));
        const auto parent = root / "shared" / "Microsoft.NETCore.App";
        std::optional<std::array<unsigned, 3>> best;
        fs::path shared;
        for (const auto& entry : fs::directory_iterator(parent))
        {
            if (!entry.is_directory())
                continue;
            const auto candidate = Version(entry.path().filename().string());
            if (candidate && (*candidate)[0] == (*expected)[0] &&
                (*candidate)[1] == (*expected)[1] && *candidate >= *expected &&
                (!best || *candidate > *best))
            {
                best = candidate;
                shared = entry.path();
            }
        }
        if (!best)
            throw std::runtime_error("the .NET root does not contain the requested framework");
        std::vector<std::pair<std::string, fs::path>> files;
        const auto append = [&](const fs::path& file) {
            const auto actual = fs::canonical(file);
            auto relative = actual.lexically_relative(root);
            if (relative.empty() || *relative.begin() == ".." || !fs::is_regular_file(actual))
                throw std::runtime_error("invalid private framework file " + file.string());
            files.emplace_back("dotnet/" + relative.generic_string(), actual);
        };
        for (const auto& entry : fs::recursive_directory_iterator(shared))
            if (entry.is_regular_file())
                append(entry.path());
        append(root / "host" / "fxr" / shared.filename() / "hostfxr.dll");
        append(root / "LICENSE.txt");
        append(root / "ThirdPartyNotices.txt");
        return files;
    }
} // namespace Ant::GameBuild
