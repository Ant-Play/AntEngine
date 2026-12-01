#include "ShaderArtifact.h"
#include "IO/NativeIoPath.h"
#include "RHIResource.h"

#include "MeshShaderLayout.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <fstream>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <type_traits>
#include <utility>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#endif

namespace Ant::Render
{
    namespace
    {
        constexpr std::array<std::uint8_t, 8> Magic{'A', 'N', 'T', 'S', 'H', 'L', 'I', 'B'};
        constexpr std::size_t MaxArtifactSize = 32u * 1024u * 1024u;

        struct ConstantField
        {
            const char* m_Name;
            std::size_t m_Offset;
            std::size_t m_Size;
            const char* m_Type;
        };

        constexpr std::array PrimitiveFields{
            ConstantField{"LocalToWorld", offsetof(MeshPrimitiveShaderConstants, m_LocalToWorld), 64, "row-float4x4"},
            ConstantField{"NormalToWorld", offsetof(MeshPrimitiveShaderConstants, m_NormalToWorld), 64, "row-float4x4"},
            ConstantField{"PreviousLocalToWorld", offsetof(MeshPrimitiveShaderConstants, m_PreviousLocalToWorld), 64, "row-float4x4"},
            ConstantField{"BoundsOrigin", offsetof(MeshPrimitiveShaderConstants, m_BoundsOrigin), 16, "float4"},
            ConstantField{"BoundsExtent", offsetof(MeshPrimitiveShaderConstants, m_BoundsExtent), 16, "float4"},
            ConstantField{"BoundsRadiusAndPadding", offsetof(MeshPrimitiveShaderConstants, m_BoundsRadiusAndPadding), 16, "float4"},
            ConstantField{"MaterialBaseColor", offsetof(MeshPrimitiveShaderConstants, m_MaterialBaseColor), 16, "float4"},
            ConstantField{"PrimitiveIds", offsetof(MeshPrimitiveShaderConstants, m_PrimitiveIds), 16, "uint4"},
            ConstantField{"MaterialParameters", offsetof(MeshPrimitiveShaderConstants, m_MaterialParameters), 16, "float4"},
            ConstantField{"MaterialEmissive", offsetof(MeshPrimitiveShaderConstants, m_MaterialEmissive), 16, "float4"},
        };

        constexpr std::array ViewFields{
            ConstantField{"View", offsetof(MeshViewShaderConstants, m_View), 64, "row-float4x4"},
            ConstantField{"Projection", offsetof(MeshViewShaderConstants, m_Projection), 64, "row-float4x4"},
            ConstantField{"ViewProjection", offsetof(MeshViewShaderConstants, m_ViewProjection), 64, "row-float4x4"},
            ConstantField{"PreviousViewProjection", offsetof(MeshViewShaderConstants, m_PreviousViewProjection), 64, "row-float4x4"},
            ConstantField{"CameraWorldPosition", offsetof(MeshViewShaderConstants, m_CameraWorldPosition), 16, "float4"},
            ConstantField{"ViewportSize", offsetof(MeshViewShaderConstants, m_ViewportSize), 16, "float4"},
            ConstantField{"TemporalJitter", offsetof(MeshViewShaderConstants, m_TemporalJitter), 16, "float4"},
        };

