#pragma once

#include "RHIDevice.h"

namespace Ant::RHI
{
    using RHIDeviceFactory = Ant::UniquePtr<IRHIDevice> (*)(const DeviceDesc& desc);

    void RegisterBackend(RHIBackendType backend, RHIDeviceFactory factory);
    bool IsBackendRegistered(RHIBackendType backend) noexcept;
    const char* GetBackendName(RHIBackendType backend) noexcept;
    RHIBackendType ResolveBackendType(RHIBackendType requestedBackend);
    Ant::UniquePtr<IRHIDevice> CreateDevice(const DeviceDesc& desc);
}
