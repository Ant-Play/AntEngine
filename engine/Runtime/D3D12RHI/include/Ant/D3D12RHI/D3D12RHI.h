#pragma once

#include <Ant/RHI/RHIDevice.h>

#include <cstdint>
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

    class IImGuiD3D12Bridge
    {
    public:
        virtual ~IImGuiD3D12Bridge() = default;
        [[nodiscard]] virtual bool InitializeImGui(
            void* nativeWindowHandle,
            Ant::RHI::IRHISwapChain& swapChain) = 0;
        virtual void BeginImGuiFrame() = 0;
        virtual void RenderImGui(Ant::RHI::IRHICommandList& commandList) = 0;
        [[nodiscard]] virtual bool ProcessImGuiWindowMessage(
            void* nativeWindowHandle,
            std::uint32_t message,
            std::uintptr_t wParam,
            std::intptr_t lParam,
            std::intptr_t& outResult) = 0;
        virtual void ShutdownImGui() = 0;
    };

    std::unique_ptr<Ant::RHI::IRHIDevice> CreateD3D12Device(
        const Ant::RHI::DeviceDesc& desc);

    inline IFirstLightD3D12Device* GetFirstLightD3D12Device(
        Ant::RHI::IRHIDevice& device) noexcept
    {
        return dynamic_cast<IFirstLightD3D12Device*>(&device);
    }

    inline IImGuiD3D12Bridge* GetImGuiD3D12Bridge(
        Ant::RHI::IRHIDevice& device) noexcept
    {
        return dynamic_cast<IImGuiD3D12Bridge*>(&device);
    }
}
