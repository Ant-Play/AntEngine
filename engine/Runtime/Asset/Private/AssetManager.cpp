#include "AssetManager.h"

#include "MaterialAsset.h"
#include "StaticMeshAsset.h"
#include "TextureAsset.h"
#include "Logging/Log.h"

#include <algorithm>
#include <limits>
#include <vector>

namespace Ant::Asset
{
    ANT_DEFINE_LOG_CATEGORY_STATIC(LogAssetManager, Log, VeryVerbose);

    struct AssetLoadContext final
    {
        std::vector<AssetHandle> m_AcquiredHandles;
        std::vector<AssetHandle> m_TentativeHandles;
        std::vector<AssetPath> m_LoadStack;
        std::uint64_t m_RegistryRevision = 0;
    };

    class AssetManager::AssetLoadTransaction final
    {
    public:
        AssetLoadTransaction(AssetManager& manager, AssetLoadContext& context) noexcept
            : m_Manager(manager)
            , m_Context(context)
        {
        }

        AssetLoadTransaction(const AssetLoadTransaction&) = delete;
        AssetLoadTransaction& operator=(const AssetLoadTransaction&) = delete;

        ~AssetLoadTransaction()
        {
            if (m_bCommitted)
            {
                return;
            }

            for (auto acquired = m_Context.m_AcquiredHandles.rbegin();
                 acquired != m_Context.m_AcquiredHandles.rend();
                 ++acquired)
            {
                const bool bReleased = m_Manager.ReleaseInternal(*acquired);
                (void)bReleased;
            }
        }

        void Commit() noexcept
        {
            m_bCommitted = true;
        }

    private:
        AssetManager& m_Manager;
        AssetLoadContext& m_Context;
        bool m_bCommitted = false;
    };

    namespace
    {
        constexpr std::size_t MaxAssetDependencyDepth = 64;

        [[nodiscard]] bool HasSameIdentity(
            const AssetData& left,
            const AssetData& right) noexcept
        {
            return left.m_Id == right.m_Id && left.m_Path == right.m_Path &&
                left.m_Type == right.m_Type;
        }

        void InvalidateRuntimeHandles(LoadedAsset& asset) noexcept
        {
            if (asset.m_Material != nullptr)
            {
                asset.m_Material->SetLoadedAlbedoTextureHandle({});
            }
        }

        [[nodiscard]] Ant::SharedPtr<MaterialAsset> CloneMaterialForManager(
            const MaterialAsset& material)
        {
            return Ant::MakeShared<MaterialAsset>(
                material.GetBaseColor(),
                material.GetAlbedoTextureReference(),
                AssetHandle{},
                material.GetDebugName());
        }

        class MaterialRuntimeHandleGuard final
        {
        public:
            MaterialRuntimeHandleGuard() = default;
            MaterialRuntimeHandleGuard(const MaterialRuntimeHandleGuard&) = delete;
            MaterialRuntimeHandleGuard& operator=(const MaterialRuntimeHandleGuard&) = delete;

            ~MaterialRuntimeHandleGuard()
            {
                if (m_Material != nullptr)
                {
                    m_Material->SetLoadedAlbedoTextureHandle({});
                }
            }

            void Track(const Ant::SharedPtr<MaterialAsset>& material) noexcept
            {
                m_Material = material;
            }
            void Commit() noexcept { m_Material.Reset(); }

        private:
            Ant::SharedPtr<MaterialAsset> m_Material;
        };

        class AssetLoadStackGuard final
        {
        public:
            AssetLoadStackGuard(std::vector<AssetPath>& loadStack, const AssetPath& path)
                : m_LoadStack(loadStack)
            {
                m_LoadStack.push_back(path);
            }

            AssetLoadStackGuard(const AssetLoadStackGuard&) = delete;
            AssetLoadStackGuard& operator=(const AssetLoadStackGuard&) = delete;

            ~AssetLoadStackGuard()
            {
                m_LoadStack.pop_back();
            }

        private:
            std::vector<AssetPath>& m_LoadStack;
        };

        class ActiveAssetLoadContextGuard final
        {
        public:
            ActiveAssetLoadContextGuard(
                AssetLoadContext*& activeContext,
                AssetLoadContext& context) noexcept
                : m_ActiveContext(activeContext)
                , m_PreviousContext(activeContext)
            {
                m_ActiveContext = &context;
            }

