#pragma once

#include "RenderGraphBuilder.h"
#include "RenderMesh.h"
#include "RenderScene.h"
#include "VirtualAsset.h"
#include "VirtualRendering.h"

#include <array>
#include <memory>
#include <vector>

namespace Ant::Render
{
    struct VirtualDraw final
    {
        std::array<RHI::VirtualTextureBinding, 3> m_Textures{};
        std::uint32_t m_GeometryWork = UINT32_MAX;

        [[nodiscard]] bool UsesGeometry() const noexcept { return m_GeometryWork != UINT32_MAX; }
    };

    struct GeometrySubmission
    {
        RHI::DrawMeshDesc m_Mesh;
        RHI::IRHIBuffer* m_Arguments = nullptr;
        std::uint64_t m_Offset = 0;
        std::uint32_t m_Count = 0;
    };

    struct VirtualGeometrySelection
    {
        Ant::Math::Matrix4x4 m_RenderToClip;
        float m_Width;
        float m_Height;
        bool m_bShadow = false;
    };

    class VirtualSceneFrame;

    class VirtualSceneRendering final
    {
    public:
        VirtualSceneRendering(RHI::IRHIDevice& device, VirtualRenderingOptions options);
        ~VirtualSceneRendering();

        std::shared_ptr<VirtualSceneFrame> BeginView();
        const VirtualRenderingStats& Stats() const noexcept;
        // Only create the lookup and feedback buffers. Pages are still requested
        // exclusively from real shader feedback.
        bool PrimeTexture(const Ant::SharedPtr<const Asset::VirtualAssetIndex>& asset, bool srgb);
        // Between views, on the render thread, before feedback processing starts.
        std::uint64_t PrimeGeometry(const Ant::SharedPtr<const Asset::VirtualAssetIndex>& asset, std::uint64_t available);

    private:
        friend class VirtualSceneFrame;
        friend class SceneRenderer;
        // Only the scene builder overlaps feedback with view preparation. It
        // resolves before VSM reads or graph publication, also on early-outs.
        std::shared_ptr<VirtualSceneFrame> BeginParallelView();
        struct Impl;
        std::shared_ptr<Impl> m_Impl;
    };

    class VirtualSceneFrame final
    {
    public:
        ~VirtualSceneFrame();
        void ResolveFeedback() const;
        struct IndexRange { std::uint32_t m_First, m_Count; };
        // Local lights use the resident mesh, never the camera's streaming cut.
        // False requests the entire unmodified packet. True may return no ranges.
        bool ResidentShadowRanges(const Asset::VirtualAssetIndex& geometry, std::uint32_t section,
            std::uint32_t first, std::uint32_t count, const Ant::Math::Matrix4x4& localToRender,
            const Ant::Math::Matrix4x4& renderToClip, std::vector<IndexRange>& ranges) const;
        VirtualDraw Use(const VirtualTextureSources& textures, const RHI::MaterialBinding& binding,
            const Ant::SharedPtr<const Asset::VirtualAssetIndex>& geometry, std::uint32_t section,
            const Ant::Math::Matrix4x4& localToWorld, const VirtualGeometrySelection& view);
        [[nodiscard]] std::uint64_t GetShadowResidencyRevision(const Asset::VirtualAssetIndex& asset) const noexcept;
        void AddPassesBefore(RenderGraphBuilder& graph);
        void AddGeometryOcclusion(RenderGraphBuilder& graph, RenderGraphTextureHandle depth,
            std::uint32_t width, std::uint32_t height);
        // Scratch belongs to exactly one raster pass. A collision merely
        // re-enters the graph's checked import and duplicate-use path.
        class RasterInputs final
        {
        public:
            RasterInputs(const VirtualSceneFrame& frame, RenderGraphBuilder& graph, RenderGraphRasterPassDesc& pass)
                : m_Frame(frame), m_Graph(graph), m_Pass(pass) {}
            void Add(const VirtualDraw& draw);

        private:
            const VirtualSceneFrame& m_Frame;
            RenderGraphBuilder& m_Graph;
            RenderGraphRasterPassDesc& m_Pass;
            std::array<RHI::VirtualTextureBinding, 256> m_Textures{};
            const RHI::IRHIBuffer* m_LastIndices = nullptr;
            bool m_bGroups = false;
            bool m_bDetailed = false;
        };
        void DeclareInputs(RenderGraphBuilder& graph, RenderGraphRasterPassDesc& pass, const VirtualDraw& draw) const;
        void AddPassesAfter(RenderGraphBuilder& graph);
        // The motion pass must consume the exact group, fallback and detailed
        // indirect draws from this view, including an incomplete streaming frame.
        [[nodiscard]] std::uint32_t GatherGeometry(const VirtualDraw&, const RenderMesh& fallback,
            std::array<GeometrySubmission, 3>& submissions, std::uint32_t sections = 1) const;
        [[nodiscard]] bool CanCombineDepth(const VirtualDraw& first, const VirtualDraw& next,
            std::uint32_t sections) const noexcept;
        std::uint32_t DrawGeometry(RHI::IRHIGraphicsEncoder& encoder, const VirtualDraw& draw,
            const RenderMesh& fallback, std::uint32_t sections = 1) const;

    private:
        friend class VirtualSceneRendering;
        void DispatchGeometry(RenderGraphBuilder& graph, RenderGraphBufferHandle hierarchy);
        explicit VirtualSceneFrame(std::shared_ptr<VirtualSceneRendering::Impl> cache, bool parallel);
        struct Impl;
        std::shared_ptr<Impl> m_Impl;
    };
}
