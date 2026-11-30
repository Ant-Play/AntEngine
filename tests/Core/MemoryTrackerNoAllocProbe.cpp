#include "Memory/Memory.h"
#include "Memory/MemoryTracker.h"
#include "Templates/UniquePtr.h"

#include <algorithm>
#include <array>
#include <barrier>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <malloc.h>
#include <new>
#include <thread>

namespace
{
    constexpr std::size_t RecordedAttemptCapacity = 32;
    constexpr std::size_t MaximumTombstoneCapacity = 2048;

    thread_local bool g_bFailAllGlobalAllocations = false;
    thread_local std::size_t g_GlobalNewAttemptCount = 0;
    thread_local std::array<std::size_t, RecordedAttemptCapacity>
        g_GlobalNewAttemptSizes{};

    void RecordGlobalNewAttempt(std::size_t size) noexcept
    {
        if (g_GlobalNewAttemptCount < g_GlobalNewAttemptSizes.size())
        {
            g_GlobalNewAttemptSizes[g_GlobalNewAttemptCount] = size;
        }
        ++g_GlobalNewAttemptCount;
    }

    void ArmGlobalNewFailure() noexcept
    {
        g_GlobalNewAttemptCount = 0;
        g_GlobalNewAttemptSizes.fill(0);
        g_bFailAllGlobalAllocations = true;
    }

    std::size_t DisarmGlobalNewFailure() noexcept
    {
        const std::size_t attempts = g_GlobalNewAttemptCount;
        g_bFailAllGlobalAllocations = false;
        return attempts;
    }

    void* AllocateUnaligned(std::size_t size)
    {
        if (g_bFailAllGlobalAllocations)
        {
            RecordGlobalNewAttempt(size);
            throw std::bad_alloc();
        }
        if (void* memory = std::malloc(size == 0 ? 1 : size))
        {
            return memory;
        }
        throw std::bad_alloc();
    }

    void* AllocateAligned(std::size_t size, std::size_t alignment)
    {
        if (g_bFailAllGlobalAllocations)
        {
            RecordGlobalNewAttempt(size);
            throw std::bad_alloc();
        }
#if defined(_MSC_VER)
        if (void* memory = _aligned_malloc(size == 0 ? 1 : size, alignment))
        {
            return memory;
        }
#else
        const std::size_t allocationSize = size == 0
            ? alignment
            : ((size + alignment - 1) / alignment) * alignment;
        if (void* memory = std::aligned_alloc(alignment, allocationSize))
        {
            return memory;
        }
#endif
        throw std::bad_alloc();
    }

    int RunSingleFreeProbe()
    {
        Ant::Memory::ResetStatsForTesting();
        void* pointer = Ant::Memory::Malloc(32, Ant::Memory::Tag::Test);
        if (pointer == nullptr)
        {
            return 1;
        }
        const std::uint64_t allocationBaseline =
            Ant::Memory::GetStats().m_AllocationCount;

        ArmGlobalNewFailure();
        const Ant::Memory::FreeResult freed = Ant::Memory::TryFree(pointer);
        const Ant::Memory::FreeResult duplicate = Ant::Memory::TryFree(pointer);
        const std::uint64_t allocationAfter =
            Ant::Memory::GetStats().m_AllocationCount;
        const Ant::Memory::TrackerMetadataStats metadata =
            Ant::Memory::CaptureTrackerMetadataStatsForTesting();
        const std::size_t attempts = DisarmGlobalNewFailure();

        if (attempts != 0 || allocationAfter != allocationBaseline)
        {
            return 2;
        }
        if (freed.m_Result != Ant::Memory::FreeResultCode::Success
            || duplicate.m_Result != Ant::Memory::FreeResultCode::DoubleFree)
        {
            return 3;
        }
        if (metadata.m_OwnershipRecordCount != 0
            || metadata.m_TombstoneCount != 1
            || metadata.m_TombstoneEvictionCount != 0
            || metadata.m_bTombstoneHistoryTruncated)
        {
            return 4;
        }
        return 0;
    }

