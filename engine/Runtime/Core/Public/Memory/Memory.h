#pragma once

#include "Memory/MemoryStats.h"
#include "Memory/MemoryTag.h"
#include "Memory/MemoryTracker.h"
#include "Misc/SourceLocation.h"

#include <cstddef>
#include <string_view>

namespace Ant::Memory
{
    [[nodiscard]] void* Malloc(
        std::size_t size,
        Tag tag = Tag::Unknown,
        Ant::SourceLocation location = Ant::SourceLocation::Current());

    [[nodiscard]] void* Realloc(
        void* pointer,
        std::size_t size,
        Tag tag = Tag::Unknown,
        Ant::SourceLocation location = Ant::SourceLocation::Current());

    [[nodiscard]] FreeResult TryFree(void* pointer);
    void Free(void* pointer);

    [[nodiscard]] void* AlignedMalloc(
        std::size_t size,
        std::size_t alignment,
        Tag tag = Tag::Unknown,
        Ant::SourceLocation location = Ant::SourceLocation::Current());

    void AlignedFree(void* pointer);

    [[nodiscard]] MemoryStats GetStats();
    [[nodiscard]] TagStats GetTagStats(Tag tag);
    void ResetStatsForTesting();
    void DumpMemorySummaryToLog(std::string_view label = "Memory summary");
}
