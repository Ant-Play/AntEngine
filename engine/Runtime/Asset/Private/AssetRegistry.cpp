#include "AssetRegistry.h"

#include "AssetMetadata.h"
#include "Logging/Log.h"

#include <algorithm>
#include <cctype>
#include <system_error>

namespace Ant::Asset
{
    ANT_DEFINE_LOG_CATEGORY_STATIC(LogAssetRegistry, Log, VeryVerbose);

    namespace
    {
        bool IsRecognizedAssetFile(const std::filesystem::path& path)
        {
            return InferAssetTypeFromExtension(path) != AssetType::Unknown;
        }

        std::filesystem::path MetadataPathForSource(const std::filesystem::path& sourceFile)
        {
            return sourceFile.parent_path() / (sourceFile.stem().string() + ".antmeta");
        }
    }

    void AssetRegistry::Clear()
    {
        m_Assets.clear();
        m_Diagnostics.clear();
        m_ByPath.clear();
        m_ById.clear();
        m_ByType.clear();
    }

    void AssetRegistry::ScanContentRoots(std::string projectName, std::vector<AssetContentRoot> roots)
    {
        Clear();

        std::size_t scannedFileCount = 0;
        for (const AssetContentRoot& root : roots)
        {
            std::error_code existsError;
            if (!std::filesystem::exists(root.m_Path, existsError))
            {
                AddDiagnostic(
                    AssetDiagnosticSeverity::Error,
                    "content root does not exist: " + root.m_Path.string(),
                    root.m_Path);
                continue;
            }

            for (std::filesystem::recursive_directory_iterator it(root.m_Path), end; it != end; ++it)
            {
                if (!it->is_regular_file())
                {
                    continue;
                }

                const std::filesystem::path sourceFile = it->path();
                if (!IsRecognizedAssetFile(sourceFile))
                {
                    continue;
                }

                ++scannedFileCount;
                const std::filesystem::path relativePath = std::filesystem::relative(sourceFile, root.m_Path);
                Ant::Result<AssetPath, std::string> assetPath =
                    AssetPath::FromRootAndRelativePath(root.m_Name, relativePath.generic_string());
                if (!assetPath.HasValue())
                {
                    AddDiagnostic(AssetDiagnosticSeverity::Error, assetPath.GetError(), sourceFile);
                    continue;
                }

                AssetData data;
                data.m_Path = assetPath.GetValue();
                data.m_Type = InferAssetTypeFromExtension(sourceFile);
                data.m_SourceFile = sourceFile;
                data.m_DisplayName = sourceFile.stem().string();

                const std::filesystem::path metadataPath = MetadataPathForSource(sourceFile);
                if (std::filesystem::exists(metadataPath))
                {
                    AssetMetadataLoadResult metadata = AssetMetadataSerializer::LoadFromFile(metadataPath);
                    if (metadata.IsValid())
                    {
                        data.m_Id = metadata.m_Metadata.m_Id;
                        data.m_Tags = std::move(metadata.m_Metadata.m_Tags);
                        data.m_Dependencies = std::move(metadata.m_Metadata.m_Dependencies);
                        data.m_bHasPersistentMetadata = true;
                        if (metadata.m_Metadata.m_Type != data.m_Type)
                        {
                            AddDiagnostic(
                                AssetDiagnosticSeverity::Error,
                                "metadata type mismatch for " + data.m_Path.ToString(),
                                metadataPath,
                                data.m_Path);
                        }
                    }
                    else
                    {
                        AddDiagnostic(AssetDiagnosticSeverity::Error, metadata.GetErrorMessage(), metadataPath, data.m_Path);
                    }
                }
                else
                {
                    AddDiagnostic(
                        AssetDiagnosticSeverity::Warning,
                        "missing persistent metadata for " + data.m_Path.ToString(),
                        sourceFile,
                        data.m_Path);
                }

                m_Assets.push_back(std::move(data));
            }
        }

        std::sort(
            m_Assets.begin(),
            m_Assets.end(),
            [](const AssetData& left, const AssetData& right)
            {
                if (left.m_Path.ToString() != right.m_Path.ToString())
                {
                    return left.m_Path.ToString() < right.m_Path.ToString();
                }
                return left.m_DisplayName < right.m_DisplayName;
            });
        RebuildIndexes();

        const std::size_t warningCount = static_cast<std::size_t>(std::count_if(
            m_Diagnostics.begin(),
            m_Diagnostics.end(),
            [](const AssetDiagnostic& diagnostic)
            {
                return diagnostic.m_Severity == AssetDiagnosticSeverity::Warning;
            }));
        const std::size_t duplicateCount = static_cast<std::size_t>(std::count_if(
            m_Diagnostics.begin(),
            m_Diagnostics.end(),
            [](const AssetDiagnostic& diagnostic)
            {
                return diagnostic.m_Message.find("duplicate") != std::string::npos;
            }));

        ANT_LOG(
            LogAssetRegistry,
            Display,
            "Asset scan complete: project={} roots={} scanned={} registered={} diagnostics={} warnings={} duplicates={}",
            projectName,
            roots.size(),
            scannedFileCount,
            m_Assets.size(),
            m_Diagnostics.size(),
            warningCount,
            duplicateCount);
    }

