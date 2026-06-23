#pragma once

#include "D3D12Fence.h"

#include "RHIDevice.h"

namespace Ant::D3D12
{
    class D3D12CommandList final : public Ant::RHI::IRHICommandList
    {
    public:
        explicit D3D12CommandList(ID3D12Device* device);
        ~D3D12CommandList() override = default;

        void Begin() override;
        void BeginSwapChainRenderPass(
            Ant::RHI::IRHISwapChain& swapChain,
            const Ant::RHI::ClearColor& clearColor) override;
        void EndSwapChainRenderPass(Ant::RHI::IRHISwapChain& swapChain) override;
        void DrawMesh(const Ant::RHI::DrawMeshDesc& desc) override;
        void End() override;

        ID3D12GraphicsCommandList* GetNativeCommandList() const noexcept;

    private:
        ComPtr<ID3D12CommandAllocator> m_CommandAllocator;
        ComPtr<ID3D12GraphicsCommandList> m_CommandList;
        bool m_bOpen = false;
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
