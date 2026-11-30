#include "Actor.h"
#include "ActorTypeCatalog.h"
#include "Memory/Memory.h"
#include "Misc/Guid.h"
#include "SceneComponent.h"
#include "SceneReflection.h"
#include "PropertyInfo.h"
#include "TypeInfo.h"
#include "TypeRegistry.h"
#include "World.h"
#include "WorldAuthoringSnapshot.h"
#include "WorldMutationBatch.h"
#include "TestSupport/PreparedWorldReplacementTestAccess.h"
#include "TestSupport/WorldAuthoringSnapshotTestAccess.h"
#include "TestSupport/WorldMutationBatchTestAccess.h"
#include "PreparedSceneObjectReferenceAccessBridge.h"
#include "TestSupport/PreparedSceneObjectReferenceAccessTestAccess.h"

#include <array>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <new>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>


namespace
{
    thread_local bool g_bFailAllGlobalAllocations = false;
    thread_local std::size_t g_GlobalNewAttemptCount = 0;
    thread_local std::size_t g_FailGlobalAllocationCountdown = 0;

    struct StageEntryCountdownState final
    {
        std::size_t m_RemainingOrdinal = 0;
        std::size_t m_InvocationCount = 0;
    };

    void RestoreFaultCountdownAtStageEntry(void* context) noexcept
    {
        auto& state = *static_cast<StageEntryCountdownState*>(context);
        ++state.m_InvocationCount;
        g_FailGlobalAllocationCountdown = state.m_RemainingOrdinal;
    }

    struct LifecycleState final
    {
        Ant::Scene::World* m_World = nullptr;
        int m_Value = 0;
        int m_ArmCount = 0;
        int m_CompensateCount = 0;
        int m_ValidateCount = 0;
        int m_CompensatorDestructionCount = 0;
        int m_ActorConstructionCount = 0;
        int m_ActorDestructionCount = 0;
        bool m_bThrowOnBegin = false;
        bool m_bCompensateFails = false;
        bool m_bValidateFails = false;
        bool m_bDestructorReentryAccepted = false;
    };

    class Compensator final
        : public Ant::Scene::IWorldMutationLifecycleCompensator
    {
    public:
        explicit Compensator(LifecycleState& state) noexcept
            : m_State(state)
        {
        }

        ~Compensator() noexcept override
        {
            ++m_State.m_CompensatorDestructionCount;
            auto nested = m_State.m_World->BeginMutationBatch();
            m_State.m_bDestructorReentryAccepted = nested.HasValue();
        }

        [[nodiscard]] Ant::Scene::WorldMutationLifecycleArmOutcome
        ArmAtActionEntry() noexcept override
        {
            ++m_State.m_ArmCount;
            m_Snapshot = m_State.m_Value;
            return Ant::Scene::WorldMutationLifecycleArmOutcome::Armed;
        }

        [[nodiscard]] Ant::Scene::WorldMutationLifecycleCompensationOutcome
        Compensate() noexcept override
        {
            ++m_State.m_CompensateCount;
            if (m_State.m_bCompensateFails)
            {
                return Ant::Scene::
                    WorldMutationLifecycleCompensationOutcome::Failed;
            }
            m_State.m_Value = m_Snapshot;
            return Ant::Scene::
                WorldMutationLifecycleCompensationOutcome::Restored;
        }

        [[nodiscard]] bool ValidateRestored() const noexcept override
        {
            ++m_State.m_ValidateCount;
            return !m_State.m_bValidateFails
                && m_State.m_Value == m_Snapshot;
        }

    private:
        LifecycleState& m_State;
        int m_Snapshot = 0;
    };

    class TransactionalActor final
        : public Ant::Scene::Actor
        , public Ant::Scene::IWorldMutationTransactionalLifecycle
    {
    public:
        TransactionalActor(std::string name, LifecycleState& state)
            : Actor(name)
            , m_State(state)
        {
            ++m_State.m_ActorConstructionCount;
        }

        ~TransactionalActor() noexcept override
        {
            ++m_State.m_ActorDestructionCount;
        }

        [[nodiscard]] Ant::Result<
            Ant::UniquePtr<Ant::Scene::IWorldMutationLifecycleCompensator>,
            Ant::Scene::WorldMutationError>
        PrepareCompensator(Ant::Scene::SceneLifecycleStage) override
        {
            Ant::UniquePtr<Ant::Scene::IWorldMutationLifecycleCompensator>
                compensator = Ant::MakeUnique<Compensator>(m_State);
            return Ant::Result<
                Ant::UniquePtr<
                    Ant::Scene::IWorldMutationLifecycleCompensator>,
                Ant::Scene::WorldMutationError>::Success(
                    std::move(compensator));
        }

    protected:
        void OnBeginPlay() override
        {
            ++m_State.m_Value;
            if (m_State.m_bThrowOnBegin)
            {
                throw std::runtime_error("probe activation failure");
            }
        }

        void OnEndPlay() override
        {
            --m_State.m_Value;
        }

    private:
        LifecycleState& m_State;
    };

    class LegacyActor final : public Ant::Scene::Actor
    {
    public:
        LegacyActor(std::string name, LifecycleState& state)
            : Actor(std::move(name))
            , m_State(state)
        {
        }

        ~LegacyActor() noexcept override
        {
            ++m_State.m_ActorDestructionCount;
        }

    protected:
        void OnBeginPlay() override
        {
            ++m_State.m_Value;
            throw std::runtime_error("probe legacy activation failure");
        }

        void OnEndPlay() override
        {
        }

    private:
        LifecycleState& m_State;
    };

    class ReferenceLifecycleCompensator final
        : public Ant::Scene::IWorldMutationLifecycleCompensator
    {
    public:
        [[nodiscard]] Ant::Scene::WorldMutationLifecycleArmOutcome
        ArmAtActionEntry() noexcept override
        {
            return Ant::Scene::WorldMutationLifecycleArmOutcome::Armed;
        }

        [[nodiscard]] Ant::Scene::WorldMutationLifecycleCompensationOutcome
        Compensate() noexcept override
        {
            return Ant::Scene::
                WorldMutationLifecycleCompensationOutcome::Restored;
        }

        [[nodiscard]] bool ValidateRestored() const noexcept override
        {
            return true;
        }
    };

    class ReferenceActor final
        : public Ant::Scene::Actor
        , public Ant::Scene::IWorldMutationTransactionalLifecycle
    {
    public:
        explicit ReferenceActor(std::string name)
            : Actor(std::move(name))
        {
        }

        [[nodiscard]] Ant::Result<
            Ant::UniquePtr<Ant::Scene::IWorldMutationLifecycleCompensator>,
            Ant::Scene::WorldMutationError>
        PrepareCompensator(Ant::Scene::SceneLifecycleStage) override
        {
            Ant::UniquePtr<
                Ant::Scene::IWorldMutationLifecycleCompensator> token =
                    Ant::MakeUnique<ReferenceLifecycleCompensator>();
            return Ant::Result<
                Ant::UniquePtr<
                    Ant::Scene::IWorldMutationLifecycleCompensator>,
                Ant::Scene::WorldMutationError>::Success(
                    std::move(token));
        }

        Ant::Scene::SceneObjectId m_Reference;
        int m_ReferenceOrdinal = 0;
        static inline int s_ValidateCount = 0;
        static inline int s_ApplyCount = 0;
        static inline int s_RestoreCount = 0;
        static inline std::array<int, 4> s_Events{};
        static inline std::size_t s_EventCount = 0;
    };

    bool CaptureReferenceAuthorization(
        const void* owner,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        Ant::Scene::SceneObjectId expectedTarget,
        std::uint64_t& authorizationIdentity,
        std::uint64_t& contextStamp)
    {
        return Ant::Scene::PreparedSceneObjectReferenceAccessBridge::
            CaptureAuthorization(
                owner,
                property,
                expectedTarget,
                authorizationIdentity,
                contextStamp);
    }

    bool ValidateReference(
        const void* owner,
        Ant::Scene::SceneObjectId expectedTarget,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        std::uint64_t authorizationIdentity,
        std::uint64_t contextStamp) noexcept
    {
        void* const claimed = Ant::Scene::
            PreparedSceneObjectReferenceAccessBridge::
                ClaimOwnerAuthorization(
                    owner,
                    property,
                    expectedTarget,
                    authorizationIdentity,
                    contextStamp,
                    Ant::Scene::PreparedSceneObjectReferenceOperation::
                        ValidateExpected);
        if (claimed == nullptr)
        {
            return false;
        }
        auto& actor = *static_cast<ReferenceActor*>(claimed);
        ++ReferenceActor::s_ValidateCount;
        return actor.m_Reference == expectedTarget;
    }

    void ApplyReferenceNull(
        void* owner,
        Ant::Scene::SceneObjectId expectedTarget,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        std::uint64_t authorizationIdentity,
        std::uint64_t contextStamp) noexcept
    {
        void* const claimed = Ant::Scene::
            PreparedSceneObjectReferenceAccessBridge::
                ClaimOwnerAuthorization(
                    owner,
                    property,
                    expectedTarget,
                    authorizationIdentity,
                    contextStamp,
                    Ant::Scene::PreparedSceneObjectReferenceOperation::
                        ApplyNull);
        if (claimed != nullptr)
        {
            auto& actor = *static_cast<ReferenceActor*>(claimed);
            actor.m_Reference = {};
            if (ReferenceActor::s_EventCount
                < ReferenceActor::s_Events.size())
            {
                ReferenceActor::s_Events[
                    ReferenceActor::s_EventCount++] =
                        actor.m_ReferenceOrdinal;
            }
            ++ReferenceActor::s_ApplyCount;
        }
    }

    void RestoreReference(
        void* owner,
        Ant::Scene::SceneObjectId expectedTarget,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        std::uint64_t authorizationIdentity,
        std::uint64_t contextStamp) noexcept
    {
        void* const claimed = Ant::Scene::
            PreparedSceneObjectReferenceAccessBridge::
                ClaimOwnerAuthorization(
                    owner,
                    property,
                    expectedTarget,
                    authorizationIdentity,
                    contextStamp,
                    Ant::Scene::PreparedSceneObjectReferenceOperation::
                        RestoreExpected);
        if (claimed != nullptr)
        {
            auto& actor = *static_cast<ReferenceActor*>(claimed);
            actor.m_Reference = expectedTarget;
            if (ReferenceActor::s_EventCount
                < ReferenceActor::s_Events.size())
            {
                ReferenceActor::s_Events[
                    ReferenceActor::s_EventCount++] =
                        -actor.m_ReferenceOrdinal;
            }
            ++ReferenceActor::s_RestoreCount;
        }
    }

