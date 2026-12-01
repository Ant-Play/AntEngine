#include "GameplayQueries.h"

#include "Actor.h"
#include "Intersection/GeometryQueries.h"
#include "World.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace Ant::Game
{
    namespace
    {
        using Ant::Math::Box;
        using Ant::Math::Vector3;
        constexpr double ContactTolerance = 1e-7;

        std::optional<Box> Bounds(const Ant::Scene::World& world, const GameplayCollider& collider,
                                  Ant::Scene::ActorHandle ignored)
        {
            if (!collider.m_bEnabled || collider.m_Actor == ignored)
                return std::nullopt;
            const auto* actor = world.ResolveActor(collider.m_Actor);
            if (actor == nullptr || actor->IsPendingKill())
                return std::nullopt;
            const auto center = actor->GetActorLocation() + collider.m_Center;
            return Box(center - collider.m_HalfExtents, center + collider.m_HalfExtents);
        }

        Vector3 Center(const GameplayCapsule& capsule)
        {
            return capsule.m_Feet + Vector3::UpVector() * (capsule.m_Height * 0.5);
        }

        // Translating a vertical capsule against a box reduces to translating its center sphere
        // against the box extended by the capsule segment along Z.
        Box ReduceCapsule(const GameplayCapsule& capsule, const Box& box)
        {
            const auto extension =
                Vector3::UpVector() * (capsule.m_Height * 0.5 - capsule.m_Radius);
            return Box(box.Min() - extension, box.Max() + extension);
        }

        std::pair<Vector3, double> ContactNormal(const Vector3& center, const Box& box)
        {
            const auto offset = center - Ant::Math::ClosestPointOnBox(center, box);
            const double distance = offset.Length();
            if (distance > ContactTolerance)
                return {offset / distance, distance};

            const std::array<std::pair<Vector3, double>, 6> faces{
                std::pair{Vector3::BackwardVector(), center.X() - box.Min().X()},
                std::pair{Vector3::ForwardVector(), box.Max().X() - center.X()},
                std::pair{Vector3::LeftVector(), center.Y() - box.Min().Y()},
                std::pair{Vector3::RightVector(), box.Max().Y() - center.Y()},
                std::pair{Vector3::DownVector(), center.Z() - box.Min().Z()},
                std::pair{Vector3::UpVector(), box.Max().Z() - center.Z()},
            };
            const auto face =
                std::ranges::min_element(faces, {}, &std::pair<Vector3, double>::second);
            return {face->first, -face->second};
        }

        std::optional<GameplayHit> SweepBox(const GameplayCapsule& capsule, const Vector3& delta,
                                            const Box& bounds, const GameplayCollider& collider)
        {
            const auto expanded = ReduceCapsule(capsule, bounds);
            const auto start = Center(capsule);
            double time = 0;
            for (int iteration = 0; iteration < 48; ++iteration)
            {
                const auto center = start + delta * time;
                const auto [normal, distance] = ContactNormal(center, expanded);
                const auto separation = distance - capsule.m_Radius;
                const auto closingSpeed = -delta.Dot(normal);
                if (separation <= ContactTolerance)
                {
                    if (separation < -ContactTolerance || closingSpeed > ContactTolerance)
                    {
                        const auto spherePoint = center - normal * capsule.m_Radius;
                        return GameplayHit{collider.m_Actor,
                                           collider.m_Kind,
                                           time,
                                           Ant::Math::ClosestPointOnBox(spherePoint, bounds),
                                           normal,
                                           std::max(0.0, -separation)};
                    }
                    return std::nullopt;
                }
                if (closingSpeed <= ContactTolerance)
                    return std::nullopt;
                // The closest-point normal defines a supporting plane of this convex shape.
                time += separation / closingSpeed;
                if (time > 1)
                    return std::nullopt;
            }
            return std::nullopt;
        }
    } // namespace

    void GameplayQueries::SetColliders(std::vector<GameplayCollider> colliders)
    {
        m_Colliders = std::move(colliders);
    }

    bool GameplayQueries::SetBlocking(Ant::Scene::ActorHandle actor, bool enabled)
    {
        bool found = false;
        for (auto& collider : m_Colliders)
        {
            if (collider.m_Actor == actor && collider.m_Kind == CollisionKind::Block)
            {
                collider.m_bEnabled = enabled;
                found = true;
            }
        }
        return found;
    }

    std::optional<GameplayHit> GameplayQueries::Raycast(const Vector3& origin,
                                                        const Vector3& direction, double distance,
                                                        std::uint8_t kinds,
                                                        Ant::Scene::ActorHandle ignored) const
    {
        std::optional<GameplayHit> nearest;
        const Ant::Math::Ray ray(origin, direction);
        for (const auto& collider : m_Colliders)
        {
            if (!(kinds & static_cast<std::uint8_t>(collider.m_Kind)))
                continue;
            const auto bounds = Bounds(m_World, collider, ignored);
            if (!bounds)
                continue;
            const auto result =
                Ant::Math::RaycastBox(ray, *bounds, nearest ? nearest->m_Time : distance);
            if (result.Hit &&
                (!nearest || result.Time < nearest->m_Time ||
                 (result.Time == nearest->m_Time && collider.m_Kind == CollisionKind::Interact &&
                  nearest->m_Kind != CollisionKind::Interact)))
            {
                nearest = GameplayHit{collider.m_Actor, collider.m_Kind, result.Time, result.Point,
                                      result.Normal};
            }
        }
        return nearest;
    }

    std::optional<GameplayHit> GameplayQueries::SweepCapsule(const GameplayCapsule& capsule,
                                                             const Vector3& delta,
                                                             Ant::Scene::ActorHandle ignored) const
    {
        std::optional<GameplayHit> nearest;
        for (const auto& collider : m_Colliders)
        {
            if (collider.m_Kind != CollisionKind::Block)
                continue;
            if (const auto bounds = Bounds(m_World, collider, ignored))
            {
                const auto hit = SweepBox(capsule, delta, *bounds, collider);
                if (hit && (!nearest || hit->m_Time < nearest->m_Time ||
                            (hit->m_Time == nearest->m_Time &&
                             hit->m_Penetration > nearest->m_Penetration)))
                {
                    nearest = hit;
                }
            }
        }
        return nearest;
    }

    std::vector<Ant::Scene::ActorHandle> GameplayQueries::OverlapTriggers(
        const GameplayCapsule& capsule, Ant::Scene::ActorHandle ignored) const
    {
        std::vector<Ant::Scene::ActorHandle> result;
        const auto center = Center(capsule);
        for (const auto& collider : m_Colliders)
        {
            if (collider.m_Kind != CollisionKind::Trigger)
                continue;
            if (const auto bounds = Bounds(m_World, collider, ignored))
            {
                if (Ant::Math::SphereAABBIntersection(center, capsule.m_Radius * capsule.m_Radius,
                                                      ReduceCapsule(capsule, *bounds)) &&
                    std::ranges::find(result, collider.m_Actor) == result.end())
                    result.push_back(collider.m_Actor);
            }
        }
        return result;
    }
} // namespace Ant::Game
