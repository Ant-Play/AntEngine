#pragma once

#include "ForwardLightUniformData.h"
#include "NormalTransform.h"
#include "RHIDevice.h"
#include "RenderCamera.h"
#include "RenderGraphBuilder.h"
#include "RenderScene.h"
#include "SceneVisibility.h"
#include "SceneTransformPreview.h"
#include "SceneLightPreview.h"
#include "VirtualRendering.h"

#include <cstddef>
#include <future>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>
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
    struct ScenePipelineInputs;
    class StaticMeshAsset;
}

namespace Ant::Render
{
    class SceneDrawSubmission;
    class VirtualSceneFrame;
    struct DiffuseGIStats
    {
        std::uint32_t m_TracedTriangles = 0;
        std::uint32_t m_MovingTracedTriangles = 0;
        std::uint32_t m_BvhNodes = 0;
        std::uint32_t m_ProbeCount = 0;
        std::uint32_t m_UpdatedProbes = 0;
        std::uint32_t m_ProbeBudget = 0;
        std::uint32_t m_DeferredProbes = 0;
        std::uint32_t m_HistoryReusedProbes = 0;
        std::uint32_t m_StaleHistoryProbes = 0;
        std::uint32_t m_UninitializedProbes = 0;
        std::uint32_t m_InvalidatedProbes = 0;
        std::uint32_t m_LocalLightCount = 0, m_AddedLocalLights = 0, m_RemovedLocalLights = 0;
        std::uint32_t m_LocalLightInvalidatedProbes = 0, m_DirectionalLightInvalidatedProbes = 0;
        std::uint64_t m_LocalLightUploadBytes = 0;
        std::uint32_t m_ContinuousPoseChanges = 0, m_DiscontinuousPoseChanges = 0;
        std::uint32_t m_ProbeHistoriesDiscarded = 0, m_ColdProbePublications = 0, m_TransitioningGIProbes = 0;
        std::uint32_t m_ProbeHistoriesMigrated = 0;
        std::uint32_t m_RemoteStaticProbeRefreshes = 0;
        std::uint32_t m_ScrolledProbes = 0;
        std::uint64_t m_OldestDeferredFrames = 0;
        std::uint64_t m_ProbeScheduleUploadBytes = 0;
        double m_ProbeConvergence = 0;
        double m_ProbeScheduleMilliseconds = 0;
        std::uint64_t m_PrimaryRays = 0;
        std::uint64_t m_SecondaryRayBudget = 0;
        std::uint32_t m_SecondaryInvalidatedProbes = 0;
        std::uint32_t m_SecondaryPublishedProbes = 0;
        std::uint32_t m_SecondaryDeferredProbes = 0, m_SecondaryOnlyDeferredProbes = 0, m_SecondaryOnlyUpdatedProbes = 0;
        std::uint32_t m_SecondaryStaleProbes = 0, m_SecondaryExpiredProbes = 0;
        std::uint32_t m_SecondaryTransitioningProbes = 0;
        std::uint32_t m_RayDispatchGroups = 0;
        std::uint64_t m_RayScratchBytes = 0;
        std::uint64_t m_GeometryUploadBytes = 0;
        std::uint64_t m_StaticGeometryUploadBytes = 0;
        std::uint32_t m_StaticChunksReady = 0, m_StaticChunksPending = 0;
        std::uint32_t m_StaticChunksBuilt = 0, m_StaticChunksReused = 0;
        double m_StaticBuildMilliseconds = 0;
        std::uint64_t m_StaticArenaBytes = 0, m_StaticGpuMigrationBytes = 0;
        std::uint64_t m_MovingGeometryUploadBytes = 0;
        std::uint64_t m_GeometryBytes = 0;
        std::uint64_t m_VirtualProxyTriangles = 0;
        std::uint64_t m_VirtualReferenceTriangles = 0;
        float m_VirtualProxyMaxLocalError = 0;
        std::uint64_t m_ProbeBufferBytes = 0;
        double m_BuildMilliseconds = 0;
        double m_MovingBuildMilliseconds = 0;
        double m_MovingPrototypeMilliseconds = 0, m_MovingEntryPackMilliseconds = 0;
        double m_MovingPoseMilliseconds = 0, m_MovingPublicationMilliseconds = 0;
        std::uint32_t m_DynamicTopologyBuilds = 0, m_DynamicRefitPrimitives = 0, m_DynamicUploadRanges = 0;
        std::uint32_t m_DynamicBatchedRefits = 0;
        std::uint32_t m_DynamicTranslatedPrimitives = 0;
        std::uint64_t m_DynamicTranslatedTriangles = 0;
        std::uint32_t m_DynamicPrototypeBuilds = 0, m_DynamicEntryBuilds = 0, m_DynamicRetainedEntries = 0;
        std::uint32_t m_DynamicWarmedEntries = 0;
        std::uint32_t m_PreviewStaticHits = 0, m_PreviewMovingHits = 0;
        std::uint64_t m_PreviewCacheBytes = 0;
        std::uint32_t m_DynamicPreparedPrototypes = 0, m_DynamicInitialRefits = 0;
        std::uint32_t m_DynamicMovingBufferAllocations = 0;
        std::uint64_t m_DynamicMovingArenaBytes = 0, m_DynamicReusedMovingBytes = 0;
        std::uint64_t m_DynamicMovingGpuCopyBytes = 0;
        std::uint64_t m_MovingAvoidedStagingCopyBytes = 0, m_MovingBorrowedOpacityBytes = 0;
        std::uint64_t m_DynamicRetainedTriangles = 0;
        std::uint32_t m_DynamicSharedPrototypeCount = 0, m_DynamicMaxPoseAge = 0;
        std::uint64_t m_DynamicReferenceTriangles = 0;
        double m_DynamicMaxProxyPoseError = 0, m_DynamicOpaqueAreaRatio = 1;
        float m_DynamicSkinCell = 0;
        std::uint32_t m_DynamicSkinInterval = 1;
    };

