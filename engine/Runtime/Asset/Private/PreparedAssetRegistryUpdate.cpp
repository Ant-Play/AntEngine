#include "PreparedAssetRegistryUpdate.h"

#include "AssetDependencyExtractor.h"
#include "AssetContentDigest.h"
#include "AssetRegistry.h"
#include "PreparedAssetRegistryInternals.h"

#include <algorithm>
#include <limits>
#include <new>
#include <optional>
#include <stdexcept>
#include <tuple>

namespace Ant::Asset
{
    namespace
    {
        [[nodiscard]] std::uint64_t NextRevision(std::uint64_t revision) noexcept
        {
            return revision == std::numeric_limits<std::uint64_t>::max()
                ? 1
                : revision + 1;
        }

        [[nodiscard]] bool IsKnownAssetType(AssetType type) noexcept
        {
            switch (type)
            {
            case AssetType::StaticMesh:
            case AssetType::Material:
            case AssetType::Texture:
            case AssetType::Heightfield:
            case AssetType::Scene:
            case AssetType::Prefab:
                return true;
            case AssetType::Unknown:
            default:
                return false;
            }
        }

        [[nodiscard]] bool IsStructurallyValidDependencyReference(
            const AssetReference& reference) noexcept
        {
            return reference.IsValid() && reference.GetAssetPath().IsValid();
        }

        class RegistryPreparationGuard final
        {
        public:
            RegistryPreparationGuard(
                bool& mutationActive,
                bool& mutationViolation) noexcept
                : m_MutationActive(mutationActive)
                , m_MutationViolation(mutationViolation)
            {
                m_MutationViolation = false;
                m_MutationActive = true;
            }

            RegistryPreparationGuard(const RegistryPreparationGuard&) = delete;
            RegistryPreparationGuard& operator=(const RegistryPreparationGuard&) = delete;

            ~RegistryPreparationGuard()
            {
                m_MutationActive = false;
                m_MutationViolation = false;
            }

        private:
            bool& m_MutationActive;
            bool& m_MutationViolation;
        };

        [[nodiscard]] AssetRegistryPrepareErrorCode ClassifyPreparationFailure(
            const AssetRegistryScanResult& scan) noexcept
        {
            return scan.m_FailureCode != AssetRegistryPrepareErrorCode::None
                ? scan.m_FailureCode
                : AssetRegistryPrepareErrorCode::FilesystemFailure;
        }

        [[nodiscard]] AssetRegistryPublicationPreparation MakePreparationFailure(
            AssetRegistryPrepareErrorCode code,
            std::vector<AssetDiagnostic> diagnostics = {})
        {
            return AssetRegistryPublicationPreparation::Failure(
                AssetRegistryPrepareFailure{
                    .m_Code = code,
                    .m_Diagnostics = std::move(diagnostics),
                });
        }

        [[nodiscard]] auto AssetSortKey(const AssetData& data)
        {
            return std::tuple{
                data.m_Path.ToString(),
                data.m_DisplayName,
                data.m_SourceFile.lexically_normal().generic_string(),
                data.m_Id.ToString(),
                data.m_Type,
                data.m_bHasPersistentMetadata,
            };
        }
    }

    AssetRegistry::PreparationLease::PreparationLease(
        const AssetRegistry& registry) noexcept
        : m_Registry(&registry)
    {
        registry.m_bMutationViolation = false;
        registry.m_bMutationActive = true;
    }

    AssetRegistry::PreparationLease::PreparationLease(
        PreparationLease&& other) noexcept
        : m_Registry(std::exchange(other.m_Registry, nullptr))
    {
    }

    AssetRegistry::PreparationLease& AssetRegistry::PreparationLease::operator=(
        PreparationLease&& other) noexcept
    {
        if (this != &other)
        {
            Release();
            m_Registry = std::exchange(other.m_Registry, nullptr);
        }
        return *this;
    }

    AssetRegistry::PreparationLease::~PreparationLease() noexcept
    {
        Release();
    }

    bool AssetRegistry::PreparationLease::IsValid() const noexcept
    {
        return m_Registry != nullptr;
    }

    bool AssetRegistry::PreparationLease::HadMutationViolation() const noexcept
    {
        return m_Registry != nullptr && m_Registry->m_bMutationViolation;
    }

    void AssetRegistry::PreparationLease::Release() noexcept
    {
        if (m_Registry == nullptr)
        {
            return;
        }
        m_Registry->m_bMutationActive = false;
        m_Registry->m_bMutationViolation = false;
        m_Registry = nullptr;
    }

