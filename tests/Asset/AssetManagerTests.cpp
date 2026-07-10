#include "AssetImporter.h"
#include "AssetManager.h"
#include "AssetRegistry.h"
#include "MaterialAsset.h"
#include "ProjectContext.h"
#include "StaticMeshAsset.h"
#include "TextureAsset.h"

#include <catch_amalgamated.hpp>

#include <filesystem>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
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

    Ant::Asset::AssetImporter BuildNestedWrongTypeImporter()
    {
        Ant::Asset::AssetImporter importer;
        importer.Register(
            Ant::Asset::AssetType::Material,
            ".antmat",
            [](const Ant::Asset::AssetImportRequest& request)
            {
                return MakeMaterialImportResult(
                    request,
                    "asset://Game/Textures/Checker.anttex",
                    "TransactionRoot");
            });
        importer.Register(
            Ant::Asset::AssetType::Texture,
            ".anttex",
            [](const Ant::Asset::AssetImportRequest& request)
            {
                return MakeMaterialImportResult(
                    request,
                    "asset://Game/Meshes/Triangle.antmesh",
                    "WrongTypeDependency");
            });
        importer.Register(
            Ant::Asset::AssetType::StaticMesh,
            ".antmesh",
            [](const Ant::Asset::AssetImportRequest& request)
            {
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

TEST_CASE("AssetManager validates persistent references against path and type", "[Asset][Manager][M9]")
{
    const Ant::Project::ProjectContext context = OpenSampleProjectForManager();
    Ant::Asset::AssetRegistry registry = BuildSampleRegistry(context);
    Ant::Asset::AssetImporter importer = Ant::Asset::AssetImporter::CreateDefault();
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
    CHECK_FALSE(pathMismatch.IsValid());
    CHECK(pathMismatch.GetErrorMessage().find("id/path mismatch") != std::string::npos);

    const Ant::Asset::AssetReference mismatchedType =
        Ant::Asset::AssetReference::FromIdAndPath(
            mesh->m_Id,
            mesh->m_Path,
            Ant::Asset::AssetType::Material);
    const Ant::Asset::AssetLoadResult typeMismatch = manager.Load(mismatchedType);
    CHECK_FALSE(typeMismatch.IsValid());
    CHECK(typeMismatch.GetErrorMessage().find("type mismatch") != std::string::npos);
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
    REQUIRE(manager.ResolveMaterial(materialLoad.m_Handle) != nullptr);
    CHECK(manager.GetLoadedCount() == 2);

    CHECK(manager.Release(materialLoad.m_Handle));
    CHECK(manager.GetLoadedCount() == 0);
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
    "AssetManager rolls back a newly loaded dependency tree after wrong-type validation",
    "[Asset][Manager][Transaction]")
{
    const Ant::Project::ProjectContext context = OpenSampleProjectForManager();
    Ant::Asset::AssetRegistry registry = BuildSampleRegistry(context);
    Ant::Asset::AssetImporter importer = BuildNestedWrongTypeImporter();
    Ant::Asset::AssetManager manager(registry, importer);

    const Ant::Asset::AssetPath rootPath =
        ParseAssetPath("asset://Game/Materials/Checker.antmat");
    const Ant::Asset::AssetPath dependencyPath =
        ParseAssetPath("asset://Game/Textures/Checker.anttex");
    const Ant::Asset::AssetPath nestedPath =
        ParseAssetPath("asset://Game/Meshes/Triangle.antmesh");
    const std::size_t loadedCountBefore = manager.GetLoadedCount();

    const Ant::Asset::AssetLoadResult result = manager.Load(rootPath);

    CHECK_FALSE(result.IsValid());
    CHECK(result.GetErrorMessage().find("wrong asset type") != std::string::npos);
    CHECK(manager.GetLoadedCount() == loadedCountBefore);
    CHECK_FALSE(manager.FindLoadedHandle(rootPath).IsValid());
    CHECK_FALSE(manager.FindLoadedHandle(dependencyPath).IsValid());
    CHECK_FALSE(manager.FindLoadedHandle(nestedPath).IsValid());
}

TEST_CASE(
    "AssetManager rolls back a preloaded nested dependency exactly once",
    "[Asset][Manager][Transaction]")
{
    const Ant::Project::ProjectContext context = OpenSampleProjectForManager();
    Ant::Asset::AssetRegistry registry = BuildSampleRegistry(context);
    Ant::Asset::AssetImporter importer = BuildNestedWrongTypeImporter();
    Ant::Asset::AssetManager manager(registry, importer);

    const Ant::Asset::AssetPath rootPath =
        ParseAssetPath("asset://Game/Materials/Checker.antmat");
    const Ant::Asset::AssetPath dependencyPath =
        ParseAssetPath("asset://Game/Textures/Checker.anttex");
    const Ant::Asset::AssetPath nestedPath =
        ParseAssetPath("asset://Game/Meshes/Triangle.antmesh");
    const Ant::Asset::AssetLoadResult preloaded = manager.Load(nestedPath);
    REQUIRE(preloaded.IsValid());
    REQUIRE(manager.ResolveTexture(preloaded.m_Handle) != nullptr);
    const std::size_t loadedCountBefore = manager.GetLoadedCount();
    const std::uint32_t referenceCountBefore =
        manager.GetReferenceCountForTesting(preloaded.m_Handle);

    const Ant::Asset::AssetLoadResult result = manager.Load(rootPath);

    CHECK_FALSE(result.IsValid());
    CHECK(result.GetErrorMessage().find("wrong asset type") != std::string::npos);
    CHECK(manager.GetLoadedCount() == loadedCountBefore);
    CHECK_FALSE(manager.FindLoadedHandle(rootPath).IsValid());
    CHECK_FALSE(manager.FindLoadedHandle(dependencyPath).IsValid());
    CHECK(manager.FindLoadedHandle(nestedPath) == preloaded.m_Handle);
    CHECK(manager.GetReferenceCountForTesting(preloaded.m_Handle) == referenceCountBefore);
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
    const Ant::Project::ProjectContext context = OpenSampleProjectForManager();
    Ant::Asset::AssetRegistry registry = BuildSampleRegistry(context);
    Ant::Asset::AssetImporter importer = Ant::Asset::AssetImporter::CreateDefault();
    std::uint32_t rootImportCount = 0;
    importer.Register(
        Ant::Asset::AssetType::Material,
        ".antmat",
        [&rootImportCount](const Ant::Asset::AssetImportRequest& request)
        {
            ++rootImportCount;
            if (rootImportCount > 1)
            {
                return Ant::Asset::AssetImportResult{
                    .m_ErrorMessage = "cycle recursion fallback reached",
                };
            }
            return MakeMaterialImportResult(
                request,
                "asset://Game/Textures/Checker.anttex",
                "CycleA");
        });
    importer.Register(
        Ant::Asset::AssetType::Texture,
        ".anttex",
        [](const Ant::Asset::AssetImportRequest& request)
        {
            return MakeMaterialImportResult(
                request,
                "asset://Game/Materials/Checker.antmat",
                "CycleB");
        });
    Ant::Asset::AssetManager manager(registry, importer);

    const Ant::Asset::AssetPath preloadedPath =
        ParseAssetPath("asset://Game/Meshes/Triangle.antmesh");
    const Ant::Asset::AssetPath cycleAPath =
        ParseAssetPath("asset://Game/Materials/Checker.antmat");
    const Ant::Asset::AssetPath cycleBPath =
        ParseAssetPath("asset://Game/Textures/Checker.anttex");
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
    CHECK(rootImportCount == 1);
    CHECK(manager.GetLoadedCount() == loadedCountBefore);
    CHECK(manager.FindLoadedHandle(preloadedPath) == preloaded.m_Handle);
    CHECK_FALSE(manager.FindLoadedHandle(cycleAPath).IsValid());
    CHECK_FALSE(manager.FindLoadedHandle(cycleBPath).IsValid());
    CHECK(manager.GetReferenceCountForTesting(preloaded.m_Handle) == referenceCountBefore);
}
