#include "RuntimePackage.h"

#include "AntMeshLoader.h"
#include "AssetImporter.h"
#include "Cryptography/Sha256.h"
#include "HeightfieldAsset.h"
#include "MaterialAsset.h"
#include "IO/NativeIoPath.h"
#include "ScriptProgram.h"
#include "Serialization/Json.h"
#include "VirtualAsset.h"

#include <chrono>
#include <algorithm>
#include <initializer_list>
#include <map>
#include <set>
#include <span>
#include <sstream>
#include <stdexcept>
#include <utility>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#undef GetObject
#endif

namespace Ant::Game
{
    namespace fs = std::filesystem;
    using namespace Ant::Asset;
    using Ant::Core::ToNativeIoPath;
    using Ant::Json::Value;
    using Ant::Json::ValueType;

    namespace
    {
        constexpr std::size_t MaxAssetCount = 65536;

        const Value& Field(const Value& object, std::string_view name, ValueType type)
        {
            if (object.GetType() != ValueType::Object)
            {
                throw std::runtime_error("expected object containing " + std::string(name));
            }
            const auto found = object.GetObject().find(name);
            if (found == object.GetObject().end() || found->second.GetType() != type)
            {
                throw std::runtime_error("missing or invalid package field " + std::string(name));
            }
            return found->second;
        }

        void CheckFields(const Value& object, std::initializer_list<std::string_view> names)
        {
            if (object.GetType() != ValueType::Object || object.GetObject().size() != names.size() ||
                !std::ranges::all_of(names, [&](std::string_view name) { return object.GetObject().contains(name); }))
            {
                throw std::runtime_error("unexpected fields in runtime package record");
            }
        }

        int Version(const Value& object)
        {
            if (object.GetType() != ValueType::Object || !object.GetObject().contains("Version"))
            {
                throw std::runtime_error("missing package version");
            }
            const auto version = object.GetObject().at("Version").ReadInt();
            if (!version || version.GetValue() < 1)
            {
                throw std::runtime_error("invalid package version");
            }
            return version.GetValue();
        }

        void CheckFormat(const Value& value, std::string_view format, int expectedVersion = RuntimePackageVersion)
        {
            if (Field(value, "Format", ValueType::String).GetString() != format ||
                Version(value) != expectedVersion)
            {
                throw std::runtime_error("unsupported package format or version for " + std::string(format));
            }
        }

        AssetId ReadId(const Value& value)
        {
            if (value.GetType() != ValueType::String)
            {
                throw std::runtime_error("expected an asset ID string");
            }
            const auto id = AssetId::Parse(value.GetString());
            if (!id || id.GetValue().ToString() != value.GetString())
            {
                throw std::runtime_error("invalid persistent asset ID " + value.GetString());
            }
            return id.GetValue();
        }

        RuntimeFile ReadFileEntry(const Value& value)
        {
            CheckFields(value, { "Path", "Sha256", "Version" });
            return { .m_Path = Field(value, "Path", ValueType::String).GetString(),
                .m_Sha256 = Field(value, "Sha256", ValueType::String).GetString(),
                .m_Version = Version(value) };
        }

        Value WriteFileEntry(const RuntimeFile& file)
        {
            return Value::FromObject({
                { "Path", Value::FromString(file.m_Path) },
                { "Sha256", Value::FromString(file.m_Sha256) },
                { "Version", Value::FromInt64(file.m_Version) },
            });
        }

        Value ParseJson(std::string_view text, std::string_view name)
        {
            auto result = Json::Parse(text, std::string(name));
            if (!result)
            {
                const auto& error = result.GetError();
                throw std::runtime_error(error.m_SourceName + " line " +
                    std::to_string(error.m_Line) + " " + error.m_Path + ": " + error.m_Message);
            }
            return std::move(result.GetValue());
        }

