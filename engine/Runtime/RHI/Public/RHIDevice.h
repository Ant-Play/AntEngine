#pragma once

#include "RHIFrame.h"
#include "RHIResource.h"
#include <functional>
#include <future>
#include <filesystem>
#include "RHIProgrammable.h"
#include "RHITransientHeap.h"
#include <vector>
#include "RHISwapChain.h"
#include "Misc/Result.h"
#include "Templates/UniquePtr.h"

#include <array>
#include <stdexcept>
#include <string>
#include <string_view>

namespace Ant::RHI
{
    struct GpuTimingRange
    {
        std::string m_Name;
        double m_Milliseconds = 0;
        double m_OffsetMilliseconds = 0;
    };

    struct GpuFrameTiming
    {
        std::uint64_t m_FrameNumber = 0;
        std::uint64_t m_FenceValue = 0;
        std::vector<GpuTimingRange> m_Ranges;
        bool m_bTruncated = false;
        std::uint64_t m_FirstTimestamp = 0;
        std::uint64_t m_TimestampFrequency = 0;
    };

    struct VideoMemoryUsage
    {
        std::uint64_t m_LocalBytes = 0;
        std::uint64_t m_LocalBudgetBytes = 0;
        std::uint64_t m_NonLocalBytes = 0;
        bool m_bAvailable = false;
    };

    enum class RecordingUploadKind : std::uint8_t
    {
        Primitive, View, ForwardLight, SkinPalette, Programmable, BufferTransfer, TextureTransfer, Count,
    };

    inline constexpr std::size_t RecordingUploadKindCount = static_cast<std::size_t>(RecordingUploadKind::Count);

    [[nodiscard]] constexpr std::string_view GetRecordingUploadKindName(RecordingUploadKind kind) noexcept
    {
        switch (kind)
        {
        case RecordingUploadKind::Primitive: return "primitive";
        case RecordingUploadKind::View: return "view";
        case RecordingUploadKind::ForwardLight: return "forwardLight";
        case RecordingUploadKind::SkinPalette: return "skinPalette";
        case RecordingUploadKind::Programmable: return "programmable";
        case RecordingUploadKind::BufferTransfer: return "bufferTransfer";
        case RecordingUploadKind::TextureTransfer: return "textureTransfer";
        default: return "unknown";
        }
    }

    struct RecordingUploadKindUsage
    {
        std::uint64_t m_Requests = 0;
        std::uint64_t m_Allocations = 0;
        std::uint64_t m_Reuses = 0;
        std::uint64_t m_RequestedBytes = 0;
        std::uint64_t m_CopiedBytes = 0;
    };

    struct RecordingUploadArenaUsage
    {
        std::uint64_t m_CopiedBytes = 0;
        // Current recording cursor including alignment and page tails left behind.
        std::uint64_t m_UsedBytes = 0;
        // Highest cursor reached over this reusable recording context's lifetime.
        std::uint64_t m_ContextPeakUsedBytes = 0;
        std::uint64_t m_ReservedBytes = 0;
        std::uint64_t m_LimitBytes = 0;
        std::array<RecordingUploadKindUsage, RecordingUploadKindCount> m_Kinds{};
    };

    struct RecordingResourceUsage
    {
        std::uint64_t m_UploadBytes = 0;
        std::uint64_t m_UploadReservedBytes = 0;
        std::uint32_t m_ResourceDescriptors = 0;
        std::uint32_t m_ResourceDescriptorCapacity = 0;
        std::uint32_t m_SamplerDescriptors = 0;
        std::uint32_t m_SamplerDescriptorCapacity = 0;
        std::uint32_t m_SurfacePipelineBinds = 0;
        RecordingUploadArenaUsage m_ConstantUploads;
        RecordingUploadArenaUsage m_TransferUploads;
        // Direct queue progress at command allocator acquisition. Zero
        // wait means there was no dependency on an in-flight allocator.
        std::uint64_t m_CompletedBeforeAcquire = 0;
        std::uint64_t m_AcquireWaitFence = 0;
        std::uint32_t m_MeshBindingWrites = 0;
        std::uint32_t m_MeshBindingReuses = 0;
    };
    enum class RHIBackendType
    {
        Default,
        D3D12,
        Null,
    };

