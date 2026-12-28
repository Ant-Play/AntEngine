#include "RHIProgrammable.h"

#include <limits>
#include <stdexcept>

namespace Ant::RHI
{
    namespace
    {
        bool IsBufferBinding(ShaderResourceKind kind) noexcept
        {
            return kind == ShaderResourceKind::RawBuffer || kind == ShaderResourceKind::StructuredBuffer ||
                   kind == ShaderResourceKind::RawBufferUav || kind == ShaderResourceKind::StructuredBufferUav;
        }

        bool IsStructuredBinding(ShaderResourceKind kind) noexcept
        {
            return kind == ShaderResourceKind::StructuredBuffer || kind == ShaderResourceKind::StructuredBufferUav;
        }

        void ValidateIndirectRange(const IRHIBuffer& buffer, std::uint64_t offset, std::uint64_t size)
        {
            if (buffer.GetCurrentAccess() != ResourceAccess::IndirectArgument || (offset % 4) != 0 ||
                !GetBufferRangeSize({offset, size}, buffer.GetDesc().m_SizeInBytes))
                throw std::invalid_argument("Invalid indirect arguments buffer state, offset, or size");
        }

    }

    const ShaderBinding& FindShaderBinding(std::span<const ShaderBinding> bindings, std::string_view name)
    {
        const auto found = std::ranges::find(bindings, name, &ShaderBinding::m_Name);
        if (found == bindings.end())
            throw std::invalid_argument("Missing shader binding: " + std::string(name));
        return *found;
    }

    ResourceAccess GetBindingAccess(ShaderResourceKind kind) noexcept
    {
        switch (kind)
        {
        case ShaderResourceKind::RawBufferUav:
        case ShaderResourceKind::StructuredBufferUav:
        case ShaderResourceKind::Texture2DUav: return ResourceAccess::UnorderedAccess;
        case ShaderResourceKind::RawBuffer:
        case ShaderResourceKind::StructuredBuffer:
        case ShaderResourceKind::Texture2D: return ResourceAccess::ShaderResource;
        default: return ResourceAccess::Unknown;
        }
    }

    void ValidateShaderBindings(const IRHIPipeline& pipeline, std::span<const ShaderBinding> bindings)
    {
        const auto reflections = pipeline.GetBindings();
        for (std::size_t i = 0; i < bindings.size(); ++i)
        {
            const auto& binding = bindings[i];
            if (std::ranges::find(bindings.first(i), binding.m_Name, &ShaderBinding::m_Name) != bindings.first(i).end() ||
                std::ranges::find(reflections, binding.m_Name, &ReflectedShaderBinding::m_Name) == reflections.end())
                throw std::invalid_argument("Duplicate or unreflected shader binding: " + std::string(binding.m_Name));
        }
        for (const auto& reflected : reflections)
        {
            const auto& binding = FindShaderBinding(bindings, reflected.m_Name);
            const auto bound = static_cast<int>(binding.m_Buffer != nullptr) + static_cast<int>(binding.m_Texture != nullptr) +
                static_cast<int>(binding.m_Sampler != nullptr) + static_cast<int>(!binding.m_Constants.empty());
            const auto kind = reflected.m_Kind;
            const auto access = GetBindingAccess(kind);
            bool valid = false;
            if (kind == ShaderResourceKind::Constants)
                valid = !binding.m_Constants.empty() && binding.m_Constants.size() <= reflected.m_ConstantBytes;
            else if (kind == ShaderResourceKind::Sampler)
                valid = binding.m_Sampler != nullptr;
            else if (IsBufferBinding(kind) && binding.m_Buffer)
            {
                const auto& desc = binding.m_Buffer->GetDesc();
                const auto size = GetBufferRangeSize(binding.m_BufferRange, desc.m_SizeInBytes);
                const auto stride = IsStructuredBinding(kind) ? binding.m_StructureStride : 4u;
                valid = stride && stride <= 2048 && stride % 4 == 0 && size && size % stride == 0 &&
                    binding.m_BufferRange.m_Offset % (IsStructuredBinding(kind) ? stride : 16u) == 0 &&
                    (IsStructuredBinding(kind) || !binding.m_StructureStride) &&
                    size / stride <= std::numeric_limits<std::uint32_t>::max() &&
                    binding.m_Buffer->GetCurrentAccess() == access && desc.m_Usage == BufferUsage::Storage;
            }
            else if (binding.m_Texture && (kind == ShaderResourceKind::Texture2D || kind == ShaderResourceKind::Texture2DUav))
            {
                const auto& desc = binding.m_Texture->GetDesc();
                const auto count = GetMipRangeCount(binding.m_TextureRange, desc.m_MipLevels);
                const bool uav = kind == ShaderResourceKind::Texture2DUav;
                valid = count && (!uav || count == 1) && HasTextureUsage(desc.m_Usage,
                    uav ? TextureUsage::UnorderedAccess : TextureUsage::ShaderResource);
                for (std::uint32_t mip = 0; valid && mip < count; ++mip)
                    valid = binding.m_Texture->GetMipAccess(binding.m_TextureRange.m_FirstMip + mip) == access;
            }
            if (bound != 1 || !valid)
                throw std::invalid_argument("Shader binding has an incompatible type, view, or access: " + reflected.m_Name);
        }
    }

