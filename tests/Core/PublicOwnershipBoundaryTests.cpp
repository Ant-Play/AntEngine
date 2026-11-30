#include <catch_amalgamated.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace
{
    bool IsHeader(const std::filesystem::path& path)
    {
        return path.extension() == ".h" || path.extension() == ".hpp";
    }

    std::string ReadTextFile(const std::filesystem::path& path)
    {
        std::ifstream input(path);
        std::ostringstream buffer;
        buffer << input.rdbuf();
        return buffer.str();
    }

    bool IsPublicPath(const std::filesystem::path& path)
    {
        const std::string text = path.generic_string();
        return text.find("/Public/") != std::string::npos;
    }

    std::string Trim(std::string text)
    {
        const std::size_t first = text.find_first_not_of(" \t");
        if (first == std::string::npos)
        {
            return {};
        }
        const std::size_t last = text.find_last_not_of(" \t");
        return text.substr(first, last - first + 1);
    }

    std::string StripBackticks(std::string text)
    {
        text.erase(
            std::remove(text.begin(), text.end(), '`'),
            text.end());
        return text;
    }

    std::vector<std::string> SplitTableRow(const std::string& line)
    {
        std::vector<std::string> cells;
        std::size_t start = 0;
        while (start < line.size())
        {
            const std::size_t separator = line.find('|', start);
            const std::size_t end = separator == std::string::npos ? line.size() : separator;
            cells.push_back(Trim(line.substr(start, end - start)));
            if (separator == std::string::npos)
            {
                break;
            }
            start = separator + 1;
        }
        return cells;
    }

    struct PublicOwnershipException final
    {
        std::string m_Path;
        std::string m_Symbol;
    };

    std::vector<PublicOwnershipException> LoadDocumentedPublicExceptions()
    {
        const std::filesystem::path root = ANT_ENGINE_SOURCE_DIR;
        const std::filesystem::path documentPath =
            root / "docs/architecture/milestone-9-core-foundation-exceptions.md";

        std::ifstream input(documentPath);
        std::vector<PublicOwnershipException> exceptions;
        bool bInPublicSection = false;
        std::string line;
        while (std::getline(input, line))
        {
            if (line == "## Public Exceptions")
            {
                bInPublicSection = true;
                continue;
            }
            if (bInPublicSection && line.rfind("## ", 0) == 0)
            {
                break;
            }
            if (!bInPublicSection || line.find('|') == std::string::npos)
            {
                continue;
            }

            const std::vector<std::string> cells = SplitTableRow(line);
            if (cells.size() >= 4 && cells[1] != "Path" && cells[1] != "---")
            {
                exceptions.push_back(PublicOwnershipException{
                    .m_Path = StripBackticks(cells[1]),
                    .m_Symbol = StripBackticks(cells[2]),
                });
            }
        }

        return exceptions;
    }

    bool IsDocumentedException(const std::string& normalizedPath, std::string_view token)
    {
        static const std::vector<PublicOwnershipException> s_Exceptions =
            LoadDocumentedPublicExceptions();
        for (const PublicOwnershipException& exception : s_Exceptions)
        {
            if (!exception.m_Path.empty() &&
                normalizedPath.find(exception.m_Path) != std::string::npos &&
                exception.m_Symbol.find(token) != std::string::npos)
            {
                return true;
            }
        }

        return false;
    }

    bool ContainsForbiddenSceneCMakeTarget(std::string_view source)
    {
        const auto isTargetTokenCharacter = [](char character)
        {
            return (character >= 'a' && character <= 'z') ||
                   (character >= 'A' && character <= 'Z') ||
                   (character >= '0' && character <= '9') ||
                   character == '_' || character == ':' || character == '.' ||
                   character == '+' || character == '-';
        };

        for (const std::string_view target : { "Ant::Scene", "AntScene" })
        {
            std::size_t position = 0;
            while ((position = source.find(target, position)) != std::string_view::npos)
            {
                const std::size_t afterTarget = position + target.size();
                const bool bHasTokenBefore =
                    position > 0 && isTargetTokenCharacter(source[position - 1]);
                const bool bHasTokenAfter =
                    afterTarget < source.size() && isTargetTokenCharacter(source[afterTarget]);
                if (!bHasTokenBefore && !bHasTokenAfter)
                {
                    return true;
                }
                position = afterTarget;
            }
        }

        return false;
    }
}

TEST_CASE("Log public header depends on shared formatting, not assertions", "[Core][Ownership]")
{
    const std::filesystem::path root = ANT_ENGINE_SOURCE_DIR;
    const std::string logHeader =
        ReadTextFile(root / "engine/Runtime/Core/Public/Logging/Log.h");

    CHECK(logHeader.find("#include \"Misc/Assert.h\"") == std::string::npos);
    CHECK(logHeader.find("#include \"Misc/Format.h\"") != std::string::npos);
}

TEST_CASE("Runtime public headers do not expose STL smart pointer ownership", "[Core][Ownership]")
{
    const std::filesystem::path root = ANT_ENGINE_SOURCE_DIR;
    std::vector<std::string> hits;

    for (const std::filesystem::path base : {
             root / "engine/Runtime",
             root / "engine/Editor/AntEditor",
         })
    {
        for (const std::filesystem::directory_entry& entry :
             std::filesystem::recursive_directory_iterator(base))
        {
            if (!entry.is_regular_file() || !IsHeader(entry.path()) || !IsPublicPath(entry.path()))
            {
                continue;
            }

            std::ifstream input(entry.path());
            std::ostringstream buffer;
            buffer << input.rdbuf();
            const std::string source = buffer.str();
            const std::string normalized = entry.path().generic_string();

            for (const std::string_view token :
                 {"std::unique_ptr",
                  "std::shared_ptr",
                  "std::weak_ptr",
                  "std::make_unique",
                  "std::make_shared"})
            {
                if (source.find(token) != std::string::npos &&
                    !IsDocumentedException(normalized, token))
                {
                    hits.push_back(normalized + " contains " + std::string(token));
                }
            }
        }
    }

    CHECK(hits.empty());
}

