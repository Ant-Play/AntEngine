#include "Memory/Memory.h"

#include "Logging/Log.h"
#include "Memory/MemoryScope.h"
#include "Memory/MemoryTracker.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <malloc.h>
#include <mutex>
#include <new>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#ifndef ANT_MEMORY_TRACKING_MODE
#error "ANT_MEMORY_TRACKING_MODE must be defined as 0, 1, or 2"
#endif

static_assert(
    ANT_MEMORY_TRACKING_MODE >= 0 && ANT_MEMORY_TRACKING_MODE <= 2,
    "ANT_MEMORY_TRACKING_MODE must be 0=off, 1=counters, or 2=full");

namespace Ant::Memory
{
    namespace
    {
        constexpr TrackingMode BuildTrackingMode =
            static_cast<TrackingMode>(ANT_MEMORY_TRACKING_MODE);
        constexpr std::size_t TombstoneCapacity = 1024;
        constexpr std::size_t TagCount = static_cast<std::size_t>(Tag::Test) + 1;

        struct CompactAllocationInfo
        {
            std::size_t m_Size = 0;
            std::size_t m_Alignment = 0;
            Tag m_Tag = Tag::Unknown;
        };

        struct TrackerState final
        {
            std::mutex m_Mutex;
#if ANT_MEMORY_TRACKING_MODE > 0
            MemoryStats m_Stats;
            std::array<TagStats, TagCount> m_TagStats{};
#endif
#if ANT_MEMORY_TRACKING_MODE <= 1
            std::unordered_map<void*, CompactAllocationInfo> m_Allocations;
#else
            std::unordered_map<void*, AllocationInfo> m_Allocations;
            std::array<AllocationInfo, TombstoneCapacity> m_Tombstones{};
            std::unordered_set<void*> m_TombstoneLookup;
            std::size_t m_TombstoneCount = 0;
            std::size_t m_NextTombstoneIndex = 0;
            std::uint64_t m_NextSequence = 1;
#endif
        };

        std::atomic_bool g_bFailNextMetadataAllocation = false;

        TrackerState& GetTrackerState()
        {
            static TrackerState state;
            return state;
        }

        thread_local bool g_bInsideMemoryTracker = false;
        thread_local Tag g_CurrentMemoryTag = Tag::Core;

        class TrackerRecursionGuard final
        {
        public:
            explicit TrackerRecursionGuard(bool& flag) noexcept
                : m_Flag(flag)
                , m_Previous(flag)
            {
                m_Flag = true;
            }

            ~TrackerRecursionGuard()
            {
                m_Flag = m_Previous;
            }

            TrackerRecursionGuard(const TrackerRecursionGuard&) = delete;
            TrackerRecursionGuard& operator=(const TrackerRecursionGuard&) = delete;

        private:
            bool& m_Flag;
            bool m_Previous = false;
        };

        std::size_t ToTagIndex(Tag tag) noexcept
        {
            const std::size_t index = static_cast<std::size_t>(tag);
            return index < TagCount ? index : static_cast<std::size_t>(Tag::Unknown);
        }

        Tag ResolveTag(Tag tag) noexcept
        {
            return tag == Tag::Unknown ? GetCurrentMemoryTag() : tag;
        }

        void* PlatformAlignedMalloc(std::size_t size, std::size_t alignment)
        {
            if (size == 0)
            {
                return nullptr;
            }

#if defined(_MSC_VER)
            return _aligned_malloc(size, alignment);
#else
            const std::size_t alignedSize = ((size + alignment - 1u) / alignment) * alignment;
            return std::aligned_alloc(alignment, alignedSize);
#endif
        }

        void PlatformAlignedFree(void* pointer) noexcept
        {
#if defined(_MSC_VER)
            _aligned_free(pointer);
#else
            std::free(pointer);
#endif
        }

