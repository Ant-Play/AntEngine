#pragma once

#include "RuntimePackage.h"

#include <functional>

namespace Ant::GameBuild
{
    struct CookedAsset final
    {
        std::string m_Bytes;
        std::vector<Ant::Game::AssetDependency> m_Dependencies;
    };

    class DerivedAssetCache final
    {
      public:
        explicit DerivedAssetCache(std::filesystem::path directory);
        [[nodiscard]] CookedAsset GetOrBuild(const Ant::Asset::AssetData& asset,
                                             std::string_view sourceHash,
                                             std::string_view metadataHash,
                                             const std::function<CookedAsset()>& build);
        [[nodiscard]] std::size_t Builds() const noexcept
        {
            return m_Builds;
        }
        [[nodiscard]] std::size_t Hits() const noexcept
        {
            return m_Hits;
        }
        [[nodiscard]] const std::filesystem::path& Directory() const noexcept
        {
            return m_Directory;
        }

      private:
        std::filesystem::path m_Directory;
        std::string m_ToolHash;
        std::size_t m_Builds = 0;
        std::size_t m_Hits = 0;
    };

    struct CookProfile final
    {
        struct File
        {
            std::string m_Source, m_Path;
        };
        struct Managed
        {
            std::string m_Project, m_Assembly;
            std::vector<std::string> m_Inputs;
        };
        std::vector<std::string> m_Scenes;
        std::vector<File> m_Files;
        std::optional<Managed> m_Managed;
        [[nodiscard]] static CookProfile Load(const std::filesystem::path& project);
    };

    [[nodiscard]] std::vector<std::pair<std::string, std::filesystem::path>> PrivateRuntimeFiles(
        const std::filesystem::path& dotnetRoot, const std::filesystem::path& runtimeConfig);

    // Validates a declared project-relative path and keeps source path resolution out of
    // AntRuntime.
    [[nodiscard]] std::filesystem::path ResolveProjectInput(const std::filesystem::path& root,
                                                            const std::string& relative);
    struct ManagedPublishResult final
    {
        std::filesystem::path m_Assembly;
        std::filesystem::path m_RuntimeConfig;
        std::filesystem::path m_Dependencies;
        bool m_bCacheHit = false;
    };

    [[nodiscard]] std::filesystem::path DefaultCacheDirectory(const std::filesystem::path& projectRoot);
    [[nodiscard]] ManagedPublishResult PublishManagedGame(
        const CookProfile::Managed& game, const std::filesystem::path& projectRoot,
        const std::filesystem::path& cacheDirectory);
} // namespace Ant::GameBuild
