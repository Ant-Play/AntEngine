#pragma once

#include "AssetHandle.h"
#include "RenderAssetResolver.h"
#include "AssetImporter.h"
#include "AssetRegistry.h"
#include "Handles/HandleTable.h"
#include "PreparedAssetAcquisition.h"
#include "PreparedAssetManagerRebind.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace Ant::Asset
{
    struct AssetLoadContext;

    struct AssetLoadResult final
    {
        AssetHandle m_Handle;
        bool m_bSuccess = false;
        std::string m_ErrorMessage;

        [[nodiscard]] bool IsValid() const noexcept { return m_bSuccess; }
        [[nodiscard]] const std::string& GetErrorMessage() const noexcept { return m_ErrorMessage; }
    };

    class AssetManager final : public IRenderAssetResolver
    {
    public:
        AssetManager(
            std::reference_wrapper<const AssetRegistry> registry,
            std::reference_wrapper<const IAssetDecoder> importer);
        ~AssetManager() noexcept;
        AssetManager(const AssetManager&) = delete;
        AssetManager& operator=(const AssetManager&) = delete;
        AssetManager(AssetManager&&) = delete;
        AssetManager& operator=(AssetManager&&) = delete;

        void Reset(
            std::reference_wrapper<const AssetRegistry> registry,
            std::reference_wrapper<const IAssetDecoder> importer);

        [[nodiscard]] AssetLoadResult Load(const AssetReference& reference);
        [[nodiscard]] AssetLoadResult Load(const AssetPath& path);

        // Resolve returns an owning reference that may outlive this manager. Asset payloads
        // must not retain or dereference a non-owning AssetManager pointer after its lifetime.
        [[nodiscard]] Ant::SharedPtr<StaticMeshAsset> ResolveStaticMesh(AssetHandle handle) const noexcept override;
        [[nodiscard]] Ant::SharedPtr<MaterialAsset> ResolveMaterial(AssetHandle handle) const noexcept override;
        [[nodiscard]] Ant::SharedPtr<TextureAsset> ResolveTexture(AssetHandle handle) const noexcept override;
        [[nodiscard]] Ant::SharedPtr<const HeightfieldAsset> ResolveHeightfield(AssetHandle handle) const noexcept override;
        [[nodiscard]] Ant::SharedPtr<const VirtualAssetIndex> ResolveVirtualAsset(AssetHandle) const noexcept override;
        [[nodiscard]] Ant::SharedPtr<const Ant::Serialization::SceneDocument> ResolveSceneDocument(AssetHandle handle) const noexcept;
        [[nodiscard]] Ant::SharedPtr<const Ant::Serialization::PrefabDocument> ResolvePrefabDocument(AssetHandle handle) const noexcept;
        [[nodiscard]] Ant::SharedPtr<const Ant::Script::ScriptProgram> ResolveScriptProgram(AssetHandle handle) const noexcept;
        [[nodiscard]] AssetHandle FindLoadedHandle(const AssetPath& path) const noexcept;
        [[nodiscard]] AssetReference GetAssetReference(AssetHandle handle) const;

        [[nodiscard]] bool Release(AssetHandle handle);
        [[nodiscard]] AssetAcquisitionPreparation PrepareAcquisitionReplacement(
            AssetAcquisitionBatchRequest request);
        // Publish edited bytes with the new dependency ledger. The commit hook updates
        // the registered dependencies and the snapshot behind any existing scene handle.
        [[nodiscard]] AssetAcquisitionPreparation PrepareSceneContentUpdate(
            AssetRegistry& registry, AssetAcquisitionBatchRequest request);
        [[nodiscard]] AssetAcquisitionPreparation
        PreparePathlessSceneDependencyAcquisitionReplacement(
            PathlessSceneDependencyAcquisitionRequest request);
        [[nodiscard]] Ant::Result<
            PreparedAssetManagerRebind,
            AssetManagerRebindPrepareFailure>
        PrepareCompatibleRebind(
            PreparedAssetRegistryPublication& registryPublication,
            AssetManagerRebindRequest request = {});
        [[nodiscard]] AssetStateCommitPermitResult
        AcquirePreparedAcquisitionCommitPermit(
            PreparedAssetAcquisitionPublication&& prepared) noexcept;
        [[nodiscard]] AssetStateCommitPermitResult AcquirePreparedRebindCommitPermit(
            AssetRegistry& registry,
            PreparedAssetRegistryPublication&& registryPublication,
            PreparedAssetManagerRebind&& managerRebind) noexcept;
        [[nodiscard]] bool HasDeferredRetiredReleases() const noexcept;
        void DrainDeferredRetiredReleases() noexcept;
        void RetireLedgerForTeardown(AssetAcquisitionLedger&& ledger) noexcept;
        [[nodiscard]] bool IsLoaded(AssetHandle handle) const noexcept;
        [[nodiscard]] std::size_t GetLoadedCount() const noexcept;
        [[nodiscard]] std::uint64_t GetMutationRevision() const noexcept override;
        [[nodiscard]] AssetHandle ResolveMeshSectionMaterial(
            AssetHandle mesh, std::size_t sectionIndex) const noexcept override;
        // Test-only state inspection; production ownership behavior remains unchanged.
        [[nodiscard]] std::uint32_t GetReferenceCountForTesting(AssetHandle handle) const noexcept;
        [[nodiscard]] bool SetReferenceCountForTesting(
            AssetHandle handle,
            std::uint32_t referenceCount) noexcept;
        [[nodiscard]] std::size_t GetPathCacheEntryCountForTesting() const noexcept;
        [[nodiscard]] std::size_t GetIdCacheEntryCountForTesting() const noexcept;

    private:
        class AssetLoadTransaction;
        class PreparedAcquisitionBuilder;

        [[nodiscard]] AssetAcquisitionPreparation PrepareAcquisition(
            AssetAcquisitionBatchRequest request,
            AssetRegistry* sceneUpdateRegistry,
            const PreparedAssetRegistryPublication* additiveCandidate);

        [[nodiscard]] AssetLoadResult LoadReference(
            const AssetReference& reference,
            AssetLoadContext& context);
        [[nodiscard]] AssetLoadResult LoadData(
            const AssetData& data,
            AssetLoadContext& context);
        [[nodiscard]] bool IsTentativeHandle(AssetHandle handle) const noexcept;
        [[nodiscard]] std::size_t GetTentativeLoadedCount() const noexcept;
        [[nodiscard]] bool IsRegistryRevisionCurrent(std::uint64_t expectedRevision) const noexcept;
        [[nodiscard]] AssetLoadResult MakeRegistryChangedFailure() const;
        [[nodiscard]] bool ReleaseInternal(AssetHandle handle) noexcept;
        [[nodiscard]] bool RejectImporterOwnershipOperation() noexcept;
        void InvalidateLoadedRuntimeHandles() noexcept;
        void RemoveCacheKeys(const LoadedAsset& asset, AssetHandle handle) noexcept;

        const AssetRegistry* m_Registry = nullptr;
        const IAssetDecoder* m_Importer = nullptr;
        std::uint64_t m_RegistryRevision = 0;
        Ant::Core::HandleTable<LoadedAsset, AssetHandleTag> m_LoadedAssets;
        std::map<AssetPath, AssetHandle> m_ByPath;
        std::map<AssetId, AssetHandle> m_ById;
        AssetLoadContext* m_ActiveLoadContext = nullptr;
        bool m_bOwnershipMutationActive = false;
        bool m_bImporterExecutionActive = false;
        bool m_bImporterOwnershipViolation = false;
        bool m_bCommitPermitActive = false;
        bool m_bDeferredDrainActive = false;
        bool m_bPermanentTeardown = false;
        std::uint64_t m_MutationRevision = 1;
        std::vector<AssetHandle> m_DeferredRetiredReleases;

        friend class PreparedAssetAcquisitionPublication;
        friend class PreparedAssetManagerRebind;
        friend class AssetStateCommitPermit;
    };
}