        template <typename TAllocationMap>
        void CompactAllocationMapIfNeeded(TAllocationMap& allocations)
        {
            if (allocations.empty())
            {
                if (allocations.bucket_count() > 16)
                {
                    TAllocationMap empty;
                    allocations.swap(empty);
                }
                return;
            }

            if (allocations.bucket_count() > allocations.size() * 4 + 8)
            {
                try
                {
                    allocations.rehash(allocations.size() * 2);
                }
                catch (...)
                {
                }
            }
        }

#if ANT_MEMORY_TRACKING_MODE == 2
        void RemoveTombstone(TrackerState& state, void* pointer)
        {
            if (state.m_TombstoneLookup.erase(pointer) == 0)
            {
                return;
            }

            const std::size_t oldestIndex =
                (state.m_NextTombstoneIndex + TombstoneCapacity - state.m_TombstoneCount)
                % TombstoneCapacity;
            for (std::size_t offset = 0; offset < state.m_TombstoneCount; ++offset)
            {
                const std::size_t index = (oldestIndex + offset) % TombstoneCapacity;
                if (state.m_Tombstones[index].m_Pointer != pointer)
                {
                    continue;
                }

                for (std::size_t shiftOffset = offset;
                     shiftOffset + 1 < state.m_TombstoneCount;
                     ++shiftOffset)
                {
                    const std::size_t destinationIndex =
                        (oldestIndex + shiftOffset) % TombstoneCapacity;
                    const std::size_t sourceIndex =
                        (destinationIndex + 1) % TombstoneCapacity;
                    state.m_Tombstones[destinationIndex] =
                        std::move(state.m_Tombstones[sourceIndex]);
                }

                const std::size_t lastIndex =
                    (oldestIndex + state.m_TombstoneCount - 1) % TombstoneCapacity;
                state.m_Tombstones[lastIndex] = {};
                --state.m_TombstoneCount;
                state.m_NextTombstoneIndex = lastIndex;
                return;
            }
        }

        void AddTombstone(TrackerState& state, AllocationInfo allocation)
        {
            RemoveTombstone(state, allocation.m_Pointer);
            allocation.m_bFreed = true;
            const auto [lookupIt, bInserted] =
                state.m_TombstoneLookup.insert(allocation.m_Pointer);
            (void)lookupIt;
            if (!bInserted)
            {
                return;
            }

            AllocationInfo& destination =
                state.m_Tombstones[state.m_NextTombstoneIndex];
            if (destination.m_Pointer != nullptr)
            {
                state.m_TombstoneLookup.erase(destination.m_Pointer);
                --state.m_TombstoneCount;
            }
            destination = std::move(allocation);
            ++state.m_TombstoneCount;
            state.m_NextTombstoneIndex =
                (state.m_NextTombstoneIndex + 1) % TombstoneCapacity;
        }

        const AllocationInfo* FindTombstone(const TrackerState& state, void* pointer)
        {
            if (!state.m_TombstoneLookup.contains(pointer))
            {
                return nullptr;
            }

            for (std::size_t offset = 1; offset <= state.m_TombstoneCount; ++offset)
            {
                const std::size_t index =
                    (state.m_NextTombstoneIndex + TombstoneCapacity - offset)
                    % TombstoneCapacity;
                if (state.m_Tombstones[index].m_Pointer == pointer)
                {
                    return &state.m_Tombstones[index];
                }
            }
            return nullptr;
        }
#endif

        void RecordAllocation(
            void* pointer,
            std::size_t size,
            std::size_t alignment,
            Tag tag,
            SourceLocation location)
        {
            if (pointer == nullptr || g_bInsideMemoryTracker)
            {
                return;
            }

            TrackerRecursionGuard recursionGuard(g_bInsideMemoryTracker);
            if (g_bFailNextMetadataAllocation.exchange(false))
            {
                throw std::bad_alloc();
            }

            TrackerState& state = GetTrackerState();
            std::scoped_lock lock(state.m_Mutex);

#if ANT_MEMORY_TRACKING_MODE <= 1
            const auto [allocationIt, bInserted] = state.m_Allocations.emplace(
                pointer,
                CompactAllocationInfo{
                    .m_Size = size,
                    .m_Alignment = alignment,
                    .m_Tag = tag,
                });
#else
            RemoveTombstone(state, pointer);
            AllocationInfo info;
            info.m_Pointer = pointer;
            info.m_Size = size;
            info.m_Alignment = alignment;
            info.m_Tag = tag;
            info.m_Location = location;
            info.m_ThreadId = std::this_thread::get_id();
            info.m_Sequence = state.m_NextSequence;
            const auto [allocationIt, bInserted] =
                state.m_Allocations.emplace(pointer, std::move(info));
#endif
            (void)allocationIt;
            if (!bInserted)
            {
                return;
            }
#if ANT_MEMORY_TRACKING_MODE == 2
            ++state.m_NextSequence;
            if (state.m_NextSequence == 0)
            {
                state.m_NextSequence = 1;
            }
#else
            (void)location;
#endif

#if ANT_MEMORY_TRACKING_MODE > 0
            state.m_Stats.m_LiveBytes += size;
            state.m_Stats.m_PeakBytes =
                std::max(state.m_Stats.m_PeakBytes, state.m_Stats.m_LiveBytes);
            ++state.m_Stats.m_AllocationCount;

            TagStats& tagStats = state.m_TagStats[ToTagIndex(tag)];
            tagStats.m_LiveBytes += size;
            tagStats.m_PeakBytes = std::max(tagStats.m_PeakBytes, tagStats.m_LiveBytes);
            ++tagStats.m_AllocationCount;
#endif
        }