            ActiveAssetLoadContextGuard(const ActiveAssetLoadContextGuard&) = delete;
            ActiveAssetLoadContextGuard& operator=(const ActiveAssetLoadContextGuard&) = delete;

            ~ActiveAssetLoadContextGuard()
            {
                m_ActiveContext = m_PreviousContext;
            }

        private:
            AssetLoadContext*& m_ActiveContext;
            AssetLoadContext* m_PreviousContext = nullptr;
        };

        class OwnershipMutationGuard final
        {
        public:
            explicit OwnershipMutationGuard(bool& ownershipMutationActive) noexcept
                : m_OwnershipMutationActive(ownershipMutationActive)
                , m_bPreviousState(ownershipMutationActive)
            {
                m_OwnershipMutationActive = true;
            }

            OwnershipMutationGuard(const OwnershipMutationGuard&) = delete;
            OwnershipMutationGuard& operator=(const OwnershipMutationGuard&) = delete;

            ~OwnershipMutationGuard()
            {
                m_OwnershipMutationActive = m_bPreviousState;
            }

        private:
            bool& m_OwnershipMutationActive;
            bool m_bPreviousState = false;
        };

        class ImporterExecutionGuard final
        {
        public:
            explicit ImporterExecutionGuard(bool& importerExecutionActive) noexcept
                : m_ImporterExecutionActive(importerExecutionActive)
                , m_bPreviousState(importerExecutionActive)
            {
                m_ImporterExecutionActive = true;
            }

            ImporterExecutionGuard(const ImporterExecutionGuard&) = delete;
            ImporterExecutionGuard& operator=(const ImporterExecutionGuard&) = delete;

            ~ImporterExecutionGuard()
            {
                m_ImporterExecutionActive = m_bPreviousState;
            }

        private:
            bool& m_ImporterExecutionActive;
            bool m_bPreviousState = false;
        };

        [[nodiscard]] AssetLoadResult ValidateReferenceMatchesData(
            const AssetReference& reference,
            const AssetData& data)
        {
            if (!reference.IsPersistent() && reference.GetAssetPath().IsValid() &&
                reference.GetAssetPath() != data.m_Path)
            {
                return AssetLoadResult{
                    .m_ErrorMessage = "asset reference id/path mismatch: id " +
                        reference.GetId().ToString() + " resolved to " +
                        data.m_Path.ToString() + " but reference path is " +
                        reference.GetAssetPath().ToString(),
                };
            }

            if (reference.GetTypeHint() != AssetType::Unknown &&
                reference.GetTypeHint() != data.m_Type)
            {
                return AssetLoadResult{
                    .m_ErrorMessage = "asset reference type mismatch for " +
                        data.m_Path.ToString() + ": expected " +
                        std::string(AssetTypeToString(reference.GetTypeHint())) +
                        " but registry type is " +
                        std::string(AssetTypeToString(data.m_Type)),
                };
            }

            return AssetLoadResult{ .m_bSuccess = true };
        }

        [[nodiscard]] AssetLoadResult ValidateImportedAsset(
            const LoadedAsset& asset,
            const AssetData& expectedData)
        {
            if (asset.m_Data.m_Id != expectedData.m_Id || asset.m_Data.m_Path != expectedData.m_Path)
            {
                return AssetLoadResult{ .m_ErrorMessage = "importer returned an asset with mismatched identity" };
            }
            if (asset.m_Data.m_Type != expectedData.m_Type ||
                asset.m_Type != expectedData.m_Type)
            {
                return AssetLoadResult{ .m_ErrorMessage = "importer returned an asset with mismatched type" };
            }

            const bool bHasUnexpectedPayload =
                (expectedData.m_Type != AssetType::StaticMesh && asset.m_StaticMesh != nullptr) ||
                (expectedData.m_Type != AssetType::Material && asset.m_Material != nullptr) ||
                (expectedData.m_Type != AssetType::Texture && asset.m_Texture != nullptr) ||
                (expectedData.m_Type != AssetType::Scene && asset.m_SceneDocument != nullptr);
            const bool bHasExpectedPayload =
                (expectedData.m_Type == AssetType::StaticMesh && asset.m_StaticMesh != nullptr) ||
                (expectedData.m_Type == AssetType::Material && asset.m_Material != nullptr) ||
                (expectedData.m_Type == AssetType::Texture && asset.m_Texture != nullptr) ||
                (expectedData.m_Type == AssetType::Scene && asset.m_SceneDocument != nullptr);
            if (!bHasExpectedPayload || bHasUnexpectedPayload)
            {
                return AssetLoadResult{ .m_ErrorMessage = "importer returned an asset with invalid payload" };
            }
            if (!asset.m_DependentHandles.empty())
            {
                return AssetLoadResult{ .m_ErrorMessage = "importer returned an asset with prepopulated dependencies" };
            }
            if (asset.m_Material != nullptr &&
                asset.m_Material->GetLoadedAlbedoTextureHandle().IsValid())
            {
                return AssetLoadResult{ .m_ErrorMessage = "importer returned an asset with a prepopulated runtime handle" };
            }
            if (asset.m_ReferenceCount != 1)
            {
                return AssetLoadResult{ .m_ErrorMessage = "importer returned an asset with invalid reference count" };
            }
            return AssetLoadResult{ .m_bSuccess = true };
        }

