#pragma once

#include "RHIFrame.h"
#include "RHIResource.h"
#include <vector>
#include "RHISwapChain.h"
#include "Misc/Result.h"
#include "Templates/UniquePtr.h"

#include <stdexcept>
#include <string>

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
        virtual void DrawTonemap(const IRHIShaderResourceView&, const std::array<float, 4>&)
        {
            throw std::logic_error("This RHI does not support the tonemap pass");
        }
        virtual void DrawMesh(const DrawMeshDesc& desc) = 0;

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
        virtual void FillBufferUint32(IRHIBuffer&, std::uint32_t, std::uint32_t, std::uint32_t)
        {
            throw std::logic_error("Command list does not support uint32 compute fills");
        }
        virtual void DispatchCompute(const ComputeDispatchDesc& desc);
        virtual void UnorderedAccessBarrier(IRHIBuffer&)
        {
            throw std::logic_error("Command list does not support unordered access barriers");
        }
        virtual void BeginDebugLabel(std::string_view) {}
        virtual void EndDebugLabel() noexcept {}
        virtual void CaptureGpuTiming(std::uint64_t) {}
        virtual std::vector<GpuFrameTiming> TakeCompletedGpuTimings() { return {}; }
        virtual double GetRecordingWaitMilliseconds() const noexcept { return 0; }
        [[nodiscard]] virtual bool CanConsumeUpload(UploadDependency dependency) const
        {
            return dependency.m_FenceValue == 0;
        }
        virtual void End() = 0;
        virtual void Abandon() noexcept {}
    };

    class IRHICommandQueue
    {
    public:
        virtual ~IRHICommandQueue() = default;
        virtual std::uint64_t Execute(IRHICommandList& commandList) = 0;
        virtual std::uint64_t GetCompletedFenceValue() const = 0;
        virtual void WaitForIdle() = 0;
    };

    class IRHIDevice
    {
    public:
        virtual ~IRHIDevice() = default;
        virtual std::string GetAdapterName() const = 0;
        virtual std::string GetDriverVersion() const { return {}; }
        virtual Ant::UniquePtr<IRHISwapChain> CreateSwapChain(const SwapChainDesc& desc) = 0;
        virtual Ant::UniquePtr<IRHICommandList> CreateCommandList() = 0;
        virtual Ant::UniquePtr<IRHIBuffer> CreateBuffer(
            const BufferDesc& desc,
            const BufferInitialData* initialData = nullptr) = 0;
        virtual Ant::UniquePtr<IRHITexture> CreateTexture(
            const TextureDesc& desc,
            const TextureInitialData* initialData = nullptr) = 0;
        virtual Ant::UniquePtr<IRHISampler> CreateSampler(const SamplerDesc& desc) = 0;
        virtual IRHICommandQueue& GetGraphicsQueue() = 0;
        [[nodiscard]] virtual bool SupportsHdrPostProcess() const noexcept { return false; }
        [[nodiscard]] virtual bool SupportsShaderModel6() const noexcept { return false; }
        [[nodiscard]] virtual VideoMemoryUsage QueryVideoMemoryUsage() const noexcept { return {}; }
        [[nodiscard]] virtual bool IsValidationAvailable() const noexcept { return false; }
        [[nodiscard]] virtual Ant::Status CheckValidationErrors()
        {
            return Ant::Status::Success();
        }
    };
}
