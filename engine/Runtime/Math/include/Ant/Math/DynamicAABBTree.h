#pragma once

#include <Ant/Math/Geometry.h>
#include <Ant/Math/MathCommon.h>
#include <Ant/Math/StaticAABBTree.h>
#include <Ant/Math/Vector.h>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace Ant::Math
{
    class DynamicAABBTree
    {
    public:
        using ElementId = std::uint64_t;

        struct Entry
        {
            ElementId Id = 0u;
            Boxf Bounds;
            std::uint32_t FilterMask = 0xffffffffu;
        };

        void Clear() noexcept
        {
            m_Entries.clear();
            m_StaticTree.Clear();
            m_Dirty = false;
        }

        std::size_t Count() const noexcept
        {
            return m_Entries.size();
        }

        bool IsDirty() const noexcept
        {
            return m_Dirty;
        }

        void Add(ElementId id, const Boxf& bounds, std::uint32_t filterMask = 0xffffffffu)
        {
            if (Entry* existing = FindMutable(id))
            {
                existing->Bounds = NormalizeBounds(bounds);
                existing->FilterMask = filterMask;
                m_Dirty = true;
                return;
            }

            m_Entries.push_back(Entry{ id, NormalizeBounds(bounds), filterMask });
            m_Dirty = true;
        }

        bool Update(ElementId id, const Boxf& bounds, std::uint32_t filterMask = 0xffffffffu)
        {
            if (Entry* existing = FindMutable(id))
            {
                existing->Bounds = NormalizeBounds(bounds);
                existing->FilterMask = filterMask;
                m_Dirty = true;
                return true;
            }

            Add(id, bounds, filterMask);
            return false;
        }

        bool Refit(ElementId id, const Boxf& bounds)
        {
            if (Entry* existing = FindMutable(id))
            {
                existing->Bounds = NormalizeBounds(bounds);
                m_Dirty = true;
                return true;
            }

            return false;
        }

        bool Remove(ElementId id)
        {
            for (auto it = m_Entries.begin(); it != m_Entries.end(); ++it)
            {
                if (it->Id == id)
                {
                    m_Entries.erase(it);
                    m_Dirty = true;
                    return true;
                }
            }

            return false;
        }

        void Rebuild() const
        {
            std::vector<StaticAABBTree::Entry> entries;
            entries.reserve(m_Entries.size());
            for (const Entry& entry : m_Entries)
            {
                entries.push_back(StaticAABBTree::Entry{ entry.Id, entry.Bounds, entry.FilterMask });
            }

            m_StaticTree.Build(entries);
            m_Dirty = false;
        }

        std::vector<ElementId> Query(const Boxf& bounds, QueryFilter filter = {}) const
        {
            EnsureBuilt();
            return m_StaticTree.Query(bounds, filter);
        }

        std::vector<ElementId> Query(const Spheref& sphere, QueryFilter filter = {}) const
        {
            EnsureBuilt();
            return m_StaticTree.Query(sphere, filter);
        }

        template <class Visitor>
        bool Visit(const Boxf& bounds, Visitor&& visitor, QueryFilter filter = {}) const
        {
            EnsureBuilt();
            return m_StaticTree.Visit(bounds, visitor, filter);
        }

        template <class Visitor>
        bool Visit(const Spheref& sphere, Visitor&& visitor, QueryFilter filter = {}) const
        {
            EnsureBuilt();
            return m_StaticTree.Visit(sphere, visitor, filter);
        }

    private:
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

        Entry* FindMutable(ElementId id) noexcept
        {
            for (Entry& entry : m_Entries)
            {
                if (entry.Id == id)
                {
                    return &entry;
                }
            }

            return nullptr;
        }

        void EnsureBuilt() const
        {
            if (m_Dirty)
            {
                Rebuild();
            }
        }

        std::vector<Entry> m_Entries;
        mutable StaticAABBTree m_StaticTree;
        mutable bool m_Dirty = false;
    };
}
