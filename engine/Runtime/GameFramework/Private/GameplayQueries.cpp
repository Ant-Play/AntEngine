#include "GameplayQueries.h"

#include "Actor.h"
#include "HeightfieldColliderComponent.h"
#include "HeightfieldQueries.h"
#include "Intersection/GeometryQueries.h"
#include "RenderAssetResolver.h"
#include "World.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <span>
#include <utility>

namespace Ant::Game
{
    namespace
    {
        using Ant::Math::Box;
        using Ant::Math::Vector3;
        using Ant::Scene::BoxColliderComponent;
        using Ant::Scene::WorldColliderBox;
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

        bool IsValidCapsule(const GameplayCapsule& capsule)
        {
            return !capsule.m_Feet.ContainsNaN() && std::isfinite(capsule.m_Radius) &&
                   std::isfinite(capsule.m_Height) && capsule.m_Radius >= 0 &&
                   capsule.m_Height * 0.5 >= capsule.m_Radius;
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
                                            const Box& bounds, GameplayHit hit)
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
                        hit.m_Time = time;
                        hit.m_Point = Ant::Math::ClosestPointOnBox(spherePoint, bounds);
                        hit.m_Normal = normal;
                        hit.m_Penetration = std::max(0.0, -separation);
                        return hit;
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

        struct HullPlane
        {
            Vector3 m_Normal;
            double m_Extent = 0;
        };

        // A box swept by the capsule's vertical spine is a zonotope with four generators.
        // Its paired support planes come from the cross products of generator directions.
        class CapsuleHull
        {
          public:
            CapsuleHull(const WorldColliderBox& box, double spineHalfLength)
                : m_Generators{box.m_HalfAxes[0], box.m_HalfAxes[1], box.m_HalfAxes[2],
                               Vector3(0, 0, spineHalfLength)}
            {
                std::array<Vector3, 4> directions;
                std::size_t count = spineHalfLength > 0 ? 4 : 3;
                for (std::size_t axis = 0; axis < count; ++axis)
                {
                    const auto generator = m_Generators[axis];
                    const auto length = std::hypot(generator.X(), generator.Y(), generator.Z());
                    directions[axis] = generator / length;
                    m_Tolerance += length * 1e-13;
                }
                for (std::size_t first = 0; first + 1 < count; ++first)
                {
                    for (std::size_t second = first + 1; second < count; ++second)
                    {
                        const auto cross = directions[first].Cross(directions[second]);
                        const auto length = cross.Length();
                        if (length <= 1e-14)
                            continue;
                        const auto normal = cross / length;
                        double extent = 0;
                        for (const auto generator : m_Generators)
                            extent += std::abs(normal.Dot(generator));
                        m_Planes[m_PlaneCount++] = {normal, extent};
                    }
                }
            }

            [[nodiscard]] std::span<const HullPlane> Planes() const
            {
                return {m_Planes.data(), m_PlaneCount};
            }

            struct Contact
            {
                Vector3 m_Normal;
                double m_Distance;
            };

