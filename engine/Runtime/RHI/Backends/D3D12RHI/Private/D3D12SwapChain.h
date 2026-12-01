#pragma once

#include "D3D12DepthBuffer.h"
#include "D3D12RHI.h"
#include "D3D12Helpers.h"

#include "RHISwapChain.h"

#include <memory>
#include <vector>

namespace Ant::D3D12
{
    class D3D12CommandQueue;

    class D3D12SwapChain final : public Ant::RHI::IRHISwapChain
    {
    public:
        D3D12SwapChain(
            IDXGIFactory4* factory,
            ID3D12Device* device,
            std::shared_ptr<D3D12CommandQueue> commandQueue,
            const Ant::RHI::SwapChainDesc& desc);
        ~D3D12SwapChain() override = default;

        std::uint32_t GetCurrentBackBufferIndex() const override;
        void Resize(std::uint32_t width, std::uint32_t height) override;
        void Present(bool bEnableVSync) override;

        ID3D12Resource* GetCurrentBackBuffer() const;
        [[nodiscard]] D3D12TextureReadback ReadbackBackBuffer() const;
        D3D12_CPU_DESCRIPTOR_HANDLE GetCurrentRenderTargetView() const;
        D3D12DepthBuffer& GetOrCreateDepthBuffer(const Ant::RHI::DepthAttachmentDesc& desc);
        DXGI_FORMAT GetFormat() const noexcept;
        std::uint32_t GetBackBufferCount() const noexcept;
        std::uint32_t GetWidth() const noexcept;
        std::uint32_t GetHeight() const noexcept;

    private:
        void CreateRenderTargetViews();
        void ReleaseBackBuffers();
        void SyncDimensionsFromBackBuffer();

        ComPtr<ID3D12Device> m_Device;
        std::shared_ptr<D3D12CommandQueue> m_CommandQueue;
        ComPtr<IDXGISwapChain3> m_SwapChain;
        ComPtr<ID3D12DescriptorHeap> m_RtvHeap;
        std::vector<ComPtr<ID3D12Resource>> m_BackBuffers;
        D3D12DepthBuffer m_DepthBuffer;
        std::uint32_t m_BackBufferCount = 2;
        std::uint32_t m_RtvDescriptorSize = 0;
        std::uint32_t m_Width = 0;
        std::uint32_t m_Height = 0;
        DXGI_FORMAT m_Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    };
}
