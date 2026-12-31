#include "AntMeshLoader.h"
#include "AssetMetadata.h"
#include "AssetSerializer.h"
#include "CookReportRollback.h"
#include "GameBuild.h"
#include "LevelSequence.h"
#include "Cryptography/Sha256.h"
#include "GameInstance.h"
#include "HeightfieldAsset.h"
#include "IO/NativeIoPath.h"
#include "LegacyGameplayBindings.h"
#include "ManagedComponent.h"
#include "PrefabDocument.h"
#include "ProjectContext.h"
#include "ProjectShaderCompiler.h"
#include "RuntimePackage.h"
#include "SceneAssetServices.h"
#include "ScriptCompiler.h"
#include "Serialization/Json.h"
#include "ShaderArtifact.h"
#include "PhysicsLicense.h"
#include "StagePatch.h"
#include "VirtualAsset.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#undef GetObject
#elif defined(__linux__)
#include <fcntl.h>
#include <linux/fs.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

namespace
{
    namespace fs = std::filesystem;
    using namespace Ant::Asset;
    using namespace Ant::Game;
    using namespace Ant::Serialization;
    using Ant::Json::Value;
    using Ant::Core::ToNativeIoPath;

    struct Options final
    {
        fs::path m_Project;
        fs::path m_Stage;
        fs::path m_Runtime;
        fs::path m_Report;
        fs::path m_Cache;
        fs::path m_DotnetRoot;
        fs::path m_PatchBase, m_PatchTarget, m_Patch, m_ApplyPatch;
        fs::path m_PreviousReport;
        std::string m_Scene;
        bool m_bFullResident = false;
    };

    Options ParseOptions(int argc, char** argv)
    {
        Options options;
        std::set<std::string_view> seen;
        for (int index = 1; index < argc; ++index)
        {
            const std::string_view option(argv[index]);
            const auto separator = option.find('=');
            const auto name = option.substr(0, separator);
            if (name == "--full-resident" && separator == std::string_view::npos && seen.insert(name).second)
            {
                options.m_bFullResident = true;
                continue;
            }
            const auto value = separator == std::string_view::npos ? std::string_view{} : option.substr(separator + 1);
            if (value.empty() || !seen.insert(name).second)
            {
                throw std::runtime_error("missing value or duplicate cook option " + std::string(name));
            }
            if (name == "--project") options.m_Project = fs::path(value);
            else if (name == "--stage") options.m_Stage = fs::path(value);
            else if (name == "--runtime") options.m_Runtime = fs::path(value);
            else if (name == "--report") options.m_Report = fs::path(value);
            else if (name == "--dotnet-root") options.m_DotnetRoot = fs::path(value);
            else if (name == "--cache") options.m_Cache = fs::path(value);
            else if (name == "--scene") options.m_Scene = value;
            else if (name == "--patch-base") options.m_PatchBase = fs::path(value);
            else if (name == "--patch-target") options.m_PatchTarget = fs::path(value);
            else if (name == "--patch") options.m_Patch = fs::path(value);
            else if (name == "--apply-patch") options.m_ApplyPatch = fs::path(value);
            else if (name == "--previous-report") options.m_PreviousReport = fs::path(value);
            else throw std::runtime_error("unknown cook option " + std::string(name));
        }

        if (!options.m_PatchBase.empty() || !options.m_Patch.empty() || !options.m_ApplyPatch.empty() || !options.m_PatchTarget.empty())
        {
            const bool create = seen.size() == 3 && !options.m_PatchBase.empty() && !options.m_PatchTarget.empty() && !options.m_Patch.empty();
            const bool apply = seen.size() == 3 && !options.m_PatchBase.empty() && !options.m_ApplyPatch.empty() && !options.m_Stage.empty();
            if (!create && !apply)
                throw std::runtime_error("usage: AntCook --patch-base=<directory> --patch-target=<directory> --patch=<new-directory> or "
                    "AntCook --patch-base=<directory> --apply-patch=<directory> --stage=<new-directory>");
            return options;
        }
        if (options.m_Project.empty() || options.m_Stage.empty())
        {
            throw std::runtime_error("usage: AntCook --project=<file> --stage=<new-directory> "
                "[--scene=<asset-reference>] [--runtime=<file>] [--report=<file>] [--previous-report=<file>] "
                "[--cache=<directory>] [--dotnet-root=<private-runtime-source>] [--full-resident]");
        }
        if (options.m_Runtime.empty())
        {
            options.m_Runtime = GetExecutablePath().parent_path() / RuntimeExecutableFile;
        }
        if (options.m_Report.empty())
        {
            options.m_Report = options.m_Stage;
            options.m_Report += ".cook.json";
        }
        return options;
    }

    std::string ReadFile(const fs::path& path, std::size_t maxBytes = std::numeric_limits<std::size_t>::max())
    {
        auto content = ReadAssetSourceFile(ToNativeIoPath(path), maxBytes);
        if (!content)
        {
            throw std::runtime_error(content.GetError());
        }
        return std::move(content.GetValue());
    }

    void WriteFile(const fs::path& path, std::string_view bytes)
    {
        std::ofstream output(ToNativeIoPath(path), std::ios::binary | std::ios::trunc);
        output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        output.close();
        if (!output)
        {
            throw std::runtime_error("could not write " + path.string());
        }
    }

