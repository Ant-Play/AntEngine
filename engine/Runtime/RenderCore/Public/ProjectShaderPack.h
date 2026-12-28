#pragma once

#include "Misc/Result.h"
#include "RHIProgrammable.h"

namespace Ant::Render
{
    inline constexpr char ProjectShaderDirectory[] = "Shaders";
    inline constexpr char ProjectShaderManifest[] = "project-shaders.json";

    struct ProjectShaderStage
    {
        std::string m_Name;
        RHI::ShaderStage m_Stage;
        std::vector<std::byte> m_Bytecode;
    };

    struct ProjectRasterPass
    {
        std::string m_Name;
        std::string m_VertexStage;
        std::string m_PixelStage;
    };

    struct ProjectShaderPack
    {
        std::vector<ProjectShaderStage> m_Stages;
        std::vector<ProjectRasterPass> m_RasterPasses;
        std::uint64_t m_ManifestHash = 0;
        [[nodiscard]] const ProjectShaderStage& FindStage(std::string_view name) const;
    };

    [[nodiscard]] ProjectShaderPack LoadProjectShaderPack(const std::filesystem::path& shaderDirectory);
}