            [[nodiscard]] Contact FindContact(const Vector3& point) const
            {
                Contact nearestPlane{{}, -std::numeric_limits<double>::infinity()};
                for (const auto& plane : Planes())
                {
                    const auto projection = plane.m_Normal.Dot(point);
                    const auto separation = std::abs(projection) - plane.m_Extent;
                    if (separation > nearestPlane.m_Distance)
                        nearestPlane = {plane.m_Normal * (projection < 0 ? -1 : 1), separation};
                }
                if (nearestPlane.m_Distance <= 0)
                    return nearestPlane;

                // A valid perpendicular face projection is the closest point of the hull.
                // If none is valid, the closest point belongs to an edge or a vertex.
                for (const auto& plane : Planes())
                {
                    const auto projection = plane.m_Normal.Dot(point);
                    const auto separation = std::abs(projection) - plane.m_Extent;
                    if (separation <= 0)
                        continue;
                    const auto normal = plane.m_Normal * (projection < 0 ? -1 : 1);
                    const auto candidate = point - normal * separation;
                    if (std::ranges::all_of(Planes(), [&](const HullPlane& face) {
                            return std::abs(face.m_Normal.Dot(candidate)) <= face.m_Extent + m_Tolerance;
                        }))
                        return {normal, separation};
                }

                Vector3 bestOffset;
                double bestDistance = std::numeric_limits<double>::infinity();
                for (std::size_t axis = 0; axis < m_Generators.size(); ++axis)
                {
                    const auto direction = m_Generators[axis];
                    const auto lengthSquared = direction.LengthSquared();
                    if (lengthSquared == 0)
                        continue;
                    // Every hull edge is covered by segments with one free generator;
                    // the other generators take the signs of its supporting plane.
                    const auto axisBit = std::size_t{1} << axis;
                    for (std::size_t signs = 0; signs < 16; ++signs)
                    {
                        if (signs & axisBit)
                            continue;
                        Vector3 middle;
                        for (std::size_t other = 0; other < m_Generators.size(); ++other)
                        {
                            if (other != axis)
                                middle = middle + m_Generators[other] *
                                    ((signs & (std::size_t{1} << other)) ? 1 : -1);
                        }
                        const auto fromMiddle = point - middle;
                        const auto along = std::clamp(fromMiddle.Dot(direction) / lengthSquared, -1.0, 1.0);
                        const auto offset = fromMiddle - direction * along;
                        const auto distance = offset.LengthSquared();
                        if (distance < bestDistance)
                        {
                            bestDistance = distance;
                            bestOffset = offset;
                        }
                    }
                }
                if (bestDistance <= m_Tolerance * m_Tolerance)
                    return nearestPlane;
                const auto distance = std::sqrt(bestDistance);
                return {bestOffset / distance, distance};
            }

          private:
            std::array<Vector3, 4> m_Generators;
            std::array<HullPlane, 6> m_Planes;
            std::size_t m_PlaneCount = 0;
            double m_Tolerance = 0;
        };

        std::optional<GameplayHit> RaycastAffineBox(const Ant::Math::Ray& ray, double distance,
                                                    const WorldColliderBox& box, GameplayHit hit)
        {
            if (ray.Direction().IsNearlyZero() || distance < 0)
                return std::nullopt;
            const CapsuleHull hull(box, 0);
            const auto origin = ray.Origin() - box.m_Center;
            double enter = 0;
            double exit = std::numeric_limits<double>::infinity();
            Vector3 exitNormal;
            bool inside = true;
            for (const auto& plane : hull.Planes())
            {
                const auto projection = plane.m_Normal.Dot(origin);
                const auto speed = plane.m_Normal.Dot(ray.Direction());
                const auto within = std::abs(projection) <= plane.m_Extent;
                inside &= within;
                if (std::abs(speed) < 1e-14)
                {
                    if (!within)
                        return std::nullopt;
                    continue;
                }
                const auto normal = plane.m_Normal * (speed < 0 ? -1 : 1);
                const auto projectedOrigin = normal.Dot(origin);
                const auto near = (-plane.m_Extent - projectedOrigin) / std::abs(speed);
                const auto far = (plane.m_Extent - projectedOrigin) / std::abs(speed);
                if (near > enter)
                {
                    enter = near;
                    hit.m_Normal = -normal;
                }
                if (far < exit)
                {
                    exit = far;
                    exitNormal = normal;
                }
                if (enter > exit || enter > distance)
                    return std::nullopt;
            }
            hit.m_Time = enter;
            hit.m_Point = ray.PointAt(enter);
            if (inside)
                hit.m_Normal = exitNormal;
            return hit;
        }

        Vector3 AabbHalfExtents(const WorldColliderBox& box)
        {
            Vector3 total;
            for (const auto axis : box.m_HalfAxes)
                total = total + Vector3(std::abs(axis.X()), std::abs(axis.Y()), std::abs(axis.Z()));
            return total;
        }

        bool AxisAligned(const WorldColliderBox& box) noexcept
        {
            // Only an exact signed coordinate axis qualifies. Rotated or sheared
            // boxes keep the affine narrow phase, irrespective of their AABB.
            return std::ranges::all_of(box.m_HalfAxes, [](const Vector3& axis) {
                return static_cast<unsigned>(axis.X() != 0) + static_cast<unsigned>(axis.Y() != 0) +
                       static_cast<unsigned>(axis.Z() != 0) == 1;
            });
        }

        Box AxisBounds(const WorldColliderBox& box)
        {
            const auto extents = AabbHalfExtents(box);
            return {box.m_Center - extents, box.m_Center + extents};
        }

