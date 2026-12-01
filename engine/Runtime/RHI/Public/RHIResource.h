#pragma once

#include "RHIFrame.h"

#include <array>
#include <algorithm>
#include <bit>
#include <cstdint>
#include <span>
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
        UnorderedAccess,
    };

    class IRHICommandQueue;
    class IRHIResource;

    struct UploadDependency
    {
        const IRHICommandQueue* m_Queue = nullptr;
        std::uint64_t m_FenceValue = 0;

        friend constexpr bool operator==(UploadDependency, UploadDependency) noexcept = default;
    };
    class IRHITexture;
    class IRHISampler;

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
        Copy,
        Storage,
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

    enum class ComputePipeline
    {
        FillUint32,
    };

    inline constexpr std::uint32_t MaxComputeGroupsPerDimension = 65535;
    inline constexpr std::uint32_t FillUint32ThreadGroupSize = 64;
    inline constexpr std::uint32_t MaxFillUint32DispatchElements =
        MaxComputeGroupsPerDimension * FillUint32ThreadGroupSize;

    // FillUint32 uses u0 and a uint4 at b0 in value, element offset, count, reserved order.
    using FillUint32Constants = std::array<std::uint32_t, 4>;

    struct ComputeDispatchDesc
    {
        ComputePipeline m_Pipeline = ComputePipeline::FillUint32;
        IRHIBuffer* m_StorageBuffer = nullptr;
        FillUint32Constants m_Constants{};
        std::uint32_t m_GroupCountX = 0;
        std::uint32_t m_GroupCountY = 1;
        std::uint32_t m_GroupCountZ = 1;
    };

    [[nodiscard]] constexpr std::uint32_t GetFillUint32GroupCount(std::uint32_t elementCount) noexcept
    {
        return elementCount / FillUint32ThreadGroupSize +
            static_cast<std::uint32_t>(elementCount % FillUint32ThreadGroupSize != 0);
    }

    [[nodiscard]] inline ComputeDispatchDesc MakeFillUint32Dispatch(
        IRHIBuffer& buffer, std::uint32_t value, std::uint32_t elementCount, std::uint32_t elementOffset) noexcept
    {
        return ComputeDispatchDesc{
            .m_StorageBuffer = &buffer,
            .m_Constants = {value, elementOffset, elementCount, 0},
            .m_GroupCountX = GetFillUint32GroupCount(elementCount),
        };
    }

    [[nodiscard]] constexpr bool IsFillUint32RangeValid(
        const BufferDesc& buffer, std::uint32_t elementOffset, std::uint32_t elementCount) noexcept
    {
        const auto end = static_cast<std::uint64_t>(elementOffset) + elementCount;
        return buffer.m_Usage == BufferUsage::Storage && elementCount != 0 &&
            elementCount <= MaxFillUint32DispatchElements &&
            end <= (std::uint64_t{1} << 30) && end * sizeof(std::uint32_t) <= buffer.m_SizeInBytes;
    }

    struct BufferInitialData
    {
        const void* m_Data = nullptr;
        std::uint64_t m_SizeInBytes = 0;
    };

    struct TextureSubresourceData
    {
        const void* m_Data = nullptr;
        std::uint64_t m_SizeInBytes = 0;
        std::uint32_t m_RowPitchInBytes = 0;
    };

    struct TextureInitialData
    {
        const void* m_Data = nullptr;
        std::uint64_t m_SizeInBytes = 0;
        std::uint32_t m_RowPitchInBytes = 0;
        // If supplied, entries are ordered by mip level, starting at the largest.
        std::span<const TextureSubresourceData> m_Subresources;

        [[nodiscard]] TextureSubresourceData GetMip(std::uint32_t mip) const noexcept
        {
            return m_Subresources.empty()
                ? TextureSubresourceData{m_Data, m_SizeInBytes, m_RowPitchInBytes}
                : m_Subresources[mip];
        }
    };

    struct TextureDesc
    {
        std::uint32_t m_Width = 1;
        std::uint32_t m_Height = 1;
        Format m_Format = Format::B8G8R8A8Unorm;
        TextureUsage m_Usage = TextureUsage::None;
        ClearColor m_ClearColor;
        std::string m_DebugName;
        std::uint32_t m_MipLevels = 1;
    };

    [[nodiscard]] inline bool IsTextureMipCountValid(const TextureDesc& desc) noexcept
    {
        const auto maxDimension = std::max(desc.m_Width, desc.m_Height);
        const auto maxMipLevels = static_cast<std::uint32_t>(std::bit_width(maxDimension));
        return desc.m_MipLevels != 0 && desc.m_MipLevels <= maxMipLevels &&
               (desc.m_MipLevels == 1 ||
                (!HasTextureUsage(desc.m_Usage, TextureUsage::DepthStencil) &&
                 !HasTextureUsage(desc.m_Usage, TextureUsage::RenderTarget)));
    }

    [[nodiscard]] inline bool IsTextureInitialDataValid(
        const TextureDesc& desc, const TextureInitialData& data) noexcept
    {
        const auto format = GetFormatInfo(desc.m_Format);
        const auto sourceCount = data.m_Subresources.empty() ? 1 : data.m_Subresources.size();
        if (!IsTextureMipCountValid(desc) || !format.m_BytesPerPixel ||
            format.m_bIsDepthStencil || sourceCount != desc.m_MipLevels)
            return false;
        for (std::uint32_t mip = 0; mip < desc.m_MipLevels; ++mip)
        {
            const auto source = data.GetMip(mip);
            const auto width = std::max(1u, desc.m_Width >> mip);
            const auto height = std::max(1u, desc.m_Height >> mip);
            if (!source.m_Data ||
                source.m_RowPitchInBytes < static_cast<std::uint64_t>(width) * format.m_BytesPerPixel ||
                source.m_SizeInBytes < static_cast<std::uint64_t>(height) * source.m_RowPitchInBytes)
                return false;
        }
        return true;
    }
    enum class SamplerFilter
    {
        Point,
        Linear,
    };

    enum class SamplerAddressMode
    {
        Clamp,
        Wrap,
    };

    struct SamplerDesc
    {
        SamplerFilter m_Filter = SamplerFilter::Linear;
        SamplerAddressMode m_AddressU = SamplerAddressMode::Wrap;
        SamplerAddressMode m_AddressV = SamplerAddressMode::Wrap;
        std::string m_DebugName;
    };

    enum class MaterialBindingFlags : std::uint32_t
    {
        None = 0,
        HasAlbedoTexture = 1u << 0,
        HasNormalTexture = 1u << 1,
        HasOrmTexture = 1u << 2,
        AnyMaterialTextures = HasAlbedoTexture | HasNormalTexture | HasOrmTexture,
    };

    constexpr MaterialBindingFlags operator|(
        MaterialBindingFlags lhs,
        MaterialBindingFlags rhs) noexcept
    {
        return static_cast<MaterialBindingFlags>(
            static_cast<std::uint32_t>(lhs) | static_cast<std::uint32_t>(rhs));
    }

    constexpr MaterialBindingFlags operator&(
        MaterialBindingFlags lhs,
        MaterialBindingFlags rhs) noexcept
    {
        return static_cast<MaterialBindingFlags>(
            static_cast<std::uint32_t>(lhs) & static_cast<std::uint32_t>(rhs));
    }

    constexpr bool HasMaterialBindingFlag(
        MaterialBindingFlags value,
        MaterialBindingFlags flag) noexcept
    {
        return (value & flag) == flag;
    }

    class IRHIShaderResourceView
    {
    public:
        virtual ~IRHIShaderResourceView() = default;
        virtual const IRHITexture& GetTexture() const noexcept = 0;
        virtual std::string_view GetDebugName() const noexcept = 0;
    };

    struct SampledTextureBinding
    {
        const IRHIShaderResourceView* m_View = nullptr;
        IRHISampler* m_Sampler = nullptr;
    };

    struct MaterialBinding
    {
        SampledTextureBinding m_BaseColor;
        SampledTextureBinding m_Normal;
        SampledTextureBinding m_Orm;
        MaterialBindingFlags m_Flags = MaterialBindingFlags::None;
        float m_Metallic = 0.0f;
        float m_Roughness = 0.5f;
        float m_NormalScale = 1.0f;
        float m_Emissive[3] = {};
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
        virtual UploadDependency GetUploadDependency() const noexcept { return {}; }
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

    [[nodiscard]] inline bool IsComputeDispatchValid(const ComputeDispatchDesc& desc) noexcept
    {
        return desc.m_Pipeline == ComputePipeline::FillUint32 &&
            desc.m_StorageBuffer != nullptr &&
            desc.m_StorageBuffer->GetCurrentAccess() == ResourceAccess::UnorderedAccess &&
            desc.m_Constants[3] == 0 &&
            IsFillUint32RangeValid(desc.m_StorageBuffer->GetDesc(), desc.m_Constants[1], desc.m_Constants[2]) &&
            desc.m_GroupCountX >= GetFillUint32GroupCount(desc.m_Constants[2]) &&
            desc.m_GroupCountX <= MaxComputeGroupsPerDimension &&
            desc.m_GroupCountY == 1 && desc.m_GroupCountZ == 1;
    }

    class IRHITexture : public IRHIResource
    {
    public:
        ~IRHITexture() override = default;
        RHIResourceType GetResourceType() const noexcept override { return RHIResourceType::Texture; }
        std::string_view GetDebugName() const noexcept override { return GetDesc().m_DebugName; }
        ResourceAccess GetCurrentAccess() const noexcept override { return ResourceAccess::Unknown; }
        void SetCurrentAccess(ResourceAccess) noexcept override {}

        virtual const TextureDesc& GetDesc() const noexcept = 0;
        virtual const IRHIShaderResourceView* GetDefaultShaderResourceView() const noexcept = 0;
    };

    class IRHISampler
    {
    public:
        virtual ~IRHISampler() = default;
        virtual const SamplerDesc& GetDesc() const noexcept = 0;
    };

    class IRHIFence
    {
    public:
        virtual ~IRHIFence() = default;
        virtual std::uint64_t GetCompletedValue() const = 0;
        virtual void WaitForValue(std::uint64_t value) = 0;
    };
}
