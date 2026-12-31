#pragma once

#if defined(_WIN32)
#include "EditorGameplaySetup.h"

#include <array>

namespace Ant::Editor
{
    class EditorSceneDialogs;
    class EditorPlayerPanel final
    {
    public:
        void Draw(EditorContext& context,EditorSceneDialogs& dialogs);
    private:
        EditorGameplaySetup m_Setup;
        std::array<char,96> m_Filter{};
        std::string m_Error;
    };
}
#endif
