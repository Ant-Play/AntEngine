#pragma once

#include "AssetData.h"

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
    enum class AssetDiagnosticSeverity
    {
        Warning,
        Error,
    };

    struct AssetDiagnostic final
    {
        AssetDiagnosticSeverity m_Severity = AssetDiagnosticSeverity::Warning;
        std::string m_Message;
        std::filesystem::path m_SourceFile;
        AssetPath m_AssetPath;
    };

    struct AssetContentRoot final
    {
        std::string m_Name;
        std::filesystem::path m_Path;
    };

    struct AssetRegistryScanResult final
    {
        bool m_bPublished = false;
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

        [[nodiscard]] const AssetData* FindById(const AssetId& id) const noexcept;
        [[nodiscard]] const AssetData* FindByPath(const AssetPath& path) const noexcept;
        [[nodiscard]] std::vector<AssetData> GetAssetsByType(AssetType type) const;
        [[nodiscard]] std::vector<AssetData> EnumerateAssets() const;
        [[nodiscard]] std::vector<AssetReference> GetDependencies(const AssetPath& path) const;
        [[nodiscard]] const std::vector<AssetDiagnostic>& GetDiagnostics() const noexcept;
        [[nodiscard]] std::uint64_t GetRevision() const noexcept;
        [[nodiscard]] bool IsMutationActive() const noexcept;

    private:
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
        DirectoryAccessProbe m_DirectoryAccessProbe;
        ScanOperationProbe m_ScanOperationProbe;
        std::uint64_t m_Revision = 0;
        bool m_bMutationActive = false;
    };
}
