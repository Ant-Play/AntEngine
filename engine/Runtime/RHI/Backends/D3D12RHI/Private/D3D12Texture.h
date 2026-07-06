#pragma once

#include "D3D12DepthBuffer.h"
#include "D3D12Helpers.h"

#include "RHIResource.h"

#include <cstdint>
#include <memory>

namespace Ant::D3D12
{
    class D3D12CommandQueue;
    class D3D12Device;

    class D3D12Texture final : public Ant::RHI::IRHITexture
    {
    public:
        D3D12Texture(
            ID3D12Device* device,
            std::shared_ptr<D3D12CommandQueue> ownerQueue,
            D3D12Device& descriptorOwner,
            const Ant::RHI::TextureDesc& desc);
        ~D3D12Texture() override;

        D3D12Texture(const D3D12Texture&) = delete;
        D3D12Texture& operator=(const D3D12Texture&) = delete;
        D3D12Texture(D3D12Texture&&) = delete;
        D3D12Texture& operator=(D3D12Texture&&) = delete;

        const Ant::RHI::TextureDesc& GetDesc() const noexcept override;
        Ant::RHI::ShaderResourceViewHandle GetShaderResourceView() const noexcept override;
        Ant::RHI::ResourceAccess GetCurrentAccess() const noexcept override;
        void SetCurrentAccess(Ant::RHI::ResourceAccess access) noexcept override;

        ID3D12Resource* GetResource() const noexcept;
        ComPtr<ID3D12Resource> GetResourceRef() const;
        D3D12_CPU_DESCRIPTOR_HANDLE GetRenderTargetView() const;
        D3D12DepthBuffer& GetOrCreateDepthBuffer(const Ant::RHI::DepthAttachmentDesc& desc);
        DXGI_FORMAT GetFormat() const noexcept;
        std::uint32_t GetWidth() const noexcept;
        std::uint32_t GetHeight() const noexcept;
        bool HasShaderResourceView() const noexcept;
        D3D12_RESOURCE_STATES GetCurrentState() const noexcept;
        void SetCurrentState(D3D12_RESOURCE_STATES state) noexcept;

    private:
        void ValidateDesc() const;
        void CreateResource();
        void CreateRenderTargetView();
        void CreateShaderResourceView();
        void FreeShaderResourceView() noexcept;

        ComPtr<ID3D12Device> m_Device;
        std::shared_ptr<D3D12CommandQueue> m_OwnerQueue;
        D3D12Device* m_DescriptorOwner = nullptr;
        ComPtr<ID3D12Resource> m_Resource;
        ComPtr<ID3D12DescriptorHeap> m_RtvHeap;
        D3D12DepthBuffer m_DepthBuffer;
        Ant::RHI::TextureDesc m_Desc;
        D3D12_CPU_DESCRIPTOR_HANDLE m_SrvCpuDescriptor{};
        D3D12_GPU_DESCRIPTOR_HANDLE m_SrvGpuDescriptor{};
        std::uint32_t m_RtvDescriptorSize = 0;
        DXGI_FORMAT m_Format = DXGI_FORMAT_UNKNOWN;
        D3D12_RESOURCE_STATES m_CurrentState = D3D12_RESOURCE_STATE_COMMON;
        Ant::RHI::ResourceAccess m_CurrentAccess = Ant::RHI::ResourceAccess::Unknown;
        bool m_bHasRenderTargetView = false;
        bool m_bHasShaderResourceView = false;
    };
}
