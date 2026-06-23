#pragma once

#include "D3D12Helpers.h"

#include "RHIResource.h"

namespace Ant::D3D12
{
    class D3D12Buffer final : public Ant::RHI::IRHIBuffer
    {
    public:
        D3D12Buffer(
            ID3D12Device* device,
            const Ant::RHI::BufferDesc& desc,
            const Ant::RHI::BufferInitialData* initialData);
        ~D3D12Buffer() override = default;

        const Ant::RHI::BufferDesc& GetDesc() const noexcept override;
        ID3D12Resource* GetNativeResource() const noexcept;

    private:
        Ant::RHI::BufferDesc m_Desc;
        ComPtr<ID3D12Resource> m_Resource;
    };
}
