#include "Actor.h"
#include "ActorComponent.h"
#include "Identifiers/SceneObjectId.h"
#include "SceneComponent.h"
#include "SceneObjectRegistry.h"
#include "SceneReflection.h"
#include "TypeRegistry.h"
#include "World.h"

#include <catch_amalgamated.hpp>

#include <cstdint>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace
{
    Ant::Scene::SceneObjectId MakeSceneObjectId(const char* text)
    {
        const auto parsed = Ant::Scene::SceneObjectId::Parse(text);
        REQUIRE(parsed.HasValue());
        return parsed.GetValue();
    }

    Ant::Scene::Actor& RequireActor(
        Ant::Scene::World& world,
        Ant::Scene::ActorHandle handle)
    {
        Ant::Scene::Actor* actor = world.ResolveActor(handle);
        REQUIRE(actor != nullptr);
        return *actor;
    }

    class OrderedComponent final : public Ant::Scene::ActorComponent
    {
    public:
        explicit OrderedComponent(int value) noexcept
            : m_Value(value)
        {
        }

        int GetValue() const noexcept
        {
            return m_Value;
        }

    private:
        int m_Value = 0;
    };

    class RegistryObservingComponent final : public Ant::Scene::ActorComponent
    {
    public:
        RegistryObservingComponent(
            const Ant::Scene::World& world,
            Ant::Scene::SceneObjectId expectedId,
            bool& bUnregisteredBeforeDestruction) noexcept
            : m_World(world)
            , m_ExpectedId(expectedId)
            , m_bUnregisteredBeforeDestruction(bUnregisteredBeforeDestruction)
        {
        }

        ~RegistryObservingComponent() override
        {
            m_bUnregisteredBeforeDestruction =
                m_World.GetSceneObjectRegistry()
                    .ResolveComponent(m_ExpectedId)
                    .m_Status == Ant::Scene::SceneObjectResolveStatus::NotFound;
        }

    private:
        const Ant::Scene::World& m_World;
        Ant::Scene::SceneObjectId m_ExpectedId;
        bool& m_bUnregisteredBeforeDestruction;
    };

    class RegistryObservingActor final : public Ant::Scene::Actor
    {
    public:
        RegistryObservingActor(
            std::string name,
            const Ant::Scene::World& world,
            Ant::Scene::SceneObjectId expectedId,
            bool& bUnregisteredBeforeDestruction)
            : Actor(std::move(name))
            , m_World(world)
            , m_ExpectedId(expectedId)
            , m_bUnregisteredBeforeDestruction(bUnregisteredBeforeDestruction)
        {
        }

        ~RegistryObservingActor() override
        {
            m_bUnregisteredBeforeDestruction =
                m_World.GetSceneObjectRegistry()
                    .ResolveActor(m_ExpectedId)
                    .m_Status == Ant::Scene::SceneObjectResolveStatus::NotFound;
        }

    private:
        const Ant::Scene::World& m_World;
        Ant::Scene::SceneObjectId m_ExpectedId;
        bool& m_bUnregisteredBeforeDestruction;
    };

    class ConstructorIdentityActor final : public Ant::Scene::Actor
    {
    public:
        ConstructorIdentityActor(
            std::string name,
            Ant::Scene::SceneObjectId componentId,
            bool& bComponentAdded)
            : Actor(std::move(name))
        {
            bComponentAdded = AddComponentWithId(
                Ant::MakeUnique<Ant::Scene::ActorComponent>(),
                componentId) != nullptr;
        }
    };

    class AddThenRemoveOnUnregisterComponent final
        : public Ant::Scene::ActorComponent
    {
    public:
        AddThenRemoveOnUnregisterComponent(
            Ant::Scene::ComponentHandle target,
            bool& bNestedAddSucceeded,
            bool& bNestedRemoveSucceeded)
            : m_Target(target)
            , m_bNestedAddSucceeded(bNestedAddSucceeded)
            , m_bNestedRemoveSucceeded(bNestedRemoveSucceeded)
        {
        }

    protected:
        void OnUnregister() override
        {
            Ant::Scene::Actor* owner = GetOwner();
            m_bNestedAddSucceeded = owner->AddComponent(
                Ant::MakeUnique<Ant::Scene::ActorComponent>()) != nullptr;
            m_bNestedRemoveSucceeded = owner->RemoveComponent(m_Target);
        }

    private:
        Ant::Scene::ComponentHandle m_Target;
        bool& m_bNestedAddSucceeded;
        bool& m_bNestedRemoveSucceeded;
    };

    class ReservationReleaseOnRegisterComponent final
        : public Ant::Scene::ActorComponent
    {
    public:
        ReservationReleaseOnRegisterComponent(
            Ant::Scene::SceneObjectId restoredId,
            bool& bReleaseSucceeded)
            : m_RestoredId(restoredId)
            , m_bReleaseSucceeded(bReleaseSucceeded)
        {
        }

    protected:
        void OnRegister() override
        {
            m_bReleaseSucceeded = GetOwner()
                ->GetWorld()
                ->ReleaseSceneObjectIdReservation(m_RestoredId);
        }

    private:
        Ant::Scene::SceneObjectId m_RestoredId;
        bool& m_bReleaseSucceeded;
    };

    class RemoveOnRegisterComponent final : public Ant::Scene::ActorComponent
    {
    public:
        RemoveOnRegisterComponent(
            Ant::Scene::ComponentHandle target,
            bool& bRemoveSucceeded)
            : m_Target(target)
            , m_bRemoveSucceeded(bRemoveSucceeded)
        {
        }

    protected:
        void OnRegister() override
        {
            m_bRemoveSucceeded = GetOwner()->RemoveComponent(m_Target);
        }

    private:
        Ant::Scene::ComponentHandle m_Target;
        bool& m_bRemoveSucceeded;
    };

    class AddThenRemoveOnBeginPlayComponent final
        : public Ant::Scene::ActorComponent
    {
    public:
        AddThenRemoveOnBeginPlayComponent(
            Ant::Scene::ComponentHandle target,
            bool& bAddSucceeded,
            bool& bRemoveSucceeded)
            : m_Target(target)
            , m_bAddSucceeded(bAddSucceeded)
            , m_bRemoveSucceeded(bRemoveSucceeded)
        {
        }

    protected:
        void OnOwnerBeginPlay() override
        {
            Ant::Scene::Actor* owner = GetOwner();
            m_bAddSucceeded = owner->AddComponent(
                Ant::MakeUnique<Ant::Scene::ActorComponent>()) != nullptr;
            m_bRemoveSucceeded = owner->RemoveComponent(m_Target);
        }

    private:
        Ant::Scene::ComponentHandle m_Target;
        bool& m_bAddSucceeded;
        bool& m_bRemoveSucceeded;
    };

    class RootHijackOnUnregisterComponent final
        : public Ant::Scene::SceneComponent
    {
    protected:
        void OnUnregister() override
        {
            GetOwner()->SetRootComponent(this);
        }
    };

    enum class SelfRemoveStage
    {
        Register,
        BeginPlay,
        Unregister,
    };

    class SelfRemovingLifecycleComponent final
        : public Ant::Scene::ActorComponent
    {
    public:
        SelfRemovingLifecycleComponent(
            SelfRemoveStage stage,
            bool& bRemoveSucceeded)
            : m_Stage(stage)
            , m_bRemoveSucceeded(bRemoveSucceeded)
        {
        }

    protected:
        void OnRegister() override
        {
            TryRemove(SelfRemoveStage::Register);
        }

        void OnOwnerBeginPlay() override
        {
            TryRemove(SelfRemoveStage::BeginPlay);
        }

        void OnUnregister() override
        {
            TryRemove(SelfRemoveStage::Unregister);
        }

    private:
        void TryRemove(SelfRemoveStage stage)
        {
            if (m_Stage != stage)
            {
                return;
            }
            Ant::Scene::Actor* owner = GetOwner();
            const Ant::Scene::ComponentHandle handle = GetHandle();
            bool* const result = &m_bRemoveSucceeded;
            *result = owner->RemoveComponent(handle);
        }

        SelfRemoveStage m_Stage;
        bool& m_bRemoveSucceeded;
    };

    class AddSceneComponentOnUnregister final
        : public Ant::Scene::SceneComponent
    {
    public:
        explicit AddSceneComponentOnUnregister(bool& bAddSucceeded)
            : m_bAddSucceeded(bAddSucceeded)
        {
        }

    protected:
        void OnUnregister() override
        {
            m_bAddSucceeded = GetOwner()->AddComponent(
                Ant::MakeUnique<Ant::Scene::SceneComponent>()) != nullptr;
        }

    private:
        bool& m_bAddSucceeded;
    };

    class SetSuppliedRootOnUnregister final
        : public Ant::Scene::SceneComponent
    {
    public:
        explicit SetSuppliedRootOnUnregister(
            Ant::Scene::SceneComponent*& callbackRoot)
            : m_CallbackRoot(callbackRoot)
        {
        }

    protected:
        void OnUnregister() override
        {
            GetOwner()->SetRootComponent(m_CallbackRoot);
        }

    private:
        Ant::Scene::SceneComponent*& m_CallbackRoot;
    };

    enum class SetRootStage
    {
        Register,
        BeginPlay,
    };

    class SetRootDuringLifecycleComponent final
        : public Ant::Scene::ActorComponent
    {
    public:
        SetRootDuringLifecycleComponent(
            Ant::Scene::SceneComponent& root,
            SetRootStage stage)
            : m_Root(root)
            , m_Stage(stage)
        {
        }

    protected:
        void OnRegister() override
        {
            TrySetRoot(SetRootStage::Register);
        }

        void OnOwnerBeginPlay() override
        {
            TrySetRoot(SetRootStage::BeginPlay);
        }

    private:
        void TrySetRoot(SetRootStage stage)
        {
            if (m_Stage == stage)
            {
                GetOwner()->SetRootComponent(&m_Root);
            }
        }

        Ant::Scene::SceneComponent& m_Root;
        SetRootStage m_Stage;
    };

    class RestoreReservationActor final : public Ant::Scene::Actor
    {
    public:
        RestoreReservationActor(
            std::string name,
            Ant::Scene::SceneObjectId restoredActorId,
            bool& bReleaseSucceeded,
            bool bThrowAfterRelease)
            : Actor(std::move(name))
        {
            AddComponent<RestoreReservationActorComponent>(
                restoredActorId,
                bReleaseSucceeded,
                bThrowAfterRelease);
        }

    private:
        class RestoreReservationActorComponent final
            : public Ant::Scene::ActorComponent
        {
        public:
            RestoreReservationActorComponent(
                Ant::Scene::SceneObjectId restoredActorId,
                bool& bReleaseSucceeded,
                bool bThrowAfterRelease)
                : m_RestoredActorId(restoredActorId)
                , m_bReleaseSucceeded(bReleaseSucceeded)
                , m_bThrowAfterRelease(bThrowAfterRelease)
            {
            }

        protected:
            void OnRegister() override
            {
                m_bReleaseSucceeded = GetOwner()
                    ->GetWorld()
                    ->ReleaseSceneObjectIdReservation(m_RestoredActorId);
                if (m_bThrowAfterRelease)
                {
                    throw std::runtime_error("injected actor restore registration failure");
                }
            }

        private:
            Ant::Scene::SceneObjectId m_RestoredActorId;
            bool& m_bReleaseSucceeded;
            bool m_bThrowAfterRelease = false;
        };
    };

    class DestructorReleaseActor final : public Ant::Scene::Actor
    {
    public:
        DestructorReleaseActor(
            std::string name,
            Ant::Scene::World& world,
            Ant::Scene::SceneObjectId restoredId,
            bool& bDestructorReleaseSucceeded)
            : Actor(std::move(name))
            , m_World(world)
            , m_RestoredId(restoredId)
            , m_bDestructorReleaseSucceeded(bDestructorReleaseSucceeded)
        {
            AddComponent<ThrowingComponent>();
        }

        ~DestructorReleaseActor() override
        {
            m_bDestructorReleaseSucceeded =
                m_World.ReleaseSceneObjectIdReservation(m_RestoredId);
        }

    private:
        class ThrowingComponent final : public Ant::Scene::ActorComponent
        {
        protected:
            void OnRegister() override
            {
                throw std::runtime_error("injected restore rollback");
            }
        };

        Ant::Scene::World& m_World;
        Ant::Scene::SceneObjectId m_RestoredId;
        bool& m_bDestructorReleaseSucceeded;
    };

    class DestructorReleaseSceneComponent final
        : public Ant::Scene::SceneComponent
    {
    public:
        DestructorReleaseSceneComponent(
            Ant::Scene::World& world,
            Ant::Scene::SceneObjectId restoredId,
            bool& bDestructorReleaseSucceeded)
            : m_World(world)
            , m_RestoredId(restoredId)
            , m_bDestructorReleaseSucceeded(bDestructorReleaseSucceeded)
        {
        }

        ~DestructorReleaseSceneComponent() override
        {
            m_bDestructorReleaseSucceeded =
                m_World.ReleaseSceneObjectIdReservation(m_RestoredId);
        }

    private:
        Ant::Scene::World& m_World;
        Ant::Scene::SceneObjectId m_RestoredId;
        bool& m_bDestructorReleaseSucceeded;
    };

    class RestoreSceneComponentOnUnregister final
        : public Ant::Scene::SceneComponent
    {
    public:
        RestoreSceneComponentOnUnregister(
            Ant::Scene::SceneObjectId restoredId,
            bool& bDestructorReleaseSucceeded,
            bool& bRestoreSucceeded)
            : m_RestoredId(restoredId)
            , m_bDestructorReleaseSucceeded(bDestructorReleaseSucceeded)
            , m_bRestoreSucceeded(bRestoreSucceeded)
        {
        }

    protected:
        void OnUnregister() override
        {
            Ant::Scene::Actor* owner = GetOwner();
            m_bRestoreSucceeded = owner->RestoreComponent(
                Ant::MakeUnique<DestructorReleaseSceneComponent>(
                    *owner->GetWorld(),
                    m_RestoredId,
                    m_bDestructorReleaseSucceeded),
                m_RestoredId) != nullptr;
        }

    private:
        Ant::Scene::SceneObjectId m_RestoredId;
        bool& m_bDestructorReleaseSucceeded;
        bool& m_bRestoreSucceeded;
    };
}

