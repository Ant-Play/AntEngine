#pragma once

#include "RuntimePackage.h"

#include <functional>
#include <atomic>
#include <map>

namespace Ant::GameBuild
{
    struct CookedAsset final
    {
        std::string m_Bytes;
        std::vector<Ant::Game::AssetDependency> m_Dependencies;
        std::string m_CacheKey;
        std::string m_CacheDisposition;
        std::string m_VirtualIndex;
        std::string m_VirtualPages;
    };

    class DerivedAssetCache final
    {
      public:
        explicit DerivedAssetCache(std::filesystem::path directory);
        [[nodiscard]] CookedAsset GetOrBuild(const Ant::Asset::AssetData& asset,
                                             std::string_view sourceHash,
                                             std::string_view metadataHash,
                                             const std::function<CookedAsset()>& build,
                                             std::string_view outputVariant = {});
        [[nodiscard]] std::size_t Builds() const noexcept
        {
            return m_Builds.load(std::memory_order_relaxed);
        }
        [[nodiscard]] std::size_t Hits() const noexcept
        {
            return m_Hits.load(std::memory_order_relaxed);
        }
        [[nodiscard]] const std::filesystem::path& Directory() const noexcept
        {
            return m_Directory;
        }
        [[nodiscard]] const std::string& ToolHash() const noexcept { return m_ToolHash; }

      private:
        std::filesystem::path m_Directory;
        std::string m_ToolHash;
        std::atomic_size_t m_Builds{0};
        std::atomic_size_t m_Hits{0};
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
        [[nodiscard]] std::optional<std::filesystem::path> FindFileSource(
            const std::filesystem::path& projectRoot, std::string_view runtimePath) const;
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
        std::filesystem::path m_Schema;
        bool m_bCacheHit = false;
        std::string m_Key;
        std::string m_CompilerVersion;
        std::map<std::string, std::string> m_Inputs;
    };

    [[nodiscard]] std::filesystem::path DefaultCacheDirectory(const std::filesystem::path& projectRoot);
    [[nodiscard]] ManagedPublishResult PublishManagedGame(
        const CookProfile::Managed& game, const std::filesystem::path& projectRoot,
        const std::filesystem::path& cacheDirectory);
    [[nodiscard]] std::optional<std::filesystem::path> LastManagedComponentSchema(
        const CookProfile::Managed& game, const std::filesystem::path& cacheDirectory);
} // namespace Ant::GameBuild
