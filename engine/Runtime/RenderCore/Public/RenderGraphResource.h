#pragma once

#include "RHIDevice.h"

#include <cstdint>
#include <string>

namespace Ant::Render
{
    struct RenderGraphTextureHandle
    {
        std::uint32_t m_Index = 0;

        [[nodiscard]] constexpr bool IsValid() const noexcept { return m_Index != 0; }
        friend constexpr bool operator==(const RenderGraphTextureHandle&, const RenderGraphTextureHandle&) noexcept = default;
    };

    struct RenderGraphSwapChainHandle
    {
        std::uint32_t m_Index = 0;

        [[nodiscard]] constexpr bool IsValid() const noexcept { return m_Index != 0; }
        friend constexpr bool operator==(const RenderGraphSwapChainHandle&, const RenderGraphSwapChainHandle&) noexcept = default;
    };

    struct RenderGraphTextureImportDesc
    {
        std::string m_Name;
        Ant::RHI::IRHITexture* m_Texture = nullptr;
        Ant::RHI::ResourceAccess m_InitialAccess = Ant::RHI::ResourceAccess::Unknown;
        Ant::RHI::ResourceAccess m_FinalAccess = Ant::RHI::ResourceAccess::Unknown;
    };

    struct RenderGraphSwapChainImportDesc
    {
        std::string m_Name;
        Ant::RHI::IRHISwapChain* m_SwapChain = nullptr;
    };
}