static_assert(!std::is_copy_constructible_v<Ant::Scene::SceneObjectRegistry>);
static_assert(!std::is_copy_assignable_v<Ant::Scene::SceneObjectRegistry>);
static_assert(!std::is_move_constructible_v<Ant::Scene::SceneObjectRegistry>);
static_assert(!std::is_move_assignable_v<Ant::Scene::SceneObjectRegistry>);

TEST_CASE(
    "Authored actors and components receive unique non-zero scene object IDs",
    "[Scene][SceneObjectRegistry][Identity]")
{
    Ant::Scene::World world;
    const Ant::Scene::ActorHandle firstHandle = world.SpawnActor("First");
    const Ant::Scene::ActorHandle secondHandle = world.SpawnActor("Second");
    Ant::Scene::Actor& first = RequireActor(world, firstHandle);
    Ant::Scene::Actor& second = RequireActor(world, secondHandle);
    Ant::Scene::ActorComponent& firstComponent =
        first.AddComponent<Ant::Scene::ActorComponent>();
    Ant::Scene::ActorComponent& secondComponent =
        second.AddComponent<Ant::Scene::ActorComponent>();

    CHECK(first.GetSceneObjectId().IsValid());
    CHECK(second.GetSceneObjectId().IsValid());
    CHECK(firstComponent.GetSceneObjectId().IsValid());
    CHECK(secondComponent.GetSceneObjectId().IsValid());
    CHECK(first.GetSceneObjectId() != second.GetSceneObjectId());
    CHECK(first.GetSceneObjectId() != firstComponent.GetSceneObjectId());
    CHECK(firstComponent.GetSceneObjectId() != secondComponent.GetSceneObjectId());

    const auto actorSnapshot =
        world.GetSceneObjectRegistry().GetActorAuthoredOrderSnapshot();
    const auto componentSnapshot =
        world.GetSceneObjectRegistry().GetComponentAuthoredOrderSnapshot();
    REQUIRE(actorSnapshot.size() == 2);
    REQUIRE(componentSnapshot.size() == 2);
    CHECK(actorSnapshot[0] == first.GetSceneObjectId());
    CHECK(actorSnapshot[1] == second.GetSceneObjectId());
    CHECK(componentSnapshot[0] == firstComponent.GetSceneObjectId());
    CHECK(componentSnapshot[1] == secondComponent.GetSceneObjectId());
}