    void PublishNewPath(const fs::path& source, const fs::path& destination)
    {
#if defined(_WIN32)
        const bool success =
            MoveFileExW(ToNativeIoPath(source).c_str(), ToNativeIoPath(destination).c_str(), 0) != 0;
#elif defined(__linux__) && defined(SYS_renameat2)
        const bool success = syscall(SYS_renameat2, AT_FDCWD, source.c_str(), AT_FDCWD, destination.c_str(), RENAME_NOREPLACE) == 0;
#else
        std::error_code error;
        if (fs::exists(fs::symlink_status(destination)))
        {
            throw std::runtime_error("publication destination already exists " + destination.string());
        }
        fs::rename(source, destination, error);
        const bool success = !error;
#endif
        if (!success)
        {
            throw std::runtime_error("could not publish new path " + destination.string());
        }
    }

    fs::path NewOutputPath(fs::path path)
    {
        path = (path.is_absolute() ? path : fs::absolute(path)).lexically_normal();
        if (path.filename().empty())
        {
            throw std::runtime_error("output path needs a file or directory name");
        }
        const auto parent = fs::canonical(ToNativeIoPath(path.parent_path()));
        const auto canonical = parent / path.filename();
        if (fs::exists(fs::symlink_status(ToNativeIoPath(canonical))))
        {
            throw std::runtime_error("output path already exists " + canonical.string());
        }
        return canonical;
    }

    bool IsWithin(const fs::path& path, const fs::path& parent)
    {
        const auto relative = path.lexically_relative(parent);
        return relative == "." || (!relative.empty() && *relative.begin() != "..");
    }

    class TemporaryDirectory final
    {
    public:
        TemporaryDirectory(const fs::path& parent, const char* kind)
            : m_Path(parent / (std::string(".antcook-") + kind + "-" + Ant::Guid::NewGuid().ToString()))
            , m_NativePath(ToNativeIoPath(m_Path))
        {
            if (!fs::create_directory(m_NativePath))
            {
                throw std::runtime_error("could not create a private cook directory");
            }
        }

        ~TemporaryDirectory()
        {
            if (!m_NativePath.empty())
            {
                std::error_code ignored;
                fs::remove_all(m_NativePath, ignored);
            }
        }

        [[nodiscard]] const fs::path& Get() const noexcept { return m_Path; }
        void Release() noexcept { m_NativePath.clear(); }

    private:
        fs::path m_Path;
        fs::path m_NativePath;
    };

    Value ProcessPatch(const Options& options)
    {
        const bool create = !options.m_Patch.empty();
        const auto base = fs::canonical(ToNativeIoPath(options.m_PatchBase));
        const auto input = fs::canonical(ToNativeIoPath(create ? options.m_PatchTarget : options.m_ApplyPatch));
        const auto output = NewOutputPath(create ? options.m_Patch : options.m_Stage);
        if (IsWithin(output, base) || IsWithin(output, input))
            throw std::runtime_error("patch outputs must be outside both inputs");
        (void)ReadRuntimePackage(base);
        TemporaryDirectory transaction(output.parent_path(), create ? "patch" : "apply");
        if (create) (void)ReadRuntimePackage(input);
        auto result = create ? Ant::Cook::CreateStagePatch(base, input, transaction.Get())
                             : Ant::Cook::ApplyStagePatch(base, input, transaction.Get());
        if (!create)
        {
            const auto verified = ReadRuntimePackage(transaction.Get());
            const GameInstance validate(transaction.Get(), verified, true);
        }
        PublishNewPath(transaction.Get(), output);
        transaction.Release();
        return result;
    }

    AssetId PackageAssetId(const AssetData& asset)
    {
        if (asset.m_Id.IsPersistent())
        {
            return asset.m_Id;
        }

        const std::string key = "AntRuntime AssetId v1 " + asset.m_Path.ToString();
        const auto digest = Ant::ComputeSha256(std::as_bytes(std::span(key)));
        const auto word = [&](std::size_t start)
        {
            std::uint32_t value = 0;
            for (std::size_t byte = 0; byte < 4; ++byte)
            {
                value = (value << 8) | digest[start + byte];
            }
            return value;
        };
        // Domain-separated, deterministic UUIDv8 for path-only native assets.
        return AssetId::Persistent({ word(0), (word(4) & 0xffff0fffu) | 0x00008000u,
            (word(8) & 0x3fffffffu) | 0x80000000u, word(12) }).GetValue();
    }

    void RequireSceneResult(const SceneOperationFailure& failure, const AssetData& asset)
    {
        std::string message = "could not cook scene " + asset.m_Path.ToString();
        for (const auto& diagnostic : failure.m_Diagnostics.GetRecords())
        {
            if (diagnostic.m_Severity == SerializationDiagnosticSeverity::Error)
            {
                message += ": " + diagnostic.m_FieldPath + " " + diagnostic.m_Message;
                break;
            }
        }
        throw std::runtime_error(message);
    }

    using Ant::GameBuild::CookedAsset;

    bool UsesVirtualPages(const AssetData& asset)
    {
        if (asset.m_Type != AssetType::StaticMesh && asset.m_Type != AssetType::Texture)
            return false;
        const auto tag = asset.m_Tags.find(asset.m_Type == AssetType::Texture ? "VirtualTexture" : "VirtualGeometry");
        if (tag == asset.m_Tags.end() || tag->second == "false")
            return false;
        if (tag->second != "true")
            throw std::runtime_error("invalid virtual asset opt-in for " + asset.m_Path.ToString());
        return true;
    }

    // Preserve tiny hand-authored fixtures. Large resident meshes and large
    // virtual fallbacks use the same exact-width streams, never formatted floats.
    constexpr std::size_t BinaryMeshThreshold = 64 * 1024;

