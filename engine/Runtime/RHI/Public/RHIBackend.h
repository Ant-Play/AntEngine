#pragma once

#include "RHIDevice.h"

#include <memory>

namespace Ant::RHI
{
    using RHIDeviceFactory = std::unique_ptr<IRHIDevice> (*)(const DeviceDesc& desc);

    void RegisterBackend(RHIBackendType backend, RHIDeviceFactory factory);
    bool IsBackendRegistered(RHIBackendType backend) noexcept;
    const char* GetBackendName(RHIBackendType backend) noexcept;
    RHIBackendType ResolveBackendType(RHIBackendType requestedBackend);
    std::unique_ptr<IRHIDevice> CreateDevice(const DeviceDesc& desc);
}
