#pragma once

#include "Memory/MemoryStats.h"
#include "Memory/MemoryTag.h"
#include "Misc/SourceLocation.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <thread>
#include <vector>

namespace Ant::Memory
{
    enum class TrackingMode : std::uint8_t
    {
        Off = 0,
        Counters = 1,
        Full = 2,
    };

    struct AllocationInfo
    {
        void* m_Pointer = nullptr;
        std::size_t m_Size = 0;
        std::size_t m_Alignment = 0;
        Tag m_Tag = Tag::Unknown;
        SourceLocation m_Location;
        std::thread::id m_ThreadId;
        std::uint64_t m_Sequence = 0;
        bool m_bFreed = false;
    };

    enum class FreeResultCode
    {
        Success,
        NullPointer,
        UnknownPointer,
        DoubleFree,
    };

    struct FreeResult
    {
        FreeResultCode m_Result = FreeResultCode::Success;
        AllocationInfo m_Allocation;
    };

    struct LeakReport
    {
        std::uint64_t m_TotalLeaks = 0;
        std::size_t m_TotalLeakedBytes = 0;
        std::map<Tag, TagStats> m_TagLeaks;
        std::vector<AllocationInfo> m_LeakedAllocations;
    };

    struct TrackerMetadataStats
    {
        std::size_t m_OwnershipRecordCount = 0;
        std::size_t m_OwnershipBucketCount = 0;
        std::size_t m_FullLiveAllocationRecordCount = 0;
        std::size_t m_TombstoneCount = 0;
        std::size_t m_TombstoneCapacity = 0;
        std::uint64_t m_TombstoneEvictionCount = 0;
        bool m_bTombstoneHistoryTruncated = false;
    };

    [[nodiscard]] TrackingMode GetTrackingMode() noexcept;
    [[nodiscard]] TrackerMetadataStats CaptureTrackerMetadataStatsForTesting();
    void InjectTrackerMetadataAllocationFailureForTesting() noexcept;
    void InjectTombstoneEvictionCountForTesting(std::uint64_t evictionCount);
    void InjectNextAllocationSequenceForTesting(std::uint64_t nextSequence);
    // Test-only seam for deterministic numeric-address reuse coverage. The
    // caller retains ownership of the platform allocation and must eventually
    // release it through TryFree after re-recording succeeds.
    [[nodiscard]] bool RecordAllocationAddressForTesting(
        void* pointer,
        std::size_t size,
        std::size_t alignment,
        Tag tag) noexcept;
    [[nodiscard]] LeakReport CaptureLeakReportForTesting();
    [[nodiscard]] FreeResult FreeForTesting(void* pointer);
}
