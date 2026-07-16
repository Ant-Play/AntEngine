#include "AssetRegistry.h"
#include "AssetMetadata.h"
#include "ProjectContext.h"
#include "Logging/Log.h"

#include <catch_amalgamated.hpp>

#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <istream>
#include <sstream>
#include <streambuf>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#endif

namespace
{
#if defined(_WIN32)
    class ScopedWin32Handle final
    {
    public:
        explicit ScopedWin32Handle(HANDLE handle) noexcept
            : m_Handle(handle)
        {
        }

        ScopedWin32Handle(const ScopedWin32Handle&) = delete;
        ScopedWin32Handle& operator=(const ScopedWin32Handle&) = delete;

        ~ScopedWin32Handle()
        {
            if (m_Handle != INVALID_HANDLE_VALUE)
            {
                CloseHandle(m_Handle);
            }
        }

        [[nodiscard]] bool IsValid() const noexcept
        {
            return m_Handle != INVALID_HANDLE_VALUE;
        }

    private:
        HANDLE m_Handle = INVALID_HANDLE_VALUE;
    };
#endif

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

    class ThrowingReadStreamBuffer final : public std::streambuf
    {
    public:
        explicit ThrowingReadStreamBuffer(std::string prefix)
            : m_Prefix(std::move(prefix))
        {
            char* begin = m_Prefix.data();
            setg(begin, begin, begin + m_Prefix.size());
        }

    protected:
        int_type underflow() override
        {
            throw std::ios_base::failure("injected metadata read failure");
        }

    private:
        std::string m_Prefix;
    };

    class RuntimeThrowingReadStreamBuffer final : public std::streambuf
    {
    public:
        explicit RuntimeThrowingReadStreamBuffer(std::string prefix)
            : m_Prefix(std::move(prefix))
        {
            char* begin = m_Prefix.data();
            setg(begin, begin, begin + m_Prefix.size());
        }

    protected:
        int_type underflow() override
        {
            throw std::runtime_error("injected non-ios metadata read failure");
        }

    private:
        std::string m_Prefix;
    };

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

