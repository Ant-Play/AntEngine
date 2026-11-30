#include "Actor.h"
#include "ActorTypeCatalog.h"
#include "PreparedWorldReplacement.h"
#include "SceneComponent.h"
#include "SceneReflection.h"
#include "TypeInfo.h"
#include "TypeRegistry.h"
#include "World.h"

#include <catch_amalgamated.hpp>

#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace
{
    struct LifecycleCounts final
    {
        int m_ActorBeginPlay = 0;
        int m_ActorEndPlay = 0;
        int m_ActorDestruction = 0;
        int m_ComponentRegister = 0;
        int m_ComponentUnregister = 0;
        int m_ComponentBeginPlay = 0;
        int m_ComponentEndPlay = 0;
        int m_ComponentDestruction = 0;
    };

    class CountingActor final : public Ant::Scene::Actor
    {
    public:
        CountingActor(std::string name, LifecycleCounts& counts)
            : Actor(std::move(name))
            , m_Counts(counts)
        {
        }

        ~CountingActor() noexcept override
        {
            ++m_Counts.m_ActorDestruction;
        }

    protected:
        void OnBeginPlay() override
        {
            ++m_Counts.m_ActorBeginPlay;
        }

        void OnEndPlay() override
        {
            ++m_Counts.m_ActorEndPlay;
        }

    private:
        LifecycleCounts& m_Counts;
    };

    class CountingComponent final : public Ant::Scene::ActorComponent
    {
    public:
        explicit CountingComponent(LifecycleCounts& counts) noexcept
            : m_Counts(counts)
        {
        }

        ~CountingComponent() noexcept override
        {
            ++m_Counts.m_ComponentDestruction;
        }

    protected:
        void OnRegister() override
        {
            ++m_Counts.m_ComponentRegister;
        }

        void OnUnregister() override
        {
            ++m_Counts.m_ComponentUnregister;
        }

        void OnOwnerBeginPlay() override
        {
            ++m_Counts.m_ComponentBeginPlay;
        }

        void OnOwnerEndPlay() override
        {
            ++m_Counts.m_ComponentEndPlay;
        }

    private:
        LifecycleCounts& m_Counts;
    };

    class CountingSceneComponent final : public Ant::Scene::SceneComponent
    {
    public:
        explicit CountingSceneComponent(LifecycleCounts& counts) noexcept
            : m_Counts(counts)
        {
        }

        ~CountingSceneComponent() noexcept override
        {
            ++m_Counts.m_ComponentDestruction;
        }

    protected:
        void OnRegister() override
        {
            ++m_Counts.m_ComponentRegister;
        }

        void OnUnregister() override
        {
            ++m_Counts.m_ComponentUnregister;
        }

        void OnOwnerBeginPlay() override
        {
            ++m_Counts.m_ComponentBeginPlay;
        }

        void OnOwnerEndPlay() override
        {
            ++m_Counts.m_ComponentEndPlay;
        }

    private:
        LifecycleCounts& m_Counts;
    };

    thread_local LifecycleCounts* g_CatalogActorLifecycle = nullptr;

    class FullGraphCatalogActor final : public Ant::Scene::Actor
    {
    public:
        explicit FullGraphCatalogActor(std::string name)
            : Actor(std::move(name))
            , m_Counts(g_CatalogActorLifecycle)
        {
        }

        ~FullGraphCatalogActor() noexcept override
        {
            if (m_Counts != nullptr)
            {
                ++m_Counts->m_ActorDestruction;
            }
        }

    protected:
        void OnBeginPlay() override
        {
            if (m_Counts != nullptr)
            {
                ++m_Counts->m_ActorBeginPlay;
            }
        }

        void OnEndPlay() override
        {
            if (m_Counts != nullptr)
            {
                ++m_Counts->m_ActorEndPlay;
            }
        }

    private:
        LifecycleCounts* m_Counts = nullptr;
    };

    Ant::UniquePtr<Ant::Scene::Actor> MakeFullGraphCatalogActor(
        std::string name)
    {
        return Ant::MakeUnique<FullGraphCatalogActor>(std::move(name));
    }

    Ant::Reflection::TypeInfo MakeFullGraphCatalogActorType()
    {
        Ant::Reflection::TypeInfo type(
            Ant::Reflection::TypeId::For<FullGraphCatalogActor>(),
            "FullGraphCatalogActor",
            "Test",
            sizeof(FullGraphCatalogActor));
        type.SetBaseType(
            Ant::Reflection::TypeId::For<Ant::Scene::Actor>(),
            "Actor");
        type.SetConstructible(true);
        return type;
    }

    const Ant::Scene::WorldActorHandleRemap* FindRemap(
        const Ant::Scene::WorldReplacementResult& result,
        Ant::Scene::ActorHandle stagingHandle)
    {
        const auto found = std::find_if(
            result.m_HandleRemaps.begin(),
            result.m_HandleRemaps.end(),
            [stagingHandle](const Ant::Scene::WorldActorHandleRemap& remap)
            {
                return remap.m_StagingHandle == stagingHandle;
            });
        return found != result.m_HandleRemaps.end() ? &*found : nullptr;
    }

    struct RegistryPublicationProbe final
    {
        const Ant::Scene::World* m_World = nullptr;
        Ant::Scene::SceneObjectId m_OldActorId;
        Ant::Scene::SceneObjectId m_NewActorId;
        int m_InvokeCount = 0;
        bool m_bSawOldRegistry = false;
        bool m_bSawNewRegistry = false;
    };

    void ObserveRegistryBeforeAtomicSwitch(void* context) noexcept
    {
        auto& probe = *static_cast<RegistryPublicationProbe*>(context);
        ++probe.m_InvokeCount;
        probe.m_bSawOldRegistry = probe.m_World != nullptr
            && probe.m_World->GetSceneObjectRegistry()
                .ResolveActor(probe.m_OldActorId).IsResolved();
        probe.m_bSawNewRegistry = probe.m_World != nullptr
            && probe.m_World->GetSceneObjectRegistry()
                .ResolveActor(probe.m_NewActorId).IsResolved();
    }
}

