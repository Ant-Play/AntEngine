#pragma once

#include <Ant/Math/Geometry.h>
#include <Ant/Math/GeometryQueries.h>
#include <Ant/Math/MathCommon.h>
#include <Ant/Math/Vector.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace Ant::Math
{
    struct QueryFilter
    {
        std::uint32_t IncludeMask = 0xffffffffu;
        std::uint32_t ExcludeMask = 0u;

        constexpr bool Allows(std::uint32_t mask) const noexcept
        {
            return (mask & IncludeMask) != 0u && (mask & ExcludeMask) == 0u;
        }
    };

    class StaticAABBTree
    {
    public:
        using ElementId = std::uint64_t;

        struct Entry
        {
            ElementId Id = 0;
            Boxf Bounds;
            std::uint32_t FilterMask = 0xffffffffu;
        };

        void Build(const std::vector<Entry>& entries)
        {
            Clear();
            m_Entries.reserve(entries.size());
            for (const Entry& entry : entries)
            {
                const Boxf bounds = NormalizeBounds(entry.Bounds);
                m_Entries.push_back(StoredEntry{
                    entry.Id,
                    bounds,
                    bounds.Center(),
                    entry.FilterMask,
                });
            }

            if (!m_Entries.empty())
            {
                BuildNode(0, m_Entries.size());
            }
        }

        void Clear() noexcept
        {
            m_Entries.clear();
            m_Nodes.clear();
        }

        std::size_t Count() const noexcept
        {
            return m_Entries.size();
        }

        std::vector<ElementId> Query(const Boxf& bounds, QueryFilter filter = {}) const
        {
            std::vector<ElementId> results;
            Visit(NormalizeBounds(bounds), [&results](ElementId id, const Boxf&) {
                results.push_back(id);
                return true;
            },
                filter);
            SortResults(results);
            return results;
        }

        std::vector<ElementId> Query(const Spheref& sphere, QueryFilter filter = {}) const
        {
            std::vector<ElementId> results;
            Visit(sphere, [&results](ElementId id, const Boxf&) {
                results.push_back(id);
                return true;
            },
                filter);
            SortResults(results);
            return results;
        }

        template <class Visitor>
        bool Visit(const Boxf& bounds, Visitor&& visitor, QueryFilter filter = {}) const
        {
            if (m_Nodes.empty())
            {
                return true;
            }

            Visitor& visitorRef = visitor;
            return VisitBoxNode(0u, NormalizeBounds(bounds), filter, visitorRef);
        }

        template <class Visitor>
        bool Visit(const Spheref& sphere, Visitor&& visitor, QueryFilter filter = {}) const
        {
            if (m_Nodes.empty())
            {
                return true;
            }

            Visitor& visitorRef = visitor;
            return VisitSphereNode(0u, sphere, filter, visitorRef);
        }

    private:
        struct StoredEntry
        {
            ElementId Id = 0;
            Boxf Bounds;
            Vector3f Center = Vector3f::Zero();
            std::uint32_t FilterMask = 0xffffffffu;
        };

        struct Node
        {
            Boxf Bounds;
            std::uint32_t CombinedMask = 0u;
            std::size_t First = 0;
            std::size_t Count = 0;
            int Left = -1;
            int Right = -1;

            constexpr bool IsLeaf() const noexcept
            {
                return Left < 0 && Right < 0;
            }
        };

        static constexpr std::size_t LeafSize = 4;

        static constexpr Boxf NormalizeBounds(const Boxf& bounds) noexcept
        {
            return Boxf(
                Vector3f(
                    Ant::Math::Min(bounds.Min().X(), bounds.Max().X()),
                    Ant::Math::Min(bounds.Min().Y(), bounds.Max().Y()),
                    Ant::Math::Min(bounds.Min().Z(), bounds.Max().Z())),
                Vector3f(
                    Ant::Math::Max(bounds.Min().X(), bounds.Max().X()),
                    Ant::Math::Max(bounds.Min().Y(), bounds.Max().Y()),
                    Ant::Math::Max(bounds.Min().Z(), bounds.Max().Z())));
        }

        static constexpr float AxisValue(const Vector3f& value, int axis) noexcept
        {
            return axis == 0 ? value.X() : (axis == 1 ? value.Y() : value.Z());
        }

        static int LargestAxis(const Boxf& bounds) noexcept
        {
            const Vector3f extents = bounds.Extents();
            if (extents.X() >= extents.Y() && extents.X() >= extents.Z())
            {
                return 0;
            }

            return extents.Y() >= extents.Z() ? 1 : 2;
        }

        static bool NodeMayPassFilter(const Node& node, QueryFilter filter) noexcept
        {
            return (node.CombinedMask & filter.IncludeMask) != 0u;
        }

        static void SortResults(std::vector<ElementId>& results)
        {
            std::sort(results.begin(), results.end());
            results.erase(std::unique(results.begin(), results.end()), results.end());
        }

        int BuildNode(std::size_t first, std::size_t count)
        {
            const int nodeIndex = static_cast<int>(m_Nodes.size());
            m_Nodes.push_back(Node{});
            Node& node = m_Nodes[static_cast<std::size_t>(nodeIndex)];
            node.First = first;
            node.Count = count;

            Boxf aggregate = m_Entries[first].Bounds;
            std::uint32_t combinedMask = 0u;
            for (std::size_t index = first; index < first + count; ++index)
            {
                aggregate.Include(m_Entries[index].Bounds.Min());
                aggregate.Include(m_Entries[index].Bounds.Max());
                combinedMask |= m_Entries[index].FilterMask;
            }

            node.Bounds = aggregate;
            node.CombinedMask = combinedMask;

            if (count <= LeafSize)
            {
                return nodeIndex;
            }

            const int axis = LargestAxis(aggregate);
            const std::size_t middle = first + (count / 2);
            std::sort(
                m_Entries.begin() + static_cast<std::ptrdiff_t>(first),
                m_Entries.begin() + static_cast<std::ptrdiff_t>(first + count),
                [axis](const StoredEntry& a, const StoredEntry& b)
                {
                    const float aAxis = AxisValue(a.Center, axis);
                    const float bAxis = AxisValue(b.Center, axis);
                    if (aAxis < bAxis)
                    {
                        return true;
                    }

                    if (bAxis < aAxis)
                    {
                        return false;
                    }

                    return a.Id < b.Id;
                });

            const int left = BuildNode(first, middle - first);
            const int right = BuildNode(middle, first + count - middle);
            m_Nodes[static_cast<std::size_t>(nodeIndex)].Left = left;
            m_Nodes[static_cast<std::size_t>(nodeIndex)].Right = right;
            m_Nodes[static_cast<std::size_t>(nodeIndex)].First = 0;
            m_Nodes[static_cast<std::size_t>(nodeIndex)].Count = 0;
            return nodeIndex;
        }

        template <class Visitor>
        bool VisitBoxNode(std::size_t nodeIndex, const Boxf& bounds, QueryFilter filter, Visitor& visitor) const
        {
            const Node& node = m_Nodes[nodeIndex];
            if (!NodeMayPassFilter(node, filter) || !node.Bounds.Intersects(bounds))
            {
                return true;
            }

            if (node.IsLeaf())
            {
                for (std::size_t index = node.First; index < node.First + node.Count; ++index)
                {
                    const StoredEntry& entry = m_Entries[index];
                    if (filter.Allows(entry.FilterMask) && entry.Bounds.Intersects(bounds))
                    {
                        if (!visitor(entry.Id, entry.Bounds))
                        {
                            return false;
                        }
                    }
                }
                return true;
            }

            return VisitBoxNode(static_cast<std::size_t>(node.Left), bounds, filter, visitor)
                && VisitBoxNode(static_cast<std::size_t>(node.Right), bounds, filter, visitor);
        }

        template <class Visitor>
        bool VisitSphereNode(std::size_t nodeIndex, const Spheref& sphere, QueryFilter filter, Visitor& visitor) const
        {
            const Node& node = m_Nodes[nodeIndex];
            if (!NodeMayPassFilter(node, filter) || !SphereAABBIntersection(sphere, node.Bounds))
            {
                return true;
            }

            if (node.IsLeaf())
            {
                for (std::size_t index = node.First; index < node.First + node.Count; ++index)
                {
                    const StoredEntry& entry = m_Entries[index];
                    if (filter.Allows(entry.FilterMask) && SphereAABBIntersection(sphere, entry.Bounds))
                    {
                        if (!visitor(entry.Id, entry.Bounds))
                        {
                            return false;
                        }
                    }
                }
                return true;
            }

            return VisitSphereNode(static_cast<std::size_t>(node.Left), sphere, filter, visitor)
                && VisitSphereNode(static_cast<std::size_t>(node.Right), sphere, filter, visitor);
        }

        std::vector<StoredEntry> m_Entries;
        std::vector<Node> m_Nodes;
    };
}