    CookedAsset CookAsset(
        const AssetData& asset, std::string source, SceneValidationServices services, bool virtualPages)
    {
        CookedAsset cooked;
        switch (asset.m_Type)
        {
        case AssetType::Scene:
        {
            auto scene = PrepareSceneAssetDocument(std::as_bytes(std::span(source)),
                asset.m_Id, services, asset.m_SourceFile.string());
            if (!scene)
            {
                RequireSceneResult(scene.GetError(), asset);
            }
            cooked.m_Dependencies = CollectSceneDependencies(scene.GetValue().GetDocument());
            auto saved = WriteSceneDocument(scene.GetValue());
            if (!saved)
            {
                RequireSceneResult(saved.GetError(), asset);
            }
            cooked.m_Bytes = std::move(saved.GetValue());
            break;
        }
        case AssetType::Prefab:
        {
            auto prefab = ParsePrefabDocument(source, services, asset.m_SourceFile.string());
            if (!prefab)
            {
                throw std::runtime_error(prefab.GetError());
            }
            cooked.m_Dependencies = CollectSceneDependencies(prefab.GetValue().m_Template);
            auto saved = WritePrefabDocument(prefab.GetValue(), services);
            if (!saved)
            {
                throw std::runtime_error(saved.GetError());
            }
            cooked.m_Bytes = std::move(saved.GetValue());
            break;
        }
        case AssetType::Material:
        {
            auto material = AssetSerializer::LoadMaterial(source, asset.m_SourceFile.string());
            if (material.m_Diagnostics.HasErrors())
            {
                throw std::runtime_error("could not cook material " + asset.m_Path.ToString() +
                    ": " + material.m_Diagnostics.GetRecords().front().m_Message);
            }
            if (material.m_Document.m_Parent.IsValid())
                cooked.m_Dependencies.push_back({material.m_Document.m_Parent, AssetType::Material});
            for (const auto* reference : { &material.m_Document.m_AlbedoTexture,
                &material.m_Document.m_NormalTexture, &material.m_Document.m_OrmTexture })
            {
                if (reference->IsValid())
                {
                    cooked.m_Dependencies.push_back({ *reference, AssetType::Texture });
                }
            }
            // LoadMaterial already resolved the graph into the bindings listed above.
            material.m_Document.m_EditorGraph.clear();
            auto saved = AssetSerializer::SaveMaterial(material.m_Document);
            if (saved.m_Diagnostics.HasErrors() || saved.m_Text.empty())
            {
                throw std::runtime_error("could not serialize cooked material " + asset.m_Path.ToString());
            }
            cooked.m_Bytes = std::move(saved.m_Text);
            break;
        }
        case AssetType::Script:
            if (asset.m_SourceFile.extension() != ".antscript")
            {
                throw std::runtime_error("expected .antscript source for " + asset.m_Path.ToString());
            }
            cooked.m_Bytes = Ant::GameBuild::CompileScript(source, asset.m_Path.ToString());
            break;
        case AssetType::StaticMesh:
        case AssetType::Texture:
        {
            if (!virtualPages)
                cooked.m_Bytes = std::move(source);
            else
            {
                auto build = BuildVirtualAsset(asset.m_Type, source);
                if (!build)
                    throw std::runtime_error(asset.m_Path.ToString() + ": " + build.GetError());
                cooked.m_Bytes = std::move(build.GetValue().m_Fallback);
                cooked.m_VirtualIndex = std::move(build.GetValue().m_Index);
                cooked.m_VirtualPages = std::move(build.GetValue().m_Pages);
            }
            if (asset.m_Type == AssetType::StaticMesh && cooked.m_Bytes.size() >= BinaryMeshThreshold &&
                !cooked.m_Bytes.starts_with(AntMeshBinaryHeader) && !cooked.m_Bytes.starts_with(AntMeshSkinBinaryHeader))
            {
                auto mesh = LoadAntMeshBytes(cooked.m_Bytes);
                if (!mesh.IsValid())
                    throw std::runtime_error(asset.m_Path.ToString() + ": " + mesh.GetErrorMessage());
                auto encoded = SaveCookedAntMesh(mesh.GetAsset());
                if (!encoded)
                    throw std::runtime_error(asset.m_Path.ToString() + ": " + encoded.GetError());
                cooked.m_Bytes = std::move(encoded.GetValue());
            }
            break;
        }
        case AssetType::Heightfield:
            cooked.m_Bytes = std::move(source);
            break;
        default:
            throw std::runtime_error("cannot cook " + asset.m_Path.ToString());
        }
        return cooked;
    }

    RuntimeFile StageFile(const fs::path& root, std::string path, std::string_view bytes, int version)
    {
        const auto file = root / path;
        fs::create_directories(ToNativeIoPath(file.parent_path()));
        WriteFile(file, bytes);
        return { .m_Path = std::move(path), .m_Sha256 = ComputeContentSha256(bytes), .m_Version = version };
    }

    struct CookResult final
    {
        RuntimeManifest m_Manifest;
        Value::Array m_Provenance;
    };

