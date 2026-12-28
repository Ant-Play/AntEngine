#pragma once

#include "RHIResource.h"

#include <cstddef>
#include <filesystem>
#include <vector>

namespace Ant::RHI
{
    enum class ShaderStage : std::uint8_t { Vertex, Pixel, Compute };
    enum class ShaderResourceKind : std::uint8_t
    {
        Constants, Sampler, RawBuffer, StructuredBuffer, Texture2D,
        RawBufferUav, StructuredBufferUav, Texture2DUav,
    };

    struct ShaderBytecode
    {
        std::span<const std::byte> m_Bytes;
    };

    struct ReflectedShaderBinding
    {
        std::string m_Name;
        ShaderResourceKind m_Kind;
        ShaderStage m_Stage;
        std::uint32_t m_Register;
        std::uint32_t m_Space;
        std::uint32_t m_ConstantBytes = 0;
    };

    struct ComputePipelineDesc
    {
        ShaderBytecode m_Shader;
        std::string m_DebugName;
    };

    enum class CullMode : std::uint8_t { None, Back, Front };
    enum class VertexElementFormat : std::uint8_t { Float, Float2, Float3, Float4, Uint };

    struct VertexElement
    {
        std::string m_Semantic;
        std::uint32_t m_SemanticIndex = 0;
        VertexElementFormat m_Format = VertexElementFormat::Float3;
        std::uint32_t m_ByteOffset = 0;
    };

    struct GraphicsPipelineDesc
    {
        ShaderBytecode m_VertexShader;
        ShaderBytecode m_PixelShader;
        Format m_ColorFormat = Format::Unknown;
        Format m_DepthFormat = Format::Unknown;
        bool m_bDepthWrite = true;
        CullMode m_CullMode = CullMode::Back;
        std::span<const VertexElement> m_VertexElements;
        std::string m_DebugName;
        bool m_bPremultipliedAlpha = false;
    };

    class IRHIPipeline
    {
    public:
        virtual ~IRHIPipeline() = default;
        [[nodiscard]] virtual bool IsCompute() const noexcept = 0;
        [[nodiscard]] virtual std::span<const ReflectedShaderBinding> GetBindings() const noexcept = 0;
        [[nodiscard]] virtual std::string_view GetDebugName() const noexcept = 0;
    };

    struct ShaderBinding
    {
        std::string_view m_Name;
        IRHIBuffer* m_Buffer = nullptr;
        IRHITexture* m_Texture = nullptr;
        IRHISampler* m_Sampler = nullptr;
        BufferRange m_BufferRange;
        TextureSubresourceRange m_TextureRange;
        std::uint32_t m_StructureStride = 0;
        std::span<const std::byte> m_Constants;
    };

    struct ProgrammableDispatchDesc
    {
        const IRHIPipeline* m_Pipeline = nullptr;
        std::span<const ShaderBinding> m_Bindings;
        std::uint32_t m_GroupCountX = 0;
        std::uint32_t m_GroupCountY = 1;
        std::uint32_t m_GroupCountZ = 1;
    };

    struct ProgrammableDrawDesc
    {
        const IRHIPipeline* m_Pipeline = nullptr;
        std::span<const ShaderBinding> m_Bindings;
        IRHIBuffer* m_VertexBuffer = nullptr;
        IRHIBuffer* m_IndexBuffer = nullptr;
        std::uint32_t m_VertexStrideInBytes = 0;
        std::uint32_t m_VertexCount = 0;
        std::uint32_t m_IndexCount = 0;
        std::uint32_t m_StartIndex = 0;
        std::int32_t m_BaseVertex = 0;
        IRHIBuffer* m_IndirectArguments = nullptr;
        std::uint64_t m_IndirectOffset = 0;
        std::uint32_t m_MaxIndirectCount = 1;
        IRHIBuffer* m_IndirectCountBuffer = nullptr;
        std::uint64_t m_IndirectCountOffset = 0;
    };

    [[nodiscard]] std::vector<ReflectedShaderBinding> ReflectShader(ShaderBytecode shader, ShaderStage stage);
    [[nodiscard]] const ShaderBinding& FindShaderBinding(std::span<const ShaderBinding> bindings, std::string_view name);
    [[nodiscard]] ResourceAccess GetBindingAccess(ShaderResourceKind kind) noexcept;
    void ValidatePipelineDescription(const GraphicsPipelineDesc& desc);
    void ValidateDispatch(const ProgrammableDispatchDesc& desc);
    void ValidateDraw(const ProgrammableDrawDesc& desc);
    void ValidateShaderBindings(const IRHIPipeline& pipeline, std::span<const ShaderBinding> bindings);
}