        constexpr std::array LightFields{
            ConstantField{"LightDirectionAndEnabled", offsetof(ForwardLightShaderConstants, m_DirectionAndEnabled), 16, "float4"},
            ConstantField{"LightColorAndIntensity", offsetof(ForwardLightShaderConstants, m_ColorAndIntensity), 16, "float4"},
            ConstantField{"WorldToShadowClip", offsetof(ForwardLightShaderConstants, m_WorldToShadowClip), 64, "row-float4x4"},
            ConstantField{"SkyColorAndIntensity", offsetof(ForwardLightShaderConstants, m_SkyColorAndIntensity), 16, "float4"},
            ConstantField{"GroundColor", offsetof(ForwardLightShaderConstants, m_GroundColor), 16, "float4"},
            ConstantField{"ShadowBiasAndEnabled", offsetof(ForwardLightShaderConstants, m_ShadowBiasAndEnabled), 16, "float4"},
            ConstantField{"LightingOptions", offsetof(ForwardLightShaderConstants, m_LightingOptions), 16, "uint4"},
            ConstantField{"LocalPositionAndRange", offsetof(ForwardLightShaderConstants, m_LocalPositionAndRange), 128, "float4[8]"},
            ConstantField{"LocalColorAndIntensity", offsetof(ForwardLightShaderConstants, m_LocalColorAndIntensity), 128, "float4[8]"},
            ConstantField{"LocalDirectionAndOuterCosine", offsetof(ForwardLightShaderConstants, m_LocalDirectionAndOuterCosine), 128, "float4[8]"},
            ConstantField{"LocalConeAndType", offsetof(ForwardLightShaderConstants, m_LocalConeAndType), 128, "float4[8]"},
        };

        constexpr std::array ImGuiFields{
            ConstantField{"ProjectionMatrix", offsetof(ImGuiVertexShaderConstants, m_ProjectionMatrix), 64, "column-float4x4"},
        };

        constexpr std::array SkinFields{
            ConstantField{"SkinMatrix", offsetof(Ant::RHI::MeshSkinPalette, m_Matrices), 4096, "row-float4x4[64]"},
            ConstantField{"SkinNormalMatrix", offsetof(Ant::RHI::MeshSkinPalette, m_NormalMatrices), 4096, "row-float4x4[64]"},
        };

        constexpr std::array Descriptions{
            BuiltinShaderDescription{BuiltinShader::BasePassVertex, "BasePass.ash", "VSMain", "vs_5_0", "0"},
            BuiltinShaderDescription{BuiltinShader::BasePassPixel, "BasePass.ash", "PSMain", "ps_5_0", "0"},
            BuiltinShaderDescription{BuiltinShader::TexturedBasePassPixel, "BasePass.ash", "PSMain", "ps_5_0", "1"},
            BuiltinShaderDescription{BuiltinShader::ShadowVertex, "ShadowPass.ash", "VSMain", "vs_5_0", nullptr},
            BuiltinShaderDescription{BuiltinShader::ImGuiVertex, "ImGui.ash", "VSMain", "vs_5_0", nullptr},
            BuiltinShaderDescription{BuiltinShader::ImGuiPixel, "ImGui.ash", "PSMain", "ps_5_0", nullptr},
            BuiltinShaderDescription{BuiltinShader::FillUint32Compute, "BufferFill.ash", "CSMain", "cs_5_0", nullptr},
            BuiltinShaderDescription{BuiltinShader::SkinnedBasePassVertex, "BasePass.ash", "VSMain", "vs_5_0", "0", true},
            BuiltinShaderDescription{BuiltinShader::SkinnedShadowVertex, "ShadowPass.ash", "VSMain", "vs_5_0", nullptr, true},
            BuiltinShaderDescription{BuiltinShader::TonemapVertex, "Tonemap.ash", "VSMain", "vs_5_0", nullptr},
            BuiltinShaderDescription{BuiltinShader::TonemapPixel, "Tonemap.ash", "PSMain", "ps_5_0", nullptr},
        };

        void AppendConstantBuffer(std::vector<std::string>& lines, std::string_view name,
            std::size_t bindPoint, std::size_t byteSize, std::span<const ConstantField> fields)
        {
            lines.push_back("resource." + std::string(name) + "=b" + std::to_string(bindPoint) + ",1,cbuffer");
            lines.push_back("buffer." + std::string(name) + "=" + std::to_string(byteSize));
            for (const auto& field : fields)
            {
                lines.push_back("buffer." + std::string(name) + "." + field.m_Name + "=" +
                    std::to_string(field.m_Offset) + "," + std::to_string(field.m_Size) + "," + field.m_Type);
            }
        }

        template <typename UInt>
        void AppendInteger(std::vector<std::uint8_t>& bytes, UInt value)
        {
            static_assert(std::is_unsigned_v<UInt>);
            for (std::size_t index = 0; index < sizeof(UInt); ++index)
            {
                bytes.push_back(static_cast<std::uint8_t>(value >> (index * 8)));
            }
        }

