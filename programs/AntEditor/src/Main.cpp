#include "AntEditorListener.h"
#include "AntEditorRunMode.h"
#include "AntEditorSceneCommands.h"
#include "AntEditorStageCommands.h"
#include "EngineLoop.h"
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

int main(int argc, char** argv)
{
    try
    {
        const Ant::Editor::AntEditorRunMode runMode = Ant::Editor::ResolveAntEditorRunMode(argc, argv);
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
