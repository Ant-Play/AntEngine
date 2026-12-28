#include "PreparedAssetManagerRebind.h"

#include "AssetPublicationInternals.h"

#include <exception>
#include <limits>
#include <type_traits>
#include <utility>
#include <vector>

namespace Ant::Asset
{
    namespace
    {
        void SwapAssetData(AssetData& left, AssetData& right) noexcept
        {
            using std::swap;
            swap(left.m_Id, right.m_Id);
            swap(left.m_Path, right.m_Path);
            swap(left.m_Type, right.m_Type);
            left.m_SourceFile.swap(right.m_SourceFile);
            left.m_DisplayName.swap(right.m_DisplayName);
            left.m_Tags.swap(right.m_Tags);
            left.m_Dependencies.swap(right.m_Dependencies);
            swap(left.m_bHasPersistentMetadata, right.m_bHasPersistentMetadata);
            left.m_SourceContentError.swap(right.m_SourceContentError);
            swap(left.m_MaterialSourceDigest, right.m_MaterialSourceDigest);
        }

        static_assert(std::is_nothrow_swappable_v<AssetPath>);
    }

    void PreparedAssetManagerRebind::DetachFromRegistryStateDestruction(
        void* pairedManagerPlan,
        PreparedAssetRegistryPublication::State* registryPublication) noexcept
    {
        State* rebind = static_cast<State*>(pairedManagerPlan);
        if (rebind != nullptr && rebind->m_RegistryPublication == registryPublication)
        {
            rebind->m_RegistryPublication = nullptr;
            rebind->m_Phase = PreparedManagerRebindPhase::Consumed;
            rebind->m_Acquisition.reset();
        }
        registryPublication->m_PairedManagerPlan = nullptr;
        registryPublication->m_PairedManagerDetach = nullptr;
    }

    PreparedAssetManagerRebind::State::~State() noexcept
    {
        if (m_RegistryPublication != nullptr &&
            m_RegistryPublication->m_PairedManagerPlan == this)
        {
            m_RegistryPublication->m_PairedManagerPlan = nullptr;
            m_RegistryPublication->m_PairedManagerDetach = nullptr;
            if (m_RegistryPublication->m_Phase == RegistryPublicationPhase::Paired)
            {
                m_RegistryPublication->m_Phase = RegistryPublicationPhase::Unpaired;
            }
        }
        m_RegistryPublication = nullptr;
    }

    PreparedAssetManagerRebind::PreparedAssetManagerRebind(
        Ant::UniquePtr<State> state) noexcept
        : m_State(std::move(state))
    {
    }

    PreparedAssetManagerRebind::PreparedAssetManagerRebind(
        PreparedAssetManagerRebind&&) noexcept = default;

    PreparedAssetManagerRebind& PreparedAssetManagerRebind::operator=(
        PreparedAssetManagerRebind&& other) noexcept
    {
        if (this != &other)
        {
            m_State.Reset();
            m_State = std::move(other.m_State);
        }
        return *this;
    }

    PreparedAssetManagerRebind::~PreparedAssetManagerRebind() noexcept = default;

    bool PreparedAssetManagerRebind::IsPrepared() const noexcept
    {
        return m_State != nullptr &&
            m_State->m_Phase == PreparedManagerRebindPhase::Prepared;
    }

    bool PreparedAssetManagerRebind::HasPreparedAcquisitionReplacement() const noexcept
    {
        return IsPrepared() && m_State->m_Acquisition.has_value();
    }

    const AssetAcquisitionRecord* PreparedAssetManagerRebind::GetPreparedScene() const noexcept
    {
        return HasPreparedAcquisitionReplacement()
            ? m_State->m_Acquisition->GetPreparedScene()
            : nullptr;
    }

    std::span<const AssetAcquisitionRecord>
    PreparedAssetManagerRebind::GetPreparedDependencies() const noexcept
    {
        return HasPreparedAcquisitionReplacement()
            ? m_State->m_Acquisition->GetPreparedDependencies()
            : std::span<const AssetAcquisitionRecord>{};
    }

    AssetStateCommitPermit::AssetStateCommitPermit() noexcept = default;

    AssetStateCommitPermit::AssetStateCommitPermit(Ant::UniquePtr<State> state) noexcept
        : m_State(std::move(state))
    {
    }

    AssetStateCommitPermit::AssetStateCommitPermit(AssetStateCommitPermit&&) noexcept =
        default;

