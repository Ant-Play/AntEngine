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
    struct RenderGraphTextureUse
    {
        RenderGraphTextureHandle m_Texture;
        RHI::ResourceAccess m_Access = RHI::ResourceAccess::ShaderResource;
        RHI::TextureSubresourceRange m_Range;
        bool m_bReadBeforeWrite = false;
    };

    struct RenderGraphBufferUse
    {
        RenderGraphBufferHandle m_Buffer;
        RHI::ResourceAccess m_Access = RHI::ResourceAccess::ShaderResource;
        RHI::BufferRange m_Range;
        bool m_bReadBeforeWrite = false;
    };

    struct RenderGraphShaderBinding
    {
        std::string_view m_Name;
        RenderGraphBufferHandle m_Buffer;
        RenderGraphTextureHandle m_Texture;
        RHI::IRHISampler* m_Sampler = nullptr;
        RHI::BufferRange m_BufferRange;
        RHI::TextureSubresourceRange m_TextureRange;
        std::uint32_t m_StructureStride = 0;
        std::span<const std::byte> m_Constants;
    };

    struct RenderGraphProgrammableDraw
    {
        const RHI::IRHIPipeline* m_Pipeline = nullptr;
        std::span<const RenderGraphShaderBinding> m_Bindings;
        RenderGraphBufferHandle m_VertexBuffer;
        RenderGraphBufferHandle m_IndexBuffer;
        std::uint32_t m_VertexStrideInBytes = 0;
        std::uint32_t m_VertexCount = 0;
        std::uint32_t m_IndexCount = 0;
        std::uint32_t m_StartIndex = 0;
        std::int32_t m_BaseVertex = 0;
        RenderGraphBufferHandle m_IndirectArguments;
        std::uint64_t m_IndirectOffset = 0;
        std::uint32_t m_MaxIndirectCount = 1;
        RenderGraphBufferHandle m_IndirectCountBuffer;
        std::uint64_t m_IndirectCountOffset = 0;
    };

    struct RenderGraphRasterPassDesc
    {
        std::string m_Name;
        RenderGraphTextureHandle m_ColorTarget;
        RenderGraphSwapChainHandle m_SwapChainTarget;
        RenderGraphTextureHandle m_DepthTarget;
        std::vector<RenderGraphTextureHandle> m_ReadTextures;
        std::vector<RenderGraphBufferHandle> m_ReadBuffers;
        std::vector<RenderGraphTextureUse> m_TextureUses;
        std::vector<RenderGraphBufferUse> m_BufferUses;
        Ant::RHI::ClearColor m_ColorClear;
        Ant::RHI::DepthAttachmentDesc m_DepthAttachment;
        Ant::RHI::ViewportDesc m_Viewport;
        Ant::RHI::AttachmentLoadOp m_ColorLoad = Ant::RHI::AttachmentLoadOp::Clear;
        Ant::RHI::AttachmentStoreOp m_ColorStore = Ant::RHI::AttachmentStoreOp::Store;
        Ant::RHI::AttachmentLoadOp m_DepthLoad = Ant::RHI::AttachmentLoadOp::Clear;
        Ant::RHI::AttachmentStoreOp m_DepthStore = Ant::RHI::AttachmentStoreOp::Store;
        std::array<RenderGraphTextureHandle, 4> m_SurfaceTargets{};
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
        void SetSceneLightingBinding(const Ant::RHI::SceneLightingBinding& binding) override;
        void SetSceneLightingBinding(Ant::RHI::SceneLightingBinding binding, RenderGraphBufferHandle occlusion,
            RenderGraphTextureHandle opaqueRadiance = {});
        void BeginDepthTile(const Ant::RHI::ViewportDesc& viewport) override;
        void OnSuccessfulSubmit(std::function<void()> callback);
        void DrawSurfaceLighting(RenderGraphTextureHandle header,
            const std::array<RenderGraphTextureHandle, 4>& surfaces,
            std::span<const RHI::SurfaceMaterial> materials, const RHI::MeshUniformData& uniforms);
        void DrawTonemap(RenderGraphTextureHandle color, const std::array<float, 4>& constants);
        void DrawProgrammable(const RenderGraphProgrammableDraw& desc);
        void DrawMesh(const Ant::RHI::DrawMeshDesc& desc) override;
        void DrawMeshIndexedIndirect(const Ant::RHI::DrawMeshDesc&, Ant::RHI::IRHIBuffer&,
            std::uint64_t offset, std::uint32_t count) override;

    private:
        friend class RenderGraphBuilder;
        RenderGraphRasterEncoder(
            Ant::RHI::IRHICommandList& commands,
            const RenderGraphBuilder& graph,
            std::size_t passIndex,
            Ant::RHI::GraphicsPipeline attachmentPipeline)
            : m_Commands(commands), m_Graph(graph), m_PassIndex(passIndex),
              m_AttachmentPipeline(attachmentPipeline)
        {
        }

        void ValidateGraphicsPipeline(Ant::RHI::GraphicsPipeline pipeline) const override;
        void ValidateGraphicsInput(const Ant::RHI::IRHIBuffer& buffer) const override;

        Ant::RHI::IRHICommandList& m_Commands;
        const RenderGraphBuilder& m_Graph;
        std::size_t m_PassIndex;
        Ant::RHI::GraphicsPipeline m_AttachmentPipeline;
    };

    struct RenderGraphComputePassDesc
    {
        std::string m_Name;
        std::vector<RenderGraphBufferHandle> m_WriteBuffers;
        std::vector<RenderGraphTextureUse> m_TextureUses;
        std::vector<RenderGraphBufferUse> m_BufferUses;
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
        void DispatchProgrammable(const RHI::IRHIPipeline& pipeline, std::span<const RenderGraphShaderBinding> bindings,
            std::uint32_t x, std::uint32_t y = 1, std::uint32_t z = 1);
        void DispatchFillUint32(
            RenderGraphBufferHandle buffer, std::uint32_t value,
            std::uint32_t elementCount, std::uint32_t elementOffset = 0);
        void UploadBufferRange(RenderGraphBufferHandle, std::uint64_t offset, std::span<const std::byte>);
        void UploadTextureRegion(RenderGraphTextureHandle, std::uint32_t x, std::uint32_t y,
            std::uint32_t width, std::uint32_t height, std::uint32_t pitch, std::span<const std::byte>);
        void CopyHostBuffer(RenderGraphBufferHandle source, RenderGraphBufferHandle destination,
            std::uint64_t size, std::uint64_t destinationOffset);
        void OnSubmitFence(std::function<void(std::uint64_t)> callback);

    private:
        friend class RenderGraphBuilder;

        RenderGraphComputeEncoder(
            Ant::RHI::IRHICommandList& commands, const RenderGraphBuilder& graph, std::size_t passIndex,
            const std::unordered_set<std::size_t>& declaredWrites)
            : m_Commands(commands), m_Graph(graph), m_PassIndex(passIndex), m_DeclaredWrites(declaredWrites)
        {
        }

        Ant::RHI::IRHICommandList& m_Commands;
        const RenderGraphBuilder& m_Graph;
        std::size_t m_PassIndex;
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
