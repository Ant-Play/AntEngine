#include "EditorSelection.h"

#include "Actor.h"
#include "World.h"

namespace Ant::Editor
{
    void EditorSelection::SetSelectedActor(Ant::Scene::ActorHandle handle) noexcept
    {
        m_SelectedActor = handle;
    }

    void EditorSelection::Clear() noexcept
    {
        m_SelectedActor = {};
    }

    bool EditorSelection::ClearInvalidSelection(const Ant::Scene::World& world) noexcept
    {
        if (!m_SelectedActor.IsValid())
        {
            return false;
        }

        const Ant::Scene::Actor* actor = world.ResolveActor(m_SelectedActor);
        if (actor != nullptr && !actor->IsPendingKill())
        {
            return false;
        }

        Clear();
        return true;
    }

    bool EditorSelection::HasSelectedActor() const noexcept
    {
        return m_SelectedActor.IsValid();
    }

    Ant::Scene::ActorHandle EditorSelection::GetSelectedActor() const noexcept
    {
        return m_SelectedActor;
    }
}