        FreeResult RecordFree(void* pointer)
        {
            FreeResult result;
            if (pointer == nullptr)
            {
                result.m_Result = FreeResultCode::NullPointer;
                return result;
            }

            if (g_bInsideMemoryTracker)
            {
                result.m_Result = FreeResultCode::Success;
                return result;
            }

            TrackerRecursionGuard recursionGuard(g_bInsideMemoryTracker);
            TrackerState& state = GetTrackerState();
            std::scoped_lock lock(state.m_Mutex);

            const auto found = state.m_Allocations.find(pointer);
            if (found == state.m_Allocations.end())
            {
#if ANT_MEMORY_TRACKING_MODE == 2
                if (const AllocationInfo* tombstone = FindTombstone(state, pointer))
                {
                    result.m_Result = FreeResultCode::DoubleFree;
                    result.m_Allocation = *tombstone;
                    return result;
                }
#endif
                result.m_Result = FreeResultCode::UnknownPointer;
                return result;
            }

#if ANT_MEMORY_TRACKING_MODE <= 1
            const CompactAllocationInfo allocation = found->second;
            result.m_Allocation.m_Pointer = pointer;
            result.m_Allocation.m_Size = allocation.m_Size;
            result.m_Allocation.m_Alignment = allocation.m_Alignment;
            result.m_Allocation.m_Tag = allocation.m_Tag;
#else
            result.m_Allocation = found->second;
#endif
            state.m_Allocations.erase(found);
            CompactAllocationMapIfNeeded(state.m_Allocations);

#if ANT_MEMORY_TRACKING_MODE > 0
            state.m_Stats.m_LiveBytes -= result.m_Allocation.m_Size;
            ++state.m_Stats.m_FreeCount;
            TagStats& tagStats = state.m_TagStats[ToTagIndex(result.m_Allocation.m_Tag)];
            tagStats.m_LiveBytes -= result.m_Allocation.m_Size;
            ++tagStats.m_FreeCount;
#endif

#if ANT_MEMORY_TRACKING_MODE == 2
            try
            {
                AddTombstone(state, result.m_Allocation);
            }
            catch (...)
            {
            }
#endif
            return result;
        }

        std::size_t GetAllocationSize(void* pointer)
        {
            TrackerState& state = GetTrackerState();
            std::scoped_lock lock(state.m_Mutex);
            const auto found = state.m_Allocations.find(pointer);
            return found != state.m_Allocations.end() ? found->second.m_Size : 0;
        }
    }

    void* Malloc(std::size_t size, Tag tag, SourceLocation location)
    {
        return AlignedMalloc(size, alignof(std::max_align_t), tag, location);
    }

    void* Realloc(void* pointer, std::size_t size, Tag tag, SourceLocation location)
    {
        if (pointer == nullptr)
        {
            return Malloc(size, tag, location);
        }
        if (size == 0)
        {
            Free(pointer);
            return nullptr;
        }

        const std::size_t oldSize = GetAllocationSize(pointer);
        if (oldSize == 0)
        {
            return nullptr;
        }

        void* newPointer = Malloc(size, tag, location);
        if (newPointer == nullptr)
        {
            return nullptr;
        }

        std::memcpy(newPointer, pointer, std::min(oldSize, size));
        Free(pointer);
        return newPointer;
    }

    FreeResult TryFree(void* pointer)
    {
        const FreeResult result = RecordFree(pointer);
        if (result.m_Result == FreeResultCode::Success)
        {
            PlatformAlignedFree(pointer);
        }
        return result;
    }

    void Free(void* pointer)
    {
        (void)TryFree(pointer);
    }

    void* AlignedMalloc(std::size_t size, std::size_t alignment, Tag tag, SourceLocation location)
    {
        if (size == 0)
        {
            return nullptr;
        }

        void* pointer = PlatformAlignedMalloc(size, alignment);
        try
        {
            RecordAllocation(pointer, size, alignment, ResolveTag(tag), location);
        }
        catch (...)
        {
            PlatformAlignedFree(pointer);
            return nullptr;
        }
        return pointer;
    }

    void AlignedFree(void* pointer)
    {
        Free(pointer);
    }

    TrackingMode GetTrackingMode() noexcept
    {
        return BuildTrackingMode;
    }

    MemoryStats GetStats()
    {
#if ANT_MEMORY_TRACKING_MODE == 0
        return {};
#else
        TrackerState& state = GetTrackerState();
        std::scoped_lock lock(state.m_Mutex);
        return state.m_Stats;
#endif
    }

    TagStats GetTagStats(Tag tag)
    {
#if ANT_MEMORY_TRACKING_MODE == 0
        (void)tag;
        return {};
#else
        TrackerState& state = GetTrackerState();
        std::scoped_lock lock(state.m_Mutex);
        return state.m_TagStats[ToTagIndex(tag)];
#endif
    }

