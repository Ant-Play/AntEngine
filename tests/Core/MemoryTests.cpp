#include "Memory/Memory.h"
#include "Memory/MemoryScope.h"
#include "Memory/MemoryTracker.h"
#include "Logging/Log.h"

#include <catch_amalgamated.hpp>

#include <cstdint>
#include <cstring>
#include <vector>

TEST_CASE("MemoryTracker selects the configured build mode", "[Core][Memory][Mode]")
{
    CHECK(Ant::Memory::GetTrackingMode()
        == static_cast<Ant::Memory::TrackingMode>(ANT_MEMORY_TRACKING_MODE));
}

TEST_CASE("MemoryTracker full mode retains only live records and bounded tombstones", "[Core][Memory][Mode]")
{
    if (Ant::Memory::GetTrackingMode() != Ant::Memory::TrackingMode::Full)
    {
        SUCCEED("full tracker metadata is disabled in this configuration");
        return;
    }

    Ant::Memory::ResetStatsForTesting();
    const Ant::Memory::TrackerMetadataStats empty =
        Ant::Memory::CaptureTrackerMetadataStatsForTesting();
    REQUIRE(empty.m_TombstoneCapacity > 0);
    CHECK(empty.m_OwnershipRecordCount == 0);
    CHECK(empty.m_FullLiveAllocationRecordCount == 0);
    CHECK(empty.m_TombstoneCount == 0);

    std::vector<void*> allocations;
    allocations.reserve(empty.m_TombstoneCapacity * 3 + 17);
    for (std::size_t index = 0; index < allocations.capacity(); ++index)
    {
        void* pointer = Ant::Memory::Malloc(8, Ant::Memory::Tag::Test);
        REQUIRE(pointer != nullptr);
        allocations.push_back(pointer);
    }
    const Ant::Memory::TrackerMetadataStats live =
        Ant::Memory::CaptureTrackerMetadataStatsForTesting();
    CHECK(live.m_OwnershipRecordCount == allocations.size());
    CHECK(live.m_FullLiveAllocationRecordCount == allocations.size());
    for (void* pointer : allocations)
    {
        Ant::Memory::Free(pointer);
    }

    const Ant::Memory::TrackerMetadataStats bounded =
        Ant::Memory::CaptureTrackerMetadataStatsForTesting();
    CHECK(bounded.m_OwnershipRecordCount == 0);
    CHECK(bounded.m_FullLiveAllocationRecordCount == 0);
    CHECK(bounded.m_TombstoneCount == bounded.m_TombstoneCapacity);
    CHECK(Ant::Memory::FreeForTesting(allocations.back()).m_Result
        == Ant::Memory::FreeResultCode::DoubleFree);
    CHECK(Ant::Memory::FreeForTesting(allocations.front()).m_Result
        == Ant::Memory::FreeResultCode::UnknownPointer);

    for (std::size_t index = 0; index < 64; ++index)
    {
        void* reused = Ant::Memory::Malloc(8, Ant::Memory::Tag::Test);
        REQUIRE(reused != nullptr);
        Ant::Memory::Free(reused);
    }

    const Ant::Memory::TrackerMetadataStats afterReuseChurn =
        Ant::Memory::CaptureTrackerMetadataStatsForTesting();
    CHECK(afterReuseChurn.m_TombstoneCount == afterReuseChurn.m_TombstoneCapacity);
    CHECK(Ant::Memory::FreeForTesting(allocations.back()).m_Result
        == Ant::Memory::FreeResultCode::DoubleFree);
}

TEST_CASE("MemoryTracker counters mode avoids full allocation metadata", "[Core][Memory][Mode]")
{
    if (Ant::Memory::GetTrackingMode() != Ant::Memory::TrackingMode::Counters)
    {
        SUCCEED("counters-only tracker is disabled in this configuration");
        return;
    }

    Ant::Memory::ResetStatsForTesting();
    void* pointer = Ant::Memory::Malloc(32, Ant::Memory::Tag::Test);
    REQUIRE(pointer != nullptr);
    const Ant::Memory::TrackerMetadataStats allocated =
        Ant::Memory::CaptureTrackerMetadataStatsForTesting();
    CHECK(allocated.m_OwnershipRecordCount == 1);
    CHECK(allocated.m_FullLiveAllocationRecordCount == 0);
    CHECK(allocated.m_TombstoneCount == 0);
    CHECK(Ant::Memory::GetStats().m_LiveBytes == 32);

    CHECK(Ant::Memory::TryFree(pointer).m_Result == Ant::Memory::FreeResultCode::Success);
    CHECK(Ant::Memory::GetStats().m_LiveBytes == 0);
    CHECK(Ant::Memory::TryFree(pointer).m_Result == Ant::Memory::FreeResultCode::UnknownPointer);
    const Ant::Memory::TrackerMetadataStats freed =
        Ant::Memory::CaptureTrackerMetadataStatsForTesting();
    CHECK(freed.m_OwnershipRecordCount == 0);
    CHECK(freed.m_OwnershipBucketCount <= 16);
}