        void ValidateClosure(const RuntimeManifest& manifest)
        {
            std::map<AssetId, const RuntimeAssetEntry*> byId;
            std::set<AssetPath> paths;
            for (const auto& asset : manifest.m_Assets)
            {
                if (!byId.emplace(asset.m_Id, &asset).second || !paths.insert(asset.m_LogicalPath).second)
                {
                    throw std::runtime_error("duplicate staged asset identity " + asset.m_LogicalPath.ToString());
                }
            }

            const auto startup = byId.find(manifest.m_StartupScene);
            if (startup == byId.end() || startup->second->m_Type != AssetType::Scene)
            {
                throw std::runtime_error("startup scene ID is missing or has the wrong type");
            }

            std::vector<AssetId> roots{manifest.m_StartupScene};
            std::set<AssetId> unique{manifest.m_StartupScene};
            for (AssetId id : manifest.m_DeferredScenes)
            {
                const auto found = byId.find(id);
                if (found == byId.end() || found->second->m_Type != AssetType::Scene || !unique.insert(id).second)
                    throw std::runtime_error("invalid or duplicate deferred scene " + id.ToString());
                roots.push_back(id);
            }
            std::map<AssetId, bool> done;
            std::vector<std::pair<const RuntimeAssetEntry*, std::size_t>> stack;
            for (AssetId id : roots)
            {
                if (!done.emplace(id, false).second) continue;
                stack.emplace_back(byId.at(id), 0);
                while (!stack.empty())
                {
                    auto& [entry, index] = stack.back();
                    if (index == entry->m_Dependencies.size())
                    {
                        done.at(entry->m_Id) = true;
                        stack.pop_back();
                        continue;
                    }

                    const AssetId dependency = entry->m_Dependencies[index++];
                    const auto found = byId.find(dependency);
                    if (found == byId.end())
                    {
                        throw std::runtime_error("missing staged dependency " + dependency.ToString() +
                            " required by " + entry->m_LogicalPath.ToString());
                    }

                    const auto [state, inserted] = done.emplace(dependency, false);
                    if (inserted)
                    {
                        stack.emplace_back(found->second, 0);
                    }
                    else if (!state->second)
                    {
                        throw std::runtime_error("staged dependency cycle at " + found->second->m_LogicalPath.ToString());
                    }
                }
            }
            if (done.size() != byId.size())
                throw std::runtime_error("manifest has assets outside the declared scene dependency closures");
        }

        bool IsRegularRuntimePath(const fs::path& path, bool directory)
        {
            const auto nativePath = ToNativeIoPath(path);
            const auto status = fs::symlink_status(nativePath);
#if defined(_WIN32)
            const auto attributes = GetFileAttributesW(nativePath.c_str());
            if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0)
            {
                return false;
            }
#endif
            return directory ? fs::is_directory(status) : fs::is_regular_file(status);
        }

        std::string_view CookedExtension(AssetType type)
        {
            switch (type)
            {
            case AssetType::Scene: return ".antscene";
            case AssetType::Prefab: return ".antprefab";
            case AssetType::Material: return ".antmat";
            case AssetType::StaticMesh: return ".antmesh";
            case AssetType::Texture: return ".anttex";
            case AssetType::Heightfield: return ".antheight";
            case AssetType::Script: return ".antbc";
            default: throw std::runtime_error("asset type has no cooked representation");
            }
        }