        [[nodiscard]] AssetLoadResult MakeCycleFailure(
            const AssetLoadContext& context,
            const AssetPath& repeatedPath)
        {
            std::string message = "asset dependency cycle detected: ";
            for (const AssetPath& path : context.m_LoadStack)
            {
                message += path.ToString() + " -> ";
            }
            message += repeatedPath.ToString();
            return AssetLoadResult{ .m_ErrorMessage = std::move(message) };
        }

        void PrepareAcquisitionRecord(AssetLoadContext& context)
        {
            context.m_AcquiredHandles.reserve(context.m_AcquiredHandles.size() + 1);
        }

        void PreparePublicationRecord(AssetLoadContext& context)
        {
            PrepareAcquisitionRecord(context);
            context.m_TentativeHandles.reserve(context.m_TentativeHandles.size() + 1);
        }

        void ReplaceDependentAcquisitionsWithOwner(
            AssetLoadContext& context,
            const std::vector<AssetHandle>& dependentHandles,
            AssetHandle ownerHandle)
        {
            context.m_AcquiredHandles.push_back(ownerHandle);
            for (const AssetHandle dependentHandle : dependentHandles)
            {
                for (std::size_t index = context.m_AcquiredHandles.size(); index > 0; --index)
                {
                    if (context.m_AcquiredHandles[index - 1] == dependentHandle)
                    {
                        context.m_AcquiredHandles.erase(
                            context.m_AcquiredHandles.begin() +
                            static_cast<std::ptrdiff_t>(index - 1));
                        break;
                    }
                }
            }
        }
    }

    AssetManager::AssetManager(
        std::reference_wrapper<const AssetRegistry> registry,
        std::reference_wrapper<const AssetImporter> importer)
        : m_Registry(&registry.get())
        , m_Importer(&importer.get())
        , m_RegistryRevision(registry.get().GetRevision())
    {
    }

    AssetManager::~AssetManager() noexcept
    {
        m_bPermanentTeardown = true;
        m_bOwnershipMutationActive = true;
        m_ActiveLoadContext = nullptr;
        InvalidateLoadedRuntimeHandles();
        m_ByPath.clear();
        m_ById.clear();
        m_LoadedAssets.DestroyAll();
    }

    void AssetManager::Reset(
        std::reference_wrapper<const AssetRegistry> registry,
        std::reference_wrapper<const AssetImporter> importer)
    {
        if (m_bPermanentTeardown)
        {
            return;
        }
        if (m_bImporterExecutionActive)
        {
            m_bImporterOwnershipViolation = true;
            return;
        }
        if (m_ActiveLoadContext != nullptr)
        {
            return;
        }
        if (m_bOwnershipMutationActive)
        {
            return;
        }
        if (registry.get().IsMutationActive())
        {
            return;
        }

        OwnershipMutationGuard ownershipMutationGuard(m_bOwnershipMutationActive);
        InvalidateLoadedRuntimeHandles();
        m_LoadedAssets.Clear();
        m_ByPath.clear();
        m_ById.clear();
        m_Registry = &registry.get();
        m_Importer = &importer.get();
        m_RegistryRevision = registry.get().GetRevision();
    }