    struct VirtualShadowStats
    {
        std::uint32_t m_RequestedPages = 0;
        std::uint32_t m_NearRequestedPages = 0;
        std::uint32_t m_OutsideWindowFallbackPages = 0;
        std::uint32_t m_PoolFallbackPages = 0;
        std::uint32_t m_UpdateBudget = 0;
        std::uint32_t m_UpdateCandidates = 0;
        std::uint32_t m_ScheduledPages = 0;
        std::uint32_t m_DeferredPages = 0;
        std::uint32_t m_RenderedPages = 0;
        std::uint32_t m_ReusedPages = 0;
        std::uint32_t m_InvalidatedPages = 0;
        std::uint32_t m_RestoredVisiblePages = 0, m_WindCasters = 0;
        std::uint32_t m_ResidencyRefreshPages = 0;
        std::uint32_t m_DeferredResidencyPages = 0;
        std::uint32_t m_EvictedPages = 0;
        std::uint32_t m_FallbackPages = 0;
        std::uint32_t m_TransitioningPages = 0;
        std::uint32_t m_PhysicalCapacity = 0;
        std::uint32_t m_ResidentPages = 0;
        std::uint64_t m_AtlasBytes = 0;
        std::uint64_t m_PageTableUploadBytes = 0;
        std::uint32_t m_PageTableAllocations = 0;
        std::uint32_t m_CoarseFallbackResolution = 0;
        std::uint64_t m_CoarseFallbackBytes = 0;
    };

    struct SceneLocalLightStats
    {
        std::uint64_t m_ActiveAuthored = 0;
        std::uint64_t m_ActiveOptions = 0;
        std::uint64_t m_DirectSubmitted = 0;
        std::uint64_t m_DirectMembershipDigest = 0;
        std::uint64_t m_DirectBufferUploadBytes = 0;
    };

