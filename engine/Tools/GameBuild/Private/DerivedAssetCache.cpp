#include "GameBuild.h"
#include "AssetImporter.h"
#include "IO/NativeIoPath.h"
#include "Serialization/Json.h"

#include <fstream>
#include <set>
#include <stdexcept>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#undef GetObject
#endif

namespace Ant::GameBuild
{
    namespace fs = std::filesystem;
    using namespace Ant::Asset;
    using Ant::Core::ToNativeIoPath;
    using Ant::Game::ComputeContentSha256;
    using Ant::Json::Value;
    using Ant::Json::ValueType;

    namespace
    {
        std::string Read(const fs::path& file)
        {
            auto bytes = ReadAssetSourceFile(ToNativeIoPath(file));
            if (!bytes)
                throw std::runtime_error(bytes.GetError());
            return std::move(bytes.GetValue());
        }

        const Value& Get(const Value& object, std::string_view field, ValueType type)
        {
            if (object.GetType() == ValueType::Object)
            {
                const auto match = object.GetObject().find(field);
                if (match != object.GetObject().end() && match->second.GetType() == type)
                    return match->second;
            }
            throw std::runtime_error("invalid or missing cook field " + std::string(field));
        }

        std::optional<CookedAsset> ReadRecord(const fs::path& file, const std::string& key)
        {
            auto read = ReadAssetSourceFile(ToNativeIoPath(file));
            if (!read)
                return std::nullopt;
            const auto& bytes = read.GetValue();
            if (bytes.size() < 67 || bytes[64] != '\n')
                return std::nullopt;
            const std::string_view body(bytes.data() + 65, bytes.size() - 65);
            if (ComputeContentSha256(body) != bytes.substr(0, 64))
                return std::nullopt;
            const auto separator = body.find('\n');
            if (separator == std::string_view::npos)
                return std::nullopt;
            const auto header = Ant::Json::Parse(body.substr(0, separator), "derived asset record");
            if (!header)
                return std::nullopt;
            try
            {
                if (Get(header.GetValue(), "Key", ValueType::String).GetString() != key)
                    return std::nullopt;
                CookedAsset result;
                for (const auto& entry :
                     Get(header.GetValue(), "Dependencies", ValueType::Array).GetArray())
                {
                    const auto& pair = entry.GetArray();
                    if (pair.size() != 2)
                        return std::nullopt;
                    auto ref = AssetReference::Parse(pair[0].GetString());
                    auto type = ParseAssetType(pair[1].GetString());
                    if (!ref || !type || !ref.GetValue().IsValid())
                        return std::nullopt;
                    result.m_Dependencies.push_back({std::move(ref.GetValue()), type.GetValue()});
                }
                result.m_Bytes.assign(body.substr(separator + 1));
                return result;
            }
            catch (const std::exception&)
            {
                return std::nullopt;
            }
        }

