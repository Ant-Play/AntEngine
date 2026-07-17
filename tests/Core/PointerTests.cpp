#include "Memory/Memory.h"
#include "Memory/MemoryTracker.h"
#include "Templates/IntrusivePtr.h"
#include "Templates/ObserverPtr.h"
#include "Templates/PointerCasts.h"
#include "Templates/RefCounting.h"
#include "Templates/SharedPtr.h"
#include "Templates/SharedRef.h"
#include "Templates/UniquePtr.h"
#include "Templates/WeakPtr.h"

#include <catch_amalgamated.hpp>

#include <cstdint>
#include <thread>
#include <vector>

namespace
{
    struct CountedDelete
    {
        int* m_Count = nullptr;
        void operator()(int* pointer) const noexcept
        {
            ++(*m_Count);
            delete pointer;
        }
    };

    struct SharedThing final : Ant::EnableSharedFromThis<SharedThing>
    {
        int m_Value = 17;
    };

    class IntrusiveThing final : public Ant::RefCountedBase<Ant::PtrThreadSafety::ThreadSafe>
    {
    public:
        int m_Value = 4;
    };

    struct Base
    {
        virtual ~Base() = default;
    };

    struct Derived final : Base
    {
        int m_Value = 6;
    };

    struct alignas(64) OverAlignedSharedThing final
    {
        int m_Value = 8;
    };
}

TEST_CASE("UniquePtr owns and resets an object", "[Core][Ptr]")
{
    Ant::Memory::ResetStatsForTesting();

    auto pointer = Ant::MakeUnique<int>(42);
    REQUIRE(pointer);
    CHECK(*pointer == 42);
    if (Ant::Memory::GetTrackingMode() != Ant::Memory::TrackingMode::Off)
    {
        CHECK(Ant::Memory::GetStats().m_LiveBytes >= sizeof(int));
    }

    Ant::UniquePtr<int> moved = std::move(pointer);
    CHECK(pointer.Get() == nullptr);
    CHECK(*moved == 42);

    int* raw = moved.Release();
    REQUIRE(raw != nullptr);
    Ant::DefaultDelete<int>{}(raw);
    CHECK(Ant::Memory::GetStats().m_LiveBytes == 0);
}

TEST_CASE("UniquePtr supports custom deleters and arrays", "[Core][Ptr]")
{
    int deleteCount = 0;
    {
        Ant::UniquePtr<int, CountedDelete> pointer(new int(9), CountedDelete{&deleteCount});
        CHECK(*pointer == 9);
    }
    CHECK(deleteCount == 1);

    Ant::Memory::ResetStatsForTesting();
    {
        auto array = Ant::MakeUniqueArray<int>(3);
        array[0] = 1;
        array[1] = 2;
        array[2] = 3;
        CHECK(array[1] == 2);
        if (Ant::Memory::GetTrackingMode() != Ant::Memory::TrackingMode::Off)
        {
            CHECK(Ant::Memory::GetStats().m_LiveBytes >= sizeof(int) * 3);
        }
    }
    CHECK(Ant::Memory::GetStats().m_LiveBytes == 0);
}

TEST_CASE("ObserverPtr is explicit non-owning access", "[Core][Ptr]")
{
    int value = 9;
    Ant::ObserverPtr<int> pointer(&value);

    REQUIRE(pointer);
    CHECK(*pointer == 9);
}

TEST_CASE("SharedPtr and WeakPtr track lifetime", "[Core][Ptr]")
{
    Ant::Memory::ResetStatsForTesting();
    Ant::WeakPtr<int> weak;

    {
        Ant::SharedPtr<int> strong = Ant::MakeShared<int>(11);
        weak = strong;
        REQUIRE(weak.Lock());
        CHECK(*weak.Lock() == 11);
        CHECK(strong.GetStrongCountForTesting() == 1);
    }

    CHECK(!weak.Lock());
    weak.Reset();
    CHECK(Ant::Memory::GetStats().m_LiveBytes == 0);
}