TEST_CASE(
    "Explicit load identity binding rejects zero duplicates and kind collisions before publication",
    "[Scene][SceneObjectRegistry][Identity][Load]")
{
    const Ant::Scene::SceneObjectId actorId = MakeSceneObjectId(
        "10000000-0000-0000-0000-000000000001");
    const Ant::Scene::SceneObjectId componentId = MakeSceneObjectId(
        "20000000-0000-0000-0000-000000000001");
    Ant::Scene::World world;

    const Ant::Scene::ActorHandle actorHandle =
        world.SpawnActorWithId("Loaded", actorId);
    REQUIRE(actorHandle.IsValid());
    Ant::Scene::Actor& actor = RequireActor(world, actorHandle);
    CHECK(actor.GetSceneObjectId() == actorId);

    CHECK_FALSE(world.SpawnActorWithId(
        "Zero",
        Ant::Scene::SceneObjectId{}).IsValid());
    CHECK_FALSE(world.SpawnActorWithId("DuplicateActor", actorId).IsValid());
    CHECK(world.GetActorCount() == 1);

    CHECK(actor.AddComponentWithId(
        Ant::MakeUnique<Ant::Scene::ActorComponent>(),
        actorId) == nullptr);
    Ant::Scene::ActorComponent* loadedComponent = actor.AddComponentWithId(
        Ant::MakeUnique<Ant::Scene::ActorComponent>(),
        componentId);
    REQUIRE(loadedComponent != nullptr);
    CHECK(loadedComponent->GetSceneObjectId() == componentId);
    CHECK(actor.GetComponentCount() == 1);

    const Ant::Scene::ActorHandle secondActorHandle = world.SpawnActor("Second");
    Ant::Scene::Actor& secondActor = RequireActor(world, secondActorHandle);
    CHECK(secondActor.AddComponentWithId(
        Ant::MakeUnique<Ant::Scene::ActorComponent>(),
        componentId) == nullptr);
    CHECK(actor.AddComponentWithId(
        Ant::MakeUnique<Ant::Scene::ActorComponent>(),
        componentId) == nullptr);
    CHECK_FALSE(world.SpawnActorWithId("ComponentCollision", componentId).IsValid());
    CHECK(actor.GetComponentCount() == 1);
    CHECK(secondActor.GetComponentCount() == 0);
}

TEST_CASE(
    "Failed publication of constructor components cannot unregister an existing identity binding",
    "[Scene][SceneObjectRegistry][Identity][Rollback]")
{
    const Ant::Scene::SceneObjectId componentId = MakeSceneObjectId(
        "21000000-0000-0000-0000-000000000001");
    Ant::Scene::World world;
    Ant::Scene::Actor& original = RequireActor(world, world.SpawnActor("Original"));
    Ant::Scene::ActorComponent* originalComponent = original.AddComponentWithId(
        Ant::MakeUnique<Ant::Scene::ActorComponent>(),
        componentId);
    REQUIRE(originalComponent != nullptr);

    bool bConstructorComponentAdded = false;
    CHECK_FALSE(world.SpawnActor<ConstructorIdentityActor>(
        "Duplicate",
        componentId,
        bConstructorComponentAdded).IsValid());
    CHECK(bConstructorComponentAdded);
    CHECK(world.GetActorCount() == 1);

    const auto resolved = world.GetSceneObjectRegistry().ResolveComponent(
        componentId,
        original.GetHandle());
    REQUIRE(resolved.IsResolved());
    CHECK(resolved.m_Component == originalComponent);
}

TEST_CASE(
    "Component removal callbacks may add but cannot reenter removal",
    "[Scene][SceneObjectRegistry][ComponentGeneration][Reentrancy]")
{
    Ant::Scene::World world;
    Ant::Scene::Actor& actor = RequireActor(world, world.SpawnActor("Owner"));
    Ant::Scene::ActorComponent& target =
        actor.AddComponent<Ant::Scene::ActorComponent>();
    const Ant::Scene::ComponentHandle targetHandle = target.GetHandle();
    bool bNestedAddSucceeded = false;
    bool bNestedRemoveSucceeded = false;
    Ant::Scene::ActorComponent& trigger =
        actor.AddComponent<AddThenRemoveOnUnregisterComponent>(
            targetHandle,
            bNestedAddSucceeded,
            bNestedRemoveSucceeded);

    REQUIRE(actor.RemoveComponent(trigger.GetHandle()));
    CHECK(bNestedAddSucceeded);
    CHECK_FALSE(bNestedRemoveSucceeded);
    CHECK(actor.ResolveComponent(targetHandle) == &target);
    CHECK(actor.GetComponentCount() == 2);
}

