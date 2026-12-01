#pragma once

namespace Ant::Editor
{
    struct AntEditorRunMode;
    int RunSceneCommands(const AntEditorRunMode& mode);
    int PrintSceneCommandSchema();
    int RunViewportPlaySmoke(const AntEditorRunMode& mode);
}
