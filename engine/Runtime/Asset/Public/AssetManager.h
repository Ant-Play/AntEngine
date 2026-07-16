#pragma once

#include "AssetHandle.h"
#include "AssetImporter.h"
#include "AssetRegistry.h"
#include "Handles/HandleTable.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <string>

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

    class AssetManager final
    {
    public:
        AssetManager(
            std::reference_wrapper<const AssetRegistry> registry,
            std::reference_wrapper<const AssetImporter> importer);
        ~AssetManager() noexcept;
        AssetManager(const AssetManager&) = delete;
        AssetManager& operator=(const AssetManager&) = delete;
        AssetManager(AssetManager&&) = delete;
        AssetManager& operator=(AssetManager&&) = delete;

        void Reset(
            std::reference_wrapper<const AssetRegistry> registry,
            std::reference_wrapper<const AssetImporter> importer);

        [[nodiscard]] AssetLoadResult Load(const AssetReference& reference);
        [[nodiscard]] AssetLoadResult Load(const AssetPath& path);

        // Resolve returns an owning reference that may outlive this manager. Asset payloads
        // must not retain or dereference a non-owning AssetManager pointer after its lifetime.
        [[nodiscard]] Ant::SharedPtr<StaticMeshAsset> ResolveStaticMesh(AssetHandle handle) const noexcept;
        [[nodiscard]] Ant::SharedPtr<MaterialAsset> ResolveMaterial(AssetHandle handle) const noexcept;
        [[nodiscard]] Ant::SharedPtr<TextureAsset> ResolveTexture(AssetHandle handle) const noexcept;
        [[nodiscard]] Ant::SharedPtr<Ant::Serialization::SceneDocument> ResolveSceneDocument(AssetHandle handle) const noexcept;
        [[nodiscard]] AssetHandle FindLoadedHandle(const AssetPath& path) const noexcept;
        [[nodiscard]] AssetReference GetAssetReference(AssetHandle handle) const;

        [[nodiscard]] bool Release(AssetHandle handle);
        [[nodiscard]] bool IsLoaded(AssetHandle handle) const noexcept;
        [[nodiscard]] std::size_t GetLoadedCount() const noexcept;
        // Test-only state inspection; production ownership behavior remains unchanged.
        [[nodiscard]] std::uint32_t GetReferenceCountForTesting(AssetHandle handle) const noexcept;
        [[nodiscard]] bool SetReferenceCountForTesting(
            AssetHandle handle,
            std::uint32_t referenceCount) noexcept;
        [[nodiscard]] std::size_t GetPathCacheEntryCountForTesting() const noexcept;
        [[nodiscard]] std::size_t GetIdCacheEntryCountForTesting() const noexcept;

    private:
        class AssetLoadTransaction;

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
        void InvalidateLoadedRuntimeHandles() noexcept;
        void RemoveCacheKeys(const LoadedAsset& asset, AssetHandle handle) noexcept;

        const AssetRegistry* m_Registry = nullptr;
        const AssetImporter* m_Importer = nullptr;
        std::uint64_t m_RegistryRevision = 0;
        Ant::Core::HandleTable<LoadedAsset, AssetHandleTag> m_LoadedAssets;
        std::map<AssetPath, AssetHandle> m_ByPath;
        std::map<AssetId, AssetHandle> m_ById;
        AssetLoadContext* m_ActiveLoadContext = nullptr;
        bool m_bOwnershipMutationActive = false;
        bool m_bImporterExecutionActive = false;
        bool m_bImporterOwnershipViolation = false;
        bool m_bPermanentTeardown = false;
    };
}
