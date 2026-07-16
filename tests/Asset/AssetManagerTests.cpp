#include "AssetImporter.h"
#include "AssetManager.h"
#include "AssetRegistry.h"
#include "MaterialAsset.h"
#include "ProjectContext.h"
#include "StaticMeshAsset.h"
#include "TextureAsset.h"
#include "Logging/Log.h"

#include <catch_amalgamated.hpp>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace
{
    static_assert(!std::is_copy_constructible_v<Ant::Asset::AssetManager>);
    static_assert(!std::is_copy_assignable_v<Ant::Asset::AssetManager>);
    static_assert(!std::is_move_constructible_v<Ant::Asset::AssetManager>);
    static_assert(!std::is_move_assignable_v<Ant::Asset::AssetManager>);
    static_assert(!std::is_constructible_v<
        Ant::Asset::AssetManager,
        Ant::Asset::AssetRegistry&&,
        const Ant::Asset::AssetImporter&>);
    static_assert(!std::is_constructible_v<
        Ant::Asset::AssetManager,
        const Ant::Asset::AssetRegistry&,
        Ant::Asset::AssetImporter&&>);
    static_assert(!std::is_constructible_v<
        Ant::Asset::AssetManager,
        Ant::Asset::AssetRegistry&&,
        Ant::Asset::AssetImporter&&>);

    template <typename TRegistry, typename TImporter>
    concept CanResetAssetManager = requires(
        Ant::Asset::AssetManager& manager,
        TRegistry&& registry,
        TImporter&& importer)
    {
        manager.Reset(
            std::forward<TRegistry>(registry),
            std::forward<TImporter>(importer));
    };

    static_assert(!CanResetAssetManager<
        Ant::Asset::AssetRegistry,
        const Ant::Asset::AssetImporter&>);
    static_assert(!CanResetAssetManager<
        const Ant::Asset::AssetRegistry&,
        Ant::Asset::AssetImporter>);
    static_assert(!CanResetAssetManager<
        Ant::Asset::AssetRegistry,
        Ant::Asset::AssetImporter>);

    class CallbackLogSink final : public Ant::Core::ILogSink
    {
    public:
        explicit CallbackLogSink(std::function<void(const Ant::Core::LogRecord&)> callback)
            : m_Callback(std::move(callback))
        {
        }

        void Serialize(const Ant::Core::LogRecord& record) override
        {
            m_Callback(record);
        }

    private:
        std::function<void(const Ant::Core::LogRecord&)> m_Callback;
    };

    class ScopedLogSink final
    {
    public:
        explicit ScopedLogSink(Ant::SharedPtr<Ant::Core::ILogSink> sink)
        {
            Ant::Core::Logger::Get().ClearSinks();
            Ant::Core::Logger::Get().AddSink(std::move(sink));
        }

        ScopedLogSink(const ScopedLogSink&) = delete;
        ScopedLogSink& operator=(const ScopedLogSink&) = delete;

        ~ScopedLogSink()
        {
            Ant::Core::Logger::Get().ResetToDefaultSinks();
        }
    };

    class ScopedNamedLogVerbosity final
    {
    public:
        ScopedNamedLogVerbosity(
            std::string categoryName,
            Ant::Core::LogVerbosity verbosity)
            : m_CategoryName(std::move(categoryName))
            , m_bSet(Ant::Core::LogRegistry::Get().SetCategoryVerbosity(
                  m_CategoryName,
                  verbosity))
        {
        }

        ScopedNamedLogVerbosity(const ScopedNamedLogVerbosity&) = delete;
        ScopedNamedLogVerbosity& operator=(const ScopedNamedLogVerbosity&) = delete;

        ~ScopedNamedLogVerbosity()
        {
            if (m_bSet)
            {
                (void)Ant::Core::LogRegistry::Get().ResetCategoryVerbosity(m_CategoryName);
            }
        }

        [[nodiscard]] bool IsValid() const noexcept { return m_bSet; }

    private:
        std::string m_CategoryName;
        bool m_bSet = false;
    };

    struct DestructorReentryProbe final
    {
        Ant::Asset::AssetManager* m_Manager = nullptr;
        const Ant::Asset::AssetRegistry* m_Registry = nullptr;
        const Ant::Asset::AssetImporter* m_Importer = nullptr;
        Ant::Asset::AssetPath m_PreloadedPath;
        Ant::Asset::AssetHandle m_PreloadedHandle;
        Ant::Asset::AssetHandle m_SelfHandle;
        Ant::Asset::AssetLoadResult m_PathLoad;
        Ant::Asset::AssetLoadResult m_ReferenceLoad;
        bool m_bReleaseSucceeded = false;
        bool m_bSelfResolved = false;
        bool m_bSelfReportedLoaded = false;
        bool m_bForgedNextGenerationReportedLoaded = false;
        bool m_bResetAttempted = false;
        bool m_bInvoked = false;
    };

    class ReentrantStaticMeshAsset final : public Ant::Asset::StaticMeshAsset
    {
    public:
        explicit ReentrantStaticMeshAsset(DestructorReentryProbe& probe) noexcept
            : m_Probe(&probe)
        {
        }

        ~ReentrantStaticMeshAsset()
        {
            if (m_Probe == nullptr || m_Probe->m_bInvoked)
            {
                return;
            }

            DestructorReentryProbe& probe = *m_Probe;
            probe.m_bInvoked = true;
            if (probe.m_SelfHandle.IsValid())
            {
                probe.m_bSelfReportedLoaded = probe.m_Manager->IsLoaded(probe.m_SelfHandle);
                probe.m_bSelfResolved =
                    probe.m_Manager->ResolveStaticMesh(probe.m_SelfHandle) != nullptr;
                const Ant::Asset::AssetHandle forgedNextGeneration{
                    probe.m_SelfHandle.m_Index,
                    probe.m_SelfHandle.m_Generation ==
                            std::numeric_limits<std::uint32_t>::max()
                        ? 1u
                        : probe.m_SelfHandle.m_Generation + 1u,
                };
                probe.m_bForgedNextGenerationReportedLoaded =
                    probe.m_Manager->IsLoaded(forgedNextGeneration);
            }
            probe.m_PathLoad = probe.m_Manager->Load(probe.m_PreloadedPath);
            probe.m_ReferenceLoad = probe.m_Manager->Load(
                Ant::Asset::AssetReference(probe.m_PreloadedPath.ToString()));
            probe.m_bReleaseSucceeded = probe.m_Manager->Release(probe.m_PreloadedHandle);
            probe.m_bResetAttempted = true;
            probe.m_Manager->Reset(*probe.m_Registry, *probe.m_Importer);
        }

    private:
        DestructorReentryProbe* m_Probe = nullptr;
    };

    struct ManagerTeardownProbe final
    {
        Ant::Asset::AssetManager* m_Manager = nullptr;
        const Ant::Asset::AssetRegistry* m_Registry = nullptr;
        const Ant::Asset::AssetImporter* m_Importer = nullptr;
        Ant::Asset::AssetPath m_Path;
        Ant::Asset::AssetHandle m_SelfHandle;
        Ant::Asset::AssetHandle m_FoundHandle;
        Ant::Asset::AssetReference m_Reference;
        Ant::Asset::AssetLoadResult m_LoadResult;
        std::size_t m_ObservedLoadedCount = 0;
        std::uint32_t m_ObservedReferenceCount = 0;
        bool m_bAnyResolveSucceeded = false;
        bool m_bReleaseSucceeded = false;
        bool m_bSelfReportedLoaded = false;
        bool m_bResetReturned = false;
        bool m_bInvoked = false;
        bool m_bCompleted = false;
    };

    class ManagerTeardownStaticMeshAsset final : public Ant::Asset::StaticMeshAsset
    {
    public:
        explicit ManagerTeardownStaticMeshAsset(ManagerTeardownProbe& probe) noexcept
            : m_Probe(&probe)
        {
        }

        ~ManagerTeardownStaticMeshAsset()
        {
            if (m_Probe == nullptr || m_Probe->m_bInvoked)
            {
                return;
            }

            ManagerTeardownProbe& probe = *m_Probe;
            probe.m_bInvoked = true;
            probe.m_ObservedLoadedCount = probe.m_Manager->GetLoadedCount();
            probe.m_bSelfReportedLoaded = probe.m_Manager->IsLoaded(probe.m_SelfHandle);
            probe.m_bAnyResolveSucceeded =
                probe.m_Manager->ResolveStaticMesh(probe.m_SelfHandle) != nullptr;
            probe.m_bAnyResolveSucceeded =
                probe.m_bAnyResolveSucceeded ||
                probe.m_Manager->ResolveMaterial(probe.m_SelfHandle) != nullptr;
            probe.m_bAnyResolveSucceeded =
                probe.m_bAnyResolveSucceeded ||
                probe.m_Manager->ResolveTexture(probe.m_SelfHandle) != nullptr;
            probe.m_bAnyResolveSucceeded =
                probe.m_bAnyResolveSucceeded ||
                probe.m_Manager->ResolveSceneDocument(probe.m_SelfHandle) != nullptr;
            probe.m_FoundHandle = probe.m_Manager->FindLoadedHandle(probe.m_Path);
            probe.m_Reference = probe.m_Manager->GetAssetReference(probe.m_SelfHandle);
            probe.m_ObservedReferenceCount =
                probe.m_Manager->GetReferenceCountForTesting(probe.m_SelfHandle);
            probe.m_LoadResult = probe.m_Manager->Load(probe.m_Path);
            probe.m_bReleaseSucceeded = probe.m_Manager->Release(probe.m_SelfHandle);
            probe.m_Manager->Reset(*probe.m_Registry, *probe.m_Importer);
            probe.m_bResetReturned = true;
            probe.m_bCompleted = true;
        }

    private:
        ManagerTeardownProbe* m_Probe = nullptr;
    };

    struct NestedWrongTypeImportCounts final
    {
        std::uint32_t m_Root = 0;
        std::uint32_t m_Dependency = 0;
        std::uint32_t m_Nested = 0;
    };

    Ant::Project::ProjectContext OpenSampleProjectForManager()
    {
        const std::filesystem::path sampleProject =
            std::filesystem::path(ANT_SAMPLE_PROJECT_DIR) / "Sample.antproject";
        Ant::Project::ProjectContextOpenResult result =
            Ant::Project::ProjectContext::Open(sampleProject);
        REQUIRE(result.IsValid());
        return result.m_Context;
    }

    Ant::Asset::AssetRegistry BuildSampleRegistry(const Ant::Project::ProjectContext& context)
    {
        Ant::Asset::AssetRegistry registry;
        registry.ScanContentRoots(context);
        REQUIRE(registry.GetDiagnostics().empty());
        return registry;
    }

    Ant::Asset::AssetPath ParseAssetPath(std::string_view path)
    {
        const auto result = Ant::Asset::AssetPath::Parse(path);
        REQUIRE(result.HasValue());
        return result.GetValue();
    }

    void RegisterReentrantStaticMeshImporter(
        Ant::Asset::AssetImporter& importer,
        DestructorReentryProbe& probe)
    {
        importer.Register(
            Ant::Asset::AssetType::StaticMesh,
            ".antmesh",
            [&probe](const Ant::Asset::AssetImportRequest& request)
            {
                Ant::Asset::LoadedAsset loaded;
                loaded.m_Data = request.m_Data;
                loaded.m_Type = Ant::Asset::AssetType::StaticMesh;
                loaded.m_StaticMesh = Ant::MakeShared<ReentrantStaticMeshAsset>(probe);
                return Ant::Asset::AssetImportResult{
                    .m_bSuccess = true,
                    .m_LoadedAsset = std::move(loaded),
                };
            });
    }

    Ant::Asset::AssetImportResult MakeMaterialImportResult(
        const Ant::Asset::AssetImportRequest& request,
        std::string dependencyPath,
        std::string debugName)
    {
        Ant::Asset::LoadedAsset loaded;
        loaded.m_Data = request.m_Data;
        loaded.m_Type = Ant::Asset::AssetType::Material;
        loaded.m_Material = Ant::MakeShared<Ant::Asset::MaterialAsset>(
            Ant::Math::LinearColor(1.0f, 1.0f, 1.0f, 1.0f),
            Ant::Asset::AssetReference(std::move(dependencyPath)),
            Ant::Asset::AssetHandle{},
            std::move(debugName));
        return Ant::Asset::AssetImportResult{
            .m_bSuccess = true,
            .m_LoadedAsset = std::move(loaded),
        };
    }

    Ant::Asset::AssetImportResult MakeTextureImportResult(
        const Ant::Asset::AssetImportRequest& request)
    {
        Ant::Asset::LoadedAsset loaded;
        loaded.m_Data = request.m_Data;
        loaded.m_Type = Ant::Asset::AssetType::Texture;
        loaded.m_Texture = Ant::MakeShared<Ant::Asset::TextureAsset>(
            1,
            1,
            Ant::Asset::TexturePixelFormat::R8G8B8A8Unorm,
            4,
            std::vector<std::uint8_t>{ 255, 255, 255, 255 },
            "TransactionTexture");
        return Ant::Asset::AssetImportResult{
            .m_bSuccess = true,
            .m_LoadedAsset = std::move(loaded),
        };
    }

    Ant::Asset::AssetImporter BuildInvalidTextureImporter(
        std::function<void(Ant::Asset::LoadedAsset&)> invalidate)
    {
        Ant::Asset::AssetImporter importer;
        importer.Register(
            Ant::Asset::AssetType::StaticMesh,
            ".antmesh",
            [](const Ant::Asset::AssetImportRequest& request)
            {
                Ant::Asset::LoadedAsset loaded;
                loaded.m_Data = request.m_Data;
                loaded.m_Type = Ant::Asset::AssetType::StaticMesh;
                loaded.m_StaticMesh = Ant::MakeShared<Ant::Asset::StaticMeshAsset>();
                return Ant::Asset::AssetImportResult{
                    .m_bSuccess = true,
                    .m_LoadedAsset = std::move(loaded),
                };
            });
        importer.Register(
            Ant::Asset::AssetType::Texture,
            ".anttex",
            [invalidate = std::move(invalidate)](const Ant::Asset::AssetImportRequest& request)
            {
                Ant::Asset::AssetImportResult result = MakeTextureImportResult(request);
                invalidate(result.m_LoadedAsset);
                return result;
            });
        return importer;
    }

    std::filesystem::path UniqueNestedWrongTypeRoot(std::string_view suffix)
    {
        return std::filesystem::temp_directory_path() /
            ("AntAssetManagerNestedRollback-" + std::string(suffix) + "-" +
             std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    }

    Ant::Asset::AssetRegistry BuildNestedWrongTypeRegistry(const std::filesystem::path& root)
    {
        std::error_code cleanupError;
        std::filesystem::remove_all(root, cleanupError);
        REQUIRE_FALSE(cleanupError);
        std::filesystem::create_directories(root, cleanupError);
        REQUIRE_FALSE(cleanupError);

        const auto writeFile = [](const std::filesystem::path& path, std::string_view contents)
        {
            std::ofstream output(path);
            REQUIRE(output.is_open());
            output << contents;
        };
        writeFile(root / "Root.antmat", "root material");
        writeFile(
            root / "Root.antmeta",
            R"({"FileVersion":1,"Id":"11111111-1111-1111-1111-111111111111","Type":"Material"})");
        writeFile(root / "Nested.antmat", "nested material");
        writeFile(
            root / "Nested.antmeta",
            R"({"FileVersion":1,"Id":"22222222-2222-2222-2222-222222222222","Type":"Material"})");
        writeFile(root / "Leaf.anttex", "leaf texture");
        writeFile(
            root / "Leaf.antmeta",
            R"({"FileVersion":1,"Id":"33333333-3333-3333-3333-333333333333","Type":"Texture"})");

        Ant::Asset::AssetRegistry registry;
        const Ant::Asset::AssetRegistryScanResult scan = registry.ScanContentRoots(
            "NestedRollback",
            std::vector<Ant::Asset::AssetContentRoot>{
                Ant::Asset::AssetContentRoot{ .m_Name = "Game", .m_Path = root },
            });
        REQUIRE(scan.m_bPublished);
        REQUIRE(scan.m_Diagnostics.empty());
        return registry;
    }

    Ant::Asset::AssetImporter BuildNestedWrongTypeImporter(
        NestedWrongTypeImportCounts& counts,
        const Ant::Asset::AssetPath& rootPath,
        const Ant::Asset::AssetPath& dependencyPath,
        const Ant::Asset::AssetPath& nestedPath)
    {
        Ant::Asset::AssetImporter importer;
        importer.Register(
            Ant::Asset::AssetType::Material,
            ".antmat",
            [&counts, rootPath, dependencyPath, nestedPath](
                const Ant::Asset::AssetImportRequest& request)
            {
                if (request.m_Data.m_Path == rootPath)
                {
                    ++counts.m_Root;
                    return MakeMaterialImportResult(
                        request,
                        dependencyPath.ToString(),
                        "TransactionRoot");
                }
                if (request.m_Data.m_Path == dependencyPath)
                {
                    ++counts.m_Dependency;
                    return MakeMaterialImportResult(
                        request,
                        nestedPath.ToString(),
                        "NestedMaterial");
                }
                return Ant::Asset::AssetImportResult{
                    .m_ErrorMessage = "unexpected material in nested rollback test",
                };
            });
        importer.Register(
            Ant::Asset::AssetType::Texture,
            ".anttex",
            [&counts, nestedPath](const Ant::Asset::AssetImportRequest& request)
            {
                if (request.m_Data.m_Path != nestedPath)
                {
                    return Ant::Asset::AssetImportResult{
                        .m_ErrorMessage = "unexpected texture in nested rollback test",
                    };
                }
                ++counts.m_Nested;
                return MakeTextureImportResult(request);
            });
        return importer;
    }
}

TEST_CASE("AssetImporter selects callbacks by type and extension", "[Asset][Manager]")
{
    Ant::Asset::AssetImporter importer;
    importer.Register(
        Ant::Asset::AssetType::Material,
        ".antmat",
        [](const Ant::Asset::AssetImportRequest& request)
        {
            Ant::Asset::AssetImportResult result;
            result.m_bSuccess = true;
            result.m_LoadedAsset.m_Data = request.m_Data;
            result.m_LoadedAsset.m_Type = Ant::Asset::AssetType::Material;
            result.m_LoadedAsset.m_Material = Ant::MakeShared<Ant::Asset::MaterialAsset>();
            return result;
        });

    Ant::Asset::AssetData material;
    material.m_Type = Ant::Asset::AssetType::Material;
    material.m_SourceFile = "Checker.antmat";

    CHECK(importer.Import(material).m_bSuccess);

    material.m_Type = Ant::Asset::AssetType::Texture;
    const Ant::Asset::AssetImportResult wrongType = importer.Import(material);
    CHECK_FALSE(wrongType.m_bSuccess);
    CHECK(wrongType.m_ErrorMessage.find("importer") != std::string::npos);
}

TEST_CASE("AssetManager caches loads by stable identity and invalidates stale handles", "[Asset][Manager]")
{
    const Ant::Project::ProjectContext context = OpenSampleProjectForManager();
    Ant::Asset::AssetRegistry registry = BuildSampleRegistry(context);

    Ant::Asset::AssetImporter importer = Ant::Asset::AssetImporter::CreateDefault();
    importer.Register(
        Ant::Asset::AssetType::Material,
        ".antmat",
        [](const Ant::Asset::AssetImportRequest& request)
        {
            Ant::Asset::AssetImportResult result;
            result.m_bSuccess = true;
            result.m_LoadedAsset.m_Data = request.m_Data;
            result.m_LoadedAsset.m_Type = Ant::Asset::AssetType::Material;
            result.m_LoadedAsset.m_Material = Ant::MakeShared<Ant::Asset::MaterialAsset>();
            return result;
        });

    Ant::Asset::AssetManager manager(registry, importer);
    const Ant::Asset::AssetPath meshPath =
        Ant::Asset::AssetPath::Parse("asset://Game/Meshes/Triangle.antmesh").GetValue();

    const Ant::Asset::AssetLoadResult firstLoad = manager.Load(meshPath);
    REQUIRE(firstLoad.IsValid());
    REQUIRE(manager.ResolveStaticMesh(firstLoad.m_Handle) != nullptr);

    const Ant::Asset::AssetLoadResult secondLoad = manager.Load(meshPath);
    REQUIRE(secondLoad.IsValid());
    CHECK(secondLoad.m_Handle == firstLoad.m_Handle);
    CHECK(manager.GetLoadedCount() == 1);

    CHECK(manager.Release(firstLoad.m_Handle));
    CHECK(manager.IsLoaded(secondLoad.m_Handle));
    CHECK(manager.Release(secondLoad.m_Handle));
    CHECK_FALSE(manager.IsLoaded(secondLoad.m_Handle));
    CHECK(manager.ResolveStaticMesh(secondLoad.m_Handle) == nullptr);
    CHECK(manager.GetLoadedCount() == 0);
}

TEST_CASE("AssetManager builds canonical references from loaded assets", "[Asset][Manager][Identity][M9]")
{
    const Ant::Project::ProjectContext context = OpenSampleProjectForManager();
    Ant::Asset::AssetRegistry registry = BuildSampleRegistry(context);
    Ant::Asset::AssetImporter importer = Ant::Asset::AssetImporter::CreateDefault();
    Ant::Asset::AssetManager manager(registry, importer);
    const Ant::Asset::AssetPath meshPath =
        ParseAssetPath("asset://Game/Meshes/Triangle.antmesh");
    const Ant::Asset::AssetData* meshData = registry.FindByPath(meshPath);
    REQUIRE(meshData != nullptr);

    const Ant::Asset::AssetLoadResult load = manager.Load(meshPath);
    REQUIRE(load.IsValid());
    const Ant::Asset::AssetReference reference = manager.GetAssetReference(load.m_Handle);

    CHECK(reference.IsPersistent());
    CHECK(reference.GetId() == meshData->m_Id);
    CHECK(reference.GetAssetPath() == meshData->m_Path);
    CHECK(reference.GetTypeHint() == meshData->m_Type);
    CHECK_FALSE(manager.GetAssetReference(Ant::Asset::AssetHandle{}).IsValid());

    REQUIRE(manager.Release(load.m_Handle));
    CHECK_FALSE(manager.GetAssetReference(load.m_Handle).IsValid());
}

TEST_CASE("AssetManager treats persistent ids as authoritative while validating type", "[Asset][Manager][M9]")
{
    const Ant::Project::ProjectContext context = OpenSampleProjectForManager();
    Ant::Asset::AssetRegistry registry = BuildSampleRegistry(context);
    Ant::Asset::AssetImporter importer = Ant::Asset::AssetImporter::CreateDefault();
    importer.Register(
        Ant::Asset::AssetType::Material,
        ".antmat",
        [](const Ant::Asset::AssetImportRequest& request)
        {
            return MakeMaterialImportResult(request, {}, "PersistentMaterial");
        });
    Ant::Asset::AssetManager manager(registry, importer);

    const Ant::Asset::AssetData* mesh = registry.FindByPath(
        Ant::Asset::AssetPath::Parse("asset://Game/Meshes/Triangle.antmesh").GetValue());
    const Ant::Asset::AssetData* material = registry.FindByPath(
        Ant::Asset::AssetPath::Parse("asset://Game/Materials/Checker.antmat").GetValue());
    REQUIRE(mesh != nullptr);
    REQUIRE(material != nullptr);

    const Ant::Asset::AssetReference mismatchedPath =
        Ant::Asset::AssetReference::FromIdAndPath(
            material->m_Id,
            mesh->m_Path,
            Ant::Asset::AssetType::Material);
    const Ant::Asset::AssetLoadResult pathMismatch = manager.Load(mismatchedPath);
    REQUIRE(pathMismatch.IsValid());
    CHECK(manager.ResolveMaterial(pathMismatch.m_Handle) != nullptr);
    CHECK(manager.GetAssetReference(pathMismatch.m_Handle).GetAssetPath() == material->m_Path);
    CHECK(manager.Release(pathMismatch.m_Handle));

    const Ant::Asset::AssetReference mismatchedType =
        Ant::Asset::AssetReference::FromIdAndPath(
            mesh->m_Id,
            mesh->m_Path,
            Ant::Asset::AssetType::Material);
    const Ant::Asset::AssetLoadResult typeMismatch = manager.Load(mismatchedType);
    CHECK_FALSE(typeMismatch.IsValid());
    CHECK(typeMismatch.GetErrorMessage().find("type mismatch") != std::string::npos);
}

TEST_CASE("AssetManager rejects a persistent reference whose serialized identity is None", "[Asset][Manager][M9]")
{
    const Ant::Project::ProjectContext context = OpenSampleProjectForManager();
    Ant::Asset::AssetRegistry registry = BuildSampleRegistry(context);
    Ant::Asset::AssetImporter importer = Ant::Asset::AssetImporter::CreateDefault();
    Ant::Asset::AssetManager manager(registry, importer);
    const Ant::Asset::AssetData* mesh = registry.FindByPath(
        ParseAssetPath("asset://Game/Meshes/Triangle.antmesh"));
    REQUIRE(mesh != nullptr);
    const Ant::Asset::AssetReference noneReference =
        Ant::Asset::AssetReference::FromIdAndPath(
            mesh->m_Id,
            Ant::Asset::AssetPath{},
            mesh->m_Type);
    REQUIRE_FALSE(noneReference.IsValid());
    REQUIRE(noneReference.ToSerializedString() == "None");

    const Ant::Asset::AssetLoadResult result = manager.Load(noneReference);

    CHECK_FALSE(result.IsValid());
    CHECK(result.GetErrorMessage().find("invalid asset reference") != std::string::npos);
    CHECK(manager.GetLoadedCount() == 0);
}

TEST_CASE("AssetManager is never bound to a registry with duplicate persistent ids", "[Asset][Manager][M9]")
{
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "AntAssetManagerDuplicatePersistentId";
    std::error_code cleanupError;
    std::filesystem::remove_all(root, cleanupError);
    REQUIRE_FALSE(cleanupError);
    std::filesystem::create_directories(root, cleanupError);
    REQUIRE_FALSE(cleanupError);

    const auto writeFile = [](const std::filesystem::path& path, std::string_view contents)
    {
        std::ofstream output(path);
        REQUIRE(output.is_open());
        output << contents;
    };
    constexpr std::string_view SharedId = "aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee";
    writeFile(root / "A.anttex", "A");
    writeFile(root / "A.antmeta", "{\"FileVersion\":1,\"Id\":\"" + std::string(SharedId) + "\",\"Type\":\"Texture\"}");
    writeFile(root / "B.anttex", "B");
    writeFile(root / "B.antmeta", "{\"FileVersion\":1,\"Id\":\"" + std::string(SharedId) + "\",\"Type\":\"Texture\"}");

    Ant::Asset::AssetRegistry registry;
    const Ant::Asset::AssetRegistryScanResult scan = registry.ScanContentRoots(
        "DuplicatePersistentId",
        std::vector<Ant::Asset::AssetContentRoot>{
            Ant::Asset::AssetContentRoot{ .m_Name = "Game", .m_Path = root },
        });
    CHECK_FALSE(scan.m_bPublished);
    REQUIRE(scan.m_Diagnostics.size() == 1);
    CHECK(scan.m_Diagnostics[0].m_Message.find("duplicate persistent asset id") !=
        std::string::npos);
    CHECK(registry.EnumerateAssets().empty());

    std::filesystem::remove_all(root, cleanupError);
    CHECK_FALSE(cleanupError);
}

TEST_CASE("AssetManager is never bound to a registry with duplicate paths", "[Asset][Manager][M9]")
{
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "AntAssetManagerDuplicatePathIdentity";
    const std::filesystem::path rootA = root / "A";
    const std::filesystem::path rootB = root / "B";
    std::error_code cleanupError;
    std::filesystem::remove_all(root, cleanupError);
    REQUIRE_FALSE(cleanupError);
    std::filesystem::create_directories(rootA, cleanupError);
    REQUIRE_FALSE(cleanupError);
    std::filesystem::create_directories(rootB, cleanupError);
    REQUIRE_FALSE(cleanupError);

    const auto writeAsset = [](const std::filesystem::path& directory, std::string_view id)
    {
        std::ofstream source(directory / "Duplicate.anttex");
        REQUIRE(source.is_open());
        source << directory.filename().string();
        std::ofstream metadata(directory / "Duplicate.antmeta");
        REQUIRE(metadata.is_open());
        metadata << "{\"FileVersion\":1,\"Id\":\"" << id
                 << "\",\"Type\":\"Texture\"}";
    };
    writeAsset(rootA, "11111111-2222-3333-4444-555555555555");
    writeAsset(rootB, "aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee");

    Ant::Asset::AssetRegistry registry;
    const Ant::Asset::AssetRegistryScanResult scan = registry.ScanContentRoots(
        "DuplicatePathIdentity",
        std::vector<Ant::Asset::AssetContentRoot>{
            Ant::Asset::AssetContentRoot{ .m_Name = "Game", .m_Path = rootA },
            Ant::Asset::AssetContentRoot{ .m_Name = "Game", .m_Path = rootB },
        });
    CHECK_FALSE(scan.m_bPublished);
    REQUIRE(scan.m_Diagnostics.size() == 1);
    CHECK(scan.m_Diagnostics[0].m_Message.find("duplicate asset path") != std::string::npos);
    CHECK(registry.EnumerateAssets().empty());

    std::filesystem::remove_all(root, cleanupError);
    CHECK_FALSE(cleanupError);
}

TEST_CASE("AssetManager rejects a registry rescan during import until Reset", "[Asset][Manager][Revision]")
{
    const Ant::Project::ProjectContext context = OpenSampleProjectForManager();
    Ant::Asset::AssetRegistry registry = BuildSampleRegistry(context);
    Ant::Asset::AssetImporter importer = Ant::Asset::AssetImporter::CreateDefault();
    bool bRescanOnImport = true;
    Ant::Asset::AssetRegistryScanResult callbackScan;
    importer.Register(
        Ant::Asset::AssetType::Texture,
        ".anttex",
        [&](const Ant::Asset::AssetImportRequest& request)
        {
            if (bRescanOnImport)
            {
                bRescanOnImport = false;
                callbackScan = registry.ScanContentRoots(context);
            }
            return MakeTextureImportResult(request);
        });

    Ant::Asset::AssetManager manager(registry, importer);
    const Ant::Asset::AssetPath texturePath =
        ParseAssetPath("asset://Game/Textures/Checker.anttex");
    const Ant::Asset::AssetLoadResult interrupted = manager.Load(texturePath);

    REQUIRE(callbackScan.m_bPublished);
    CHECK_FALSE(interrupted.IsValid());
    CHECK(interrupted.GetErrorMessage().find("registry changed") != std::string::npos);
    CHECK(manager.GetLoadedCount() == 0);
    CHECK_FALSE(manager.FindLoadedHandle(texturePath).IsValid());

    const Ant::Asset::AssetLoadResult stale = manager.Load(texturePath);
    CHECK_FALSE(stale.IsValid());
    CHECK(stale.GetErrorMessage().find("Reset") != std::string::npos);

    manager.Reset(registry, importer);
    const Ant::Asset::AssetLoadResult recovered = manager.Load(texturePath);
    REQUIRE(recovered.IsValid());
    CHECK(manager.ResolveTexture(recovered.m_Handle) != nullptr);
    CHECK(manager.Release(recovered.m_Handle));
}

TEST_CASE("AssetManager rolls back publication when a success callback rescans the registry", "[Asset][Manager][Revision][Logging]")
{
    const Ant::Project::ProjectContext context = OpenSampleProjectForManager();
    Ant::Asset::AssetRegistry registry = BuildSampleRegistry(context);
    Ant::Asset::AssetImporter importer = Ant::Asset::AssetImporter::CreateDefault();
    Ant::Asset::AssetManager manager(registry, importer);
    const Ant::Asset::AssetPath texturePath =
        ParseAssetPath("asset://Game/Textures/Checker.anttex");
    const std::string loadedMessage = "Loaded Texture asset " + texturePath.ToString();
    bool bSinkInvoked = false;
    Ant::Asset::AssetRegistryScanResult callbackScan;
    Ant::Asset::AssetLoadResult interrupted;
    {
        auto sink = Ant::MakeShared<CallbackLogSink>(
            [&](const Ant::Core::LogRecord& record)
            {
                if (bSinkInvoked || record.m_Message.find(loadedMessage) == std::string::npos)
                {
                    return;
                }
                bSinkInvoked = true;
                callbackScan = registry.ScanContentRoots(context);
            });
        const ScopedNamedLogVerbosity scopedVerbosity(
            "LogAssetManager",
            Ant::Core::LogVerbosity::Verbose);
        REQUIRE(scopedVerbosity.IsValid());
        const ScopedLogSink scopedSink(std::move(sink));
        interrupted = manager.Load(texturePath);
    }

    REQUIRE(bSinkInvoked);
    REQUIRE(callbackScan.m_bPublished);
    CHECK_FALSE(interrupted.IsValid());
    CHECK(interrupted.GetErrorMessage().find("registry changed") != std::string::npos);
    CHECK(manager.GetLoadedCount() == 0);
    CHECK(manager.GetPathCacheEntryCountForTesting() == 0);
    CHECK(manager.GetIdCacheEntryCountForTesting() == 0);

    const Ant::Asset::AssetLoadResult stale = manager.Load(texturePath);
    CHECK_FALSE(stale.IsValid());
    manager.Reset(registry, importer);
    const Ant::Asset::AssetLoadResult recovered = manager.Load(texturePath);
    REQUIRE(recovered.IsValid());
    CHECK(manager.Release(recovered.m_Handle));
}

TEST_CASE("AssetManager rejects loads from an active registry scan callback", "[Asset][Manager][Revision][Logging]")
{
    const Ant::Project::ProjectContext context = OpenSampleProjectForManager();
    Ant::Asset::AssetRegistry registry = BuildSampleRegistry(context);
    Ant::Asset::AssetImporter importer = Ant::Asset::AssetImporter::CreateDefault();
    Ant::Asset::AssetManager manager(registry, importer);
    const Ant::Asset::AssetPath texturePath =
        ParseAssetPath("asset://Game/Textures/Checker.anttex");
    bool bSinkInvoked = false;
    Ant::Asset::AssetLoadResult callbackLoad;
    Ant::Asset::AssetRegistryScanResult scanResult;
    {
        auto sink = Ant::MakeShared<CallbackLogSink>(
            [&](const Ant::Core::LogRecord& record)
            {
                if (bSinkInvoked ||
                    record.m_Message.find("Asset scan complete: project=CallbackScan") ==
                        std::string::npos)
                {
                    return;
                }
                bSinkInvoked = true;
                callbackLoad = manager.Load(texturePath);
            });
        const ScopedLogSink scopedSink(std::move(sink));
        scanResult = registry.ScanContentRoots(
            "CallbackScan",
            std::vector<Ant::Asset::AssetContentRoot>{
                Ant::Asset::AssetContentRoot{
                    .m_Name = context.GetContentRoots()[0].m_Name,
                    .m_Path = context.GetContentRoots()[0].m_Path,
                },
            });
    }

    REQUIRE(bSinkInvoked);
    REQUIRE(scanResult.m_bPublished);
    CHECK_FALSE(callbackLoad.IsValid());
    CHECK(callbackLoad.GetErrorMessage().find("registry changed") != std::string::npos);
    CHECK(manager.GetLoadedCount() == 0);
    CHECK_FALSE(manager.FindLoadedHandle(texturePath).IsValid());

    manager.Reset(registry, importer);
    const Ant::Asset::AssetLoadResult recovered = manager.Load(texturePath);
    REQUIRE(recovered.IsValid());
    CHECK(manager.Release(recovered.m_Handle));
}

TEST_CASE("AssetManager rejects reference-count overflow without mutating ownership", "[Asset][Manager][ReferenceCount]")
{
    const Ant::Project::ProjectContext context = OpenSampleProjectForManager();
    Ant::Asset::AssetRegistry registry = BuildSampleRegistry(context);
    Ant::Asset::AssetImporter importer = Ant::Asset::AssetImporter::CreateDefault();
    Ant::Asset::AssetManager manager(registry, importer);
    const Ant::Asset::AssetPath texturePath =
        ParseAssetPath("asset://Game/Textures/Checker.anttex");
    const Ant::Asset::AssetLoadResult loaded = manager.Load(texturePath);
    REQUIRE(loaded.IsValid());
    REQUIRE(manager.SetReferenceCountForTesting(
        loaded.m_Handle,
        std::numeric_limits<std::uint32_t>::max()));

    const Ant::Asset::AssetLoadResult overflow = manager.Load(texturePath);

    CHECK_FALSE(overflow.IsValid());
    CHECK(overflow.GetErrorMessage().find("reference count") != std::string::npos);
    CHECK(manager.GetReferenceCountForTesting(loaded.m_Handle) ==
        std::numeric_limits<std::uint32_t>::max());
    CHECK(manager.GetLoadedCount() == 1);

    REQUIRE(manager.SetReferenceCountForTesting(loaded.m_Handle, 1));
    CHECK(manager.Release(loaded.m_Handle));
}

TEST_CASE("AssetManager rejects malformed successful importer results before load state changes", "[Asset][Manager][M9]")
{
    const Ant::Project::ProjectContext context = OpenSampleProjectForManager();
    Ant::Asset::AssetRegistry registry = BuildSampleRegistry(context);
    const Ant::Asset::AssetPath preloadedPath =
        ParseAssetPath("asset://Game/Meshes/Triangle.antmesh");
    const Ant::Asset::AssetPath texturePath =
        ParseAssetPath("asset://Game/Textures/Checker.anttex");
    const Ant::Asset::AssetPath incorrectPath =
        ParseAssetPath("asset://Game/Materials/Checker.antmat");

    const std::vector<std::pair<std::string_view, std::function<void(Ant::Asset::LoadedAsset&)>>>
        invalidResults{
            { "identity", [incorrectPath](Ant::Asset::LoadedAsset& asset) { asset.m_Data.m_Path = incorrectPath; } },
            { "type", [](Ant::Asset::LoadedAsset& asset) { asset.m_Type = Ant::Asset::AssetType::Material; } },
            { "embedded data type", [](Ant::Asset::LoadedAsset& asset) { asset.m_Data.m_Type = Ant::Asset::AssetType::Material; } },
            { "payload", [](Ant::Asset::LoadedAsset& asset) { asset.m_Material = Ant::MakeShared<Ant::Asset::MaterialAsset>(); } },
            { "reference count", [](Ant::Asset::LoadedAsset& asset) { asset.m_ReferenceCount = 2; } },
            { "dependent handles", [](Ant::Asset::LoadedAsset& asset) { asset.m_DependentHandles.push_back({}); } },
        };

    for (const auto& [description, invalidate] : invalidResults)
    {
        INFO(description);
        Ant::Asset::AssetImporter importer = BuildInvalidTextureImporter(invalidate);
        Ant::Asset::AssetManager manager(registry, importer);

        const Ant::Asset::AssetLoadResult preloaded = manager.Load(preloadedPath);
        REQUIRE(preloaded.IsValid());
        const std::size_t loadedCountBefore = manager.GetLoadedCount();
        const std::uint32_t referenceCountBefore =
            manager.GetReferenceCountForTesting(preloaded.m_Handle);

        const Ant::Asset::AssetLoadResult result = manager.Load(texturePath);

        CHECK_FALSE(result.IsValid());
        CHECK(manager.GetLoadedCount() == loadedCountBefore);
        CHECK(manager.FindLoadedHandle(preloadedPath) == preloaded.m_Handle);
        CHECK_FALSE(manager.FindLoadedHandle(texturePath).IsValid());
        CHECK(manager.GetReferenceCountForTesting(preloaded.m_Handle) == referenceCountBefore);
    }
}

TEST_CASE("AssetManager never releases borrowed handles from rejected importer output", "[Asset][Manager][Transaction][Ownership]")
{
    const Ant::Project::ProjectContext context = OpenSampleProjectForManager();
    Ant::Asset::AssetRegistry registry = BuildSampleRegistry(context);
    const Ant::Asset::AssetPath dependencyPath =
        ParseAssetPath("asset://Game/Meshes/Triangle.antmesh");
    const Ant::Asset::AssetPath rejectedPath =
        ParseAssetPath("asset://Game/Textures/Checker.anttex");

    for (const bool bImporterReportsSuccess : { false, true })
    {
        CAPTURE(bImporterReportsSuccess);
        Ant::Asset::AssetHandle borrowedHandle;
        Ant::Asset::AssetImporter importer = Ant::Asset::AssetImporter::CreateDefault();
        importer.Register(
            Ant::Asset::AssetType::Texture,
            ".anttex",
            [&borrowedHandle, bImporterReportsSuccess](
                const Ant::Asset::AssetImportRequest& request)
            {
                Ant::Asset::AssetImportResult result = bImporterReportsSuccess
                    ? MakeTextureImportResult(request)
                    : Ant::Asset::AssetImportResult{
                        .m_ErrorMessage = "rejected importer sentinel",
                    };
                result.m_LoadedAsset.m_DependentHandles.push_back(borrowedHandle);
                return result;
            });
        Ant::Asset::AssetManager manager(registry, importer);

        const Ant::Asset::AssetLoadResult preloaded = manager.Load(dependencyPath);
        REQUIRE(preloaded.IsValid());
        borrowedHandle = preloaded.m_Handle;
        const std::size_t loadedCountBefore = manager.GetLoadedCount();
        const std::uint32_t referenceCountBefore =
            manager.GetReferenceCountForTesting(preloaded.m_Handle);

        const Ant::Asset::AssetLoadResult rejected = manager.Load(rejectedPath);

        CHECK_FALSE(rejected.IsValid());
        CHECK(manager.GetLoadedCount() == loadedCountBefore);
        CHECK(manager.FindLoadedHandle(dependencyPath) == preloaded.m_Handle);
        CHECK_FALSE(manager.FindLoadedHandle(rejectedPath).IsValid());
        CHECK(manager.GetReferenceCountForTesting(preloaded.m_Handle) == referenceCountBefore);
    }
}

TEST_CASE("AssetManager rejects prepopulated material runtime handles", "[Asset][Manager][Transaction][Ownership]")
{
    const Ant::Project::ProjectContext context = OpenSampleProjectForManager();
    Ant::Asset::AssetRegistry registry = BuildSampleRegistry(context);
    const Ant::Asset::AssetPath materialPath =
        ParseAssetPath("asset://Game/Materials/Checker.antmat");
    const Ant::Asset::AssetPath texturePath =
        ParseAssetPath("asset://Game/Textures/Checker.anttex");
    Ant::Asset::AssetHandle borrowedHandle;
    Ant::SharedPtr<Ant::Asset::MaterialAsset> escapedRejectedMaterial;
    Ant::Asset::AssetImporter importer = Ant::Asset::AssetImporter::CreateDefault();
    importer.Register(
        Ant::Asset::AssetType::Material,
        ".antmat",
        [&borrowedHandle, &escapedRejectedMaterial](const Ant::Asset::AssetImportRequest& request)
        {
            Ant::Asset::LoadedAsset loaded;
            loaded.m_Data = request.m_Data;
            loaded.m_Type = Ant::Asset::AssetType::Material;
            loaded.m_Material = Ant::MakeShared<Ant::Asset::MaterialAsset>(
                Ant::Math::LinearColor(1.0f, 1.0f, 1.0f, 1.0f),
                Ant::Asset::AssetReference{},
                borrowedHandle,
                "BorrowedHandle");
            escapedRejectedMaterial = loaded.m_Material;
            return Ant::Asset::AssetImportResult{
                .m_bSuccess = true,
                .m_LoadedAsset = std::move(loaded),
            };
        });
    Ant::Asset::AssetManager manager(registry, importer);

    const Ant::Asset::AssetLoadResult texture = manager.Load(texturePath);
    REQUIRE(texture.IsValid());
    borrowedHandle = texture.m_Handle;
    const std::uint32_t referenceCountBefore =
        manager.GetReferenceCountForTesting(texture.m_Handle);

    const Ant::Asset::AssetLoadResult material = manager.Load(materialPath);

    CHECK_FALSE(material.IsValid());
    CHECK(material.GetErrorMessage().find("prepopulated runtime handle") != std::string::npos);
    CHECK_FALSE(manager.FindLoadedHandle(materialPath).IsValid());
    CHECK(manager.FindLoadedHandle(texturePath) == texture.m_Handle);
    CHECK(manager.GetReferenceCountForTesting(texture.m_Handle) == referenceCountBefore);
    CHECK(manager.GetLoadedCount() == 1);
    REQUIRE(escapedRejectedMaterial != nullptr);
    CHECK(escapedRejectedMaterial->GetLoadedAlbedoTextureHandle() == borrowedHandle);
}

TEST_CASE("AssetManager detaches shared importer material payloads from runtime handles", "[Asset][Manager][Transaction][Ownership][Lifetime]")
{
    const Ant::Project::ProjectContext context = OpenSampleProjectForManager();
    Ant::Asset::AssetRegistry registry = BuildSampleRegistry(context);
    const Ant::Asset::AssetPath materialPath =
        ParseAssetPath("asset://Game/Materials/Checker.antmat");
    Ant::SharedPtr<Ant::Asset::MaterialAsset> cachedImporterMaterial =
        Ant::MakeShared<Ant::Asset::MaterialAsset>(
            Ant::Math::LinearColor(1.0f, 1.0f, 1.0f, 1.0f),
            Ant::Asset::AssetReference("asset://Game/Textures/Checker.anttex"),
            Ant::Asset::AssetHandle{},
            "CachedImporterMaterial");
    Ant::Asset::AssetImporter importer = Ant::Asset::AssetImporter::CreateDefault();
    importer.Register(
        Ant::Asset::AssetType::Material,
        ".antmat",
        [cachedImporterMaterial](const Ant::Asset::AssetImportRequest& request)
        {
            Ant::Asset::LoadedAsset loaded;
            loaded.m_Data = request.m_Data;
            loaded.m_Type = Ant::Asset::AssetType::Material;
            loaded.m_Material = cachedImporterMaterial;
            return Ant::Asset::AssetImportResult{
                .m_bSuccess = true,
                .m_LoadedAsset = std::move(loaded),
            };
        });
    Ant::Asset::AssetManager firstManager(registry, importer);
    Ant::Asset::AssetManager secondManager(registry, importer);

    const Ant::Asset::AssetLoadResult firstLoad = firstManager.Load(materialPath);
    REQUIRE(firstLoad.IsValid());
    Ant::SharedPtr<Ant::Asset::MaterialAsset> firstMaterial =
        firstManager.ResolveMaterial(firstLoad.m_Handle);
    REQUIRE(firstMaterial != nullptr);
    CHECK(firstMaterial.Get() != cachedImporterMaterial.Get());
    CHECK_FALSE(cachedImporterMaterial->GetLoadedAlbedoTextureHandle().IsValid());
    REQUIRE(firstMaterial->GetLoadedAlbedoTextureHandle().IsValid());

    const Ant::Asset::AssetLoadResult secondLoad = secondManager.Load(materialPath);
    REQUIRE(secondLoad.IsValid());
    Ant::SharedPtr<Ant::Asset::MaterialAsset> secondMaterial =
        secondManager.ResolveMaterial(secondLoad.m_Handle);
    REQUIRE(secondMaterial != nullptr);
    CHECK(secondMaterial.Get() != cachedImporterMaterial.Get());
    CHECK(secondMaterial.Get() != firstMaterial.Get());
    CHECK_FALSE(cachedImporterMaterial->GetLoadedAlbedoTextureHandle().IsValid());
    REQUIRE(secondMaterial->GetLoadedAlbedoTextureHandle().IsValid());

    CHECK(firstManager.Release(firstLoad.m_Handle));
    CHECK_FALSE(firstMaterial->GetLoadedAlbedoTextureHandle().IsValid());
    CHECK(secondMaterial->GetLoadedAlbedoTextureHandle().IsValid());
    CHECK(secondManager.Release(secondLoad.m_Handle));
    CHECK_FALSE(secondMaterial->GetLoadedAlbedoTextureHandle().IsValid());
}

TEST_CASE(
    "AssetManager blocks public ownership reentry from synchronous failure logging",
    "[Asset][Manager][Transaction][Ownership][Logging]")
{
    const Ant::Project::ProjectContext context = OpenSampleProjectForManager();
    Ant::Asset::AssetRegistry registry = BuildSampleRegistry(context);
    const Ant::Asset::AssetPath dependencyPath =
        ParseAssetPath("asset://Game/Meshes/Triangle.antmesh");
    const Ant::Asset::AssetPath rootPath =
        ParseAssetPath("asset://Game/Materials/Checker.antmat");

    Ant::Asset::AssetImporter importer = Ant::Asset::AssetImporter::CreateDefault();
    importer.Register(
        Ant::Asset::AssetType::Material,
        ".antmat",
        [](const Ant::Asset::AssetImportRequest&)
        {
            return Ant::Asset::AssetImportResult{
                .m_ErrorMessage = "synchronous ownership reentry sentinel",
            };
        });
    Ant::Asset::AssetManager manager(registry, importer);

    const Ant::Asset::AssetLoadResult preloaded = manager.Load(dependencyPath);
    REQUIRE(preloaded.IsValid());
    const std::size_t loadedCountBefore = manager.GetLoadedCount();
    const std::uint32_t referenceCountBefore =
        manager.GetReferenceCountForTesting(preloaded.m_Handle);

    bool bSinkInvoked = false;
    bool bReleaseSucceeded = false;
    Ant::Asset::AssetLoadResult reentrantPathLoad;
    Ant::Asset::AssetLoadResult reentrantReferenceLoad;
    auto sink = Ant::MakeShared<CallbackLogSink>(
        [&](const Ant::Core::LogRecord& record)
        {
            if (bSinkInvoked ||
                record.m_Message.find("synchronous ownership reentry sentinel") ==
                    std::string::npos)
            {
                return;
            }

            bSinkInvoked = true;
            reentrantPathLoad = manager.Load(dependencyPath);
            reentrantReferenceLoad = manager.Load(
                Ant::Asset::AssetReference(dependencyPath.ToString()));
            bReleaseSucceeded = manager.Release(preloaded.m_Handle);
            manager.Reset(registry, importer);
        });
    const ScopedLogSink scopedSink(std::move(sink));

    const Ant::Asset::AssetLoadResult result = manager.Load(rootPath);

    REQUIRE(bSinkInvoked);
    CHECK_FALSE(reentrantPathLoad.IsValid());
    CHECK(reentrantPathLoad.GetErrorMessage().find("load transaction is active") !=
        std::string::npos);
    CHECK_FALSE(reentrantReferenceLoad.IsValid());
    CHECK(reentrantReferenceLoad.GetErrorMessage().find("load transaction is active") !=
        std::string::npos);
    CHECK_FALSE(bReleaseSucceeded);
    CHECK_FALSE(result.IsValid());
    CHECK(manager.GetLoadedCount() == loadedCountBefore);
    CHECK(manager.FindLoadedHandle(dependencyPath) == preloaded.m_Handle);
    CHECK(manager.IsLoaded(preloaded.m_Handle));
    CHECK(manager.GetReferenceCountForTesting(preloaded.m_Handle) == referenceCountBefore);
    CHECK_FALSE(manager.FindLoadedHandle(rootPath).IsValid());
}

TEST_CASE(
    "AssetManager blocks payload destructor reentry throughout transaction rollback",
    "[Asset][Manager][Transaction][Ownership][Destructor]")
{
    const Ant::Project::ProjectContext context = OpenSampleProjectForManager();
    Ant::Asset::AssetRegistry registry = BuildSampleRegistry(context);
    const Ant::Asset::AssetPath preloadedPath =
        ParseAssetPath("asset://Game/Textures/Checker.anttex");
    const Ant::Asset::AssetPath dependencyPath =
        ParseAssetPath("asset://Game/Meshes/Triangle.antmesh");
    const Ant::Asset::AssetPath rootPath =
        ParseAssetPath("asset://Game/Materials/Checker.antmat");

    DestructorReentryProbe probe;
    Ant::Asset::AssetImporter importer = Ant::Asset::AssetImporter::CreateDefault();
    importer.Register(
        Ant::Asset::AssetType::Material,
        ".antmat",
        [dependencyPath](const Ant::Asset::AssetImportRequest& request)
        {
            return MakeMaterialImportResult(
                request,
                dependencyPath.ToString(),
                "WrongTypeRollbackRoot");
        });
    RegisterReentrantStaticMeshImporter(importer, probe);
    Ant::Asset::AssetManager manager(registry, importer);
    probe.m_Manager = &manager;
    probe.m_Registry = &registry;
    probe.m_Importer = &importer;
    probe.m_PreloadedPath = preloadedPath;

    const Ant::Asset::AssetLoadResult preloaded = manager.Load(preloadedPath);
    REQUIRE(preloaded.IsValid());
    probe.m_PreloadedHandle = preloaded.m_Handle;
    const std::size_t loadedCountBefore = manager.GetLoadedCount();
    const std::uint32_t referenceCountBefore =
        manager.GetReferenceCountForTesting(preloaded.m_Handle);

    const Ant::Asset::AssetLoadResult result = manager.Load(rootPath);

    REQUIRE(probe.m_bInvoked);
    CHECK(probe.m_bResetAttempted);
    CHECK_FALSE(probe.m_PathLoad.IsValid());
    CHECK(probe.m_PathLoad.GetErrorMessage().find("ownership mutation is active") !=
        std::string::npos);
    CHECK_FALSE(probe.m_ReferenceLoad.IsValid());
    CHECK(probe.m_ReferenceLoad.GetErrorMessage().find("ownership mutation is active") !=
        std::string::npos);
    CHECK_FALSE(probe.m_bReleaseSucceeded);
    CHECK_FALSE(result.IsValid());
    CHECK(result.GetErrorMessage().find("wrong asset type") != std::string::npos);
    REQUIRE(manager.GetLoadedCount() == loadedCountBefore);
    CHECK(manager.FindLoadedHandle(preloadedPath) == preloaded.m_Handle);
    CHECK(manager.IsLoaded(preloaded.m_Handle));
    CHECK(manager.GetReferenceCountForTesting(preloaded.m_Handle) == referenceCountBefore);
    CHECK_FALSE(manager.FindLoadedHandle(dependencyPath).IsValid());
    CHECK_FALSE(manager.FindLoadedHandle(rootPath).IsValid());

    const Ant::Asset::AssetLoadResult normalLoad = manager.Load(dependencyPath);
    REQUIRE(normalLoad.IsValid());
    CHECK(manager.Release(normalLoad.m_Handle));
    CHECK(manager.GetLoadedCount() == loadedCountBefore);
    CHECK(manager.Release(preloaded.m_Handle));
    CHECK(manager.GetLoadedCount() == 0);
}

TEST_CASE(
    "AssetManager blocks payload destructor reentry throughout public release",
    "[Asset][Manager][Transaction][Ownership][Destructor]")
{
    const Ant::Project::ProjectContext context = OpenSampleProjectForManager();
    Ant::Asset::AssetRegistry registry = BuildSampleRegistry(context);
    const Ant::Asset::AssetPath preloadedPath =
        ParseAssetPath("asset://Game/Textures/Checker.anttex");
    const Ant::Asset::AssetPath reentrantPath =
        ParseAssetPath("asset://Game/Meshes/Triangle.antmesh");

    DestructorReentryProbe probe;
    Ant::Asset::AssetImporter importer = Ant::Asset::AssetImporter::CreateDefault();
    RegisterReentrantStaticMeshImporter(importer, probe);
    Ant::Asset::AssetManager manager(registry, importer);
    probe.m_Manager = &manager;
    probe.m_Registry = &registry;
    probe.m_Importer = &importer;
    probe.m_PreloadedPath = preloadedPath;

    const Ant::Asset::AssetLoadResult preloaded = manager.Load(preloadedPath);
    const Ant::Asset::AssetLoadResult reentrant = manager.Load(reentrantPath);
    REQUIRE(preloaded.IsValid());
    REQUIRE(reentrant.IsValid());
    probe.m_PreloadedHandle = preloaded.m_Handle;
    probe.m_SelfHandle = reentrant.m_Handle;
    const std::uint32_t referenceCountBefore =
        manager.GetReferenceCountForTesting(preloaded.m_Handle);

    const bool bReleased = manager.Release(reentrant.m_Handle);

    REQUIRE(bReleased);
    REQUIRE(probe.m_bInvoked);
    CHECK_FALSE(probe.m_bSelfResolved);
    CHECK_FALSE(probe.m_bSelfReportedLoaded);
    CHECK_FALSE(probe.m_bForgedNextGenerationReportedLoaded);
    CHECK(probe.m_bResetAttempted);
    CHECK_FALSE(probe.m_PathLoad.IsValid());
    CHECK(probe.m_PathLoad.GetErrorMessage().find("ownership mutation is active") !=
        std::string::npos);
    CHECK_FALSE(probe.m_ReferenceLoad.IsValid());
    CHECK(probe.m_ReferenceLoad.GetErrorMessage().find("ownership mutation is active") !=
        std::string::npos);
    CHECK_FALSE(probe.m_bReleaseSucceeded);
    REQUIRE(manager.GetLoadedCount() == 1);
    CHECK(manager.FindLoadedHandle(preloadedPath) == preloaded.m_Handle);
    CHECK(manager.GetReferenceCountForTesting(preloaded.m_Handle) == referenceCountBefore);
    CHECK_FALSE(manager.FindLoadedHandle(reentrantPath).IsValid());

    const Ant::Asset::AssetLoadResult normalLoad = manager.Load(reentrantPath);
    REQUIRE(normalLoad.IsValid());
    CHECK(manager.Release(normalLoad.m_Handle));
    CHECK(manager.Release(preloaded.m_Handle));
    CHECK(manager.GetLoadedCount() == 0);
}

TEST_CASE(
    "AssetManager blocks payload destructor reentry throughout reset",
    "[Asset][Manager][Transaction][Ownership][Destructor]")
{
    const Ant::Project::ProjectContext context = OpenSampleProjectForManager();
    Ant::Asset::AssetRegistry registry = BuildSampleRegistry(context);
    const Ant::Asset::AssetPath reentrantPath =
        ParseAssetPath("asset://Game/Meshes/Triangle.antmesh");
    const Ant::Asset::AssetPath preloadedPath =
        ParseAssetPath("asset://Game/Textures/Checker.anttex");

    DestructorReentryProbe probe;
    Ant::Asset::AssetRegistry reentrantResetRegistry;
    Ant::Asset::AssetImporter reentrantResetImporter;
    Ant::Asset::AssetImporter importer = Ant::Asset::AssetImporter::CreateDefault();
    RegisterReentrantStaticMeshImporter(importer, probe);
    Ant::Asset::AssetManager manager(registry, importer);
    probe.m_Manager = &manager;
    probe.m_Registry = &reentrantResetRegistry;
    probe.m_Importer = &reentrantResetImporter;
    probe.m_PreloadedPath = preloadedPath;

    const Ant::Asset::AssetLoadResult reentrant = manager.Load(reentrantPath);
    const Ant::Asset::AssetLoadResult preloaded = manager.Load(preloadedPath);
    REQUIRE(reentrant.IsValid());
    REQUIRE(preloaded.IsValid());
    probe.m_PreloadedHandle = preloaded.m_Handle;
    probe.m_SelfHandle = reentrant.m_Handle;

    manager.Reset(registry, importer);

    REQUIRE(probe.m_bInvoked);
    CHECK_FALSE(probe.m_bSelfResolved);
    CHECK_FALSE(probe.m_bSelfReportedLoaded);
    CHECK_FALSE(probe.m_bForgedNextGenerationReportedLoaded);
    CHECK(probe.m_bResetAttempted);
    CHECK_FALSE(probe.m_PathLoad.IsValid());
    CHECK(probe.m_PathLoad.GetErrorMessage().find("ownership mutation is active") !=
        std::string::npos);
    CHECK_FALSE(probe.m_ReferenceLoad.IsValid());
    CHECK(probe.m_ReferenceLoad.GetErrorMessage().find("ownership mutation is active") !=
        std::string::npos);
    CHECK_FALSE(probe.m_bReleaseSucceeded);
    REQUIRE(manager.GetLoadedCount() == 0);
    CHECK_FALSE(manager.FindLoadedHandle(reentrantPath).IsValid());
    CHECK_FALSE(manager.FindLoadedHandle(preloadedPath).IsValid());

    const Ant::Asset::AssetLoadResult normalLoad = manager.Load(preloadedPath);
    REQUIRE(normalLoad.IsValid());
    CHECK(manager.Release(normalLoad.m_Handle));
    CHECK(manager.GetLoadedCount() == 0);
}

TEST_CASE(
    "AssetManager enters teardown before destroying live payloads",
    "[Asset][Manager][Ownership][Destructor][Teardown]")
{
    const Ant::Project::ProjectContext context = OpenSampleProjectForManager();
    Ant::Asset::AssetRegistry registry = BuildSampleRegistry(context);
    ManagerTeardownProbe probe;
    Ant::Asset::AssetImporter importer = Ant::Asset::AssetImporter::CreateDefault();
    importer.Register(
        Ant::Asset::AssetType::StaticMesh,
        ".antmesh",
        [&probe](const Ant::Asset::AssetImportRequest& request)
        {
            Ant::Asset::LoadedAsset loaded;
            loaded.m_Data = request.m_Data;
            loaded.m_Type = Ant::Asset::AssetType::StaticMesh;
            loaded.m_StaticMesh = Ant::MakeShared<ManagerTeardownStaticMeshAsset>(probe);
            return Ant::Asset::AssetImportResult{
                .m_bSuccess = true,
                .m_LoadedAsset = std::move(loaded),
            };
        });

    {
        Ant::Asset::AssetManager manager(registry, importer);
        probe.m_Manager = &manager;
        probe.m_Registry = &registry;
        probe.m_Importer = &importer;
        probe.m_Path = ParseAssetPath("asset://Game/Meshes/Triangle.antmesh");
        const Ant::Asset::AssetLoadResult loaded = manager.Load(probe.m_Path);
        REQUIRE(loaded.IsValid());
        probe.m_SelfHandle = loaded.m_Handle;
        REQUIRE(manager.IsLoaded(loaded.m_Handle));
    }

    REQUIRE(probe.m_bInvoked);
    CHECK(probe.m_bCompleted);
    CHECK(probe.m_ObservedLoadedCount == 0);
    CHECK_FALSE(probe.m_bSelfReportedLoaded);
    CHECK_FALSE(probe.m_bAnyResolveSucceeded);
    CHECK_FALSE(probe.m_FoundHandle.IsValid());
    CHECK_FALSE(probe.m_Reference.IsValid());
    CHECK(probe.m_ObservedReferenceCount == 0);
    CHECK_FALSE(probe.m_LoadResult.IsValid());
    CHECK(probe.m_LoadResult.GetErrorMessage().find("tearing down") != std::string::npos);
    CHECK_FALSE(probe.m_bReleaseSucceeded);
    CHECK(probe.m_bResetReturned);
}

TEST_CASE("AssetManager blocks importer callbacks from reacquiring public ownership", "[Asset][Manager][Transaction][Ownership]")
{
    const Ant::Project::ProjectContext context = OpenSampleProjectForManager();
    Ant::Asset::AssetRegistry registry = BuildSampleRegistry(context);
    const Ant::Asset::AssetPath dependencyPath =
        ParseAssetPath("asset://Game/Meshes/Triangle.antmesh");
    const Ant::Asset::AssetPath rootPath =
        ParseAssetPath("asset://Game/Materials/Checker.antmat");

    for (const bool bPreloadDependency : { false, true })
    {
        for (const bool bThrowFromImporter : { false, true })
        {
            CAPTURE(bPreloadDependency, bThrowFromImporter);
            bool bReentrantLoadSucceeded = false;
            bool bImporterReleaseAttempted = false;
            bool bImporterReleaseSucceeded = false;
            std::string reentrantLoadError;
            Ant::Asset::AssetManager* managerPtr = nullptr;
            Ant::Asset::AssetImporter importer = Ant::Asset::AssetImporter::CreateDefault();
            importer.Register(
                Ant::Asset::AssetType::Material,
                ".antmat",
                [&managerPtr,
                 dependencyPath,
                 bThrowFromImporter,
                 &bReentrantLoadSucceeded,
                 &bImporterReleaseAttempted,
                 &bImporterReleaseSucceeded,
                 &reentrantLoadError](
                    const Ant::Asset::AssetImportRequest&) -> Ant::Asset::AssetImportResult
                {
                    const Ant::Asset::AssetLoadResult dependency =
                        managerPtr->Load(dependencyPath);
                    bReentrantLoadSucceeded = dependency.IsValid();
                    reentrantLoadError = dependency.GetErrorMessage();
                    if (dependency.IsValid())
                    {
                        bImporterReleaseAttempted = true;
                        bImporterReleaseSucceeded = managerPtr->Release(dependency.m_Handle);
                    }
                    if (bThrowFromImporter)
                    {
                        throw std::runtime_error("throw after importer ownership attempt");
                    }
                    return Ant::Asset::AssetImportResult{
                        .m_ErrorMessage = "returned failure after importer ownership attempt",
                    };
                });
            Ant::Asset::AssetManager manager(registry, importer);
            managerPtr = &manager;

            Ant::Asset::AssetLoadResult preloaded;
            if (bPreloadDependency)
            {
                preloaded = manager.Load(dependencyPath);
                REQUIRE(preloaded.IsValid());
            }
            const std::size_t loadedCountBefore = manager.GetLoadedCount();
            const std::uint32_t referenceCountBefore = bPreloadDependency
                ? manager.GetReferenceCountForTesting(preloaded.m_Handle)
                : 0;

            const Ant::Asset::AssetLoadResult result = manager.Load(rootPath);

            CHECK_FALSE(result.IsValid());
            CHECK_FALSE(bReentrantLoadSucceeded);
            CHECK(reentrantLoadError.find("not allowed during importer execution") !=
                std::string::npos);
            CHECK_FALSE(bImporterReleaseAttempted);
            CHECK_FALSE(bImporterReleaseSucceeded);
            CHECK(manager.GetLoadedCount() == loadedCountBefore);
            CHECK_FALSE(manager.FindLoadedHandle(rootPath).IsValid());
            if (bPreloadDependency)
            {
                CHECK(manager.FindLoadedHandle(dependencyPath) == preloaded.m_Handle);
                CHECK(manager.IsLoaded(preloaded.m_Handle));
                CHECK(manager.GetReferenceCountForTesting(preloaded.m_Handle) ==
                    referenceCountBefore);
            }
            else
            {
                CHECK_FALSE(manager.FindLoadedHandle(dependencyPath).IsValid());
            }
        }
    }
}

TEST_CASE("AssetManager blocks importer callbacks from releasing existing ownership", "[Asset][Manager][Transaction][Ownership]")
{
    const Ant::Project::ProjectContext context = OpenSampleProjectForManager();
    Ant::Asset::AssetRegistry registry = BuildSampleRegistry(context);
    const Ant::Asset::AssetPath dependencyPath =
        ParseAssetPath("asset://Game/Meshes/Triangle.antmesh");
    const Ant::Asset::AssetPath rootPath =
        ParseAssetPath("asset://Game/Materials/Checker.antmat");

    for (const bool bImporterReportsSuccess : { false, true })
    {
        CAPTURE(bImporterReportsSuccess);
        Ant::Asset::AssetManager* managerPtr = nullptr;
        Ant::Asset::AssetHandle preloadedHandle;
        bool bImporterReleaseSucceeded = false;
        Ant::Asset::AssetImporter importer = Ant::Asset::AssetImporter::CreateDefault();
        importer.Register(
            Ant::Asset::AssetType::Material,
            ".antmat",
            [&managerPtr,
             &preloadedHandle,
             &bImporterReleaseSucceeded,
             bImporterReportsSuccess](const Ant::Asset::AssetImportRequest& request)
            {
                bImporterReleaseSucceeded = managerPtr->Release(preloadedHandle);
                if (bImporterReportsSuccess)
                {
                    return MakeMaterialImportResult(request, {}, "IgnoredReleaseViolation");
                }
                return Ant::Asset::AssetImportResult{
                    .m_ErrorMessage = "returned failure after direct importer release",
                };
            });
        Ant::Asset::AssetManager manager(registry, importer);
        managerPtr = &manager;

        const Ant::Asset::AssetLoadResult preloaded = manager.Load(dependencyPath);
        REQUIRE(preloaded.IsValid());
        preloadedHandle = preloaded.m_Handle;
        const std::size_t loadedCountBefore = manager.GetLoadedCount();
        const std::uint32_t referenceCountBefore =
            manager.GetReferenceCountForTesting(preloaded.m_Handle);

        const Ant::Asset::AssetLoadResult result = manager.Load(rootPath);

        CHECK_FALSE(result.IsValid());
        CHECK(result.GetErrorMessage().find("public AssetManager ownership operation") !=
            std::string::npos);
        CHECK_FALSE(bImporterReleaseSucceeded);
        CHECK(manager.GetLoadedCount() == loadedCountBefore);
        CHECK(manager.FindLoadedHandle(dependencyPath) == preloaded.m_Handle);
        CHECK(manager.IsLoaded(preloaded.m_Handle));
        CHECK(manager.GetReferenceCountForTesting(preloaded.m_Handle) == referenceCountBefore);
        CHECK_FALSE(manager.FindLoadedHandle(rootPath).IsValid());
    }
}

TEST_CASE("AssetManager blocks importer callbacks from resetting ownership state", "[Asset][Manager][Transaction][Ownership]")
{
    const Ant::Project::ProjectContext context = OpenSampleProjectForManager();
    Ant::Asset::AssetRegistry registry = BuildSampleRegistry(context);
    const Ant::Asset::AssetPath dependencyPath =
        ParseAssetPath("asset://Game/Meshes/Triangle.antmesh");
    const Ant::Asset::AssetPath rootPath =
        ParseAssetPath("asset://Game/Materials/Checker.antmat");

    Ant::Asset::AssetManager* managerPtr = nullptr;
    Ant::Asset::AssetImporter importer = Ant::Asset::AssetImporter::CreateDefault();
    importer.Register(
        Ant::Asset::AssetType::Material,
        ".antmat",
        [&managerPtr, &registry, &importer](const Ant::Asset::AssetImportRequest& request)
        {
            managerPtr->Reset(registry, importer);
            return MakeMaterialImportResult(request, {}, "IgnoredResetViolation");
        });
    Ant::Asset::AssetManager manager(registry, importer);
    managerPtr = &manager;

    const Ant::Asset::AssetLoadResult preloaded = manager.Load(dependencyPath);
    REQUIRE(preloaded.IsValid());
    const std::size_t loadedCountBefore = manager.GetLoadedCount();
    const std::uint32_t referenceCountBefore =
        manager.GetReferenceCountForTesting(preloaded.m_Handle);

    const Ant::Asset::AssetLoadResult result = manager.Load(rootPath);

    CHECK_FALSE(result.IsValid());
    CHECK(result.GetErrorMessage().find("public AssetManager ownership operation") !=
        std::string::npos);
    CHECK(manager.GetLoadedCount() == loadedCountBefore);
    CHECK(manager.FindLoadedHandle(dependencyPath) == preloaded.m_Handle);
    CHECK(manager.IsLoaded(preloaded.m_Handle));
    CHECK(manager.GetReferenceCountForTesting(preloaded.m_Handle) == referenceCountBefore);
    CHECK_FALSE(manager.FindLoadedHandle(rootPath).IsValid());
}

TEST_CASE("AssetManager rejects importer load attempts before acquisition", "[Asset][Manager][Transaction][Ownership]")
{
    const Ant::Project::ProjectContext context = OpenSampleProjectForManager();
    Ant::Asset::AssetRegistry registry = BuildSampleRegistry(context);
    const Ant::Asset::AssetPath dependencyPath =
        ParseAssetPath("asset://Game/Meshes/Triangle.antmesh");
    const Ant::Asset::AssetPath throwingPath =
        ParseAssetPath("asset://Game/Materials/Checker.antmat");

    Ant::Asset::AssetManager* managerPtr = nullptr;
    Ant::Asset::AssetImporter importer = Ant::Asset::AssetImporter::CreateDefault();
    importer.Register(
        Ant::Asset::AssetType::Material,
        ".antmat",
        [&managerPtr, dependencyPath](
            const Ant::Asset::AssetImportRequest&) -> Ant::Asset::AssetImportResult
        {
            const Ant::Asset::AssetLoadResult dependency = managerPtr->Load(dependencyPath);
            if (!dependency.IsValid())
            {
                return Ant::Asset::AssetImportResult{
                    .m_ErrorMessage = dependency.GetErrorMessage(),
                };
            }
            throw std::runtime_error("throw after reentrant load");
        });
    Ant::Asset::AssetManager manager(registry, importer);
    managerPtr = &manager;

    const Ant::Asset::AssetLoadResult preloaded = manager.Load(dependencyPath);
    REQUIRE(preloaded.IsValid());
    const std::size_t loadedCountBefore = manager.GetLoadedCount();
    const std::uint32_t referenceCountBefore =
        manager.GetReferenceCountForTesting(preloaded.m_Handle);

    const Ant::Asset::AssetLoadResult result = manager.Load(throwingPath);

    CHECK_FALSE(result.IsValid());
    CHECK(result.GetErrorMessage().find("public AssetManager ownership operation") !=
        std::string::npos);
    CHECK(manager.GetLoadedCount() == loadedCountBefore);
    CHECK(manager.FindLoadedHandle(dependencyPath) == preloaded.m_Handle);
    CHECK_FALSE(manager.FindLoadedHandle(throwingPath).IsValid());
    CHECK(manager.GetReferenceCountForTesting(preloaded.m_Handle) == referenceCountBefore);
}

TEST_CASE("AssetManager rejects successful importers that ignore ownership violations", "[Asset][Manager][Transaction][Ownership]")
{
    const Ant::Project::ProjectContext context = OpenSampleProjectForManager();
    Ant::Asset::AssetRegistry registry = BuildSampleRegistry(context);
    const Ant::Asset::AssetPath dependencyPath =
        ParseAssetPath("asset://Game/Meshes/Triangle.antmesh");
    const Ant::Asset::AssetPath rootPath =
        ParseAssetPath("asset://Game/Materials/Checker.antmat");

    Ant::Asset::AssetManager* managerPtr = nullptr;
    Ant::Asset::AssetImporter importer = Ant::Asset::AssetImporter::CreateDefault();
    importer.Register(
        Ant::Asset::AssetType::Material,
        ".antmat",
        [&managerPtr, dependencyPath](const Ant::Asset::AssetImportRequest& request)
        {
            const Ant::Asset::AssetLoadResult dependency = managerPtr->Load(dependencyPath);
            (void)dependency;
            return MakeMaterialImportResult(request, {}, "UnmanagedDependency");
        });
    Ant::Asset::AssetManager manager(registry, importer);
    managerPtr = &manager;

    const Ant::Asset::AssetLoadResult preloaded = manager.Load(dependencyPath);
    REQUIRE(preloaded.IsValid());
    const std::size_t loadedCountBefore = manager.GetLoadedCount();
    const std::uint32_t referenceCountBefore =
        manager.GetReferenceCountForTesting(preloaded.m_Handle);

    const Ant::Asset::AssetLoadResult result = manager.Load(rootPath);

    CHECK_FALSE(result.IsValid());
    CHECK(result.GetErrorMessage().find("public AssetManager ownership operation") !=
        std::string::npos);
    CHECK(manager.GetLoadedCount() == loadedCountBefore);
    CHECK(manager.FindLoadedHandle(dependencyPath) == preloaded.m_Handle);
    CHECK_FALSE(manager.FindLoadedHandle(rootPath).IsValid());
    CHECK(manager.GetReferenceCountForTesting(preloaded.m_Handle) == referenceCountBefore);
}

TEST_CASE("AssetManager guards AssetReference loads during importer execution", "[Asset][Manager][Transaction][Ownership]")
{
    const Ant::Project::ProjectContext context = OpenSampleProjectForManager();
    Ant::Asset::AssetRegistry registry = BuildSampleRegistry(context);
    const Ant::Asset::AssetPath dependencyPath =
        ParseAssetPath("asset://Game/Meshes/Triangle.antmesh");
    const Ant::Asset::AssetPath rootPath =
        ParseAssetPath("asset://Game/Materials/Checker.antmat");

    Ant::Asset::AssetManager* managerPtr = nullptr;
    Ant::Asset::AssetLoadResult importerLoad;
    Ant::Asset::AssetImporter importer = Ant::Asset::AssetImporter::CreateDefault();
    importer.Register(
        Ant::Asset::AssetType::Material,
        ".antmat",
        [&managerPtr, dependencyPath, &importerLoad](
            const Ant::Asset::AssetImportRequest& request)
        {
            importerLoad = managerPtr->Load(
                Ant::Asset::AssetReference(dependencyPath.ToString()));
            return MakeMaterialImportResult(request, {}, "IgnoredReferenceLoadViolation");
        });
    Ant::Asset::AssetManager manager(registry, importer);
    managerPtr = &manager;

    const Ant::Asset::AssetLoadResult preloaded = manager.Load(dependencyPath);
    REQUIRE(preloaded.IsValid());
    const std::size_t loadedCountBefore = manager.GetLoadedCount();
    const std::uint32_t referenceCountBefore =
        manager.GetReferenceCountForTesting(preloaded.m_Handle);

    const Ant::Asset::AssetLoadResult result = manager.Load(rootPath);

    CHECK_FALSE(importerLoad.IsValid());
    CHECK(importerLoad.GetErrorMessage().find("not allowed during importer execution") !=
        std::string::npos);
    CHECK_FALSE(result.IsValid());
    CHECK(result.GetErrorMessage().find("public AssetManager ownership operation") !=
        std::string::npos);
    CHECK(manager.GetLoadedCount() == loadedCountBefore);
    CHECK(manager.FindLoadedHandle(dependencyPath) == preloaded.m_Handle);
    CHECK(manager.IsLoaded(preloaded.m_Handle));
    CHECK(manager.GetReferenceCountForTesting(preloaded.m_Handle) == referenceCountBefore);
    CHECK_FALSE(manager.FindLoadedHandle(rootPath).IsValid());
}

TEST_CASE("AssetManager releases material texture dependencies with the material", "[Asset][Manager][M9]")
{
    const Ant::Project::ProjectContext context = OpenSampleProjectForManager();
    Ant::Asset::AssetRegistry registry = BuildSampleRegistry(context);

    Ant::Asset::AssetImporter importer = Ant::Asset::AssetImporter::CreateDefault();
    importer.Register(
        Ant::Asset::AssetType::Material,
        ".antmat",
        [](const Ant::Asset::AssetImportRequest& request)
        {
            Ant::Asset::LoadedAsset loaded;
            loaded.m_Data = request.m_Data;
            loaded.m_Type = Ant::Asset::AssetType::Material;
            loaded.m_Material = Ant::MakeShared<Ant::Asset::MaterialAsset>(
                Ant::Math::LinearColor(1.0f, 1.0f, 1.0f, 1.0f),
                Ant::Asset::AssetReference("asset://Game/Textures/Checker.anttex"),
                Ant::Asset::AssetHandle{},
                "Checker");
            return Ant::Asset::AssetImportResult{
                .m_bSuccess = true,
                .m_LoadedAsset = std::move(loaded),
            };
        });

    Ant::Asset::AssetManager manager(registry, importer);
    const Ant::Asset::AssetPath materialPath =
        Ant::Asset::AssetPath::Parse("asset://Game/Materials/Checker.antmat").GetValue();
    const Ant::Asset::AssetLoadResult materialLoad = manager.Load(materialPath);
    REQUIRE(materialLoad.IsValid());
    Ant::SharedPtr<Ant::Asset::MaterialAsset> escapedMaterial =
        manager.ResolveMaterial(materialLoad.m_Handle);
    REQUIRE(escapedMaterial != nullptr);
    const Ant::Asset::AssetHandle textureHandle =
        escapedMaterial->GetLoadedAlbedoTextureHandle();
    REQUIRE(textureHandle.IsValid());
    REQUIRE(manager.IsLoaded(textureHandle));
    CHECK(manager.GetLoadedCount() == 2);

    CHECK(manager.Release(materialLoad.m_Handle));
    CHECK(manager.GetLoadedCount() == 0);
    CHECK_FALSE(manager.IsLoaded(textureHandle));
    CHECK_FALSE(escapedMaterial->GetLoadedAlbedoTextureHandle().IsValid());
}

TEST_CASE("AssetManager invalidates escaped material runtime handles on Reset and teardown", "[Asset][Manager][Lifetime]")
{
    const Ant::Project::ProjectContext context = OpenSampleProjectForManager();
    Ant::Asset::AssetRegistry registry = BuildSampleRegistry(context);
    Ant::Asset::AssetImporter importer = Ant::Asset::AssetImporter::CreateDefault();
    importer.Register(
        Ant::Asset::AssetType::Material,
        ".antmat",
        [](const Ant::Asset::AssetImportRequest& request)
        {
            return MakeMaterialImportResult(
                request,
                "asset://Game/Textures/Checker.anttex",
                "EscapedMaterial");
        });
    const Ant::Asset::AssetPath materialPath =
        ParseAssetPath("asset://Game/Materials/Checker.antmat");

    SECTION("Reset")
    {
        Ant::Asset::AssetManager manager(registry, importer);
        const Ant::Asset::AssetLoadResult loaded = manager.Load(materialPath);
        REQUIRE(loaded.IsValid());
        Ant::SharedPtr<Ant::Asset::MaterialAsset> escapedMaterial =
            manager.ResolveMaterial(loaded.m_Handle);
        REQUIRE(escapedMaterial != nullptr);
        REQUIRE(escapedMaterial->GetLoadedAlbedoTextureHandle().IsValid());

        manager.Reset(registry, importer);

        CHECK_FALSE(escapedMaterial->GetLoadedAlbedoTextureHandle().IsValid());
        CHECK(manager.GetLoadedCount() == 0);
    }

    SECTION("teardown")
    {
        Ant::SharedPtr<Ant::Asset::MaterialAsset> escapedMaterial;
        {
            Ant::Asset::AssetManager manager(registry, importer);
            const Ant::Asset::AssetLoadResult loaded = manager.Load(materialPath);
            REQUIRE(loaded.IsValid());
            escapedMaterial = manager.ResolveMaterial(loaded.m_Handle);
            REQUIRE(escapedMaterial != nullptr);
            REQUIRE(escapedMaterial->GetLoadedAlbedoTextureHandle().IsValid());
        }

        CHECK_FALSE(escapedMaterial->GetLoadedAlbedoTextureHandle().IsValid());
    }
}

TEST_CASE("AssetManager reports missing assets wrong typed resolves and metadata-less loads", "[Asset][Manager]")
{
    const Ant::Project::ProjectContext context = OpenSampleProjectForManager();
    Ant::Asset::AssetRegistry registry = BuildSampleRegistry(context);
    Ant::Asset::AssetImporter importer = Ant::Asset::AssetImporter::CreateDefault();
    Ant::Asset::AssetManager manager(registry, importer);

    const Ant::Asset::AssetLoadResult missing = manager.Load(
        Ant::Asset::AssetPath::Parse("asset://Game/Meshes/Missing.antmesh").GetValue());
    CHECK_FALSE(missing.IsValid());
    CHECK(missing.GetErrorMessage().find("missing") != std::string::npos);

    const Ant::Asset::AssetLoadResult mesh = manager.Load(
        Ant::Asset::AssetPath::Parse("asset://Game/Meshes/Triangle.antmesh").GetValue());
    REQUIRE(mesh.IsValid());
    CHECK(manager.ResolveMaterial(mesh.m_Handle) == nullptr);
}

TEST_CASE(
    "AssetManager rolls back a newly loaded tree after wrong-type dependency resolution",
    "[Asset][Manager][Transaction]")
{
    const std::filesystem::path root = UniqueNestedWrongTypeRoot("NewTree");
    Ant::Asset::AssetRegistry registry = BuildNestedWrongTypeRegistry(root);
    const Ant::Asset::AssetPath rootPath =
        ParseAssetPath("asset://Game/Root.antmat");
    const Ant::Asset::AssetPath dependencyPath =
        ParseAssetPath("asset://Game/Nested.antmat");
    const Ant::Asset::AssetPath nestedPath =
        ParseAssetPath("asset://Game/Leaf.anttex");
    NestedWrongTypeImportCounts importCounts;
    Ant::Asset::AssetImporter importer = BuildNestedWrongTypeImporter(
        importCounts,
        rootPath,
        dependencyPath,
        nestedPath);
    Ant::Asset::AssetManager manager(registry, importer);
    const std::size_t loadedCountBefore = manager.GetLoadedCount();

    const Ant::Asset::AssetLoadResult result = manager.Load(rootPath);

    CHECK_FALSE(result.IsValid());
    CHECK(result.GetErrorMessage().find("wrong asset type") != std::string::npos);
    CHECK(manager.GetLoadedCount() == loadedCountBefore);
    CHECK_FALSE(manager.FindLoadedHandle(rootPath).IsValid());
    CHECK_FALSE(manager.FindLoadedHandle(dependencyPath).IsValid());
    CHECK_FALSE(manager.FindLoadedHandle(nestedPath).IsValid());
    CHECK(importCounts.m_Root == 1);
    CHECK(importCounts.m_Dependency == 1);
    CHECK(importCounts.m_Nested == 1);

    std::error_code cleanupError;
    std::filesystem::remove_all(root, cleanupError);
    CHECK_FALSE(cleanupError);
}

TEST_CASE(
    "AssetManager rolls back a preloaded nested dependency exactly once",
    "[Asset][Manager][Transaction]")
{
    const std::filesystem::path root = UniqueNestedWrongTypeRoot("PreloadedLeaf");
    Ant::Asset::AssetRegistry registry = BuildNestedWrongTypeRegistry(root);
    const Ant::Asset::AssetPath rootPath =
        ParseAssetPath("asset://Game/Root.antmat");
    const Ant::Asset::AssetPath dependencyPath =
        ParseAssetPath("asset://Game/Nested.antmat");
    const Ant::Asset::AssetPath nestedPath =
        ParseAssetPath("asset://Game/Leaf.anttex");
    NestedWrongTypeImportCounts importCounts;
    Ant::Asset::AssetImporter importer = BuildNestedWrongTypeImporter(
        importCounts,
        rootPath,
        dependencyPath,
        nestedPath);
    Ant::Asset::AssetManager manager(registry, importer);
    const Ant::Asset::AssetLoadResult preloaded = manager.Load(nestedPath);
    REQUIRE(preloaded.IsValid());
    REQUIRE(manager.ResolveTexture(preloaded.m_Handle) != nullptr);
    const std::size_t loadedCountBefore = manager.GetLoadedCount();
    const std::uint32_t referenceCountBefore =
        manager.GetReferenceCountForTesting(preloaded.m_Handle);
    const std::size_t pathCacheCountBefore =
        manager.GetPathCacheEntryCountForTesting();
    const std::size_t idCacheCountBefore =
        manager.GetIdCacheEntryCountForTesting();

    bool bNestedMaterialLoaded = false;
    std::uint32_t peakNestedReferenceCount = 0;
    const std::string nestedLoadedMessage =
        "Loaded Material asset " + dependencyPath.ToString();
    auto sink = Ant::MakeShared<CallbackLogSink>(
        [&](const Ant::Core::LogRecord& record)
        {
            if (record.m_Message.find(nestedLoadedMessage) == std::string::npos)
            {
                return;
            }
            bNestedMaterialLoaded = true;
            peakNestedReferenceCount =
                manager.GetReferenceCountForTesting(preloaded.m_Handle);
        });
    const ScopedNamedLogVerbosity scopedVerbosity(
        "LogAssetManager",
        Ant::Core::LogVerbosity::Verbose);
    REQUIRE(scopedVerbosity.IsValid());
    const ScopedLogSink scopedSink(std::move(sink));

    const Ant::Asset::AssetLoadResult result = manager.Load(rootPath);

    REQUIRE(bNestedMaterialLoaded);
    CHECK(peakNestedReferenceCount == referenceCountBefore + 1);
    CHECK_FALSE(result.IsValid());
    CHECK(result.GetErrorMessage().find("wrong asset type") != std::string::npos);
    CHECK(manager.GetLoadedCount() == loadedCountBefore);
    CHECK_FALSE(manager.FindLoadedHandle(rootPath).IsValid());
    CHECK_FALSE(manager.FindLoadedHandle(dependencyPath).IsValid());
    CHECK(manager.FindLoadedHandle(nestedPath) == preloaded.m_Handle);
    CHECK(manager.GetReferenceCountForTesting(preloaded.m_Handle) == referenceCountBefore);
    CHECK(manager.GetPathCacheEntryCountForTesting() == pathCacheCountBefore);
    CHECK(manager.GetIdCacheEntryCountForTesting() == idCacheCountBefore);
    CHECK(importCounts.m_Root == 1);
    CHECK(importCounts.m_Dependency == 1);
    CHECK(importCounts.m_Nested == 1);

    std::error_code cleanupError;
    std::filesystem::remove_all(root, cleanupError);
    CHECK_FALSE(cleanupError);
}

TEST_CASE(
    "AssetManager rolls back a published nested load when a success log sink throws",
    "[Asset][Manager][Transaction][Logging]")
{
    const std::filesystem::path root = UniqueNestedWrongTypeRoot("ThrowingSuccessLog");
    Ant::Asset::AssetRegistry registry = BuildNestedWrongTypeRegistry(root);
    const Ant::Asset::AssetPath rootPath =
        ParseAssetPath("asset://Game/Root.antmat");
    const Ant::Asset::AssetPath dependencyPath =
        ParseAssetPath("asset://Game/Nested.antmat");
    const Ant::Asset::AssetPath nestedPath =
        ParseAssetPath("asset://Game/Leaf.anttex");
    NestedWrongTypeImportCounts importCounts;
    Ant::Asset::AssetImporter importer = BuildNestedWrongTypeImporter(
        importCounts,
        rootPath,
        dependencyPath,
        nestedPath);
    Ant::Asset::AssetManager manager(registry, importer);
    const Ant::Asset::AssetLoadResult preloaded = manager.Load(nestedPath);
    REQUIRE(preloaded.IsValid());
    const std::size_t loadedCountBefore = manager.GetLoadedCount();
    const std::uint32_t referenceCountBefore =
        manager.GetReferenceCountForTesting(preloaded.m_Handle);
    const std::size_t pathCacheCountBefore =
        manager.GetPathCacheEntryCountForTesting();
    const std::size_t idCacheCountBefore =
        manager.GetIdCacheEntryCountForTesting();

    bool bSinkInvoked = false;
    const std::string nestedLoadedMessage =
        "Loaded Material asset " + dependencyPath.ToString();
    {
        auto sink = Ant::MakeShared<CallbackLogSink>(
            [&](const Ant::Core::LogRecord& record)
            {
                if (record.m_Message.find(nestedLoadedMessage) == std::string::npos)
                {
                    return;
                }
                bSinkInvoked = true;
                throw std::runtime_error("throwing successful load sink");
            });
        const ScopedNamedLogVerbosity scopedVerbosity(
            "LogAssetManager",
            Ant::Core::LogVerbosity::Verbose);
        REQUIRE(scopedVerbosity.IsValid());
        const ScopedLogSink scopedSink(std::move(sink));

        CHECK_THROWS_WITH(manager.Load(rootPath), "throwing successful load sink");
    }

    REQUIRE(bSinkInvoked);
    CHECK(manager.GetLoadedCount() == loadedCountBefore);
    CHECK_FALSE(manager.FindLoadedHandle(rootPath).IsValid());
    CHECK_FALSE(manager.FindLoadedHandle(dependencyPath).IsValid());
    CHECK(manager.FindLoadedHandle(nestedPath) == preloaded.m_Handle);
    CHECK(manager.GetReferenceCountForTesting(preloaded.m_Handle) == referenceCountBefore);
    CHECK(manager.GetPathCacheEntryCountForTesting() == pathCacheCountBefore);
    CHECK(manager.GetIdCacheEntryCountForTesting() == idCacheCountBefore);

    const Ant::Asset::AssetLoadResult recovered = manager.Load(dependencyPath);
    REQUIRE(recovered.IsValid());
    CHECK(manager.ResolveMaterial(recovered.m_Handle) != nullptr);
    CHECK(manager.GetReferenceCountForTesting(preloaded.m_Handle) == referenceCountBefore + 1);
    REQUIRE(manager.Release(recovered.m_Handle));
    CHECK(manager.GetLoadedCount() == loadedCountBefore);
    CHECK(manager.FindLoadedHandle(nestedPath) == preloaded.m_Handle);
    CHECK(manager.GetReferenceCountForTesting(preloaded.m_Handle) == referenceCountBefore);
    CHECK(manager.GetPathCacheEntryCountForTesting() == pathCacheCountBefore);
    CHECK(manager.GetIdCacheEntryCountForTesting() == idCacheCountBefore);

    std::error_code cleanupError;
    std::filesystem::remove_all(root, cleanupError);
    CHECK_FALSE(cleanupError);
}

TEST_CASE(
    "AssetManager rolls back a published root load when a success log sink throws",
    "[Asset][Manager][Transaction][Logging]")
{
    const std::filesystem::path root = UniqueNestedWrongTypeRoot("ThrowingRootSuccessLog");
    Ant::Asset::AssetRegistry registry = BuildNestedWrongTypeRegistry(root);
    const Ant::Asset::AssetPath rootPath =
        ParseAssetPath("asset://Game/Root.antmat");
    const Ant::Asset::AssetPath leafPath =
        ParseAssetPath("asset://Game/Leaf.anttex");
    std::uint32_t materialImportCount = 0;
    std::uint32_t textureImportCount = 0;
    Ant::Asset::AssetImporter importer;
    importer.Register(
        Ant::Asset::AssetType::Material,
        ".antmat",
        [&](const Ant::Asset::AssetImportRequest& request)
        {
            ++materialImportCount;
            return MakeMaterialImportResult(
                request,
                leafPath.ToString(),
                "PublishedRoot");
        });
    importer.Register(
        Ant::Asset::AssetType::Texture,
        ".anttex",
        [&](const Ant::Asset::AssetImportRequest& request)
        {
            ++textureImportCount;
            return MakeTextureImportResult(request);
        });
    Ant::Asset::AssetManager manager(registry, importer);
    const Ant::Asset::AssetLoadResult preloaded = manager.Load(leafPath);
    REQUIRE(preloaded.IsValid());
    const std::size_t loadedCountBefore = manager.GetLoadedCount();
    const std::uint32_t referenceCountBefore =
        manager.GetReferenceCountForTesting(preloaded.m_Handle);
    const std::size_t pathCacheCountBefore =
        manager.GetPathCacheEntryCountForTesting();
    const std::size_t idCacheCountBefore =
        manager.GetIdCacheEntryCountForTesting();

    bool bSinkInvoked = false;
    Ant::Asset::AssetHandle observedTentativeHandle;
    Ant::SharedPtr<Ant::Asset::MaterialAsset> escapedTentativePayload;
    std::size_t observedLoadedCount = 0;
    std::size_t observedPathCacheCount = 0;
    std::size_t observedIdCacheCount = 0;
    const std::string rootLoadedMessage =
        "Loaded Material asset " + rootPath.ToString();
    {
        auto sink = Ant::MakeShared<CallbackLogSink>(
            [&](const Ant::Core::LogRecord& record)
            {
                if (record.m_Message.find(rootLoadedMessage) == std::string::npos)
                {
                    return;
                }
                bSinkInvoked = true;
                observedTentativeHandle = manager.FindLoadedHandle(rootPath);
                escapedTentativePayload = manager.ResolveMaterial(observedTentativeHandle);
                observedLoadedCount = manager.GetLoadedCount();
                observedPathCacheCount = manager.GetPathCacheEntryCountForTesting();
                observedIdCacheCount = manager.GetIdCacheEntryCountForTesting();
                throw std::runtime_error("throwing published root load sink");
            });
        const ScopedNamedLogVerbosity scopedVerbosity(
            "LogAssetManager",
            Ant::Core::LogVerbosity::Verbose);
        REQUIRE(scopedVerbosity.IsValid());
        const ScopedLogSink scopedSink(std::move(sink));

        CHECK_THROWS_WITH(manager.Load(rootPath), "throwing published root load sink");
    }

    REQUIRE(bSinkInvoked);
    CHECK_FALSE(observedTentativeHandle.IsValid());
    CHECK(escapedTentativePayload == nullptr);
    CHECK(observedLoadedCount == loadedCountBefore);
    CHECK(observedPathCacheCount == pathCacheCountBefore);
    CHECK(observedIdCacheCount == idCacheCountBefore);
    CHECK(manager.GetLoadedCount() == loadedCountBefore);
    CHECK_FALSE(manager.FindLoadedHandle(rootPath).IsValid());
    CHECK(manager.FindLoadedHandle(leafPath) == preloaded.m_Handle);
    CHECK(manager.GetReferenceCountForTesting(preloaded.m_Handle) == referenceCountBefore);
    CHECK(manager.GetPathCacheEntryCountForTesting() == pathCacheCountBefore);
    CHECK(manager.GetIdCacheEntryCountForTesting() == idCacheCountBefore);

    const Ant::Asset::AssetLoadResult recovered = manager.Load(rootPath);
    REQUIRE(recovered.IsValid());
    REQUIRE(manager.Release(recovered.m_Handle));
    CHECK(manager.GetLoadedCount() == loadedCountBefore);
    CHECK(manager.FindLoadedHandle(leafPath) == preloaded.m_Handle);
    CHECK(manager.GetReferenceCountForTesting(preloaded.m_Handle) == referenceCountBefore);
    CHECK(manager.GetPathCacheEntryCountForTesting() == pathCacheCountBefore);
    CHECK(manager.GetIdCacheEntryCountForTesting() == idCacheCountBefore);
    CHECK(materialImportCount == 2);
    CHECK(textureImportCount == 1);

    std::error_code cleanupError;
    std::filesystem::remove_all(root, cleanupError);
    CHECK_FALSE(cleanupError);
}

TEST_CASE("AssetManager bounds deep acyclic dependency chains", "[Asset][Manager][Transaction][Depth]")
{
    constexpr std::size_t DependencyCount = 65;
    const std::filesystem::path root =
        UniqueNestedWrongTypeRoot("DependencyDepth");
    std::error_code cleanupError;
    std::filesystem::remove_all(root, cleanupError);
    REQUIRE_FALSE(cleanupError);
    std::filesystem::create_directories(root);

    std::vector<Ant::Asset::AssetPath> paths;
    paths.reserve(DependencyCount);
    for (std::size_t index = 0; index < DependencyCount; ++index)
    {
        const std::string fileName = "M" + std::to_string(index) + ".antmat";
        {
            std::ofstream source(root / fileName);
            source << "material";
        }
        paths.push_back(ParseAssetPath("asset://Game/" + fileName));
    }

    Ant::Asset::AssetRegistry registry;
    const Ant::Asset::AssetRegistryScanResult scan = registry.ScanContentRoots(
        "DependencyDepth",
        std::vector<Ant::Asset::AssetContentRoot>{
            Ant::Asset::AssetContentRoot{
                .m_Name = "Game",
                .m_Path = root,
            },
        });
    REQUIRE(scan.m_bPublished);

    std::size_t importCount = 0;
    Ant::Asset::AssetImporter importer;
    importer.Register(
        Ant::Asset::AssetType::Material,
        ".antmat",
        [&paths, &importCount](const Ant::Asset::AssetImportRequest& request)
        {
            ++importCount;
            const auto found = std::find(paths.begin(), paths.end(), request.m_Data.m_Path);
            REQUIRE(found != paths.end());
            const std::size_t index = static_cast<std::size_t>(found - paths.begin());
            const Ant::Asset::AssetReference dependency = index + 1 < paths.size()
                ? Ant::Asset::AssetReference(paths[index + 1].ToString())
                : Ant::Asset::AssetReference{};

            Ant::Asset::LoadedAsset loaded;
            loaded.m_Data = request.m_Data;
            loaded.m_Type = Ant::Asset::AssetType::Material;
            loaded.m_Material = Ant::MakeShared<Ant::Asset::MaterialAsset>(
                Ant::Math::LinearColor(1.0f, 1.0f, 1.0f, 1.0f),
                dependency,
                Ant::Asset::AssetHandle{},
                request.m_Data.m_DisplayName);
            return Ant::Asset::AssetImportResult{
                .m_bSuccess = true,
                .m_LoadedAsset = std::move(loaded),
            };
        });
    Ant::Asset::AssetManager manager(registry, importer);

    const Ant::Asset::AssetLoadResult result = manager.Load(paths.front());

    CHECK_FALSE(result.IsValid());
    CHECK(result.GetErrorMessage().find("dependency depth limit 64") != std::string::npos);
    CHECK(importCount == 64);
    CHECK(manager.GetLoadedCount() == 0);
    CHECK(manager.GetPathCacheEntryCountForTesting() == 0);
    CHECK(manager.GetIdCacheEntryCountForTesting() == 0);

    std::filesystem::remove_all(root, cleanupError);
    CHECK_FALSE(cleanupError);
}

TEST_CASE(
    "AssetManager converts importer exceptions to diagnostics without changing load state",
    "[Asset][Manager][Transaction]")
{
    const Ant::Project::ProjectContext context = OpenSampleProjectForManager();
    Ant::Asset::AssetRegistry registry = BuildSampleRegistry(context);
    Ant::Asset::AssetImporter importer = Ant::Asset::AssetImporter::CreateDefault();
    importer.Register(
        Ant::Asset::AssetType::Material,
        ".antmat",
        [](const Ant::Asset::AssetImportRequest&) -> Ant::Asset::AssetImportResult
        {
            throw std::runtime_error("throwing importer sentinel");
        });
    Ant::Asset::AssetManager manager(registry, importer);

    const Ant::Asset::AssetPath preloadedPath =
        ParseAssetPath("asset://Game/Meshes/Triangle.antmesh");
    const Ant::Asset::AssetPath throwingPath =
        ParseAssetPath("asset://Game/Materials/Checker.antmat");
    const Ant::Asset::AssetLoadResult preloaded = manager.Load(preloadedPath);
    REQUIRE(preloaded.IsValid());
    const std::size_t loadedCountBefore = manager.GetLoadedCount();
    const std::uint32_t referenceCountBefore =
        manager.GetReferenceCountForTesting(preloaded.m_Handle);
    Ant::Asset::AssetLoadResult result;

    REQUIRE_NOTHROW(result = manager.Load(throwingPath));

    CHECK_FALSE(result.IsValid());
    CHECK(result.GetErrorMessage().find(throwingPath.ToString()) != std::string::npos);
    CHECK(result.GetErrorMessage().find("Material") != std::string::npos);
    CHECK(result.GetErrorMessage().find("throwing importer sentinel") != std::string::npos);
    CHECK(manager.GetLoadedCount() == loadedCountBefore);
    CHECK(manager.FindLoadedHandle(preloadedPath) == preloaded.m_Handle);
    CHECK_FALSE(manager.FindLoadedHandle(throwingPath).IsValid());
    CHECK(manager.GetReferenceCountForTesting(preloaded.m_Handle) == referenceCountBefore);
}

TEST_CASE(
    "AssetManager reports the full cycle chain and restores prior load state",
    "[Asset][Manager][Transaction]")
{
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / "AntAssetManagerDependencyCycle";
    std::error_code cleanupError;
    std::filesystem::remove_all(root, cleanupError);
    REQUIRE_FALSE(cleanupError);
    std::filesystem::create_directories(root, cleanupError);
    REQUIRE_FALSE(cleanupError);

    const auto writeFile = [](const std::filesystem::path& path, std::string_view contents)
    {
        std::ofstream output(path);
        REQUIRE(output.is_open());
        output << contents;
    };
    writeFile(root / "Stable.antmesh", "stable");
    writeFile(root / "Stable.antmeta", R"({"FileVersion":1,"Id":"11111111-1111-1111-1111-111111111111","Type":"StaticMesh"})");
    writeFile(root / "CycleA.antmat", "cycle a");
    writeFile(root / "CycleA.antmeta", R"({"FileVersion":1,"Id":"aaaaaaaa-aaaa-aaaa-aaaa-aaaaaaaaaaaa","Type":"Material"})");
    writeFile(root / "CycleB.antmat", "cycle b");
    writeFile(root / "CycleB.antmeta", R"({"FileVersion":1,"Id":"bbbbbbbb-bbbb-bbbb-bbbb-bbbbbbbbbbbb","Type":"Material"})");

    Ant::Asset::AssetRegistry registry;
    const Ant::Asset::AssetRegistryScanResult scan = registry.ScanContentRoots(
        "DependencyCycle",
        std::vector<Ant::Asset::AssetContentRoot>{
            Ant::Asset::AssetContentRoot{ .m_Name = "Game", .m_Path = root },
        });
    REQUIRE(scan.m_bPublished);

    const Ant::Asset::AssetPath preloadedPath =
        ParseAssetPath("asset://Game/Stable.antmesh");
    const Ant::Asset::AssetPath cycleAPath =
        ParseAssetPath("asset://Game/CycleA.antmat");
    const Ant::Asset::AssetPath cycleBPath =
        ParseAssetPath("asset://Game/CycleB.antmat");

    Ant::Asset::AssetImporter importer;
    importer.Register(
        Ant::Asset::AssetType::StaticMesh,
        ".antmesh",
        [](const Ant::Asset::AssetImportRequest& request)
        {
            Ant::Asset::LoadedAsset loaded;
            loaded.m_Data = request.m_Data;
            loaded.m_Type = Ant::Asset::AssetType::StaticMesh;
            loaded.m_StaticMesh = Ant::MakeShared<Ant::Asset::StaticMeshAsset>();
            return Ant::Asset::AssetImportResult{
                .m_bSuccess = true,
                .m_LoadedAsset = std::move(loaded),
            };
        });
    std::uint32_t rootImportCount = 0;
    importer.Register(
        Ant::Asset::AssetType::Material,
        ".antmat",
        [&rootImportCount, cycleAPath, cycleBPath](const Ant::Asset::AssetImportRequest& request)
        {
            ++rootImportCount;
            return MakeMaterialImportResult(
                request,
                request.m_Data.m_Path == cycleAPath
                    ? cycleBPath.ToString()
                    : cycleAPath.ToString(),
                request.m_Data.m_Path == cycleAPath ? "CycleA" : "CycleB");
        });
    Ant::Asset::AssetManager manager(registry, importer);

    const Ant::Asset::AssetLoadResult preloaded = manager.Load(preloadedPath);
    REQUIRE(preloaded.IsValid());
    const std::size_t loadedCountBefore = manager.GetLoadedCount();
    const std::uint32_t referenceCountBefore =
        manager.GetReferenceCountForTesting(preloaded.m_Handle);

    const Ant::Asset::AssetLoadResult result = manager.Load(cycleAPath);

    CHECK_FALSE(result.IsValid());
    CHECK(
        result.GetErrorMessage().find(
            "asset dependency cycle detected: " + cycleAPath.ToString() + " -> " +
            cycleBPath.ToString() + " -> " + cycleAPath.ToString()) != std::string::npos);
    CHECK(rootImportCount == 2);
    CHECK(manager.GetLoadedCount() == loadedCountBefore);
    CHECK(manager.FindLoadedHandle(preloadedPath) == preloaded.m_Handle);
    CHECK_FALSE(manager.FindLoadedHandle(cycleAPath).IsValid());
    CHECK_FALSE(manager.FindLoadedHandle(cycleBPath).IsValid());
    CHECK(manager.GetReferenceCountForTesting(preloaded.m_Handle) == referenceCountBefore);

    std::filesystem::remove_all(root, cleanupError);
    CHECK_FALSE(cleanupError);
}