    CookResult BuildClosure(
        const fs::path& root, const AssetRegistry& registry, const AssetData& startup,
        SceneValidationServices services, const std::vector<const AssetData*>& extraRoots,
        Ant::GameBuild::DerivedAssetCache& cache, const LegacyGameplayBindingIndex& legacyBindings,
        const Ant::Script::ManagedComponentSchema& schema, bool fullResident)
    {
        CookResult result;
        result.m_Manifest.m_StartupScene = PackageAssetId(startup);
        std::vector<const AssetData*> pending{ &startup };
        for (const auto* extra : extraRoots)
        {
            const auto id = PackageAssetId(*extra);
            if (id == result.m_Manifest.m_StartupScene) continue;
            pending.push_back(extra);
            result.m_Manifest.m_DeferredScenes.push_back(id);
        }
        std::ranges::sort(result.m_Manifest.m_DeferredScenes);
        if (std::ranges::adjacent_find(result.m_Manifest.m_DeferredScenes) != result.m_Manifest.m_DeferredScenes.end())
            throw std::runtime_error("duplicate scene root in cook profile");
        std::set<AssetPath> cooked;
        std::set<AssetId> ids;
        while (!pending.empty())
        {
            const AssetData& asset = *pending.back();
            pending.pop_back();
            if (!cooked.insert(asset.m_Path).second)
            {
                continue;
            }
            if (!asset.m_SourceContentError.empty())
            {
                throw std::runtime_error(asset.m_Path.ToString() + ": " + asset.m_SourceContentError);
            }

            const AssetId id = PackageAssetId(asset);
            if (!ids.insert(id).second)
            {
                throw std::runtime_error("cooked asset ID collision at " + asset.m_Path.ToString());
            }

            const auto maxBytes = asset.m_Type == AssetType::Heightfield
                ? MaxAntHeightfieldBytes : std::numeric_limits<std::size_t>::max();
            auto source = ReadFile(asset.m_SourceFile, maxBytes);
            const std::string sourceHash = ComputeContentSha256(source);
            auto metadata = asset.m_SourceFile;
            metadata.replace_extension(".antmeta");
            const auto metadataHash = asset.m_bHasPersistentMetadata ? ComputeContentSha256(ReadFile(metadata)) : std::string{};
            const auto virtualRequested = UsesVirtualPages(asset);
            const auto virtualized = virtualRequested && !fullResident;
            const std::string_view variant = !virtualRequested ? "" : virtualized ? "virtual-pages" : "full-resident";
            // RenderAssetDerivation describes residency to external tools. The
            // payload revision only belongs to the derived data cache key.
            const std::string_view cacheVariant = asset.m_Type == AssetType::StaticMesh
                ? (virtualized ? "virtual-pages-mesh5" : "resident-mesh5") : variant;
            auto content = cache.GetOrBuild(asset, sourceHash, metadataHash, [&] {
                return CookAsset(asset, std::move(source), services, virtualized);
            }, cacheVariant);
            // The current assembly is an input to validation even if the scene's
            // derived bytes were already cached under an earlier schema.
            try
            {
                if (asset.m_Type == AssetType::Scene)
                {
                    auto scene = PrepareSceneAssetDocument(std::as_bytes(std::span(content.m_Bytes)),
                        asset.m_Id, services, asset.m_SourceFile.string());
                    if (!scene)
                        RequireSceneResult(scene.GetError(), asset);
                    const auto& document = scene.GetValue().GetDocument();
                    Ant::Script::ValidateManagedScene(document, schema);
                    if (const auto legacy = legacyBindings.find(document.m_SceneId.ToString()); legacy != legacyBindings.end())
                        legacy->second.CheckConflicts(document, &schema);
                }
                else if (asset.m_Type == AssetType::Prefab)
                {
                    auto prefab = ParsePrefabDocument(content.m_Bytes, services, asset.m_SourceFile.string());
                    if (!prefab)
                        throw std::runtime_error(prefab.GetError());
                    Ant::Script::ValidateManagedScene(prefab.GetValue().m_Template, schema);
                }
                else if (asset.m_Type == AssetType::Heightfield)
                {
                    const auto heightfield = LoadAntHeightfield(content.m_Bytes);
                    if (!heightfield)
                        throw std::runtime_error(heightfield.GetError());
                }
            }
            catch (const std::exception& error)
            {
                throw std::runtime_error(asset.m_Path.ToString() + ": " + error.what());
            }
            RuntimeAssetEntry entry{
                .m_Id = id,
                .m_LogicalPath = asset.m_Path,
                .m_Type = asset.m_Type,
                .m_File = StageFile(root, MakeCookedAssetPath(id, asset.m_Type), content.m_Bytes,
                    ReadCookedAssetVersion(asset.m_Type, content.m_Bytes)),
            };
            if (!content.m_VirtualIndex.empty())
                entry.m_Virtual = RuntimeAssetEntry::VirtualFiles{
                    StageFile(root, entry.m_File.m_Path + ".antvindex", content.m_VirtualIndex, VirtualAssetVersion),
                    StageFile(root, entry.m_File.m_Path + ".antvpages", content.m_VirtualPages, VirtualAssetVersion),
                };

            // Include authoritative registry dependencies for registered scene/prefab extractors.
            // The fresh parsed content also provides typed script and material dependencies.
            if (asset.m_Type == AssetType::Scene || asset.m_Type == AssetType::Prefab || asset.m_Type == AssetType::StaticMesh)
            {
                for (const auto& reference : asset.m_Dependencies)
                {
                    content.m_Dependencies.push_back({ reference });
                }
            }
            for (const auto& dependency : content.m_Dependencies)
            {
                const AssetData* target = nullptr;
                try
                {
                    target = &ResolveAssetReference(registry, dependency.m_Reference, dependency.m_ExpectedType);
                }
                catch (const std::exception& error)
                {
                    throw std::runtime_error(asset.m_Path.ToString() + " depends on " + error.what());
                }
                entry.m_Dependencies.push_back(PackageAssetId(*target));
                pending.push_back(target);
            }
            std::ranges::sort(entry.m_Dependencies);
            entry.m_Dependencies.erase(std::unique(entry.m_Dependencies.begin(), entry.m_Dependencies.end()),
                entry.m_Dependencies.end());
            Value::Object settings;
            for (const auto& [key, value] : asset.m_Tags)
            {
                settings.emplace(key, Value::FromString(value));
            }
            Value::Array dependencies, inputReferences;
            for (const auto& dep : entry.m_Dependencies) dependencies.push_back(Value::FromString(dep.ToString()));
            for (const auto& dep : asset.m_Dependencies) inputReferences.push_back(Value::FromString(dep.ToSerializedString()));
            Value::Object sourceRecord{
                { "Id", Value::FromString(id.ToString()) },
                { "Source", Value::FromString(asset.m_SourceFile.generic_string()) },
                { "LogicalPath", Value::FromString(asset.m_Path.ToString()) },
                { "Sha256", Value::FromString(sourceHash) },
                { "ImportSettings", Value::FromObject(std::move(settings)) },
                { "Type", Value::FromString(AssetTypeToString(asset.m_Type)) },
                { "DerivationKey", Value::FromString(content.m_CacheKey) },
                { "CacheDisposition", Value::FromString(content.m_CacheDisposition) },
                { "ToolSha256", Value::FromString(cache.ToolHash()) },
                { "DependencyAssetIds", Value::FromArray(std::move(dependencies)) },
                { "InputReferences", Value::FromArray(std::move(inputReferences)) },
                { "StagedPath", Value::FromString(entry.m_File.m_Path) },
                { "StagedSha256", Value::FromString(entry.m_File.m_Sha256) },
            };
            if (asset.m_bHasPersistentMetadata)
            {
                sourceRecord.emplace("Metadata", Value::FromString(metadata.generic_string()));
                sourceRecord.emplace("MetadataSha256", Value::FromString(metadataHash));
            }
            if (virtualRequested)
                sourceRecord.emplace("RenderAssetDerivation", Value::FromString(std::string(variant)));
            if (entry.m_Virtual)
                sourceRecord.emplace("VirtualPages", Value::FromObject({
                    {"IndexSha256", Value::FromString(entry.m_Virtual->m_Index.m_Sha256)},
                    {"PayloadSha256", Value::FromString(entry.m_Virtual->m_Pages.m_Sha256)},
                }));
            result.m_Provenance.push_back(Value::FromObject(std::move(sourceRecord)));
            result.m_Manifest.m_Assets.push_back(std::move(entry));
        }

        std::ranges::sort(result.m_Manifest.m_Assets, {}, &RuntimeAssetEntry::m_Id);
        return result;
    }

