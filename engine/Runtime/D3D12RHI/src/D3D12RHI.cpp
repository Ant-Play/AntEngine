#include <Ant/D3D12RHI/D3D12RHI.h>

#include "D3D12Device.h"

namespace Ant::D3D12
{
    std::unique_ptr<Ant::RHI::IRHIDevice> CreateD3D12Device(
        const Ant::RHI::DeviceDesc& desc)
    {
        return std::make_unique<D3D12Device>(desc);
    }
}