    struct DeviceDesc
    {
        RHIBackendType m_Backend = RHIBackendType::Default;
        bool m_bEnableDebugLayer = true;
        bool m_bEnableGpuValidation = false;
        bool m_bRequireValidation = false;
        // Retain immutable programmable PSOs across frequent editor world switches.
        bool m_bReuseProgramPipelines = false;
        // Empty by default. Backends may persist device-specific pipeline data here.
        std::filesystem::path m_PipelineLibraryDirectory;
    };

    struct ProgramPipelineStats
    {
        std::uint64_t m_Hits=0, m_Misses=0, m_Evictions=0;
        std::size_t m_Entries=0, m_KeyBytes=0;
    };

    class IRHIGraphicsEncoder
    {
    public:
        virtual ~IRHIGraphicsEncoder() = default;

        void SetGraphicsPipeline(GraphicsPipeline pipeline);
        void BindVertexBuffer(IRHIBuffer& buffer, std::uint32_t strideInBytes, std::uint32_t vertexCount);
        void BindIndexBuffer(IRHIBuffer& buffer, IndexFormat format);
        void DrawIndexed(std::uint32_t indexCount, std::uint32_t startIndex = 0, std::int32_t baseVertex = 0);

        virtual void SetMeshTransformConstants(const MeshTransformConstants& constants) = 0;
        virtual void SetMeshUniformData(const MeshUniformData& uniformData) = 0;
        virtual void SetMaterialBinding(const MaterialBinding& binding) = 0;
        virtual void SetShadowMap(const IRHIShaderResourceView* view)
        {
            if (view != nullptr)
            {
                throw std::logic_error("Graphics encoder does not support shadow maps");
            }
        }
        virtual void SetEnvironmentMap(const IRHIShaderResourceView*) {}
        virtual void SetSceneLightingBinding(const SceneLightingBinding&) {}
        virtual void BeginDepthTile(const ViewportDesc&)
        {
            throw std::logic_error("Graphics encoder does not support depth tiles");
        }
        virtual void DrawSurfaceLighting(const std::array<const IRHIShaderResourceView*, 5>&,
            std::span<const SurfaceMaterial>, const MeshUniformData&)
        {
            throw std::logic_error("This RHI does not support deferred surface lighting");
        }
        virtual void DrawTonemap(const IRHIShaderResourceView&, const std::array<float, 4>&)
        {
            throw std::logic_error("This RHI does not support the tonemap pass");
        }
        virtual void DrawMesh(const DrawMeshDesc& desc) = 0;
        virtual void DrawMeshIndexedIndirect(const DrawMeshDesc&, IRHIBuffer&, std::uint64_t, std::uint32_t)
        {
            throw std::logic_error("Graphics encoder does not support indexed indirect mesh draws");
        }

    protected:
        virtual void ValidateGraphicsPipeline(GraphicsPipeline) const {}
        virtual void ValidateGraphicsInput(const IRHIBuffer&) const {}
        void ResetGraphicsBindings() noexcept;

    private:
        GraphicsPipeline m_BoundGraphicsPipeline = GraphicsPipeline::Surface;
        DrawMeshDesc m_GraphicsInputs;
        bool m_bHasGraphicsPipeline = false;
    };

