#include "Actor.h"
#include "ActorComponent.h"
#include "ActorHandle.h"
#include "Memory/Memory.h"
#include "PreparedWorldReplacement.h"
#include "SceneComponent.h"
#include "SceneObjectRegistry.h"
#include "TestSupport/WorldMutationBatchTestAccess.h"
#include "World.h"

#include <cstdint>
#include <cstdlib>
#include <exception>
#include <new>
#include <string_view>
#include <utility>

namespace
{
    thread_local std::size_t g_FailingAllocationSize = 0;
    thread_local std::size_t g_ArmedGlobalNewAttemptCount = 0;
    thread_local std::size_t g_TargetedCapacityFailureCount = 0;
    thread_local bool g_bFailAllGlobalAllocations = false;
    thread_local std::size_t g_GlobalNewAttemptCount = 0;

    struct ActivationState
    {
        Ant::Scene::World* m_OwnerWorld = nullptr;
        Ant::Scene::ActorHandle m_OwnerHandle;
        bool m_bDestroyAccepted = false;
        std::size_t m_FailingAllocationSize = 0;
    };

    class DestroyOnActivationComponent final : public Ant::Scene::ActorComponent
    {
    public:
        explicit DestroyOnActivationComponent(ActivationState& state) noexcept
            : m_State(state)
        {
        }

    protected:
        void OnRegister() override
        {
            Ant::Scene::Actor* owner = GetOwner();
            m_State.m_OwnerWorld = owner->GetWorld();
            m_State.m_OwnerHandle = owner->GetHandle();
            m_State.m_bDestroyAccepted =
                m_State.m_OwnerWorld->DestroyActor(m_State.m_OwnerHandle);
            m_State.m_OwnerWorld->ProcessPendingDestroy();
            g_FailingAllocationSize = m_State.m_FailingAllocationSize;
        }

    private:
        ActivationState& m_State;
    };

    struct RetirementGrowthState final
    {
        Ant::Scene::ActorHandle m_TailHandle;
        std::uint64_t m_AllocationBaseline = 0;
        std::size_t m_GrowthCount = 0;
        std::size_t m_UnregisterCount = 0;
        bool m_bGrowthFailed = false;
    };

    class GrowAtRetirementTailComponent final
        : public Ant::Scene::ActorComponent
    {
    public:
        explicit GrowAtRetirementTailComponent(
            RetirementGrowthState& state) noexcept
            : m_State(state)
        {
        }

    protected:
        void OnUnregister() override
        {
            ++m_State.m_UnregisterCount;
            Ant::Scene::World* world = GetOwner()->GetWorld();
            for (std::size_t index = 0; index < 64; ++index)
            {
                const Ant::Scene::ActorHandle handle =
                    world->SpawnActor("G");
                if (!handle.IsValid())
                {
                    m_State.m_bGrowthFailed = true;
                    break;
                }
                m_State.m_TailHandle = handle;
                ++m_State.m_GrowthCount;
            }

            m_State.m_AllocationBaseline =
                Ant::Memory::GetStats().m_AllocationCount;
            g_GlobalNewAttemptCount = 0;
            g_bFailAllGlobalAllocations = true;
        }

    private:
        RetirementGrowthState& m_State;
    };