    AssetRegistry::PreparationLease AssetRegistry::AcquirePreparationLease(
        std::uint64_t expectedRevision,
        std::uint64_t expectedConfigurationRevision) const noexcept
    {
        if (m_bMutationActive || m_Revision != expectedRevision ||
            m_ExtractorConfigurationRevision != expectedConfigurationRevision)
        {
            if (m_bMutationActive)
            {
                m_bMutationViolation = true;
            }
            return {};
        }
        return PreparationLease(*this);
    }

    AuthoritativeAssetDependencyPreparationResult
    AssetRegistry::ExtractAuthoritativeDependenciesForPreparation(
        PreparationLease& lease,
        const AssetReference& scene,
        std::span<const std::byte> authoritativeContent,
        const PreparedAssetRegistryPublication* candidate) const
    {
        const auto fail = [](AssetDependencyExtractionErrorCode code, std::string message)
        {
            return AuthoritativeAssetDependencyPreparationResult::Failure(
                AssetDependencyExtractionError{
                    .m_Code = code,
                    .m_Message = std::move(message),
                });
        };
        if (!lease.IsValid() || lease.m_Registry != this)
        {
            return fail(
                AssetDependencyExtractionErrorCode::InvalidContent,
                "invalid Asset Registry preparation lease");
        }
        try
        {
            if (candidate != nullptr)
            {
                const PreparedAssetRegistryPublication::State* state =
                    candidate->m_State.Get();
                if (state == nullptr || state->m_Destination != this ||
                    state->m_Phase != RegistryPublicationPhase::Unpaired ||
                    state->m_CapturedRevision != m_Revision ||
                    state->m_CapturedConfigurationRevision !=
                        m_ExtractorConfigurationRevision ||
                    state->m_AuthoritativeAssetId != scene.GetId() ||
                    state->m_AuthoritativeAssetPath != scene.GetAssetPath() ||
                    !authoritativeContent.empty() || state->m_AuthoritativeContent.empty())
                {
                    return fail(
                        AssetDependencyExtractionErrorCode::InvalidContent,
                        "invalid additive Registry candidate for authoritative extraction");
                }

                const AssetData* canonicalById = nullptr;
                if (scene.IsPersistent())
                {
                    const auto found = state->m_ById.find(scene.GetId());
                    if (found != state->m_ById.end())
                    {
                        canonicalById = &state->m_Assets[found->second];
                    }
                }
                const AssetData* canonicalByPath = nullptr;
                if (scene.GetAssetPath().IsValid())
                {
                    const auto found = state->m_ByPath.find(
                        scene.GetAssetPath().ToString());
                    if (found != state->m_ByPath.end())
                    {
                        canonicalByPath = &state->m_Assets[found->second];
                    }
                }
                if (scene.IsPersistent() && scene.GetAssetPath().IsValid() &&
                    (canonicalById == nullptr ||
                     (canonicalByPath != nullptr && canonicalById != canonicalByPath)))
                {
                    return fail(
                        AssetDependencyExtractionErrorCode::InvalidContent,
                        "candidate Scene reference ID and path do not name the same asset");
                }
                const AssetData* canonical =
                    canonicalById != nullptr ? canonicalById : canonicalByPath;
                if (canonical == nullptr || canonical->m_Type != AssetType::Scene ||
                    (scene.GetTypeHint() != AssetType::Unknown &&
                     scene.GetTypeHint() != canonical->m_Type))
                {
                    return fail(
                        AssetDependencyExtractionErrorCode::InvalidContent,
                        "candidate Scene reference did not resolve canonically");
                }
                for (const AssetReference& dependency : canonical->m_Dependencies)
                {
                    if (!IsStructurallyValidDependencyReference(dependency))
                    {
                        return fail(
                            AssetDependencyExtractionErrorCode::InvalidContent,
                            "candidate Scene contains a malformed dependency reference");
                    }
                }
                return AuthoritativeAssetDependencyPreparationResult::Success(
                    AuthoritativeAssetDependencyPreparation{
                        .m_CanonicalData = *canonical,
                        .m_Dependencies = canonical->m_Dependencies,
                        .m_EffectiveContent = state->m_AuthoritativeContent,
                        .m_ContentDigest =
                            Private::ComputeSha256(state->m_AuthoritativeContent),
                        .m_ExtractorConfigurationRevision =
                            m_ExtractorConfigurationRevision,
                        .m_bBorrowedFromCandidate = true,
                    });
            }

            if (authoritativeContent.empty())
            {
                return fail(
                    AssetDependencyExtractionErrorCode::InvalidContent,
                    "authoritative Scene content is required");
            }
            const AssetData* canonicalById = nullptr;
            if (scene.IsPersistent())
            {
                canonicalById = FindById(scene.GetId());
            }
            const AssetData* canonicalByPath = nullptr;
            if (scene.GetAssetPath().IsValid())
            {
                canonicalByPath = FindByPath(scene.GetAssetPath());
            }
            if (scene.IsPersistent() && scene.GetAssetPath().IsValid() &&
                (canonicalById == nullptr ||
                 (canonicalByPath != nullptr && canonicalById != canonicalByPath)))
            {
                return fail(
                    AssetDependencyExtractionErrorCode::InvalidContent,
                    "Scene reference ID and path do not name the same asset");
            }
            const AssetData* canonical =
                canonicalById != nullptr ? canonicalById : canonicalByPath;
            if (canonical == nullptr || canonical->m_Type != AssetType::Scene ||
                (scene.GetTypeHint() != AssetType::Unknown &&
                 scene.GetTypeHint() != canonical->m_Type))
            {
                return fail(
                    AssetDependencyExtractionErrorCode::InvalidContent,
                    "Scene reference did not resolve to a canonical Scene asset");
            }
            const auto extractor = m_DependencyExtractors.find(AssetType::Scene);
            if (extractor == m_DependencyExtractors.end())
            {
                return fail(
                    AssetDependencyExtractionErrorCode::UnsupportedType,
                    "no Scene dependency extractor is registered");
            }
            AssetContentDescriptionResult extraction =
                extractor->second->DescribeContent(
                    AssetDependencyExtractionRequest{
                        .m_AssetData = *canonical,
                        .m_AuthoritativeContent = authoritativeContent,
                        .m_RootKind =
                            AssetDependencyExtractionRootKind::RegisteredAsset,
                    });
            if (lease.HadMutationViolation())
            {
                return fail(
                    AssetDependencyExtractionErrorCode::InvalidContent,
                    "dependency extractor attempted Registry mutation");
            }
            if (!extraction.HasValue())
            {
                return AuthoritativeAssetDependencyPreparationResult::Failure(
                    std::move(extraction.GetError()));
            }
            if (!canonical->m_bHasPersistentMetadata && extraction.GetValue().m_EmbeddedId.IsPersistent() &&
                extraction.GetValue().m_EmbeddedId != canonical->m_Id)
            {
                return fail(AssetDependencyExtractionErrorCode::InvalidContent,
                    "embedded identity changed for the registered scene");
            }
            for (const AssetReference& dependency : extraction.GetValue().m_Dependencies)
            {
                if (!IsStructurallyValidDependencyReference(dependency))
                {
                    return fail(
                        AssetDependencyExtractionErrorCode::InvalidContent,
                        "dependency extractor returned a malformed reference");
                }
            }
            return AuthoritativeAssetDependencyPreparationResult::Success(
                AuthoritativeAssetDependencyPreparation{
                    .m_CanonicalData = *canonical,
                    .m_Dependencies = std::move(extraction.GetValue().m_Dependencies),
                    .m_EffectiveContent = authoritativeContent,
                    .m_ContentDigest = Private::ComputeSha256(authoritativeContent),
                    .m_ExtractorConfigurationRevision =
                        m_ExtractorConfigurationRevision,
                });
        }
        catch (const std::bad_alloc&)
        {
            return fail(
                AssetDependencyExtractionErrorCode::AllocationFailed,
                "dependency extraction allocation failed");
        }
        catch (const std::exception& exception)
        {
            return fail(
                AssetDependencyExtractionErrorCode::ExtractorException,
                std::string("dependency extractor threw: ") + exception.what());
        }
        catch (...)
        {
            return fail(
                AssetDependencyExtractionErrorCode::ExtractorException,
                "dependency extractor threw");
        }
    }

