#include "PreparedWorldReplacement.h"

#include "ActorTypeCatalog.h"
#include "SceneComponent.h"
#include "SceneLifecycle.h"
#include "TypeInfo.h"
#include "TypeRegistry.h"
#include "World.h"
#include "TestSupport/PreparedWorldReplacementTestAccess.h"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <new>
#include <stdexcept>
#include <utility>
#include <vector>

namespace Ant::Scene
{
    namespace
    {
        void InvokeNoOpWorldReplacementPublication(void*) noexcept
        {
        }
    }

    class PreparedWorldReplacement::State final
    {
    public:
        enum class OwnershipPhase : std::uint8_t
        {
            Prepared,
            Armed,
            RejectedArmed,
            Committing,
        };

        State(
            World* destination,
            std::uint64_t expectedRevision,
            const Ant::Reflection::TypeRegistry* destinationTypeRegistry,
            const ActorTypeCatalog* destinationCatalog,
            const Ant::Reflection::TypeRegistry* sourceTypeRegistry,
            const ActorTypeCatalog* sourceCatalog,
            const Ant::Reflection::TypeRegistry* effectiveTypeRegistry,
            Ant::UniquePtr<World> owner) noexcept
            : m_Destination(destination)
            , m_ExpectedRevision(expectedRevision)
            , m_DestinationTypeRegistry(destinationTypeRegistry)
            , m_DestinationCatalog(destinationCatalog)
            , m_SourceTypeRegistry(sourceTypeRegistry)
            , m_SourceCatalog(sourceCatalog)
            , m_EffectiveTypeRegistry(effectiveTypeRegistry)
            , m_Owner(std::move(owner))
        {
        }

        World* m_Destination = nullptr;
        std::uint64_t m_ExpectedRevision = 0;
        const Ant::Reflection::TypeRegistry* m_DestinationTypeRegistry = nullptr;
        const ActorTypeCatalog* m_DestinationCatalog = nullptr;
        const Ant::Reflection::TypeRegistry* m_SourceTypeRegistry = nullptr;
        const ActorTypeCatalog* m_SourceCatalog = nullptr;
        const Ant::Reflection::TypeRegistry* m_EffectiveTypeRegistry = nullptr;
        Ant::UniquePtr<World> m_Owner;
        WorldActorHandleRemapCollection m_HandleRemaps;
        SceneLifecycleDiagnostics m_LifecycleDiagnostics;
        WorldReplacementResult m_WrongDestinationResult;
        WorldReplacementResult m_StaleDestinationResult;
        WorldReplacementResult m_TypeSystemChangedResult;
        WorldReplacementResult m_DestinationBusyResult;
        WorldReplacementResult m_InvalidPublicationHookResult;
        std::uint64_t m_PermitId = 0;
        bool m_bResumePlay = false;
        bool m_bHasPendingDestroy = false;
        OwnershipPhase m_OwnershipPhase = OwnershipPhase::Prepared;
    };

    PreparedWorldReplacement::PreparedWorldReplacement(
        Ant::UniquePtr<State> state) noexcept
        : m_State(std::move(state))
    {
    }

    PreparedWorldReplacement::PreparedWorldReplacement(
        PreparedWorldReplacement&&) noexcept = default;

    PreparedWorldReplacement& PreparedWorldReplacement::operator=(
        PreparedWorldReplacement&& other) noexcept
    {
        if (this != &other)
        {
            World::DiscardOwnedStateNoThrow(std::move(m_State), nullptr);
            m_State = std::move(other.m_State);
        }
        return *this;
    }

    PreparedWorldReplacement::~PreparedWorldReplacement() noexcept
    {
        World::DiscardOwnedStateNoThrow(std::move(m_State), nullptr);
    }

    bool PreparedWorldReplacement::IsPrepared() const noexcept
    {
        return m_State != nullptr
            && m_State->m_OwnershipPhase == State::OwnershipPhase::Prepared;
    }

    WorldReplacementCommitPermit::WorldReplacementCommitPermit(
        Ant::UniquePtr<PreparedWorldReplacement::State> state) noexcept
        : m_State(std::move(state))
    {
    }

    WorldReplacementCommitPermit::WorldReplacementCommitPermit(
        WorldReplacementCommitPermit&&) noexcept = default;

    WorldReplacementCommitPermit& WorldReplacementCommitPermit::operator=(
        WorldReplacementCommitPermit&& other) noexcept
    {
        if (this != &other)
        {
            Abort();
            m_State = std::move(other.m_State);
        }
        return *this;
    }

    WorldReplacementCommitPermit::~WorldReplacementCommitPermit() noexcept
    {
        Abort();
    }

    bool WorldReplacementCommitPermit::IsArmed() const noexcept
    {
        if (m_State == nullptr
            || (m_State->m_OwnershipPhase
                    != PreparedWorldReplacement::State::OwnershipPhase::Armed
                && m_State->m_OwnershipPhase
                    != PreparedWorldReplacement::State::OwnershipPhase::
                        RejectedArmed)
            || m_State->m_PermitId == 0)
        {
            return false;
        }
        return m_State->m_Destination != nullptr
            && m_State->m_Destination->m_ActiveReplacementPermitId
                == m_State->m_PermitId
            && m_State->m_Destination->m_ReplacementPhase
                == World::ReplacementPhase::PermitArmed;
    }

    void WorldReplacementCommitPermit::Abort() noexcept
    {
        if (m_State == nullptr)
        {
            return;
        }
        World* const destination = m_State->m_Destination;
        const std::uint64_t permitId = m_State->m_PermitId;
        World::DiscardOwnedStateNoThrow(std::move(m_State), nullptr);
        if (destination != nullptr && permitId != 0)
        {
            (void)destination->TryReleasePermitGate(permitId);
        }
    }

    WorldReplacementPublicationHook
    WorldReplacementPublicationHook::NoOp() noexcept
    {
        return WorldReplacementPublicationHook{
            .m_Context = nullptr,
            .m_Invoke = &InvokeNoOpWorldReplacementPublication,
        };
    }