    int RunReachableCapacityGrowthFailureProbe()
    {
        using Ant::Scene::WorldMutationBatchTestAccess;

        Ant::Scene::World world;
        const auto requireFailure = [&](std::size_t requiredCapacity,
                                        std::size_t failingSize,
                                        std::size_t expectedCapacity)
        {
            g_ArmedGlobalNewAttemptCount = 0;
            g_TargetedCapacityFailureCount = 0;
            g_FailingAllocationSize = failingSize;
            bool bCaught = false;
            try
            {
                WorldMutationBatchTestAccess::EnsureActorRecycleCapacity(
                    world,
                    requiredCapacity);
            }
            catch (const std::bad_alloc&)
            {
                bCaught = true;
            }
            g_FailingAllocationSize = 0;
            return bCaught
                && g_ArmedGlobalNewAttemptCount == 1
                && g_TargetedCapacityFailureCount == 1
                && WorldMutationBatchTestAccess::GetActorRecycleCapacity(world)
                    == expectedCapacity;
        };

        if (!requireFailure(1, sizeof(std::uint32_t), 0))
        {
            return 1;
        }
        WorldMutationBatchTestAccess::EnsureActorRecycleCapacity(world, 1);
        if (WorldMutationBatchTestAccess::GetActorRecycleCapacity(world) != 1)
        {
            return 2;
        }
        if (!requireFailure(2, 2 * sizeof(std::uint32_t), 1))
        {
            return 3;
        }
        WorldMutationBatchTestAccess::EnsureActorRecycleCapacity(world, 2);
        return WorldMutationBatchTestAccess::GetActorRecycleCapacity(world) == 2
            ? 0
            : 4;
    }

    int RunAddActorRecycleProbe()
    {
        ActivationState state;
        state.m_FailingAllocationSize = sizeof(std::uint32_t);

        Ant::Scene::World world;
        const Ant::Scene::ActorHandle handle = world.SpawnActor("DoomedActor");
        Ant::Scene::Actor* actor = world.ResolveActor(handle);
        if (actor == nullptr)
        {
            return 1;
        }

        g_ArmedGlobalNewAttemptCount = 0;
        g_TargetedCapacityFailureCount = 0;
        actor->AddComponent<DestroyOnActivationComponent>(state);
        world.ProcessPendingDestroy();
        g_FailingAllocationSize = 0;
        const std::size_t armedGlobalNewAttempts =
            g_ArmedGlobalNewAttemptCount;
        const std::size_t targetedCapacityFailures =
            g_TargetedCapacityFailureCount;

        if (!state.m_bDestroyAccepted)
        {
            return 2;
        }
        if (armedGlobalNewAttempts != 0 || targetedCapacityFailures != 0)
        {
            return 3;
        }
        return world.GetActorCount() == 0 ? 0 : 4;
    }

    int RunLegacyReplacementRecycleProbe()
    {
        Ant::Scene::World destination;
        const Ant::Scene::ActorHandle first = destination.SpawnActor("FirstOldActor");
        const Ant::Scene::ActorHandle second = destination.SpawnActor("SecondOldActor");
        if (!destination.DestroyActor(first) || !destination.DestroyActor(second))
        {
            return 1;
        }
        destination.ProcessPendingDestroy();
        if (destination.GetActorCount() != 0)
        {
            return 2;
        }

        ActivationState state;
        state.m_FailingAllocationSize = 2 * sizeof(std::uint32_t);
        Ant::Scene::World replacement(Ant::Scene::WorldLifecycleMode::Deferred);
        const Ant::Scene::ActorHandle handle = replacement.SpawnActor("PublishedActor");
        Ant::Scene::Actor* actor = replacement.ResolveActor(handle);
        if (actor == nullptr)
        {
            return 3;
        }
        actor->AddComponent<DestroyOnActivationComponent>(state);

        g_ArmedGlobalNewAttemptCount = 0;
        g_TargetedCapacityFailureCount = 0;
        const Ant::Scene::WorldReplacementResult result =
            destination.ReplaceContents(std::move(replacement));
        g_FailingAllocationSize = 0;
        const std::size_t armedGlobalNewAttempts =
            g_ArmedGlobalNewAttemptCount;
        const std::size_t targetedCapacityFailures =
            g_TargetedCapacityFailureCount;

        if (!result.m_bPublished)
        {
            return 4;
        }
        if (!state.m_bDestroyAccepted)
        {
            return 5;
        }
        if (armedGlobalNewAttempts != 0 || targetedCapacityFailures != 0)
        {
            return 6;
        }
        return destination.GetActorCount() == 0 ? 0 : 7;
    }

