#pragma once
#if defined(_WIN32)
#include <imgui.h>

namespace Ant::DebugUI { struct DebugUIFrameContext; }
namespace Ant::Editor
{
    class EditorContext;
    // Handle the split before the live viewport can start a drag. Paint the
    // reference after tools embedded in the scene, but below the toolbar.
    [[nodiscard]] bool ComparisonInput(EditorContext&,const DebugUI::DebugUIFrameContext&,ImVec2 origin,ImVec2 size);
    void DrawComparison(EditorContext&,const DebugUI::DebugUIFrameContext&,ImVec2 origin,ImVec2 size);
    void ComparisonMenu(EditorContext&);
}
#endif
