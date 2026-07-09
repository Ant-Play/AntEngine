#include "AssetRegistry.h"
#include "ProjectContext.h"

#include <catch_amalgamated.hpp>

#include <chrono>
#include <filesystem>
#include <fstream>

namespace
{
    Ant::Project::ProjectContext OpenSampleProject()
    {
        const std::filesystem::path sampleProject =
            std::filesystem::path(ANT_SAMPLE_PROJECT_DIR) / "Sample.antproject";
        Ant::Project::ProjectContextOpenResult result =
            Ant::Project::ProjectContext::Open(sampleProject);
        REQUIRE(result.IsValid());
        return result.m_Context;
    }

    std::filesystem::path CopySampleProjectToTemp()
    {
        const std::filesystem::path source = std::filesystem::path(ANT_SAMPLE_PROJECT_DIR);
        const std::filesystem::path destination =
            std::filesystem::temp_directory_path() /
            ("AntAssetRegistryTests-" +
             std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        std::error_code cleanupError;
        std::filesystem::remove_all(destination, cleanupError);
        REQUIRE_FALSE(cleanupError);
        std::filesystem::copy(
            source,
            destination,
            std::filesystem::copy_options::recursive |
                std::filesystem::copy_options::overwrite_existing);
        return destination;
    }
}

TEST_CASE("AssetRegistry scans sample project content into stable records", "[Asset][Registry]")
{
    const Ant::Project::ProjectContext context = OpenSampleProject();

    Ant::Asset::AssetRegistry registry;
    registry.ScanContentRoots(context);

    CHECK(registry.GetDiagnostics().empty());
    const std::vector<Ant::Asset::AssetData> assets = registry.EnumerateAssets();
    REQUIRE(assets.size() == 4);
    CHECK(assets[0].m_Path.ToString() == "asset://Game/Materials/Checker.antmat");
    CHECK(assets[1].m_Path.ToString() == "asset://Game/Meshes/Triangle.antmesh");
    CHECK(assets[2].m_Path.ToString() == "asset://Game/Scenes/Startup.antscene");
    CHECK(assets[3].m_Path.ToString() == "asset://Game/Textures/Checker.anttex");

    const Ant::Asset::AssetData* mesh =
        registry.FindByPath(Ant::Asset::AssetPath::Parse("asset://Game/Meshes/Triangle.antmesh").GetValue());
    REQUIRE(mesh != nullptr);
    CHECK(mesh->m_Type == Ant::Asset::AssetType::StaticMesh);
    CHECK(mesh->m_DisplayName == "Triangle");
    CHECK(mesh->m_bHasPersistentMetadata);
    CHECK(mesh->m_Id.ToString() == "11111111-2222-3333-4444-555555555555");
    CHECK(mesh->m_Tags.at("Source") == "Fixture");

    const std::vector<Ant::Asset::AssetData> materials =
        registry.GetAssetsByType(Ant::Asset::AssetType::Material);
    REQUIRE(materials.size() == 1);
    CHECK(materials[0].m_Path.ToString() == "asset://Game/Materials/Checker.antmat");

    const Ant::Asset::AssetData* material = registry.FindByPath(materials[0].m_Path);
    REQUIRE(material != nullptr);
    REQUIRE(material->m_Dependencies.size() == 1);
    CHECK(registry.GetDependencies(material->m_Path)[0].GetPath() == "asset://Game/Textures/Checker.anttex");
    REQUIRE(registry.FindById(material->m_Id) != nullptr);
}

TEST_CASE("AssetRegistry rescans deterministically and reports duplicate ids", "[Asset][Registry]")
{
    const std::filesystem::path tempProjectRoot = CopySampleProjectToTemp();
    Ant::Project::ProjectContextOpenResult openResult =
        Ant::Project::ProjectContext::Open(tempProjectRoot / "Sample.antproject");
    REQUIRE(openResult.IsValid());
    const Ant::Project::ProjectContext context = openResult.m_Context;

    Ant::Asset::AssetRegistry registry;
    registry.ScanContentRoots(context);
    REQUIRE(registry.FindByPath(
        Ant::Asset::AssetPath::Parse("asset://Game/Meshes/Triangle.antmesh").GetValue()) != nullptr);

    const std::filesystem::path duplicateMeta =
        context.GetProjectRoot() / "Content" / "Textures" / "Checker.antmeta";
    {
        std::ofstream output(duplicateMeta);
        output <<
            "{\n"
            "  \"FileVersion\": 1,\n"
            "  \"Id\": \"11111111-2222-3333-4444-555555555555\",\n"
            "  \"Type\": \"Texture\",\n"
            "  \"Tags\": { \"Changed\": \"Yes\" },\n"
            "  \"Dependencies\": []\n"
            "}\n";
    }

    registry.ScanContentRoots(context);
    CHECK_FALSE(registry.GetDiagnostics().empty());
    CHECK(registry.GetDiagnostics()[0].m_Message.find("duplicate") != std::string::npos);

    const Ant::Asset::AssetData* texture = registry.FindByPath(
        Ant::Asset::AssetPath::Parse("asset://Game/Textures/Checker.anttex").GetValue());
    REQUIRE(texture != nullptr);
    CHECK(texture->m_Tags.at("Changed") == "Yes");
}
