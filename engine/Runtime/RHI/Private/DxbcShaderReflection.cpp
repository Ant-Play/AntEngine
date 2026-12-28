#include "RHIProgrammable.h"

#include <stdexcept>

namespace Ant::RHI
{
    namespace
    {
        using Bytes = std::span<const std::byte>;

        constexpr std::uint32_t FourCC(char a, char b, char c, char d) noexcept
        {
            return static_cast<std::uint32_t>(a) | (static_cast<std::uint32_t>(b) << 8) |
                (static_cast<std::uint32_t>(c) << 16) | (static_cast<std::uint32_t>(d) << 24);
        }

        Bytes ReadBytes(Bytes bytes, std::size_t offset, std::size_t size)
        {
            if (offset > bytes.size() || size > bytes.size() - offset)
                throw std::invalid_argument("DXBC reflection data is truncated or has an invalid offset");
            return bytes.subspan(offset, size);
        }

        std::uint32_t Word(Bytes bytes, std::size_t offset)
        {
            const auto word = ReadBytes(bytes, offset, 4);
            return std::to_integer<std::uint32_t>(word[0]) | (std::to_integer<std::uint32_t>(word[1]) << 8) |
                (std::to_integer<std::uint32_t>(word[2]) << 16) | (std::to_integer<std::uint32_t>(word[3]) << 24);
        }

        std::string_view ReadName(Bytes section, std::size_t offset)
        {
            if (offset >= section.size()) throw std::invalid_argument("DXBC reflection name lies outside RDEF");
            const auto tail = section.subspan(offset);
            const auto terminator = std::ranges::find(tail, std::byte{});
            if (terminator == tail.end() || terminator == tail.begin())
                throw std::invalid_argument("DXBC reflection name is empty or unterminated");
            return {reinterpret_cast<const char*>(tail.data()), static_cast<std::size_t>(terminator - tail.begin())};
        }

        void ValidateTable(Bytes bytes, std::size_t offset, std::size_t entrySize, std::uint32_t count,
            std::size_t minimumOffset)
        {
            if (count && (offset < minimumOffset || offset > bytes.size() || count > (bytes.size() - offset) / entrySize))
                throw std::invalid_argument("DXBC reflection table exceeds its section");
        }

        struct ReflectionChunks
        {
            Bytes m_Code;
            Bytes m_Resources;
        };

        ReflectionChunks ReadChunks(Bytes program)
        {
            constexpr std::size_t HeaderSize = 32;
            if (program.size() < HeaderSize || Word(program, 0) != FourCC('D', 'X', 'B', 'C') ||
                Word(program, 24) != program.size())
                throw std::invalid_argument("Shader is not a complete DXBC container");
            const auto count = Word(program, 28);
            ValidateTable(program, HeaderSize, 4, count, HeaderSize);
            const auto firstChunk = HeaderSize + static_cast<std::size_t>(count) * 4;
            ReflectionChunks result;
            for (std::size_t i = 0; i < count; ++i)
            {
                const auto offset = static_cast<std::size_t>(Word(program, HeaderSize + 4 * i));
                if (offset < firstChunk || offset % 4)
                    throw std::invalid_argument("DXBC contains a misaligned or overlapping chunk header");
                const auto chunkHeader = ReadBytes(program, offset, 8);
                const auto type = Word(chunkHeader, 0);
                const auto payload = ReadBytes(program, offset + 8, Word(chunkHeader, 4));
                if (type == FourCC('R', 'D', 'E', 'F'))
                {
                    if (!result.m_Resources.empty() || payload.empty())
                        throw std::invalid_argument("DXBC has an empty or duplicate RDEF chunk");
                    result.m_Resources = payload;
                }
                else if (type == FourCC('S', 'H', 'D', 'R') || type == FourCC('S', 'H', 'E', 'X'))
                {
                    if (!result.m_Code.empty() || payload.empty())
                        throw std::invalid_argument("DXBC has an empty or duplicate tokenized shader chunk");
                    result.m_Code = payload;
                }
            }
            if (result.m_Code.empty() || result.m_Resources.empty())
                throw std::invalid_argument("Programmable shaders require Shader Model 5 DXBC containing RDEF reflection");
            return result;
        }

