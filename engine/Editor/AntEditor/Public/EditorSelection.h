#pragma once

#include "ActorHandle.h"

#include <span>
#include <cstdint>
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
        [[nodiscard]] std::uint64_t Revision() const noexcept { return m_Revision; }
        [[nodiscard]] std::size_t Count() const noexcept
        {
            return m_Additional.size()+(m_SelectedActor.IsValid()?1u:0u);
        }
        [[nodiscard]] Ant::Scene::ActorHandle GetSelectedActor() const noexcept;

    private:
        std::uint64_t m_Revision=1;
        Ant::Scene::ActorHandle m_SelectedActor;
        std::vector<Ant::Scene::ActorHandle> m_Additional;
    };
}
