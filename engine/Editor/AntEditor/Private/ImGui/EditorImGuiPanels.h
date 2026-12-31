#pragma once

#include "Templates/UniquePtr.h"

namespace Ant::DebugUI
{
    class IDebugUIPanel;
    struct DebugUIFrameContext;
}

namespace Ant::Editor
{
    class EditorContext;
    class EditorSceneDialogs;
    void DrawLightingMixer(EditorContext& context,EditorSceneDialogs& dialogs);
    void DrawLightingDetails(EditorContext& context,EditorSceneDialogs& dialogs,const DebugUI::DebugUIFrameContext& frame);
    void DrawSceneLights(EditorContext& context,EditorSceneDialogs& dialogs);
    void DrawSceneLightDetails(EditorContext& context,EditorSceneDialogs& dialogs);

    Ant::UniquePtr<Ant::DebugUI::IDebugUIPanel> CreateEditorAssetPanel(EditorContext& context, EditorSceneDialogs& dialogs);
    Ant::UniquePtr<Ant::DebugUI::IDebugUIPanel> CreateEditorDockspacePanel(EditorContext& context, EditorSceneDialogs& dialogs);
    Ant::UniquePtr<Ant::DebugUI::IDebugUIPanel> CreateEditorViewportPanel(EditorContext& context, EditorSceneDialogs& dialogs);
    Ant::UniquePtr<Ant::DebugUI::IDebugUIPanel> CreateSceneHierarchyPanel(EditorContext& context, EditorSceneDialogs& dialogs);
    Ant::UniquePtr<Ant::DebugUI::IDebugUIPanel> CreateInspectorPanel(EditorContext& context, EditorSceneDialogs& dialogs);
    Ant::UniquePtr<Ant::DebugUI::IDebugUIPanel> CreateAssetBrowserPanel(EditorContext& context, EditorSceneDialogs& dialogs);
    Ant::UniquePtr<Ant::DebugUI::IDebugUIPanel> CreateLogCategoryPanel(EditorContext& context);
    Ant::UniquePtr<Ant::DebugUI::IDebugUIPanel> CreateLogConsolePanel(EditorContext& context);
    Ant::UniquePtr<Ant::DebugUI::IDebugUIPanel> CreateEnsurePanel(EditorContext& context);
    Ant::UniquePtr<Ant::DebugUI::IDebugUIPanel> CreateDiagnosticsReportPanel(EditorContext& context);
}
