#include "Actor.h"
#include "ActorComponent.h"
#include "ActorHandle.h"
#include "Misc/Assert.h"
#include "World.h"

#include <catch_amalgamated.hpp>

#include <string>
#include <type_traits>
#include <utility>

static_assert(!std::is_constructible_v<Ant::Scene::Level, Ant::Scene::World&>);

namespace
{
    struct LifecycleCounts
    {
        int m_ActorBeginPlayCount = 0;
        int m_ActorEndPlayCount = 0;
        int m_ComponentRegisterCount = 0;
        int m_ComponentUnregisterCount = 0;
        int m_ComponentBeginPlayCount = 0;
        int m_ComponentEndPlayCount = 0;
        int m_ComponentRegisterWithWorldCount = 0;
    };

    void ThrowingAssertHandler(const Ant::Core::AssertContext& context)
    {
        throw Ant::Core::AssertionException(context.Message);
    }

    struct ScopedThrowingAssertHandler
    {
        ScopedThrowingAssertHandler()
        {
            Ant::Core::Debug::SetAssertHandler(&ThrowingAssertHandler);
        }

        ~ScopedThrowingAssertHandler()
        {
            Ant::Core::Debug::SetAssertHandler(nullptr);
        }
    };

    class CountingActor final : public Ant::Scene::Actor
    {
    public:
        CountingActor(std::string name, LifecycleCounts& counts)
            : Actor(std::move(name))
            , m_Counts(counts)
        {
        }

    protected:
        void OnBeginPlay() override
        {
            ++m_Counts.m_ActorBeginPlayCount;
        }

        void OnEndPlay() override
        {
            ++m_Counts.m_ActorEndPlayCount;
        }

    private:
        LifecycleCounts& m_Counts;
    };

    class CountingComponent final : public Ant::Scene::ActorComponent
    {
    public:
        explicit CountingComponent(LifecycleCounts& counts)
            : m_Counts(counts)
        {
        }

    protected:
        void OnRegister() override
        {
            ++m_Counts.m_ComponentRegisterCount;
            if (const Ant::Scene::Actor* owner = GetOwner();
                owner != nullptr && owner->GetWorld() != nullptr && owner->GetHandle().IsValid())
            {
                ++m_Counts.m_ComponentRegisterWithWorldCount;
            }
        }

        void OnUnregister() override
        {
            ++m_Counts.m_ComponentUnregisterCount;
        }

        void OnOwnerBeginPlay() override
        {
            ++m_Counts.m_ComponentBeginPlayCount;
        }

        void OnOwnerEndPlay() override
        {
            ++m_Counts.m_ComponentEndPlayCount;
        }

    private:
        LifecycleCounts& m_Counts;
    };

    class ConstructorComponentActor final : public Ant::Scene::Actor
    {
    public:
        ConstructorComponentActor(std::string name, LifecycleCounts& counts)
            : Actor(std::move(name))
        {
            AddComponent<CountingComponent>(counts);
        }
    };

    class SpawningBeginPlayActor final : public Ant::Scene::Actor
    {
    public:
        SpawningBeginPlayActor(std::string name, LifecycleCounts& counts)
            : Actor(std::move(name))
            , m_Counts(counts)
        {
        }

    protected:
        void OnBeginPlay() override
        {
            ++m_Counts.m_ActorBeginPlayCount;
            GetWorld()->SpawnActor<CountingActor>("SpawnedDuringBeginPlay", m_Counts);
        }

    private:
        LifecycleCounts& m_Counts;
    };

    class AddingBeginPlayComponent final : public Ant::Scene::ActorComponent
    {
    public:
        explicit AddingBeginPlayComponent(LifecycleCounts& counts)
            : m_Counts(counts)
        {
        }

    protected:
        void OnOwnerBeginPlay() override
        {
            ++m_Counts.m_ComponentBeginPlayCount;
            GetOwner()->AddComponent<CountingComponent>(m_Counts);
        }

    private:
        LifecycleCounts& m_Counts;
    };
}

TEST_CASE("World spawns actors with stable identity", "[Scene]")
{
    Ant::Scene::World world;

    const Ant::Scene::ActorHandle handle = world.SpawnActor("Hero");
    Ant::Scene::Actor* actor = world.ResolveActor(handle);

    REQUIRE(handle.IsValid());
    REQUIRE(actor != nullptr);
    CHECK(actor->GetName() == "Hero");
    CHECK(actor->GetDebugLabel() == "Hero");
    CHECK(actor->GetWorld() == &world);
    CHECK(actor->GetHandle() == handle);
    CHECK_FALSE(actor->IsPendingKill());
    CHECK(world.GetActorCount() == 1);
}

TEST_CASE("World defers actor destruction and invalidates stale handles after processing", "[Scene]")
{
    Ant::Scene::World world;

    const Ant::Scene::ActorHandle firstHandle = world.SpawnActor("Transient");
    REQUIRE(firstHandle.IsValid());

    REQUIRE(world.DestroyActor(firstHandle));
    Ant::Scene::Actor* pendingActor = world.ResolveActor(firstHandle);
    REQUIRE(pendingActor != nullptr);
    CHECK(pendingActor->IsPendingKill());
    CHECK(world.GetActorCount() == 1);

    world.ProcessPendingDestroy();

    CHECK(world.ResolveActor(firstHandle) == nullptr);
    CHECK(world.GetActorCount() == 0);

    const Ant::Scene::ActorHandle secondHandle = world.SpawnActor("Replacement");
    REQUIRE(secondHandle.IsValid());
    CHECK(secondHandle != firstHandle);
    CHECK(secondHandle.m_Index == firstHandle.m_Index);
    CHECK(secondHandle.m_Generation == firstHandle.m_Generation + 1);
    CHECK(world.ResolveActor(firstHandle) == nullptr);

    Ant::Scene::Actor* replacement = world.ResolveActor(secondHandle);
    REQUIRE(replacement != nullptr);
    CHECK(replacement->GetName() == "Replacement");
}