    bool WorldReplacementPublicationHook::IsValid() const noexcept
    {
        return m_Invoke != nullptr;
    }

    WorldReplacementPreparation World::PrepareReplacement(
        World&& staging) noexcept
    {
        if (this == &staging)
        {
            return WorldReplacementPreparation::Failure(
                WorldReplacementPrepareError::SelfReplacement);
        }
        if (m_bReplacementSourceInFlight || m_bContentsConsumed)
        {
            return WorldReplacementPreparation::Failure(
                WorldReplacementPrepareError::DestinationFrozenOrConsumed);
        }
        if (m_bContentsReplacementInProgress)
        {
            return WorldReplacementPreparation::Failure(
                WorldReplacementPrepareError::DestinationReplacementInProgress);
        }
        if (m_ActiveReplacementPermitId != 0
            || m_ReplacementPhase != ReplacementPhase::Idle
            || m_ActiveMutationBatchGeneration != 0
            || m_MutationBatchPhase != MutationBatchPhase::Idle)
        {
            return WorldReplacementPreparation::Failure(
                WorldReplacementPrepareError::DestinationReplacementInProgress);
        }
        if (m_LifecycleCallbackDepth != 0)
        {
            return WorldReplacementPreparation::Failure(
                WorldReplacementPrepareError::DestinationLifecycleCallback);
        }
        if (m_LifecycleMode == WorldLifecycleMode::Deferred)
        {
            return WorldReplacementPreparation::Failure(
                WorldReplacementPrepareError::DestinationDeferredLifecycle);
        }
        if (m_bLifecycleDispatchSuppressed)
        {
            return WorldReplacementPreparation::Failure(
                WorldReplacementPrepareError::DestinationLifecycleRetirement);
        }
        if (m_PublicOperationDepth != 0 || m_CandidateDiscardDepth != 0)
        {
            return WorldReplacementPreparation::Failure(
                WorldReplacementPrepareError::DestinationOperationInProgress);
        }
        if (staging.m_LifecycleMode != WorldLifecycleMode::Deferred)
        {
            return WorldReplacementPreparation::Failure(
                WorldReplacementPrepareError::SourceNotDeferred);
        }
        if (staging.m_bReplacementSourceInFlight
            || staging.m_bContentsConsumed
            || staging.m_bContentsReplacementInProgress)
        {
            return WorldReplacementPreparation::Failure(
                WorldReplacementPrepareError::SourceFrozenOrConsumed);
        }
        if (staging.m_PublicOperationDepth != 0
            || staging.m_CandidateDiscardDepth != 0)
        {
            return WorldReplacementPreparation::Failure(
                WorldReplacementPrepareError::SourceOperationInProgress);
        }

        PublicOperationScope destinationOperation(*this);
        PublicOperationScope sourceOperation(staging);

        if (m_TypeRegistry != nullptr
            && staging.m_TypeRegistry != nullptr
            && m_TypeRegistry != staging.m_TypeRegistry)
        {
            return WorldReplacementPreparation::Failure(
                WorldReplacementPrepareError::TypeRegistryMismatch);
        }

        const Ant::Reflection::TypeRegistry* const effectiveTypeRegistry =
            m_TypeRegistry != nullptr ? m_TypeRegistry : staging.m_TypeRegistry;
        if (m_ActorTypeCatalog != nullptr || staging.m_ActorTypeCatalog != nullptr)
        {
            if (m_ActorTypeCatalog == nullptr
                || staging.m_ActorTypeCatalog == nullptr
                || m_ActorTypeCatalog != staging.m_ActorTypeCatalog
                || effectiveTypeRegistry == nullptr
                || !m_ActorTypeCatalog->IsFrozenAgainst(*effectiveTypeRegistry))
            {
                return WorldReplacementPreparation::Failure(
                    WorldReplacementPrepareError::ActorTypeCatalogMismatch);
            }
        }

        const std::size_t oldWarningCapacity =
            m_PersistentLevel.GetLifecycleWarningCapacity();
        const std::size_t candidateWarningCapacity =
            staging.m_PersistentLevel.GetLifecycleWarningCapacity();
        if (candidateWarningCapacity
            > std::numeric_limits<std::size_t>::max() - oldWarningCapacity)
        {
            return WorldReplacementPreparation::Failure(
                WorldReplacementPrepareError::CapacityOverflow);
        }
        const std::size_t combinedWarningCapacity =
            oldWarningCapacity + candidateWarningCapacity;

        if (const WorldReplacementPrepareError validationError =
                ValidateReplacementCandidate(staging);
            validationError != WorldReplacementPrepareError::None)
        {
            return WorldReplacementPreparation::Failure(validationError);
        }

        if (staging.m_ActorTypeCatalog != nullptr)
        {
            for (const Level::ActorSlot& slot
                : staging.m_PersistentLevel.m_ActorSlots)
            {
                if (slot.m_Actor == nullptr)
                {
                    continue;
                }
                const std::string_view reflectedTypeName =
                    staging.m_ActorTypeCatalog->GetReflectedTypeName(
                        *slot.m_Actor);
                const bool bHasReflectedType = std::any_of(
                    effectiveTypeRegistry->GetTypes().begin(),
                    effectiveTypeRegistry->GetTypes().end(),
                    [reflectedTypeName](const Ant::Reflection::TypeInfo* type)
                    {
                        return type != nullptr
                            && type->GetName() == reflectedTypeName;
                    });
                if (reflectedTypeName.empty() || !bHasReflectedType)
                {
                    return WorldReplacementPreparation::Failure(
                        WorldReplacementPrepareError::UnknownActorType);
                }
            }
        }

        try
        {
            const std::size_t publishedSlotCount = std::max(
                m_PersistentLevel.m_ActorSlots.size(),
                staging.m_PersistentLevel.m_ActorSlots.size());
            if (publishedSlotCount
                > static_cast<std::size_t>(ActorHandle::InvalidIndex))
            {
                return WorldReplacementPreparation::Failure(
                    WorldReplacementPrepareError::CapacityOverflow);
            }

            Ant::UniquePtr<World> owner =
                Ant::MakeUnique<World>(WorldLifecycleMode::Deferred);
            owner->m_TypeRegistry = effectiveTypeRegistry;
            owner->m_ActorTypeCatalog = staging.m_ActorTypeCatalog;
            owner->m_PersistentLevel.m_ActorSlots.resize(publishedSlotCount);
            owner->m_PersistentLevel.m_FreeActorSlots.reserve(
                publishedSlotCount);

            Ant::UniquePtr<PreparedWorldReplacement::State> state =
                Ant::MakeUnique<PreparedWorldReplacement::State>(
                    this,
                    m_MutationRevision,
                    m_TypeRegistry,
                    m_ActorTypeCatalog,
                    staging.m_TypeRegistry,
                    staging.m_ActorTypeCatalog,
                    effectiveTypeRegistry,
                    std::move(owner));
            state->m_WrongDestinationResult.m_Status =
                WorldReplacementCommitStatus::WrongDestination;
            state->m_WrongDestinationResult.m_ErrorMessage.AssignStaticLiteral(
                "prepared World replacement belongs to a different destination");
            state->m_StaleDestinationResult.m_Status =
                WorldReplacementCommitStatus::StaleDestination;
            state->m_StaleDestinationResult.m_ErrorMessage.AssignStaticLiteral(
                "prepared World replacement destination is stale");
            state->m_TypeSystemChangedResult.m_Status =
                WorldReplacementCommitStatus::TypeSystemChanged;
            state->m_TypeSystemChangedResult.m_ErrorMessage.AssignStaticLiteral(
                "prepared World replacement type services changed");
            state->m_DestinationBusyResult.m_Status =
                WorldReplacementCommitStatus::DestinationBusy;
            state->m_DestinationBusyResult.m_ErrorMessage.AssignStaticLiteral(
                "prepared World replacement destination is busy");
            state->m_InvalidPublicationHookResult.m_Status =
                WorldReplacementCommitStatus::InvalidPublicationHook;
            state->m_InvalidPublicationHookResult.m_ErrorMessage.AssignStaticLiteral(
                "world replacement publication hook is invalid");
            state->m_HandleRemaps.reserve(staging.m_PersistentLevel.m_ActorCount);

            state->m_LifecycleDiagnostics.Reserve(
                combinedWarningCapacity);

            World& privateOwner = *state->m_Owner;
            for (std::uint32_t slotIndex = 0;
                 slotIndex < publishedSlotCount;
                 ++slotIndex)
            {
                Level::ActorSlot& preparedSlot =
                    privateOwner.m_PersistentLevel.m_ActorSlots[slotIndex];
                if (slotIndex
                    >= staging.m_PersistentLevel.m_ActorSlots.size())
                {
                    preparedSlot.m_Generation =
                        m_PersistentLevel.m_ActorSlots[slotIndex].m_Generation;
                    Level::AdvanceGeneration(preparedSlot.m_Generation);
                    privateOwner.m_PersistentLevel.m_FreeActorSlots.push_back(
                        slotIndex);
                    continue;
                }

                const Level::ActorSlot& stagingSlot =
                    staging.m_PersistentLevel.m_ActorSlots[slotIndex];
                preparedSlot.m_Generation = stagingSlot.m_Generation;
                Level::AdvanceGeneration(preparedSlot.m_Generation);
                while (slotIndex < m_PersistentLevel.m_ActorSlots.size()
                    && preparedSlot.m_Generation
                        == m_PersistentLevel.m_ActorSlots[slotIndex]
                            .m_Generation)
                {
                    Level::AdvanceGeneration(preparedSlot.m_Generation);
                }

                if (stagingSlot.m_Actor != nullptr)
                {
                    const ActorHandle stagingHandle(
                        slotIndex,
                        stagingSlot.m_Generation);
                    state->m_HandleRemaps.push_back(WorldActorHandleRemap{
                        .m_StagingHandle = stagingHandle,
                        .m_PublishedHandle = ActorHandle(
                            slotIndex,
                            preparedSlot.m_Generation),
                    });
                    state->m_bHasPendingDestroy =
                        state->m_bHasPendingDestroy
                        || stagingSlot.m_Actor->IsPendingKill();
                }
            }
            for (std::uint32_t freeSlot
                : staging.m_PersistentLevel.m_FreeActorSlots)
            {
                privateOwner.m_PersistentLevel.m_FreeActorSlots.push_back(
                    freeSlot);
            }

            // From here to the returned Result every operation is noexcept.
            // Candidate holders become owned by the stable private World only
            // after all validation and allocation above have succeeded.
            for (std::size_t slotIndex = 0;
                 slotIndex < staging.m_PersistentLevel.m_ActorSlots.size();
                 ++slotIndex)
            {
                privateOwner.m_PersistentLevel.m_ActorSlots[slotIndex].m_Actor =
                    std::move(
                        staging.m_PersistentLevel.m_ActorSlots[slotIndex].m_Actor);
            }
            privateOwner.m_PersistentLevel.m_ActorCount =
                staging.m_PersistentLevel.m_ActorCount;
            privateOwner.m_PersistentLevel.m_NextFreshActorGeneration =
                staging.m_PersistentLevel.m_NextFreshActorGeneration;
            privateOwner.m_SceneObjectRegistry.SwapContents(
                staging.m_SceneObjectRegistry);

            for (const WorldActorHandleRemap& remap
                : std::as_const(state->m_HandleRemaps))
            {
                privateOwner.m_SceneObjectRegistry.RemapActorHandle(
                    remap.m_StagingHandle,
                    remap.m_PublishedHandle);
            }

            for (std::uint32_t slotIndex = 0;
                 slotIndex < privateOwner.m_PersistentLevel.m_ActorSlots.size();
                 ++slotIndex)
            {
                Level::ActorSlot& slot =
                    privateOwner.m_PersistentLevel.m_ActorSlots[slotIndex];
                if (slot.m_Actor != nullptr)
                {
                    slot.m_Actor->SetWorldAndHandle(
                        &privateOwner,
                        ActorHandle(slotIndex, slot.m_Generation));
                }
            }

            staging.m_PersistentLevel.m_ActorSlots.clear();
            staging.m_PersistentLevel.m_FreeActorSlots.clear();
            staging.m_PersistentLevel.m_ActorCount = 0;
            staging.m_PersistentLevel.m_NextFreshActorGeneration = 1;
            staging.m_bPendingDestroyFlushRequested = false;
            staging.m_bContentsConsumed = true;
            privateOwner.m_bReplacementSourceInFlight = true;

            return WorldReplacementPreparation::Success(
                PreparedWorldReplacement(std::move(state)));
        }
        catch (const std::length_error&)
        {
            return WorldReplacementPreparation::Failure(
                WorldReplacementPrepareError::CapacityOverflow);
        }
        catch (const std::bad_alloc&)
        {
            return WorldReplacementPreparation::Failure(
                WorldReplacementPrepareError::AllocationFailed);
        }
        catch (...)
        {
            return WorldReplacementPreparation::Failure(
                WorldReplacementPrepareError::AllocationFailed);
        }
    }

