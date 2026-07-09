#include "ProjectDescriptor.h"

#include "ProjectPaths.h"

#include <fstream>
#include <iterator>
#include <regex>
#include <set>

namespace Ant::Project
{
    namespace
    {
        ProjectDescriptorLoadResult Failure(std::string message)
        {
            return ProjectDescriptorLoadResult{
                .m_bSuccess = false,
                .m_ErrorMessage = std::move(message),
            };
        }

        bool LooksLikeJsonObject(const std::string& text)
        {
            const std::size_t first = text.find_first_not_of(" \t\r\n");
            const std::size_t last = text.find_last_not_of(" \t\r\n");
            return first != std::string::npos && text[first] == '{' && text[last] == '}';
        }

        bool ExtractInt(const std::string& text, const char* name, int& outValue)
        {
            const std::regex pattern(std::string("\"") + name + R"("\s*:\s*([0-9]+))");
            std::smatch match;
            if (!std::regex_search(text, match, pattern))
            {
                return false;
            }
            outValue = std::stoi(match[1].str());
            return true;
        }

        bool ExtractString(const std::string& text, const char* name, std::string& outValue)
        {
            const std::regex pattern(std::string("\"") + name + R"REGEX("\s*:\s*"([^"]*)")REGEX");
            std::smatch match;
            if (!std::regex_search(text, match, pattern))
            {
                return false;
            }
            outValue = match[1].str();
            return true;
        }

        std::vector<std::string> ExtractStringArray(const std::string& text, const char* name)
        {
            std::vector<std::string> values;
            const std::regex arrayPattern(std::string("\"") + name + R"("\s*:\s*\[([^\]]*)\])");
            std::smatch arrayMatch;
            if (!std::regex_search(text, arrayMatch, arrayPattern))
            {
                return values;
            }

            const std::string body = arrayMatch[1].str();
            const std::regex stringPattern(R"REGEX("([^"]*)")REGEX");
            for (std::sregex_iterator it(body.begin(), body.end(), stringPattern), end; it != end; ++it)
            {
                values.push_back((*it)[1].str());
            }
            return values;
        }

        std::vector<ProjectContentRoot> ExtractContentRoots(const std::string& text)
        {
            std::vector<ProjectContentRoot> roots;
            const std::regex rootsPattern(R"("ContentRoots"\s*:\s*\[([\s\S]*?)\]\s*(,|\}))");
            std::smatch rootsMatch;
            if (!std::regex_search(text, rootsMatch, rootsPattern))
            {
                return roots;
            }

            const std::string body = rootsMatch[1].str();
            const std::regex objectPattern(R"(\{([^}]*)\})");
            for (std::sregex_iterator it(body.begin(), body.end(), objectPattern), end; it != end; ++it)
            {
                const std::string objectText = (*it)[1].str();
                std::string name;
                std::string path;
                if (ExtractString(objectText, "Name", name) && ExtractString(objectText, "Path", path))
                {
                    roots.push_back(ProjectContentRoot{
                        .m_Name = std::move(name),
                        .m_Path = std::move(path),
                    });
                }
            }
            return roots;
        }
    }

    ProjectDescriptorLoadResult ProjectDescriptor::LoadFromFile(const std::filesystem::path& path)
    {
        std::ifstream input(path, std::ios::binary);
        if (!input)
        {
            return Failure("could not open project descriptor '" + path.string() + "'");
        }

        return LoadFromText(
            std::string{ std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>() },
            path.parent_path());
    }

    ProjectDescriptorLoadResult ProjectDescriptor::LoadFromText(
        const std::string& text,
        std::filesystem::path projectDirectory)
    {
        if (!LooksLikeJsonObject(text))
        {
            return Failure("malformed project json");
        }

        ProjectDescriptor descriptor;
        if (!ExtractInt(text, "FileVersion", descriptor.m_FileVersion))
        {
            return Failure("missing project FileVersion");
        }
        if (descriptor.m_FileVersion != 1)
        {
            return Failure("unsupported project FileVersion");
        }
        if (!ExtractString(text, "Name", descriptor.m_Name) || descriptor.m_Name.empty())
        {
            return Failure("missing project Name");
        }
        ExtractString(text, "EngineVersion", descriptor.m_EngineVersion);

        descriptor.m_ContentRoots = ExtractContentRoots(text);
        std::set<std::string> rootNames;
        for (const ProjectContentRoot& root : descriptor.m_ContentRoots)
        {
            if (root.m_Name.empty() || root.m_Path.empty())
            {
                return Failure("content roots require Name and Path");
            }
            if (!rootNames.insert(root.m_Name).second)
            {
                return Failure("duplicate content root name '" + root.m_Name + "'");
            }
            if (!projectDirectory.empty())
            {
                const std::filesystem::path candidate =
                    root.m_Path.is_absolute() ? root.m_Path : projectDirectory / root.m_Path;
                if (!IsPathInsideDirectory(candidate, projectDirectory))
                {
                    return Failure("content root '" + root.m_Name + "' escapes project directory");
                }
            }
        }

        std::string startupScene;
        if (ExtractString(text, "StartupScene", startupScene) && !startupScene.empty())
        {
            descriptor.m_StartupScene = Ant::Asset::AssetReference(startupScene);
            if (!descriptor.m_StartupScene.GetAssetPath().IsValid())
            {
                return Failure("StartupScene must be an asset:// path");
            }
        }

        descriptor.m_Modules = ExtractStringArray(text, "Modules");
        return ProjectDescriptorLoadResult{
            .m_Descriptor = std::move(descriptor),
            .m_bSuccess = true,
        };
    }
}
