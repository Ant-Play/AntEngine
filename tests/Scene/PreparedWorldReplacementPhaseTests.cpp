#include "Actor.h"
#include "ActorComponent.h"
#include "ActorTypeCatalog.h"
#include "PreparedWorldReplacement.h"
#include "SceneReflection.h"
#include "TypeRegistry.h"
#include "World.h"
#include "TestSupport/PreparedWorldReplacementTestAccess.h"

#include "Misc/Guid.h"

#include <catch_amalgamated.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <utility>

namespace
{
    using Ant::Scene::Actor;
    using Ant::Scene::ActorComponent;
    using Ant::Scene::ActorHandle;
    using Ant::Scene::PreparedWorldReplacementTestAccess;
    using Ant::Scene::SceneObjectId;
    using Ant::Scene::World;
    using Ant::Scene::WorldReplacementCommitStatus;

    enum class ReplacementPhaseProbe : std::uint8_t
    {
        Idle = 0,
        PermitArmed = 1,
        RetiringCallbacks = 2,
        PublishingExternal = 3,
        Swapping = 4,
        ActivatingCallbacks = 5,
        RetiredCleanup = 6,
        Finalizing = 7,
        Unobserved = 0xff,
    };

    enum class PhaseEvent : std::uint8_t
    {
        OldComponentEnd,
        OldActorEnd,
        OldUnregister,
        PublicationHook,
        VictimRegister,
        DoomedRegister,
        ObserverRegister,
        ObserverBegin,
        OldDestructor,
        DoomedUnregister,
        DoomedDestructor,
        VictimUnregister,
        VictimDestructor,
        HostObservedCommitReturn,
        HostFinalizedExternalState,
    };

    struct PhaseEventRecord final
    {
        PhaseEvent m_Event = PhaseEvent::OldComponentEnd;
        ReplacementPhaseProbe m_Phase = ReplacementPhaseProbe::Idle;
    };

    enum class FakeDocumentStage : std::uint8_t
    {
        Ready,
        Publishing,
    };

    // This deliberately remains a single trivially-copyable value. The hook's
    // publication is one prebuilt POD assignment: it cannot invoke an observer,
    // allocate, destroy an old payload, or reach a World through the fake seam.
    struct FakeExternalView final
    {
        std::uint32_t m_AssetGeneration = 0;
        std::uint32_t m_IdentityGeneration = 0;
        std::uint32_t m_LedgerGeneration = 0;
        std::uint32_t m_Epoch = 0;
        std::uint64_t m_CurrentStateId = 0;
        std::uint64_t m_SavedStateId = 0;
        std::uint64_t m_AcknowledgedWorldRevision = 0;
        FakeDocumentStage m_DocumentStage = FakeDocumentStage::Ready;

        bool operator==(const FakeExternalView&) const = default;
    };

    static_assert(std::is_trivially_copyable_v<FakeExternalView>);
    static_assert(std::is_trivially_destructible_v<FakeExternalView>);

    [[nodiscard]] SceneObjectId MakeSceneObjectId()
    {
        return SceneObjectId::Create(Ant::Guid::NewGuid()).GetValue();
    }

    struct PhasedPublicationState final
    {
        static constexpr std::size_t MaxEvents = 32;

        World* m_Destination = nullptr;
        const Ant::Reflection::TypeRegistry* m_AuthoritativeRegistry = nullptr;
        const Ant::Reflection::TypeRegistry* m_RejectedRegistry = nullptr;
        const Ant::Scene::ActorTypeCatalog* m_RejectedCatalog = nullptr;

        std::array<PhaseEventRecord, MaxEvents> m_Events{};
        std::size_t m_EventCount = 0;
        bool m_bEventOverflow = false;

        FakeExternalView m_OldView{
            .m_AssetGeneration = 10,
            .m_IdentityGeneration = 100,
            .m_LedgerGeneration = 1000,
            .m_Epoch = 4,
            .m_CurrentStateId = 4000,
            .m_SavedStateId = 4000,
            .m_AcknowledgedWorldRevision = 41,
            .m_DocumentStage = FakeDocumentStage::Ready,
        };
        FakeExternalView m_PreparedView{
            .m_AssetGeneration = 20,
            .m_IdentityGeneration = 200,
            .m_LedgerGeneration = 2000,
            .m_Epoch = 9,
            .m_CurrentStateId = 5000,
            .m_SavedStateId = 5000,
            .m_AcknowledgedWorldRevision = 0,
            .m_DocumentStage = FakeDocumentStage::Publishing,
        };
        FakeExternalView m_CurrentView = m_OldView;
        std::uint64_t m_PreReservedDirtyStateId = 5001;

        ActorHandle m_VictimPublishedHandle;
        SceneObjectId m_BeginMutationReservation;
        SceneObjectId m_PendingMutationReservation;
        SceneObjectId m_RetiredDestructorReservation;

        bool m_bAssetPermitArmed = true;
        bool m_bWorldCommitReturned = false;
        bool m_bProvisionalViewHeldAfterReturn = false;
        bool m_bFinalizationRanBeforeReturn = false;
        bool m_bFinalizationRan = false;

        std::size_t m_HookCount = 0;
        std::size_t m_OldViewMismatchCount = 0;
        std::size_t m_NewViewMismatchCount = 0;
        std::size_t m_OldOwnershipWriteRejectedCount = 0;
        std::size_t m_DocumentCommandBlockedCount = 0;
        std::size_t m_QueuedDocumentCommandCount = 0;
        std::size_t m_DrainedDocumentCommandCount = 0;

