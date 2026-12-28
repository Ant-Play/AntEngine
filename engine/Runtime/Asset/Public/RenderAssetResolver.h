#pragma once
#include "AssetHandle.h"

#include <vector>

namespace Ant::Asset
{
    struct ScenePipelineMesh
    {
        AssetHandle m_Mesh;
        AssetHandle m_Material;
        bool m_bMaterialOverride = false;
    };

    struct ScenePipelineInputs
    {
        std::vector<ScenePipelineMesh> m_Meshes;
        bool m_bHasLights = false;
        bool m_bCastsDirectionalShadows = false;
    };

    // A renderer borrows typed payloads. A staged game need not link a project importer.
    class IRenderAssetResolver
    {
      public:
        virtual ~IRenderAssetResolver() = default;
        virtual Ant::SharedPtr<StaticMeshAsset> ResolveStaticMesh(
            AssetHandle handle) const noexcept = 0;
        virtual Ant::SharedPtr<MaterialAsset> ResolveMaterial(
            AssetHandle handle) const noexcept = 0;
        virtual AssetHandle ResolveMeshSectionMaterial(AssetHandle, std::size_t) const noexcept
        {
            return {};
        }
        virtual Ant::SharedPtr<TextureAsset> ResolveTexture(AssetHandle handle) const noexcept = 0;
        virtual Ant::SharedPtr<const HeightfieldAsset> ResolveHeightfield(AssetHandle) const noexcept
        {
            return {};
        }
        virtual Ant::SharedPtr<const VirtualAssetIndex> ResolveVirtualAsset(AssetHandle) const noexcept
        {
            return {};
        }
        virtual Ant::SharedPtr<StaticMeshAsset> ResolveVirtualMeshFallback(AssetHandle handle) const noexcept
        {
            return ResolveStaticMesh(handle);
        }
        virtual Ant::SharedPtr<TextureAsset> ResolveVirtualTextureFallback(AssetHandle handle) const noexcept
        {
            return ResolveTexture(handle);
        }
        virtual std::uint64_t GetMutationRevision() const noexcept = 0;
    };
} // namespace Ant::Asset
