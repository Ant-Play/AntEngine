#include "Handles/HandleTable.h"
#include "Handles/ReferenceCollector.h"

#include <catch_amalgamated.hpp>

#include <functional>
#include <limits>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace
{
    struct TestHandleTag
    {
    };
    using TestHandle = Ant::Core::Handle<TestHandleTag>;
    using TestHandleTable = Ant::Core::HandleTable<int, TestHandleTag>;
    using TestDetachedInsertionBatch = TestHandleTable::DetachedInsertionBatch;

    static_assert(!std::is_copy_constructible_v<TestHandleTable>);
    static_assert(!std::is_copy_assignable_v<TestHandleTable>);
    static_assert(!std::is_move_constructible_v<TestHandleTable>);
    static_assert(!std::is_move_assignable_v<TestHandleTable>);
    static_assert(noexcept(std::declval<TestHandleTable&>().Remove(TestHandle{})));
    static_assert(noexcept(std::declval<TestHandleTable&>().Clear()));
    static_assert(noexcept(std::declval<TestHandleTable&>().DestroyAll()));
    static_assert(!std::is_copy_constructible_v<TestDetachedInsertionBatch>);
    static_assert(!std::is_copy_assignable_v<TestDetachedInsertionBatch>);
    static_assert(std::is_nothrow_move_constructible_v<TestDetachedInsertionBatch>);
    static_assert(std::is_nothrow_move_assignable_v<TestDetachedInsertionBatch>);
    static_assert(noexcept(std::declval<TestDetachedInsertionBatch&>().Publish()));
    static_assert(noexcept(std::declval<TestDetachedInsertionBatch&>().Abort()));

    class RecordingReferenceCollector final : public Ant::Core::ReferenceCollector
    {
    public:
        void AddObjectReference(
            std::string_view owner,
            std::string_view referenceName,
            Ant::Guid id) override
        {
            m_Records.push_back(
                std::string(owner) + ":" + std::string(referenceName) + ":" + id.ToString());
        }

        void AddAssetReference(
            std::string_view owner,
            std::string_view referenceName,
            std::string_view assetPath) override
        {
            m_Records.push_back(
                std::string(owner) + ":" + std::string(referenceName) + ":" +
                std::string(assetPath));
        }

        std::vector<std::string> m_Records;
    };

    class FakeReferenceOwner final : public Ant::Core::ReferenceEnumerable
    {
    public:
        void CollectReferences(Ant::Core::ReferenceCollector& collector) const override
        {
            collector.AddAssetReference("Owner", "Mesh", "/Game/Meshes/Cube.antmesh");
        }
    };

    class DestructionObserver final
    {
    public:
        explicit DestructionObserver(std::function<void()> callback)
            : m_Callback(std::move(callback))
        {
        }

        DestructionObserver(const DestructionObserver&) = delete;
        DestructionObserver& operator=(const DestructionObserver&) = delete;

        DestructionObserver(DestructionObserver&& other) noexcept
            : m_Callback(std::move(other.m_Callback))
        {
            other.m_Callback = {};
        }

        DestructionObserver& operator=(DestructionObserver&&) = delete;

        ~DestructionObserver()
        {
            if (m_Callback)
            {
                m_Callback();
            }
        }

    private:
        std::function<void()> m_Callback;
    };

    class ThrowingConstruction final
    {
    public:
        explicit ThrowingConstruction(bool bThrow)
        {
            if (bThrow)
            {
                throw std::runtime_error("throwing handle payload construction");
            }
        }
    };

    class ConstructionObserver final
    {
    public:
        explicit ConstructionObserver(
            std::function<void()> callback,
            bool bThrowAfterCallback = false)
        {
            if (callback)
            {
                callback();
            }
            if (bThrowAfterCallback)
            {
                throw std::runtime_error("throwing observed handle payload construction");
            }
        }
    };

    class RelocationSensitive final
    {
    public:
        RelocationSensitive(int value, bool& bThrowOnMove) noexcept
            : m_Value(value)
            , m_bThrowOnMove(&bThrowOnMove)
        {
        }

        RelocationSensitive(const RelocationSensitive&) = delete;
        RelocationSensitive& operator=(const RelocationSensitive&) = delete;

        RelocationSensitive(RelocationSensitive&& other)
            : m_Value(other.m_Value)
            , m_bThrowOnMove(other.m_bThrowOnMove)
        {
            if (*m_bThrowOnMove)
            {
                throw std::runtime_error("handle payload relocation was attempted");
            }
            other.m_Value = 0;
        }

        RelocationSensitive& operator=(RelocationSensitive&&) = delete;

        int m_Value = 0;

    private:
        bool* m_bThrowOnMove = nullptr;
    };
}