        class ArtifactReader
        {
        public:
            explicit ArtifactReader(std::span<const std::uint8_t> payload) : m_Payload(payload) {}

            std::span<const std::uint8_t> Read(std::size_t size, std::string_view field)
            {
                if (size > m_Payload.size())
                {
                    throw std::runtime_error("shader artifact has a truncated " + std::string(field));
                }
                const auto result = m_Payload.first(size);
                m_Payload = m_Payload.subspan(size);
                return result;
            }

            template <typename UInt>
            UInt ReadInteger(std::string_view field)
            {
                const auto bytes = Read(sizeof(UInt), field);
                UInt value = 0;
                for (std::size_t index = 0; index < sizeof(UInt); ++index)
                {
                    value |= static_cast<UInt>(bytes[index]) << (index * 8);
                }
                return value;
            }

            bool IsAtEnd() const noexcept { return m_Payload.empty(); }

        private:
            std::span<const std::uint8_t> m_Payload;
        };

        std::string DescribeShader(const BuiltinShaderDescription& description)
        {
            return std::string(description.m_Source) + "." + description.m_EntryPoint +
                "(" + description.m_Profile + "," +
                (description.m_DefineValue ? description.m_DefineValue : "no define") + ")";
        }

        bool ContainsDxilPart(std::span<const std::uint8_t> bytes)
        {
            constexpr std::array<std::uint8_t, 4> container{'D', 'X', 'B', 'C'};
            constexpr std::array<std::uint8_t, 4> dxil{'D', 'X', 'I', 'L'};
            if (bytes.size() < 32 || !std::equal(container.begin(), container.end(), bytes.begin()))
                return false;
            const auto read = [&](std::size_t offset) {
                ArtifactReader value(bytes.subspan(offset, sizeof(std::uint32_t)));
                return value.ReadInteger<std::uint32_t>("shader container part");
            };
            const auto count = read(28);
            if (read(24) != bytes.size() || count > (bytes.size() - 32) / 4)
                return false;
            for (std::size_t index = 0; index < count; ++index)
            {
                const auto part = read(32 + 4 * index);
                if (part <= bytes.size() - 8 &&
                    std::equal(dxil.begin(), dxil.end(), bytes.begin() + part) &&
                    read(part + 4) <= bytes.size() - part - 8)
                    return true;
            }
            return false;
        }

        void ValidateEntry(const BuiltinShaderDescription& description, const ShaderArtifactEntry& entry)
        {
            const std::string key = DescribeShader(description);
            if (entry.m_Shader != description.m_Shader || entry.m_DefineHash != description.GetDefineHash())
            {
                throw std::runtime_error("shader artifact permutation key mismatch for " + key);
            }
            if (entry.m_SourceHash == 0 || entry.m_IncludeHash == 0 || entry.m_CompilerHash == 0)
            {
                throw std::runtime_error("shader artifact is missing source, include, or compiler identity for " + key);
            }
            const auto layout = description.GetLayout();
            if (entry.m_Reflection != layout)
            {
                std::istringstream expected(layout);
                std::istringstream reflected(entry.m_Reflection);
                std::string expectedLine;
                std::string reflectedLine;
                for (;;)
                {
                    expectedLine.clear();
                    reflectedLine.clear();
                    const bool hasExpected = static_cast<bool>(std::getline(expected, expectedLine));
                    const bool hasReflected = static_cast<bool>(std::getline(reflected, reflectedLine));
                    if (!hasExpected || !hasReflected || expectedLine != reflectedLine)
                    {
                        break;
                    }
                }
                throw std::runtime_error("shader artifact layout mismatch for " + key +
                    " expected [" + expectedLine + "] reflected [" + reflectedLine + "]");
            }
            if (entry.m_LayoutHash != description.HashLayout(layout))
            {
                throw std::runtime_error("shader artifact packed vertex or binding layout hash mismatch for " + key);
            }
            constexpr std::array<std::uint8_t, 4> BytecodeMagic{'D', 'X', 'B', 'C'};
            if (entry.m_Bytecode.size() < BytecodeMagic.size() ||
                !std::equal(BytecodeMagic.begin(), BytecodeMagic.end(), entry.m_Bytecode.begin()))
            {
                throw std::runtime_error("shader artifact bytecode is not DXBC for " + key);
            }
            if (entry.m_Sm6Bytecode.empty()
                    ? entry.m_Sm6CompilerHash != 0 || entry.m_Sm6IncludeHash != 0
                    : !entry.m_Sm6CompilerHash || !entry.m_Sm6IncludeHash || !ContainsDxilPart(entry.m_Sm6Bytecode))
                throw std::runtime_error("shader artifact contains invalid SM6 compiler or container data for " + key);
        }

