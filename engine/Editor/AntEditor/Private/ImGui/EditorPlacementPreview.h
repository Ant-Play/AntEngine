#pragma once
#if defined(_WIN32)

#include "EditorPlacement.h"
#include "RenderCamera.h"
#include <imgui.h>

namespace Ant::Editor
{
    void DrawPlacementPreview(ImDrawList& draw, const Render::RenderCamera& camera,
        ImVec2 minimum, ImVec2 size, const EditorPlacement& tool, const Math::Transform& pose,
        const EditorSurfaceHit& hit, bool bounds, bool repeating, double snap, double degrees);
}
#endif
