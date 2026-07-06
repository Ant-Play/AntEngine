#pragma once

#include <memory>

namespace Ant::DebugUI
{
    class IDebugUIPanel;
}

namespace Ant::Editor
{
    class EditorContext;

    std::unique_ptr<Ant::DebugUI::IDebugUIPanel> CreateEditorDockspacePanel(EditorContext& context);
    std::unique_ptr<Ant::DebugUI::IDebugUIPanel> CreateEditorViewportPanel(EditorContext& context);
    std::unique_ptr<Ant::DebugUI::IDebugUIPanel> CreateSceneHierarchyPanel(EditorContext& context);
    std::unique_ptr<Ant::DebugUI::IDebugUIPanel> CreateInspectorPanel(EditorContext& context);
    std::unique_ptr<Ant::DebugUI::IDebugUIPanel> CreateAssetBrowserPanel(EditorContext& context);
    std::unique_ptr<Ant::DebugUI::IDebugUIPanel> CreateLogConsolePanel(EditorContext& context);
}
