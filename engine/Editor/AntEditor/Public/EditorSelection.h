#pragma once

#include "ActorHandle.h"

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
        void Clear() noexcept;
        [[nodiscard]] bool ClearInvalidSelection(const Ant::Scene::World& world) noexcept;
        [[nodiscard]] bool HasSelectedActor() const noexcept;
        [[nodiscard]] Ant::Scene::ActorHandle GetSelectedActor() const noexcept;

    private:
        Ant::Scene::ActorHandle m_SelectedActor;
    };
}
