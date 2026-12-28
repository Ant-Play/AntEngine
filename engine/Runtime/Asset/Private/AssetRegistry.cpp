#include "AssetRegistry.h"

#include "AssetImporter.h"
#include "AssetMetadata.h"
#include "Logging/Log.h"

#include <algorithm>
#include <cctype>
#include <limits>
#include <new>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <tuple>

namespace Ant::Asset
{
    ANT_DEFINE_LOG_CATEGORY_STATIC(LogAssetRegistry, Log, VeryVerbose);

    namespace
    {
        class RegistryMutationGuard final
        {
        public:
            RegistryMutationGuard(
                bool& mutationActive,
                bool& mutationViolation) noexcept
                : m_MutationActive(mutationActive)
                , m_MutationViolation(mutationViolation)
            {
                m_MutationViolation = false;
                m_MutationActive = true;
            }

            RegistryMutationGuard(const RegistryMutationGuard&) = delete;
            RegistryMutationGuard& operator=(const RegistryMutationGuard&) = delete;

            ~RegistryMutationGuard()
            {
                m_MutationActive = false;
                m_MutationViolation = false;
            }

        private:
            bool& m_MutationActive;
            bool& m_MutationViolation;
        };

        bool IsRecognizedAssetFile(const std::filesystem::path& path)
        {
            return InferAssetTypeFromExtension(path) != AssetType::Unknown;
        }

        [[nodiscard]] bool IsStructurallyValidDependencyReference(
            const AssetReference& reference) noexcept
        {
            return reference.IsValid() && reference.GetAssetPath().IsValid();
        }

        std::filesystem::path MetadataPathForSource(const std::filesystem::path& sourceFile)
        {
            return sourceFile.parent_path() / (sourceFile.stem().string() + ".antmeta");
        }

        std::string DescribeFilesystemError(
            std::string_view operation,
            const std::filesystem::path& path,
            const std::error_code& error)
        {
            return std::string(operation) + " " + path.string() + ": " + error.message();
        }

        void SortDiagnostics(std::vector<AssetDiagnostic>& diagnostics)
        {
            std::sort(
                diagnostics.begin(),
                diagnostics.end(),
                [](const AssetDiagnostic& left, const AssetDiagnostic& right)
                {
                    const std::string leftSource = left.m_SourceFile.generic_string();
                    const std::string rightSource = right.m_SourceFile.generic_string();
                    if (leftSource != rightSource)
                    {
                        return leftSource < rightSource;
                    }

                    const std::string leftAssetPath = left.m_AssetPath.ToString();
                    const std::string rightAssetPath = right.m_AssetPath.ToString();
                    if (leftAssetPath != rightAssetPath)
                    {
                        return leftAssetPath < rightAssetPath;
                    }
                    if (left.m_Severity != right.m_Severity)
                    {
                        return left.m_Severity < right.m_Severity;
                    }
                    return left.m_Message < right.m_Message;
                });
        }

        [[nodiscard]] std::uint64_t NextRevision(std::uint64_t revision) noexcept
        {
            return revision == std::numeric_limits<std::uint64_t>::max() ? 1 : revision + 1;
        }

        [[nodiscard]] bool IsDuplicateIdentityDiagnostic(const AssetDiagnostic& diagnostic)
        {
            return diagnostic.m_Message.starts_with("duplicate asset path ") ||
                diagnostic.m_Message.starts_with("duplicate persistent asset id ");
        }
    }

    AssetRegistry::AssetRegistry(
        DirectoryAccessProbe directoryAccessProbe,
        ScanOperationProbe scanOperationProbe)
        : m_DirectoryAccessProbe(std::move(directoryAccessProbe))
        , m_ScanOperationProbe(std::move(scanOperationProbe))
    {
    }