    LifecycleState* g_LifecycleState = nullptr;
    thread_local bool g_bRealFactoryAllocationFailed = false;

    Ant::UniquePtr<Ant::Scene::Actor> MakeTransactionalActor(
        std::string name)
    {
        try
        {
            return Ant::MakeUnique<TransactionalActor>(
                name,
                *g_LifecycleState);
        }
        catch (const std::bad_alloc&)
        {
            g_bRealFactoryAllocationFailed = true;
            throw;
        }
    }

    Ant::UniquePtr<Ant::Scene::Actor> MakeLegacyActor(std::string name)
    {
        return Ant::MakeUnique<LegacyActor>(
            std::move(name),
            *g_LifecycleState);
    }

    Ant::UniquePtr<Ant::Scene::Actor> MakeReferenceActor(std::string name)
    {
        return Ant::MakeUnique<ReferenceActor>(std::move(name));
    }

    template <typename TActor>
    Ant::Reflection::TypeInfo MakeActorType(std::string name)
    {
        Ant::Reflection::TypeInfo type(
            Ant::Reflection::TypeId::For<TActor>(),
            std::move(name),
            "NoAllocProbe",
            sizeof(TActor));
        type.SetBaseType(
            Ant::Reflection::TypeId::For<Ant::Scene::Actor>(),
            "Actor");
        type.SetConstructible(true);
        return type;
    }

    Ant::Reflection::TypeInfo MakeReferenceActorType()
    {
        using namespace Ant::Reflection;
        TypeInfo type = MakeActorType<ReferenceActor>(
            "MutationProbeReferenceActor");
        PropertyInfo property = PropertyInfo::Create<
            ReferenceActor,
            Ant::Scene::SceneObjectId>(
                "SceneObjectReference",
                PropertyValueType::SceneObjectReference,
                PropertyFlags::Editable | PropertyFlags::Serializable,
                PropertyTransactionPolicy::AutomaticValue,
                [](const ReferenceActor& actor)
                {
                    return actor.m_Reference;
                },
                [](ReferenceActor& actor,
                   Ant::Scene::SceneObjectId target)
                {
                    actor.m_Reference = target;
                },
                PropertyEditorMetadata{},
                {},
                {},
                SceneObjectReferenceMetadata::Actor(
                    false,
                    "MutationProbeReferenceActor"));
        type.AddProperty(PropertyInfo::WithSceneObjectReferenceAccess<
            ReferenceActor>(
                std::move(property),
                PreparedSceneObjectReferenceAccessRegistration<
                    ReferenceActor>{
                    .m_CaptureAuthorization =
                        &CaptureReferenceAuthorization,
                    .m_ValidateExpected = &ValidateReference,
                    .m_ApplyNull = &ApplyReferenceNull,
                    .m_RestoreExpected = &RestoreReference,
                }));
        return type;
    }

    struct Fixture final
    {
        Fixture()
        {
            if (!Ant::Scene::RegisterSceneReflection(m_Registry).m_bSuccess
                || !m_Registry.RegisterType(
                    MakeActorType<TransactionalActor>(
                        "MutationProbeTransactionalActor")).m_bSuccess
                || !m_Registry.RegisterType(
                    MakeActorType<LegacyActor>(
                        "MutationProbeLegacyActor")).m_bSuccess
                || !m_Registry.RegisterType(
                    MakeReferenceActorType()).m_bSuccess
                || !m_Registry.Freeze().m_bSuccess
                || !m_Catalog.RegisterType<TransactionalActor>(
                    "MutationProbeTransactionalActor",
                    &MakeTransactionalActor).m_bSuccess
                || !m_Catalog.RegisterType<LegacyActor>(
                    "MutationProbeLegacyActor",
                    &MakeLegacyActor).m_bSuccess
                || !m_Catalog.RegisterType<ReferenceActor>(
                    "MutationProbeReferenceActor",
                    &MakeReferenceActor).m_bSuccess
                || !m_Catalog.Freeze(m_Registry).m_bSuccess)
            {
                throw std::runtime_error("probe type setup failed");
            }
            m_World.SetTypeRegistry(&m_Registry);
            if (!m_World.SetActorTypeCatalog(&m_Catalog))
            {
                throw std::runtime_error("probe catalog bind failed");
            }
        }

        Ant::Reflection::TypeRegistry m_Registry;
        Ant::Scene::ActorTypeCatalog m_Catalog;
        Ant::Scene::World m_World;
    };

    struct ExternalState final
    {
        Ant::Scene::World* m_World = nullptr;
        Ant::Scene::SceneObjectId m_CandidateId;
        int m_ValidateCount = 0;
        int m_PublishCount = 0;
        int m_RollbackCount = 0;
        bool m_bPublished = false;
        bool m_bPublishSawNew = false;
        bool m_bRollbackSawOld = false;
        bool m_bRollbackFails = false;
    };

    bool ValidateExternal(void* context) noexcept
    {
        ++static_cast<ExternalState*>(context)->m_ValidateCount;
        return true;
    }

    void PublishExternal(void* context) noexcept
    {
        auto& state = *static_cast<ExternalState*>(context);
        ++state.m_PublishCount;
        state.m_bPublishSawNew = state.m_World->GetSceneObjectRegistry()
            .ResolveActor(state.m_CandidateId).IsResolved();
        state.m_bPublished = true;
    }

    Ant::Scene::WorldMutationExternalRollbackOutcome RollbackExternal(
        void* context) noexcept
    {
        auto& state = *static_cast<ExternalState*>(context);
        ++state.m_RollbackCount;
        state.m_bRollbackSawOld = !state.m_World->GetSceneObjectRegistry()
            .ResolveActor(state.m_CandidateId).IsResolved();
        state.m_bPublished = false;
        return state.m_bRollbackFails
            ? Ant::Scene::WorldMutationExternalRollbackOutcome::Failed
            : Ant::Scene::WorldMutationExternalRollbackOutcome::Restored;
    }

    struct FaultReferenceState final
    {
        Ant::Scene::SceneObjectId m_OwnerId;
        Ant::Scene::SceneObjectId m_TargetId;
        bool m_bExpectedMatches = true;
    };

    bool ValidateFaultReference(
        void* context,
        Ant::Scene::SceneObjectId owner,
        Ant::Scene::SceneObjectId target) noexcept
    {
        const auto& state = *static_cast<FaultReferenceState*>(context);
        return state.m_bExpectedMatches
            && state.m_OwnerId == owner && state.m_TargetId == target;
    }

    class FaultReferenceSource final
        : public Ant::Scene::IWorldMutationReferenceSource
    {
    public:
        using Facts =
            std::vector<Ant::Scene::WorldMutationReferenceFact>;
        using CaptureResult = Ant::Result<
            Facts,
            Ant::Scene::WorldMutationError>;

        FaultReferenceSource()
            : m_PreparedResult(MakePreparedResult(&m_State))
        {
        }

        [[nodiscard]] CaptureResult Capture(
            const Ant::Scene::WorldMutationProjectedReferenceView&) const override
        {
            Ant::Scene::WorldMutationReferenceFact& fact =
                m_PreparedResult.GetValue().front();
            fact.m_OwnerId = m_State.m_OwnerId;
            fact.m_TargetId = m_State.m_TargetId;
            return m_PreparedResult;
        }

        mutable FaultReferenceState m_State;

    private:
        [[nodiscard]] static CaptureResult MakePreparedResult(
            FaultReferenceState* state)
        {
            Facts facts(std::size_t{0});
            facts.reserve(1);
            facts.push_back(Ant::Scene::WorldMutationReferenceFact{
                .m_DeclaringTypeName = "FaultReferenceOwner",
                .m_PropertyPath = "Target",
                .m_ExpectedTargetKind = Ant::Scene::SceneObjectKind::Actor,
                .m_Policy =
                    Ant::Scene::WorldMutationReferencePolicy::Required,
                .m_Access = Ant::Scene::WorldMutationReferencePatch{
                    .m_Context = state,
                    .m_ValidateExpected = &ValidateFaultReference,
                },
            });
            return CaptureResult::Success(std::move(facts));
        }

        mutable CaptureResult m_PreparedResult;
    };

    enum class Mode
    {
        Publish,
        Discard,
        CompensatedFailure,
        RecoveryFailure,
        ExternalRollback,
        ExternalRollbackFailure,
        Continuation,
        ReferenceDivergence,
    };

    int RunCatalogHandoffFaultProbe()
    {
        Fixture fixture;
        const std::string authoredName = "A";
        g_FailGlobalAllocationCountdown = 3;
        try
        {
            (void)fixture.m_Catalog.CreateActor(
                "MutationProbeTransactionalActor",
                authoredName);
        }
        catch (const std::bad_alloc&)
        {
            const bool bHandoffFailureReached =
                g_FailGlobalAllocationCountdown == 0;
            g_FailGlobalAllocationCountdown = 0;
            return bHandoffFailureReached ? 0 : 61;
        }
        g_FailGlobalAllocationCountdown = 0;
        return 62;
    }

