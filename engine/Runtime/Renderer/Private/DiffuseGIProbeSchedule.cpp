#include "DiffuseGIProbeSchedule.h"

#include "MeshShaderLayout.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <tuple>

namespace Ant::Render
{
    namespace
    {
        using Ant::Math::Box;
        using Ant::Math::Vector3;
        constexpr std::uint8_t FullProbeAge = 13;
        constexpr std::uint32_t ProbeIndexMask = 0xffffu;
        constexpr std::uint32_t BlendPreviousProbe = 1u << 31;
        constexpr std::uint32_t SecondaryOnlyProbe = 1u << 30;
        constexpr std::uint64_t SecondaryStaleHoldFrames = 8;
        constexpr std::uint64_t SecondaryStaleFadeFrames = 24;
        constexpr std::uint32_t UnassignedLight = ~0u;
        constexpr std::uint32_t OverflowContributors = 31u;

        std::uint32_t ContributionBit(std::uint32_t slot) noexcept
        {
            return 1u << (slot / DiffuseGILocalGroups);
        }

        std::uint32_t ProbeWeight(std::uint8_t age) noexcept
        {
            return age == 0 ? 0u : (age - 1u) * 255u / (FullProbeAge - 1u);
        }

        std::uint32_t SecondaryWeight(const GIProbeRecord& record, std::uint64_t frame) noexcept
        {
            auto weight = ProbeWeight(record.m_SecondaryAge) >> 2u;
            if (record.m_SecondaryPendingSince && frame - record.m_SecondaryPendingSince > SecondaryStaleHoldFrames)
            {
                const auto faded = frame - record.m_SecondaryPendingSince - SecondaryStaleHoldFrames;
                weight = static_cast<std::uint32_t>(weight * (SecondaryStaleFadeFrames - std::min(faded, SecondaryStaleFadeFrames)) /
                    SecondaryStaleFadeFrames);
            }
            return weight;
        }

        auto Identity(const GIProbeSource& source) noexcept
        {
            return std::tie(source.m_Id.m_Epoch, source.m_Id.m_Index, source.m_Id.m_Generation);
        }

        std::array<double, 3> Coordinates(Vector3 value) noexcept
        {
            return {value.X(), value.Y(), value.Z()};
        }

        struct GeometryChange
        {
            Box m_Bounds;
            bool m_bDiscardHistory = true;
            bool m_bSecondaryDirty = true;
        };

        std::vector<GeometryChange> ChangedBounds(
            const std::vector<GIProbeSource>& previous, const std::vector<GIProbeSource>& current,
            double spacing, DiffuseGIStats& stats, bool& refreshStaticHistory)
        {
            std::vector<GeometryChange> invalidated;
            auto a = previous.begin();
            auto b = current.begin();
            while (a != previous.end() || b != current.end())
            {
                if (b == current.end() || (a != previous.end() && Identity(*a) < Identity(*b)))
                {
                    refreshStaticHistory |= !a->m_bMoving;
                    invalidated.push_back({(a++)->m_Bounds});
                }
                else if (a == previous.end() || Identity(*b) < Identity(*a))
                {
                    refreshStaticHistory |= !b->m_bMoving && !b->m_bPending;
                    invalidated.push_back({(b++)->m_Bounds});
                }
                else
                {
                    if (a->m_Signature != b->m_Signature || a->m_bPending != b->m_bPending || a->m_bSkinned != b->m_bSkinned)
                    {
                        refreshStaticHistory |= !a->m_bMoving && !b->m_bMoving && !b->m_bPending;
                        const double rootMotion = (b->m_InstanceOrigin - a->m_InstanceOrigin).Length();
                        const bool comparablePose = a->m_bSkinned && b->m_bSkinned && !a->m_bPending && !b->m_bPending &&
                            a->m_SurfaceSignature == b->m_SurfaceSignature && rootMotion <= std::min(0.45, spacing * 0.5) &&
                            b->m_PoseMotion <= std::min(0.65, spacing * 0.75);
                        // Resubmitting exactly the same pose can still change its revision.
                        const bool secondaryDirty = !comparablePose || b->m_PoseMotion > 0 ||
                            a->m_TransformRevision != b->m_TransformRevision;
                        invalidated.push_back({a->m_Bounds, !comparablePose, secondaryDirty});
                        invalidated.push_back({b->m_Bounds, !comparablePose, secondaryDirty});
                        if (a->m_bSkinned && b->m_bSkinned)
                        {
                            if (comparablePose) ++stats.m_ContinuousPoseChanges;
                            else ++stats.m_DiscontinuousPoseChanges;
                        }
                    }
                    ++a;
                    ++b;
                }
            }
            return invalidated;
        }