    AuthoritativeAssetDependencyPreparationResult
    AssetRegistry::ExtractPathlessAuthoritativeDependenciesForPreparation(
        PreparationLease& lease,
        std::span<const std::byte> authoritativeContent) const
    {
        const auto fail = [](AssetDependencyExtractionErrorCode code, std::string message)
        {
            return AuthoritativeAssetDependencyPreparationResult::Failure(
                AssetDependencyExtractionError{
                    .m_Code = code,
                    .m_Message = std::move(message),
                });
        };
        if (!lease.IsValid() || lease.m_Registry != this || authoritativeContent.empty())
        {
            return fail(
                AssetDependencyExtractionErrorCode::InvalidContent,
                "pathless authoritative Scene content and a valid lease are required");
        }
        const auto extractor = m_DependencyExtractors.find(AssetType::Scene);
        if (extractor == m_DependencyExtractors.end())
        {
            return fail(
                AssetDependencyExtractionErrorCode::UnsupportedType,
                "no Scene dependency extractor is registered");
        }
        try
        {
            AssetData typeOnlyDescriptor;
            typeOnlyDescriptor.m_Type = AssetType::Scene;
            AssetDependencyExtractionResult extraction =
                extractor->second->ExtractDependencies(
                    AssetDependencyExtractionRequest{
                        .m_AssetData = typeOnlyDescriptor,
                        .m_AuthoritativeContent = authoritativeContent,
                        .m_RootKind = AssetDependencyExtractionRootKind::
                            PathlessAuthoritativeScene,
                    });
            if (lease.HadMutationViolation())
            {
                return fail(
                    AssetDependencyExtractionErrorCode::InvalidContent,
                    "dependency extractor attempted Registry mutation");
            }
            if (!extraction.HasValue())
            {
                return AuthoritativeAssetDependencyPreparationResult::Failure(
                    std::move(extraction.GetError()));
            }
            for (const AssetReference& dependency : extraction.GetValue())
            {
                if (!IsStructurallyValidDependencyReference(dependency))
                {
                    return fail(
                        AssetDependencyExtractionErrorCode::InvalidContent,
                        "dependency extractor returned a malformed reference");
                }
            }
            return AuthoritativeAssetDependencyPreparationResult::Success(
                AuthoritativeAssetDependencyPreparation{
                    .m_CanonicalData = std::move(typeOnlyDescriptor),
                    .m_Dependencies = std::move(extraction.GetValue()),
                    .m_EffectiveContent = authoritativeContent,
                    .m_ContentDigest = Private::ComputeSha256(authoritativeContent),
                    .m_ExtractorConfigurationRevision =
                        m_ExtractorConfigurationRevision,
                });
        }
        catch (const std::bad_alloc&)
        {
            return fail(
                AssetDependencyExtractionErrorCode::AllocationFailed,
                "dependency extraction allocation failed");
        }
        catch (const std::exception& exception)
        {
            return fail(
                AssetDependencyExtractionErrorCode::ExtractorException,
                std::string("dependency extractor threw: ") + exception.what());
        }
        catch (...)
        {
            return fail(
                AssetDependencyExtractionErrorCode::ExtractorException,
                "dependency extractor threw");
        }
    }