    AssetLoadResult AssetManager::Load(const AssetReference& reference)
    {
        if (m_bPermanentTeardown)
        {
            return AssetLoadResult{ .m_ErrorMessage = "AssetManager is tearing down" };
        }
        if (m_bImporterExecutionActive)
        {
            m_bImporterOwnershipViolation = true;
            return AssetLoadResult{
                .m_ErrorMessage = "AssetManager::Load is not allowed during importer execution",
            };
        }
        if (m_ActiveLoadContext != nullptr)
        {
            return AssetLoadResult{
                .m_ErrorMessage = "AssetManager::Load is not allowed while an asset load transaction is active",
            };
        }
        if (m_bOwnershipMutationActive)
        {
            return AssetLoadResult{
                .m_ErrorMessage = "AssetManager::Load is not allowed while an ownership mutation is active",
            };
        }
        if (!IsRegistryRevisionCurrent(m_RegistryRevision))
        {
            return MakeRegistryChangedFailure();
        }

        OwnershipMutationGuard ownershipMutationGuard(m_bOwnershipMutationActive);
        AssetLoadContext context;
        context.m_RegistryRevision = m_RegistryRevision;
        AssetLoadTransaction transaction(*this, context);
        ActiveAssetLoadContextGuard activeContextGuard(m_ActiveLoadContext, context);
        AssetLoadResult result = LoadReference(reference, context);
        if (result.IsValid() && !IsRegistryRevisionCurrent(context.m_RegistryRevision))
        {
            result = MakeRegistryChangedFailure();
        }
        if (result.IsValid())
        {
            transaction.Commit();
        }
        return result;
    }

    AssetLoadResult AssetManager::LoadReference(
        const AssetReference& reference,
        AssetLoadContext& context)
    {
        if (!IsRegistryRevisionCurrent(context.m_RegistryRevision))
        {
            return MakeRegistryChangedFailure();
        }
        if (!reference.IsValid())
        {
            return AssetLoadResult{ .m_ErrorMessage = "invalid asset reference" };
        }
        if (m_Registry == nullptr)
        {
            return AssetLoadResult{ .m_ErrorMessage = "asset registry is not available" };
        }
        if (reference.IsPersistent())
        {
            const AssetData* data = nullptr;
            if (reference.GetAssetPath().IsValid())
            {
                const AssetData* pathData =
                    m_Registry->FindByPath(reference.GetAssetPath());
                if (pathData != nullptr && pathData->m_Id == reference.GetId())
                {
                    data = pathData;
                }
            }
            if (data == nullptr)
            {
                data = m_Registry->FindById(reference.GetId());
            }
            if (data != nullptr)
            {
                AssetLoadResult validation = ValidateReferenceMatchesData(reference, *data);
                if (!validation.IsValid())
                {
                    return validation;
                }
                return LoadData(*data, context);
            }
            return AssetLoadResult{
                .m_ErrorMessage = "missing persistent asset id " + reference.GetId().ToString(),
            };
        }
        if (reference.GetAssetPath().IsValid())
        {
            const AssetData* data = m_Registry->FindByPath(reference.GetAssetPath());
            if (data == nullptr)
            {
                return AssetLoadResult{
                    .m_ErrorMessage = "missing asset " + reference.GetAssetPath().ToString(),
                };
            }
            AssetLoadResult validation = ValidateReferenceMatchesData(reference, *data);
            if (!validation.IsValid())
            {
                return validation;
            }
            return LoadData(*data, context);
        }
        return AssetLoadResult{ .m_ErrorMessage = "invalid asset reference" };
    }

    AssetLoadResult AssetManager::Load(const AssetPath& path)
    {
        if (m_bPermanentTeardown)
        {
            return AssetLoadResult{ .m_ErrorMessage = "AssetManager is tearing down" };
        }
        if (m_bImporterExecutionActive)
        {
            m_bImporterOwnershipViolation = true;
            return AssetLoadResult{
                .m_ErrorMessage = "AssetManager::Load is not allowed during importer execution",
            };
        }
        if (m_ActiveLoadContext != nullptr)
        {
            return AssetLoadResult{
                .m_ErrorMessage = "AssetManager::Load is not allowed while an asset load transaction is active",
            };
        }
        if (m_bOwnershipMutationActive)
        {
            return AssetLoadResult{
                .m_ErrorMessage = "AssetManager::Load is not allowed while an ownership mutation is active",
            };
        }
        if (!IsRegistryRevisionCurrent(m_RegistryRevision))
        {
            return MakeRegistryChangedFailure();
        }

        OwnershipMutationGuard ownershipMutationGuard(m_bOwnershipMutationActive);
        AssetLoadContext context;
        context.m_RegistryRevision = m_RegistryRevision;
        AssetLoadTransaction transaction(*this, context);
        ActiveAssetLoadContextGuard activeContextGuard(m_ActiveLoadContext, context);
        if (m_Registry == nullptr)
        {
            return AssetLoadResult{ .m_ErrorMessage = "asset registry is not available" };
        }
        const AssetData* data = m_Registry->FindByPath(path);
        if (data == nullptr)
        {
            return AssetLoadResult{ .m_ErrorMessage = "missing asset " + path.ToString() };
        }
        AssetLoadResult result = LoadData(*data, context);
        if (result.IsValid() && !IsRegistryRevisionCurrent(context.m_RegistryRevision))
        {
            result = MakeRegistryChangedFailure();
        }
        if (result.IsValid())
        {
            transaction.Commit();
        }
        return result;
    }