TEST_CASE("Handle default value is invalid", "[Core][Handle]")
{
    constexpr TestHandle handle;

    CHECK(!handle.IsValid());
}

TEST_CASE("HandleTable rejects stale handles after reuse", "[Core][Handle]")
{
    Ant::Core::HandleTable<int, TestHandleTag> table;
    const TestHandle first = table.Insert(7);

    REQUIRE(table.Resolve(first) != nullptr);
    CHECK(*table.Resolve(first) == 7);

    table.Remove(first);
    CHECK(table.Resolve(first) == nullptr);

    const TestHandle second = table.Insert(9);
    CHECK(second.m_Index == first.m_Index);
    CHECK(second.m_Generation != first.m_Generation);
    CHECK(table.Resolve(first) == nullptr);
    CHECK(*table.Resolve(second) == 9);
}

TEST_CASE("HandleTable tracks live entries and clears", "[Core][Handle]")
{
    Ant::Core::HandleTable<std::string, TestHandleTag> table;
    const TestHandle first = table.Emplace("first");
    const TestHandle second = table.Emplace("second");

    CHECK(table.GetLiveCount() == 2);
    CHECK(*table.Resolve(first) == "first");
    CHECK(*table.Resolve(second) == "second");

    table.Clear();
    CHECK(table.GetLiveCount() == 0);
    CHECK(table.Resolve(first) == nullptr);
}

TEST_CASE("HandleTable clear keeps slots removed before clear reusable", "[Core][Handle]")
{
    Ant::Core::HandleTable<std::string, TestHandleTag> table;
    const TestHandle removedBeforeClear = table.Emplace("removed");
    const TestHandle liveBeforeClear = table.Emplace("live");

    REQUIRE(table.Remove(removedBeforeClear));

    table.Clear();
    CHECK(table.GetLiveCount() == 0);

    const TestHandle firstReused = table.Emplace("first-reused");
    const TestHandle secondReused = table.Emplace("second-reused");

    CHECK(firstReused.m_Index < 2);
    CHECK(secondReused.m_Index < 2);
    CHECK(firstReused.m_Index != secondReused.m_Index);
    CHECK(table.Resolve(removedBeforeClear) == nullptr);
    CHECK(table.Resolve(liveBeforeClear) == nullptr);
}

TEST_CASE("HandleTable permanently retires a slot when its generation is exhausted", "[Core][Handle][Lifetime]")
{
    using SmallGenerationTable =
        Ant::Core::HandleTable<int, TestHandleTag, std::uint8_t>;
    SmallGenerationTable table;
    TestHandle first;
    TestHandle current;

    for (std::uint32_t generation = 1; generation < 255; ++generation)
    {
        current = table.Insert(static_cast<int>(generation));
        REQUIRE(current.IsValid());
        CHECK(current.m_Index == 0);
        CHECK(current.m_Generation == generation);
        if (generation == 1)
        {
            first = current;
        }
        REQUIRE(table.Remove(current));
    }

    current = table.Insert(255);
    REQUIRE(current.IsValid());
    CHECK(current.m_Index == 0);
    CHECK(current.m_Generation == 255);

    SECTION("Remove")
    {
        REQUIRE(table.Remove(current));
    }

    SECTION("Clear")
    {
        table.Clear();
    }

    SECTION("DestroyAll")
    {
        table.DestroyAll();
    }

    const TestHandle replacement = table.Insert(999);
    REQUIRE(replacement.IsValid());
    CHECK(replacement.m_Index == 1);
    CHECK(table.Resolve(first) == nullptr);
    CHECK(table.Resolve(current) == nullptr);
    CHECK(*table.Resolve(replacement) == 999);
}

