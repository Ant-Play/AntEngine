#include "AntEditorListener.h"
#include "AntEditorMaterialInstanceCommands.h"
#include "AntEditorRunMode.h"
#include "AntEditorSceneCommands.h"
#include "AntEditorStageCommands.h"
#include "EngineLoop.h"
#include "EditorContext.h"
#include "Logging/Log.h"
#include "Logging/LogCommand.h"
#include "Memory/Memory.h"
#include "Misc/Assert.h"
#include "Misc/DiagnosticsReport.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#if defined(_WIN32)
#include "D3D12RHI.h"
#endif
#include "NullRHI.h"

namespace
{
    std::atomic_uint64_t g_DiagnosticsReportSequence{1};

    std::string_view GetDiagnosticsReportFileStem(
        Ant::Core::DiagnosticsReportKind kind) noexcept
    {
        switch (kind)
        {
        case Ant::Core::DiagnosticsReportKind::Ensure:
            return "ensure";
        case Ant::Core::DiagnosticsReportKind::Fatal:
            return "fatal";
        }

        return "diagnostic";
    }

    std::filesystem::path MakeDiagnosticsReportPath(
        const Ant::Core::DiagnosticsReport& report)
    {
        constexpr const char* DiagnosticsReportDirectory = "Saved/Diagnostics";
        const std::uint64_t sequence =
            g_DiagnosticsReportSequence.fetch_add(1, std::memory_order_relaxed);
        const auto timestamp =
            std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::system_clock::now().time_since_epoch())
                .count();
        const std::string fileName =
            std::to_string(timestamp) +
            "-" +
            std::string(GetDiagnosticsReportFileStem(report.m_Kind)) +
            "-" +
            std::to_string(sequence) +
            ".txt";
        return std::filesystem::path(DiagnosticsReportDirectory) / fileName;
    }

    void WriteAntEditorDiagnosticsReport(const Ant::Core::DiagnosticsReport& report)
    {
        const std::filesystem::path reportPath = MakeDiagnosticsReportPath(report);
        if (!Ant::Core::WriteDiagnosticsReport(report, reportPath))
        {
            std::cerr << "[Error][LogAntEditor] Failed to write diagnostics report: "
                      << reportPath.string() << '\n';
        }
    }
}

static int RunEditor(int argc, char** argv)
{
    try
    {
        if (argc == 2 && std::string_view(argv[1]) == "--scene-command-schema")
            return Ant::Editor::PrintSceneCommandSchema();
        const std::string_view first = argc > 1 ? std::string_view(argv[1]) : std::string_view{};
        if (first == "--material-instance")
            return Ant::Editor::RunMaterialInstanceCommand(argc, argv);
        if (first == "--new-project" || first.starts_with("--new-project="))
        {
            const bool inlineValue = first.starts_with("--new-project=");
            const std::string_view filename = inlineValue ? first.substr(std::string_view("--new-project=").size())
                : argc == 3 ? std::string_view(argv[2]) : std::string_view{};
            if (filename.empty() || argc != (inlineValue ? 2 : 3))
            {
                std::cerr << "Usage: AntEditor --new-project <directory/Name.antproject>\n";
                return 1;
            }
            Ant::Editor::EditorContext context;
            const std::filesystem::path path(std::u8string(
                reinterpret_cast<const char8_t*>(filename.data()), filename.size()));
            const auto result = context.CreateProject(path);
            if (!result)
            {
                std::cerr << result.GetError() << '\n';
                return 1;
            }
            const auto created = context.GetProjectContext().GetProjectFile().u8string();
            std::cout << "Created " << std::string(created.begin(), created.end()) << '\n';
            return 0;
        }
        const Ant::Editor::AntEditorRunMode runMode = Ant::Editor::ResolveAntEditorRunMode(argc, argv);
        if (Ant::Editor::HasArgument(argc, argv, "--smoke-play-viewport"))
            return Ant::Editor::RunViewportPlaySmoke(runMode);
        if (const auto result = Ant::Editor::TryRunStageCommand(runMode, argc, argv))
        {
            return *result;
        }
        if (runMode.m_SceneCommands)
        {
            return Ant::Editor::RunSceneCommands(runMode);
        }
#if defined(_WIN32)
        Ant::D3D12::RegisterD3D12Backend();
#endif
        Ant::NullRHI::RegisterNullBackend();
        Ant::Core::Debug::SetDiagnosticsReportHandler(WriteAntEditorDiagnosticsReport);

        if (!runMode.m_ErrorMessage.empty())
        {
            ANT_LOG(LogAntEditor, Error, "Invalid run mode: {}", runMode.m_ErrorMessage);
            return 1;
        }
        if (!runMode.m_LogCommands.empty())
        {
            const Ant::Result<Ant::Core::LogCommandOutput, std::string> logCommandResult =
                Ant::Core::ApplyLogCommandList(runMode.m_LogCommands);
            if (!logCommandResult)
            {
                ANT_LOG(LogAntEditor, Error, "Invalid --log-cmds: {}", logCommandResult.GetError());
                return 1;
            }
        }

        int result = 0;
        {
            Ant::Editor::AntEditorListener listener(runMode);

            Ant::Application::EngineLoopDesc desc;
            desc.m_MainWindowDesc.m_Title = "AntEditor";
            desc.m_MainWindowDesc.m_bShowImmediately = !runMode.m_bRenderHidden;
            desc.m_MainWindowDesc.m_bAcceptsInput = !runMode.m_bRenderHidden;
            desc.m_MainWindowDesc.m_Width = 1280;
            desc.m_MainWindowDesc.m_Height = 720;
            desc.m_Listener = &listener;
            desc.m_MaxFrames = runMode.m_MaxFrames;

            Ant::Application::EngineLoop engineLoop;
            result = engineLoop.Run(desc);
            if (result == 0 && !listener.GetFinalStatus())
            {
                result = static_cast<int>(
                    Ant::Application::EngineExitCode::ListenerTickFailed);
            }
        }

        Ant::Memory::DumpMemorySummaryToLog("Shutdown memory summary");
        Ant::Core::Logger::Get().Flush();
        return result;
    }
    catch (const std::exception& exception)
    {
        std::cerr << "[Error][LogAntEditor] Unhandled exception: " << exception.what() << '\n';
        return 1;
    }
}

#if defined(_WIN32)
int wmain(int argc, wchar_t** argv)
{
    std::vector<std::string> arguments;
    arguments.reserve(static_cast<std::size_t>(argc));
    for (int index = 0; index < argc; ++index)
    {
        const auto value = std::filesystem::path(argv[index]).u8string();
        arguments.emplace_back(value.begin(), value.end());
    }
    std::vector<char*> pointers;
    pointers.reserve(arguments.size());
    for (auto& value : arguments) pointers.push_back(value.data());
    return RunEditor(argc, pointers.data());
}
#else
int main(int argc, char** argv) { return RunEditor(argc, argv); }
#endif
