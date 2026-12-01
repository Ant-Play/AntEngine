#include "EditorPanelRegistry.h"

#include "DebugUIPanel.h"
#include "DebugUISystem.h"
#include "ImGui/EditorImGuiPanels.h"
#include "ImGui/EditorSceneDialogs.h"

#include <utility>
#include <vector>

namespace Ant::Editor
{
    class EditorPanelRegistry::Impl final
    {
    public:
        explicit Impl(EditorContext& context)
            : m_Context(context)
            , m_Dialogs(context)
        {
        }

        void Register(Ant::DebugUI::DebugUISystem& debugUI)
        {
            if (m_bRegistered)
            {
                return;
            }

            m_Panels.push_back(CreateEditorDockspacePanel(m_Context, m_Dialogs));
            m_Panels.push_back(CreateEditorViewportPanel(m_Context, m_Dialogs));
            m_Panels.push_back(CreateSceneHierarchyPanel(m_Context, m_Dialogs));
            m_Panels.push_back(CreateInspectorPanel(m_Context, m_Dialogs));
            m_Panels.push_back(CreateAssetBrowserPanel(m_Context, m_Dialogs));
            m_Panels.push_back(CreateLogCategoryPanel(m_Context));
            m_Panels.push_back(CreateLogConsolePanel(m_Context));
            m_Panels.push_back(CreateEnsurePanel(m_Context));
            m_Panels.push_back(CreateDiagnosticsReportPanel(m_Context));

            int priority = 0;
            for (const Ant::UniquePtr<Ant::DebugUI::IDebugUIPanel>& panel : m_Panels)
            {
                if (panel != nullptr)
                {
                    m_Handles.push_back(debugUI.RegisterPanel(*panel, priority++));
                }
            }

            m_bRegistered = true;
            m_Dialogs.OfferRecovery();
        }

        void Unregister(Ant::DebugUI::DebugUISystem& debugUI)
        {
            for (Ant::DebugUI::DebugUIPanelHandle handle : m_Handles)
            {
                const bool bUnregistered = debugUI.UnregisterPanel(handle);
                (void)bUnregistered;
            }

            m_Handles.clear();
            m_Panels.clear();
            m_bRegistered = false;
        }

        bool IsRegistered() const noexcept
        {
            return m_bRegistered;
        }

        bool BeginClosePrompt()
        {
            if (!m_bRegistered || m_Dialogs.IsBusy())
            {
                return false;
            }
            m_Dialogs.Request(EditorSceneDialogs::Intent::Close);
            return true;
        }

        std::optional<bool> TakeCloseDecision() noexcept { return m_Dialogs.TakeCloseDecision(); }
        bool RequestScenePlay(EditorScenePlayAction action) { return m_Dialogs.RequestScenePlay(action); }
        std::optional<EditorScenePlayRequest> TakeScenePlayRequest() noexcept
        {
            return m_Dialogs.TakeScenePlayRequest();
        }
        bool TakeScenePlayCancel() noexcept { return m_Dialogs.TakeScenePlayCancel(); }
        const EditorScenePlayStatus& GetScenePlayStatus() const noexcept { return m_Dialogs.GetScenePlayStatus(); }
        void SetScenePlayStatus(EditorScenePlayStatus status) { m_Dialogs.SetScenePlayStatus(std::move(status)); }

    private:
        EditorContext& m_Context;
        EditorSceneDialogs m_Dialogs;
        std::vector<Ant::UniquePtr<Ant::DebugUI::IDebugUIPanel>> m_Panels;
        std::vector<Ant::DebugUI::DebugUIPanelHandle> m_Handles;
        bool m_bRegistered = false;
    };

    EditorPanelRegistry::EditorPanelRegistry(EditorContext& context)
        : m_Impl(Ant::MakeUnique<Impl>(context))
    {
    }

    EditorPanelRegistry::~EditorPanelRegistry() = default;

    void EditorPanelRegistry::Register(Ant::DebugUI::DebugUISystem& debugUI)
    {
        m_Impl->Register(debugUI);
    }

    void EditorPanelRegistry::Unregister(Ant::DebugUI::DebugUISystem& debugUI)
    {
        m_Impl->Unregister(debugUI);
    }

    bool EditorPanelRegistry::IsRegistered() const noexcept
    {
        return m_Impl->IsRegistered();
    }

    bool EditorPanelRegistry::BeginClosePrompt()
    {
        return m_Impl->BeginClosePrompt();
    }

    std::optional<bool> EditorPanelRegistry::TakeCloseDecision() noexcept
    {
        return m_Impl->TakeCloseDecision();
    }

    bool EditorPanelRegistry::RequestScenePlay(EditorScenePlayAction action)
    {
        return m_Impl->RequestScenePlay(action);
    }

    std::optional<EditorScenePlayRequest> EditorPanelRegistry::TakeScenePlayRequest() noexcept
    {
        return m_Impl->TakeScenePlayRequest();
    }

    bool EditorPanelRegistry::TakeScenePlayCancel() noexcept
    {
        return m_Impl->TakeScenePlayCancel();
    }

    const EditorScenePlayStatus& EditorPanelRegistry::GetScenePlayStatus() const noexcept
    {
        return m_Impl->GetScenePlayStatus();
    }

    void EditorPanelRegistry::SetScenePlayStatus(EditorScenePlayStatus status)
    {
        m_Impl->SetScenePlayStatus(std::move(status));
    }
}
