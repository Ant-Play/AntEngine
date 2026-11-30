#pragma once

#include "D3D12DeferredDeletionQueue.h"
#include "D3D12Fence.h"
#include "D3D12FrameResources.h"
#include "D3D12MeshTransformState.h"
#include "D3D12Pipeline.h"

#include "RHIDevice.h"

#include <functional>
#include <memory>
#include <unordered_map>
#include <vector>

namespace Ant::D3D12
{
    class D3D12Buffer;
    class D3D12MeshPipeline;
    class D3D12CommandQueue;
    class D3D12ShaderResourceView;
    class D3D12ShaderVisibleDescriptorLease;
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
            std::shared_ptr<D3D12CommandQueue> commandQueue,
            ID3D12DescriptorHeap* shaderResourceDescriptorHeap);
        ~D3D12CommandList() noexcept override;

        void Begin() override;
        void Transition(const Ant::RHI::ResourceTransitionDesc& desc) override;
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
        void End() override;

        ID3D12GraphicsCommandList* GetNativeCommandList() const noexcept;
        void AddSubmitCallback(std::function<void(std::uint64_t)> callback);
        void ValidateReadyForSubmit() const;
        void MarkSubmitted(std::uint64_t fenceValue);

    private:
        void TrackDrawResource(const D3D12Buffer& buffer);
        void TrackSampledTexture(const D3D12ShaderResourceView& view);
        void DeferReferencedResources(std::uint64_t fenceValue);
        void MarkReferencedShaderResourceDescriptors(std::uint64_t fenceValue) noexcept;
        void RunSubmitCallbacks(std::uint64_t fenceValue) noexcept;

        ID3D12Device* m_Device = nullptr;
        std::shared_ptr<D3D12CommandQueue> m_CommandQueue;
        ID3D12DescriptorHeap* m_ShaderResourceDescriptorHeap = nullptr;
        D3D12FrameResourceRing m_FrameResources;
        D3D12CommandListSubmissionState m_SubmissionState;
        D3D12FrameContext* m_CurrentFrameContext = nullptr;
        std::vector<ComPtr<ID3D12Resource>> m_ReferencedResources;
        std::vector<std::shared_ptr<D3D12ShaderVisibleDescriptorLease>> m_ReferencedShaderResourceDescriptors;
        std::vector<std::function<void(std::uint64_t)>> m_SubmitCallbacks;
        ComPtr<ID3D12GraphicsCommandList> m_CommandList;
        std::unordered_map<
            D3D12MeshPipelineKey,
            std::unique_ptr<D3D12MeshPipeline>,
            D3D12MeshPipelineKeyHash> m_MeshPipelineCache;
        D3D12MeshTransformState m_MeshTransformState;
        Ant::RHI::MaterialBinding m_CurrentMaterialBinding;
        DXGI_FORMAT m_CurrentRenderTargetFormat = DXGI_FORMAT_UNKNOWN;
        DXGI_FORMAT m_CurrentDepthStencilFormat = DXGI_FORMAT_UNKNOWN;
        std::uint32_t m_CurrentRenderTargetWidth = 0;
        std::uint32_t m_CurrentRenderTargetHeight = 0;
        Ant::RHI::IRHISwapChain* m_CurrentSwapChain = nullptr;
        D3D12Texture* m_CurrentTextureRenderTarget = nullptr;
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

        ID3D12CommandQueue* GetNativeQueue() const noexcept;

    private:
        ComPtr<ID3D12CommandQueue> m_CommandQueue;
        D3D12Fence m_Fence;
        D3D12DeferredDeletionQueue m_DeferredDeletionQueue;
    };
}