TEST_CASE(
    "Immediate register and begin-play callbacks cannot remove components",
    "[Scene][SceneObjectRegistry][ComponentGeneration][LifecycleReentrancy]")
{
    Ant::Scene::World world;
    Ant::Scene::Actor& actor = RequireActor(world, world.SpawnActor("Owner"));
    Ant::Scene::ActorComponent& registerTarget =
        actor.AddComponent<Ant::Scene::ActorComponent>();
    bool bRegisterRemoveSucceeded = true;
    actor.AddComponent<RemoveOnRegisterComponent>(
        registerTarget.GetHandle(),
        bRegisterRemoveSucceeded);
    CHECK_FALSE(bRegisterRemoveSucceeded);
    CHECK(actor.ResolveComponent(registerTarget.GetHandle()) == &registerTarget);

    Ant::Scene::ActorComponent& beginTarget =
        actor.AddComponent<Ant::Scene::ActorComponent>();
    bool bBeginAddSucceeded = false;
    bool bBeginRemoveSucceeded = true;
    actor.AddComponent<AddThenRemoveOnBeginPlayComponent>(
        beginTarget.GetHandle(),
        bBeginAddSucceeded,
        bBeginRemoveSucceeded);
    world.BeginPlay();

    CHECK(bBeginAddSucceeded);
    CHECK_FALSE(bBeginRemoveSucceeded);
    CHECK(actor.ResolveComponent(beginTarget.GetHandle()) == &beginTarget);
}

TEST_CASE(
    "Unregister callbacks cannot replace the root with the component being removed",
    "[Scene][SceneObjectRegistry][RootPolicy][LifecycleReentrancy]")
{
    Ant::Scene::World world;
    Ant::Scene::Actor& actor = RequireActor(world, world.SpawnActor("Owner"));
    Ant::Scene::SceneComponent& root =
        actor.AddComponent<Ant::Scene::SceneComponent>();
    RootHijackOnUnregisterComponent& removed =
        actor.AddComponent<RootHijackOnUnregisterComponent>();

    REQUIRE(actor.RemoveComponent(removed.GetHandle()));
    CHECK(actor.GetRootComponent() == &root);
    CHECK(actor.GetComponentCount() == 1);
}

TEST_CASE(
    "Lifecycle callbacks cannot remove the component currently being dispatched",
    "[Scene][SceneObjectRegistry][ComponentGeneration][SelfRemoval]")
{
    SECTION("register")
    {
        Ant::Scene::World world;
        Ant::Scene::Actor& actor = RequireActor(world, world.SpawnActor("Owner"));
        bool bRemoveSucceeded = true;
        SelfRemovingLifecycleComponent& component =
            actor.AddComponent<SelfRemovingLifecycleComponent>(
                SelfRemoveStage::Register,
                bRemoveSucceeded);
        CHECK_FALSE(bRemoveSucceeded);
        CHECK(actor.ResolveComponent(component.GetHandle()) == &component);
    }

    SECTION("begin play")
    {
        Ant::Scene::World world;
        Ant::Scene::Actor& actor = RequireActor(world, world.SpawnActor("Owner"));
        bool bRemoveSucceeded = true;
        SelfRemovingLifecycleComponent& component =
            actor.AddComponent<SelfRemovingLifecycleComponent>(
                SelfRemoveStage::BeginPlay,
                bRemoveSucceeded);
        world.BeginPlay();
        CHECK_FALSE(bRemoveSucceeded);
        CHECK(actor.ResolveComponent(component.GetHandle()) == &component);
    }

    SECTION("unregister")
    {
        Ant::Scene::World world;
        Ant::Scene::Actor& actor = RequireActor(world, world.SpawnActor("Owner"));
        bool bRemoveSucceeded = true;
        SelfRemovingLifecycleComponent& component =
            actor.AddComponent<SelfRemovingLifecycleComponent>(
                SelfRemoveStage::Unregister,
                bRemoveSucceeded);
        REQUIRE(actor.RemoveComponent(component.GetHandle()));
        CHECK_FALSE(bRemoveSucceeded);
        CHECK(actor.GetComponentCount() == 0);
    }
}

TEST_CASE(
    "Root removal callbacks cannot create an unrooted SceneComponent or replace the supplied root",
    "[Scene][SceneObjectRegistry][RootPolicy][LifecycleReentrancy]")
{
    SECTION("sole root cannot add another SceneComponent during removal")
    {
        Ant::Scene::World world;
        Ant::Scene::Actor& actor = RequireActor(world, world.SpawnActor("Owner"));
        bool bAddSucceeded = true;
        AddSceneComponentOnUnregister& root =
            actor.AddComponent<AddSceneComponentOnUnregister>(bAddSucceeded);
        REQUIRE(actor.RemoveComponent(root.GetHandle()));
        CHECK_FALSE(bAddSucceeded);
        CHECK(actor.GetRootComponent() == nullptr);
        CHECK(actor.GetComponentCount() == 0);
    }

    SECTION("explicit replacement wins over callback root mutation")
    {
        Ant::Scene::World world;
        Ant::Scene::Actor& actor = RequireActor(world, world.SpawnActor("Owner"));
        Ant::Scene::SceneComponent* callbackRoot = nullptr;
        SetSuppliedRootOnUnregister& root =
            actor.AddComponent<SetSuppliedRootOnUnregister>(callbackRoot);
        Ant::Scene::SceneComponent& replacement =
            actor.AddComponent<Ant::Scene::SceneComponent>();
        Ant::Scene::SceneComponent& callbackChoice =
            actor.AddComponent<Ant::Scene::SceneComponent>();
        callbackRoot = &callbackChoice;
        REQUIRE(actor.RemoveComponent(root.GetHandle(), &replacement));
        CHECK(actor.GetRootComponent() == &replacement);
        CHECK(actor.GetComponentCount() == 2);
    }
}

TEST_CASE(
    "Lifecycle callbacks outside component removal may still set the root",
    "[Scene][SceneObjectRegistry][RootPolicy][LifecycleCompatibility]")
{
    SECTION("register")
    {
        Ant::Scene::World world;
        Ant::Scene::Actor& actor = RequireActor(world, world.SpawnActor("Owner"));
        actor.AddComponent<Ant::Scene::SceneComponent>();
        Ant::Scene::SceneComponent& requestedRoot =
            actor.AddComponent<Ant::Scene::SceneComponent>();
        actor.AddComponent<SetRootDuringLifecycleComponent>(
            requestedRoot,
            SetRootStage::Register);
        CHECK(actor.GetRootComponent() == &requestedRoot);
    }

    SECTION("begin play")
    {
        Ant::Scene::World world;
        Ant::Scene::Actor& actor = RequireActor(world, world.SpawnActor("Owner"));
        actor.AddComponent<Ant::Scene::SceneComponent>();
        Ant::Scene::SceneComponent& requestedRoot =
            actor.AddComponent<Ant::Scene::SceneComponent>();
        actor.AddComponent<SetRootDuringLifecycleComponent>(
            requestedRoot,
            SetRootStage::BeginPlay);
        world.BeginPlay();
        CHECK(actor.GetRootComponent() == &requestedRoot);
    }
}

