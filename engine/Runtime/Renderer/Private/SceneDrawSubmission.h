#pragma once

#include "DaylightSky.h"
#include "LightingSettings.h"
#include "MaterialRenderResource.h"
#include "PrimitiveUniformData.h"
#include "SceneRenderer.h"
#include "StaticMeshRenderResource.h"
#include "ViewUniformData.h"
#include "VirtualSceneRendering.h"
#include <unordered_map>
#include <utility>

namespace Ant::Render
{
    class DiffuseGI;
    class DiffuseGIFrame;
    class VirtualShadowMap;
    struct LocalShadowFrame;
    class LocalShadowCache;
    struct RadianceFrame;
    struct MotionPipelines;
    class VirtualShadowFrame;

    struct SceneEnvironmentTexture
    {
        explicit SceneEnvironmentTexture(Ant::UniquePtr<Ant::RHI::IRHITexture> texture)
            : m_Texture(std::move(texture))
        {
        }

        Ant::UniquePtr<Ant::RHI::IRHITexture> m_Texture;
    };

    struct StationaryDepth
    {
        using Key=std::vector<std::uint64_t>;
        Ant::UniquePtr<RHI::IRHITexture> texture;
        Ant::SharedPtr<Key> key;
        std::uint64_t lastFrame=0;
    };

    struct SceneSurfaceCache
    {
        Ant::UniquePtr<Ant::RHI::IRHITexture> m_Header;
        std::array<Ant::UniquePtr<Ant::RHI::IRHITexture>, 4> m_Targets;
        std::uint32_t m_Width, m_Height;
    };

    struct SceneLocalLightBuffer
    {
        Ant::UniquePtr<Ant::RHI::IRHIBuffer> m_Buffer;
        bool m_bHasGrid = false;
        std::array<float, 4> m_GridOriginAndInverseCellSize{};
        std::array<float, 4> m_GridDepthAndDimensions{};
    };

    struct EditorGridPipeline final
    {
        explicit EditorGridPipeline(Ant::RHI::IRHIDevice& device);
        Ant::UniquePtr<Ant::RHI::IRHIPipeline> m_Pipeline;
    };

    struct ScreenOcclusionPipeline
    {
        explicit ScreenOcclusionPipeline(Ant::RHI::IRHIDevice& device);
        Ant::UniquePtr<Ant::RHI::IRHIPipeline> m_RadiancePipeline;
        Ant::UniquePtr<Ant::RHI::IRHIPipeline> m_Pipeline;
    };

    struct MaterialPipelineFeatures
    {
        bool m_bTextured = false;
        bool m_bAlbedo = false;
        bool m_bVirtualTexture = false;
        bool m_bVirtualAlbedo = false;
        bool m_bDoubleSided = false;
        bool m_bThinGlass = false;
        bool m_bAlphaMasked = false;
        bool m_bExtendedSurface = false;
    };

    struct ScenePipelineVariants
    {
        void AddSurface(MaterialPipelineFeatures material, bool skinned, bool instanced = false);
        void AddDepth(MaterialPipelineFeatures material, bool skinned, bool cameraDepth);
        [[nodiscard]] bool HasThinGlass() const noexcept;
        [[nodiscard]] std::vector<Ant::RHI::MeshPipelinePrecacheDesc> Describe(Ant::RHI::Format outputFormat,
            Ant::RHI::Format depthFormat, bool hdr, bool canRenderHdr) const;

        std::vector<Ant::RHI::MeshPipelinePrecacheDesc> m_Surface, m_Depth;
    };