TEST_CASE("HandleTable invalidates handles before destroying payloads", "[Core][Handle][Lifetime]")
{
    Ant::Core::HandleTable<DestructionObserver, TestHandleTag> table;
    TestHandle handle;
    bool bDestructorInvoked = false;
    bool bResolvedDuringDestruction = false;
    bool bForgedNextGenerationResolvedDuringDestruction = false;
    handle = table.Emplace(
        [&table,
         &handle,
         &bDestructorInvoked,
         &bResolvedDuringDestruction,
         &bForgedNextGenerationResolvedDuringDestruction]()
        {
            bDestructorInvoked = true;
            bResolvedDuringDestruction = table.Resolve(handle) != nullptr;
            const TestHandle forgedNextGeneration{
                handle.m_Index,
                handle.m_Generation == std::numeric_limits<std::uint32_t>::max()
                    ? 1u
                    : handle.m_Generation + 1u,
            };
            bForgedNextGenerationResolvedDuringDestruction =
                table.Resolve(forgedNextGeneration) != nullptr;
        });

    SECTION("Remove")
    {
        REQUIRE(table.Remove(handle));
    }

    SECTION("Clear")
    {
        table.Clear();
    }

    SECTION("DestroyAll")
    {
        table.DestroyAll();
    }

    REQUIRE(bDestructorInvoked);
    CHECK_FALSE(bResolvedDuringDestruction);
    CHECK_FALSE(bForgedNextGenerationResolvedDuringDestruction);
    CHECK(table.Resolve(handle) == nullptr);
}

TEST_CASE("HandleTable rejects mutation from payload destructors", "[Core][Handle][Lifetime][Reentry]")
{
    Ant::Core::HandleTable<DestructionObserver, TestHandleTag> table;
    TestHandle nested;
    TestHandle survivor;
    bool bSurvivorResolvedDuringDestruction = true;
    bool bSurvivorRemovedDuringDestruction = false;
    std::function<void()> reentrantMutation;

    SECTION("Emplace")
    {
        reentrantMutation = [&table, &nested]() { nested = table.Emplace([] {}); };
    }

    SECTION("Remove")
    {
        reentrantMutation =
            [&table, &survivor, &bSurvivorRemovedDuringDestruction]()
            {
                bSurvivorRemovedDuringDestruction = table.Remove(survivor);
            };
    }

    SECTION("Clear")
    {
        reentrantMutation = [&table]() { table.Clear(); };
    }

    SECTION("DestroyAll")
    {
        reentrantMutation = [&table]() { table.DestroyAll(); };
    }

    const TestHandle target = table.Emplace(
        [&table,
         &survivor,
         &bSurvivorResolvedDuringDestruction,
         &reentrantMutation]()
        {
            bSurvivorResolvedDuringDestruction = table.Resolve(survivor) != nullptr;
            reentrantMutation();
        });
    survivor = table.Emplace([] {});

    REQUIRE(table.Remove(target));
    CHECK_FALSE(bSurvivorResolvedDuringDestruction);
    CHECK_FALSE(bSurvivorRemovedDuringDestruction);
    CHECK_FALSE(nested.IsValid());
    CHECK(table.Resolve(survivor) != nullptr);
    CHECK(table.GetLiveCount() == 1);
}