        double DistanceToBoundsSquared(const Box& bounds, Vector3 point) noexcept
        {
            const auto p = Coordinates(point);
            const auto lo = Coordinates(bounds.Min());
            const auto hi = Coordinates(bounds.Max());
            double squaredDistance = 0;
            for (std::size_t axis = 0; axis < 3; ++axis)
            {
                const auto distance = p[axis] - std::clamp(p[axis], lo[axis], hi[axis]);
                squaredDistance += distance * distance;
            }
            return squaredDistance;
        }

        bool IntersectsSunPath(const Box& bounds, Vector3 point, Vector3 sunDirection, double margin, double length) noexcept
        {
            if (sunDirection.IsNearlyZero())
                return false;
            const auto p = Coordinates(point);
            const auto lo = Coordinates(bounds.Min());
            const auto hi = Coordinates(bounds.Max());
            const auto sun = Coordinates(sunDirection);
            double enter = 0;
            double exit = length;
            for (std::size_t axis = 0; axis < 3; ++axis)
            {
                const auto lower = lo[axis] - margin - p[axis];
                const auto upper = hi[axis] + margin - p[axis];
                if (std::abs(sun[axis]) < 1e-8)
                {
                    if (lower > 0 || upper < 0)
                        return false;
                    continue;
                }
                const auto a = lower / sun[axis];
                const auto b = upper / sun[axis];
                enter = std::max(enter, std::min(a, b));
                exit = std::min(exit, std::max(a, b));
                if (enter > exit)
                    return false;
            }
            return true;
        }

        bool AffectsProbe(const Box& bounds, Vector3 point, Vector3 sunDirection, double spacing) noexcept
        {
            const double radius = 2.5 * spacing;
            return DistanceToBoundsSquared(bounds, point) <= radius * radius ||
                IntersectsSunPath(bounds, point, sunDirection, spacing, std::max(8.0, 6 * spacing));
        }

        bool LocalLightLess(const GIProbeLocalLight& a, const GIProbeLocalLight& b) noexcept
        {
            if (a.m_WorldPosition != b.m_WorldPosition)
                return a.m_WorldPosition < b.m_WorldPosition;
            return std::memcmp(&a.m_Radiance, &b.m_Radiance, sizeof(PackedLocalLight)) < 0;
        }

        std::vector<GIProbeLocalLight> WorldLocalLights(std::span<const LocalLight> localLights)
        {
            std::vector<GIProbeLocalLight> sorted;
            sorted.reserve(localLights.size());
            for (const auto& light : localLights)
            {
                if (light.m_Intensity <= 0 || light.m_Range <= 0)
                    continue;
                // Keep the effective radiance parameters in their GPU representation and
                // the position in full world precision, independent of either render origin.
                sorted.push_back({Coordinates(light.m_Position), PackLocalLight(light, light.m_Position)});
            }
            std::ranges::sort(sorted, LocalLightLess);
            return sorted;
        }

        struct LocalLightChange
        {
            Vector3 m_Center;
            double m_RadiusSquared;
            double m_SecondaryRadiusSquared = 0;
            bool m_bHard = false;
        };

