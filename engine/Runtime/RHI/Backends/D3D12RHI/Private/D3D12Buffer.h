#pragma once

#include "D3D12Helpers.h"

#include "RHIResource.h"

#include <memory>

namespace Ant::D3D12
{
    class D3D12CommandQueue;

    class D3D12Buffer final : public Ant::RHI::IRHIBuffer
    {
    public:
        D3D12Buffer(
            ID3D12Device* device,
            std::shared_ptr<D3D12CommandQueue> ownerQueue,
            const Ant::RHI::BufferDesc& desc,
            const Ant::RHI::BufferInitialData* initialData);
        ~D3D12Buffer() override;

        const Ant::RHI::BufferDesc& GetDesc() const noexcept override;
        Ant::RHI::ResourceAccess GetCurrentAccess() const noexcept override;
        void SetCurrentAccess(Ant::RHI::ResourceAccess access) noexcept override;
        Ant::RHI::UploadDependency GetUploadDependency() const noexcept override;
        std::shared_ptr<D3D12ResourceAccessState> GetAccessState() const noexcept;
        const D3D12CommandQueue* GetOwnerQueue() const noexcept;
        ID3D12Resource* GetNativeResource() const noexcept;
        ComPtr<ID3D12Resource> GetNativeResourceRef() const noexcept;

    private:
        Ant::RHI::BufferDesc m_Desc;
        std::shared_ptr<D3D12CommandQueue> m_OwnerQueue;
        ComPtr<ID3D12Resource> m_Resource;
        std::shared_ptr<D3D12ResourceAccessState> m_State = std::make_shared<D3D12ResourceAccessState>();
        std::uint64_t m_UploadFence = 0;
    };
}
