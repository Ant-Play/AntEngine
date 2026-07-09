#include "Logging/LogCommand.h"

#include "Logging/LogFormatter.h"
#include "Logging/LogRegistry.h"

#include <algorithm>
#include <cctype>
#include <format>
#include <sstream>
#include <string>
#include <vector>

namespace Ant::Core
{
    namespace
    {
        std::string Trim(std::string_view text)
        {
            const std::size_t first = text.find_first_not_of(" \t\r\n");
            if (first == std::string_view::npos)
            {
                return {};
            }

            const std::size_t last = text.find_last_not_of(" \t\r\n");
            return std::string(text.substr(first, last - first + 1));
        }

        std::string ToLower(std::string_view text)
        {
            std::string lowered(text);
            std::transform(
                lowered.begin(),
                lowered.end(),
                lowered.begin(),
                [](unsigned char value)
                {
                    return static_cast<char>(std::tolower(value));
                });
            return lowered;
        }

        std::vector<std::string> Tokenize(std::string_view command)
        {
            std::istringstream input{std::string(command)};
            std::vector<std::string> tokens;
            std::string token;
            while (input >> token)
            {
                tokens.push_back(std::move(token));
            }
            return tokens;
        }

        bool ParseVerbosity(std::string_view token, LogVerbosity& outVerbosity)
        {
            const std::string lowered = ToLower(token);
            if (lowered == "fatal")
            {
                outVerbosity = LogVerbosity::Fatal;
                return true;
            }
            if (lowered == "error")
            {
                outVerbosity = LogVerbosity::Error;
                return true;
            }
            if (lowered == "warning")
            {
                outVerbosity = LogVerbosity::Warning;
                return true;
            }
            if (lowered == "display")
            {
                outVerbosity = LogVerbosity::Display;
                return true;
            }
            if (lowered == "log")
            {
                outVerbosity = LogVerbosity::Log;
                return true;
            }
            if (lowered == "verbose")
            {
                outVerbosity = LogVerbosity::Verbose;
                return true;
            }
            if (lowered == "veryverbose")
            {
                outVerbosity = LogVerbosity::VeryVerbose;
                return true;
            }

            return false;
        }

        bool CategoryExists(std::string_view categoryName)
        {
            const std::vector<LogCategorySnapshot> snapshots =
                LogRegistry::Get().GetCategorySnapshots();
            return std::any_of(
                snapshots.begin(),
                snapshots.end(),
                [categoryName](const LogCategorySnapshot& snapshot)
                {
                    return snapshot.m_Name == categoryName;
                });
        }

        void AppendCategoryLines(
            LogCommandOutput& output,
            std::string_view substring)
        {
            const std::vector<LogCategorySnapshot> snapshots =
                LogRegistry::Get().GetCategorySnapshots();
            for (const LogCategorySnapshot& snapshot : snapshots)
            {
                if (!substring.empty() &&
                    snapshot.m_Name.find(substring) == std::string::npos)
                {
                    continue;
                }

                output.m_Lines.push_back(std::format(
                    "{} current={} default={} compile={}{}{}",
                    snapshot.m_Name,
                    ToString(snapshot.m_CurrentVerbosity),
                    ToString(snapshot.m_DefaultVerbosity),
                    ToString(snapshot.m_CompileTimeVerbosity),
                    snapshot.m_bHasRuntimeOverride ? " override" : "",
                    snapshot.m_bBreakOnLog ? " break" : ""));
            }
        }