        // These are counters on the fake production seam. The phase value is
        // sampled separately through narrow test-only friend access.
        std::size_t m_ObserverCallbackCount = 0;
        std::size_t m_AllocationAttemptCount = 0;
        std::size_t m_PayloadDestructorCount = 0;
        std::size_t m_ProductionWorldAccessCount = 0;

        std::size_t m_ServiceRebindAttemptCount = 0;
        std::size_t m_ServiceRebindFailureCount = 0;
        bool m_bRetiredDestructorMutationRejected = false;
        bool m_bRetiredDestructorRevisionUnchanged = false;
        bool m_bDoomedDestroyAccepted = false;
        bool m_bVictimDestroyAcceptedDuringDrain = false;
        bool m_bBeginMutationAccepted = false;
        bool m_bPendingMutationAccepted = false;
        std::size_t m_InitialFlushRequestCount = 0;
        std::size_t m_RelatchRequestCount = 0;

        [[nodiscard]] ReplacementPhaseProbe GetPhase() const noexcept
        {
            return static_cast<ReplacementPhaseProbe>(
                PreparedWorldReplacementTestAccess::GetReplacementPhase(
                    *m_Destination));
        }

        void Record(PhaseEvent event) noexcept
        {
            if (m_EventCount == m_Events.size())
            {
                m_bEventOverflow = true;
                return;
            }
            m_Events[m_EventCount++] = PhaseEventRecord{
                .m_Event = event,
                .m_Phase = GetPhase(),
            };
        }

        // The cross-system hook uses this overload so its production-shaped
        // body never reads World state. A separate narrow test-only hook below
        // proves the engine phase in an independent commit.
        void RecordExternalPublication() noexcept
        {
            if (m_EventCount == m_Events.size())
            {
                m_bEventOverflow = true;
                return;
            }
            m_Events[m_EventCount++] = PhaseEventRecord{
                .m_Event = PhaseEvent::PublicationHook,
                .m_Phase = ReplacementPhaseProbe::Unobserved,
            };
        }

        void ObserveOldView() noexcept
        {
            if (!(m_CurrentView == m_OldView)
                || !m_bAssetPermitArmed
                || m_bWorldCommitReturned)
            {
                ++m_OldViewMismatchCount;
            }
        }

        void ObserveProvisionalNewView() noexcept
        {
            if (!(m_CurrentView == m_PreparedView)
                || !m_bAssetPermitArmed
                || m_bWorldCommitReturned)
            {
                ++m_NewViewMismatchCount;
            }
        }

        [[nodiscard]] bool TryOldOwnershipWrite() noexcept
        {
            if (m_bAssetPermitArmed)
            {
                ++m_OldOwnershipWriteRejectedCount;
                return false;
            }
            m_CurrentView.m_AssetGeneration = 999;
            return true;
        }

        [[nodiscard]] bool TryDocumentCommand() noexcept
        {
            if (m_bAssetPermitArmed)
            {
                ++m_DocumentCommandBlockedCount;
                ++m_QueuedDocumentCommandCount;
                return false;
            }
            return true;
        }

        void AttemptServiceRebind(World& world) noexcept
        {
            ++m_ServiceRebindAttemptCount;
            const std::uint64_t revisionBefore = world.GetMutationRevision();
            const Ant::Reflection::TypeRegistry* const registryBefore =
                world.GetTypeRegistry();
            const Ant::Scene::ActorTypeCatalog* const catalogBefore =
                world.GetActorTypeCatalog();

            world.SetTypeRegistry(m_RejectedRegistry);
            const bool bCatalogAccepted =
                world.SetActorTypeCatalog(m_RejectedCatalog);

            if (world.GetMutationRevision() != revisionBefore
                || world.GetTypeRegistry() != registryBefore
                || world.GetActorTypeCatalog() != catalogBefore
                || registryBefore != m_AuthoritativeRegistry
                || catalogBefore != nullptr
                || bCatalogAccepted)
            {
                ++m_ServiceRebindFailureCount;
            }
        }

        void PublishProvisionalView() noexcept
        {
            ++m_HookCount;
            m_CurrentView = m_PreparedView;
        }

        void FinalizeAfterWorldReturn(
            const Ant::Scene::WorldReplacementResult& receipt) noexcept
        {
            m_bFinalizationRanBeforeReturn = !m_bWorldCommitReturned;
            m_CurrentView.m_AcknowledgedWorldRevision =
                receipt.m_PublishedMutationRevision;
            if (receipt.m_bAuthoredMutationDuringActivation)
            {
                m_CurrentView.m_CurrentStateId = m_PreReservedDirtyStateId;
            }
            m_CurrentView.m_DocumentStage = FakeDocumentStage::Ready;
            m_bAssetPermitArmed = false;
            m_DrainedDocumentCommandCount += m_QueuedDocumentCommandCount;
            m_QueuedDocumentCommandCount = 0;
            m_bFinalizationRan = true;
            Record(PhaseEvent::HostFinalizedExternalState);
        }
    };

    void PublishPhasedExternalState(void* context) noexcept
    {
        auto& state = *static_cast<PhasedPublicationState*>(context);
        state.RecordExternalPublication();
        state.PublishProvisionalView();
    }

