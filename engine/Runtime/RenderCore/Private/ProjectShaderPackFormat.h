#pragma once

#include "ProjectShaderPack.h"
#include "Serialization/Json.h"

namespace Ant::Render::ProjectShaderPackDetail
{
    namespace fs = std::filesystem;
    using Ant::Json::Value;
    using Ant::Json::ValueType;
    inline constexpr std::string_view ArtifactAbi = "hlsl-dxbc-5.1-strict-opt3-v1";

    const Value& RequireField(const Value& object, std::string_view name, ValueType type);
    const std::string& Text(const Value& object, std::string_view name);
    std::uint64_t Number(const Value& object, std::string_view name);
    std::string ReadFile(const fs::path& path);
    std::string AsUtf8(const fs::path& path);
    fs::path CheckedChild(const fs::path& root, const std::string& relative);
    Value ParseManifest(const fs::path& path, const std::string& bytes);
    RHI::ShaderStage ParseStage(std::string_view token);
    void ValidateName(std::string_view name);
    std::vector<ProjectRasterPass> ReadRasterPasses(const Value& manifest, const std::vector<ProjectShaderStage>& stages);
    std::string ReadPublishedBytecode(const fs::path& artifactRoot, const Value& stage);
}
