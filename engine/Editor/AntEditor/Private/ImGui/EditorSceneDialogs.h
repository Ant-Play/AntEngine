#pragma once

#include "EditorContext.h"
#include "EditorPanelRegistry.h"
#include "EditorSceneDocument.h"

#include <filesystem>
#include <optional>
#include <string>
#include <utility>

namespace Ant::Editor
{
    class EditorSceneDialogs final
    {
    public:
        enum class Intent { None, New, Open, NewProject, Reopen, Recover, Close, PlayAfterSave };
        enum class Prompt { None, OpenPath, SavePath, Changes, OfferRecovery, Error };

        explicit EditorSceneDialogs(EditorContext& context) : m_Context(context) {}

        [[nodiscard]] Prompt GetPrompt() const noexcept { return m_Prompt; }
        [[nodiscard]] const std::string& GetError() const noexcept { return m_Error; }
        [[nodiscard]] bool IsBusy() const noexcept { return m_Prompt != Prompt::None; }
        void OfferRecovery()
        {
            if (!IsBusy() && m_Context.GetDocument().IsOpen() && m_Context.GetDocument().HasRecoverySnapshot())
            {
                m_Intent = Intent::Recover;
                m_Prompt = Prompt::OfferRecovery;
            }
        }
        [[nodiscard]] std::optional<bool> TakeCloseDecision() noexcept
        {
            return std::exchange(m_CloseDecision, std::nullopt);
        }

        [[nodiscard]] const EditorScenePlayStatus& GetScenePlayStatus() const noexcept
        {
            return m_PlayStatus;
        }

        [[nodiscard]] bool CanRequestScenePlay() const
        {
            using enum EditorScenePlayPhase;
            return !IsBusy() && m_Context.GetDocument().IsOpen() &&
                !m_Context.GetDocument().IsTransactionActive() &&
                m_PlayStatus.m_Phase != Queued && m_PlayStatus.m_Phase != Cooking &&
                m_PlayStatus.m_Phase != Running;
        }

        [[nodiscard]] bool RequestScenePlay(EditorScenePlayAction action)
        {
            if (!CanRequestScenePlay())
            {
                return false;
            }
            m_PlayStatus = {};
            if (action == EditorScenePlayAction::SaveAndPlay)
            {
                m_Intent = Intent::PlayAfterSave;
                Save();
            }
            else
            {
                QueueScenePlay();
            }
            return true;
        }

        [[nodiscard]] std::optional<EditorScenePlayRequest> TakeScenePlayRequest() noexcept
        {
            return std::exchange(m_PlayRequest, std::nullopt);
        }

        void CancelScenePlay()
        {
            if (m_PlayStatus.m_Phase == EditorScenePlayPhase::Queued)
            {
                m_PlayRequest.reset();
                m_PlayStatus.m_Phase = EditorScenePlayPhase::Canceled;
                m_PlayStatus.m_Message = "Play canceled before cooking";
            }
            else if (m_PlayStatus.m_Phase == EditorScenePlayPhase::Cooking || m_PlayStatus.m_Phase == EditorScenePlayPhase::Running)
                m_PlayCancel = true;
        }

        [[nodiscard]] bool TakeScenePlayCancel() noexcept { return std::exchange(m_PlayCancel, false); }

        void SetScenePlayStatus(EditorScenePlayStatus status)
        {
            m_PlayStatus = std::move(status);
        }

        void Report(const Ant::Status& status)
        {
            if (!status)
            {
                Cancel();
                m_Error = status.GetError();
                m_Prompt = Prompt::Error;
            }
        }

        void Request(Intent intent)
        {
            if (IsBusy())
            {
                return;
            }
            m_Intent = intent;
            if (intent == Intent::Open)
            {
                m_Prompt = Prompt::OpenPath;
                return;
            }
            ConfirmOrContinue();
        }

        void Open(std::filesystem::path path)
        {
            if (IsBusy() && m_Prompt != Prompt::OpenPath)
            {
                return;
            }
            m_Intent = Intent::Open;
            m_OpenPath = std::move(path);
            ConfirmOrContinue();
        }

        void CreateProject(std::filesystem::path path)
        {
            m_Intent = Intent::NewProject;
            m_OpenPath = std::move(path);
            ConfirmOrContinue();
        }

        void Save(bool saveAs = false)
        {
            if (saveAs || m_Context.GetDocument().GetPath().empty())
            {
                m_Prompt = Prompt::SavePath;
                return;
            }
            AfterSave(m_Context.GetDocument().Save());
        }

        void SaveAs(const std::filesystem::path& path)
        {
            AfterSave(m_Context.GetDocument().SaveAs(path));
        }

        void Discard() { Continue(true); }

        void Cancel()
        {
            if (m_Intent == Intent::Close)
            {
                m_CloseDecision = false;
            }
            m_Intent = Intent::None;
            m_Prompt = Prompt::None;
            m_OpenPath.clear();
            m_Error.clear();
        }

    private:
        void ConfirmOrContinue()
        {
            if (m_Context.GetDocument().IsDirty())
            {
                m_Prompt = Prompt::Changes;
                return;
            }
            Continue(false);
        }

        void AfterSave(const Ant::Status& status)
        {
            if (status)
            {
                Continue(false);
            }
            else
            {
                if (m_Intent == Intent::PlayAfterSave)
                {
                    m_PlayStatus = { EditorScenePlayPhase::Failed, status.GetError() };
                }
                Report(status);
            }
        }

        void Continue(bool discard)
        {
            const Intent intent = std::exchange(m_Intent, Intent::None);
            m_Prompt = Prompt::None;
            EditorSceneDocument& doc = m_Context.GetDocument();
            switch (intent)
            {
            case Intent::New: Report(doc.New(discard)); break;
            case Intent::Open: Report(doc.Open(m_OpenPath, discard)); break;
            case Intent::NewProject: Report(m_Context.CreateProject(m_OpenPath, discard)); break;
            case Intent::Reopen: Report(doc.Reopen(discard)); break;
            case Intent::Recover: Report(doc.Recover(discard)); break;
            case Intent::Close:
                if (discard) doc.DiscardOwnRecovery();
                m_CloseDecision = true;
                break;
            case Intent::PlayAfterSave: QueueScenePlay(); break;
            case Intent::None: break;
            }
            m_OpenPath.clear();
        }

        void QueueScenePlay()
        {
            const auto& path = m_Context.GetDocument().GetPath();
            if (path.empty())
            {
                m_PlayStatus = { EditorScenePlayPhase::Failed, "Use Save and Play to choose a scene path." };
                return;
            }
            const auto& project = m_Context.GetProjectContext();
            const auto scene = project.MakeAssetPath(path);
            if (!scene.IsValid())
            {
                m_PlayStatus = { EditorScenePlayPhase::Failed, scene.GetErrorMessage() };
                return;
            }
            const auto task = Ant::Guid::NewGuid();
            m_PlayRequest.emplace(EditorScenePlayRequest{ project.GetProjectFile(), scene.m_Path, task });
            m_PlayStatus = { EditorScenePlayPhase::Queued, "Scene queued for cooking", task };
        }

        EditorContext& m_Context;
        Prompt m_Prompt = Prompt::None;
        Intent m_Intent = Intent::None;
        std::filesystem::path m_OpenPath;
        std::string m_Error;
        std::optional<bool> m_CloseDecision;
        std::optional<EditorScenePlayRequest> m_PlayRequest;
        EditorScenePlayStatus m_PlayStatus;
        bool m_PlayCancel = false;
    };
}
