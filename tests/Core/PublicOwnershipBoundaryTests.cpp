#include <catch_amalgamated.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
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