    int RunTask4BReferenceOwnerFaultProbe()
    {
        (void)Ant::Memory::GetStats();
        bool bSawFailure = false;
        bool bSawSuccess = false;
        for (std::size_t ordinal = 1; ordinal <= 32; ++ordinal)
        {
            g_FailGlobalAllocationCountdown = ordinal;
            try
            {
                Ant::Scene::ReflectedWorldMutationReferenceContextOwner owner;
                g_FailGlobalAllocationCountdown = 0;
                bSawSuccess = true;
            }
            catch (const std::bad_alloc&)
            {
                g_FailGlobalAllocationCountdown = 0;
                bSawFailure = true;
            }
            if (bSawFailure && bSawSuccess)
            {
                break;
            }
        }
        bool bSawResultFailure = false;
        bool bSawResultSuccess = false;
        using Facts = std::vector<Ant::Scene::WorldMutationReferenceFact>;
        using CaptureResult = Ant::Result<
            Facts,
            Ant::Scene::WorldMutationError>;
        for (std::size_t ordinal = 1; ordinal <= 32; ++ordinal)
        {
            Facts facts(std::size_t{0});
            g_FailGlobalAllocationCountdown = ordinal;
            try
            {
                auto result = CaptureResult::SuccessInPlace(facts);
                g_FailGlobalAllocationCountdown = 0;
                bSawResultSuccess = result.HasValue();
            }
            catch (const std::bad_alloc&)
            {
                g_FailGlobalAllocationCountdown = 0;
                bSawResultFailure = true;
            }
            if (bSawResultFailure && bSawResultSuccess)
            {
                break;
            }
        }
        g_FailGlobalAllocationCountdown = 0;
        return bSawFailure && bSawSuccess
                && bSawResultFailure && bSawResultSuccess
            ? 0
            : 171;
    }

    int RunFaultInjectionLoop(bool bForceCallerStageEscape = false)
    {
        constexpr std::size_t maxAllocationOrdinal = 4096;
        bool bSawRealFactoryAllocationFailure = false;
        bool bForcedCallerStageEscape = false;
        for (std::size_t allocationOrdinal = 1;
            allocationOrdinal <= maxAllocationOrdinal;
            ++allocationOrdinal)
        {
            Fixture fixture;
            LifecycleState lifecycle{
                .m_World = &fixture.m_World,
            };
            g_LifecycleState = &lifecycle;
            const Ant::Scene::ActorHandle targetHandle =
                fixture.m_World.SpawnActor("Fault target");
            const Ant::Scene::ActorHandle deletedHandle =
                fixture.m_World.SpawnActor("Fault deleted");
            const Ant::Scene::ActorHandle existingOwnerHandle =
                fixture.m_World.SpawnActor("Fault existing owner");
            Ant::Scene::Actor* const target =
                fixture.m_World.ResolveActor(targetHandle);
            const Ant::Scene::Actor* const deleted =
                fixture.m_World.ResolveActor(deletedHandle);
            const Ant::Scene::Actor* const existingOwner =
                fixture.m_World.ResolveActor(existingOwnerHandle);
            if (target == nullptr || deleted == nullptr
                || existingOwner == nullptr)
            {
                std::fprintf(stderr, "fault baseline failed at %zu\n",
                    allocationOrdinal);
                return !targetHandle.IsValid()
                    ? 71
                    : (!deletedHandle.IsValid()
                        ? 72
                        : (!existingOwnerHandle.IsValid() ? 73 : 74));
            }
            target->AddComponent<Ant::Scene::SceneComponent>();
            const Ant::Scene::SceneObjectId targetId =
                target->GetSceneObjectId();
            const Ant::Scene::SceneObjectId deletedId =
                deleted->GetSceneObjectId();
            const Ant::Scene::SceneObjectId existingOwnerId =
                existingOwner->GetSceneObjectId();
            const Ant::Scene::SceneObjectId createdActorId =
                Ant::Scene::SceneObjectId::Create(
                    Ant::Guid::NewGuid()).GetValue();
            const Ant::Scene::SceneObjectId rootId =
                Ant::Scene::SceneObjectId::Create(
                    Ant::Guid::NewGuid()).GetValue();
            const Ant::Scene::SceneObjectId childId =
                Ant::Scene::SceneObjectId::Create(
                    Ant::Guid::NewGuid()).GetValue();
            const Ant::Scene::SceneObjectId existingChildId =
                Ant::Scene::SceneObjectId::Create(
                    Ant::Guid::NewGuid()).GetValue();
            fixture.m_World.BeginPlay();
            const std::size_t actorCount = fixture.m_World.GetActorCount();
            const std::uint64_t revision =
                fixture.m_World.GetMutationRevision();
            FaultReferenceSource references;
            references.m_State.m_TargetId = targetId;
            const Ant::Scene::WorldMutationActorCreate createdActorRequest{
                .m_ReflectedTypeName = "MutationProbeTransactionalActor",
                .m_AuthoredName = "Fault candidate",
                .m_IdClaim =
                    Ant::Scene::WorldMutationIdClaim::FreshExplicit(
                        createdActorId),
            };
            const Ant::Scene::WorldMutationComponentCreate rootRequest{
                .m_OwnerId = createdActorId,
                .m_ReflectedTypeName = "SceneComponent",
                .m_IdClaim =
                    Ant::Scene::WorldMutationIdClaim::FreshExplicit(rootId),
            };
            const Ant::Scene::WorldMutationComponentCreate childRequest{
                .m_OwnerId = createdActorId,
                .m_ReflectedTypeName = "SceneComponent",
                .m_IdClaim =
                    Ant::Scene::WorldMutationIdClaim::FreshExplicit(childId),
            };
            const Ant::Scene::WorldMutationComponentCreate
                existingOwnerChildRequest{
                    .m_OwnerId = existingOwnerId,
                    .m_ReflectedTypeName = "SceneComponent",
                    .m_IdClaim =
                        Ant::Scene::WorldMutationIdClaim::FreshExplicit(
                            existingChildId),
                };
            const auto authoredIdentity = fixture.m_Registry.
                ResolveFrozenPropertyIdentity("Actor", "DebugLabel");
            if (!authoredIdentity.has_value())
            {
                return 77;
            }
            const Ant::Scene::WorldMutationAuthoredProperty authoredRequest{
                .m_TargetId = createdActorId,
                .m_Property = *authoredIdentity,
                .m_Value = Ant::Reflection::PropertyValue::FromString(
                    "Fault prepared authored label"),
            };

            const auto liveInternalBaseline = Ant::Scene::
                PreparedWorldReplacementTestAccess::
                    CaptureWorldInternalFingerprint(fixture.m_World);
            const Ant::Memory::MemoryStats memoryBaseline =
                Ant::Memory::GetStats();
            const std::uint64_t nextMutationGenerationBaseline =
                Ant::Scene::WorldMutationBatchTestAccess::GetNextGeneration(
                    fixture.m_World);
            const std::uint8_t mutationPhaseBaseline =
                Ant::Scene::WorldMutationBatchTestAccess::GetPhase(
                    fixture.m_World);

            bool bFailureObserved = false;
            bool bPrepared = false;
            bool bBeginSucceeded = false;
            bool bInjectionWasReached = false;
            Ant::Scene::WorldMutationError failure =
                Ant::Scene::WorldMutationError::None;
            g_bRealFactoryAllocationFailed = false;
            g_FailGlobalAllocationCountdown = allocationOrdinal;
            auto begin = fixture.m_World.BeginMutationBatch(&references);
            if (!begin.HasValue())
            {
                bFailureObserved = true;
                failure = begin.GetError();
                bInjectionWasReached =
                    g_FailGlobalAllocationCountdown == 0;
                g_FailGlobalAllocationCountdown = 0;
            }
            else
            {
                bBeginSucceeded = true;
                Ant::Scene::WorldMutationBatch batch(
                    std::move(begin.GetValue()));
                int stageInvariantFailure = 0;
                const auto captureRecordingSnapshot = [&]()
                {
                    const std::size_t savedCountdown =
                        g_FailGlobalAllocationCountdown;
                    g_FailGlobalAllocationCountdown = 0;
                    try
                    {
                        auto snapshot = Ant::Scene::
                            WorldMutationBatchTestAccess::
                                CaptureRecordingSnapshot(batch);
                        g_FailGlobalAllocationCountdown = savedCountdown;
                        return snapshot;
                    }
                    catch (...)
                    {
                        g_FailGlobalAllocationCountdown = savedCountdown;
                        throw;
                    }
                };
                const auto invokeStage = [&]<typename TInvocation>(
                    int stageIndex,
                    Ant::Scene::SceneObjectId failedCreateId,
                    Ant::Scene::SceneObjectKind failedCreateKind,
                    bool bArmCountdownAtStageEntry,
                    TInvocation&& invocation)
                {
                    const auto before = captureRecordingSnapshot();
                    StageEntryCountdownState stageEntry;
                    bool bStageEntryCallbackArmed = false;
                    if (bArmCountdownAtStageEntry)
                    {
                        stageEntry.m_RemainingOrdinal =
                            g_FailGlobalAllocationCountdown;
                        g_FailGlobalAllocationCountdown = 0;
                        bStageEntryCallbackArmed = Ant::Scene::
                            WorldMutationBatchTestAccess::
                                TryArmStageEntryCallbackForTest(
                                    &RestoreFaultCountdownAtStageEntry,
                                    &stageEntry);
                        if (!bStageEntryCallbackArmed
                            && stageInvariantFailure == 0)
                        {
                            stageInvariantFailure = 80 + stageIndex;
                        }
                    }
                    try
                    {
                        auto outcome = invocation();
                        if (bArmCountdownAtStageEntry)
                        {
                            const bool bCallbackStillArmed = Ant::Scene::
                                WorldMutationBatchTestAccess::
                                    ClearStageEntryCallbackForTest();
                            if ((!bStageEntryCallbackArmed
                                    || bCallbackStillArmed
                                    || stageEntry.m_InvocationCount != 1)
                                && stageInvariantFailure == 0)
                            {
                                stageInvariantFailure = 80 + stageIndex;
                            }
                        }
                        if (!outcome.HasValue())
                        {
                            const auto after = captureRecordingSnapshot();
                            if (!(after == before)
                                && stageInvariantFailure == 0)
                            {
                                stageInvariantFailure = 100 + stageIndex;
                            }
                            if (failedCreateId.IsValid())
                            {
                                const bool bUnexpectedlyResolved =
                                    failedCreateKind
                                        == Ant::Scene::SceneObjectKind::Actor
                                    ? batch.ResolveActor(failedCreateId)
                                        != nullptr
                                    : batch.ResolveComponent(failedCreateId)
                                        != nullptr;
                                if (bUnexpectedlyResolved
                                    && stageInvariantFailure == 0)
                                {
                                    stageInvariantFailure = 120 + stageIndex;
                                }
                            }
                        }
                        return outcome;
                    }
                    catch (...)
                    {
                        if (bArmCountdownAtStageEntry)
                        {
                            (void)Ant::Scene::WorldMutationBatchTestAccess::
                                ClearStageEntryCallbackForTest();
                            g_FailGlobalAllocationCountdown = 0;
                        }
                        throw;
                    }
                };
                const auto recordFailure = [&](const auto& outcome)
                {
                    if (stageInvariantFailure != 0)
                    {
                        bFailureObserved = true;
                        failure = Ant::Scene::WorldMutationError::
                            AllocationFailed;
                        return true;
                    }
                    if (!outcome.HasValue())
                    {
                        bFailureObserved = true;
                        failure = outcome.GetError();
                        return true;
                    }
                    return false;
                };

                auto createdActor = invokeStage(
                    1,
                    createdActorId,
                    Ant::Scene::SceneObjectKind::Actor,
                    true,
                    [&]()
                    {
                        if (bForceCallerStageEscape
                            && !bForcedCallerStageEscape)
                        {
                            bForcedCallerStageEscape = true;
                            throw std::bad_alloc();
                        }
                        return batch.StageCreate(createdActorRequest);
                    });
                if (!recordFailure(createdActor))
                {
                    references.m_State.m_OwnerId = createdActor.GetValue();
                    auto authored = invokeStage(
                        10,
                        {},
                        Ant::Scene::SceneObjectKind::Actor,
                        true,
                        [&]()
                        {
                            return batch.StageAuthoredProperty(
                                authoredRequest);
                        });
                    if (!recordFailure(authored))
                    {
                        auto root = invokeStage(
                        2,
                        rootId,
                        Ant::Scene::SceneObjectKind::Component,
                        true,
                        [&]() { return batch.StageCreate(rootRequest); });
                    if (!recordFailure(root))
                    {
                        auto child = invokeStage(
                            3,
                            childId,
                            Ant::Scene::SceneObjectKind::Component,
                            true,
                            [&]() { return batch.StageCreate(childRequest); });
                        if (!recordFailure(child))
                        {
                            auto existingOwnerChild = invokeStage(
                                4,
                                existingChildId,
                                Ant::Scene::SceneObjectKind::Component,
                                true,
                                [&]()
                                {
                                    return batch.StageCreate(
                                        existingOwnerChildRequest);
                                });
                            if (!recordFailure(existingOwnerChild)
                                && !recordFailure(invokeStage(
                                    5,
                                    {},
                                    Ant::Scene::SceneObjectKind::Actor,
                                    false,
                                    [&]()
                                    {
                                        return batch.SetRoot(
                                            existingOwnerId,
                                            existingOwnerChild.GetValue());
                                    }))
                                && !recordFailure(invokeStage(
                                    6,
                                    {},
                                    Ant::Scene::SceneObjectKind::Actor,
                                    false,
                                    [&]()
                                    {
                                        return batch.SetRoot(
                                            createdActor.GetValue(),
                                            root.GetValue());
                                    }))
                                && !recordFailure(invokeStage(
                                    7,
                                    {},
                                    Ant::Scene::SceneObjectKind::Actor,
                                    false,
                                    [&]()
                                    {
                                        return batch.Reparent(
                                            Ant::Scene::
                                                WorldMutationReparent{
                                                    .m_ChildId =
                                                        child.GetValue(),
                                                    .m_NewParentId =
                                                        root.GetValue(),
                                                });
                                    }))
                                && !recordFailure(invokeStage(
                                    8,
                                    {},
                                    Ant::Scene::SceneObjectKind::Actor,
                                    false,
                                    [&]()
                                    {
                                        return batch.StageDelete(deletedId);
                                    }))
                                && !recordFailure(invokeStage(
                                    9,
                                    {},
                                    Ant::Scene::SceneObjectKind::Actor,
                                    false,
                                    [&]() { return batch.Reserve(deletedId); })))
                            {
                                auto prepared =
                                    std::move(batch).PrepareCommit();
                                if (!prepared.HasValue())
                                {
                                    bFailureObserved = true;
                                    failure = prepared.GetError();
                                }
                                else
                                {
                                    bPrepared = true;
                                    bInjectionWasReached =
                                        g_FailGlobalAllocationCountdown == 0;
                                    g_FailGlobalAllocationCountdown = 0;
                                    Ant::Scene::PreparedWorldMutation token(
                                        std::move(prepared.GetValue()));
                                }
                            }
                        }
                    }
                }
                }
                if (!bPrepared)
                {
                    bInjectionWasReached =
                        g_FailGlobalAllocationCountdown == 0;
                }
                g_FailGlobalAllocationCountdown = 0;
                batch.Abort();
                if (stageInvariantFailure != 0)
                {
                    std::fprintf(stderr,
                        "fault Stage invariant mismatch at %zu: %d\n",
                        allocationOrdinal,
                        stageInvariantFailure);
                    return stageInvariantFailure;
                }
            }

            g_FailGlobalAllocationCountdown = 0;
            bSawRealFactoryAllocationFailure =
                bSawRealFactoryAllocationFailure
                || g_bRealFactoryAllocationFailed;
            const auto liveInternalAfter = Ant::Scene::
                PreparedWorldReplacementTestAccess::
                    CaptureWorldInternalFingerprint(fixture.m_World);
            const Ant::Memory::MemoryStats memoryAfter =
                Ant::Memory::GetStats();
            const std::uint64_t memoryAllocationDelta =
                memoryAfter.m_AllocationCount
                - memoryBaseline.m_AllocationCount;
            const std::uint64_t memoryFreeDelta =
                memoryAfter.m_FreeCount - memoryBaseline.m_FreeCount;
            std::uint64_t expectedNextMutationGeneration =
                nextMutationGenerationBaseline;
            if (bBeginSucceeded)
            {
                ++expectedNextMutationGeneration;
                if (expectedNextMutationGeneration == 0)
                {
                    expectedNextMutationGeneration = 1;
                }
            }
            if (!(liveInternalAfter == liveInternalBaseline)
                || memoryAfter.m_LiveBytes != memoryBaseline.m_LiveBytes
                || memoryAfter.m_LeakCount != memoryBaseline.m_LeakCount
                || memoryAllocationDelta != memoryFreeDelta
                || lifecycle.m_ActorConstructionCount
                    != lifecycle.m_ActorDestructionCount
                || Ant::Scene::WorldMutationBatchTestAccess::
                    GetNextGeneration(fixture.m_World)
                    != expectedNextMutationGeneration
                || Ant::Scene::WorldMutationBatchTestAccess::
                    GetActiveGeneration(fixture.m_World) != 0
                || Ant::Scene::WorldMutationBatchTestAccess::
                    GetActiveExternalAuthorizationIdentity(
                        fixture.m_World) != 0
                || Ant::Scene::WorldMutationBatchTestAccess::GetPhase(
                    fixture.m_World) != mutationPhaseBaseline)
            {
                std::fprintf(stderr,
                    "fault internal cleanup mismatch at %zu\n",
                    allocationOrdinal);
                return 76;
            }
            if (bFailureObserved
                && failure != Ant::Scene::WorldMutationError::AllocationFailed)
            {
                std::fprintf(stderr, "fault wrong error at %zu: %d\n",
                    allocationOrdinal, static_cast<int>(failure));
                return 2;
            }
            if (fixture.m_World.GetActorCount() != actorCount
                || fixture.m_World.GetMutationRevision() != revision
                || fixture.m_World.ResolveActor(targetHandle) == nullptr
                || fixture.m_World.ResolveActor(deletedHandle) == nullptr
                || fixture.m_World.ResolveActor(existingOwnerHandle) == nullptr
                || fixture.m_World.GetSceneObjectRegistry()
                    .ResolveActor(createdActorId).IsResolved()
                || fixture.m_World.GetSceneObjectRegistry()
                    .ResolveComponent(rootId).IsResolved()
                || fixture.m_World.GetSceneObjectRegistry()
                    .ResolveComponent(childId).IsResolved()
                || fixture.m_World.GetSceneObjectRegistry()
                    .ResolveComponent(existingChildId).IsResolved()
                || fixture.m_World.GetSceneObjectRegistry()
                    .IsReserved(deletedId))
            {
                std::fprintf(stderr, "fault rollback mismatch at %zu\n",
                    allocationOrdinal);
                return 3;
            }
            auto usability = fixture.m_World.BeginMutationBatch();
            if (!usability.HasValue())
            {
                std::fprintf(stderr, "fault usability failed at %zu: %d\n",
                    allocationOrdinal,
                    static_cast<int>(usability.GetError()));
                return 4;
            }
            usability.GetValue().Abort();
            if (bPrepared && !bInjectionWasReached)
            {
                return bSawRealFactoryAllocationFailure ? 0 : 6;
            }
        }
        std::fprintf(stderr, "fault max ordinal reached\n");
        return 5;
    }