        // GeometryCore's index stores float bounds. Round outwards after including the contact
        // tolerance. Keep very large or unbounded queries on the double-precision reference path.
        std::optional<Ant::Math::Boxf> SearchBounds(const Vector3& a, const Vector3& b,
                                                    const Vector3& padding = {})
        {
            const auto low = [](double x, double y, double pad) {
                return std::min(x, y) - pad - ContactTolerance;
            };
            const auto high = [](double x, double y, double pad) {
                return std::max(x, y) + pad + ContactTolerance;
            };
            const Vector3 lo(low(a.X(), b.X(), padding.X()), low(a.Y(), b.Y(), padding.Y()),
                             low(a.Z(), b.Z(), padding.Z()));
            const Vector3 hi(high(a.X(), b.X(), padding.X()), high(a.Y(), b.Y(), padding.Y()),
                             high(a.Z(), b.Z(), padding.Z()));
            constexpr auto limit = std::numeric_limits<float>::max() / 8.0f;
            if (a.ContainsNaN() || b.ContainsNaN() ||
                !(lo.X() >= -limit && lo.Y() >= -limit && lo.Z() >= -limit &&
                  hi.X() <= limit && hi.Y() <= limit && hi.Z() <= limit))
                return std::nullopt;
            using Ant::Math::Vector3f;
            const auto outward = [](double v, float direction) {
                return std::nextafter(static_cast<float>(v), direction);
            };
            return Ant::Math::Boxf(
                Vector3f(outward(lo.X(), -limit), outward(lo.Y(), -limit), outward(lo.Z(), -limit)),
                Vector3f(outward(hi.X(), limit), outward(hi.Y(), limit), outward(hi.Z(), limit)));
        }

        std::optional<Ant::Math::Boxf> CapsuleBounds(const GameplayCapsule& capsule, const Vector3& delta)
        {
            const auto center = Center(capsule);
            return SearchBounds(center, center + delta,
                {capsule.m_Radius, capsule.m_Radius, capsule.m_Height * 0.5});
        }

        bool CouldSweepBox(const Vector3& start, const Vector3& delta, const GameplayCapsule& capsule,
                           const WorldColliderBox& box)
        {
            const auto extents = AabbHalfExtents(box) +
                Vector3(capsule.m_Radius + ContactTolerance, capsule.m_Radius + ContactTolerance,
                        capsule.m_Height * 0.5 + ContactTolerance);
            const auto end = start + delta;
            return std::min(start.X(), end.X()) <= extents.X() &&
                   std::max(start.X(), end.X()) >= -extents.X() &&
                   std::min(start.Y(), end.Y()) <= extents.Y() &&
                   std::max(start.Y(), end.Y()) >= -extents.Y() &&
                   std::min(start.Z(), end.Z()) <= extents.Z() &&
                   std::max(start.Z(), end.Z()) >= -extents.Z();
        }

        Vector3 PointOnBox(const WorldColliderBox& box, const Vector3& hullPoint, double spineHalfLength)
        {
            // The contact on the expanded hull differs from a point on the original box
            // by a translation along the capsule's spine. Clip that interval to the box.
            const CapsuleHull original(box, 0);
            double first = -spineHalfLength;
            double last = spineHalfLength;
            for (const auto& plane : original.Planes())
            {
                const auto speed = plane.m_Normal.Z();
                if (std::abs(speed) < 1e-14)
                    continue;
                const auto projection = plane.m_Normal.Dot(hullPoint);
                const auto t0 = (-plane.m_Extent - projection) / speed;
                const auto t1 = (plane.m_Extent - projection) / speed;
                first = std::max(first, std::min(t0, t1));
                last = std::min(last, std::max(t0, t1));
            }
            const auto shift = first <= last ? std::clamp(0.0, first, last)
                                             : std::clamp((first + last) * 0.5, -spineHalfLength, spineHalfLength);
            return box.m_Center + hullPoint + Vector3(0, 0, shift);
        }