    const AssetData* AssetRegistry::FindById(const AssetId& id) const noexcept
    {
        if (!id.IsPersistent())
        {
            return nullptr;
        }
        const auto found = m_ById.find(id.ToString());
        return found != m_ById.end() ? &m_Assets[found->second] : nullptr;
    }

    const AssetData* AssetRegistry::FindByPath(const AssetPath& path) const noexcept
    {
        const auto found = m_ByPath.find(path.ToString());
        return found != m_ByPath.end() ? &m_Assets[found->second] : nullptr;
    }

    std::vector<AssetData> AssetRegistry::GetAssetsByType(AssetType type) const
    {
        std::vector<AssetData> assets;
        const auto found = m_ByType.find(type);
        if (found == m_ByType.end())
        {
            return assets;
        }
        assets.reserve(found->second.size());
        for (const std::size_t index : found->second)
        {
            assets.push_back(m_Assets[index]);
        }
        return assets;
    }

    std::vector<AssetData> AssetRegistry::EnumerateAssets() const
    {
        return m_Assets;
    }

    std::vector<AssetReference> AssetRegistry::GetDependencies(const AssetPath& path) const
    {
        const AssetData* data = FindByPath(path);
        return data != nullptr ? data->m_Dependencies : std::vector<AssetReference>{};
    }

    const std::vector<AssetDiagnostic>& AssetRegistry::GetDiagnostics() const noexcept
    {
        return m_Diagnostics;
    }

    void AssetRegistry::RebuildIndexes()
    {
        m_ByPath.clear();
        m_ById.clear();
        m_ByType.clear();

        for (std::size_t index = 0; index < m_Assets.size(); ++index)
        {
            const AssetData& data = m_Assets[index];
            const auto [pathIt, bInsertedPath] = m_ByPath.emplace(data.m_Path.ToString(), index);
            if (!bInsertedPath)
            {
                AddDiagnostic(
                    AssetDiagnosticSeverity::Error,
                    "duplicate asset path " + data.m_Path.ToString(),
                    data.m_SourceFile,
                    data.m_Path);
            }

            if (data.m_Id.IsPersistent())
            {
                const auto [idIt, bInsertedId] = m_ById.emplace(data.m_Id.ToString(), index);
                if (!bInsertedId)
                {
                    AddDiagnostic(
                        AssetDiagnosticSeverity::Error,
                        "duplicate persistent asset id " + data.m_Id.ToString(),
                        data.m_SourceFile,
                        data.m_Path);
                }
            }

            m_ByType[data.m_Type].push_back(index);
        }
    }

    void AssetRegistry::AddDiagnostic(
        AssetDiagnosticSeverity severity,
        std::string message,
        std::filesystem::path sourceFile,
        AssetPath assetPath)
    {
        m_Diagnostics.push_back(AssetDiagnostic{
            .m_Severity = severity,
            .m_Message = std::move(message),
            .m_SourceFile = std::move(sourceFile),
            .m_AssetPath = std::move(assetPath),
        });
    }
}
