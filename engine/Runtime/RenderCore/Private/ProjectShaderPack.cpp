#include "ProjectShaderPackFormat.h"

#include "IO/NativeIoPath.h"
#include "ShaderArtifact.h"

#include <fstream>
#include <set>
#include <stdexcept>

namespace Ant::Render::ProjectShaderPackDetail
{
    namespace
    {
        constexpr std::size_t MaxShaderFileBytes = 16u * 1024u * 1024u;
    }

    const Value& RequireField(const Value& object, std::string_view name, ValueType type)
    {
        if (object.GetType() == ValueType::Object)
        {
            const auto& fields = object.GetObject();
            const auto field = fields.find(name);
            if (field != fields.end() && field->second.GetType() == type)
                return field->second;
        }
        throw std::invalid_argument("Project shader manifest field is missing or has the wrong type: " + std::string(name));
    }

    const std::string& Text(const Value& object, std::string_view name)
    {
        return RequireField(object, name, ValueType::String).GetString();
    }

    std::uint64_t Number(const Value& object, std::string_view name)
    {
        if (object.GetType() == ValueType::Object)
        {
            const auto found = object.GetObject().find(name);
            if (found != object.GetObject().end())
            {
                const auto& field = found->second;
                if (field.IsUnsignedInteger()) return field.GetUnsignedInteger();
                if (field.GetType() == ValueType::Integer && field.GetInteger() >= 0)
                    return static_cast<std::uint64_t>(field.GetInteger());
            }
        }
        throw std::invalid_argument("Project shader manifest field is not a nonnegative integer: " + std::string(name));
    }

    std::string ReadFile(const fs::path& path)
    {
        std::ifstream input(Ant::Core::ToNativeIoPath(path), std::ios::binary | std::ios::ate);
        const auto size = input.tellg();
        if (size < 0 || size > MaxShaderFileBytes)
            throw std::runtime_error("Could not open or invalid size for project shader file: " + path.string());
        std::string bytes(static_cast<std::size_t>(size), '\0');
        input.seekg(0);
        if (!input.read(bytes.data(), static_cast<std::streamsize>(size)))
            throw std::runtime_error("Could not read project shader file: " + path.string());
        return bytes;
    }

    std::string AsUtf8(const fs::path& path)
    {
        const auto name = path.generic_u8string();
        return {reinterpret_cast<const char*>(name.data()), name.size()};
    }

    fs::path CheckedChild(const fs::path& root, const std::string& relative)
    {
        const auto leaf = fs::u8path(relative);
        if (leaf.empty() || leaf.has_root_path() || leaf.has_root_name())
            throw std::invalid_argument("Invalid relative project shader path: " + relative);
        for (const auto& component : leaf)
            if (component == ".." || component == ".")
                throw std::invalid_argument("Project shader path traverses a directory: " + relative);
        const auto full = fs::canonical(root / leaf);
        const auto local = full.lexically_relative(root);
        if (local.empty() || local.has_root_path() || *local.begin() == ".." || !fs::is_regular_file(full))
            throw std::invalid_argument("Project shader path is outside the shader directory: " + relative);
        return full;
    }

    Value ParseManifest(const fs::path& path, const std::string& bytes)
    {
        auto parsed = Ant::Json::Parse(bytes, AsUtf8(path));
        if (!parsed)
            throw std::invalid_argument("Invalid project shader manifest: " + path.string() + " / " + parsed.GetError().m_Message);
        auto value = std::move(parsed.GetValue());
        if (Number(value, "version") != 1)
            throw std::invalid_argument("Unsupported project shader manifest version: " + path.string());
        return value;
    }

    RHI::ShaderStage ParseStage(std::string_view token)
    {
        if (token == "vertex") return RHI::ShaderStage::Vertex;
        if (token == "pixel") return RHI::ShaderStage::Pixel;
        if (token == "compute") return RHI::ShaderStage::Compute;
        throw std::invalid_argument("Unrecognized project shader stage: " + std::string(token));
    }

