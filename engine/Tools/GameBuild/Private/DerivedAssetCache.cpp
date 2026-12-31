#include "GameBuild.h"
#include "VirtualBuilderIdentity.h"
#include "AssetImporter.h"
#include "CacheKeyLock.h"
#include "Cryptography/Sha256.h"
#include "IO/AtomicFileWriter.h"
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
                const auto payload = body.substr(separator + 1);
                const auto indexSize = Get(header.GetValue(), "VirtualIndexBytes", ValueType::Integer).GetInteger();
                const auto fallbackSize = Get(header.GetValue(), "FallbackBytes", ValueType::Integer).GetInteger();
                if (indexSize < 0 || fallbackSize < 0 || static_cast<std::uint64_t>(fallbackSize) > payload.size() ||
                    static_cast<std::uint64_t>(indexSize) > payload.size() - static_cast<std::size_t>(fallbackSize))
                    return std::nullopt;
                const auto fallback = static_cast<std::size_t>(fallbackSize);
                const auto index = static_cast<std::size_t>(indexSize);
                if ((index == 0) != (fallback + index == payload.size()))
                    return std::nullopt;
                result.m_Bytes.assign(payload.substr(0, fallback));
                result.m_VirtualIndex.assign(payload.substr(fallback, index));
                result.m_VirtualPages.assign(payload.substr(fallback + index));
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
            std::string header = Ant::Json::Write(
                Value::FromObject({{"Key", Value::FromString(key)},
                                   {"VirtualIndexBytes", Value::FromInt64(static_cast<std::int64_t>(asset.m_VirtualIndex.size()))},
                                   {"FallbackBytes", Value::FromInt64(static_cast<std::int64_t>(asset.m_Bytes.size()))},
                                   {"Dependencies", Value::FromArray(std::move(deps))}}),
                false);
            header.push_back('\n');
            const std::array<std::string_view, 4> parts{header, asset.m_Bytes, asset.m_VirtualIndex, asset.m_VirtualPages};
            Ant::Sha256Hasher hasher;
            std::uint64_t bytes = 0;
            for (const auto part : parts)
            {
                hasher.Update(std::as_bytes(std::span(part)));
                bytes += part.size();
            }
            const Ant::IO::ContentFingerprint fingerprint{bytes, hasher.Finalize()};
            const auto temporary = file.parent_path() / (Guid::NewGuid().ToString() + ".tmp");
            try
            {
                std::ofstream output(ToNativeIoPath(temporary), std::ios::binary | std::ios::trunc);
                output << fingerprint.ToHexString() << '\n';
                for (const auto part : parts)
                    output.write(part.data(), static_cast<std::streamsize>(part.size()));
                output.close();
                if (!output)
                    throw std::runtime_error("could not finish cached asset");
#if defined(_WIN32)
                // A recently closed cache file can still be held by a Windows reader.
                // Keep the completed payload and the per-key lock across short sharing delays.
                const auto source = ToNativeIoPath(temporary);
                const auto target = ToNativeIoPath(file);
                for (unsigned retry = 0; ; ++retry)
                {
                    if (MoveFileExW(source.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
                        break;
                    const auto code = GetLastError();
                    if (retry == 6 || (code != ERROR_SHARING_VIOLATION && code != ERROR_LOCK_VIOLATION &&
                                       code != ERROR_ACCESS_DENIED))
                        throw std::runtime_error("could not publish cached asset " + key +
                                                 " (Windows error " + std::to_string(code) + ")");
                    Sleep(5u << retry);
                }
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

    DerivedAssetCache::DerivedAssetCache(fs::path directory, Identity identity)
        : m_Directory(std::move(directory)), m_Identity(identity)
    {
        fs::create_directories(ToNativeIoPath(m_Directory));
        // Cooking still depends on the complete tool. The editor's virtual
        // preview builder is fully contained in AntAsset and its link inputs.
        m_ToolHash = m_Identity == Identity::EditorVirtualPreview
            ? ANT_VIRTUAL_BUILDER_FINGERPRINT : ComputeContentSha256(Read(Game::GetExecutablePath()));
    }

    fs::path DefaultCacheDirectory(const fs::path& projectRoot)
    {
        return projectRoot / "Saved" / "DerivedData" / "Cook";
    }

    static std::string RecordKey(const AssetData& asset, std::string_view sourceHash,
        std::string_view metadataHash, std::string_view outputVariant, std::string_view toolHash,
        DerivedAssetCache::Identity identity)
    {
        if (identity == DerivedAssetCache::Identity::EditorVirtualPreview &&
            (outputVariant != "virtual-pages" || (asset.m_Type != AssetType::Texture &&
             asset.m_Type != AssetType::StaticMesh)))
            throw std::invalid_argument("A virtual preview cache can only produce mesh and texture pages");
        std::string key = "Ant cooked native asset v3";
        AddKeyField(key, toolHash);
        AddKeyField(key, asset.m_Path.ToString());
        AddKeyField(key, asset.m_Id.ToString());
        AddKeyField(key, AssetTypeToString(asset.m_Type));
        AddKeyField(key, sourceHash);
        AddKeyField(key, metadataHash);
        AddKeyField(key, outputVariant);
        for (const auto& [name, value] : asset.m_Tags)
        {
            AddKeyField(key, name);
            AddKeyField(key, value);
        }
        for (const auto& ref : asset.m_Dependencies)
            AddKeyField(key, ref.ToSerializedString());
        return ComputeContentSha256(key);
    }

    std::optional<CookedAsset> DerivedAssetCache::TryReadVirtualPreview(const fs::path& directory,
        const AssetData& asset, std::string_view sourceHash, std::string_view metadataHash)
    {
        const auto key = RecordKey(asset, sourceHash, metadataHash, "virtual-pages",
            ANT_VIRTUAL_BUILDER_FINGERPRINT, Identity::EditorVirtualPreview);
        // StoreRecord installs a closed, checksummed file atomically. A miss or a
        // racing replacement is harmless here. Only GetOrBuild may repair it.
        auto result = ReadRecord(directory / (key + ".asset"), key);
        if (result)
        {
            result->m_CacheKey = key;
            result->m_CacheDisposition = "hit";
        }
        return result;
    }

    CookedAsset DerivedAssetCache::GetOrBuild(const AssetData& asset, std::string_view sourceHash,
        std::string_view metadataHash,
        const std::function<CookedAsset()>& build,
        std::string_view outputVariant)
    {
        const auto key = RecordKey(asset, sourceHash, metadataHash, outputVariant, m_ToolHash, m_Identity);
        const auto file = m_Directory / (key + ".asset");
        const CacheKeyLock lock(m_Directory / (key + ".lock"));
        if (auto cached = ReadRecord(file, key))
        {
            ++m_Hits;
            cached->m_CacheKey = key;
            cached->m_CacheDisposition = "hit";
            return std::move(*cached);
        }
        const bool repair = fs::exists(ToNativeIoPath(file));
        auto result = build();
        StoreRecord(file, key, result);
        ++m_Builds;
        result.m_CacheKey = key;
        result.m_CacheDisposition = repair ? "corrupt-record-rebuilt" : "miss";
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

    std::optional<fs::path> CookProfile::FindFileSource(const fs::path& projectRoot, std::string_view runtimePath) const
    {
        for (const auto& file : m_Files)
            if (file.m_Path == runtimePath) return ResolveProjectInput(projectRoot, file.m_Source);
        return std::nullopt;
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
