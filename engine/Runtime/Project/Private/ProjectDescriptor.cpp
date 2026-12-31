#include "ProjectDescriptor.h"

#include "ProjectPaths.h"
#include "Serialization/Json.h"

#include <fstream>
#include <iterator>
#include <set>
#include <string_view>
#include <utility>

namespace Ant::Project
{
    namespace
    {
        constexpr std::string_view DefaultSourceName = "<project descriptor>";

        ProjectDescriptorLoadResult Failure(
            std::string_view sourceName,
            std::string_view path,
            std::string message)
        {
            return ProjectDescriptorLoadResult{
                .m_bSuccess = false,
                .m_ErrorMessage = std::string(sourceName) + " " + std::string(path) + ": " + std::move(message),
            };
        }

        ProjectDescriptorLoadResult ParseFailure(const Ant::Json::ParseError& error)
        {
            const std::string_view sourceName =
                error.m_SourceName.empty() ? DefaultSourceName : std::string_view(error.m_SourceName);
            return ProjectDescriptorLoadResult{
                .m_bSuccess = false,
                .m_ErrorMessage = std::string(sourceName) + ":" + std::to_string(error.m_Line) + ":" +
                    std::to_string(error.m_Column) + " " + error.m_Path + ": " + error.m_Message,
            };
        }

        const Ant::Json::Value* FindField(
            const Ant::Json::Value::Object& object,
            std::string_view name)
        {
            const auto it = object.find(name);
            return it != object.end() ? &it->second : nullptr;
        }