    void World::DiscardOwnedStateNoThrow(
        Ant::UniquePtr<PreparedWorldReplacement::State> state,
        World* callReceiver) noexcept
    {
        World* const boundDestination = state != nullptr
            ? state->m_Destination
            : nullptr;
        DestructionObserver boundDestinationObserver;
        DestructionObserver callReceiverObserver;
        if (boundDestination != nullptr)
        {
            boundDestinationObserver.m_Previous =
                boundDestination->m_DestructionObservers;
            boundDestination->m_DestructionObservers =
                &boundDestinationObserver;
            ++boundDestination->m_CandidateDiscardDepth;
        }
        if (callReceiver != nullptr && callReceiver != boundDestination)
        {
            callReceiverObserver.m_Previous =
                callReceiver->m_DestructionObservers;
            callReceiver->m_DestructionObservers = &callReceiverObserver;
            ++callReceiver->m_CandidateDiscardDepth;
        }

        state.Reset();

        if (callReceiver != nullptr
            && callReceiver != boundDestination
            && callReceiverObserver.m_bWorldAlive)
        {
            ANT_CHECKF(
                callReceiver->m_DestructionObservers
                    == &callReceiverObserver,
                "World destruction observer stack was corrupted");
            callReceiver->m_DestructionObservers =
                callReceiverObserver.m_Previous;
            --callReceiver->m_CandidateDiscardDepth;
        }
        if (boundDestination != nullptr
            && boundDestinationObserver.m_bWorldAlive)
        {
            ANT_CHECKF(
                boundDestination->m_DestructionObservers
                    == &boundDestinationObserver,
                "World destruction observer stack was corrupted");
            boundDestination->m_DestructionObservers =
                boundDestinationObserver.m_Previous;
            --boundDestination->m_CandidateDiscardDepth;
        }
    }