    AssetStateCommitPermit& AssetStateCommitPermit::operator=(
        AssetStateCommitPermit&& other) noexcept
    {
        if (this != &other)
        {
            if (m_State != nullptr)
            {
                if (m_State->m_Phase == AssetCommitPermitPhase::Published)
                {
                    std::terminate();
                }
                AbortBeforePublication();
            }
            m_State = std::move(other.m_State);
        }
        return *this;
    }

    AssetStateCommitPermit::~AssetStateCommitPermit() noexcept
    {
        if (m_State == nullptr)
        {
            return;
        }
        if (m_State->m_Phase == AssetCommitPermitPhase::Published)
        {
            std::terminate();
        }
        AbortBeforePublication();
    }

    bool AssetStateCommitPermit::IsValid() const noexcept
    {
        return m_State != nullptr &&
            m_State->m_Phase != AssetCommitPermitPhase::Consumed;
    }

    bool AssetStateCommitPermit::HasLedgerReplacement() const noexcept
    {
        return m_State != nullptr && m_State->m_bHasLedgerReplacement;
    }

    void AssetStateCommitPermit::PublishLedgerReplacementAtCommitHook(
        AssetAcquisitionLedger& liveLedger) noexcept
    {
        if (m_State == nullptr || !m_State->m_bHasLedgerReplacement ||
            m_State->m_Phase != AssetCommitPermitPhase::Acquired ||
            m_State->m_Acquisition == nullptr)
        {
            std::terminate();
        }
        PreparedAssetAcquisitionPublication::State& acquisition =
            *m_State->m_Acquisition;
        AssetManager* manager = m_State->m_Manager;
        if (manager == nullptr || !manager->m_bCommitPermitActive ||
            !manager->m_bOwnershipMutationActive ||
            manager->m_MutationRevision != acquisition.m_CapturedManagerRevision)
        {
            std::terminate();
        }
        if (acquisition.m_bHasCurrentLedgerBinding)
        {
            if (acquisition.m_LockedCurrentLedgerState == nullptr ||
                liveLedger.m_State.Get() !=
                    acquisition.m_LockedCurrentLedgerState.Get() ||
                liveLedger.m_State->m_bRetired ||
                liveLedger.m_State->m_PublicationIdentity !=
                    acquisition.m_CapturedCurrentLedgerPublicationIdentity)
            {
                std::terminate();
            }
        }
        else if (liveLedger.m_State != nullptr)
        {
            std::terminate();
        }

        for (const ExistingAssetReferenceIncrement& increment :
             acquisition.m_DependencyPlan.m_ExistingIncrements)
        {
            LoadedAsset* loaded = manager->m_LoadedAssets.Resolve(increment.m_Handle);
            if (loaded == nullptr || increment.m_Delta == 0 ||
                loaded->m_ReferenceCount >
                    std::numeric_limits<std::uint32_t>::max() - increment.m_Delta)
            {
                std::terminate();
            }
        }
        PublishRegistryRebind();
        if (!acquisition.m_DependencyPlan.m_DetachedInsertions.Publish())
        {
            std::terminate();
        }
        for (const ExistingAssetReferenceIncrement& increment :
             acquisition.m_DependencyPlan.m_ExistingIncrements)
        {
            LoadedAsset* loaded = manager->m_LoadedAssets.Resolve(increment.m_Handle);
            loaded->m_ReferenceCount += increment.m_Delta;
        }
        manager->m_ByPath.swap(acquisition.m_DependencyPlan.m_CandidateByPath);
        manager->m_ById.swap(acquisition.m_DependencyPlan.m_CandidateById);
        if (acquisition.m_RefreshedSceneHandle.IsValid())
        {
            LoadedAsset* scene = manager->m_LoadedAssets.Resolve(acquisition.m_RefreshedSceneHandle);
            if (scene == nullptr || scene->m_Type != AssetType::Scene || acquisition.m_RefreshedSceneDocument == nullptr)
            {
                std::terminate();
            }
            std::swap(scene->m_SceneDocument, acquisition.m_RefreshedSceneDocument);
            scene->m_Data.m_Dependencies.swap(acquisition.m_LoadedSceneDependencies);
            scene->m_Data.m_SourceContentError.clear();
        }
        if (AssetRegistry* registry = acquisition.m_SceneUpdateRegistry)
        {
            registry->m_Assets[acquisition.m_SceneUpdateIndex].m_Dependencies.swap(
                acquisition.m_RegistrySceneDependencies);
            if (acquisition.m_RepairedSceneDiagnostics)
            {
                registry->m_Assets[acquisition.m_SceneUpdateIndex].m_SourceContentError.clear();
                registry->m_Diagnostics.swap(*acquisition.m_RepairedSceneDiagnostics);
            }
            registry->m_Revision = acquisition.m_UpdatedRegistryRevision;
            manager->m_RegistryRevision = registry->m_Revision;
        }
        if (AssetRegistry* registry = acquisition.m_PrefabUpdateRegistry)
        {
            LoadedAsset* prefab = manager->m_LoadedAssets.Resolve(acquisition.m_RefreshedPrefabHandle);
            if (!prefab || prefab->m_Type != AssetType::Prefab || !acquisition.m_RefreshedPrefabDocument)
                std::terminate();
            std::swap(prefab->m_PrefabDocument, acquisition.m_RefreshedPrefabDocument);
            prefab->m_Data.m_Dependencies.swap(acquisition.m_LoadedPrefabDependencies);
            registry->m_Assets[acquisition.m_PrefabUpdateIndex].m_Dependencies.swap(
                acquisition.m_RegistryPrefabDependencies);
            registry->m_Revision = acquisition.m_UpdatedRegistryRevision;
            manager->m_RegistryRevision = registry->m_Revision;
        }
        m_State->m_RetiredLedgerState = std::move(liveLedger.m_State);
        liveLedger.m_State = std::move(acquisition.m_PreparedLedger);
        acquisition.m_LockedCurrentLedgerState.Reset();
        manager->m_MutationRevision = acquisition.m_PublishedManagerRevision;
        acquisition.m_Phase = PreparedAcquisitionPhase::Published;
        m_State->m_Phase = AssetCommitPermitPhase::Published;
    }