    PreparedAssetRegistryPublication::State::~State() noexcept
    {
        if (m_PairedManagerPlan != nullptr && m_PairedManagerDetach != nullptr)
        {
            m_PairedManagerDetach(m_PairedManagerPlan, this);
        }
    }

    PreparedAssetRegistryPublication::PreparedAssetRegistryPublication(
        Ant::UniquePtr<State> state) noexcept
        : m_State(std::move(state))
    {
    }

    PreparedAssetRegistryPublication::PreparedAssetRegistryPublication(
        PreparedAssetRegistryPublication&&) noexcept = default;

    PreparedAssetRegistryPublication& PreparedAssetRegistryPublication::operator=(
        PreparedAssetRegistryPublication&& other) noexcept
    {
        if (this != &other)
        {
            m_State = std::move(other.m_State);
        }
        return *this;
    }

    PreparedAssetRegistryPublication::~PreparedAssetRegistryPublication() noexcept = default;

    bool PreparedAssetRegistryPublication::IsPrepared() const noexcept
    {
        return m_State != nullptr &&
            (m_State->m_Phase == RegistryPublicationPhase::Unpaired ||
             m_State->m_Phase == RegistryPublicationPhase::Paired);
    }

    std::uint64_t PreparedAssetRegistryPublication::GetPublishedRevision() const noexcept
    {
        return m_State != nullptr ? m_State->m_PublishedRevision : 0;
    }

    const std::vector<AssetDiagnostic>&
    PreparedAssetRegistryPublication::GetDiagnostics() const noexcept
    {
        static const std::vector<AssetDiagnostic> EmptyDiagnostics;
        return m_State != nullptr ? m_State->m_Diagnostics : EmptyDiagnostics;
    }

