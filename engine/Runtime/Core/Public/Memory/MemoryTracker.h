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

    [[nodiscard]] LeakReport CaptureLeakReportForTesting();
    [[nodiscard]] FreeResult FreeForTesting(void* pointer);
}
