#pragma once

#include "AssetRegistry.h"
#include "SceneDocument.h"

#include <cstddef>
#include <filesystem>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Ant::Game
{
    inline constexpr int RuntimePackageVersion = 1;
    inline constexpr int RuntimeStreamingManifestVersion = 2;
    inline constexpr std::string_view RuntimeDescriptorFile = "Runtime.antproject";
    inline constexpr std::string_view RuntimeManifestFile = "Manifest.json";
#if defined(_WIN32)
    inline constexpr std::string_view RuntimeExecutableFile = "AntRuntime.exe";
#else
    inline constexpr std::string_view RuntimeExecutableFile = "AntRuntime";
#endif

    struct RuntimeFile final
    {
        std::string m_Path;
        std::string m_Sha256;
        int m_Version = 0;
    };

    struct RuntimeAssetEntry final
    {
        Ant::Asset::AssetId m_Id;
        Ant::Asset::AssetPath m_LogicalPath;
        Ant::Asset::AssetType m_Type = Ant::Asset::AssetType::Unknown;
        RuntimeFile m_File;
        std::vector<Ant::Asset::AssetId> m_Dependencies;
        struct VirtualFiles final
        {
            RuntimeFile m_Index;
            RuntimeFile m_Pages;
        };
        std::optional<VirtualFiles> m_Virtual;
    };

    struct RuntimeManifest final
    {
        Ant::Asset::AssetId m_StartupScene;
        RuntimeFile m_Executable;
        std::optional<RuntimeFile> m_ShaderArtifact;
        std::vector<RuntimeAssetEntry> m_Assets;
        std::vector<Ant::Asset::AssetId> m_DeferredScenes;
        std::vector<RuntimeFile> m_Files;
        std::uint64_t m_MetadataBytes = 0;
        std::uint64_t m_IndexOpenMicroseconds = 0;
        std::string m_VerifiedManifestHash;
        [[nodiscard]] int GetFormatVersion() const noexcept
        {
            return m_DeferredScenes.empty() && m_Files.empty() ? RuntimePackageVersion : RuntimeStreamingManifestVersion;
        }
    };

    // Functions throw std::runtime_error with a diagnostic on invalid package data.
    [[nodiscard]] std::filesystem::path GetExecutablePath();
    [[nodiscard]] std::filesystem::path ResolveRuntimeFile(
        const std::filesystem::path& root, std::string_view relativePath);
    [[nodiscard]] std::string ComputeContentSha256(std::string_view bytes);
    [[nodiscard]] std::string ReadPackageFile(
        const std::filesystem::path& root, const RuntimeFile& file,
        std::size_t maxBytes = std::numeric_limits<std::size_t>::max());
    [[nodiscard]] int ReadCookedAssetVersion(Ant::Asset::AssetType type, std::string_view bytes);
    [[nodiscard]] std::string MakeCookedAssetPath(
        Ant::Asset::AssetId id, Ant::Asset::AssetType type);
    [[nodiscard]] bool IsProjectShaderPackageFile(std::string_view path) noexcept;

    [[nodiscard]] RuntimeManifest ReadRuntimePackage(const std::filesystem::path& root);
    void VerifyPrivateManagedRuntime(const std::filesystem::path& root, const RuntimeManifest& manifest);
    [[nodiscard]] std::string WriteRuntimeManifest(const RuntimeManifest& manifest);
    [[nodiscard]] std::string WriteRuntimeDescriptor(
        Ant::Asset::AssetId startupScene, std::string manifestSha256, int manifestVersion = RuntimePackageVersion);

    [[nodiscard]] const Ant::Asset::AssetData& ResolveAssetReference(
        const Ant::Asset::AssetRegistry& registry, const Ant::Asset::AssetReference& reference,
        Ant::Asset::AssetType expectedType = Ant::Asset::AssetType::Unknown);

    struct AssetDependency final
    {
        Ant::Asset::AssetReference m_Reference;
        Ant::Asset::AssetType m_ExpectedType = Ant::Asset::AssetType::Unknown;
    };

    [[nodiscard]] std::vector<AssetDependency> CollectSceneDependencies(
        const Ant::Serialization::SceneDocument& document);
    [[nodiscard]] Ant::Asset::AssetReference ParseScriptReference(std::string_view text);
}
