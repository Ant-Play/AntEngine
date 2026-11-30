#include "Actor.h"
#include "ActorComponent.h"
#include "PreparedWorldReplacement.h"
#include "TestSupport/PreparedWorldReplacementTestAccess.h"
#include "World.h"

#include <catch_amalgamated.hpp>

#include <cstddef>
#include <cstdint>
#include <utility>

namespace
{
    struct GenerationCollisionState final
    {
        Ant::Scene::World* m_Destination = nullptr;
        std::uint32_t m_LiveSlotGeneration = 0;
        std::uint32_t m_FreeSlotGeneration = 0;
        std::size_t m_CallbackCount = 0;
    };

    class GenerationCollisionComponent final
        : public Ant::Scene::ActorComponent
    {
    public:
        explicit GenerationCollisionComponent(
            GenerationCollisionState& state) noexcept
            : m_State(state)
        {
        }

    protected:
        void OnUnregister() override
        {
            ++m_State.m_CallbackCount;
            Ant::Scene::PreparedWorldReplacementTestAccess::
                SetLiveActorSlotGeneration(
                    *m_State.m_Destination,
                    0,
                    m_State.m_LiveSlotGeneration);
            Ant::Scene::PreparedWorldReplacementTestAccess::
                SetActorSlotGeneration(
                    *m_State.m_Destination,
                    1,
                    m_State.m_FreeSlotGeneration);
        }

    private:
        GenerationCollisionState& m_State;
    };
}

