#pragma once

#include <cstddef>
#include <cstdint>

namespace Ant::Memory
{
    struct TagStats
    {
        std::size_t m_LiveBytes = 0;
        std::size_t m_PeakBytes = 0;
        std::uint64_t m_AllocationCount = 0;
        std::uint64_t m_FreeCount = 0;
        std::uint64_t m_LeakCount = 0;
    };

    struct MemoryStats
    {
        std::size_t m_LiveBytes = 0;
        std::size_t m_PeakBytes = 0;
        std::uint64_t m_AllocationCount = 0;
        std::uint64_t m_FreeCount = 0;
        std::uint64_t m_LeakCount = 0;
    };
}