    int RunAcceptedPreparedReplacementNoAllocProbe()
    {
        using Ant::Scene::WorldReplacementCommitStatus;

        Ant::Scene::World destination;
        if (!destination.SpawnActor("Old").IsValid())
        {
            return 1;
        }

        Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
        const Ant::Scene::ActorHandle stagingHandle =
            staging.SpawnActor("Candidate");
        if (!stagingHandle.IsValid())
        {
            return 2;
        }

        auto preparation = destination.PrepareReplacement(std::move(staging));
        if (!preparation.HasValue())
        {
            return 3;
        }

        const std::uint64_t allocationBaseline =
            Ant::Memory::GetStats().m_AllocationCount;
        g_GlobalNewAttemptCount = 0;
        g_bFailAllGlobalAllocations = true;

        auto preflight = destination.PreflightPreparedReplacement(
            std::move(preparation.GetValue()));
        if (!preflight.HasValue())
        {
            g_bFailAllGlobalAllocations = false;
            return 4;
        }
        Ant::Scene::WorldReplacementCommitPermit permit(
            std::move(preflight.GetValue()));
        const Ant::Scene::WorldReplacementResult result =
            destination.CommitPreparedReplacement(
                std::move(permit),
                Ant::Scene::WorldReplacementPublicationHook::NoOp());
        const std::uint64_t allocationAfter =
            Ant::Memory::GetStats().m_AllocationCount;
        const std::size_t globalNewAttempts = g_GlobalNewAttemptCount;
        const bool bFailAllRemainedArmed = g_bFailAllGlobalAllocations;
        g_bFailAllGlobalAllocations = false;

        if (!bFailAllRemainedArmed || globalNewAttempts != 0
            || result.m_Status != WorldReplacementCommitStatus::Published
            || !result.m_bPublished)
        {
            return 5;
        }
        if (allocationAfter != allocationBaseline)
        {
            return 6;
        }
        if (permit.IsArmed() || result.m_HandleRemaps.size() != 1)
        {
            return 7;
        }
        if (result.m_HandleRemaps.front().m_StagingHandle != stagingHandle
            || destination.ResolveActor(
                result.m_HandleRemaps.front().m_PublishedHandle) == nullptr)
        {
            return 8;
        }
        return 0;
    }

    int RunLegacyPrepareFailureNoAllocProbe()
    {
        constexpr std::string_view expectedMessage =
            "replacement World must use deferred lifecycle";

        Ant::Scene::World destination;
        Ant::Scene::World nonDeferredReplacement;

        const std::uint64_t allocationBaseline =
            Ant::Memory::GetStats().m_AllocationCount;
        g_GlobalNewAttemptCount = 0;
        g_bFailAllGlobalAllocations = true;

        const Ant::Scene::WorldReplacementResult result =
            destination.ReplaceContents(std::move(nonDeferredReplacement));
        const std::uint64_t allocationAfter =
            Ant::Memory::GetStats().m_AllocationCount;
        const bool bFailAllRemainedArmed = g_bFailAllGlobalAllocations;
        const bool bExactMessage = result.m_ErrorMessage == expectedMessage
            && result.m_ErrorMessage.size() == expectedMessage.size()
            && result.m_ErrorMessage.length() == expectedMessage.length()
            && std::string_view(
                result.m_ErrorMessage.c_str(),
                result.m_ErrorMessage.size()) == expectedMessage
            && std::string_view(
                result.m_ErrorMessage.data(),
                result.m_ErrorMessage.size()) == expectedMessage
            && result.m_ErrorMessage.find("deferred")
                == expectedMessage.find("deferred")
            && result.m_ErrorMessage[0] == expectedMessage[0];
        const std::size_t globalNewAttempts = g_GlobalNewAttemptCount;
        g_bFailAllGlobalAllocations = false;

        if (!bFailAllRemainedArmed || globalNewAttempts != 0
            || result.m_bPublished
            || !bExactMessage)
        {
            return 1;
        }
        if (allocationAfter != allocationBaseline)
        {
            return 2;
        }
        return 0;
    }