TEST_CASE("HandleTable preserves slot reuse after payload construction throws", "[Core][Handle][Exception]")
{
    Ant::Core::HandleTable<ThrowingConstruction, TestHandleTag> table;

    SECTION("new slot")
    {
        CHECK_THROWS_WITH(table.Emplace(true), "throwing handle payload construction");
        CHECK(table.GetLiveCount() == 0);

        const TestHandle recovered = table.Emplace(false);
        CHECK(recovered.m_Index == 0);
    }

    SECTION("recycled slot")
    {
        const TestHandle first = table.Emplace(false);
        REQUIRE(table.Remove(first));

        CHECK_THROWS_WITH(table.Emplace(true), "throwing handle payload construction");
        CHECK(table.GetLiveCount() == 0);

        const TestHandle recovered = table.Emplace(false);
        CHECK(recovered.m_Index == first.m_Index);
        CHECK(recovered.m_Generation != first.m_Generation);
    }
}

TEST_CASE("HandleTable rejects nested emplacement from payload constructors", "[Core][Handle][Lifetime][Reentry]")
{
    Ant::Core::HandleTable<ConstructionObserver, TestHandleTag> table;
    TestHandle nested;
    TestHandle outer;

    SECTION("new slot")
    {
        outer = table.Emplace(
            [&table, &nested]()
            {
                nested = table.Emplace([] {});
            });
        CHECK(outer.m_Index == 0);
    }

    SECTION("recycled slot")
    {
        const TestHandle recycled = table.Emplace([] {});
        REQUIRE(table.Remove(recycled));

        outer = table.Emplace(
            [&table, &nested]()
            {
                nested = table.Emplace([] {});
            });
        CHECK(outer.m_Index == recycled.m_Index);
    }

    REQUIRE(outer.IsValid());
    CHECK_FALSE(nested.IsValid());
    CHECK(table.GetLiveCount() == 1);
    CHECK(table.Resolve(outer) != nullptr);

    const TestHandle next = table.Emplace([] {});
    CHECK(next.IsValid());
    CHECK(next != outer);
    CHECK(table.GetLiveCount() == 2);
}

TEST_CASE("HandleTable rejects access from payload constructors", "[Core][Handle][Lifetime][Reentry]")
{
    Ant::Core::HandleTable<ConstructionObserver, TestHandleTag> table;
    const TestHandle existing = table.Emplace([] {});
    TestHandle outer;

    SECTION("Resolve")
    {
        bool bResolvedDuringConstruction = true;
        outer = table.Emplace(
            [&table, existing, &bResolvedDuringConstruction]()
            {
                bResolvedDuringConstruction = table.Resolve(existing) != nullptr;
            });
        CHECK_FALSE(bResolvedDuringConstruction);
    }

    SECTION("Remove")
    {
        bool bRemovedDuringConstruction = true;
        outer = table.Emplace(
            [&table, existing, &bRemovedDuringConstruction]()
            {
                bRemovedDuringConstruction = table.Remove(existing);
            });
        CHECK_FALSE(bRemovedDuringConstruction);
    }

    SECTION("Clear")
    {
        outer = table.Emplace([&table]() { table.Clear(); });
    }

    SECTION("DestroyAll")
    {
        outer = table.Emplace([&table]() { table.DestroyAll(); });
    }

    REQUIRE(outer.IsValid());
    CHECK(table.Resolve(existing) != nullptr);
    CHECK(table.Resolve(outer) != nullptr);
    CHECK(table.GetLiveCount() == 2);
}

TEST_CASE("HandleTable restores construction guard after exceptions", "[Core][Handle][Exception][Reentry]")
{
    Ant::Core::HandleTable<ConstructionObserver, TestHandleTag> table;
    TestHandle nested;

    CHECK_THROWS_WITH(
        table.Emplace(
            [&table, &nested]()
            {
                nested = table.Emplace([] {});
            },
            true),
        "throwing observed handle payload construction");

    CHECK_FALSE(nested.IsValid());
    CHECK(table.GetLiveCount() == 0);

    const TestHandle recovered = table.Emplace([] {});
    CHECK(recovered.IsValid());
    CHECK(recovered.m_Index == 0);
    CHECK(table.GetLiveCount() == 1);
}