    void ValidateName(std::string_view name)
    {
        if (name.empty() || name.size() > 96 || !std::ranges::all_of(name, [](char c)
            { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_'; }))
            throw std::invalid_argument("Invalid project shader or raster pass name: " + std::string(name));
    }

    std::vector<ProjectRasterPass> ReadRasterPasses(const Value& manifest, const std::vector<ProjectShaderStage>& stages)
    {
        if (manifest.GetType() != ValueType::Object || !manifest.GetObject().contains("raster")) return {};
        std::vector<ProjectRasterPass> result;
        std::set<std::string> names;
        for (const auto& value : RequireField(manifest, "raster", ValueType::Array).GetArray())
        {
            ProjectRasterPass pass{Text(value, "name"), Text(value, "vertex"), Text(value, "pixel")};
            ValidateName(pass.m_Name);
            const auto vertex = std::ranges::find(stages, pass.m_VertexStage, &ProjectShaderStage::m_Name);
            const auto pixel = std::ranges::find(stages, pass.m_PixelStage, &ProjectShaderStage::m_Name);
            if (!names.insert(pass.m_Name).second || vertex == stages.end() || vertex->m_Stage != RHI::ShaderStage::Vertex ||
                pixel == stages.end() || pixel->m_Stage != RHI::ShaderStage::Pixel)
                throw std::invalid_argument("Project raster pass has duplicate name or invalid vertex/pixel stage: " + pass.m_Name);
            result.push_back(std::move(pass));
        }
        return result;
    }

    std::string ReadPublishedBytecode(const fs::path& artifactRoot, const Value& stage)
    {
        const auto& file = Text(stage, "file");
        const auto expectedHash = Number(stage, "bytecodeHash");
        if (file != std::to_string(expectedHash) + ".dxbc")
            throw std::invalid_argument("Invalid project shader artifact identity: " + file);
        auto bytes = ReadFile(CheckedChild(artifactRoot, file));
        if (bytes.empty() || HashShaderText(bytes) != expectedHash)
            throw std::invalid_argument("Project shader bytecode hash mismatch: " + file);
        return bytes;
    }

}

namespace Ant::Render
{
    using namespace ProjectShaderPackDetail;

    const ProjectShaderStage& ProjectShaderPack::FindStage(std::string_view name) const
    {
        const auto stage = std::ranges::find(m_Stages, name, &ProjectShaderStage::m_Name);
        if (stage == m_Stages.end()) throw std::invalid_argument("Unknown project shader stage: " + std::string(name));
        return *stage;
    }

    ProjectShaderPack LoadProjectShaderPack(const fs::path& shaderDirectory)
    {
        const auto file = shaderDirectory / ProjectShaderManifest;
        if (!fs::exists(file)) return {};
        const auto root = fs::canonical(shaderDirectory);
        const auto bytes = ReadFile(file);
        const auto manifest = ParseManifest(file, bytes);
        if (Text(manifest, "format") != ArtifactAbi)
            throw std::invalid_argument("Project shader package has an unsupported bytecode format");
        ProjectShaderPack pack;
        pack.m_ManifestHash = HashShaderText(bytes);
        std::set<std::string> names;
        for (const auto& variant : RequireField(manifest, "stages", ValueType::Array).GetArray())
        {
            const auto& name = Text(variant, "name");
            ValidateName(name);
            if (!names.insert(name).second) throw std::invalid_argument("Duplicate cooked project shader stage: " + name);
            const auto binary = ReadPublishedBytecode(root, variant);
            const auto view = std::as_bytes(std::span(binary.data(), binary.size()));
            pack.m_Stages.push_back({name, ParseStage(Text(variant, "stage")), {view.begin(), view.end()}});
        }
        pack.m_RasterPasses = ReadRasterPasses(manifest, pack.m_Stages);
        return pack;
    }
}