TEST_CASE(
    "Prepared World replacement reconciles live and free actor generation collisions in place",
    "[Scene][Authoring][PreparedReplacement][Commit][Collision]")
{
    using Ant::Scene::ActorHandle;
    using Ant::Scene::PreparedWorldReplacementTestAccess;
    using Ant::Scene::WorldReplacementCommitStatus;

    GenerationCollisionState collision;
    Ant::Scene::World destination;
    collision.m_Destination = &destination;

    const ActorHandle oldHandle = destination.SpawnActor("Old");
    REQUIRE(oldHandle == ActorHandle(0, 1));
    Ant::Scene::Actor* const oldActor = destination.ResolveActor(oldHandle);
    REQUIRE(oldActor != nullptr);
    oldActor->AddComponent<GenerationCollisionComponent>(collision);

    const ActorHandle oldScratchHandle =
        destination.SpawnActor("Old scratch");
    REQUIRE(oldScratchHandle.m_Index == 1);
    REQUIRE(destination.DestroyActor(oldScratchHandle));
    destination.ProcessPendingDestroy();
    REQUIRE(destination.GetActorCount() == 1);
    REQUIRE(PreparedWorldReplacementTestAccess::GetActorSlotCount(destination)
        == 2);

    Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
    const ActorHandle stagingHandle = staging.SpawnActor("Candidate");
    REQUIRE(stagingHandle == ActorHandle(0, 1));
    Ant::Scene::Actor* const candidate = staging.ResolveActor(stagingHandle);
    REQUIRE(candidate != nullptr);
    Ant::Scene::ActorComponent& candidateComponent =
        candidate->AddComponent<Ant::Scene::ActorComponent>();
    const Ant::Scene::SceneObjectId candidateId =
        candidate->GetSceneObjectId();
    const Ant::Scene::SceneObjectId candidateComponentId =
        candidateComponent.GetSceneObjectId();

    const ActorHandle stagingScratchHandle =
        staging.SpawnActor("Candidate scratch");
    REQUIRE(stagingScratchHandle.m_Index == 1);
    REQUIRE(staging.DestroyActor(stagingScratchHandle));
    staging.ProcessPendingDestroy();
    REQUIRE(staging.GetActorCount() == 1);

    auto preparation = destination.PrepareReplacement(std::move(staging));
    REQUIRE(preparation.HasValue());
    REQUIRE(staging.GetActorCount() == 0);
    REQUIRE(candidate->GetWorld() != nullptr);
    REQUIRE(candidate->GetWorld() != &staging);
    REQUIRE(candidate->GetWorld() != &destination);
    Ant::Scene::World& privateOwner = *candidate->GetWorld();
    const ActorHandle preparedHandle = candidate->GetHandle();
    REQUIRE(preparedHandle.m_Index == 0);
    REQUIRE(preparedHandle != stagingHandle);
    REQUIRE(PreparedWorldReplacementTestAccess::GetActorSlotCount(privateOwner)
        == 2);

    collision.m_LiveSlotGeneration =
        PreparedWorldReplacementTestAccess::GetActorSlotGeneration(
            privateOwner,
            0);
    collision.m_FreeSlotGeneration =
        PreparedWorldReplacementTestAccess::GetActorSlotGeneration(
            privateOwner,
            1);
    const ActorHandle collidingFreeHandle(
        1,
        collision.m_FreeSlotGeneration);

    auto preflight = destination.PreflightPreparedReplacement(
        std::move(preparation.GetValue()));
    REQUIRE(preflight.HasValue());
    Ant::Scene::WorldReplacementCommitPermit permit(
        std::move(preflight.GetValue()));
    REQUIRE(permit.IsArmed());

    const Ant::Scene::WorldReplacementResult result =
        destination.CommitPreparedReplacement(
            std::move(permit),
            Ant::Scene::WorldReplacementPublicationHook::NoOp());

    REQUIRE(result.m_Status == WorldReplacementCommitStatus::Published);
    REQUIRE(result.m_bPublished);
    CHECK(collision.m_CallbackCount == 1);
    REQUIRE(result.m_HandleRemaps.size() == 1);
    CHECK(result.m_HandleRemaps.front().m_StagingHandle == stagingHandle);
    const ActorHandle publishedHandle =
        result.m_HandleRemaps.front().m_PublishedHandle;
    REQUIRE(publishedHandle.IsValid());
    CHECK(publishedHandle != stagingHandle);
    CHECK(publishedHandle != preparedHandle);
    CHECK(publishedHandle.m_Generation
        != collision.m_LiveSlotGeneration);
    CHECK(candidate->GetWorld() == &destination);
    CHECK(candidate->GetHandle() == publishedHandle);
    CHECK(destination.ResolveActor(oldHandle) == nullptr);
    CHECK(destination.ResolveActor(stagingHandle) == nullptr);
    CHECK(destination.ResolveActor(preparedHandle) == nullptr);
    CHECK(destination.ResolveActor(publishedHandle) == candidate);

    const Ant::Scene::SceneObjectResolveResult actorResolution =
        destination.GetSceneObjectRegistry().ResolveActor(candidateId);
    const Ant::Scene::SceneObjectResolveResult componentResolution =
        destination.GetSceneObjectRegistry().ResolveComponent(
            candidateComponentId,
            publishedHandle);
    REQUIRE(actorResolution.IsResolved());
    REQUIRE(componentResolution.IsResolved());
    CHECK(actorResolution.m_Actor == candidate);
    CHECK(componentResolution.m_Actor == candidate);
    CHECK(componentResolution.m_Component == &candidateComponent);
    CHECK(actorResolution.m_Actor->GetHandle() == publishedHandle);
    CHECK(componentResolution.m_Actor->GetHandle() == publishedHandle);
    CHECK(componentResolution.m_Component->GetOwner()->GetHandle()
        == publishedHandle);

    CHECK(destination.ResolveActor(collidingFreeHandle) == nullptr);
    const ActorHandle reusedFreeHandle =
        destination.SpawnActor("Reused candidate free slot");
    REQUIRE(reusedFreeHandle.m_Index == 1);
    CHECK(reusedFreeHandle.m_Generation
        != collision.m_FreeSlotGeneration);
    CHECK(destination.ResolveActor(collidingFreeHandle) == nullptr);
    CHECK(destination.ResolveActor(reusedFreeHandle) != nullptr);
}