    AssetDependencyExtractorRegistrationResult
    AssetRegistry::RegisterDependencyExtractor(
        AssetType type,
        Ant::SharedPtr<const IAssetDependencyExtractor> extractor)
    {
        if (m_bMutationActive)
        {
            m_bMutationViolation = true;
            return AssetDependencyExtractorRegistrationResult{
                .m_Status = AssetDependencyExtractorRegistrationStatus::RegistryBusy,
                .m_Message = "asset Registry mutation is active",
            };
        }
        if (extractor == nullptr)
        {
            return AssetDependencyExtractorRegistrationResult{
                .m_Status = AssetDependencyExtractorRegistrationStatus::NullExtractor,
                .m_Message = "dependency extractor must be non-null",
            };
        }
        if (!IsKnownAssetType(type))
        {
            return AssetDependencyExtractorRegistrationResult{
                .m_Status = AssetDependencyExtractorRegistrationStatus::UnknownAssetType,
                .m_Message = "dependency extractor type must be a known asset type",
            };
        }
        if (extractor->GetAssetType() != type)
        {
            return AssetDependencyExtractorRegistrationResult{
                .m_Status = AssetDependencyExtractorRegistrationStatus::TypeConflict,
                .m_Message = "dependency extractor type does not match registration type",
            };
        }
        if (m_DependencyExtractors.contains(type))
        {
            return AssetDependencyExtractorRegistrationResult{
                .m_Status = AssetDependencyExtractorRegistrationStatus::DuplicateAssetType,
                .m_Message = "a dependency extractor is already registered for this type",
            };
        }

        try
        {
            m_DependencyExtractors.emplace(type, std::move(extractor));
        }
        catch (const std::bad_alloc&)
        {
            return AssetDependencyExtractorRegistrationResult{
                .m_Status = AssetDependencyExtractorRegistrationStatus::AllocationFailed,
                .m_Message = "could not allocate dependency extractor registration",
            };
        }
        m_ExtractorConfigurationRevision =
            NextRevision(m_ExtractorConfigurationRevision);
        return AssetDependencyExtractorRegistrationResult{
            .m_Status = AssetDependencyExtractorRegistrationStatus::Registered,
        };
    }

    AssetRegistryPublicationPreparation AssetRegistry::PrepareContentRoots(
        std::string projectName,
        std::vector<AssetContentRoot> roots)
    {
        if (m_bMutationActive)
        {
            m_bMutationViolation = true;
            return MakePreparationFailure(
                AssetRegistryPrepareErrorCode::RegistryBusy,
                std::vector<AssetDiagnostic>{
                    AssetDiagnostic{
                        .m_Severity = AssetDiagnosticSeverity::Error,
                        .m_Message = "reentrant asset Registry preparation is not allowed",
                    },
                });
        }

        RegistryPreparationGuard guard(m_bMutationActive, m_bMutationViolation);
        try
        {
            AssetRegistry staging(m_DirectoryAccessProbe, m_ScanOperationProbe);
            staging.m_DependencyExtractors = m_DependencyExtractors;
            staging.m_ExtractorConfigurationRevision =
                m_ExtractorConfigurationRevision;
            staging.m_bSuppressSuccessLog = true;

            AssetRegistryScanResult scan = staging.ScanContentRoots(
                std::move(projectName),
                std::move(roots));
            if (m_bMutationViolation)
            {
                std::vector<AssetDiagnostic> diagnostics = std::move(scan.m_Diagnostics);
                diagnostics.insert(
                    diagnostics.begin(),
                    AssetDiagnostic{
                        .m_Severity = AssetDiagnosticSeverity::Error,
                        .m_Message =
                            "dependency extractor attempted Registry mutation during preparation",
                    });
                return MakePreparationFailure(
                    AssetRegistryPrepareErrorCode::DependencyExtractionFailure,
                    std::move(diagnostics));
            }
            if (!scan.m_bPublished)
            {
                const AssetRegistryPrepareErrorCode code =
                    ClassifyPreparationFailure(scan);
                return MakePreparationFailure(code, std::move(scan.m_Diagnostics));
            }

            Ant::UniquePtr<PreparedAssetRegistryPublication::State> state =
                Ant::MakeUnique<PreparedAssetRegistryPublication::State>();
            state->m_Destination = this;
            state->m_CapturedRevision = m_Revision;
            state->m_CapturedConfigurationRevision =
                m_ExtractorConfigurationRevision;
            state->m_PublishedRevision = NextRevision(m_Revision);
            state->m_Assets.swap(staging.m_Assets);
            state->m_Diagnostics.swap(staging.m_Diagnostics);
            state->m_ByPath.swap(staging.m_ByPath);
            state->m_ById.swap(staging.m_ById);
            state->m_ByType.swap(staging.m_ByType);
            state->m_bFullScan = true;
            return AssetRegistryPublicationPreparation::Success(
                PreparedAssetRegistryPublication(std::move(state)));
        }
        catch (const std::length_error&)
        {
            return MakePreparationFailure(
                AssetRegistryPrepareErrorCode::CapacityOverflow);
        }
        catch (const std::bad_alloc&)
        {
            return MakePreparationFailure(
                AssetRegistryPrepareErrorCode::AllocationFailed);
        }
        catch (const std::exception& exception)
        {
            return MakePreparationFailure(
                AssetRegistryPrepareErrorCode::FilesystemFailure,
                std::vector<AssetDiagnostic>{
                    AssetDiagnostic{
                        .m_Severity = AssetDiagnosticSeverity::Error,
                        .m_Message = std::string("asset Registry preparation threw: ") +
                            exception.what(),
                    },
                });
        }
        catch (...)
        {
            return MakePreparationFailure(
                AssetRegistryPrepareErrorCode::FilesystemFailure,
                std::vector<AssetDiagnostic>{
                    AssetDiagnostic{
                        .m_Severity = AssetDiagnosticSeverity::Error,
                        .m_Message = "asset Registry preparation threw",
                    },
                });
        }
    }

