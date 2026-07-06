#pragma once

#include "RenderCamera.h"
#include "RenderScene.h"
#include "RHIDevice.h"

#include <cstddef>
#include <cstdint>

namespace Ant::Scene
{
    class World;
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
        void Reset() noexcept;
        void SetViewportSize(std::uint32_t width, std::uint32_t height) noexcept;
        void Draw(Ant::RHI::IRHICommandList& commandList) const;

        bool HasCamera() const noexcept;
        const RenderCamera* GetCamera() const noexcept;
        std::size_t GetStaticMeshDrawCount() const noexcept;
        const SceneRenderStats& GetLastRenderStats() const noexcept;

    private:
        RenderScene m_RenderScene;
        RenderCamera m_Camera;
        mutable SceneRenderStats m_LastRenderStats;
        std::uint32_t m_ViewportWidth = 0;
        std::uint32_t m_ViewportHeight = 0;
        bool m_bHasCamera = false;
    };
}
