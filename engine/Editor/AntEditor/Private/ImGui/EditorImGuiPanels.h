#pragma once

#include "Templates/UniquePtr.h"

namespace Ant::DebugUI
{
    class IDebugUIPanel;
}

namespace Ant::Editor
{
    class EditorContext;

    Ant::UniquePtr<Ant::DebugUI::IDebugUIPanel> CreateEditorDockspacePanel(EditorContext& context);
    Ant::UniquePtr<Ant::DebugUI::IDebugUIPanel> CreateEditorViewportPanel(EditorContext& context);
    Ant::UniquePtr<Ant::DebugUI::IDebugUIPanel> CreateSceneHierarchyPanel(EditorContext& context);
    Ant::UniquePtr<Ant::DebugUI::IDebugUIPanel> CreateInspectorPanel(EditorContext& context);
    Ant::UniquePtr<Ant::DebugUI::IDebugUIPanel> CreateAssetBrowserPanel(EditorContext& context);
    Ant::UniquePtr<Ant::DebugUI::IDebugUIPanel> CreateLogCategoryPanel(EditorContext& context);
    Ant::UniquePtr<Ant::DebugUI::IDebugUIPanel> CreateLogConsolePanel(EditorContext& context);
    Ant::UniquePtr<Ant::DebugUI::IDebugUIPanel> CreateEnsurePanel(EditorContext& context);
    Ant::UniquePtr<Ant::DebugUI::IDebugUIPanel> CreateDiagnosticsReportPanel(EditorContext& context);
}