        bool IsSupportedVersion(AssetType type, int version)
        {
            switch (type)
            {
            case AssetType::Scene: return version == 2;
            case AssetType::Script: return Ant::Script::IsSupportedScriptProgramVersion(version);
            case AssetType::StaticMesh: return version >= 1 && version <= AntMeshSkinBinaryVersion;
            case AssetType::Texture: return version == 1 || version == 2;
            case AssetType::Heightfield: return version == AntHeightfieldVersion;
            case AssetType::Material: return version >= 1 && version <= LatestMaterialFileVersion;
            case AssetType::Prefab: return version == 1;
            default: return false;
            }
        }
    }

    fs::path GetExecutablePath()
    {
#if defined(_WIN32)
        std::wstring path(32768, L'\0');
        const auto length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
        if (length == 0 || length >= path.size())
        {
            throw std::runtime_error("could not resolve executable path");
        }
        path.resize(length);
        return fs::canonical(ToNativeIoPath(fs::path(path)));
#elif defined(__linux__)
        return fs::canonical("/proc/self/exe");
#else
        throw std::runtime_error("executable discovery is unavailable on this platform");
#endif
    }

    fs::path ResolveRuntimeFile(const fs::path& root, std::string_view relativePath)
    {
        if (!root.is_absolute() || relativePath.empty() || relativePath.size() > 512)
        {
            throw std::runtime_error("invalid stage path " + std::string(relativePath));
        }

        fs::path current = root;
        while (!relativePath.empty())
        {
            const std::size_t separator = relativePath.find('/');
            const auto component = relativePath.substr(0, separator);
            const bool last = separator == std::string_view::npos;
            const bool safe = !component.empty() && component != "." && component != ".." &&
                component.back() != '.' && std::ranges::all_of(component, [](char c)
                {
                    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                        (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
                });
            if (!safe || (!last && separator + 1 == relativePath.size()))
            {
                throw std::runtime_error("invalid stage path " + std::string(relativePath));
            }

            current /= fs::path(component);
            if (!IsRegularRuntimePath(current, !last))
            {
                throw std::runtime_error("missing or redirected stage path " + current.lexically_relative(root).generic_string());
            }
            if (last)
            {
                return current;
            }
            relativePath.remove_prefix(separator + 1);
        }
        throw std::runtime_error("invalid empty stage path");
    }

    std::string ComputeContentSha256(std::string_view bytes)
    {
        const auto digest = Ant::ComputeSha256(std::as_bytes(std::span(bytes)));
        std::string text;
        text.reserve(digest.size() * 2);
        constexpr std::string_view Hex = "0123456789abcdef";
        for (const auto byte : digest)
        {
            text.push_back(Hex[byte >> 4]);
            text.push_back(Hex[byte & 0x0f]);
        }
        return text;
    }

    std::string ReadPackageFile(const fs::path& root, const RuntimeFile& file, std::size_t maxBytes)
    {
        const auto path = ResolveRuntimeFile(root, file.m_Path);
        auto read = ReadAssetSourceFile(ToNativeIoPath(path), maxBytes);
        if (!read)
        {
            throw std::runtime_error("could not read staged file " + file.m_Path);
        }
        if (ComputeContentSha256(read.GetValue()) != file.m_Sha256)
        {
            throw std::runtime_error("hash mismatch for staged file " + file.m_Path);
        }
        return std::move(read.GetValue());
    }

    int ReadCookedAssetVersion(AssetType type, std::string_view bytes)
    {
        int version = 0;
        if (type == AssetType::Scene || type == AssetType::Prefab)
        {
            const auto document = ParseJson(bytes, "cooked " + std::string(AssetTypeToString(type)));
            if (document.GetType() == ValueType::Object && document.GetObject().contains("FileVersion"))
            {
                const auto parsed = document.GetObject().at("FileVersion").ReadInt();
                if (parsed) version = parsed.GetValue();
            }
        }
        else if (type == AssetType::Script)
        {
            constexpr auto magic = Ant::Script::ScriptBytecodeMagic;
            if (bytes.starts_with(magic) && bytes.size() > magic.size())
            {
                version = static_cast<unsigned char>(bytes[magic.size()]);
            }
        }
        else if (type == AssetType::Heightfield)
        {
            if (bytes.starts_with(AntHeightfieldHeader))
                version = AntHeightfieldVersion;
        }
        else
        {
            std::istringstream header{ std::string(bytes.substr(0, 80)) };
            std::string magic;
            header >> magic >> version;
            if ((type == AssetType::StaticMesh && magic != "ANTMESH") ||
                (type == AssetType::Texture && magic != "ANTTEX") ||
                (type == AssetType::Material && magic != "AntMaterial"))
            {
                version = 0;
            }
        }
        if (!IsSupportedVersion(type, version))
        {
            throw std::runtime_error("unsupported cooked file version for " +
                std::string(AssetTypeToString(type)));
        }
        return version;
    }

    std::string MakeCookedAssetPath(AssetId id, AssetType type)
    {
        return "Assets/" + id.ToString() + std::string(CookedExtension(type));
    }

    bool IsProjectShaderPackageFile(std::string_view path) noexcept
    {
        if (path == "Shaders/project-shaders.json") return true;
        if (!path.starts_with("Shaders/") || !path.ends_with(".dxbc")) return false;
        path.remove_prefix(std::string_view("Shaders/").size());
        path.remove_suffix(std::string_view(".dxbc").size());
        return !path.empty() && path.size() <= 20 &&
            std::ranges::all_of(path, [](char c) { return c >= '0' && c <= '9'; });
    }

    RuntimeManifest ReadRuntimePackage(const fs::path& root)
    {
        const auto openStart = std::chrono::steady_clock::now();
        const auto descriptorPath = ResolveRuntimeFile(root, RuntimeDescriptorFile);
        auto descriptorText = ReadAssetSourceFile(ToNativeIoPath(descriptorPath));
        if (!descriptorText)
        {
            throw std::runtime_error("could not read the runtime descriptor");
        }
        const Value descriptor = ParseJson(descriptorText.GetValue(), RuntimeDescriptorFile);
        CheckFormat(descriptor, "AntRuntimeProject");
        CheckFields(descriptor, { "Format", "Version", "Manifest", "StartupScene" });
        RuntimeManifest manifest;
        manifest.m_StartupScene = ReadId(Field(descriptor, "StartupScene", ValueType::String));

        const RuntimeFile manifestFile = ReadFileEntry(Field(descriptor, "Manifest", ValueType::Object));
        if (manifestFile.m_Path != RuntimeManifestFile ||
            (manifestFile.m_Version != RuntimePackageVersion && manifestFile.m_Version != RuntimeStreamingManifestVersion))
        {
            throw std::runtime_error("invalid runtime manifest path or version");
        }
        auto manifestBytes = ReadPackageFile(root, manifestFile);
        manifest.m_VerifiedManifestHash = manifestFile.m_Sha256;
        manifest.m_MetadataBytes = descriptorText.GetValue().size() + manifestBytes.size();
        const Value document = ParseJson(manifestBytes, RuntimeManifestFile);
        CheckFormat(document, "AntRuntimeManifest", manifestFile.m_Version);
        const auto& fields = document.GetObject();
        if (manifestFile.m_Version == RuntimeStreamingManifestVersion)
        {
            if (fields.contains("ShaderArtifact"))
                CheckFields(document, { "Format", "Version", "Executable", "Assets", "ShaderArtifact", "DeferredScenes", "Files" });
            else
                CheckFields(document, { "Format", "Version", "Executable", "Assets", "DeferredScenes", "Files" });
            const auto& roots = Field(document, "DeferredScenes", ValueType::Array).GetArray();
            const auto& extras = Field(document, "Files", ValueType::Array).GetArray();
            if (roots.size() > MaxAssetCount || extras.size() > MaxAssetCount)
                throw std::runtime_error("too many supplementary runtime entries");
            for (const auto& item : roots) manifest.m_DeferredScenes.push_back(ReadId(item));
            std::set<std::string> paths;
            for (const auto& item : extras)
            {
                auto file = ReadFileEntry(item);
                auto key = file.m_Path;
                std::ranges::transform(key, key.begin(), [](unsigned char c) {
                    return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : static_cast<char>(c);
                });
                if ((!file.m_Path.starts_with("Game/") && !file.m_Path.starts_with("dotnet/") && !IsProjectShaderPackageFile(file.m_Path)) ||
                    !paths.insert(key).second)
                    throw std::runtime_error("invalid or duplicate supplementary stage path " + file.m_Path);
                (void)ResolveRuntimeFile(root, file.m_Path);
                manifest.m_Files.push_back(std::move(file));
            }
        }
        else if (fields.contains("ShaderArtifact"))
        {
            CheckFields(document, { "Format", "Version", "Executable", "Assets", "ShaderArtifact" });
        }
        else
        {
            CheckFields(document, { "Format", "Version", "Executable", "Assets" });
        }

        manifest.m_Executable = ReadFileEntry(Field(document, "Executable", ValueType::Object));
        if (manifest.m_Executable.m_Path != RuntimeExecutableFile ||
            manifest.m_Executable.m_Version != RuntimePackageVersion)
        {
            throw std::runtime_error("invalid runtime executable path or version");
        }
        (void)ReadPackageFile(root, manifest.m_Executable);

        const auto shader = document.GetObject().find("ShaderArtifact");
        if (shader != document.GetObject().end())
        {
            manifest.m_ShaderArtifact = ReadFileEntry(shader->second);
        }

        const auto& assets = Field(document, "Assets", ValueType::Array).GetArray();
        if (assets.empty() || assets.size() > MaxAssetCount)
        {
            throw std::runtime_error("invalid number of assets in the runtime manifest");
        }
        manifest.m_Assets.reserve(assets.size());
        for (const auto& asset : assets)
        {
            const bool virtualized = asset.GetType() == ValueType::Object && asset.GetObject().contains("Virtual");
            if (virtualized)
                CheckFields(asset, { "Id", "LogicalPath", "Type", "File", "Dependencies", "Virtual" });
            else
                CheckFields(asset, { "Id", "LogicalPath", "Type", "File", "Dependencies" });
            RuntimeAssetEntry entry;
            entry.m_Id = ReadId(Field(asset, "Id", ValueType::String));
            const auto& logicalText = Field(asset, "LogicalPath", ValueType::String).GetString();
            auto logicalPath = AssetPath::Parse(logicalText);
            if (!logicalPath || logicalPath.GetValue().ToString() != logicalText)
            {
                throw std::runtime_error("invalid logical asset URI " + logicalText);
            }
            entry.m_LogicalPath = std::move(logicalPath.GetValue());
            const auto type = ParseAssetType(Field(asset, "Type", ValueType::String).GetString());
            if (!type || type.GetValue() == AssetType::Unknown)
            {
                throw std::runtime_error("unsupported cooked asset type " + logicalText);
            }
            entry.m_Type = type.GetValue();
            entry.m_File = ReadFileEntry(Field(asset, "File", ValueType::Object));
            if (entry.m_File.m_Path != MakeCookedAssetPath(entry.m_Id, entry.m_Type) ||
                !IsSupportedVersion(entry.m_Type, entry.m_File.m_Version))
            {
                throw std::runtime_error("invalid cooked asset path or version " + logicalText);
            }
            if (virtualized)
            {
                const auto& fields = Field(asset, "Virtual", ValueType::Object);
                CheckFields(fields, {"Index", "Pages"});
                RuntimeAssetEntry::VirtualFiles files{
                    ReadFileEntry(Field(fields, "Index", ValueType::Object)),
                    ReadFileEntry(Field(fields, "Pages", ValueType::Object))};
                const auto validDigest = [](const RuntimeFile& file) {
                    return file.m_Sha256.size() == 64 && std::ranges::all_of(file.m_Sha256, [](char c) {
                        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
                    });
                };
                if ((entry.m_Type != AssetType::Texture && entry.m_Type != AssetType::StaticMesh) ||
                    files.m_Index.m_Path != entry.m_File.m_Path + ".antvindex" ||
                    files.m_Pages.m_Path != entry.m_File.m_Path + ".antvpages" ||
                    files.m_Index.m_Version != VirtualAssetVersion || files.m_Pages.m_Version != VirtualAssetVersion ||
                    !validDigest(files.m_Index) || !validDigest(files.m_Pages))
                    throw std::runtime_error("invalid virtual asset paths or version " + logicalText);
                (void)ResolveRuntimeFile(root, files.m_Index.m_Path);
                (void)ResolveRuntimeFile(root, files.m_Pages.m_Path);
                entry.m_Virtual = std::move(files);
            }
            const auto& dependencies = Field(asset, "Dependencies", ValueType::Array).GetArray();
            if (dependencies.size() > assets.size())
            {
                throw std::runtime_error("invalid dependency count for " + logicalText);
            }
            for (const auto& dependency : dependencies)
            {
                entry.m_Dependencies.push_back(ReadId(dependency));
            }
            std::ranges::sort(entry.m_Dependencies);
            if (std::ranges::adjacent_find(entry.m_Dependencies) != entry.m_Dependencies.end())
            {
                throw std::runtime_error("duplicate staged dependency for " + logicalText);
            }
            manifest.m_Assets.push_back(std::move(entry));
        }
        ValidateClosure(manifest);
        manifest.m_IndexOpenMicroseconds = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now() - openStart).count());
        return manifest;
    }

    void VerifyPrivateManagedRuntime(const fs::path& root, const RuntimeManifest& manifest)
    {
        const auto directory = root / "dotnet";
        std::set<std::string> declared;
        for (const auto& file : manifest.m_Files)
        {
            if (!file.m_Path.starts_with("dotnet/")) continue;
            declared.insert(file.m_Path);
            (void)ReadPackageFile(root,file);
        }
        if (declared.empty())
        {
            if (fs::exists(ToNativeIoPath(directory))) throw std::runtime_error("undeclared private managed runtime");
            return;
        }
        const auto nativeRoot = ToNativeIoPath(root);
        for (const auto& item : fs::recursive_directory_iterator(ToNativeIoPath(directory)))
        {
            if (item.is_directory() && IsRegularRuntimePath(item.path(),true)) continue;
            auto relative = item.path().lexically_relative(nativeRoot).generic_string();
            if (!IsRegularRuntimePath(item.path(),false) || !declared.erase(relative))
                throw std::runtime_error("unverified file in private managed runtime " + relative);
        }
        if (!declared.empty()) throw std::runtime_error("incomplete private managed runtime");
    }

    std::string WriteRuntimeManifest(const RuntimeManifest& manifest)
    {
        Value::Array assets;
        for (const auto& asset : manifest.m_Assets)
        {
            Value::Array dependencies;
            for (const auto& dependency : asset.m_Dependencies)
            {
                dependencies.push_back(Value::FromString(dependency.ToString()));
            }
            Value::Object entry{
                { "Id", Value::FromString(asset.m_Id.ToString()) },
                { "LogicalPath", Value::FromString(asset.m_LogicalPath.ToString()) },
                { "Type", Value::FromString(AssetTypeToString(asset.m_Type)) },
                { "File", WriteFileEntry(asset.m_File) },
                { "Dependencies", Value::FromArray(std::move(dependencies)) },
            };
            if (asset.m_Virtual)
                entry.emplace("Virtual", Value::FromObject({
                    {"Index", WriteFileEntry(asset.m_Virtual->m_Index)},
                    {"Pages", WriteFileEntry(asset.m_Virtual->m_Pages)},
                }));
            assets.push_back(Value::FromObject(std::move(entry)));
        }
        Value::Object document{
            { "Format", Value::FromString("AntRuntimeManifest") },
            { "Version", Value::FromInt64(manifest.GetFormatVersion()) },
            { "Executable", WriteFileEntry(manifest.m_Executable) },
            { "Assets", Value::FromArray(std::move(assets)) },
        };
        if (manifest.GetFormatVersion() == RuntimeStreamingManifestVersion)
        {
            Value::Array roots, files;
            for (const auto id : manifest.m_DeferredScenes) roots.push_back(Value::FromString(id.ToString()));
            for (const auto& file : manifest.m_Files) files.push_back(WriteFileEntry(file));
            document.emplace("DeferredScenes", Value::FromArray(std::move(roots)));
            document.emplace("Files", Value::FromArray(std::move(files)));
        }
        if (manifest.m_ShaderArtifact)
        {
            document.emplace("ShaderArtifact", WriteFileEntry(*manifest.m_ShaderArtifact));
        }
        return Json::Write(Value::FromObject(std::move(document)));
    }

    std::string WriteRuntimeDescriptor(AssetId startupScene, std::string manifestSha256, int manifestVersion)
    {
        return Json::Write(Value::FromObject({
            { "Format", Value::FromString("AntRuntimeProject") },
            { "Version", Value::FromInt64(RuntimePackageVersion) },
            { "StartupScene", Value::FromString(startupScene.ToString()) },
            { "Manifest", WriteFileEntry({
                .m_Path = std::string(RuntimeManifestFile),
                .m_Sha256 = std::move(manifestSha256),
                .m_Version = manifestVersion }) },
        }));
    }

    const AssetData& ResolveAssetReference(
        const AssetRegistry& registry, const AssetReference& reference, AssetType expectedType)
    {
        const AssetData* byPath = reference.GetAssetPath().IsValid()
            ? registry.FindByPath(reference.GetAssetPath()) : nullptr;
        const AssetData* asset = reference.IsPersistent() ? registry.FindById(reference.GetId()) : byPath;
        const auto label = reference.ToSerializedString();
        if (asset == nullptr)
        {
            throw std::runtime_error("missing asset " + label);
        }
        if (byPath != nullptr && byPath != asset)
        {
            throw std::runtime_error("asset path and ID disagree for " + label);
        }
        if ((expectedType != AssetType::Unknown && asset->m_Type != expectedType) ||
            (reference.GetTypeHint() != AssetType::Unknown && asset->m_Type != reference.GetTypeHint()))
        {
            throw std::runtime_error("asset reference has the wrong type " + label);
        }
        return *asset;
    }

    AssetReference ParseScriptReference(std::string_view text)
    {
        auto reference = AssetReference::Parse(text);
        if (!reference || !reference.GetValue().IsValid())
        {
            throw std::runtime_error("ScriptComponent.ScriptName must be an asset reference, got '" +
                std::string(text) + "'");
        }
        return std::move(reference.GetValue());
    }

    std::vector<AssetDependency> CollectSceneDependencies(const Ant::Serialization::SceneDocument& document)
    {
        std::vector<AssetDependency> dependencies;
        for (const auto& prefab : document.m_PrefabInstances)
        {
            dependencies.push_back({ prefab.m_Asset, AssetType::Prefab });
        }
        const auto collect = [&](const auto& properties, std::string_view type)
        {
            for (const auto& property : properties)
            {
                if (type == "ScriptComponent" && property.m_Name == "ScriptName" &&
                    !property.m_Value.AsString().empty())
                {
                    dependencies.push_back({ ParseScriptReference(property.m_Value.AsString()), AssetType::Script });
                }
                if (property.m_DeclaredType != Ant::Reflection::PropertyValueType::AssetReference)
                {
                    continue;
                }

                const auto& text = property.m_Value.AsAssetReference().m_Path;
                if (text.empty())
                {
                    continue;
                }
                auto reference = AssetReference::Parse(text);
                if (!reference || !reference.GetValue().IsValid())
                {
                    throw std::runtime_error("invalid asset reference in property " + property.m_Name);
                }
                AssetType expected = AssetType::Unknown;
                if (property.m_Name == "StaticMesh" && (type == "StaticMeshComponent" || type == "FoliageComponent"))
                {
                    expected = AssetType::StaticMesh;
                }
                if (property.m_Name == "Material" && (type == "StaticMeshComponent" || type == "FoliageComponent"))
                {
                    expected = AssetType::Material;
                }
                if (property.m_Name == "Heightfield" && type == "HeightfieldColliderComponent")
                {
                    expected = AssetType::Heightfield;
                }
                dependencies.push_back({ std::move(reference.GetValue()), expected });
            }
        };
        for (const auto& actor : document.m_Actors)
        {
            collect(actor.m_Properties, actor.m_TypeName);
            for (const auto& component : actor.m_Components)
            {
                collect(component.m_Properties, component.m_TypeName);
            }
        }
        return dependencies;
    }
}
