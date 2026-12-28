#pragma once

#include "ActorHandle.h"

#include <span>
#include <vector>

namespace Ant::Scene
{
    class World;
}

namespace Ant::Editor
{
    class EditorSelection final
    {
    public:
        void SetSelectedActor(Ant::Scene::ActorHandle handle) noexcept;
        void SetSelectedActors(Ant::Scene::ActorHandle primary,
                               std::vector<Ant::Scene::ActorHandle> additional) noexcept;
        void ToggleSelectedActor(Ant::Scene::ActorHandle handle);
        [[nodiscard]] std::span<const Ant::Scene::ActorHandle> GetAdditionalActors() const noexcept;
        void Clear() noexcept;
        [[nodiscard]] bool ClearInvalidSelection(const Ant::Scene::World& world) noexcept;
        [[nodiscard]] bool HasSelectedActor() const noexcept;
        [[nodiscard]] Ant::Scene::ActorHandle GetSelectedActor() const noexcept;

    private:
        Ant::Scene::ActorHandle m_SelectedActor;
        std::vector<Ant::Scene::ActorHandle> m_Additional;
    };
}