    class SceneDrawSubmission final
    {
      public:
        static std::size_t PrecachePipelines(Ant::RHI::IRHICommandList&, const RenderScene&,
            Ant::RHI::Format outputFormat, Ant::RHI::Format depthFormat, bool hdr, bool supportsHdr,
            bool shadows, bool virtualTextures, bool cameraDepth, bool batch=false, std::future<std::size_t>* pending=nullptr);
        using FutureTextureSlots=std::unordered_map<const MaterialRenderResource*,std::array<bool,3>>;
        static void CollectPipelineVariants(ScenePipelineVariants&, const RenderScene&, bool shadows,
            bool virtualTextures, bool cameraDepth,const FutureTextureSlots* future=nullptr);
        void Prepare(const RenderScene&, const RenderCamera&, bool cull,
                     Ant::Math::Vector3 previousOrigin, Ant::Scene::ActorHandle selection,
                     std::span<const Ant::Scene::ActorHandle> additionalSelection,
                     ForwardLightUniformData light, std::span<const LocalLight> localLights,
                     const Ant::Scene::DirectionalShadowSettings& shadow,
                     VisiblePrimitiveList& visible, Ant::RHI::IRHIDevice* lightingDevice,
                     DiffuseGI* diffuseGI, VirtualShadowMap* virtualShadows,
                     LocalShadowCache& localShadows, bool useWindRanges,
                     const SceneLightingOptions& lightingOptions, const VirtualSceneFrame* virtualResources,
                     std::uint32_t shadowUpdatesAvailable, std::uint64_t frameNumber, double worldTimeSeconds,
                     const Ant::Asset::TextureAsset* environment, const RenderGraphBuilder* trace = nullptr);
        void EnableEditorGrid(Ant::SharedPtr<const EditorGridPipeline> grid) { m_GridPipeline=std::move(grid); }
        void EnableSelectionOutline(Ant::RHI::IRHIDevice& device, Ant::SharedPtr<const MotionPipelines>& pipelines);
        void SetOutput(Ant::SharedPtr<const SceneEnvironmentTexture> environment, bool hdr, float exposure,
            const DaylightSettings* daylight);
        void SetLocalLightBuffer(Ant::SharedPtr<const SceneLocalLightBuffer> buffer, SceneLocalLightStats stats);
        void SetLocalShadows(Ant::SharedPtr<LocalShadowFrame> frame, const RenderScene& scene,
                             Ant::Math::Vector3 origin, bool useWindRanges);
        void SetRadiance(Ant::SharedPtr<RadianceFrame> frame);
        void PrepareSurfaceLighting(Ant::RHI::IRHIDevice&, Ant::SharedPtr<SceneSurfaceCache>&,
            const Ant::RHI::ViewportDesc&);
        void TrimRasterRanges(const RenderScene&, const VisiblePrimitiveList&);
        void SetDaylightSky(Ant::SharedPtr<const DaylightSky>, const DaylightSettings&);
        void AddPasses(RenderGraphBuilder&, const SceneBasePassGraphDesc&,
                       const Ant::SharedPtr<SceneDrawSubmission>& owner);
        void DrawBase(Ant::RHI::IRHIGraphicsEncoder&);
        void DrawCameraDepth(Ant::RHI::IRHIGraphicsEncoder&);
        void DrawThinGlass(Ant::RHI::IRHIGraphicsEncoder&, bool opaqueRadiance = false);
        void DrawDirect(Ant::RHI::IRHIGraphicsEncoder&);
        [[nodiscard]] bool HasThinGlass() const noexcept { return !m_Transparent.empty(); }
        void PrepareStationaryDepth(RHI::IRHIDevice& device,Ant::SharedPtr<StationaryDepth>& cache,
            std::array<std::uint64_t,5> revisions,std::uint64_t frame);
        void SetVirtualRendering(std::shared_ptr<VirtualSceneFrame> frame, bool trimResident);
        void SetScreenOcclusion(Ant::SharedPtr<const ScreenOcclusionPipeline> pipeline,
            float radius, float strength, float contactLength, float bounce);
        void DisplayShadowMap(Ant::SharedPtr<StaticMeshRenderResource> triangle);
        SceneRenderStats m_Stats;