        std::optional<GameplayHit> SweepAffineBox(const GameplayCapsule& capsule, const Vector3& delta,
                                                  const WorldColliderBox& box, GameplayHit hit)
        {
            const auto start = Center(capsule) - box.m_Center;
            if (!CouldSweepBox(start, delta, capsule, box))
                return std::nullopt;
            const auto spineHalfLength = capsule.m_Height * 0.5 - capsule.m_Radius;
            const CapsuleHull hull(box, spineHalfLength);
            double time = 0;
            for (int iteration = 0; iteration < 48; ++iteration)
            {
                const auto center = start + delta * time;
                const auto [normal, distance] = hull.FindContact(center);
                const auto separation = distance - capsule.m_Radius;
                const auto closingSpeed = -delta.Dot(normal);
                if (separation <= ContactTolerance)
                {
                    if (separation >= -ContactTolerance && closingSpeed <= ContactTolerance)
                        return std::nullopt;
                    hit.m_Time = time;
                    hit.m_Normal = normal;
                    hit.m_Penetration = std::max(0.0, -separation);
                    hit.m_Point = PointOnBox(box, center - normal * distance, spineHalfLength);
                    return hit;
                }
                if (closingSpeed <= ContactTolerance)
                    return std::nullopt;
                // The nearest-point normal gives a support plane. Advance to where the
                // translating sphere meets that plane, then recompute the contact.
                time += separation / closingSpeed;
                if (time > 1)
                    return std::nullopt;
            }
            return std::nullopt;
        }
    } // namespace

    void GameplayQueries::SetColliders(std::vector<GameplayCollider> colliders)
    {
        std::map<ActorKey, std::uint8_t> roles;
        for (const auto& collider : colliders)
            roles[GetActorKey(collider.m_Actor)] |= static_cast<std::uint8_t>(collider.m_Kind);
        m_LegacyRoles.swap(roles);
        m_Colliders = std::move(colliders);
        m_NativeColliders.clear();
        for (auto& index : m_Indices)
            index.m_bDirty = true;
        m_NativeCursor = {};
    }

    GameplayQueries::ActorKey GameplayQueries::GetActorKey(Ant::Scene::ActorHandle actor) noexcept
    {
        return {actor.m_Index, actor.m_Generation};
    }

    bool GameplayQueries::HasLegacyRole(const ActorKey& actor, CollisionKind kind) const
    {
        const auto legacy = m_LegacyRoles.find(actor);
        return legacy != m_LegacyRoles.end() && (legacy->second & static_cast<std::uint8_t>(kind));
    }

    void GameplayQueries::RefreshNativeActor(Ant::Scene::ActorHandle handle) const
    {
        const auto key = GetActorKey(handle);
        const auto previous = m_NativeColliders.find(key);
        std::vector<NativeCollider> next;
        const auto* actor = m_World.ResolveActor(handle);
        if (actor && !actor->IsPendingKill())
        {
            actor->ForEachComponent([&](const Ant::Scene::ActorComponent& component) {
                const auto* native = dynamic_cast<const BoxColliderComponent*>(&component);
                const auto* heightfield = dynamic_cast<const Ant::Scene::HeightfieldColliderComponent*>(&component);
                if (!native && !heightfield)
                    return;
                NativeCollider entry{
                    .m_Handle = component.GetHandle(),
                    .m_Id = component.GetSceneObjectId(),
                    .m_Kind = native ? native->GetSettings().m_Kind : CollisionKind::Block,
                    .m_bActive = component.IsActive(),
                };
                if (previous != m_NativeColliders.end())
                {
                    const auto old = std::ranges::find(previous->second, entry.m_Handle,
                                                       &NativeCollider::m_Handle);
                    if (old != previous->second.end() && old->m_Id == entry.m_Id &&
                        old->m_Kind == entry.m_Kind)
                        entry.m_bBlockingEnabled = old->m_bBlockingEnabled;
                }
                if (heightfield)
                {
                    entry.m_Heightfield = NativeHeightfield{heightfield->GetLoadedHeightfieldHandle(),
                        heightfield->GetWorldTransform().ToMatrixWithScale()};
                    if (heightfield->GetHeightfieldReference().IsValid() && !entry.m_Heightfield->m_Handle.IsValid())
                        entry.m_Error = "heightfield reference is not bound";
                    else if (entry.m_Heightfield->m_Handle.IsValid() &&
                             !Private::IsQueryableHeightfieldTransform(entry.m_Heightfield->m_ToWorld))
                        entry.m_Error = "heightfield transform must be finite and invertible";
                }
                else
                {
                    const auto box = Ant::Scene::ResolveBoxCollider(*native);
                    if (box)
                    {
                        entry.m_Box = box.GetValue();
                        entry.m_bAxisAligned = AxisAligned(*entry.m_Box);
                    }
                    else
                        entry.m_Error = box.GetError();
                }
                next.push_back(entry);
            });
        }
        if (previous != m_NativeColliders.end())
            m_Indices[Partition(previous->second.size())].m_bDirty = true;
        if (!next.empty())
        {
            m_Indices[Partition(next.size())].m_bDirty = true;
            m_NativeColliders.insert_or_assign(key, std::move(next));
        }
        else if (previous != m_NativeColliders.end())
            m_NativeColliders.erase(previous);
    }