        std::vector<LocalLightChange> CompareLocalLights(const GIProbeHistory* previous,
            GIProbeSchedule& schedule, DiffuseGIStats& stats, double secondaryReach)
        {
            std::vector<LocalLightChange> changed;
            const auto before = previous ? std::span<const GIProbeLocalLight>(previous->m_LocalLights) :
                std::span<const GIProbeLocalLight>{};
            auto& after = schedule.m_History.m_LocalLights;
            std::array<std::uint32_t, DiffuseGILocalGroups> occupied{};
            // A probe can receive the light anywhere its primary ray hits within
            // the range sphere. Use both frame limits and allow for trace float rounding.
            const double bounceReach = std::max(previous ? previous->m_TraceDistance : 0.0,
                schedule.m_History.m_TraceDistance) + 0.01;
            const auto append = [&](const GIProbeLocalLight& light) {
                const auto& [x, y, z] = light.m_WorldPosition;
                const double radius = light.m_Radiance.m_PositionAndRange[3] + bounceReach;
                const double secondaryRadius = light.m_Radiance.m_PositionAndRange[3] + secondaryReach;
                changed.push_back({Vector3{x, y, z}, radius * radius, secondaryRadius * secondaryRadius});
            };
            auto a = before.begin();
            auto b = after.begin();
            while (a != before.end() || b != after.end())
            {
                if (b == after.end() || (a != before.end() && LocalLightLess(*a, *b)))
                {
                    append(*a);
                    const auto slot = (a++)->m_ContributionSlot;
                    schedule.m_RemovedLights[slot % DiffuseGILocalGroups] |= ContributionBit(slot);
                    ++stats.m_RemovedLocalLights;
                }
                else if (a == before.end() || LocalLightLess(*b, *a))
                {
                    if (previous)
                    {
                        append(*b);
                        ++stats.m_AddedLocalLights;
                    }
                    ++b;
                }
                else
                {
                    const auto slot = (a++)->m_ContributionSlot;
                    (b++)->m_ContributionSlot = slot;
                    occupied[slot % DiffuseGILocalGroups] |= ContributionBit(slot);
                }
            }
            // Reuse exact identity bits only after the render graph has erased old
            // contributions. If all exact IDs are occupied, share the reserved bit
            // in each group. Its invalidation is conservative and leaves other groups intact.
            constexpr auto capacity = DiffuseGILocalGroups * OverflowContributors;
            std::uint32_t next = 0;
            std::uint32_t overflow = 0;
            for (auto& light : after)
            {
                if (light.m_ContributionSlot != UnassignedLight)
                    continue;
                while (next < capacity && (occupied[next % DiffuseGILocalGroups] & ContributionBit(next)))
                    ++next;
                light.m_ContributionSlot = next < capacity ? next++ : capacity + (overflow++ % DiffuseGILocalGroups);
            }
            return changed;
        }

        std::vector<LocalLightChange> FindSecondaryLocalShadows(std::span<const GeometryChange> changed,
            std::span<const GIProbeLocalLight> lights, double secondaryReach)
        {
            std::vector<LocalLightChange> affected;
            if (changed.empty())
                return affected;
            for (const auto& light : lights)
            {
                const auto& [x, y, z] = light.m_WorldPosition;
                const Vector3 position{x, y, z};
                // A light-visibility segment is inside the light's range sphere.
                const double range = light.m_Radiance.m_PositionAndRange[3] + 0.01 + secondaryReach * 0.002;
                bool affectedByGeometry = false, hard = false;
                for (const auto& change : changed)
                {
                    if (!change.m_bSecondaryDirty || DistanceToBoundsSquared(change.m_Bounds, position) > range * range)
                        continue;
                    affectedByGeometry = true;
                    hard |= change.m_bDiscardHistory;
                    if (hard) break;
                }
                if (affectedByGeometry)
                {
                    const double radius = range + secondaryReach;
                    affected.push_back({position, radius * radius, 0, hard});
                }
            }
            return affected;
        }

        std::uint32_t Physical(std::array<std::uint32_t, 3> cell, const GIProbeGrid& grid) noexcept
        {
            for (std::size_t axis = 0; axis < 3; ++axis)
                cell[axis] = (cell[axis] + grid.m_PhysicalOffset[axis]) % grid.m_Size[axis];
            return (cell[2] * grid.m_Size[1] + cell[1]) * grid.m_Size[0] + cell[0];
        }

        std::uint32_t ProbeMortonIndex(std::uint32_t logical, const GIProbeGrid& grid) noexcept
        {
            const auto slice = grid.m_Size[0] * grid.m_Size[1];
            const std::array cell{logical % grid.m_Size[0], (logical % slice) / grid.m_Size[0], logical / slice};
            std::uint32_t key = 0;
            // Probe axes contain at most 17 cells. Each axis needs five bits.
            for (std::uint32_t bit = 0; bit < 5; ++bit)
                for (std::uint32_t axis = 0; axis < cell.size(); ++axis)
                    key |= ((cell[axis] >> bit) & 1u) << (3u * bit + axis);
            return key;
        }
    }