    class IRHICommandList : public IRHIGraphicsEncoder
    {
    public:
        virtual ~IRHICommandList() = default;
        [[nodiscard]] virtual bool SupportsMeshPipelinePrecache() const noexcept { return false; }
        virtual bool PrecacheMeshPipeline(const MeshPipelinePrecacheDesc&) { return false; }
        virtual bool PrecacheTonemapPipeline(Format) { return false; }
        // Synchronous at the call boundary. Implementations can create
        // independent native states concurrently without recording commands.
        virtual std::size_t PrecacheMeshPipelineBatch(std::span<const MeshPipelinePrecacheDesc> meshes,
            Format tonemap)
        {
            std::size_t created=0;
            for(const auto& mesh:meshes) created+=PrecacheMeshPipeline(mesh);
            if(tonemap!=Format::Unknown) created+=PrecacheTonemapPipeline(tonemap);
            return created;
        }
        // Optional first-frame overlap. The backend owns the input snapshot and
        // may only perform independent device/cache work until the owner joins.
        // An invalid future asks the caller to use the synchronous path.
        [[nodiscard]] virtual std::future<std::size_t> BeginMeshPipelineBatch(
            std::span<const MeshPipelinePrecacheDesc>, Format) { return {}; }
        [[nodiscard]] virtual bool SupportsAsyncMeshPipelinePrecache() const noexcept { return false; }
        // Revisit pending owners between Begin and End. End releases requests no longer visited.
        virtual void BeginAsyncMeshPipelinePrecache() noexcept {}
        virtual bool PrecacheMeshPipelinesAsync(std::uint64_t, std::span<const MeshPipelinePrecacheDesc>,
                                                 Format) { return true; }
        virtual void EndAsyncMeshPipelinePrecache() noexcept {}
        virtual void Begin() = 0;
        virtual void Transition(const ResourceTransitionDesc& desc) = 0;
        virtual void TransitionSwapChain(IRHISwapChain&, ResourceAccess, ResourceAccess) {}
        virtual void BeginSwapChainRenderPass(
            IRHISwapChain& swapChain,
            const SwapChainRenderPassDesc& desc) = 0;
        virtual void BeginSwapChainRenderPass(
            IRHISwapChain& swapChain,
            const ClearColor& clearColor)
        {
            SwapChainRenderPassDesc desc;
            desc.m_ColorClear = clearColor;
            BeginSwapChainRenderPass(swapChain, desc);
        }
        virtual void EndSwapChainRenderPass(IRHISwapChain& swapChain) = 0;
        virtual void BeginTextureRenderPass(const TextureRenderPassDesc& desc) = 0;
        virtual void EndTextureRenderPass() = 0;
        virtual void CopyBuffer(
            IRHIBuffer&, std::uint64_t, IRHIBuffer&, std::uint64_t, std::uint64_t)
        {
            throw std::logic_error("Command list does not support buffer copies");
        }
        virtual void UploadBufferRange(IRHIBuffer&, std::uint64_t, std::span<const std::byte>)
        {
            throw std::logic_error("Command list does not support buffer uploads");
        }
        virtual void UploadTextureRegion(IRHITexture&, std::uint32_t, std::uint32_t,
            std::uint32_t, std::uint32_t, std::uint32_t, std::span<const std::byte>)
        {
            throw std::logic_error("Command list does not support regional texture uploads");
        }
        virtual void FillBufferUint32(IRHIBuffer&, std::uint32_t, std::uint32_t, std::uint32_t)
        {
            throw std::logic_error("Command list does not support uint32 compute fills");
        }
        virtual void DispatchCompute(const ComputeDispatchDesc& desc);
        virtual void Dispatch(const ProgrammableDispatchDesc&)
        {
            throw std::logic_error("Command list does not support programmable compute");
        }
        virtual void DrawProgrammable(const ProgrammableDrawDesc&)
        {
            throw std::logic_error("Command list does not support programmable raster");
        }
        virtual void UnorderedAccessBarrier(IRHITexture&)
        {
            throw std::logic_error("Command list does not support texture unordered access barriers");
        }
        virtual void UnorderedAccessBarrier(IRHIBuffer&)
        {
            throw std::logic_error("Command list does not support unordered access barriers");
        }
        virtual void BeginDebugLabel(std::string_view) {}
        virtual void EndDebugLabel() noexcept {}
        virtual void CaptureGpuTiming(std::uint64_t) {}
        virtual void OnSuccessfulSubmit(std::function<void()>) {}
        virtual void OnSubmitFence(std::function<void(std::uint64_t)>) {}
        virtual std::vector<GpuFrameTiming> TakeCompletedGpuTimings() { return {}; }
        virtual double GetRecordingWaitMilliseconds() const noexcept { return 0; }
        [[nodiscard]] virtual RecordingResourceUsage GetRecordingResourceUsage() const noexcept { return {}; }
        [[nodiscard]] virtual bool SupportsSubmissionFenceNotifications() const noexcept { return false; }
        // True only if this list must submit on this ordered graphics queue,
        // and new barriers see the resource state at the tail of that queue.
        [[nodiscard]] virtual bool SupportsOrderedAttachmentReuse(const IRHICommandQueue&) const noexcept { return false; }
        // Activate a new placement outside a render pass. A previous resource is supplied for a same-list alias.
        virtual void ActivateTransientResource(const IRHITransientHeap&, IRHIResource*, IRHIResource&)
        {
            throw std::logic_error("RHI command list does not support placed resources");
        }
        [[nodiscard]] virtual bool CanConsumeUpload(UploadDependency dependency) const
        {
            return dependency.m_FenceValue == 0;
        }
        virtual void End() = 0;
        virtual void Abandon() noexcept {}
    };

