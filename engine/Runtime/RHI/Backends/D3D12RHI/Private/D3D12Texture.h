#pragma once

#include "D3D12DepthBuffer.h"
#include "D3D12Helpers.h"
#include "D3D12RHI.h"
#include "D3D12ShaderVisibleDescriptorAllocator.h"

#include "RHIResource.h"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace Ant::D3D12
{
    [[nodiscard]] D3D12_RESOURCE_DESC DescribeTexture(const RHI::TextureDesc& desc) noexcept;
    D3D12TextureReadback ReadbackColorResource(ID3D12Device* device, ID3D12CommandQueue* queue,
        ID3D12Resource* sourceResource, D3D12_RESOURCE_STATES originalState, std::uint32_t mip = 0);

    class D3D12CommandQueue;
    class D3D12Device;
    class D3D12Texture;

    [[nodiscard]] Ant::UniquePtr<RHI::IRHIStreamedTextureUpload> BeginD3D12StreamedTextureUpload(
        ID3D12Device* device, std::shared_ptr<D3D12CommandQueue> ownerQueue, D3D12Device& descriptorOwner,
        const RHI::TextureDesc& desc, const RHI::TextureInitialData& initialData);

    class D3D12ShaderVisibleDescriptorLease final
    {
    public:
        D3D12ShaderVisibleDescriptorLease(
            std::shared_ptr<D3D12ShaderVisibleDescriptorAllocator> owner,
            D3D12ShaderVisibleDescriptor descriptor);
        ~D3D12ShaderVisibleDescriptorLease();

        D3D12ShaderVisibleDescriptorLease(const D3D12ShaderVisibleDescriptorLease&) = delete;
        D3D12ShaderVisibleDescriptorLease& operator=(const D3D12ShaderVisibleDescriptorLease&) = delete;
        D3D12ShaderVisibleDescriptorLease(D3D12ShaderVisibleDescriptorLease&&) = delete;
        D3D12ShaderVisibleDescriptorLease& operator=(D3D12ShaderVisibleDescriptorLease&&) = delete;

        D3D12ShaderVisibleDescriptor GetDescriptor() const noexcept;

    private:
        std::shared_ptr<D3D12ShaderVisibleDescriptorAllocator> m_Owner;
        D3D12ShaderVisibleDescriptor m_Descriptor{};
    };

    class D3D12Sampler final : public Ant::RHI::IRHISampler
    {
    public:
        explicit D3D12Sampler(Ant::RHI::SamplerDesc desc);

        const Ant::RHI::SamplerDesc& GetDesc() const noexcept override;

    private:
        Ant::RHI::SamplerDesc m_Desc;
    };

    class D3D12ShaderResourceView final : public Ant::RHI::IRHIShaderResourceView
    {
    public:
        D3D12ShaderResourceView(
            const D3D12Texture& texture,
            std::shared_ptr<D3D12ShaderVisibleDescriptorLease> descriptor,
            D3D12_SHADER_RESOURCE_VIEW_DESC nativeDesc,
            std::string debugName);

        const Ant::RHI::IRHITexture& GetTexture() const noexcept override;
        std::string_view GetDebugName() const noexcept override;
        D3D12_CPU_DESCRIPTOR_HANDLE GetCpuDescriptor() const noexcept;
        void WriteDescriptor(
            ID3D12Device* device,
            D3D12_CPU_DESCRIPTOR_HANDLE destination) const;

    private:
        const D3D12Texture& m_Texture;
        std::shared_ptr<D3D12ShaderVisibleDescriptorLease> m_Descriptor;
        D3D12_SHADER_RESOURCE_VIEW_DESC m_NativeDesc{};
        std::string m_DebugName;
    };

    class D3D12Texture final : public Ant::RHI::IRHITexture
    {
    public:
        D3D12Texture(
            ID3D12Device* device,
            std::shared_ptr<D3D12CommandQueue> ownerQueue,
            D3D12Device& descriptorOwner,
            const Ant::RHI::TextureDesc& desc,
            const Ant::RHI::TextureInitialData* initialData = nullptr,
            D3D12TransientPlacement placement = {},
            bool deferredInitialUpload = false);
        ~D3D12Texture() override;

        D3D12Texture(const D3D12Texture&) = delete;
        D3D12Texture& operator=(const D3D12Texture&) = delete;
        D3D12Texture(D3D12Texture&&) = delete;
        D3D12Texture& operator=(D3D12Texture&&) = delete;

        const Ant::RHI::TextureDesc& GetDesc() const noexcept override;
        const Ant::RHI::IRHIShaderResourceView* GetDefaultShaderResourceView() const noexcept override;
        Ant::RHI::ResourceAccess GetCurrentAccess() const noexcept override;
        void SetCurrentAccess(Ant::RHI::ResourceAccess access) noexcept override;
        Ant::RHI::ResourceAccess GetMipAccess(std::uint32_t mip) const noexcept override;

        ID3D12Resource* GetResource() const noexcept;
        const D3D12TransientPlacement& GetPlacement() const noexcept { return m_Placement; }
        std::shared_ptr<D3D12ResourceAccessState> GetAccessState() const noexcept;
        std::shared_ptr<D3D12ResourceAccessState> GetMipAccessState(std::uint32_t mip) const noexcept;
        const D3D12CommandQueue* GetOwnerQueue() const noexcept;
        ComPtr<ID3D12Resource> GetResourceRef() const;
        D3D12_CPU_DESCRIPTOR_HANDLE GetRenderTargetView() const;
        D3D12_CPU_DESCRIPTOR_HANDLE GetDepthStencilView() const;
        ID3D12DescriptorHeap* GetAttachmentDescriptorHeap() const noexcept;
        Ant::RHI::UploadDependency GetUploadDependency() const noexcept override;
        D3D12DepthBuffer& GetOrCreateDepthBuffer(const Ant::RHI::DepthAttachmentDesc& desc);
        DXGI_FORMAT GetFormat() const noexcept;
        std::uint32_t GetWidth() const noexcept;
        std::uint32_t GetHeight() const noexcept;
        bool HasShaderResourceView() const noexcept;
        D3D12_RESOURCE_STATES GetCurrentState() const noexcept;
        void SetCurrentState(D3D12_RESOURCE_STATES state) noexcept;
        D3D12TextureReadback ReadbackPixels(std::uint32_t mip = 0);

    private:
        void ValidateDesc() const;
        void ValidateInitialData(const Ant::RHI::TextureInitialData* initialData) const;
        void CreateResource(bool bNeedsInitialUpload, bool deferredInitialUpload);
        void UploadInitialData(const Ant::RHI::TextureInitialData& initialData);
        void MarkInitialUploadSubmitted(std::uint64_t fence) noexcept;
        friend class D3D12StreamedTextureUpload;
        void CreateRenderTargetView();
        void CreateDepthStencilView();
        void CreateShaderResourceView();
        void FreeShaderResourceView() noexcept;

        ComPtr<ID3D12Device> m_Device;
        std::shared_ptr<D3D12CommandQueue> m_OwnerQueue;
        D3D12Device* m_DescriptorOwner = nullptr;
        D3D12TransientPlacement m_Placement;
        ComPtr<ID3D12Resource> m_Resource;
        ComPtr<ID3D12DescriptorHeap> m_RtvHeap;
        ComPtr<ID3D12DescriptorHeap> m_DsvHeap;
        D3D12DepthBuffer m_DepthBuffer;
        Ant::RHI::TextureDesc m_Desc;
        std::unique_ptr<D3D12ShaderResourceView> m_DefaultShaderResourceView;
        std::uint32_t m_RtvDescriptorSize = 0;
        DXGI_FORMAT m_Format = DXGI_FORMAT_UNKNOWN;
        std::shared_ptr<D3D12ResourceAccessState> m_State = std::make_shared<D3D12ResourceAccessState>();
        std::vector<std::shared_ptr<D3D12ResourceAccessState>> m_AdditionalMipStates;
        std::uint64_t m_UploadFence = 0;
        bool m_bHasRenderTargetView = false;
    };
}
