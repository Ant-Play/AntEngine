#pragma once

#include <Ant/RHI/RHIDevice.h>

#include <memory>

namespace Ant::D3D12
{
    class IFirstLightD3D12Device
    {
    public:
        virtual ~IFirstLightD3D12Device() = default;
        virtual void DrawFirstLightTriangle(
            Ant::RHI::IRHICommandList& commandList,
            Ant::RHI::IRHISwapChain& swapChain) = 0;
    };

    std::unique_ptr<Ant::RHI::IRHIDevice> CreateD3D12Device(
        const Ant::RHI::DeviceDesc& desc);

    inline IFirstLightD3D12Device* GetFirstLightD3D12Device(
        Ant::RHI::IRHIDevice& device) noexcept
    {
        return dynamic_cast<IFirstLightD3D12Device*>(&device);
    }
}