    AssetRegistryPublicationPreparation AssetRegistry::PrepareMaterialContentUpdate(
        const AssetReference& reference, std::span<const std::byte> content)
    {
        if (m_bMutationActive)
        {
            m_bMutationViolation = true;
            return MakePreparationFailure(AssetRegistryPrepareErrorCode::RegistryBusy);
        }
        const auto* material = reference.IsPersistent() ? FindById(reference.GetId()) : FindByPath(reference.GetAssetPath());
        if (!material || material->m_Type != AssetType::Material || material->m_bPackageEntry ||
            (reference.GetAssetPath().IsValid() && reference.GetAssetPath() != material->m_Path))
            return MakePreparationFailure(AssetRegistryPrepareErrorCode::InvalidAssetType);
        if (content.empty())
            return MakePreparationFailure(AssetRegistryPrepareErrorCode::MissingAuthoritativeContent);
        const auto extractor = m_DependencyExtractors.find(AssetType::Material);
        if (extractor == m_DependencyExtractors.end())
            return MakePreparationFailure(AssetRegistryPrepareErrorCode::DependencyExtractionFailure);
        RegistryPreparationGuard guard(m_bMutationActive, m_bMutationViolation);
        try
        {
            auto extraction = extractor->second->DescribeContent({
                .m_AssetData = *material, .m_AuthoritativeContent = content});
            if (!extraction || m_bMutationViolation ||
                std::ranges::any_of(extraction.GetValue().m_Dependencies,
                    [](const auto& dependency) { return !IsStructurallyValidDependencyReference(dependency); }))
                return MakePreparationFailure(AssetRegistryPrepareErrorCode::DependencyExtractionFailure);
            auto state = Ant::MakeUnique<PreparedAssetRegistryPublication::State>();
            state->m_Destination = this;
            state->m_CapturedRevision = m_Revision;
            state->m_CapturedConfigurationRevision = m_ExtractorConfigurationRevision;
            state->m_PublishedRevision = NextRevision(m_Revision);
            state->m_Assets = m_Assets;
            state->m_Diagnostics = m_Diagnostics;
            state->m_ByPath = m_ByPath;
            state->m_ById = m_ById;
            state->m_ByType = m_ByType;
            state->m_AuthoritativeAssetId = material->m_Id;
            state->m_AuthoritativeAssetPath = material->m_Path;
            state->m_AuthoritativeContent.assign(content.begin(), content.end());
            state->m_bMaterialUpdate = true;
            auto& entry = state->m_Assets[state->m_ByPath.at(material->m_Path.ToString())];
            entry.m_Dependencies = std::move(extraction.GetValue().m_Dependencies);
            entry.m_SourceContentError.clear();
            entry.m_MaterialSourceDigest = Ant::ComputeSha256(content);
            return AssetRegistryPublicationPreparation::Success(PreparedAssetRegistryPublication(std::move(state)));
        }
        catch (const std::exception& error)
        {
            return MakePreparationFailure(AssetRegistryPrepareErrorCode::DependencyExtractionFailure, {{
                .m_Severity = AssetDiagnosticSeverity::Error,
                .m_Message = error.what(),
                .m_AssetPath = material->m_Path,
            }});
        }
    }

