#pragma once

#include "AntEditorRunMode.h"
#include "IO/NativeIoPath.h"
#include "RuntimePackage.h"
#include "Serialization/Json.h"

#include <filesystem>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#undef GetObject
#else
#include <cerrno>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace Ant::Editor
{
    namespace StageCommand
    {
        namespace fs = std::filesystem;

        struct ToolInvocation final
        {
            fs::path m_Executable;
            std::vector<fs::path::string_type> m_Arguments;
        };

#if defined(_WIN32)
        inline std::runtime_error Win32Error(std::string message, DWORD code)
        {
            return std::runtime_error(std::move(message) + ": " +
                std::system_category().message(static_cast<int>(code)));
        }

        inline HANDLE StartWin32Tool(const ToolInvocation& tool, const fs::path* log = nullptr)
        {
            const auto quote = [](std::wstring_view arg)
            {
                std::wstring quoted = L"\"";
                std::size_t slashes = 0;
                for (const wchar_t ch : arg)
                {
                    if (ch == L'\\')
                    {
                        ++slashes;
                        continue;
                    }
                    quoted.append(ch == L'"' ? slashes * 2 + 1 : slashes, L'\\');
                    quoted.push_back(ch);
                    slashes = 0;
                }
                quoted.append(slashes * 2, L'\\');
                quoted.push_back(L'"');
                return quoted;
            };

            std::wstring command = quote(tool.m_Executable.native());
            for (const auto& argument : tool.m_Arguments)
            {
                command += L' ';
                command += quote(argument);
            }
            const auto executable = Ant::Core::ToNativeIoPath(tool.m_Executable);
            STARTUPINFOW startup{};
            startup.cb = sizeof(startup);
            if (log)
            {
                SECURITY_ATTRIBUTES attributes{ sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE };
                startup.hStdOutput = CreateFileW(Ant::Core::ToNativeIoPath(*log).c_str(), GENERIC_WRITE, FILE_SHARE_READ,
                    &attributes, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
                if (startup.hStdOutput == INVALID_HANDLE_VALUE)
                {
                    throw Win32Error("could not create process log " + log->string(), GetLastError());
                }
                startup.hStdInput = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                    &attributes, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
                if (startup.hStdInput == INVALID_HANDLE_VALUE)
                {
                    const auto error = GetLastError();
                    CloseHandle(startup.hStdOutput);
                    throw Win32Error("could not prepare child process input", error);
                }
                startup.hStdError = startup.hStdOutput;
                startup.dwFlags = STARTF_USESTDHANDLES;
            }
            PROCESS_INFORMATION process{};
            const BOOL created = CreateProcessW(executable.c_str(), command.data(),
                nullptr, nullptr, TRUE, log ? CREATE_NO_WINDOW : 0, nullptr, nullptr, &startup, &process);
            const auto error = GetLastError();
            if (log)
            {
                CloseHandle(startup.hStdInput);
                CloseHandle(startup.hStdOutput);
            }
            if (!created)
            {
                throw Win32Error("could not start " + tool.m_Executable.string(), error);
            }
            CloseHandle(process.hThread);
            return process.hProcess;
        }
#endif

        inline int RunTool(const ToolInvocation& tool)
        {
#if defined(_WIN32)
            const auto process = StartWin32Tool(tool);
            const auto wait = WaitForSingleObject(process, INFINITE);
            DWORD result = 1;
            const bool completed = wait == WAIT_OBJECT_0 && GetExitCodeProcess(process, &result);
            CloseHandle(process);
            if (!completed)
            {
                throw std::runtime_error("could not wait for " + tool.m_Executable.string());
            }
            return static_cast<int>(result);
#else
            std::string command = tool.m_Executable.string();
            auto mutableArguments = tool.m_Arguments;
            std::vector<char*> argv{ command.data() };
            for (auto& argument : mutableArguments)
            {
                argv.push_back(argument.data());
            }
            argv.push_back(nullptr);
            const auto child = fork();
            if (child < 0)
            {
                throw std::runtime_error("could not start " + tool.m_Executable.string());
            }
            if (child == 0)
            {
                execv(command.c_str(), argv.data());
                _exit(127);
            }
            int status = 0;
            pid_t waited;
            do
            {
                waited = waitpid(child, &status, 0);
            }
            while (waited < 0 && errno == EINTR);
            if (waited != child || !WIFEXITED(status))
            {
                throw std::runtime_error("stage tool failed " + tool.m_Executable.string());
            }
            return WEXITSTATUS(status);
#endif
        }

        inline fs::path::string_type NativeArgument(std::string_view text)
        {
            return fs::path(text).native();
        }

        inline ToolInvocation MakeCookInvocation(
            const fs::path& project, const fs::path& stage, const std::string& scene)
        {
            const auto directory = Ant::Game::GetExecutablePath().parent_path();
#if defined(_WIN32)
            const auto cook = directory / "AntCook.exe";
#else
            const auto cook = directory / "AntCook";
#endif
            ToolInvocation invocation{ cook, {
                NativeArgument("--project=") + (project.is_absolute() ? project : fs::absolute(project)).native(),
                NativeArgument("--stage=") + stage.native(),
            } };
            if (!scene.empty())
            {
                invocation.m_Arguments.push_back(NativeArgument("--scene=" + scene));
            }
            return invocation;
        }

        inline ToolInvocation MakeRuntimeInvocation(
            const fs::path& stage, bool run, std::uint32_t frames,
            Ant::RHI::RHIBackendType rhi, bool requireValidation)
        {
            ToolInvocation invocation{ stage / Ant::Game::RuntimeExecutableFile, {} };
            if (!run)
            {
                invocation.m_Arguments.push_back(NativeArgument("--validate-only"));
            }
            else if (frames != 0)
            {
                invocation.m_Arguments.push_back(NativeArgument("--frames=" + std::to_string(frames)));
            }
            if (rhi == Ant::RHI::RHIBackendType::Null)
            {
                invocation.m_Arguments.push_back(NativeArgument("--rhi=null"));
                if (run && frames) invocation.m_Arguments.push_back(NativeArgument("--render-hidden"));
            }
            else if (rhi == Ant::RHI::RHIBackendType::D3D12)
            {
                invocation.m_Arguments.push_back(NativeArgument("--rhi=d3d12"));
            }
            if (requireValidation)
            {
                invocation.m_Arguments.push_back(NativeArgument("--rhi-validation=required"));
            }
            return invocation;
        }
    }

    inline std::optional<int> TryRunStageCommand(
        const AntEditorRunMode& mode, int argc, char** argv)
    {
        namespace fs = std::filesystem;
        using namespace StageCommand;
        std::string stage;
        std::string scene;
        std::string regionRoute, runtimeTimings, runtimeSave;
        bool waitRegions = false;
        bool run = false;
        bool requested = false;
        try
        {
            for (int index = 1; index < argc; ++index)
            {
                const std::string_view argument(argv[index]);
                if (argument == "--run-staged")
                {
                    requested = true;
                    run = true;
                }
                else if (argument.starts_with("--stage="))
                {
                    requested = true;
                    if (!stage.empty() || argument.size() == std::string_view("--stage=").size())
                    {
                        throw std::runtime_error("--stage requires one new directory");
                    }
                    stage = argument.substr(std::string_view("--stage=").size());
                }
                else if (argument.starts_with("--runtime-scene="))
                {
                    requested = true;
                    if (!scene.empty() || argument.size() == std::string_view("--runtime-scene=").size())
                    {
                        throw std::runtime_error("--runtime-scene requires one asset reference");
                    }
                    scene = argument.substr(std::string_view("--runtime-scene=").size());
                }
                else if (argument == "--wait-regions")
                {
                    requested = true;
                    if (waitRegions) throw std::runtime_error("duplicate --wait-regions");
                    waitRegions = true;
                }
                else if (argument.starts_with("--region-route=") || argument.starts_with("--runtime-timings=") ||
                    argument.starts_with("--runtime-save="))
                {
                    requested = true;
                    const auto separator = argument.find('=');
                    const auto flag = argument.substr(0, separator);
                    auto& target = flag == "--region-route" ? regionRoute : flag == "--runtime-timings" ? runtimeTimings : runtimeSave;
                    if (!target.empty() || separator + 1 == argument.size())
                        throw std::runtime_error("staged runtime option requires one file path");
                    target = argument.substr(separator + 1);
                }
            }
            if (!requested)
            {
                return std::nullopt;
            }
            if (stage.empty() || mode.m_ProjectFile.empty() || !mode.m_ErrorMessage.empty() ||
                mode.m_SceneCommands || mode.m_PlaySmokeScene ||
                (!run && (waitRegions || !regionRoute.empty() || !runtimeTimings.empty() || !runtimeSave.empty())))
            {
                throw std::runtime_error("usage: AntEditor --stage=<new-directory> [--project=<file>] "
                    "[--runtime-scene=<asset-reference>] [--run-staged] [--rhi=null|d3d12] [--max-frames N] "
                    "[--region-route=<file>] [--wait-regions] [--runtime-timings=<file>] [--runtime-save=<file>]");
            }

            const fs::path stagePath(stage);
            const auto stageRoot = (stagePath.is_absolute() ? stagePath : fs::absolute(stagePath)).lexically_normal();
            const int cookResult = RunTool(MakeCookInvocation(mode.m_ProjectFile, stageRoot, scene));
            if (cookResult != 0)
            {
                return cookResult;
            }

            auto invocation = MakeRuntimeInvocation(stageRoot, run, mode.m_MaxFrames,
                mode.m_RHIBackend, mode.m_bRequireRHIValidation);
            if (run && mode.m_bRenderHidden && mode.m_RHIBackend != Ant::RHI::RHIBackendType::Null)
                invocation.m_Arguments.push_back(NativeArgument("--render-hidden"));
            if (waitRegions) invocation.m_Arguments.push_back(NativeArgument("--wait-regions"));
            if (!regionRoute.empty()) invocation.m_Arguments.push_back(NativeArgument("--region-route=" + regionRoute));
            if (!runtimeTimings.empty()) invocation.m_Arguments.push_back(NativeArgument("--timings=" + runtimeTimings));
            if (!runtimeSave.empty()) invocation.m_Arguments.push_back(NativeArgument("--save=" + runtimeSave));
            return RunTool(invocation);
        }
        catch (const std::exception& error)
        {
            using Ant::Json::Value;
            std::cerr << "AntEditorStageResult " << Ant::Json::Write(Value::FromObject({
                { "success", Value::FromBool(false) },
                { "error", Value::FromString(error.what()) },
            }), false) << '\n';
            return 1;
        }
    }
}
