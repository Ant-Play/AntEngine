#pragma once
#if defined(_WIN32)
#include <imgui.h>

namespace Ant::Editor
{
    class EditorSceneDialogs;
    class EditorCameraPilot;
    void DrawCameraDetails(EditorSceneDialogs& dialogs);
    void DrawCameraBar(EditorSceneDialogs& dialogs,ImVec2 origin,ImVec2 area,ImVec2 pixels);
    void DrawCameraGuides(const EditorCameraPilot& pilot,ImVec2 origin,ImVec2 size);
}
#endif