    AssetRegistryPublicationPreparation AssetRegistry::PrepareAdditivePublication(
        AssetData entry,
        std::span<const std::byte> authoritativeContent)
    {
        if (m_bMutationActive)
        {
            m_bMutationViolation = true;
            return MakePreparationFailure(AssetRegistryPrepareErrorCode::RegistryBusy);
        }

        RegistryPreparationGuard guard(m_bMutationActive, m_bMutationViolation);
        try
        {
            if (!entry.m_Path.IsValid())
            {
                return MakePreparationFailure(
                    AssetRegistryPrepareErrorCode::InvalidAssetPath);
            }
            if (!IsKnownAssetType(entry.m_Type))
            {
                return MakePreparationFailure(
                    AssetRegistryPrepareErrorCode::InvalidAssetType);
            }
            const std::filesystem::path typeSource = entry.m_SourceFile.empty()
                ? std::filesystem::path(entry.m_Path.GetRelativePath())
                : entry.m_SourceFile;
            if (InferAssetTypeFromExtension(typeSource) != entry.m_Type)
            {
                return MakePreparationFailure(
                    AssetRegistryPrepareErrorCode::InvalidAssetType);
            }
            if (!entry.m_Id.IsPersistent())
            {
                return MakePreparationFailure(
                    AssetRegistryPrepareErrorCode::InvalidAssetPath);
            }
            if (m_ByPath.contains(entry.m_Path.ToString()))
            {
                return MakePreparationFailure(
                    AssetRegistryPrepareErrorCode::DuplicatePath);
            }
            if (m_ById.contains(entry.m_Id))
            {
                return MakePreparationFailure(
                    AssetRegistryPrepareErrorCode::DuplicatePersistentId);
            }
            for (const AssetReference& dependency : entry.m_Dependencies)
            {
                if (!IsStructurallyValidDependencyReference(dependency))
                {
                    return MakePreparationFailure(
                        AssetRegistryPrepareErrorCode::DependencyExtractionFailure);
                }
            }

            Ant::UniquePtr<PreparedAssetRegistryPublication::State> state =
                Ant::MakeUnique<PreparedAssetRegistryPublication::State>();
            state->m_Destination = this;
            state->m_CapturedRevision = m_Revision;
            state->m_CapturedConfigurationRevision =
                m_ExtractorConfigurationRevision;
            state->m_PublishedRevision = NextRevision(m_Revision);
            state->m_Assets = m_Assets;
            state->m_Diagnostics = m_Diagnostics;
            state->m_AuthoritativeAssetId = entry.m_Id;
            state->m_AuthoritativeAssetPath = entry.m_Path;

            const auto extractorIt = m_DependencyExtractors.find(entry.m_Type);
            if (extractorIt != m_DependencyExtractors.end())
            {
                if (authoritativeContent.empty())
                {
                    return MakePreparationFailure(
                        AssetRegistryPrepareErrorCode::MissingAuthoritativeContent);
                }
                state->m_AuthoritativeContent.assign(
                    authoritativeContent.begin(),
                    authoritativeContent.end());
                AssetContentDescriptionResult extraction =
                    extractorIt->second->DescribeContent(
                        AssetDependencyExtractionRequest{
                            .m_AssetData = entry,
                            .m_AuthoritativeContent = state->m_AuthoritativeContent,
                        });
                if (!extraction.HasValue())
                {
                    return MakePreparationFailure(
                        extraction.GetError().m_Code ==
                                AssetDependencyExtractionErrorCode::AllocationFailed
                            ? AssetRegistryPrepareErrorCode::AllocationFailed
                            : AssetRegistryPrepareErrorCode::
                                  DependencyExtractionFailure);
                }
                if (m_bMutationViolation)
                {
                    return MakePreparationFailure(
                        AssetRegistryPrepareErrorCode::DependencyExtractionFailure);
                }
                if (!entry.m_bHasPersistentMetadata && extraction.GetValue().m_EmbeddedId.IsPersistent() &&
                    extraction.GetValue().m_EmbeddedId != entry.m_Id)
                {
                    return MakePreparationFailure(AssetRegistryPrepareErrorCode::DependencyExtractionFailure);
                }
                for (const AssetReference& dependency : extraction.GetValue().m_Dependencies)
                {
                    if (!IsStructurallyValidDependencyReference(dependency))
                    {
                        return MakePreparationFailure(
                            AssetRegistryPrepareErrorCode::DependencyExtractionFailure);
                    }
                }
                entry.m_Dependencies = std::move(extraction.GetValue().m_Dependencies);
            }
            else if (!authoritativeContent.empty())
            {
                state->m_AuthoritativeContent.assign(
                    authoritativeContent.begin(),
                    authoritativeContent.end());
            }

            state->m_Assets.push_back(std::move(entry));
            std::sort(
                state->m_Assets.begin(),
                state->m_Assets.end(),
                [](const AssetData& left, const AssetData& right)
                {
                    return AssetSortKey(left) < AssetSortKey(right);
                });
            for (std::size_t index = 0; index < state->m_Assets.size(); ++index)
            {
                const AssetData& data = state->m_Assets[index];
                const auto [pathIt, insertedPath] =
                    state->m_ByPath.emplace(data.m_Path.ToString(), index);
                (void)pathIt;
                if (!insertedPath)
                {
                    return MakePreparationFailure(
                        AssetRegistryPrepareErrorCode::DuplicatePath);
                }
                if (data.m_Id.IsPersistent())
                {
                    const auto [idIt, insertedId] =
                        state->m_ById.emplace(data.m_Id, index);
                    (void)idIt;
                    if (!insertedId)
                    {
                        return MakePreparationFailure(
                            AssetRegistryPrepareErrorCode::DuplicatePersistentId);
                    }
                }
                state->m_ByType[data.m_Type].push_back(index);
            }
            return AssetRegistryPublicationPreparation::Success(
                PreparedAssetRegistryPublication(std::move(state)));
        }
        catch (const std::length_error&)
        {
            return MakePreparationFailure(
                AssetRegistryPrepareErrorCode::CapacityOverflow);
        }
        catch (const std::bad_alloc&)
        {
            return MakePreparationFailure(
                AssetRegistryPrepareErrorCode::AllocationFailed);
        }
        catch (const std::exception& exception)
        {
            return MakePreparationFailure(
                AssetRegistryPrepareErrorCode::DependencyExtractionFailure,
                std::vector<AssetDiagnostic>{
                    AssetDiagnostic{
                        .m_Severity = AssetDiagnosticSeverity::Error,
                        .m_Message = std::string("additive dependency extraction threw: ") +
                            exception.what(),
                    },
                });
        }
        catch (...)
        {
            return MakePreparationFailure(
                AssetRegistryPrepareErrorCode::DependencyExtractionFailure);
        }
    }

