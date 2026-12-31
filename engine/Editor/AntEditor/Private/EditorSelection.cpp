#include "EditorSelection.h"

#include "Actor.h"
#include "World.h"

#include <algorithm>

namespace Ant::Editor
{
    void EditorSelection::SetSelectedActor(Ant::Scene::ActorHandle handle) noexcept
    {
        if (m_Additional.empty() && handle==m_SelectedActor) return;
        ++m_Revision;
        m_Additional.clear();
        m_SelectedActor = handle;
    }

    void EditorSelection::SetSelectedActors(Ant::Scene::ActorHandle primary,
                                            std::vector<Ant::Scene::ActorHandle> additional) noexcept
    {
        if(primary==m_SelectedActor && additional==m_Additional) return;
        ++m_Revision;
        m_SelectedActor = primary;
        m_Additional = std::move(additional);
    }

    void EditorSelection::ToggleSelectedActor(Ant::Scene::ActorHandle handle)
    {
        if (!handle.IsValid())
            return;
        ++m_Revision;
        if (m_SelectedActor == handle)
        {
            m_SelectedActor = m_Additional.empty() ? Ant::Scene::ActorHandle{} : m_Additional.back();
            if (!m_Additional.empty())
                m_Additional.pop_back();
        }
        else if (const auto existing = std::ranges::find(m_Additional, handle); existing != m_Additional.end())
            m_Additional.erase(existing);
        else
        {
            if (m_SelectedActor.IsValid())
                m_Additional.push_back(m_SelectedActor);
            m_SelectedActor = handle;
        }
    }

    std::span<const Ant::Scene::ActorHandle> EditorSelection::GetAdditionalActors() const noexcept
    {
        return m_Additional;
    }

    void EditorSelection::Clear() noexcept
    {
        if(m_SelectedActor.IsValid() || !m_Additional.empty()) ++m_Revision;
        m_SelectedActor = {};
        m_Additional.clear();
    }

    bool EditorSelection::ClearInvalidSelection(const Ant::Scene::World& world) noexcept
    {
        const auto oldCount = m_Additional.size();
        std::erase_if(m_Additional, [&](auto handle) {
            const auto* actor = world.ResolveActor(handle);
            return !actor || actor->IsPendingKill();
        });
        if(oldCount!=m_Additional.size()) ++m_Revision;
        if (!m_SelectedActor.IsValid())
        {
            return oldCount != m_Additional.size();
        }

        const Ant::Scene::Actor* actor = world.ResolveActor(m_SelectedActor);
        if (actor != nullptr && !actor->IsPendingKill())
        {
            return oldCount != m_Additional.size();
        }

        ToggleSelectedActor(m_SelectedActor);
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
