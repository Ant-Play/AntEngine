#pragma once

#include "Templates/UniquePtr.h"

#include <optional>

namespace Ant::DebugUI
{
    class DebugUISystem;
}

namespace Ant::Editor
{
    class EditorContext;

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

    private:
        class Impl;
        Ant::UniquePtr<Impl> m_Impl;
    };
}
