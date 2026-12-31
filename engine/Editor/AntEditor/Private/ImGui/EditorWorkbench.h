#pragma once
#if defined(_WIN32)
#include <imgui.h>
namespace Ant::Editor
{
    class EditorContext;
    class EditorSceneDialogs;
    float PlacePanelWidth(const EditorSceneDialogs&,float width);
    void DrawPlacePanel(EditorContext&,EditorSceneDialogs&,float width,float height);
    void DrawStatusStrip(EditorContext&,EditorSceneDialogs&,ImGuiViewport*);
    void DrawArrangeMenu(EditorContext&,EditorSceneDialogs&);
    void DrawPerformancePanel(EditorContext&);
    void DrawPackagePanel(EditorContext&,EditorSceneDialogs&);
    void DrawPreferences(EditorContext&,EditorSceneDialogs&);
    void DrawProjectSettings(EditorContext&,EditorSceneDialogs&);
    class EditorAssetViewer;
    void DrawLevelTabs(EditorContext&,EditorSceneDialogs&,float width,bool& newLevel);
    void DrawAssetTabs(EditorAssetViewer&,float first,float last,float height,bool enabled);
    void TabShortcuts(EditorAssetViewer&);
}
#endif
