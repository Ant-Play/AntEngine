#include "AntEditorMaterialInstanceCommands.h"

#include "EditorContext.h"
#include "Serialization/Json.h"

#include <filesystem>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string_view>

namespace Ant::Editor
{
    int RunMaterialInstanceCommand(int argc, char** argv)
    {
        using Ant::Json::Value;
        try
        {
            std::map<std::string_view, std::string_view> arguments;
            bool clear = false;
            for (int i = 2; i < argc; ++i)
            {
                const std::string_view argument = argv[i];
                if (argument == "--clear" && !clear)
                {
                    clear = true;
                    continue;
                }
                const auto separator = argument.find('=');
                const auto name = argument.substr(0, separator);
                if (separator == std::string_view::npos ||
                    (name != "--project" && name != "--asset" && name != "--name" &&
                        name != "--value" && name != "--expected-fingerprint") ||
                    !arguments.emplace(name, argument.substr(separator + 1)).second)
                    throw std::invalid_argument("invalid material instance argument " + std::string(argument));
            }
            if (!arguments.contains("--project") || !arguments.contains("--asset") ||
                !arguments.contains("--name") || clear == arguments.contains("--value"))
                throw std::invalid_argument("use --material-instance --project=<path> --asset=<reference> "
                    "--name=<override> with --value=<material literal> or --clear");
            const auto projectPath = arguments.at("--project");
            const auto ref = Ant::Asset::AssetReference::Parse(arguments.at("--asset"));
            if (!ref || !ref.GetValue().IsValid())
                throw std::invalid_argument("invalid material instance reference");
            EditorContext context;
            const auto project = context.OpenProject(std::filesystem::path(std::u8string(
                reinterpret_cast<const char8_t*>(projectPath.data()), projectPath.size())));
            if (!project.IsValid())
                throw std::runtime_error(project.GetErrorMessage());
            const auto result = context.EditMaterialInstance(ref.GetValue(), arguments.at("--name"),
                clear ? std::nullopt : std::optional(arguments.at("--value")), arguments["--expected-fingerprint"]);
            if (!result)
                throw std::runtime_error(result.GetError());
            std::cout << "AntMaterialInstanceResult " << Ant::Json::Write(Value::FromObject({
                {"ok", Value::FromBool(true)}, {"fingerprint", Value::FromString(result.GetValue())},
                {"property", Value::FromString(std::string(arguments.at("--name")))},
                {"inherit", Value::FromBool(clear)}}), false) << '\n';
            return 0;
        }
        catch (const std::exception& error)
        {
            std::cerr << "AntMaterialInstanceResult " << Ant::Json::Write(Value::FromObject({
                {"ok", Value::FromBool(false)}, {"error", Value::FromString(error.what())}}), false) << '\n';
            return 1;
        }
    }
}