    void AssetStateCommitPermit::PublishWithoutLedgerReplacementAtCommitHook() noexcept
    {
        if (m_State == nullptr || m_State->m_bHasLedgerReplacement ||
            m_State->m_Phase != AssetCommitPermitPhase::Acquired)
        {
            std::terminate();
        }
        PublishRegistryRebind();
        m_State->m_Phase = AssetCommitPermitPhase::Published;
    }

    void AssetStateCommitPermit::PublishRegistryRebind() noexcept
    {
        if (m_State->m_Rebind != nullptr ||
            m_State->m_RegistryPublication != nullptr)
        {
            if (m_State->m_Rebind == nullptr ||
                m_State->m_RegistryPublication == nullptr)
            {
                std::terminate();
            }
            PreparedAssetManagerRebind::State& rebind = *m_State->m_Rebind;
            PreparedAssetRegistryPublication::State& registryPublication =
                *m_State->m_RegistryPublication;
            AssetManager* manager = m_State->m_Manager;
            AssetRegistry* registry = rebind.m_Registry;
            if (manager == nullptr || registry == nullptr ||
                rebind.m_Manager != manager ||
                rebind.m_RegistryPublication != &registryPublication ||
                registryPublication.m_Destination != registry ||
                registryPublication.m_PairedManagerPlan != &rebind ||
                registryPublication.m_Phase != RegistryPublicationPhase::Permitted ||
                rebind.m_Phase != PreparedManagerRebindPhase::Permitted ||
                !manager->m_bCommitPermitActive ||
                !manager->m_bOwnershipMutationActive ||
                manager->m_MutationRevision != rebind.m_CapturedManagerRevision ||
                registry->m_Revision != registryPublication.m_CapturedRevision ||
                registry->m_ExtractorConfigurationRevision !=
                    registryPublication.m_CapturedConfigurationRevision)
            {
                std::terminate();
            }
            for (const LoadedAssetMetadataRebind& update :
                 rebind.m_LoadedAssetUpdates)
            {
                const LoadedAsset* loaded = manager->m_LoadedAssets.Resolve(update.m_Handle);
                if (loaded == nullptr || loaded->m_Data.m_Id != update.m_CandidateData.m_Id ||
                    loaded->m_Type != update.m_CandidateData.m_Type)
                {
                    std::terminate();
                }
            }
            auto& dependencyPlan = rebind.m_DependencyPlan;
            for (const auto& increment : dependencyPlan.m_ExistingIncrements)
            {
                const auto* loaded = manager->m_LoadedAssets.Resolve(increment.m_Handle);
                if (loaded == nullptr || increment.m_Delta == 0 ||
                    loaded->m_ReferenceCount > std::numeric_limits<std::uint32_t>::max() - increment.m_Delta)
                {
                    std::terminate();
                }
            }
            if (dependencyPlan.m_DetachedInsertions.IsPrepared() && !dependencyPlan.m_DetachedInsertions.Publish())
            {
                std::terminate();
            }
            for (const auto& increment : dependencyPlan.m_ExistingIncrements)
            {
                manager->m_LoadedAssets.Resolve(increment.m_Handle)->m_ReferenceCount += increment.m_Delta;
            }

            registry->m_Assets.swap(registryPublication.m_Assets);
            registry->m_Diagnostics.swap(registryPublication.m_Diagnostics);
            registry->m_ByPath.swap(registryPublication.m_ByPath);
            registry->m_ById.swap(registryPublication.m_ById);
            registry->m_ByType.swap(registryPublication.m_ByType);
            registry->m_Revision = registryPublication.m_PublishedRevision;
            for (LoadedAssetMetadataRebind& update : rebind.m_LoadedAssetUpdates)
            {
                LoadedAsset* loaded = manager->m_LoadedAssets.Resolve(update.m_Handle);
                SwapAssetData(loaded->m_Data, update.m_CandidateData);
                if (update.m_Replacement)
                {
                    auto& replacement = *update.m_Replacement;
                    if (loaded->m_Material != nullptr)
                    {
                        loaded->m_Material->ClearLoadedTextureHandles();
                    }
                    std::swap(loaded->m_StaticMesh, replacement.m_StaticMesh);
                    std::swap(loaded->m_Material, replacement.m_Material);
                    std::swap(loaded->m_Texture, replacement.m_Texture);
                    std::swap(loaded->m_Heightfield, replacement.m_Heightfield);
                    loaded->m_MeshSectionMaterials.swap(replacement.m_MeshSectionMaterials);
                    loaded->m_DependentHandles.swap(replacement.m_DependentHandles);
                }
            }
            manager->m_ByPath.swap(rebind.m_DependencyPlan.m_CandidateByPath);
            manager->m_ById.swap(rebind.m_DependencyPlan.m_CandidateById);
            manager->m_RegistryRevision = registryPublication.m_PublishedRevision;
            manager->m_MutationRevision = rebind.m_PublishedManagerRevision;
            registryPublication.m_Phase = RegistryPublicationPhase::Consumed;
            rebind.m_Phase = PreparedManagerRebindPhase::Published;
        }
    }