TEST_CASE("MemoryTracker off mode retains only bounded ownership records", "[Core][Memory][Mode]")
{
    if (Ant::Memory::GetTrackingMode() != Ant::Memory::TrackingMode::Off)
    {
        SUCCEED("off tracker mode is disabled in this configuration");
        return;
    }

    Ant::Memory::ResetStatsForTesting();
    void* pointer = Ant::Memory::Malloc(32, Ant::Memory::Tag::Test);
    REQUIRE(pointer != nullptr);
    const Ant::Memory::TrackerMetadataStats allocated =
        Ant::Memory::CaptureTrackerMetadataStatsForTesting();
    CHECK(allocated.m_OwnershipRecordCount == 1);
    CHECK(allocated.m_FullLiveAllocationRecordCount == 0);
    CHECK(allocated.m_TombstoneCount == 0);
    CHECK(allocated.m_TombstoneCapacity == 0);

    CHECK(Ant::Memory::TryFree(pointer).m_Result == Ant::Memory::FreeResultCode::Success);
    CHECK(Ant::Memory::TryFree(pointer).m_Result == Ant::Memory::FreeResultCode::UnknownPointer);
    const Ant::Memory::TrackerMetadataStats freed =
        Ant::Memory::CaptureTrackerMetadataStatsForTesting();
    CHECK(freed.m_OwnershipRecordCount == 0);
    CHECK(freed.m_OwnershipBucketCount <= 16);
}

TEST_CASE("MemoryTracker restores recursion state after metadata allocation failure", "[Core][Memory][Mode]")
{
    Ant::Memory::ResetStatsForTesting();
    Ant::Memory::InjectTrackerMetadataAllocationFailureForTesting();
    CHECK(Ant::Memory::Malloc(16, Ant::Memory::Tag::Test) == nullptr);
    CHECK(Ant::Memory::GetStats().m_AllocationCount == 0);

    void* recovered = Ant::Memory::Malloc(16, Ant::Memory::Tag::Test);
    REQUIRE(recovered != nullptr);
    const std::uint64_t expectedAllocationCount =
        Ant::Memory::GetTrackingMode() == Ant::Memory::TrackingMode::Off ? 0 : 1;
    CHECK(Ant::Memory::GetStats().m_AllocationCount == expectedAllocationCount);
    CHECK(Ant::Memory::TryFree(recovered).m_Result == Ant::Memory::FreeResultCode::Success);
    CHECK(Ant::Memory::GetStats().m_LiveBytes == 0);
}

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
    if (Ant::Memory::GetTrackingMode() == Ant::Memory::TrackingMode::Off)
    {
        CHECK(stats.m_AllocationCount == 0);
        CHECK(stats.m_FreeCount == 0);
        CHECK(stats.m_PeakBytes == 0);
    }
    else
    {
        CHECK(stats.m_AllocationCount >= 1);
        CHECK(stats.m_FreeCount >= 1);
        CHECK(stats.m_PeakBytes >= 32);
    }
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
    const std::uint64_t expectedCount =
        Ant::Memory::GetTrackingMode() == Ant::Memory::TrackingMode::Off ? 0 : 1;
    CHECK(testStats.m_AllocationCount == expectedCount);
    CHECK(testStats.m_FreeCount == expectedCount);
}

TEST_CASE("MemoryTracker reports leaks by tag", "[Core][Memory]")
{
    Ant::Memory::ResetStatsForTesting();
    void* leaked = Ant::Memory::Malloc(24, Ant::Memory::Tag::Test);

    const Ant::Memory::LeakReport report = Ant::Memory::CaptureLeakReportForTesting();

    if (Ant::Memory::GetTrackingMode() == Ant::Memory::TrackingMode::Off)
    {
        CHECK(report.m_TotalLeaks == 0);
        CHECK(report.m_TotalLeakedBytes == 0);
        CHECK(report.m_TagLeaks.empty());
    }
    else
    {
        CHECK(report.m_TotalLeaks == 1);
        CHECK(report.m_TotalLeakedBytes == 24);
        CHECK(report.m_TagLeaks.at(Ant::Memory::Tag::Test).m_LeakCount == 1);
    }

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

    const Ant::Memory::FreeResultCode expected =
        Ant::Memory::GetTrackingMode() == Ant::Memory::TrackingMode::Full
        ? Ant::Memory::FreeResultCode::DoubleFree
        : Ant::Memory::FreeResultCode::UnknownPointer;
    CHECK(doubleFree.m_Result == expected);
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
    const Ant::Memory::FreeResultCode expected =
        Ant::Memory::GetTrackingMode() == Ant::Memory::TrackingMode::Full
        ? Ant::Memory::FreeResultCode::DoubleFree
        : Ant::Memory::FreeResultCode::UnknownPointer;
    CHECK(doubleFree.m_Result == expected);
}

TEST_CASE("Memory diagnostics run with and without logger sinks", "[Core][Memory]")
{
    Ant::Memory::ResetStatsForTesting();

    Ant::Core::Logger::Get().ClearSinks();
    Ant::Memory::DumpMemorySummaryToLog();

    Ant::Core::Logger::Get().ResetToDefaultSinks();
    Ant::Memory::DumpMemorySummaryToLog();
}
