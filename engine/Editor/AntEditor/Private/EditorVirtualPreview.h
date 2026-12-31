#pragma once

#include "EditorContext.h"

#include <memory>
#include <span>

namespace Ant::Editor
{
    class StartupGeometryReads;
    class EditorVirtualPreview final : public Ant::Asset::IRenderAssetResolver
    {
    public:
        EditorVirtualPreview(const Ant::Asset::AssetRegistry& registry, const Ant::Asset::AssetManager& assets,
            const Ant::Project::ProjectContext& project,const EditorAssetViewer& viewer);
        ~EditorVirtualPreview();

        Ant::SharedPtr<Asset::StaticMeshAsset> ResolveStaticMesh(Asset::AssetHandle) const noexcept override;
        Ant::SharedPtr<Asset::MaterialAsset> ResolveMaterial(Asset::AssetHandle) const noexcept override;
        Ant::SharedPtr<Asset::TextureAsset> ResolveTexture(Asset::AssetHandle) const noexcept override;
        Asset::AssetHandle ResolveMeshSectionMaterial(Asset::AssetHandle, std::size_t) const noexcept override;
        bool MayPublishVirtualTexture(Asset::AssetHandle) const override;
        Ant::SharedPtr<const Asset::VirtualAssetIndex> ResolveVirtualAsset(Asset::AssetHandle) const noexcept override;
        Ant::SharedPtr<Asset::StaticMeshAsset> ResolveVirtualMeshFallback(Asset::AssetHandle) const noexcept override;
        Ant::SharedPtr<Asset::TextureAsset> ResolveVirtualTextureFallback(Asset::AssetHandle) const noexcept override;
        const Asset::VirtualAssetPublication* LastVirtualPublication() const noexcept override;
        std::uint64_t GetMutationRevision() const noexcept override;
        [[nodiscard]] std::shared_ptr<StartupGeometryReads> BeginStartupReads(
            std::span<const Asset::AssetData* const> data) noexcept;
        void PublishStartupReads(std::shared_ptr<StartupGeometryReads> reads, bool drain = false) noexcept;
        void BeginFrame(bool texturePipelinesReady) noexcept;
        [[nodiscard]] Ant::Status WaitForBuilds(std::chrono::steady_clock::time_point deadline);
        [[nodiscard]] EditorVirtualPreviewStats GetStats() const noexcept;

    private:
        struct State;
        std::unique_ptr<State> m_State;
    };
}