    void ResetStatsForTesting()
    {
        if (g_bInsideMemoryTracker)
        {
            return;
        }
        TrackerRecursionGuard recursionGuard(g_bInsideMemoryTracker);
        TrackerState& state = GetTrackerState();
        std::scoped_lock lock(state.m_Mutex);
#if ANT_MEMORY_TRACKING_MODE > 0
        state.m_Stats = {};
        state.m_TagStats.fill({});
#endif
        state.m_Allocations.clear();
        CompactAllocationMapIfNeeded(state.m_Allocations);
#if ANT_MEMORY_TRACKING_MODE == 2
        state.m_Tombstones.fill({});
        state.m_TombstoneLookup.clear();
        state.m_TombstoneLookup.rehash(0);
        state.m_TombstoneCount = 0;
        state.m_NextTombstoneIndex = 0;
        state.m_NextSequence = 1;
#endif
        g_bFailNextMetadataAllocation = false;
    }

    void DumpMemorySummaryToLog(std::string_view label)
    {
        if (g_bInsideMemoryTracker)
        {
            std::cerr << "[Display][LogCore] " << label
                      << ": tracker recursion active; counters unavailable\n";
            return;
        }

        const MemoryStats stats = GetStats();
        ANT_LOG(
            Ant::Core::LogCore,
            Display,
            "{}: live={} peak={} allocations={} frees={}",
            label,
            stats.m_LiveBytes,
            stats.m_PeakBytes,
            stats.m_AllocationCount,
            stats.m_FreeCount);
    }

    ScopedMemoryTag::ScopedMemoryTag(Tag tag) noexcept
        : m_PreviousTag(g_CurrentMemoryTag)
    {
        g_CurrentMemoryTag = tag;
    }

    ScopedMemoryTag::~ScopedMemoryTag()
    {
        g_CurrentMemoryTag = m_PreviousTag;
    }

    Tag GetCurrentMemoryTag() noexcept
    {
        return g_CurrentMemoryTag;
    }

    TrackerMetadataStats CaptureTrackerMetadataStatsForTesting()
    {
        TrackerMetadataStats metadata;
        if (g_bInsideMemoryTracker)
        {
            return metadata;
        }
        TrackerRecursionGuard recursionGuard(g_bInsideMemoryTracker);
        TrackerState& state = GetTrackerState();
        std::scoped_lock lock(state.m_Mutex);
        metadata.m_OwnershipRecordCount = state.m_Allocations.size();
        metadata.m_OwnershipBucketCount = state.m_Allocations.bucket_count();
#if ANT_MEMORY_TRACKING_MODE == 2
        metadata.m_FullLiveAllocationRecordCount = state.m_Allocations.size();
        metadata.m_TombstoneCount = state.m_TombstoneCount;
        metadata.m_TombstoneCapacity = TombstoneCapacity;
#endif
        return metadata;
    }

    void InjectTrackerMetadataAllocationFailureForTesting() noexcept
    {
        g_bFailNextMetadataAllocation = true;
    }

    LeakReport CaptureLeakReportForTesting()
    {
        LeakReport report;
#if ANT_MEMORY_TRACKING_MODE > 0
        if (g_bInsideMemoryTracker)
        {
            return report;
        }
        TrackerRecursionGuard recursionGuard(g_bInsideMemoryTracker);
        TrackerState& state = GetTrackerState();
        std::scoped_lock lock(state.m_Mutex);

        state.m_Stats.m_LeakCount = 0;
        for (TagStats& tagStats : state.m_TagStats)
        {
            tagStats.m_LeakCount = 0;
        }

        for (const auto& [pointer, allocation] : state.m_Allocations)
        {
            (void)pointer;
            ++report.m_TotalLeaks;
            report.m_TotalLeakedBytes += allocation.m_Size;

            TagStats& reportTagStats = report.m_TagLeaks[allocation.m_Tag];
            ++reportTagStats.m_LeakCount;
            reportTagStats.m_LiveBytes += allocation.m_Size;
            reportTagStats.m_PeakBytes =
                std::max(reportTagStats.m_PeakBytes, reportTagStats.m_LiveBytes);
#if ANT_MEMORY_TRACKING_MODE == 2
            report.m_LeakedAllocations.push_back(allocation);
#endif
        }

        state.m_Stats.m_LeakCount = report.m_TotalLeaks;
        for (const auto& [tag, tagStats] : report.m_TagLeaks)
        {
            state.m_TagStats[ToTagIndex(tag)].m_LeakCount = tagStats.m_LeakCount;
        }
#endif
        return report;
    }

    FreeResult FreeForTesting(void* pointer)
    {
        return RecordFree(pointer);
    }
}