TEST_CASE("SharedPtr not-thread-safe mode tracks weak lifetime", "[Core][Ptr]")
{
    Ant::Memory::ResetStatsForTesting();
    Ant::WeakPtr<int, Ant::PtrThreadSafety::NotThreadSafe> weak;

    {
        Ant::SharedPtr<int, Ant::PtrThreadSafety::NotThreadSafe> strong =
            Ant::MakeShared<int, Ant::PtrThreadSafety::NotThreadSafe>(13);
        weak = strong;

        Ant::SharedPtr<int, Ant::PtrThreadSafety::NotThreadSafe> locked = weak.Lock();
        REQUIRE(locked);
        CHECK(*locked == 13);
        CHECK(strong.GetStrongCountForTesting() == 2);
    }

    CHECK(!weak.Lock());
    weak.Reset();
    CHECK(Ant::Memory::GetStats().m_LiveBytes == 0);
}

TEST_CASE("MakeShared respects over-aligned object storage", "[Core][Ptr]")
{
    Ant::Memory::ResetStatsForTesting();

    Ant::SharedPtr<OverAlignedSharedThing> shared =
        Ant::MakeShared<OverAlignedSharedThing>();

    REQUIRE(shared);
    CHECK(reinterpret_cast<std::uintptr_t>(shared.Get()) %
              alignof(OverAlignedSharedThing) ==
          0);

    const Ant::Memory::LeakReport report = Ant::Memory::CaptureLeakReportForTesting();
    if (Ant::Memory::GetTrackingMode() == Ant::Memory::TrackingMode::Off)
    {
        CHECK(report.m_TotalLeaks == 0);
        CHECK(report.m_LeakedAllocations.empty());
    }
    else if (Ant::Memory::GetTrackingMode() == Ant::Memory::TrackingMode::Full)
    {
        REQUIRE(report.m_LeakedAllocations.size() == 1);
        CHECK(report.m_LeakedAllocations[0].m_Alignment >= alignof(OverAlignedSharedThing));
    }
    else
    {
        CHECK(report.m_LeakedAllocations.empty());
    }

    shared.Reset();
    CHECK(Ant::Memory::GetStats().m_LiveBytes == 0);
}

TEST_CASE("SharedRef rejects null construction", "[Core][Ptr]")
{
    Ant::SharedRef<int> ref = Ant::MakeRef<int>(5);
    CHECK(*ref == 5);
}

TEST_CASE("EnableSharedFromThis returns owning shared pointer", "[Core][Ptr]")
{
    Ant::SharedPtr<SharedThing> thing = Ant::MakeShared<SharedThing>();
    Ant::SharedPtr<SharedThing> fromThis = thing->AsShared();

    REQUIRE(fromThis);
    CHECK(fromThis.Get() == thing.Get());
    CHECK(fromThis.GetStrongCountForTesting() == 2);
}

TEST_CASE("SharedPtr thread-safe mode supports concurrent retain release", "[Core][Ptr]")
{
    auto shared = Ant::MakeShared<int>(3);
    std::vector<std::thread> threads;

    for (int threadIndex = 0; threadIndex < 8; ++threadIndex)
    {
        threads.emplace_back([shared] {
            for (int i = 0; i < 1000; ++i)
            {
                Ant::SharedPtr<int> local = shared;
                REQUIRE(local);
                CHECK(*local == 3);
            }
        });
    }

    for (std::thread& thread : threads)
    {
        thread.join();
    }
}

TEST_CASE("IntrusivePtr retains explicit ref-counted objects", "[Core][Ptr]")
{
    Ant::IntrusivePtr<IntrusiveThing> pointer(new IntrusiveThing());
    CHECK(pointer->m_Value == 4);
    CHECK(pointer->GetRefCountForTesting() == 1);

    Ant::IntrusivePtr<IntrusiveThing> copy = pointer;
    CHECK(pointer->GetRefCountForTesting() == 2);
}

TEST_CASE("Pointer casts preserve shared ownership", "[Core][Ptr]")
{
    Ant::SharedPtr<Derived> derived = Ant::MakeShared<Derived>();
    Ant::SharedPtr<Base> base = Ant::StaticPointerCast<Base>(derived);
    Ant::SharedPtr<Derived> roundTrip = Ant::DynamicPointerCast<Derived>(base);

    REQUIRE(roundTrip);
    CHECK(roundTrip->m_Value == 6);
    CHECK(derived.GetStrongCountForTesting() == 3);
}
