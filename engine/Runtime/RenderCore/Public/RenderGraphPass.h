#pragma once

#include "RenderGraphResource.h"

#include <cstddef>
#include <functional>
#include <span>
#include <string>
#include <unordered_set>
#include <vector>

namespace Ant::Render
{
    struct RenderGraphRasterPassDesc
    {
        std::string m_Name;
        RenderGraphTextureHandle m_ColorTarget;
        RenderGraphSwapChainHandle m_SwapChainTarget;
        RenderGraphTextureHandle m_DepthTarget;
        std::vector<RenderGraphTextureHandle> m_ReadTextures;
        std::vector<RenderGraphBufferHandle> m_ReadBuffers;
        Ant::RHI::ClearColor m_ColorClear;
        Ant::RHI::DepthAttachmentDesc m_DepthAttachment;
        Ant::RHI::ViewportDesc m_Viewport;
        Ant::RHI::AttachmentLoadOp m_ColorLoad = Ant::RHI::AttachmentLoadOp::Clear;
        Ant::RHI::AttachmentStoreOp m_ColorStore = Ant::RHI::AttachmentStoreOp::Store;
        Ant::RHI::AttachmentLoadOp m_DepthLoad = Ant::RHI::AttachmentLoadOp::Clear;
        Ant::RHI::AttachmentStoreOp m_DepthStore = Ant::RHI::AttachmentStoreOp::Store;
        bool m_bEnabled = true;
    };

    class RenderGraphRasterEncoder final : public Ant::RHI::IRHIGraphicsEncoder
    {
    public:
        RenderGraphRasterEncoder(const RenderGraphRasterEncoder&) = delete;
        RenderGraphRasterEncoder& operator=(const RenderGraphRasterEncoder&) = delete;

        void SetMeshTransformConstants(const Ant::RHI::MeshTransformConstants& constants) override;
        void SetMeshUniformData(const Ant::RHI::MeshUniformData& uniformData) override;
        void SetMaterialBinding(const Ant::RHI::MaterialBinding& binding) override;
        void SetShadowMap(const Ant::RHI::IRHIShaderResourceView* view) override;
        void SetShadowMap(RenderGraphTextureHandle texture);
        void SetEnvironmentMap(const Ant::RHI::IRHIShaderResourceView* view) override;
        void DrawTonemap(RenderGraphTextureHandle color, const std::array<float, 4>& constants);
        void DrawMesh(const Ant::RHI::DrawMeshDesc& desc) override;

    private:
        friend class RenderGraphBuilder;
        RenderGraphRasterEncoder(
            Ant::RHI::IRHICommandList& commands,
            const RenderGraphBuilder& graph,
            const std::unordered_set<std::size_t>& declaredReads,
            Ant::RHI::GraphicsPipeline attachmentPipeline)
            : m_Commands(commands), m_Graph(graph), m_DeclaredReads(declaredReads),
              m_AttachmentPipeline(attachmentPipeline)
        {
        }

        void ValidateGraphicsPipeline(Ant::RHI::GraphicsPipeline pipeline) const override;
        void ValidateGraphicsInput(const Ant::RHI::IRHIBuffer& buffer) const override;

        Ant::RHI::IRHICommandList& m_Commands;
        const RenderGraphBuilder& m_Graph;
        const std::unordered_set<std::size_t>& m_DeclaredReads;
        Ant::RHI::GraphicsPipeline m_AttachmentPipeline;
    };

    struct RenderGraphComputePassDesc
    {
        std::string m_Name;
        std::vector<RenderGraphBufferHandle> m_WriteBuffers;
    };

    class RenderGraphComputeEncoder final
    {
    public:
        RenderGraphComputeEncoder(const RenderGraphComputeEncoder&) = delete;
        RenderGraphComputeEncoder& operator=(const RenderGraphComputeEncoder&) = delete;

        void SetComputePipeline(Ant::RHI::ComputePipeline pipeline);
        void BindStorageBuffer(std::uint32_t slot, RenderGraphBufferHandle buffer);
        void SetConstants(std::span<const std::uint32_t> constants);
        void Dispatch(std::uint32_t groupCountX, std::uint32_t groupCountY = 1, std::uint32_t groupCountZ = 1);
        void DispatchFillUint32(
            RenderGraphBufferHandle buffer, std::uint32_t value,
            std::uint32_t elementCount, std::uint32_t elementOffset = 0);

    private:
        friend class RenderGraphBuilder;

        RenderGraphComputeEncoder(
            Ant::RHI::IRHICommandList& commands, const RenderGraphBuilder& graph,
            const std::unordered_set<std::size_t>& declaredWrites)
            : m_Commands(commands), m_Graph(graph), m_DeclaredWrites(declaredWrites)
        {
        }

        Ant::RHI::IRHICommandList& m_Commands;
        const RenderGraphBuilder& m_Graph;
        const std::unordered_set<std::size_t>& m_DeclaredWrites;
        std::unordered_set<std::size_t> m_Written;
        Ant::RHI::ComputeDispatchDesc m_Dispatch;
        bool m_bHasComputePipeline = false;
        bool m_bHasConstants = false;
    };

    struct RenderGraphBufferCopyDesc
    {
        std::string m_Name;
        RenderGraphBufferHandle m_Source;
        RenderGraphBufferHandle m_Destination;
        std::uint64_t m_SourceOffset = 0;
        std::uint64_t m_DestinationOffset = 0;
        std::uint64_t m_SizeInBytes = 0;
    };

    using RenderGraphComputeExecute = std::function<void(RenderGraphComputeEncoder&)>;
    using RenderGraphPassExecute = std::function<void(RenderGraphRasterEncoder&)>;
    using RenderGraphExternalRasterExecute = std::function<void(Ant::RHI::IRHICommandList&)>;
}