    int RunStalePreparedReplacementNoAllocProbe()
    {
        using Ant::Scene::WorldReplacementCommitStatus;

        Ant::Scene::World destination;
        Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
        if (!staging.SpawnActor("Candidate").IsValid())
        {
            return 1;
        }
        auto preparation = destination.PrepareReplacement(std::move(staging));
        if (!preparation.HasValue()
            || !destination.SpawnActor("Mutation").IsValid())
        {
            return 2;
        }

        const std::uint64_t allocationBaseline =
            Ant::Memory::GetStats().m_AllocationCount;
        g_GlobalNewAttemptCount = 0;
        g_bFailAllGlobalAllocations = true;
        const Ant::Scene::WorldReplacementResult result =
            destination.CommitPreparedReplacement(
                std::move(preparation.GetValue()));
        const std::uint64_t allocationAfter =
            Ant::Memory::GetStats().m_AllocationCount;
        const std::size_t globalNewAttempts = g_GlobalNewAttemptCount;
        const bool bFailAllRemainedArmed = g_bFailAllGlobalAllocations;
        g_bFailAllGlobalAllocations = false;

        if (!bFailAllRemainedArmed || globalNewAttempts != 0
            || result.m_Status != WorldReplacementCommitStatus::StaleDestination
            || result.m_bPublished
            || result.m_ErrorMessage
                != "prepared World replacement destination is stale")
        {
            return 3;
        }
        if (allocationAfter != allocationBaseline
            || destination.GetActorCount() != 1)
        {
            return 4;
        }
        return 0;
    }

    int RunPreparedReplacementAbortNoAllocProbe()
    {
        Ant::Scene::World firstDestination;
        const Ant::Scene::ActorHandle firstExisting =
            firstDestination.SpawnActor("First existing");
        if (!firstExisting.IsValid())
        {
            return 1;
        }
        Ant::Scene::World firstStaging(
            Ant::Scene::WorldLifecycleMode::Deferred);
        if (!firstStaging.SpawnActor("First").IsValid())
        {
            return 2;
        }
        auto firstPreparation = firstDestination.PrepareReplacement(
            std::move(firstStaging));
        if (!firstPreparation.HasValue())
        {
            return 3;
        }

        Ant::Scene::World secondDestination;
        const Ant::Scene::ActorHandle secondExisting =
            secondDestination.SpawnActor("Second existing");
        if (!secondExisting.IsValid())
        {
            return 4;
        }
        Ant::Scene::World secondStaging(
            Ant::Scene::WorldLifecycleMode::Deferred);
        if (!secondStaging.SpawnActor("Second").IsValid())
        {
            return 5;
        }
        auto secondPreparation = secondDestination.PrepareReplacement(
            std::move(secondStaging));
        if (!secondPreparation.HasValue())
        {
            return 6;
        }

        const std::uint64_t allocationBaseline =
            Ant::Memory::GetStats().m_AllocationCount;
        g_GlobalNewAttemptCount = 0;
        g_bFailAllGlobalAllocations = true;
        auto firstPreflight = firstDestination.PreflightPreparedReplacement(
            std::move(firstPreparation.GetValue()));
        if (!firstPreflight.HasValue())
        {
            g_bFailAllGlobalAllocations = false;
            return 7;
        }
        Ant::Scene::WorldReplacementCommitPermit firstPermit(
            std::move(firstPreflight.GetValue()));
        auto secondPreflight = secondDestination.PreflightPreparedReplacement(
            std::move(secondPreparation.GetValue()));
        if (!secondPreflight.HasValue())
        {
            g_bFailAllGlobalAllocations = false;
            firstPermit.Abort();
            return 8;
        }
        Ant::Scene::WorldReplacementCommitPermit secondPermit(
            std::move(secondPreflight.GetValue()));

        firstPermit = std::move(secondPermit);
        const bool bFirstGateReleased =
            firstDestination.ResolveActor(firstExisting) != nullptr;
        const bool bSecondStillBlocked =
            secondDestination.ResolveActor(secondExisting) == nullptr;
        firstPermit.Abort();
        const std::uint64_t allocationAfter =
            Ant::Memory::GetStats().m_AllocationCount;
        const std::size_t globalNewAttempts = g_GlobalNewAttemptCount;
        const bool bFailAllRemainedArmed = g_bFailAllGlobalAllocations;
        g_bFailAllGlobalAllocations = false;

        if (!bFailAllRemainedArmed || globalNewAttempts != 0
            || !bFirstGateReleased
            || !bSecondStillBlocked
            || firstPermit.IsArmed()
            || secondPermit.IsArmed())
        {
            return 9;
        }
        if (allocationAfter != allocationBaseline
            || secondDestination.ResolveActor(secondExisting) == nullptr)
        {
            return 10;
        }
        return 0;
    }

