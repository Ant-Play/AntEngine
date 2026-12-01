#pragma once

#include "ActorHandle.h"
#include "Math/Vector.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace Ant::Scene
{
    class World;
}

namespace Ant::Game
{
    enum class CollisionKind : std::uint8_t
    {
        Block = 1,
        Trigger = 2,
        Interact = 4
    };

    struct GameplayCollider final
    {
        Ant::Scene::ActorHandle m_Actor;
        CollisionKind m_Kind = CollisionKind::Block;
        Ant::Math::Vector3 m_Center{};
        Ant::Math::Vector3 m_HalfExtents{};
        bool m_bEnabled = true;
    };

    struct GameplayCapsule final
    {
        Ant::Math::Vector3 m_Feet{};
        double m_Radius = 0.28;
        double m_Height = 1.8;
    };

    struct GameplayHit final
    {
        Ant::Scene::ActorHandle m_Actor;
        CollisionKind m_Kind;
        double m_Time;
        Ant::Math::Vector3 m_Point;
        Ant::Math::Vector3 m_Normal;
        double m_Penetration = 0;
    };

    class GameplayQueries final
    {
      public:
        explicit GameplayQueries(const Ant::Scene::World& world) : m_World(world) {}

        void SetColliders(std::vector<GameplayCollider> colliders);
        [[nodiscard]] bool SetBlocking(Ant::Scene::ActorHandle actor, bool enabled);
        [[nodiscard]] std::optional<GameplayHit> Raycast(
            const Ant::Math::Vector3& origin, const Ant::Math::Vector3& direction, double distance,
            std::uint8_t kinds, Ant::Scene::ActorHandle ignored = {}) const;
        [[nodiscard]] std::optional<GameplayHit> SweepCapsule(
            const GameplayCapsule& capsule, const Ant::Math::Vector3& delta,
            Ant::Scene::ActorHandle ignored = {}) const;
        [[nodiscard]] std::vector<Ant::Scene::ActorHandle> OverlapTriggers(
            const GameplayCapsule& capsule, Ant::Scene::ActorHandle ignored = {}) const;

      private:
        const Ant::Scene::World& m_World;
        std::vector<GameplayCollider> m_Colliders;
    };
} // namespace Ant::Game
