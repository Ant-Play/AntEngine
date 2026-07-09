#include "EditorPanelRegistry.h"

#include "DebugUIPanel.h"
#include "DebugUISystem.h"
#include "ImGui/EditorImGuiPanels.h"

#include <utility>
#include <vector>

namespace Ant::Editor
{
    class EditorPanelRegistry::Impl final
    {
    public:
        explicit Impl(EditorContext& context)
            : m_Context(context)
        {
        }

        void Register(Ant::DebugUI::DebugUISystem& debugUI)
        {
            if (m_bRegistered)
            {
                return;
            }

            m_Panels.push_back(CreateEditorDockspacePanel(m_Context));
            m_Panels.push_back(CreateEditorViewportPanel(m_Context));
            m_Panels.push_back(CreateSceneHierarchyPanel(m_Context));
            m_Panels.push_back(CreateInspectorPanel(m_Context));
            m_Panels.push_back(CreateAssetBrowserPanel(m_Context));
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

    private:
        EditorContext& m_Context;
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
}
