#include "AssetMetadata.h"
#include "AssetSerializer.h"
#include "CookReportRollback.h"
#include "GameBuild.h"
#include "Cryptography/Sha256.h"
#include "GameInstance.h"
#include "IO/NativeIoPath.h"
#include "PrefabDocument.h"
#include "ProjectContext.h"
#include "RuntimePackage.h"
#include "SceneAssetServices.h"
#include "ScriptCompiler.h"
#include "Serialization/Json.h"
#include "ShaderArtifact.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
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
        std::string m_Scene;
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
            else throw std::runtime_error("unknown cook option " + std::string(name));
        }

        if (options.m_Project.empty() || options.m_Stage.empty())
        {
            throw std::runtime_error("usage: AntCook --project=<file> --stage=<new-directory> "
                "[--scene=<asset-reference>] [--runtime=<file>] [--report=<file>] [--cache=<directory>] [--dotnet-root=<private-runtime-source>]");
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

    std::string ReadFile(const fs::path& path)
    {
        auto content = ReadAssetSourceFile(ToNativeIoPath(path));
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

    CookedAsset CookAsset(
        const AssetData& asset, std::string source, SceneValidationServices services)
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
            for (const auto* reference : { &material.m_Document.m_AlbedoTexture,
                &material.m_Document.m_NormalTexture, &material.m_Document.m_OrmTexture })
            {
                if (reference->IsValid())
                {
                    cooked.m_Dependencies.push_back({ *reference, AssetType::Texture });
                }
            }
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
            // These formats already contain engine vertices/indices or decoded texels.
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
        Ant::GameBuild::DerivedAssetCache& cache)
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

            auto source = ReadFile(asset.m_SourceFile);
            const std::string sourceHash = ComputeContentSha256(source);
            auto metadata = asset.m_SourceFile;
            metadata.replace_extension(".antmeta");
            const auto metadataHash = asset.m_bHasPersistentMetadata ? ComputeContentSha256(ReadFile(metadata)) : std::string{};
            auto content = cache.GetOrBuild(asset, sourceHash, metadataHash, [&] {
                return CookAsset(asset, std::move(source), services);
            });
            RuntimeAssetEntry entry{
                .m_Id = id,
                .m_LogicalPath = asset.m_Path,
                .m_Type = asset.m_Type,
                .m_File = StageFile(root, MakeCookedAssetPath(id, asset.m_Type), content.m_Bytes,
                    ReadCookedAssetVersion(asset.m_Type, content.m_Bytes)),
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
            result.m_Manifest.m_Assets.push_back(std::move(entry));

            Value::Object settings;
            for (const auto& [key, value] : asset.m_Tags)
            {
                settings.emplace(key, Value::FromString(value));
            }
            Value::Object sourceRecord{
                { "Id", Value::FromString(id.ToString()) },
                { "Source", Value::FromString(asset.m_SourceFile.generic_string()) },
                { "Sha256", Value::FromString(sourceHash) },
                { "ImportSettings", Value::FromObject(std::move(settings)) },
                { "Type", Value::FromString(AssetTypeToString(asset.m_Type)) },
            };
            if (asset.m_bHasPersistentMetadata)
            {
                sourceRecord.emplace("Metadata", Value::FromString(metadata.generic_string()));
                sourceRecord.emplace("MetadataSha256", Value::FromString(metadataHash));
            }
            result.m_Provenance.push_back(Value::FromObject(std::move(sourceRecord)));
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
        TemporaryDirectory stage(options.m_Stage.parent_path(), "stage");
        auto cooked = BuildClosure(stage.Get(), registry, startupAsset, services, extraRoots, cache);
        std::set<std::string> gamePaths;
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
            cooked.m_Manifest.m_Files.push_back(StageFile(stage.Get(), std::move(destination), ReadFile(path), 1));
        };
        for (const auto& file : profile.m_Files)
            addGameFile(file.m_Path, Ant::GameBuild::ResolveProjectInput(projectRoot, file.m_Source));
        if (profile.m_Managed)
        {
            const auto published = Ant::GameBuild::PublishManagedGame(*profile.m_Managed, projectRoot, cache.Directory());
            for (const auto& file : {published.m_Assembly, published.m_RuntimeConfig, published.m_Dependencies})
                addGameFile("Game/"+file.filename().generic_string(),file);
            if (!options.m_DotnetRoot.empty())
            {
                for (const auto& [path,sourceFile] : Ant::GameBuild::PrivateRuntimeFiles(options.m_DotnetRoot, published.m_RuntimeConfig))
                    addGameFile(path,sourceFile);
            }
        }
        else if (!options.m_DotnetRoot.empty())
            throw std::runtime_error("--dotnet-root requires a managed project");
        std::ranges::sort(cooked.m_Manifest.m_Files,{},&RuntimeFile::m_Path);
        StageRuntimeBinary(stage.Get(), options.m_Runtime, cooked.m_Manifest);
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
        WriteFile(reportFile, Ant::Json::Write(Value::FromObject({
            { "Format", Value::FromString("AntCookProvenance") },
            { "Version", Value::FromInt64(RuntimePackageVersion) },
            { "DerivedBuilds", Value::FromUInt64(cache.Builds()) },
            { "CacheHits", Value::FromUInt64(cache.Hits()) },
            { "AssetFilesPublished", Value::FromUInt64(manifest.m_Assets.size()) },
            { "SourceProject", Value::FromString(source.m_Context.GetProjectFile().generic_string()) },
            { "SourceProjectSha256", Value::FromString(ComputeContentSha256(ReadFile(source.m_Context.GetProjectFile()))) },
            { "ManifestSha256", Value::FromString(manifestHash) },
            { "StartupScene", Value::FromString(startupAsset.m_Path.ToString()) },
            { "Assets", Value::FromArray(std::move(cooked.m_Provenance)) },
        })));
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
        const auto result = Cook(ParseOptions(argc, argv));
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