TEST_CASE("HandleTable keeps resolved payload addresses stable across growth", "[Core][Handle][Lifetime][Growth]")
{
    Ant::Core::HandleTable<std::string, TestHandleTag> table;
    const TestHandle first = table.Emplace("stable");
    const std::string* firstAddress = table.Resolve(first);
    REQUIRE(firstAddress != nullptr);

    for (int index = 0; index < 128; ++index)
    {
        REQUIRE(table.Emplace("filler-" + std::to_string(index)).IsValid());
    }

    REQUIRE(table.Resolve(first) != nullptr);
    CHECK(table.Resolve(first) == firstAddress);
    CHECK(*table.Resolve(first) == "stable");
}

TEST_CASE("HandleTable growth does not relocate existing payloads", "[Core][Handle][Exception][Growth]")
{
    Ant::Core::HandleTable<RelocationSensitive, TestHandleTag> table;
    bool bThrowOnMove = false;
    const TestHandle first = table.Emplace(7, bThrowOnMove);
    REQUIRE(first.IsValid());

    bThrowOnMove = true;
    TestHandle second;
    CHECK_NOTHROW(second = table.Emplace(9, bThrowOnMove));

    REQUIRE(second.IsValid());
    REQUIRE(table.Resolve(first) != nullptr);
    REQUIRE(table.Resolve(second) != nullptr);
    CHECK(table.Resolve(first)->m_Value == 7);
    CHECK(table.Resolve(second)->m_Value == 9);
    CHECK(table.GetLiveCount() == 2);
}

TEST_CASE("HandleTable detached insertion exposes final handles without publishing", "[Core][Handle][DetachedInsertion]")
{
    TestHandleTable table;
    const TestHandle stable = table.Emplace(10);
    const TestHandle recycled = table.Emplace(20);
    REQUIRE(table.Remove(recycled));
    const int* stableAddress = table.Resolve(stable);
    REQUIRE(stableAddress != nullptr);

    auto batch = table.PrepareDetachedInsertionBatch();
    const TestHandle preparedRecycled = batch.Emplace(21);
    const TestHandle preparedFresh = batch.Emplace(30);

    CHECK(batch.IsPrepared());
    CHECK(batch.IsCurrent());
    CHECK(preparedRecycled.m_Index == recycled.m_Index);
    CHECK(preparedRecycled.m_Generation == recycled.m_Generation + 1);
    CHECK(preparedFresh.m_Index == 2);
    CHECK(preparedFresh.m_Generation == 1);
    CHECK(table.GetLiveCount() == 1);
    CHECK(table.Resolve(preparedRecycled) == nullptr);
    CHECK(table.Resolve(preparedFresh) == nullptr);
    REQUIRE(batch.ResolvePrepared(preparedRecycled) != nullptr);
    REQUIRE(batch.ResolvePrepared(preparedFresh) != nullptr);
    CHECK(*batch.ResolvePrepared(preparedRecycled) == 21);
    CHECK(*batch.ResolvePrepared(preparedFresh) == 30);
    CHECK(table.Resolve(stable) == stableAddress);
    CHECK(*table.Resolve(stable) == 10);

    REQUIRE(batch.Publish());
    CHECK_FALSE(batch.IsPrepared());
    CHECK_FALSE(batch.Publish());
    CHECK(table.GetLiveCount() == 3);
    CHECK(table.Resolve(stable) == stableAddress);
    REQUIRE(table.Resolve(preparedRecycled) != nullptr);
    REQUIRE(table.Resolve(preparedFresh) != nullptr);
    CHECK(*table.Resolve(preparedRecycled) == 21);
    CHECK(*table.Resolve(preparedFresh) == 30);
}

