#include "EditorSceneModel.h"

#include "Actor.h"
#include "World.h"

namespace Ant::Editor
{
    void EditorSceneModel::Refresh(const Ant::Scene::World& world)
    {
        m_Rows.clear();
        world.ForEachActor(
            [this](const Ant::Scene::Actor& actor)
            {
                m_Rows.push_back(EditorSceneRow{
                    .m_Handle = actor.GetHandle(),
                    .m_DisplayLabel = actor.GetDebugLabel(),
                    .m_ComponentCount = actor.GetComponentCount(),
                    .m_bActive = !actor.IsPendingKill(),
                    .m_bValid = actor.GetHandle().IsValid(),
                });
            });
    }

    void EditorSceneModel::Clear()
    {
        m_Rows.clear();
    }

    const std::vector<EditorSceneRow>& EditorSceneModel::GetRows() const noexcept
    {
        return m_Rows;
    }
}