    int RunRejectedArmedPreparedReplacementNoAllocProbe()
    {
        using Ant::Scene::WorldReplacementCommitStatus;

        {
            Ant::Scene::World destination;
            Ant::Scene::World other;
            Ant::Scene::World staging(
                Ant::Scene::WorldLifecycleMode::Deferred);
            if (!staging.SpawnActor("Wrong destination").IsValid())
            {
                return 1;
            }
            auto preparation = destination.PrepareReplacement(
                std::move(staging));
            if (!preparation.HasValue())
            {
                return 2;
            }
            const std::uint64_t allocationBaseline =
                Ant::Memory::GetStats().m_AllocationCount;
            g_GlobalNewAttemptCount = 0;
            g_bFailAllGlobalAllocations = true;
            auto preflight = destination.PreflightPreparedReplacement(
                std::move(preparation.GetValue()));
            if (!preflight.HasValue())
            {
                g_bFailAllGlobalAllocations = false;
                return 3;
            }
            Ant::Scene::WorldReplacementCommitPermit permit(
                std::move(preflight.GetValue()));
            const Ant::Scene::WorldReplacementResult rejected =
                other.CommitPreparedReplacement(
                    std::move(permit),
                    Ant::Scene::WorldReplacementPublicationHook::NoOp());
            const Ant::Scene::WorldReplacementResult repeated =
                other.CommitPreparedReplacement(
                    std::move(permit),
                    Ant::Scene::WorldReplacementPublicationHook::NoOp());
            const bool bGateStillArmed = permit.IsArmed();
            permit.Abort();
            const std::uint64_t allocationAfter =
                Ant::Memory::GetStats().m_AllocationCount;
            const std::size_t globalNewAttempts = g_GlobalNewAttemptCount;
            const bool bFailAllRemainedArmed = g_bFailAllGlobalAllocations;
            g_bFailAllGlobalAllocations = false;
            if (!bFailAllRemainedArmed || globalNewAttempts != 0
                || rejected.m_Status != WorldReplacementCommitStatus::WrongDestination
                || repeated.m_Status
                    != WorldReplacementCommitStatus::InvalidOrConsumedToken
                || !bGateStillArmed
                || allocationAfter != allocationBaseline)
            {
                return 4;
            }
        }

        {
            Ant::Scene::World destination;
            Ant::Scene::World staging(
                Ant::Scene::WorldLifecycleMode::Deferred);
            if (!staging.SpawnActor("Invalid hook").IsValid())
            {
                return 5;
            }
            auto preparation = destination.PrepareReplacement(
                std::move(staging));
            if (!preparation.HasValue())
            {
                return 6;
            }
            const std::uint64_t allocationBaseline =
                Ant::Memory::GetStats().m_AllocationCount;
            g_GlobalNewAttemptCount = 0;
            g_bFailAllGlobalAllocations = true;
            auto preflight = destination.PreflightPreparedReplacement(
                std::move(preparation.GetValue()));
            if (!preflight.HasValue())
            {
                g_bFailAllGlobalAllocations = false;
                return 7;
            }
            Ant::Scene::WorldReplacementCommitPermit permit(
                std::move(preflight.GetValue()));
            const Ant::Scene::WorldReplacementResult rejected =
                destination.CommitPreparedReplacement(
                    std::move(permit),
                    Ant::Scene::WorldReplacementPublicationHook{});
            const Ant::Scene::WorldReplacementResult repeated =
                destination.CommitPreparedReplacement(
                    std::move(permit),
                    Ant::Scene::WorldReplacementPublicationHook::NoOp());
            const bool bGateStillArmed = permit.IsArmed();
            permit.Abort();
            const std::uint64_t allocationAfter =
                Ant::Memory::GetStats().m_AllocationCount;
            const std::size_t globalNewAttempts = g_GlobalNewAttemptCount;
            const bool bFailAllRemainedArmed = g_bFailAllGlobalAllocations;
            g_bFailAllGlobalAllocations = false;
            if (!bFailAllRemainedArmed || globalNewAttempts != 0
                || rejected.m_Status
                    != WorldReplacementCommitStatus::InvalidPublicationHook
                || repeated.m_Status
                    != WorldReplacementCommitStatus::InvalidOrConsumedToken
                || !bGateStillArmed
                || allocationAfter != allocationBaseline)
            {
                return 8;
            }
        }

        return 0;
    }