    struct TestOnlyPublicationPhaseProbe final
    {
        World* m_World = nullptr;
        ReplacementPhaseProbe m_ObservedPhase =
            ReplacementPhaseProbe::Unobserved;
        std::size_t m_InvokeCount = 0;
    };

    void ObservePublicationPhaseForTest(void* context) noexcept
    {
        auto& probe = *static_cast<TestOnlyPublicationPhaseProbe*>(context);
        ++probe.m_InvokeCount;
        probe.m_ObservedPhase = static_cast<ReplacementPhaseProbe>(
            PreparedWorldReplacementTestAccess::GetReplacementPhase(
                *probe.m_World));
    }

    class OldViewComponent final : public ActorComponent
    {
    public:
        explicit OldViewComponent(PhasedPublicationState& state) noexcept
            : m_State(state)
        {
        }

    protected:
        void OnOwnerEndPlay() override
        {
            m_State.Record(PhaseEvent::OldComponentEnd);
            m_State.ObserveOldView();
            (void)m_State.TryOldOwnershipWrite();
            m_State.ObserveOldView();
        }

        void OnUnregister() override
        {
            m_State.Record(PhaseEvent::OldUnregister);
            m_State.ObserveOldView();
            (void)m_State.TryOldOwnershipWrite();
            m_State.ObserveOldView();
        }

    private:
        PhasedPublicationState& m_State;
    };

    class OldViewActor final : public Actor
    {
    public:
        OldViewActor(
            std::string name,
            PhasedPublicationState& state) noexcept
            : Actor(std::move(name))
            , m_State(state)
        {
        }

        ~OldViewActor() noexcept override
        {
            m_State.Record(PhaseEvent::OldDestructor);
            const std::uint64_t revisionBefore =
                m_State.m_Destination->GetMutationRevision();
            m_State.m_bRetiredDestructorMutationRejected =
                !m_State.m_Destination->ReserveSceneObjectId(
                    m_State.m_RetiredDestructorReservation);
            m_State.m_bRetiredDestructorRevisionUnchanged =
                m_State.m_Destination->GetMutationRevision() == revisionBefore;
        }

    protected:
        void OnEndPlay() override
        {
            m_State.Record(PhaseEvent::OldActorEnd);
            m_State.ObserveOldView();
            m_State.AttemptServiceRebind(*m_State.m_Destination);
        }

    private:
        PhasedPublicationState& m_State;
    };

    class VictimActor final : public Actor
    {
    public:
        VictimActor(
            std::string name,
            PhasedPublicationState& state) noexcept
            : Actor(std::move(name))
            , m_State(state)
        {
        }

        ~VictimActor() noexcept override
        {
            m_State.Record(PhaseEvent::VictimDestructor);
        }

    private:
        PhasedPublicationState& m_State;
    };

    class VictimComponent final : public ActorComponent
    {
    public:
        explicit VictimComponent(PhasedPublicationState& state) noexcept
            : m_State(state)
        {
        }

    protected:
        void OnRegister() override
        {
            m_State.Record(PhaseEvent::VictimRegister);
            m_State.ObserveProvisionalNewView();
            m_State.m_VictimPublishedHandle = GetOwner()->GetHandle();
            (void)m_State.TryDocumentCommand();
        }

        void OnUnregister() override
        {
            m_State.Record(PhaseEvent::VictimUnregister);
            m_State.ObserveProvisionalNewView();
            (void)m_State.TryDocumentCommand();
        }

    private:
        PhasedPublicationState& m_State;
    };

    class DoomedActor final : public Actor
    {
    public:
        DoomedActor(
            std::string name,
            PhasedPublicationState& state) noexcept
            : Actor(std::move(name))
            , m_State(state)
        {
        }

        ~DoomedActor() noexcept override
        {
            m_State.Record(PhaseEvent::DoomedDestructor);
        }

    private:
        PhasedPublicationState& m_State;
    };

    class DoomedComponent final : public ActorComponent
    {
    public:
        explicit DoomedComponent(PhasedPublicationState& state) noexcept
            : m_State(state)
        {
        }

    protected:
        void OnRegister() override
        {
            m_State.Record(PhaseEvent::DoomedRegister);
            m_State.ObserveProvisionalNewView();
            (void)m_State.TryDocumentCommand();

            World* const world = GetOwner()->GetWorld();
            m_State.m_bDoomedDestroyAccepted =
                world->DestroyActor(GetOwner()->GetHandle());
            world->ProcessPendingDestroy();
            ++m_State.m_InitialFlushRequestCount;
            world->EndFrame();
            ++m_State.m_InitialFlushRequestCount;
        }

        void OnUnregister() override
        {
            m_State.Record(PhaseEvent::DoomedUnregister);
            m_State.ObserveProvisionalNewView();
            (void)m_State.TryDocumentCommand();

            World* const world = GetOwner()->GetWorld();
            m_State.m_bPendingMutationAccepted =
                world->ReserveSceneObjectId(
                    m_State.m_PendingMutationReservation);
            m_State.m_bVictimDestroyAcceptedDuringDrain =
                world->DestroyActor(m_State.m_VictimPublishedHandle);
            world->ProcessPendingDestroy();
            ++m_State.m_RelatchRequestCount;
            world->EndFrame();
            ++m_State.m_RelatchRequestCount;
        }

    private:
        PhasedPublicationState& m_State;
    };

