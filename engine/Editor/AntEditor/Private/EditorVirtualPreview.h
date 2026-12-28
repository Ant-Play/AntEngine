#pragma once

#include "EditorContext.h"

#include <memory>

namespace Ant::Editor
{
    class EditorVirtualPreview final : public Ant::Asset::IRenderAssetResolver
    {
    public:
        EditorVirtualPreview(const Ant::Asset::AssetRegistry& registry, const Ant::Asset::AssetManager& assets,
            const Ant::Project::ProjectContext& project);
        ~EditorVirtualPreview();

        Ant::SharedPtr<Asset::StaticMeshAsset> ResolveStaticMesh(Asset::AssetHandle) const noexcept override;
        Ant::SharedPtr<Asset::MaterialAsset> ResolveMaterial(Asset::AssetHandle) const noexcept override;
        Ant::SharedPtr<Asset::TextureAsset> ResolveTexture(Asset::AssetHandle) const noexcept override;
        Asset::AssetHandle ResolveMeshSectionMaterial(Asset::AssetHandle, std::size_t) const noexcept override;
        Ant::SharedPtr<const Asset::VirtualAssetIndex> ResolveVirtualAsset(Asset::AssetHandle) const noexcept override;
        Ant::SharedPtr<Asset::StaticMeshAsset> ResolveVirtualMeshFallback(Asset::AssetHandle) const noexcept override;
        Ant::SharedPtr<Asset::TextureAsset> ResolveVirtualTextureFallback(Asset::AssetHandle) const noexcept override;
        std::uint64_t GetMutationRevision() const noexcept override;
        [[nodiscard]] EditorVirtualPreviewStats GetStats() const noexcept;

    private:
        struct State;
        std::unique_ptr<State> m_State;
    };
}