    Ant::SharedPtr<StaticMeshAsset> AssetManager::ResolveStaticMesh(AssetHandle handle) const noexcept
    {
        if (m_bPermanentTeardown || IsTentativeHandle(handle))
        {
            return nullptr;
        }
        const LoadedAsset* asset = m_LoadedAssets.Resolve(handle);
        return asset != nullptr && asset->m_Type == AssetType::StaticMesh ? asset->m_StaticMesh : nullptr;
    }

    Ant::SharedPtr<MaterialAsset> AssetManager::ResolveMaterial(AssetHandle handle) const noexcept
    {
        if (m_bPermanentTeardown || IsTentativeHandle(handle))
        {
            return nullptr;
        }
        const LoadedAsset* asset = m_LoadedAssets.Resolve(handle);
        return asset != nullptr && asset->m_Type == AssetType::Material ? asset->m_Material : nullptr;
    }

    Ant::SharedPtr<TextureAsset> AssetManager::ResolveTexture(AssetHandle handle) const noexcept
    {
        if (m_bPermanentTeardown || IsTentativeHandle(handle))
        {
            return nullptr;
        }
        const LoadedAsset* asset = m_LoadedAssets.Resolve(handle);
        return asset != nullptr && asset->m_Type == AssetType::Texture ? asset->m_Texture : nullptr;
    }

    Ant::SharedPtr<Ant::Serialization::SceneDocument> AssetManager::ResolveSceneDocument(AssetHandle handle) const noexcept
    {
        if (m_bPermanentTeardown || IsTentativeHandle(handle))
        {
            return nullptr;
        }
        const LoadedAsset* asset = m_LoadedAssets.Resolve(handle);
        return asset != nullptr && asset->m_Type == AssetType::Scene ? asset->m_SceneDocument : nullptr;
    }

    AssetHandle AssetManager::FindLoadedHandle(const AssetPath& path) const noexcept
    {
        if (m_bPermanentTeardown)
        {
            return {};
        }
        const auto found = m_ByPath.find(path);
        if (found == m_ByPath.end())
        {
            return {};
        }
        return IsLoaded(found->second) ? found->second : AssetHandle{};
    }

    AssetReference AssetManager::GetAssetReference(AssetHandle handle) const
    {
        if (m_bPermanentTeardown || IsTentativeHandle(handle))
        {
            return {};
        }
        const LoadedAsset* asset = m_LoadedAssets.Resolve(handle);
        if (asset == nullptr)
        {
            return {};
        }
        if (asset->m_Data.m_Id.IsPersistent())
        {
            return AssetReference::FromIdAndPath(
                asset->m_Data.m_Id,
                asset->m_Data.m_Path,
                asset->m_Data.m_Type);
        }
        return AssetReference(asset->m_Data.m_Path.ToString());
    }

    bool AssetManager::Release(AssetHandle handle)
    {
        if (m_bPermanentTeardown || IsTentativeHandle(handle))
        {
            return false;
        }
        if (m_bImporterExecutionActive)
        {
            m_bImporterOwnershipViolation = true;
            return false;
        }
        if (m_ActiveLoadContext != nullptr)
        {
            return false;
        }
        if (m_bOwnershipMutationActive)
        {
            return false;
        }

        OwnershipMutationGuard ownershipMutationGuard(m_bOwnershipMutationActive);
        return ReleaseInternal(handle);
    }