    class NewObserverComponent final : public ActorComponent
    {
    public:
        explicit NewObserverComponent(PhasedPublicationState& state) noexcept
            : m_State(state)
        {
        }

    protected:
        void OnRegister() override
        {
            m_State.Record(PhaseEvent::ObserverRegister);
            m_State.ObserveProvisionalNewView();
            (void)m_State.TryDocumentCommand();
            m_State.AttemptServiceRebind(*GetOwner()->GetWorld());
        }

    private:
        PhasedPublicationState& m_State;
    };

    class NewObserverActor final : public Actor
    {
    public:
        NewObserverActor(
            std::string name,
            PhasedPublicationState& state) noexcept
            : Actor(std::move(name))
            , m_State(state)
        {
        }

    protected:
        void OnBeginPlay() override
        {
            m_State.Record(PhaseEvent::ObserverBegin);
            m_State.ObserveProvisionalNewView();
            (void)m_State.TryDocumentCommand();
            m_State.m_bBeginMutationAccepted =
                GetWorld()->ReserveSceneObjectId(
                    m_State.m_BeginMutationReservation);
        }

    private:
        PhasedPublicationState& m_State;
    };

    [[nodiscard]] const Ant::Scene::WorldActorHandleRemap* FindRemap(
        const Ant::Scene::WorldReplacementResult& result,
        ActorHandle stagingHandle) noexcept
    {
        for (const Ant::Scene::WorldActorHandleRemap& remap
            : result.m_HandleRemaps)
        {
            if (remap.m_StagingHandle == stagingHandle)
            {
                return &remap;
            }
        }
        return nullptr;
    }

    [[nodiscard]] Ant::Scene::WorldReplacementResult CommitAndFinalizeExternal(
        World& destination,
        Ant::Scene::WorldReplacementCommitPermit&& permit,
        PhasedPublicationState& state) noexcept
    {
        const Ant::Scene::WorldReplacementPublicationHook hook{
            .m_Context = &state,
            .m_Invoke = &PublishPhasedExternalState,
        };
        Ant::Scene::WorldReplacementResult result =
            destination.CommitPreparedReplacement(std::move(permit), hook);

        state.m_bProvisionalViewHeldAfterReturn =
            result.m_bPublished
            && state.m_bAssetPermitArmed
            && state.m_CurrentView == state.m_PreparedView
            && !state.m_bFinalizationRan;
        state.m_bWorldCommitReturned = true;
        state.Record(PhaseEvent::HostObservedCommitReturn);
        state.FinalizeAfterWorldReturn(result);
        return result;
    }

    enum class AuthoredActivationMode : std::uint8_t
    {
        TransientOnly,
        BeginMutation,
        PendingDestroyMutation,
        SerializedPropertyMutation,
    };

    struct AuthoredActivationState final
    {
        AuthoredActivationMode m_Mode =
            AuthoredActivationMode::TransientOnly;
        SceneObjectId m_Reservation = MakeSceneObjectId();
        bool m_bDestroyAccepted = false;
        bool m_bMutationAccepted = false;
        ReplacementPhaseProbe m_MutationPhase = ReplacementPhaseProbe::Idle;
    };

    class AuthoredActivationComponent final : public ActorComponent
    {
    public:
        explicit AuthoredActivationComponent(
            AuthoredActivationState& state) noexcept
            : m_State(state)
        {
        }

    protected:
        void OnRegister() override
        {
            World* const world = GetOwner()->GetWorld();
            if (m_State.m_Mode
                == AuthoredActivationMode::PendingDestroyMutation)
            {
                m_State.m_bDestroyAccepted =
                    world->DestroyActor(GetOwner()->GetHandle());
            }
            world->ProcessPendingDestroy();
            world->EndFrame();
        }

        void OnUnregister() override
        {
            if (m_State.m_Mode
                != AuthoredActivationMode::PendingDestroyMutation)
            {
                return;
            }
            World* const world = GetOwner()->GetWorld();
            m_State.m_MutationPhase =
                static_cast<ReplacementPhaseProbe>(
                    PreparedWorldReplacementTestAccess::GetReplacementPhase(
                        *world));
            m_State.m_bMutationAccepted =
                world->ReserveSceneObjectId(m_State.m_Reservation);
        }

    private:
        AuthoredActivationState& m_State;
    };

    class AuthoredActivationActor final : public Actor
    {
    public:
        AuthoredActivationActor(
            std::string name,
            AuthoredActivationState& state) noexcept
            : Actor(std::move(name))
            , m_State(state)
        {
        }

    protected:
        void OnBeginPlay() override
        {
            if (m_State.m_Mode
                == AuthoredActivationMode::SerializedPropertyMutation)
            {
                m_State.m_MutationPhase =
                    static_cast<ReplacementPhaseProbe>(
                        PreparedWorldReplacementTestAccess::GetReplacementPhase(
                            *GetWorld()));
                const std::uint64_t before = GetWorld()->GetMutationRevision();
                SetDebugLabel("Activated authored property");
                m_State.m_bMutationAccepted =
                    GetDebugLabel() == "Activated authored property"
                    && GetWorld()->GetMutationRevision() == before + 1;
                return;
            }
            if (m_State.m_Mode != AuthoredActivationMode::BeginMutation)
            {
                return;
            }
            m_State.m_MutationPhase =
                static_cast<ReplacementPhaseProbe>(
                    PreparedWorldReplacementTestAccess::GetReplacementPhase(
                        *GetWorld()));
            m_State.m_bMutationAccepted =
                GetWorld()->ReserveSceneObjectId(m_State.m_Reservation);
        }