        std::vector<ShaderArtifactEntry> ReadArtifact(const std::filesystem::path& path)
        {
            std::ifstream stream(Ant::Core::ToNativeIoPath(path), std::ios::binary | std::ios::ate);
            if (!stream)
            {
                throw std::runtime_error("missing required precompiled shader artifact " + path.string());
            }
            const auto size = stream.tellg();
            if (size < static_cast<std::streamoff>(Magic.size() + 16) ||
                size > static_cast<std::streamoff>(MaxArtifactSize))
            {
                throw std::runtime_error("shader artifact has an invalid file size " + path.string());
            }
            std::vector<std::uint8_t> file(static_cast<std::size_t>(size));
            stream.seekg(0);
            if (!stream.read(reinterpret_cast<char*>(file.data()), size))
            {
                throw std::runtime_error("could not read precompiled shader artifact " + path.string());
            }

            auto bytes = std::span<const std::uint8_t>(file);
            const auto payload = bytes.first(bytes.size() - sizeof(std::uint64_t));
            ArtifactReader trailer(bytes.last(sizeof(std::uint64_t)));
            if (trailer.ReadInteger<std::uint64_t>("checksum") != HashShaderBytes(payload.data(), payload.size()))
            {
                throw std::runtime_error("shader artifact checksum mismatch " + path.string());
            }
            ArtifactReader reader(payload);
            const auto magic = reader.Read(Magic.size(), "magic");
            if (!std::equal(magic.begin(), magic.end(), Magic.begin()))
            {
                throw std::runtime_error("invalid shader artifact magic " + path.string());
            }
            if (reader.ReadInteger<std::uint32_t>("version") != BuiltinShaderArtifactVersion)
            {
                throw std::runtime_error("incompatible shader artifact version " + path.string());
            }
            if (reader.ReadInteger<std::uint32_t>("shader count") != Descriptions.size())
            {
                throw std::runtime_error("shader artifact does not contain all required permutations " + path.string());
            }

            std::vector<ShaderArtifactEntry> entries;
            entries.reserve(Descriptions.size());
            for (const auto& description : Descriptions)
            {
                ShaderArtifactEntry entry{
                    .m_Shader = static_cast<BuiltinShader>(reader.ReadInteger<std::uint32_t>("permutation")),
                    .m_SourceHash = reader.ReadInteger<std::uint64_t>("source hash"),
                    .m_IncludeHash = reader.ReadInteger<std::uint64_t>("include hash"),
                    .m_DefineHash = reader.ReadInteger<std::uint64_t>("define hash"),
                    .m_CompilerHash = reader.ReadInteger<std::uint64_t>("compiler hash"),
                    .m_LayoutHash = reader.ReadInteger<std::uint64_t>("layout hash"),
                };
                const auto metadata = reader.Read(reader.ReadInteger<std::uint32_t>("layout size"), "layout");
                entry.m_Reflection.assign(reinterpret_cast<const char*>(metadata.data()), metadata.size());
                const auto bytecode = reader.Read(reader.ReadInteger<std::uint32_t>("bytecode size"), "bytecode");
                entry.m_Bytecode.assign(bytecode.begin(), bytecode.end());
                entry.m_Sm6CompilerHash = reader.ReadInteger<std::uint64_t>("SM6 compiler hash");
                entry.m_Sm6IncludeHash = reader.ReadInteger<std::uint64_t>("SM6 include hash");
                const auto sm6 = reader.Read(reader.ReadInteger<std::uint32_t>("SM6 bytecode size"), "SM6 bytecode");
                entry.m_Sm6Bytecode.assign(sm6.begin(), sm6.end());
                ValidateEntry(description, entry);
                if (!entries.empty() && (entry.m_CompilerHash != entries.front().m_CompilerHash ||
                    entry.m_Sm6CompilerHash != entries.front().m_Sm6CompilerHash))
                {
                    throw std::runtime_error("shader artifact compiler identity mismatch for " + DescribeShader(description));
                }
                for (std::size_t previous = 0; previous < entries.size(); ++previous)
                {
                    if (std::string_view(description.m_Source) == Descriptions[previous].m_Source &&
                        entry.m_SourceHash != entries[previous].m_SourceHash)
                    {
                        throw std::runtime_error("shader artifact source identity mismatch for " + DescribeShader(description));
                    }
                }
                entries.push_back(std::move(entry));
            }
            if (!reader.IsAtEnd())
            {
                throw std::runtime_error("shader artifact has trailing data " + path.string());
            }
            return entries;
        }
    }