    AssetRegistry::AssetRegistry(AssetRegistry&& other)
    {
        if (other.m_bMutationActive)
        {
            other.m_bMutationViolation = true;
            throw std::logic_error("cannot move an AssetRegistry while a mutation is active");
        }

        m_Assets.swap(other.m_Assets);
        m_Diagnostics.swap(other.m_Diagnostics);
        m_ByPath.swap(other.m_ByPath);
        m_ById.swap(other.m_ById);
        m_ByType.swap(other.m_ByType);
        m_DependencyExtractors.swap(other.m_DependencyExtractors);
        m_DirectoryAccessProbe.swap(other.m_DirectoryAccessProbe);
        m_ScanOperationProbe.swap(other.m_ScanOperationProbe);
        m_bSuppressSuccessLog = other.m_bSuppressSuccessLog;
        m_Revision = other.m_Revision;
        m_ExtractorConfigurationRevision = other.m_ExtractorConfigurationRevision;
        other.m_Revision = NextRevision(other.m_Revision);
        other.m_ExtractorConfigurationRevision =
            NextRevision(other.m_ExtractorConfigurationRevision);
        other.m_bSuppressSuccessLog = false;
    }

    AssetRegistry& AssetRegistry::operator=(AssetRegistry&& other)
    {
        if (this == &other)
        {
            return *this;
        }
        if (m_bMutationActive || other.m_bMutationActive)
        {
            m_bMutationViolation = m_bMutationActive;
            other.m_bMutationViolation = other.m_bMutationActive;
            throw std::logic_error("cannot move an AssetRegistry while a mutation is active");
        }

        const std::uint64_t destinationRevision = NextRevision(m_Revision);
        const std::uint64_t sourceRevision = NextRevision(other.m_Revision);
        const std::uint64_t destinationConfigurationRevision =
            NextRevision(m_ExtractorConfigurationRevision);
        const std::uint64_t sourceConfigurationRevision =
            NextRevision(other.m_ExtractorConfigurationRevision);
        m_Assets.swap(other.m_Assets);
        m_Diagnostics.swap(other.m_Diagnostics);
        m_ByPath.swap(other.m_ByPath);
        m_ById.swap(other.m_ById);
        m_ByType.swap(other.m_ByType);
        m_DependencyExtractors.swap(other.m_DependencyExtractors);
        m_DirectoryAccessProbe.swap(other.m_DirectoryAccessProbe);
        m_ScanOperationProbe.swap(other.m_ScanOperationProbe);
        std::swap(m_bSuppressSuccessLog, other.m_bSuppressSuccessLog);
        m_Revision = destinationRevision;
        other.m_Revision = sourceRevision;
        m_ExtractorConfigurationRevision = destinationConfigurationRevision;
        other.m_ExtractorConfigurationRevision = sourceConfigurationRevision;
        return *this;
    }

    void AssetRegistry::Clear()
    {
        if (m_bMutationActive)
        {
            m_bMutationViolation = true;
            return;
        }
        m_Assets.clear();
        m_Diagnostics.clear();
        m_ByPath.clear();
        m_ById.clear();
        m_ByType.clear();
        m_Revision = NextRevision(m_Revision);
    }

