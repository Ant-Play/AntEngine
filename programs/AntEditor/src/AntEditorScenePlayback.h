#pragma once

#include "AntEditorStageCommands.h"
#include "EditorPanelRegistry.h"
#include "Misc/Guid.h"

#include <fstream>
#include <utility>

namespace Ant::Editor
{
    inline const char* ScenePlayPhaseName(EditorScenePlayPhase phase) noexcept
    {
        using enum EditorScenePlayPhase;
        switch (phase)
        {
        case Idle: return "Idle";
        case Queued: return "Queued";
        case Cooking: return "Cooking";
        case Running: return "Running";
        case Completed: return "Completed";
        case Failed: return "Failed";
        case Canceled: return "Canceled";
        }
        return "Unknown";
    }

    class EditorScenePlayback final
    {
    public:
        EditorScenePlayback() = default;
        ~EditorScenePlayback() { CloseProcess(); }

        EditorScenePlayback(const EditorScenePlayback&) = delete;
        EditorScenePlayback& operator=(const EditorScenePlayback&) = delete;

        [[nodiscard]] const EditorScenePlayStatus& GetStatus() const noexcept { return m_Status; }

        void Start(const EditorScenePlayRequest& request, Ant::RHI::RHIBackendType backend,
            std::uint32_t frames, bool requireValidation)
        {
            if (m_Status.m_Phase == EditorScenePlayPhase::Cooking ||
                m_Status.m_Phase == EditorScenePlayPhase::Running)
            {
                return;
            }
            m_Scene = request.m_Scene.ToString();
            m_TaskId = request.m_TaskId.IsZero() ? Ant::Guid::NewGuid() : request.m_TaskId;
            m_CancelRequested = false;
            m_RuntimeResult.reset();
            m_Stage.clear();
            try
            {
#if defined(_WIN32)
                const auto sessions = request.m_ProjectFile.parent_path() / "Saved" / "PlaySessions";
                std::filesystem::create_directories(Ant::Core::ToNativeIoPath(sessions));
                const auto session = sessions / m_TaskId.ToString();
                if (!std::filesystem::create_directory(Ant::Core::ToNativeIoPath(session)))
                {
                    throw std::runtime_error("Could not create a new play session directory");
                }
                m_Stage = session / "Game";
                m_CookLog = session / "Cook.log";
                m_RunLog = session / "Runtime.log";
                m_Runtime = StageCommand::MakeRuntimeInvocation(m_Stage, true, frames, backend, requireValidation);
                const auto cook = StageCommand::MakeCookInvocation(request.m_ProjectFile, m_Stage, m_Scene);
                EditorScenePlayStatus status{ EditorScenePlayPhase::Cooking, "Cooking " + m_Scene, m_TaskId };
                m_Process = StageCommand::StartWin32Tool(cook, &m_CookLog);
                m_Status = std::move(status);
#else
                (void)backend;
                (void)frames;
                (void)requireValidation;
                throw std::runtime_error("Staged scene play is available in the Windows editor");
#endif
            }
            catch (const std::exception& error)
            {
                Fail(error.what());
            }
        }

        void Poll()
        {
#if defined(_WIN32)
            if (m_Process == nullptr)
            {
                return;
            }

            const DWORD wait = WaitForSingleObject(m_Process, 0);
            if (wait == WAIT_TIMEOUT)
            {
                return;
            }
            if (m_CancelRequested && wait == WAIT_OBJECT_0)
            {
                CloseProcess();
                m_Status = {EditorScenePlayPhase::Canceled, "Staged play canceled", m_TaskId};
                return;
            }

            const bool cooking = m_Status.m_Phase == EditorScenePlayPhase::Cooking;
            const auto& log = cooking ? m_CookLog : m_RunLog;
            try
            {
                DWORD exitCode = 1;
                if (wait != WAIT_OBJECT_0 || !GetExitCodeProcess(m_Process, &exitCode))
                {
                    throw StageCommand::Win32Error("Could not poll the play process", GetLastError());
                }
                CloseProcess();

                auto result = ReadResult(log, cooking ? "AntCookResult " : "AntRuntimeResult ");
                const auto* success = FindField(result, "success");
                if (exitCode != 0 || success == nullptr || success->GetType() != Json::ValueType::Bool ||
                    !success->GetBool())
                {
                    const auto* error = FindField(result, "error");
                    const auto detail = error && error->GetType() == Json::ValueType::String
                        ? error->GetString()
                        : "process exited with code " + std::to_string(exitCode) + " without a success record";
                    throw std::runtime_error(std::string(cooking ? "Cook failed: " : "Runtime failed: ") + detail);
                }

                if (cooking)
                {
                    EditorScenePlayStatus status{ EditorScenePlayPhase::Running, "Playing " + m_Scene, m_TaskId };
                    m_Process = StageCommand::StartWin32Tool(m_Runtime, &m_RunLog);
                    m_Status = std::move(status);
                    return;
                }

                m_RuntimeResult = std::move(result);
                m_Status = { EditorScenePlayPhase::Completed, "Play finished for " + m_Scene, m_TaskId };
            }
            catch (const std::exception& error)
            {
                Fail(std::string(error.what()) + " (log " + log.generic_string() + ")");
            }
#endif
        }