    struct SceneRenderStats
    {
        std::uint32_t m_SelectionDraws=0;
        bool m_bEditorGrid=false;
        std::size_t m_PrimitiveCount = 0;
        std::size_t m_VisiblePrimitiveCount = 0;
        std::size_t m_DrawCount = 0;
        std::size_t m_InstancedSurfaceDraws = 0;
        std::size_t m_InstancedSurfaceObjects = 0;
        std::size_t m_ShadowDrawCount = 0;
        bool m_StationaryDepthEligible=false,m_StationaryDepthReused=false;
        std::size_t m_StationaryDepthCasters=0;
        std::size_t m_PostProcessDrawCount = 0;
        std::size_t m_SkyDrawCount = 0;
        std::size_t m_ThinGlassDrawCount = 0;
        std::size_t m_RefractivePackets = 0, m_VaporPackets = 0, m_RipplePackets = 0;
        bool m_bOpaqueRadianceCaptured = false;
        std::uint64_t m_SurfaceTriangles = 0;
        std::uint64_t m_ShadowTriangles = 0;
        std::size_t m_CulledPrimitiveCount = 0;
        std::uint32_t m_FoliageResident=0, m_FoliageDistanceCulled=0;
        std::array<std::uint32_t,3> m_FoliageVisible{};
        std::uint64_t m_UniformUploadBytes = 0;
        double m_CullMilliseconds = 0;
        double m_PacketMilliseconds = 0;
        SceneLocalLightStats m_LocalLights;
        DiffuseGIStats m_DiffuseGI;
        VirtualShadowStats m_VirtualShadow;
        bool m_bSpatialAntialiasingApplied = false;
        bool m_bTemporalAA = false, m_bTemporalHistoryValid = false, m_bScreenReflections = false;
        bool m_bPhotographicCamera = false;
        bool m_bMeterHistoryValid = false;
        std::uint32_t m_MotionRigid = 0, m_MotionSkinned = 0, m_MotionWind = 0;
        std::uint32_t m_MotionReactive = 0, m_MotionDiscontinuities = 0, m_MotionDraws = 0;
        std::uint64_t m_MotionBytes = 0;
        float m_MeterSeconds = 0;
        bool m_bSkinDiffusion = false;
        float m_FoliageWind = 0;
        float m_CameraFocusMeters = 0, m_CameraExposureRangeEV = 0, m_LocalShadowSourceRadius = 0;
        std::uint32_t m_LocalShadowLights = 0, m_LocalShadowFaces = 0, m_LocalShadowCached = 0;
        std::uint32_t m_LocalShadowWindFaces = 0, m_LocalShadowWindCasters = 0;
        std::uint64_t m_LocalShadowBytes = 0;
        std::uint32_t m_LocalStaticFills = 0, m_LocalStaticRestores = 0;
        std::uint64_t m_LocalWindInputTriangles = 0, m_LocalWindRejectedTriangles = 0;
        std::uint32_t m_WindRangeBuildTriangles = 0;
        std::uint32_t m_RasterRangeBuildTriangles = 0;
        std::uint64_t m_CameraRejectedTriangles = 0, m_ShadowRejectedTriangles = 0;
        std::uint32_t m_ScreenOcclusionWidth = 0, m_ScreenOcclusionHeight = 0;
        float m_ScreenAORadius = 0, m_SunContactLength = 0, m_ScreenDiffuseStrength = 0;
        bool m_bPhotographedSky = false;
    };

    struct StreamedTextureWarmupStats
    {
        std::uint64_t m_Uploads = 0;
        std::uint64_t m_Bytes = 0;
        std::uint64_t m_StagingBytes = 0;
        std::uint64_t m_Submissions = 0;
        double m_Milliseconds = 0;
    };

    struct StreamedMeshWarmupStats
    {
        std::uint64_t m_CompletedMeshes = 0;
        std::uint64_t m_Chunks = 0;
        std::uint64_t m_Bytes = 0;
        std::uint64_t m_PendingMeshes = 0;
        std::uint64_t m_PendingBytes = 0;
        double m_Milliseconds = 0;
        bool m_bBackpressured = false;
    };

    struct SceneSyncStats
    {
        bool m_FullScan = false;
        std::size_t m_ActorsVisited = 0;
        std::size_t m_PrimitivesUpdated = 0;
        std::size_t m_PrimitivesRemoved = 0;
        std::size_t m_LightCount = 0;
        std::size_t m_MeshUploads = 0;
        std::size_t m_ResidentMeshesReused = 0;
        std::size_t m_ResidentTexturesReused = 0;
        std::uint64_t m_MeshUploadBytes = 0;
        double m_MeshUploadMilliseconds = 0;
        StreamedMeshWarmupStats m_MeshWarmup;
        std::size_t m_MaterialUploads = 0;
        std::uint64_t m_MaterialTraceAlphaExtractedBytes = 0;
        std::uint64_t m_MaterialTraceAlphaPreparedReuses = 0;
        double m_MaterialTraceAlphaExtractionMilliseconds = 0;
        std::size_t m_TextureUploads = 0;
        std::size_t m_TextureReuses = 0;
        std::size_t m_TextureContentReuses = 0;
        std::uint64_t m_TextureUploadBytes = 0;
        std::uint64_t m_TextureReusedBytes = 0;
        double m_TextureUploadMilliseconds = 0;
        StreamedTextureWarmupStats m_TextureWarmup;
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
        // Views with the same nonzero frame number share the shadow update budget.
        std::uint64_t m_FrameNumber = 0;
        bool m_bSpatialAntialiasing = false;
        double m_WorldTimeSeconds = 0;
        // Optional same-extent RGBA16F target for temporal inspection. XY is
        // displacement to the preceding image in pixels, Z is prior view depth,
        // W distinguishes opaque (1), glass (.5), camera (0) and rejection (-1).
        RenderGraphTextureHandle m_MotionTarget;
        bool m_ReuseStationaryDepth=false;
        float m_GridPixelScale=0,m_GridSpacing=0,m_GridOpacity=1;
    };

