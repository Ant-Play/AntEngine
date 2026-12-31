#pragma once

#if defined(_WIN32)
#include "EditorContext.h"

namespace Ant::Editor
{
    class EditorSceneDialogs;
    class EditorSimulationReview final
    {
    public:
        void Request() noexcept {m_ReviewPhysics=true;}
        void Draw(EditorContext& context,EditorSceneDialogs& dialogs);
    private:
        bool m_ReviewPhysics=false;
        bool m_ResumeSimulation=false;
        SimulationReview m_Frame;
        std::unordered_set<Ant::Scene::SceneObjectId> m_Keep;
        std::string m_KeepError;
    };
}
#endif
