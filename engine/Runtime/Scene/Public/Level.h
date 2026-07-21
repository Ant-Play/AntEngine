#pragma once

#include "Actor.h"
#include "ActorHandle.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace Ant::Scene
{
    class SceneLifecycleDiagnostics;
    class World;

    class Level final
    {
    public:
        ~Level() noexcept;

        Level(const Level&) = delete;
        Level& operator=(const Level&) = delete;
        Level(Level&&) = delete;
        Level& operator=(Level&&) = delete;

        const Actor* ResolveActor(ActorHandle handle) const noexcept;
        std::size_t GetActorCount() const noexcept;

        template <typename TVisitor>
        void ForEachActor(TVisitor&& visitor) const
        {
            for (const auto& slot : m_ActorSlots)
            {
                if (slot.m_Actor != nullptr && !slot.m_Actor->IsPendingKill())
                {
                    visitor(static_cast<const Actor&>(*slot.m_Actor));
                }
            }
        }

    private:
        friend class World;

        struct ActorSlot
        {
            Ant::UniquePtr<Actor> m_Actor;
            std::uint32_t m_Generation = 1;
        };

        explicit Level(World& world) noexcept;
        ActorHandle AddActor(Ant::UniquePtr<Actor> actor);
        void RollbackAddedActor(ActorHandle handle) noexcept;
        Actor* ResolveActor(ActorHandle handle) noexcept;
        bool DestroyActor(ActorHandle handle);
        void ProcessPendingDestroy(SceneLifecycleDiagnostics* diagnostics = nullptr);
        void BeginPlay(SceneLifecycleDiagnostics* diagnostics = nullptr);
        void Tick(double deltaSeconds);
        void EndPlay(SceneLifecycleDiagnostics* diagnostics = nullptr);
        void RegisterComponents(SceneLifecycleDiagnostics* diagnostics = nullptr);
        void UnregisterComponents(SceneLifecycleDiagnostics* diagnostics = nullptr);
        void Clear(SceneLifecycleDiagnostics* diagnostics = nullptr);
        [[nodiscard]] std::size_t GetLifecycleWarningCapacity() const noexcept;
        void EnsureActorRecycleCapacity(std::size_t requiredSlotCount);

        static void AdvanceGeneration(std::uint32_t& generation) noexcept;

        World& m_World;
        std::vector<ActorSlot> m_ActorSlots;
        std::vector<std::uint32_t> m_FreeActorSlots;
        std::size_t m_ActorCount = 0;
        std::uint32_t m_NextFreshActorGeneration = 1;
    };
}