    AssetRegistryScanResult AssetRegistry::ScanContentRoots(
        std::string projectName,
        std::vector<AssetContentRoot> roots) try
    {
        if (m_bMutationActive)
        {
            m_bMutationViolation = true;
            return AssetRegistryScanResult{
                .m_FailureCode = AssetRegistryPrepareErrorCode::RegistryBusy,
                .m_Diagnostics = std::vector<AssetDiagnostic>{
                    AssetDiagnostic{
                        .m_Severity = AssetDiagnosticSeverity::Error,
                        .m_Message = "reentrant asset registry scan is not allowed",
                    },
                },
            };
        }
        RegistryMutationGuard mutationGuard(
            m_bMutationActive,
            m_bMutationViolation);
        AssetRegistry staging;
        const auto makeFatalResult = [&staging](
                                         AssetRegistryPrepareErrorCode code)
        {
            AssetDiagnostic fatalDiagnostic = std::move(staging.m_Diagnostics.back());
            staging.m_Diagnostics.pop_back();
            SortDiagnostics(staging.m_Diagnostics);
            std::vector<AssetDiagnostic> diagnostics;
            diagnostics.reserve(staging.m_Diagnostics.size() + 1);
            diagnostics.push_back(std::move(fatalDiagnostic));
            for (AssetDiagnostic& diagnostic : staging.m_Diagnostics)
            {
                diagnostics.push_back(std::move(diagnostic));
            }
            return AssetRegistryScanResult{
                .m_FailureCode = code,
                .m_Diagnostics = std::move(diagnostics),
            };
        };

        std::size_t scannedFileCount = 0;
        for (const AssetContentRoot& root : roots)
        {
            std::error_code existsError;
            const bool bRootExists = std::filesystem::exists(root.m_Path, existsError);
            if (existsError)
            {
                staging.AddDiagnostic(
                    AssetDiagnosticSeverity::Error,
                    DescribeFilesystemError("could not access content root", root.m_Path, existsError),
                    root.m_Path);
                return makeFatalResult(AssetRegistryPrepareErrorCode::InvalidRoot);
            }
            if (!bRootExists)
            {
                staging.AddDiagnostic(
                    AssetDiagnosticSeverity::Error,
                    "content root does not exist: " + root.m_Path.string(),
                    root.m_Path);
                return makeFatalResult(AssetRegistryPrepareErrorCode::InvalidRoot);
            }

            std::error_code directoryError;
            const bool bRootIsDirectory = std::filesystem::is_directory(root.m_Path, directoryError);
            if (directoryError)
            {
                staging.AddDiagnostic(
                    AssetDiagnosticSeverity::Error,
                    DescribeFilesystemError("could not inspect content root", root.m_Path, directoryError),
                    root.m_Path);
                return makeFatalResult(AssetRegistryPrepareErrorCode::InvalidRoot);
            }
            if (!bRootIsDirectory)
            {
                const std::error_code notDirectoryError = std::make_error_code(std::errc::not_a_directory);
                staging.AddDiagnostic(
                    AssetDiagnosticSeverity::Error,
                    DescribeFilesystemError("content root is not a directory", root.m_Path, notDirectoryError),
                    root.m_Path);
                return makeFatalResult(AssetRegistryPrepareErrorCode::InvalidRoot);
            }

            const DirectoryAccessProbeResult rootAccess = ProbeDirectoryAccess(root.m_Path);
            if (rootAccess.m_Error)
            {
                staging.AddDiagnostic(
                    AssetDiagnosticSeverity::Error,
                    DescribeFilesystemError("could not access content root", root.m_Path, rootAccess.m_Error),
                    root.m_Path);
                return makeFatalResult(AssetRegistryPrepareErrorCode::InvalidRoot);
            }

            std::error_code iteratorError;
            std::filesystem::recursive_directory_iterator it(
                root.m_Path,
                std::filesystem::directory_options::skip_permission_denied,
                iteratorError);
            if (iteratorError)
            {
                staging.AddDiagnostic(
                    AssetDiagnosticSeverity::Error,
                    DescribeFilesystemError("could not enumerate content root", root.m_Path, iteratorError),
                    root.m_Path);
                return makeFatalResult(AssetRegistryPrepareErrorCode::InvalidRoot);
            }

            const std::filesystem::recursive_directory_iterator end;
            if (rootAccess.m_bHasEntries && it == end)
            {
                const std::error_code skippedError = std::make_error_code(std::errc::io_error);
                staging.AddDiagnostic(
                    AssetDiagnosticSeverity::Error,
                    DescribeFilesystemError(
                        "content root changed or was skipped during scan",
                        root.m_Path,
                        skippedError),
                    root.m_Path);
                return makeFatalResult(AssetRegistryPrepareErrorCode::InvalidRoot);
            }
            while (it != end)
            {
                const std::filesystem::path entryPath = it->path();
                const int entryDepth = it.depth();
                bool bExpectedDescent = false;
                std::error_code entryTypeError =
                    ProbeScanOperation(ScanOperation::InspectEntryType, entryPath);
                std::filesystem::file_status entryType;
                if (!entryTypeError)
                {
                    entryType = it->symlink_status(entryTypeError);
                }
                if (entryTypeError)
                {
                    staging.AddDiagnostic(
                        AssetDiagnosticSeverity::Error,
                        DescribeFilesystemError("could not inspect content entry", entryPath, entryTypeError),
                        entryPath);
                    return makeFatalResult(
                        AssetRegistryPrepareErrorCode::FilesystemFailure);
                }
                else if (std::filesystem::is_directory(entryType))
                {
                    const DirectoryAccessProbeResult childAccess = ProbeDirectoryAccess(entryPath);
                    if (childAccess.m_Error)
                    {
                        staging.AddDiagnostic(
                            AssetDiagnosticSeverity::Error,
                            DescribeFilesystemError(
                                "could not access content directory",
                            entryPath,
                            childAccess.m_Error),
                        entryPath);
                        return makeFatalResult(
                            AssetRegistryPrepareErrorCode::FilesystemFailure);
                    }
                    bExpectedDescent = childAccess.m_bHasEntries;
                }
                else
                {
                    std::error_code regularFileError =
                        ProbeScanOperation(ScanOperation::InspectRegularFile, entryPath);
                    const bool bIsRegularFile =
                        !regularFileError && it->is_regular_file(regularFileError);
                    if (regularFileError)
                    {
                        staging.AddDiagnostic(
                            AssetDiagnosticSeverity::Error,
                            DescribeFilesystemError(
                                "could not inspect content entry",
                                entryPath,
                                regularFileError),
                            entryPath);
                        return makeFatalResult(
                            AssetRegistryPrepareErrorCode::FilesystemFailure);
                    }
                    else if (bIsRegularFile && IsRecognizedAssetFile(entryPath))
                    {
                        ++scannedFileCount;
                        std::error_code relativeError =
                            ProbeScanOperation(ScanOperation::MapRelativePath, entryPath);
                        std::filesystem::path relativePath;
                        if (!relativeError)
                        {
                            relativePath =
                                std::filesystem::relative(entryPath, root.m_Path, relativeError);
                        }
                        if (relativeError)
                        {
                            staging.AddDiagnostic(
                                AssetDiagnosticSeverity::Error,
                                DescribeFilesystemError("could not map asset source", entryPath, relativeError),
                                entryPath);
                            return makeFatalResult(
                                AssetRegistryPrepareErrorCode::InvalidAssetPath);
                        }
                        else
                        {
                            Ant::Result<AssetPath, std::string> assetPath =
                                AssetPath::FromRootAndRelativePath(root.m_Name, relativePath.generic_string());
                            if (!assetPath.HasValue())
                            {
                                staging.AddDiagnostic(
                                    AssetDiagnosticSeverity::Error,
                                    assetPath.GetError(),
                                    entryPath);
                                return makeFatalResult(
                                    AssetRegistryPrepareErrorCode::InvalidAssetPath);
                            }
                            else
                            {
                                AssetData data;
                                data.m_Path = assetPath.GetValue();
                                data.m_Type = InferAssetTypeFromExtension(entryPath);
                                data.m_SourceFile = entryPath;
                                data.m_DisplayName = entryPath.stem().string();
                                const auto extractorIt = m_DependencyExtractors.find(data.m_Type);

                                const std::filesystem::path metadataPath = MetadataPathForSource(entryPath);
                                std::error_code metadataExistsError =
                                    ProbeScanOperation(ScanOperation::InspectMetadata, metadataPath);
                                const bool bMetadataExists =
                                    !metadataExistsError &&
                                    std::filesystem::exists(metadataPath, metadataExistsError);
                                if (metadataExistsError)
                                {
                                    staging.AddDiagnostic(
                                        AssetDiagnosticSeverity::Error,
                                        DescribeFilesystemError(
                                            "could not inspect asset metadata",
                                            metadataPath,
                                            metadataExistsError),
                                        metadataPath,
                                        data.m_Path);
                                    return makeFatalResult(
                                        AssetRegistryPrepareErrorCode::MetadataIoFailure);
                                }
                                else if (bMetadataExists)
                                {
                                    using DependencySource = AssetMetadataSerializer::DependencySource;
                                    auto metadata = AssetMetadataSerializer::LoadFromFile(metadataPath,
                                        extractorIt == m_DependencyExtractors.end() ? DependencySource::Sidecar
                                                                                   : DependencySource::AssetContent);
                                    if (metadata.IsValid())
                                    {
                                        data.m_Id = metadata.m_Metadata.m_Id;
                                        data.m_Tags = std::move(metadata.m_Metadata.m_Tags);
                                        data.m_Dependencies = std::move(metadata.m_Metadata.m_Dependencies);
                                        data.m_bHasPersistentMetadata = true;
                                        if (metadata.m_Metadata.m_Type != data.m_Type)
                                        {
                                            staging.AddDiagnostic(
                                                AssetDiagnosticSeverity::Error,
                                                "metadata type mismatch for " + data.m_Path.ToString(),
                                                metadataPath,
                                                data.m_Path);
                                        }
                                    }
                                    else
                                    {
                                        staging.AddDiagnostic(
                                            AssetDiagnosticSeverity::Error,
                                            metadata.GetErrorMessage(),
                                            metadataPath,
                                            data.m_Path);
                                        if (metadata.IsIoFailure())
                                        {
                                            return makeFatalResult(
                                                AssetRegistryPrepareErrorCode::MetadataIoFailure);
                                        }
                                    }
                                }
                                if (extractorIt != m_DependencyExtractors.end())
                                {
                                    auto content = ReadAssetSourceFile(entryPath);
                                    if (!content.HasValue())
                                    {
                                        staging.AddDiagnostic(
                                            AssetDiagnosticSeverity::Error,
                                            content.GetError(),
                                            entryPath,
                                            data.m_Path);
                                        return makeFatalResult(
                                            AssetRegistryPrepareErrorCode::
                                                DependencyOpenFailure);
                                    }

                                    const auto authoritativeContent = std::as_bytes(std::span(content.GetValue()));
                                    if (data.m_Type == AssetType::Material)
                                        data.m_MaterialSourceDigest = Ant::ComputeSha256(authoritativeContent);
                                    try
                                    {
                                        AssetContentDescriptionResult extraction =
                                            extractorIt->second->DescribeContent(
                                                AssetDependencyExtractionRequest{
                                                    .m_AssetData = data,
                                                    .m_AuthoritativeContent =
                                                        authoritativeContent,
                                                });
                                        if (m_bMutationViolation)
                                        {
                                            staging.AddDiagnostic(
                                                AssetDiagnosticSeverity::Error,
                                                "dependency extractor attempted Registry mutation for " +
                                                    data.m_Path.ToString(),
                                                entryPath,
                                                data.m_Path);
                                            return makeFatalResult(AssetRegistryPrepareErrorCode::DependencyExtractionFailure);
                                        }
                                        if (!extraction.HasValue())
                                        {
                                            const auto& failure = extraction.GetError();
                                            const auto message = "dependency extraction failed for " +
                                                data.m_Path.ToString() + ": " + failure.m_Message;
                                            staging.AddDiagnostic(AssetDiagnosticSeverity::Error, message, entryPath, data.m_Path);
                                            if (failure.m_Code != AssetDependencyExtractionErrorCode::InvalidSourceFile)
                                            {
                                                return makeFatalResult(failure.m_Code == AssetDependencyExtractionErrorCode::AllocationFailed
                                                    ? AssetRegistryPrepareErrorCode::AllocationFailed
                                                    : AssetRegistryPrepareErrorCode::DependencyExtractionFailure);
                                            }
                                            data.m_SourceContentError = message;
                                        }
                                        else
                                        {
                                            for (const AssetReference& dependency : extraction.GetValue().m_Dependencies)
                                            {
                                                if (!IsStructurallyValidDependencyReference(dependency))
                                                {
                                                    staging.AddDiagnostic(
                                                        AssetDiagnosticSeverity::Error,
                                                        "dependency extractor returned an invalid reference for " +
                                                            data.m_Path.ToString(),
                                                        entryPath, data.m_Path);
                                                    return makeFatalResult(AssetRegistryPrepareErrorCode::DependencyExtractionFailure);
                                                }
                                            }
                                            data.m_Dependencies = std::move(extraction.GetValue().m_Dependencies);
                                            if (!bMetadataExists && extraction.GetValue().m_EmbeddedId.IsPersistent())
                                            {
                                                data.m_Id = extraction.GetValue().m_EmbeddedId;
                                            }
                                        }
                                    }
                                    catch (const std::bad_alloc&)
                                    {
                                        throw;
                                    }
                                    catch (const std::exception& exception)
                                    {
                                        staging.AddDiagnostic(
                                            AssetDiagnosticSeverity::Error,
                                            "dependency extractor threw for " +
                                                data.m_Path.ToString() + ": " +
                                                exception.what(),
                                            entryPath,
                                            data.m_Path);
                                        return makeFatalResult(
                                            AssetRegistryPrepareErrorCode::
                                                DependencyExtractionFailure);
                                    }
                                    catch (...)
                                    {
                                        staging.AddDiagnostic(
                                            AssetDiagnosticSeverity::Error,
                                            "dependency extractor threw for " +
                                                data.m_Path.ToString(),
                                            entryPath,
                                            data.m_Path);
                                        return makeFatalResult(
                                            AssetRegistryPrepareErrorCode::
                                                DependencyExtractionFailure);
                                    }
                                }

                                if (!bMetadataExists && !data.m_Id.IsPersistent() && data.m_SourceContentError.empty())
                                {
                                    staging.AddDiagnostic(
                                        AssetDiagnosticSeverity::Warning,
                                        "missing persistent metadata for " + data.m_Path.ToString(),
                                        entryPath, data.m_Path);
                                }
                                staging.m_Assets.push_back(std::move(data));
                            }
                        }
                    }
                }

                it.increment(iteratorError);
                if (iteratorError)
                {
                    staging.AddDiagnostic(
                        AssetDiagnosticSeverity::Error,
                        DescribeFilesystemError("could not continue content scan at", entryPath, iteratorError),
                        entryPath);
                    return makeFatalResult(
                        AssetRegistryPrepareErrorCode::FilesystemFailure);
                }
                if (bExpectedDescent && (it == end || it.depth() <= entryDepth))
                {
                    const std::error_code skippedError = std::make_error_code(std::errc::io_error);
                    staging.AddDiagnostic(
                        AssetDiagnosticSeverity::Error,
                        DescribeFilesystemError(
                            "content directory changed or was skipped before descent",
                        entryPath,
                        skippedError),
                    entryPath);
                    return makeFatalResult(
                        AssetRegistryPrepareErrorCode::FilesystemFailure);
                }
            }
        }

        std::sort(
            staging.m_Assets.begin(),
            staging.m_Assets.end(),
            [](const AssetData& left, const AssetData& right)
            {
                const auto leftKey = std::tuple{
                    left.m_Path.ToString(),
                    left.m_DisplayName,
                    left.m_SourceFile.lexically_normal().generic_string(),
                    left.m_Id.ToString(),
                    left.m_Type,
                    left.m_bHasPersistentMetadata,
                };
                const auto rightKey = std::tuple{
                    right.m_Path.ToString(),
                    right.m_DisplayName,
                    right.m_SourceFile.lexically_normal().generic_string(),
                    right.m_Id.ToString(),
                    right.m_Type,
                    right.m_bHasPersistentMetadata,
                };
                return leftKey < rightKey;
            });
        staging.RebuildIndexes();
        SortDiagnostics(staging.m_Diagnostics);

        const std::size_t warningCount = static_cast<std::size_t>(std::count_if(
            staging.m_Diagnostics.begin(),
            staging.m_Diagnostics.end(),
            [](const AssetDiagnostic& diagnostic)
            {
                return diagnostic.m_Severity == AssetDiagnosticSeverity::Warning;
            }));
        const std::size_t duplicateCount = static_cast<std::size_t>(std::count_if(
            staging.m_Diagnostics.begin(),
            staging.m_Diagnostics.end(),
            [](const AssetDiagnostic& diagnostic)
            {
                return IsDuplicateIdentityDiagnostic(diagnostic);
            }));

        if (duplicateCount != 0)
        {
            const bool hasDuplicatePath = std::ranges::any_of(
                staging.m_Diagnostics,
                [](const AssetDiagnostic& diagnostic)
                {
                    return diagnostic.m_Message.starts_with(
                        "duplicate asset path ");
                });
            return AssetRegistryScanResult{
                .m_FailureCode = hasDuplicatePath
                    ? AssetRegistryPrepareErrorCode::DuplicatePath
                    : AssetRegistryPrepareErrorCode::DuplicatePersistentId,
                .m_Diagnostics = std::move(staging.m_Diagnostics),
            };
        }

        AssetRegistryScanResult result{
            .m_bPublished = true,
            .m_Diagnostics = staging.m_Diagnostics,
        };
        if (!m_bSuppressSuccessLog)
        {
            ANT_LOG(
                LogAssetRegistry,
                Display,
                "Asset scan complete: project={} roots={} scanned={} registered={} diagnostics={} warnings={} duplicates={}",
                projectName,
                roots.size(),
                scannedFileCount,
                staging.m_Assets.size(),
                staging.m_Diagnostics.size(),
                warningCount,
                duplicateCount);
            if (m_bMutationViolation)
            {
                staging.AddDiagnostic(
                    AssetDiagnosticSeverity::Error,
                    "asset Registry mutation was attempted during success logging");
                return makeFatalResult(AssetRegistryPrepareErrorCode::RegistryBusy);
            }
        }

        m_Assets.swap(staging.m_Assets);
        m_Diagnostics.swap(staging.m_Diagnostics);
        m_ByPath.swap(staging.m_ByPath);
        m_ById.swap(staging.m_ById);
        m_ByType.swap(staging.m_ByType);
        m_Revision = NextRevision(m_Revision);
        return result;
    }
    catch (const std::bad_alloc&)
    {
        return { .m_FailureCode = AssetRegistryPrepareErrorCode::AllocationFailed };
    }

