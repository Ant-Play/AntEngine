#include "Memory/Memory.h"
#include "Memory/MemoryScope.h"
#include "Memory/MemoryTracker.h"
#include "Logging/Log.h"

#include <catch_amalgamated.hpp>

#include <cstdint>
#include <cstring>

TEST_CASE("AntMemory allocates, reallocates, and frees", "[Core][Memory]")
{
    Ant::Memory::ResetStatsForTesting();

    void* memory = Ant::Memory::Malloc(16, Ant::Memory::Tag::Core);
    REQUIRE(memory != nullptr);
    std::memset(memory, 0x7f, 16);

    void* grown = Ant::Memory::Realloc(memory, 32, Ant::Memory::Tag::Core);
    REQUIRE(grown != nullptr);
    Ant::Memory::Free(grown);

    const Ant::Memory::MemoryStats stats = Ant::Memory::GetStats();
    CHECK(stats.m_LiveBytes == 0);
    CHECK(stats.m_AllocationCount >= 1);
    CHECK(stats.m_FreeCount >= 1);
    CHECK(stats.m_PeakBytes >= 32);
}

TEST_CASE("AntMemory zero-size allocation is null", "[Core][Memory]")
{
    CHECK(Ant::Memory::Malloc(0, Ant::Memory::Tag::Core) == nullptr);
    CHECK(Ant::Memory::Realloc(nullptr, 0, Ant::Memory::Tag::Core) == nullptr);
}

TEST_CASE("AntMemory aligned allocation respects alignment", "[Core][Memory]")
{
    Ant::Memory::ResetStatsForTesting();

    void* memory = Ant::Memory::AlignedMalloc(64, 64, Ant::Memory::Tag::Core);
    REQUIRE(memory != nullptr);
    CHECK(reinterpret_cast<std::uintptr_t>(memory) % 64u == 0u);
    Ant::Memory::AlignedFree(memory);

    CHECK(Ant::Memory::GetStats().m_LiveBytes == 0);
}

TEST_CASE("AntMemory tracks scoped tags", "[Core][Memory]")
{
    Ant::Memory::ResetStatsForTesting();

    CHECK(Ant::Memory::GetCurrentMemoryTag() == Ant::Memory::Tag::Core);
    {
        ANT_MEMORY_SCOPE(Test);
        CHECK(Ant::Memory::GetCurrentMemoryTag() == Ant::Memory::Tag::Test);
        void* memory = Ant::Memory::Malloc(8);
        Ant::Memory::Free(memory);
    }
    CHECK(Ant::Memory::GetCurrentMemoryTag() == Ant::Memory::Tag::Core);

    const Ant::Memory::TagStats testStats = Ant::Memory::GetTagStats(Ant::Memory::Tag::Test);
    CHECK(testStats.m_AllocationCount == 1);
    CHECK(testStats.m_FreeCount == 1);
}

TEST_CASE("MemoryTracker reports leaks by tag", "[Core][Memory]")
{
    Ant::Memory::ResetStatsForTesting();
    void* leaked = Ant::Memory::Malloc(24, Ant::Memory::Tag::Test);

    const Ant::Memory::LeakReport report = Ant::Memory::CaptureLeakReportForTesting();

    CHECK(report.m_TotalLeaks == 1);
    CHECK(report.m_TotalLeakedBytes == 24);
    CHECK(report.m_TagLeaks.at(Ant::Memory::Tag::Test).m_LeakCount == 1);

    Ant::Memory::Free(leaked);
}

TEST_CASE("MemoryTracker diagnoses unknown and double free", "[Core][Memory]")
{
    Ant::Memory::ResetStatsForTesting();
    int stackValue = 0;

    const Ant::Memory::FreeResult unknown = Ant::Memory::FreeForTesting(&stackValue);

    CHECK(unknown.m_Result == Ant::Memory::FreeResultCode::UnknownPointer);

    void* pointer = Ant::Memory::Malloc(8, Ant::Memory::Tag::Test);
    Ant::Memory::Free(pointer);
    const Ant::Memory::FreeResult doubleFree = Ant::Memory::FreeForTesting(pointer);

    CHECK(doubleFree.m_Result == Ant::Memory::FreeResultCode::DoubleFree);
}

TEST_CASE("AntMemory public TryFree reports misuse", "[Core][Memory]")
{
    Ant::Memory::ResetStatsForTesting();
    int stackValue = 0;

    const Ant::Memory::FreeResult unknown = Ant::Memory::TryFree(&stackValue);
    CHECK(unknown.m_Result == Ant::Memory::FreeResultCode::UnknownPointer);

    void* pointer = Ant::Memory::Malloc(8, Ant::Memory::Tag::Test);
    const Ant::Memory::FreeResult freed = Ant::Memory::TryFree(pointer);
    CHECK(freed.m_Result == Ant::Memory::FreeResultCode::Success);
    CHECK(Ant::Memory::GetStats().m_LiveBytes == 0);

    const Ant::Memory::FreeResult doubleFree = Ant::Memory::TryFree(pointer);
    CHECK(doubleFree.m_Result == Ant::Memory::FreeResultCode::DoubleFree);
}

TEST_CASE("Memory diagnostics run with and without logger sinks", "[Core][Memory]")
{
    Ant::Memory::ResetStatsForTesting();

    Ant::Core::Logger::Get().ClearSinks();
    Ant::Memory::DumpMemorySummaryToLog();

    Ant::Core::Logger::Get().ResetToDefaultSinks();
    Ant::Memory::DumpMemorySummaryToLog();
}