    // Queue-lifetime totals. Submitted objects have passed their GPU fence
    // but the native driver's final Release may still be running.
    struct ResourceReleaseStats
    {
        std::uint64_t m_Dispatched = 0;
        std::uint64_t m_Completed = 0;
        std::uint64_t m_Inline = 0;
        std::uint64_t m_PeakBatch = 0;
        double m_WorkerMilliseconds = 0;
    };

    class IRHICommandQueue
    {
    public:
        virtual ~IRHICommandQueue() = default;
        virtual std::uint64_t Execute(IRHICommandList& commandList) = 0;
        virtual std::uint64_t GetCompletedFenceValue() const = 0;
        // Wait for an existing fence on this queue without signaling or draining later submissions.
        // Backends without a targeted wait only report fences that have already completed.
        virtual bool WaitForSubmittedFence(std::uint64_t fenceValue)
        {
            return GetCompletedFenceValue() >= fenceValue;
        }
        virtual void WaitForIdle() = 0;
        [[nodiscard]] virtual ResourceReleaseStats GetResourceReleaseStats() const noexcept { return {}; }
    };

    struct StreamedTextureUploadStep
    {
        std::uint64_t m_PayloadBytes = 0;
        std::uint64_t m_StagingBytes = 0;
    };

    class IRHIStreamedTextureUpload
    {
    public:
        virtual ~IRHIStreamedTextureUpload() = default;
        // The source bytes must stay valid until completion or destruction of the upload.
        // A zero result leaves the cursor unchanged and can be retried without waiting for the GPU.
        [[nodiscard]] virtual StreamedTextureUploadStep Advance(std::uint64_t stagingByteLimit) = 0;
        // Returns a shader-readable texture ordered after all copies on its graphics queue.
        [[nodiscard]] virtual Ant::UniquePtr<IRHITexture> TakeTexture() = 0;
    };