TEST_CASE(
    "Component slot reuse advances generation rejects stale resolution and preserves authored order",
    "[Scene][SceneObjectRegistry][ComponentGeneration]")
{
    Ant::Scene::World world;
    const Ant::Scene::ActorHandle actorHandle = world.SpawnActor("Owner");
    Ant::Scene::Actor& actor = RequireActor(world, actorHandle);
    OrderedComponent& first = actor.AddComponent<OrderedComponent>(1);
    OrderedComponent& second = actor.AddComponent<OrderedComponent>(2);
    const Ant::Scene::ComponentHandle staleHandle = first.GetHandle();
    const Ant::Scene::SceneObjectId removedId = first.GetSceneObjectId();

    REQUIRE(actor.RemoveComponent(staleHandle));
    CHECK(actor.ResolveComponent(staleHandle) == nullptr);
    CHECK(world.ResolveComponent(actorHandle, staleHandle) == nullptr);
    CHECK(world.GetSceneObjectRegistry().ResolveComponent(removedId).m_Status ==
        Ant::Scene::SceneObjectResolveStatus::NotFound);

    OrderedComponent& third = actor.AddComponent<OrderedComponent>(3);
    CHECK(third.GetHandle().m_Index == staleHandle.m_Index);
    CHECK(third.GetHandle().m_Generation != staleHandle.m_Generation);
    CHECK(actor.ResolveComponent(staleHandle) == nullptr);
    CHECK(world.ResolveComponent(actorHandle, staleHandle) == nullptr);
    CHECK(world.ResolveComponent(actorHandle, third.GetHandle()) == &third);

    std::vector<int> authoredOrder;
    actor.ForEachComponent(
        [&](const Ant::Scene::ActorComponent& component)
        {
            authoredOrder.push_back(
                static_cast<const OrderedComponent&>(component).GetValue());
        });
    CHECK(authoredOrder == std::vector<int>{ 2, 3 });

    const auto componentSnapshot =
        world.GetSceneObjectRegistry().GetComponentAuthoredOrderSnapshot();
    REQUIRE(componentSnapshot.size() == 2);
    CHECK(componentSnapshot[0] == second.GetSceneObjectId());
    CHECK(componentSnapshot[1] == third.GetSceneObjectId());
}

TEST_CASE(
    "Registry validates kind owner runtime identity reflected type and destruction ordering",
    "[Scene][SceneObjectRegistry][Resolve][Reflection]")
{
    Ant::Reflection::TypeRegistry typeRegistry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(typeRegistry).m_bSuccess);
    REQUIRE(typeRegistry.Freeze().m_bSuccess);

    Ant::Scene::World world;
    world.SetTypeRegistry(&typeRegistry);
    const Ant::Scene::ActorHandle actorHandle = world.SpawnActor("Typed");
    const Ant::Scene::ActorHandle otherHandle = world.SpawnActor("Other");
    Ant::Scene::Actor& actor = RequireActor(world, actorHandle);
    Ant::Scene::SceneComponent& component =
        actor.AddComponent<Ant::Scene::SceneComponent>();

    const Ant::Scene::SceneObjectResolveResult actorResult =
        world.GetSceneObjectRegistry().ResolveActor(
            actor.GetSceneObjectId(),
            Ant::Reflection::TypeId::For<Ant::Scene::Actor>());
    REQUIRE(actorResult.IsResolved());
    CHECK(actorResult.m_Actor == &actor);
    CHECK(actorResult.m_TypeValidation ==
        Ant::Scene::SceneObjectTypeValidation::Matched);

    const Ant::Scene::SceneObjectResolveResult componentResult =
        world.GetSceneObjectRegistry().ResolveComponent(
            component.GetSceneObjectId(),
            actorHandle,
            Ant::Reflection::TypeId::For<Ant::Scene::SceneComponent>());
    REQUIRE(componentResult.IsResolved());
    CHECK(componentResult.m_Component == &component);
    CHECK(componentResult.m_TypeValidation ==
        Ant::Scene::SceneObjectTypeValidation::Matched);

    CHECK(world.GetSceneObjectRegistry()
              .ResolveActor(component.GetSceneObjectId())
              .m_Status == Ant::Scene::SceneObjectResolveStatus::KindMismatch);
    CHECK(world.GetSceneObjectRegistry()
              .ResolveComponent(component.GetSceneObjectId(), otherHandle)
              .m_Status == Ant::Scene::SceneObjectResolveStatus::OwnerMismatch);
    CHECK(world.GetSceneObjectRegistry()
              .ResolveComponent(
                  component.GetSceneObjectId(),
                  actorHandle,
                  Ant::Reflection::TypeId::For<Ant::Scene::Actor>())
              .m_Status == Ant::Scene::SceneObjectResolveStatus::ReflectedTypeMismatch);

    Ant::Scene::World untypedWorld;
    const Ant::Scene::ActorHandle untypedHandle = untypedWorld.SpawnActor("Untyped");
    Ant::Scene::Actor& untyped = RequireActor(untypedWorld, untypedHandle);
    const Ant::Scene::SceneObjectResolveResult unavailable =
        untypedWorld.GetSceneObjectRegistry().ResolveActor(
            untyped.GetSceneObjectId(),
            Ant::Reflection::TypeId::For<Ant::Scene::Actor>());
    CHECK(unavailable.m_Status ==
        Ant::Scene::SceneObjectResolveStatus::ReflectedTypeUnavailable);
    CHECK(unavailable.m_TypeValidation ==
        Ant::Scene::SceneObjectTypeValidation::Unavailable);

    const Ant::Scene::SceneObjectId observedComponentId = MakeSceneObjectId(
        "30000000-0000-0000-0000-000000000001");
    bool bComponentUnregisteredBeforeDestruction = false;
    RegistryObservingComponent* observedComponent =
        static_cast<RegistryObservingComponent*>(actor.AddComponentWithId(
            Ant::MakeUnique<RegistryObservingComponent>(
                world,
                observedComponentId,
                bComponentUnregisteredBeforeDestruction),
            observedComponentId));
    REQUIRE(observedComponent != nullptr);
    REQUIRE(actor.RemoveComponent(observedComponent->GetHandle()));
    CHECK(bComponentUnregisteredBeforeDestruction);

    const Ant::Scene::SceneObjectId observedActorId = MakeSceneObjectId(
        "40000000-0000-0000-0000-000000000001");
    bool bActorUnregisteredBeforeDestruction = false;
    const Ant::Scene::ActorHandle observedActorHandle =
        world.SpawnActorWithId<RegistryObservingActor>(
            "Observed",
            observedActorId,
            world,
            observedActorId,
            bActorUnregisteredBeforeDestruction);
    REQUIRE(observedActorHandle.IsValid());
    REQUIRE(world.DestroyActor(observedActorHandle));
    world.ProcessPendingDestroy();
    CHECK(bActorUnregisteredBeforeDestruction);
}