    int RunStageEntryContractProbe()
    {
        Fixture fixture;
        LifecycleState lifecycle{
            .m_World = &fixture.m_World,
        };
        g_LifecycleState = &lifecycle;
        const Ant::Scene::ActorHandle ownerHandle =
            fixture.m_World.SpawnActor("Stage entry component owner");
        const Ant::Scene::Actor* const owner =
            fixture.m_World.ResolveActor(ownerHandle);
        if (owner == nullptr)
        {
            return 65;
        }
        auto begin = fixture.m_World.BeginMutationBatch();
        if (!begin.HasValue())
        {
            return 65;
        }
        Ant::Scene::WorldMutationBatch batch(std::move(begin.GetValue()));
        const Ant::Scene::SceneObjectId candidateId =
            Ant::Scene::SceneObjectId::Create(
                Ant::Guid::NewGuid()).GetValue();
        const Ant::Scene::WorldMutationActorCreate request{
            .m_ReflectedTypeName = "MutationProbeTransactionalActor",
            .m_AuthoredName = "Stage entry contract candidate",
            .m_IdClaim = Ant::Scene::WorldMutationIdClaim::FreshExplicit(
                candidateId),
        };
        const auto before = Ant::Scene::WorldMutationBatchTestAccess::
            CaptureRecordingSnapshot(batch);
        StageEntryCountdownState stageEntry{
            .m_RemainingOrdinal = 1,
        };
        g_FailGlobalAllocationCountdown = 0;
        if (!Ant::Scene::WorldMutationBatchTestAccess::
                TryArmStageEntryCallbackForTest(
                    &RestoreFaultCountdownAtStageEntry,
                    &stageEntry))
        {
            return 66;
        }
        const auto created = batch.StageCreate(request);
        const bool bCallbackStillArmed = Ant::Scene::
            WorldMutationBatchTestAccess::ClearStageEntryCallbackForTest();
        g_FailGlobalAllocationCountdown = 0;
        const auto after = Ant::Scene::WorldMutationBatchTestAccess::
            CaptureRecordingSnapshot(batch);
        const bool bResolved = batch.ResolveActor(candidateId) != nullptr;
        const bool bActorContractHeld = !created.HasValue()
            && created.GetError()
                == Ant::Scene::WorldMutationError::AllocationFailed
            && stageEntry.m_InvocationCount == 1
            && !bCallbackStillArmed
            && after == before
            && !bResolved;

        const Ant::Scene::SceneObjectId componentId =
            Ant::Scene::SceneObjectId::Create(
                Ant::Guid::NewGuid()).GetValue();
        const Ant::Scene::WorldMutationComponentCreate componentRequest{
            .m_OwnerId = owner->GetSceneObjectId(),
            .m_ReflectedTypeName = "SceneComponent",
            .m_IdClaim = Ant::Scene::WorldMutationIdClaim::FreshExplicit(
                componentId),
        };
        const auto componentBefore = Ant::Scene::
            WorldMutationBatchTestAccess::CaptureRecordingSnapshot(batch);
        StageEntryCountdownState componentStageEntry{
            .m_RemainingOrdinal = 1,
        };
        if (!Ant::Scene::WorldMutationBatchTestAccess::
                TryArmStageEntryCallbackForTest(
                    &RestoreFaultCountdownAtStageEntry,
                    &componentStageEntry))
        {
            batch.Abort();
            return 66;
        }
        const auto component = batch.StageCreate(componentRequest);
        const bool bComponentCallbackStillArmed = Ant::Scene::
            WorldMutationBatchTestAccess::ClearStageEntryCallbackForTest();
        g_FailGlobalAllocationCountdown = 0;
        const auto componentAfter = Ant::Scene::
            WorldMutationBatchTestAccess::CaptureRecordingSnapshot(batch);
        const bool bComponentResolved =
            batch.ResolveComponent(componentId) != nullptr;
        const bool bComponentContractHeld = !component.HasValue()
            && component.GetError()
                == Ant::Scene::WorldMutationError::AllocationFailed
            && componentStageEntry.m_InvocationCount == 1
            && !bComponentCallbackStillArmed
            && componentAfter == componentBefore
            && !bComponentResolved;
        batch.Abort();
        return bActorContractHeld && bComponentContractHeld ? 0 : 67;
    }

