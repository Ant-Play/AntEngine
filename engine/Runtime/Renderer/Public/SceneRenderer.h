#pragma once

#include "ForwardLightUniformData.h"
#include "NormalTransform.h"
#include "RHIDevice.h"
#include "RenderCamera.h"
#include "RenderGraphBuilder.h"
#include "RenderScene.h"
#include "SceneVisibility.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace Ant::Scene
{
    class World;
    class Actor;
    class StaticMeshComponent;
} // namespace Ant::Scene

namespace Ant::Asset
{
    class IRenderAssetResolver;
}

namespace Ant::Render
{
    class SceneDrawSubmission;
    struct SceneRenderStats
    {
        std::size_t m_PrimitiveCount = 0;
        std::size_t m_VisiblePrimitiveCount = 0;
        std::size_t m_DrawCount = 0;
        std::size_t m_ShadowDrawCount = 0;
        std::size_t m_PostProcessDrawCount = 0;
        std::uint64_t m_SurfaceTriangles = 0;
        std::uint64_t m_ShadowTriangles = 0;
        std::size_t m_CulledPrimitiveCount = 0;
        std::uint64_t m_UniformUploadBytes = 0;
        double m_CullMilliseconds = 0;
        double m_PacketMilliseconds = 0;
    };

    struct SceneSyncStats
    {
        bool m_FullScan = false;
        std::size_t m_ActorsVisited = 0;
        std::size_t m_PrimitivesUpdated = 0;
        std::size_t m_PrimitivesRemoved = 0;
        std::size_t m_LightCount = 0;
        std::size_t m_MeshUploads = 0;
        std::size_t m_MaterialUploads = 0;
        std::size_t m_ProxyPayloadBytes = 0;
    };

    struct SceneBasePassGraphDesc
    {
        Ant::Render::RenderGraphTextureHandle m_ColorTarget;
        Ant::Render::RenderGraphSwapChainHandle m_SwapChainTarget;
        Ant::RHI::ClearColor m_ClearColor;
        Ant::RHI::DepthAttachmentDesc m_DepthAttachment;
        Ant::RHI::ViewportDesc m_Viewport;
        std::string m_DebugName = "SceneBasePass";
        // Copied when adding the pass. Independent views may share one graph.
        const RenderCamera* m_ViewOverride = nullptr;
        std::optional<Ant::Math::Vector3> m_PreviousViewOrigin;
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
        void SetAssetManager(const Ant::Asset::IRenderAssetResolver* assetManager) noexcept;
        void Reset() noexcept;
        void SetViewportSize(std::uint32_t width, std::uint32_t height) noexcept;
        void Draw(Ant::RHI::IRHIGraphicsEncoder& commandList) const;
        void SetLightingDebugView(LightingDebugView view) noexcept;
        void SetLightingOptions(const SceneLightingOptions& options);
        void SetSelectedActor(Ant::Scene::ActorHandle actor) noexcept;
        void QueryVisibility(const Ant::Math::Matrix4x4& viewProjection,
                             VisiblePrimitiveList& list) const;
        const RenderPrimitive* ResolveProxy(RenderPrimitiveId id) const noexcept
        {
            return m_RenderScene.FindPrimitive(id);
        }
        const SceneSyncStats& GetLastSyncStats() const noexcept
        {
            return m_LastSyncStats;
        }
        void AddBasePass(Ant::Render::RenderGraphBuilder& graph,
                         const SceneBasePassGraphDesc& desc) const;

        bool HasCamera() const noexcept;
        const RenderCamera* GetCamera() const noexcept;
        std::size_t GetStaticMeshDrawCount() const noexcept;
        const SceneRenderStats& GetLastRenderStats() const noexcept;

      private:
        RenderScene m_RenderScene;
        class State;
        Ant::UniquePtr<State> m_State;
        SceneSyncStats m_LastSyncStats;
        bool UpdateMeshProxy(Ant::RHI::IRHIDevice& device, const Ant::Scene::Actor& actor,
                             const Ant::Scene::StaticMeshComponent& mesh, std::uint64_t serial);
        Ant::SharedPtr<SceneDrawSubmission> PrepareView(const SceneBasePassGraphDesc* desc,
                                                        bool withShadow) const;
        RenderCamera m_Camera;
        ForwardLightUniformData m_ForwardLightUniformData;
        mutable SceneRenderStats m_LastRenderStats;
        const Ant::Asset::IRenderAssetResolver* m_AssetManager = nullptr;
        std::uint32_t m_ViewportWidth = 0;
        std::uint32_t m_ViewportHeight = 0;
        bool m_bHasCamera = false;
    };
} // namespace Ant::Render