TEST_CASE(
    "Registry snapshots preserve actor and component authored order across slot reuse",
    "[Scene][SceneObjectRegistry][Snapshot]")
{
    const Ant::Scene::SceneObjectId firstActorId = MakeSceneObjectId(
        "50000000-0000-0000-0000-000000000001");
    const Ant::Scene::SceneObjectId secondActorId = MakeSceneObjectId(
        "50000000-0000-0000-0000-000000000002");
    const Ant::Scene::SceneObjectId thirdActorId = MakeSceneObjectId(
        "50000000-0000-0000-0000-000000000003");
    const Ant::Scene::SceneObjectId firstComponentId = MakeSceneObjectId(
        "60000000-0000-0000-0000-000000000001");
    const Ant::Scene::SceneObjectId secondComponentId = MakeSceneObjectId(
        "60000000-0000-0000-0000-000000000002");
    const Ant::Scene::SceneObjectId thirdComponentId = MakeSceneObjectId(
        "60000000-0000-0000-0000-000000000003");

    Ant::Scene::World world;
    const Ant::Scene::ActorHandle firstHandle =
        world.SpawnActorWithId("First", firstActorId);
    const Ant::Scene::ActorHandle secondHandle =
        world.SpawnActorWithId("Second", secondActorId);
    Ant::Scene::Actor& first = RequireActor(world, firstHandle);
    Ant::Scene::Actor& second = RequireActor(world, secondHandle);
    REQUIRE(first.AddComponentWithId(
        Ant::MakeUnique<Ant::Scene::ActorComponent>(),
        firstComponentId) != nullptr);
    Ant::Scene::ActorComponent* removed = first.AddComponentWithId(
        Ant::MakeUnique<Ant::Scene::ActorComponent>(),
        secondComponentId);
    REQUIRE(removed != nullptr);
    REQUIRE(first.RemoveComponent(removed->GetHandle()));
    REQUIRE(second.AddComponentWithId(
        Ant::MakeUnique<Ant::Scene::ActorComponent>(),
        thirdComponentId) != nullptr);

    REQUIRE(world.DestroyActor(firstHandle));
    world.ProcessPendingDestroy();
    const Ant::Scene::ActorHandle thirdHandle =
        world.SpawnActorWithId("Third", thirdActorId);
    REQUIRE(thirdHandle.IsValid());
    CHECK(thirdHandle.m_Index == firstHandle.m_Index);

    CHECK(world.GetSceneObjectRegistry().GetActorAuthoredOrderSnapshot() ==
        std::vector<Ant::Scene::SceneObjectId>{ secondActorId, thirdActorId });
    CHECK(world.GetSceneObjectRegistry().GetComponentAuthoredOrderSnapshot() ==
        std::vector<Ant::Scene::SceneObjectId>{ thirdComponentId });
}

TEST_CASE(
    "Deleted ID reservations block reuse restore identity and release explicitly",
    "[Scene][SceneObjectRegistry][Reservation][Restore]")
{
    const Ant::Scene::SceneObjectId actorId = MakeSceneObjectId(
        "70000000-0000-0000-0000-000000000001");
    Ant::Scene::World world;
    const Ant::Scene::ActorHandle originalHandle =
        world.SpawnActorWithId("Original", actorId);
    REQUIRE(originalHandle.IsValid());
    REQUIRE(world.ReserveSceneObjectId(actorId));
    REQUIRE(world.DestroyActor(originalHandle));
    world.ProcessPendingDestroy();

    CHECK(world.IsSceneObjectIdReserved(actorId));
    CHECK_FALSE(world.SpawnActorWithId("Unrelated", actorId).IsValid());

    const Ant::Scene::ActorHandle restoredHandle =
        world.RestoreActor("Restored", actorId);
    REQUIRE(restoredHandle.IsValid());
    CHECK(restoredHandle.m_Index == originalHandle.m_Index);
    CHECK(restoredHandle.m_Generation != originalHandle.m_Generation);
    CHECK(RequireActor(world, restoredHandle).GetSceneObjectId() == actorId);
    CHECK_FALSE(world.IsSceneObjectIdReserved(actorId));

    REQUIRE(world.ReserveSceneObjectId(actorId));
    REQUIRE(world.DestroyActor(restoredHandle));
    world.ProcessPendingDestroy();
    REQUIRE(world.ReleaseSceneObjectIdReservation(actorId));
    CHECK_FALSE(world.IsSceneObjectIdReserved(actorId));
    CHECK(world.SpawnActorWithId("ReusedAfterRelease", actorId).IsValid());
}

TEST_CASE(
    "Component restoration consumes reservations and advances runtime generation",
    "[Scene][SceneObjectRegistry][Reservation][Restore][ComponentGeneration]")
{
    const Ant::Scene::SceneObjectId componentId = MakeSceneObjectId(
        "80000000-0000-0000-0000-000000000001");
    Ant::Scene::World world;
    const Ant::Scene::ActorHandle actorHandle = world.SpawnActor("Owner");
    Ant::Scene::Actor& actor = RequireActor(world, actorHandle);
    Ant::Scene::ActorComponent* original = actor.AddComponentWithId(
        Ant::MakeUnique<Ant::Scene::ActorComponent>(),
        componentId);
    REQUIRE(original != nullptr);
    const Ant::Scene::ComponentHandle originalHandle = original->GetHandle();
    REQUIRE(world.ReserveSceneObjectId(componentId));
    REQUIRE(actor.RemoveComponent(originalHandle));

    CHECK(actor.AddComponentWithId(
        Ant::MakeUnique<Ant::Scene::ActorComponent>(),
        componentId) == nullptr);
    Ant::Scene::ActorComponent* restored = actor.RestoreComponent(
        Ant::MakeUnique<Ant::Scene::ActorComponent>(),
        componentId);
    REQUIRE(restored != nullptr);
    CHECK(restored->GetSceneObjectId() == componentId);
    CHECK(restored->GetHandle().m_Index == originalHandle.m_Index);
    CHECK(restored->GetHandle().m_Generation != originalHandle.m_Generation);
    CHECK_FALSE(world.IsSceneObjectIdReserved(componentId));
    CHECK(world.ResolveComponent(actorHandle, originalHandle) == nullptr);
    CHECK(world.ResolveComponent(actorHandle, restored->GetHandle()) == restored);
}

TEST_CASE(
    "Component restore reservation cannot be released from its publication callback",
    "[Scene][SceneObjectRegistry][Reservation][Restore][Reentrancy]")
{
    const Ant::Scene::SceneObjectId componentId = MakeSceneObjectId(
        "81000000-0000-0000-0000-000000000001");
    Ant::Scene::World world;
    Ant::Scene::Actor& actor = RequireActor(world, world.SpawnActor("Owner"));
    Ant::Scene::ActorComponent* original = actor.AddComponentWithId(
        Ant::MakeUnique<Ant::Scene::ActorComponent>(),
        componentId);
    REQUIRE(original != nullptr);
    REQUIRE(world.ReserveSceneObjectId(componentId));
    REQUIRE(actor.RemoveComponent(original->GetHandle()));

    bool bReleaseSucceeded = true;
    Ant::Scene::ActorComponent* restored = nullptr;
    REQUIRE_NOTHROW(restored = actor.RestoreComponent(
        Ant::MakeUnique<ReservationReleaseOnRegisterComponent>(
            componentId,
            bReleaseSucceeded),
        componentId));
    REQUIRE(restored != nullptr);
    CHECK_FALSE(bReleaseSucceeded);
    CHECK_FALSE(world.IsSceneObjectIdReserved(componentId));
    CHECK(world.GetSceneObjectRegistry().ResolveComponent(componentId).IsResolved());
}