TEST_CASE(
    "Prepared replacement publishes the complete authored graph atomically",
    "[Scene][Authoring][PreparedReplacement][Commit][FullGraph]")
{
    using Ant::Scene::Actor;
    using Ant::Scene::ActorHandle;
    using Ant::Scene::SceneObjectId;
    using Ant::Scene::SceneObjectResolveStatus;
    using Ant::Scene::SceneObjectTypeValidation;
    using Ant::Scene::World;
    using Ant::Scene::WorldLifecycleMode;
    using Ant::Scene::WorldReplacementCommitStatus;

    LifecycleCounts oldLifecycle;
    LifecycleCounts baseRootLifecycle;
    LifecycleCounts baseFirstChildLifecycle;
    LifecycleCounts baseSecondChildLifecycle;
    LifecycleCounts baseGrandchildLifecycle;
    LifecycleCounts derivedLifecycle;
    LifecycleCounts derivedComponentLifecycle;
    LifecycleCounts pendingLifecycle;

    Ant::Reflection::TypeRegistry typeRegistry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(typeRegistry).m_bSuccess);
    REQUIRE(typeRegistry.RegisterType(
        MakeFullGraphCatalogActorType()).m_bSuccess);
    REQUIRE(typeRegistry.Freeze().m_bSuccess);

    Ant::Scene::ActorTypeCatalog actorCatalog;
    REQUIRE(actorCatalog.RegisterType<FullGraphCatalogActor>(
        "FullGraphCatalogActor",
        &MakeFullGraphCatalogActor).m_bSuccess);
    REQUIRE(actorCatalog.Freeze(typeRegistry).m_bSuccess);

    World destination;
    destination.SetTypeRegistry(&typeRegistry);
    REQUIRE(destination.SetActorTypeCatalog(&actorCatalog));
    World* const destinationAddress = &destination;

    g_CatalogActorLifecycle = &oldLifecycle;
    const ActorHandle oldActorHandle = destination.SpawnActorByType(
        "FullGraphCatalogActor",
        "Retired actor");
    g_CatalogActorLifecycle = nullptr;
    REQUIRE(oldActorHandle.IsValid());
    Actor* const oldActor = destination.ResolveActor(oldActorHandle);
    REQUIRE(oldActor != nullptr);
    const SceneObjectId oldActorId = oldActor->GetSceneObjectId();
    auto& oldComponent = oldActor->AddComponent<CountingComponent>(
        oldLifecycle);
    const Ant::Scene::ComponentHandle oldComponentHandle =
        oldComponent.GetHandle();
    destination.BeginPlay();
    REQUIRE(oldLifecycle.m_ActorBeginPlay == 1);
    REQUIRE(oldLifecycle.m_ComponentRegister == 1);
    REQUIRE(oldLifecycle.m_ComponentBeginPlay == 1);

    World staging(WorldLifecycleMode::Deferred);
    staging.SetTypeRegistry(&typeRegistry);
    REQUIRE(staging.SetActorTypeCatalog(&actorCatalog));

    const ActorHandle retiredActorHandle = staging.SpawnActor("Retired slot");
    REQUIRE(retiredActorHandle.IsValid());
    Actor* const retiredActor = staging.ResolveActor(retiredActorHandle);
    REQUIRE(retiredActor != nullptr);
    const SceneObjectId retiredActorId = retiredActor->GetSceneObjectId();
    REQUIRE(staging.ReserveSceneObjectId(retiredActorId));

    const ActorHandle baseStagingHandle = staging.SpawnActor("Base graph");
    Actor* const baseActor = staging.ResolveActor(baseStagingHandle);
    REQUIRE(baseActor != nullptr);
    const SceneObjectId baseActorId = baseActor->GetSceneObjectId();

    auto& retiredComponent =
        baseActor->AddComponent<Ant::Scene::ActorComponent>();
    const Ant::Scene::ComponentHandle retiredComponentHandle =
        retiredComponent.GetHandle();
    const SceneObjectId retiredComponentId =
        retiredComponent.GetSceneObjectId();
    REQUIRE(staging.ReserveSceneObjectId(retiredComponentId));

    auto& baseRoot = baseActor->AddComponent<CountingSceneComponent>(
        baseRootLifecycle);
    const Ant::Scene::ComponentHandle baseRootHandle = baseRoot.GetHandle();
    const SceneObjectId baseRootId = baseRoot.GetSceneObjectId();
    REQUIRE(baseActor->RemoveComponent(retiredComponentHandle));
    auto& baseFirstChild =
        baseActor->AddComponent<CountingSceneComponent>(
            baseFirstChildLifecycle);
    const Ant::Scene::ComponentHandle baseFirstChildHandle =
        baseFirstChild.GetHandle();
    const SceneObjectId baseFirstChildId =
        baseFirstChild.GetSceneObjectId();
    REQUIRE(baseFirstChildHandle.m_Index == retiredComponentHandle.m_Index);
    REQUIRE(baseFirstChildHandle.m_Generation
        != retiredComponentHandle.m_Generation);

    auto& baseSecondChild =
        baseActor->AddComponent<CountingSceneComponent>(
            baseSecondChildLifecycle);
    const Ant::Scene::ComponentHandle baseSecondChildHandle =
        baseSecondChild.GetHandle();
    const SceneObjectId baseSecondChildId =
        baseSecondChild.GetSceneObjectId();
    auto& baseGrandchild =
        baseActor->AddComponent<CountingSceneComponent>(
            baseGrandchildLifecycle);
    const Ant::Scene::ComponentHandle baseGrandchildHandle =
        baseGrandchild.GetHandle();
    const SceneObjectId baseGrandchildId =
        baseGrandchild.GetSceneObjectId();

    baseFirstChild.AttachTo(baseRoot);
    baseSecondChild.AttachTo(baseRoot);
    baseGrandchild.AttachTo(baseSecondChild);
    baseFirstChild.DetachFromParent();
    baseFirstChild.AttachTo(baseRoot);

    REQUIRE(baseRootHandle.m_Index > baseFirstChildHandle.m_Index);
    REQUIRE(baseRoot.GetAttachChildCount() == 2);
    REQUIRE(baseRoot.GetAttachChild(0) == &baseSecondChild);
    REQUIRE(baseRoot.GetAttachChild(1) == &baseFirstChild);

    g_CatalogActorLifecycle = &derivedLifecycle;
    const ActorHandle derivedStagingHandle = staging.SpawnActorByType(
        "FullGraphCatalogActor",
        "Catalog derived graph");
    g_CatalogActorLifecycle = nullptr;
    REQUIRE(derivedStagingHandle.IsValid());
    Actor* const derivedActor = staging.ResolveActor(derivedStagingHandle);
    REQUIRE(dynamic_cast<FullGraphCatalogActor*>(derivedActor) != nullptr);
    const SceneObjectId derivedActorId = derivedActor->GetSceneObjectId();
    auto& derivedComponent = derivedActor->AddComponent<CountingComponent>(
        derivedComponentLifecycle);
    const Ant::Scene::ComponentHandle derivedComponentHandle =
        derivedComponent.GetHandle();
    const SceneObjectId derivedComponentId =
        derivedComponent.GetSceneObjectId();

    REQUIRE(staging.DestroyActor(retiredActorHandle));
    staging.ProcessPendingDestroy();
    const ActorHandle recycledStagingHandle = staging.SpawnActor(
        "Recycled actor slot");
    REQUIRE(recycledStagingHandle.IsValid());
    REQUIRE(recycledStagingHandle.m_Index == retiredActorHandle.m_Index);
    REQUIRE(recycledStagingHandle.m_Generation
        != retiredActorHandle.m_Generation);
    Actor* const recycledActor = staging.ResolveActor(recycledStagingHandle);
    REQUIRE(recycledActor != nullptr);
    const SceneObjectId recycledActorId = recycledActor->GetSceneObjectId();

    g_CatalogActorLifecycle = &pendingLifecycle;
    const ActorHandle pendingStagingHandle = staging.SpawnActorByType(
        "FullGraphCatalogActor",
        "Prepared pending kill");
    g_CatalogActorLifecycle = nullptr;
    Actor* const pendingActor = staging.ResolveActor(pendingStagingHandle);
    REQUIRE(dynamic_cast<FullGraphCatalogActor*>(pendingActor) != nullptr);
    const SceneObjectId pendingActorId = pendingActor->GetSceneObjectId();
    auto& pendingComponent = pendingActor->AddComponent<CountingComponent>(
        pendingLifecycle);
    const Ant::Scene::ComponentHandle pendingComponentHandle =
        pendingComponent.GetHandle();
    const SceneObjectId pendingComponentId =
        pendingComponent.GetSceneObjectId();
    REQUIRE(staging.DestroyActor(pendingStagingHandle));
    REQUIRE(pendingActor->IsPendingKill());

    const std::vector<SceneObjectId> expectedPreparedActorOrder{
        baseActorId,
        derivedActorId,
        recycledActorId,
        pendingActorId,
    };
    const std::vector<SceneObjectId> expectedPublishedActorOrder{
        baseActorId,
        derivedActorId,
        recycledActorId,
    };
    const std::vector<SceneObjectId> expectedPublishedComponentOrder{
        baseRootId,
        baseFirstChildId,
        baseSecondChildId,
        baseGrandchildId,
        derivedComponentId,
    };
    REQUIRE(staging.GetSceneObjectRegistry().GetActorAuthoredOrderSnapshot()
        == expectedPreparedActorOrder);
    REQUIRE(baseStagingHandle.m_Index == 1);
    REQUIRE(derivedStagingHandle.m_Index == 2);
    REQUIRE(recycledStagingHandle.m_Index == 0);

    const std::vector<ActorHandle> allStagingActorHandles{
        baseStagingHandle,
        derivedStagingHandle,
        recycledStagingHandle,
        pendingStagingHandle,
    };

    auto preparation = destination.PrepareReplacement(std::move(staging));
    REQUIRE(preparation.HasValue());
    auto preflight = destination.PreflightPreparedReplacement(
        std::move(preparation.GetValue()));
    REQUIRE(preflight.HasValue());
    Ant::Scene::WorldReplacementCommitPermit permit(
        std::move(preflight.GetValue()));
    REQUIRE(permit.IsArmed());
    const std::uint64_t acceptedRevision = destination.GetMutationRevision();

    RegistryPublicationProbe publicationProbe{
        .m_World = &destination,
        .m_OldActorId = oldActorId,
        .m_NewActorId = baseActorId,
    };
    const Ant::Scene::WorldReplacementPublicationHook publicationHook{
        .m_Context = &publicationProbe,
        .m_Invoke = &ObserveRegistryBeforeAtomicSwitch,
    };

    const Ant::Scene::WorldReplacementResult result =
        destination.CommitPreparedReplacement(
            std::move(permit),
            publicationHook);

    REQUIRE(result.m_Status == WorldReplacementCommitStatus::Published);
    REQUIRE(result.m_bPublished);
    CHECK_FALSE(permit.IsArmed());
    CHECK(&destination == destinationAddress);
    CHECK(result.m_PublishedMutationRevision
        == destination.GetMutationRevision());
    CHECK(result.m_PublishedMutationRevision == acceptedRevision + 1);
    CHECK_FALSE(result.m_bAuthoredMutationDuringActivation);
    CHECK(result.m_LifecycleDiagnostics.GetWarnings().empty());
    CHECK(result.m_LifecycleDiagnostics.GetDroppedWarningCount() == 0);

    REQUIRE(publicationProbe.m_InvokeCount == 1);
    CHECK(publicationProbe.m_bSawOldRegistry);
    CHECK_FALSE(publicationProbe.m_bSawNewRegistry);
    CHECK_FALSE(destination.GetSceneObjectRegistry()
        .ResolveActor(oldActorId).IsResolved());
    CHECK(destination.GetSceneObjectRegistry()
        .ResolveActor(baseActorId).IsResolved());

    REQUIRE(result.m_HandleRemaps.size()
        == allStagingActorHandles.size());
    const auto* baseRemap = FindRemap(result, baseStagingHandle);
    const auto* derivedRemap = FindRemap(result, derivedStagingHandle);
    const auto* recycledRemap = FindRemap(result, recycledStagingHandle);
    const auto* pendingRemap = FindRemap(result, pendingStagingHandle);
    REQUIRE(baseRemap != nullptr);
    REQUIRE(derivedRemap != nullptr);
    REQUIRE(recycledRemap != nullptr);
    REQUIRE(pendingRemap != nullptr);

    for (ActorHandle stagingHandle : allStagingActorHandles)
    {
        CHECK(destination.ResolveActor(stagingHandle) == nullptr);
        const auto* remap = FindRemap(result, stagingHandle);
        REQUIRE(remap != nullptr);
        CHECK(remap->m_PublishedHandle != stagingHandle);
    }
    CHECK(destination.ResolveActor(oldActorHandle) == nullptr);
    CHECK(destination.ResolveActor(retiredActorHandle) == nullptr);
    CHECK(destination.ResolveComponent(
        oldActorHandle,
        oldComponentHandle) == nullptr);

    REQUIRE(destination.ResolveActor(baseRemap->m_PublishedHandle)
        == baseActor);
    REQUIRE(destination.ResolveActor(derivedRemap->m_PublishedHandle)
        == derivedActor);
    REQUIRE(destination.ResolveActor(recycledRemap->m_PublishedHandle)
        == recycledActor);
    CHECK(destination.ResolveActor(pendingRemap->m_PublishedHandle) == nullptr);
    CHECK(destination.ResolveComponent(
        baseStagingHandle,
        baseRootHandle) == nullptr);
    CHECK(destination.ResolveComponent(
        baseStagingHandle,
        baseFirstChildHandle) == nullptr);
    CHECK(destination.ResolveComponent(
        baseStagingHandle,
        baseSecondChildHandle) == nullptr);
    CHECK(destination.ResolveComponent(
        baseStagingHandle,
        baseGrandchildHandle) == nullptr);
    CHECK(destination.ResolveComponent(
        derivedStagingHandle,
        derivedComponentHandle) == nullptr);
    CHECK(destination.ResolveComponent(
        baseRemap->m_PublishedHandle,
        retiredComponentHandle) == nullptr);
    CHECK(destination.ResolveComponent(
        pendingRemap->m_PublishedHandle,
        pendingComponentHandle) == nullptr);

    CHECK(baseActor->GetWorld() == &destination);
    CHECK(baseActor->GetHandle() == baseRemap->m_PublishedHandle);
    CHECK(derivedActor->GetWorld() == &destination);
    CHECK(derivedActor->GetHandle() == derivedRemap->m_PublishedHandle);
    CHECK(recycledActor->GetWorld() == &destination);
    CHECK(recycledActor->GetHandle() == recycledRemap->m_PublishedHandle);
    CHECK(destination.GetActorCount() == 3);

    const auto baseResolution = destination.GetSceneObjectRegistry()
        .ResolveActor(
            baseActorId,
            Ant::Reflection::TypeId::For<Actor>());
    REQUIRE(baseResolution.m_Status == SceneObjectResolveStatus::Resolved);
    CHECK(baseResolution.m_TypeValidation
        == SceneObjectTypeValidation::Matched);
    CHECK(baseResolution.m_Actor == baseActor);
    const auto derivedResolution = destination.GetSceneObjectRegistry()
        .ResolveActor(
            derivedActorId,
            Ant::Reflection::TypeId::For<FullGraphCatalogActor>());
    REQUIRE(derivedResolution.m_Status == SceneObjectResolveStatus::Resolved);
    CHECK(derivedResolution.m_TypeValidation
        == SceneObjectTypeValidation::Matched);
    CHECK(derivedResolution.m_Actor == derivedActor);
    CHECK(destination.GetSceneObjectRegistry()
        .ResolveActor(recycledActorId).m_Actor == recycledActor);
    CHECK_FALSE(destination.GetSceneObjectRegistry()
        .ResolveActor(pendingActorId).IsResolved());

    const auto checkComponentResolution = [&destination](
        SceneObjectId id,
        ActorHandle owner,
        Ant::Scene::ComponentHandle handle,
        const Ant::Scene::ActorComponent* expected)
    {
        const auto resolution = destination.GetSceneObjectRegistry()
            .ResolveComponent(id, owner);
        REQUIRE(resolution.m_Status == SceneObjectResolveStatus::Resolved);
        CHECK(resolution.m_Actor == expected->GetOwner());
        CHECK(resolution.m_Component == expected);
        CHECK(destination.ResolveComponent(owner, handle) == expected);
    };
    checkComponentResolution(
        baseRootId,
        baseRemap->m_PublishedHandle,
        baseRootHandle,
        &baseRoot);
    checkComponentResolution(
        baseFirstChildId,
        baseRemap->m_PublishedHandle,
        baseFirstChildHandle,
        &baseFirstChild);
    checkComponentResolution(
        baseSecondChildId,
        baseRemap->m_PublishedHandle,
        baseSecondChildHandle,
        &baseSecondChild);
    checkComponentResolution(
        baseGrandchildId,
        baseRemap->m_PublishedHandle,
        baseGrandchildHandle,
        &baseGrandchild);
    checkComponentResolution(
        derivedComponentId,
        derivedRemap->m_PublishedHandle,
        derivedComponentHandle,
        &derivedComponent);
    CHECK_FALSE(destination.GetSceneObjectRegistry()
        .ResolveComponent(pendingComponentId).IsResolved());

    CHECK(baseActor->GetRootComponent() == &baseRoot);
    REQUIRE(baseRoot.GetAttachChildCount() == 2);
    CHECK(baseRoot.GetAttachChild(0) == &baseSecondChild);
    CHECK(baseRoot.GetAttachChild(1) == &baseFirstChild);
    CHECK(baseFirstChild.GetAttachParent() == &baseRoot);
    CHECK(baseSecondChild.GetAttachParent() == &baseRoot);
    REQUIRE(baseSecondChild.GetAttachChildCount() == 1);
    CHECK(baseSecondChild.GetAttachChild(0) == &baseGrandchild);
    CHECK(baseGrandchild.GetAttachParent() == &baseSecondChild);

    CHECK(destination.GetSceneObjectRegistry().GetActorAuthoredOrderSnapshot()
        == expectedPublishedActorOrder);
    CHECK(destination.GetSceneObjectRegistry()
        .GetComponentAuthoredOrderSnapshot()
        == expectedPublishedComponentOrder);
    std::vector<SceneObjectId> baseComponentOrder;
    baseActor->ForEachComponent(
        [&baseComponentOrder](const Ant::Scene::ActorComponent& component)
        {
            baseComponentOrder.push_back(component.GetSceneObjectId());
        });
    CHECK(baseComponentOrder == std::vector<SceneObjectId>{
        baseRootId,
        baseFirstChildId,
        baseSecondChildId,
        baseGrandchildId,
    });

    CHECK(destination.IsSceneObjectIdReserved(retiredActorId));
    CHECK(destination.IsSceneObjectIdReserved(retiredComponentId));
    CHECK_FALSE(staging.IsSceneObjectIdReserved(retiredActorId));
    CHECK_FALSE(staging.IsSceneObjectIdReserved(retiredComponentId));
    CHECK(staging.GetActorCount() == 0);
    for (ActorHandle stagingHandle : allStagingActorHandles)
    {
        CHECK(static_cast<const World&>(staging).ResolveActor(stagingHandle)
            == nullptr);
    }
    World consumedSourceProbeDestination;
    auto consumedSourceProbe = consumedSourceProbeDestination.PrepareReplacement(
        std::move(staging));
    REQUIRE_FALSE(consumedSourceProbe.HasValue());
    CHECK(consumedSourceProbe.GetError()
        == Ant::Scene::WorldReplacementPrepareError::SourceFrozenOrConsumed);

    CHECK(oldLifecycle.m_ActorBeginPlay == 1);
    CHECK(oldLifecycle.m_ActorEndPlay == 1);
    CHECK(oldLifecycle.m_ActorDestruction == 1);
    CHECK(oldLifecycle.m_ComponentRegister == 1);
    CHECK(oldLifecycle.m_ComponentBeginPlay == 1);
    CHECK(oldLifecycle.m_ComponentEndPlay == 1);
    CHECK(oldLifecycle.m_ComponentUnregister == 1);
    CHECK(oldLifecycle.m_ComponentDestruction == 1);

    const auto checkLiveComponentLifecycle = [](const LifecycleCounts& counts)
    {
        CHECK(counts.m_ComponentRegister == 1);
        CHECK(counts.m_ComponentBeginPlay == 1);
        CHECK(counts.m_ComponentEndPlay == 0);
        CHECK(counts.m_ComponentUnregister == 0);
        CHECK(counts.m_ComponentDestruction == 0);
    };
    checkLiveComponentLifecycle(baseRootLifecycle);
    checkLiveComponentLifecycle(baseFirstChildLifecycle);
    checkLiveComponentLifecycle(baseSecondChildLifecycle);
    checkLiveComponentLifecycle(baseGrandchildLifecycle);
    CHECK(derivedLifecycle.m_ActorBeginPlay == 1);
    CHECK(derivedLifecycle.m_ActorEndPlay == 0);
    CHECK(derivedLifecycle.m_ActorDestruction == 0);
    checkLiveComponentLifecycle(derivedComponentLifecycle);
    CHECK(pendingLifecycle.m_ActorBeginPlay == 0);
    CHECK(pendingLifecycle.m_ActorEndPlay == 0);
    CHECK(pendingLifecycle.m_ActorDestruction == 1);
    CHECK(pendingLifecycle.m_ComponentRegister == 0);
    CHECK(pendingLifecycle.m_ComponentBeginPlay == 0);
    CHECK(pendingLifecycle.m_ComponentEndPlay == 0);
    CHECK(pendingLifecycle.m_ComponentUnregister == 0);
    CHECK(pendingLifecycle.m_ComponentDestruction == 1);
}