    class DiffuseGIPreviewCache;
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
        void EnablePreviewCache(Ant::SharedPtr<DiffuseGIPreviewCache>& cache);
        void PreparePlayGeometry(Ant::SharedPtr<DiffuseGIPreviewCache>& cache);
        // A preview may borrow immutable, fully uploaded resources from a
        // dormant level on the same device. It never borrows its bindings.
        bool SyncWorld(Ant::RHI::IRHIDevice& device, const Ant::Scene::World& world,
                       const SceneRenderer* residentLevel = nullptr);
        [[nodiscard]] std::vector<Ant::RHI::MeshPipelinePrecacheDesc> PendingTexturePipelines(
            Ant::RHI::Format outputFormat,Ant::RHI::Format depthFormat) const;
        std::size_t PrecachePipelines(Ant::RHI::IRHICommandList&, Ant::RHI::Format outputFormat,
            Ant::RHI::Format depthFormat,bool batch=false,
            std::future<std::size_t>* pending=nullptr);
        [[nodiscard]] bool WarmStreamedPipelines(Ant::RHI::IRHICommandList&, std::uint64_t ticket,
            const Ant::Asset::ScenePipelineInputs&, Ant::RHI::Format outputFormat, Ant::RHI::Format depthFormat);
        // Begin once per frame before visiting pending tickets. Warm returns true when
        // every supplied texture is ready to bind using this device's normal cache.
        void BeginStreamedTextureWarmup(Ant::RHI::IRHIDevice& device, const Ant::Scene::World& world);
        [[nodiscard]] bool WarmStreamedTextures(Ant::RHI::IRHIDevice& device,
            std::span<const Ant::SharedPtr<const Ant::Asset::TextureAsset>> textures, bool allowUploads = true);
        void MarkStreamedTexturesPublished(
            std::span<const Ant::SharedPtr<const Ant::Asset::TextureAsset>> textures) noexcept;
        [[nodiscard]] bool WarmStreamedMeshes(Ant::RHI::IRHIDevice& device,
            std::span<const Ant::SharedPtr<const Ant::Asset::StaticMeshAsset>> meshes, bool allowUploads);
        void MarkStreamedMeshesPublished(
            std::span<const Ant::SharedPtr<const Ant::Asset::StaticMeshAsset>> meshes) noexcept;
        void EndStreamedMeshWarmup() noexcept;
        void SetAssetManager(const Ant::Asset::IRenderAssetResolver* assetManager) noexcept;
        void Reset() noexcept;
        void SetViewportSize(std::uint32_t width, std::uint32_t height) noexcept;
        void Draw(Ant::RHI::IRHIGraphicsEncoder& commandList) const;
        void SetLightingDebugView(LightingDebugView view) noexcept;
        void SetLightingOptions(const SceneLightingOptions& options);
        void SetVirtualRenderingOptions(const VirtualRenderingOptions& options);
        const VirtualRenderingStats& GetVirtualRenderingStats() const noexcept;
        void SetSelectedActor(Ant::Scene::ActorHandle actor,
                              std::span<const Ant::Scene::ActorHandle> others={}, bool outline=false);
        void SetLightPreview(Ant::SharedPtr<const SceneLightPreview> preview);
        void SetTransformPreview(std::span<const SceneTransformPreview> transforms);
        void SetEditorHiddenActors(std::span<const Ant::Scene::ActorHandle> actors);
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
        std::vector<Ant::Scene::ActorHandle> m_EditorHidden;
        std::vector<SceneTransformPreview> m_PreviewTransforms;
        std::vector<Ant::Scene::ActorHandle> m_PendingViewActors;
        bool UpdateMeshProxy(Ant::RHI::IRHIDevice& device, const Ant::Scene::Actor& actor,
                             const Ant::Scene::StaticMeshComponent& mesh, std::uint64_t serial,
                             const Ant::Math::Transform* rootPreview, bool refreshPreview, const State* resident);
        Ant::SharedPtr<SceneDrawSubmission> PrepareView(const SceneBasePassGraphDesc* desc,
            bool withShadow, const VirtualSceneFrame* virtualResources = nullptr,
            std::uint32_t shadowUpdatesAvailable = 0, const RenderGraphBuilder* trace = nullptr) const;
        RenderCamera m_Camera;
        ForwardLightUniformData m_ForwardLightUniformData;
        mutable SceneRenderStats m_LastRenderStats;
        const Ant::Asset::IRenderAssetResolver* m_AssetManager = nullptr;
        std::uint32_t m_ViewportWidth = 0;
        std::uint32_t m_ViewportHeight = 0;
        bool m_bHasCamera = false;
    };
} // namespace Ant::Render