    int RunTask4BPropertyStageNoAlloc()
    {
        LifecycleState lifecycle;
        Fixture fixture;
        lifecycle.m_World = &fixture.m_World;
        g_LifecycleState = &lifecycle;
        auto begin = fixture.m_World.BeginMutationBatch();
        if (!begin.HasValue())
        {
            return 92;
        }
        Ant::Scene::WorldMutationBatch batch(std::move(begin.GetValue()));
        const Ant::Scene::SceneObjectId candidateId =
            Ant::Scene::SceneObjectId::Create(
                Ant::Guid::NewGuid()).GetValue();
        auto created = batch.StageCreate(
            Ant::Scene::WorldMutationActorCreate{
                .m_ReflectedTypeName = "MutationProbeTransactionalActor",
                .m_AuthoredName = "Task4B property candidate",
                .m_IdClaim =
                    Ant::Scene::WorldMutationIdClaim::FreshExplicit(
                        candidateId),
            });
        if (!created.HasValue())
        {
            batch.Abort();
            return 93;
        }
        const auto identity = fixture.m_Registry.
            ResolveFrozenPropertyIdentity("Actor", "DebugLabel");
        if (!identity.has_value())
        {
            batch.Abort();
            return 94;
        }
        auto prepared = Ant::Scene::WorldMutationBatchTestAccess::
            PrepareAuthoredPropertyWriteForTest(
                batch,
                Ant::Scene::WorldMutationAuthoredProperty{
                    .m_TargetId = candidateId,
                    .m_Property = *identity,
                    .m_Value =
                        Ant::Reflection::PropertyValue::FromString(
                            "Task4B exact no-allocation authored value"),
                });
        Ant::Scene::Actor* const candidate = Ant::Scene::
            WorldMutationBatchTestAccess::ResolveMutableActor(
                batch,
                candidateId);
        if (!prepared.HasValue() || candidate == nullptr)
        {
            batch.Abort();
            return 95;
        }
        const std::uint64_t revision = fixture.m_World.GetMutationRevision();
        g_GlobalNewAttemptCount = 0;
        g_bFailAllGlobalAllocations = true;
        const bool bApplied = Ant::Scene::WorldMutationBatchTestAccess::
            ApplyPreparedPropertyWriteForTest(
                batch,
                candidateId,
                *identity,
                std::move(prepared.GetValue()));
        g_bFailAllGlobalAllocations = false;
        const std::size_t attempts = g_GlobalNewAttemptCount;
        const bool bExact = candidate->GetDebugLabel()
            == "Task4B exact no-allocation authored value";
        const bool bRevisionUnchanged =
            fixture.m_World.GetMutationRevision() == revision;
        batch.Abort();
        return bApplied && attempts == 0 && bExact && bRevisionUnchanged
            ? 0
            : 96;
    }

    int RunTask4BReferencePatchNoAlloc()
    {
        LifecycleState lifecycle;
        Fixture fixture;
        lifecycle.m_World = &fixture.m_World;
        g_LifecycleState = &lifecycle;
        ReferenceActor::s_ValidateCount = 0;
        ReferenceActor::s_ApplyCount = 0;
        ReferenceActor::s_RestoreCount = 0;
        ReferenceActor::s_Events = {};
        ReferenceActor::s_EventCount = 0;

        const Ant::Scene::ActorHandle firstOwnerHandle =
            fixture.m_World.SpawnActorByType(
                "MutationProbeReferenceActor",
                "reference-patch-owner-first");
        const Ant::Scene::ActorHandle secondOwnerHandle =
            fixture.m_World.SpawnActorByType(
                "MutationProbeReferenceActor",
                "reference-patch-owner-second");
        const Ant::Scene::ActorHandle targetHandle =
            fixture.m_World.SpawnActorByType(
                "MutationProbeReferenceActor",
                "reference-patch-target");
        auto* const firstOwner = static_cast<ReferenceActor*>(
            fixture.m_World.ResolveActor(firstOwnerHandle));
        auto* const secondOwner = static_cast<ReferenceActor*>(
            fixture.m_World.ResolveActor(secondOwnerHandle));
        const auto* const target = static_cast<const ReferenceActor*>(
            fixture.m_World.ResolveActor(targetHandle));
        if (firstOwner == nullptr || secondOwner == nullptr
            || target == nullptr)
        {
            return 172;
        }
        const Ant::Scene::SceneObjectId targetId =
            target->GetSceneObjectId();
        firstOwner->m_Reference = targetId;
        firstOwner->m_ReferenceOrdinal = 1;
        secondOwner->m_Reference = targetId;
        secondOwner->m_ReferenceOrdinal = 2;
        fixture.m_World.BeginPlay();
        const std::uint64_t revision =
            fixture.m_World.GetMutationRevision();

        Ant::Scene::ReflectedWorldMutationReferenceContextOwner contexts;
        Ant::Scene::ReflectedWorldMutationReferenceSource references(
            contexts);
        auto begin = fixture.m_World.BeginMutationBatch(&references);
        if (!begin.HasValue())
        {
            return 173;
        }
        Ant::Scene::WorldMutationBatch batch(std::move(begin.GetValue()));
        if (!batch.StageDelete(targetId).HasValue())
        {
            batch.Abort();
            return 174;
        }
        const auto candidate = batch.StageCreate(
            Ant::Scene::WorldMutationActorCreate{
                .m_ReflectedTypeName =
                    "MutationProbeTransactionalActor",
                .m_AuthoredName = "reference-patch-rollback",
                .m_IdClaim =
                    Ant::Scene::WorldMutationIdClaim::Generated(),
            });
        if (!candidate.HasValue())
        {
            batch.Abort();
            return 175;
        }
        auto preparedResult = std::move(batch).PrepareCommit();
        if (!preparedResult.HasValue()
            || ReferenceActor::s_ValidateCount != 2
            || ReferenceActor::s_ApplyCount != 0
            || ReferenceActor::s_RestoreCount != 0)
        {
            return 176;
        }
        Ant::Scene::PreparedWorldMutation prepared =
            std::move(preparedResult.GetValue());

        lifecycle.m_bThrowOnBegin = true;
        const Ant::Memory::MemoryStats antBefore =
            Ant::Memory::GetStats();
        g_GlobalNewAttemptCount = 0;
        g_bFailAllGlobalAllocations = true;
        const Ant::Scene::WorldMutationCommitResult result =
            fixture.m_World.CommitPreparedMutation(std::move(prepared));
        const bool bFailAllStayedArmed = g_bFailAllGlobalAllocations;
        g_bFailAllGlobalAllocations = false;
        const std::size_t globalAttempts = g_GlobalNewAttemptCount;
        const Ant::Memory::MemoryStats antAfter =
            Ant::Memory::GetStats();
        lifecycle.m_bThrowOnBegin = false;

        const bool bExact = result.m_Status
                == Ant::Scene::WorldMutationCommitStatus::
                    PublicationFailedRolledBack
            && !result.m_bPublished
            && result.m_ResultMutationRevision == 0
            && bFailAllStayedArmed
            && globalAttempts == 0
            && antAfter.m_AllocationCount == antBefore.m_AllocationCount
            && ReferenceActor::s_ValidateCount == 6
            && ReferenceActor::s_ApplyCount == 2
            && ReferenceActor::s_RestoreCount == 2
            && ReferenceActor::s_EventCount == 4
            && ReferenceActor::s_Events
                == std::array<int, 4>{ 1, 2, -2, -1 }
            && firstOwner->m_Reference == targetId
            && secondOwner->m_Reference == targetId
            && fixture.m_World.GetSceneObjectRegistry()
                .ResolveActor(targetId).IsResolved()
            && !fixture.m_World.GetSceneObjectRegistry()
                .ResolveActor(candidate.GetValue()).IsResolved()
            && fixture.m_World.GetMutationRevision() == revision
            && lifecycle.m_Value == 0
            && lifecycle.m_ArmCount == 1
            && lifecycle.m_CompensateCount == 1
            && lifecycle.m_ValidateCount == 1
            && Ant::Scene::WorldMutationBatchTestAccess::
                GetActiveGeneration(fixture.m_World) == 0
            && Ant::Scene::WorldMutationBatchTestAccess::
                GetActiveExternalAuthorizationIdentity(fixture.m_World)
                == 0
            && Ant::Scene::WorldMutationBatchTestAccess::
                GetPhase(fixture.m_World) == 0;
        return bExact ? 0 : 177;
    }