    int RunLateArmPreparedReplacementNoAllocProbe()
    {
        using Ant::Scene::WorldReplacementCommitStatus;

        RetirementGrowthState state;
        Ant::Scene::World destination;
        const Ant::Scene::ActorHandle oldHandle =
            destination.SpawnActor("Old");
        Ant::Scene::Actor* oldActor = destination.ResolveActor(oldHandle);
        if (oldActor == nullptr)
        {
            return 1;
        }
        oldActor->AddComponent<GrowAtRetirementTailComponent>(state);

        Ant::Scene::World staging(Ant::Scene::WorldLifecycleMode::Deferred);
        const Ant::Scene::ActorHandle stagingHandle =
            staging.SpawnActor("Candidate");
        if (!stagingHandle.IsValid())
        {
            return 2;
        }
        auto preparation = destination.PrepareReplacement(std::move(staging));
        if (!preparation.HasValue())
        {
            return 3;
        }
        auto preflight = destination.PreflightPreparedReplacement(
            std::move(preparation.GetValue()));
        if (!preflight.HasValue())
        {
            return 4;
        }
        Ant::Scene::WorldReplacementCommitPermit permit(
            std::move(preflight.GetValue()));

        const Ant::Scene::WorldReplacementResult result =
            destination.CommitPreparedReplacement(
                std::move(permit),
                Ant::Scene::WorldReplacementPublicationHook::NoOp());
        const std::uint64_t allocationAfter =
            Ant::Memory::GetStats().m_AllocationCount;
        const std::size_t globalNewAttempts = g_GlobalNewAttemptCount;
        const bool bFailAllRemainedArmed = g_bFailAllGlobalAllocations;
        g_bFailAllGlobalAllocations = false;

        if (!bFailAllRemainedArmed || globalNewAttempts != 0
            || state.m_bGrowthFailed
            || state.m_GrowthCount != 64
            || state.m_UnregisterCount != 1
            || !state.m_TailHandle.IsValid())
        {
            return 5;
        }
        if (allocationAfter != state.m_AllocationBaseline
            || result.m_Status != WorldReplacementCommitStatus::Published
            || !result.m_bPublished
            || result.m_HandleRemaps.size() != 1
            || result.m_HandleRemaps.front().m_StagingHandle != stagingHandle)
        {
            return 6;
        }
        if (destination.GetActorCount() != 1
            || destination.ResolveActor(oldHandle) != nullptr
            || destination.ResolveActor(state.m_TailHandle) != nullptr)
        {
            return 7;
        }

        Ant::Scene::ActorHandle regrownTail;
        for (std::size_t index = 0; index < 64; ++index)
        {
            regrownTail = destination.SpawnActor("R");
            if (!regrownTail.IsValid())
            {
                return 8;
            }
        }
        if (regrownTail.m_Index != state.m_TailHandle.m_Index
            || regrownTail.m_Generation == state.m_TailHandle.m_Generation
            || destination.ResolveActor(state.m_TailHandle) != nullptr)
        {
            return 9;
        }
        return 0;
    }

