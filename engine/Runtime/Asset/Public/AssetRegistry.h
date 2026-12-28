#pragma once

#include "AssetDependencyExtractor.h"
#include "PreparedAssetRegistryUpdate.h"
#include "Templates/SharedPtr.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <system_error>
#include <vector>

namespace Ant::Asset
{
    class PreparedAssetAcquisitionPublication;

    struct AssetContentRoot final
    {
        std::string m_Name;
        std::filesystem::path m_Path;
    };

    struct AssetRegistryScanResult final
    {
        bool m_bPublished = false;
        AssetRegistryPrepareErrorCode m_FailureCode =
            AssetRegistryPrepareErrorCode::None;
        std::vector<AssetDiagnostic> m_Diagnostics;

        [[nodiscard]] bool HasFatalErrors() const noexcept { return !m_bPublished; }
    };

    class AssetRegistry final
    {
    public:
        enum class ScanOperation
        {
            InspectEntryType,
            InspectRegularFile,
            MapRelativePath,
            InspectMetadata,
        };

        struct DirectoryAccessProbeResult final
        {
            std::error_code m_Error;
            bool m_bHasEntries = false;
        };

        using DirectoryAccessProbe =
            std::function<DirectoryAccessProbeResult(const std::filesystem::path&)>;
        using ScanOperationProbe =
            std::function<std::error_code(ScanOperation, const std::filesystem::path&)>;

        AssetRegistry() = default;
        explicit AssetRegistry(
            DirectoryAccessProbe directoryAccessProbe,
            ScanOperationProbe scanOperationProbe = {});
        AssetRegistry(const AssetRegistry&) = delete;
        AssetRegistry& operator=(const AssetRegistry&) = delete;
        AssetRegistry(AssetRegistry&& other);
        AssetRegistry& operator=(AssetRegistry&& other);

        // Builds an index from an already validated runtime manifest without scanning content roots.
        [[nodiscard]] static Ant::Result<AssetRegistry, std::string> FromRuntimeEntries(
            std::vector<AssetData> entries);

        void Clear();

        template <typename TProjectContext>
        AssetRegistryScanResult ScanContentRoots(const TProjectContext& context)
        {
            std::vector<AssetContentRoot> roots;
            roots.reserve(context.GetContentRoots().size());
            for (const auto& root : context.GetContentRoots())
            {
                roots.push_back(AssetContentRoot{
                    .m_Name = root.m_Name,
                    .m_Path = root.m_Path,
                });
            }
            return ScanContentRoots(context.GetProjectName(), roots);
        }

        AssetRegistryScanResult ScanContentRoots(
            std::string projectName,
            std::vector<AssetContentRoot> roots);

        [[nodiscard]] AssetDependencyExtractorRegistrationResult
        RegisterDependencyExtractor(
            AssetType type,
            Ant::SharedPtr<const IAssetDependencyExtractor> extractor);
        [[nodiscard]] AssetRegistryPublicationPreparation PrepareContentRoots(
            std::string projectName,
            std::vector<AssetContentRoot> roots);
        [[nodiscard]] AssetRegistryPublicationPreparation PrepareAdditivePublication(
            AssetData entry,
            std::span<const std::byte> authoritativeContent = {});
        [[nodiscard]] AssetRegistryPublicationPreparation PrepareMaterialContentUpdate(
            const AssetReference& material, std::span<const std::byte> authoritativeContent);
        [[nodiscard]] AssetRegistryPublishStatus PublishPreparedPublication(
            PreparedAssetRegistryPublication&& prepared) noexcept;

        [[nodiscard]] const AssetData* FindById(const AssetId& id) const noexcept;
        [[nodiscard]] const AssetData* FindByPath(const AssetPath& path) const noexcept;
        [[nodiscard]] std::vector<AssetData> GetAssetsByType(AssetType type) const;
        [[nodiscard]] std::vector<AssetData> EnumerateAssets() const;
        [[nodiscard]] std::vector<AssetReference> GetDependencies(const AssetPath& path) const;
        [[nodiscard]] const std::vector<AssetDiagnostic>& GetDiagnostics() const noexcept;
        [[nodiscard]] std::uint64_t GetRevision() const noexcept;
        [[nodiscard]] std::uint64_t GetExtractorConfigurationRevision() const noexcept;
        [[nodiscard]] bool IsMutationActive() const noexcept;

    private:
        class PreparationLease final
        {
        public:
            PreparationLease() noexcept = default;
            PreparationLease(PreparationLease&& other) noexcept;
            PreparationLease& operator=(PreparationLease&& other) noexcept;
            ~PreparationLease() noexcept;

            PreparationLease(const PreparationLease&) = delete;
            PreparationLease& operator=(const PreparationLease&) = delete;

            [[nodiscard]] bool IsValid() const noexcept;
            [[nodiscard]] bool HadMutationViolation() const noexcept;

        private:
            explicit PreparationLease(const AssetRegistry& registry) noexcept;
            void Release() noexcept;

            const AssetRegistry* m_Registry = nullptr;

            friend class AssetManager;
            friend class AssetRegistry;
        };

        [[nodiscard]] PreparationLease AcquirePreparationLease(
            std::uint64_t expectedRevision,
            std::uint64_t expectedConfigurationRevision) const noexcept;
        [[nodiscard]] AuthoritativeAssetDependencyPreparationResult
        ExtractAuthoritativeDependenciesForPreparation(
            PreparationLease& lease,
            const AssetReference& scene,
            std::span<const std::byte> authoritativeContent,
            const PreparedAssetRegistryPublication* candidate = nullptr) const;
        [[nodiscard]] AuthoritativeAssetDependencyPreparationResult
        ExtractPathlessAuthoritativeDependenciesForPreparation(
            PreparationLease& lease,
            std::span<const std::byte> authoritativeContent) const;

        [[nodiscard]] DirectoryAccessProbeResult ProbeDirectoryAccess(
            const std::filesystem::path& directory) const;
        [[nodiscard]] std::error_code ProbeScanOperation(
            ScanOperation operation,
            const std::filesystem::path& path) const;
        void RebuildIndexes();
        void AddDiagnostic(
            AssetDiagnosticSeverity severity,
            std::string message,
            std::filesystem::path sourceFile = {},
            AssetPath assetPath = {});

        std::vector<AssetData> m_Assets;
        std::vector<AssetDiagnostic> m_Diagnostics;
        std::map<std::string, std::size_t> m_ByPath;
        std::map<AssetId, std::size_t> m_ById;
        std::map<AssetType, std::vector<std::size_t>> m_ByType;
        std::map<AssetType, Ant::SharedPtr<const IAssetDependencyExtractor>>
            m_DependencyExtractors;
        DirectoryAccessProbe m_DirectoryAccessProbe;
        ScanOperationProbe m_ScanOperationProbe;
        std::uint64_t m_Revision = 0;
        std::uint64_t m_ExtractorConfigurationRevision = 0;
        mutable bool m_bMutationActive = false;
        mutable bool m_bMutationViolation = false;
        bool m_bSuppressSuccessLog = false;

        friend class AssetManager;
        friend class PreparedAssetAcquisitionPublication;
        friend class AssetStateCommitPermit;
    };
}