    int RunStageEscapeContractProbe()
    {
        try
        {
            return RunFaultInjectionLoop(true) == 0 ? 63 : 64;
        }
        catch (const std::bad_alloc&)
        {
            g_FailGlobalAllocationCountdown = 0;
            const bool bCallbackStillArmed = Ant::Scene::
                WorldMutationBatchTestAccess::
                    ClearStageEntryCallbackForTest();
            return bCallbackStillArmed ? 68 : 0;
        }
    }

    int RunMode(Mode mode)
    {
        Fixture fixture;
        LifecycleState lifecycle{
            .m_World = &fixture.m_World,
        };
        g_LifecycleState = &lifecycle;
        std::array<Ant::Scene::SceneObjectId, 3> continuationRetiredIds{};
        if (mode == Mode::Continuation)
        {
            for (Ant::Scene::SceneObjectId& id : continuationRetiredIds)
            {
                const Ant::Scene::ActorHandle handle =
                    fixture.m_World.SpawnActorByType(
                        "MutationProbeTransactionalActor",
                        "Continuation retirement");
                const Ant::Scene::Actor* const actor =
                    fixture.m_World.ResolveActor(handle);
                if (actor == nullptr)
                {
                    return 15;
                }
                id = actor->GetSceneObjectId();
            }
        }
        FaultReferenceSource references;
        if (mode == Mode::ReferenceDivergence)
        {
            const Ant::Scene::Actor* const owner =
                fixture.m_World.ResolveActor(
                    fixture.m_World.SpawnActor("Reference owner"));
            const Ant::Scene::Actor* const target =
                fixture.m_World.ResolveActor(
                    fixture.m_World.SpawnActor("Reference target"));
            if (owner == nullptr || target == nullptr)
            {
                return 14;
            }
            references.m_State.m_OwnerId = owner->GetSceneObjectId();
            references.m_State.m_TargetId = target->GetSceneObjectId();
        }
        const bool bLifecycleFailure =
            mode == Mode::CompensatedFailure
            || mode == Mode::RecoveryFailure
            || mode == Mode::ExternalRollback
            || mode == Mode::ExternalRollbackFailure
            || mode == Mode::Continuation;
        if (bLifecycleFailure)
        {
            fixture.m_World.BeginPlay();
        }
        lifecycle.m_bThrowOnBegin = bLifecycleFailure;
        lifecycle.m_bCompensateFails = mode == Mode::Continuation;

        const std::size_t beginActorCount = fixture.m_World.GetActorCount();
        const std::uint64_t beginRevision =
            fixture.m_World.GetMutationRevision();
        auto begin = fixture.m_World.BeginMutationBatch(
            mode == Mode::ReferenceDivergence ? &references : nullptr);
        if (!begin.HasValue())
        {
            std::fprintf(stderr, "mode begin failed: %d\n",
                static_cast<int>(begin.GetError()));
            return 1;
        }
        Ant::Scene::WorldMutationBatch batch(std::move(begin.GetValue()));
        const bool bLegacy = mode == Mode::RecoveryFailure;
        auto staged = batch.StageCreate(Ant::Scene::WorldMutationActorCreate{
            .m_ReflectedTypeName = bLegacy
                ? "MutationProbeLegacyActor"
                : "MutationProbeTransactionalActor",
            .m_AuthoredName = "NoAlloc candidate",
        });
        if (!staged.HasValue())
        {
            return 2;
        }
        if (mode == Mode::Continuation)
        {
            for (Ant::Scene::SceneObjectId id : continuationRetiredIds)
            {
                if (!batch.StageDelete(id).HasValue())
                {
                    return 13;
                }
            }
        }

        ExternalState external{
            .m_World = &fixture.m_World,
            .m_CandidateId = staged.GetValue(),
            .m_bRollbackFails =
                mode == Mode::ExternalRollbackFailure
                || mode == Mode::Continuation,
        };
        const bool bUsesExternal = mode == Mode::ExternalRollback
            || mode == Mode::ExternalRollbackFailure
            || mode == Mode::Continuation;
        if (bUsesExternal
            && !batch.SetExternalPublicationHook(
                Ant::Scene::WorldMutationExternalPublicationHook{
                    .m_Context = &external,
                    .m_ValidateExpected = &ValidateExternal,
                    .m_Publish = &PublishExternal,
                    .m_Rollback = &RollbackExternal,
                }).HasValue())
        {
            return 3;
        }
        auto preparation = std::move(batch).PrepareCommit();
        if (!preparation.HasValue())
        {
            return 4;
        }
        if (mode == Mode::ReferenceDivergence)
        {
            references.m_State.m_bExpectedMatches = false;
        }

        const std::uint64_t allocationBaseline =
            Ant::Memory::GetStats().m_AllocationCount;
        g_GlobalNewAttemptCount = 0;
        g_bFailAllGlobalAllocations = true;

        Ant::Scene::WorldMutationCommitStatus resultStatus =
            Ant::Scene::WorldMutationCommitStatus::InvalidOrConsumedToken;
        bool bResultPublished = false;
        std::uint64_t resultRevision = 0;
        std::size_t diagnosticCount = 0;
        bool bReceiptViewsValid = true;
        bool bContinuationDiagnosticsValid = true;
        {
            Ant::Scene::WorldMutationCommitResult directResult;
            if (mode == Mode::Discard)
            {
                {
                    Ant::Scene::PreparedWorldMutation discarded(
                        std::move(preparation.GetValue()));
                }
            }
            else
            {
                directResult = fixture.m_World.CommitPreparedMutation(
                    std::move(preparation.GetValue()));
            }

            const auto directBindings =
                directResult.m_Bindings.GetBindings();
            const auto directDiagnostics =
                directResult.m_PublicationDiagnostics.GetRecords();
            const std::size_t directDiagnosticCount =
                directDiagnostics.size();
            bReceiptViewsValid = bReceiptViewsValid
                && (mode != Mode::Publish
                    || (directBindings.size() == 1
                        && directBindings.front().m_Id == staged.GetValue()))
                && (mode == Mode::Publish || directBindings.empty())
                && (mode == Mode::Publish || mode == Mode::Discard
                    || !directDiagnostics.empty())
                && directResult.m_PublicationDiagnostics.GetDroppedCount() == 0;
            if (mode == Mode::ReferenceDivergence)
            {
                const auto* diagnostic = directDiagnostics.empty()
                    ? nullptr
                    : std::get_if<Ant::Scene::
                        WorldMutationReferenceDiagnostic>(
                            &directDiagnostics.front());
                bReceiptViewsValid = bReceiptViewsValid
                    && diagnostic != nullptr
                    && diagnostic->m_DeclaringTypeName
                        == "FaultReferenceOwner"
                    && diagnostic->m_PropertyPath == "Target"
                    && diagnostic->m_DetectionPhase
                        == Ant::Scene::
                            WorldMutationReferenceDetectionPhase::CommitEntry;
            }

            Ant::Scene::WorldMutationCommitResult movedResult(
                std::move(directResult));
            bReceiptViewsValid = bReceiptViewsValid
                && directResult.m_Bindings.GetBindings().empty()
                && directResult.m_PublicationDiagnostics.GetRecords().empty()
                && directResult.m_PublicationDiagnostics.GetDroppedCount() == 0;
            Ant::Scene::WorldMutationCommitResult assignedResult;
            assignedResult = std::move(movedResult);
            bReceiptViewsValid = bReceiptViewsValid
                && movedResult.m_Bindings.GetBindings().empty()
                && movedResult.m_PublicationDiagnostics.GetRecords().empty()
                && movedResult.m_PublicationDiagnostics.GetDroppedCount() == 0;
            const auto assignedBindings =
                assignedResult.m_Bindings.GetBindings();
            const auto assignedDiagnostics =
                assignedResult.m_PublicationDiagnostics.GetRecords();
            bReceiptViewsValid = bReceiptViewsValid
                && assignedDiagnostics.size() == directDiagnosticCount
                && assignedResult.m_PublicationDiagnostics
                    .GetDroppedCount() == 0
                && (mode != Mode::Publish
                    || (assignedBindings.size() == 1
                        && assignedBindings.front().m_Id == staged.GetValue()
                        && assignedBindings.front().m_ActorHandle.IsValid()
                        && fixture.m_World.GetSceneObjectRegistry()
                            .ResolveActor(staged.GetValue()).m_Actor
                            ->GetHandle()
                            == assignedBindings.front().m_ActorHandle))
                && (mode == Mode::Publish || assignedBindings.empty());
            if (mode == Mode::ReferenceDivergence)
            {
                const auto* diagnostic = assignedDiagnostics.empty()
                    ? nullptr
                    : std::get_if<Ant::Scene::
                        WorldMutationReferenceDiagnostic>(
                            &assignedDiagnostics.front());
                bReceiptViewsValid = bReceiptViewsValid
                    && diagnostic != nullptr
                    && diagnostic->m_DeclaringTypeName
                        == "FaultReferenceOwner"
                    && diagnostic->m_PropertyPath == "Target";
            }
            if (mode == Mode::Continuation)
            {
                bContinuationDiagnosticsValid =
                    assignedDiagnostics.size() == 8;
                if (bContinuationDiagnosticsValid)
                {
                    const auto* const forward = std::get_if<Ant::Scene::
                        WorldMutationLifecycleDiagnostic>(
                            &assignedDiagnostics[0]);
                    const auto* const activationCompensation =
                        std::get_if<Ant::Scene::
                            WorldMutationLifecycleDiagnostic>(
                                &assignedDiagnostics[1]);
                    const auto* const mechanical = std::get_if<Ant::Scene::
                        WorldMutationGlobalDiagnostic>(
                            &assignedDiagnostics[2]);
                    const auto* const externalRollback =
                        std::get_if<Ant::Scene::WorldMutationGlobalDiagnostic>(
                            &assignedDiagnostics[3]);
                    const auto* const cleanup = std::get_if<Ant::Scene::
                        WorldMutationGlobalDiagnostic>(
                            &assignedDiagnostics[7]);
                    bContinuationDiagnosticsValid = forward != nullptr
                        && forward->m_Action
                            == Ant::Scene::SceneLifecycleStage::ActorBeginPlay
                        && forward->m_Phase == Ant::Scene::
                            WorldMutationLifecycleDiagnosticPhase::Forward
                        && forward->m_Outcome == Ant::Scene::
                            WorldMutationLifecycleDiagnosticOutcome::
                                ForwardThrew
                        && activationCompensation != nullptr
                        && activationCompensation->m_Action
                            == Ant::Scene::SceneLifecycleStage::ActorBeginPlay
                        && activationCompensation->m_Phase == Ant::Scene::
                            WorldMutationLifecycleDiagnosticPhase::
                                TransactionalCompensation
                        && activationCompensation->m_Outcome == Ant::Scene::
                            WorldMutationLifecycleDiagnosticOutcome::
                                CompensatorFailed
                        && mechanical != nullptr
                        && mechanical->m_Kind == Ant::Scene::
                            WorldMutationGlobalDiagnosticKind::
                                MechanicalRestoreCompleted
                        && !mechanical->m_Subject.has_value()
                        && externalRollback != nullptr
                        && externalRollback->m_Kind == Ant::Scene::
                            WorldMutationGlobalDiagnosticKind::
                                ExternalRollbackFailed
                        && !externalRollback->m_Subject.has_value()
                        && cleanup != nullptr
                        && cleanup->m_Kind == Ant::Scene::
                            WorldMutationGlobalDiagnosticKind::
                                CandidateCleanupCompleted
                        && !cleanup->m_Subject.has_value();
                    for (std::size_t index = 4;
                        bContinuationDiagnosticsValid && index < 7;
                        ++index)
                    {
                        const auto* const retirementCompensation =
                            std::get_if<Ant::Scene::
                                WorldMutationLifecycleDiagnostic>(
                                    &assignedDiagnostics[index]);
                        bContinuationDiagnosticsValid =
                            retirementCompensation != nullptr
                            && retirementCompensation->m_Action
                                == Ant::Scene::SceneLifecycleStage::ActorEndPlay
                            && retirementCompensation->m_Phase == Ant::Scene::
                                WorldMutationLifecycleDiagnosticPhase::
                                    TransactionalCompensation
                            && retirementCompensation->m_Outcome == Ant::Scene::
                                WorldMutationLifecycleDiagnosticOutcome::
                                    CompensatorFailed;
                    }
                }
            }
            resultStatus = assignedResult.m_Status;
            bResultPublished = assignedResult.m_bPublished;
            resultRevision = assignedResult.m_ResultMutationRevision;
            diagnosticCount = assignedResult.m_PublicationDiagnostics
                .GetRecords().size();
        }
        const std::uint64_t allocationAfter =
            Ant::Memory::GetStats().m_AllocationCount;
        const std::size_t globalNewAttempts = g_GlobalNewAttemptCount;
        const bool bFailAllStayedArmed = g_bFailAllGlobalAllocations;
        g_bFailAllGlobalAllocations = false;

        if (!bFailAllStayedArmed || globalNewAttempts != 0
            || !bReceiptViewsValid || !bContinuationDiagnosticsValid
            || allocationAfter != allocationBaseline)
        {
            return 5;
        }
        if (mode == Mode::Discard)
        {
            if (resultStatus
                    != Ant::Scene::WorldMutationCommitStatus::
                        InvalidOrConsumedToken
                || bResultPublished
                || resultRevision != 0
                || fixture.m_World.GetActorCount() != beginActorCount
                || fixture.m_World.GetMutationRevision() != beginRevision
                || fixture.m_World.GetSceneObjectRegistry()
                    .ResolveActor(staged.GetValue()).IsResolved())
            {
                return 6;
            }
        }
        else if (mode == Mode::Publish)
        {
            if (resultStatus
                    != Ant::Scene::WorldMutationCommitStatus::Published
                || !bResultPublished
                || resultRevision != beginRevision + 1
                || fixture.m_World.GetActorCount() != beginActorCount + 1
                || fixture.m_World.GetMutationRevision() != beginRevision + 1
                || !fixture.m_World.GetSceneObjectRegistry()
                    .ResolveActor(staged.GetValue()).IsResolved())
            {
                return 7;
            }
        }
        else if (mode == Mode::ReferenceDivergence)
        {
            if (resultStatus
                    != Ant::Scene::WorldMutationCommitStatus::StateDiverged
                || bResultPublished
                || resultRevision != 0
                || fixture.m_World.GetActorCount() != beginActorCount
                || fixture.m_World.GetMutationRevision() != beginRevision
                || fixture.m_World.GetSceneObjectRegistry()
                    .ResolveActor(staged.GetValue()).IsResolved()
                || diagnosticCount != 1)
            {
                return 8;
            }
        }
        else
        {
            const bool bExactRollback =
                mode == Mode::CompensatedFailure
                || mode == Mode::ExternalRollback;
            const auto expectedStatus = bExactRollback
                ? Ant::Scene::WorldMutationCommitStatus::
                    PublicationFailedRolledBack
                : Ant::Scene::WorldMutationCommitStatus::RecoveryRequired;
            if (resultStatus != expectedStatus
                || bResultPublished
                || resultRevision
                    != (bExactRollback ? 0 : beginRevision + 1)
                || fixture.m_World.GetActorCount() != beginActorCount
                || fixture.m_World.GetSceneObjectRegistry()
                    .ResolveActor(staged.GetValue()).IsResolved()
                || fixture.m_World.GetMutationRevision()
                    != beginRevision + (bExactRollback ? 0 : 1))
            {
                return 8;
            }
            if (bExactRollback
                && (lifecycle.m_Value != 0
                    || lifecycle.m_CompensateCount != 1
                    || lifecycle.m_ValidateCount != 1))
            {
                return 9;
            }
            if (bUsesExternal
                && (external.m_ValidateCount != 2
                    || external.m_PublishCount != 1
                    || external.m_RollbackCount != 1
                    || !external.m_bPublishSawNew
                    || !external.m_bRollbackSawOld
                    || external.m_bPublished))
            {
                return 10;
            }
            if (mode == Mode::Continuation
                && (lifecycle.m_ArmCount != 4
                    || lifecycle.m_CompensateCount != 4
                    || lifecycle.m_ValidateCount != 0
                    || lifecycle.m_CompensatorDestructionCount != 4
                    || lifecycle.m_ActorDestructionCount != 1
                    || external.m_RollbackCount != 1
                    || diagnosticCount != 8))
            {
                return 11;
            }
            if (mode == Mode::Continuation)
            {
                for (Ant::Scene::SceneObjectId id : continuationRetiredIds)
                {
                    if (!fixture.m_World.GetSceneObjectRegistry()
                            .ResolveActor(id).IsResolved())
                    {
                        return 14;
                    }
                }
            }
        }

        if (lifecycle.m_bDestructorReentryAccepted
            || !fixture.m_World.SpawnActor("continued usability").IsValid())
        {
            return 12;
        }
        return 0;
    }