TEST_CASE("World skips pending kill actors when play begins", "[Scene]")
{
    LifecycleCounts counts;
    Ant::Scene::World world;

    const Ant::Scene::ActorHandle handle = world.SpawnActor<CountingActor>("Doomed", counts);
    REQUIRE(world.DestroyActor(handle));

    world.BeginPlay();

    CHECK(counts.m_ActorBeginPlayCount == 0);
}

TEST_CASE("Pending kill actors reject new components", "[Scene]")
{
    LifecycleCounts counts;
    Ant::Scene::World world;
    const Ant::Scene::ActorHandle handle = world.SpawnActor("DoomedOwner");
    Ant::Scene::Actor* actor = world.ResolveActor(handle);
    REQUIRE(actor != nullptr);
    REQUIRE(world.DestroyActor(handle));

    ScopedThrowingAssertHandler assertHandler;

    CHECK_THROWS_AS(actor->AddComponent<CountingComponent>(counts), Ant::Core::AssertionException);
    CHECK(actor->GetComponentCount() == 0);
}

TEST_CASE("Constructor added components register after actor enters a world", "[Scene]")
{
    LifecycleCounts counts;
    Ant::Scene::World world;

    const Ant::Scene::ActorHandle handle = world.SpawnActor<ConstructorComponentActor>("ConstructorOwner", counts);
    Ant::Scene::Actor* actor = world.ResolveActor(handle);

    REQUIRE(actor != nullptr);
    CHECK(actor->GetComponent<CountingComponent>() != nullptr);
    CHECK(counts.m_ComponentRegisterCount == 1);
    CHECK(counts.m_ComponentRegisterWithWorldCount == 1);
}

TEST_CASE("Actor begin play can spawn another actor without invalidating dispatch", "[Scene]")
{
    LifecycleCounts counts;
    Ant::Scene::World world;

    world.SpawnActor<SpawningBeginPlayActor>("Spawner", counts);

    world.BeginPlay();

    CHECK(counts.m_ActorBeginPlayCount == 2);
    CHECK(world.GetActorCount() == 2);
}

TEST_CASE("Actor owns typed components and unregisters them during deferred destruction", "[Scene]")
{
    LifecycleCounts counts;
    Ant::Scene::World world;

    const Ant::Scene::ActorHandle handle = world.SpawnActor("Owner");
    Ant::Scene::Actor* actor = world.ResolveActor(handle);
    REQUIRE(actor != nullptr);

    CountingComponent& component = actor->AddComponent<CountingComponent>(counts);

    CHECK(component.GetOwner() == actor);
    CHECK(component.GetHandle().IsValid());
    CHECK(component.GetHandle().m_Index == 0);
    CHECK(component.GetHandle().m_Generation == 1);
    CHECK(component.IsActive());
    CHECK(actor->GetComponent<CountingComponent>() == &component);
    CHECK(actor->GetComponentCount() == 1);
    CHECK(counts.m_ComponentRegisterCount == 1);
    CHECK(counts.m_ComponentUnregisterCount == 0);

    component.SetActive(false);
    CHECK_FALSE(component.IsActive());

    REQUIRE(world.DestroyActor(handle));
    world.ProcessPendingDestroy();

    CHECK(counts.m_ComponentUnregisterCount == 1);
}

TEST_CASE("Component begin play can add another component without invalidating dispatch", "[Scene]")
{
    LifecycleCounts counts;
    Ant::Scene::World world;

    const Ant::Scene::ActorHandle handle = world.SpawnActor("Owner");
    Ant::Scene::Actor* actor = world.ResolveActor(handle);
    REQUIRE(actor != nullptr);
    actor->AddComponent<AddingBeginPlayComponent>(counts);

    world.BeginPlay();

    CHECK(actor->GetComponentCount() == 2);
    CHECK(counts.m_ComponentBeginPlayCount == 2);
}

TEST_CASE("World end frame processes pending actor destruction", "[Scene]")
{
    Ant::Scene::World world;

    const Ant::Scene::ActorHandle handle = world.SpawnActor("EndFrameTransient");
    REQUIRE(world.DestroyActor(handle));

    world.EndFrame();

    CHECK(world.ResolveActor(handle) == nullptr);
    CHECK(world.GetActorCount() == 0);
}

TEST_CASE("World begin and end play dispatch actor and component lifecycle once", "[Scene]")
{
    LifecycleCounts counts;
    Ant::Scene::World world;

    const Ant::Scene::ActorHandle handle = world.SpawnActor<CountingActor>("Lifecycle", counts);
    Ant::Scene::Actor* actor = world.ResolveActor(handle);
    REQUIRE(actor != nullptr);
    actor->AddComponent<CountingComponent>(counts);

    world.BeginPlay();
    world.BeginPlay();

    CHECK(counts.m_ActorBeginPlayCount == 1);
    CHECK(counts.m_ComponentBeginPlayCount == 1);

    world.EndPlay();
    world.EndPlay();

    CHECK(counts.m_ActorEndPlayCount == 1);
    CHECK(counts.m_ComponentEndPlayCount == 1);
}