    void GameplayQueries::RefreshNative() const
    {
        const auto& journal = m_World.GetChangeJournal();
        const auto current = journal.GetCursor();
        if (current.m_World == m_NativeCursor.m_World && current.m_Epoch == m_NativeCursor.m_Epoch &&
            current.m_Sequence == m_NativeCursor.m_Sequence)
            return;

        m_DirtyActors.clear();
        if (journal.VisitSince(m_NativeCursor, [&](Ant::Scene::ActorHandle actor) {
                m_DirtyActors.push_back(GetActorKey(actor));
            }))
        {
            std::ranges::sort(m_DirtyActors);
            m_DirtyActors.erase(std::unique(m_DirtyActors.begin(), m_DirtyActors.end()), m_DirtyActors.end());
            for (const auto& [index, generation] : m_DirtyActors)
                RefreshNativeActor({index, generation});
        }
        else
        {
            for (auto& index : m_Indices)
                index.m_bDirty = true;
            m_World.ForEachActor([&](const Ant::Scene::Actor& actor) {
                RefreshNativeActor(actor.GetHandle());
            });
            std::erase_if(m_NativeColliders, [&](const auto& item) {
                const auto& [index, generation] = item.first;
                const auto* actor = m_World.ResolveActor({index, generation});
                return !actor || actor->IsPendingKill();
            });
        }
        m_NativeCursor = current;
    }

    std::vector<std::string> GameplayQueries::CollectColliderDiagnostics() const
    {
        RefreshNative();
        std::vector<std::string> diagnostics;
        for (const auto& [key, colliders] : m_NativeColliders)
        {
            const auto* actor = m_World.ResolveActor({key.first, key.second});
            if (!actor || actor->IsPendingKill())
                continue;
            for (const auto& collider : colliders)
            {
                if (collider.m_Heightfield)
                {
                    if (!collider.m_Error.empty())
                        diagnostics.push_back("actor " + actor->GetSceneObjectId().ToString() +
                            " HeightfieldColliderComponent " + collider.m_Id.ToString() + " " +
                            std::string(collider.m_Error));
                    continue;
                }
                const auto actorId = [&] {
                    return "actor " + actor->GetSceneObjectId().ToString() + " BoxColliderComponent " +
                        collider.m_Id.ToString() + " ";
                };
                if (HasLegacyRole(key, collider.m_Kind))
                    diagnostics.push_back(actorId() + "has a duplicate " +
                        std::string(Ant::Scene::CollisionKindName(collider.m_Kind)) +
                        " collider in Game/gameplay.json; remove the matching sidecar record or native component");
                if (!collider.m_Error.empty())
                    diagnostics.push_back(Ant::Scene::FormatBoxColliderDiagnostic(
                        actor->GetSceneObjectId(), collider.m_Id, collider.m_Error));
            }
        }
        return diagnostics;
    }

    void GameplayQueries::BuildIndex(std::size_t partition) const
    {
        auto& index = m_Indices[partition];
        std::vector<Ant::Math::StaticAABBTree::Entry> entries;
        index.m_Shapes.clear();
        index.m_AlwaysCheck.clear();
        for (const auto& [key, colliders] : m_NativeColliders)
        {
            if (Partition(colliders.size()) != partition)
                continue;
            for (std::size_t i = 0; i != colliders.size(); ++i)
            {
                const auto& shape = colliders[i];
                if (!shape.m_bActive || !shape.m_Error.empty())
                    continue;
                if (shape.m_Box)
                {
                    const auto box = AxisBounds(*shape.m_Box);
                    if (const auto volume = SearchBounds(box.Min(), box.Max()))
                    {
                        entries.push_back({index.m_Shapes.size(), *volume, static_cast<std::uint32_t>(shape.m_Kind)});
                        index.m_Shapes.emplace_back(key, i);
                        continue;
                    }
                }
                // Heightfields already clip to the local tile and select cells. Never cache
                // resolved streamed assets or assume their bounds survive a reimport.
                index.m_AlwaysCheck.emplace_back(key, i);
            }
        }
        index.m_Tree.Build(entries);
        index.m_bDirty = false;
        ++m_Statistics.m_IndexBuilds;
    }