    private:
        AuthoredActivationState& m_State;
    };

    struct AuthoredActivationCaseResult final
    {
        bool m_bPublished = false;
        bool m_bAuthoredMutation = false;
        bool m_bReceiptMatchesWorld = false;
        bool m_bFollowupPreflightAccepted = false;
        bool m_bDestroyAccepted = false;
        bool m_bMutationAccepted = false;
        std::uint64_t m_RevisionDelta = 0;
        ReplacementPhaseProbe m_MutationPhase = ReplacementPhaseProbe::Idle;
    };

    struct RetirementAuthoredPropertyState final
    {
        bool m_bCallbackEntered = false;
        bool m_bAdvancedExactlyOnce = false;
        ReplacementPhaseProbe m_Phase = ReplacementPhaseProbe::Idle;
    };

    class RetirementAuthoredPropertyActor final : public Actor
    {
    public:
        RetirementAuthoredPropertyActor(
            std::string name,
            RetirementAuthoredPropertyState& state)
            : Actor(std::move(name))
            , m_State(state)
        {
        }

    protected:
        void OnEndPlay() override
        {
            m_State.m_bCallbackEntered = true;
            m_State.m_Phase = static_cast<ReplacementPhaseProbe>(
                PreparedWorldReplacementTestAccess::GetReplacementPhase(
                    *GetWorld()));
            const std::uint64_t before = GetWorld()->GetMutationRevision();
            SetDebugLabel("Retired authored property");
            m_State.m_bAdvancedExactlyOnce =
                GetDebugLabel() == "Retired authored property"
                && GetWorld()->GetMutationRevision() == before + 1;
        }

    private:
        RetirementAuthoredPropertyState& m_State;
    };

    [[nodiscard]] AuthoredActivationCaseResult RunAuthoredActivationCase(
        AuthoredActivationMode mode)
    {
        AuthoredActivationState state{
            .m_Mode = mode,
        };
        World destination;
        destination.BeginPlay();
        World staging(Ant::Scene::WorldLifecycleMode::Deferred);
        const ActorHandle candidateHandle =
            staging.SpawnActor<AuthoredActivationActor>(
                "Activation candidate",
                state);
        Actor* const candidate = staging.ResolveActor(candidateHandle);
        if (candidate == nullptr)
        {
            return {};
        }
        state.m_Reservation = candidate->GetSceneObjectId();
        candidate->AddComponent<AuthoredActivationComponent>(state);

        auto preparation = destination.PrepareReplacement(std::move(staging));
        if (!preparation.HasValue())
        {
            return {};
        }
        auto preflight = destination.PreflightPreparedReplacement(
            std::move(preparation.GetValue()));
        if (!preflight.HasValue())
        {
            return {};
        }
        const std::uint64_t acceptedRevision =
            destination.GetMutationRevision();
        Ant::Scene::WorldReplacementResult result =
            destination.CommitPreparedReplacement(
                std::move(preflight.GetValue()),
                Ant::Scene::WorldReplacementPublicationHook::NoOp());

        bool bFollowupAccepted = false;
        World followup(Ant::Scene::WorldLifecycleMode::Deferred);
        if (followup.SpawnActor("Followup candidate").IsValid())
        {
            auto nextPreparation =
                destination.PrepareReplacement(std::move(followup));
            if (nextPreparation.HasValue())
            {
                auto nextPreflight = destination.PreflightPreparedReplacement(
                    std::move(nextPreparation.GetValue()));
                if (nextPreflight.HasValue())
                {
                    bFollowupAccepted = true;
                    nextPreflight.GetValue().Abort();
                }
            }
        }

        return AuthoredActivationCaseResult{
            .m_bPublished = result.m_Status
                    == WorldReplacementCommitStatus::Published
                && result.m_bPublished,
            .m_bAuthoredMutation =
                result.m_bAuthoredMutationDuringActivation,
            .m_bReceiptMatchesWorld =
                result.m_PublishedMutationRevision
                == destination.GetMutationRevision(),
            .m_bFollowupPreflightAccepted = bFollowupAccepted,
            .m_bDestroyAccepted = state.m_bDestroyAccepted,
            .m_bMutationAccepted = state.m_bMutationAccepted,
            .m_RevisionDelta =
                result.m_PublishedMutationRevision - acceptedRevision,
            .m_MutationPhase = state.m_MutationPhase,
        };
    }
}

