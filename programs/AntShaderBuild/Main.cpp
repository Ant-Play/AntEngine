#include "ShaderArtifact.h"
#include "ProjectShaderCompiler.h"

#include <Windows.h>
#include <d3d11shader.h>
#include <d3d12shader.h>
#include <d3dcompiler.h>
#include <dxcapi.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <future>
#include <thread>
#include <iostream>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <type_traits>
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

    std::string DescribeConstantType(const auto& type)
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

    template <bool Sm6, class Reflection>
    std::string ReflectEntry(Reflection& reflection, const Ant::Render::BuiltinShaderDescription& description)
    {
        const std::string_view profile = description.m_Profile;
        std::conditional_t<Sm6, D3D12_SHADER_DESC, D3D11_SHADER_DESC> shader{};
        Check(reflection.GetDesc(&shader), "entry point");
        std::vector<std::string> lines;
        for (UINT index = 0; index < shader.BoundResources; ++index)
        {
            std::conditional_t<Sm6, D3D12_SHADER_INPUT_BIND_DESC, D3D11_SHADER_INPUT_BIND_DESC> resource{};
            Check(reflection.GetResourceBindingDesc(index, &resource), "resource " + std::to_string(index));
            const std::string name(resource.Name);
            if constexpr (Sm6)
                if (resource.Space != 0)
                    throw std::runtime_error("shader artifact layout mismatch for register space of " + name);
            const std::string point = std::to_string(resource.BindPoint) + "," + std::to_string(resource.BindCount) + ",";
            if (resource.Type == D3D_SIT_CBUFFER)
            {
                lines.push_back("resource." + name + "=b" + point + "cbuffer");
                const auto buffer = reflection.GetConstantBufferByName(resource.Name);
                std::conditional_t<Sm6, D3D12_SHADER_BUFFER_DESC, D3D11_SHADER_BUFFER_DESC> bufferDescription{};
                Check(buffer->GetDesc(&bufferDescription), "buffer." + name);
                lines.push_back("buffer." + name + "=" + std::to_string(bufferDescription.Size));
                for (UINT variable = 0; variable < bufferDescription.Variables; ++variable)
                {
                    const auto value = buffer->GetVariableByIndex(variable);
                    std::conditional_t<Sm6, D3D12_SHADER_VARIABLE_DESC, D3D11_SHADER_VARIABLE_DESC> field{};
                    Check(value->GetDesc(&field), "buffer." + name + "." + std::to_string(variable));
                    const std::string fieldName = "buffer." + name + "." + field.Name;
                    std::conditional_t<Sm6, D3D12_SHADER_TYPE_DESC, D3D11_SHADER_TYPE_DESC> type{};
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
            else if (resource.Type == D3D_SIT_BYTEADDRESS)
            {
                lines.push_back("resource." + name + "=t" + point + "raw-srv");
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
            reflection.GetThreadGroupSize(&x, &y, &z);
            lines.push_back("threads=" + std::to_string(x) + "," + std::to_string(y) + "," + std::to_string(z));
        }
        using Ant::Render::BuiltinShader;
        if (description.m_Shader == BuiltinShader::SurfaceStorePixel ||
            description.m_Shader == BuiltinShader::SurfaceStoreTexturedPixel ||
            description.m_Shader == BuiltinShader::SurfaceStoreVirtualPixel ||
            description.m_Shader == BuiltinShader::SurfaceResolvePixel)
        {
            for (UINT index = 0; index < shader.OutputParameters; ++index)
            {
                std::conditional_t<Sm6, D3D12_SIGNATURE_PARAMETER_DESC, D3D11_SIGNATURE_PARAMETER_DESC> output{};
                Check(reflection.GetOutputParameterDesc(index, &output), "output " + std::to_string(index));
                const bool rgba = output.SystemValueType == D3D_NAME_TARGET && output.Mask == 15 &&
                    output.ComponentType == D3D_REGISTER_COMPONENT_FLOAT32;
                lines.push_back("output.SV_Target." + std::to_string(output.SemanticIndex) +
                    (rgba ? "=float4" : "=unsupported"));
            }
        }
        if (profile.starts_with("vs_"))
        {
            for (UINT index = 0; index < shader.InputParameters; ++index)
            {
                std::conditional_t<Sm6, D3D12_SIGNATURE_PARAMETER_DESC, D3D11_SIGNATURE_PARAMETER_DESC> input{};
                Check(reflection.GetInputParameterDesc(index, &input), "input " + std::to_string(index));
                const std::string mask = input.Mask == 1 ? "1" : input.Mask == 3 ? "2" :
                    input.Mask == 7 ? "3" : input.Mask == 15 ? "4" : "unsupported";
                const std::string type = input.ComponentType == D3D_REGISTER_COMPONENT_FLOAT32 ? "float" :
                    input.ComponentType == D3D_REGISTER_COMPONENT_UINT32 ? "uint" :
                    std::to_string(input.ComponentType);
                const char* semantic = input.SystemValueType == D3D_NAME_VERTEX_ID
                    ? "SV_VertexID" : input.SystemValueType == D3D_NAME_INSTANCE_ID
                    ? "SV_InstanceID" : input.SemanticName;
                lines.push_back("input." + std::string(semantic) + "." +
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

    std::string Reflect(ID3DBlob& bytecode, const Ant::Render::BuiltinShaderDescription& description)
    {
        ComPtr<ID3D11ShaderReflection> reflection;
        Check(D3DReflect(bytecode.GetBufferPointer(), bytecode.GetBufferSize(),
            IID_PPV_ARGS(&reflection)), "entry point");
        using Ant::Render::BuiltinShader;
        const bool earlyVirtualTexture = description.m_Shader == BuiltinShader::OpaqueVirtualTexturedBasePassPixel ||
            description.m_Shader == BuiltinShader::StandardVirtualSurfacePixel ||
            description.m_Shader == BuiltinShader::SurfaceStoreVirtualPixel;
        if (earlyVirtualTexture || description.m_Shader == BuiltinShader::VirtualTexturedBasePassPixel)
        {
            const bool hasEarlyDepth = (reflection->GetRequiresFlags() & D3D_SHADER_REQUIRES_EARLY_DEPTH_STENCIL) != 0;
            if (hasEarlyDepth != earlyVirtualTexture)
                throw std::runtime_error(std::string(description.m_EntryPoint) + " has an unexpected early depth flag");
        }
        return ReflectEntry<false>(*reflection.Get(), description);
    }

    class DxcIncludes final : public IDxcIncludeHandler
    {
    public:
        DxcIncludes(const std::filesystem::path& root, IDxcUtils& utils)
            : m_Root(std::filesystem::canonical(root)), m_Utils(utils)
        {
        }
        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** object) override
        {
            if (!object)
                return E_POINTER;
            *object = nullptr;
            if (iid != __uuidof(IUnknown) && iid != __uuidof(IDxcIncludeHandler))
                return E_NOINTERFACE;
            *object = static_cast<IDxcIncludeHandler*>(this);
            AddRef();
            return S_OK;
        }
        ULONG STDMETHODCALLTYPE AddRef() override { return ++m_References; }
        ULONG STDMETHODCALLTYPE Release() override
        {
            const ULONG count = --m_References;
            if (!count)
                delete this;
            return count;
        }
        HRESULT STDMETHODCALLTYPE LoadSource(LPCWSTR filename, IDxcBlob** source) override
        {
            if (!filename || !source)
                return E_INVALIDARG;
            *source = nullptr;
            try
            {
                const auto absolute = std::filesystem::canonical(m_Root / filename);
                const auto relative = absolute.lexically_relative(m_Root);
                if (relative.empty() || *relative.begin() == L"..")
                    return E_INVALIDARG;
                auto [it, added] = m_Files.try_emplace(relative);
                if (added)
                    it->second = ReadShaderSource(absolute);
                ComPtr<IDxcBlobEncoding> blob;
                const auto hr = m_Utils.CreateBlob(it->second.data(), static_cast<UINT32>(it->second.size()),
                    DXC_CP_UTF8, &blob);
                if (SUCCEEDED(hr))
                    *source = blob.Detach();
                return hr;
            }
            catch (...)
            {
                return E_FAIL;
            }
        }
        std::uint64_t Hash() const
        {
            std::string identity;
            for (const auto& [path, source] : m_Files)
            {
                identity.append(path.generic_string()).push_back('\0');
                identity.append(std::to_string(Ant::Render::HashShaderText(source))).push_back('\n');
            }
            return Ant::Render::HashShaderText(identity);
        }

    private:
        std::atomic<ULONG> m_References{1};
        std::filesystem::path m_Root;
        IDxcUtils& m_Utils;
        std::map<std::filesystem::path, std::string> m_Files;
    };

    class DxcCompiler final
    {
    public:
        explicit DxcCompiler(const std::filesystem::path& path)
        {
            const auto library = std::filesystem::canonical(path);
            const auto validator = library.parent_path() / "dxil.dll";
            m_Hash = Ant::Render::HashShaderText(ReadFile(library));
            if (std::filesystem::is_regular_file(validator))
            {
                const auto validatorHash = Ant::Render::HashShaderText(ReadFile(validator));
                m_Hash = Ant::Render::HashShaderText(std::to_string(m_Hash) + "\n" + std::to_string(validatorHash));
                m_Validator = Open(validator);
            }
            m_Library = Open(library);
            const auto create = reinterpret_cast<DxcCreateInstanceProc>(
                GetProcAddress(static_cast<HMODULE>(m_Library.get()), "DxcCreateInstance"));
            if (!create)
                throw std::runtime_error("DXC library has no DxcCreateInstance export");
            Check(create(CLSID_DxcUtils, IID_PPV_ARGS(&m_Utils)), "DXC utilities");
            Check(create(CLSID_DxcCompiler, IID_PPV_ARGS(&m_Compiler)), "DXC compiler");
        }

        void Compile(const std::filesystem::path& root,
                     const Ant::Render::BuiltinShaderDescription& description,
                     Ant::Render::ShaderArtifactEntry& entry)
        {
            const auto source = ReadShaderSource(root / description.m_Source);
            const DxcBuffer buffer{source.data(), source.size(), DXC_CP_UTF8};
            const std::string_view narrowEntry(description.m_EntryPoint);
            const std::wstring entryPoint(narrowEntry.begin(), narrowEntry.end());
            const std::wstring profile{static_cast<wchar_t>(description.m_Profile[0]), L's', L'_', L'6', L'_', L'0'};
            const auto directory = std::filesystem::canonical(root).wstring();
            std::array arguments{
                L"-E", entryPoint.c_str(), L"-T", profile.c_str(), L"-I", directory.c_str(),
                L"-Ges", L"-O3", L"-HV", L"2016",
                L"-D", description.m_DefineValue && description.m_DefineValue[0] == '1'
                    ? L"ANT_TEXTURED_BASE_COLOR=1" : L"ANT_TEXTURED_BASE_COLOR=0",
                L"-D", description.m_bSkinned ? L"ANT_SKINNED_MESH=1" : L"ANT_SKINNED_MESH=0",
                L"-D", description.m_bVirtualTexture ? L"ANT_VIRTUAL_TEXTURE=1" : L"ANT_VIRTUAL_TEXTURE=0",
            };
            auto* includes = new DxcIncludes(root, *m_Utils.Get());
            ComPtr<IDxcIncludeHandler> ownership;
            ownership.Attach(includes);
            ComPtr<IDxcResult> result;
            Check(m_Compiler->Compile(&buffer, arguments.data(), static_cast<UINT32>(arguments.size()),
                includes, IID_PPV_ARGS(&result)), "DXC compile invocation");
            HRESULT status = E_FAIL;
            Check(result->GetStatus(&status), "DXC compile result");
            if (FAILED(status))
            {
                ComPtr<IDxcBlobUtf8> message;
                result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&message), nullptr);
                throw std::runtime_error(std::string("SM6 compilation failed for ") + description.m_Source +
                    (message && message->GetStringLength() ? " " + std::string(message->GetStringPointer()) : ""));
            }
            ComPtr<IDxcBlob> object, metadata;
            Check(result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&object), nullptr), "DXC shader object");
            Check(result->GetOutput(DXC_OUT_REFLECTION, IID_PPV_ARGS(&metadata), nullptr), "DXC shader layout");
            if (!object || !metadata)
                throw std::runtime_error("DXC did not emit shader bytecode and layout");
            const DxcBuffer reflected{metadata->GetBufferPointer(), metadata->GetBufferSize(), 0};
            ComPtr<ID3D12ShaderReflection> reflection;
            Check(m_Utils->CreateReflection(&reflected, IID_PPV_ARGS(&reflection)), "DXC shader reflection");
            const auto layout = ReflectEntry<true>(*reflection.Get(), description);
            if (layout != entry.m_Reflection)
                throw std::runtime_error(std::string("SM6 shader artifact layout mismatch for ") + description.m_Source +
                    "." + description.m_EntryPoint + "\nExpected:\n" + entry.m_Reflection + "Reflected:\n" + layout);
            const auto* bytes = static_cast<const std::uint8_t*>(object->GetBufferPointer());
            entry.m_Sm6Bytecode.assign(bytes, bytes + object->GetBufferSize());
            entry.m_Sm6CompilerHash = m_Hash;
            entry.m_Sm6IncludeHash = includes->Hash();
        }

    private:
        struct FreeLibraryHandle
        {
            void operator()(void* library) const noexcept { FreeLibrary(static_cast<HMODULE>(library)); }
        };
        using Library = std::unique_ptr<void, FreeLibraryHandle>;
        static Library Open(const std::filesystem::path& path)
        {
            Library result(LoadLibraryExW(path.c_str(), nullptr,
                LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS));
            if (!result)
            {
                const auto error = GetLastError();
                throw std::runtime_error("could not load offline DXC library " + path.string() +
                    " (Win32 error " + std::to_string(error) + ")");
            }
            return result;
        }
        Library m_Validator;
        Library m_Library;
        ComPtr<IDxcUtils> m_Utils;
        ComPtr<IDxcCompiler3> m_Compiler;
        std::uint64_t m_Hash = 0;
    };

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
            {"ANT_TEXTURED_BASE_COLOR", description.m_DefineValue ? description.m_DefineValue : "0"},
            {"ANT_SKINNED_MESH", description.m_bSkinned ? "1" : "0"},
            {"ANT_VIRTUAL_TEXTURE", description.m_bVirtualTexture ? "1" : "0"},
            {nullptr, nullptr},
        };
        ShaderIncludes includes(sourceRoot);
        ComPtr<ID3DBlob> bytecode;
        ComPtr<ID3DBlob> diagnostic;
        if (FAILED(D3DCompile(source.data(), source.size(), description.m_Source,
            macros, &includes,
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
        auto layout = Reflect(*bytecode.Get(), description);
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
        if (argc == 5 && std::wstring_view(argv[1]) == L"--project")
        {
            const auto build = Ant::Render::BuildProjectShaderPack(argv[2], argv[3], argv[4]);
            if (!build)
            {
                std::cerr << build.GetError() << '\n';
                return 1;
            }
            return 0;
        }
        if (argc != 3 && argc != 4)
        {
            std::cerr << "usage: AntShaderBuild <shader-source-root> <artifact-file> [dxcompiler.dll]\n"
                         "       AntShaderBuild --project <project-root> <shader-cache-root> <output-shader-directory>\n";
            return 2;
        }

        const auto compilerHash = IdentifyCompiler();
        // Give each worker its own compiler and include handler. The table
        // and diagnostic order remain deterministic regardless of task order.
        const auto shaders = Ant::Render::DescribeBuiltinShaders();
        std::vector<Ant::Render::ShaderArtifactEntry> entries(shaders.size());
        std::vector<std::exception_ptr> errors(shaders.size());
        std::atomic<std::size_t> next{0};
        const auto compileBatch = [&]() {
            std::optional<DxcCompiler> dxc;
            if (argc == 4)
                dxc.emplace(argv[3]);
            for (;;)
            {
                const auto i = next.fetch_add(1, std::memory_order_relaxed);
                if (i >= shaders.size()) break;
                try
                {
                    auto entry = Compile(argv[1], shaders[i], compilerHash);
                    if (dxc)
                        dxc->Compile(argv[1], shaders[i], entry);
                    entries[i] = std::move(entry);
                }
                catch (...)
                {
                    errors[i] = std::current_exception();
                }
            }
        };
        // Bound peak memory on editor machines and in multi-config CI.
        const auto concurrency = std::clamp(std::thread::hardware_concurrency() / 2u, 1u, 4u);
        std::vector<std::future<void>> workers;
        for (unsigned i = 1; i < concurrency; ++i)
            workers.push_back(std::async(std::launch::async, compileBatch));
        compileBatch();
        for (auto& worker : workers) worker.get();
        for (const auto& error : errors)
            if (error) std::rethrow_exception(error);
        Ant::Render::WriteBuiltinShaderArtifact(argv[2], entries);
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