    bool World::TryReleasePermitGate(
        std::uint64_t expectedPermitId) noexcept
    {
        if (expectedPermitId == 0
            || m_ActiveReplacementPermitId != expectedPermitId)
        {
            return false;
        }
        m_ActiveReplacementPermitId = 0;
        if (m_ReplacementPhase == ReplacementPhase::PermitArmed)
        {
            m_ReplacementPhase = ReplacementPhase::Idle;
        }
        return true;
    }

    World::OwnedPreflightOutcome World::PreflightOwned(
        Ant::UniquePtr<PreparedWorldReplacement::State> state) noexcept
    {
        if (state == nullptr
            || state->m_OwnershipPhase
                != PreparedWorldReplacement::State::OwnershipPhase::Prepared)
        {
            DiscardOwnedStateNoThrow(std::move(state), this);
            return OwnedPreflightOutcome::Failure(WorldReplacementResult{});
        }
        if (state->m_Destination != this)
        {
            WorldReplacementResult rejection =
                std::move(state->m_WrongDestinationResult);
            DiscardOwnedStateNoThrow(std::move(state), this);
            return OwnedPreflightOutcome::Failure(std::move(rejection));
        }
        if (m_PublicOperationDepth != 0
            || m_CandidateDiscardDepth != 0
            || m_ActiveReplacementPermitId != 0
            || m_ActiveMutationBatchGeneration != 0
            || m_ReplacementPhase != ReplacementPhase::Idle
            || m_MutationBatchPhase != MutationBatchPhase::Idle
            || m_bContentsReplacementInProgress
            || m_bLifecycleDispatchSuppressed
            || m_LifecycleCallbackDepth != 0
            || m_bProcessingPendingDestroy)
        {
            WorldReplacementResult rejection =
                std::move(state->m_DestinationBusyResult);
            DiscardOwnedStateNoThrow(std::move(state), this);
            return OwnedPreflightOutcome::Failure(std::move(rejection));
        }
        if (state->m_DestinationTypeRegistry != m_TypeRegistry
            || state->m_DestinationCatalog != m_ActorTypeCatalog)
        {
            WorldReplacementResult rejection =
                std::move(state->m_TypeSystemChangedResult);
            DiscardOwnedStateNoThrow(std::move(state), this);
            return OwnedPreflightOutcome::Failure(std::move(rejection));
        }
        if (state->m_ExpectedRevision != m_MutationRevision)
        {
            WorldReplacementResult rejection =
                std::move(state->m_StaleDestinationResult);
            DiscardOwnedStateNoThrow(std::move(state), this);
            return OwnedPreflightOutcome::Failure(std::move(rejection));
        }

        state->m_bResumePlay =
            (m_bHasBegunPlay || m_bBeginPlayPending)
            && !m_bEndPlayPending;

        ++m_NextReplacementPermitId;
        if (m_NextReplacementPermitId == 0)
        {
            ++m_NextReplacementPermitId;
        }
        state->m_PermitId = m_NextReplacementPermitId;
        state->m_OwnershipPhase =
            PreparedWorldReplacement::State::OwnershipPhase::Armed;
        m_ActiveReplacementPermitId = state->m_PermitId;
        m_ReplacementPhase = ReplacementPhase::PermitArmed;
        return OwnedPreflightOutcome::Success(
            WorldReplacementCommitPermit(std::move(state)));
    }