    std::vector<BuiltinShaderDescription> DescribeBuiltinShaders()
    {
        return {Descriptions.begin(), Descriptions.end()};
    }

    std::string BuiltinShaderDescription::GetLayout() const
    {
        std::vector<std::string> lines;
        if (m_Shader == BuiltinShader::FillUint32Compute)
        {
            lines.insert(lines.end(), {
                "resource.FillData=b0,1,cbuffer",
                "buffer.FillData=" + std::to_string(sizeof(Ant::RHI::FillUint32Constants)),
                "buffer.FillData.FillRange=0," + std::to_string(sizeof(Ant::RHI::FillUint32Constants)) + ",uint4",
                "resource.Output=u0,1,raw-uav",
                "threads=" + std::to_string(Ant::RHI::FillUint32ThreadGroupSize) + ",1,1",
            });
        }
        else if (m_Shader == BuiltinShader::ImGuiVertex)
        {
            AppendConstantBuffer(lines, "vertexBuffer", 0, sizeof(ImGuiVertexShaderConstants), ImGuiFields);
            lines.insert(lines.end(), {"input.POSITION.0=float2", "input.TEXCOORD.0=float2", "input.COLOR.0=float4"});
        }
        else if (m_Shader == BuiltinShader::ImGuiPixel)
        {
            lines.insert(lines.end(), {"resource.sampler0=s0,1,sampler", "resource.texture0=t0,1,texture2D-float"});
        }
        else if (m_Shader == BuiltinShader::TonemapVertex)
        {
            lines.push_back("input.SV_VertexID.0=uint1");
        }
        else if (m_Shader == BuiltinShader::TonemapPixel)
        {
            constexpr std::array fields{ConstantField{"ExposureAndFlags", 0, 16, "float4"}};
            AppendConstantBuffer(lines, "TonemapConstants", 0, 16, fields);
            lines.push_back("resource.SceneColor=t0,1,texture2D-float");
        }
        else
        {
            AppendConstantBuffer(lines, "MeshPrimitiveUniformData", 0, sizeof(MeshPrimitiveShaderConstants), PrimitiveFields);
            AppendConstantBuffer(lines, "MeshViewUniformData", 1, sizeof(MeshViewShaderConstants), ViewFields);
            if (m_Shader == BuiltinShader::BasePassVertex || m_Shader == BuiltinShader::SkinnedBasePassVertex)
            {
                for (const auto& element : StaticMeshVertexElements)
                {
                    lines.push_back("input." + std::string(element.m_Semantic) + ".0=float" +
                        std::to_string(element.m_Components));
                }
            }
            else if (m_Shader == BuiltinShader::ShadowVertex || m_Shader == BuiltinShader::SkinnedShadowVertex)
            {
                const auto& position = StaticMeshVertexElements.front();
                lines.push_back("input." + std::string(position.m_Semantic) + ".0=float" +
                    std::to_string(position.m_Components));
            }
            else
            {
                AppendConstantBuffer(lines, "ForwardLightUniformData", 2, sizeof(ForwardLightShaderConstants), LightFields);
                lines.insert(lines.end(), {"resource.ShadowMap=t3,1,texture2D-float", "resource.ShadowSampler=s1,1,comparison-sampler"});
                lines.insert(lines.end(), {"resource.EnvironmentMap=t4,1,texture2D-float",
                    "resource.EnvironmentSampler=s2,1,sampler"});
                if (m_Shader == BuiltinShader::TexturedBasePassPixel)
                {
                    lines.insert(lines.end(), {"resource.AlbedoTexture=t0,1,texture2D-float",
                        "resource.NormalTexture=t1,1,texture2D-float", "resource.OrmTexture=t2,1,texture2D-float",
                        "resource.MaterialSampler=s0,1,sampler"});
                }
            }
            if (m_bSkinned)
            {
                AppendConstantBuffer(lines, "SkinPalette", 3, sizeof(Ant::RHI::MeshSkinPalette), SkinFields);
                lines.insert(lines.end(), {"input.BLENDINDICES.0=uint4", "input.BLENDWEIGHT.0=float4"});
            }
        }
        std::sort(lines.begin(), lines.end());
        std::string layout;
        for (const auto& line : lines)
        {
            layout.append(line).push_back('\n');
        }
        return layout;
    }

