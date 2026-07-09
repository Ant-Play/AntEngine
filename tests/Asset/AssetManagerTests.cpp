#include "AssetImporter.h"
#include "AssetManager.h"
#include "AssetRegistry.h"
#include "MaterialAsset.h"
#include "ProjectContext.h"
#include "StaticMeshAsset.h"
#include "TextureAsset.h"

#include <catch_amalgamated.hpp>

#include <filesystem>
#include <utility>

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