TEST_CASE(
    "Prepared replacement phases atomically publish a fake Asset and document view",
    "[Scene][Authoring][PreparedReplacement][Commit][Phase][CrossSystem]")
{
    Ant::Reflection::TypeRegistry authoritativeRegistry;
    REQUIRE(Ant::Scene::RegisterSceneReflection(authoritativeRegistry)
        .m_bSuccess);
    REQUIRE(authoritativeRegistry.Freeze().m_bSuccess);
    Ant::Reflection::TypeRegistry rejectedRegistry;
    Ant::Scene::ActorTypeCatalog rejectedCatalog;
    REQUIRE(rejectedCatalog.Freeze(authoritativeRegistry).m_bSuccess);

    PhasedPublicationState state{
        .m_AuthoritativeRegistry = &authoritativeRegistry,
        .m_RejectedRegistry = &rejectedRegistry,
        .m_RejectedCatalog = &rejectedCatalog,
    };

    World destination;
    state.m_Destination = &destination;
    destination.SetTypeRegistry(&authoritativeRegistry);
    const ActorHandle oldHandle = destination.SpawnActor<OldViewActor>(
        "Old view",
        state);
    Actor* const oldActor = destination.ResolveActor(oldHandle);
    REQUIRE(oldActor != nullptr);
    oldActor->AddComponent<OldViewComponent>(state);
    destination.BeginPlay();

    World staging(Ant::Scene::WorldLifecycleMode::Deferred);
    staging.SetTypeRegistry(&authoritativeRegistry);

    const ActorHandle victimStagingHandle =
        staging.SpawnActor<VictimActor>("Relatch victim", state);
    Actor* const victim = staging.ResolveActor(victimStagingHandle);
    REQUIRE(victim != nullptr);
    victim->AddComponent<VictimComponent>(state);

    const ActorHandle doomedStagingHandle =
        staging.SpawnActor<DoomedActor>("Destroy on register", state);
    Actor* const doomed = staging.ResolveActor(doomedStagingHandle);
    REQUIRE(doomed != nullptr);
    doomed->AddComponent<DoomedComponent>(state);

    const ActorHandle observerStagingHandle =
        staging.SpawnActor<NewObserverActor>("New view observer", state);
    Actor* const observer = staging.ResolveActor(observerStagingHandle);
    REQUIRE(observer != nullptr);
    observer->AddComponent<NewObserverComponent>(state);

    // Reservations are authored-ID leases, so each mutation probe targets an
    // ID that is live at its exact callback. If the phase gate were absent,
    // every Reserve below would otherwise be a valid operation.
    state.m_BeginMutationReservation = observer->GetSceneObjectId();
    state.m_PendingMutationReservation = victim->GetSceneObjectId();
    state.m_RetiredDestructorReservation = doomed->GetSceneObjectId();

    auto preparation = destination.PrepareReplacement(std::move(staging));
    REQUIRE(preparation.HasValue());

    // Successful Prepare has rebound this pre-held reference to the token's
    // private frozen owner. The moved-from source is a separate consumed
    // sentinel; both reject service rebinding without advancing revision.
    World* const privateOwner = observer->GetWorld();
    REQUIRE(privateOwner != nullptr);
    REQUIRE(privateOwner != &destination);
    REQUIRE(privateOwner != &staging);
    state.AttemptServiceRebind(*privateOwner);
    state.AttemptServiceRebind(staging);
    CHECK(privateOwner->GetTypeRegistry() == &authoritativeRegistry);
    CHECK(privateOwner->GetActorTypeCatalog() == nullptr);
    CHECK(staging.GetTypeRegistry() == &authoritativeRegistry);
    CHECK(staging.GetActorTypeCatalog() == nullptr);

    auto preflight = destination.PreflightPreparedReplacement(
        std::move(preparation.GetValue()));
    REQUIRE(preflight.HasValue());
    const std::uint64_t acceptedRevision = destination.GetMutationRevision();

    Ant::Scene::WorldReplacementResult result = CommitAndFinalizeExternal(
        destination,
        std::move(preflight.GetValue()),
        state);

    REQUIRE(result.m_Status == WorldReplacementCommitStatus::Published);
    REQUIRE(result.m_bPublished);
    CHECK(result.m_PublishedMutationRevision
        == destination.GetMutationRevision());
    CHECK(result.m_PublishedMutationRevision == acceptedRevision + 5);
    CHECK(result.m_bAuthoredMutationDuringActivation);

    REQUIRE(result.m_HandleRemaps.size() == 3);
    const auto* const victimRemap = FindRemap(result, victimStagingHandle);
    const auto* const doomedRemap = FindRemap(result, doomedStagingHandle);
    const auto* const observerRemap = FindRemap(result, observerStagingHandle);
    REQUIRE(victimRemap != nullptr);
    REQUIRE(doomedRemap != nullptr);
    REQUIRE(observerRemap != nullptr);
    CHECK(destination.ResolveActor(victimRemap->m_PublishedHandle) == nullptr);
    CHECK(destination.ResolveActor(doomedRemap->m_PublishedHandle) == nullptr);
    CHECK(destination.ResolveActor(observerRemap->m_PublishedHandle)
        == observer);
    CHECK(destination.ResolveActor(oldHandle) == nullptr);
    CHECK(destination.ResolveActor(victimStagingHandle) == nullptr);
    CHECK(destination.ResolveActor(doomedStagingHandle) == nullptr);
    CHECK(destination.ResolveActor(observerStagingHandle) == nullptr);
    CHECK(staging.GetActorCount() == 0);

    constexpr std::array expectedEvents{
        PhaseEvent::OldComponentEnd,
        PhaseEvent::OldActorEnd,
        PhaseEvent::OldUnregister,
        PhaseEvent::PublicationHook,
        PhaseEvent::VictimRegister,
        PhaseEvent::DoomedRegister,
        PhaseEvent::ObserverRegister,
        PhaseEvent::ObserverBegin,
        PhaseEvent::OldDestructor,
        PhaseEvent::DoomedUnregister,
        PhaseEvent::DoomedDestructor,
        PhaseEvent::VictimUnregister,
        PhaseEvent::VictimDestructor,
        PhaseEvent::HostObservedCommitReturn,
        PhaseEvent::HostFinalizedExternalState,
    };
    constexpr std::array expectedPhases{
        ReplacementPhaseProbe::RetiringCallbacks,
        ReplacementPhaseProbe::RetiringCallbacks,
        ReplacementPhaseProbe::RetiringCallbacks,
        ReplacementPhaseProbe::Unobserved,
        ReplacementPhaseProbe::ActivatingCallbacks,
        ReplacementPhaseProbe::ActivatingCallbacks,
        ReplacementPhaseProbe::ActivatingCallbacks,
        ReplacementPhaseProbe::ActivatingCallbacks,
        ReplacementPhaseProbe::RetiredCleanup,
        ReplacementPhaseProbe::ActivatingCallbacks,
        ReplacementPhaseProbe::ActivatingCallbacks,
        ReplacementPhaseProbe::ActivatingCallbacks,
        ReplacementPhaseProbe::ActivatingCallbacks,
        ReplacementPhaseProbe::Idle,
        ReplacementPhaseProbe::Idle,
    };
    STATIC_REQUIRE(expectedEvents.size() == expectedPhases.size());
    REQUIRE_FALSE(state.m_bEventOverflow);
    REQUIRE(state.m_EventCount == expectedEvents.size());
    for (std::size_t index = 0; index < expectedEvents.size(); ++index)
    {
        CAPTURE(index);
        CHECK(state.m_Events[index].m_Event == expectedEvents[index]);
        CHECK(state.m_Events[index].m_Phase == expectedPhases[index]);
        if (state.m_Events[index].m_Phase
            != ReplacementPhaseProbe::Unobserved)
        {
            CHECK(state.m_Events[index].m_Phase
                != ReplacementPhaseProbe::Swapping);
            CHECK(state.m_Events[index].m_Phase
                != ReplacementPhaseProbe::Finalizing);
        }
    }

    CHECK(state.m_HookCount == 1);
    CHECK(state.m_OldViewMismatchCount == 0);
    CHECK(state.m_NewViewMismatchCount == 0);
    CHECK(state.m_OldOwnershipWriteRejectedCount == 2);
    CHECK(state.m_DocumentCommandBlockedCount == 6);
    CHECK(state.m_QueuedDocumentCommandCount == 0);
    CHECK(state.m_DrainedDocumentCommandCount == 6);
    CHECK(state.m_ObserverCallbackCount == 0);
    CHECK(state.m_AllocationAttemptCount == 0);
    CHECK(state.m_PayloadDestructorCount == 0);
    CHECK(state.m_ProductionWorldAccessCount == 0);

    CHECK(state.m_bDoomedDestroyAccepted);
    CHECK(state.m_bVictimDestroyAcceptedDuringDrain);
    CHECK(state.m_bBeginMutationAccepted);
    CHECK(state.m_bPendingMutationAccepted);
    CHECK(state.m_InitialFlushRequestCount == 2);
    CHECK(state.m_RelatchRequestCount == 2);
    CHECK(state.m_bRetiredDestructorMutationRejected);
    CHECK(state.m_bRetiredDestructorRevisionUnchanged);
    CHECK_FALSE(destination.IsSceneObjectIdReserved(
        state.m_RetiredDestructorReservation));

    CHECK(state.m_ServiceRebindAttemptCount == 4);
    CHECK(state.m_ServiceRebindFailureCount == 0);
    CHECK(destination.GetTypeRegistry() == &authoritativeRegistry);
    CHECK(destination.GetActorTypeCatalog() == nullptr);
    CHECK(staging.GetTypeRegistry() == &authoritativeRegistry);
    CHECK(staging.GetActorTypeCatalog() == nullptr);

    CHECK(state.m_bProvisionalViewHeldAfterReturn);
    CHECK_FALSE(state.m_bFinalizationRanBeforeReturn);
    CHECK(state.m_bFinalizationRan);
    CHECK_FALSE(state.m_bAssetPermitArmed);
    CHECK(state.m_CurrentView.m_DocumentStage
        == FakeDocumentStage::Ready);
    CHECK(state.m_CurrentView.m_CurrentStateId
        == state.m_PreReservedDirtyStateId);
    CHECK(state.m_CurrentView.m_SavedStateId
        == state.m_PreparedView.m_SavedStateId);
    CHECK(state.m_CurrentView.m_AcknowledgedWorldRevision
        == result.m_PublishedMutationRevision);
    CHECK(static_cast<ReplacementPhaseProbe>(
        PreparedWorldReplacementTestAccess::GetReplacementPhase(destination))
        == ReplacementPhaseProbe::Idle);
}