    PackedLocalLight GIProbeLocalLight::PackForTrace(Vector3 traceOrigin) const noexcept
    {
        auto packed = m_Radiance;
        const auto& [x, y, z] = m_WorldPosition;
        const auto relative = Vector3{x, y, z} - traceOrigin;
        packed.m_PositionAndRange[0] = static_cast<float>(relative.X());
        packed.m_PositionAndRange[1] = static_cast<float>(relative.Y());
        packed.m_PositionAndRange[2] = static_cast<float>(relative.Z());
        // GI uses seven low mantissa bits of the strip roll for the contributor
        // slot. Up to 4 groups x 32 bits, with bit 31 shared by overflow lights.
        // For a half turn this changes the angle by less than 0.000031 radians.
        static_assert(DiffuseGILocalGroups == 4 && OverflowContributors == 31u);
        const auto roll = std::bit_cast<std::uint32_t>(packed.m_ConeAndType[3]) & ~127u;
        packed.m_ConeAndType[3] = std::bit_cast<float>(roll | (m_ContributionSlot & 127u));
        return packed;
    }

    std::uint32_t GIProbeGrid::Count() const noexcept
    {
        return m_Size[0] * m_Size[1] * m_Size[2];
    }

    bool GIProbeGrid::CanReuseStorage(const GIProbeGrid& previous) const noexcept
    {
        return m_Size == previous.m_Size && m_Spacing == previous.m_Spacing;
    }