TEST_CASE(
    "Actor restore protects reservation during callbacks and preserves it on rollback",
    "[Scene][SceneObjectRegistry][Reservation][Restore][Actor][Reentrancy]")
{
    const Ant::Scene::SceneObjectId actorId = MakeSceneObjectId(
        "82000000-0000-0000-0000-000000000001");
    Ant::Scene::World world;
    Ant::Scene::ActorHandle original = world.SpawnActorWithId("Original", actorId);
    REQUIRE(original.IsValid());
    REQUIRE(world.ReserveSceneObjectId(actorId));
    REQUIRE(world.DestroyActor(original));
    world.ProcessPendingDestroy();

    bool bFailedReleaseSucceeded = true;
    CHECK_THROWS(world.RestoreActor<RestoreReservationActor>(
        "FailingRestore",
        actorId,
        actorId,
        bFailedReleaseSucceeded,
        true));
    CHECK_FALSE(bFailedReleaseSucceeded);
    CHECK(world.IsSceneObjectIdReserved(actorId));
    CHECK(world.GetSceneObjectRegistry().ResolveActor(actorId).m_Status ==
        Ant::Scene::SceneObjectResolveStatus::NotFound);

    bool bSuccessfulReleaseSucceeded = true;
    Ant::Scene::ActorHandle restored = world.RestoreActor<RestoreReservationActor>(
        "SuccessfulRestore",
        actorId,
        actorId,
        bSuccessfulReleaseSucceeded,
        false);
    REQUIRE(restored.IsValid());
    CHECK_FALSE(bSuccessfulReleaseSucceeded);
    CHECK_FALSE(world.IsSceneObjectIdReserved(actorId));
    CHECK(world.GetSceneObjectRegistry().ResolveActor(actorId).IsResolved());
}

TEST_CASE(
    "Restore protection survives rollback object destructors",
    "[Scene][SceneObjectRegistry][Reservation][Restore][DestructorReentrancy]")
{
    SECTION("actor destructor")
    {
        const Ant::Scene::SceneObjectId actorId = MakeSceneObjectId(
            "83000000-0000-0000-0000-000000000001");
        Ant::Scene::World world;
        Ant::Scene::ActorHandle original =
            world.SpawnActorWithId("Original", actorId);
        REQUIRE(original.IsValid());
        REQUIRE(world.ReserveSceneObjectId(actorId));
        REQUIRE(world.DestroyActor(original));
        world.ProcessPendingDestroy();

        bool bDestructorReleaseSucceeded = true;
        CHECK_THROWS(world.RestoreActor<DestructorReleaseActor>(
            "Failing",
            actorId,
            world,
            actorId,
            bDestructorReleaseSucceeded));
        CHECK_FALSE(bDestructorReleaseSucceeded);
        CHECK(world.IsSceneObjectIdReserved(actorId));
    }

    SECTION("component destructor")
    {
        const Ant::Scene::SceneObjectId componentId = MakeSceneObjectId(
            "83000000-0000-0000-0000-000000000002");
        Ant::Scene::World world;
        Ant::Scene::Actor& actor = RequireActor(world, world.SpawnActor("Owner"));
        Ant::Scene::ActorComponent* reserved = actor.AddComponentWithId(
            Ant::MakeUnique<Ant::Scene::ActorComponent>(),
            componentId);
        REQUIRE(reserved != nullptr);
        REQUIRE(world.ReserveSceneObjectId(componentId));
        REQUIRE(actor.RemoveComponent(reserved->GetHandle()));

        bool bDestructorReleaseSucceeded = true;
        bool bRestoreSucceeded = true;
        RestoreSceneComponentOnUnregister& root =
            actor.AddComponent<RestoreSceneComponentOnUnregister>(
                componentId,
                bDestructorReleaseSucceeded,
                bRestoreSucceeded);
        REQUIRE(actor.RemoveComponent(root.GetHandle()));
        CHECK_FALSE(bRestoreSucceeded);
        CHECK_FALSE(bDestructorReleaseSucceeded);
        CHECK(world.IsSceneObjectIdReserved(componentId));
        CHECK(actor.GetComponentCount() == 0);
    }
}

TEST_CASE(
    "Reservations retain object kind and cannot be consumed by the other restore path",
    "[Scene][SceneObjectRegistry][Reservation][Kind]")
{
    const Ant::Scene::SceneObjectId actorId = MakeSceneObjectId(
        "90000000-0000-0000-0000-000000000001");
    const Ant::Scene::SceneObjectId componentId = MakeSceneObjectId(
        "90000000-0000-0000-0000-000000000002");
    Ant::Scene::World world;
    const Ant::Scene::ActorHandle actorHandle =
        world.SpawnActorWithId("ReservedActor", actorId);
    const Ant::Scene::ActorHandle ownerHandle = world.SpawnActor("Owner");
    Ant::Scene::Actor& owner = RequireActor(world, ownerHandle);
    Ant::Scene::ActorComponent* component = owner.AddComponentWithId(
        Ant::MakeUnique<Ant::Scene::ActorComponent>(),
        componentId);
    REQUIRE(actorHandle.IsValid());
    REQUIRE(component != nullptr);

    REQUIRE(world.ReserveSceneObjectId(actorId));
    REQUIRE(world.DestroyActor(actorHandle));
    world.ProcessPendingDestroy();
    CHECK(owner.RestoreComponent(
        Ant::MakeUnique<Ant::Scene::ActorComponent>(),
        actorId) == nullptr);
    CHECK(world.IsSceneObjectIdReserved(actorId));
    CHECK(world.RestoreActor("RestoredActor", actorId).IsValid());

    REQUIRE(world.ReserveSceneObjectId(componentId));
    REQUIRE(owner.RemoveComponent(component->GetHandle()));
    CHECK_FALSE(world.RestoreActor("WrongKind", componentId).IsValid());
    CHECK(world.IsSceneObjectIdReserved(componentId));
    CHECK(owner.RestoreComponent(
        Ant::MakeUnique<Ant::Scene::ActorComponent>(),
        componentId) != nullptr);
}

TEST_CASE(
    "Removing the current root requires a valid same actor replacement",
    "[Scene][SceneObjectRegistry][ComponentGeneration][RootPolicy]")
{
    Ant::Scene::World world;
    const Ant::Scene::ActorHandle ownerHandle = world.SpawnActor("Owner");
    const Ant::Scene::ActorHandle otherHandle = world.SpawnActor("Other");
    Ant::Scene::Actor& owner = RequireActor(world, ownerHandle);
    Ant::Scene::Actor& other = RequireActor(world, otherHandle);
    Ant::Scene::SceneComponent& root =
        owner.AddComponent<Ant::Scene::SceneComponent>();
    Ant::Scene::SceneComponent& replacement =
        owner.AddComponent<Ant::Scene::SceneComponent>();
    Ant::Scene::SceneComponent& foreign =
        other.AddComponent<Ant::Scene::SceneComponent>();
    const Ant::Scene::ComponentHandle rootHandle = root.GetHandle();

    REQUIRE(owner.GetRootComponent() == &root);
    CHECK_FALSE(owner.RemoveComponent(rootHandle));
    CHECK_FALSE(owner.RemoveComponent(rootHandle, &foreign));
    CHECK(owner.ResolveComponent(rootHandle) == &root);
    CHECK(owner.GetRootComponent() == &root);

    REQUIRE(owner.RemoveComponent(rootHandle, &replacement));
    CHECK(owner.ResolveComponent(rootHandle) == nullptr);
    CHECK(owner.GetRootComponent() == &replacement);
}

