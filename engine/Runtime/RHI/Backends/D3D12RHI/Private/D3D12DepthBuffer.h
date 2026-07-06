#pragma once

#include "D3D12Helpers.h"

#include "RHIFrame.h"

#include <cstdint>
#include <memory>
#include <string>

namespace Ant::D3D12
{
    class D3D12CommandQueue;

    class D3D12DepthBuffer final
    {
    public:
        D3D12DepthBuffer() = default;
        ~D3D12DepthBuffer();

        D3D12DepthBuffer(const D3D12DepthBuffer&) = delete;
        D3D12DepthBuffer& operator=(const D3D12DepthBuffer&) = delete;
        D3D12DepthBuffer(D3D12DepthBuffer&&) noexcept = default;
        D3D12DepthBuffer& operator=(D3D12DepthBuffer&&) noexcept = default;

        void Init(
            ID3D12Device* device,
            std::uint32_t width,
            std::uint32_t height,
            Ant::RHI::Format format,
            std::string debugName,
            std::shared_ptr<D3D12CommandQueue> ownerQueue = {});
        void Resize(std::uint32_t width, std::uint32_t height);
        void Reset() noexcept;

        bool IsValid() const noexcept;
        std::uint32_t GetWidth() const noexcept;
        std::uint32_t GetHeight() const noexcept;
        DXGI_FORMAT GetFormat() const noexcept;
        ID3D12Resource* GetResource() const noexcept;
        D3D12_CPU_DESCRIPTOR_HANDLE GetDepthStencilView() const noexcept;

    private:
        void CreateResources();
        void ReleaseResources() noexcept;

        ComPtr<ID3D12Device> m_Device;
        std::shared_ptr<D3D12CommandQueue> m_OwnerQueue;
        ComPtr<ID3D12Resource> m_Resource;
        ComPtr<ID3D12DescriptorHeap> m_DsvHeap;
        std::uint32_t m_Width = 0;
        std::uint32_t m_Height = 0;
        DXGI_FORMAT m_Format = DXGI_FORMAT_UNKNOWN;
        std::string m_DebugName;
    };
}
