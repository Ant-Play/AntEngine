#pragma once

#include "ForwardLightUniformData.h"
#include "NormalTransform.h"
#include "RenderCamera.h"
#include "RenderGraphBuilder.h"
#include "RenderScene.h"
#include "RHIDevice.h"

#include <cstddef>
#include <cstdint>
#include <string>

namespace Ant::Scene
{
    class World;
}

namespace Ant::Asset
{
    class AssetManager;
}

namespace Ant::Render
{
    struct SceneRenderStats
    {
        std::size_t m_PrimitiveCount = 0;
        std::size_t m_VisiblePrimitiveCount = 0;
        std::size_t m_DrawCount = 0;
        std::uint64_t m_UniformUploadBytes = 0;
    };

    struct SceneBasePassGraphDesc
    {
        Ant::Render::RenderGraphTextureHandle m_ColorTarget;
        Ant::Render::RenderGraphSwapChainHandle m_SwapChainTarget;
        Ant::RHI::ClearColor m_ClearColor;
        Ant::RHI::DepthAttachmentDesc m_DepthAttachment;
        Ant::RHI::ViewportDesc m_Viewport;
        std::string m_DebugName = "SceneBasePass";
    };

    class SceneRenderer final
    {
    public:
        SceneRenderer();
        ~SceneRenderer();

        SceneRenderer(const SceneRenderer&) = delete;
        SceneRenderer& operator=(const SceneRenderer&) = delete;
        SceneRenderer(SceneRenderer&&) = delete;
        SceneRenderer& operator=(SceneRenderer&&) = delete;

        bool Build(Ant::RHI::IRHIDevice& device, const Ant::Scene::World& world);
        bool SyncWorld(Ant::RHI::IRHIDevice& device, const Ant::Scene::World& world);
        void SetAssetManager(const Ant::Asset::AssetManager* assetManager) noexcept;
        void Reset() noexcept;
        void SetViewportSize(std::uint32_t width, std::uint32_t height) noexcept;
        void Draw(Ant::RHI::IRHICommandList& commandList) const;
        void AddBasePass(
            Ant::Render::RenderGraphBuilder& graph,
            const SceneBasePassGraphDesc& desc) const;

        bool HasCamera() const noexcept;
        const RenderCamera* GetCamera() const noexcept;
        std::size_t GetStaticMeshDrawCount() const noexcept;
        const SceneRenderStats& GetLastRenderStats() const noexcept;

    private:
        RenderScene m_RenderScene;
        RenderCamera m_Camera;
        ForwardLightUniformData m_ForwardLightUniformData;
        mutable SceneRenderStats m_LastRenderStats;
        const Ant::Asset::AssetManager* m_AssetManager = nullptr;
        std::uint32_t m_ViewportWidth = 0;
        std::uint32_t m_ViewportHeight = 0;
        bool m_bHasCamera = false;
    };
}