    bool AssetManager::ReleaseInternal(AssetHandle handle) noexcept
    {
        LoadedAsset* asset = m_LoadedAssets.Resolve(handle);
        if (asset == nullptr)
        {
            return false;
        }
        if (asset->m_ReferenceCount > 1)
        {
            --asset->m_ReferenceCount;
            return true;
        }

        // Transaction rollback reaches this noexcept path; all ownership teardown below is
        // allocation-free so failure cannot strand a partially released asset graph.
        InvalidateRuntimeHandles(*asset);
        std::vector<AssetHandle> dependentHandles = std::move(asset->m_DependentHandles);
        RemoveCacheKeys(*asset, handle);
        const bool bRemoved = m_LoadedAssets.Remove(handle);
        for (const AssetHandle dependentHandle : dependentHandles)
        {
            const bool bDependencyReleased = ReleaseInternal(dependentHandle);
            (void)bDependencyReleased;
        }
        return bRemoved;
    }

    bool AssetManager::IsLoaded(AssetHandle handle) const noexcept
    {
        if (m_bPermanentTeardown || IsTentativeHandle(handle))
        {
            return false;
        }
        return m_LoadedAssets.Resolve(handle) != nullptr;
    }

    std::size_t AssetManager::GetLoadedCount() const noexcept
    {
        if (m_bPermanentTeardown)
        {
            return 0;
        }
        return m_LoadedAssets.GetLiveCount() - GetTentativeLoadedCount();
    }

    std::uint32_t AssetManager::GetReferenceCountForTesting(AssetHandle handle) const noexcept
    {
        if (m_bPermanentTeardown || IsTentativeHandle(handle))
        {
            return 0;
        }
        const LoadedAsset* asset = m_LoadedAssets.Resolve(handle);
        return asset != nullptr ? asset->m_ReferenceCount : 0;
    }

    bool AssetManager::SetReferenceCountForTesting(
        AssetHandle handle,
        std::uint32_t referenceCount) noexcept
    {
        if (m_bPermanentTeardown || m_bImporterExecutionActive ||
            m_ActiveLoadContext != nullptr || m_bOwnershipMutationActive || referenceCount == 0 ||
            IsTentativeHandle(handle))
        {
            return false;
        }
        LoadedAsset* asset = m_LoadedAssets.Resolve(handle);
        if (asset == nullptr)
        {
            return false;
        }
        asset->m_ReferenceCount = referenceCount;
        return true;
    }

    std::size_t AssetManager::GetPathCacheEntryCountForTesting() const noexcept
    {
        return static_cast<std::size_t>(std::count_if(
            m_ByPath.begin(),
            m_ByPath.end(),
            [this](const auto& entry)
            {
                return !IsTentativeHandle(entry.second);
            }));
    }

    std::size_t AssetManager::GetIdCacheEntryCountForTesting() const noexcept
    {
        return static_cast<std::size_t>(std::count_if(
            m_ById.begin(),
            m_ById.end(),
            [this](const auto& entry)
            {
                return !IsTentativeHandle(entry.second);
            }));
    }

    bool AssetManager::IsTentativeHandle(AssetHandle handle) const noexcept
    {
        if (m_ActiveLoadContext == nullptr)
        {
            return false;
        }
        return std::find(
                   m_ActiveLoadContext->m_TentativeHandles.begin(),
                   m_ActiveLoadContext->m_TentativeHandles.end(),
                   handle) != m_ActiveLoadContext->m_TentativeHandles.end();
    }

    std::size_t AssetManager::GetTentativeLoadedCount() const noexcept
    {
        if (m_ActiveLoadContext == nullptr)
        {
            return 0;
        }

        return static_cast<std::size_t>(std::count_if(
            m_ActiveLoadContext->m_TentativeHandles.begin(),
            m_ActiveLoadContext->m_TentativeHandles.end(),
            [this](AssetHandle handle)
            {
                return m_LoadedAssets.Resolve(handle) != nullptr;
            }));
    }

    bool AssetManager::IsRegistryRevisionCurrent(std::uint64_t expectedRevision) const noexcept
    {
        return m_Registry != nullptr && !m_Registry->IsMutationActive() &&
            m_Registry->GetRevision() == expectedRevision;
    }

    AssetLoadResult AssetManager::MakeRegistryChangedFailure() const
    {
        return AssetLoadResult{
            .m_ErrorMessage =
                "asset registry changed; call AssetManager::Reset before loading assets",
        };
    }