    int RunNullAndUnknownFreeProbe()
    {
        Ant::Memory::ResetStatsForTesting();
        void* unknown = std::malloc(32);
        if (unknown == nullptr)
        {
            return 1;
        }
        const std::uint64_t allocationBaseline =
            Ant::Memory::GetStats().m_AllocationCount;

        ArmGlobalNewFailure();
        const Ant::Memory::FreeResult nullRecord = Ant::Memory::FreeForTesting(nullptr);
        const Ant::Memory::FreeResult nullTry = Ant::Memory::TryFree(nullptr);
        Ant::Memory::Free(nullptr);
        Ant::Memory::AlignedFree(nullptr);
        const Ant::Memory::FreeResult unknownRecord =
            Ant::Memory::FreeForTesting(unknown);
        const Ant::Memory::FreeResult unknownTry = Ant::Memory::TryFree(unknown);
        Ant::Memory::Free(unknown);
        Ant::Memory::AlignedFree(unknown);
        const std::size_t attempts = DisarmGlobalNewFailure();
        std::free(unknown);

        if (attempts != 0
            || Ant::Memory::GetStats().m_AllocationCount != allocationBaseline)
        {
            return 2;
        }
        if (nullRecord.m_Result != Ant::Memory::FreeResultCode::NullPointer
            || nullTry.m_Result != Ant::Memory::FreeResultCode::NullPointer)
        {
            return 3;
        }
        if (unknownRecord.m_Result != Ant::Memory::FreeResultCode::UnknownPointer
            || unknownTry.m_Result != Ant::Memory::FreeResultCode::UnknownPointer)
        {
            return 4;
        }
        return 0;
    }

    int RunFullCapacityProbe()
    {
        Ant::Memory::ResetStatsForTesting();
        const Ant::Memory::TrackerMetadataStats empty =
            Ant::Memory::CaptureTrackerMetadataStatsForTesting();
        if (empty.m_TombstoneCapacity == 0
            || empty.m_TombstoneCapacity >= MaximumTombstoneCapacity)
        {
            return 1;
        }

        std::array<void*, MaximumTombstoneCapacity> pointers{};
        const std::size_t allocationCount = empty.m_TombstoneCapacity + 1;
        for (std::size_t index = 0; index < allocationCount; ++index)
        {
            pointers[index] = Ant::Memory::Malloc(8, Ant::Memory::Tag::Test);
            if (pointers[index] == nullptr)
            {
                for (std::size_t cleanup = 0; cleanup < index; ++cleanup)
                {
                    Ant::Memory::Free(pointers[cleanup]);
                }
                return 2;
            }
        }
        const std::uint64_t allocationBaseline =
            Ant::Memory::GetStats().m_AllocationCount;

        ArmGlobalNewFailure();
        bool bEveryFreeSucceeded = true;
        for (std::size_t index = 0; index < allocationCount; ++index)
        {
            const Ant::Memory::FreeResult freed =
                Ant::Memory::TryFree(pointers[index]);
            bEveryFreeSucceeded = bEveryFreeSucceeded
                && freed.m_Result == Ant::Memory::FreeResultCode::Success;
        }
        const Ant::Memory::FreeResult oldest =
            Ant::Memory::FreeForTesting(pointers.front());
        const Ant::Memory::FreeResult newest =
            Ant::Memory::FreeForTesting(pointers[allocationCount - 1]);
        const Ant::Memory::TrackerMetadataStats full =
            Ant::Memory::CaptureTrackerMetadataStatsForTesting();
        const std::uint64_t allocationAfter =
            Ant::Memory::GetStats().m_AllocationCount;
        const std::size_t attempts = DisarmGlobalNewFailure();

        if (!bEveryFreeSucceeded || attempts != 0
            || allocationAfter != allocationBaseline)
        {
            return 3;
        }
        if (oldest.m_Result != Ant::Memory::FreeResultCode::UnknownPointer
            || newest.m_Result != Ant::Memory::FreeResultCode::DoubleFree)
        {
            return 4;
        }
        if (full.m_TombstoneCount != full.m_TombstoneCapacity
            || full.m_TombstoneEvictionCount != 1
            || !full.m_bTombstoneHistoryTruncated)
        {
            return 5;
        }
        return 0;
    }

    int RunPublicFreeEntryPointsProbe()
    {
        Ant::Memory::ResetStatsForTesting();
        void* raw = Ant::Memory::Malloc(16, Ant::Memory::Tag::Test);
        void* aligned = Ant::Memory::AlignedMalloc(
            64,
            64,
            Ant::Memory::Tag::Test);
        Ant::UniquePtr<int> scalar = Ant::MakeUnique<int>(42);
        auto array = Ant::MakeUniqueArray<int>(4);
        if (raw == nullptr || aligned == nullptr || !scalar || !array)
        {
            Ant::Memory::Free(raw);
            Ant::Memory::AlignedFree(aligned);
            return 1;
        }
        const std::uint64_t allocationBaseline =
            Ant::Memory::GetStats().m_AllocationCount;

        ArmGlobalNewFailure();
        Ant::Memory::Free(raw);
        Ant::Memory::Free(raw);
        Ant::Memory::AlignedFree(aligned);
        Ant::Memory::AlignedFree(aligned);
        scalar.Reset();
        array.Reset();
        scalar.Reset();
        array.Reset();
        const Ant::Memory::FreeResult rawDuplicate = Ant::Memory::FreeForTesting(raw);
        const Ant::Memory::FreeResult alignedDuplicate =
            Ant::Memory::FreeForTesting(aligned);
        const Ant::Memory::MemoryStats stats = Ant::Memory::GetStats();
        const Ant::Memory::TrackerMetadataStats metadata =
            Ant::Memory::CaptureTrackerMetadataStatsForTesting();
        const std::size_t attempts = DisarmGlobalNewFailure();

        if (attempts != 0
            || stats.m_AllocationCount != allocationBaseline
            || stats.m_LiveBytes != 0)
        {
            return 2;
        }
        if (metadata.m_OwnershipRecordCount != 0
            || metadata.m_TombstoneCount != 4
            || rawDuplicate.m_Result != Ant::Memory::FreeResultCode::DoubleFree
            || alignedDuplicate.m_Result != Ant::Memory::FreeResultCode::DoubleFree)
        {
            return 3;
        }
        return 0;
    }

