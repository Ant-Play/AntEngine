#pragma once

#include <Ant/RHI/RHIDevice.h>

#include <memory>

namespace Ant::D3D12
{
    std::unique_ptr<Ant::RHI::IRHIDevice> CreateD3D12Device(
        const Ant::RHI::DeviceDesc& desc);
}