    AssetLoadResult AssetManager::LoadData(
        const AssetData& registryData,
        AssetLoadContext& context)
    {
        if (m_Importer == nullptr)
        {
            return AssetLoadResult{ .m_ErrorMessage = "asset importer is not available" };
        }
        if (!IsRegistryRevisionCurrent(context.m_RegistryRevision))
        {
            return MakeRegistryChangedFailure();
        }

        const AssetData data = registryData;

        if (data.m_Id.IsPersistent())
        {
            const auto found = m_ById.find(data.m_Id);
            if (found != m_ById.end())
            {
                if (LoadedAsset* loaded = m_LoadedAssets.Resolve(found->second))
                {
                    if (HasSameIdentity(loaded->m_Data, data))
                    {
                        if (loaded->m_ReferenceCount ==
                            std::numeric_limits<std::uint32_t>::max())
                        {
                            return AssetLoadResult{
                                .m_ErrorMessage = "asset reference count limit reached for " +
                                    data.m_Path.ToString(),
                            };
                        }
                        PrepareAcquisitionRecord(context);
                        ++loaded->m_ReferenceCount;
                        context.m_AcquiredHandles.push_back(found->second);
                        ANT_LOG(LogAssetManager, Verbose, "Asset cache hit by id: {}", data.m_Id.ToString());
                        return AssetLoadResult{ .m_Handle = found->second, .m_bSuccess = true };
                    }
                }
            }
        }

        const auto foundByPath = m_ByPath.find(data.m_Path);
        if (foundByPath != m_ByPath.end())
        {
            if (LoadedAsset* loaded = m_LoadedAssets.Resolve(foundByPath->second))
            {
                if (HasSameIdentity(loaded->m_Data, data))
                {
                    if (loaded->m_ReferenceCount ==
                        std::numeric_limits<std::uint32_t>::max())
                    {
                        return AssetLoadResult{
                            .m_ErrorMessage = "asset reference count limit reached for " +
                                data.m_Path.ToString(),
                        };
                    }
                    PrepareAcquisitionRecord(context);
                    ++loaded->m_ReferenceCount;
                    context.m_AcquiredHandles.push_back(foundByPath->second);
                    ANT_LOG(LogAssetManager, Verbose, "Asset cache hit by path: {}", data.m_Path.ToString());
                    return AssetLoadResult{ .m_Handle = foundByPath->second, .m_bSuccess = true };
                }
            }
        }

        if (std::find(context.m_LoadStack.begin(), context.m_LoadStack.end(), data.m_Path) !=
            context.m_LoadStack.end())
        {
            return MakeCycleFailure(context, data.m_Path);
        }
        if (context.m_LoadStack.size() >= MaxAssetDependencyDepth)
        {
            return AssetLoadResult{
                .m_ErrorMessage = "asset dependency depth limit 64 exceeded while loading " +
                    data.m_Path.ToString(),
            };
        }
        AssetLoadStackGuard loadStackGuard(context.m_LoadStack, data.m_Path);

        const std::size_t importAcquisitionStart = context.m_AcquiredHandles.size();
        m_bImporterOwnershipViolation = false;
        AssetImportResult importResult;
        {
            ImporterExecutionGuard importerExecutionGuard(m_bImporterExecutionActive);
            importResult = m_Importer->Import(data);
        }
        const bool bImporterOwnershipViolation = m_bImporterOwnershipViolation;
        m_bImporterOwnershipViolation = false;
        LoadedAsset& importedAsset = importResult.m_LoadedAsset;
        MaterialRuntimeHandleGuard runtimeHandleGuard;
        if (!IsRegistryRevisionCurrent(context.m_RegistryRevision))
        {
            return MakeRegistryChangedFailure();
        }
        if (bImporterOwnershipViolation)
        {
            return AssetLoadResult{
                .m_ErrorMessage = "importer attempted a public AssetManager ownership operation for " +
                    data.m_Path.ToString(),
            };
        }
        if (!importResult.IsValid())
        {
            ANT_LOG(
                LogAssetManager,
                Warning,
                "Failed to import {}: {}",
                data.m_Path.ToString(),
                importResult.m_ErrorMessage);
            return AssetLoadResult{ .m_ErrorMessage = importResult.m_ErrorMessage };
        }
        if (context.m_AcquiredHandles.size() != importAcquisitionStart)
        {
            return AssetLoadResult{
                .m_ErrorMessage = "importer performed unmanaged asset loads for " +
                    data.m_Path.ToString(),
            };
        }

        AssetLoadResult importedAssetValidation = ValidateImportedAsset(importedAsset, data);
        if (!importedAssetValidation.IsValid())
        {
            return importedAssetValidation;
        }
        if (importedAsset.m_Type == AssetType::Material && importedAsset.m_Material != nullptr)
        {
            importedAsset.m_Material = CloneMaterialForManager(*importedAsset.m_Material);
            const AssetReference& albedoReference =
                importedAsset.m_Material->GetAlbedoTextureReference();
            if (albedoReference.IsValid())
            {
                AssetLoadResult textureLoad = LoadReference(albedoReference, context);
                if (!textureLoad.IsValid())
                {
                    return AssetLoadResult{
                        .m_ErrorMessage = "failed to load material texture dependency for " +
                            data.m_Path.ToString() + ": " + textureLoad.GetErrorMessage(),
                    };
                }
                const LoadedAsset* textureAsset = m_LoadedAssets.Resolve(textureLoad.m_Handle);
                if (textureAsset == nullptr || textureAsset->m_Type != AssetType::Texture ||
                    textureAsset->m_Texture == nullptr)
                {
                    return AssetLoadResult{
                        .m_ErrorMessage = "material texture dependency resolved to the wrong asset type for " +
                            data.m_Path.ToString(),
                    };
                }
                importedAsset.m_Material->SetLoadedAlbedoTextureHandle(textureLoad.m_Handle);
                runtimeHandleGuard.Track(importedAsset.m_Material);
                importedAsset.m_DependentHandles.push_back(textureLoad.m_Handle);
            }
        }

        if (!IsRegistryRevisionCurrent(context.m_RegistryRevision))
        {
            return MakeRegistryChangedFailure();
        }

        PreparePublicationRecord(context);
        AssetHandle handle = m_LoadedAssets.Insert(std::move(importResult.m_LoadedAsset));
        context.m_TentativeHandles.push_back(handle);
        const LoadedAsset* loadedAsset = m_LoadedAssets.Resolve(handle);
        ANT_CHECK(loadedAsset != nullptr);
        ReplaceDependentAcquisitionsWithOwner(
            context,
            loadedAsset->m_DependentHandles,
            handle);
        const AssetData* canonicalPathData = m_Registry->FindByPath(data.m_Path);
        if (canonicalPathData != nullptr && HasSameIdentity(*canonicalPathData, data))
        {
            m_ByPath[data.m_Path] = handle;
        }
        if (data.m_Id.IsPersistent())
        {
            const AssetData* canonicalIdData = m_Registry->FindById(data.m_Id);
            if (canonicalIdData != nullptr && HasSameIdentity(*canonicalIdData, data))
            {
                m_ById[data.m_Id] = handle;
            }
        }

        ANT_LOG(
            LogAssetManager,
            Verbose,
            "Loaded {} asset {}",
            AssetTypeToString(data.m_Type),
            data.m_Path.ToString());
        if (!IsRegistryRevisionCurrent(context.m_RegistryRevision))
        {
            return MakeRegistryChangedFailure();
        }
        runtimeHandleGuard.Commit();
        return AssetLoadResult{ .m_Handle = handle, .m_bSuccess = true };
    }

    void AssetManager::InvalidateLoadedRuntimeHandles() noexcept
    {
        for (const auto& [path, handle] : m_ByPath)
        {
            (void)path;
            if (LoadedAsset* asset = m_LoadedAssets.Resolve(handle))
            {
                InvalidateRuntimeHandles(*asset);
            }
        }
    }

    void AssetManager::RemoveCacheKeys(const LoadedAsset& asset, AssetHandle handle) noexcept
    {
        const auto pathIt = m_ByPath.find(asset.m_Data.m_Path);
        if (pathIt != m_ByPath.end() && pathIt->second == handle)
        {
            m_ByPath.erase(pathIt);
        }
        if (asset.m_Data.m_Id.IsPersistent())
        {
            const auto idIt = m_ById.find(asset.m_Data.m_Id);
            if (idIt != m_ById.end() && idIt->second == handle)
            {
                m_ById.erase(idIt);
            }
        }
    }
}