    void ValidatePipelineDescription(const GraphicsPipelineDesc& desc)
    {
        if (desc.m_VertexShader.m_Bytes.empty() ||
            (desc.m_ColorFormat != Format::Unknown && (GetFormatInfo(desc.m_ColorFormat).m_bIsDepthStencil ||
                desc.m_PixelShader.m_Bytes.empty())) ||
            (desc.m_DepthFormat != Format::Unknown && !GetFormatInfo(desc.m_DepthFormat).m_bIsDepthStencil) ||
            (desc.m_ColorFormat == Format::Unknown && desc.m_DepthFormat == Format::Unknown) ||
            desc.m_VertexElements.size() > 32)
            throw std::invalid_argument("Invalid programmable graphics pipeline attachment or input layout");
        for (const auto& element : desc.m_VertexElements)
            if (element.m_Semantic.empty() || element.m_ByteOffset >= 2048)
                throw std::invalid_argument("Invalid programmable vertex element");
    }

    void ValidateDispatch(const ProgrammableDispatchDesc& desc)
    {
        const auto valid = [](std::uint32_t count) { return count > 0 && count <= MaxComputeGroupsPerDimension; };
        if (!desc.m_Pipeline || !desc.m_Pipeline->IsCompute() || !valid(desc.m_GroupCountX) ||
            !valid(desc.m_GroupCountY) || !valid(desc.m_GroupCountZ))
            throw std::invalid_argument("Programmable dispatch requires a compute pipeline and valid group counts");
        ValidateShaderBindings(*desc.m_Pipeline, desc.m_Bindings);
    }

    void ValidateDraw(const ProgrammableDrawDesc& desc)
    {
        if (!desc.m_Pipeline || desc.m_Pipeline->IsCompute() || (!desc.m_IndirectArguments &&
            (desc.m_IndirectCountBuffer || (desc.m_IndexBuffer ? !desc.m_IndexCount : !desc.m_VertexCount))))
            throw std::invalid_argument("Programmable draw requires a raster pipeline and draw arguments");
        if (desc.m_VertexBuffer && (!desc.m_VertexStrideInBytes || desc.m_VertexStrideInBytes > 2048 ||
            desc.m_VertexBuffer->GetCurrentAccess() != ResourceAccess::VertexOrIndexBuffer ||
            desc.m_VertexBuffer->GetDesc().m_Usage != BufferUsage::Vertex ||
            desc.m_VertexBuffer->GetDesc().m_SizeInBytes > std::numeric_limits<std::uint32_t>::max() ||
            (!desc.m_IndexBuffer && !desc.m_IndirectArguments &&
             static_cast<std::uint64_t>(desc.m_VertexCount) * desc.m_VertexStrideInBytes >
                desc.m_VertexBuffer->GetDesc().m_SizeInBytes)))
            throw std::invalid_argument("Invalid programmable vertex buffer or stride");
        if (desc.m_IndexBuffer && (desc.m_IndexBuffer->GetCurrentAccess() != ResourceAccess::VertexOrIndexBuffer ||
            desc.m_IndexBuffer->GetDesc().m_Usage != BufferUsage::Index ||
            desc.m_IndexBuffer->GetDesc().m_SizeInBytes > std::numeric_limits<std::uint32_t>::max() ||
            (!desc.m_IndirectArguments && (static_cast<std::uint64_t>(desc.m_StartIndex) + desc.m_IndexCount) * 4 >
             desc.m_IndexBuffer->GetDesc().m_SizeInBytes)))
            throw std::invalid_argument("Invalid programmable index buffer or range");
        if (desc.m_IndirectArguments)
        {
            if (!desc.m_MaxIndirectCount)
                throw std::invalid_argument("Indirect draw count must be positive");
            const std::uint64_t stride = desc.m_IndexBuffer ? 20u : 16u;
            ValidateIndirectRange(*desc.m_IndirectArguments, desc.m_IndirectOffset, stride * desc.m_MaxIndirectCount);
            if (desc.m_IndirectCountBuffer)
                ValidateIndirectRange(*desc.m_IndirectCountBuffer, desc.m_IndirectCountOffset, 4);
        }
        ValidateShaderBindings(*desc.m_Pipeline, desc.m_Bindings);
    }
}
