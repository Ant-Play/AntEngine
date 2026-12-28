#include "HeightfieldQueries.h"

#include "Distance/GeometryDistance.h"
#include "HeightfieldAsset.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace Ant::Game::Private
{
    namespace
    {
        using Math::Matrix4x4;
        using Math::Triangle;
        using Math::Vector3;
        constexpr double ContactTolerance = 1e-8;

        double Length(const Vector3& vector) noexcept
        {
            return std::hypot(vector.X(), vector.Y(), vector.Z());
        }

        // Rows of the inverse linear map, one per local coordinate. A sphere and
        // vertical spine can be bounded in the grid even under shear or nonuniform scale.
        struct LocalBasis final
        {
            Vector3 m_Origin;
            std::array<Vector3, 3> m_Reciprocal;
            double m_Winding;

            [[nodiscard]] Vector3 Vector(const Vector3& world) const noexcept
            {
                return {world.Dot(m_Reciprocal[0]), world.Dot(m_Reciprocal[1]), world.Dot(m_Reciprocal[2])};
            }

            [[nodiscard]] Vector3 CapsuleExtents(double radius, double halfSpine) const noexcept
            {
                const auto extent = [&](const Vector3& axis) {
                    return Length(axis) * (radius + ContactTolerance) + std::abs(axis.Z()) * halfSpine;
                };
                return {extent(m_Reciprocal[0]), extent(m_Reciprocal[1]), extent(m_Reciprocal[2])};
            }
        };

        std::optional<LocalBasis> InverseBasis(const Matrix4x4& toWorld) noexcept
        {
            if (toWorld.ContainsNaN())
                return std::nullopt;
            const auto x = toWorld.GetScaledAxis(Math::MatrixAxis::X);
            const auto y = toWorld.GetScaledAxis(Math::MatrixAxis::Y);
            const auto z = toWorld.GetScaledAxis(Math::MatrixAxis::Z);
            const auto lx = Length(x), ly = Length(y), lz = Length(z);
            if (!(std::min({lx, ly, lz}) > 0) || !std::isfinite(std::max({lx, ly, lz})))
                return std::nullopt;

            const auto nx = x / lx, ny = y / ly, nz = z / lz;
            const auto winding = nx.Dot(ny.Cross(nz));
            if (std::abs(winding) < 1e-10)
                return std::nullopt;
            const std::array reciprocal{ny.Cross(nz) / (winding * lx),
                                        nz.Cross(nx) / (winding * ly),
                                        nx.Cross(ny) / (winding * lz)};
            if (std::ranges::any_of(reciprocal, [](const Vector3& axis) { return axis.ContainsNaN(); }))
                return std::nullopt;
            return LocalBasis{toWorld.TransformPoint({}), reciprocal, std::copysign(1.0, winding)};
        }

        struct Interval final
        {
            double m_First = 0;
            double m_Last = 0;

            bool Clip(double start, double velocity, double min, double max) noexcept
            {
                if (velocity == 0)
                    return start >= min && start <= max;
                const auto a = (min - start) / velocity, b = (max - start) / velocity;
                m_First = std::max(m_First, std::min(a, b));
                m_Last = std::min(m_Last, std::max(a, b));
                return m_First <= m_Last;
            }
        };

        struct CellAxis final
        {
            double m_Origin;
            double m_Spacing;
            std::uint32_t m_Count;
            double m_Start;
            double m_Velocity;
            double m_Extent;

            [[nodiscard]] double GridPoint(std::uint32_t index) const noexcept
            {
                return std::fma(static_cast<double>(index), m_Spacing, m_Origin);
            }

            [[nodiscard]] std::pair<std::uint32_t, std::uint32_t> Candidates(Interval interval) const noexcept
            {
                const double a = m_Velocity == 0 ? m_Start : m_Start + interval.m_First * m_Velocity;
                const double b = m_Velocity == 0 ? m_Start : m_Start + interval.m_Last * m_Velocity;
                const auto firstMatching = [&](const auto& outside) {
                    auto low = std::uint32_t{0}, high = m_Count - 1;
                    while (low < high)
                    {
                        const auto mid = low + (high - low) / 2;
                        if (outside(mid))
                            low = mid + 1;
                        else
                            high = mid;
                    }
                    return low;
                };
                const auto min = std::min(a, b) - m_Extent;
                const auto max = std::max(a, b) + m_Extent;
                // Use the asset's represented grid coordinates and include both cells
                // at an exact boundary, including a solid cell beside a hole.
                const auto first = firstMatching([&](std::uint32_t index) { return GridPoint(index + 1) < min; });
                const auto last = firstMatching([&](std::uint32_t index) { return GridPoint(index + 1) <= max; });
                return {first, last};
            }

            [[nodiscard]] bool ClipCell(Interval& interval, std::uint32_t index) const noexcept
            {
                return interval.Clip(m_Start, m_Velocity, GridPoint(index) - m_Extent,
                                     GridPoint(index + 1) + m_Extent);
            }
        };

        template<class Visitor>
        void VisitTriangles(const Asset::HeightfieldAsset& asset, const LocalBasis& basis,
                            const Matrix4x4& toWorld, const Vector3& start, const Vector3& delta,
                            const Vector3& shapeExtents, double maxTime, Visitor&& visit)
        {
            const auto localStart = basis.Vector(start - basis.m_Origin);
            const auto localDelta = basis.Vector(delta);
            if (localStart.ContainsNaN() || localDelta.ContainsNaN() || shapeExtents.ContainsNaN())
                return;
            const auto spacing = asset.GetSpacing();
            const auto origin = asset.GetOrigin();
            const auto bounds = asset.GetLocalBounds();
            const CellAxis x{origin.X(), spacing.X(), asset.GetCellCountX(), localStart.X(),
                             localDelta.X(), shapeExtents.X() + spacing.X() * 1e-9};
            const CellAxis y{origin.Y(), spacing.Y(), asset.GetCellCountY(), localStart.Y(),
                             localDelta.Y(), shapeExtents.Y() + spacing.Y() * 1e-9};
            const auto zExtent = shapeExtents.Z() + ContactTolerance * Length(basis.m_Reciprocal[2]);
            Interval tile{0, maxTime};
            if (!tile.Clip(x.m_Start, x.m_Velocity, bounds.Min().X() - x.m_Extent, bounds.Max().X() + x.m_Extent) ||
                !tile.Clip(y.m_Start, y.m_Velocity, bounds.Min().Y() - y.m_Extent, bounds.Max().Y() + y.m_Extent) ||
                !tile.Clip(localStart.Z(), localDelta.Z(), bounds.Min().Z() - zExtent, bounds.Max().Z() + zExtent))
                return;

            // A row is tested only during the part of the path overlapping its Y slab.
            // This keeps a long diagonal query on its swept strip of cells.
            const auto [firstY, lastY] = y.Candidates(tile);
            for (auto row = firstY; row <= lastY; ++row)
            {
                auto strip = tile;
                if (!y.ClipCell(strip, row))
                    continue;
                const auto [firstX, lastX] = x.Candidates(strip);
                for (auto col = firstX; col <= lastX; ++col)
                {
                    auto cell = strip;
                    if (!x.ClipCell(cell, col))
                        continue;
                    const auto triangles = asset.GetCellTriangles(col, row);
                    if (!triangles)
                        continue;
                    for (const auto& vertices : *triangles)
                    {
                        auto interval = cell;
                        if (!interval.Clip(localStart.Z(), localDelta.Z(),
                                std::min({vertices[0].Z(), vertices[1].Z(), vertices[2].Z()}) - zExtent,
                                std::max({vertices[0].Z(), vertices[1].Z(), vertices[2].Z()}) + zExtent))
                            continue;
                        const Triangle triangle(toWorld.TransformPoint(vertices[0]),
                                                toWorld.TransformPoint(vertices[1]),
                                                toWorld.TransformPoint(vertices[2]));
                        const auto cross = (triangle.B() - triangle.A()).Cross(triangle.C() - triangle.A());
                        const auto normalLength = Length(cross);
                        if (normalLength > 0 && std::isfinite(normalLength))
                            visit(triangle, cross * (basis.m_Winding / normalLength), interval);
                    }
                }
            }
        }

        bool IsInsideTriangle(const Triangle& triangle, const Vector3& point, const Vector3& normal,
                              double winding) noexcept
        {
            const auto edge = [&](const Vector3& a, const Vector3& b) {
                return normal.Dot((b - a).Cross(point - a)) * winding >= -ContactTolerance * Length(b - a);
            };
            return edge(triangle.A(), triangle.B()) && edge(triangle.B(), triangle.C()) &&
                   edge(triangle.C(), triangle.A());
        }

        std::optional<GameplayHit> SweepTriangle(const GameplayCapsule& capsule, const Vector3& delta,
            const Triangle& triangle, const Vector3& faceNormal, Interval interval, GameplayHit hit)
        {
            const auto bottom = capsule.m_Feet + Vector3::UpVector() * capsule.m_Radius;
            const auto top = capsule.m_Feet + Vector3::UpVector() * (capsule.m_Height - capsule.m_Radius);
            const auto firstDistance = faceNormal.Dot(bottom - triangle.A());
            const auto lastDistance = faceNormal.Dot(top - triangle.A());
            const auto lowest = std::min(firstDistance, lastDistance);
            const auto highest = std::max(firstDistance, lastDistance);
            const auto normalSpeed = delta.Dot(faceNormal);
            if (highest < -ContactTolerance ||
                (lowest >= capsule.m_Radius - ContactTolerance && normalSpeed >= 0))
                return std::nullopt;

            double time = interval.m_First;
            for (int iteration = 0; iteration < 48; ++iteration)
            {
                const auto shift = delta * time;
                const Math::DistSegment3Triangle3 contact(Math::LineSegment(bottom + shift, top + shift), triangle);
                double distance = contact.Get();
                auto normal = faceNormal;
                if (distance <= ContactTolerance)
                    distance = std::min(0.0, lowest + normalSpeed * time);
                else
                    normal = (contact.ClosestSegmentPoint - contact.ClosestTrianglePoint) / distance;

                const auto separation = distance - capsule.m_Radius;
                const auto closingSpeed = -delta.Dot(normal);
                if (separation <= ContactTolerance)
                {
                    if (normal.Dot(faceNormal) < -ContactTolerance ||
                        (separation >= -ContactTolerance && closingSpeed <= ContactTolerance))
                        return std::nullopt;
                    hit.m_Time = time;
                    hit.m_Point = contact.ClosestTrianglePoint;
                    hit.m_Normal = normal;
                    hit.m_Penetration = time == 0 ? std::max(0.0, -separation) : 0;
                    hit.m_HeightfieldNormal = faceNormal;
                    return hit;
                }
                if (closingSpeed <= ContactTolerance)
                    break;
                // The translated capsule and triangle give a separating support plane.
                // Advance to its intersection before recomputing the closest features.
                time += separation / closingSpeed;
                if (time > interval.m_Last)
                    break;
            }
            return std::nullopt;
        }
    } // namespace

    bool IsQueryableHeightfieldTransform(const Matrix4x4& toWorld) noexcept
    {
        return InverseBasis(toWorld).has_value();
    }

    std::optional<GameplayHit> RaycastHeightfield(const Asset::HeightfieldAsset& asset,
        const Matrix4x4& toWorld, const Math::Ray& ray, double distance, GameplayHit hit)
    {
        const auto basis = InverseBasis(toWorld);
        if (!basis || distance < 0 || ray.Direction().IsNearlyZero())
            return std::nullopt;
        std::optional<GameplayHit> nearest;
        VisitTriangles(asset, *basis, toWorld, ray.Origin(), ray.Direction(), {}, distance,
            [&](const Triangle& triangle, const Vector3& normal, Interval interval) {
                const auto speed = ray.Direction().Dot(normal);
                if (std::abs(speed) < 1e-14)
                    return;
                const auto time = (triangle.A() - ray.Origin()).Dot(normal) / speed;
                if (time < interval.m_First || time > interval.m_Last || (nearest && time >= nearest->m_Time))
                    return;
                const auto point = ray.PointAt(time);
                if (!IsInsideTriangle(triangle, point, normal, basis->m_Winding))
                    return;
                hit.m_Time = time;
                hit.m_Point = point;
                hit.m_Normal = normal;
                hit.m_HeightfieldNormal = normal;
                nearest = hit;
            });
        return nearest;
    }

    std::optional<GameplayHit> SweepHeightfield(const Asset::HeightfieldAsset& asset,
        const Matrix4x4& toWorld, const GameplayCapsule& capsule, const Vector3& delta,
        double maxTime, GameplayHit hit)
    {
        const auto basis = InverseBasis(toWorld);
        if (!basis)
            return std::nullopt;
        const auto halfHeight = capsule.m_Height * 0.5;
        const auto center = capsule.m_Feet + Vector3::UpVector() * halfHeight;
        const auto extents = basis->CapsuleExtents(capsule.m_Radius, halfHeight - capsule.m_Radius);
        std::optional<GameplayHit> nearest;
        VisitTriangles(asset, *basis, toWorld, center, delta, extents, maxTime,
            [&](const Triangle& triangle, const Vector3& normal, Interval interval) {
                if (nearest)
                    interval.m_Last = std::min(interval.m_Last, nearest->m_Time);
                if (interval.m_First > interval.m_Last)
                    return;
                const auto candidate = SweepTriangle(capsule, delta, triangle, normal, interval, hit);
                if (candidate && (!nearest || candidate->m_Time < nearest->m_Time ||
                    (candidate->m_Time == nearest->m_Time && candidate->m_Penetration > nearest->m_Penetration)))
                    nearest = candidate;
            });
        return nearest;
    }
} // namespace Ant::Game::Private