    int RunTask3FSnapshotNoAllocProbe()
    {
        using SnapshotAccess =
            Ant::Scene::WorldAuthoringSnapshotTestAccess;
        using CaptureStatus =
            Ant::Scene::WorldAuthoringSnapshotCaptureStatus;
        using ValidationStatus =
            Ant::Scene::WorldAuthoringSnapshotValidationStatus;

        (void)Ant::Memory::GetStats();
        Ant::Reflection::TypeRegistry registry;
        if (!Ant::Scene::RegisterSceneReflection(registry).m_bSuccess
            || !registry.Freeze().m_bSuccess)
        {
            return 1;
        }
        Ant::Scene::ActorTypeCatalog catalog;
        if (!catalog.Freeze(registry).m_bSuccess)
        {
            return 2;
        }
        Ant::Scene::World world;
        world.SetTypeRegistry(&registry);
        if (!world.SetActorTypeCatalog(&catalog))
        {
            return 3;
        }

        const Ant::Scene::ActorHandle ownerHandle =
            world.SpawnActor("Task3F snapshot owner");
        const Ant::Scene::ActorHandle reservedHandle =
            world.SpawnActor("Task3F snapshot reserved tombstone");
        const Ant::Scene::ActorHandle freeHandle =
            world.SpawnActor("Task3F snapshot free tombstone");
        Ant::Scene::Actor* const owner = world.ResolveActor(ownerHandle);
        Ant::Scene::Actor* const reservedActor =
            world.ResolveActor(reservedHandle);
        if (owner == nullptr || reservedActor == nullptr
            || !freeHandle.IsValid())
        {
            return 4;
        }
        Ant::Scene::SceneComponent& root =
            owner->AddComponent<Ant::Scene::SceneComponent>();
        Ant::Scene::SceneComponent& child =
            owner->AddComponent<Ant::Scene::SceneComponent>();
        owner->SetRootComponent(&root);
        child.AttachTo(root);
        const Ant::Scene::SceneObjectId reservedId =
            reservedActor->GetSceneObjectId();
        if (!world.ReserveSceneObjectId(reservedId)
            || !world.DestroyActor(reservedHandle)
            || !world.DestroyActor(freeHandle))
        {
            return 5;
        }
        world.ProcessPendingDestroy();
        if (!world.IsSceneObjectIdReserved(reservedId))
        {
            return 6;
        }

        const SnapshotAccess::AuthoringGraphState canonicalGraph =
            SnapshotAccess::CaptureAuthoringGraphState(world);
        if (canonicalGraph.m_FreeActorSlots.size() < 2)
        {
            return 7;
        }
        const std::uint64_t revision = world.GetMutationRevision();

        const Ant::Memory::MemoryStats antStateFailureBefore =
            Ant::Memory::GetStats();
        Ant::Memory::InjectTrackerMetadataAllocationFailureForTesting();
        {
            const Ant::Scene::WorldAuthoringSnapshotCaptureResult failed =
                world.CaptureAuthoringSnapshot(registry, catalog);
            if (failed.m_Status != CaptureStatus::AllocationFailed
                || failed.m_Snapshot != nullptr)
            {
                return 8;
            }
        }
        const Ant::Memory::MemoryStats antStateFailureAfter =
            Ant::Memory::GetStats();
        if (world.GetMutationRevision() != revision
            || SnapshotAccess::CaptureAuthoringGraphState(world)
                != canonicalGraph
            || antStateFailureAfter.m_LiveBytes
                != antStateFailureBefore.m_LiveBytes
            || antStateFailureAfter.m_AllocationCount
                    - antStateFailureBefore.m_AllocationCount
                != antStateFailureAfter.m_FreeCount
                    - antStateFailureBefore.m_FreeCount)
        {
            return 9;
        }

        constexpr std::size_t maxAllocationOrdinal = 1024;
        bool bSawGlobalFailure = false;
        bool bSawGlobalSuccess = false;
        for (std::size_t ordinal = 1;
             ordinal <= maxAllocationOrdinal;
             ++ordinal)
        {
            const Ant::Memory::MemoryStats antBefore =
                Ant::Memory::GetStats();
            bool bIterationSuccess = false;
            {
                g_FailGlobalAllocationCountdown = ordinal;
                const Ant::Scene::WorldAuthoringSnapshotCaptureResult captured =
                    world.CaptureAuthoringSnapshot(registry, catalog);
                const bool bFailureConsumed =
                    g_FailGlobalAllocationCountdown == 0;
                g_FailGlobalAllocationCountdown = 0;
                if (captured.m_Status == CaptureStatus::AllocationFailed)
                {
                    if (!bFailureConsumed || captured.m_Snapshot != nullptr)
                    {
                        return 10;
                    }
                    bSawGlobalFailure = true;
                }
                else if (captured.m_Status == CaptureStatus::Captured)
                {
                    if (bFailureConsumed || captured.m_Snapshot == nullptr
                        || world.ValidateAuthoringSnapshot(*captured.m_Snapshot)
                            != ValidationStatus::Valid)
                    {
                        return 11;
                    }
                    bIterationSuccess = true;
                    bSawGlobalSuccess = true;
                }
                else
                {
                    return 12;
                }
            }
            const Ant::Memory::MemoryStats antAfter =
                Ant::Memory::GetStats();
            if (world.GetMutationRevision() != revision
                || SnapshotAccess::CaptureAuthoringGraphState(world)
                    != canonicalGraph
                || antAfter.m_LiveBytes != antBefore.m_LiveBytes
                || antAfter.m_AllocationCount - antBefore.m_AllocationCount
                    != antAfter.m_FreeCount - antBefore.m_FreeCount)
            {
                return 13;
            }
            if (bIterationSuccess)
            {
                break;
            }
        }
        if (!bSawGlobalFailure || !bSawGlobalSuccess)
        {
            return 14;
        }

        Ant::Scene::WorldAuthoringSnapshotCaptureResult captured =
            world.CaptureAuthoringSnapshot(registry, catalog);
        if (captured.m_Status != CaptureStatus::Captured
            || captured.m_Snapshot == nullptr)
        {
            return 15;
        }
        const std::uint32_t canonicalNextFresh =
            canonicalGraph.m_NextFreshActorGeneration;
        const std::uint32_t driftedNextFresh =
            canonicalNextFresh == std::numeric_limits<std::uint32_t>::max()
            ? 1
            : canonicalNextFresh + 1;
        const Ant::Memory::MemoryStats validationAntBefore =
            Ant::Memory::GetStats();
        g_GlobalNewAttemptCount = 0;
        g_bFailAllGlobalAllocations = true;
        const ValidationStatus validBefore =
            world.ValidateAuthoringSnapshot(*captured.m_Snapshot);
        SnapshotAccess::SetReservationKind(
            world,
            reservedId,
            Ant::Scene::SceneObjectKind::Component);
        const ValidationStatus reservationDrift =
            world.ValidateAuthoringSnapshot(*captured.m_Snapshot);
        SnapshotAccess::SetReservationKind(
            world,
            reservedId,
            Ant::Scene::SceneObjectKind::Actor);
        SnapshotAccess::ReverseFreeActorSlots(world);
        const ValidationStatus freeOrderDrift =
            world.ValidateAuthoringSnapshot(*captured.m_Snapshot);
        SnapshotAccess::ReverseFreeActorSlots(world);
        SnapshotAccess::SetNextFreshActorGeneration(
            world,
            driftedNextFresh);
        const ValidationStatus nextFreshDrift =
            world.ValidateAuthoringSnapshot(*captured.m_Snapshot);
        SnapshotAccess::SetNextFreshActorGeneration(
            world,
            canonicalNextFresh);
        const ValidationStatus validAfter =
            world.ValidateAuthoringSnapshot(*captured.m_Snapshot);
        const std::size_t globalAttempts = g_GlobalNewAttemptCount;
        const bool bFailAllStayedArmed = g_bFailAllGlobalAllocations;
        g_bFailAllGlobalAllocations = false;
        const Ant::Memory::MemoryStats validationAntAfter =
            Ant::Memory::GetStats();
        if (validBefore != ValidationStatus::Valid
            || reservationDrift != ValidationStatus::GraphChanged
            || freeOrderDrift != ValidationStatus::GraphChanged
            || nextFreshDrift != ValidationStatus::GraphChanged
            || validAfter != ValidationStatus::Valid
            || globalAttempts != 0
            || !bFailAllStayedArmed
            || validationAntAfter.m_AllocationCount
                != validationAntBefore.m_AllocationCount
            || validationAntAfter.m_FreeCount
                != validationAntBefore.m_FreeCount
            || validationAntAfter.m_LiveBytes
                != validationAntBefore.m_LiveBytes
            || world.GetMutationRevision() != revision
            || SnapshotAccess::CaptureAuthoringGraphState(world)
                != canonicalGraph)
        {
            return 16;
        }
        return 0;
    }