    GIProbeSchedule ScheduleGIProbes(const GIProbeHistory* previous, GIProbeGrid grid,
        std::vector<GIProbeSource> sources, std::uint64_t directionalLightStamp, Vector3 sunDirection,
        Vector3 focus, std::uint64_t frame, std::uint32_t budget, DiffuseGIStats& stats,
        bool exposeSkyVisibility, std::span<const LocalLight> localLights, double traceDistance, bool secondBounce,
        std::uint64_t secondarySkyStamp, bool secondarySkyEnabled)
    {
        std::ranges::sort(sources, [](const auto& a, const auto& b) { return Identity(a) < Identity(b); });
        bool refreshStaticHistory = false;
        const auto changed = previous ? ChangedBounds(previous->m_Sources, sources, grid.m_Spacing, stats, refreshStaticHistory) :
            std::vector<GeometryChange>{};
        const bool directionalInvalidation = previous && previous->m_DirectionalLightStamp != directionalLightStamp;
        const bool reuse = previous && grid.CanReuseStorage(previous->m_Grid);
        const bool migrate = previous && !reuse && budget != 0 && grid.m_Spacing == previous->m_Grid.m_Spacing;
        std::array<int, 3> shift{};
        if (reuse || migrate)
        {
            const auto displacement = Coordinates(grid.m_Origin - previous->m_Grid.m_Origin);
            for (std::size_t axis = 0; axis < 3; ++axis)
            {
                const auto size = static_cast<int>(grid.m_Size[axis]);
                const auto oldSize = static_cast<int>(previous->m_Grid.m_Size[axis]);
                shift[axis] = static_cast<int>(std::round(std::clamp(displacement[axis] / grid.m_Spacing,
                    -static_cast<double>(size), static_cast<double>(oldSize))));
                if (reuse)
                {
                    const auto offset = static_cast<int>(previous->m_Grid.m_PhysicalOffset[axis]);
                    grid.m_PhysicalOffset[axis] = static_cast<std::uint32_t>((offset + shift[axis] + size) % size);
                }
            }
        }

        GIProbeSchedule schedule;
        auto& history = schedule.m_History;
        history.m_Grid = grid;
        history.m_Sources = std::move(sources);
        history.m_DirectionalLightStamp = directionalLightStamp;
        history.m_SecondarySkyStamp = secondarySkyStamp;
        history.m_bSecondBounce = secondBounce;
        history.m_TraceDistance = (reuse || migrate) ? std::max(traceDistance, previous->m_TraceDistance) : traceDistance;
        history.m_LocalLights = WorldLocalLights(localLights);
        stats.m_LocalLightCount = static_cast<std::uint32_t>(history.m_LocalLights.size());
        const bool secondaryStarted = secondBounce && previous && !previous->m_bSecondBounce;
        const bool secondarySkyChanged = secondBounce && previous && previous->m_SecondarySkyStamp != secondarySkyStamp;
        // Both path segments and their origin biases fit inside this radius.
        const double secondaryReach = 2 * (DiffuseGISecondaryRangeInCells * grid.m_Spacing +
            std::max(0.002, grid.m_Spacing * 0.006)) + 0.01;
        const auto lightChanges = CompareLocalLights(previous, schedule, stats, secondaryReach);
        const auto secondaryLocalShadows = secondBounce ? FindSecondaryLocalShadows(changed, history.m_LocalLights, secondaryReach) :
            std::vector<LocalLightChange>{};
        const double relayReach = secondaryReach * 0.5;
        double highestSkyBlocker = -std::numeric_limits<double>::infinity();
        if (secondarySkyEnabled)
            for (const auto& change : changed)
                if (change.m_bSecondaryDirty && change.m_bDiscardHistory)
                    highestSkyBlocker = std::max(highestSkyBlocker, change.m_Bounds.Max().Z());
        const bool overflowRemoval = std::ranges::any_of(schedule.m_RemovedLights, [](auto mask) {
            return (mask & (1u << OverflowContributors)) != 0u;
        });
        if (reuse)
            history.m_Slots = previous->m_Slots;
        else
            history.m_Slots.resize(grid.Count(), GIProbeRecord{.m_PendingSince = frame});
        const bool globalGeometry = budget == 0 && !changed.empty();
        std::vector<Box> unresolved;
        for (const auto& source : history.m_Sources)
            if (source.m_bPending) unresolved.push_back(source.m_Bounds);

        // Rasterize the conservative swept bounds into this frame's logical grid.
        // The exact distance and sun-ray tests still decide every affected cell.
        // A region entering the scene used to test every probe against every mesh.
        enum : std::uint8_t { Local = 1, Discard = 2, Block = 4, SkyRefresh = 8 };
        std::vector<std::uint8_t> dirty(grid.Count());
        const auto mark = [&](const Box& bounds, std::uint8_t flags)
        {
            const auto lo = Coordinates(bounds.Min()), hi = Coordinates(bounds.Max());
            const auto origin = Coordinates(grid.m_Origin), sun = Coordinates(sunDirection);
            std::array<std::uint32_t, 3> first{}, last = grid.m_Size;
            const double spacing = grid.m_Spacing;
            const double reach = std::max(8.0, 6 * spacing);
            const bool skyOnly = flags == SkyRefresh;
            const double margin = (skyOnly ? 6.0 : 2.5) * spacing;
            for (unsigned axis = 0; axis != 3; ++axis)
            {
                const double shift = std::abs(sun[axis]) < 1e-8 ? 0.0 : reach * sun[axis];
                const double lower = lo[axis] - (skyOnly ? margin : std::max(margin, spacing + shift));
                const double upper = hi[axis] + (skyOnly ? margin : std::max(margin, spacing - shift));
                // Clamp in world coordinates and allow one extra grid cell for roundoff.
                while (first[axis] < last[axis] && origin[axis] + first[axis] * spacing < lower) ++first[axis];
                while (last[axis] > first[axis] && origin[axis] + (last[axis] - 1) * spacing > upper) --last[axis];
                if (first[axis]) --first[axis];
                if (last[axis] < grid.m_Size[axis]) ++last[axis];
            }
            for (auto z = first[2]; z < last[2]; ++z)
                for (auto y = first[1]; y < last[1]; ++y)
                {
                    auto index = (z * grid.m_Size[1] + y) * grid.m_Size[0] + first[0];
                    for (auto x = first[0]; x < last[0]; ++x, ++index)
                    {
                        auto& value = dirty[index];
                        if ((value & flags) == flags) continue;
                        const auto position = grid.m_Origin + Vector3(x, y, z) * grid.m_Spacing;
                        if (skyOnly ? DistanceToBoundsSquared(bounds, position) <= margin * margin
                                    : AffectsProbe(bounds, position, sunDirection, spacing))
                            value |= flags;
                    }
                }
        };
        for (const auto& bounds : unresolved) mark(bounds, Block | Discard);
        for (const auto& change : changed)
        {
            mark(change.m_Bounds, change.m_bDiscardHistory ? Local | Discard : Local);
            // A static change already refreshes the whole grid. Moving geometry
            // can shade a more distant probe without invalidating its current color.
            if (exposeSkyVisibility && !refreshStaticHistory && change.m_bSecondaryDirty)
                mark(change.m_Bounds, SkyRefresh);
        }

        struct Candidate
        {
            double m_Priority;
            std::uint32_t m_Logical;
            std::uint32_t m_Slot;
        };
        std::vector<Candidate> pending, secondaryPending;
        std::uint32_t logical = 0;
        for (std::uint32_t z = 0; z < grid.m_Size[2]; ++z)
            for (std::uint32_t y = 0; y < grid.m_Size[1]; ++y)
                for (std::uint32_t x = 0; x < grid.m_Size[0]; ++x, ++logical)
                {
                    const std::array cell{x, y, z};
                    const auto slot = Physical(cell, grid);
                    auto& record = history.m_Slots[slot];
                    bool entered = false;
                    std::array<std::uint32_t, 3> oldCell{};
                    if (reuse || migrate)
                        for (std::size_t axis = 0; axis < 3; ++axis)
                        {
                            const auto coordinate = static_cast<int>(cell[axis]) + shift[axis];
                            entered |= coordinate < 0 || coordinate >= static_cast<int>(previous->m_Grid.m_Size[axis]);
                            oldCell[axis] = static_cast<std::uint32_t>(coordinate);
                        }
                    std::uint32_t copySource = 0;
                    if (migrate && !entered)
                    {
                        copySource = Physical(oldCell, previous->m_Grid);
                        record = previous->m_Slots[copySource];
                    }
                    if (entered)
                    {
                        ++stats.m_ScrolledProbes;
                        record = {.m_PendingSince = frame};
                    }
                    for (auto* age : {&record.m_RadianceAge, &record.m_SkyVisibilityAge, &record.m_ValueBlendAge, &record.m_SecondaryAge})
                        if (*age && *age < FullProbeAge) ++*age;
                    const auto position = grid.m_Origin + Vector3(x, y, z) * grid.m_Spacing;
                    const bool blockHistory = (dirty[logical] & Block) != 0;
                    const bool localInvalidation = (dirty[logical] & Local) != 0;
                    const bool discardHistory = (dirty[logical] & Discard) != 0;
                    bool localLightInvalidation = !entered && overflowRemoval;
                    bool secondaryLightInvalidation = localLightInvalidation;
                    if (!entered && !overflowRemoval)
                        for (const auto& change : lightChanges)
                        {
                            const double distance = (position - change.m_Center).LengthSquared();
                            localLightInvalidation |= distance <= change.m_RadiusSquared;
                            secondaryLightInvalidation |= distance <= change.m_SecondaryRadiusSquared;
                            if (localLightInvalidation && (!secondBounce || secondaryLightInvalidation))
                                break;
                        }
                    if (localLightInvalidation)
                        ++stats.m_LocalLightInvalidatedProbes;
                    if (directionalInvalidation && record.m_bHasHistory)
                        ++stats.m_DirectionalLightInvalidatedProbes;
                    const bool discardRadiance = directionalInvalidation || discardHistory;
                    if (secondBounce)
                    {
                        bool hard = secondaryStarted || secondarySkyChanged || discardRadiance || secondaryLightInvalidation ||
                            highestSkyBlocker >= position.Z() - relayReach;
                        bool soft = false;
                        if (!hard && record.m_SecondaryAge)
                        {
                            for (const auto& change : changed)
                            {
                                if (!change.m_bSecondaryDirty ||
                                    (DistanceToBoundsSquared(change.m_Bounds, position) > secondaryReach * secondaryReach &&
                                     !IntersectsSunPath(change.m_Bounds, position, sunDirection, secondaryReach, history.m_TraceDistance)))
                                    continue;
                                hard |= change.m_bDiscardHistory;
                                soft = true;
                                if (hard) break;
                            }
                            for (const auto& shadow : secondaryLocalShadows)
                            {
                                if (hard || (position - shadow.m_Center).LengthSquared() > shadow.m_RadiusSquared)
                                    continue;
                                hard |= shadow.m_bHard;
                                soft = true;
                            }
                        }
                        if ((hard || soft) && !record.m_SecondaryPendingSince)
                            record.m_SecondaryPendingSince = frame;
                        if (hard && record.m_SecondaryAge)
                        {
                            ++stats.m_SecondaryInvalidatedProbes;
                            record.m_SecondaryAge = 0;
                        }
                    }
                    else
                    {
                        record.m_SecondaryAge = 0;
                        record.m_SecondaryPendingSince = 0;
                    }
                    if (directionalInvalidation || globalGeometry || localInvalidation || localLightInvalidation)
                    {
                        if (record.m_PendingSince == 0)
                        {
                            ++stats.m_InvalidatedProbes;
                            record.m_PendingSince = frame;
                        }
                        if (record.m_bHasHistory && discardRadiance)
                            ++stats.m_ProbeHistoriesDiscarded;
                        record.m_bHasHistory &= !discardRadiance;
                        if (!record.m_bHasHistory)
                            record.m_RadianceAge = 0;
                        if (discardHistory)
                            record.m_SkyVisibilityAge = 0;
                        record.m_bLocallyInvalidated |= localInvalidation || localLightInvalidation;
                    }
                    if (stats.m_RemovedLocalLights && record.m_bHasHistory)
                        schedule.m_LocalInvalidations.push_back(slot |
                            (record.m_ValueBlendAge < FullProbeAge ? BlendPreviousProbe : 0u));
                    if (blockHistory)
                    {
                        if (record.m_PendingSince == 0) record.m_PendingSince = frame;
                        record.m_bHasHistory = false;
                        record.m_RadianceAge = 0;
                        record.m_SkyVisibilityAge = 0;
                        record.m_bLocallyInvalidated = true;
                        continue;
                    }
                    // A settled static edit can affect a long bounce ray beyond
                    // the urgent invalidation region. Revisit those probes under
                    // the ordinary budget while their current samples remain valid.
                    if (refreshStaticHistory && record.m_PendingSince == 0)
                    {
                        record.m_PendingSince = frame;
                        ++stats.m_RemoteStaticProbeRefreshes;
                    }
                    if ((dirty[logical] & SkyRefresh) && record.m_PendingSince == 0)
                        record.m_PendingSince = frame;
                    if (migrate && !entered && (record.m_bHasHistory || record.m_SkyVisibilityAge))
                    {
                        ++stats.m_ProbeHistoriesMigrated;
                        auto& copies = schedule.m_HistoryCopies;
                        if (!copies.empty() && copies.back().m_Source + copies.back().m_Count == copySource &&
                            copies.back().m_Destination + copies.back().m_Count == slot)
                            ++copies.back().m_Count;
                        else
                            copies.push_back({copySource, slot, 1});
                    }
                    if (!record.m_PendingSince && !record.m_SecondaryPendingSince)
                        continue;
                    const double distance = (position - focus).Length() / grid.m_Spacing;
                    if (record.m_PendingSince)
                    {
                        const double age = static_cast<double>(frame - record.m_PendingSince);
                        pending.push_back({distance - 0.25 * age - (record.m_bLocallyInvalidated ? 4.0 : 0.0), logical, slot});
                    }
                    else if (record.m_SecondaryPendingSince)
                    {
                        const double age = static_cast<double>(frame - record.m_SecondaryPendingSince);
                        secondaryPending.push_back({distance - 0.25 * age, logical, slot});
                    }
                }
        const auto available = static_cast<std::size_t>(budget ? budget : grid.Count());
        const auto count = std::min(pending.size(), available);
        const auto secondaryOnlyCount = std::min(secondaryPending.size(), available - count);
        const auto priorityOrder = [](const Candidate& a, const Candidate& b) {
            return std::tie(a.m_Priority, a.m_Logical) < std::tie(b.m_Priority, b.m_Logical);
        };
        const auto rank = [&](auto& candidates, std::size_t selected) {
            if (selected && selected < candidates.size())
                std::nth_element(candidates.begin(), candidates.begin() + selected, candidates.end(), priorityOrder);
        };
        rank(pending, count);
        rank(secondaryPending, secondaryOnlyCount);
        schedule.m_Updates.reserve(count + secondaryOnlyCount);
        schedule.m_PixelStatus.resize(grid.Count());
        for (std::size_t update = 0; update < count; ++update)
        {
            const auto& candidate = pending[update];
            auto& record = history.m_Slots[candidate.m_Slot];
            const bool blend = budget != 0 && record.m_bHasHistory;
            const auto oldBlend = ProbeWeight(record.m_ValueBlendAge);
            const auto radianceAge = budget == 0 ? FullProbeAge : std::max(record.m_RadianceAge, std::uint8_t{1});
            const auto visibilityAge = budget == 0 ? FullProbeAge : std::max(record.m_SkyVisibilityAge, std::uint8_t{1});
            const auto secondaryAge = secondBounce ? (budget == 0 ? FullProbeAge :
                SecondaryWeight(record, frame) ? record.m_SecondaryAge : std::uint8_t{1}) : std::uint8_t{0};
            if (radianceAge == 1)
                ++stats.m_ColdProbePublications;
            record = {.m_RadianceAge = radianceAge, .m_SkyVisibilityAge = visibilityAge,
                .m_ValueBlendAge = blend ? std::uint8_t{1} : FullProbeAge, .m_SecondaryAge = secondaryAge, .m_bHasHistory = true};
            schedule.m_Updates.push_back(candidate.m_Logical | (blend ? BlendPreviousProbe | (oldBlend << 16u) : 0u) |
                (blend && secondaryAge > 1 ? GIProbeBlendSecondary : 0u));
        }
        for (std::size_t update = 0; update < secondaryOnlyCount; ++update)
        {
            const auto& candidate = secondaryPending[update];
            auto& record = history.m_Slots[candidate.m_Slot];
            record.m_SecondaryAge = budget == 0 ? FullProbeAge : SecondaryWeight(record, frame) ? record.m_SecondaryAge : 1;
            record.m_SecondaryPendingSince = 0;
            schedule.m_Updates.push_back(candidate.m_Logical | SecondaryOnlyProbe);
        }
        // Spatial ordering affects lane coherence only after budget and priorities select the batch.
        std::ranges::sort(schedule.m_Updates, {}, [&](std::uint32_t probe) { return ProbeMortonIndex(probe & ProbeIndexMask, grid); });
        for (std::size_t slot = 0; slot < history.m_Slots.size(); ++slot)
        {
            const auto& record = history.m_Slots[slot];
            if (record.m_PendingSince != 0)
            {
                const auto age = frame - record.m_PendingSince + 1;
                stats.m_OldestDeferredFrames = std::max(stats.m_OldestDeferredFrames, age);
                ++stats.m_DeferredProbes;
                if (record.m_bHasHistory)
                    ++stats.m_StaleHistoryProbes;
                else
                    ++stats.m_UninitializedProbes;
            }
            schedule.m_PixelStatus[slot] = record.m_bHasHistory ? 1u | (ProbeWeight(record.m_RadianceAge) << 16u) : 0u;
            if (exposeSkyVisibility && record.m_SkyVisibilityAge)
                schedule.m_PixelStatus[slot] |= 2u | (ProbeWeight(record.m_SkyVisibilityAge) << 8u);
            if (schedule.m_PixelStatus[slot])
                schedule.m_PixelStatus[slot] |= ProbeWeight(record.m_ValueBlendAge) << 24u;
            const auto secondaryWeight = SecondaryWeight(record, frame);
            if (record.m_SecondaryPendingSince)
            {
                ++stats.m_SecondaryDeferredProbes;
                if (!record.m_PendingSince) ++stats.m_SecondaryOnlyDeferredProbes;
                if (secondaryWeight) ++stats.m_SecondaryStaleProbes;
                else if (record.m_SecondaryAge) ++stats.m_SecondaryExpiredProbes;
            }
            schedule.m_PixelStatus[slot] |= secondaryWeight << 2u;
            if (secondaryWeight)
                ++stats.m_SecondaryPublishedProbes;
            if (record.m_bHasHistory && (record.m_RadianceAge < FullProbeAge || record.m_ValueBlendAge < FullProbeAge))
                ++stats.m_TransitioningGIProbes;
            if (record.m_bHasHistory && record.m_SecondaryAge && record.m_SecondaryAge < FullProbeAge)
                ++stats.m_SecondaryTransitioningProbes;
        }
        stats.m_ProbeBudget = budget;
        stats.m_UpdatedProbes = static_cast<std::uint32_t>(count);
        stats.m_SecondaryOnlyUpdatedProbes = static_cast<std::uint32_t>(secondaryOnlyCount);
        stats.m_PrimaryRays = static_cast<std::uint64_t>(stats.m_UpdatedProbes) * DiffuseGIPrimaryRays;
        stats.m_SecondaryRayBudget = secondBounce ? static_cast<std::uint64_t>(schedule.m_Updates.size()) * DiffuseGISecondaryRays : 0;
        stats.m_HistoryReusedProbes = grid.Count() - stats.m_UninitializedProbes - stats.m_UpdatedProbes;
        stats.m_ProbeConvergence = static_cast<double>(grid.Count() - stats.m_DeferredProbes) / grid.Count();
        return schedule;
    }
}