    std::uint64_t BuiltinShaderDescription::HashLayout(const std::string& reflectedLayout) const
    {
        std::string packedLayout = reflectedLayout;
        if (m_Shader == BuiltinShader::BasePassVertex || m_Shader == BuiltinShader::ShadowVertex || m_bSkinned)
        {
            packedLayout += "stride=" + std::to_string(
                m_bSkinned ? sizeof(PackedSkinnedMeshVertex) : sizeof(PackedStaticMeshVertex)) + "\n";
            const auto count = m_Shader == BuiltinShader::ShadowVertex || m_Shader == BuiltinShader::SkinnedShadowVertex
                ? 1u : StaticMeshVertexElements.size();
            for (std::size_t index = 0; index < count; ++index)
            {
                const auto& element = StaticMeshVertexElements[index];
                packedLayout += std::string(element.m_Semantic) + ".offset=" +
                    std::to_string(element.m_Offset) + "\n";
            }
            if (m_bSkinned)
            {
                packedLayout += "BLENDINDICES.offset=" + std::to_string(offsetof(PackedSkinnedMeshVertex, m_Joints)) + "\n";
                packedLayout += "BLENDWEIGHT.offset=" + std::to_string(offsetof(PackedSkinnedMeshVertex, m_Weights)) + "\n";
            }
        }
        return HashShaderText(packedLayout);
    }

    std::uint64_t BuiltinShaderDescription::GetDefineHash() const
    {
        return HashShaderText(std::string(m_Source) + "\n" + m_EntryPoint + "\n" + m_Profile +
            "\nstrict,opt3\nANT_SKINNED_MESH=" + (m_bSkinned ? "1\n" : "0\n") +
            (m_DefineValue ? std::string("ANT_TEXTURED_BASE_COLOR=") + m_DefineValue : ""));
    }

    std::uint64_t HashShaderBytes(const void* data, std::size_t size) noexcept
    {
        std::uint64_t hash = 14695981039346656037ull;
        const auto* bytes = static_cast<const std::uint8_t*>(data);
        for (std::size_t index = 0; index < size; ++index)
        {
            hash = (hash ^ bytes[index]) * 1099511628211ull;
        }
        return hash;
    }

    std::uint64_t HashShaderText(const std::string& text) noexcept
    {
        return HashShaderBytes(text.data(), text.size());
    }