      private:
        struct BasePacket
        {
            Ant::SharedPtr<StaticMeshRenderResource> m_Mesh;
            Ant::SharedPtr<MaterialRenderResource> m_Material;
            Ant::SharedPtr<const Ant::RHI::MeshSkinPalette> m_SkinPalette;
            std::uint32_t m_FirstIndex = 0;
            std::uint32_t m_IndexCount = 0;
            PrimitiveUniformData m_Primitive;
            VirtualTextureSources m_VirtualTextures;
            Ant::SharedPtr<const Asset::VirtualAssetIndex> m_VirtualGeometry;
            std::uint32_t m_Section = 0;
            VirtualDraw m_VirtualDraw;
            bool m_PrimarySelection=false;
        };
        struct ShadowPacket
        {
            Ant::SharedPtr<StaticMeshRenderResource> m_Mesh;
            Ant::Math::Matrix4x4 m_LocalToRender;
            Ant::SharedPtr<const Ant::RHI::MeshSkinPalette> m_SkinPalette;
            Ant::SharedPtr<MaterialRenderResource> m_MaskMaterial;
            std::uint32_t m_FirstIndex = 0;
            std::uint32_t m_IndexCount = 0;
            VirtualTextureSources m_VirtualTextures;
            Ant::SharedPtr<const Asset::VirtualAssetIndex> m_VirtualGeometry;
            std::uint32_t m_Section = 0;
            VirtualDraw m_VirtualDraw;
        };
        static RenderMesh GetSurfaceMesh(const BasePacket&);
        static Ant::RHI::MaterialBinding GetCameraDepthMaterial(const BasePacket&);
        static void AddShadowPackets(std::vector<ShadowPacket>&, const RenderPrimitive&,
                                     const Ant::Math::Matrix4x4& worldToRender);
        void DrawShadow(Ant::RHI::IRHIGraphicsEncoder&, const Ant::Math::Matrix4x4& renderToShadow,
                        std::span<const ShadowPacket>, bool animateWind = true);
        void DrawVirtualShadows(RenderGraphRasterEncoder&);
        void AddSelectionOutline(RenderGraphBuilder&,RenderGraphTextureHandle depth,
                                 const SceneBasePassGraphDesc&,const Ant::SharedPtr<SceneDrawSubmission>& owner);
        Ant::SharedPtr<const MotionPipelines> m_OutlinePipelines;
        Ant::SharedPtr<const EditorGridPipeline> m_GridPipeline;
        void AddEditorGrid(RenderGraphBuilder&,RenderGraphTextureHandle depth,
                           const SceneBasePassGraphDesc&,const Ant::SharedPtr<SceneDrawSubmission>& owner);
        static constexpr std::uint32_t SelectedFlag=0x100u;
        RenderGraphTextureHandle AddMotionVectors(RenderGraphBuilder&, RenderGraphTextureHandle depth,
            RenderGraphTextureHandle requested, const Ant::SharedPtr<SceneDrawSubmission>& owner);
        void DrawSurfacePackets(Ant::RHI::IRHIGraphicsEncoder&, std::span<const BasePacket>, const ForwardLightUniformData&);
        void PrepareDirectionalShadows(const RenderScene&, const RenderCamera&, const VisiblePrimitiveList&,
            const Ant::Scene::DirectionalShadowSettings&, Ant::RHI::IRHIDevice*, VirtualShadowMap*,
            const SceneLightingOptions&, const VirtualSceneFrame*, std::uint32_t, std::uint64_t, double,
            const RenderGraphBuilder* trace);
        enum class PacketPass { Opaque, CameraDepth, Shadow, VirtualShadow, LocalShadow, StationaryShadow, Transparent };
        void DeclareInputs(RenderGraphBuilder&, RenderGraphRasterPassDesc&, PacketPass);
        void BindLighting(RenderGraphRasterEncoder&, RenderGraphTextureHandle shadow, bool publish,
            RenderGraphBufferHandle occlusion = {}, RenderGraphTextureHandle opaqueRadiance = {}, bool commit = true) const;
        RenderGraphBufferHandle AddScreenOcclusion(RenderGraphBuilder&, const Ant::RHI::ViewportDesc&,
            RenderGraphTextureHandle cameraDepth, RenderGraphTextureHandle history,
            const Ant::SharedPtr<SceneDrawSubmission>& owner);
        Ant::SharedPtr<const ScreenOcclusionPipeline> m_ScreenOcclusion;
        float m_ObscuranceRadius = 0, m_ObscuranceStrength = 0, m_ContactLength = 0, m_ScreenDiffuseStrength = 0;
        Ant::SharedPtr<SceneSurfaceCache> m_SurfaceCache;
        std::vector<Ant::RHI::SurfaceMaterial> m_SurfaceMaterials;
        std::vector<BasePacket> m_Visible;
        struct InstanceGroup
        {
            std::size_t m_Next = 0, m_Last = 0;
            std::uint32_t m_Count = 1;
        };
        void GroupSurfaceInstances(std::span<const BasePacket> packets);
        std::vector<InstanceGroup> m_Groups;
        std::vector<std::size_t> m_GroupHeads;
        bool m_bMeshInstancing = false;
        std::vector<BasePacket> m_Transparent;
        std::shared_ptr<VirtualSceneFrame> m_VirtualRendering;
        std::vector<ShadowPacket> m_Casters;
        std::vector<std::vector<ShadowPacket>> m_VirtualShadowCasters;
        Ant::SharedPtr<DiffuseGIFrame> m_DiffuseGI;
        Ant::SharedPtr<VirtualShadowFrame> m_VirtualShadow;
        Ant::SharedPtr<LocalShadowFrame> m_LocalShadow;
        std::vector<std::vector<ShadowPacket>> m_LocalCasters;
        Ant::SharedPtr<RadianceFrame> m_Radiance;
        Ant::SharedPtr<const DaylightSky> m_DaylightSky;
        DaylightSkyShaderConstants m_DaylightSkyConstants;
        std::vector<Ant::RHI::IRHIBuffer*> m_BufferScratch;
        std::vector<Ant::RHI::IRHITexture*> m_TextureScratch;
        ViewUniformData m_View;
        ForwardLightUniformData m_Light;
        std::uint32_t m_ShadowResolution = 0;
        Ant::SharedPtr<StationaryDepth> m_StationaryDepth;
        Ant::SharedPtr<StationaryDepth::Key> m_DepthKey;
        std::uint64_t m_DepthFrame=0;
        Ant::SharedPtr<const SceneEnvironmentTexture> m_Environment;
        Ant::SharedPtr<const SceneLocalLightBuffer> m_LocalLightBuffer;
        float m_Exposure = 0;
        bool m_bFilmicToneCurve = false;
    };
} // namespace Ant::Render