    WorldReplacementCommitPreflight World::PreflightPreparedReplacement(
        PreparedWorldReplacement&& prepared) noexcept
    {
        OwnedPreflightOutcome outcome =
            PreflightOwned(std::move(prepared.m_State));
        if (!outcome)
        {
            return WorldReplacementCommitPreflight::Failure(
                outcome.GetError().m_Status);
        }
        return WorldReplacementCommitPreflight::Success(
            std::move(outcome.GetValue()));
    }

    WorldReplacementResult World::CommitPreparedReplacement(
        WorldReplacementCommitPermit&& permit,
        WorldReplacementPublicationHook publication) noexcept
    {
        WorldReplacementResult result;
        if (permit.m_State == nullptr
            || permit.m_State->m_OwnershipPhase
                != PreparedWorldReplacement::State::OwnershipPhase::Armed
            || !permit.IsArmed())
        {
            return result;
        }
        if (permit.m_State->m_Destination != this)
        {
            permit.m_State->m_OwnershipPhase =
                PreparedWorldReplacement::State::OwnershipPhase::
                    RejectedArmed;
            return std::move(permit.m_State->m_WrongDestinationResult);
        }
        if (!publication.IsValid())
        {
            permit.m_State->m_OwnershipPhase =
                PreparedWorldReplacement::State::OwnershipPhase::
                    RejectedArmed;
            return std::move(
                permit.m_State->m_InvalidPublicationHookResult);
        }

        Ant::UniquePtr<PreparedWorldReplacement::State> state =
            std::move(permit.m_State);
        state->m_OwnershipPhase =
            PreparedWorldReplacement::State::OwnershipPhase::Committing;
        const std::uint64_t permitId = state->m_PermitId;
        World& retirementOwner = *state->m_Owner;

        m_bContentsReplacementInProgress = true;
        m_ReplacementPhase = ReplacementPhase::RetiringCallbacks;
        const bool bReleasedPermit = TryReleasePermitGate(permitId);
        ANT_CHECKF(
            bReleasedPermit,
            "accepted World replacement lost its permit gate");
        m_bAuthoredMutationDuringActivation = false;

        m_bLifecycleDispatchSuppressed = true;
        EndPlayInternal(&state->m_LifecycleDiagnostics);
        m_PersistentLevel.UnregisterComponents(
            &state->m_LifecycleDiagnostics);

        std::size_t remapIndex = 0;
        const std::size_t overlapSlotCount = std::min(
            retirementOwner.m_PersistentLevel.m_ActorSlots.size(),
            m_PersistentLevel.m_ActorSlots.size());
        for (std::size_t slotIndex = 0;
             slotIndex < retirementOwner.m_PersistentLevel.m_ActorSlots.size();
             ++slotIndex)
        {
            Level::ActorSlot& candidateSlot =
                retirementOwner.m_PersistentLevel.m_ActorSlots[slotIndex];
            WorldActorHandleRemap* remap = nullptr;
            if (candidateSlot.m_Actor != nullptr)
            {
                ANT_CHECKF(
                    remapIndex < state->m_HandleRemaps.size(),
                    "prepared World replacement remap count drifted");
                remap = &state->m_HandleRemaps[remapIndex++];
            }

            const ActorHandle previousPreparedHandle(
                static_cast<std::uint32_t>(slotIndex),
                candidateSlot.m_Generation);
            if (slotIndex < overlapSlotCount)
            {
                const std::uint32_t finalOldGeneration =
                    m_PersistentLevel.m_ActorSlots[slotIndex].m_Generation;
                do
                {
                    if (candidateSlot.m_Generation != finalOldGeneration
                        && (remap == nullptr
                            || candidateSlot.m_Generation
                                != remap->m_StagingHandle.m_Generation))
                    {
                        break;
                    }
                    Level::AdvanceGeneration(candidateSlot.m_Generation);
                } while (true);
            }

            if (remap != nullptr)
            {
                const ActorHandle publishedHandle(
                    static_cast<std::uint32_t>(slotIndex),
                    candidateSlot.m_Generation);
                if (publishedHandle != previousPreparedHandle)
                {
                    retirementOwner.m_SceneObjectRegistry.RemapActorHandle(
                        previousPreparedHandle,
                        publishedHandle);
                    candidateSlot.m_Actor->SetWorldAndHandle(
                        &retirementOwner,
                        publishedHandle);
                }
                remap->m_PublishedHandle = publishedHandle;
            }
        }
        ANT_CHECKF(
            remapIndex == state->m_HandleRemaps.size(),
            "prepared World replacement remap count drifted");

        m_ReplacementPhase = ReplacementPhase::PublishingExternal;
        publication.m_Invoke(publication.m_Context);

        m_ReplacementPhase = ReplacementPhase::Swapping;
        using std::swap;
        swap(
            m_PersistentLevel.m_ActorSlots,
            retirementOwner.m_PersistentLevel.m_ActorSlots);
        swap(
            m_PersistentLevel.m_FreeActorSlots,
            retirementOwner.m_PersistentLevel.m_FreeActorSlots);
        swap(
            m_PersistentLevel.m_ActorCount,
            retirementOwner.m_PersistentLevel.m_ActorCount);
        m_SceneObjectRegistry.SwapContents(
            retirementOwner.m_SceneObjectRegistry);

        for (std::uint32_t slotIndex = 0;
             slotIndex < m_PersistentLevel.m_ActorSlots.size();
             ++slotIndex)
        {
            Level::ActorSlot& slot =
                m_PersistentLevel.m_ActorSlots[slotIndex];
            if (slot.m_Actor != nullptr)
            {
                slot.m_Actor->SetWorldAndHandle(
                    this,
                    ActorHandle(slotIndex, slot.m_Generation));
            }
        }
        for (std::uint32_t slotIndex = 0;
             slotIndex < retirementOwner.m_PersistentLevel.m_ActorSlots.size();
             ++slotIndex)
        {
            Level::ActorSlot& slot =
                retirementOwner.m_PersistentLevel.m_ActorSlots[slotIndex];
            if (slot.m_Actor != nullptr)
            {
                slot.m_Actor->SetWorldAndHandle(
                    &retirementOwner,
                    ActorHandle(slotIndex, slot.m_Generation));
            }
        }

        m_TypeRegistry = state->m_EffectiveTypeRegistry;
        if (state->m_bHasPendingDestroy)
        {
            m_bPendingDestroyFlushRequested = true;
        }

        m_bLifecycleDispatchSuppressed = false;
        m_ReplacementPhase = ReplacementPhase::ActivatingCallbacks;
        m_PersistentLevel.RegisterComponents(
            &state->m_LifecycleDiagnostics);
        if (state->m_bResumePlay)
        {
            BeginPlayInternal(&state->m_LifecycleDiagnostics);
        }

        m_ReplacementPhase = ReplacementPhase::RetiredCleanup;
        retirementOwner.m_PersistentLevel.Clear(
            &state->m_LifecycleDiagnostics);

        m_ReplacementPhase = ReplacementPhase::ActivatingCallbacks;
        if (m_bPendingDestroyFlushRequested)
        {
            ProcessPendingDestroyInternal(
                &state->m_LifecycleDiagnostics);
        }

        m_ReplacementPhase = ReplacementPhase::Finalizing;
        AdvanceMutationRevision();

        result.m_Status = WorldReplacementCommitStatus::Published;
        result.m_bPublished = true;
        result.m_HandleRemaps = std::move(state->m_HandleRemaps);
        result.m_LifecycleDiagnostics =
            std::move(state->m_LifecycleDiagnostics);
        result.m_PublishedMutationRevision = m_MutationRevision;
        result.m_bAuthoredMutationDuringActivation =
            m_bAuthoredMutationDuringActivation;

        m_bContentsReplacementInProgress = false;
        m_ReplacementPhase = ReplacementPhase::Idle;
        return result;
    }