    class IRHIDevice
    {
    public:
        virtual ~IRHIDevice() = default;
        virtual std::string GetAdapterName() const = 0;
        virtual std::string GetDriverVersion() const { return {}; }
        virtual ProgramPipelineStats GetProgramPipelineStats() const { return {}; }
        virtual Ant::UniquePtr<IRHISwapChain> CreateSwapChain(const SwapChainDesc& desc) = 0;
        virtual Ant::UniquePtr<IRHICommandList> CreateCommandList() = 0;
        virtual Ant::UniquePtr<IRHIPipeline> CreateComputePipeline(const ComputePipelineDesc&)
        {
            throw std::logic_error("Device does not support programmable compute");
        }
        virtual Ant::UniquePtr<IRHIPipeline> CreateGraphicsPipeline(const GraphicsPipelineDesc&)
        {
            throw std::logic_error("Device does not support programmable raster");
        }
        virtual Ant::UniquePtr<IRHIBuffer> CreateBuffer(
            const BufferDesc& desc,
            const BufferInitialData* initialData = nullptr) = 0;
        [[nodiscard]] virtual bool SupportsStreamedBufferUploads() const noexcept { return false; }
        // Stages bytes to an unpublished vertex or index buffer on the graphics queue.
        // Returns false when transient upload capacity is busy and waiting is disabled.
        virtual bool UploadStreamedBufferRange(IRHIBuffer&, std::uint64_t, std::span<const std::byte>, bool)
        {
            throw std::logic_error("RHI device does not support streamed buffer uploads");
        }
        virtual Ant::UniquePtr<IRHITexture> CreateTexture(
            const TextureDesc& desc,
            const TextureInitialData* initialData = nullptr) = 0;
        [[nodiscard]] virtual Ant::UniquePtr<IRHIStreamedTextureUpload> BeginStreamedTextureUpload(
            const TextureDesc&, const TextureInitialData&)
        {
            return {};
        }
        virtual Ant::UniquePtr<IRHISampler> CreateSampler(const SamplerDesc& desc) = 0;
        [[nodiscard]] virtual std::uint64_t GetAllocationBytes(const TextureDesc&) const noexcept { return 0; }
        [[nodiscard]] virtual std::uint64_t GetAllocationBytes(const BufferDesc&) const noexcept { return 0; }
        [[nodiscard]] virtual std::uint32_t GetTransientHeapTier() const noexcept { return 0; }
        [[nodiscard]] virtual TransientAllocationInfo GetTransientAllocationInfo(const TextureDesc&) const noexcept { return {}; }
        [[nodiscard]] virtual TransientAllocationInfo GetTransientAllocationInfo(const BufferDesc&) const noexcept { return {}; }
        virtual Ant::UniquePtr<IRHITransientHeap> CreateTransientHeap(std::uint64_t, std::uint64_t, TransientHeapClass)
        {
            throw std::logic_error("RHI device does not support transient heaps");
        }
        virtual Ant::UniquePtr<IRHITexture> CreatePlacedTexture(const TextureDesc&, IRHITransientHeap&, std::uint64_t)
        {
            throw std::logic_error("RHI device does not support placed textures");
        }
        virtual Ant::UniquePtr<IRHIBuffer> CreatePlacedBuffer(const BufferDesc&, IRHITransientHeap&, std::uint64_t)
        {
            throw std::logic_error("RHI device does not support placed buffers");
        }
        virtual IRHICommandQueue& GetGraphicsQueue() = 0;
        [[nodiscard]] virtual bool SupportsSurfaceLighting() const noexcept { return false; }
        [[nodiscard]] virtual bool SupportsHdrPostProcess() const noexcept { return false; }
        [[nodiscard]] virtual bool SupportsVirtualRendering() const noexcept { return false; }
        [[nodiscard]] virtual bool SupportsSceneLightingCaches() const noexcept { return false; }
        [[nodiscard]] virtual bool SupportsShaderModel6() const noexcept { return false; }
        [[nodiscard]] virtual VideoMemoryUsage QueryVideoMemoryUsage() const noexcept { return {}; }
        [[nodiscard]] virtual bool IsValidationAvailable() const noexcept { return false; }
        [[nodiscard]] virtual Ant::Status CheckValidationErrors()
        {
            return Ant::Status::Success();
        }
    };
}