    int RunReplacementRecycleProbe()
    {
        const int legacyResult = RunLegacyReplacementRecycleProbe();
        if (legacyResult != 0)
        {
            return legacyResult;
        }
        const int preparedResult =
            RunAcceptedPreparedReplacementNoAllocProbe();
        if (preparedResult != 0)
        {
            return 20 + preparedResult;
        }
        const int legacyFailureResult =
            RunLegacyPrepareFailureNoAllocProbe();
        if (legacyFailureResult != 0)
        {
            return 40 + legacyFailureResult;
        }
        const int staleResult = RunStalePreparedReplacementNoAllocProbe();
        if (staleResult != 0)
        {
            return 50 + staleResult;
        }
        const int abortResult = RunPreparedReplacementAbortNoAllocProbe();
        if (abortResult != 0)
        {
            return 70 + abortResult;
        }
        const int rejectedArmedResult =
            RunRejectedArmedPreparedReplacementNoAllocProbe();
        if (rejectedArmedResult != 0)
        {
            return 90 + rejectedArmedResult;
        }
        const int lateArmResult =
            RunLateArmPreparedReplacementNoAllocProbe();
        return lateArmResult == 0 ? 0 : 110 + lateArmResult;
    }

    int RunComponentRecycleProbeForSize(std::size_t failingAllocationSize)
    {
        Ant::Scene::World world;
        const Ant::Scene::ActorHandle actorHandle = world.SpawnActor("Owner");
        Ant::Scene::Actor* actor = world.ResolveActor(actorHandle);
        if (actor == nullptr)
        {
            return 1;
        }

        Ant::Scene::ActorComponent& first =
            actor->AddComponent<Ant::Scene::ActorComponent>();
        actor->AddComponent<Ant::Scene::ActorComponent>();
        if (!actor->RemoveComponent(first.GetHandle()))
        {
            return 2;
        }

        Ant::Scene::ActorComponent& recycled =
            actor->AddComponent<Ant::Scene::ActorComponent>();
        const Ant::Scene::ComponentHandle staleHandle = recycled.GetHandle();
        const Ant::Scene::SceneObjectId staleId = recycled.GetSceneObjectId();
        Ant::UniquePtr<Ant::Scene::ActorComponent> replacement =
            Ant::MakeUnique<Ant::Scene::ActorComponent>();
        const Ant::Scene::SceneObjectId replacementId =
            replacement->GetSceneObjectId();

        g_ArmedGlobalNewAttemptCount = 0;
        g_TargetedCapacityFailureCount = 0;
        g_FailingAllocationSize = failingAllocationSize;
        if (!actor->RemoveComponent(staleHandle))
        {
            g_FailingAllocationSize = 0;
            return 3;
        }
        Ant::Scene::ActorComponent* published =
            actor->AddComponent(std::move(replacement));
        g_FailingAllocationSize = 0;
        const std::size_t armedGlobalNewAttempts =
            g_ArmedGlobalNewAttemptCount;
        const std::size_t targetedCapacityFailures =
            g_TargetedCapacityFailureCount;

        if (published == nullptr)
        {
            return 4;
        }
        if (published->GetHandle().m_Index != staleHandle.m_Index
            || published->GetHandle().m_Generation == staleHandle.m_Generation)
        {
            return 5;
        }
        if (actor->ResolveComponent(staleHandle) != nullptr)
        {
            return 6;
        }
        if (world.GetSceneObjectRegistry().ResolveComponent(staleId).m_Status
            != Ant::Scene::SceneObjectResolveStatus::NotFound)
        {
            return 7;
        }
        // Registry publication has exactly one 64-byte node allocation in this
        // supported MSVC build. The 4/8-byte recycle-growth signature must not
        // be reached, and a tracker allocation would increase the total.
        if (armedGlobalNewAttempts != 1 || targetedCapacityFailures != 0)
        {
            return 8;
        }
        return world.GetSceneObjectRegistry().ResolveComponent(replacementId).IsResolved()
            ? 0
            : 9;
    }