    int RunAddressReuseProbe()
    {
        Ant::Memory::ResetStatsForTesting();
        void* first = Ant::Memory::Malloc(64, Ant::Memory::Tag::Core);
        if (first == nullptr)
        {
            return 1;
        }
        // Free only the tracker record so the physical allocation remains
        // available for a deterministic same-address replacement below.
        const Ant::Memory::FreeResult firstFree =
            Ant::Memory::FreeForTesting(first);
        if (firstFree.m_Result != Ant::Memory::FreeResultCode::Success)
        {
            return 2;
        }

        if (!Ant::Memory::RecordAllocationAddressForTesting(
                first,
                64,
                alignof(std::max_align_t),
                Ant::Memory::Tag::Test))
        {
            return 3;
        }

        const std::uint64_t allocationBaseline =
            Ant::Memory::GetStats().m_AllocationCount;
        ArmGlobalNewFailure();
        const Ant::Memory::FreeResult reusedFree =
            Ant::Memory::TryFree(first);
        const Ant::Memory::FreeResult reusedDuplicate =
            Ant::Memory::FreeForTesting(first);
        const std::size_t attempts = DisarmGlobalNewFailure();

        if (attempts != 0
            || Ant::Memory::GetStats().m_AllocationCount != allocationBaseline)
        {
            return 4;
        }
        if (reusedFree.m_Result != Ant::Memory::FreeResultCode::Success
            || reusedDuplicate.m_Result
                != Ant::Memory::FreeResultCode::DoubleFree
            || reusedDuplicate.m_Allocation.m_Sequence
                <= firstFree.m_Allocation.m_Sequence
            || reusedDuplicate.m_Allocation.m_Tag != Ant::Memory::Tag::Test)
        {
            return 5;
        }
        return 0;
    }

    int RunInjectedMetadataFailureProbe()
    {
        Ant::Memory::ResetStatsForTesting();
        void* pointer = Ant::Memory::Malloc(16, Ant::Memory::Tag::Test);
        if (pointer == nullptr)
        {
            return 1;
        }

        Ant::Memory::InjectTrackerMetadataAllocationFailureForTesting();
        ArmGlobalNewFailure();
        const Ant::Memory::FreeResult freed = Ant::Memory::TryFree(pointer);
        const Ant::Memory::FreeResult duplicate =
            Ant::Memory::FreeForTesting(pointer);
        const std::size_t attempts = DisarmGlobalNewFailure();
        if (attempts != 0
            || freed.m_Result != Ant::Memory::FreeResultCode::Success
            || duplicate.m_Result != Ant::Memory::FreeResultCode::DoubleFree)
        {
            return 2;
        }

        if (Ant::Memory::Malloc(16, Ant::Memory::Tag::Test) != nullptr)
        {
            return 3;
        }
        void* recovered = Ant::Memory::Malloc(16, Ant::Memory::Tag::Test);
        if (recovered == nullptr)
        {
            return 4;
        }
        Ant::Memory::Free(recovered);
        return 0;
    }

    int RunConcurrentDoubleFreeProbe()
    {
        Ant::Memory::ResetStatsForTesting();
        void* pointer = Ant::Memory::Malloc(32, Ant::Memory::Tag::Test);
        if (pointer == nullptr)
        {
            return 1;
        }

        std::barrier start(3);
        std::array<Ant::Memory::FreeResultCode, 2> results{
            Ant::Memory::FreeResultCode::NullPointer,
            Ant::Memory::FreeResultCode::NullPointer,
        };
        std::array<std::size_t, 2> attempts{};
        std::array<std::thread, 2> workers{
            std::thread([&] {
                start.arrive_and_wait();
                ArmGlobalNewFailure();
                results[0] = Ant::Memory::TryFree(pointer).m_Result;
                attempts[0] = DisarmGlobalNewFailure();
            }),
            std::thread([&] {
                start.arrive_and_wait();
                ArmGlobalNewFailure();
                results[1] = Ant::Memory::TryFree(pointer).m_Result;
                attempts[1] = DisarmGlobalNewFailure();
            }),
        };

        start.arrive_and_wait();
        for (std::thread& worker : workers)
        {
            worker.join();
        }

        if (attempts[0] != 0 || attempts[1] != 0)
        {
            return 2;
        }
        if (std::count(
                results.begin(),
                results.end(),
                Ant::Memory::FreeResultCode::Success) != 1
            || std::count(
                results.begin(),
                results.end(),
                Ant::Memory::FreeResultCode::DoubleFree) != 1)
        {
            return 3;
        }
        return 0;
    }
}