    void WriteBuiltinShaderArtifact(
        const std::filesystem::path& path,
        const std::vector<ShaderArtifactEntry>& entries)
    {
        if (entries.size() != Descriptions.size())
        {
            throw std::runtime_error("shader artifact generation is missing a required permutation");
        }
        std::vector<std::uint8_t> bytes(Magic.begin(), Magic.end());
        AppendInteger(bytes, BuiltinShaderArtifactVersion);
        AppendInteger(bytes, static_cast<std::uint32_t>(entries.size()));
        for (std::size_t index = 0; index < entries.size(); ++index)
        {
            const auto& entry = entries[index];
            ValidateEntry(Descriptions[index], entry);
            if (entry.m_Reflection.size() > MaxArtifactSize || entry.m_Bytecode.size() > MaxArtifactSize ||
                entry.m_Sm6Bytecode.size() > MaxArtifactSize)
            {
                throw std::runtime_error("shader artifact entry size exceeds format limits");
            }
            AppendInteger(bytes, static_cast<std::uint32_t>(entry.m_Shader));
            AppendInteger(bytes, entry.m_SourceHash);
            AppendInteger(bytes, entry.m_IncludeHash);
            AppendInteger(bytes, entry.m_DefineHash);
            AppendInteger(bytes, entry.m_CompilerHash);
            AppendInteger(bytes, entry.m_LayoutHash);
            AppendInteger(bytes, static_cast<std::uint32_t>(entry.m_Reflection.size()));
            bytes.insert(bytes.end(), entry.m_Reflection.begin(), entry.m_Reflection.end());
            AppendInteger(bytes, static_cast<std::uint32_t>(entry.m_Bytecode.size()));
            bytes.insert(bytes.end(), entry.m_Bytecode.begin(), entry.m_Bytecode.end());
            AppendInteger(bytes, entry.m_Sm6CompilerHash);
            AppendInteger(bytes, entry.m_Sm6IncludeHash);
            AppendInteger(bytes, static_cast<std::uint32_t>(entry.m_Sm6Bytecode.size()));
            bytes.insert(bytes.end(), entry.m_Sm6Bytecode.begin(), entry.m_Sm6Bytecode.end());
        }
        AppendInteger(bytes, HashShaderBytes(bytes.data(), bytes.size()));
        if (bytes.size() > MaxArtifactSize)
        {
            throw std::runtime_error("shader artifact size exceeds format limits");
        }
        if (!path.parent_path().empty())
        {
            std::filesystem::create_directories(path.parent_path());
        }
        auto temporary = path;
        temporary += ".tmp";
        {
            std::ofstream output(temporary, std::ios::binary);
            output.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
            output.close();
            if (!output)
            {
                throw std::runtime_error("could not write shader artifact " + temporary.string());
            }
        }
        ValidateBuiltinShaderArtifact(temporary);
        std::filesystem::rename(temporary, path);
    }

    void ValidateBuiltinShaderArtifact(const std::filesystem::path& path)
    {
        static_cast<void>(ReadArtifact(path));
    }

    namespace
    {
        const ShaderArtifactEntry& FindBuiltinShader(BuiltinShader shader)
        {
#if defined(_WIN32)
        static const auto entries = []
        {
            std::wstring module(32768, L'\0');
            const DWORD size = GetModuleFileNameW(nullptr, module.data(), static_cast<DWORD>(module.size()));
            if (size == 0 || size >= module.size())
            {
                throw std::runtime_error("could not resolve the executable path for precompiled shaders");
            }
            module.resize(size);
            return ReadArtifact(std::filesystem::path(module).parent_path() / BuiltinShaderArtifactRelativePath);
        }();
        const auto index = static_cast<std::size_t>(shader);
        if (index >= entries.size())
        {
            throw std::runtime_error("attempted to load an undeclared shader artifact permutation");
        }
        return entries[index];
#else
        static_cast<void>(shader);
        throw std::runtime_error("D3D12 shader bytecode is unavailable for this platform");
#endif
        }
    }

    std::vector<std::uint8_t> LoadBuiltinShaderBytecode(BuiltinShader shader, bool preferSm6)
    {
        const auto& entry = FindBuiltinShader(shader);
        return preferSm6 && !entry.m_Sm6Bytecode.empty() ? entry.m_Sm6Bytecode : entry.m_Bytecode;
    }

    bool HasBuiltinSm6Shader(BuiltinShader shader)
    {
        return !FindBuiltinShader(shader).m_Sm6Bytecode.empty();
    }
}
