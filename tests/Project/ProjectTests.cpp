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

    Ant::Project::ProjectDescriptorLoadResult CheckProjectFailure(
        std::string_view text,
        std::string_view expectedPath,
        std::string_view expectedMessage)
    {
        Ant::Project::ProjectDescriptorLoadResult result =
            Ant::Project::ProjectDescriptor::LoadFromText(std::string(text));
        REQUIRE_FALSE(result.IsValid());
        CHECK(result.GetErrorMessage().find("<project descriptor>") != std::string::npos);
        CHECK(result.GetErrorMessage().find(expectedPath) != std::string::npos);
        CHECK(result.GetErrorMessage().find(expectedMessage) != std::string::npos);
        return result;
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
            SampleDescriptorText(outsideRoot.generic_string()),
            projectRoot);
    CHECK_FALSE(escapingResult.IsValid());
    CHECK(escapingResult.GetErrorMessage().find("escapes") != std::string::npos);
}

TEST_CASE("ProjectDescriptor validates required fields types versions and integer range", "[Project][Descriptor]")
{
    const Ant::Project::ProjectDescriptorLoadResult missing =
        CheckProjectFailure(R"({"Name":"MissingVersion"})", "$.FileVersion", "required");
    const Ant::Project::ProjectDescriptorLoadResult wrongType =
        CheckProjectFailure(R"({"FileVersion":"1","Name":"WrongType"})", "$.FileVersion", "integer");
    CheckProjectFailure(
        R"({"FileVersion":9223372036854775808,"Name":"Overflow"})",
        "$.FileVersion",
        "range");
    CheckProjectFailure(
        R"({"FileVersion":2147483648,"Name":"NarrowOverflow"})",
        "$.FileVersion",
        "supported range");
    CheckProjectFailure(
        R"({"FileVersion":-2147483649,"Name":"NarrowUnderflow"})",
        "$.FileVersion",
        "supported range");
    CheckProjectFailure(R"({"FileVersion":2,"Name":"Future"})", "$.FileVersion", "unsupported");
    CheckProjectFailure(R"({"FileVersion":1,"Name":7})", "$.Name", "string");

    CHECK(missing.GetErrorMessage() != wrongType.GetErrorMessage());
}

TEST_CASE("ProjectDescriptor rejects duplicate fields and keeps failed results unpublished", "[Project][Descriptor]")
{
    CheckProjectFailure(
        R"({"FileVersion":1,"Name":"First","Name":"Second"})",
        "$.Name",
        "duplicate");

    const Ant::Project::ProjectDescriptorLoadResult result = CheckProjectFailure(
        R"({"FileVersion":1,"Name":"DoNotPublish","ContentRoots":[{"Name":"Game","Path":"Content"}],"Modules":[3]})",
        "$.Modules[0]",
        "string");
    CHECK(result.m_Descriptor.m_Name.empty());
    CHECK(result.m_Descriptor.m_ContentRoots.empty());
}

TEST_CASE("ProjectDescriptor preserves optional defaults and tolerates unknown fields", "[Project][Descriptor]")
{
    const Ant::Project::ProjectDescriptorLoadResult result =
        Ant::Project::ProjectDescriptor::LoadFromText(
            R"({"FileVersion":1,"Name":"Minimal","Future":{"Enabled":true}})");

    REQUIRE(result.IsValid());
    CHECK(result.m_Descriptor.m_EngineVersion.empty());
    CHECK(result.m_Descriptor.m_ContentRoots.empty());
    CHECK_FALSE(result.m_Descriptor.m_StartupScene.IsValid());
    CHECK(result.m_Descriptor.m_Modules.empty());
}

TEST_CASE("ProjectDescriptor validates optional field and content root shapes", "[Project][Descriptor]")
{
    CheckProjectFailure(
        R"({"FileVersion":1,"Name":"WrongEngine","EngineVersion":1})",
        "$.EngineVersion",
        "string");
    CheckProjectFailure(
        R"({"FileVersion":1,"Name":"WrongRoots","ContentRoots":{}})",
        "$.ContentRoots",
        "array");
    CheckProjectFailure(
        R"({"FileVersion":1,"Name":"WrongRoot","ContentRoots":[{"Name":"Game","Path":7}]})",
        "$.ContentRoots[0].Path",
        "string");
    CheckProjectFailure(
        R"({"FileVersion":1,"Name":"WrongScene","StartupScene":false})",
        "$.StartupScene",
        "string");
    CheckProjectFailure(
        R"({"FileVersion":1,"Name":"WrongModules","Modules":"Gameplay"})",
        "$.Modules",
        "array");
}

TEST_CASE("ProjectDescriptor file diagnostics include source and json path", "[Project][Descriptor]")
{
    const std::filesystem::path root = UniqueTempProjectRoot();
    const std::filesystem::path descriptorPath = root / "Broken.antproject";
    std::filesystem::create_directories(root);
    {
        std::ofstream output(descriptorPath);
        REQUIRE(output);
        output << R"({"FileVersion":1,"Name":false})";
    }

    const Ant::Project::ProjectDescriptorLoadResult result =
        Ant::Project::ProjectDescriptor::LoadFromFile(descriptorPath);
    REQUIRE_FALSE(result.IsValid());
    CHECK(result.GetErrorMessage().find(descriptorPath.string()) != std::string::npos);
    CHECK(result.GetErrorMessage().find("$.Name") != std::string::npos);

    std::error_code cleanupError;
    std::filesystem::remove_all(root, cleanupError);
    CHECK_FALSE(cleanupError);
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

TEST_CASE("Opening a project by filename uses its directory for content roots", "[Project][Descriptor]")
{
    namespace fs = std::filesystem;
    const fs::path root = UniqueTempProjectRoot();
    fs::create_directories(root / "Content");
    struct RestoreDirectory
    {
        fs::path previous;
        fs::path temporary;
        ~RestoreDirectory()
        {
            std::error_code error;
            fs::current_path(previous, error);
            fs::remove_all(temporary, error);
        }
    } restore{fs::current_path(), root};
    fs::current_path(root);

    const fs::path name = "Sample.antproject";
    {
        std::ofstream output(name);
        REQUIRE(output);
        output << SampleDescriptorText();
    }
    const auto byName = Ant::Project::ProjectContext::Open(name);
    const auto byPath = Ant::Project::ProjectContext::Open(root / name);
    REQUIRE(byName.IsValid());
    REQUIRE(byPath.IsValid());
    CHECK(byName.m_Context.GetProjectFile() == byPath.m_Context.GetProjectFile());
    CHECK(byName.m_Context.GetProjectRoot() == fs::canonical(root));
    REQUIRE(byName.m_Context.GetContentRoots().size() == 1);
    CHECK(byName.m_Context.GetContentRoots()[0].m_Path == fs::canonical(root / "Content"));

    {
        std::ofstream output(name);
        REQUIRE(output);
        output << SampleDescriptorText("../OutsideContent");
    }
    CHECK_FALSE(Ant::Project::ProjectDescriptor::LoadFromFile(name).IsValid());
    CHECK_FALSE(Ant::Project::ProjectContext::Open(name).IsValid());
    CHECK_FALSE(Ant::Project::ProjectContext::Open(root / name).IsValid());
}