        ShaderResourceKind ReadKind(Bytes binding, std::string_view name)
        {
            // RDEF uses D3D_SHADER_INPUT_TYPE, D3D_SRV_DIMENSION and D3D_SHADER_INPUT_FLAGS values.
            constexpr std::uint32_t Texture2DDimension = 4;
            constexpr std::uint32_t ComparisonSamplerFlag = 2;
            switch (Word(binding, 4))
            {
            case 0: return ShaderResourceKind::Constants;
            case 2: if (Word(binding, 12) == Texture2DDimension) return ShaderResourceKind::Texture2D; break;
            case 3: if (!(Word(binding, 28) & ComparisonSamplerFlag)) return ShaderResourceKind::Sampler; break;
            case 4: if (Word(binding, 12) == Texture2DDimension) return ShaderResourceKind::Texture2DUav; break;
            case 5: return ShaderResourceKind::StructuredBuffer;
            case 6: return ShaderResourceKind::StructuredBufferUav;
            case 7: return ShaderResourceKind::RawBuffer;
            case 8: return ShaderResourceKind::RawBufferUav;
            default: break;
            }
            throw std::invalid_argument("Unsupported reflected shader resource: " + std::string(name));
        }
    }

    std::vector<ReflectedShaderBinding> ReflectShader(ShaderBytecode shader, ShaderStage stage)
    {
        const auto [code, rdef] = ReadChunks(shader.m_Bytes);
        const auto version = Word(code, 0);
        const auto codeVersion = version & 0xffu;
        if ((codeVersion != 0x50 && codeVersion != 0x51) || code.size() % 4 || Word(code, 4) != code.size() / 4)
            throw std::invalid_argument("DXBC programmable reflection accepts Shader Model 5.0 or 5.1");
        const auto stageToken = stage == ShaderStage::Compute ? 5u : stage == ShaderStage::Vertex ? 1u : 0u;
        if ((version >> 16) != stageToken)
            throw std::invalid_argument("Shader bytecode stage does not match the pipeline slot");

        constexpr std::size_t HeaderSize = 60;
        constexpr std::size_t ConstantStride = 24;
        if (rdef.size() < HeaderSize || (Word(rdef, 16) & 0xffffu) != (codeVersion == 0x51 ? 0x501u : 0x500u))
            throw std::invalid_argument("RDEF header does not match the shader version");
        const std::size_t bindingStride = codeVersion == 0x51 ? 40 : 32;
        const auto constantCount = Word(rdef, 0);
        const auto constantOffset = static_cast<std::size_t>(Word(rdef, 4));
        const auto bindingCount = Word(rdef, 8);
        const auto bindingOffset = static_cast<std::size_t>(Word(rdef, 12));
        ValidateTable(rdef, constantOffset, ConstantStride, constantCount, HeaderSize);
        ValidateTable(rdef, bindingOffset, bindingStride, bindingCount, HeaderSize);

        std::vector<std::pair<std::string_view, std::uint32_t>> constantBuffers;
        constantBuffers.reserve(constantCount);
        for (std::size_t i = 0; i < constantCount; ++i)
        {
            const auto buffer = ReadBytes(rdef, constantOffset + ConstantStride * i, ConstantStride);
            if (Word(buffer, 20) == 0) // D3D_CT_CBUFFER
                constantBuffers.emplace_back(ReadName(rdef, Word(buffer, 0)), Word(buffer, 12));
        }

        std::vector<ReflectedShaderBinding> result;
        result.reserve(bindingCount);
        for (std::size_t i = 0; i < bindingCount; ++i)
        {
            const auto binding = ReadBytes(rdef, bindingOffset + bindingStride * i, bindingStride);
            if (Word(binding, 24) != 1)
                throw std::invalid_argument("Shader resource arrays are not supported in programmable pipelines");
            const auto name = ReadName(rdef, Word(binding, 0));
            const auto kind = ReadKind(binding, name);
            std::uint32_t constantBytes = 0;
            if (kind == ShaderResourceKind::Constants)
            {
                const auto buffer = std::ranges::find_if(constantBuffers, [&](const auto& entry) { return entry.first == name; });
                if (buffer == constantBuffers.end() || buffer->second == 0 || buffer->second > 65536)
                    throw std::invalid_argument("Shader constant buffer size is invalid: " + std::string(name));
                constantBytes = buffer->second;
            }
            const auto space = codeVersion == 0x51 ? Word(binding, 32) : 0u;
            result.push_back({std::string(name), kind, stage, Word(binding, 20), space, constantBytes});
        }
        return result;
    }
}
