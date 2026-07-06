#pragma once

#include "RHIFrame.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace Ant::RHI
{
    enum class RHIResourceType
    {
        Unknown,
        Buffer,
        Texture,
    };

    enum class ResourceAccess
    {
        Unknown,
        Present,
        RenderTarget,
        DepthWrite,
        ShaderResource,
        VertexOrIndexBuffer,
        CopySource,
        CopyDest,
    };

    class IRHIResource;

    struct ResourceTransitionDesc
    {
        IRHIResource* m_Resource = nullptr;
        ResourceAccess m_Before = ResourceAccess::Unknown;
        ResourceAccess m_After = ResourceAccess::Unknown;
    };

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

    constexpr ResourceAccess GetDefaultBufferAccess(BufferUsage usage) noexcept
    {
        switch (usage)
        {
        case BufferUsage::Vertex:
        case BufferUsage::Index:
            return ResourceAccess::VertexOrIndexBuffer;
        case BufferUsage::Uniform:
            return ResourceAccess::ShaderResource;
        default:
            return ResourceAccess::Unknown;
        }
    }

    class IRHIResource
    {
    public:
        virtual ~IRHIResource() = default;
        virtual RHIResourceType GetResourceType() const noexcept = 0;
        virtual std::string_view GetDebugName() const noexcept = 0;
        virtual ResourceAccess GetCurrentAccess() const noexcept = 0;
        virtual void SetCurrentAccess(ResourceAccess access) noexcept = 0;
    };

    class IRHIBuffer : public IRHIResource
    {
    public:
        ~IRHIBuffer() override = default;
        RHIResourceType GetResourceType() const noexcept override { return RHIResourceType::Buffer; }
        std::string_view GetDebugName() const noexcept override { return GetDesc().m_DebugName; }
        ResourceAccess GetCurrentAccess() const noexcept override
        {
            return GetDefaultBufferAccess(GetDesc().m_Usage);
        }
        void SetCurrentAccess(ResourceAccess) noexcept override {}

        virtual const BufferDesc& GetDesc() const noexcept = 0;
    };

    class IRHITexture : public IRHIResource
    {
    public:
        ~IRHITexture() override = default;
        RHIResourceType GetResourceType() const noexcept override { return RHIResourceType::Texture; }
        std::string_view GetDebugName() const noexcept override { return GetDesc().m_DebugName; }
        ResourceAccess GetCurrentAccess() const noexcept override { return ResourceAccess::Unknown; }
        void SetCurrentAccess(ResourceAccess) noexcept override {}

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
