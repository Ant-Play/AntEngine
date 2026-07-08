#include "D3D12RHI.h"

#include "D3D12Device.h"
#include "RHIBackend.h"

namespace Ant::D3D12
{
    Ant::UniquePtr<Ant::RHI::IRHIDevice> CreateD3D12Device(
        const Ant::RHI::DeviceDesc& desc)
    {
        return Ant::MakeUnique<D3D12Device>(desc);
    }

    void RegisterD3D12Backend()
    {
        Ant::RHI::RegisterBackend(Ant::RHI::RHIBackendType::D3D12, &CreateD3D12Device);
    }
}
