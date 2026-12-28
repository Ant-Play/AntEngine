#include "ProjectRasterLinkage.h"

#include <limits>
#include <stdexcept>

#ifdef _WIN32
#include <Windows.h>
#include <d3d12shader.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#endif

namespace Ant::Render
{
#ifdef _WIN32
    namespace
    {
        using Microsoft::WRL::ComPtr;

        struct ShaderSignature
        {
            // Parameter semantic names are owned by the reflection object.
            ComPtr<ID3D12ShaderReflection> m_Reflection;
            std::vector<D3D12_SIGNATURE_PARAMETER_DESC> m_Inputs;
            std::vector<D3D12_SIGNATURE_PARAMETER_DESC> m_Outputs;
            std::uint32_t m_Resources = 0;
        };

        ShaderSignature ReadSignature(RHI::ShaderBytecode shader, std::string_view stage)
        {
            ShaderSignature result;
            D3D12_SHADER_DESC desc{};
            if (FAILED(D3DReflect(shader.m_Bytes.data(), shader.m_Bytes.size(), __uuidof(ID3D12ShaderReflection),
                    reinterpret_cast<void**>(result.m_Reflection.GetAddressOf()))) ||
                FAILED(result.m_Reflection->GetDesc(&desc)))
                throw std::runtime_error("cannot read the " + std::string(stage) + " signature");
            result.m_Inputs.resize(desc.InputParameters);
            result.m_Outputs.resize(desc.OutputParameters);
            result.m_Resources = desc.BoundResources;
            for (UINT i = 0; i < desc.InputParameters; ++i)
                if (FAILED(result.m_Reflection->GetInputParameterDesc(i, &result.m_Inputs[i])))
                    throw std::runtime_error("cannot read a " + std::string(stage) + " input");
            for (UINT i = 0; i < desc.OutputParameters; ++i)
                if (FAILED(result.m_Reflection->GetOutputParameterDesc(i, &result.m_Outputs[i])))
                    throw std::runtime_error("cannot read a " + std::string(stage) + " output");
            return result;
        }

        bool IsSameSemantic(std::string_view a, std::string_view b)
        {
            const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c; };
            return std::ranges::equal(a, b, [&](char l, char r) { return lower(l) == lower(r); });
        }

        bool IsGeneratedPixelInput(const D3D12_SIGNATURE_PARAMETER_DESC& parameter)
        {
            // With only VS and PS active, primitive ID comes from the IA and the other
            // values below come from rasterization. SV_Position and clip/cull distances
            // are interpreted by rasterization but still originate in the vertex output.
            switch (parameter.SystemValueType)
            {
            case D3D_NAME_PRIMITIVE_ID:
            case D3D_NAME_IS_FRONT_FACE:
            case D3D_NAME_SAMPLE_INDEX:
            case D3D_NAME_COVERAGE:
            case D3D_NAME_INNER_COVERAGE:
                return true;
            default:
                // FXC can report dedicated input registers without a system-value tag.
                return parameter.Register == std::numeric_limits<UINT>::max() &&
                    (IsSameSemantic(parameter.SemanticName, "SV_Coverage") ||
                     IsSameSemantic(parameter.SemanticName, "SV_InnerCoverage"));
            }
        }

        std::string Semantic(const D3D12_SIGNATURE_PARAMETER_DESC& parameter)
        {
            return std::string(parameter.SemanticName) + std::to_string(parameter.SemanticIndex);
        }

        const char* ComponentType(D3D_REGISTER_COMPONENT_TYPE type)
        {
            switch (type)
            {
            case D3D_REGISTER_COMPONENT_FLOAT32: return "float32";
            case D3D_REGISTER_COMPONENT_SINT32: return "sint32";
            case D3D_REGISTER_COMPONENT_UINT32: return "uint32";
            default: return "unknown";
            }
        }

        void ValidateSignatures(const ShaderSignature& vertex, const ShaderSignature& pixel)
        {
            if (vertex.m_Resources || pixel.m_Resources)
                throw std::invalid_argument("automatic fullscreen raster passes require unbound VS and PS stages");
            for (const auto& input : vertex.m_Inputs)
                if (input.SystemValueType != D3D_NAME_VERTEX_ID && input.SystemValueType != D3D_NAME_INSTANCE_ID)
                    throw std::invalid_argument("VS input " + Semantic(input) + " requires a vertex layout in a procedural fullscreen pass");
            if (std::ranges::none_of(vertex.m_Outputs, [](const auto& output)
                {
                    return output.SystemValueType == D3D_NAME_POSITION && output.ComponentType == D3D_REGISTER_COMPONENT_FLOAT32 &&
                        output.Mask == 0xf && (output.ReadWriteMask & output.Mask) == 0;
                }))
                throw std::invalid_argument("VS does not write a full float4 SV_Position for rasterization");

            for (const auto& input : pixel.m_Inputs)
            {
                if (IsGeneratedPixelInput(input)) continue;
                const auto output = std::ranges::find_if(vertex.m_Outputs, [&](const auto& candidate)
                {
                    return IsSameSemantic(candidate.SemanticName, input.SemanticName) && candidate.SemanticIndex == input.SemanticIndex;
                });
                const auto invalid = [&](std::string reason)
                {
                    return std::invalid_argument("PS input " + Semantic(input) + " " + std::move(reason));
                };
                if (output == vertex.m_Outputs.end())
                    throw invalid("has no matching VS output");
                if (output->Register != input.Register)
                    throw invalid("uses register " + std::to_string(input.Register) + ", but VS output uses register " +
                        std::to_string(output->Register));
                if ((output->Mask & input.Mask) != input.Mask)
                    throw invalid("requires component mask " + std::to_string(input.Mask) + ", but VS output has mask " +
                        std::to_string(output->Mask));
                if (output->ComponentType != input.ComponentType)
                    throw invalid("uses " + std::string(ComponentType(input.ComponentType)) + ", but VS output uses " +
                        ComponentType(output->ComponentType));
                if (output->SystemValueType != input.SystemValueType)
                    throw invalid("has a different system-value interpretation from VS output");
                if (output->ReadWriteMask & input.ReadWriteMask)
                    throw invalid("reads a component that VS output never writes");
                if (output->MinPrecision != input.MinPrecision)
                    throw invalid("has a different minimum precision from VS output");
            }
        }
    }
#endif

    void ValidateProjectRasterLinkage(const ProjectRasterPass& pass, RHI::ShaderBytecode vertex, RHI::ShaderBytecode pixel)
    {
#ifdef _WIN32
        try
        {
            const auto vertexSignature = ReadSignature(vertex, "VS");
            const auto pixelSignature = ReadSignature(pixel, "PS");
            ValidateSignatures(vertexSignature, pixelSignature);
        }
        catch (const std::exception& error)
        {
            throw std::invalid_argument("Project raster pass '" + pass.m_Name + "' linking VS '" + pass.m_VertexStage +
                "' to PS '" + pass.m_PixelStage + "': " + error.what());
        }
#else
        static_cast<void>(pass);
        static_cast<void>(vertex);
        static_cast<void>(pixel);
        throw std::runtime_error("Project raster signature validation requires the Windows HLSL compiler");
#endif
    }
}
