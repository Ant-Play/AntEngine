#pragma once

#include "D3D12DeferredDeletionQueue.h"
#include "D3D12Fence.h"
#include "D3D12FrameResources.h"
#include "D3D12MeshTransformState.h"
#include "D3D12Pipeline.h"
#include "D3D12ShadowPipeline.h"
#include "D3D12UploadPages.h"

#include "RHIDevice.h"

#include <array>
#include <functional>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace Ant::D3D12
{
    class D3D12Buffer;
    class D3D12MeshPipeline;
    class D3D12CommandQueue;
    class D3D12ShaderResourceView;
    class D3D12Texture;

    class D3D12CommandListSubmissionState final
    {
    public:
        void ValidateCanBegin() const;
        void MarkRecording();
        void ValidateRecording() const;
        void MarkReadyForSubmit();
        void ValidateReadyForSubmit() const;
        void MarkSubmitted();
        void Abandon() noexcept;

    private:
        enum class Phase
        {
            Idle,
            Recording,
            ReadyForSubmit,
        };

        Phase m_Phase = Phase::Idle;
    };

    class D3D12CommandList final : public Ant::RHI::IRHICommandList
    {
    public:
        static constexpr std::size_t FrameResourceCount = 3;

        D3D12CommandList(
            ID3D12Device* device,
            std::shared_ptr<D3D12CommandQueue> commandQueue);
        ~D3D12CommandList() noexcept override;

        void Begin() override;
        void Transition(const Ant::RHI::ResourceTransitionDesc& desc) override;
        void TransitionSwapChain(
            Ant::RHI::IRHISwapChain& swapChain, Ant::RHI::ResourceAccess before, Ant::RHI::ResourceAccess after) override;
        void BeginSwapChainRenderPass(
            Ant::RHI::IRHISwapChain& swapChain,
            const Ant::RHI::SwapChainRenderPassDesc& desc) override;
        void BeginSwapChainRenderPass(
            Ant::RHI::IRHISwapChain& swapChain,
            const Ant::RHI::ClearColor& clearColor) override;
        void EndSwapChainRenderPass(Ant::RHI::IRHISwapChain& swapChain) override;
        void BeginTextureRenderPass(const Ant::RHI::TextureRenderPassDesc& desc) override;
        void EndTextureRenderPass() override;
        void SetMeshTransformConstants(const Ant::RHI::MeshTransformConstants& constants) override;
        void SetMeshUniformData(const Ant::RHI::MeshUniformData& uniformData) override;
        void SetMaterialBinding(const Ant::RHI::MaterialBinding& binding) override;
        void DrawMesh(const Ant::RHI::DrawMeshDesc& desc) override;
        void SetShadowMap(const Ant::RHI::IRHIShaderResourceView* view) override;
        void SetEnvironmentMap(const Ant::RHI::IRHIShaderResourceView* view) override;
        void DrawTonemap(const Ant::RHI::IRHIShaderResourceView& view,
                         const std::array<float, 4>& constants) override;
        void CopyBuffer(
            Ant::RHI::IRHIBuffer& source, std::uint64_t sourceOffset,
            Ant::RHI::IRHIBuffer& destination, std::uint64_t destinationOffset, std::uint64_t size) override;
        void FillBufferUint32(
            Ant::RHI::IRHIBuffer& buffer, std::uint32_t value,
            std::uint32_t elementCount, std::uint32_t elementOffset) override;
        void DispatchCompute(const Ant::RHI::ComputeDispatchDesc& desc) override;
        void UnorderedAccessBarrier(Ant::RHI::IRHIBuffer& buffer) override;
        void BeginDebugLabel(std::string_view name) override;
        void EndDebugLabel() noexcept override;
        void CaptureGpuTiming(std::uint64_t frameNumber) override;
        std::vector<Ant::RHI::GpuFrameTiming> TakeCompletedGpuTimings() override;
        double GetRecordingWaitMilliseconds() const noexcept override { return m_RecordingWaitMilliseconds; }
        [[nodiscard]] bool CanConsumeUpload(Ant::RHI::UploadDependency dependency) const override;
        void End() override;
        void Abandon() noexcept override;

        ID3D12GraphicsCommandList* GetNativeCommandList() const noexcept;
        const D3D12CommandQueue* GetOwnerQueue() const noexcept { return m_CommandQueue.get(); }
        void AddSubmitCallback(std::function<void(std::uint64_t)> callback);
        void ValidateReadyForSubmit() const;
        [[nodiscard]] std::shared_ptr<D3D12FrameContext> StageSubmission() noexcept;
        void MarkSubmitted(std::uint64_t fenceValue);

    private:
        struct AccessChange
        {
            std::shared_ptr<D3D12ResourceAccessState> m_State;
            Ant::RHI::ResourceAccess m_InitialAccess;
            D3D12_RESOURCE_STATES m_InitialNative;
        };

        void ValidateGraphicsPipeline(Ant::RHI::GraphicsPipeline pipeline) const override;
        void ValidateGraphicsInput(const Ant::RHI::IRHIBuffer& buffer) const override;
        void ClaimAccess(const std::shared_ptr<D3D12ResourceAccessState>& state);
        void ReleaseAccess(bool restore) noexcept;
        void TransitionBuffer(D3D12Buffer& buffer, Ant::RHI::ResourceAccess after);
        void InitBufferFillPipeline();
        void TrackDrawResource(const D3D12Buffer& buffer);
        void TrackSampledTexture(const D3D12ShaderResourceView& view);
        void RunSubmitCallbacks(std::uint64_t fenceValue) noexcept;
        void CollectTimings(std::uint64_t completedFence);

        struct TimingSlot
        {
            struct Range
            {
                std::string m_Name;
                UINT m_Begin;
                UINT m_End = 0;
            };
            std::uint64_t m_FrameNumber = 0;
            std::uint64_t m_Fence = 0;
            std::vector<Range> m_Ranges;
            UINT m_Count = 0;
            bool m_bTruncated = false;
        };
        static constexpr UINT TimestampCapacity = 256;
        ComPtr<ID3D12QueryHeap> m_TimestampHeap;
        ComPtr<ID3D12Resource> m_TimestampReadback;
        std::array<TimingSlot, FrameResourceCount> m_TimingSlots;
        std::array<std::size_t, TimestampCapacity> m_TimingLabelStack{};
        std::vector<Ant::RHI::GpuFrameTiming> m_CompletedTimings;
        std::size_t m_TimingSlotIndex = 0;
        std::size_t m_TimingLabelDepth = 0;
        std::uint64_t m_TimestampFrequency = 0;
        double m_RecordingWaitMilliseconds = 0;
        bool m_bCaptureTimings = false;

        ID3D12Device* m_Device = nullptr;
        std::shared_ptr<D3D12CommandQueue> m_CommandQueue;
        D3D12FrameResourceRing m_FrameResources;
        D3D12CommandListSubmissionState m_SubmissionState;
        std::shared_ptr<D3D12FrameContext> m_CurrentFrameContext;
        std::vector<ComPtr<ID3D12Resource>> m_ReferencedResources;
        std::vector<ComPtr<ID3D12DescriptorHeap>> m_ReferencedAttachmentHeaps;
        std::vector<AccessChange> m_AccessChanges;
        std::unordered_map<ID3D12Resource*, D3D12_RESOURCE_STATES> m_BufferStates;
        std::unordered_map<Ant::RHI::IRHISwapChain*, Ant::RHI::ResourceAccess> m_SwapChainStates;
        std::vector<std::function<void(std::uint64_t)>> m_SubmitCallbacks;
        ComPtr<ID3D12GraphicsCommandList> m_CommandList;
        std::unordered_map<
            D3D12MeshPipelineKey,
            std::unique_ptr<D3D12MeshPipeline>,
            D3D12MeshPipelineKeyHash> m_MeshPipelineCache;
        std::unordered_map<std::uint64_t, std::unique_ptr<D3D12ShadowPipeline>> m_ShadowPipelineCache;
        std::unordered_map<DXGI_FORMAT, std::unique_ptr<D3D12TonemapPipeline>> m_TonemapPipelineCache;
        ComPtr<ID3D12RootSignature> m_BufferFillRootSignature;
        ComPtr<ID3D12PipelineState> m_BufferFillPipeline;
        D3D12MeshTransformState m_MeshTransformState;
        Ant::RHI::MaterialBinding m_CurrentMaterialBinding;
        DXGI_FORMAT m_CurrentRenderTargetFormat = DXGI_FORMAT_UNKNOWN;
        DXGI_FORMAT m_CurrentDepthStencilFormat = DXGI_FORMAT_UNKNOWN;
        std::uint32_t m_CurrentRenderTargetWidth = 0;
        std::uint32_t m_CurrentRenderTargetHeight = 0;
        Ant::RHI::IRHISwapChain* m_CurrentSwapChain = nullptr;
        D3D12Texture* m_CurrentTextureRenderTarget = nullptr;
        D3D12Texture* m_CurrentDepthTarget = nullptr;
        const D3D12ShaderResourceView* m_CurrentShadowMap = nullptr;
        const D3D12ShaderResourceView* m_CurrentEnvironmentMap = nullptr;
        Ant::RHI::AttachmentStoreOp m_ColorStore = Ant::RHI::AttachmentStoreOp::Store;
        Ant::RHI::AttachmentStoreOp m_DepthStore = Ant::RHI::AttachmentStoreOp::Store;
        bool m_bGraphManaged = false;
        Ant::RHI::ViewportDesc m_CurrentRenderViewport;
        bool m_bCurrentDepthEnabled = false;
        bool m_bOpen = false;
        bool m_bRenderPassActive = false;
    };

    class D3D12CommandQueue final : public Ant::RHI::IRHICommandQueue
    {
    public:
        explicit D3D12CommandQueue(ID3D12Device* device);
        ~D3D12CommandQueue() noexcept override;

        std::uint64_t Execute(Ant::RHI::IRHICommandList& commandList) override;
        std::uint64_t GetCompletedFenceValue() const override;
        void WaitForIdle() override;
        void WaitForFenceValue(std::uint64_t fenceValue);
        std::uint64_t GetLastSubmittedFenceValue() const noexcept;
        void DeferredDelete(ComPtr<IUnknown> object);
        void DeferredDelete(ComPtr<IUnknown> object, std::uint64_t fenceValue);
        void RetireCompletedResources();
        std::size_t GetPendingDeletionCount() const noexcept;
        std::size_t GetPendingSubmissionCount() const noexcept;
        std::size_t GetUploadPageCount() const noexcept;
        std::uint64_t SubmitUpload(
            ID3D12Resource& destination, std::uint64_t size, std::uint64_t alignment,
            const D3D12UploadPages::Record& record);

        ID3D12CommandQueue* GetNativeQueue() const noexcept;

    private:
        struct SubmittedFrame
        {
            std::shared_ptr<D3D12FrameContext> m_Frame;
            std::uint64_t m_FenceValue = 0;
        };

        ComPtr<ID3D12CommandQueue> m_CommandQueue;
        D3D12Fence m_Fence;
        D3D12UploadPages m_UploadPages;
        mutable std::recursive_mutex m_Mutex;
        bool m_bSignalFailed = false;
        bool m_bUnfencedWorkDrained = false;
        std::vector<SubmittedFrame> m_SubmittedFrames;
        D3D12DeferredDeletionQueue m_DeferredDeletionQueue;
    };
}
