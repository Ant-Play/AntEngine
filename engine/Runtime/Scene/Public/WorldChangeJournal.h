#pragma once

#include "ActorHandle.h"
#include <array>
#include <cstdint>
#include <limits>

namespace Ant::Scene
{
    struct WorldChangeCursor
    {
        std::uint64_t m_World = 0;
        std::uint64_t m_Epoch = 0;
        std::uint64_t m_Sequence = 0;
    };

    // Readers keep independent cursors. A slow reader or bulk World publication
    // falls back to a fresh snapshot. Writing during a lifecycle callback never allocates.
    class WorldChangeJournal final
    {
      public:
        explicit WorldChangeJournal(std::uint64_t worldIdentity) : m_Cursor{worldIdentity, 1, 0} {}
        [[nodiscard]] WorldChangeCursor GetCursor() const noexcept
        {
            return m_Cursor;
        }

        template <class Visitor> bool VisitSince(WorldChangeCursor previous, Visitor&& visit) const
        {
            const auto end = m_Cursor;
            if (previous.m_World != end.m_World || previous.m_Epoch != end.m_Epoch ||
                previous.m_Sequence > end.m_Sequence ||
                end.m_Sequence - previous.m_Sequence > m_Actors.size())
                return false;
            for (auto sequence = previous.m_Sequence; sequence < end.m_Sequence; ++sequence)
                visit(m_Actors[sequence % m_Actors.size()]);
            return true;
        }

      private:
        friend class World;
        void Record(ActorHandle actor) noexcept
        {
            if (!actor.IsValid() ||
                m_Cursor.m_Sequence == std::numeric_limits<std::uint64_t>::max())
            {
                ++m_Cursor.m_Epoch;
                m_Cursor.m_Sequence = 0;
                return;
            }
            m_Actors[m_Cursor.m_Sequence % m_Actors.size()] = actor;
            ++m_Cursor.m_Sequence;
        }
        WorldChangeCursor m_Cursor;
        std::array<ActorHandle, 4096> m_Actors{};
    };
} // namespace Ant::Scene
