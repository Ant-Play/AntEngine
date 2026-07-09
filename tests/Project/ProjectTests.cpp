#include "AssetPath.h"
#include "ProjectContext.h"
#include "ProjectDescriptor.h"

#include <catch_amalgamated.hpp>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

namespace
{
    std::string SampleDescriptorText(std::string contentRootPath = "Content")
    {
        return std::string(
            "{\n"
            "  \"FileVersion\": 1,\n"
            "  \"Name\": \"SampleProject\",\n"
            "  \"EngineVersion\": \"0.1.0\",\n"
            "  \"ContentRoots\": [\n"
            "    { \"Name\": \"Game\", \"Path\": \"") + contentRootPath +
            "\" }\n"
            "  ],\n"
            "  \"StartupScene\": \"asset://Game/Scenes/Startup.antscene\",\n"
            "  \"Modules\": [\"SampleGameplay\"]\n"
            "}\n";
    }

    std::filesystem::path UniqueTempProjectRoot()
    {
        return std::filesystem::temp_directory_path() /
            ("AntProjectTests-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    }
}

TEST_CASE("ProjectDescriptor loads project identity content roots and startup scene", "[Project]")
{
    const Ant::Project::ProjectDescriptorLoadResult result =
        Ant::Project::ProjectDescriptor::LoadFromText(SampleDescriptorText());

    REQUIRE(result.IsValid());
    CHECK(result.m_Descriptor.m_FileVersion == 1);
    CHECK(result.m_Descriptor.m_Name == "SampleProject");
    CHECK(result.m_Descriptor.m_EngineVersion == "0.1.0");
    REQUIRE(result.m_Descriptor.m_ContentRoots.size() == 1);
    CHECK(result.m_Descriptor.m_ContentRoots[0].m_Name == "Game");
    CHECK(result.m_Descriptor.m_ContentRoots[0].m_Path.generic_string() == "Content");
    CHECK(result.m_Descriptor.m_StartupScene.GetPath() == "asset://Game/Scenes/Startup.antscene");
    REQUIRE(result.m_Descriptor.m_Modules.size() == 1);
    CHECK(result.m_Descriptor.m_Modules[0] == "SampleGameplay");
}

TEST_CASE("ProjectDescriptor rejects invalid descriptor contracts", "[Project]")
{
    CHECK_FALSE(Ant::Project::ProjectDescriptor::LoadFromText("{}").IsValid());

    const std::string duplicateRoot =
        "{\n"
        "  \"FileVersion\": 1,\n"
        "  \"Name\": \"DuplicateRoots\",\n"
        "  \"EngineVersion\": \"0.1.0\",\n"
        "  \"ContentRoots\": [\n"
        "    { \"Name\": \"Game\", \"Path\": \"Content\" },\n"
        "    { \"Name\": \"Game\", \"Path\": \"Other\" }\n"
        "  ]\n"
        "}\n";
    CHECK_FALSE(Ant::Project::ProjectDescriptor::LoadFromText(duplicateRoot).IsValid());

    CHECK_FALSE(Ant::Project::ProjectDescriptor::LoadFromText(
        "{ \"FileVersion\": 99, \"Name\": \"Future\", \"ContentRoots\": [] }").IsValid());
    CHECK_FALSE(Ant::Project::ProjectDescriptor::LoadFromText("{ definitely not json }").IsValid());

    const std::filesystem::path projectRoot = UniqueTempProjectRoot();
    const std::filesystem::path outsideRoot = projectRoot.parent_path() / "OutsideContent";
    const Ant::Project::ProjectDescriptorLoadResult escapingResult =
        Ant::Project::ProjectDescriptor::LoadFromText(
            SampleDescriptorText(outsideRoot.string()),
            projectRoot);
    CHECK_FALSE(escapingResult.IsValid());
    CHECK(escapingResult.GetErrorMessage().find("escapes") != std::string::npos);
}

TEST_CASE("ProjectContext opens sample project and maps asset paths", "[Project]")
{
    const std::filesystem::path sampleProject =
        std::filesystem::path(ANT_SAMPLE_PROJECT_DIR) / "Sample.antproject";

    Ant::Project::ProjectContextOpenResult openResult =
        Ant::Project::ProjectContext::Open(sampleProject);
    REQUIRE(openResult.IsValid());

    const Ant::Project::ProjectContext& context = openResult.m_Context;
    CHECK(context.GetProjectRoot() == sampleProject.parent_path());
    REQUIRE(context.GetContentRoots().size() == 1);
    CHECK(context.GetContentRoots()[0].m_Name == "Game");

    const Ant::Asset::AssetPath meshPath =
        Ant::Asset::AssetPath::Parse("asset://Game/Meshes/Triangle.antmesh").GetValue();
    const Ant::Project::ProjectPathResolveResult resolved = context.ResolveAssetPath(meshPath);
    REQUIRE(resolved.IsValid());
    CHECK(resolved.m_Path == sampleProject.parent_path() / "Content" / "Meshes" / "Triangle.antmesh");

    const Ant::Project::ProjectAssetPathResult madeFromSlashes =
        context.MakeAssetPath(sampleProject.parent_path() / "Content\\Meshes\\Triangle.antmesh");
    REQUIRE(madeFromSlashes.IsValid());
    CHECK(madeFromSlashes.m_Path.ToString() == "asset://Game/Meshes/Triangle.antmesh");

    CHECK_FALSE(context.ResolveAssetPath(
        Ant::Asset::AssetPath::Parse("asset://Unknown/Meshes/Triangle.antmesh").GetValue()).IsValid());
    CHECK_FALSE(context.MakeAssetPath(sampleProject.parent_path().parent_path() / "Outside.antmesh").IsValid());
    CHECK_FALSE(Ant::Asset::AssetPath::Parse("asset://Game/../Secrets.antmesh").HasValue());
}