    void StageRuntimeBinary(const fs::path& root, const fs::path& executable, RuntimeManifest& manifest)
    {
        manifest.m_Executable = StageFile(root, std::string(RuntimeExecutableFile), ReadFile(executable),
            RuntimePackageVersion);
        const auto stagedExecutable = root / RuntimeExecutableFile;
        fs::permissions(ToNativeIoPath(stagedExecutable), fs::status(ToNativeIoPath(executable)).permissions(),
            fs::perm_options::replace);

#if defined(_WIN32)
        constexpr auto artifact = Ant::Render::BuiltinShaderArtifactRelativePath;
        manifest.m_ShaderArtifact = StageFile(root, artifact, ReadFile(executable.parent_path() / artifact),
            static_cast<int>(Ant::Render::BuiltinShaderArtifactVersion));
        Ant::Render::ValidateBuiltinShaderArtifact(ResolveRuntimeFile(root, artifact));
#endif
    }

    Value ExplainCookChanges(const fs::path& path, const Value::Object& current)
    {
        const auto parsed = Ant::Json::Parse(ReadFile(path), path.string());
        if (!parsed || parsed.GetValue().GetType() != Ant::Json::ValueType::Object)
            throw std::runtime_error("invalid previous Cook report " + path.string());
        const auto& previous = parsed.GetValue().GetObject();
        const auto format = previous.find("Format");
        if (format == previous.end() || format->second.GetType() != Ant::Json::ValueType::String ||
            format->second.GetString() != "AntCookProvenance")
            throw std::runtime_error("previous file is not an AntCookProvenance report");

        const auto assetsById = [](const Value& array) {
            if (array.GetType() != Ant::Json::ValueType::Array) throw std::runtime_error("invalid previous Cook assets");
            std::map<std::string, const Value::Object*> byId;
            for (const auto& asset : array.GetArray())
            {
                if (asset.GetType() != Ant::Json::ValueType::Object) throw std::runtime_error("invalid previous Cook asset");
                const auto& fields = asset.GetObject();
                const auto& id = fields.at("Id");
                if (id.GetType() != Ant::Json::ValueType::String || !byId.emplace(id.GetString(), &fields).second)
                    throw std::runtime_error("invalid previous Cook asset identity");
            }
            return byId;
        };
        const auto different = [](const Value::Object& before, const Value::Object& after, std::string_view name) {
            const auto old = before.find(name), latest = after.find(name);
            if (old == before.end() || latest == after.end()) return (old == before.end()) != (latest == after.end());
            return Ant::Json::Write(old->second, false) != Ant::Json::Write(latest->second, false);
        };
        const auto oldAssets = assetsById(previous.at("Assets"));
        const auto newAssets = assetsById(current.at("Assets"));
        Value::Object assetChanges;
        for (const auto& [id, asset] : newAssets)
        {
            Value::Array reasons;
            const auto old = oldAssets.find(id);
            if (old == oldAssets.end()) reasons.push_back(Value::FromString("added"));
            else
            {
                for (const auto* field : {"Sha256", "MetadataSha256", "ToolSha256", "LogicalPath", "Type", "ImportSettings", "InputReferences", "DependencyAssetIds", "RenderAssetDerivation", "DerivationKey"})
                    if (different(*old->second, *asset, field)) reasons.push_back(Value::FromString(field));
            }
            if (!reasons.empty()) assetChanges.emplace(id, Value::FromArray(std::move(reasons)));
        }
        for (const auto& [id, asset] : oldAssets)
            if (!newAssets.contains(id)) assetChanges.emplace(id, Value::FromArray({Value::FromString("removed")}));

        Value::Array managedChanges;
        const auto oldManaged = previous.find("Managed"), newManaged = current.find("Managed");
        if (oldManaged != previous.end() && newManaged != current.end() &&
            oldManaged->second.GetType() == Ant::Json::ValueType::Object && newManaged->second.GetType() == Ant::Json::ValueType::Object)
        {
            const auto& old = oldManaged->second.GetObject();
            const auto& latest = newManaged->second.GetObject();
            if (different(old, latest, "CompilerVersion")) managedChanges.push_back(Value::FromString("CompilerVersion"));
            if (different(old, latest, "DerivationKey")) managedChanges.push_back(Value::FromString("DerivationKey"));
            const auto& oldInputs = old.at("Inputs");
            const auto& newInputs = latest.at("Inputs");
            if (oldInputs.GetType() != Ant::Json::ValueType::Object || newInputs.GetType() != Ant::Json::ValueType::Object)
                throw std::runtime_error("invalid managed input inventory in Cook report");
            std::set<std::string> names;
            for (const auto& [name, hash] : oldInputs.GetObject()) names.insert(name);
            for (const auto& [name, hash] : newInputs.GetObject()) names.insert(name);
            for (const auto& name : names)
                if (different(oldInputs.GetObject(), newInputs.GetObject(), name)) managedChanges.push_back(Value::FromString(name));
        }
        else if (oldManaged != previous.end() || newManaged != current.end())
            managedChanges.push_back(Value::FromString(newManaged == current.end() ? "removed" : "added"));
        return Value::FromObject({
            {"Assets", Value::FromObject(std::move(assetChanges))},
            {"Managed", Value::FromArray(std::move(managedChanges))},
            {"ProjectShadersChanged", Value::FromBool(different(previous, current, "ProjectShaders"))},
        });
    }