        void StoreRecord(const fs::path& file, const std::string& key, const CookedAsset& asset)
        {
            Value::Array deps;
            for (const auto& dep : asset.m_Dependencies)
                deps.push_back(
                    Value::FromArray({Value::FromString(dep.m_Reference.ToSerializedString()),
                                      Value::FromString(AssetTypeToString(dep.m_ExpectedType))}));
            std::string body = Ant::Json::Write(
                Value::FromObject({{"Key", Value::FromString(key)},
                                   {"Dependencies", Value::FromArray(std::move(deps))}}),
                false);
            body.push_back('\n');
            body += asset.m_Bytes;
            const auto temporary = file.parent_path() / (Guid::NewGuid().ToString() + ".tmp");
            try
            {
                std::ofstream output(ToNativeIoPath(temporary), std::ios::binary | std::ios::trunc);
                output << ComputeContentSha256(body) << '\n';
                output.write(body.data(), static_cast<std::streamsize>(body.size()));
                output.close();
                if (!output)
                    throw std::runtime_error("could not finish cached asset");
#if defined(_WIN32)
                if (!MoveFileExW(ToNativeIoPath(temporary).c_str(), ToNativeIoPath(file).c_str(),
                                 MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
                    throw std::runtime_error("could not publish cached asset " + key);
#else
                fs::rename(temporary, file);
#endif
            }
            catch (...)
            {
                std::error_code ignored;
                fs::remove(ToNativeIoPath(temporary), ignored);
                throw;
            }
        }

        void AddKeyField(std::string& key, std::string_view field)
        {
            key += std::to_string(field.size());
            key.push_back(':');
            key += field;
        }
    } // namespace

    DerivedAssetCache::DerivedAssetCache(fs::path directory) : m_Directory(std::move(directory))
    {
        fs::create_directories(ToNativeIoPath(m_Directory));
        m_ToolHash = ComputeContentSha256(Read(Game::GetExecutablePath()));
    }

    fs::path DefaultCacheDirectory(const fs::path& projectRoot)
    {
        return projectRoot / "Saved" / "DerivedData" / "Cook";
    }

    CookedAsset DerivedAssetCache::GetOrBuild(const AssetData& asset, std::string_view sourceHash,
                                              std::string_view metadataHash,
                                              const std::function<CookedAsset()>& build)
    {
        std::string key = "Ant cooked native asset v2";
        AddKeyField(key, m_ToolHash);
        AddKeyField(key, asset.m_Path.ToString());
        AddKeyField(key, asset.m_Id.ToString());
        AddKeyField(key, AssetTypeToString(asset.m_Type));
        AddKeyField(key, sourceHash);
        AddKeyField(key, metadataHash);
        for (const auto& [name, value] : asset.m_Tags)
        {
            AddKeyField(key, name);
            AddKeyField(key, value);
        }
        for (const auto& ref : asset.m_Dependencies)
            AddKeyField(key, ref.ToSerializedString());
        key = ComputeContentSha256(key);
        const auto file = m_Directory / (key + ".asset");
        if (auto cached = ReadRecord(file, key))
        {
            ++m_Hits;
            return std::move(*cached);
        }
        auto result = build();
        StoreRecord(file, key, result);
        ++m_Builds;
        return result;
    }

    fs::path ResolveProjectInput(const fs::path& root, const std::string& text)
    {
        const fs::path relative(std::u8string(text.begin(), text.end()));
        if (text.empty() || text.find('\\') != std::string::npos ||
            text.find(':') != std::string::npos || relative.is_absolute() ||
            relative.has_root_path() || relative != relative.lexically_normal())
            throw std::runtime_error("invalid project-relative input " + text);
        for (const auto& part : relative)
            if (part.empty() || part == ".." || part == ".")
                throw std::runtime_error("invalid project input " + text);
        const auto nativeRoot = fs::canonical(ToNativeIoPath(root));
        const auto path = fs::canonical(ToNativeIoPath(root / relative));
        const auto below = path.lexically_relative(nativeRoot);
        if (below.empty() || *below.begin() == ".." || !fs::is_regular_file(path))
            throw std::runtime_error("cook source is outside project or is not a file: " + text);
        return path;
    }

    CookProfile CookProfile::Load(const fs::path& project)
    {
        auto path = project;
        path.replace_extension(".antcook");
        CookProfile result;
        if (!fs::exists(ToNativeIoPath(path)))
            return result;
        auto parsed = Ant::Json::Parse(Read(path), path.string());
        if (!parsed)
            throw std::runtime_error("invalid cook profile " + path.string());
        const auto& doc = parsed.GetValue();
        if (doc.GetType() != ValueType::Object)
            throw std::runtime_error("expected cook profile object");
        const auto& fields = doc.GetObject();
        for (const auto& [name, value] : fields)
            if (name != "Version" && name != "DeferredScenes" && name != "Files" &&
                name != "Managed")
                throw std::runtime_error("unknown cook profile field " + name);
        const auto version = fields.at("Version").ReadInt();
        if (!version || version.GetValue() != 1)
            throw std::runtime_error("unsupported cook profile version");
        if (fields.contains("DeferredScenes"))
            for (const auto& scene : Get(doc, "DeferredScenes", ValueType::Array).GetArray())
                result.m_Scenes.push_back(scene.GetString());
        if (fields.contains("Files"))
            for (const auto& item : Get(doc, "Files", ValueType::Array).GetArray())
                result.m_Files.push_back({Get(item, "Source", ValueType::String).GetString(),
                                          Get(item, "Path", ValueType::String).GetString()});
        if (fields.contains("Managed"))
        {
            const auto& entry = Get(doc, "Managed", ValueType::Object);
            auto& managed = result.m_Managed.emplace();
            managed.m_Project = Get(entry, "Project", ValueType::String).GetString();
            managed.m_Assembly = Get(entry, "Assembly", ValueType::String).GetString();
            for (const auto& item : Get(entry, "Inputs", ValueType::Array).GetArray())
                managed.m_Inputs.push_back(item.GetString());
        }
        return result;
    }
} // namespace Ant::GameBuild