void* operator new(std::size_t size)
{
    return AllocateUnaligned(size);
}

void* operator new[](std::size_t size)
{
    return AllocateUnaligned(size);
}

void* operator new(std::size_t size, const std::nothrow_t&) noexcept
{
    try
    {
        return AllocateUnaligned(size);
    }
    catch (...)
    {
        return nullptr;
    }
}

void* operator new[](std::size_t size, const std::nothrow_t&) noexcept
{
    try
    {
        return AllocateUnaligned(size);
    }
    catch (...)
    {
        return nullptr;
    }
}

void* operator new(std::size_t size, std::align_val_t alignment)
{
    return AllocateAligned(size, static_cast<std::size_t>(alignment));
}

void* operator new[](std::size_t size, std::align_val_t alignment)
{
    return AllocateAligned(size, static_cast<std::size_t>(alignment));
}

void* operator new(
    std::size_t size,
    std::align_val_t alignment,
    const std::nothrow_t&) noexcept
{
    try
    {
        return AllocateAligned(size, static_cast<std::size_t>(alignment));
    }
    catch (...)
    {
        return nullptr;
    }
}

void* operator new[](
    std::size_t size,
    std::align_val_t alignment,
    const std::nothrow_t&) noexcept
{
    try
    {
        return AllocateAligned(size, static_cast<std::size_t>(alignment));
    }
    catch (...)
    {
        return nullptr;
    }
}

void operator delete(void* pointer) noexcept
{
    std::free(pointer);
}

void operator delete[](void* pointer) noexcept
{
    std::free(pointer);
}

void operator delete(void* pointer, std::size_t) noexcept
{
    std::free(pointer);
}

void operator delete[](void* pointer, std::size_t) noexcept
{
    std::free(pointer);
}

void operator delete(void* pointer, const std::nothrow_t&) noexcept
{
    std::free(pointer);
}

void operator delete[](void* pointer, const std::nothrow_t&) noexcept
{
    std::free(pointer);
}

void operator delete(void* pointer, std::align_val_t) noexcept
{
#if defined(_MSC_VER)
    _aligned_free(pointer);
#else
    std::free(pointer);
#endif
}

void operator delete[](void* pointer, std::align_val_t alignment) noexcept
{
    ::operator delete(pointer, alignment);
}

void operator delete(void* pointer, std::size_t, std::align_val_t alignment) noexcept
{
    ::operator delete(pointer, alignment);
}

void operator delete[](void* pointer, std::size_t, std::align_val_t alignment) noexcept
{
    ::operator delete(pointer, alignment);
}

void operator delete(
    void* pointer,
    std::align_val_t alignment,
    const std::nothrow_t&) noexcept
{
    ::operator delete(pointer, alignment);
}

void operator delete[](
    void* pointer,
    std::align_val_t alignment,
    const std::nothrow_t&) noexcept
{
    ::operator delete(pointer, alignment);
}

int main()
{
    std::set_terminate([]() noexcept { std::_Exit(90); });
    if (Ant::Memory::GetTrackingMode() != Ant::Memory::TrackingMode::Full)
    {
        return 91;
    }

    const int singleFree = RunSingleFreeProbe();
    if (singleFree != 0)
    {
        return 10 + singleFree;
    }
    const int fullCapacity = RunFullCapacityProbe();
    if (fullCapacity != 0)
    {
        return 20 + fullCapacity;
    }
    const int nullAndUnknown = RunNullAndUnknownFreeProbe();
    if (nullAndUnknown != 0)
    {
        return 25 + nullAndUnknown;
    }
    const int publicEntryPoints = RunPublicFreeEntryPointsProbe();
    if (publicEntryPoints != 0)
    {
        return 30 + publicEntryPoints;
    }
    const int addressReuse = RunAddressReuseProbe();
    if (addressReuse != 0)
    {
        return 40 + addressReuse;
    }
    const int injectedMetadata = RunInjectedMetadataFailureProbe();
    if (injectedMetadata != 0)
    {
        return 50 + injectedMetadata;
    }
    const int concurrency = RunConcurrentDoubleFreeProbe();
    return concurrency == 0 ? 0 : 60 + concurrency;
}
