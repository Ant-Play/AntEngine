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

    static_assert(!std::is_copy_constructible_v<TestHandleTable>);
    static_assert(!std::is_copy_assignable_v<TestHandleTable>);
    static_assert(!std::is_move_constructible_v<TestHandleTable>);
    static_assert(!std::is_move_assignable_v<TestHandleTable>);
    static_assert(noexcept(std::declval<TestHandleTable&>().Remove(TestHandle{})));
    static_assert(noexcept(std::declval<TestHandleTable&>().Clear()));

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
    TestHandle reentrantHandle;
    const TestHandle target = table.Emplace(
        [&table, &reentrantHandle]()
        {
            reentrantHandle = table.Emplace([] {});
        });
    const TestHandle reusable = table.Emplace([] {});
    REQUIRE(table.Remove(reusable));

    REQUIRE(table.Remove(target));
    CHECK_FALSE(reentrantHandle.IsValid());
    CHECK(table.GetLiveCount() == 0);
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

TEST_CASE("ReferenceCollector records fake traversal", "[Core][Handle]")
{
    FakeReferenceOwner owner;
    RecordingReferenceCollector collector;

    owner.CollectReferences(collector);

    REQUIRE(collector.m_Records.size() == 1);
    CHECK(collector.m_Records[0] == "Owner:Mesh:/Game/Meshes/Cube.antmesh");
}
