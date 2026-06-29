#pragma once

#include "D3D12Fence.h"
#include "D3D12MeshTransformState.h"

#include "RHIDevice.h"

#include <memory>

namespace Ant::D3D12
{
    class D3D12MeshPipeline;

    class D3D12CommandList final : public Ant::RHI::IRHICommandList
    {
    public:
        explicit D3D12CommandList(ID3D12Device* device);
        ~D3D12CommandList() override;

        void Begin() override;
        void BeginSwapChainRenderPass(
            Ant::RHI::IRHISwapChain& swapChain,
            const Ant::RHI::ClearColor& clearColor) override;
        void EndSwapChainRenderPass(Ant::RHI::IRHISwapChain& swapChain) override;
        void SetMeshTransformConstants(const Ant::RHI::MeshTransformConstants& constants) override;
        void DrawMesh(const Ant::RHI::DrawMeshDesc& desc) override;
        void End() override;

        ID3D12GraphicsCommandList* GetNativeCommandList() const noexcept;

    private:
        ID3D12Device* m_Device = nullptr;
        ComPtr<ID3D12CommandAllocator> m_CommandAllocator;
        ComPtr<ID3D12GraphicsCommandList> m_CommandList;
        std::unique_ptr<D3D12MeshPipeline> m_MeshPipeline;
        D3D12MeshTransformState m_MeshTransformState;
        DXGI_FORMAT m_MeshPipelineFormat = DXGI_FORMAT_UNKNOWN;
        DXGI_FORMAT m_CurrentRenderTargetFormat = DXGI_FORMAT_UNKNOWN;
        std::uint32_t m_CurrentRenderTargetWidth = 0;
        std::uint32_t m_CurrentRenderTargetHeight = 0;
        bool m_bOpen = false;
        bool m_bRenderPassActive = false;
    };

    class D3D12CommandQueue final : public Ant::RHI::IRHICommandQueue
    {
    public:
        explicit D3D12CommandQueue(ID3D12Device* device);
        ~D3D12CommandQueue() override;

        void Execute(Ant::RHI::IRHICommandList& commandList) override;
        void WaitForIdle() override;

        ID3D12CommandQueue* GetNativeQueue() const noexcept;

    private:
        ComPtr<ID3D12CommandQueue> m_CommandQueue;
        D3D12Fence m_Fence;
    };
}