    template <typename Visitor>
    void GameplayQueries::VisitColliders(std::uint8_t kinds, Ant::Scene::ActorHandle ignored,
                                        std::optional<Ant::Math::Boxf> volume, Visitor&& visit) const
    {
        for (const auto& collider : m_Colliders)
        {
            if (!(kinds & static_cast<std::uint8_t>(collider.m_Kind)))
                continue;
            if (const auto bounds = Bounds(m_World, collider, ignored))
            {
                ++m_Statistics.m_VisitedShapes;
                visit(GameplayHit{.m_Actor = collider.m_Actor, .m_Kind = collider.m_Kind},
                      &*bounds, nullptr, nullptr);
            }
        }
        RefreshNative();
        const auto consider = [&](const ActorKey& key, const NativeCollider& collider) {
            const Ant::Scene::ActorHandle actor(key.first, key.second);
            if (actor == ignored || !(kinds & static_cast<std::uint8_t>(collider.m_Kind)) ||
                !collider.m_bActive || !collider.m_bBlockingEnabled)
                return;
            auto hit = GameplayHit{.m_Actor = actor, .m_Kind = collider.m_Kind, .m_Component = collider.m_Handle};
            if (collider.m_Heightfield)
            {
                if (m_Assets && collider.m_Error.empty() && collider.m_Heightfield->m_Handle.IsValid())
                {
                    ++m_Statistics.m_VisitedShapes;
                    visit(hit, nullptr, nullptr, &*collider.m_Heightfield);
                }
                return;
            }
            if (!collider.m_Box || HasLegacyRole(key, collider.m_Kind))
                return;
            ++m_Statistics.m_VisitedShapes;
            if (collider.m_bAxisAligned)
            {
                const auto bounds = AxisBounds(*collider.m_Box);
                visit(hit, &bounds, nullptr, nullptr);
            }
            else
                visit(hit, nullptr, &*collider.m_Box, nullptr);
        };
        if (m_Search == Search::Exhaustive || !volume)
        {
            for (const auto& [key, colliders] : m_NativeColliders)
                for (const auto& shape : colliders)
                    consider(key, shape);
            return;
        }

        ++m_Statistics.m_IndexedQueries;
        m_Candidates.clear();
        for (std::size_t p = 0; p != m_Indices.size(); ++p)
        {
            const auto& index = m_Indices[p];
            if (index.m_bDirty)
                BuildIndex(p);
            index.m_Tree.Visit(*volume, [&](std::uint64_t id, const Ant::Math::Boxf&) {
                m_Candidates.push_back(index.m_Shapes[id]);
                return true;
            }, {.IncludeMask = kinds});
            m_Candidates.insert(m_Candidates.end(), index.m_AlwaysCheck.begin(), index.m_AlwaysCheck.end());
        }
        // Restore actor/component order for ties, overlapping triggers and interaction priority.
        std::ranges::sort(m_Candidates);
        for (const auto& [key, slot] : m_Candidates)
            consider(key, m_NativeColliders.at(key)[slot]);
    }

    bool GameplayQueries::IsBlocking(Ant::Scene::ActorHandle actor, Ant::Scene::ComponentHandle component) const
    {
        RefreshNative();
        const auto group = m_NativeColliders.find(GetActorKey(actor));
        if (group == m_NativeColliders.end()) return false;
        const auto shape = std::ranges::find(group->second, component, &NativeCollider::m_Handle);
        return shape != group->second.end() && shape->m_bActive && shape->m_bBlockingEnabled &&
               shape->m_Kind == CollisionKind::Block && shape->m_Error.empty() &&
               (shape->m_Heightfield || !HasLegacyRole(group->first, shape->m_Kind));
    }