    Value Cook(Options options)
    {
        auto source = Ant::Project::ProjectContext::Open(options.m_Project);
        if (!source.IsValid())
        {
            throw std::runtime_error(source.GetErrorMessage());
        }

        options.m_Stage = NewOutputPath(options.m_Stage);
        options.m_Report = NewOutputPath(options.m_Report);
        options.m_Runtime = fs::canonical(ToNativeIoPath(options.m_Runtime));
        if (IsWithin(options.m_Report, options.m_Stage))
        {
            throw std::runtime_error("cook provenance must be outside the stage directory");
        }
        for (const auto& root : source.m_Context.GetContentRoots())
        {
            const auto content = fs::canonical(ToNativeIoPath(root.m_Path));
            if (IsWithin(options.m_Stage, content) || IsWithin(options.m_Report, content))
            {
                throw std::runtime_error("cook outputs must be outside authoring content roots");
            }
        }

        RuntimeSceneServices sceneServices;
        const auto services = sceneServices.Get();
        AssetRegistry registry;
        const auto registered = RegisterSceneDependencyExtractor(registry, services);
        if (!registered.IsRegistered())
        {
            throw std::runtime_error(registered.m_Message);
        }
        const auto materials = RegisterMaterialDependencyExtractor(registry);
        if (!materials.IsRegistered())
        {
            throw std::runtime_error(materials.m_Message);
        }
        const auto scan = registry.ScanContentRoots(source.m_Context);
        if (scan.HasFatalErrors())
        {
            const auto error = std::ranges::find_if(scan.m_Diagnostics, [](const auto& entry)
            {
                return entry.m_Severity == AssetDiagnosticSeverity::Error;
            });
            throw std::runtime_error(error == scan.m_Diagnostics.end()
                ? "could not scan authoring content" : error->m_Message);
        }

        auto startup = source.m_Context.GetDescriptor().m_StartupScene;
        if (!options.m_Scene.empty())
        {
            auto reference = AssetReference::Parse(options.m_Scene);
            if (!reference || !reference.GetValue().IsValid())
            {
                throw std::runtime_error("invalid --scene asset reference " + options.m_Scene);
            }
            startup = std::move(reference.GetValue());
        }
        if (!startup.IsValid())
        {
            throw std::runtime_error("project has no startup scene");
        }
        const auto& startupAsset = ResolveAssetReference(registry, startup, AssetType::Scene);
        const auto& projectRoot = source.m_Context.GetProjectRoot();
        const auto profile = Ant::GameBuild::CookProfile::Load(source.m_Context.GetProjectFile());
        std::vector<const AssetData*> extraRoots;
        for (const auto& text : profile.m_Scenes)
        {
            const auto ref = AssetReference::Parse(text);
            if (!ref || !ref.GetValue().IsValid()) throw std::runtime_error("invalid deferred scene " + text);
            extraRoots.push_back(&ResolveAssetReference(registry,ref.GetValue(),AssetType::Scene));
        }
        if (!options.m_Scene.empty() && !profile.m_Scenes.empty())
        {
            const auto& original = source.m_Context.GetDescriptor().m_StartupScene;
            if (original.IsValid())
            {
                const auto* entry = &ResolveAssetReference(registry, original, AssetType::Scene);
                if (entry != &startupAsset && std::ranges::find(extraRoots,entry) == extraRoots.end()) extraRoots.push_back(entry);
            }
        }
        if (options.m_Cache.empty()) options.m_Cache = Ant::GameBuild::DefaultCacheDirectory(projectRoot);
        options.m_Cache = fs::weakly_canonical(ToNativeIoPath(fs::absolute(options.m_Cache)));
        if (IsWithin(options.m_Cache, options.m_Stage) || IsWithin(options.m_Stage, options.m_Cache) ||
            IsWithin(options.m_Report, options.m_Cache))
            throw std::runtime_error("cook cache, stage and report require separate paths");
        for (const auto& root : source.m_Context.GetContentRoots())
            if (IsWithin(options.m_Cache,fs::canonical(ToNativeIoPath(root.m_Path))))
                throw std::runtime_error("derived cache must be outside authoring content roots");
        Ant::GameBuild::DerivedAssetCache cache(options.m_Cache);
        std::optional<Ant::GameBuild::ManagedPublishResult> published;
        Ant::Script::ManagedComponentSchema managedSchema;
        if (profile.m_Managed)
        {
            published = Ant::GameBuild::PublishManagedGame(*profile.m_Managed, projectRoot, cache.Directory());
            managedSchema = Ant::Script::LoadManagedComponentSchema(published->m_Schema);
        }
        TemporaryDirectory stage(options.m_Stage.parent_path(), "stage");
        LegacyGameplayBindingIndex legacyBindings;
        std::optional<std::string> checkedGameplayBytes;
        if (const auto file = profile.FindFileSource(projectRoot, GameplayConfigPath))
        {
            checkedGameplayBytes = ReadFile(*file);
            legacyBindings = ReadLegacyGameplayBindingIndex(*checkedGameplayBytes);
        }
        auto cooked = BuildClosure(stage.Get(), registry, startupAsset, services, extraRoots, cache,
                                   legacyBindings, managedSchema, options.m_bFullResident);
        std::set<std::string> gamePaths{"game/licenses/jolt.txt"};
        cooked.m_Manifest.m_Files.push_back(StageFile(stage.Get(), "Game/Licenses/Jolt.txt", AntPhysicsLicense, 1));
        const auto addGameFile = [&](std::string destination, const fs::path& path) {
            const fs::path relative(destination);
            if ((!destination.starts_with("Game/") && !destination.starts_with("dotnet/")) || relative.has_root_path() || destination.size() > 512 ||
                relative.lexically_normal().generic_string() != destination || relative.filename().empty())
                throw std::runtime_error("invalid supplemental file path " + destination);
            for (const auto& segment : relative)
            {
                const auto part = segment.string();
                if (part.empty() || part == "." || part == ".." || part.back() == '.' ||
                    !std::ranges::all_of(part, [](unsigned char c) {
                        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                            c == '_' || c == '-' || c == '.';
                    })) throw std::runtime_error("invalid supplemental file path " + destination);
            }
            std::string folded = destination;
            for (auto& c : folded) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c-'A'+'a');
            if (!gamePaths.insert(folded).second) throw std::runtime_error("duplicate game file " + destination);
            const auto bytes = ReadFile(path);
            if (destination == GameplayConfigPath && checkedGameplayBytes && bytes != *checkedGameplayBytes)
                throw std::runtime_error("gameplay configuration changed during Cook: " + path.string());
            cooked.m_Manifest.m_Files.push_back(StageFile(stage.Get(), std::move(destination), bytes, 1));
        };
        for (const auto& file : profile.m_Files)
            addGameFile(file.m_Path, Ant::GameBuild::ResolveProjectInput(projectRoot, file.m_Source));