    WorldReplacementResult World::CommitPreparedReplacement(
        PreparedWorldReplacement&& prepared) noexcept
    {
        OwnedPreflightOutcome outcome =
            PreflightOwned(std::move(prepared.m_State));
        if (!outcome)
        {
            return std::move(outcome.GetError());
        }
        return CommitPreparedReplacement(
            std::move(outcome.GetValue()),
            WorldReplacementPublicationHook::NoOp());
    }

    WorldReplacementPrepareError World::ValidateReplacementCandidate(
        const World& staging) const noexcept
    {
        const Level& level = staging.m_PersistentLevel;
        const SceneObjectRegistry& registry = staging.m_SceneObjectRegistry;
        if (level.m_ActorSlots.size()
                > static_cast<std::size_t>(ActorHandle::InvalidIndex)
            || level.m_NextFreshActorGeneration == 0)
        {
            return WorldReplacementPrepareError::CapacityOverflow;
        }

        const auto countFreeActorSlot = [&level](std::size_t slotIndex)
        {
            return static_cast<std::size_t>(std::count(
                level.m_FreeActorSlots.begin(),
                level.m_FreeActorSlots.end(),
                static_cast<std::uint32_t>(slotIndex)));
        };

        std::size_t actorCount = 0;
        std::size_t componentCount = 0;
        for (std::size_t slotIndex = 0;
             slotIndex < level.m_ActorSlots.size();
             ++slotIndex)
        {
            const Level::ActorSlot& slot = level.m_ActorSlots[slotIndex];
            if (slot.m_Generation == 0)
            {
                return WorldReplacementPrepareError::InvalidRegistry;
            }
            const std::size_t freeOccurrences = countFreeActorSlot(slotIndex);
            if (slot.m_Actor == nullptr)
            {
                if (freeOccurrences != 1)
                {
                    return WorldReplacementPrepareError::InvalidRegistry;
                }
                continue;
            }
            if (freeOccurrences != 0)
            {
                return WorldReplacementPrepareError::InvalidRegistry;
            }

            ++actorCount;
            const Actor& actor = *slot.m_Actor;
            const ActorHandle expectedActorHandle(
                static_cast<std::uint32_t>(slotIndex),
                slot.m_Generation);
            if (actor.GetWorld() != &staging
                || actor.GetHandle() != expectedActorHandle
                || !actor.m_bSceneObjectRegistered)
            {
                return WorldReplacementPrepareError::InvalidRegistry;
            }
            if (actor.m_ComponentSlots.size()
                    > static_cast<std::size_t>(ComponentHandle::InvalidIndex)
                || actor.m_NextFreshComponentGeneration == 0)
            {
                return WorldReplacementPrepareError::CapacityOverflow;
            }

            std::size_t actorComponentCount = 0;
            for (std::size_t componentSlotIndex = 0;
                 componentSlotIndex < actor.m_ComponentSlots.size();
                 ++componentSlotIndex)
            {
                const Actor::ComponentSlot& componentSlot =
                    actor.m_ComponentSlots[componentSlotIndex];
                if (componentSlot.m_Generation == 0)
                {
                    return WorldReplacementPrepareError::InvalidRegistry;
                }
                const std::size_t freeOccurrencesForComponent =
                    static_cast<std::size_t>(std::count(
                        actor.m_FreeComponentSlots.begin(),
                        actor.m_FreeComponentSlots.end(),
                        static_cast<std::uint32_t>(componentSlotIndex)));
                if (componentSlot.m_Component == nullptr)
                {
                    if (freeOccurrencesForComponent != 1)
                    {
                        return WorldReplacementPrepareError::InvalidRegistry;
                    }
                    continue;
                }
                if (freeOccurrencesForComponent != 0)
                {
                    return WorldReplacementPrepareError::InvalidRegistry;
                }

                ++actorComponentCount;
                ++componentCount;
                const ActorComponent& component = *componentSlot.m_Component;
                if (component.GetOwner() != &actor
                    || component.GetHandle() != ComponentHandle(
                        static_cast<std::uint32_t>(componentSlotIndex),
                        componentSlot.m_Generation))
                {
                    return WorldReplacementPrepareError::InvalidRegistry;
                }
            }
            if (actorComponentCount != actor.m_ComponentCount)
            {
                return WorldReplacementPrepareError::InvalidRegistry;
            }
            if (actor.m_FreeComponentSlots.size()
                != actor.m_ComponentSlots.size() - actorComponentCount)
            {
                return WorldReplacementPrepareError::InvalidRegistry;
            }
        }
        if (actorCount != level.m_ActorCount
            || level.m_FreeActorSlots.size()
                != level.m_ActorSlots.size() - actorCount)
        {
            return WorldReplacementPrepareError::InvalidRegistry;
        }

        const auto countObjectsWithId = [&level](SceneObjectId id)
        {
            std::size_t count = 0;
            for (const Level::ActorSlot& actorSlot : level.m_ActorSlots)
            {
                if (actorSlot.m_Actor == nullptr)
                {
                    continue;
                }
                if (actorSlot.m_Actor->GetSceneObjectId() == id)
                {
                    ++count;
                }
                for (const Actor::ComponentSlot& componentSlot
                    : actorSlot.m_Actor->m_ComponentSlots)
                {
                    if (componentSlot.m_Component != nullptr
                        && componentSlot.m_Component->GetSceneObjectId() == id)
                    {
                        ++count;
                    }
                }
            }
            return count;
        };

        for (const Level::ActorSlot& actorSlot : level.m_ActorSlots)
        {
            if (actorSlot.m_Actor == nullptr)
            {
                continue;
            }
            const Actor& actor = *actorSlot.m_Actor;
            if (!actor.GetSceneObjectId().IsValid()
                || countObjectsWithId(actor.GetSceneObjectId()) != 1)
            {
                return WorldReplacementPrepareError::InvalidIdentity;
            }
            for (const Actor::ComponentSlot& componentSlot
                : actor.m_ComponentSlots)
            {
                if (componentSlot.m_Component == nullptr)
                {
                    continue;
                }
                const SceneObjectId id =
                    componentSlot.m_Component->GetSceneObjectId();
                if (!id.IsValid() || countObjectsWithId(id) != 1)
                {
                    return WorldReplacementPrepareError::InvalidIdentity;
                }
            }
        }

        if (registry.m_LiveEntries.size() != actorCount + componentCount)
        {
            return WorldReplacementPrepareError::InvalidRegistry;
        }
        for (std::size_t slotIndex = 0;
             slotIndex < level.m_ActorSlots.size();
             ++slotIndex)
        {
            const Level::ActorSlot& slot = level.m_ActorSlots[slotIndex];
            if (slot.m_Actor == nullptr)
            {
                continue;
            }
            const Actor& actor = *slot.m_Actor;
            const ActorHandle actorHandle(
                static_cast<std::uint32_t>(slotIndex),
                slot.m_Generation);
            const auto actorEntry = registry.m_LiveEntries.find(
                actor.GetSceneObjectId());
            if (actorEntry == registry.m_LiveEntries.end()
                || actorEntry->second.m_Kind != SceneObjectKind::Actor
                || actorEntry->second.m_ActorHandle != actorHandle
                || actorEntry->second.m_ComponentHandle.IsValid())
            {
                return WorldReplacementPrepareError::InvalidRegistry;
            }

            for (std::size_t componentSlotIndex = 0;
                 componentSlotIndex < actor.m_ComponentSlots.size();
                 ++componentSlotIndex)
            {
                const Actor::ComponentSlot& componentSlot =
                    actor.m_ComponentSlots[componentSlotIndex];
                if (componentSlot.m_Component == nullptr)
                {
                    continue;
                }
                const ComponentHandle componentHandle(
                    static_cast<std::uint32_t>(componentSlotIndex),
                    componentSlot.m_Generation);
                const auto componentEntry = registry.m_LiveEntries.find(
                    componentSlot.m_Component->GetSceneObjectId());
                if (componentEntry == registry.m_LiveEntries.end()
                    || componentEntry->second.m_Kind
                        != SceneObjectKind::Component
                    || componentEntry->second.m_ActorHandle != actorHandle
                    || componentEntry->second.m_ComponentHandle
                        != componentHandle)
                {
                    return WorldReplacementPrepareError::InvalidRegistry;
                }
            }
        }
        for (const auto& [id, reservation] : registry.m_Reservations)
        {
            if (!id.IsValid()
                || (reservation.m_Kind != SceneObjectKind::Actor
                    && reservation.m_Kind != SceneObjectKind::Component)
                || reservation.m_bRestoreInFlight)
            {
                return WorldReplacementPrepareError::InvalidRegistry;
            }
            const auto live = registry.m_LiveEntries.find(id);
            if (live != registry.m_LiveEntries.end()
                && live->second.m_Kind != reservation.m_Kind)
            {
                return WorldReplacementPrepareError::InvalidRegistry;
            }
        }

        const auto hasDuplicateId = [](const std::vector<SceneObjectId>& order)
        {
            for (std::size_t left = 0; left < order.size(); ++left)
            {
                if (!order[left].IsValid())
                {
                    return true;
                }
                for (std::size_t right = left + 1;
                     right < order.size();
                     ++right)
                {
                    if (order[left] == order[right])
                    {
                        return true;
                    }
                }
            }
            return false;
        };
        if (registry.m_ActorAuthoredOrder.size() != actorCount
            || registry.m_ComponentAuthoredOrder.size() != componentCount
            || hasDuplicateId(registry.m_ActorAuthoredOrder)
            || hasDuplicateId(registry.m_ComponentAuthoredOrder))
        {
            return WorldReplacementPrepareError::InvalidAuthoredOrder;
        }
        for (SceneObjectId id : registry.m_ActorAuthoredOrder)
        {
            const auto found = registry.m_LiveEntries.find(id);
            if (found == registry.m_LiveEntries.end()
                || found->second.m_Kind != SceneObjectKind::Actor)
            {
                return WorldReplacementPrepareError::InvalidAuthoredOrder;
            }
        }
        for (SceneObjectId id : registry.m_ComponentAuthoredOrder)
        {
            const auto found = registry.m_LiveEntries.find(id);
            if (found == registry.m_LiveEntries.end()
                || found->second.m_Kind != SceneObjectKind::Component)
            {
                return WorldReplacementPrepareError::InvalidAuthoredOrder;
            }
        }

        for (const Level::ActorSlot& actorSlot : level.m_ActorSlots)
        {
            if (actorSlot.m_Actor == nullptr)
            {
                continue;
            }
            const Actor& actor = *actorSlot.m_Actor;
            if (actor.m_ComponentAuthoredOrder.size() != actor.m_ComponentCount)
            {
                return WorldReplacementPrepareError::InvalidAuthoredOrder;
            }
            for (std::size_t left = 0;
                 left < actor.m_ComponentAuthoredOrder.size();
                 ++left)
            {
                const ComponentHandle handle =
                    actor.m_ComponentAuthoredOrder[left];
                if (actor.ResolveComponent(handle) == nullptr)
                {
                    return WorldReplacementPrepareError::InvalidAuthoredOrder;
                }
                for (std::size_t right = left + 1;
                     right < actor.m_ComponentAuthoredOrder.size();
                     ++right)
                {
                    if (handle == actor.m_ComponentAuthoredOrder[right])
                    {
                        return WorldReplacementPrepareError::InvalidAuthoredOrder;
                    }
                }
            }

            std::size_t actorOrderProjectionIndex = 0;
            for (SceneObjectId id : registry.m_ComponentAuthoredOrder)
            {
                const auto found = registry.m_LiveEntries.find(id);
                if (found->second.m_ActorHandle != actor.GetHandle())
                {
                    continue;
                }
                if (actorOrderProjectionIndex
                        >= actor.m_ComponentAuthoredOrder.size()
                    || actor.ResolveComponent(
                        actor.m_ComponentAuthoredOrder[
                            actorOrderProjectionIndex])
                            ->GetSceneObjectId()
                        != id)
                {
                    return WorldReplacementPrepareError::InvalidAuthoredOrder;
                }
                ++actorOrderProjectionIndex;
            }
            if (actorOrderProjectionIndex
                != actor.m_ComponentAuthoredOrder.size())
            {
                return WorldReplacementPrepareError::InvalidAuthoredOrder;
            }

            std::size_t sceneComponentCount = 0;
            for (const Actor::ComponentSlot& componentSlot
                : actor.m_ComponentSlots)
            {
                if (dynamic_cast<const SceneComponent*>(
                        componentSlot.m_Component.get()) != nullptr)
                {
                    ++sceneComponentCount;
                }
            }
            const auto isOwnedSceneComponent = [&actor](
                const SceneComponent* candidate) noexcept
            {
                if (candidate == nullptr)
                {
                    return false;
                }
                return std::any_of(
                    actor.m_ComponentSlots.begin(),
                    actor.m_ComponentSlots.end(),
                    [candidate](const Actor::ComponentSlot& slot)
                    {
                        return slot.m_Component.get() == candidate;
                    });
            };
            if ((sceneComponentCount == 0 && actor.m_RootComponent != nullptr)
                || (sceneComponentCount != 0
                    && (actor.m_RootComponent == nullptr
                        || !isOwnedSceneComponent(actor.m_RootComponent)
                        || actor.m_RootComponent->GetOwner() != &actor
                        || actor.ResolveComponent(
                            actor.m_RootComponent->GetHandle())
                            != actor.m_RootComponent)))
            {
                return WorldReplacementPrepareError::InvalidRoot;
            }

            for (const Actor::ComponentSlot& componentSlot
                : actor.m_ComponentSlots)
            {
                const auto* component = dynamic_cast<const SceneComponent*>(
                    componentSlot.m_Component.get());
                if (component == nullptr)
                {
                    continue;
                }
                const SceneComponent* parent = component->GetAttachParent();
                if (component == actor.m_RootComponent && parent != nullptr)
                {
                    return WorldReplacementPrepareError::InvalidHierarchy;
                }
                if (parent != nullptr
                    && (parent == component
                        || !isOwnedSceneComponent(parent)
                        || parent->GetOwner() != &actor
                        || actor.ResolveComponent(parent->GetHandle()) != parent))
                {
                    return WorldReplacementPrepareError::InvalidHierarchy;
                }

                std::size_t occurrencesInParent = 0;
                if (parent != nullptr)
                {
                    for (std::size_t childIndex = 0;
                         childIndex < parent->GetAttachChildCount();
                         ++childIndex)
                    {
                        if (parent->GetAttachChild(childIndex) == component)
                        {
                            ++occurrencesInParent;
                        }
                    }
                    if (occurrencesInParent != 1)
                    {
                        return WorldReplacementPrepareError::InvalidHierarchy;
                    }
                }

                for (std::size_t childIndex = 0;
                     childIndex < component->GetAttachChildCount();
                     ++childIndex)
                {
                    const SceneComponent* child =
                        component->GetAttachChild(childIndex);
                    if (child == nullptr
                        || child == component
                        || !isOwnedSceneComponent(child)
                        || child->GetOwner() != &actor
                        || actor.ResolveComponent(child->GetHandle()) != child
                        || child->GetAttachParent() != component)
                    {
                        return WorldReplacementPrepareError::InvalidHierarchy;
                    }
                    for (std::size_t otherIndex = childIndex + 1;
                         otherIndex < component->GetAttachChildCount();
                         ++otherIndex)
                    {
                        if (child == component->GetAttachChild(otherIndex))
                        {
                            return WorldReplacementPrepareError::InvalidHierarchy;
                        }
                    }
                }

                const SceneComponent* ancestor = component;
                std::size_t remaining = sceneComponentCount;
                while (ancestor != nullptr && remaining != 0)
                {
                    ancestor = ancestor->GetAttachParent();
                    if (ancestor == component)
                    {
                        return WorldReplacementPrepareError::InvalidHierarchy;
                    }
                    --remaining;
                }
                if (ancestor != nullptr)
                {
                    return WorldReplacementPrepareError::InvalidHierarchy;
                }
            }
        }

        return WorldReplacementPrepareError::None;
    }
}