        ProjectDescriptorLoadResult LoadFromTextInternal(
            const std::string& text,
            std::filesystem::path projectDirectory,
            std::string sourceName)
        {
            if (sourceName.empty())
            {
                sourceName = DefaultSourceName;
            }

            const Ant::Json::ParseResult parsed = Ant::Json::Parse(text, sourceName);
            if (!parsed.HasValue())
            {
                return ParseFailure(parsed.GetError());
            }
            if (parsed.GetValue().GetType() != Ant::Json::ValueType::Object)
            {
                return Failure(sourceName, "$", "project descriptor must be an object");
            }

            const Ant::Json::Value::Object& object = parsed.GetValue().GetObject();
            ProjectDescriptor descriptor;

            const Ant::Json::Value* fileVersion = FindField(object, "FileVersion");
            if (fileVersion == nullptr)
            {
                return Failure(sourceName, "$.FileVersion", "required field is missing");
            }
            auto fileVersionValue = fileVersion->ReadInt();
            if (!fileVersionValue.HasValue())
            {
                return Failure(sourceName, "$.FileVersion", std::move(fileVersionValue.GetError()));
            }
            descriptor.m_FileVersion = fileVersionValue.GetValue();
            if (descriptor.m_FileVersion != 1)
            {
                return Failure(sourceName, "$.FileVersion", "unsupported project FileVersion");
            }

            const Ant::Json::Value* name = FindField(object, "Name");
            if (name == nullptr)
            {
                return Failure(sourceName, "$.Name", "required field is missing");
            }
            if (name->GetType() != Ant::Json::ValueType::String)
            {
                return Failure(sourceName, "$.Name", "expected string");
            }
            descriptor.m_Name = name->GetString();
            if (descriptor.m_Name.empty())
            {
                return Failure(sourceName, "$.Name", "required string must not be empty");
            }

            if (const Ant::Json::Value* engineVersion = FindField(object, "EngineVersion"))
            {
                if (engineVersion->GetType() != Ant::Json::ValueType::String)
                {
                    return Failure(sourceName, "$.EngineVersion", "expected string");
                }
                descriptor.m_EngineVersion = engineVersion->GetString();
            }

            std::set<std::string> rootNames;
            if (const Ant::Json::Value* contentRoots = FindField(object, "ContentRoots"))
            {
                if (contentRoots->GetType() != Ant::Json::ValueType::Array)
                {
                    return Failure(sourceName, "$.ContentRoots", "expected array");
                }

                const Ant::Json::Value::Array& roots = contentRoots->GetArray();
                descriptor.m_ContentRoots.reserve(roots.size());
                for (std::size_t index = 0; index < roots.size(); ++index)
                {
                    const std::string rootPath = "$.ContentRoots[" + std::to_string(index) + "]";
                    if (roots[index].GetType() != Ant::Json::ValueType::Object)
                    {
                        return Failure(sourceName, rootPath, "expected object");
                    }

                    const Ant::Json::Value::Object& rootObject = roots[index].GetObject();
                    const Ant::Json::Value* rootName = FindField(rootObject, "Name");
                    if (rootName == nullptr)
                    {
                        return Failure(sourceName, rootPath + ".Name", "required field is missing");
                    }
                    if (rootName->GetType() != Ant::Json::ValueType::String)
                    {
                        return Failure(sourceName, rootPath + ".Name", "expected string");
                    }

                    const Ant::Json::Value* path = FindField(rootObject, "Path");
                    if (path == nullptr)
                    {
                        return Failure(sourceName, rootPath + ".Path", "required field is missing");
                    }
                    if (path->GetType() != Ant::Json::ValueType::String)
                    {
                        return Failure(sourceName, rootPath + ".Path", "expected string");
                    }

                    ProjectContentRoot root{
                        .m_Name = rootName->GetString(),
                        .m_Path = path->GetString(),
                    };
                    if (root.m_Name.empty())
                    {
                        return Failure(sourceName, rootPath + ".Name", "required string must not be empty");
                    }
                    if (root.m_Path.empty())
                    {
                        return Failure(sourceName, rootPath + ".Path", "required string must not be empty");
                    }
                    if (!rootNames.insert(root.m_Name).second)
                    {
                        return Failure(sourceName, rootPath + ".Name", "duplicate content root name '" + root.m_Name + "'");
                    }
                    if (!projectDirectory.empty())
                    {
                        const std::filesystem::path candidate =
                            root.m_Path.is_absolute() ? root.m_Path : projectDirectory / root.m_Path;
                        if (!IsPathInsideDirectory(candidate, projectDirectory))
                        {
                            return Failure(
                                sourceName,
                                rootPath + ".Path",
                                "content root '" + root.m_Name + "' escapes project directory");
                        }
                    }
                    descriptor.m_ContentRoots.push_back(std::move(root));
                }
            }

            if (const Ant::Json::Value* startupScene = FindField(object, "StartupScene"))
            {
                if (startupScene->GetType() != Ant::Json::ValueType::String)
                {
                    return Failure(sourceName, "$.StartupScene", "expected string");
                }
                if (!startupScene->GetString().empty())
                {
                    descriptor.m_StartupScene = Ant::Asset::AssetReference(startupScene->GetString());
                    if (!descriptor.m_StartupScene.GetAssetPath().IsValid())
                    {
                        return Failure(sourceName, "$.StartupScene", "must be an asset:// path");
                    }
                }
            }

            if (const Ant::Json::Value* modules = FindField(object, "Modules"))
            {
                if (modules->GetType() != Ant::Json::ValueType::Array)
                {
                    return Failure(sourceName, "$.Modules", "expected array");
                }
                const Ant::Json::Value::Array& moduleValues = modules->GetArray();
                descriptor.m_Modules.reserve(moduleValues.size());
                for (std::size_t index = 0; index < moduleValues.size(); ++index)
                {
                    const std::string modulePath = "$.Modules[" + std::to_string(index) + "]";
                    if (moduleValues[index].GetType() != Ant::Json::ValueType::String)
                    {
                        return Failure(sourceName, modulePath, "expected string");
                    }
                    descriptor.m_Modules.push_back(moduleValues[index].GetString());
                }
            }

            return ProjectDescriptorLoadResult{
                .m_Descriptor = std::move(descriptor),
                .m_bSuccess = true,
            };
        }
    }

    ProjectDescriptorLoadResult ProjectDescriptor::LoadFromFile(const std::filesystem::path& path)
    {
        const auto utf8 = path.u8string();
        const std::string source(utf8.begin(),utf8.end());
        std::ifstream input(path, std::ios::binary);
        if (!input)
        {
            return Failure(source, "$", "could not open project descriptor");
        }

        const auto resolved = NormalizeProjectPath(path);
        if (resolved.empty())
        {
            return Failure(source, "$", "could not resolve project descriptor path");
        }
        std::string data{std::istreambuf_iterator<char>(input),std::istreambuf_iterator<char>()};
        if (input.bad()) return Failure(source, "$", "could not read project descriptor");
        auto result = LoadFromTextInternal(data, resolved.parent_path(), source);
        if (result.IsValid()) result.m_FileContent = std::move(data);
        return result;
    }

    ProjectDescriptorLoadResult ProjectDescriptor::LoadFromText(
        const std::string& text,
        std::filesystem::path projectDirectory)
    {
        return LoadFromTextInternal(text, std::move(projectDirectory), std::string(DefaultSourceName));
    }
}
