#pragma once

#include <algorithm>
#include <cassert>
#include <cstdint>

namespace Ant::Asset
{
    struct ResidencyBudgetStats final
    {
        std::uint64_t m_CapacityBytes = 0;
        std::uint64_t m_ResidentBytes = 0;
        std::uint64_t m_PeakResidentBytes = 0;
        std::uint64_t m_FrameUploadLimitBytes = 0;
        std::uint64_t m_FrameUploadBytes = 0;
        std::uint64_t m_PeakFrameUploadBytes = 0;
        std::uint64_t m_TotalUploadBytes = 0;
        std::uint64_t m_DeferredTransfers = 0;
        std::uint64_t m_DeniedReservations = 0;
    };

    // A renderer owns this ledger and charges actual allocations and admitted transfers.
    // Resources remain reserved until their GPU retirement fence has completed.
    class ResidencyBudget final
    {
    public:
        ResidencyBudget(std::uint64_t capacityBytes, std::uint64_t frameUploadBytes) noexcept
            : m_Stats{.m_CapacityBytes = capacityBytes, .m_FrameUploadLimitBytes = frameUploadBytes} {}

        void BeginFrame() noexcept { m_Stats.m_FrameUploadBytes = 0; }

        [[nodiscard]] bool TryTransfer(std::uint64_t bytes) noexcept
        {
            if (bytes > m_Stats.m_FrameUploadLimitBytes - m_Stats.m_FrameUploadBytes)
            {
                ++m_Stats.m_DeferredTransfers;
                return false;
            }
            m_Stats.m_FrameUploadBytes += bytes;
            m_Stats.m_TotalUploadBytes += bytes;
            m_Stats.m_PeakFrameUploadBytes = std::max(m_Stats.m_PeakFrameUploadBytes, m_Stats.m_FrameUploadBytes);
            return true;
        }

        [[nodiscard]] bool TryReserve(std::uint64_t bytes) noexcept
        {
            if (bytes > m_Stats.m_CapacityBytes - m_Stats.m_ResidentBytes)
            {
                ++m_Stats.m_DeniedReservations;
                return false;
            }
            m_Stats.m_ResidentBytes += bytes;
            m_Stats.m_PeakResidentBytes = std::max(m_Stats.m_PeakResidentBytes, m_Stats.m_ResidentBytes);
            return true;
        }

        void Release(std::uint64_t bytes) noexcept
        {
            assert(bytes <= m_Stats.m_ResidentBytes);
            m_Stats.m_ResidentBytes -= std::min(bytes, m_Stats.m_ResidentBytes);
        }

        [[nodiscard]] const ResidencyBudgetStats& GetStats() const noexcept { return m_Stats; }

    private:
        ResidencyBudgetStats m_Stats;
    };
}
