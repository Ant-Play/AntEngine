#pragma once

#include "RenderCamera.h"
#include "RHIDevice.h"

#include "Math/Matrix.h"

#include <cstddef>
#include <memory>
#include <vector>

namespace Ant::Scene
{
    class World;
}

namespace Ant::Render
{
    class StaticMeshRenderResource;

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
        void Reset() noexcept;
        void Draw(Ant::RHI::IRHICommandList& commandList) const;

        bool HasCamera() const noexcept;
        const RenderCamera* GetCamera() const noexcept;
        std::size_t GetStaticMeshDrawCount() const noexcept;

    private:
        std::vector<std::unique_ptr<StaticMeshRenderResource>> m_StaticMeshResources;
        std::vector<Ant::Math::Matrix4x4> m_StaticMeshLocalToWorld;
        RenderCamera m_Camera;
        bool m_bHasCamera = false;
    };
}
