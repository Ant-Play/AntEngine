#include "ProjectShaderCompiler.h"
#include "IO/NativeIoPath.h"

#include <fstream>
#include <stdexcept>
#include <unordered_map>

#ifdef _WIN32
#include <Windows.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#endif

namespace Ant::RHI
{
#ifdef _WIN32
    namespace
    {
        namespace fs = std::filesystem;
        using Microsoft::WRL::ComPtr;

        std::uint64_t HashSource(std::span<const std::byte> bytes) noexcept
        {
            std::uint64_t hash = 14695981039346656037ull;
            for (auto byte : bytes)
            {
                hash ^= std::to_integer<std::uint8_t>(byte);
                hash *= 1099511628211ull;
            }
            return hash;
        }

        std::vector<std::byte> ReadSource(const fs::path& path)
        {
            std::ifstream input(Ant::Core::ToNativeIoPath(path), std::ios::binary | std::ios::ate);
            const auto size = input.tellg();
            if (size < 0 || size > 16 * 1024 * 1024)
                throw std::runtime_error("Unable to open shader file or file exceeds size limit: " + path.string());
            std::vector<std::byte> bytes(static_cast<std::size_t>(size));
            input.seekg(0);
            if (!input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size)))
                throw std::runtime_error("Unable to read shader file: " + path.string());
            return bytes;
        }

        class ShaderIncludes final : public ID3DInclude
        {
        public:
            ShaderIncludes(fs::path source, fs::path root, std::vector<ShaderFileDependency>* dependencies)
                : m_Source(std::move(source)), m_Root(std::move(root)), m_Dependencies(dependencies) {}

            HRESULT STDMETHODCALLTYPE Open(D3D_INCLUDE_TYPE type, LPCSTR fileName, LPCVOID parent,
                LPCVOID* data, UINT* count) noexcept override
            {
                try
                {
                    const auto parentFile = m_Open.find(parent);
                    const auto& parentPath = parentFile == m_Open.end() ? m_Source : parentFile->second.m_Path;
                    const auto requested = fs::u8path(fileName);
                    if (requested.has_root_path())
                        return E_ACCESSDENIED;
                    auto path = (type == D3D_INCLUDE_SYSTEM && !m_Root.empty() ? m_Root : parentPath.parent_path()) / requested;
                    path = fs::canonical(path);
                    if (!m_Root.empty())
                    {
                        const auto relative = path.lexically_relative(m_Root);
                        if (relative.empty() || relative.is_absolute() || *relative.begin() == "..")
                            return E_ACCESSDENIED;
                    }
                    auto bytes = ReadSource(path);
                    if (m_Dependencies)
                    {
                        const auto contentHash = HashSource(bytes);
                        const auto known = std::ranges::find(*m_Dependencies, path, &ShaderFileDependency::m_Path);
                        if (known == m_Dependencies->end())
                            m_Dependencies->push_back({path, contentHash});
                        else if (known->m_ContentHash != contentHash)
                            return E_FAIL;
                    }
                    *count = static_cast<UINT>(bytes.size());
                    if (bytes.empty())
                        bytes.resize(1);
                    *data = bytes.data();
                    m_Open.emplace(*data, Include{std::move(path), std::move(bytes)});
                    return S_OK;
                }
                catch (...)
                {
                    return E_FAIL;
                }
            }

            HRESULT STDMETHODCALLTYPE Close(LPCVOID data) noexcept override
            {
                m_Open.erase(data);
                return S_OK;
            }

        private:
            struct Include { fs::path m_Path; std::vector<std::byte> m_Bytes; };
            fs::path m_Source;
            fs::path m_Root;
            std::vector<ShaderFileDependency>* m_Dependencies;
            std::unordered_map<LPCVOID, Include> m_Open;
        };

    }
#endif

    std::vector<std::byte> CompileShaderFile(const std::filesystem::path& file, std::string_view entryPoint,
        ShaderStage stage, std::vector<ShaderFileDependency>* dependencies, const std::filesystem::path& includeRoot)
    {
#ifdef _WIN32
        const auto path = std::filesystem::canonical(file);
        const auto root = includeRoot.empty() ? includeRoot : std::filesystem::canonical(includeRoot);
        const auto bytes = ReadSource(path);
        if (dependencies)
        {
            dependencies->clear();
            dependencies->push_back({path, HashSource(bytes)});
        }
        ShaderIncludes includes(path, root, dependencies);
        const char* profile = stage == ShaderStage::Compute ? "cs_5_1" :
                              stage == ShaderStage::Vertex ? "vs_5_1" : "ps_5_1";
        const std::string entry(entryPoint);
        ComPtr<ID3DBlob> output;
        ComPtr<ID3DBlob> diagnostics;
        if (FAILED(D3DCompile(bytes.data(), bytes.size(), path.string().c_str(), nullptr, &includes, entry.c_str(),
            profile, D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &output, &diagnostics)))
        {
            const std::string detail = diagnostics ? static_cast<const char*>(diagnostics->GetBufferPointer()) :
                                                    "compiler returned no diagnostics";
            throw std::runtime_error("Shader compilation failed for " + path.string() + " / " + entry + "\n" + detail);
        }
        const auto* first = static_cast<const std::byte*>(output->GetBufferPointer());
        return {first, first + output->GetBufferSize()};
#else
        static_cast<void>(file);
        static_cast<void>(entryPoint);
        static_cast<void>(stage);
        static_cast<void>(dependencies);
        static_cast<void>(includeRoot);
        throw std::runtime_error("Project shader compilation requires the Windows HLSL compiler");
#endif
    }

    std::uint64_t GetShaderCompilerIdentity()
    {
#ifdef _WIN32
        static const auto identity = []()
        {
            const auto compiler = GetModuleHandleW(L"d3dcompiler_47.dll");
            std::wstring path(32768, L'\0');
            const auto length = compiler ? GetModuleFileNameW(compiler, path.data(), static_cast<DWORD>(path.size())) : 0;
            if (!length || length == path.size())
                throw std::runtime_error("Unable to identify the loaded project HLSL compiler");
            path.resize(length);
            return HashSource(ReadSource(fs::path(std::move(path))));
        }();
        return identity;
#else
        throw std::runtime_error("Project shader compilation requires the Windows HLSL compiler");
#endif
    }

}