TEST_CASE(
    "Reservation operations reject invalid state and never make a live ID reusable",
    "[Scene][SceneObjectRegistry][Reservation][Safety]")
{
    const Ant::Scene::SceneObjectId liveId = MakeSceneObjectId(
        "a0000000-0000-0000-0000-000000000001");
    Ant::Scene::World world;
    REQUIRE(world.SpawnActorWithId("Live", liveId).IsValid());

    CHECK_FALSE(world.ReserveSceneObjectId(Ant::Scene::SceneObjectId{}));
    CHECK_FALSE(world.ReleaseSceneObjectIdReservation(
        Ant::Scene::SceneObjectId{}));
    CHECK_FALSE(world.ReleaseSceneObjectIdReservation(liveId));

    REQUIRE(world.ReserveSceneObjectId(liveId));
    CHECK_FALSE(world.ReserveSceneObjectId(liveId));
    REQUIRE(world.ReleaseSceneObjectIdReservation(liveId));
    CHECK_FALSE(world.ReleaseSceneObjectIdReservation(liveId));
    CHECK_FALSE(world.SpawnActorWithId("StillDuplicate", liveId).IsValid());
    CHECK(world.GetActorCount() == 1);
}

TEST_CASE(
    "World replacement atomically transfers remapped registry contents and retires old entries",
    "[Scene][SceneObjectRegistry][ReplaceContents]")
{
    const Ant::Scene::SceneObjectId oldActorId = MakeSceneObjectId(
        "b0000000-0000-0000-0000-000000000001");
    const Ant::Scene::SceneObjectId oldComponentId = MakeSceneObjectId(
        "b0000000-0000-0000-0000-000000000002");
    const Ant::Scene::SceneObjectId stagedActorId = MakeSceneObjectId(
        "c0000000-0000-0000-0000-000000000001");
    const Ant::Scene::SceneObjectId stagedComponentId = MakeSceneObjectId(
        "c0000000-0000-0000-0000-000000000002");

    Ant::Scene::World destination;
    bool bOldActorUnregisteredBeforeDestruction = false;
    bool bOldComponentUnregisteredBeforeDestruction = false;
    const Ant::Scene::ActorHandle oldHandle =
        destination.SpawnActorWithId<RegistryObservingActor>(
            "Old",
            oldActorId,
            destination,
            oldActorId,
            bOldActorUnregisteredBeforeDestruction);
    Ant::Scene::Actor& oldActor = RequireActor(destination, oldHandle);
    REQUIRE(oldActor.AddComponentWithId(
        Ant::MakeUnique<RegistryObservingComponent>(
            destination,
            oldComponentId,
            bOldComponentUnregisteredBeforeDestruction),
        oldComponentId) != nullptr);

    Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
    const Ant::Scene::ActorHandle stagedHandle =
        staging.SpawnActorWithId("Staged", stagedActorId);
    Ant::Scene::Actor& stagedActor = RequireActor(staging, stagedHandle);
    Ant::Scene::ActorComponent* stagedComponent = stagedActor.AddComponentWithId(
        Ant::MakeUnique<Ant::Scene::ActorComponent>(),
        stagedComponentId);
    REQUIRE(stagedComponent != nullptr);
    const Ant::Scene::ComponentHandle stagedComponentHandle =
        stagedComponent->GetHandle();

    const Ant::Scene::WorldReplacementResult result =
        destination.ReplaceContents(std::move(staging));
    REQUIRE(result.m_bPublished);
    REQUIRE(result.m_HandleRemaps.size() == 1);
    const Ant::Scene::ActorHandle publishedHandle =
        result.m_HandleRemaps.front().m_PublishedHandle;
    CHECK(result.m_HandleRemaps.front().m_StagingHandle == stagedHandle);

    const Ant::Scene::SceneObjectResolveResult publishedActor =
        destination.GetSceneObjectRegistry().ResolveActor(stagedActorId);
    REQUIRE(publishedActor.IsResolved());
    CHECK(publishedActor.m_Actor->GetHandle() == publishedHandle);
    const Ant::Scene::SceneObjectResolveResult publishedComponent =
        destination.GetSceneObjectRegistry().ResolveComponent(
            stagedComponentId,
            publishedHandle);
    REQUIRE(publishedComponent.IsResolved());
    CHECK(publishedComponent.m_Component->GetHandle() == stagedComponentHandle);
    CHECK(destination.GetSceneObjectRegistry().ResolveActor(oldActorId).m_Status ==
        Ant::Scene::SceneObjectResolveStatus::NotFound);
    CHECK(destination.GetSceneObjectRegistry()
              .ResolveComponent(oldComponentId)
              .m_Status == Ant::Scene::SceneObjectResolveStatus::NotFound);
    CHECK(bOldActorUnregisteredBeforeDestruction);
    CHECK(bOldComponentUnregisteredBeforeDestruction);
    CHECK(destination.GetSceneObjectRegistry().GetActorAuthoredOrderSnapshot() ==
        std::vector<Ant::Scene::SceneObjectId>{ stagedActorId });
    CHECK(destination.GetSceneObjectRegistry().GetComponentAuthoredOrderSnapshot() ==
        std::vector<Ant::Scene::SceneObjectId>{ stagedComponentId });

    CHECK(staging.GetSceneObjectRegistry().ResolveActor(stagedActorId).m_Status ==
        Ant::Scene::SceneObjectResolveStatus::NotFound);
    CHECK(staging.GetSceneObjectRegistry()
              .ResolveComponent(stagedComponentId)
              .m_Status == Ant::Scene::SceneObjectResolveStatus::NotFound);
}

TEST_CASE("Bulk world replacement rekeys actor and component rows across empty slots",
          "[Scene][SceneObjectRegistry][ReplaceContents][M27]")
{
    using namespace Ant::Scene;
    World staging(WorldLifecycleMode::Deferred);
    struct Row { ActorHandle handle; SceneObjectId actor, first, second; };
    std::vector<Row> rows;
    for (int i = 0; i < 7; ++i)
    {
        const auto handle = staging.SpawnActor("Staged");
        auto& actor = RequireActor(staging, handle);
        const auto first = actor.AddComponent<ActorComponent>().GetSceneObjectId();
        const auto second = actor.AddComponent<ActorComponent>().GetSceneObjectId();
        rows.push_back({handle, actor.GetSceneObjectId(), first, second});
    }
    REQUIRE(staging.DestroyActor(rows[1].handle));
    REQUIRE(staging.DestroyActor(rows[3].handle));
    staging.ProcessPendingDestroy();
    const auto order = staging.GetSceneObjectRegistry().GetComponentAuthoredOrderSnapshot();
    World destination;
    REQUIRE(destination.ReplaceContents(std::move(staging)).m_bPublished);
    const auto& registry = destination.GetSceneObjectRegistry();
    CHECK(registry.GetComponentAuthoredOrderSnapshot() == order);
    for (std::size_t i = 0; i < rows.size(); ++i)
    {
        const auto& row = rows[i];
        const auto actor = registry.ResolveActor(row.actor);
        if (i == 1 || i == 3)
        {
            CHECK_FALSE(actor.IsResolved());
            CHECK_FALSE(registry.ResolveComponent(row.first).IsResolved());
            continue;
        }
        REQUIRE(actor.IsResolved());
        const auto published = actor.m_Actor->GetHandle();
        CHECK(published.m_Index == row.handle.m_Index);
        CHECK(published != row.handle);
        CHECK(registry.ResolveComponent(row.first, published).IsResolved());
        CHECK(registry.ResolveComponent(row.second, published).IsResolved());
        CHECK_FALSE(registry.ResolveComponent(row.second, row.handle).IsResolved());
    }
}