    std::filesystem::path UniqueAssetRegistryTempPath(std::string_view prefix)
    {
        return std::filesystem::temp_directory_path() /
            (std::string(prefix) + "-" +
             std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    }

    std::string MetadataWithDependencies(std::string_view dependencies)
    {
        return std::string(
            R"({"FileVersion":1,"Id":"aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee","Type":"Material","Dependencies":[)") +
            std::string(dependencies) + "]}";
    }

    Ant::Asset::AssetMetadataLoadResult CheckMetadataFailure(
        std::string_view text,
        std::string_view expectedPath,
        std::string_view expectedMessage)
    {
        Ant::Asset::AssetMetadataLoadResult result =
            Ant::Asset::AssetMetadataSerializer::LoadFromText(std::string(text), "broken.antmeta");
        REQUIRE_FALSE(result.IsValid());
        CHECK(result.GetErrorMessage().find("broken.antmeta") != std::string::npos);
        CHECK(result.GetErrorMessage().find(expectedPath) != std::string::npos);
        CHECK(result.GetErrorMessage().find(expectedMessage) != std::string::npos);
        return result;
    }

    std::string ReadTextFile(const std::filesystem::path& path)
    {
        std::ifstream input(path, std::ios::binary);
        REQUIRE(input);
        return std::string{ std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>() };
    }

    std::size_t CountMetadataTempFiles(const std::filesystem::path& target)
    {
        const std::string prefix = target.filename().string() + ".tmp.";
        std::size_t count = 0;
        for (const std::filesystem::directory_entry& entry :
             std::filesystem::directory_iterator(target.parent_path()))
        {
            if (entry.path().filename().string().starts_with(prefix))
            {
                ++count;
            }
        }
        return count;
    }
}

TEST_CASE("Asset metadata validates required fields types versions and integer range", "[Asset][Metadata]")
{
    const Ant::Asset::AssetMetadataLoadResult missing = CheckMetadataFailure(
        R"({"Id":"aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee","Type":"Texture"})",
        "$.FileVersion",
        "required");
    const Ant::Asset::AssetMetadataLoadResult wrongType = CheckMetadataFailure(
        R"({"FileVersion":"1","Id":"aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee","Type":"Texture"})",
        "$.FileVersion",
        "integer");
    CheckMetadataFailure(
        R"({"FileVersion":9223372036854775808,"Id":"aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee","Type":"Texture"})",
        "$.FileVersion",
        "range");
    CheckMetadataFailure(
        R"({"FileVersion":2147483648,"Id":"aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee","Type":"Texture"})",
        "$.FileVersion",
        "supported range");
    CheckMetadataFailure(
        R"({"FileVersion":-2147483649,"Id":"aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee","Type":"Texture"})",
        "$.FileVersion",
        "supported range");
    CheckMetadataFailure(
        R"({"FileVersion":2,"Id":"aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee","Type":"Texture"})",
        "$.FileVersion",
        "unsupported");
    CheckMetadataFailure(
        R"({"FileVersion":1,"Id":7,"Type":"Texture"})",
        "$.Id",
        "string");
    CheckMetadataFailure(
        R"({"FileVersion":1,"Id":"aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee","Type":false})",
        "$.Type",
        "string");
    CheckMetadataFailure(
        R"({"FileVersion":1,"Id":"aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee","Id":"11111111-2222-3333-4444-555555555555","Type":"Texture"})",
        "$.Id",
        "duplicate");

    CHECK(missing.GetErrorMessage() != wrongType.GetErrorMessage());
}

TEST_CASE("Asset metadata classifies a mid-stream read failure as IO", "[Asset][Metadata][IO]")
{
    ThrowingReadStreamBuffer buffer(
        R"({"FileVersion":1,"Id":"aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee",)");
    std::istream input(&buffer);

    const Ant::Asset::AssetMetadataLoadResult result =
        Ant::Asset::AssetMetadataSerializer::LoadFromStream(input, "interrupted.antmeta");

    CHECK_FALSE(result.IsValid());
    CHECK(result.IsIoFailure());
    CHECK(result.GetErrorMessage().find("interrupted.antmeta") != std::string::npos);
    CHECK(result.GetErrorMessage().find("could not read metadata stream") != std::string::npos);
}

TEST_CASE("Asset metadata accepts normal EOF when failbit exceptions are enabled", "[Asset][Metadata][IO]")
{
    const std::string text =
        R"({"FileVersion":1,"Id":"aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee","Type":"Texture"})";
    std::istringstream input(text);
    input.exceptions(std::ios::failbit | std::ios::badbit);

    const Ant::Asset::AssetMetadataLoadResult result =
        Ant::Asset::AssetMetadataSerializer::LoadFromStream(input, "failbit-eof.antmeta");

    REQUIRE(result.IsValid());
    CHECK(result.m_Metadata.m_Type == Ant::Asset::AssetType::Texture);
}

TEST_CASE("Asset metadata normalizes non-ios stream failures when badbit exceptions are enabled", "[Asset][Metadata][IO]")
{
    RuntimeThrowingReadStreamBuffer buffer(
        R"({"FileVersion":1,"Id":"aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee",)");
    std::istream input(&buffer);
    input.exceptions(std::ios::badbit);
    Ant::Asset::AssetMetadataLoadResult result;

    REQUIRE_NOTHROW(
        result = Ant::Asset::AssetMetadataSerializer::LoadFromStream(
            input,
            "runtime-read-failure.antmeta"));
    CHECK_FALSE(result.IsValid());
    CHECK(result.IsIoFailure());
    CHECK(result.GetErrorMessage().find("runtime-read-failure.antmeta") != std::string::npos);
}

#if defined(_WIN32)
TEST_CASE("Asset metadata rejects an active writer before reading a file snapshot", "[Asset][Metadata][IO][Identity]")
{
    const std::filesystem::path tempRoot =
        UniqueAssetRegistryTempPath("AntAssetMetadataTests-ActiveWriter");
    std::error_code cleanupError;
    std::filesystem::remove_all(tempRoot, cleanupError);
    REQUIRE_FALSE(cleanupError);
    std::filesystem::create_directories(tempRoot);
    const std::filesystem::path metadataPath = tempRoot / "ActiveWriter.antmeta";
    {
        std::ofstream output(metadataPath, std::ios::binary);
        output <<
            R"({"FileVersion":1,"Id":"aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee","Type":"Texture"})";
    }

    Ant::Asset::AssetMetadataLoadResult result;
    {
        const ScopedWin32Handle writer(::CreateFileW(
            metadataPath.c_str(),
            GENERIC_WRITE,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr,
            OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL,
            nullptr));
        REQUIRE(writer.IsValid());

        result = Ant::Asset::AssetMetadataSerializer::LoadFromFile(metadataPath);
    }

    CHECK_FALSE(result.IsValid());
    CHECK(result.IsIoFailure());
    CHECK(result.GetErrorMessage().find("could not open metadata file") != std::string::npos);

    std::filesystem::remove_all(tempRoot, cleanupError);
    CHECK_FALSE(cleanupError);
}
#endif

TEST_CASE("Asset metadata rejects an unexpected early EOF", "[Asset][Metadata][IO]")
{
    const std::string prefix =
        R"({"FileVersion":1,"Id":"aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee")";
    std::istringstream input(prefix);

    const Ant::Asset::AssetMetadataLoadResult result =
        Ant::Asset::AssetMetadataSerializer::LoadFromStream(
            input,
            prefix.size() + 32,
            "short-read.antmeta");

    CHECK_FALSE(result.IsValid());
    CHECK(result.IsIoFailure());
    CHECK(result.GetErrorMessage().find("short-read.antmeta") != std::string::npos);
    CHECK(result.GetErrorMessage().find("ended before the expected byte count") !=
        std::string::npos);
}

TEST_CASE("Asset metadata preserves optional defaults and tolerates unknown fields", "[Asset][Metadata]")
{
    const Ant::Asset::AssetMetadataLoadResult result =
        Ant::Asset::AssetMetadataSerializer::LoadFromText(
            R"({"FileVersion":1,"Id":"aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee","Type":"Texture","Future":{"Enabled":true}})",
            "minimal.antmeta");

    REQUIRE(result.IsValid());
    CHECK(result.m_Metadata.m_Tags.empty());
    CHECK(result.m_Metadata.m_Dependencies.empty());
}

TEST_CASE("Asset metadata accepts legacy and current dependency records", "[Asset][Metadata]")
{
    const Ant::Asset::AssetMetadataLoadResult legacy =
        Ant::Asset::AssetMetadataSerializer::LoadFromText(
            MetadataWithDependencies(R"({"Path":"asset://Game/Textures/Legacy.anttex"})"),
            "legacy.antmeta");
    REQUIRE(legacy.IsValid());
    REQUIRE(legacy.m_Metadata.m_Dependencies.size() == 1);
    CHECK(legacy.m_Metadata.m_Dependencies[0].GetPath() == "asset://Game/Textures/Legacy.anttex");
    CHECK_FALSE(legacy.m_Metadata.m_Dependencies[0].IsPersistent());

    const Ant::Asset::AssetMetadataLoadResult current =
        Ant::Asset::AssetMetadataSerializer::LoadFromText(
            MetadataWithDependencies(
                R"({"Id":"11111111-2222-3333-4444-555555555555","Path":"asset://Game/Meshes/Triangle.antmesh","Type":"StaticMesh"})"),
            "current.antmeta");
    REQUIRE(current.IsValid());
    REQUIRE(current.m_Metadata.m_Dependencies.size() == 1);
    CHECK(current.m_Metadata.m_Dependencies[0].IsPersistent());
    CHECK(current.m_Metadata.m_Dependencies[0].GetTypeHint() == Ant::Asset::AssetType::StaticMesh);
}

TEST_CASE("Asset metadata rejects malformed dependency records instead of degrading them", "[Asset][Metadata]")
{
    CheckMetadataFailure(MetadataWithDependencies(R"("not-an-object")"), "$.Dependencies[0]", "object");
    CheckMetadataFailure(MetadataWithDependencies(R"({"Path":7})"), "$.Dependencies[0].Path", "string");
    CheckMetadataFailure(
        MetadataWithDependencies(R"({"Path":"asset://Game/A.anttex","Id":"not-a-guid","Type":"Texture"})"),
        "$.Dependencies[0].Id",
        "guid");
    CheckMetadataFailure(
        MetadataWithDependencies(
            R"({"Path":"asset://Game/A.anttex","Id":"11111111-2222-3333-4444-555555555555","Type":"Bogus"})"),
        "$.Dependencies[0].Type",
        "unknown asset type");
    CheckMetadataFailure(
        MetadataWithDependencies(
            R"({"Path":"asset://Game/A.anttex","Id":"11111111-2222-3333-4444-555555555555"})"),
        "$.Dependencies[0].Type",
        "required");
    CheckMetadataFailure(
        MetadataWithDependencies(R"({"Path":"asset://Game/A.anttex","Type":"Texture"})"),
        "$.Dependencies[0].Id",
        "required");
}

TEST_CASE("Asset metadata rejects malformed tags", "[Asset][Metadata]")
{
    CheckMetadataFailure(
        R"({"FileVersion":1,"Id":"aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee","Type":"Texture","Tags":{"Source":7}})",
        "$.Tags.Source",
        "string");
}

TEST_CASE("Asset metadata text save losslessly round trips escaped tags and dependencies", "[Asset][Metadata]")
{
    Ant::Asset::AssetMetadata metadata;
    metadata.m_FileVersion = 1;
    metadata.m_Id = Ant::Asset::AssetId::Parse("aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee").GetValue();
    metadata.m_Type = Ant::Asset::AssetType::Material;
    metadata.m_Tags.emplace("quote\"slash\\line\n", "tab\tcontrol\b utf8 \xC3\xA9");
    metadata.m_Dependencies.push_back(Ant::Asset::AssetReference::FromIdAndPath(
        Ant::Asset::AssetId::Parse("11111111-2222-3333-4444-555555555555").GetValue(),
        Ant::Asset::AssetPath::Parse("asset://Game/Meshes/Triangle.antmesh").GetValue(),
        Ant::Asset::AssetType::StaticMesh));
    metadata.m_Dependencies.push_back(Ant::Asset::AssetReference::FromIdAndPath(
        Ant::Asset::AssetId::Parse("33333333-4444-5555-6666-777777777777").GetValue(),
        Ant::Asset::AssetPath::Parse("asset://Game/Textures/Checker.anttex").GetValue(),
        Ant::Asset::AssetType::Texture));

    const std::string saved = Ant::Asset::AssetMetadataSerializer::SaveToText(metadata);
    const Ant::Asset::AssetMetadataLoadResult loaded =
        Ant::Asset::AssetMetadataSerializer::LoadFromText(saved, "roundtrip.antmeta");

    REQUIRE(loaded.IsValid());
    CHECK(loaded.m_Metadata.m_FileVersion == metadata.m_FileVersion);
    CHECK(loaded.m_Metadata.m_Id == metadata.m_Id);
    CHECK(loaded.m_Metadata.m_Type == metadata.m_Type);
    CHECK(loaded.m_Metadata.m_Dependencies == metadata.m_Dependencies);
    CHECK(loaded.m_Metadata.m_Tags == metadata.m_Tags);
}

TEST_CASE("Asset metadata file save atomically replaces and preserves valid content on failure", "[Asset][Metadata]")
{
    const std::filesystem::path root = std::filesystem::temp_directory_path() /
        ("AntMetadataSaveTests-" +
         std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    const std::filesystem::path target = root / "Saved.antmeta";
    std::filesystem::create_directories(root);

    Ant::Asset::AssetMetadata original;
    original.m_Id = Ant::Asset::AssetId::Parse("aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee").GetValue();
    original.m_Type = Ant::Asset::AssetType::Texture;
    original.m_Tags.emplace("State", "Original");
    REQUIRE(Ant::Asset::AssetMetadataSerializer::SaveToFile(target, original).HasValue());

    Ant::Asset::AssetMetadata replacement = original;
    replacement.m_Type = Ant::Asset::AssetType::Material;
    replacement.m_Tags["State"] = "Replacement";
    replacement.m_Dependencies.push_back(Ant::Asset::AssetReference::FromIdAndPath(
        Ant::Asset::AssetId::Parse("11111111-2222-3333-4444-555555555555").GetValue(),
        Ant::Asset::AssetPath::Parse("asset://Game/Meshes/Triangle.antmesh").GetValue(),
        Ant::Asset::AssetType::StaticMesh));
    REQUIRE(Ant::Asset::AssetMetadataSerializer::SaveToFile(target, replacement).HasValue());

    const Ant::Asset::AssetMetadataLoadResult loaded =
        Ant::Asset::AssetMetadataSerializer::LoadFromFile(target);
    REQUIRE(loaded.IsValid());
    CHECK(loaded.m_Metadata.m_Type == replacement.m_Type);
    CHECK(loaded.m_Metadata.m_Tags == replacement.m_Tags);
    CHECK(loaded.m_Metadata.m_Dependencies == replacement.m_Dependencies);
    CHECK(CountMetadataTempFiles(target) == 0);

    const std::string validContents = ReadTextFile(target);
    Ant::Asset::AssetMetadata invalid = replacement;
    invalid.m_FileVersion = 2;
    const Ant::Status failure = Ant::Asset::AssetMetadataSerializer::SaveToFile(target, invalid);
    CHECK_FALSE(failure.HasValue());
    CHECK(failure.GetError().find("temporary metadata validation failed") != std::string::npos);
    CHECK(ReadTextFile(target) == validContents);
    CHECK(CountMetadataTempFiles(target) == 0);

#if defined(_WIN32)
    const HANDLE lockedTarget = ::CreateFileW(
        target.c_str(),
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        nullptr);
    REQUIRE(lockedTarget != INVALID_HANDLE_VALUE);
    Ant::Asset::AssetMetadata blockedReplacement = replacement;
    blockedReplacement.m_Tags["State"] = "BlockedReplacement";
    const Ant::Status replacementFailure =
        Ant::Asset::AssetMetadataSerializer::SaveToFile(target, blockedReplacement);
    CHECK_FALSE(replacementFailure.HasValue());
    CHECK(replacementFailure.GetError().find("could not replace metadata file") != std::string::npos);
    REQUIRE(::CloseHandle(lockedTarget) != 0);
    CHECK(ReadTextFile(target) == validContents);
    CHECK(CountMetadataTempFiles(target) == 0);
#else
    const std::filesystem::path blockedTarget = root / "Blocked.antmeta";
    std::filesystem::create_directory(blockedTarget);
    const Ant::Status replacementFailure =
        Ant::Asset::AssetMetadataSerializer::SaveToFile(blockedTarget, replacement);
    CHECK_FALSE(replacementFailure.HasValue());
    CHECK(replacementFailure.GetError().find("could not replace metadata file") != std::string::npos);
    CHECK(std::filesystem::is_directory(blockedTarget));
    CHECK(CountMetadataTempFiles(blockedTarget) == 0);
#endif

    std::error_code cleanupError;
    std::filesystem::remove_all(root, cleanupError);
    CHECK_FALSE(cleanupError);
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

TEST_CASE("AssetRegistry rejects duplicate ids and preserves the published snapshot", "[Asset][Registry][Atomic]")
{
    const std::filesystem::path tempProjectRoot = CopySampleProjectToTemp();
    Ant::Project::ProjectContextOpenResult openResult =
        Ant::Project::ProjectContext::Open(tempProjectRoot / "Sample.antproject");
    REQUIRE(openResult.IsValid());
    const Ant::Project::ProjectContext context = openResult.m_Context;

    Ant::Asset::AssetRegistry registry;
    REQUIRE(registry.ScanContentRoots(context).m_bPublished);
    const Ant::Asset::AssetPath texturePath =
        Ant::Asset::AssetPath::Parse("asset://Game/Textures/Checker.anttex").GetValue();
    const Ant::Asset::AssetData* publishedTexture = registry.FindByPath(texturePath);
    REQUIRE(publishedTexture != nullptr);
    const Ant::Asset::AssetId publishedTextureId = publishedTexture->m_Id;
    const auto publishedTextureTags = publishedTexture->m_Tags;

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

    const Ant::Asset::AssetRegistryScanResult duplicateScan = registry.ScanContentRoots(context);
    CHECK_FALSE(duplicateScan.m_bPublished);
    REQUIRE_FALSE(duplicateScan.m_Diagnostics.empty());
    CHECK(duplicateScan.m_Diagnostics[0].m_Message.find("duplicate") != std::string::npos);
    CHECK(registry.GetDiagnostics().empty());

    const Ant::Asset::AssetData* texture = registry.FindByPath(texturePath);
    REQUIRE(texture != nullptr);
    CHECK(texture->m_Id == publishedTextureId);
    CHECK(texture->m_Tags == publishedTextureTags);
}

TEST_CASE("AssetRegistry copy is disabled and move remains explicit", "[Asset][Registry][Ownership]")
{
    STATIC_REQUIRE_FALSE(std::is_copy_constructible_v<Ant::Asset::AssetRegistry>);
    STATIC_REQUIRE_FALSE(std::is_copy_assignable_v<Ant::Asset::AssetRegistry>);
    STATIC_REQUIRE(std::is_move_constructible_v<Ant::Asset::AssetRegistry>);
    STATIC_REQUIRE(std::is_move_assignable_v<Ant::Asset::AssetRegistry>);
}

TEST_CASE("AssetRegistry preserves its published snapshot when a content root is missing", "[Asset][Registry][Atomic]")
{
    const Ant::Project::ProjectContext context = OpenSampleProject();
    Ant::Asset::AssetRegistry registry;
    registry.ScanContentRoots(context);

    const std::vector<Ant::Asset::AssetData> publishedAssets = registry.EnumerateAssets();
    REQUIRE(publishedAssets.size() == 4);
    REQUIRE(registry.GetDiagnostics().empty());

    const std::filesystem::path missingRoot =
        UniqueAssetRegistryTempPath("AntAssetRegistryTests-MissingRoot");
    std::error_code cleanupError;
    std::filesystem::remove_all(missingRoot, cleanupError);
    REQUIRE_FALSE(cleanupError);

    const Ant::Asset::AssetRegistryScanResult scanResult = registry.ScanContentRoots(
        "BrokenProject",
        std::vector<Ant::Asset::AssetContentRoot>{
            Ant::Asset::AssetContentRoot{
                .m_Name = "Game",
                .m_Path = missingRoot,
            },
        });

    CHECK_FALSE(scanResult.m_bPublished);
    CHECK(scanResult.HasFatalErrors());
    REQUIRE(scanResult.m_Diagnostics.size() == 1);
    CHECK(scanResult.m_Diagnostics[0].m_SourceFile == missingRoot);
    CHECK(scanResult.m_Diagnostics[0].m_Message.find("does not exist") != std::string::npos);
    const std::vector<Ant::Asset::AssetData> assetsAfterFailure = registry.EnumerateAssets();
    REQUIRE(assetsAfterFailure.size() == publishedAssets.size());
    for (std::size_t index = 0; index < publishedAssets.size(); ++index)
    {
        CHECK(assetsAfterFailure[index].m_Path == publishedAssets[index].m_Path);
        CHECK(assetsAfterFailure[index].m_Id == publishedAssets[index].m_Id);
    }
    CHECK(registry.GetDiagnostics().empty());
    CHECK(registry.FindByPath(
        Ant::Asset::AssetPath::Parse("asset://Game/Meshes/Triangle.antmesh").GetValue()) != nullptr);
}

TEST_CASE("AssetRegistry preserves its published snapshot when success logging throws", "[Asset][Registry][Atomic][Logging]")
{
    const Ant::Project::ProjectContext context = OpenSampleProject();
    Ant::Asset::AssetRegistry registry;
    const Ant::Asset::AssetRegistryScanResult baseline = registry.ScanContentRoots(context);
    REQUIRE(baseline.m_bPublished);
    REQUIRE(registry.EnumerateAssets().size() == 4);

    const std::filesystem::path tempRoot =
        UniqueAssetRegistryTempPath("AntAssetRegistryTests-ThrowingSuccessLog");
    std::error_code cleanupError;
    std::filesystem::remove_all(tempRoot, cleanupError);
    REQUIRE_FALSE(cleanupError);
    std::filesystem::create_directories(tempRoot);
    {
        std::ofstream source(tempRoot / "Visible.anttex");
        source << "texture";
    }

    const Ant::Asset::AssetPath visiblePath =
        Ant::Asset::AssetPath::Parse("asset://Game/Visible.anttex").GetValue();
    bool bSinkInvoked = false;
    bool bMoveAssignmentRejected = false;
    bool bMoveConstructionRejected = false;
    Ant::Asset::AssetRegistryScanResult reentrantScan;
    {
        auto sink = Ant::MakeShared<CallbackLogSink>(
            [&bSinkInvoked,
             &bMoveAssignmentRejected,
             &bMoveConstructionRejected,
             &reentrantScan,
             &registry](const Ant::Core::LogRecord& record)
            {
                if (record.m_Message.find("Asset scan complete: project=ThrowingLogProject") ==
                    std::string::npos)
                {
                    return;
                }
                bSinkInvoked = true;
                try
                {
                    registry = Ant::Asset::AssetRegistry{};
                }
                catch (const std::logic_error&)
                {
                    bMoveAssignmentRejected = true;
                }
                try
                {
                    Ant::Asset::AssetRegistry movedRegistry(std::move(registry));
                    (void)movedRegistry;
                }
                catch (const std::logic_error&)
                {
                    bMoveConstructionRejected = true;
                }
                registry.Clear();
                reentrantScan = registry.ScanContentRoots("ReentrantProject", {});
                throw std::runtime_error("throwing registry success sink");
            });
        const ScopedLogSink scopedSink(std::move(sink));

        CHECK_THROWS_WITH(
            registry.ScanContentRoots(
                "ThrowingLogProject",
                std::vector<Ant::Asset::AssetContentRoot>{
                    Ant::Asset::AssetContentRoot{
                        .m_Name = "Game",
                        .m_Path = tempRoot,
                    },
                }),
            "throwing registry success sink");
    }

    REQUIRE(bSinkInvoked);
    CHECK(bMoveAssignmentRejected);
    CHECK(bMoveConstructionRejected);
    CHECK_FALSE(reentrantScan.m_bPublished);
    REQUIRE(reentrantScan.m_Diagnostics.size() == 1);
    CHECK(reentrantScan.m_Diagnostics[0].m_Message.find("reentrant") != std::string::npos);
    CHECK(registry.EnumerateAssets().size() == 4);
    CHECK(registry.FindByPath(visiblePath) == nullptr);
    CHECK(registry.FindByPath(
        Ant::Asset::AssetPath::Parse("asset://Game/Meshes/Triangle.antmesh").GetValue()) != nullptr);

    const Ant::Asset::AssetRegistryScanResult retry = registry.ScanContentRoots(
        "ThrowingLogProject",
        std::vector<Ant::Asset::AssetContentRoot>{
            Ant::Asset::AssetContentRoot{
                .m_Name = "Game",
                .m_Path = tempRoot,
            },
        });
    REQUIRE(retry.m_bPublished);
    CHECK(registry.EnumerateAssets().size() == 1);
    CHECK(registry.FindByPath(visiblePath) != nullptr);

    std::filesystem::remove_all(tempRoot, cleanupError);
    CHECK_FALSE(cleanupError);
}

TEST_CASE("AssetRegistry preserves its published snapshot on entry filesystem failures", "[Asset][Registry][Atomic][EntryError]")
{
    using ScanOperation = Ant::Asset::AssetRegistry::ScanOperation;
    constexpr std::array operations{
        ScanOperation::InspectEntryType,
        ScanOperation::InspectRegularFile,
        ScanOperation::MapRelativePath,
        ScanOperation::InspectMetadata,
    };

    for (const ScanOperation operation : operations)
    {
        CAPTURE(static_cast<int>(operation));
        bool bInjectFailure = false;
        Ant::Asset::AssetRegistry registry(
            Ant::Asset::AssetRegistry::DirectoryAccessProbe{},
            [&bInjectFailure, operation](
                ScanOperation candidate,
                const std::filesystem::path& path)
            {
                const std::filesystem::path expectedExtension =
                    operation == ScanOperation::InspectMetadata ? ".antmeta" : ".anttex";
                if (bInjectFailure && candidate == operation &&
                    path.extension() == expectedExtension)
                {
                    return std::make_error_code(std::errc::permission_denied);
                }
                return std::error_code{};
            });

        const Ant::Project::ProjectContext context = OpenSampleProject();
        REQUIRE(registry.ScanContentRoots(context).m_bPublished);
        const std::vector<Ant::Asset::AssetData> publishedAssets = registry.EnumerateAssets();
        const std::vector<Ant::Asset::AssetDiagnostic> publishedDiagnostics =
            registry.GetDiagnostics();
        REQUIRE(publishedAssets.size() == 4);

        bInjectFailure = true;
        const Ant::Asset::AssetRegistryScanResult scanResult = registry.ScanContentRoots(context);

        CHECK_FALSE(scanResult.m_bPublished);
        CHECK(scanResult.HasFatalErrors());
        REQUIRE_FALSE(scanResult.m_Diagnostics.empty());
        CHECK(
            scanResult.m_Diagnostics.front().m_SourceFile.extension() ==
            (operation == ScanOperation::InspectMetadata ? ".antmeta" : ".anttex"));
        const std::vector<Ant::Asset::AssetData> assetsAfterFailure = registry.EnumerateAssets();
        REQUIRE(assetsAfterFailure.size() == publishedAssets.size());
        for (std::size_t index = 0; index < publishedAssets.size(); ++index)
        {
            CHECK(assetsAfterFailure[index].m_Path == publishedAssets[index].m_Path);
            CHECK(assetsAfterFailure[index].m_Id == publishedAssets[index].m_Id);
        }
        REQUIRE(registry.GetDiagnostics().size() == publishedDiagnostics.size());
    }
}

#if defined(_WIN32)
TEST_CASE("AssetRegistry preserves its published snapshot when metadata cannot be opened", "[Asset][Registry][Atomic][MetadataIO]")
{
    const std::filesystem::path tempProjectRoot = CopySampleProjectToTemp();
    const std::filesystem::path projectFile = tempProjectRoot / "Sample.antproject";
    const Ant::Project::ProjectContextOpenResult projectResult =
        Ant::Project::ProjectContext::Open(projectFile);
    REQUIRE(projectResult.IsValid());

    Ant::Asset::AssetRegistry registry;
    REQUIRE(registry.ScanContentRoots(projectResult.m_Context).m_bPublished);
    const Ant::Asset::AssetPath checkerPath =
        Ant::Asset::AssetPath::Parse("asset://Game/Textures/Checker.anttex").GetValue();
    const Ant::Asset::AssetData* publishedChecker = registry.FindByPath(checkerPath);
    REQUIRE(publishedChecker != nullptr);
    const Ant::Asset::AssetId publishedId = publishedChecker->m_Id;
    REQUIRE(publishedId.IsPersistent());

    Ant::Asset::AssetRegistryScanResult failedScan;
    {
        const std::filesystem::path metadataPath =
            tempProjectRoot / "Content" / "Textures" / "Checker.antmeta";
        const ScopedWin32Handle metadataLock(CreateFileW(
            metadataPath.c_str(),
            GENERIC_READ,
            0,
            nullptr,
            OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL,
            nullptr));
        REQUIRE(metadataLock.IsValid());
        failedScan = registry.ScanContentRoots(projectResult.m_Context);
    }

    CHECK_FALSE(failedScan.m_bPublished);
    CHECK(failedScan.HasFatalErrors());
    REQUIRE_FALSE(failedScan.m_Diagnostics.empty());
    CHECK(failedScan.m_Diagnostics.front().m_Message.find("could not open metadata file") != std::string::npos);
    CHECK(registry.EnumerateAssets().size() == 4);
    const Ant::Asset::AssetData* checkerAfterFailure = registry.FindByPath(checkerPath);
    REQUIRE(checkerAfterFailure != nullptr);
    CHECK(checkerAfterFailure->m_Id == publishedId);
    CHECK(registry.FindById(publishedId) == checkerAfterFailure);

    std::error_code cleanupError;
    std::filesystem::remove_all(tempProjectRoot, cleanupError);
    CHECK_FALSE(cleanupError);
}
#endif

TEST_CASE("AssetRegistry rejects an asset source that cannot form an asset path", "[Asset][Registry][Atomic][AssetPath]")
{
    const Ant::Project::ProjectContext context = OpenSampleProject();
    Ant::Asset::AssetRegistry registry;
    REQUIRE(registry.ScanContentRoots(context).m_bPublished);
    const std::vector<Ant::Asset::AssetData> publishedAssets = registry.EnumerateAssets();

    const std::filesystem::path tempRoot =
        UniqueAssetRegistryTempPath("AntAssetRegistryTests-InvalidAssetPath");
    std::error_code cleanupError;
    std::filesystem::remove_all(tempRoot, cleanupError);
    REQUIRE_FALSE(cleanupError);
    std::filesystem::create_directories(tempRoot);
    {
        std::ofstream source(tempRoot / "Visible.anttex");
        source << "visible";
    }

    const Ant::Asset::AssetRegistryScanResult scanResult = registry.ScanContentRoots(
        "InvalidAssetPath",
        std::vector<Ant::Asset::AssetContentRoot>{
            Ant::Asset::AssetContentRoot{ .m_Name = "", .m_Path = tempRoot },
        });

    CHECK_FALSE(scanResult.m_bPublished);
    CHECK(scanResult.HasFatalErrors());
    REQUIRE_FALSE(scanResult.m_Diagnostics.empty());
    CHECK(scanResult.m_Diagnostics.front().m_SourceFile == tempRoot / "Visible.anttex");
    const std::vector<Ant::Asset::AssetData> assetsAfterFailure = registry.EnumerateAssets();
    REQUIRE(assetsAfterFailure.size() == publishedAssets.size());
    for (std::size_t index = 0; index < publishedAssets.size(); ++index)
    {
        CHECK(assetsAfterFailure[index].m_Path == publishedAssets[index].m_Path);
        CHECK(assetsAfterFailure[index].m_Id == publishedAssets[index].m_Id);
    }

    std::filesystem::remove_all(tempRoot, cleanupError);
    CHECK_FALSE(cleanupError);
}

TEST_CASE("AssetRegistry treats a regular-file content root as a non-throwing atomic failure", "[Asset][Registry][Atomic]")
{
    const Ant::Project::ProjectContext context = OpenSampleProject();
    Ant::Asset::AssetRegistry registry;
    registry.ScanContentRoots(context);
    const std::vector<Ant::Asset::AssetData> publishedAssets = registry.EnumerateAssets();

    const std::filesystem::path tempRoot =
        UniqueAssetRegistryTempPath("AntAssetRegistryTests-RegularFileRoot");
    std::error_code cleanupError;
    std::filesystem::remove_all(tempRoot, cleanupError);
    REQUIRE_FALSE(cleanupError);
    {
        std::ofstream output(tempRoot);
        output << "not a directory";
    }

    bool bThrewFilesystemError = false;
    try
    {
        const Ant::Asset::AssetRegistryScanResult scanResult = registry.ScanContentRoots(
            "BrokenProject",
            std::vector<Ant::Asset::AssetContentRoot>{
                Ant::Asset::AssetContentRoot{
                    .m_Name = "Game",
                    .m_Path = tempRoot,
                },
            });
        CHECK_FALSE(scanResult.m_bPublished);
        CHECK(scanResult.HasFatalErrors());
        REQUIRE(scanResult.m_Diagnostics.size() == 1);
        CHECK(scanResult.m_Diagnostics[0].m_SourceFile == tempRoot);
        CHECK(scanResult.m_Diagnostics[0].m_Message.find("not a directory") != std::string::npos);
    }
    catch (const std::filesystem::filesystem_error&)
    {
        bThrewFilesystemError = true;
    }

    CHECK_FALSE(bThrewFilesystemError);
    const std::vector<Ant::Asset::AssetData> assetsAfterFailure = registry.EnumerateAssets();
    REQUIRE(assetsAfterFailure.size() == publishedAssets.size());
    for (std::size_t index = 0; index < publishedAssets.size(); ++index)
    {
        CHECK(assetsAfterFailure[index].m_Path == publishedAssets[index].m_Path);
        CHECK(assetsAfterFailure[index].m_Id == publishedAssets[index].m_Id);
    }

    std::filesystem::remove(tempRoot, cleanupError);
    CHECK_FALSE(cleanupError);
}

TEST_CASE("AssetRegistry rejects a nested directory access failure before publication", "[Asset][Registry][Atomic][NestedAccess]")
{
    const std::filesystem::path tempRoot =
        UniqueAssetRegistryTempPath("AntAssetRegistryTests-NestedAccess");
    const std::filesystem::path blockedDirectory = tempRoot / "Nested";
    std::error_code cleanupError;
    std::filesystem::remove_all(tempRoot, cleanupError);
    REQUIRE_FALSE(cleanupError);
    std::filesystem::create_directories(blockedDirectory);
    {
        std::ofstream visible(tempRoot / "Visible.anttex");
        visible << "visible";
        std::ofstream hidden(blockedDirectory / "Hidden.anttex");
        hidden << "hidden";
    }

    Ant::Asset::AssetRegistry registry(
        [blockedDirectory](const std::filesystem::path& directory)
        {
            if (directory.lexically_normal() == blockedDirectory.lexically_normal())
            {
                return Ant::Asset::AssetRegistry::DirectoryAccessProbeResult{
                    .m_Error = std::make_error_code(std::errc::permission_denied),
                };
            }

            std::error_code accessError;
            const std::filesystem::directory_iterator probe(directory, accessError);
            const std::filesystem::directory_iterator end;
            return Ant::Asset::AssetRegistry::DirectoryAccessProbeResult{
                .m_Error = accessError,
                .m_bHasEntries = !accessError && probe != end,
            };
        });
    registry.ScanContentRoots(OpenSampleProject());
    const std::vector<Ant::Asset::AssetData> publishedAssets = registry.EnumerateAssets();
    REQUIRE(publishedAssets.size() == 4);

    const Ant::Asset::AssetRegistryScanResult scanResult = registry.ScanContentRoots(
        "NestedAccess",
        std::vector<Ant::Asset::AssetContentRoot>{
            Ant::Asset::AssetContentRoot{ .m_Name = "Game", .m_Path = tempRoot },
        });

    CHECK_FALSE(scanResult.m_bPublished);
    CHECK(scanResult.HasFatalErrors());
    const auto fatalDiagnostic = std::find_if(
        scanResult.m_Diagnostics.begin(),
        scanResult.m_Diagnostics.end(),
        [&blockedDirectory](const Ant::Asset::AssetDiagnostic& diagnostic)
        {
            return diagnostic.m_SourceFile == blockedDirectory &&
                diagnostic.m_Message.find("could not access content directory") != std::string::npos;
        });
    CHECK(fatalDiagnostic != scanResult.m_Diagnostics.end());
    CHECK(registry.EnumerateAssets().size() == publishedAssets.size());
    CHECK(registry.FindByPath(
        Ant::Asset::AssetPath::Parse("asset://Game/Meshes/Triangle.antmesh").GetValue()) != nullptr);
    CHECK(registry.FindByPath(
        Ant::Asset::AssetPath::Parse("asset://Game/Visible.anttex").GetValue()) == nullptr);

    std::filesystem::remove_all(tempRoot, cleanupError);
    CHECK_FALSE(cleanupError);
}

TEST_CASE("AssetRegistry rejects a nested directory skipped after a successful probe", "[Asset][Registry][Atomic][NestedAccessRace]")
{
    const std::filesystem::path tempRoot =
        UniqueAssetRegistryTempPath("AntAssetRegistryTests-NestedAccessRace");
    const std::filesystem::path unstableDirectory = tempRoot / "Unstable";
    const std::filesystem::path disappearingFile = unstableDirectory / "Disappearing.anttex";
    std::error_code cleanupError;
    std::filesystem::remove_all(tempRoot, cleanupError);
    REQUIRE_FALSE(cleanupError);
    std::filesystem::create_directories(unstableDirectory);
    {
        std::ofstream source(disappearingFile);
        source << "disappearing";
    }

    Ant::Asset::AssetRegistry registry(
        [unstableDirectory, disappearingFile](const std::filesystem::path& directory)
        {
            std::error_code accessError;
            const std::filesystem::directory_iterator probe(directory, accessError);
            const std::filesystem::directory_iterator end;
            const bool bHasEntries = !accessError && probe != end;
            if (accessError || directory.lexically_normal() != unstableDirectory.lexically_normal())
            {
                return Ant::Asset::AssetRegistry::DirectoryAccessProbeResult{
                    .m_Error = accessError,
                    .m_bHasEntries = bHasEntries,
                };
            }

            std::error_code removeError;
            std::filesystem::remove(disappearingFile, removeError);
            return Ant::Asset::AssetRegistry::DirectoryAccessProbeResult{
                .m_Error = removeError,
                .m_bHasEntries = bHasEntries,
            };
        });
    registry.ScanContentRoots(OpenSampleProject());
    REQUIRE(registry.EnumerateAssets().size() == 4);

    const Ant::Asset::AssetRegistryScanResult scanResult = registry.ScanContentRoots(
        "NestedAccessRace",
        std::vector<Ant::Asset::AssetContentRoot>{
            Ant::Asset::AssetContentRoot{ .m_Name = "Game", .m_Path = tempRoot },
        });

    CHECK_FALSE(scanResult.m_bPublished);
    CHECK(scanResult.HasFatalErrors());
    REQUIRE_FALSE(scanResult.m_Diagnostics.empty());
    CHECK(scanResult.m_Diagnostics[0].m_SourceFile == unstableDirectory);
    CHECK(scanResult.m_Diagnostics[0].m_Message.find("changed or was skipped") != std::string::npos);
    CHECK(registry.EnumerateAssets().size() == 4);

    std::filesystem::remove_all(tempRoot, cleanupError);
    CHECK_FALSE(cleanupError);
}

TEST_CASE("AssetRegistry publishes diagnostics in deterministic path order", "[Asset][Registry][Atomic]")
{
    const std::filesystem::path tempRoot =
        UniqueAssetRegistryTempPath("AntAssetRegistryTests-DiagnosticOrder");
    std::error_code cleanupError;
    std::filesystem::remove_all(tempRoot, cleanupError);
    REQUIRE_FALSE(cleanupError);
    std::filesystem::create_directories(tempRoot / "A");
    std::filesystem::create_directories(tempRoot / "B");
    {
        std::ofstream first(tempRoot / "A" / "First.anttex");
        first << "first";
        std::ofstream second(tempRoot / "B" / "Second.anttex");
        second << "second";
    }

    Ant::Asset::AssetRegistry registry;
    registry.ScanContentRoots(
        "DiagnosticOrder",
        std::vector<Ant::Asset::AssetContentRoot>{
            Ant::Asset::AssetContentRoot{ .m_Name = "B", .m_Path = tempRoot / "B" },
            Ant::Asset::AssetContentRoot{ .m_Name = "A", .m_Path = tempRoot / "A" },
        });

    const std::vector<Ant::Asset::AssetDiagnostic>& diagnostics = registry.GetDiagnostics();
    REQUIRE(diagnostics.size() == 2);
    CHECK(diagnostics[0].m_SourceFile.generic_string() < diagnostics[1].m_SourceFile.generic_string());

    std::filesystem::remove_all(tempRoot, cleanupError);
    CHECK_FALSE(cleanupError);
}

TEST_CASE("AssetRegistry duplicate path rejection ignores content root order", "[Asset][Registry][DeterministicDuplicates]")
{
    const std::filesystem::path tempRoot =
        UniqueAssetRegistryTempPath("AntAssetRegistryTests-DeterministicDuplicates");
    const std::filesystem::path rootA = tempRoot / "A";
    const std::filesystem::path rootB = tempRoot / "B";
    std::error_code cleanupError;
    std::filesystem::remove_all(tempRoot, cleanupError);
    REQUIRE_FALSE(cleanupError);
    std::filesystem::create_directories(rootA);
    std::filesystem::create_directories(rootB);
    {
        std::ofstream sourceA(rootA / "Duplicate.anttex");
        sourceA << "A";
        std::ofstream metadataA(rootA / "Duplicate.antmeta");
        metadataA <<
            R"({"FileVersion":1,"Id":"aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee","Type":"Texture"})";
        std::ofstream sourceB(rootB / "Duplicate.anttex");
        sourceB << "B";
        std::ofstream metadataB(rootB / "Duplicate.antmeta");
        metadataB <<
            R"({"FileVersion":1,"Id":"11111111-2222-3333-4444-555555555555","Type":"Texture"})";
    }

    const std::vector<Ant::Asset::AssetContentRoot> rootsAB{
        Ant::Asset::AssetContentRoot{ .m_Name = "Game", .m_Path = rootA },
        Ant::Asset::AssetContentRoot{ .m_Name = "Game", .m_Path = rootB },
    };
    const std::vector<Ant::Asset::AssetContentRoot> rootsBA{
        Ant::Asset::AssetContentRoot{ .m_Name = "Game", .m_Path = rootB },
        Ant::Asset::AssetContentRoot{ .m_Name = "Game", .m_Path = rootA },
    };

    Ant::Asset::AssetRegistry registryAB;
    Ant::Asset::AssetRegistry registryBA;
    const Ant::Asset::AssetRegistryScanResult resultAB =
        registryAB.ScanContentRoots("Duplicates", rootsAB);
    const Ant::Asset::AssetRegistryScanResult resultBA =
        registryBA.ScanContentRoots("Duplicates", rootsBA);
    CHECK_FALSE(resultAB.m_bPublished);
    CHECK_FALSE(resultBA.m_bPublished);
    CHECK(registryAB.EnumerateAssets().empty());
    CHECK(registryBA.EnumerateAssets().empty());

    REQUIRE(resultAB.m_Diagnostics.size() == 1);
    REQUIRE(resultBA.m_Diagnostics.size() == resultAB.m_Diagnostics.size());
    CHECK(resultBA.m_Diagnostics[0].m_Message == resultAB.m_Diagnostics[0].m_Message);
    CHECK(resultBA.m_Diagnostics[0].m_SourceFile.lexically_normal() ==
        resultAB.m_Diagnostics[0].m_SourceFile.lexically_normal());
    CHECK(resultAB.m_Diagnostics[0].m_Message.find("duplicate asset path") != std::string::npos);

    std::filesystem::remove_all(tempRoot, cleanupError);
    CHECK_FALSE(cleanupError);
}

TEST_CASE("AssetRegistry publishes recognized assets with recoverable metadata diagnostics", "[Asset][Registry][Recoverable]")
{
    const std::filesystem::path tempRoot =
        UniqueAssetRegistryTempPath("AntAssetRegistryTests-RecoverableMetadata");
    std::error_code cleanupError;
    std::filesystem::remove_all(tempRoot, cleanupError);
    REQUIRE_FALSE(cleanupError);
    std::filesystem::create_directories(tempRoot);

    const std::filesystem::path sourceFile = tempRoot / "Broken.anttex";
    const std::filesystem::path metadataFile = tempRoot / "Broken.antmeta";
    {
        std::ofstream source(sourceFile);
        source << "recognized source";
        std::ofstream metadata(metadataFile);
        metadata << R"({"FileVersion":1,"Id":7,"Type":"Texture"})";
    }

    Ant::Asset::AssetRegistry registry;
    const Ant::Asset::AssetRegistryScanResult scanResult = registry.ScanContentRoots(
        "RecoverableMetadata",
        std::vector<Ant::Asset::AssetContentRoot>{
            Ant::Asset::AssetContentRoot{ .m_Name = "Game", .m_Path = tempRoot },
        });

    CHECK(scanResult.m_bPublished);
    CHECK_FALSE(scanResult.HasFatalErrors());
    REQUIRE(scanResult.m_Diagnostics.size() == 1);
    CHECK(scanResult.m_Diagnostics[0].m_Severity == Ant::Asset::AssetDiagnosticSeverity::Error);
    CHECK(scanResult.m_Diagnostics[0].m_SourceFile == metadataFile);
    CHECK(scanResult.m_Diagnostics[0].m_Message.find(metadataFile.string()) != std::string::npos);

    const Ant::Asset::AssetData* asset = registry.FindByPath(
        Ant::Asset::AssetPath::Parse("asset://Game/Broken.anttex").GetValue());
    REQUIRE(asset != nullptr);
    CHECK_FALSE(asset->m_bHasPersistentMetadata);
    REQUIRE(registry.GetDiagnostics().size() == 1);
    CHECK(registry.GetDiagnostics()[0].m_SourceFile == metadataFile);

    std::filesystem::remove_all(tempRoot, cleanupError);
    CHECK_FALSE(cleanupError);
}

TEST_CASE("AssetRegistry keeps duplicate JSON keys recoverable without publishing duplicate identity", "[Asset][Registry][Recoverable]")
{
    const std::filesystem::path tempRoot =
        UniqueAssetRegistryTempPath("AntAssetRegistryTests-RecoverableDuplicateJsonKey");
    std::error_code cleanupError;
    std::filesystem::remove_all(tempRoot, cleanupError);
    REQUIRE_FALSE(cleanupError);
    std::filesystem::create_directories(tempRoot);

    const std::filesystem::path sourceFile = tempRoot / "Broken.anttex";
    const std::filesystem::path metadataFile = tempRoot / "Broken.antmeta";
    {
        std::ofstream source(sourceFile);
        source << "recognized source";
        std::ofstream metadata(metadataFile);
        metadata <<
            R"({"FileVersion":1,"Id":"aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee","Id":"11111111-2222-3333-4444-555555555555","Type":"Texture"})";
    }

    Ant::Asset::AssetRegistry registry;
    const Ant::Asset::AssetRegistryScanResult scanResult = registry.ScanContentRoots(
        "RecoverableDuplicateJsonKey",
        std::vector<Ant::Asset::AssetContentRoot>{
            Ant::Asset::AssetContentRoot{ .m_Name = "Game", .m_Path = tempRoot },
        });

    REQUIRE(scanResult.m_bPublished);
    REQUIRE(scanResult.m_Diagnostics.size() == 1);
    CHECK(scanResult.m_Diagnostics[0].m_Message.find("duplicate") != std::string::npos);
    const Ant::Asset::AssetData* asset = registry.FindByPath(
        Ant::Asset::AssetPath::Parse("asset://Game/Broken.anttex").GetValue());
    REQUIRE(asset != nullptr);
    CHECK_FALSE(asset->m_bHasPersistentMetadata);

    std::filesystem::remove_all(tempRoot, cleanupError);
    CHECK_FALSE(cleanupError);
}

TEST_CASE("AssetRegistry returns the triggering fatal diagnostic before recoverable diagnostics", "[Asset][Registry][FatalDiagnostic]")
{
    const std::filesystem::path tempRoot =
        UniqueAssetRegistryTempPath("AntAssetRegistryTests-FatalDiagnostic");
    const std::filesystem::path recoverableRoot = tempRoot / "ARecoverable";
    const std::filesystem::path missingRoot = tempRoot / "ZMissing";
    const std::filesystem::path metadataFile = recoverableRoot / "Broken.antmeta";
    std::error_code cleanupError;
    std::filesystem::remove_all(tempRoot, cleanupError);
    REQUIRE_FALSE(cleanupError);
    std::filesystem::create_directories(recoverableRoot);
    {
        std::ofstream source(recoverableRoot / "Broken.anttex");
        source << "recognized source";
        std::ofstream metadata(metadataFile);
        metadata << R"({"FileVersion":1,"Id":7,"Type":"Texture"})";
    }

    Ant::Asset::AssetRegistry registry;
    registry.ScanContentRoots(OpenSampleProject());
    REQUIRE(registry.EnumerateAssets().size() == 4);
    REQUIRE(registry.GetDiagnostics().empty());

    const Ant::Asset::AssetRegistryScanResult scanResult = registry.ScanContentRoots(
        "MixedFailure",
        std::vector<Ant::Asset::AssetContentRoot>{
            Ant::Asset::AssetContentRoot{ .m_Name = "Recoverable", .m_Path = recoverableRoot },
            Ant::Asset::AssetContentRoot{ .m_Name = "Missing", .m_Path = missingRoot },
        });

    CHECK_FALSE(scanResult.m_bPublished);
    CHECK(scanResult.HasFatalErrors());
    REQUIRE(scanResult.m_Diagnostics.size() == 2);
    CHECK(scanResult.m_Diagnostics[0].m_SourceFile == missingRoot);
    CHECK(scanResult.m_Diagnostics[0].m_Message.find("content root does not exist") != std::string::npos);
    CHECK(scanResult.m_Diagnostics[1].m_SourceFile == metadataFile);
    CHECK(scanResult.m_Diagnostics[1].m_Severity == Ant::Asset::AssetDiagnosticSeverity::Error);
    CHECK(registry.EnumerateAssets().size() == 4);
    CHECK(registry.GetDiagnostics().empty());

    std::filesystem::remove_all(tempRoot, cleanupError);
    CHECK_FALSE(cleanupError);
}