    void AssetStateCommitPermit::CompleteAfterActivation() noexcept
    {
        if (m_State == nullptr ||
            m_State->m_Phase != AssetCommitPermitPhase::Published)
        {
            std::terminate();
        }
        AssetManager* manager = m_State->m_Manager;
        if (manager == nullptr || !manager->m_bCommitPermitActive ||
            !manager->m_bOwnershipMutationActive)
        {
            std::terminate();
        }
        if (m_State->m_Acquisition != nullptr)
        {
            if (!manager->m_DeferredRetiredReleases.empty())
            {
                std::terminate();
            }
            manager->m_DeferredRetiredReleases.swap(
                m_State->m_Acquisition->m_DeferredRetiredReleases);
            m_State->m_Acquisition->m_Phase =
                PreparedAcquisitionPhase::Consumed;
        }
        if (m_State->m_Rebind != nullptr)
        {
            if (!m_State->m_Rebind->m_DeferredRetiredReleases.empty())
            {
                if (!manager->m_DeferredRetiredReleases.empty())
                {
                    std::terminate();
                }
                manager->m_DeferredRetiredReleases.swap(m_State->m_Rebind->m_DeferredRetiredReleases);
            }
            m_State->m_Rebind->m_Phase = PreparedManagerRebindPhase::Consumed;
        }
        m_State->m_Rebind.Reset();
        m_State->m_RegistryPublication.Reset();
        if (m_State->m_RetiredLedgerState != nullptr)
        {
            m_State->m_RetiredLedgerState->m_bRetired = true;
            m_State->m_RetiredLedgerState.Reset();
        }
        m_State->m_Acquisition.Reset();
        manager->m_bCommitPermitActive = false;
        manager->m_bOwnershipMutationActive = false;
        m_State->m_Phase = AssetCommitPermitPhase::Consumed;
        m_State.Reset();
    }

    void AssetStateCommitPermit::AbortBeforePublication() noexcept
    {
        if (m_State == nullptr)
        {
            return;
        }
        if (m_State->m_Phase == AssetCommitPermitPhase::Published)
        {
            std::terminate();
        }
        AssetManager* manager = m_State->m_Manager;
        m_State->m_Acquisition.Reset();
        m_State->m_Rebind.Reset();
        m_State->m_RegistryPublication.Reset();
        m_State->m_RetiredLedgerState.Reset();
        if (manager != nullptr)
        {
            manager->m_bCommitPermitActive = false;
            manager->m_bOwnershipMutationActive = false;
        }
        m_State->m_Phase = AssetCommitPermitPhase::Consumed;
        m_State.Reset();
    }
}