    bool GameplayQueries::SetBlocking(Ant::Scene::ActorHandle actor, bool enabled)
    {
        const auto* target = m_World.ResolveActor(actor);
        if (!target || target->IsPendingKill())
            return false;
        bool found = false;
        for (auto& collider : m_Colliders)
        {
            if (collider.m_Actor == actor && collider.m_Kind == CollisionKind::Block)
            {
                collider.m_bEnabled = enabled;
                found = true;
            }
        }
        RefreshNative();
        if (const auto native = m_NativeColliders.find(GetActorKey(actor)); native != m_NativeColliders.end())
        {
            for (auto& collider : native->second)
            {
                if (collider.m_Kind == CollisionKind::Block)
                {
                    collider.m_bBlockingEnabled = enabled;
                    found = true;
                }
            }
        }
        return found;
    }

    std::optional<GameplayHit> GameplayQueries::Raycast(const Vector3& origin,
                                                        const Vector3& direction, double distance,
                                                        std::uint8_t kinds,
                                                        Ant::Scene::ActorHandle ignored) const
    {
        if (origin.ContainsNaN() || direction.ContainsNaN() || std::isnan(distance))
            return std::nullopt;
        std::optional<GameplayHit> nearest;
        const Ant::Math::Ray ray(origin, direction);
        const auto volume = std::isfinite(distance) ? SearchBounds(origin, ray.PointAt(distance)) : std::nullopt;
        VisitColliders(kinds, ignored, volume, [&](GameplayHit hit, const Box* legacy, const WorldColliderBox* box,
                                           const NativeHeightfield* heightfield) {
            const auto range = nearest ? nearest->m_Time : distance;
            if (legacy)
            {
                const auto result = Ant::Math::RaycastBox(ray, *legacy, range);
                if (!result.Hit)
                    return;
                hit.m_Time = result.Time;
                hit.m_Normal = result.Normal;
                hit.m_Point = result.Point;
            }
            else if (box)
            {
                const auto result = RaycastAffineBox(ray, range, *box, hit);
                if (!result)
                    return;
                hit = *result;
            }
            else
            {
                const auto asset = m_Assets->ResolveHeightfield(heightfield->m_Handle);
                if (!asset)
                    return;
                const auto result = Private::RaycastHeightfield(*asset, heightfield->m_ToWorld, ray, range, hit);
                if (!result)
                    return;
                hit = *result;
            }
            if (!nearest || hit.m_Time < nearest->m_Time ||
                (hit.m_Time == nearest->m_Time && hit.m_Kind == CollisionKind::Interact &&
                 nearest->m_Kind != CollisionKind::Interact))
                nearest = hit;
        });
        return nearest;
    }

    std::optional<Vector3> GameplayQueries::InteractionCenter(Ant::Scene::ActorHandle actor, const Vector3& from) const
    {
        if (!actor.IsValid()) return std::nullopt;
        std::optional<Vector3> nearest;
        VisitColliders(static_cast<std::uint8_t>(CollisionKind::Interact), {}, std::nullopt,
            [&](GameplayHit hit, const Box* legacy, const WorldColliderBox* box, const NativeHeightfield*) {
                if (hit.m_Actor != actor) return;
                const auto center = legacy ? legacy->Center() : box->m_Center;
                if (!nearest || (center - from).LengthSquared() < (*nearest - from).LengthSquared()) nearest = center;
            });
        return nearest;
    }

    std::optional<GameplayHit> GameplayQueries::SweepCapsule(const GameplayCapsule& capsule,
                                                             const Vector3& delta,
                                                             Ant::Scene::ActorHandle ignored) const
    {
        if (!IsValidCapsule(capsule) || delta.ContainsNaN())
            return std::nullopt;
        std::optional<GameplayHit> nearest;
        VisitColliders(static_cast<std::uint8_t>(CollisionKind::Block), ignored, CapsuleBounds(capsule, delta),
                       [&](GameplayHit candidate, const Box* legacy, const WorldColliderBox* box,
                           const NativeHeightfield* heightfield) {
            std::optional<GameplayHit> hit;
            if (heightfield)
            {
                if (const auto asset = m_Assets->ResolveHeightfield(heightfield->m_Handle))
                    hit = Private::SweepHeightfield(*asset, heightfield->m_ToWorld, capsule, delta,
                        nearest ? nearest->m_Time : 1.0, candidate);
            }
            else
                hit = legacy ? SweepBox(capsule, delta, *legacy, candidate)
                             : SweepAffineBox(capsule, delta, *box, candidate);
            if (hit && (!nearest || hit->m_Time < nearest->m_Time ||
                        (hit->m_Time == nearest->m_Time &&
                         (hit->m_Penetration > nearest->m_Penetration ||
                          (hit->m_Penetration == nearest->m_Penetration &&
                           nearest->m_HeightfieldNormal && !hit->m_HeightfieldNormal)))))
                nearest = hit;
        });
        return nearest;
    }

