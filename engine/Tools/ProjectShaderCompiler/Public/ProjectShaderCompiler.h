#pragma once

#include "ProjectShaderPack.h"

namespace Ant::RHI
{
    struct ShaderFileDependency
    {
        std::filesystem::path m_Path;
        std::uint64_t m_ContentHash = 0;
    };

    // Compilation records the precise files opened by the HLSL include handler.
    [[nodiscard]] std::vector<std::byte> CompileShaderFile(
        const std::filesystem::path& file, std::string_view entryPoint, ShaderStage stage,
        std::vector<ShaderFileDependency>* dependencies = nullptr,
        const std::filesystem::path& includeRoot = {});
    [[nodiscard]] std::uint64_t GetShaderCompilerIdentity();
}

namespace Ant::Render
{
    // Publishes a manifest only after all referenced bytecode has compiled and been written.
    [[nodiscard]] Ant::Status BuildProjectShaderPack(const std::filesystem::path& projectRoot,
        const std::filesystem::path& shaderCacheRoot, const std::filesystem::path& outputShaderDirectory);
}
