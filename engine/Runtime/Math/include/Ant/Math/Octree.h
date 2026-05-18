#pragma once

#include <Ant/Math/Geometry.h>
#include <Ant/Math/GeometryQueries.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace Ant::Math
{
    class Octree
    {
    public:
        using ElementId = std::uint64_t;

        struct Entry
        {
            ElementId Id = 0u;
            Box Bounds;
        };

        explicit Octree(const Box& worldBounds, int maxDepth = 6, int nodeCapacity = 8)
            : m_WorldBounds(NormalizeBox(worldBounds))
            , m_MaxDepth(Ant::Math::Max(0, maxDepth))
            , m_NodeCapacity(Ant::Math::Max(1, nodeCapacity))
            , m_Root(m_WorldBounds)
        {
        }

        void Clear()
        {
            m_Root = Node(m_WorldBounds);
            m_Count = 0u;
        }

        void Add(ElementId id, const Box& bounds)
        {
            Remove(id);
            Insert(m_Root, Entry{ id, NormalizeBox(bounds) }, 0);
            ++m_Count;
        }

        bool Update(ElementId id, const Box& bounds)
        {
            const bool existed = Remove(id);
            Add(id, bounds);
            return existed;
        }

        bool Remove(ElementId id)
        {
            if (!RemoveFromNode(m_Root, id))
            {
                return false;
            }

            --m_Count;
            return true;
        }

        std::vector<ElementId> Query(const Box& bounds) const
        {
            std::vector<ElementId> results;
            QueryNode(m_Root, NormalizeBox(bounds), results);
            return results;
        }

        std::vector<ElementId> Query(const Sphere& sphere) const
        {
            const Vector3 extents(sphere.Radius(), sphere.Radius(), sphere.Radius());
            const Box sphereBounds(sphere.Center() - extents, sphere.Center() + extents);

            std::vector<ElementId> results;
            QueryNode(m_Root, sphere, NormalizeBox(sphereBounds), results);
            return results;
        }

        std::size_t Count() const noexcept
        {
            return m_Count;
        }

        const Box& WorldBounds() const noexcept
        {
            return m_WorldBounds;
        }

    private:
        struct Node
        {
            explicit Node(const Box& bounds)
                : Bounds(bounds)
            {
            }

            Box Bounds;
            std::vector<Entry> Entries;
            std::array<std::unique_ptr<Node>, 8u> Children;
        };

        static Box NormalizeBox(const Box& box) noexcept
        {
            const Vector3 minPoint(
                Ant::Math::Min(box.Min().X(), box.Max().X()),
                Ant::Math::Min(box.Min().Y(), box.Max().Y()),
                Ant::Math::Min(box.Min().Z(), box.Max().Z()));
            const Vector3 maxPoint(
                Ant::Math::Max(box.Min().X(), box.Max().X()),
                Ant::Math::Max(box.Min().Y(), box.Max().Y()),
                Ant::Math::Max(box.Min().Z(), box.Max().Z()));
            return Box(minPoint, maxPoint);
        }

        static Box ChildBounds(const Box& bounds, int childIndex) noexcept
        {
            const Vector3 center = bounds.Center();
            const Vector3& min = bounds.Min();
            const Vector3& max = bounds.Max();

            return Box(
                Vector3(
                    (childIndex & 1) != 0 ? center.X() : min.X(),
                    (childIndex & 2) != 0 ? center.Y() : min.Y(),
                    (childIndex & 4) != 0 ? center.Z() : min.Z()),
                Vector3(
                    (childIndex & 1) != 0 ? max.X() : center.X(),
                    (childIndex & 2) != 0 ? max.Y() : center.Y(),
                    (childIndex & 4) != 0 ? max.Z() : center.Z()));
        }

        static int ContainingChildIndex(const Node& node, const Box& bounds) noexcept
        {
            for (int childIndex = 0; childIndex < 8; ++childIndex)
            {
                if (ChildBounds(node.Bounds, childIndex).Contains(bounds))
                {
                    return childIndex;
                }
            }

            return -1;
        }

        void Insert(Node& node, const Entry& entry, int depth)
        {
            if (depth < m_MaxDepth)
            {
                const int childIndex = ContainingChildIndex(node, entry.Bounds);
                if (childIndex >= 0)
                {
                    std::unique_ptr<Node>& child = node.Children[static_cast<std::size_t>(childIndex)];
                    if (!child)
                    {
                        child = std::make_unique<Node>(ChildBounds(node.Bounds, childIndex));
                    }

                    Insert(*child, entry, depth + 1);
                    return;
                }
            }

            node.Entries.push_back(entry);

            if (static_cast<int>(node.Entries.size()) > m_NodeCapacity && depth < m_MaxDepth)
            {
                RedistributeContainedEntries(node, depth);
            }
        }

        void RedistributeContainedEntries(Node& node, int depth)
        {
            for (std::size_t index = 0u; index < node.Entries.size();)
            {
                const int childIndex = ContainingChildIndex(node, node.Entries[index].Bounds);
                if (childIndex < 0)
                {
                    ++index;
                    continue;
                }

                Entry entry = node.Entries[index];
                node.Entries.erase(node.Entries.begin() + static_cast<std::ptrdiff_t>(index));

                std::unique_ptr<Node>& child = node.Children[static_cast<std::size_t>(childIndex)];
                if (!child)
                {
                    child = std::make_unique<Node>(ChildBounds(node.Bounds, childIndex));
                }

                Insert(*child, entry, depth + 1);
            }
        }

        bool RemoveFromNode(Node& node, ElementId id)
        {
            for (auto entry = node.Entries.begin(); entry != node.Entries.end(); ++entry)
            {
                if (entry->Id == id)
                {
                    node.Entries.erase(entry);
                    return true;
                }
            }

            for (std::unique_ptr<Node>& child : node.Children)
            {
                if (child && RemoveFromNode(*child, id))
                {
                    return true;
                }
            }

            return false;
        }

        void QueryNode(const Node& node, const Box& bounds, std::vector<ElementId>& results) const
        {
            for (const Entry& entry : node.Entries)
            {
                if (entry.Bounds.Intersects(bounds) && !ContainsId(results, entry.Id))
                {
                    results.push_back(entry.Id);
                }
            }

            if (!node.Bounds.Intersects(bounds))
            {
                return;
            }

            for (const std::unique_ptr<Node>& child : node.Children)
            {
                if (child)
                {
                    QueryNode(*child, bounds, results);
                }
            }
        }

        void QueryNode(
            const Node& node,
            const Sphere& sphere,
            const Box& sphereBounds,
            std::vector<ElementId>& results) const
        {
            for (const Entry& entry : node.Entries)
            {
                if (entry.Bounds.Intersects(sphereBounds)
                    && SphereAABBIntersection(sphere, entry.Bounds)
                    && !ContainsId(results, entry.Id))
                {
                    results.push_back(entry.Id);
                }
            }

            if (!node.Bounds.Intersects(sphereBounds))
            {
                return;
            }

            for (const std::unique_ptr<Node>& child : node.Children)
            {
                if (child)
                {
                    QueryNode(*child, sphere, sphereBounds, results);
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

        Box m_WorldBounds;
        int m_MaxDepth = 0;
        int m_NodeCapacity = 1;
        Node m_Root;
        std::size_t m_Count = 0u;
    };
}