        // The level's sequence is optional. Read, validate and stage exactly the same bytes.
        const auto sceneId=cooked.m_Manifest.m_StartupScene.m_Guid;
        const auto sequencePath=projectRoot/Ant::Render::SequenceFile(sceneId);
        if(fs::exists(ToNativeIoPath(sequencePath)))
        {
            const auto data=ReadFile(sequencePath,Ant::Render::LevelSequence::MaxFileBytes);
            const auto clip=Ant::Render::LevelSequence::Parse(data,sceneId);
            if(clip.HasKeys())
            {
                auto path=Ant::Render::SequenceFile(sceneId,true);
                auto folded=path;
                for(auto& c:folded) if(c>='A' && c<='Z') c=static_cast<char>(c-'A'+'a');
                if(!gamePaths.insert(folded).second) throw std::runtime_error("Duplicate level sequence file");
                cooked.m_Manifest.m_Files.push_back(StageFile(stage.Get(),std::move(path),data,1));
            }
        }
        if (published)
        {
            for (const auto& file : {published->m_Assembly, published->m_RuntimeConfig, published->m_Dependencies})
                addGameFile("Game/"+file.filename().generic_string(),file);
            addGameFile(std::string(Ant::Script::ManagedSchemaPackagePath), published->m_Schema);
            if (!options.m_DotnetRoot.empty())
            {
                for (const auto& [path,sourceFile] : Ant::GameBuild::PrivateRuntimeFiles(options.m_DotnetRoot, published->m_RuntimeConfig))
                    addGameFile(path,sourceFile);
            }
        }
        else if (!options.m_DotnetRoot.empty())
            throw std::runtime_error("--dotnet-root requires a managed project");
        StageRuntimeBinary(stage.Get(), options.m_Runtime, cooked.m_Manifest);
        if (const auto shader = Ant::Render::BuildProjectShaderPack(projectRoot, cache.Directory() / "Shaders",
                stage.Get() / "Shaders"); !shader)
            throw std::runtime_error(shader.GetError());
        const auto shaderRoot = stage.Get() / "Shaders";
        if (fs::exists(ToNativeIoPath(shaderRoot / "project-shaders.json")))
        {
            for (const auto& file : fs::directory_iterator(ToNativeIoPath(shaderRoot)))
            {
                const auto path = "Shaders/" + file.path().filename().generic_string();
                if (!IsProjectShaderPackageFile(path)) continue;
                const auto bytes = ReadFile(file.path());
                cooked.m_Manifest.m_Files.push_back({path, ComputeContentSha256(bytes), 1});
            }
        }
        std::ranges::sort(cooked.m_Manifest.m_Files,{},&RuntimeFile::m_Path);
        const auto& manifest = cooked.m_Manifest;
        const std::string manifestText = WriteRuntimeManifest(manifest);
        const std::string manifestHash = ComputeContentSha256(manifestText);
        WriteFile(stage.Get() / RuntimeManifestFile, manifestText);
        WriteFile(stage.Get() / RuntimeDescriptorFile, WriteRuntimeDescriptor(manifest.m_StartupScene, manifestHash, manifest.GetFormatVersion()));