TEST_CASE(
    "Prepared replacement invokes its publication hook only in PublishingExternal",
    "[Scene][Authoring][PreparedReplacement][Commit][Phase][TestProbe]")
{
    World destination;
    REQUIRE(destination.SpawnActor("Old").IsValid());
    World staging(Ant::Scene::WorldLifecycleMode::Deferred);
    REQUIRE(staging.SpawnActor("New").IsValid());

    auto preparation = destination.PrepareReplacement(std::move(staging));
    REQUIRE(preparation.HasValue());
    auto preflight = destination.PreflightPreparedReplacement(
        std::move(preparation.GetValue()));
    REQUIRE(preflight.HasValue());

    TestOnlyPublicationPhaseProbe probe{
        .m_World = &destination,
    };
    const Ant::Scene::WorldReplacementPublicationHook hook{
        .m_Context = &probe,
        .m_Invoke = &ObservePublicationPhaseForTest,
    };
    const Ant::Scene::WorldReplacementResult result =
        destination.CommitPreparedReplacement(
            std::move(preflight.GetValue()),
            hook);

    REQUIRE(result.m_Status == WorldReplacementCommitStatus::Published);
    CHECK(result.m_bPublished);
    CHECK(probe.m_InvokeCount == 1);
    CHECK(probe.m_ObservedPhase
        == ReplacementPhaseProbe::PublishingExternal);
    CHECK(static_cast<ReplacementPhaseProbe>(
        PreparedWorldReplacementTestAccess::GetReplacementPhase(destination))
        == ReplacementPhaseProbe::Idle);
}