    bool GameplayQueries::ResolvePenetration(GameplayCapsule& capsule, double maxDistance,
                                             Ant::Scene::ActorHandle ignored) const
    {
        if (!IsValidCapsule(capsule) || !(maxDistance >= 0) || !std::isfinite(maxDistance))
            return false;
        auto trial = capsule;
        for (int i = 0; i < 9; ++i)
        {
            const auto contact = SweepCapsule(trial, {}, ignored);
            if (!contact)
            {
                capsule = trial;
                return true;
            }
            if (contact->m_Penetration <= 0 || contact->m_Normal.IsNearlyZero())
                return false;
            trial.m_Feet = trial.m_Feet + contact->m_Normal * (contact->m_Penetration + 0.001);
            if ((trial.m_Feet - capsule.m_Feet).LengthSquared() > maxDistance * maxDistance)
                return false;
        }
        return false;
    }

    std::optional<GameplayHit> GameplayQueries::FindWalkableGround(
        const GameplayCapsule& capsule, double distance, double minNormalZ,
        Ant::Scene::ActorHandle ignored, std::optional<double> maxStepSurfaceZ) const
    {
        if (!std::isfinite(distance) || distance < 0 || !std::isfinite(minNormalZ) ||
            (maxStepSurfaceZ && !std::isfinite(*maxStepSurfaceZ)))
            return std::nullopt;
        const auto up = Vector3::UpVector();
        const auto hit = SweepCapsule(capsule, up * -distance, ignored);
        if (!hit || (maxStepSurfaceZ && hit->m_Point.Z() > *maxStepSurfaceZ + ContactTolerance) ||
            (hit->m_HeightfieldNormal && hit->m_HeightfieldNormal->Z() < minNormalZ))
            return std::nullopt;
        if (hit->m_Normal.Z() >= minNormalZ)
            return hit;
        if (!maxStepSurfaceZ || hit->m_HeightfieldNormal || hit->m_Normal.Z() <= ContactTolerance)
            return std::nullopt;

        // The capsule can touch the rounded edge before its center moves far enough
        // over the tread to get a walkable contact normal. Verify the actual face.
        constexpr double FaceProbe = 1e-5;
        const auto face = Raycast(hit->m_Point + up * FaceProbe, -up, FaceProbe * 2,
            static_cast<std::uint8_t>(CollisionKind::Block), ignored);
        if (!face || face->m_Actor != hit->m_Actor || face->m_Component != hit->m_Component ||
            !face->m_Point.Equals(hit->m_Point, FaceProbe) || face->m_Normal.Z() < minNormalZ)
            return std::nullopt;
        return hit;
    }

    std::vector<Ant::Scene::ActorHandle> GameplayQueries::OverlapTriggers(
        const GameplayCapsule& capsule, Ant::Scene::ActorHandle ignored) const
    {
        std::vector<Ant::Scene::ActorHandle> result;
        if (!IsValidCapsule(capsule))
            return result;
        const auto center = Center(capsule);
        VisitColliders(static_cast<std::uint8_t>(CollisionKind::Trigger), ignored, CapsuleBounds(capsule, {}),
                       [&](GameplayHit candidate, const Box* legacy, const WorldColliderBox* box,
                           const NativeHeightfield*) {
            if (std::ranges::find(result, candidate.m_Actor) != result.end())
                return;
            if (legacy)
            {
                if (Ant::Math::SphereAABBIntersection(center, capsule.m_Radius * capsule.m_Radius,
                                                      ReduceCapsule(capsule, *legacy)))
                    result.push_back(candidate.m_Actor);
                return;
            }
            const auto relativeCenter = center - box->m_Center;
            if (!CouldSweepBox(relativeCenter, {}, capsule, *box))
                return;
            const CapsuleHull hull(*box, capsule.m_Height * 0.5 - capsule.m_Radius);
            if (hull.FindContact(relativeCenter).m_Distance <= capsule.m_Radius + ContactTolerance)
                result.push_back(candidate.m_Actor);
        });
        return result;
    }
} // namespace Ant::Game
