#pragma once

#include "RHIFrame.h"

#include <cstdint>
#include <string>

namespace Ant::RHI
{
    enum class BufferUsage
    {
        Unknown,
        Vertex,
        Index,
        Uniform,
    };

    enum class TextureUsage : std::uint32_t
    {
        None = 0,
        RenderTarget = 1u << 0,
        ShaderResource = 1u << 1,
        DepthStencil = 1u << 2,
    };

    constexpr TextureUsage operator|(TextureUsage lhs, TextureUsage rhs) noexcept
    {
        return static_cast<TextureUsage>(
            static_cast<std::uint32_t>(lhs) | static_cast<std::uint32_t>(rhs));
    }

    constexpr TextureUsage operator&(TextureUsage lhs, TextureUsage rhs) noexcept
    {
        return static_cast<TextureUsage>(
            static_cast<std::uint32_t>(lhs) & static_cast<std::uint32_t>(rhs));
    }

    constexpr TextureUsage& operator|=(TextureUsage& lhs, TextureUsage rhs) noexcept
    {
        lhs = lhs | rhs;
        return lhs;
    }

    constexpr bool HasTextureUsage(TextureUsage value, TextureUsage usage) noexcept
    {
        return (value & usage) == usage;
    }

    struct BufferDesc
    {
        std::uint64_t m_SizeInBytes = 0;
        BufferUsage m_Usage = BufferUsage::Unknown;
        std::string m_DebugName;
    };

    struct BufferInitialData
    {
        const void* m_Data = nullptr;
        std::uint64_t m_SizeInBytes = 0;
    };

    struct TextureDesc
    {
        std::uint32_t m_Width = 1;
        std::uint32_t m_Height = 1;
        Format m_Format = Format::B8G8R8A8Unorm;
        TextureUsage m_Usage = TextureUsage::None;
        ClearColor m_ClearColor;
        std::string m_DebugName;
    };

    struct ShaderResourceViewHandle
    {
        std::uintptr_t m_Value = 0;
    };

    class IRHIResource
    {
    public:
        virtual ~IRHIResource() = default;
    };

    class IRHIBuffer : public IRHIResource
    {
    public:
        ~IRHIBuffer() override = default;
        virtual const BufferDesc& GetDesc() const noexcept = 0;
    };

    class IRHITexture : public IRHIResource
    {
    public:
        ~IRHITexture() override = default;
        virtual const TextureDesc& GetDesc() const noexcept = 0;
        virtual ShaderResourceViewHandle GetShaderResourceView() const noexcept = 0;
    };

    class IRHIFence
    {
    public:
        virtual ~IRHIFence() = default;
        virtual std::uint64_t GetCompletedValue() const = 0;
        virtual void WaitForValue(std::uint64_t value) = 0;
    };
}
