#pragma once

#include <Ant/Math/Geometry.h>
#include <Ant/Math/GeometryQueries.h>
#include <Ant/Math/MathCommon.h>
#include <Ant/Math/Vector.h>

#include <cmath>
#include <cstdint>
#include <functional>
#include <unordered_map>
#include <vector>

namespace Ant::Math
{
    class SpatialHashGrid
    {
    public:
        using ElementId = std::uint64_t;

        struct Entry
        {
            ElementId Id = 0;
            Boxf Bounds;
        };

        explicit SpatialHashGrid(float cellSize = 100.0f) noexcept
            : m_CellSize(Ant::Math::Max(cellSize, SmallNumber))
        {
        }

        float CellSize() const noexcept { return m_CellSize; }
        std::size_t Count() const noexcept { return m_Entries.size(); }
        bool IsEmpty() const noexcept { return m_Entries.empty(); }

        void Clear()
        {
            m_Entries.clear();
            m_Cells.clear();
        }

        void Add(ElementId id, const Boxf& bounds)
        {
            Remove(id);
            m_Entries.push_back(Entry{ id, bounds });
            RebuildCells();
        }

        bool Update(ElementId id, const Boxf& bounds)
        {
            for (Entry& entry : m_Entries)
            {
                if (entry.Id == id)
                {
                    entry.Bounds = bounds;
                    RebuildCells();
                    return true;
                }
            }

            Add(id, bounds);
            return false;
        }

        bool Remove(ElementId id)
        {
            for (auto it = m_Entries.begin(); it != m_Entries.end(); ++it)
            {
                if (it->Id == id)
                {
                    m_Entries.erase(it);
                    RebuildCells();
                    return true;
                }
            }

            return false;
        }

        const Entry* Find(ElementId id) const noexcept
        {
            for (const Entry& entry : m_Entries)
            {
                if (entry.Id == id)
                {
                    return &entry;
                }
            }

            return nullptr;
        }

        std::vector<ElementId> Query(const Boxf& bounds) const
        {
            std::vector<ElementId> results;
            Visit(bounds, [&results](ElementId id, const Boxf&) {
                results.push_back(id);
                return true;
            });
            return results;
        }

        std::vector<ElementId> Query(const Spheref& sphere) const
        {
            std::vector<ElementId> results;
            Visit(sphere, [&results](ElementId id, const Boxf&) {
                results.push_back(id);
                return true;
            });
            return results;
        }

        template <class Visitor>
        bool Visit(const Boxf& bounds, Visitor&& visitor) const
        {
            std::vector<ElementId> emitted;
            const CellRange range = ComputeRange(bounds);
            Visitor& visitorRef = visitor;

            for (int z = range.MinZ; z <= range.MaxZ; ++z)
            {
                for (int y = range.MinY; y <= range.MaxY; ++y)
                {
                    for (int x = range.MinX; x <= range.MaxX; ++x)
                    {
                        const auto cellIt = m_Cells.find(CellKey{ x, y, z });
                        if (cellIt == m_Cells.end())
                        {
                            continue;
                        }

                        for (ElementId id : cellIt->second)
                        {
                            const Entry* entry = Find(id);
                            if (entry != nullptr && entry->Bounds.Intersects(bounds) && !ContainsId(emitted, id))
                            {
                                emitted.push_back(id);
                                if (!visitorRef(id, entry->Bounds))
                                {
                                    return false;
                                }
                            }
                        }
                    }
                }
            }

            return true;
        }

        template <class Visitor>
        bool Visit(const Spheref& sphere, Visitor&& visitor) const
        {
            std::vector<ElementId> emitted;
            const Vector3f extents(sphere.Radius(), sphere.Radius(), sphere.Radius());
            const Boxf queryBounds(sphere.Center() - extents, sphere.Center() + extents);
            const CellRange range = ComputeRange(queryBounds);
            Visitor& visitorRef = visitor;

            for (int z = range.MinZ; z <= range.MaxZ; ++z)
            {
                for (int y = range.MinY; y <= range.MaxY; ++y)
                {
                    for (int x = range.MinX; x <= range.MaxX; ++x)
                    {
                        const auto cellIt = m_Cells.find(CellKey{ x, y, z });
                        if (cellIt == m_Cells.end())
                        {
                            continue;
                        }

                        for (ElementId id : cellIt->second)
                        {
                            const Entry* entry = Find(id);
                            if (entry != nullptr && SphereAABBIntersection(sphere, entry->Bounds) && !ContainsId(emitted, id))
                            {
                                emitted.push_back(id);
                                if (!visitorRef(id, entry->Bounds))
                                {
                                    return false;
                                }
                            }
                        }
                    }
                }
            }

            return true;
        }

    private:
        struct CellKey
        {
            int X = 0;
            int Y = 0;
            int Z = 0;

            constexpr bool operator==(const CellKey& other) const noexcept
            {
                return X == other.X && Y == other.Y && Z == other.Z;
            }
        };

        struct CellKeyHasher
        {
            std::size_t operator()(const CellKey& key) const noexcept
            {
                std::size_t seed = std::hash<int>{}(key.X);
                seed ^= std::hash<int>{}(key.Y) + 0x9e3779b9u + (seed << 6) + (seed >> 2);
                seed ^= std::hash<int>{}(key.Z) + 0x9e3779b9u + (seed << 6) + (seed >> 2);
                return seed;
            }
        };

        struct CellRange
        {
            int MinX = 0;
            int MinY = 0;
            int MinZ = 0;
            int MaxX = 0;
            int MaxY = 0;
            int MaxZ = 0;
        };

        int ToCell(float value) const noexcept
        {
            return static_cast<int>(std::floor(value / m_CellSize));
        }

        CellRange ComputeRange(const Boxf& bounds) const noexcept
        {
            const Vector3f minPoint(
                Ant::Math::Min(bounds.Min().X(), bounds.Max().X()),
                Ant::Math::Min(bounds.Min().Y(), bounds.Max().Y()),
                Ant::Math::Min(bounds.Min().Z(), bounds.Max().Z()));
            const Vector3f maxPoint(
                Ant::Math::Max(bounds.Min().X(), bounds.Max().X()),
                Ant::Math::Max(bounds.Min().Y(), bounds.Max().Y()),
                Ant::Math::Max(bounds.Min().Z(), bounds.Max().Z()));

            return CellRange{
                ToCell(minPoint.X()),
                ToCell(minPoint.Y()),
                ToCell(minPoint.Z()),
                ToCell(maxPoint.X()),
                ToCell(maxPoint.Y()),
                ToCell(maxPoint.Z())
            };
        }

        void RebuildCells()
        {
            m_Cells.clear();
            for (const Entry& entry : m_Entries)
            {
                const CellRange range = ComputeRange(entry.Bounds);
                for (int z = range.MinZ; z <= range.MaxZ; ++z)
                {
                    for (int y = range.MinY; y <= range.MaxY; ++y)
                    {
                        for (int x = range.MinX; x <= range.MaxX; ++x)
                        {
                            m_Cells[CellKey{ x, y, z }].push_back(entry.Id);
                        }
                    }
                }
            }
        }

        static bool ContainsId(const std::vector<ElementId>& ids, ElementId id)
        {
            for (ElementId candidate : ids)
            {
                if (candidate == id)
                {
                    return true;
                }
            }

            return false;
        }

        float m_CellSize = 100.0f;
        std::vector<Entry> m_Entries;
        std::unordered_map<CellKey, std::vector<ElementId>, CellKeyHasher> m_Cells;
    };
}