TEST_CASE(
    "Prepared replacement accepts a designated root plus ordered unattached scene-component subtrees",
    "[Scene][Authoring][PreparedReplacement][FullGraph][Forest]")
{
    using Ant::Scene::Actor;
    using Ant::Scene::SceneComponent;
    using Ant::Scene::SceneObjectId;
    using Ant::Scene::World;
    using Ant::Scene::WorldLifecycleMode;
    using Ant::Scene::WorldReplacementCommitStatus;

    World destination;
    World staging(WorldLifecycleMode::Deferred);
    const Ant::Scene::ActorHandle actorHandle = staging.SpawnActor("Forest");
    REQUIRE(actorHandle.IsValid());
    Actor* const actor = staging.ResolveActor(actorHandle);
    REQUIRE(actor != nullptr);
    const SceneObjectId actorId = actor->GetSceneObjectId();

    auto& root = actor->AddComponent<SceneComponent>();
    auto& unattachedLeaf = actor->AddComponent<SceneComponent>();
    auto& unattachedParent = actor->AddComponent<SceneComponent>();
    auto& unattachedChild = actor->AddComponent<SceneComponent>();
    unattachedChild.AttachTo(unattachedParent);
    REQUIRE(actor->GetRootComponent() == &root);
    REQUIRE(unattachedLeaf.GetAttachParent() == nullptr);
    REQUIRE(unattachedParent.GetAttachParent() == nullptr);
    REQUIRE(unattachedParent.GetAttachChildCount() == 1);
    REQUIRE(unattachedParent.GetAttachChild(0) == &unattachedChild);
    const std::vector<SceneObjectId> expectedOrder{
        root.GetSceneObjectId(),
        unattachedLeaf.GetSceneObjectId(),
        unattachedParent.GetSceneObjectId(),
        unattachedChild.GetSceneObjectId(),
    };
    REQUIRE(staging.GetSceneObjectRegistry().GetComponentAuthoredOrderSnapshot()
        == expectedOrder);

    auto preparation = destination.PrepareReplacement(std::move(staging));
    REQUIRE(preparation.HasValue());
    const auto result = destination.CommitPreparedReplacement(
        std::move(preparation.GetValue()));
    REQUIRE(result.m_Status == WorldReplacementCommitStatus::Published);

    const auto actorResolved =
        destination.GetSceneObjectRegistry().ResolveActor(actorId);
    REQUIRE(actorResolved.IsResolved());
    const Actor* const publishedActor = actorResolved.m_Actor;
    REQUIRE(publishedActor != nullptr);
    REQUIRE(publishedActor->GetRootComponent() != nullptr);
    CHECK(publishedActor->GetRootComponent()->GetSceneObjectId()
        == expectedOrder[0]);
    CHECK(destination.GetSceneObjectRegistry().GetComponentAuthoredOrderSnapshot()
        == expectedOrder);

    const auto publishedLeaf =
        destination.GetSceneObjectRegistry().ResolveComponent(expectedOrder[1]);
    const auto publishedParent =
        destination.GetSceneObjectRegistry().ResolveComponent(expectedOrder[2]);
    const auto publishedChild =
        destination.GetSceneObjectRegistry().ResolveComponent(expectedOrder[3]);
    REQUIRE(publishedLeaf.IsResolved());
    REQUIRE(publishedParent.IsResolved());
    REQUIRE(publishedChild.IsResolved());
    const auto* const leaf =
        dynamic_cast<const SceneComponent*>(publishedLeaf.m_Component);
    const auto* const parent =
        dynamic_cast<const SceneComponent*>(publishedParent.m_Component);
    const auto* const child =
        dynamic_cast<const SceneComponent*>(publishedChild.m_Component);
    REQUIRE(leaf != nullptr);
    REQUIRE(parent != nullptr);
    REQUIRE(child != nullptr);
    CHECK(leaf->GetAttachParent() == nullptr);
    CHECK(parent->GetAttachParent() == nullptr);
    REQUIRE(parent->GetAttachChildCount() == 1);
    CHECK(parent->GetAttachChild(0) == child);
    CHECK(child->GetAttachParent() == parent);
}