        // A failed load leaves only the private temporary directory to clean up.
        {
            const auto validated = ReadRuntimePackage(stage.Get());
            const GameInstance game(stage.Get(), validated, true);
        }

        const TemporaryDirectory report(options.m_Report.parent_path(), "report");
        const auto reportFile = report.Get() / "Cook.json";
        Value::Object provenance{
            { "Format", Value::FromString("AntCookProvenance") },
            { "Version", Value::FromInt64(2) },
            { "RenderAssetMode", Value::FromString(options.m_bFullResident ? "full-resident" : "use-asset-tags") },
            { "DerivedBuilds", Value::FromUInt64(cache.Builds()) },
            { "CacheHits", Value::FromUInt64(cache.Hits()) },
            { "AssetFilesPublished", Value::FromUInt64(manifest.m_Assets.size()) },
            { "SourceProject", Value::FromString(source.m_Context.GetProjectFile().generic_string()) },
            { "SourceProjectSha256", Value::FromString(ComputeContentSha256(ReadFile(source.m_Context.GetProjectFile()))) },
            { "ManifestSha256", Value::FromString(manifestHash) },
            { "StartupScene", Value::FromString(startupAsset.m_Path.ToString()) },
            { "ToolSha256", Value::FromString(cache.ToolHash()) },
            { "StageFiles", Ant::Cook::EncodeStageTree(Ant::Cook::ReadStageTree(stage.Get())) },
            { "Assets", Value::FromArray(std::move(cooked.m_Provenance)) },
        };
        if (published)
        {
            Value::Object inputs;
            for (const auto& [path, hash] : published->m_Inputs) inputs.emplace(path, Value::FromString(hash));
            provenance.emplace("Managed", Value::FromObject({
                {"CacheHit", Value::FromBool(published->m_bCacheHit)}, {"DerivationKey", Value::FromString(published->m_Key)},
                {"CompilerVersion", Value::FromString(published->m_CompilerVersion)}, {"Inputs", Value::FromObject(std::move(inputs))},
            }));
        }
        const auto shaderManifest = stage.Get() / "Shaders" / "project-shaders.json";
        if (fs::is_regular_file(ToNativeIoPath(shaderManifest)))
        {
            const auto parsed = Ant::Json::Parse(ReadFile(shaderManifest), "project-shaders.json");
            if (!parsed) throw std::runtime_error("invalid staged shader provenance");
            provenance.emplace("ProjectShaders", parsed.GetValue());
        }
        if (!options.m_PreviousReport.empty())
            provenance.emplace("Changes", ExplainCookChanges(options.m_PreviousReport, provenance));
        WriteFile(reportFile, Ant::Json::Write(Value::FromObject(std::move(provenance))));
#if defined(_WIN32)
        const Ant::Cook::CookReportRollback reportRollback(reportFile, options.m_Report);
#endif
        PublishNewPath(reportFile, options.m_Report);
        try
        {
            PublishNewPath(stage.Get(), options.m_Stage);
            stage.Release();
        }
        catch (const std::exception& error)
        {
#if defined(_WIN32)
            if (reportRollback.RemoveIfUnchanged())
            {
                throw;
            }
#endif
            throw std::runtime_error(std::string(error.what()) +
                ". The provenance report could not be safely rolled back at " + options.m_Report.string());
        }

        return Value::FromObject({
            { "success", Value::FromBool(true) },
            { "stage", Value::FromString(options.m_Stage.generic_string()) },
            { "report", Value::FromString(options.m_Report.generic_string()) },
            { "manifestSha256", Value::FromString(manifestHash) },
            { "assets", Value::FromUInt64(manifest.m_Assets.size()) },
            { "derivedBuilds", Value::FromUInt64(cache.Builds()) },
            { "cacheHits", Value::FromUInt64(cache.Hits()) },
            { "assetFilesPublished", Value::FromUInt64(manifest.m_Assets.size()) },
        });
    }
}

int main(int argc, char** argv)
{
    try
    {
        const auto options = ParseOptions(argc, argv);
        const auto result = options.m_PatchBase.empty() ? Cook(options) : ProcessPatch(options);
        std::cout << "AntCookResult " << Ant::Json::Write(result, false) << '\n';
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << "AntCookResult " << Ant::Json::Write(Value::FromObject({
            { "success", Value::FromBool(false) },
            { "error", Value::FromString(error.what()) },
        }), false) << '\n';
        return 1;
    }
}
