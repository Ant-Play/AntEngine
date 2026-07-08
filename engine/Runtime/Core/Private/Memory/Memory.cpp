#include "Memory/Memory.h"

#include "Logging/Log.h"
#include "Memory/MemoryScope.h"
#include "Memory/MemoryTracker.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <malloc.h>
#include <mutex>
#include <unordered_map>
#include <utility>

namespace Ant::Memory
{
    namespace
    {
        struct TrackerState final
        {
            std::mutex m_Mutex;
            MemoryStats m_Stats;
            std::map<Tag, TagStats> m_TagStats;
            std::unordered_map<void*, AllocationInfo> m_Allocations;
            std::uint64_t m_NextSequence = 1;
        };

        thread_local bool g_bInsideMemoryTracker = false;
        thread_local Tag g_CurrentMemoryTag = Tag::Core;

        TrackerState& GetTrackerState()
        {
            static TrackerState state;
            return state;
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

            g_bInsideMemoryTracker = true;
            TrackerState& state = GetTrackerState();
            std::scoped_lock lock(state.m_Mutex);

            AllocationInfo info;
            info.m_Pointer = pointer;
            info.m_Size = size;
            info.m_Alignment = alignment;
            info.m_Tag = tag;
            info.m_Location = location;
            info.m_ThreadId = std::this_thread::get_id();
            info.m_Sequence = state.m_NextSequence++;

            state.m_Allocations[pointer] = info;
            state.m_Stats.m_LiveBytes += size;
            state.m_Stats.m_PeakBytes =
                std::max(state.m_Stats.m_PeakBytes, state.m_Stats.m_LiveBytes);
            ++state.m_Stats.m_AllocationCount;

            TagStats& tagStats = state.m_TagStats[tag];
            tagStats.m_LiveBytes += size;
            tagStats.m_PeakBytes = std::max(tagStats.m_PeakBytes, tagStats.m_LiveBytes);
            ++tagStats.m_AllocationCount;
            g_bInsideMemoryTracker = false;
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

            g_bInsideMemoryTracker = true;
            TrackerState& state = GetTrackerState();
            std::scoped_lock lock(state.m_Mutex);

            const auto found = state.m_Allocations.find(pointer);
            if (found == state.m_Allocations.end())
            {
                result.m_Result = FreeResultCode::UnknownPointer;
                g_bInsideMemoryTracker = false;
                return result;
            }

            result.m_Allocation = found->second;
            if (found->second.m_bFreed)
            {
                result.m_Result = FreeResultCode::DoubleFree;
                g_bInsideMemoryTracker = false;
                return result;
            }

            found->second.m_bFreed = true;
            state.m_Stats.m_LiveBytes -= found->second.m_Size;
            ++state.m_Stats.m_FreeCount;

            TagStats& tagStats = state.m_TagStats[found->second.m_Tag];
            tagStats.m_LiveBytes -= found->second.m_Size;
            ++tagStats.m_FreeCount;
            g_bInsideMemoryTracker = false;
            return result;
        }

        std::size_t GetAllocationSize(void* pointer)
        {
            TrackerState& state = GetTrackerState();
            std::scoped_lock lock(state.m_Mutex);
            const auto found = state.m_Allocations.find(pointer);
            if (found == state.m_Allocations.end() || found->second.m_bFreed)
            {
                return 0;
            }

            return found->second.m_Size;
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
        RecordAllocation(pointer, size, alignment, ResolveTag(tag), location);
        return pointer;
    }

    void AlignedFree(void* pointer)
    {
        Free(pointer);
    }

    MemoryStats GetStats()
    {
        TrackerState& state = GetTrackerState();
        std::scoped_lock lock(state.m_Mutex);
        return state.m_Stats;
    }

    TagStats GetTagStats(Tag tag)
    {
        TrackerState& state = GetTrackerState();
        std::scoped_lock lock(state.m_Mutex);
        if (const auto found = state.m_TagStats.find(tag); found != state.m_TagStats.end())
        {
            return found->second;
        }

        return {};
    }

    void ResetStatsForTesting()
    {
        TrackerState& state = GetTrackerState();
        std::scoped_lock lock(state.m_Mutex);
        state.m_Stats = {};
        state.m_TagStats.clear();
        state.m_Allocations.clear();
        state.m_NextSequence = 1;
    }

    void DumpMemorySummaryToLog(std::string_view label)
    {
        const MemoryStats stats = GetStats();
        if (g_bInsideMemoryTracker)
        {
            std::cerr << "[Display][LogCore] " << label << ": live=" << stats.m_LiveBytes
                      << " peak=" << stats.m_PeakBytes
                      << " allocations=" << stats.m_AllocationCount
                      << " frees=" << stats.m_FreeCount << '\n';
            return;
        }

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

    LeakReport CaptureLeakReportForTesting()
    {
        LeakReport report;
        TrackerState& state = GetTrackerState();
        std::scoped_lock lock(state.m_Mutex);

        for (const auto& [pointer, allocation] : state.m_Allocations)
        {
            (void)pointer;
            if (allocation.m_bFreed)
            {
                continue;
            }

            ++report.m_TotalLeaks;
            report.m_TotalLeakedBytes += allocation.m_Size;
            report.m_LeakedAllocations.push_back(allocation);

            TagStats& tagStats = report.m_TagLeaks[allocation.m_Tag];
            ++tagStats.m_LeakCount;
            tagStats.m_LiveBytes += allocation.m_Size;
            tagStats.m_PeakBytes = std::max(tagStats.m_PeakBytes, tagStats.m_LiveBytes);
        }

        state.m_Stats.m_LeakCount = report.m_TotalLeaks;
        for (auto& [tag, tagStats] : state.m_TagStats)
        {
            if (const auto found = report.m_TagLeaks.find(tag); found != report.m_TagLeaks.end())
            {
                tagStats.m_LeakCount = found->second.m_LeakCount;
            }
        }

        return report;
    }

    FreeResult FreeForTesting(void* pointer)
    {
        return RecordFree(pointer);
    }
}
