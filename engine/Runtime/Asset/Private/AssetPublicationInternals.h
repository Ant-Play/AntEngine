#pragma once

#include "AssetManager.h"
#include "MaterialAsset.h"
#include "PreparedAssetRegistryInternals.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <vector>

namespace Ant::Asset
{
    enum class PreparedAcquisitionPhase : std::uint8_t
    {
        Prepared,
        Permitted,
        Published,
        Consumed,
    };

    enum class AssetCommitPermitPhase : std::uint8_t
    {
        Acquired,
        Published,
        Consumed,
    };

    enum class PreparedManagerRebindPhase : std::uint8_t
    {
        Prepared,
        Permitted,
        Published,
        Consumed,
    };

    struct ExistingAssetReferenceIncrement final
    {
        AssetHandle m_Handle;
        std::uint32_t m_Delta = 0;
    };

    struct LoadedAssetMetadataRebind final
    {
        AssetHandle m_Handle;
        AssetData m_CandidateData;
        std::optional<LoadedAsset> m_Replacement;
    };

    struct PreparedDependencyAcquisitions final
    {
        Ant::Core::HandleTable<LoadedAsset, AssetHandleTag>::DetachedInsertionBatch
            m_DetachedInsertions;
        std::map<AssetPath, AssetHandle> m_CandidateByPath;
        std::map<AssetId, AssetHandle> m_CandidateById;
        std::vector<ExistingAssetReferenceIncrement> m_ExistingIncrements;
    };

    struct AssetAcquisitionLedger::State final
    {
        AssetManager* m_Manager = nullptr;
        std::uint64_t m_PublicationIdentity = 0;
        AssetAcquisitionLedgerKind m_Kind = AssetAcquisitionLedgerKind::Empty;
        std::optional<AssetAcquisitionRecord> m_Scene;
        std::vector<AssetAcquisitionRecord> m_Dependencies;
        bool m_bRetired = false;
    };

    struct PreparedAssetAcquisitionPublication::State final
    {
        AssetManager* m_Manager = nullptr;
        const AssetRegistry* m_Registry = nullptr;
        AssetRegistry::PreparationLease m_RegistryLease;
        const IAssetDecoder* m_Importer = nullptr;
        std::uint64_t m_CapturedRegistryRevision = 0;
        std::uint64_t m_CapturedExtractorConfigurationRevision = 0;
        std::uint64_t m_CapturedManagerRevision = 0;
        std::uint64_t m_PublishedManagerRevision = 0;
        bool m_bHasCurrentLedgerBinding = false;
        Ant::WeakPtr<AssetAcquisitionLedger::State> m_CurrentLedgerState;
        Ant::SharedPtr<AssetAcquisitionLedger::State> m_LockedCurrentLedgerState;
        std::uint64_t m_CapturedCurrentLedgerPublicationIdentity = 0;
        Ant::SharedPtr<AssetAcquisitionLedger::State> m_PreparedLedger;
        std::vector<std::byte> m_AuthoritativeContent;
        std::array<std::byte, 32> m_ContentDigest{};
        PreparedDependencyAcquisitions m_DependencyPlan;
        Ant::SharedPtr<const Ant::Serialization::SceneDocument> m_RefreshedSceneDocument;
        AssetHandle m_RefreshedSceneHandle;
        std::vector<AssetReference> m_LoadedSceneDependencies;
        AssetRegistry* m_SceneUpdateRegistry = nullptr;
        std::size_t m_SceneUpdateIndex = 0;
        std::vector<AssetReference> m_RegistrySceneDependencies;
        std::optional<std::vector<AssetDiagnostic>> m_RepairedSceneDiagnostics;
        AssetRegistry* m_PrefabUpdateRegistry = nullptr;
        std::size_t m_PrefabUpdateIndex = 0;
        AssetHandle m_RefreshedPrefabHandle;
        Ant::SharedPtr<const Ant::Serialization::PrefabDocument> m_RefreshedPrefabDocument;
        std::vector<AssetReference> m_LoadedPrefabDependencies;
        std::vector<AssetReference> m_RegistryPrefabDependencies;
        std::uint64_t m_UpdatedRegistryRevision = 0;
        std::vector<AssetHandle> m_DeferredRetiredReleases;
        Ant::UniquePtr<AssetStateCommitPermit::State> m_PreallocatedPermit;
        PreparedAcquisitionPhase m_Phase = PreparedAcquisitionPhase::Prepared;
    };

    struct AssetStateCommitPermit::State final
    {
        AssetManager* m_Manager = nullptr;
        AssetRegistry::PreparationLease m_RegistryLease;
        Ant::UniquePtr<PreparedAssetAcquisitionPublication::State> m_Acquisition;
        Ant::UniquePtr<PreparedAssetManagerRebind::State> m_Rebind;
        Ant::UniquePtr<PreparedAssetRegistryPublication::State> m_RegistryPublication;
        Ant::SharedPtr<AssetAcquisitionLedger::State> m_RetiredLedgerState;
        AssetCommitPermitPhase m_Phase = AssetCommitPermitPhase::Acquired;
        bool m_bHasLedgerReplacement = false;
    };

    struct PreparedAssetManagerRebind::State final
    {
        ~State() noexcept;

        AssetManager* m_Manager = nullptr;
        AssetRegistry* m_Registry = nullptr;
        PreparedAssetRegistryPublication::State* m_RegistryPublication = nullptr;
        std::uint64_t m_CapturedManagerRevision = 0;
        std::uint64_t m_PublishedManagerRevision = 0;
        std::vector<LoadedAssetMetadataRebind> m_LoadedAssetUpdates;
        PreparedDependencyAcquisitions m_DependencyPlan;
        std::vector<AssetHandle> m_DeferredRetiredReleases;
        std::optional<PreparedAssetAcquisitionPublication> m_Acquisition;
        Ant::UniquePtr<AssetStateCommitPermit::State> m_PreallocatedPermit;
        PreparedManagerRebindPhase m_Phase = PreparedManagerRebindPhase::Prepared;
    };
}