TEST_CASE("HandleTable detached insertion abort preserves exact future handles", "[Core][Handle][DetachedInsertion]")
{
    TestHandleTable table;
    TestHandleTable twin;
    const TestHandle stable = table.Emplace(10);
    const TestHandle twinStable = twin.Emplace(10);
    const TestHandle recycled = table.Emplace(20);
    const TestHandle twinRecycled = twin.Emplace(20);
    REQUIRE(table.Remove(recycled));
    REQUIRE(twin.Remove(twinRecycled));
    const int* stableAddress = table.Resolve(stable);
    REQUIRE(stableAddress != nullptr);

    auto batch = table.PrepareDetachedInsertionBatch();
    REQUIRE(batch.Emplace(21).IsValid());
    REQUIRE(batch.Emplace(30).IsValid());
    batch.Abort();

    CHECK_FALSE(batch.IsPrepared());
    CHECK(table.GetLiveCount() == twin.GetLiveCount());
    CHECK(table.Resolve(stable) == stableAddress);
    REQUIRE(twin.Resolve(twinStable) != nullptr);
    const TestHandle afterAbortRecycled = table.Emplace(21);
    const TestHandle twinAfterRecycled = twin.Emplace(21);
    const TestHandle afterAbortFresh = table.Emplace(30);
    const TestHandle twinAfterFresh = twin.Emplace(30);
    CHECK(afterAbortRecycled == twinAfterRecycled);
    CHECK(afterAbortFresh == twinAfterFresh);
    CHECK(table.GetLiveCount() == twin.GetLiveCount());
    CHECK(table.Resolve(stable) == stableAddress);
}

TEST_CASE("HandleTable detached insertion becomes stale after live mutation", "[Core][Handle][DetachedInsertion]")
{
    TestHandleTable table;
    const TestHandle existing = table.Emplace(10);
    auto batch = table.PrepareDetachedInsertionBatch();
    const TestHandle prepared = batch.Emplace(20);
    REQUIRE(prepared.IsValid());

    const TestHandle intervening = table.Emplace(30);
    REQUIRE(intervening.IsValid());
    CHECK_FALSE(batch.IsCurrent());
    CHECK_FALSE(batch.Publish());
    CHECK(table.GetLiveCount() == 2);
    CHECK(table.Resolve(existing) != nullptr);
    CHECK(table.Resolve(intervening) != nullptr);
    CHECK(prepared == intervening);
    CHECK(*table.Resolve(prepared) == 30);
}

TEST_CASE("HandleTable detached insertion remains valid across token moves", "[Core][Handle][DetachedInsertion]")
{
    TestHandleTable table;
    auto source = table.PrepareDetachedInsertionBatch();
    const TestHandle prepared = source.Emplace(42);
    REQUIRE(prepared.IsValid());

    TestDetachedInsertionBatch destination = std::move(source);
    CHECK_FALSE(source.IsPrepared());
    CHECK(destination.IsPrepared());
    REQUIRE(destination.Publish());
    REQUIRE(table.Resolve(prepared) != nullptr);
    CHECK(*table.Resolve(prepared) == 42);
}

TEST_CASE("HandleTable reuses slots after explicit destruction", "[Core][Handle][Lifetime]")
{
    Ant::Core::HandleTable<int, TestHandleTag> table;
    const TestHandle first = table.Emplace(7);

    table.DestroyAll();

    CHECK(table.GetLiveCount() == 0);
    CHECK(table.Resolve(first) == nullptr);

    const TestHandle second = table.Emplace(9);
    REQUIRE(second.IsValid());
    CHECK(second.m_Index == first.m_Index);
    CHECK(second.m_Generation != first.m_Generation);
    CHECK(*table.Resolve(second) == 9);
}

TEST_CASE("ReferenceCollector records fake traversal", "[Core][Handle]")
{
    FakeReferenceOwner owner;
    RecordingReferenceCollector collector;

    owner.CollectReferences(collector);

    REQUIRE(collector.m_Records.size() == 1);
    CHECK(collector.m_Records[0] == "Owner:Mesh:/Game/Meshes/Cube.antmesh");
}