        // Only bounded test sessions are terminated by the editor. Normal closing
        // releases the process handle, allowing a separately launched game to exit itself.
        void AbortSmoke()
        {
#if defined(_WIN32)
            if (m_Process != nullptr)
            {
                (void)TerminateProcess(m_Process, 1);
            }
#endif
            Fail("Timed out waiting for the play smoke session");
        }

        void Cancel()
        {
#if defined(_WIN32)
            if (m_CancelRequested) return;
            if (m_Process == nullptr) return;
            if (WaitForSingleObject(m_Process, 0) == WAIT_OBJECT_0)
            {
                m_CancelRequested = true;
                Poll();
                return;
            }
            if (!TerminateProcess(m_Process, ERROR_CANCELLED))
            {
                if (WaitForSingleObject(m_Process, 0) == WAIT_OBJECT_0) Poll();
                else Fail("Could not cancel the staged play process");
                return;
            }
            m_CancelRequested = true;
            m_Status.m_Message = "Canceling staged play";
#else
            m_Status = {EditorScenePlayPhase::Canceled, "Staged play canceled", m_TaskId};
#endif
        }

        [[nodiscard]] std::string DescribeResult(const EditorScenePlayStatus& status) const
        {
            using Json::Value;
            const bool current = status.m_TaskId == m_TaskId;
            Value::Object fields{
                { "success", Value::FromBool(status.m_Phase == EditorScenePlayPhase::Completed) },
                { "phase", Value::FromString(ScenePlayPhaseName(status.m_Phase)) },
                { "message", Value::FromString(status.m_Message) },
                { "scene", Value::FromString(current ? m_Scene : std::string{}) },
                { "stage", Value::FromString(current ? m_Stage.generic_string() : std::string{}) },
                { "taskId", Value::FromString(status.m_TaskId.ToString()) },
            };
            if (current && m_RuntimeResult)
            {
                fields.emplace("runtime", *m_RuntimeResult);
            }
            return Json::Write(Value::FromObject(std::move(fields)), false);
        }

    private:
        static const Json::Value* FindField(const std::optional<Json::Value>& result, std::string_view name)
        {
            if (!result || result->GetType() != Json::ValueType::Object)
            {
                return nullptr;
            }
            const auto& fields = result->GetObject();
            const auto field = fields.find(name);
            return field == fields.end() ? nullptr : &field->second;
        }

        static std::optional<Json::Value> ReadResult(
            const std::filesystem::path& log, std::string_view marker)
        {
            constexpr std::streamoff ResultTailBytes = 64 * 1024;
            std::ifstream input(Ant::Core::ToNativeIoPath(log), std::ios::binary | std::ios::ate);
            const std::streamoff length = input.tellg();
            if (length < 0)
            {
                return std::nullopt;
            }

            input.seekg(length > ResultTailBytes ? length - ResultTailBytes : 0);
            std::string line;
            std::optional<Json::Value> result;
            while (std::getline(input, line))
            {
                if (line.starts_with(marker))
                {
                    auto parsed = Json::Parse(std::string_view(line).substr(marker.size()));
                    if (parsed)
                    {
                        result = std::move(parsed.GetValue());
                    }
                }
            }
            return result;
        }

        void CloseProcess() noexcept
        {
#if defined(_WIN32)
            if (m_Process != nullptr)
            {
                CloseHandle(std::exchange(m_Process, nullptr));
            }
#endif
        }

        void Fail(std::string error)
        {
            CloseProcess();
            m_Status = { EditorScenePlayPhase::Failed, std::move(error), m_TaskId };
        }

#if defined(_WIN32)
        HANDLE m_Process = nullptr;
#endif
        EditorScenePlayStatus m_Status;
        StageCommand::ToolInvocation m_Runtime;
        std::filesystem::path m_Stage;
        std::filesystem::path m_CookLog;
        std::filesystem::path m_RunLog;
        std::string m_Scene;
        Ant::Guid m_TaskId;
        bool m_CancelRequested = false;
        std::optional<Json::Value> m_RuntimeResult;
    };
}