TEST_CASE(
    "Prepared replacement preflight snapshots lifecycle state and armed permits block later lifecycle calls",
    "[Scene][Authoring][PreparedReplacement][Commit][LifecycleSnapshot]")
{
    using Ant::Scene::Actor;
    using Ant::Scene::World;
    using Ant::Scene::WorldLifecycleMode;
    using Ant::Scene::WorldReplacementCommitStatus;

    SECTION("begin state is sampled at preflight rather than prepare")
    {
        LifecycleCounts oldLifecycle;
        LifecycleCounts candidateLifecycle;
        World destination;
        Actor* const oldActor = destination.ResolveActor(
            destination.SpawnActor<CountingActor>(
                "Old",
                oldLifecycle));
        REQUIRE(oldActor != nullptr);
        oldActor->AddComponent<CountingComponent>(oldLifecycle);

        World staging(WorldLifecycleMode::Deferred);
        Actor* const candidate = staging.ResolveActor(
            staging.SpawnActor<CountingActor>(
                "Candidate",
                candidateLifecycle));
        REQUIRE(candidate != nullptr);
        candidate->AddComponent<CountingComponent>(candidateLifecycle);

        auto preparation = destination.PrepareReplacement(std::move(staging));
        REQUIRE(preparation.HasValue());
        destination.BeginPlay();
        REQUIRE(oldLifecycle.m_ActorBeginPlay == 1);
        REQUIRE(oldLifecycle.m_ComponentBeginPlay == 1);

        auto preflight = destination.PreflightPreparedReplacement(
            std::move(preparation.GetValue()));
        REQUIRE(preflight.HasValue());
        Ant::Scene::WorldReplacementCommitPermit permit(
            std::move(preflight.GetValue()));
        REQUIRE(permit.IsArmed());

        destination.EndPlay();
        destination.EndPlay();
        CHECK(oldLifecycle.m_ActorEndPlay == 0);
        CHECK(oldLifecycle.m_ComponentEndPlay == 0);

        const auto result = destination.CommitPreparedReplacement(
            std::move(permit),
            Ant::Scene::WorldReplacementPublicationHook::NoOp());

        REQUIRE(result.m_Status == WorldReplacementCommitStatus::Published);
        CHECK(result.m_bPublished);
        CHECK(oldLifecycle.m_ActorEndPlay == 1);
        CHECK(oldLifecycle.m_ComponentEndPlay == 1);
        CHECK(oldLifecycle.m_ComponentUnregister == 1);
        CHECK(oldLifecycle.m_ActorDestruction == 1);
        CHECK(oldLifecycle.m_ComponentDestruction == 1);
        CHECK(candidateLifecycle.m_ActorBeginPlay == 1);
        CHECK(candidateLifecycle.m_ComponentRegister == 1);
        CHECK(candidateLifecycle.m_ComponentBeginPlay == 1);
    }

    SECTION("ended state is sampled at preflight and later begin is gated")
    {
        LifecycleCounts oldLifecycle;
        LifecycleCounts candidateLifecycle;
        World destination;
        Actor* const oldActor = destination.ResolveActor(
            destination.SpawnActor<CountingActor>(
                "Old",
                oldLifecycle));
        REQUIRE(oldActor != nullptr);
        oldActor->AddComponent<CountingComponent>(oldLifecycle);
        destination.BeginPlay();
        REQUIRE(oldLifecycle.m_ActorBeginPlay == 1);

        World staging(WorldLifecycleMode::Deferred);
        Actor* const candidate = staging.ResolveActor(
            staging.SpawnActor<CountingActor>(
                "Candidate",
                candidateLifecycle));
        REQUIRE(candidate != nullptr);
        candidate->AddComponent<CountingComponent>(candidateLifecycle);

        auto preparation = destination.PrepareReplacement(std::move(staging));
        REQUIRE(preparation.HasValue());
        destination.EndPlay();
        REQUIRE(oldLifecycle.m_ActorEndPlay == 1);
        REQUIRE(oldLifecycle.m_ComponentEndPlay == 1);

        auto preflight = destination.PreflightPreparedReplacement(
            std::move(preparation.GetValue()));
        REQUIRE(preflight.HasValue());
        Ant::Scene::WorldReplacementCommitPermit permit(
            std::move(preflight.GetValue()));
        REQUIRE(permit.IsArmed());

        destination.BeginPlay();
        destination.BeginPlay();
        CHECK(oldLifecycle.m_ActorBeginPlay == 1);
        CHECK(oldLifecycle.m_ComponentBeginPlay == 1);

        const auto result = destination.CommitPreparedReplacement(
            std::move(permit),
            Ant::Scene::WorldReplacementPublicationHook::NoOp());

        REQUIRE(result.m_Status == WorldReplacementCommitStatus::Published);
        CHECK(result.m_bPublished);
        CHECK(oldLifecycle.m_ActorEndPlay == 1);
        CHECK(oldLifecycle.m_ComponentEndPlay == 1);
        CHECK(oldLifecycle.m_ComponentUnregister == 1);
        CHECK(oldLifecycle.m_ActorDestruction == 1);
        CHECK(oldLifecycle.m_ComponentDestruction == 1);
        CHECK(candidateLifecycle.m_ComponentRegister == 1);
        CHECK(candidateLifecycle.m_ActorBeginPlay == 0);
        CHECK(candidateLifecycle.m_ComponentBeginPlay == 0);

        destination.BeginPlay();
        CHECK(candidateLifecycle.m_ActorBeginPlay == 1);
        CHECK(candidateLifecycle.m_ComponentBeginPlay == 1);
    }
}
