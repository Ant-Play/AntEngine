#include "ShaderArtifact.h"

#include <Windows.h>
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace
{
    using Microsoft::WRL::ComPtr;

    std::string ReadFile(const std::filesystem::path& file)
    {
        std::ifstream stream(file, std::ios::binary);
        if (!stream)
        {
            throw std::runtime_error("could not open " + file.string());
        }
        return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
    }

    std::string ReadShaderSource(const std::filesystem::path& file)
    {
        std::string source = ReadFile(file);
        std::size_t output = 0;
        for (std::size_t input = 0; input < source.size(); ++input)
        {
            char character = source[input];
            if (character == '\r')
            {
                if (input + 1 < source.size() && source[input + 1] == '\n')
                {
                    ++input;
                }
                character = '\n';
            }
            source[output++] = character;
        }
        source.resize(output);
        return source;
    }

    class ShaderIncludes final : public ID3DInclude
    {
    public:
        explicit ShaderIncludes(const std::filesystem::path& root)
            : m_Root(std::filesystem::canonical(root)) {}

        HRESULT STDMETHODCALLTYPE Open(D3D_INCLUDE_TYPE type, LPCSTR fileName,
            LPCVOID parent, LPCVOID* data, UINT* size) override
        {
            try
            {
                const std::filesystem::path include(fileName);
                if (type != D3D_INCLUDE_LOCAL || include.is_absolute() ||
                    include.has_root_path() || include.empty())
                {
                    return E_INVALIDARG;
                }
                auto directory = m_Root;
                for (const auto& [path, source] : m_Files)
                {
                    if (source.data() == parent)
                    {
                        directory = (m_Root / path).parent_path();
                        break;
                    }
                }
                const auto path = std::filesystem::canonical(directory / include);
                const auto relative = path.lexically_relative(m_Root);
                if (relative.empty() || relative.begin()->string() == "..")
                {
                    return E_INVALIDARG;
                }
                auto found = m_Files.find(relative);
                if (found == m_Files.end())
                {
                    found = m_Files.emplace(relative, ReadShaderSource(path)).first;
                }
                *data = found->second.data();
                *size = static_cast<UINT>(found->second.size());
                return S_OK;
            }
            catch (const std::exception& error)
            {
                m_Error = error.what();
                return E_FAIL;
            }
        }

        HRESULT STDMETHODCALLTYPE Close(LPCVOID) override
        {
            return S_OK;
        }

        std::uint64_t Hash() const
        {
            std::string identity;
            for (const auto& [file, source] : m_Files)
            {
                identity.append(file.generic_string()).push_back('\0');
                identity.append(std::to_string(Ant::Render::HashShaderText(source))).push_back('\n');
            }
            return Ant::Render::HashShaderText(identity);
        }

        std::string m_Error;

    private:
        std::filesystem::path m_Root;
        std::map<std::filesystem::path, std::string> m_Files;
    };

    void Check(HRESULT result, std::string field)
    {
        if (FAILED(result))
        {
            throw std::runtime_error(std::move(field) + " reflection failed with HRESULT " +
                std::to_string(static_cast<std::uint32_t>(result)));
        }
    }

    std::string DescribeConstantType(const D3D11_SHADER_TYPE_DESC& type)
    {
        const std::string scalar = type.Type == D3D_SVT_FLOAT ? "float" :
            type.Type == D3D_SVT_UINT ? "uint" : std::to_string(type.Type);
        std::string description;
        if (type.Class == D3D_SVC_MATRIX_ROWS || type.Class == D3D_SVC_MATRIX_COLUMNS)
        {
            description = type.Class == D3D_SVC_MATRIX_ROWS ? "row-" : "column-";
            description += scalar + std::to_string(type.Rows) + "x" + std::to_string(type.Columns);
        }
        else if (type.Class == D3D_SVC_VECTOR || type.Class == D3D_SVC_SCALAR)
        {
            description = scalar + std::to_string(type.Columns);
        }
        else
        {
            description = "class" + std::to_string(type.Class) + "-" + scalar;
        }
        if (type.Elements > 0)
        {
            description += "[" + std::to_string(type.Elements) + "]";
        }
        return description;
    }

    std::string Reflect(ID3DBlob& bytecode, std::string_view profile)
    {
        ComPtr<ID3D11ShaderReflection> reflection;
        Check(D3DReflect(bytecode.GetBufferPointer(), bytecode.GetBufferSize(),
            IID_PPV_ARGS(&reflection)), "entry point");
        D3D11_SHADER_DESC shader{};
        Check(reflection->GetDesc(&shader), "entry point");
        std::vector<std::string> lines;
        for (UINT index = 0; index < shader.BoundResources; ++index)
        {
            D3D11_SHADER_INPUT_BIND_DESC resource{};
            Check(reflection->GetResourceBindingDesc(index, &resource), "resource " + std::to_string(index));
            const std::string name(resource.Name);
            const std::string point = std::to_string(resource.BindPoint) + "," + std::to_string(resource.BindCount) + ",";
            if (resource.Type == D3D_SIT_CBUFFER)
            {
                lines.push_back("resource." + name + "=b" + point + "cbuffer");
                const auto buffer = reflection->GetConstantBufferByName(resource.Name);
                D3D11_SHADER_BUFFER_DESC bufferDescription{};
                Check(buffer->GetDesc(&bufferDescription), "buffer." + name);
                lines.push_back("buffer." + name + "=" + std::to_string(bufferDescription.Size));
                for (UINT variable = 0; variable < bufferDescription.Variables; ++variable)
                {
                    const auto value = buffer->GetVariableByIndex(variable);
                    D3D11_SHADER_VARIABLE_DESC field{};
                    Check(value->GetDesc(&field), "buffer." + name + "." + std::to_string(variable));
                    const std::string fieldName = "buffer." + name + "." + field.Name;
                    D3D11_SHADER_TYPE_DESC type{};
                    Check(value->GetType()->GetDesc(&type), fieldName);
                    lines.push_back(fieldName + "=" + std::to_string(field.StartOffset) + "," +
                        std::to_string(field.Size) + "," + DescribeConstantType(type));
                }
            }
            else if (resource.Type == D3D_SIT_TEXTURE && resource.Dimension == D3D_SRV_DIMENSION_TEXTURE2D &&
                resource.ReturnType == D3D_RETURN_TYPE_FLOAT)
            {
                lines.push_back("resource." + name + "=t" + point + "texture2D-float");
            }
            else if (resource.Type == D3D_SIT_UAV_RWBYTEADDRESS)
            {
                lines.push_back("resource." + name + "=u" + point + "raw-uav");
            }
            else if (resource.Type == D3D_SIT_SAMPLER)
            {
                lines.push_back("resource." + name + "=s" + point +
                    ((resource.uFlags & D3D_SIF_COMPARISON_SAMPLER) != 0 ? "comparison-sampler" : "sampler"));
            }
            else
            {
                lines.push_back("resource." + name + "=unsupported," + point + std::to_string(resource.Type));
            }
        }
        if (profile.starts_with("cs_"))
        {
            UINT x = 0;
            UINT y = 0;
            UINT z = 0;
            reflection->GetThreadGroupSize(&x, &y, &z);
            lines.push_back("threads=" + std::to_string(x) + "," + std::to_string(y) + "," + std::to_string(z));
        }
        if (profile.starts_with("vs_"))
        {
            for (UINT index = 0; index < shader.InputParameters; ++index)
            {
                D3D11_SIGNATURE_PARAMETER_DESC input{};
                Check(reflection->GetInputParameterDesc(index, &input), "input " + std::to_string(index));
                const std::string mask = input.Mask == 1 ? "1" : input.Mask == 3 ? "2" :
                    input.Mask == 7 ? "3" : input.Mask == 15 ? "4" : "unsupported";
                const std::string type = input.ComponentType == D3D_REGISTER_COMPONENT_FLOAT32 ? "float" :
                    std::to_string(input.ComponentType);
                lines.push_back("input." + std::string(input.SemanticName) + "." +
                    std::to_string(input.SemanticIndex) + "=" + type + mask);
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

    std::uint64_t IdentifyCompiler()
    {
        const HMODULE compiler = GetModuleHandleW(L"d3dcompiler_47.dll");
        if (compiler == nullptr)
        {
            throw std::runtime_error("could not identify the Windows SDK HLSL compiler module");
        }
        std::wstring path(32768, L'\0');
        const DWORD length = GetModuleFileNameW(compiler, path.data(), static_cast<DWORD>(path.size()));
        if (length == 0 || length >= path.size())
        {
            throw std::runtime_error("could not locate the Windows SDK HLSL compiler module");
        }
        path.resize(length);
        return Ant::Render::HashShaderText(ReadFile(path));
    }

    Ant::Render::ShaderArtifactEntry Compile(
        const std::filesystem::path& sourceRoot, const Ant::Render::BuiltinShaderDescription& description,
        std::uint64_t compilerHash)
    {
        const auto source = ReadShaderSource(sourceRoot / description.m_Source);
        const D3D_SHADER_MACRO macros[] = {
            {"ANT_TEXTURED_BASE_COLOR", description.m_DefineValue},
            {nullptr, nullptr},
        };
        ShaderIncludes includes(sourceRoot);
        ComPtr<ID3DBlob> bytecode;
        ComPtr<ID3DBlob> diagnostic;
        if (FAILED(D3DCompile(source.data(), source.size(), description.m_Source,
            description.m_DefineValue ? macros : nullptr, &includes,
            description.m_EntryPoint, description.m_Profile,
            D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3,
            0, &bytecode, &diagnostic)))
        {
            std::string message = std::string(description.m_Source) + "." +
                description.m_EntryPoint + " compilation failed";
            if (diagnostic)
            {
                message += ": " + std::string(static_cast<const char*>(diagnostic->GetBufferPointer()),
                    diagnostic->GetBufferSize());
            }
            if (!includes.m_Error.empty())
            {
                message += ": " + includes.m_Error;
            }
            throw std::runtime_error(std::move(message));
        }
        const auto* bytes = static_cast<const std::uint8_t*>(bytecode->GetBufferPointer());
        auto layout = Reflect(*bytecode.Get(), description.m_Profile);
        return {
            .m_Shader = description.m_Shader,
            .m_SourceHash = Ant::Render::HashShaderText(source),
            .m_IncludeHash = includes.Hash(),
            .m_DefineHash = description.GetDefineHash(),
            .m_CompilerHash = compilerHash,
            .m_LayoutHash = description.HashLayout(layout),
            .m_Reflection = std::move(layout),
            .m_Bytecode = {bytes, bytes + bytecode->GetBufferSize()},
        };
    }
}

int wmain(int argc, wchar_t** argv)
{
    try
    {
        if (argc != 3)
        {
            std::cerr << "usage: AntShaderBuild <shader-source-root> <artifact-file>\n";
            return 2;
        }

        const auto compilerHash = IdentifyCompiler();
        std::vector<Ant::Render::ShaderArtifactEntry> entries;
        for (const auto& shader : Ant::Render::DescribeBuiltinShaders())
        {
            entries.push_back(Compile(argv[1], shader, compilerHash));
        }
        Ant::Render::WriteBuiltinShaderArtifact(argv[2], entries);
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