    AssetRegistryPublishStatus AssetRegistry::PublishPreparedPublication(
        PreparedAssetRegistryPublication&& prepared) noexcept
    {
        PreparedAssetRegistryPublication::State* state = prepared.m_State.Get();
        if (state == nullptr ||
            (state->m_Phase != RegistryPublicationPhase::Unpaired &&
             state->m_Phase != RegistryPublicationPhase::Paired))
        {
            return AssetRegistryPublishStatus::InvalidOrConsumedToken;
        }
        if (state->m_Destination != this)
        {
            return AssetRegistryPublishStatus::WrongRegistry;
        }
        if (state->m_CapturedRevision != m_Revision)
        {
            return AssetRegistryPublishStatus::StaleSnapshot;
        }
        if (state->m_CapturedConfigurationRevision !=
            m_ExtractorConfigurationRevision)
        {
            return AssetRegistryPublishStatus::ExtractorConfigurationChanged;
        }
        if (m_bMutationActive)
        {
            m_bMutationViolation = true;
            return AssetRegistryPublishStatus::RegistryBusy;
        }
        if (state->m_Phase == RegistryPublicationPhase::Paired)
        {
            return AssetRegistryPublishStatus::PairedManagerPublicationRequired;
        }

        m_Assets.swap(state->m_Assets);
        m_Diagnostics.swap(state->m_Diagnostics);
        m_ByPath.swap(state->m_ByPath);
        m_ById.swap(state->m_ById);
        m_ByType.swap(state->m_ByType);
        m_Revision = state->m_PublishedRevision;
        state->m_Phase = RegistryPublicationPhase::DirectPublished;
        return AssetRegistryPublishStatus::Published;
    }
}
