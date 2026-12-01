#pragma once
#include "AssetHandle.h"

namespace Ant::Asset
{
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
        virtual std::uint64_t GetMutationRevision() const noexcept = 0;
    };
} // namespace Ant::Asset