    int RunComponentRecycleProbe()
    {
        Ant::Scene::World world;
        auto* actor = world.ResolveActor(world.SpawnActor("Hierarchy"));
        auto& firstParent = actor->AddComponent<Ant::Scene::SceneComponent>();
        auto& nextParent = actor->AddComponent<Ant::Scene::SceneComponent>();
        auto& child = actor->AddComponent<Ant::Scene::SceneComponent>();
        child.AttachTo(firstParent);
        const auto oldRevision = world.GetMutationRevision();
        const auto oldTransformRevision = child.GetTransformRevision();
        bool failed = false;
        g_bFailAllGlobalAllocations = true;
        try
        {
            child.AttachTo(nextParent);
        }
        catch (const std::bad_alloc&)
        {
            failed = true;
        }
        g_bFailAllGlobalAllocations = false;
        if (!failed || child.GetAttachParent() != &firstParent ||
            firstParent.GetAttachChildCount() != 1 || firstParent.GetAttachChild(0) != &child ||
            nextParent.GetAttachChildCount() != 0 || world.GetMutationRevision() != oldRevision ||
            child.GetTransformRevision() != oldTransformRevision)
        {
            return 41;
        }
        child.AttachTo(nextParent);
        if (child.GetAttachParent() != &nextParent ||
            firstParent.GetAttachChildCount() != 0 || nextParent.GetAttachChildCount() != 1)
        {
            return 42;
        }

        const int fourByteResult = RunComponentRecycleProbeForSize(
            sizeof(std::uint32_t));
        if (fourByteResult != 0)
        {
            return fourByteResult;
        }
        const int eightByteResult = RunComponentRecycleProbeForSize(
            2 * sizeof(std::uint32_t));
        return eightByteResult == 0 ? 0 : 20 + eightByteResult;
    }
}

void* operator new(std::size_t size)
{
    if (g_bFailAllGlobalAllocations)
    {
        ++g_GlobalNewAttemptCount;
        throw std::bad_alloc();
    }
    // These probes are allocation-signature-specific for the supported MSVC
    // STL: uint32_t vector capacities zero-to-one and one-to-two request scalar
    // allocations of 4 and 8 bytes. The attempt counter covers every global
    // allocation while armed, so any extra tracker metadata allocation also
    // fails the exact path-specific assertions above.
    if (g_FailingAllocationSize != 0 && size == g_FailingAllocationSize)
    {
        ++g_ArmedGlobalNewAttemptCount;
        ++g_TargetedCapacityFailureCount;
        throw std::bad_alloc();
    }
    if (g_FailingAllocationSize != 0)
    {
        ++g_ArmedGlobalNewAttemptCount;
    }

    if (void* memory = std::malloc(size == 0 ? 1 : size))
    {
        return memory;
    }

    throw std::bad_alloc();
}

int main(int argc, char** argv)
{
    std::set_terminate([]() noexcept { std::_Exit(1); });

    if (argc == 1)
    {
        const int growthResult = RunReachableCapacityGrowthFailureProbe();
        return growthResult == 0
            ? RunAddActorRecycleProbe()
            : 20 + growthResult;
    }
    if (argc == 2 && std::string_view(argv[1]) == "--replacement-recycle")
    {
        return RunReplacementRecycleProbe();
    }
    if (argc == 2 && std::string_view(argv[1]) == "--component-recycle")
    {
        return RunComponentRecycleProbe();
    }
    return 10;
}
