#include "AssetManager.h"

#include "MaterialAsset.h"
#include "StaticMeshAsset.h"
#include "TextureAsset.h"
#include "Logging/Log.h"

namespace Ant::Asset
{
    ANT_DEFINE_LOG_CATEGORY_STATIC(LogAssetManager, Log, VeryVerbose);

    namespace
    {
        [[nodiscard]] AssetLoadResult ValidateReferenceMatchesData(
            const AssetReference& reference,
            const AssetData& data)
        {
            if (reference.GetAssetPath().IsValid() &&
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
    }

    AssetManager::AssetManager(const AssetRegistry& registry, const AssetImporter& importer)
        : m_Registry(&registry)
        , m_Importer(&importer)
    {
    }

    void AssetManager::Reset(const AssetRegistry& registry, const AssetImporter& importer)
    {
        m_Registry = &registry;
        m_Importer = &importer;
        m_LoadedAssets.Clear();
        m_ByPath.clear();
        m_ById.clear();
    }

    AssetLoadResult AssetManager::Load(const AssetReference& reference)
    {
        if (m_Registry == nullptr)
        {
            return AssetLoadResult{ .m_ErrorMessage = "asset registry is not available" };
        }
        if (reference.IsPersistent())
        {
            if (const AssetData* data = m_Registry->FindById(reference.GetId()))
            {
                AssetLoadResult validation = ValidateReferenceMatchesData(reference, *data);
                if (!validation.IsValid())
                {
                    return validation;
                }
                return LoadData(*data);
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
            return LoadData(*data);
        }
        return AssetLoadResult{ .m_ErrorMessage = "invalid asset reference" };
    }

    AssetLoadResult AssetManager::Load(const AssetPath& path)
    {
        if (m_Registry == nullptr)
        {
            return AssetLoadResult{ .m_ErrorMessage = "asset registry is not available" };
        }
        const AssetData* data = m_Registry->FindByPath(path);
        if (data == nullptr)
        {
            return AssetLoadResult{ .m_ErrorMessage = "missing asset " + path.ToString() };
        }
        return LoadData(*data);
    }

    Ant::SharedPtr<StaticMeshAsset> AssetManager::ResolveStaticMesh(AssetHandle handle) const noexcept
    {
        const LoadedAsset* asset = m_LoadedAssets.Resolve(handle);
        return asset != nullptr && asset->m_Type == AssetType::StaticMesh ? asset->m_StaticMesh : nullptr;
    }

    Ant::SharedPtr<MaterialAsset> AssetManager::ResolveMaterial(AssetHandle handle) const noexcept
    {
        const LoadedAsset* asset = m_LoadedAssets.Resolve(handle);
        return asset != nullptr && asset->m_Type == AssetType::Material ? asset->m_Material : nullptr;
    }

    Ant::SharedPtr<TextureAsset> AssetManager::ResolveTexture(AssetHandle handle) const noexcept
    {
        const LoadedAsset* asset = m_LoadedAssets.Resolve(handle);
        return asset != nullptr && asset->m_Type == AssetType::Texture ? asset->m_Texture : nullptr;
    }

    Ant::SharedPtr<Ant::Serialization::SceneDocument> AssetManager::ResolveSceneDocument(AssetHandle handle) const noexcept
    {
        const LoadedAsset* asset = m_LoadedAssets.Resolve(handle);
        return asset != nullptr && asset->m_Type == AssetType::Scene ? asset->m_SceneDocument : nullptr;
    }

    AssetHandle AssetManager::FindLoadedHandle(const AssetPath& path) const noexcept
    {
        const auto found = m_ByPath.find(path.ToString());
        if (found == m_ByPath.end())
        {
            return {};
        }
        return IsLoaded(found->second) ? found->second : AssetHandle{};
    }

    bool AssetManager::Release(AssetHandle handle)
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

        std::vector<AssetHandle> dependentHandles = asset->m_DependentHandles;
        RemoveCacheKeys(*asset);
        const bool bRemoved = m_LoadedAssets.Remove(handle);
        for (const AssetHandle dependentHandle : dependentHandles)
        {
            const bool bDependencyReleased = Release(dependentHandle);
            (void)bDependencyReleased;
        }
        return bRemoved;
    }

    bool AssetManager::IsLoaded(AssetHandle handle) const noexcept
    {
        return m_LoadedAssets.Resolve(handle) != nullptr;
    }

    std::size_t AssetManager::GetLoadedCount() const noexcept
    {
        return m_LoadedAssets.GetLiveCount();
    }

    AssetLoadResult AssetManager::LoadData(const AssetData& data)
    {
        if (m_Importer == nullptr)
        {
            return AssetLoadResult{ .m_ErrorMessage = "asset importer is not available" };
        }

        if (data.m_Id.IsPersistent())
        {
            const auto found = m_ById.find(data.m_Id.ToString());
            if (found != m_ById.end())
            {
                if (LoadedAsset* loaded = m_LoadedAssets.Resolve(found->second))
                {
                    ++loaded->m_ReferenceCount;
                    ANT_LOG(LogAssetManager, Verbose, "Asset cache hit by id: {}", data.m_Id.ToString());
                    return AssetLoadResult{ .m_Handle = found->second, .m_bSuccess = true };
                }
            }
        }

        const auto foundByPath = m_ByPath.find(data.m_Path.ToString());
        if (foundByPath != m_ByPath.end())
        {
            if (LoadedAsset* loaded = m_LoadedAssets.Resolve(foundByPath->second))
            {
                ++loaded->m_ReferenceCount;
                ANT_LOG(LogAssetManager, Verbose, "Asset cache hit by path: {}", data.m_Path.ToString());
                return AssetLoadResult{ .m_Handle = foundByPath->second, .m_bSuccess = true };
            }
        }

        AssetImportResult importResult = m_Importer->Import(data);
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

        LoadedAsset& importedAsset = importResult.m_LoadedAsset;
        if (importedAsset.m_Type == AssetType::Material && importedAsset.m_Material != nullptr)
        {
            const AssetReference& albedoReference =
                importedAsset.m_Material->GetAlbedoTextureReference();
            if (albedoReference.IsValid())
            {
                AssetLoadResult textureLoad = Load(albedoReference);
                if (!textureLoad.IsValid())
                {
                    return AssetLoadResult{
                        .m_ErrorMessage = "failed to load material texture dependency for " +
                            data.m_Path.ToString() + ": " + textureLoad.GetErrorMessage(),
                    };
                }
                if (ResolveTexture(textureLoad.m_Handle) == nullptr)
                {
                    return AssetLoadResult{
                        .m_ErrorMessage = "material texture dependency resolved to the wrong asset type for " +
                            data.m_Path.ToString(),
                    };
                }
                importedAsset.m_Material->SetLoadedAlbedoTextureHandle(textureLoad.m_Handle);
                importedAsset.m_DependentHandles.push_back(textureLoad.m_Handle);
            }
        }

        AssetHandle handle = m_LoadedAssets.Insert(std::move(importResult.m_LoadedAsset));
        m_ByPath[data.m_Path.ToString()] = handle;
        if (data.m_Id.IsPersistent())
        {
            m_ById[data.m_Id.ToString()] = handle;
        }

        ANT_LOG(
            LogAssetManager,
            Verbose,
            "Loaded {} asset {}",
            AssetTypeToString(data.m_Type),
            data.m_Path.ToString());
        return AssetLoadResult{ .m_Handle = handle, .m_bSuccess = true };
    }

    void AssetManager::RemoveCacheKeys(const LoadedAsset& asset)
    {
        m_ByPath.erase(asset.m_Data.m_Path.ToString());
        if (asset.m_Data.m_Id.IsPersistent())
        {
            m_ById.erase(asset.m_Data.m_Id.ToString());
        }
    }
}