TEST_CASE(
    "SceneObjectId has one Core-owned public header and legacy DTOs name their header",
    "[Core][Ownership][SceneObjectId]")
{
    const std::filesystem::path root = ANT_ENGINE_SOURCE_DIR;
    std::vector<std::filesystem::path> sceneObjectIdHeaders;

    for (const std::filesystem::directory_entry& entry :
         std::filesystem::recursive_directory_iterator(root / "engine"))
    {
        if (entry.is_regular_file() && IsPublicPath(entry.path()) &&
            entry.path().filename() == "SceneObjectId.h")
        {
            sceneObjectIdHeaders.push_back(entry.path().lexically_normal());
        }
    }

    REQUIRE(sceneObjectIdHeaders.size() == 1);
    CHECK(sceneObjectIdHeaders.front() ==
          (root / "engine/Runtime/Core/Public/Identifiers/SceneObjectId.h").lexically_normal());

    const std::filesystem::path serializationPublicDir = ANT_SERIALIZATION_PUBLIC_DIR;
    const std::string sceneDocument = ReadTextFile(serializationPublicDir / "SceneDocument.h");
    CHECK(sceneDocument.find("#include \"Identifiers/SceneObjectId.h\"") != std::string::npos);
    CHECK(sceneDocument.find("LegacySceneObjectId") == std::string::npos);
    for (const std::string_view legacyDtoHeader : {
             "LegacySceneDocument.h",
             "SerializationDiagnostics.h",
             "SerializationResult.h",
         })
    {
        const std::string source = ReadTextFile(serializationPublicDir / legacyDtoHeader);
        INFO(std::string(legacyDtoHeader) + " must include LegacySceneObjectId.h");
        CHECK(source.find("#include \"LegacySceneObjectId.h\"") != std::string::npos);
        CHECK(source.find("#include \"SceneObjectId.h\"") == std::string::npos);
    }
}

TEST_CASE(
    "CMake Scene dependency detector recognizes exact alias and direct target tokens",
    "[Core][Ownership][SceneBoundary][Detector]")
{
    CHECK(ContainsForbiddenSceneCMakeTarget(
        "target_link_libraries(AntCore PRIVATE Ant::Scene)"));
    CHECK(ContainsForbiddenSceneCMakeTarget(
        "target_link_libraries(AntReflection PRIVATE AntScene)"));
    CHECK_FALSE(ContainsForbiddenSceneCMakeTarget(
        "add_executable(AntSceneTests SceneTests.cpp)"));
    CHECK_FALSE(ContainsForbiddenSceneCMakeTarget(
        "target_link_libraries(AntCore PRIVATE AntSceneTools)"));
    CHECK_FALSE(ContainsForbiddenSceneCMakeTarget(
        "target_link_libraries(AntCore PRIVATE MyAntScene)"));
}

TEST_CASE(
    "Core and Reflection public boundaries do not depend on the Scene module",
    "[Core][Ownership][SceneBoundary]")
{
    for (const std::filesystem::path moduleCmakePath : {
             std::filesystem::path(ANT_CORE_CMAKE_PATH),
             std::filesystem::path(ANT_REFLECTION_CMAKE_PATH),
         })
    {
        const std::string source = ReadTextFile(moduleCmakePath);
        INFO(moduleCmakePath.string() + " must not link Ant::Scene or AntScene");
        CHECK_FALSE(ContainsForbiddenSceneCMakeTarget(source));
    }

    const std::filesystem::path root = ANT_ENGINE_SOURCE_DIR;
    std::unordered_set<std::string> scenePublicHeaderNames;
    for (const std::filesystem::directory_entry& entry :
         std::filesystem::recursive_directory_iterator(
             root / "engine/Runtime/Scene/Public"))
    {
        if (entry.is_regular_file() && IsHeader(entry.path()))
        {
            scenePublicHeaderNames.insert(entry.path().filename().string());
        }
    }

    std::vector<std::string> forbiddenSceneIncludes;
    for (const std::filesystem::path publicRoot : {
             std::filesystem::path(ANT_CORE_PUBLIC_DIR),
             std::filesystem::path(ANT_REFLECTION_PUBLIC_DIR),
         })
    {
        for (const std::filesystem::directory_entry& entry :
             std::filesystem::recursive_directory_iterator(publicRoot))
        {
            if (!entry.is_regular_file() || !IsHeader(entry.path()))
            {
                continue;
            }

            const std::string source = ReadTextFile(entry.path());
            std::istringstream sourceLines(source);
            std::string sourceLine;
            while (std::getline(sourceLines, sourceLine))
            {
                const std::size_t includePosition = sourceLine.find("#include");
                if (includePosition == std::string::npos)
                {
                    continue;
                }

                for (const std::string& sceneHeaderName : scenePublicHeaderNames)
                {
                    if (sourceLine.find(sceneHeaderName, includePosition) != std::string::npos)
                    {
                        forbiddenSceneIncludes.push_back(
                            entry.path().string() + " includes " + sceneHeaderName);
                    }
                }
            }
        }
    }

    for (const std::string& forbiddenInclude : forbiddenSceneIncludes)
    {
        INFO(forbiddenInclude);
    }
    CHECK(forbiddenSceneIncludes.empty());
}
