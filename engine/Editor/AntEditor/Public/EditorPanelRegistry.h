#pragma once

#include "AssetPath.h"
#include "Misc/Guid.h"
#include "Templates/UniquePtr.h"

#include <filesystem>
#include <optional>
#include <string>

namespace Ant::DebugUI
{
    class DebugUISystem;
}

namespace Ant::Editor
{
    class EditorContext;

    enum class EditorScenePlayAction { PlaySaved, SaveAndPlay };
    enum class EditorScenePlayPhase { Idle, Queued, Cooking, Running, Completed, Failed, Canceled };

    struct EditorScenePlayRequest final
    {
        std::filesystem::path m_ProjectFile;
        Ant::Asset::AssetPath m_Scene;
        Ant::Guid m_TaskId;
    };

    struct EditorScenePlayStatus final
    {
        EditorScenePlayPhase m_Phase = EditorScenePlayPhase::Idle;
        std::string m_Message;
        Ant::Guid m_TaskId;
    };

    class EditorPanelRegistry final
    {
    public:
        explicit EditorPanelRegistry(EditorContext& context);
        ~EditorPanelRegistry();

        EditorPanelRegistry(const EditorPanelRegistry&) = delete;
        EditorPanelRegistry& operator=(const EditorPanelRegistry&) = delete;
        EditorPanelRegistry(EditorPanelRegistry&&) = delete;
        EditorPanelRegistry& operator=(EditorPanelRegistry&&) = delete;

        void Register(Ant::DebugUI::DebugUISystem& debugUI);
        void Unregister(Ant::DebugUI::DebugUISystem& debugUI);
        [[nodiscard]] bool IsRegistered() const noexcept;
        [[nodiscard]] bool BeginClosePrompt();
        [[nodiscard]] std::optional<bool> TakeCloseDecision() noexcept;
        [[nodiscard]] bool RequestScenePlay(EditorScenePlayAction action);
        [[nodiscard]] std::optional<EditorScenePlayRequest> TakeScenePlayRequest() noexcept;
        [[nodiscard]] bool TakeScenePlayCancel() noexcept;
        [[nodiscard]] const EditorScenePlayStatus& GetScenePlayStatus() const noexcept;
        void SetScenePlayStatus(EditorScenePlayStatus status);

    private:
        class Impl;
        Ant::UniquePtr<Impl> m_Impl;
    };
}
