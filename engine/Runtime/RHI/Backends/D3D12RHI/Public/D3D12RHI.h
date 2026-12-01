#pragma once

#include "RHIDevice.h"

#include <cstdint>
#include <string_view>
#include <vector>

namespace Ant::D3D12
{
    struct D3D12TextureReadback
    {
        std::vector<std::uint8_t> m_Pixels;
        std::uint32_t m_RowPitchInBytes = 0;
        std::uint32_t m_Width = 0, m_Height = 0;
    };

    class IImGuiD3D12Bridge
    {
    public:
        virtual ~IImGuiD3D12Bridge() = default;
        [[nodiscard]] virtual bool InitializeImGui(
            void* nativeWindowHandle,
            Ant::RHI::IRHISwapChain& swapChain,
            std::string_view debugUIIniFilename) = 0;
        virtual void BeginImGuiFrame() = 0;
        virtual void EndImGuiFrame() = 0;
        [[nodiscard]] virtual bool DrawImGuiImage(
            const Ant::RHI::IRHIShaderResourceView& view,
            float width,
            float height) = 0;
        virtual void RenderImGui(Ant::RHI::IRHICommandList& commandList) = 0;
        [[nodiscard]] virtual bool ProcessImGuiWindowMessage(
            void* nativeWindowHandle,
            std::uint32_t message,
            std::uintptr_t wParam,
            std::intptr_t lParam,
            std::intptr_t& outResult) = 0;
        virtual void ShutdownImGui() = 0;
    };

    Ant::UniquePtr<Ant::RHI::IRHIDevice> CreateD3D12Device(
        const Ant::RHI::DeviceDesc& desc);
    [[nodiscard]] D3D12TextureReadback ReadbackTexturePixels(
        Ant::RHI::IRHITexture& texture);
    [[nodiscard]] D3D12TextureReadback ReadbackBackBufferPixels(Ant::RHI::IRHISwapChain& swapChain);
    void RegisterD3D12Backend();

    inline IImGuiD3D12Bridge* GetImGuiD3D12Bridge(
        Ant::RHI::IRHIDevice& device) noexcept
    {
        return dynamic_cast<IImGuiD3D12Bridge*>(&device);
    }
}