    AssetRegistry::DirectoryAccessProbeResult AssetRegistry::ProbeDirectoryAccess(
        const std::filesystem::path& directory) const
    {
        if (m_DirectoryAccessProbe)
        {
            return m_DirectoryAccessProbe(directory);
        }

        std::error_code accessError;
        const std::filesystem::directory_iterator probe(
            directory,
            std::filesystem::directory_options::none,
            accessError);
        (void)probe;
        const std::filesystem::directory_iterator end;
        return DirectoryAccessProbeResult{
            .m_Error = accessError,
            .m_bHasEntries = !accessError && probe != end,
        };
    }

    std::error_code AssetRegistry::ProbeScanOperation(
        ScanOperation operation,
        const std::filesystem::path& path) const
    {
        return m_ScanOperationProbe
            ? m_ScanOperationProbe(operation, path)
            : std::error_code{};
    }

    const AssetData* AssetRegistry::FindById(const AssetId& id) const noexcept
    {
        if (!id.IsPersistent())
        {
            return nullptr;
        }
        const auto found = m_ById.find(id);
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

    std::uint64_t AssetRegistry::GetRevision() const noexcept
    {
        return m_Revision;
    }

    std::uint64_t AssetRegistry::GetExtractorConfigurationRevision() const noexcept
    {
        return m_ExtractorConfigurationRevision;
    }

    bool AssetRegistry::IsMutationActive() const noexcept
    {
        return m_bMutationActive;
    }

    Ant::Result<AssetRegistry, std::string> AssetRegistry::FromRuntimeEntries(
        std::vector<AssetData> entries)
    {
        using Result = Ant::Result<AssetRegistry, std::string>;
        AssetRegistry registry;
        for (const AssetData& entry : entries)
        {
            if (!entry.m_Id.IsPersistent() || !entry.m_Path.IsValid() ||
                entry.m_Type == AssetType::Unknown || !entry.m_SourceFile.is_absolute() ||
                (!entry.m_StagedContent && !entry.m_bPackageEntry))
            {
                return Result::Failure("invalid staged asset entry " + entry.m_Path.ToString());
            }
        }
        registry.m_Assets = std::move(entries);
        registry.RebuildIndexes();
        if (!registry.m_Diagnostics.empty())
        {
            return Result::Failure(registry.m_Diagnostics.front().m_Message);
        }
        return Result::Success(std::move(registry));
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
                const auto [idIt, bInsertedId] = m_ById.emplace(data.m_Id, index);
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