TEST_CASE(
    "Prepared replacement receipt classifies activation-authored World mutations",
    "[Scene][Authoring][PreparedReplacement][Commit][Phase][Revision]")
{
    SECTION("transient-only activation does not author a mutation")
    {
        const AuthoredActivationCaseResult result =
            RunAuthoredActivationCase(
                AuthoredActivationMode::TransientOnly);

        REQUIRE(result.m_bPublished);
        CHECK_FALSE(result.m_bAuthoredMutation);
        CHECK(result.m_bReceiptMatchesWorld);
        CHECK(result.m_RevisionDelta == 1);
        CHECK_FALSE(result.m_bDestroyAccepted);
        CHECK_FALSE(result.m_bMutationAccepted);
        CHECK(result.m_bFollowupPreflightAccepted);
    }

    SECTION("Begin callback structural mutation is authored")
    {
        const AuthoredActivationCaseResult result =
            RunAuthoredActivationCase(
                AuthoredActivationMode::BeginMutation);

        REQUIRE(result.m_bPublished);
        CHECK(result.m_bAuthoredMutation);
        CHECK(result.m_bReceiptMatchesWorld);
        CHECK(result.m_RevisionDelta == 2);
        CHECK_FALSE(result.m_bDestroyAccepted);
        CHECK(result.m_bMutationAccepted);
        CHECK(result.m_MutationPhase
            == ReplacementPhaseProbe::ActivatingCallbacks);
        CHECK(result.m_bFollowupPreflightAccepted);
    }

    SECTION("pending-destroy callback mutation is authored during second drain")
    {
        const AuthoredActivationCaseResult result =
            RunAuthoredActivationCase(
                AuthoredActivationMode::PendingDestroyMutation);

        REQUIRE(result.m_bPublished);
        CHECK(result.m_bAuthoredMutation);
        CHECK(result.m_bReceiptMatchesWorld);
        CHECK(result.m_RevisionDelta == 3);
        CHECK(result.m_bDestroyAccepted);
        CHECK(result.m_bMutationAccepted);
        CHECK(result.m_MutationPhase
            == ReplacementPhaseProbe::ActivatingCallbacks);
        CHECK(result.m_bFollowupPreflightAccepted);
    }

    SECTION("serialized property mutation during activation is authored")
    {
        const AuthoredActivationCaseResult result =
            RunAuthoredActivationCase(
                AuthoredActivationMode::SerializedPropertyMutation);

        REQUIRE(result.m_bPublished);
        CHECK(result.m_bAuthoredMutation);
        CHECK(result.m_bReceiptMatchesWorld);
        CHECK(result.m_RevisionDelta == 2);
        CHECK(result.m_bMutationAccepted);
        CHECK(result.m_MutationPhase
            == ReplacementPhaseProbe::ActivatingCallbacks);
        CHECK(result.m_bFollowupPreflightAccepted);
    }
}

TEST_CASE(
    "Retirement serialized authored writes advance revision without activation classification",
    "[Scene][Authoring][PreparedReplacement][Task4][AuthoredRevision][Retirement]")
{
    RetirementAuthoredPropertyState state;
    World destination;
    const ActorHandle retiredHandle =
        destination.SpawnActor<RetirementAuthoredPropertyActor>(
            "Retirement authored",
            state);
    REQUIRE(retiredHandle.IsValid());
    destination.BeginPlay();

    World staging(Ant::Scene::WorldLifecycleMode::Deferred);
    REQUIRE(staging.SpawnActor("Replacement").IsValid());
    auto preparation = destination.PrepareReplacement(std::move(staging));
    REQUIRE(preparation.HasValue());
    auto preflight = destination.PreflightPreparedReplacement(
        std::move(preparation.GetValue()));
    REQUIRE(preflight.HasValue());
    const std::uint64_t before = destination.GetMutationRevision();

    const Ant::Scene::WorldReplacementResult result =
        destination.CommitPreparedReplacement(
            std::move(preflight.GetValue()),
            Ant::Scene::WorldReplacementPublicationHook::NoOp());

    REQUIRE(result.m_Status == WorldReplacementCommitStatus::Published);
    CHECK(result.m_bPublished);
    CHECK(state.m_bCallbackEntered);
    CHECK(state.m_bAdvancedExactlyOnce);
    CHECK(state.m_Phase == ReplacementPhaseProbe::RetiringCallbacks);
    CHECK_FALSE(result.m_bAuthoredMutationDuringActivation);
    CHECK(result.m_PublishedMutationRevision == before + 2);
    CHECK(result.m_PublishedMutationRevision
        == destination.GetMutationRevision());
}
