#pragma once

#include "RHIDevice.h"

#include <cstdint>
#include <string>

namespace Ant::Render
{
    class RenderGraphBuilder;

    enum class RenderGraphResourceKind : std::uint8_t
    {
        Texture,
        Buffer,
        SwapChain,
    };

    template <RenderGraphResourceKind Kind>
    class RenderGraphHandle final
    {
    public:
        constexpr RenderGraphHandle() noexcept = default;
        [[nodiscard]] constexpr bool IsValid() const noexcept { return m_Index != 0; }
        friend constexpr bool operator==(RenderGraphHandle, RenderGraphHandle) noexcept = default;

    private:
        friend class RenderGraphBuilder;

        constexpr RenderGraphHandle(std::uint32_t index, std::uint64_t owner, std::uint64_t epoch) noexcept
            : m_Index(index), m_Generation(1), m_Owner(owner), m_Epoch(epoch)
        {
        }

        std::uint32_t m_Index = 0;
        std::uint32_t m_Generation = 0;
        std::uint64_t m_Owner = 0;
        std::uint64_t m_Epoch = 0;
    };

    using RenderGraphTextureHandle = RenderGraphHandle<RenderGraphResourceKind::Texture>;
    using RenderGraphBufferHandle = RenderGraphHandle<RenderGraphResourceKind::Buffer>;
    using RenderGraphSwapChainHandle = RenderGraphHandle<RenderGraphResourceKind::SwapChain>;

    struct RenderGraphTextureImportDesc
    {
        std::string m_Name;
        Ant::RHI::IRHITexture* m_Texture = nullptr;
        Ant::RHI::ResourceAccess m_InitialAccess = Ant::RHI::ResourceAccess::Unknown;
        Ant::RHI::ResourceAccess m_FinalAccess = Ant::RHI::ResourceAccess::Unknown;
        Ant::RHI::UploadDependency m_UploadDependency;
    };

    struct RenderGraphBufferImportDesc
    {
        std::string m_Name;
        Ant::RHI::IRHIBuffer* m_Buffer = nullptr;
        Ant::RHI::ResourceAccess m_InitialAccess = Ant::RHI::ResourceAccess::Unknown;
        Ant::RHI::ResourceAccess m_FinalAccess = Ant::RHI::ResourceAccess::Unknown;
        Ant::RHI::UploadDependency m_UploadDependency;
    };

    struct RenderGraphSwapChainImportDesc
    {
        std::string m_Name;
        Ant::RHI::IRHISwapChain* m_SwapChain = nullptr;
    };
}