    bool ParseMode(std::string_view value, Mode& mode) noexcept
    {
        constexpr std::array<std::pair<std::string_view, Mode>, 8> modes{{
            {"--publish", Mode::Publish},
            {"--discard", Mode::Discard},
            {"--compensated-failure", Mode::CompensatedFailure},
            {"--recovery-failure", Mode::RecoveryFailure},
            {"--external-rollback", Mode::ExternalRollback},
            {"--external-rollback-failure", Mode::ExternalRollbackFailure},
            {"--continuation", Mode::Continuation},
            {"--reference-divergence", Mode::ReferenceDivergence},
        }};
        for (const auto& entry : modes)
        {
            if (entry.first == value)
            {
                mode = entry.second;
                return true;
            }
        }
        return false;
    }
}

void* operator new(std::size_t size)
{
    if (g_bFailAllGlobalAllocations)
    {
        ++g_GlobalNewAttemptCount;
        throw std::bad_alloc();
    }
    if (g_FailGlobalAllocationCountdown != 0
        && --g_FailGlobalAllocationCountdown == 0)
    {
        throw std::bad_alloc();
    }
    if (void* memory = std::malloc(size == 0 ? 1 : size))
    {
        return memory;
    }
    throw std::bad_alloc();
}

int main(int argc, char** argv)
{
    if (argc == 2)
    {
        if (std::string_view(argv[1]) == "--fault-injection")
        {
            return RunFaultInjectionLoop();
        }
        if (std::string_view(argv[1]) == "--catalog-handoff-fault")
        {
            return RunCatalogHandoffFaultProbe();
        }
        if (std::string_view(argv[1]) == "--stage-escape-contract")
        {
            return RunStageEscapeContractProbe();
        }
        if (std::string_view(argv[1]) == "--stage-entry-contract")
        {
            return RunStageEntryContractProbe();
        }
        if (std::string_view(argv[1]) == "--task4b-property-stage")
        {
            return RunTask4BPropertyStageNoAlloc();
        }
        if (std::string_view(argv[1])
            == "--task4b-reference-owner-fault")
        {
            return RunTask4BReferenceOwnerFaultProbe();
        }
        if (std::string_view(argv[1])
            == "--task4b-reference-patch")
        {
            return RunTask4BReferencePatchNoAlloc();
        }
        if (std::string_view(argv[1]) == "--task3f-snapshot")
        {
            return RunTask3FSnapshotNoAllocProbe();
        }
        Mode mode = Mode::Publish;
        return ParseMode(argv[1], mode) ? RunMode(mode) : 91;
    }
    if (argc != 1)
    {
        return 92;
    }
    constexpr std::array<Mode, 8> modes{
        Mode::Publish,
        Mode::Discard,
        Mode::CompensatedFailure,
        Mode::RecoveryFailure,
        Mode::ExternalRollback,
        Mode::ExternalRollbackFailure,
        Mode::Continuation,
        Mode::ReferenceDivergence,
    };
    for (std::size_t index = 0; index < modes.size(); ++index)
    {
        const int result = RunMode(modes[index]);
        if (result != 0)
        {
            return static_cast<int>((index + 1) * 20) + result;
        }
    }
    const int faultResult = RunFaultInjectionLoop();
    if (faultResult != 0)
    {
        return 180 + faultResult;
    }
    const int snapshotResult = RunTask3FSnapshotNoAllocProbe();
    return snapshotResult == 0 ? 0 : 220 + snapshotResult;
}