        Ant::Result<LogCommandOutput, std::string> ApplyCategoryCommand(
            std::string_view categoryName,
            std::string_view action)
        {
            LogCommandOutput output;
            const std::string loweredAction = ToLower(action);
            if (!CategoryExists(categoryName))
            {
                return Ant::Failure<LogCommandOutput, std::string>(
                    std::format("Unknown log category: {}", categoryName));
            }

            if (loweredAction == "default" || loweredAction == "on")
            {
                (void)LogRegistry::Get().ResetCategoryVerbosity(categoryName);
                output.m_Lines.push_back(std::format("{} reset", categoryName));
                return Ant::Success<LogCommandOutput, std::string>(std::move(output));
            }

            if (loweredAction == "off")
            {
                (void)LogRegistry::Get().SetCategoryVerbosity(
                    categoryName,
                    LogVerbosity::Fatal);
                output.m_Lines.push_back(std::format("{} off", categoryName));
                return Ant::Success<LogCommandOutput, std::string>(std::move(output));
            }

            if (loweredAction == "break")
            {
                (void)LogRegistry::Get().SetBreakOnLog(categoryName, true);
                output.m_Lines.push_back(std::format("{} break", categoryName));
                return Ant::Success<LogCommandOutput, std::string>(std::move(output));
            }

            if (loweredAction == "nobreak")
            {
                (void)LogRegistry::Get().SetBreakOnLog(categoryName, false);
                output.m_Lines.push_back(std::format("{} nobreak", categoryName));
                return Ant::Success<LogCommandOutput, std::string>(std::move(output));
            }

            LogVerbosity verbosity = LogVerbosity::Log;
            if (!ParseVerbosity(action, verbosity))
            {
                return Ant::Failure<LogCommandOutput, std::string>(
                    std::format("Unknown verbosity: {}", action));
            }

            (void)LogRegistry::Get().SetCategoryVerbosity(categoryName, verbosity);
            output.m_Lines.push_back(std::format("{} {}", categoryName, ToString(verbosity)));
            return Ant::Success<LogCommandOutput, std::string>(std::move(output));
        }
    }

    Ant::Result<LogCommandOutput, std::string> ApplyLogCommand(std::string_view command)
    {
        const std::vector<std::string> tokens = Tokenize(Trim(command));
        LogCommandOutput output;
        if (tokens.empty())
        {
            return Ant::Success<LogCommandOutput, std::string>(std::move(output));
        }

        const std::string commandName = ToLower(tokens[0]);
        if (commandName == "list")
        {
            AppendCategoryLines(output, tokens.size() >= 2 ? tokens[1] : std::string_view{});
            return Ant::Success<LogCommandOutput, std::string>(std::move(output));
        }

        if (commandName == "reset")
        {
            LogRegistry::Get().ResetAllCategoryVerbosity();
            LogRegistry::Get().ClearGlobalVerbosityOverride();
            output.m_Lines.push_back("Log verbosity reset");
            return Ant::Success<LogCommandOutput, std::string>(std::move(output));
        }

        if (commandName == "global")
        {
            if (tokens.size() < 2)
            {
                return Ant::Failure<LogCommandOutput, std::string>(
                    "global requires a verbosity");
            }

            LogVerbosity verbosity = LogVerbosity::Log;
            if (!ParseVerbosity(tokens[1], verbosity))
            {
                return Ant::Failure<LogCommandOutput, std::string>(
                    std::format("Unknown verbosity: {}", tokens[1]));
            }

            LogRegistry::Get().SetGlobalVerbosityOverride(verbosity);
            output.m_Lines.push_back(std::format("global {}", ToString(verbosity)));
            return Ant::Success<LogCommandOutput, std::string>(std::move(output));
        }

        if (tokens.size() < 2)
        {
            return Ant::Failure<LogCommandOutput, std::string>(
                std::format("Missing log command action for {}", tokens[0]));
        }

        return ApplyCategoryCommand(tokens[0], tokens[1]);
    }

    Ant::Result<LogCommandOutput, std::string> ApplyLogCommandList(
        std::string_view commandList)
    {
        LogCommandOutput combinedOutput;
        std::size_t start = 0;
        while (start <= commandList.size())
        {
            const std::size_t separator = commandList.find_first_of(",;", start);
            const std::size_t end =
                separator == std::string_view::npos ? commandList.size() : separator;
            const std::string command = Trim(commandList.substr(start, end - start));

            if (!command.empty())
            {
                Ant::Result<LogCommandOutput, std::string> result = ApplyLogCommand(command);
                if (!result)
                {
                    return Ant::Failure<LogCommandOutput, std::string>(result.GetError());
                }

                combinedOutput.m_Lines.insert(
                    combinedOutput.m_Lines.end(),
                    std::make_move_iterator(result.GetValue().m_Lines.begin()),
                    std::make_move_iterator(result.GetValue().m_Lines.end()));
            }

            if (separator == std::string_view::npos)
            {
                break;
            }
            start = separator + 1;
        }

        return Ant::Success<LogCommandOutput, std::string>(std::move(combinedOutput));
    }
}
