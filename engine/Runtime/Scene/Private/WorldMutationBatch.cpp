#include "WorldMutationBatch.h"

#include "Actor.h"
#include "ActorTypeCatalog.h"
#include "CameraComponent.h"
#include "Misc/Guid.h"
#include "Memory/MemoryTracker.h"
#include "SceneComponent.h"
#include "SceneReflection.h"
#include "StaticMeshComponent.h"
#include "HeightfieldColliderComponent.h"
#include "DirectionalLightComponent.h"
#include "PreparedAuthoredPropertyAccess.h"
#include "PreparedSceneObjectReferenceAccessBridge.h"
#include "ReflectedSceneObjectTypeAccess.h"
#include "TypeInfo.h"
#include "TypeRegistry.h"
#include "World.h"
#include "TestSupport/WorldMutationBatchTestAccess.h"
#include "WorldMutationExternalPublicationAuthorization.h"

#include <algorithm>
#include <atomic>
#include <limits>
#include <map>
#include <new>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <typeindex>
#include <typeinfo>
#include <utility>
#include <vector>

namespace Ant::Scene
{
    namespace
    {
        struct ExternalPublicationAuthorizationState final
        {
            World* m_World = nullptr;
            std::uint64_t m_Generation = 0;
            std::uint64_t m_AuthorizationIdentity = 0;
            WorldMutationExternalPublicationOperation m_Operation =
                WorldMutationExternalPublicationOperation::Publish;
            std::size_t m_Depth = 0;
        };

        thread_local ExternalPublicationAuthorizationState
            g_ExternalPublicationAuthorization;

        std::atomic<std::uint64_t>
            g_LastExternalPublicationAuthorizationIdentity{0};
        std::atomic<bool> g_bFailPropertyOverlayAllocationForTesting{false};

        struct MutationStageEntryTestCallbackState final
        {
            WorldMutationBatchTestAccess::StageEntryCallback m_Callback =
                nullptr;
            void* m_Context = nullptr;
        };

        constinit thread_local MutationStageEntryTestCallbackState
            g_MutationStageEntryTestCallback;

        struct PreparedPropertyClaimTestCallbackState final
        {
            WorldMutationBatchTestAccess::PreparedPropertyClaimCallback
                m_Callback = nullptr;
            void* m_Context = nullptr;
        };

        constinit thread_local PreparedPropertyClaimTestCallbackState
            g_PreparedPropertyClaimTestCallback;

        struct PreparedPropertyAuthorizationState final
        {
            World* m_World = nullptr;
            std::uint64_t m_Generation = 0;
            std::uint64_t m_AuthorizationIdentity = 0;
            std::uint64_t m_CandidateAssociation = 0;
            SceneObjectId m_TargetId;
            const void* m_Target = nullptr;
            const Ant::Reflection::FrozenPropertyIdentity* m_Property = nullptr;
            std::optional<Ant::Reflection::PropertyValue>* m_CapturedCurrent =
                nullptr;
            std::size_t m_Depth = 0;
            bool m_bPreparation = false;
            bool m_bClaimed = false;
        };

        constinit thread_local PreparedPropertyAuthorizationState
            g_PreparedPropertyAuthorization;

        struct ReferenceAccessPreparationAuthorizationState final
        {
            World* m_World = nullptr;
            std::uint64_t m_Generation = 0;
            std::uint64_t m_AuthorizationIdentity = 0;
            SceneObjectId m_OwnerId;
            const void* m_Owner = nullptr;
            const Ant::Reflection::FrozenPropertyIdentity* m_Property = nullptr;
            SceneObjectId m_ExpectedTarget;
            std::uint64_t m_ContextStamp = 0;
            std::size_t m_Depth = 0;
            bool m_bClaimed = false;
        };

        constinit thread_local ReferenceAccessPreparationAuthorizationState
            g_ReferenceAccessPreparationAuthorization;

        struct ReferencePatchAuthorizationState final
        {
            World* m_World = nullptr;
            std::uint64_t m_Generation = 0;
            std::uint64_t m_AuthorizationIdentity = 0;
            SceneObjectId m_OwnerId;
            void* m_Owner = nullptr;
            const Ant::Reflection::FrozenPropertyIdentity* m_Property = nullptr;
            SceneObjectId m_ExpectedTarget;
            void* m_Context = nullptr;
            std::uint64_t m_ContextStamp = 0;
            PreparedSceneObjectReferenceOperation m_Operation =
                PreparedSceneObjectReferenceOperation::ValidateExpected;
            std::size_t m_Depth = 0;
            bool m_bContextClaimed = false;
            bool m_bOwnerClaimed = false;
        };

        constinit thread_local ReferencePatchAuthorizationState
            g_ReferencePatchAuthorization;

        [[nodiscard]] bool IsSameFrozenProperty(
            const Ant::Reflection::FrozenPropertyIdentity& lhs,
            const Ant::Reflection::FrozenPropertyIdentity& rhs) noexcept
        {
            return lhs.GetDeclaringTypeName() == rhs.GetDeclaringTypeName()
                && lhs.GetCanonicalPropertyPath()
                    == rhs.GetCanonicalPropertyPath()
                && lhs.GetValueType() == rhs.GetValueType()
                && lhs.GetTransactionPolicy() == rhs.GetTransactionPolicy()
                && lhs.GetDeclaringTypeFingerprint()
                    == rhs.GetDeclaringTypeFingerprint();
        }

        void MaybeFailPropertyOverlayAllocationForTesting() noexcept
        {
            if (g_bFailPropertyOverlayAllocationForTesting.exchange(
                    false,
                    std::memory_order_relaxed))
            {
                Ant::Memory::
                    InjectTrackerMetadataAllocationFailureForTesting();
            }
        }

        void InvokeMutationStageEntryTestCallback() noexcept
        {
            const MutationStageEntryTestCallbackState callback =
                g_MutationStageEntryTestCallback;
            g_MutationStageEntryTestCallback = {};
            if (callback.m_Callback != nullptr)
            {
                callback.m_Callback(callback.m_Context);
            }
        }

        [[nodiscard]] std::uint64_t
        AcquireExternalPublicationAuthorizationIdentity() noexcept
        {
            std::uint64_t current =
                g_LastExternalPublicationAuthorizationIdentity.load(
                    std::memory_order_relaxed);
            while (current != std::numeric_limits<std::uint64_t>::max())
            {
                const std::uint64_t next = current + 1;
                if (g_LastExternalPublicationAuthorizationIdentity.
                        compare_exchange_weak(
                            current,
                            next,
                            std::memory_order_relaxed,
                            std::memory_order_relaxed))
                {
                    return next;
                }
            }
            return 0;
        }
    }

    static_assert(std::is_nothrow_move_assignable_v<
        WorldMutationReferenceDiagnostic>);
    static_assert(std::is_nothrow_assignable_v<
        WorldMutationPublicationDiagnostic&,
        WorldMutationLifecycleDiagnostic&&>);
    static_assert(std::is_nothrow_assignable_v<
        WorldMutationPublicationDiagnostic&,
        WorldMutationGlobalDiagnostic&&>);

    class WorldMutationPublicationImage final
    {
    public:
        struct RetainedActorMove final
        {
            SceneObjectId m_Id;
            ActorHandle m_SourceHandle;
            ActorHandle m_FinalHandle;
        };

        struct RetainedComponentMove final
        {
            SceneObjectId m_Id;
            ComponentHandle m_SourceHandle;
            ComponentHandle m_FinalHandle;
        };

        struct ActorImage final
        {
            ActorImage()
                : m_FinalSlots(std::size_t{0})
                , m_FinalFreeSlots(std::size_t{0})
                , m_FinalAuthoredOrder(std::size_t{0})
                , m_RetainedMoves(std::size_t{0})
            {
            }

            SceneObjectId m_ActorId;
            Actor* m_Actor = nullptr;
            ActorHandle m_SourceHandle;
            ActorHandle m_FinalHandle;
            std::vector<Actor::ComponentSlot> m_FinalSlots;
            std::vector<std::uint32_t> m_FinalFreeSlots;
            std::vector<ComponentHandle> m_FinalAuthoredOrder;
            std::vector<RetainedComponentMove> m_RetainedMoves;
            std::size_t m_FinalCount = 0;
            std::uint32_t m_FinalNextFreshGeneration = 1;
            SceneComponent* m_OldRoot = nullptr;
            SceneComponent* m_FinalRoot = nullptr;
            bool m_bProvisionalActor = false;
            bool m_bInstalled = false;
        };

        struct TopologyImage final
        {
            TopologyImage()
                : m_FinalChildren(std::size_t{0})
            {
            }

            SceneObjectId m_ComponentId;
            SceneComponent* m_Component = nullptr;
            SceneComponent* m_OldParent = nullptr;
            SceneComponent* m_FinalParent = nullptr;
            std::vector<SceneComponent*> m_FinalChildren;
            bool m_bInstalled = false;
        };

        struct LifecycleAction final
        {
            WorldMutationDiagnosticSubject m_Subject;
            SceneLifecycleStage m_Action =
                SceneLifecycleStage::ActorBeginPlay;
            Actor* m_Actor = nullptr;
            ActorComponent* m_Component = nullptr;
            Ant::UniquePtr<IWorldMutationLifecycleCompensator> m_Compensator;
            bool m_bRetirement = false;
            bool m_bPreActorBegunPlay = false;
            bool m_bPreActorEndPlayPending = false;
            bool m_bPreComponentRegistered = false;
            bool m_bPreComponentOwnerBegunPlay = false;
            bool m_bArmed = false;
            bool m_bEntered = false;
        };

        struct ReferenceDiagnosticPair final
        {
            ReferenceDiagnosticPair() = default;

            ReferenceDiagnosticPair(
                const WorldMutationReferenceFact& fact,
                SceneObjectKind ownerKind)
                : m_CommitEntry{
                    .m_Owner = WorldMutationDiagnosticSubject{
                        .m_Id = fact.m_OwnerId,
                        .m_Kind = ownerKind,
                    },
                    .m_DeclaringTypeName = fact.m_DeclaringTypeName,
                    .m_PropertyPath = fact.m_PropertyPath,
                    .m_ExpectedTargetId = fact.m_TargetId,
                    .m_ExpectedTargetKind = fact.m_ExpectedTargetKind,
                    .m_ExpectedTargetType = fact.m_ExpectedTargetType,
                    .m_DetectionPhase =
                        WorldMutationReferenceDetectionPhase::CommitEntry,
                }
                , m_PostRetirement{
                    .m_Owner = WorldMutationDiagnosticSubject{
                        .m_Id = fact.m_OwnerId,
                        .m_Kind = ownerKind,
                    },
                    .m_DeclaringTypeName = fact.m_DeclaringTypeName,
                    .m_PropertyPath = fact.m_PropertyPath,
                    .m_ExpectedTargetId = fact.m_TargetId,
                    .m_ExpectedTargetKind = fact.m_ExpectedTargetKind,
                    .m_ExpectedTargetType = fact.m_ExpectedTargetType,
                    .m_DetectionPhase =
                        WorldMutationReferenceDetectionPhase::PostRetirement,
                }
            {
            }

            WorldMutationReferenceDiagnostic m_CommitEntry;
            WorldMutationReferenceDiagnostic m_PostRetirement;
        };

        explicit WorldMutationPublicationImage(World& world)
            : m_FinalActorSlots(std::size_t{0})
            , m_FinalFreeActorSlots(std::size_t{0})
            , m_RetainedActorMoves(std::size_t{0})
            , m_ActorImages(std::size_t{0})
            , m_Topology(std::size_t{0})
            , m_LifecycleActions(std::size_t{0})
            , m_ReferenceDiagnostics(std::size_t{0})
            , m_FinalActorHandles(std::less<SceneObjectId>{})
            , m_FinalComponentHandles(std::less<SceneObjectId>{})
            , m_FinalComponentOwners(std::less<SceneObjectId>{})
            , m_FinalRegistry(world)
        {
        }

        static void BindComponent(
            ActorComponent& component,
            Actor& owner,
            ComponentHandle handle) noexcept
        {
            component.SetOwnerAndHandle(&owner, handle);
        }

        static void ResetComponentBinding(ActorComponent& component) noexcept
        {
            component.ResetOwnerAndHandle();
        }

        static void DispatchComponentRegister(ActorComponent& component)
        {
            component.DispatchRegister();
        }

        static void DispatchComponentUnregister(ActorComponent& component)
        {
            component.DispatchUnregister();
        }

        static void DispatchComponentOwnerBeginPlay(ActorComponent& component)
        {
            component.DispatchOwnerBeginPlay();
        }

        static void InstallTopology(TopologyImage& topology) noexcept
        {
            topology.m_Component->m_Parent = topology.m_FinalParent;
            using std::swap;
            swap(topology.m_Component->m_Children,
                topology.m_FinalChildren);
            topology.m_bInstalled = true;
        }

        static void RestoreTopology(TopologyImage& topology) noexcept
        {
            topology.m_Component->m_Parent = topology.m_OldParent;
            using std::swap;
            swap(topology.m_Component->m_Children,
                topology.m_FinalChildren);
            topology.m_bInstalled = false;
        }

        static void ClearCandidateSeal(ActorComponent& component) noexcept
        {
            component.m_bMutationBatchStructuralSeal = false;
            component.m_MutationBatchGeneration = 0;
            component.m_MutationBatchCandidateAssociation = 0;
        }

        static void DispatchLifecycle(LifecycleAction& action)
        {
            if (action.m_Actor != nullptr)
            {
                if (action.m_Action == SceneLifecycleStage::ActorBeginPlay)
                {
                    action.m_Actor->MutationBatchDispatchBeginPlay();
                }
                else
                {
                    action.m_Actor->MutationBatchDispatchEndPlay();
                }
                return;
            }
            action.m_Component->MutationBatchDispatch(action.m_Action);
        }

        static void InvokeLegacyInverse(LifecycleAction& action)
        {
            if (action.m_Actor != nullptr)
            {
                action.m_Actor->MutationBatchInvokeLegacyInverse(
                    action.m_Action);
                return;
            }
            action.m_Component->MutationBatchInvokeLegacyInverse(
                action.m_Action);
        }

        static void RestoreLifecycleFlags(LifecycleAction& action) noexcept
        {
            if (action.m_Actor != nullptr)
            {
                action.m_Actor->m_bHasBegunPlay =
                    action.m_bPreActorBegunPlay;
                action.m_Actor->m_bEndPlayPending =
                    action.m_bPreActorEndPlayPending;
                return;
            }
            action.m_Component->m_bRegistered =
                action.m_bPreComponentRegistered;
            action.m_Component->m_bOwnerBegunPlay =
                action.m_bPreComponentOwnerBegunPlay;
        }

        std::vector<Level::ActorSlot> m_FinalActorSlots;
        std::vector<std::uint32_t> m_FinalFreeActorSlots;
        std::vector<RetainedActorMove> m_RetainedActorMoves;
        std::vector<ActorImage> m_ActorImages;
        std::vector<TopologyImage> m_Topology;
        std::vector<LifecycleAction> m_LifecycleActions;
        std::vector<ReferenceDiagnosticPair> m_ReferenceDiagnostics;
        std::map<SceneObjectId, ActorHandle> m_FinalActorHandles;
        std::map<SceneObjectId, ComponentHandle> m_FinalComponentHandles;
        std::map<SceneObjectId, ActorHandle> m_FinalComponentOwners;
        SceneObjectRegistry m_FinalRegistry;
        WorldMutationObjectBindingCollection m_Bindings;
        WorldMutationPublicationDiagnostics m_Diagnostics;
        WorldMutationExternalPublicationHook m_ExternalHook;
        std::size_t m_FinalActorCount = 0;
        std::uint32_t m_FinalNextFreshActorGeneration = 1;
        bool m_bHasExternalHook = false;
        bool m_bExternalApplied = false;
        bool m_bLevelInstalled = false;
        bool m_bRegistryInstalled = false;
    };

    class WorldMutationBatch::State final
    {
    public:
        enum class Phase : std::uint8_t
        {
            Recording,
            Preparing,
            Consumed,
        };

        State(
            World* world,
            std::uint64_t generation,
            std::uint64_t externalAuthorizationIdentity,
            std::uint64_t expectedRevision,
            const IWorldMutationReferenceSource* references)
            : m_World(world)
            , m_Generation(generation)
            , m_ExternalAuthorizationIdentity(externalAuthorizationIdentity)
            , m_ExpectedRevision(expectedRevision)
            , m_References(references)
            , m_Claims(std::less<SceneObjectId>{})
            , m_ProvisionalActors(std::less<SceneObjectId>{})
            , m_ProvisionalComponents(std::less<SceneObjectId>{})
            , m_DeletedIds(std::less<SceneObjectId>{})
            , m_ReservationIntents(std::less<SceneObjectId>{})
            , m_ProjectedActorOrder(std::size_t{0})
            , m_ProjectedComponentOrder(std::size_t{0})
            , m_ProjectedOwnerComponentOrders(std::less<SceneObjectId>{})
            , m_ProjectedComponentOwners(std::less<SceneObjectId>{})
            , m_ProjectedRoots(std::less<SceneObjectId>{})
            , m_ProjectedParents(std::less<SceneObjectId>{})
            , m_ProjectedChildren(std::less<SceneObjectId>{})
            , m_CreateOrder(std::size_t{0})
            , m_ReferenceFacts(std::size_t{0})
            , m_PropertyWrites(std::size_t{0})
            , m_ReflectedReferenceBindings(std::size_t{0})
        {
        }

        struct ClaimRecord final
        {
            SceneObjectKind m_Kind = SceneObjectKind::Actor;
            WorldMutationIdClaimKind m_ClaimKind =
                WorldMutationIdClaimKind::Generated;
        };

        struct ProvisionalActor final
        {
            ProvisionalActor(
                Ant::UniquePtr<Actor>&& actor,
                const std::string& reflectedTypeName)
                : m_Actor(std::move(actor))
                , m_ReflectedTypeName(reflectedTypeName)
            {
            }

            Ant::UniquePtr<Actor> m_Actor;
            std::string m_ReflectedTypeName;
        };

        struct ProvisionalComponent final
        {
            ProvisionalComponent(
                Ant::UniquePtr<ActorComponent>&& component,
                SceneObjectId ownerId,
                const std::string& reflectedTypeName)
                : m_Component(std::move(component))
                , m_OwnerId(ownerId)
                , m_ReflectedTypeName(reflectedTypeName)
            {
            }

            Ant::UniquePtr<ActorComponent> m_Component;
            SceneObjectId m_OwnerId;
            std::string m_ReflectedTypeName;
        };

        struct CreateRecord final
        {
            SceneObjectId m_Id;
            SceneObjectKind m_Kind = SceneObjectKind::Actor;
        };

        struct PropertyWrite final
        {
            PropertyWrite(
                SceneObjectId targetId,
                const Ant::Reflection::FrozenPropertyIdentity& property,
                const Ant::Reflection::PropertyValue& baseline,
                const Ant::Reflection::PropertyValue& value,
                bool bActive)
                : m_TargetId(targetId)
                , m_Property(property)
                , m_Baseline(baseline)
                , m_Value(value)
                , m_bActive(bActive)
            {
            }

            SceneObjectId m_TargetId;
            Ant::Reflection::FrozenPropertyIdentity m_Property;
            Ant::Reflection::PropertyValue m_Baseline;
            Ant::Reflection::PropertyValue m_Value;
            bool m_bActive = false;
        };

        struct ReflectedReferenceBinding final
        {
            ReflectedReferenceBinding(
                void* context,
                std::uint64_t contextStamp,
                SceneObjectId ownerId,
                void* ownerAddress,
                const Ant::Reflection::FrozenPropertyIdentity& property,
                SceneObjectId expectedTarget)
                : m_Context(context)
                , m_ContextStamp(contextStamp)
                , m_OwnerId(ownerId)
                , m_OwnerAddress(ownerAddress)
                , m_Property(property)
                , m_ExpectedTarget(expectedTarget)
            {
            }

            void* m_Context = nullptr;
            std::uint64_t m_ContextStamp = 0;
            SceneObjectId m_OwnerId;
            void* m_OwnerAddress = nullptr;
            Ant::Reflection::FrozenPropertyIdentity m_Property;
            SceneObjectId m_ExpectedTarget;
        };

        World* m_World = nullptr;
        std::uint64_t m_Generation = 0;
        std::uint64_t m_ExternalAuthorizationIdentity = 0;
        std::uint64_t m_ExpectedRevision = 0;
        const IWorldMutationReferenceSource* m_References = nullptr;
        const Ant::Reflection::TypeRegistry* m_TypeRegistry = nullptr;
        const ActorTypeCatalog* m_ActorTypeCatalog = nullptr;
        std::map<SceneObjectId, ClaimRecord> m_Claims;
        std::map<SceneObjectId, ProvisionalActor> m_ProvisionalActors;
        std::map<SceneObjectId, ProvisionalComponent> m_ProvisionalComponents;
        std::set<SceneObjectId> m_DeletedIds;
        std::map<SceneObjectId, SceneObjectKind> m_ReservationIntents;
        std::vector<SceneObjectId> m_ProjectedActorOrder;
        std::vector<SceneObjectId> m_ProjectedComponentOrder;
        std::map<SceneObjectId, std::vector<SceneObjectId>>
            m_ProjectedOwnerComponentOrders;
        std::map<SceneObjectId, SceneObjectId> m_ProjectedComponentOwners;
        std::map<SceneObjectId, SceneObjectId> m_ProjectedRoots;
        std::map<SceneObjectId, SceneObjectId> m_ProjectedParents;
        std::map<SceneObjectId, std::vector<SceneObjectId>> m_ProjectedChildren;
        std::vector<CreateRecord> m_CreateOrder;
        std::vector<WorldMutationReferenceFact> m_ReferenceFacts;
        std::vector<Ant::UniquePtr<PropertyWrite>> m_PropertyWrites;
        std::vector<Ant::UniquePtr<ReflectedReferenceBinding>>
            m_ReflectedReferenceBindings;
        WorldMutationExternalPublicationHook m_ExternalHook;
        bool m_bHasExternalHook = false;
        WorldMutationBatchTestAccess::PrepareCorruption
            m_TestPrepareCorruption =
                WorldMutationBatchTestAccess::PrepareCorruption::None;
        Phase m_Phase = Phase::Recording;
        std::uint64_t m_NextCandidateAssociation = 0;
        std::uint64_t m_NextReferenceContextStamp = 0;
    };

    class WorldMutationBatch::PreparedPropertyPreparationScope final
    {
    public:
        PreparedPropertyPreparationScope(
            State& state,
            SceneObjectId targetId,
            const void* target,
            std::uint64_t candidateAssociation,
            const Ant::Reflection::FrozenPropertyIdentity& property,
            std::optional<Ant::Reflection::PropertyValue>& capturedCurrent)
            noexcept
        {
            PreparedPropertyAuthorizationState& authorization =
                g_PreparedPropertyAuthorization;
            if (authorization.m_Depth != 0 || state.m_World == nullptr
                || state.m_Phase != State::Phase::Recording
                || state.m_Generation == 0
                || state.m_ExternalAuthorizationIdentity == 0
                || candidateAssociation == 0)
            {
                return;
            }
            authorization.m_World = state.m_World;
            authorization.m_Generation = state.m_Generation;
            authorization.m_AuthorizationIdentity =
                state.m_ExternalAuthorizationIdentity;
            authorization.m_CandidateAssociation = candidateAssociation;
            authorization.m_TargetId = targetId;
            authorization.m_Target = target;
            authorization.m_Property = &property;
            authorization.m_CapturedCurrent = &capturedCurrent;
            authorization.m_Depth = 1;
            authorization.m_bPreparation = true;
            m_bEntered = true;
        }

        ~PreparedPropertyPreparationScope() noexcept
        {
            if (m_bEntered)
            {
                g_PreparedPropertyAuthorization = {};
            }
        }

    private:
        bool m_bEntered = false;
    };

    class WorldMutationBatch::PreparedPropertyAuthorizationScope final
    {
    public:
        PreparedPropertyAuthorizationScope(
            State& state,
            SceneObjectId targetId,
            Actor& target,
            const Ant::Reflection::FrozenPropertyIdentity& property) noexcept
            : m_Actor(&target)
        {
            Enter(
                state,
                targetId,
                &target,
                target.m_MutationBatchCandidateAssociation,
                property);
            if (m_bEntered)
            {
                ++target.m_MutationBatchAuthoredWriteDepth;
            }
        }

        PreparedPropertyAuthorizationScope(
            State& state,
            SceneObjectId targetId,
            ActorComponent& target,
            const Ant::Reflection::FrozenPropertyIdentity& property) noexcept
            : m_Component(&target)
        {
            Enter(
                state,
                targetId,
                &target,
                target.m_MutationBatchCandidateAssociation,
                property);
            if (m_bEntered)
            {
                ++target.m_MutationBatchAuthoredWriteDepth;
            }
        }

        ~PreparedPropertyAuthorizationScope() noexcept
        {
            if (!m_bEntered)
            {
                return;
            }
            if (m_Actor != nullptr)
            {
                --m_Actor->m_MutationBatchAuthoredWriteDepth;
            }
            if (m_Component != nullptr)
            {
                --m_Component->m_MutationBatchAuthoredWriteDepth;
            }
            g_PreparedPropertyAuthorization = {};
        }

    private:
        void Enter(
            State& state,
            SceneObjectId targetId,
            const void* target,
            std::uint64_t candidateAssociation,
            const Ant::Reflection::FrozenPropertyIdentity& property) noexcept
        {
            PreparedPropertyAuthorizationState& authorization =
                g_PreparedPropertyAuthorization;
            if (authorization.m_Depth != 0 || state.m_World == nullptr
                || state.m_Phase != State::Phase::Recording
                || state.m_Generation == 0
                || state.m_ExternalAuthorizationIdentity == 0
                || candidateAssociation == 0)
            {
                return;
            }
            authorization.m_World = state.m_World;
            authorization.m_Generation = state.m_Generation;
            authorization.m_AuthorizationIdentity =
                state.m_ExternalAuthorizationIdentity;
            authorization.m_CandidateAssociation = candidateAssociation;
            authorization.m_TargetId = targetId;
            authorization.m_Target = target;
            authorization.m_Property = &property;
            authorization.m_Depth = 1;
            m_bEntered = true;
        }

        Actor* m_Actor = nullptr;
        ActorComponent* m_Component = nullptr;
        bool m_bEntered = false;
    };

    class WorldMutationBatch::ReferenceAccessPreparationScope final
    {
    public:
        ReferenceAccessPreparationScope(
            State& state,
            SceneObjectId ownerId,
            const void* owner,
            const Ant::Reflection::FrozenPropertyIdentity& property,
            SceneObjectId expectedTarget,
            std::uint64_t contextStamp) noexcept
        {
            ReferenceAccessPreparationAuthorizationState& authorization =
                g_ReferenceAccessPreparationAuthorization;
            if (authorization.m_Depth != 0 || state.m_World == nullptr
                || state.m_Phase != State::Phase::Preparing
                || state.m_Generation == 0
                || state.m_ExternalAuthorizationIdentity == 0
                || owner == nullptr || contextStamp == 0
                || state.m_World->m_ActiveMutationBatchGeneration
                    != state.m_Generation
                || state.m_World
                       ->m_ActiveMutationExternalAuthorizationIdentity
                    != state.m_ExternalAuthorizationIdentity
                || state.m_World->m_MutationBatchPhase
                    != World::MutationBatchPhase::Preparing)
            {
                return;
            }
            authorization.m_World = state.m_World;
            authorization.m_Generation = state.m_Generation;
            authorization.m_AuthorizationIdentity =
                state.m_ExternalAuthorizationIdentity;
            authorization.m_OwnerId = ownerId;
            authorization.m_Owner = owner;
            authorization.m_Property = &property;
            authorization.m_ExpectedTarget = expectedTarget;
            authorization.m_ContextStamp = contextStamp;
            authorization.m_Depth = 1;
            m_bEntered = true;
        }

        ~ReferenceAccessPreparationScope() noexcept
        {
            if (m_bEntered)
            {
                g_ReferenceAccessPreparationAuthorization = {};
            }
        }

        [[nodiscard]] bool WasClaimed() const noexcept
        {
            return m_bEntered
                && g_ReferenceAccessPreparationAuthorization.m_bClaimed;
        }

    private:
        bool m_bEntered = false;
    };

    class WorldMutationBatch::ReferencePatchAuthorizationScope final
    {
    public:
        ReferencePatchAuthorizationScope(
            State& state,
            const WorldMutationReferenceFact& fact,
            PreparedSceneObjectReferenceOperation operation,
            World::MutationBatchPhase expectedPhase) noexcept
        {
            ReferencePatchAuthorizationState& authorization =
                g_ReferencePatchAuthorization;
            if (authorization.m_Depth != 0)
            {
                authorization.m_Depth = 2;
                return;
            }
            if (state.m_World == nullptr
                || state.m_Generation == 0
                || state.m_ExternalAuthorizationIdentity == 0
                || state.m_World->m_ActiveMutationBatchGeneration
                    != state.m_Generation
                || state.m_World
                       ->m_ActiveMutationExternalAuthorizationIdentity
                    != state.m_ExternalAuthorizationIdentity
                || state.m_World->m_MutationBatchPhase != expectedPhase
                || (expectedPhase == World::MutationBatchPhase::Preparing
                    && state.m_Phase != State::Phase::Preparing)
                || (expectedPhase != World::MutationBatchPhase::Preparing
                    && state.m_Phase != State::Phase::Consumed)
                || (operation
                        != PreparedSceneObjectReferenceOperation::
                            ValidateExpected
                    && expectedPhase
                        != World::MutationBatchPhase::Committing))
            {
                return;
            }
            const State::ReflectedReferenceBinding* binding = nullptr;
            for (const Ant::UniquePtr<State::ReflectedReferenceBinding>& entry :
                state.m_ReflectedReferenceBindings)
            {
                if (entry != nullptr
                    && entry->m_Context == fact.m_Access.m_Context)
                {
                    if (binding != nullptr)
                    {
                        return;
                    }
                    binding = entry.Get();
                }
            }
            if (binding == nullptr || binding->m_Context == nullptr
                || binding->m_ContextStamp == 0
                || binding->m_OwnerAddress == nullptr
                || binding->m_OwnerId != fact.m_OwnerId
                || binding->m_ExpectedTarget != fact.m_TargetId
                || binding->m_Property.GetDeclaringTypeName()
                    != fact.m_DeclaringTypeName
                || binding->m_Property.GetCanonicalPropertyPath()
                    != fact.m_PropertyPath)
            {
                return;
            }
            authorization.m_World = state.m_World;
            authorization.m_Generation = state.m_Generation;
            authorization.m_AuthorizationIdentity =
                state.m_ExternalAuthorizationIdentity;
            authorization.m_OwnerId = binding->m_OwnerId;
            authorization.m_Owner = binding->m_OwnerAddress;
            authorization.m_Property = &binding->m_Property;
            authorization.m_ExpectedTarget = binding->m_ExpectedTarget;
            authorization.m_Context = binding->m_Context;
            authorization.m_ContextStamp = binding->m_ContextStamp;
            authorization.m_Operation = operation;
            authorization.m_Depth = 1;
            m_bEntered = true;
        }

        ~ReferencePatchAuthorizationScope() noexcept
        {
            if (m_bEntered)
            {
                g_ReferencePatchAuthorization = {};
            }
        }

    private:
        bool m_bEntered = false;
    };

    bool PreparedSceneObjectReferenceAccessBridge::CaptureAuthorization(
        const void* owner,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        SceneObjectId expectedTarget,
        std::uint64_t& authorizationIdentity,
        std::uint64_t& contextStamp)
    {
        authorizationIdentity = 0;
        contextStamp = 0;
        ReferenceAccessPreparationAuthorizationState& authorization =
            g_ReferenceAccessPreparationAuthorization;
        if (authorization.m_Depth != 1 || authorization.m_bClaimed
            || authorization.m_World == nullptr
            || authorization.m_Generation == 0
            || authorization.m_AuthorizationIdentity == 0
            || authorization.m_ContextStamp == 0
            || authorization.m_Owner != owner
            || authorization.m_Property == nullptr
            || !IsSameFrozenProperty(*authorization.m_Property, property)
            || authorization.m_ExpectedTarget != expectedTarget)
        {
            // A direct Reflection preparation is allowed to produce a token,
            // but its zero identity/stamp can never match a Scene patch scope.
            // The production source additionally requires WasClaimed().
            return true;
        }
        authorization.m_bClaimed = true;
        authorizationIdentity = authorization.m_AuthorizationIdentity;
        contextStamp = authorization.m_ContextStamp;
        return true;
    }

    bool PreparedSceneObjectReferenceAccessBridge::ClaimContextAuthorization(
        const void* context,
        SceneObjectId ownerId,
        SceneObjectId expectedTarget,
        PreparedSceneObjectReferenceOperation operation) noexcept
    {
        ReferencePatchAuthorizationState& authorization =
            g_ReferencePatchAuthorization;
        if (authorization.m_Depth != 1
            || authorization.m_bContextClaimed
            || authorization.m_bOwnerClaimed
            || authorization.m_Context != context
            || authorization.m_OwnerId != ownerId
            || authorization.m_ExpectedTarget != expectedTarget
            || authorization.m_Operation != operation
            || authorization.m_World == nullptr
            || authorization.m_Generation == 0
            || authorization.m_AuthorizationIdentity == 0
            || authorization.m_ContextStamp == 0)
        {
            return false;
        }
        authorization.m_bContextClaimed = true;
        return true;
    }

    bool PreparedSceneObjectReferenceAccessBridge::
    ClaimCurrentContextAuthorization(
        const void* context,
        PreparedSceneObjectReferenceOperation operation) noexcept
    {
        const ReferencePatchAuthorizationState& authorization =
            g_ReferencePatchAuthorization;
        return ClaimContextAuthorization(
            context,
            authorization.m_OwnerId,
            authorization.m_ExpectedTarget,
            operation);
    }

    void* PreparedSceneObjectReferenceAccessBridge::ClaimOwnerAuthorization(
        const void* owner,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        SceneObjectId expectedTarget,
        std::uint64_t authorizationIdentity,
        std::uint64_t contextStamp,
        PreparedSceneObjectReferenceOperation operation) noexcept
    {
        ReferencePatchAuthorizationState& authorization =
            g_ReferencePatchAuthorization;
        if (authorization.m_Depth != 1
            || !authorization.m_bContextClaimed
            || authorization.m_bOwnerClaimed
            || authorization.m_Owner != owner
            || authorization.m_Property == nullptr
            || !IsSameFrozenProperty(*authorization.m_Property, property)
            || authorization.m_ExpectedTarget != expectedTarget
            || authorization.m_AuthorizationIdentity
                != authorizationIdentity
            || authorization.m_ContextStamp != contextStamp
            || authorization.m_Operation != operation)
        {
            return nullptr;
        }
        authorization.m_bOwnerClaimed = true;
        return authorization.m_Owner;
    }

    bool PreparedAuthoredPropertyAccess::CaptureActorAuthorization(
        const void* targetAddress,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        const Ant::Reflection::PropertyValue& currentValue,
        std::uint64_t& authorizationIdentity,
        std::uint64_t& candidateAssociation)
    {
        authorizationIdentity = 0;
        candidateAssociation = 0;
        const PreparedPropertyAuthorizationState& authorization =
            g_PreparedPropertyAuthorization;
        if (!authorization.m_bPreparation || authorization.m_Depth != 1
            || authorization.m_Target != targetAddress
            || authorization.m_Property == nullptr
            || authorization.m_CapturedCurrent == nullptr
            || !IsSameFrozenProperty(*authorization.m_Property, property)
            || authorization.m_World == nullptr
            || authorization.m_Generation == 0
            || authorization.m_AuthorizationIdentity == 0
            || authorization.m_CandidateAssociation == 0)
        {
            return false;
        }
        const auto* const target = static_cast<const Actor*>(targetAddress);
        if (authorization.m_World->m_ActiveMutationBatchGeneration
                != authorization.m_Generation
            || authorization.m_World
                   ->m_ActiveMutationExternalAuthorizationIdentity
                != authorization.m_AuthorizationIdentity
            || authorization.m_World->m_MutationBatchPhase
                != World::MutationBatchPhase::Recording
            || !target->m_bMutationBatchStructuralSeal
            || target->m_MutationBatchGeneration != authorization.m_Generation
            || target->m_MutationBatchCandidateAssociation
                != authorization.m_CandidateAssociation
            || target->m_MutationBatchAuthoredWriteDepth != 0
            || target->GetSceneObjectId() != authorization.m_TargetId)
        {
            return false;
        }
        authorization.m_CapturedCurrent->emplace(currentValue);
        authorizationIdentity = authorization.m_AuthorizationIdentity;
        candidateAssociation = authorization.m_CandidateAssociation;
        return true;
    }

    bool PreparedAuthoredPropertyAccess::CaptureComponentAuthorization(
        const void* targetAddress,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        const Ant::Reflection::PropertyValue& currentValue,
        std::uint64_t& authorizationIdentity,
        std::uint64_t& candidateAssociation)
    {
        authorizationIdentity = 0;
        candidateAssociation = 0;
        const PreparedPropertyAuthorizationState& authorization =
            g_PreparedPropertyAuthorization;
        if (!authorization.m_bPreparation || authorization.m_Depth != 1
            || authorization.m_Target != targetAddress
            || authorization.m_Property == nullptr
            || authorization.m_CapturedCurrent == nullptr
            || !IsSameFrozenProperty(*authorization.m_Property, property)
            || authorization.m_World == nullptr
            || authorization.m_Generation == 0
            || authorization.m_AuthorizationIdentity == 0
            || authorization.m_CandidateAssociation == 0)
        {
            return false;
        }
        const auto* const target =
            static_cast<const ActorComponent*>(targetAddress);
        if (authorization.m_World->m_ActiveMutationBatchGeneration
                != authorization.m_Generation
            || authorization.m_World
                   ->m_ActiveMutationExternalAuthorizationIdentity
                != authorization.m_AuthorizationIdentity
            || authorization.m_World->m_MutationBatchPhase
                != World::MutationBatchPhase::Recording
            || !target->m_bMutationBatchStructuralSeal
            || target->m_MutationBatchGeneration != authorization.m_Generation
            || target->m_MutationBatchCandidateAssociation
                != authorization.m_CandidateAssociation
            || target->m_MutationBatchAuthoredWriteDepth != 0
            || target->GetSceneObjectId() != authorization.m_TargetId)
        {
            return false;
        }
        authorization.m_CapturedCurrent->emplace(currentValue);
        authorizationIdentity = authorization.m_AuthorizationIdentity;
        candidateAssociation = authorization.m_CandidateAssociation;
        return true;
    }

    bool PreparedAuthoredPropertyAccess::ApplyActorDebugLabel(
        void* targetAddress,
        std::string&& value,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        std::uint64_t authorizationIdentity,
        std::uint64_t candidateAssociation) noexcept
    {
        Actor* const target = ClaimActorAuthorization(
            targetAddress,
            property,
            authorizationIdentity,
            candidateAssociation);
        return target != nullptr
            && target->SetDebugLabelConcrete(value, true);
    }

    Actor* PreparedAuthoredPropertyAccess::ClaimActorAuthorization(
        void* targetAddress,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        std::uint64_t authorizationIdentity,
        std::uint64_t candidateAssociation) noexcept
    {
        PreparedPropertyAuthorizationState& authorization =
            g_PreparedPropertyAuthorization;
        if (authorization.m_bPreparation || authorization.m_Depth != 1
            || authorization.m_bClaimed
            || authorization.m_Target != targetAddress
            || authorization.m_Property == nullptr
            || authorization.m_AuthorizationIdentity != authorizationIdentity
            || authorization.m_CandidateAssociation != candidateAssociation
            || !IsSameFrozenProperty(*authorization.m_Property, property)
            || authorization.m_World == nullptr
            || authorization.m_World->m_ActiveMutationBatchGeneration
                != authorization.m_Generation
            || authorization.m_World
                   ->m_ActiveMutationExternalAuthorizationIdentity
                != authorizationIdentity
            || authorization.m_World->m_MutationBatchPhase
                != World::MutationBatchPhase::Recording)
        {
            return nullptr;
        }
        auto* const target = static_cast<Actor*>(targetAddress);
        if (!target->m_bMutationBatchStructuralSeal
            || target->m_MutationBatchGeneration != authorization.m_Generation
            || target->m_MutationBatchCandidateAssociation
                != candidateAssociation
            || target->m_MutationBatchAuthoredWriteDepth != 1
            || target->GetSceneObjectId() != authorization.m_TargetId)
        {
            return nullptr;
        }
        authorization.m_bClaimed = true;
        const PreparedPropertyClaimTestCallbackState testCallback =
            g_PreparedPropertyClaimTestCallback;
        g_PreparedPropertyClaimTestCallback = {};
        if (testCallback.m_Callback != nullptr)
        {
            testCallback.m_Callback(testCallback.m_Context);
        }
        return target;
    }

    bool PreparedAuthoredPropertyAccess::IsClaimedActor(
        const Actor& target) noexcept
    {
        const PreparedPropertyAuthorizationState& authorization =
            g_PreparedPropertyAuthorization;
        return !authorization.m_bPreparation
            && authorization.m_Depth == 1
            && authorization.m_bClaimed
            && authorization.m_Target == &target
            && authorization.m_Property != nullptr;
    }

    ActorComponent*
    PreparedAuthoredPropertyAccess::ClaimComponentAuthorization(
        void* targetAddress,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        std::uint64_t authorizationIdentity,
        std::uint64_t candidateAssociation) noexcept
    {
        PreparedPropertyAuthorizationState& authorization =
            g_PreparedPropertyAuthorization;
        if (authorization.m_bPreparation || authorization.m_Depth != 1
            || authorization.m_bClaimed
            || authorization.m_Target != targetAddress
            || authorization.m_Property == nullptr
            || authorization.m_AuthorizationIdentity != authorizationIdentity
            || authorization.m_CandidateAssociation != candidateAssociation
            || !IsSameFrozenProperty(*authorization.m_Property, property)
            || authorization.m_World == nullptr
            || authorization.m_World->m_ActiveMutationBatchGeneration
                != authorization.m_Generation
            || authorization.m_World
                   ->m_ActiveMutationExternalAuthorizationIdentity
                != authorizationIdentity
            || authorization.m_World->m_MutationBatchPhase
                != World::MutationBatchPhase::Recording)
        {
            return nullptr;
        }
        auto* const target = static_cast<ActorComponent*>(targetAddress);
        if (!target->m_bMutationBatchStructuralSeal
            || target->m_MutationBatchGeneration != authorization.m_Generation
            || target->m_MutationBatchCandidateAssociation
                != candidateAssociation
            || target->m_MutationBatchAuthoredWriteDepth != 1
            || target->GetSceneObjectId() != authorization.m_TargetId)
        {
            return nullptr;
        }
        authorization.m_bClaimed = true;
        const PreparedPropertyClaimTestCallbackState testCallback =
            g_PreparedPropertyClaimTestCallback;
        g_PreparedPropertyClaimTestCallback = {};
        if (testCallback.m_Callback != nullptr)
        {
            testCallback.m_Callback(testCallback.m_Context);
        }
        return target;
    }

    bool PreparedAuthoredPropertyAccess::IsClaimedComponent(
        const ActorComponent& target) noexcept
    {
        const PreparedPropertyAuthorizationState& authorization =
            g_PreparedPropertyAuthorization;
        return !authorization.m_bPreparation
            && authorization.m_Depth == 1
            && authorization.m_bClaimed
            && authorization.m_Target == &target
            && authorization.m_Property != nullptr;
    }

    bool PreparedAuthoredPropertyAccess::ApplyComponentActive(
        void* targetAddress,
        bool&& value,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        std::uint64_t authorizationIdentity,
        std::uint64_t candidateAssociation) noexcept
    {
        ActorComponent* const target = ClaimComponentAuthorization(
            targetAddress,
            property,
            authorizationIdentity,
            candidateAssociation);
        return target != nullptr
            && target->SetActiveConcrete(value, true);
    }

    bool PreparedAuthoredPropertyAccess::ApplySceneRelativeTransform(
        void* targetAddress,
        Ant::Math::Transform&& value,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        std::uint64_t authorizationIdentity,
        std::uint64_t candidateAssociation) noexcept
    {
        ActorComponent* const target = ClaimComponentAuthorization(
            targetAddress,
            property,
            authorizationIdentity,
            candidateAssociation);
        return target != nullptr
            && static_cast<SceneComponent*>(target)
                ->SetRelativeTransformConcrete(value, true);
    }

    bool PreparedAuthoredPropertyAccess::ApplyStaticMeshReference(
        void* targetAddress,
        Ant::Asset::AssetReference&& value,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        std::uint64_t authorizationIdentity,
        std::uint64_t candidateAssociation) noexcept
    {
        ActorComponent* const target = ClaimComponentAuthorization(
            targetAddress,
            property,
            authorizationIdentity,
            candidateAssociation);
        return target != nullptr
            && static_cast<StaticMeshComponent*>(target)
                ->SetStaticMeshReferenceConcrete(value, true);
    }

    bool PreparedAuthoredPropertyAccess::ApplyMaterialReference(
        void* targetAddress,
        Ant::Asset::AssetReference&& value,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        std::uint64_t authorizationIdentity,
        std::uint64_t candidateAssociation) noexcept
    {
        ActorComponent* const target = ClaimComponentAuthorization(
            targetAddress,
            property,
            authorizationIdentity,
            candidateAssociation);
        return target != nullptr
            && static_cast<StaticMeshComponent*>(target)
                ->SetMaterialReferenceConcrete(value, true);
    }

    bool PreparedAuthoredPropertyAccess::ApplyMaterialBaseColor(
        void* targetAddress,
        Ant::Math::LinearColor&& value,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        std::uint64_t authorizationIdentity,
        std::uint64_t candidateAssociation) noexcept
    {
        ActorComponent* const target = ClaimComponentAuthorization(
            targetAddress,
            property,
            authorizationIdentity,
            candidateAssociation);
        return target != nullptr
            && static_cast<StaticMeshComponent*>(target)
                ->SetMaterialBaseColorConcrete(value, true);
    }

    bool PreparedAuthoredPropertyAccess::ApplyCameraFieldOfView(
        void* targetAddress,
        double&& value,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        std::uint64_t authorizationIdentity,
        std::uint64_t candidateAssociation) noexcept
    {
        ActorComponent* const target = ClaimComponentAuthorization(
            targetAddress,
            property,
            authorizationIdentity,
            candidateAssociation);
        if (target == nullptr)
        {
            return false;
        }
        auto* const camera = static_cast<CameraComponent*>(target);
        return camera->SetPerspectiveConcrete(
            value,
            camera->GetAspectRatio(),
            camera->GetNearClipPlane(),
            camera->GetFarClipPlane(),
            true);
    }

    bool PreparedAuthoredPropertyAccess::ApplyCameraAspectRatio(
        void* targetAddress,
        double&& value,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        std::uint64_t authorizationIdentity,
        std::uint64_t candidateAssociation) noexcept
    {
        ActorComponent* const target = ClaimComponentAuthorization(
            targetAddress,
            property,
            authorizationIdentity,
            candidateAssociation);
        if (target == nullptr)
        {
            return false;
        }
        auto* const camera = static_cast<CameraComponent*>(target);
        return camera->SetPerspectiveConcrete(
            camera->GetFieldOfViewYDegrees(),
            value,
            camera->GetNearClipPlane(),
            camera->GetFarClipPlane(),
            true);
    }

    bool PreparedAuthoredPropertyAccess::ApplyCameraNearClipPlane(
        void* targetAddress,
        double&& value,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        std::uint64_t authorizationIdentity,
        std::uint64_t candidateAssociation) noexcept
    {
        ActorComponent* const target = ClaimComponentAuthorization(
            targetAddress,
            property,
            authorizationIdentity,
            candidateAssociation);
        if (target == nullptr)
        {
            return false;
        }
        auto* const camera = static_cast<CameraComponent*>(target);
        return camera->SetPerspectiveConcrete(
            camera->GetFieldOfViewYDegrees(),
            camera->GetAspectRatio(),
            value,
            camera->GetFarClipPlane(),
            true);
    }

    bool PreparedAuthoredPropertyAccess::ApplyCameraFarClipPlane(
        void* targetAddress,
        double&& value,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        std::uint64_t authorizationIdentity,
        std::uint64_t candidateAssociation) noexcept
    {
        ActorComponent* const target = ClaimComponentAuthorization(
            targetAddress,
            property,
            authorizationIdentity,
            candidateAssociation);
        if (target == nullptr)
        {
            return false;
        }
        auto* const camera = static_cast<CameraComponent*>(target);
        return camera->SetPerspectiveConcrete(
            camera->GetFieldOfViewYDegrees(),
            camera->GetAspectRatio(),
            camera->GetNearClipPlane(),
            value,
            true);
    }

    bool PreparedAuthoredPropertyAccess::ApplyDirectionalLightEnabled(
        void* targetAddress,
        bool&& value,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        std::uint64_t authorizationIdentity,
        std::uint64_t candidateAssociation) noexcept
    {
        ActorComponent* const target = ClaimComponentAuthorization(
            targetAddress,
            property,
            authorizationIdentity,
            candidateAssociation);
        return target != nullptr
            && static_cast<DirectionalLightComponent*>(target)
                ->SetLightEnabledConcrete(value, true);
    }

    bool PreparedAuthoredPropertyAccess::ApplyDirectionalLightColor(
        void* targetAddress,
        Ant::Math::LinearColor&& value,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        std::uint64_t authorizationIdentity,
        std::uint64_t candidateAssociation) noexcept
    {
        ActorComponent* const target = ClaimComponentAuthorization(
            targetAddress,
            property,
            authorizationIdentity,
            candidateAssociation);
        return target != nullptr
            && static_cast<DirectionalLightComponent*>(target)
                ->SetLightColorConcrete(value, true);
    }

    bool PreparedAuthoredPropertyAccess::ApplyDirectionalLightIntensity(
        void* targetAddress,
        float&& value,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        std::uint64_t authorizationIdentity,
        std::uint64_t candidateAssociation) noexcept
    {
        ActorComponent* const target = ClaimComponentAuthorization(
            targetAddress,
            property,
            authorizationIdentity,
            candidateAssociation);
        return target != nullptr
            && static_cast<DirectionalLightComponent*>(target)
                ->SetIntensityConcrete(value, true);
    }

    class PreparedWorldMutation::State final
    {
    public:
        World* m_World = nullptr;
        std::uint64_t m_Generation = 0;
        std::uint64_t m_ExpectedRevision = 0;
        Ant::UniquePtr<WorldMutationPublicationImage> m_PublicationImage;
        Ant::UniquePtr<WorldMutationBatch::State> m_BatchState;
    };

    WorldMutationExternalPublicationAuthorizationScope::
        WorldMutationExternalPublicationAuthorizationScope(
            World& world,
            std::uint64_t generation,
            std::uint64_t authorizationIdentity,
            WorldMutationExternalPublicationOperation operation) noexcept
        : m_bEntered(true)
    {
        ExternalPublicationAuthorizationState& authorization =
            g_ExternalPublicationAuthorization;
        if (authorization.m_Depth == 0)
        {
            authorization.m_World = &world;
            authorization.m_Generation = generation;
            authorization.m_AuthorizationIdentity = authorizationIdentity;
            authorization.m_Operation = operation;
        }
        ++authorization.m_Depth;
    }

    WorldMutationExternalPublicationAuthorizationScope::
        ~WorldMutationExternalPublicationAuthorizationScope() noexcept
    {
        if (!m_bEntered)
        {
            return;
        }
        ExternalPublicationAuthorizationState& authorization =
            g_ExternalPublicationAuthorization;
        if (authorization.m_Depth != 0)
        {
            --authorization.m_Depth;
        }
        if (authorization.m_Depth == 0)
        {
            authorization = {};
        }
    }

    WorldMutationExternalPublicationAuthorizationToken
    WorldMutationExternalPublicationAuthorization::Capture(
        const WorldMutationBatch& batch) noexcept
    {
        WorldMutationExternalPublicationAuthorizationToken token;
        if (batch.m_State != nullptr)
        {
            token.m_World = batch.m_State->m_World;
            token.m_Generation = batch.m_State->m_Generation;
            token.m_AuthorizationIdentity =
                batch.m_State->m_ExternalAuthorizationIdentity;
        }
        return token;
    }

    bool WorldMutationExternalPublicationAuthorization::IsAuthorized(
        const World& world,
        const WorldMutationExternalPublicationAuthorizationToken& token,
        WorldMutationExternalPublicationOperation operation) noexcept
    {
        const ExternalPublicationAuthorizationState& authorization =
            g_ExternalPublicationAuthorization;
        const World* const liveWorld = &world;
        if (token.m_World != liveWorld || token.m_Generation == 0
            || token.m_AuthorizationIdentity == 0
            || authorization.m_Depth != 1
            || authorization.m_World != liveWorld
            || authorization.m_Generation != token.m_Generation
            || authorization.m_AuthorizationIdentity
                != token.m_AuthorizationIdentity
            || authorization.m_Operation != operation)
        {
            return false;
        }
        return world.m_ActiveMutationBatchGeneration == token.m_Generation
            && world.m_ActiveMutationExternalAuthorizationIdentity
                == token.m_AuthorizationIdentity
            && world.m_MutationBatchPhase
                == World::MutationBatchPhase::Committing
            && world.m_PublicOperationDepth == 1;
    }

    std::span<const SceneObjectId>
    WorldMutationBatchTestAccess::GetProjectedActorOrder(
        const WorldMutationBatch& batch) noexcept
    {
        if (batch.m_State == nullptr)
        {
            return {};
        }
        return batch.m_State->m_ProjectedActorOrder;
    }

    std::span<const SceneObjectId>
    WorldMutationBatchTestAccess::GetProjectedComponentOrder(
        const WorldMutationBatch& batch) noexcept
    {
        if (batch.m_State == nullptr)
        {
            return {};
        }
        return batch.m_State->m_ProjectedComponentOrder;
    }

    std::span<const SceneObjectId>
    WorldMutationBatchTestAccess::GetProjectedOwnerComponentOrder(
        const WorldMutationBatch& batch,
        SceneObjectId ownerId) noexcept
    {
        if (batch.m_State == nullptr)
        {
            return {};
        }
        const auto found =
            batch.m_State->m_ProjectedOwnerComponentOrders.find(ownerId);
        return found != batch.m_State->m_ProjectedOwnerComponentOrders.end()
            ? std::span<const SceneObjectId>(found->second)
            : std::span<const SceneObjectId>{};
    }

    std::size_t WorldMutationBatchTestAccess::GetClaimCount(
        const WorldMutationBatch& batch) noexcept
    {
        return batch.m_State != nullptr ? batch.m_State->m_Claims.size() : 0;
    }

    WorldMutationBatchTestAccess::RecordingSnapshot
    WorldMutationBatchTestAccess::CaptureRecordingSnapshot(
        const WorldMutationBatch& batch)
    {
        RecordingSnapshot snapshot;
        if (batch.m_State == nullptr)
        {
            return snapshot;
        }
        const WorldMutationBatch::State& state = *batch.m_State;
        snapshot.m_World = state.m_World;
        snapshot.m_Generation = state.m_Generation;
        snapshot.m_ExternalAuthorizationIdentity =
            state.m_ExternalAuthorizationIdentity;
        snapshot.m_ExpectedRevision = state.m_ExpectedRevision;
        snapshot.m_TypeRegistry = state.m_TypeRegistry;
        snapshot.m_ActorTypeCatalog = state.m_ActorTypeCatalog;
        snapshot.m_References = state.m_References;
        const auto makePropertyFingerprint = [](
            const Ant::Reflection::FrozenPropertyIdentity& identity,
            bool bSuccess,
            const Ant::Reflection::PropertyValue& value,
            const std::string& message)
        {
            return RecordingPropertyValueFingerprint{
                .m_DeclaringTypeName = identity.GetDeclaringTypeName(),
                .m_CanonicalPropertyPath =
                    identity.GetCanonicalPropertyPath(),
                .m_ValueType = identity.GetValueType(),
                .m_TransactionPolicy = identity.GetTransactionPolicy(),
                .m_DeclaringTypeFingerprint =
                    identity.GetDeclaringTypeFingerprint(),
                .m_bSuccess = bSuccess,
                .m_Value = value,
                .m_Message = message,
            };
        };
        const auto captureAuthoredProperties = [&] (
            const void* target,
            const std::string& reflectedTypeName,
            std::vector<RecordingPropertyValueFingerprint>& output)
        {
            if (state.m_TypeRegistry == nullptr)
            {
                return;
            }
            std::vector<const Ant::Reflection::TypeInfo*> hierarchy(
                std::size_t{0});
            const Ant::Reflection::TypeInfo* current =
                state.m_TypeRegistry->FindType(reflectedTypeName);
            std::size_t remaining = state.m_TypeRegistry->GetTypes().size() + 1;
            while (current != nullptr && remaining != 0)
            {
                hierarchy.push_back(current);
                current = current->GetBaseType().has_value()
                    ? state.m_TypeRegistry->FindType(
                        current->GetBaseTypeName())
                    : nullptr;
                --remaining;
            }
            for (auto type = hierarchy.rbegin(); type != hierarchy.rend(); ++type)
            {
                for (const Ant::Reflection::PropertyInfo& property :
                     (*type)->GetProperties())
                {
                    const bool bAuthored = property.HasFlag(
                        Ant::Reflection::PropertyFlags::Serializable)
                        || property.GetTransactionPolicy()
                            == Ant::Reflection::PropertyTransactionPolicy::
                                AutomaticValue;
                    if (!bAuthored)
                    {
                        continue;
                    }
                    const auto identity = state.m_TypeRegistry
                        ->ResolveFrozenPropertyIdentity(
                            (*type)->GetName(),
                            property.GetName());
                    if (!identity.has_value())
                    {
                        continue;
                    }
                    const Ant::Reflection::PropertyAccessResult value =
                        property.GetValue(target);
                    output.push_back(makePropertyFingerprint(
                        *identity,
                        value.m_bSuccess,
                        value.m_Value,
                        value.m_Message));
                }
            }
        };
        snapshot.m_Claims.reserve(state.m_Claims.size());
        for (const auto& [id, claim] : state.m_Claims)
        {
            snapshot.m_Claims.push_back(RecordingClaimFingerprint{
                .m_Id = id,
                .m_Kind = claim.m_Kind,
                .m_ClaimKind = claim.m_ClaimKind,
            });
        }
        snapshot.m_ActorCandidates.reserve(
            state.m_ProvisionalActors.size());
        for (const auto& [id, candidate] : state.m_ProvisionalActors)
        {
            snapshot.m_ActorCandidates.push_back(
                RecordingActorCandidateFingerprint{
                    .m_Id = id,
                    .m_Actor = candidate.m_Actor.Get(),
                    .m_ReflectedTypeName = candidate.m_ReflectedTypeName,
                    .m_DebugLabel = candidate.m_Actor->m_DebugLabel,
                    .m_Generation =
                        candidate.m_Actor->m_MutationBatchGeneration,
                    .m_CandidateAssociation = candidate.m_Actor
                        ->m_MutationBatchCandidateAssociation,
                    .m_AuthoredWriteDepth = candidate.m_Actor
                        ->m_MutationBatchAuthoredWriteDepth,
                    .m_bStructuralSeal = candidate.m_Actor
                        ->m_bMutationBatchStructuralSeal,
                });
            captureAuthoredProperties(
                candidate.m_Actor.Get(),
                candidate.m_ReflectedTypeName,
                snapshot.m_ActorCandidates.back().m_AuthoredProperties);
        }
        snapshot.m_ComponentCandidates.reserve(
            state.m_ProvisionalComponents.size());
        for (const auto& [id, candidate] : state.m_ProvisionalComponents)
        {
            RecordingComponentCandidateFingerprint fingerprint{
                    .m_Id = id,
                    .m_Component = candidate.m_Component.Get(),
                    .m_OwnerId = candidate.m_OwnerId,
                    .m_ReflectedTypeName = candidate.m_ReflectedTypeName,
                    .m_bActive = candidate.m_Component->m_bActive,
                    .m_Generation =
                        candidate.m_Component->m_MutationBatchGeneration,
                    .m_CandidateAssociation = candidate.m_Component
                        ->m_MutationBatchCandidateAssociation,
                    .m_AuthoredWriteDepth = candidate.m_Component
                        ->m_MutationBatchAuthoredWriteDepth,
                    .m_bStructuralSeal = candidate.m_Component
                        ->m_bMutationBatchStructuralSeal,
                };
            if (const auto* scene = dynamic_cast<const SceneComponent*>(
                    candidate.m_Component.Get());
                scene != nullptr)
            {
                fingerprint.m_TransformRevision =
                    scene->GetTransformRevision();
            }
            if (const auto* mesh = dynamic_cast<const StaticMeshComponent*>(
                    candidate.m_Component.Get());
                mesh != nullptr)
            {
                fingerprint.m_StaticMeshRevision =
                    mesh->GetStaticMeshRevision();
                fingerprint.m_MaterialRevision =
                    mesh->GetMaterialRevision();
            }
            if (const auto* light =
                    dynamic_cast<const DirectionalLightComponent*>(
                        candidate.m_Component.Get());
                light != nullptr)
            {
                fingerprint.m_LightRevision = light->GetLightRevision();
            }
            captureAuthoredProperties(
                candidate.m_Component.Get(),
                candidate.m_ReflectedTypeName,
                fingerprint.m_AuthoredProperties);
            snapshot.m_ComponentCandidates.push_back(std::move(fingerprint));
        }
        snapshot.m_DeletedIds = state.m_DeletedIds;
        snapshot.m_ReservationIntents = state.m_ReservationIntents;
        snapshot.m_ProjectedActorOrder = state.m_ProjectedActorOrder;
        snapshot.m_ProjectedComponentOrder = state.m_ProjectedComponentOrder;
        snapshot.m_ProjectedOwnerComponentOrders =
            state.m_ProjectedOwnerComponentOrders;
        snapshot.m_ProjectedComponentOwners =
            state.m_ProjectedComponentOwners;
        snapshot.m_ProjectedRoots = state.m_ProjectedRoots;
        snapshot.m_ProjectedParents = state.m_ProjectedParents;
        snapshot.m_ProjectedChildren = state.m_ProjectedChildren;
        snapshot.m_CreateOrder.reserve(state.m_CreateOrder.size());
        for (const WorldMutationBatch::State::CreateRecord& create :
            state.m_CreateOrder)
        {
            snapshot.m_CreateOrder.push_back(RecordingCreateFingerprint{
                .m_Id = create.m_Id,
                .m_Kind = create.m_Kind,
            });
        }
        snapshot.m_PropertyWrites.reserve(state.m_PropertyWrites.size());
        for (const Ant::UniquePtr<WorldMutationBatch::State::PropertyWrite>&
                 write : state.m_PropertyWrites)
        {
            if (write == nullptr)
            {
                continue;
            }
            snapshot.m_PropertyWrites.push_back(
                RecordingPropertyWriteFingerprint{
                    .m_TargetId = write->m_TargetId,
                    .m_Property = makePropertyFingerprint(
                        write->m_Property,
                        true,
                        write->m_Value,
                        {}),
                    .m_Baseline = write->m_Baseline,
                    .m_Value = write->m_Value,
                    .m_bActive = write->m_bActive,
                });
        }
        snapshot.m_ExternalHook = RecordingExternalHookFingerprint{
            .m_Context = state.m_ExternalHook.m_Context,
            .m_ValidateExpected = state.m_ExternalHook.m_ValidateExpected,
            .m_Publish = state.m_ExternalHook.m_Publish,
            .m_Rollback = state.m_ExternalHook.m_Rollback,
        };
        snapshot.m_bHasExternalHook = state.m_bHasExternalHook;
        snapshot.m_StatePhase = static_cast<std::uint8_t>(state.m_Phase);
        snapshot.m_NextCandidateAssociation =
            state.m_NextCandidateAssociation;
        if (state.m_World != nullptr)
        {
            snapshot.m_WorldActiveGeneration =
                state.m_World->m_ActiveMutationBatchGeneration;
            snapshot.m_WorldActiveAuthorizationIdentity =
                state.m_World->
                    m_ActiveMutationExternalAuthorizationIdentity;
            snapshot.m_WorldNextGeneration =
                state.m_World->m_NextMutationBatchGeneration;
            snapshot.m_WorldPhase = static_cast<std::uint8_t>(
                state.m_World->m_MutationBatchPhase);
            snapshot.m_WorldPublicOperationDepth =
                state.m_World->m_PublicOperationDepth;
            snapshot.m_WorldCandidateDiscardDepth =
                state.m_World->m_CandidateDiscardDepth;
        }
        return snapshot;
    }

    WorldMutationBatchTestAccess::CapturedServices
    WorldMutationBatchTestAccess::OverrideCapturedServicesForTest(
        WorldMutationBatch& batch,
        const Ant::Reflection::TypeRegistry& registry,
        const ActorTypeCatalog& catalog) noexcept
    {
        CapturedServices original;
        if (batch.m_State == nullptr || batch.m_State->m_World == nullptr)
        {
            return original;
        }
        World& world = *batch.m_State->m_World;
        original.m_World = &world;
        original.m_TypeRegistry = world.m_TypeRegistry;
        original.m_ActorTypeCatalog = world.m_ActorTypeCatalog;
        original.m_bApplied = true;
        batch.m_State->m_TypeRegistry = &registry;
        batch.m_State->m_ActorTypeCatalog = &catalog;
        world.m_TypeRegistry = &registry;
        world.m_ActorTypeCatalog = &catalog;
        return original;
    }

    bool WorldMutationBatchTestAccess::
    SubstituteBatchCapturedServicesForTest(
        WorldMutationBatch& batch,
        const Ant::Reflection::TypeRegistry& registry,
        const ActorTypeCatalog& catalog) noexcept
    {
        if (batch.m_State == nullptr || batch.m_State->m_World == nullptr)
        {
            return false;
        }
        batch.m_State->m_TypeRegistry = &registry;
        batch.m_State->m_ActorTypeCatalog = &catalog;
        return true;
    }

    void WorldMutationBatchTestAccess::RestoreWorldServicesForTest(
        World& world,
        CapturedServices services) noexcept
    {
        if (!services.m_bApplied || services.m_World != &world)
        {
            return;
        }
        world.m_TypeRegistry = services.m_TypeRegistry;
        world.m_ActorTypeCatalog = services.m_ActorTypeCatalog;
    }

    std::vector<
        WorldMutationBatchTestAccess::PreparedReferenceFactFingerprint>
    WorldMutationBatchTestAccess::CapturePreparedReferenceFacts(
        const PreparedWorldMutation& prepared)
    {
        std::vector<PreparedReferenceFactFingerprint> result(
            std::size_t{0});
        if (prepared.m_State == nullptr
            || prepared.m_State->m_BatchState == nullptr)
        {
            return result;
        }
        result.reserve(
            prepared.m_State->m_BatchState->m_ReferenceFacts.size());
        for (const WorldMutationReferenceFact& fact :
            prepared.m_State->m_BatchState->m_ReferenceFacts)
        {
            result.push_back(PreparedReferenceFactFingerprint{
                .m_OwnerId = fact.m_OwnerId,
                .m_DeclaringTypeName = fact.m_DeclaringTypeName,
                .m_PropertyPath = fact.m_PropertyPath,
                .m_TargetId = fact.m_TargetId,
                .m_ExpectedTargetKind = fact.m_ExpectedTargetKind,
                .m_ExpectedTargetType = fact.m_ExpectedTargetType,
                .m_Policy = fact.m_Policy,
                .m_Context = fact.m_Access.m_Context,
                .m_bHasValidator =
                    fact.m_Access.m_ValidateExpected != nullptr,
                .m_bHasPatch = fact.m_Access.m_ApplyNull != nullptr
                    && fact.m_Access.m_RestoreExpected != nullptr,
            });
        }
        return result;
    }

    std::vector<WorldMutationBatchTestAccess::PreparedReferenceAction>
    WorldMutationBatchTestAccess::CapturePreparedReferenceActions(
        const PreparedWorldMutation& prepared)
    {
        std::vector<PreparedReferenceAction> result(std::size_t{0});
        if (prepared.m_State == nullptr
            || prepared.m_State->m_BatchState == nullptr)
        {
            return result;
        }
        result.reserve(
            prepared.m_State->m_BatchState->m_ReferenceFacts.size());
        for (const WorldMutationReferenceFact& fact :
            prepared.m_State->m_BatchState->m_ReferenceFacts)
        {
            const WorldMutationBatch::State::ReflectedReferenceBinding*
                matchedBinding = nullptr;
            for (const auto& binding :
                prepared.m_State->m_BatchState
                    ->m_ReflectedReferenceBindings)
            {
                if (binding != nullptr
                    && binding->m_Context == fact.m_Access.m_Context)
                {
                    matchedBinding = binding.Get();
                    break;
                }
            }
            result.push_back(PreparedReferenceAction{
                .m_World = prepared.m_State->m_BatchState->m_World,
                .m_Generation =
                    prepared.m_State->m_BatchState->m_Generation,
                .m_AuthorizationIdentity =
                    prepared.m_State->m_BatchState
                        ->m_ExternalAuthorizationIdentity,
                .m_OwnerId = fact.m_OwnerId,
                .m_OwnerAddress = matchedBinding != nullptr
                    ? matchedBinding->m_OwnerAddress
                    : nullptr,
                .m_DeclaringTypeName = fact.m_DeclaringTypeName,
                .m_PropertyPath = fact.m_PropertyPath,
                .m_TargetId = fact.m_TargetId,
                .m_Context = fact.m_Access.m_Context,
                .m_ContextStamp = matchedBinding != nullptr
                    ? matchedBinding->m_ContextStamp
                    : 0,
                .m_ValidateExpected = fact.m_Access.m_ValidateExpected,
                .m_ApplyNull = fact.m_Access.m_ApplyNull,
                .m_RestoreExpected = fact.m_Access.m_RestoreExpected,
            });
        }
        return result;
    }

    void* WorldMutationBatchTestAccess::
    RetainPreparedActorStorageForReuseForTest(
        PreparedWorldMutation& prepared,
        SceneObjectId id,
        DestroyPreparedActorForStorageReuseFn destroy) noexcept
    {
        if (prepared.m_State == nullptr
            || prepared.m_State->m_World == nullptr
            || prepared.m_State->m_PublicationImage == nullptr
            || destroy == nullptr)
        {
            return nullptr;
        }
        WorldMutationPublicationImage& image =
            *prepared.m_State->m_PublicationImage;
        const auto handle = image.m_FinalActorHandles.find(id);
        if (handle == image.m_FinalActorHandles.end()
            || !handle->second.IsValid()
            || handle->second.m_Index >= image.m_FinalActorSlots.size())
        {
            return nullptr;
        }
        Level::ActorSlot& slot =
            image.m_FinalActorSlots[handle->second.m_Index];
        if (slot.m_Actor == nullptr)
        {
            return nullptr;
        }
        void* const storage = slot.m_Actor.Release();
        World& world = *prepared.m_State->m_World;
        ++world.m_CandidateDiscardDepth;
        destroy(storage);
        --world.m_CandidateDiscardDepth;
        return storage;
    }

    bool WorldMutationBatchTestAccess::InvokePreparedReferenceActionWithScope(
        const PreparedWorldMutation& prepared,
        PreparedReferenceAction action,
        PreparedReferenceActionOperation scopeOperation,
        PreparedReferenceActionOperation invokeOperation,
        bool bNested,
        bool bWrongPhase,
        bool bCorruptStamp,
        void* overrideOwnerAddress,
        World* overrideWorld,
        bool bCorruptGeneration,
        bool bCorruptAuthorizationIdentity,
        bool bSubstituteBindingContext,
        bool* contextClaimed,
        bool* ownerClaimed)
    {
        if (contextClaimed != nullptr)
        {
            *contextClaimed = false;
        }
        if (ownerClaimed != nullptr)
        {
            *ownerClaimed = false;
        }
        if (prepared.m_State == nullptr
            || prepared.m_State->m_BatchState == nullptr)
        {
            return false;
        }
        WorldMutationBatch::State& state =
            *prepared.m_State->m_BatchState;
        World* const originalWorld = state.m_World;
        const std::uint64_t originalGeneration = state.m_Generation;
        const std::uint64_t originalAuthorizationIdentity =
            state.m_ExternalAuthorizationIdentity;
        const auto toOperation = [](
            PreparedReferenceActionOperation operation) noexcept
        {
            switch (operation)
            {
            case PreparedReferenceActionOperation::ApplyNull:
                return PreparedSceneObjectReferenceOperation::ApplyNull;
            case PreparedReferenceActionOperation::RestoreExpected:
                return PreparedSceneObjectReferenceOperation::RestoreExpected;
            case PreparedReferenceActionOperation::ValidateExpected:
            default:
                return PreparedSceneObjectReferenceOperation::
                    ValidateExpected;
            }
        };
        WorldMutationReferenceFact fact{
            .m_OwnerId = action.m_OwnerId,
            .m_DeclaringTypeName = action.m_DeclaringTypeName,
            .m_PropertyPath = action.m_PropertyPath,
            .m_TargetId = action.m_TargetId,
            .m_Access = WorldMutationReferencePatch{
                .m_Context = action.m_Context,
                .m_ValidateExpected = action.m_ValidateExpected,
                .m_ApplyNull = action.m_ApplyNull,
                .m_RestoreExpected = action.m_RestoreExpected,
            },
        };
        WorldMutationBatch::State::ReflectedReferenceBinding*
            corruptedBinding = nullptr;
        std::uint64_t originalStamp = 0;
        void* originalOwnerAddress = nullptr;
        void* originalContext = nullptr;
        if (bCorruptStamp || overrideOwnerAddress != nullptr
            || bSubstituteBindingContext)
        {
            for (const auto& binding : state.m_ReflectedReferenceBindings)
            {
                const bool bExactContext = binding != nullptr
                    && binding->m_Context == action.m_Context;
                const bool bMatchingMetadata = binding != nullptr
                    && binding->m_OwnerId == action.m_OwnerId
                    && binding->m_ExpectedTarget == action.m_TargetId
                    && binding->m_Property.GetDeclaringTypeName()
                        == action.m_DeclaringTypeName
                    && binding->m_Property.GetCanonicalPropertyPath()
                        == action.m_PropertyPath;
                if (bExactContext
                    || (bSubstituteBindingContext && bMatchingMetadata))
                {
                    corruptedBinding = binding.Get();
                    originalStamp = binding->m_ContextStamp;
                    originalOwnerAddress = binding->m_OwnerAddress;
                    originalContext = binding->m_Context;
                    if (bCorruptStamp)
                    {
                        binding->m_ContextStamp = originalStamp
                            == std::numeric_limits<std::uint64_t>::max()
                            ? originalStamp - 1
                            : originalStamp + 1;
                    }
                    if (overrideOwnerAddress != nullptr)
                    {
                        binding->m_OwnerAddress = overrideOwnerAddress;
                    }
                    if (bSubstituteBindingContext)
                    {
                        binding->m_Context = action.m_Context;
                    }
                    break;
                }
            }
        }
        const auto invoke = [&]() noexcept
        {
            switch (invokeOperation)
            {
            case PreparedReferenceActionOperation::ApplyNull:
                if (action.m_ApplyNull == nullptr)
                {
                    return false;
                }
                action.m_ApplyNull(action.m_Context);
                return true;
            case PreparedReferenceActionOperation::RestoreExpected:
                if (action.m_RestoreExpected == nullptr)
                {
                    return false;
                }
                action.m_RestoreExpected(action.m_Context);
                return true;
            case PreparedReferenceActionOperation::ValidateExpected:
            default:
                return action.m_ValidateExpected != nullptr
                    && action.m_ValidateExpected(
                        action.m_Context,
                        action.m_OwnerId,
                        action.m_TargetId);
            }
        };
        if (overrideWorld != nullptr)
        {
            state.m_World = overrideWorld;
        }
        if (bCorruptGeneration)
        {
            state.m_Generation = originalGeneration
                == std::numeric_limits<std::uint64_t>::max()
                ? originalGeneration - 1
                : originalGeneration + 1;
        }
        if (bCorruptAuthorizationIdentity)
        {
            state.m_ExternalAuthorizationIdentity =
                originalAuthorizationIdentity
                    == std::numeric_limits<std::uint64_t>::max()
                ? originalAuthorizationIdentity - 1
                : originalAuthorizationIdentity + 1;
        }
        bool result = false;
        {
            WorldMutationBatch::ReferencePatchAuthorizationScope scope(
                state,
                fact,
                toOperation(scopeOperation),
                bWrongPhase
                    ? World::MutationBatchPhase::Committing
                    : World::MutationBatchPhase::Prepared);
            if (bNested)
            {
                const bool firstClaim = invoke();
                result = firstClaim && invoke();
            }
            else
            {
                result = invoke();
            }
            if (contextClaimed != nullptr)
            {
                *contextClaimed =
                    g_ReferencePatchAuthorization.m_bContextClaimed;
            }
            if (ownerClaimed != nullptr)
            {
                *ownerClaimed =
                    g_ReferencePatchAuthorization.m_bOwnerClaimed;
            }
        }
        if (corruptedBinding != nullptr)
        {
            corruptedBinding->m_ContextStamp = originalStamp;
            corruptedBinding->m_OwnerAddress = originalOwnerAddress;
            corruptedBinding->m_Context = originalContext;
        }
        state.m_World = originalWorld;
        state.m_Generation = originalGeneration;
        state.m_ExternalAuthorizationIdentity =
            originalAuthorizationIdentity;
        return result;
    }

    void WorldMutationBatchTestAccess::SetPrepareCorruption(
        WorldMutationBatch& batch,
        PrepareCorruption corruption) noexcept
    {
        if (batch.m_State != nullptr)
        {
            batch.m_State->m_TestPrepareCorruption = corruption;
        }
    }

    std::uint64_t
    WorldMutationBatchTestAccess::GetExternalAuthorizationIdentity(
        const WorldMutationBatch& batch) noexcept
    {
        return batch.m_State != nullptr
            ? batch.m_State->m_ExternalAuthorizationIdentity
            : 0;
    }

    std::uint64_t WorldMutationBatchTestAccess::
        GetLastExternalAuthorizationIdentityForTest() noexcept
    {
        return g_LastExternalPublicationAuthorizationIdentity.load(
            std::memory_order_relaxed);
    }

    void WorldMutationBatchTestAccess::
        SetLastExternalAuthorizationIdentityForTest(
            std::uint64_t identity) noexcept
    {
        g_LastExternalPublicationAuthorizationIdentity.store(
            identity,
            std::memory_order_relaxed);
    }

    WorldMutationBatchTestAccess::ExternalPublicationAuthorizationToken
    WorldMutationBatchTestAccess::CaptureExternalPublicationAuthorization(
        const WorldMutationBatch& batch) noexcept
    {
        return WorldMutationExternalPublicationAuthorization::Capture(batch);
    }

    bool WorldMutationBatchTestAccess::TryExternalPublicationAction(
        World& world,
        const ExternalPublicationAuthorizationToken& token,
        ExternalPublicationOperation operation,
        int* target) noexcept
    {
        if (!WorldMutationExternalPublicationAuthorization::IsAuthorized(
                world,
                token,
                operation))
        {
            return false;
        }
        if (target == nullptr)
        {
            return false;
        }
        ++*target;
        return true;
    }

    bool WorldMutationBatchTestAccess::TryExternalPublicationAction(
        World& world,
        std::uint64_t generation,
        std::uint64_t authorizationIdentity,
        ExternalPublicationOperation operation,
        int* target) noexcept
    {
        WorldMutationExternalPublicationAuthorizationToken token;
        token.m_World = &world;
        token.m_Generation = generation;
        token.m_AuthorizationIdentity = authorizationIdentity;
        return TryExternalPublicationAction(
            world,
            token,
            operation,
            target);
    }

    bool WorldMutationBatchTestAccess::
        TryExternalPublicationActionAtWrongPhase(
            World& world,
            std::uint64_t generation,
            std::uint64_t authorizationIdentity,
            ExternalPublicationOperation operation,
            int* target) noexcept
    {
        const World::MutationBatchPhase phase = world.m_MutationBatchPhase;
        world.m_MutationBatchPhase = World::MutationBatchPhase::Prepared;
        const bool bAuthorized = TryExternalPublicationAction(
            world,
            generation,
            authorizationIdentity,
            operation,
            target);
        world.m_MutationBatchPhase = phase;
        return bAuthorized;
    }

    bool WorldMutationBatchTestAccess::TryExternalPublicationActionAtDepth(
        World& world,
        std::uint64_t generation,
        std::uint64_t authorizationIdentity,
        ExternalPublicationOperation operation,
        std::size_t depth,
        int* target) noexcept
    {
        ExternalPublicationAuthorizationState& authorization =
            g_ExternalPublicationAuthorization;
        const std::size_t originalDepth = authorization.m_Depth;
        authorization.m_Depth = depth;
        const bool bAuthorized = TryExternalPublicationAction(
            world,
            generation,
            authorizationIdentity,
            operation,
            target);
        authorization.m_Depth = originalDepth;
        return bAuthorized;
    }

    bool WorldMutationBatchTestAccess::TryNestedExternalPublicationAction(
        World& world,
        std::uint64_t generation,
        std::uint64_t authorizationIdentity,
        ExternalPublicationOperation operation,
        int* target) noexcept
    {
        WorldMutationExternalPublicationAuthorizationScope nested(
            world,
            generation,
            authorizationIdentity,
            operation);
        return TryExternalPublicationAction(
            world,
            generation,
            authorizationIdentity,
            operation,
            target);
    }

    bool WorldMutationBatchTestAccess::TryArmStageEntryCallbackForTest(
        StageEntryCallback callback,
        void* context) noexcept
    {
        if (callback == nullptr
            || g_MutationStageEntryTestCallback.m_Callback != nullptr)
        {
            return false;
        }
        g_MutationStageEntryTestCallback = {
            .m_Callback = callback,
            .m_Context = context,
        };
        return true;
    }

    bool WorldMutationBatchTestAccess::ClearStageEntryCallbackForTest() noexcept
    {
        const bool bWasArmed =
            g_MutationStageEntryTestCallback.m_Callback != nullptr;
        g_MutationStageEntryTestCallback = {};
        return bWasArmed;
    }

    Ant::Result<
        Ant::Reflection::PreparedPropertyWrite,
        WorldMutationError>
    WorldMutationBatchTestAccess::PrepareAuthoredPropertyWriteForTest(
        WorldMutationBatch& batch,
        WorldMutationAuthoredProperty request)
    {
        using Result = Ant::Result<
            Ant::Reflection::PreparedPropertyWrite,
            WorldMutationError>;
        if (batch.m_State == nullptr || batch.m_State->m_World == nullptr)
        {
            return Result::Failure(
                WorldMutationError::InvalidOrConsumedBatch);
        }
        WorldMutationBatch::State& state = *batch.m_State;
        void* target = nullptr;
        std::uint64_t candidateAssociation = 0;
        if (const auto actor = state.m_ProvisionalActors.find(
                request.m_TargetId);
            actor != state.m_ProvisionalActors.end()
                && actor->second.m_Actor != nullptr)
        {
            target = actor->second.m_Actor.Get();
            candidateAssociation = actor->second.m_Actor
                ->m_MutationBatchCandidateAssociation;
        }
        else if (const auto component = state.m_ProvisionalComponents.find(
                     request.m_TargetId);
                 component != state.m_ProvisionalComponents.end()
                     && component->second.m_Component != nullptr)
        {
            target = component->second.m_Component.Get();
            candidateAssociation = component->second.m_Component
                ->m_MutationBatchCandidateAssociation;
        }
        if (target == nullptr || candidateAssociation == 0
            || state.m_TypeRegistry == nullptr)
        {
            return Result::Failure(WorldMutationError::TargetNotProvisional);
        }
        const auto resolved = state.m_TypeRegistry
            ->ResolveFrozenPropertyIdentity(
                request.m_Property.GetDeclaringTypeName(),
                request.m_Property.GetCanonicalPropertyPath());
        const Ant::Reflection::TypeInfo* const declaringType =
            state.m_TypeRegistry->FindType(
                request.m_Property.GetDeclaringTypeName());
        const Ant::Reflection::PropertyInfo* const property =
            declaringType != nullptr
            ? declaringType->FindProperty(
                request.m_Property.GetCanonicalPropertyPath())
            : nullptr;
        if (!resolved.has_value()
            || !IsSameFrozenProperty(*resolved, request.m_Property)
            || property == nullptr)
        {
            return Result::Failure(
                WorldMutationError::PropertyIdentityMismatch);
        }
        std::optional<Ant::Reflection::PropertyValue> capturedCurrent;
        WorldMutationBatch::PreparedPropertyPreparationScope scope(
            state,
            request.m_TargetId,
            target,
            candidateAssociation,
            request.m_Property,
            capturedCurrent);
        auto prepared = property->PrepareStagedWrite(
            target,
            request.m_Property,
            request.m_Value);
        if (!prepared.HasValue())
        {
            return Result::Failure(
                WorldMutationError::PropertyValidationFailed);
        }
        return Result::Success(std::move(prepared.GetValue()));
    }

    bool WorldMutationBatchTestAccess::ApplyPreparedPropertyWriteForTest(
        WorldMutationBatch& batch,
        SceneObjectId targetId,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        Ant::Reflection::PreparedPropertyWrite prepared) noexcept
    {
        if (batch.m_State == nullptr)
        {
            return false;
        }
        if (Actor* const actor = ResolveMutableActor(batch, targetId);
            actor != nullptr)
        {
            WorldMutationBatch::PreparedPropertyAuthorizationScope scope(
                *batch.m_State,
                targetId,
                *actor,
                property);
            return std::move(prepared).Apply();
        }
        if (ActorComponent* const component =
                ResolveMutableComponent(batch, targetId);
            component != nullptr)
        {
            WorldMutationBatch::PreparedPropertyAuthorizationScope scope(
                *batch.m_State,
                targetId,
                *component,
                property);
            return std::move(prepared).Apply();
        }
        return false;
    }

    bool WorldMutationBatchTestAccess::
    TryArmPreparedPropertyClaimCallbackForTest(
        PreparedPropertyClaimCallback callback,
        void* context) noexcept
    {
        if (callback == nullptr
            || g_PreparedPropertyClaimTestCallback.m_Callback != nullptr)
        {
            return false;
        }
        g_PreparedPropertyClaimTestCallback = {
            .m_Callback = callback,
            .m_Context = context,
        };
        return true;
    }

    bool WorldMutationBatchTestAccess::
    ClearPreparedPropertyClaimCallbackForTest() noexcept
    {
        const bool bWasArmed =
            g_PreparedPropertyClaimTestCallback.m_Callback != nullptr;
        g_PreparedPropertyClaimTestCallback = {};
        return bWasArmed;
    }

    Actor* WorldMutationBatchTestAccess::ResolveMutableActor(
        WorldMutationBatch& batch,
        SceneObjectId id) noexcept
    {
        if (batch.m_State == nullptr)
        {
            return nullptr;
        }
        const auto found = batch.m_State->m_ProvisionalActors.find(id);
        return found != batch.m_State->m_ProvisionalActors.end()
            ? found->second.m_Actor.Get()
            : nullptr;
    }

    ActorComponent* WorldMutationBatchTestAccess::ResolveMutableComponent(
        WorldMutationBatch& batch,
        SceneObjectId id) noexcept
    {
        if (batch.m_State == nullptr)
        {
            return nullptr;
        }
        const auto found = batch.m_State->m_ProvisionalComponents.find(id);
        return found != batch.m_State->m_ProvisionalComponents.end()
            ? found->second.m_Component.Get()
            : nullptr;
    }

    bool WorldMutationBatchTestAccess::
    OverrideProvisionalReflectedTypeNameForTest(
        WorldMutationBatch& batch,
        SceneObjectId id,
        std::string reflectedTypeName)
    {
        if (batch.m_State == nullptr || reflectedTypeName.empty())
        {
            return false;
        }
        if (auto actor = batch.m_State->m_ProvisionalActors.find(id);
            actor != batch.m_State->m_ProvisionalActors.end())
        {
            actor->second.m_ReflectedTypeName = std::move(reflectedTypeName);
            return true;
        }
        if (auto component = batch.m_State->m_ProvisionalComponents.find(id);
            component != batch.m_State->m_ProvisionalComponents.end())
        {
            component->second.m_ReflectedTypeName =
                std::move(reflectedTypeName);
            return true;
        }
        return false;
    }

    bool WorldMutationBatchTestAccess::
    FailNextPropertyOverlayAllocationForTest() noexcept
    {
        bool expected = false;
        return g_bFailPropertyOverlayAllocationForTesting.compare_exchange_strong(
            expected,
            true,
            std::memory_order_relaxed,
            std::memory_order_relaxed);
    }

    bool WorldMutationBatchTestAccess::
    ClearPropertyOverlayAllocationFailureForTest() noexcept
    {
        return g_bFailPropertyOverlayAllocationForTesting.exchange(
            false,
            std::memory_order_relaxed);
    }

    WorldMutationIdClaim WorldMutationIdClaim::Generated() noexcept
    {
        return {};
    }

    WorldMutationIdClaim WorldMutationIdClaim::FreshExplicit(
        SceneObjectId id) noexcept
    {
        return WorldMutationIdClaim{
            .m_Kind = WorldMutationIdClaimKind::FreshExplicit,
            .m_Id = id,
        };
    }

    WorldMutationIdClaim WorldMutationIdClaim::ConsumeReservation(
        SceneObjectId id) noexcept
    {
        return WorldMutationIdClaim{
            .m_Kind = WorldMutationIdClaimKind::ConsumeReservation,
            .m_Id = id,
        };
    }

    void WorldMutationPublicationDiagnostics::Reserve(
        std::size_t capacity,
        const WorldMutationReferenceDiagnostic* referenceSlot)
    {
        if (capacity == 0)
        {
            return;
        }
        if (m_Records == nullptr)
        {
            m_Records = Ant::MakeUnique<Storage>(std::size_t{0});
        }
        m_Records->reserve(capacity);
        if (referenceSlot != nullptr)
        {
            m_Records->emplace_back(*referenceSlot);
        }
        while (m_Records->size() < capacity)
        {
            m_Records->emplace_back(
                std::in_place_type<WorldMutationLifecycleDiagnostic>);
        }
    }

    void WorldMutationPublicationDiagnostics::Add(
        WorldMutationLifecycleDiagnostic diagnostic) noexcept
    {
        if (m_Records == nullptr || m_RecordCount == m_Records->size())
        {
            ++m_DroppedCount;
            return;
        }
        (*m_Records)[m_RecordCount] = std::move(diagnostic);
        ++m_RecordCount;
    }

    void WorldMutationPublicationDiagnostics::Add(
        WorldMutationReferenceDiagnostic& diagnostic) noexcept
    {
        if (m_Records == nullptr || m_RecordCount == m_Records->size())
        {
            ++m_DroppedCount;
            return;
        }
        WorldMutationReferenceDiagnostic* const destination = std::get_if<
            WorldMutationReferenceDiagnostic>(&(*m_Records)[m_RecordCount]);
        if (destination == nullptr)
        {
            ++m_DroppedCount;
            return;
        }
        *destination = std::move(diagnostic);
        ++m_RecordCount;
    }

    void WorldMutationPublicationDiagnostics::Add(
        WorldMutationGlobalDiagnostic diagnostic) noexcept
    {
        if (m_Records == nullptr || m_RecordCount == m_Records->size())
        {
            ++m_DroppedCount;
            return;
        }
        (*m_Records)[m_RecordCount] = std::move(diagnostic);
        ++m_RecordCount;
    }

    std::span<const WorldMutationPublicationDiagnostic>
    WorldMutationPublicationDiagnostics::GetRecords() const noexcept
    {
        return m_Records != nullptr
            ? std::span<const WorldMutationPublicationDiagnostic>(
                m_Records->data(),
                m_RecordCount)
            : std::span<const WorldMutationPublicationDiagnostic>{};
    }

    std::size_t WorldMutationPublicationDiagnostics::GetDroppedCount() const noexcept
    {
        return m_DroppedCount;
    }

    void WorldMutationObjectBindingCollection::Reserve(std::size_t capacity)
    {
        if (capacity == 0)
        {
            return;
        }
        if (m_Storage == nullptr)
        {
            m_Storage = Ant::MakeUnique<Storage>(std::size_t{0});
        }
        m_Storage->reserve(capacity);
    }

    void WorldMutationObjectBindingCollection::Add(
        WorldMutationObjectBinding binding)
    {
        m_Storage->push_back(std::move(binding));
    }

    std::span<const WorldMutationObjectBinding>
    WorldMutationObjectBindingCollection::GetBindings() const noexcept
    {
        return m_Storage != nullptr
            ? std::span<const WorldMutationObjectBinding>(*m_Storage)
            : std::span<const WorldMutationObjectBinding>{};
    }

    bool WorldMutationExternalPublicationHook::IsValid() const noexcept
    {
        return m_Context != nullptr && m_ValidateExpected != nullptr
            && m_Publish != nullptr && m_Rollback != nullptr;
    }

    bool WorldMutationReferencePatch::IsValidFor(
        WorldMutationReferencePolicy policy,
        bool expectedTargetIsNull,
        bool targetSurvives) const noexcept
    {
        if (m_Context == nullptr || m_ValidateExpected == nullptr)
        {
            return false;
        }
        if (policy == WorldMutationReferencePolicy::Required)
        {
            return !expectedTargetIsNull && targetSurvives;
        }
        return targetSurvives || expectedTargetIsNull
            || (m_ApplyNull != nullptr && m_RestoreExpected != nullptr);
    }

    PreparedWorldMutation::PreparedWorldMutation(Ant::UniquePtr<State> state) noexcept
        : m_State(std::move(state))
    {
    }

    PreparedWorldMutation::PreparedWorldMutation(
        PreparedWorldMutation&&) noexcept = default;

    PreparedWorldMutation& PreparedWorldMutation::operator=(
        PreparedWorldMutation&& other) noexcept
    {
        if (this != &other)
        {
            Reset();
            m_State = std::move(other.m_State);
        }
        return *this;
    }

    PreparedWorldMutation::~PreparedWorldMutation() noexcept
    {
        Reset();
    }

    void PreparedWorldMutation::Reset() noexcept
    {
        if (m_State == nullptr)
        {
            return;
        }
        World* const world = m_State->m_World;
        const std::uint64_t generation = m_State->m_Generation;
        if (world != nullptr)
        {
            World::PublicOperationScope operationScope(*world);
            ++world->m_CandidateDiscardDepth;
            m_State.reset();
            --world->m_CandidateDiscardDepth;
            (void)world->TryReleaseMutationBatchGate(generation);
            return;
        }
        m_State.reset();
    }

    bool PreparedWorldMutation::IsPrepared() const noexcept
    {
        return m_State != nullptr;
    }

    WorldMutationBatch::WorldMutationBatch(Ant::UniquePtr<State> state) noexcept
        : m_State(std::move(state))
    {
    }

    WorldMutationBatch::WorldMutationBatch(WorldMutationBatch&&) noexcept = default;

    WorldMutationBatch& WorldMutationBatch::operator=(
        WorldMutationBatch&& other) noexcept
    {
        if (this != &other)
        {
            Abort();
            m_State = std::move(other.m_State);
        }
        return *this;
    }

    WorldMutationBatch::~WorldMutationBatch() noexcept
    {
        Abort();
    }

    bool WorldMutationBatch::IsRecording() const noexcept
    {
        return m_State != nullptr
            && m_State->m_Phase == State::Phase::Recording
            && m_State->m_World != nullptr
            && m_State->m_World->m_ActiveMutationBatchGeneration
                == m_State->m_Generation
            && m_State->m_World->m_ActiveMutationExternalAuthorizationIdentity
                == m_State->m_ExternalAuthorizationIdentity
            && m_State->m_World->m_MutationBatchPhase
                == World::MutationBatchPhase::Recording;
    }

    Ant::Result<SceneObjectId, WorldMutationError> WorldMutationBatch::StageCreate(
        WorldMutationActorCreate request)
    {
        InvokeMutationStageEntryTestCallback();
        if (m_State == nullptr || m_State->m_World == nullptr)
        {
            return Ant::Result<SceneObjectId, WorldMutationError>::Failure(
                WorldMutationError::InvalidOrConsumedBatch);
        }
        World& world = *m_State->m_World;
        World::PublicOperationScope operationScope(world);
        if (!IsRecording())
        {
            return Ant::Result<SceneObjectId, WorldMutationError>::Failure(
                WorldMutationError::InvalidOrConsumedBatch);
        }

        SceneObjectId id = request.m_IdClaim.m_Id;
        if (request.m_IdClaim.m_Kind == WorldMutationIdClaimKind::Generated)
        {
            id = SceneObjectId::Create(Ant::Guid::NewGuid()).GetValue();
        }
        if (!id.IsValid())
        {
            return Ant::Result<SceneObjectId, WorldMutationError>::Failure(
                WorldMutationError::InvalidArgument);
        }
        if (request.m_ActorAuthoredIndex != WorldMutationAppend
            && request.m_ActorAuthoredIndex
                > m_State->m_ProjectedActorOrder.size())
        {
            return Ant::Result<SceneObjectId, WorldMutationError>::Failure(
                WorldMutationError::InvalidAuthoredOrder);
        }
        if (m_State->m_Claims.contains(id))
        {
            return Ant::Result<SceneObjectId, WorldMutationError>::Failure(
                WorldMutationError::IdentityConflict);
        }

        const auto liveFound = world.m_SceneObjectRegistry.m_LiveEntries.find(id);
        const auto reservationFound =
            world.m_SceneObjectRegistry.m_Reservations.find(id);
        switch (request.m_IdClaim.m_Kind)
        {
        case WorldMutationIdClaimKind::Generated:
        case WorldMutationIdClaimKind::FreshExplicit:
            if (liveFound != world.m_SceneObjectRegistry.m_LiveEntries.end()
                || reservationFound
                    != world.m_SceneObjectRegistry.m_Reservations.end())
            {
                return Ant::Result<SceneObjectId, WorldMutationError>::Failure(
                    WorldMutationError::IdentityConflict);
            }
            break;
        case WorldMutationIdClaimKind::ConsumeReservation:
        {
            const auto stagedReservation =
                m_State->m_ReservationIntents.find(id);
            const bool bConsumesStagedReservation =
                liveFound != world.m_SceneObjectRegistry.m_LiveEntries.end()
                && m_State->m_DeletedIds.contains(id)
                && stagedReservation != m_State->m_ReservationIntents.end()
                && stagedReservation->second == SceneObjectKind::Actor;
            if (liveFound != world.m_SceneObjectRegistry.m_LiveEntries.end()
                && !bConsumesStagedReservation)
            {
                return Ant::Result<SceneObjectId, WorldMutationError>::Failure(
                    WorldMutationError::IdentityConflict);
            }
            if (!bConsumesStagedReservation
                && (reservationFound
                        == world.m_SceneObjectRegistry.m_Reservations.end()
                    || reservationFound->second.m_bRestoreInFlight))
            {
                return Ant::Result<SceneObjectId, WorldMutationError>::Failure(
                    WorldMutationError::ReservationMissing);
            }
            if (!bConsumesStagedReservation
                && reservationFound->second.m_Kind != SceneObjectKind::Actor)
            {
                return Ant::Result<SceneObjectId, WorldMutationError>::Failure(
                    WorldMutationError::ReservationKindMismatch);
            }
            break;
        }
        }

        if (request.m_ReflectedTypeName.empty()
            || m_State->m_TypeRegistry == nullptr
            || m_State->m_ActorTypeCatalog == nullptr
            || !m_State->m_TypeRegistry->IsFrozen()
            || !m_State->m_ActorTypeCatalog->IsFrozenAgainst(
                *m_State->m_TypeRegistry)
            || m_State->m_ActorTypeCatalog->FindType(
                request.m_ReflectedTypeName) == nullptr)
        {
            return Ant::Result<SceneObjectId, WorldMutationError>::Failure(
                WorldMutationError::UnknownActorType);
        }
        if (m_State->m_NextCandidateAssociation
            == std::numeric_limits<std::uint64_t>::max())
        {
            return Ant::Result<SceneObjectId, WorldMutationError>::Failure(
                WorldMutationError::CapacityOverflow);
        }
        const std::uint64_t candidateAssociation =
            m_State->m_NextCandidateAssociation + 1;

        Ant::UniquePtr<Actor> candidate;
        bool bDiscardDepthArmed = false;
        bool bInsertedOwnerOrder = false;
        bool bInsertedRoot = false;
        try
        {
            candidate = m_State->m_ActorTypeCatalog->CreateDetachedActorShell(
                request.m_ReflectedTypeName,
                request.m_AuthoredName);
            if (candidate == nullptr || candidate->GetComponentCount() != 0
                || candidate->GetWorld() != nullptr
                || candidate->GetHandle().IsValid())
            {
                ++world.m_CandidateDiscardDepth;
                candidate.Reset();
                --world.m_CandidateDiscardDepth;
                return Ant::Result<SceneObjectId, WorldMutationError>::Failure(
                    WorldMutationError::InvalidActorFactoryProduct);
            }

            candidate->SetSceneObjectId(id);
            candidate->m_bMutationBatchStructuralSeal = true;
            candidate->m_MutationBatchGeneration = m_State->m_Generation;
            candidate->m_MutationBatchCandidateAssociation =
                candidateAssociation;

            std::vector<SceneObjectId> projectedOrder =
                m_State->m_ProjectedActorOrder;
            std::vector<State::CreateRecord> createOrder =
                m_State->m_CreateOrder;
            const std::size_t insertIndex =
                request.m_ActorAuthoredIndex == WorldMutationAppend
                ? projectedOrder.size()
                : request.m_ActorAuthoredIndex;
            projectedOrder.insert(
                projectedOrder.begin()
                    + static_cast<std::ptrdiff_t>(insertIndex),
                id);
            createOrder.push_back(State::CreateRecord{
                .m_Id = id,
                .m_Kind = SceneObjectKind::Actor,
            });

            const auto [ownerOrderIt, ownerOrderInserted] =
                m_State->m_ProjectedOwnerComponentOrders.try_emplace(
                    id,
                    std::size_t{0});
            (void)ownerOrderIt;
            bInsertedOwnerOrder = ownerOrderInserted;
            const auto [rootIt, rootInserted] =
                m_State->m_ProjectedRoots.emplace(id, SceneObjectId{});
            (void)rootIt;
            bInsertedRoot = rootInserted;
            if (!ownerOrderInserted || !rootInserted)
            {
                if (bInsertedOwnerOrder)
                {
                    m_State->m_ProjectedOwnerComponentOrders.erase(id);
                }
                if (bInsertedRoot)
                {
                    m_State->m_ProjectedRoots.erase(id);
                }
                ++world.m_CandidateDiscardDepth;
                candidate.Reset();
                --world.m_CandidateDiscardDepth;
                return Ant::Result<SceneObjectId, WorldMutationError>::Failure(
                    WorldMutationError::IdentityConflict);
            }

            const auto [claimIt, bClaimInserted] = m_State->m_Claims.emplace(
                id,
                State::ClaimRecord{
                    .m_Kind = SceneObjectKind::Actor,
                    .m_ClaimKind = request.m_IdClaim.m_Kind,
                });
            if (!bClaimInserted)
            {
                m_State->m_ProjectedOwnerComponentOrders.erase(id);
                m_State->m_ProjectedRoots.erase(id);
                ++world.m_CandidateDiscardDepth;
                candidate.Reset();
                --world.m_CandidateDiscardDepth;
                return Ant::Result<SceneObjectId, WorldMutationError>::Failure(
                    WorldMutationError::IdentityConflict);
            }

            ++world.m_CandidateDiscardDepth;
            bDiscardDepthArmed = true;
            const auto [candidateIt, bCandidateInserted] =
                m_State->m_ProvisionalActors.try_emplace(
                    id,
                    std::move(candidate),
                    request.m_ReflectedTypeName);
            (void)candidateIt;
            if (!bCandidateInserted)
            {
                m_State->m_Claims.erase(claimIt);
                m_State->m_ProjectedOwnerComponentOrders.erase(id);
                m_State->m_ProjectedRoots.erase(id);
                --world.m_CandidateDiscardDepth;
                bDiscardDepthArmed = false;
                return Ant::Result<SceneObjectId, WorldMutationError>::Failure(
                    WorldMutationError::IdentityConflict);
            }
            --world.m_CandidateDiscardDepth;
            bDiscardDepthArmed = false;

            m_State->m_ProjectedActorOrder.swap(projectedOrder);
            m_State->m_CreateOrder.swap(createOrder);
            m_State->m_NextCandidateAssociation = candidateAssociation;
            return Ant::Result<SceneObjectId, WorldMutationError>::Success(id);
        }
        catch (const std::bad_alloc&)
        {
            if (bDiscardDepthArmed)
            {
                --world.m_CandidateDiscardDepth;
            }
            if (candidate != nullptr)
            {
                ++world.m_CandidateDiscardDepth;
                candidate.Reset();
                --world.m_CandidateDiscardDepth;
            }
            m_State->m_Claims.erase(id);
            m_State->m_ProvisionalActors.erase(id);
            if (bInsertedOwnerOrder)
            {
                m_State->m_ProjectedOwnerComponentOrders.erase(id);
            }
            if (bInsertedRoot)
            {
                m_State->m_ProjectedRoots.erase(id);
            }
            return Ant::Result<SceneObjectId, WorldMutationError>::Failure(
                WorldMutationError::AllocationFailed);
        }
        catch (...)
        {
            if (bDiscardDepthArmed)
            {
                --world.m_CandidateDiscardDepth;
            }
            if (candidate != nullptr)
            {
                ++world.m_CandidateDiscardDepth;
                candidate.Reset();
                --world.m_CandidateDiscardDepth;
            }
            m_State->m_Claims.erase(id);
            m_State->m_ProvisionalActors.erase(id);
            if (bInsertedOwnerOrder)
            {
                m_State->m_ProjectedOwnerComponentOrders.erase(id);
            }
            if (bInsertedRoot)
            {
                m_State->m_ProjectedRoots.erase(id);
            }
            return Ant::Result<SceneObjectId, WorldMutationError>::Failure(
                WorldMutationError::InvalidActorFactoryProduct);
        }
    }

    Ant::Result<SceneObjectId, WorldMutationError> WorldMutationBatch::StageCreate(
        WorldMutationComponentCreate request)
    {
        InvokeMutationStageEntryTestCallback();
        if (m_State == nullptr || m_State->m_World == nullptr)
        {
            return Ant::Result<SceneObjectId, WorldMutationError>::Failure(
                WorldMutationError::InvalidOrConsumedBatch);
        }
        World& world = *m_State->m_World;
        World::PublicOperationScope operationScope(world);
        if (!IsRecording())
        {
            return Ant::Result<SceneObjectId, WorldMutationError>::Failure(
                WorldMutationError::InvalidOrConsumedBatch);
        }

        if (!request.m_OwnerId.IsValid())
        {
            return Ant::Result<SceneObjectId, WorldMutationError>::Failure(
                WorldMutationError::InvalidArgument);
        }
        const Actor* const owner = ResolveActor(request.m_OwnerId);
        if (owner == nullptr)
        {
            const bool bComponentWithOwnerId =
                m_State->m_ProvisionalComponents.contains(request.m_OwnerId)
                || (world.m_SceneObjectRegistry.m_LiveEntries.contains(
                        request.m_OwnerId)
                    && world.m_SceneObjectRegistry.m_LiveEntries
                           .find(request.m_OwnerId)->second.m_Kind
                        == SceneObjectKind::Component);
            return Ant::Result<SceneObjectId, WorldMutationError>::Failure(
                bComponentWithOwnerId
                    ? WorldMutationError::ObjectKindMismatch
                    : WorldMutationError::ObjectNotFound);
        }

        auto ownerOrderFound =
            m_State->m_ProjectedOwnerComponentOrders.find(request.m_OwnerId);
        const std::size_t ownerOrderSize = ownerOrderFound
            != m_State->m_ProjectedOwnerComponentOrders.end()
            ? ownerOrderFound->second.size()
            : 0;
        if ((request.m_OwnerAuthoredIndex != WorldMutationAppend
                && request.m_OwnerAuthoredIndex > ownerOrderSize)
            || (request.m_GlobalAuthoredIndex != WorldMutationAppend
                && request.m_GlobalAuthoredIndex
                    > m_State->m_ProjectedComponentOrder.size()))
        {
            return Ant::Result<SceneObjectId, WorldMutationError>::Failure(
                WorldMutationError::InvalidAuthoredOrder);
        }

        SceneObjectId id = request.m_IdClaim.m_Id;
        if (request.m_IdClaim.m_Kind == WorldMutationIdClaimKind::Generated)
        {
            id = SceneObjectId::Create(Ant::Guid::NewGuid()).GetValue();
        }
        if (!id.IsValid())
        {
            return Ant::Result<SceneObjectId, WorldMutationError>::Failure(
                WorldMutationError::InvalidArgument);
        }
        if (m_State->m_Claims.contains(id))
        {
            return Ant::Result<SceneObjectId, WorldMutationError>::Failure(
                WorldMutationError::IdentityConflict);
        }
        const auto liveFound = world.m_SceneObjectRegistry.m_LiveEntries.find(id);
        const auto reservationFound =
            world.m_SceneObjectRegistry.m_Reservations.find(id);
        switch (request.m_IdClaim.m_Kind)
        {
        case WorldMutationIdClaimKind::Generated:
        case WorldMutationIdClaimKind::FreshExplicit:
            if (liveFound != world.m_SceneObjectRegistry.m_LiveEntries.end()
                || reservationFound
                    != world.m_SceneObjectRegistry.m_Reservations.end())
            {
                return Ant::Result<SceneObjectId, WorldMutationError>::Failure(
                    WorldMutationError::IdentityConflict);
            }
            break;
        case WorldMutationIdClaimKind::ConsumeReservation:
        {
            const auto stagedReservation =
                m_State->m_ReservationIntents.find(id);
            const bool bConsumesStagedReservation =
                liveFound != world.m_SceneObjectRegistry.m_LiveEntries.end()
                && m_State->m_DeletedIds.contains(id)
                && stagedReservation != m_State->m_ReservationIntents.end()
                && stagedReservation->second == SceneObjectKind::Component;
            if (liveFound != world.m_SceneObjectRegistry.m_LiveEntries.end()
                && !bConsumesStagedReservation)
            {
                return Ant::Result<SceneObjectId, WorldMutationError>::Failure(
                    WorldMutationError::IdentityConflict);
            }
            if (!bConsumesStagedReservation
                && (reservationFound
                        == world.m_SceneObjectRegistry.m_Reservations.end()
                    || reservationFound->second.m_bRestoreInFlight))
            {
                return Ant::Result<SceneObjectId, WorldMutationError>::Failure(
                    WorldMutationError::ReservationMissing);
            }
            if (!bConsumesStagedReservation
                && reservationFound->second.m_Kind != SceneObjectKind::Component)
            {
                return Ant::Result<SceneObjectId, WorldMutationError>::Failure(
                    WorldMutationError::ReservationKindMismatch);
            }
            break;
        }
        }

        const Ant::Reflection::TypeInfo* reflectedType =
            m_State->m_TypeRegistry != nullptr
            && m_State->m_TypeRegistry->IsFrozen()
            ? m_State->m_TypeRegistry->FindType(request.m_ReflectedTypeName)
            : nullptr;
        if (request.m_ReflectedTypeName.empty() || reflectedType == nullptr
            || !reflectedType->IsConstructible())
        {
            return Ant::Result<SceneObjectId, WorldMutationError>::Failure(
                WorldMutationError::UnknownComponentType);
        }
        if (m_State->m_NextCandidateAssociation
            == std::numeric_limits<std::uint64_t>::max())
        {
            return Ant::Result<SceneObjectId, WorldMutationError>::Failure(
                WorldMutationError::CapacityOverflow);
        }
        const std::uint64_t candidateAssociation =
            m_State->m_NextCandidateAssociation + 1;

        Ant::UniquePtr<ActorComponent> candidate;
        bool bDiscardDepthArmed = false;
        bool bInsertedOwnerOrder = false;
        bool bInsertedOwnerMapping = false;
        bool bInsertedParent = false;
        bool bInsertedChildren = false;
        try
        {
            candidate = CreateComponentByTypeName(
                *m_State->m_TypeRegistry,
                request.m_ReflectedTypeName);
            if (candidate == nullptr || candidate->GetOwner() != nullptr
                || candidate->GetHandle().IsValid())
            {
                ++world.m_CandidateDiscardDepth;
                candidate.Reset();
                --world.m_CandidateDiscardDepth;
                return Ant::Result<SceneObjectId, WorldMutationError>::Failure(
                    WorldMutationError::UnknownComponentType);
            }

            candidate->SetSceneObjectId(id);
            candidate->m_bMutationBatchStructuralSeal = true;
            candidate->m_MutationBatchGeneration = m_State->m_Generation;
            candidate->m_MutationBatchCandidateAssociation =
                candidateAssociation;

            std::vector<SceneObjectId> ownerOrder =
                ownerOrderFound
                    != m_State->m_ProjectedOwnerComponentOrders.end()
                ? ownerOrderFound->second
                : std::vector<SceneObjectId>(std::size_t{0});
            std::vector<SceneObjectId> globalOrder =
                m_State->m_ProjectedComponentOrder;
            std::vector<State::CreateRecord> createOrder =
                m_State->m_CreateOrder;
            const std::size_t ownerInsert =
                request.m_OwnerAuthoredIndex == WorldMutationAppend
                ? ownerOrder.size()
                : request.m_OwnerAuthoredIndex;
            const std::size_t globalInsert =
                request.m_GlobalAuthoredIndex == WorldMutationAppend
                ? globalOrder.size()
                : request.m_GlobalAuthoredIndex;
            ownerOrder.insert(
                ownerOrder.begin() + static_cast<std::ptrdiff_t>(ownerInsert),
                id);
            globalOrder.insert(
                globalOrder.begin() + static_cast<std::ptrdiff_t>(globalInsert),
                id);
            createOrder.push_back(State::CreateRecord{
                .m_Id = id,
                .m_Kind = SceneObjectKind::Component,
            });

            const bool bNeedsOwnerOrderEntry =
                ownerOrderFound
                == m_State->m_ProjectedOwnerComponentOrders.end();
            if (bNeedsOwnerOrderEntry)
            {
                m_State->m_ProjectedOwnerComponentOrders.try_emplace(
                    request.m_OwnerId,
                    std::size_t{0});
                bInsertedOwnerOrder = true;
                ownerOrderFound =
                    m_State->m_ProjectedOwnerComponentOrders.find(
                    request.m_OwnerId);
            }

            const auto [ownerMappingIt, ownerMappingInserted] =
                m_State->m_ProjectedComponentOwners.emplace(
                    id,
                    request.m_OwnerId);
            (void)ownerMappingIt;
            bInsertedOwnerMapping = ownerMappingInserted;
            if (!ownerMappingInserted)
            {
                if (bNeedsOwnerOrderEntry)
                {
                    m_State->m_ProjectedOwnerComponentOrders.erase(
                        request.m_OwnerId);
                }
                ++world.m_CandidateDiscardDepth;
                candidate.Reset();
                --world.m_CandidateDiscardDepth;
                return Ant::Result<SceneObjectId, WorldMutationError>::Failure(
                    WorldMutationError::IdentityConflict);
            }
            if (dynamic_cast<SceneComponent*>(candidate.Get()) != nullptr)
            {
                bInsertedParent = m_State->m_ProjectedParents.emplace(
                    id,
                    SceneObjectId{}).second;
                bInsertedChildren = m_State->m_ProjectedChildren.try_emplace(
                    id,
                    std::size_t{0}).second;
                if (!bInsertedParent || !bInsertedChildren)
                {
                    m_State->m_ProjectedComponentOwners.erase(id);
                    if (bInsertedParent)
                    {
                        m_State->m_ProjectedParents.erase(id);
                    }
                    if (bInsertedChildren)
                    {
                        m_State->m_ProjectedChildren.erase(id);
                    }
                    if (bNeedsOwnerOrderEntry)
                    {
                        m_State->m_ProjectedOwnerComponentOrders.erase(
                            request.m_OwnerId);
                    }
                    ++world.m_CandidateDiscardDepth;
                    candidate.Reset();
                    --world.m_CandidateDiscardDepth;
                    return Ant::Result<SceneObjectId, WorldMutationError>::Failure(
                        WorldMutationError::IdentityConflict);
                }
            }

            const auto [claimIt, bClaimInserted] = m_State->m_Claims.emplace(
                id,
                State::ClaimRecord{
                    .m_Kind = SceneObjectKind::Component,
                    .m_ClaimKind = request.m_IdClaim.m_Kind,
                });
            if (!bClaimInserted)
            {
                if (bNeedsOwnerOrderEntry)
                {
                    m_State->m_ProjectedOwnerComponentOrders.erase(
                        request.m_OwnerId);
                }
                m_State->m_ProjectedComponentOwners.erase(id);
                if (bInsertedParent)
                {
                    m_State->m_ProjectedParents.erase(id);
                }
                if (bInsertedChildren)
                {
                    m_State->m_ProjectedChildren.erase(id);
                }
                ++world.m_CandidateDiscardDepth;
                candidate.Reset();
                --world.m_CandidateDiscardDepth;
                return Ant::Result<SceneObjectId, WorldMutationError>::Failure(
                    WorldMutationError::IdentityConflict);
            }

            ++world.m_CandidateDiscardDepth;
            bDiscardDepthArmed = true;
            const auto [candidateIt, bCandidateInserted] =
                m_State->m_ProvisionalComponents.try_emplace(
                    id,
                    std::move(candidate),
                    request.m_OwnerId,
                    request.m_ReflectedTypeName);
            (void)candidateIt;
            if (!bCandidateInserted)
            {
                m_State->m_Claims.erase(claimIt);
                if (bNeedsOwnerOrderEntry)
                {
                    m_State->m_ProjectedOwnerComponentOrders.erase(
                        request.m_OwnerId);
                }
                m_State->m_ProjectedComponentOwners.erase(id);
                if (bInsertedParent)
                {
                    m_State->m_ProjectedParents.erase(id);
                }
                if (bInsertedChildren)
                {
                    m_State->m_ProjectedChildren.erase(id);
                }
                --world.m_CandidateDiscardDepth;
                bDiscardDepthArmed = false;
                return Ant::Result<SceneObjectId, WorldMutationError>::Failure(
                    WorldMutationError::IdentityConflict);
            }
            --world.m_CandidateDiscardDepth;
            bDiscardDepthArmed = false;

            ownerOrderFound->second.swap(ownerOrder);
            m_State->m_ProjectedComponentOrder.swap(globalOrder);
            m_State->m_CreateOrder.swap(createOrder);
            m_State->m_NextCandidateAssociation = candidateAssociation;
            return Ant::Result<SceneObjectId, WorldMutationError>::Success(id);
        }
        catch (const std::bad_alloc&)
        {
            if (bDiscardDepthArmed)
            {
                --world.m_CandidateDiscardDepth;
            }
            if (candidate != nullptr)
            {
                ++world.m_CandidateDiscardDepth;
                candidate.Reset();
                --world.m_CandidateDiscardDepth;
            }
            m_State->m_Claims.erase(id);
            m_State->m_ProvisionalComponents.erase(id);
            if (bInsertedOwnerOrder)
            {
                m_State->m_ProjectedOwnerComponentOrders.erase(
                    request.m_OwnerId);
            }
            if (bInsertedOwnerMapping)
            {
                m_State->m_ProjectedComponentOwners.erase(id);
            }
            if (bInsertedParent)
            {
                m_State->m_ProjectedParents.erase(id);
            }
            if (bInsertedChildren)
            {
                m_State->m_ProjectedChildren.erase(id);
            }
            return Ant::Result<SceneObjectId, WorldMutationError>::Failure(
                WorldMutationError::AllocationFailed);
        }
        catch (...)
        {
            if (bDiscardDepthArmed)
            {
                --world.m_CandidateDiscardDepth;
            }
            if (candidate != nullptr)
            {
                ++world.m_CandidateDiscardDepth;
                candidate.Reset();
                --world.m_CandidateDiscardDepth;
            }
            m_State->m_Claims.erase(id);
            m_State->m_ProvisionalComponents.erase(id);
            if (bInsertedOwnerOrder)
            {
                m_State->m_ProjectedOwnerComponentOrders.erase(
                    request.m_OwnerId);
            }
            if (bInsertedOwnerMapping)
            {
                m_State->m_ProjectedComponentOwners.erase(id);
            }
            if (bInsertedParent)
            {
                m_State->m_ProjectedParents.erase(id);
            }
            if (bInsertedChildren)
            {
                m_State->m_ProjectedChildren.erase(id);
            }
            return Ant::Result<SceneObjectId, WorldMutationError>::Failure(
                WorldMutationError::UnknownComponentType);
        }
    }

    Ant::Result<void, WorldMutationError> WorldMutationBatch::StageDelete(
        SceneObjectId id)
    {
        if (m_State == nullptr || m_State->m_World == nullptr)
        {
            return Ant::Result<void, WorldMutationError>::Failure(
                WorldMutationError::InvalidOrConsumedBatch);
        }
        World& world = *m_State->m_World;
        World::PublicOperationScope operationScope(world);
        if (!IsRecording())
        {
            return Ant::Result<void, WorldMutationError>::Failure(
                WorldMutationError::InvalidOrConsumedBatch);
        }
        if (!id.IsValid())
        {
            return Ant::Result<void, WorldMutationError>::Failure(
                WorldMutationError::InvalidArgument);
        }

        const bool bProvisionalActor =
            m_State->m_ProvisionalActors.contains(id);
        const bool bProvisionalComponent =
            m_State->m_ProvisionalComponents.contains(id);
        const auto live = world.m_SceneObjectRegistry.m_LiveEntries.find(id);
        const bool bLiveActor =
            live != world.m_SceneObjectRegistry.m_LiveEntries.end()
            && live->second.m_Kind == SceneObjectKind::Actor
            && !m_State->m_DeletedIds.contains(id);
        const bool bLiveComponent =
            live != world.m_SceneObjectRegistry.m_LiveEntries.end()
            && live->second.m_Kind == SceneObjectKind::Component
            && !m_State->m_DeletedIds.contains(id);
        if (!bProvisionalActor && !bProvisionalComponent && !bLiveActor
            && !bLiveComponent)
        {
            return Ant::Result<void, WorldMutationError>::Failure(
                WorldMutationError::ObjectNotFound);
        }

        const bool bDeleteActor = bProvisionalActor || bLiveActor;
        try
        {
            std::vector<SceneObjectId> deletedComponents(std::size_t{0});
            if (bDeleteActor)
            {
                const auto ownerOrder =
                    m_State->m_ProjectedOwnerComponentOrders.find(id);
                if (ownerOrder
                    != m_State->m_ProjectedOwnerComponentOrders.end())
                {
                    deletedComponents = ownerOrder->second;
                }
            }
            else
            {
                deletedComponents.push_back(id);
            }

            std::set<SceneObjectId> projectedDeleted = m_State->m_DeletedIds;
            std::vector<SceneObjectId> actorOrder =
                m_State->m_ProjectedActorOrder;
            std::vector<SceneObjectId> componentOrder =
                m_State->m_ProjectedComponentOrder;
            auto ownerOrders = m_State->m_ProjectedOwnerComponentOrders;
            auto componentOwners = m_State->m_ProjectedComponentOwners;
            auto roots = m_State->m_ProjectedRoots;
            auto parents = m_State->m_ProjectedParents;
            auto children = m_State->m_ProjectedChildren;

            const auto eraseId = [](std::vector<SceneObjectId>& order,
                                     SceneObjectId erased) noexcept
            {
                order.erase(
                    std::remove(order.begin(), order.end(), erased),
                    order.end());
            };

            for (SceneObjectId componentId : deletedComponents)
            {
                const auto componentLive =
                    world.m_SceneObjectRegistry.m_LiveEntries.find(componentId);
                if (componentLive
                        != world.m_SceneObjectRegistry.m_LiveEntries.end()
                    && componentLive->second.m_Kind
                        == SceneObjectKind::Component)
                {
                    projectedDeleted.insert(componentId);
                }

                const auto owner = componentOwners.find(componentId);
                if (owner != componentOwners.end())
                {
                    const auto ownerOrder = ownerOrders.find(owner->second);
                    if (ownerOrder != ownerOrders.end())
                    {
                        eraseId(ownerOrder->second, componentId);
                    }
                    const auto root = roots.find(owner->second);
                    if (root != roots.end() && root->second == componentId)
                    {
                        root->second = {};
                    }
                }
                eraseId(componentOrder, componentId);

                const auto parent = parents.find(componentId);
                if (parent != parents.end() && parent->second.IsValid())
                {
                    const auto siblings = children.find(parent->second);
                    if (siblings != children.end())
                    {
                        eraseId(siblings->second, componentId);
                    }
                }
                componentOwners.erase(componentId);
                parents.erase(componentId);
                children.erase(componentId);
            }

            if (bDeleteActor)
            {
                if (bLiveActor)
                {
                    projectedDeleted.insert(id);
                }
                eraseId(actorOrder, id);
                ownerOrders.erase(id);
                roots.erase(id);
            }

            m_State->m_DeletedIds.swap(projectedDeleted);
            m_State->m_ProjectedActorOrder.swap(actorOrder);
            m_State->m_ProjectedComponentOrder.swap(componentOrder);
            m_State->m_ProjectedOwnerComponentOrders.swap(ownerOrders);
            m_State->m_ProjectedComponentOwners.swap(componentOwners);
            m_State->m_ProjectedRoots.swap(roots);
            m_State->m_ProjectedParents.swap(parents);
            m_State->m_ProjectedChildren.swap(children);
            std::erase_if(
                m_State->m_PropertyWrites,
                [&](const Ant::UniquePtr<State::PropertyWrite>& write)
                {
                    if (write == nullptr)
                    {
                        return true;
                    }
                    return (bDeleteActor && write->m_TargetId == id)
                        || std::find(
                               deletedComponents.begin(),
                               deletedComponents.end(),
                               write->m_TargetId)
                            != deletedComponents.end();
                });
            ++world.m_CandidateDiscardDepth;
            for (SceneObjectId componentId : deletedComponents)
            {
                m_State->m_ProvisionalComponents.erase(componentId);
            }
            if (bDeleteActor)
            {
                m_State->m_ProvisionalActors.erase(id);
            }
            --world.m_CandidateDiscardDepth;
            return Ant::Result<void, WorldMutationError>::Success();
        }
        catch (const std::bad_alloc&)
        {
            return Ant::Result<void, WorldMutationError>::Failure(
                WorldMutationError::AllocationFailed);
        }
        catch (...)
        {
            return Ant::Result<void, WorldMutationError>::Failure(
                WorldMutationError::InvalidArgument);
        }
    }

    Ant::Result<void, WorldMutationError> WorldMutationBatch::Reserve(
        SceneObjectId id)
    {
        if (m_State == nullptr || m_State->m_World == nullptr)
        {
            return Ant::Result<void, WorldMutationError>::Failure(
                WorldMutationError::InvalidOrConsumedBatch);
        }
        World& world = *m_State->m_World;
        World::PublicOperationScope operationScope(world);
        if (!IsRecording())
        {
            return Ant::Result<void, WorldMutationError>::Failure(
                WorldMutationError::InvalidOrConsumedBatch);
        }
        if (!id.IsValid())
        {
            return Ant::Result<void, WorldMutationError>::Failure(
                WorldMutationError::InvalidArgument);
        }
        if (m_State->m_ProvisionalActors.contains(id)
            || m_State->m_ProvisionalComponents.contains(id)
            || m_State->m_ReservationIntents.contains(id)
            || world.m_SceneObjectRegistry.m_Reservations.contains(id))
        {
            return Ant::Result<void, WorldMutationError>::Failure(
                WorldMutationError::IdentityConflict);
        }
        const auto live = world.m_SceneObjectRegistry.m_LiveEntries.find(id);
        if (live == world.m_SceneObjectRegistry.m_LiveEntries.end())
        {
            return Ant::Result<void, WorldMutationError>::Failure(
                WorldMutationError::ObjectNotFound);
        }
        try
        {
            if (!m_State->m_ReservationIntents.emplace(id, live->second.m_Kind)
                     .second)
            {
                return Ant::Result<void, WorldMutationError>::Failure(
                    WorldMutationError::IdentityConflict);
            }
            return Ant::Result<void, WorldMutationError>::Success();
        }
        catch (const std::bad_alloc&)
        {
            return Ant::Result<void, WorldMutationError>::Failure(
                WorldMutationError::AllocationFailed);
        }
    }

    Ant::Result<void, WorldMutationError> WorldMutationBatch::SetRoot(
        SceneObjectId actorId,
        SceneObjectId rootComponentId)
    {
        if (m_State == nullptr || m_State->m_World == nullptr)
        {
            return Ant::Result<void, WorldMutationError>::Failure(
                WorldMutationError::InvalidOrConsumedBatch);
        }
        World& world = *m_State->m_World;
        World::PublicOperationScope operationScope(world);
        if (!IsRecording())
        {
            return Ant::Result<void, WorldMutationError>::Failure(
                WorldMutationError::InvalidOrConsumedBatch);
        }
        if (!actorId.IsValid())
        {
            return Ant::Result<void, WorldMutationError>::Failure(
                WorldMutationError::InvalidArgument);
        }
        if (ResolveActor(actorId) == nullptr)
        {
            return Ant::Result<void, WorldMutationError>::Failure(
                ResolveComponent(actorId) != nullptr
                    ? WorldMutationError::ObjectKindMismatch
                    : WorldMutationError::ObjectNotFound);
        }
        const auto root = m_State->m_ProjectedRoots.find(actorId);
        if (root == m_State->m_ProjectedRoots.end())
        {
            return Ant::Result<void, WorldMutationError>::Failure(
                WorldMutationError::InvalidRoot);
        }
        if (rootComponentId.IsValid())
        {
            const ActorComponent* const component =
                ResolveComponent(rootComponentId);
            if (component == nullptr)
            {
                return Ant::Result<void, WorldMutationError>::Failure(
                    ResolveActor(rootComponentId) != nullptr
                        ? WorldMutationError::ObjectKindMismatch
                        : WorldMutationError::ObjectNotFound);
            }
            if (dynamic_cast<const SceneComponent*>(component) == nullptr)
            {
                return Ant::Result<void, WorldMutationError>::Failure(
                    WorldMutationError::InvalidRoot);
            }
            const auto owner =
                m_State->m_ProjectedComponentOwners.find(rootComponentId);
            if (owner == m_State->m_ProjectedComponentOwners.end()
                || owner->second != actorId)
            {
                return Ant::Result<void, WorldMutationError>::Failure(
                    WorldMutationError::OwnerMismatch);
            }
        }
        if (root->second != rootComponentId)
        {
            root->second = rootComponentId;
        }
        return Ant::Result<void, WorldMutationError>::Success();
    }

    Ant::Result<void, WorldMutationError> WorldMutationBatch::Reparent(
        WorldMutationReparent request)
    {
        if (m_State == nullptr || m_State->m_World == nullptr)
        {
            return Ant::Result<void, WorldMutationError>::Failure(
                WorldMutationError::InvalidOrConsumedBatch);
        }
        World& world = *m_State->m_World;
        World::PublicOperationScope operationScope(world);
        if (!IsRecording())
        {
            return Ant::Result<void, WorldMutationError>::Failure(
                WorldMutationError::InvalidOrConsumedBatch);
        }
        if (!request.m_ChildId.IsValid())
        {
            return Ant::Result<void, WorldMutationError>::Failure(
                WorldMutationError::InvalidArgument);
        }
        const ActorComponent* const child = ResolveComponent(request.m_ChildId);
        if (child == nullptr
            || dynamic_cast<const SceneComponent*>(child) == nullptr)
        {
            return Ant::Result<void, WorldMutationError>::Failure(
                ResolveActor(request.m_ChildId) != nullptr
                    ? WorldMutationError::ObjectKindMismatch
                    : WorldMutationError::ObjectNotFound);
        }
        if (request.m_NewParentId == request.m_ChildId)
        {
            return Ant::Result<void, WorldMutationError>::Failure(
                WorldMutationError::InvalidHierarchy);
        }
        const auto childOwner =
            m_State->m_ProjectedComponentOwners.find(request.m_ChildId);
        if (childOwner == m_State->m_ProjectedComponentOwners.end())
        {
            return Ant::Result<void, WorldMutationError>::Failure(
                WorldMutationError::OwnerMismatch);
        }
        if (request.m_NewParentId.IsValid())
        {
            const ActorComponent* const parent =
                ResolveComponent(request.m_NewParentId);
            if (parent == nullptr
                || dynamic_cast<const SceneComponent*>(parent) == nullptr)
            {
                return Ant::Result<void, WorldMutationError>::Failure(
                    ResolveActor(request.m_NewParentId) != nullptr
                        ? WorldMutationError::ObjectKindMismatch
                        : WorldMutationError::ObjectNotFound);
            }
            const auto parentOwner =
                m_State->m_ProjectedComponentOwners.find(
                    request.m_NewParentId);
            if (parentOwner == m_State->m_ProjectedComponentOwners.end()
                || parentOwner->second != childOwner->second)
            {
                return Ant::Result<void, WorldMutationError>::Failure(
                    WorldMutationError::OwnerMismatch);
            }
            SceneObjectId ancestor = request.m_NewParentId;
            std::size_t remaining = m_State->m_ProjectedParents.size() + 1;
            while (ancestor.IsValid() && remaining != 0)
            {
                if (ancestor == request.m_ChildId)
                {
                    return Ant::Result<void, WorldMutationError>::Failure(
                        WorldMutationError::InvalidHierarchy);
                }
                const auto ancestorParent =
                    m_State->m_ProjectedParents.find(ancestor);
                ancestor = ancestorParent != m_State->m_ProjectedParents.end()
                    ? ancestorParent->second
                    : SceneObjectId{};
                --remaining;
            }
            if (ancestor.IsValid())
            {
                return Ant::Result<void, WorldMutationError>::Failure(
                    WorldMutationError::InvalidHierarchy);
            }
        }

        const auto parentEntry =
            m_State->m_ProjectedParents.find(request.m_ChildId);
        if (parentEntry == m_State->m_ProjectedParents.end())
        {
            return Ant::Result<void, WorldMutationError>::Failure(
                WorldMutationError::InvalidHierarchy);
        }
        const SceneObjectId oldParentId = parentEntry->second;
        try
        {
            std::vector<SceneObjectId> oldChildren(std::size_t{0});
            bool bOldParentSurvives = false;
            if (oldParentId.IsValid())
            {
                const auto oldChildrenEntry =
                    m_State->m_ProjectedChildren.find(oldParentId);
                if (oldChildrenEntry
                    == m_State->m_ProjectedChildren.end())
                {
                    const auto oldClaim = m_State->m_Claims.find(oldParentId);
                    const bool bDeletedParent =
                        m_State->m_DeletedIds.contains(oldParentId)
                        || (oldClaim != m_State->m_Claims.end()
                            && oldClaim->second.m_Kind
                                == SceneObjectKind::Component
                            && !m_State->m_ProvisionalComponents.contains(
                                oldParentId));
                    if (!bDeletedParent)
                    {
                        return Ant::Result<void, WorldMutationError>::Failure(
                            WorldMutationError::InvalidHierarchy);
                    }
                }
                else
                {
                    bOldParentSurvives = true;
                    oldChildren = oldChildrenEntry->second;
                    const auto childPosition = std::find(
                        oldChildren.begin(),
                        oldChildren.end(),
                        request.m_ChildId);
                    if (childPosition == oldChildren.end())
                    {
                        return Ant::Result<void, WorldMutationError>::Failure(
                            WorldMutationError::InvalidHierarchy);
                    }
                    oldChildren.erase(childPosition);
                }
            }

            std::vector<SceneObjectId> newChildren(std::size_t{0});
            if (request.m_NewParentId.IsValid())
            {
                if (request.m_NewParentId == oldParentId)
                {
                    newChildren = oldChildren;
                }
                else
                {
                    const auto newChildrenEntry =
                        m_State->m_ProjectedChildren.find(
                            request.m_NewParentId);
                    if (newChildrenEntry
                        == m_State->m_ProjectedChildren.end())
                    {
                        return Ant::Result<void, WorldMutationError>::Failure(
                            WorldMutationError::InvalidHierarchy);
                    }
                    newChildren = newChildrenEntry->second;
                }
                const std::size_t insertIndex =
                    request.m_NewSiblingIndex == WorldMutationAppend
                    ? newChildren.size()
                    : request.m_NewSiblingIndex;
                if (insertIndex > newChildren.size())
                {
                    return Ant::Result<void, WorldMutationError>::Failure(
                        WorldMutationError::InvalidAuthoredOrder);
                }
                newChildren.insert(
                    newChildren.begin()
                        + static_cast<std::ptrdiff_t>(insertIndex),
                    request.m_ChildId);
            }
            else if (request.m_NewSiblingIndex != WorldMutationAppend)
            {
                return Ant::Result<void, WorldMutationError>::Failure(
                    WorldMutationError::InvalidAuthoredOrder);
            }

            if (request.m_NewParentId == oldParentId)
            {
                if (!request.m_NewParentId.IsValid())
                {
                    return Ant::Result<void, WorldMutationError>::Success();
                }
                const auto currentChildren =
                    m_State->m_ProjectedChildren.find(oldParentId);
                if (currentChildren != m_State->m_ProjectedChildren.end()
                    && currentChildren->second == newChildren)
                {
                    return Ant::Result<void, WorldMutationError>::Success();
                }
                currentChildren->second.swap(newChildren);
            }
            else
            {
                if (bOldParentSurvives)
                {
                    m_State->m_ProjectedChildren.find(oldParentId)
                        ->second.swap(oldChildren);
                }
                if (request.m_NewParentId.IsValid())
                {
                    m_State->m_ProjectedChildren.find(request.m_NewParentId)
                        ->second.swap(newChildren);
                }
                parentEntry->second = request.m_NewParentId;
            }
            return Ant::Result<void, WorldMutationError>::Success();
        }
        catch (const std::bad_alloc&)
        {
            return Ant::Result<void, WorldMutationError>::Failure(
                WorldMutationError::AllocationFailed);
        }
    }

    Ant::Result<void, WorldMutationError> WorldMutationBatch::BindProvisionalMeshAssets(
        SceneObjectId id, Ant::Asset::AssetHandle mesh, Ant::Asset::AssetHandle material) noexcept
    {
        using Result = Ant::Result<void, WorldMutationError>;
        if (!IsRecording())
            return Result::Failure(WorldMutationError::InvalidOrConsumedBatch);
        const auto found = m_State->m_ProvisionalComponents.find(id);
        if (found == m_State->m_ProvisionalComponents.end() || m_State->m_DeletedIds.contains(id))
            return Result::Failure(WorldMutationError::TargetNotProvisional);
        auto* component = dynamic_cast<StaticMeshComponent*>(found->second.m_Component.Get());
        if (!component)
            return Result::Failure(WorldMutationError::ObjectKindMismatch);
        component->SetLoadedStaticMeshHandle(mesh);
        component->SetLoadedMaterialHandle(material);
        return Result::Success();
    }

    Ant::Result<void, WorldMutationError> WorldMutationBatch::BindProvisionalHeightfieldAsset(
        SceneObjectId id, Ant::Asset::AssetHandle handle) noexcept
    {
        using Result = Ant::Result<void, WorldMutationError>;
        if (!IsRecording())
            return Result::Failure(WorldMutationError::InvalidOrConsumedBatch);
        const auto found = m_State->m_ProvisionalComponents.find(id);
        if (found == m_State->m_ProvisionalComponents.end() || m_State->m_DeletedIds.contains(id))
            return Result::Failure(WorldMutationError::TargetNotProvisional);
        auto* component = dynamic_cast<HeightfieldColliderComponent*>(found->second.m_Component.Get());
        if (!component)
            return Result::Failure(WorldMutationError::ObjectKindMismatch);
        component->SetLoadedHeightfieldHandle(handle);
        return Result::Success();
    }

    Ant::Result<void, WorldMutationError>
    WorldMutationBatch::StageAuthoredProperty(
        WorldMutationAuthoredProperty request)
    {
        InvokeMutationStageEntryTestCallback();
        using Result = Ant::Result<void, WorldMutationError>;
        if (m_State == nullptr || m_State->m_World == nullptr)
        {
            return Result::Failure(WorldMutationError::InvalidOrConsumedBatch);
        }
        World& world = *m_State->m_World;
        World::PublicOperationScope operationScope(world);
        if (!IsRecording())
        {
            return Result::Failure(WorldMutationError::InvalidOrConsumedBatch);
        }
        if (!request.m_TargetId.IsValid())
        {
            return Result::Failure(WorldMutationError::InvalidArgument);
        }

        Actor* targetActor = nullptr;
        ActorComponent* targetComponent = nullptr;
        std::string_view reflectedTypeName;
        std::uint64_t candidateAssociation = 0;
        const auto actor = m_State->m_ProvisionalActors.find(request.m_TargetId);
        if (actor != m_State->m_ProvisionalActors.end())
        {
            targetActor = actor->second.m_Actor.Get();
            reflectedTypeName = actor->second.m_ReflectedTypeName;
            candidateAssociation = targetActor != nullptr
                ? targetActor->m_MutationBatchCandidateAssociation
                : 0;
        }
        else
        {
            const auto component = m_State->m_ProvisionalComponents.find(
                request.m_TargetId);
            if (component != m_State->m_ProvisionalComponents.end())
            {
                targetComponent = component->second.m_Component.Get();
                reflectedTypeName = component->second.m_ReflectedTypeName;
                candidateAssociation = targetComponent != nullptr
                    ? targetComponent->m_MutationBatchCandidateAssociation
                    : 0;
            }
        }
        if ((targetActor == nullptr && targetComponent == nullptr)
            || m_State->m_DeletedIds.contains(request.m_TargetId)
            || candidateAssociation == 0)
        {
            return Result::Failure(
                m_State->m_Claims.contains(request.m_TargetId)
                    || ResolveActor(request.m_TargetId) != nullptr
                    || ResolveComponent(request.m_TargetId) != nullptr
                ? WorldMutationError::TargetNotProvisional
                : WorldMutationError::ObjectNotFound);
        }

        try
        {
        const Ant::Reflection::TypeRegistry* const registry =
            m_State->m_TypeRegistry;
        if (registry == nullptr || !registry->IsFrozen())
        {
            return Result::Failure(WorldMutationError::PropertyIdentityMismatch);
        }
        const std::optional<Ant::Reflection::FrozenPropertyIdentity> resolved =
            registry->ResolveFrozenPropertyIdentity(
                request.m_Property.GetDeclaringTypeName(),
                request.m_Property.GetCanonicalPropertyPath());
        if (!resolved.has_value()
            || !IsSameFrozenProperty(*resolved, request.m_Property))
        {
            return Result::Failure(WorldMutationError::PropertyIdentityMismatch);
        }

        const Ant::Reflection::TypeInfo* declaringType = registry->FindType(
            request.m_Property.GetDeclaringTypeName());
        const Ant::Reflection::TypeInfo* actualType = registry->FindType(
            reflectedTypeName);
        const Ant::Reflection::PropertyInfo* property =
            declaringType != nullptr
            ? declaringType->FindProperty(
                request.m_Property.GetCanonicalPropertyPath())
            : nullptr;
        bool bDerivesFromDeclaringType = false;
        const Ant::Reflection::TypeInfo* currentType = actualType;
        std::size_t remainingTypes = registry->GetTypes().size() + 1;
        while (currentType != nullptr && remainingTypes != 0)
        {
            if (currentType == declaringType)
            {
                bDerivesFromDeclaringType = true;
                break;
            }
            currentType = currentType->GetBaseType().has_value()
                ? registry->FindType(*currentType->GetBaseType())
                : nullptr;
            --remainingTypes;
        }
        if (declaringType == nullptr || actualType == nullptr || property == nullptr
            || !bDerivesFromDeclaringType)
        {
            return Result::Failure(WorldMutationError::PropertyIdentityMismatch);
        }

        const bool bAuthored = property->HasFlag(
            Ant::Reflection::PropertyFlags::Serializable)
            || property->GetTransactionPolicy()
                == Ant::Reflection::PropertyTransactionPolicy::AutomaticValue;
        if (!bAuthored
            || property->HasFlag(Ant::Reflection::PropertyFlags::ReadOnly)
            || !property->HasGetter() || !property->HasSetter()
            || !property->HasPreparedStagedWrite())
        {
            return Result::Failure(WorldMutationError::PropertyNotStageable);
        }

        void* const exactTarget = targetActor != nullptr
            ? static_cast<void*>(targetActor)
            : static_cast<void*>(targetComponent);
            std::optional<Ant::Reflection::PropertyValue> capturedCurrent;
            auto preparedResult = [&]()
            {
                PreparedPropertyPreparationScope preparationScope(
                    *m_State,
                    request.m_TargetId,
                    exactTarget,
                    candidateAssociation,
                    request.m_Property,
                    capturedCurrent);
                return property->PrepareStagedWrite(
                    exactTarget,
                    request.m_Property,
                    request.m_Value);
            }();
            if (!preparedResult.HasValue())
            {
                return Result::Failure(
                    WorldMutationError::PropertyValidationFailed);
            }
            Ant::Reflection::PreparedPropertyWrite prepared =
                std::move(preparedResult.GetValue());
            if (prepared.IsNoOp())
            {
                return Result::Success();
            }
            if (!capturedCurrent.has_value())
            {
                return Result::Failure(
                    WorldMutationError::PropertyValidationFailed);
            }

            std::optional<std::size_t> existingIndex;
            for (std::size_t index = 0;
                 index < m_State->m_PropertyWrites.size();
                 ++index)
            {
                const State::PropertyWrite* const existing =
                    m_State->m_PropertyWrites[index].Get();
                if (existing != nullptr
                    && existing->m_TargetId == request.m_TargetId
                    && IsSameFrozenProperty(
                        existing->m_Property,
                        request.m_Property))
                {
                    existingIndex = index;
                    break;
                }
            }

            std::vector<Ant::UniquePtr<State::PropertyWrite>> preparedWrites(
                std::size_t{0});
            preparedWrites.reserve(
                m_State->m_PropertyWrites.size()
                    + (existingIndex.has_value() ? 0u : 1u));
            for (std::size_t index = 0;
                 index < m_State->m_PropertyWrites.size();
                 ++index)
            {
                const State::PropertyWrite& source =
                    *m_State->m_PropertyWrites[index];
                const bool bReplace = existingIndex.has_value()
                    && *existingIndex == index;
                const Ant::Reflection::PropertyValue& baseline =
                    source.m_Baseline;
                MaybeFailPropertyOverlayAllocationForTesting();
                Ant::UniquePtr<State::PropertyWrite> replacement =
                    Ant::MakeUnique<State::PropertyWrite>(
                        source.m_TargetId,
                        source.m_Property,
                        baseline,
                        bReplace ? request.m_Value : source.m_Value,
                        bReplace
                            ? !baseline.IsSemanticallyEqual(request.m_Value)
                            : source.m_bActive);
                preparedWrites.push_back(std::move(replacement));
            }
            if (!existingIndex.has_value())
            {
                MaybeFailPropertyOverlayAllocationForTesting();
                Ant::UniquePtr<State::PropertyWrite> replacement =
                    Ant::MakeUnique<State::PropertyWrite>(
                        request.m_TargetId,
                        request.m_Property,
                        *capturedCurrent,
                        request.m_Value,
                        !capturedCurrent->IsSemanticallyEqual(
                            request.m_Value));
                preparedWrites.push_back(std::move(replacement));
            }

            bool bApplied = false;
            if (targetActor != nullptr)
            {
                PreparedPropertyAuthorizationScope authorizationScope(
                    *m_State,
                    request.m_TargetId,
                    *targetActor,
                    request.m_Property);
                bApplied = std::move(prepared).Apply();
                if (bApplied)
                {
                    m_State->m_PropertyWrites.swap(preparedWrites);
                }
            }
            else
            {
                PreparedPropertyAuthorizationScope authorizationScope(
                    *m_State,
                    request.m_TargetId,
                    *targetComponent,
                    request.m_Property);
                bApplied = std::move(prepared).Apply();
                if (bApplied)
                {
                    m_State->m_PropertyWrites.swap(preparedWrites);
                }
            }
            return bApplied
                ? Result::Success()
                : Result::Failure(
                    WorldMutationError::PropertyValidationFailed);
        }
        catch (const std::bad_alloc&)
        {
            return Result::Failure(WorldMutationError::AllocationFailed);
        }
        catch (...)
        {
            return Result::Failure(
                WorldMutationError::PropertyValidationFailed);
        }
    }

    Ant::Result<void, WorldMutationError>
    WorldMutationBatch::SetExternalPublicationHook(
        WorldMutationExternalPublicationHook hook)
    {
        if (m_State == nullptr || m_State->m_World == nullptr)
        {
            return Ant::Result<void, WorldMutationError>::Failure(
                WorldMutationError::InvalidOrConsumedBatch);
        }
        World& world = *m_State->m_World;
        World::PublicOperationScope operationScope(world);
        if (!IsRecording())
        {
            return Ant::Result<void, WorldMutationError>::Failure(
                WorldMutationError::InvalidOrConsumedBatch);
        }
        if (!hook.IsValid() || m_State->m_bHasExternalHook)
        {
            return Ant::Result<void, WorldMutationError>::Failure(
                WorldMutationError::InvalidExternalPublicationHook);
        }
        m_State->m_ExternalHook = hook;
        m_State->m_bHasExternalHook = true;
        return Ant::Result<void, WorldMutationError>::Success();
    }

    const Actor* WorldMutationBatch::ResolveActor(SceneObjectId id) const noexcept
    {
        if (m_State == nullptr || m_State->m_World == nullptr)
        {
            return nullptr;
        }
        const auto provisional = m_State->m_ProvisionalActors.find(id);
        if (provisional != m_State->m_ProvisionalActors.end())
        {
            return provisional->second.m_Actor.Get();
        }
        if (m_State->m_DeletedIds.contains(id))
        {
            return nullptr;
        }
        const SceneObjectResolveResult resolved =
            m_State->m_World->GetSceneObjectRegistry().ResolveActor(id);
        return resolved.IsResolved() ? resolved.m_Actor : nullptr;
    }

    const ActorComponent* WorldMutationBatch::ResolveComponent(
        SceneObjectId id) const noexcept
    {
        if (m_State == nullptr || m_State->m_World == nullptr)
        {
            return nullptr;
        }
        const auto provisional = m_State->m_ProvisionalComponents.find(id);
        if (provisional != m_State->m_ProvisionalComponents.end())
        {
            return provisional->second.m_Component.Get();
        }
        if (m_State->m_DeletedIds.contains(id))
        {
            return nullptr;
        }
        const SceneObjectResolveResult resolved =
            m_State->m_World->GetSceneObjectRegistry().ResolveComponent(id);
        return resolved.IsResolved() ? resolved.m_Component : nullptr;
    }

    SceneObjectId WorldMutationBatch::GetProjectedRoot(
        SceneObjectId actorId) const noexcept
    {
        if (m_State == nullptr || ResolveActor(actorId) == nullptr)
        {
            return {};
        }
        const auto found = m_State->m_ProjectedRoots.find(actorId);
        return found != m_State->m_ProjectedRoots.end()
            && (!found->second.IsValid()
                || ResolveComponent(found->second) != nullptr)
            ? found->second
            : SceneObjectId{};
    }

    SceneObjectId WorldMutationBatch::GetProjectedParent(
        SceneObjectId componentId) const noexcept
    {
        if (m_State == nullptr || ResolveComponent(componentId) == nullptr)
        {
            return {};
        }
        const auto found = m_State->m_ProjectedParents.find(componentId);
        return found != m_State->m_ProjectedParents.end()
            ? found->second
            : SceneObjectId{};
    }

    std::span<const SceneObjectId> WorldMutationBatch::GetProjectedChildren(
        SceneObjectId componentId) const noexcept
    {
        if (m_State == nullptr || ResolveComponent(componentId) == nullptr)
        {
            return {};
        }
        const auto found = m_State->m_ProjectedChildren.find(componentId);
        return found != m_State->m_ProjectedChildren.end()
            ? std::span<const SceneObjectId>(found->second)
            : std::span<const SceneObjectId>{};
    }

    Ant::Result<PreparedWorldMutation, WorldMutationError>
    WorldMutationBatch::PrepareCommit() && noexcept
    {
        if (m_State == nullptr || m_State->m_World == nullptr
            || !IsRecording())
        {
            Abort();
            return Ant::Result<PreparedWorldMutation, WorldMutationError>::Failure(
                WorldMutationError::InvalidOrConsumedBatch);
        }
        World& world = *m_State->m_World;
        World::PublicOperationScope operationScope(world);
        m_State->m_Phase = State::Phase::Preparing;
        world.m_MutationBatchPhase = World::MutationBatchPhase::Preparing;

        Ant::UniquePtr<WorldMutationPublicationImage> publicationImage;
        const auto fail = [this, &publicationImage](
                              WorldMutationError error) noexcept
        {
            publicationImage.Reset();
            Abort();
            return Ant::Result<PreparedWorldMutation, WorldMutationError>::Failure(
                error);
        };

        if (m_State->m_Generation == 0
            || world.m_ActiveMutationBatchGeneration != m_State->m_Generation
            || world.m_ActiveMutationExternalAuthorizationIdentity
                != m_State->m_ExternalAuthorizationIdentity
            || world.m_MutationRevision != m_State->m_ExpectedRevision
            || world.m_bContentsReplacementInProgress
            || world.m_ActiveReplacementPermitId != 0
            || world.m_ReplacementPhase != World::ReplacementPhase::Idle
            || world.m_LifecycleMode != WorldLifecycleMode::Immediate
            || world.m_LifecycleCallbackDepth != 0
            || world.m_bProcessingPendingDestroy
            || world.m_bPendingDestroyFlushRequested
            || world.m_TypeRegistry != m_State->m_TypeRegistry
            || world.m_ActorTypeCatalog != m_State->m_ActorTypeCatalog)
        {
            return fail(WorldMutationError::StateDiverged);
        }

        const auto isSemanticallyUnchanged = [this, &world]() noexcept
        {
            if (!m_State->m_ProvisionalActors.empty()
                || !m_State->m_ProvisionalComponents.empty()
                || !m_State->m_DeletedIds.empty()
                || !m_State->m_ReservationIntents.empty()
                || m_State->m_ProjectedActorOrder
                    != world.m_SceneObjectRegistry.m_ActorAuthoredOrder
                || m_State->m_ProjectedComponentOrder
                    != world.m_SceneObjectRegistry.m_ComponentAuthoredOrder
                || m_State->m_ProjectedOwnerComponentOrders.size()
                    != m_State->m_ProjectedActorOrder.size()
                || m_State->m_ProjectedRoots.size()
                    != m_State->m_ProjectedActorOrder.size()
                || m_State->m_ProjectedComponentOwners.size()
                    != m_State->m_ProjectedComponentOrder.size())
            {
                return false;
            }

            std::size_t sceneComponentCount = 0;
            for (SceneObjectId actorId :
                world.m_SceneObjectRegistry.m_ActorAuthoredOrder)
            {
                const auto live =
                    world.m_SceneObjectRegistry.m_LiveEntries.find(actorId);
                if (live == world.m_SceneObjectRegistry.m_LiveEntries.end()
                    || live->second.m_Kind != SceneObjectKind::Actor)
                {
                    return false;
                }
                Actor* const actor = world.m_PersistentLevel.ResolveActor(
                    live->second.m_ActorHandle);
                const auto projectedOrder =
                    m_State->m_ProjectedOwnerComponentOrders.find(actorId);
                const auto projectedRoot =
                    m_State->m_ProjectedRoots.find(actorId);
                if (actor == nullptr
                    || projectedOrder
                        == m_State->m_ProjectedOwnerComponentOrders.end()
                    || projectedRoot == m_State->m_ProjectedRoots.end()
                    || projectedOrder->second.size()
                        != actor->m_ComponentAuthoredOrder.size()
                    || projectedRoot->second
                        != (actor->m_RootComponent != nullptr
                                ? actor->m_RootComponent->GetSceneObjectId()
                                : SceneObjectId{}))
                {
                    return false;
                }

                for (std::size_t componentIndex = 0;
                    componentIndex < actor->m_ComponentAuthoredOrder.size();
                    ++componentIndex)
                {
                    ActorComponent* const component =
                        actor->ResolveComponentInternal(
                            actor->m_ComponentAuthoredOrder[componentIndex]);
                    if (component == nullptr
                        || projectedOrder->second[componentIndex]
                            != component->GetSceneObjectId())
                    {
                        return false;
                    }
                    const SceneObjectId componentId =
                        component->GetSceneObjectId();
                    const auto projectedOwner =
                        m_State->m_ProjectedComponentOwners.find(componentId);
                    if (projectedOwner
                            == m_State->m_ProjectedComponentOwners.end()
                        || projectedOwner->second != actorId)
                    {
                        return false;
                    }

                    const SceneComponent* const sceneComponent =
                        dynamic_cast<const SceneComponent*>(component);
                    if (sceneComponent == nullptr)
                    {
                        if (m_State->m_ProjectedParents.contains(componentId)
                            || m_State->m_ProjectedChildren.contains(
                                componentId))
                        {
                            return false;
                        }
                        continue;
                    }

                    ++sceneComponentCount;
                    const auto projectedParent =
                        m_State->m_ProjectedParents.find(componentId);
                    const auto projectedChildren =
                        m_State->m_ProjectedChildren.find(componentId);
                    if (projectedParent == m_State->m_ProjectedParents.end()
                        || projectedChildren
                            == m_State->m_ProjectedChildren.end()
                        || projectedParent->second
                            != (sceneComponent->GetAttachParent() != nullptr
                                    ? sceneComponent->GetAttachParent()
                                          ->GetSceneObjectId()
                                    : SceneObjectId{})
                        || projectedChildren->second.size()
                            != sceneComponent->GetAttachChildCount())
                    {
                        return false;
                    }
                    for (std::size_t childIndex = 0;
                        childIndex < projectedChildren->second.size();
                        ++childIndex)
                    {
                        const SceneComponent* const child =
                            sceneComponent->GetAttachChild(childIndex);
                        if (child == nullptr
                            || projectedChildren->second[childIndex]
                                != child->GetSceneObjectId())
                        {
                            return false;
                        }
                    }
                }
            }
            return m_State->m_ProjectedParents.size()
                    == sceneComponentCount
                && m_State->m_ProjectedChildren.size()
                    == sceneComponentCount;
        };
        if (isSemanticallyUnchanged())
        {
            return fail(WorldMutationError::NoChanges);
        }

        try
        {
            for (const auto& [reservedId, reservedKind] :
                m_State->m_ReservationIntents)
            {
                const auto live =
                    world.m_SceneObjectRegistry.m_LiveEntries.find(reservedId);
                if (live == world.m_SceneObjectRegistry.m_LiveEntries.end()
                    || live->second.m_Kind != reservedKind
                    || !m_State->m_DeletedIds.contains(reservedId))
                {
                    return fail(WorldMutationError::InvalidArgument);
                }
            }

            std::set<SceneObjectId> actorIds(std::less<SceneObjectId>{});
            for (SceneObjectId actorId : m_State->m_ProjectedActorOrder)
            {
                if (!actorId.IsValid() || !actorIds.insert(actorId).second
                    || ResolveActor(actorId) == nullptr)
                {
                    return fail(WorldMutationError::InvalidAuthoredOrder);
                }
            }

            std::set<SceneObjectId> componentIds(
                std::less<SceneObjectId>{});
            for (SceneObjectId componentId :
                m_State->m_ProjectedComponentOrder)
            {
                if (!componentId.IsValid()
                    || !componentIds.insert(componentId).second
                    || ResolveComponent(componentId) == nullptr)
                {
                    return fail(WorldMutationError::InvalidAuthoredOrder);
                }
            }

            std::set<SceneObjectId> ownerOrderedComponents(
                std::less<SceneObjectId>{});
            for (SceneObjectId actorId : m_State->m_ProjectedActorOrder)
            {
                const auto ownerOrder =
                    m_State->m_ProjectedOwnerComponentOrders.find(actorId);
                if (ownerOrder
                    == m_State->m_ProjectedOwnerComponentOrders.end())
                {
                    return fail(WorldMutationError::InvalidAuthoredOrder);
                }

                std::vector<SceneObjectId> sceneComponents(
                    std::size_t{0});
                for (SceneObjectId componentId : ownerOrder->second)
                {
                    const ActorComponent* const component =
                        ResolveComponent(componentId);
                    const auto owner =
                        m_State->m_ProjectedComponentOwners.find(componentId);
                    if (component == nullptr
                        || owner
                            == m_State->m_ProjectedComponentOwners.end()
                        || owner->second != actorId
                        || !ownerOrderedComponents.insert(componentId).second)
                    {
                        return fail(WorldMutationError::InvalidAuthoredOrder);
                    }
                    if (dynamic_cast<const SceneComponent*>(component) != nullptr)
                    {
                        sceneComponents.push_back(componentId);
                    }
                }

                const auto rootEntry = m_State->m_ProjectedRoots.find(actorId);
                if (rootEntry == m_State->m_ProjectedRoots.end())
                {
                    return fail(WorldMutationError::InvalidRoot);
                }
                const SceneObjectId rootId = rootEntry->second;
                if (sceneComponents.empty())
                {
                    if (rootId.IsValid())
                    {
                        return fail(WorldMutationError::InvalidRoot);
                    }
                    continue;
                }
                if (!rootId.IsValid()
                    || std::find(
                           sceneComponents.begin(),
                           sceneComponents.end(),
                           rootId)
                        == sceneComponents.end())
                {
                    return fail(WorldMutationError::InvalidRoot);
                }

                for (SceneObjectId componentId : sceneComponents)
                {
                    const auto parent =
                        m_State->m_ProjectedParents.find(componentId);
                    const auto directChildren =
                        m_State->m_ProjectedChildren.find(componentId);
                    if (parent == m_State->m_ProjectedParents.end()
                        || directChildren
                            == m_State->m_ProjectedChildren.end())
                    {
                        return fail(WorldMutationError::InvalidHierarchy);
                    }
                    if (componentId == rootId && parent->second.IsValid())
                    {
                        return fail(WorldMutationError::InvalidHierarchy);
                    }
                    if (parent->second.IsValid())
                    {
                        const auto parentOwner =
                            m_State->m_ProjectedComponentOwners.find(
                                parent->second);
                        const auto parentChildren =
                            m_State->m_ProjectedChildren.find(parent->second);
                        if (parentOwner
                                == m_State->m_ProjectedComponentOwners.end()
                            || parentOwner->second != actorId
                            || parentChildren
                                == m_State->m_ProjectedChildren.end()
                            || ResolveComponent(parent->second) == nullptr
                            || std::count(
                                   parentChildren->second.begin(),
                                   parentChildren->second.end(),
                                   componentId)
                                != 1)
                        {
                            return fail(WorldMutationError::InvalidHierarchy);
                        }
                    }

                    std::set<SceneObjectId> uniqueChildren(
                        std::less<SceneObjectId>{});
                    for (SceneObjectId childId : directChildren->second)
                    {
                        const auto childOwner =
                            m_State->m_ProjectedComponentOwners.find(childId);
                        const auto childParent =
                            m_State->m_ProjectedParents.find(childId);
                        if (!uniqueChildren.insert(childId).second
                            || childOwner
                                == m_State->m_ProjectedComponentOwners.end()
                            || childOwner->second != actorId
                            || childParent == m_State->m_ProjectedParents.end()
                            || childParent->second != componentId
                            || ResolveComponent(childId) == nullptr)
                        {
                            return fail(WorldMutationError::InvalidHierarchy);
                        }
                    }

                    SceneObjectId ancestor = componentId;
                    std::size_t remaining = sceneComponents.size();
                    while (ancestor.IsValid() && remaining != 0)
                    {
                        const auto ancestorParent =
                            m_State->m_ProjectedParents.find(ancestor);
                        if (ancestorParent
                            == m_State->m_ProjectedParents.end())
                        {
                            return fail(WorldMutationError::InvalidHierarchy);
                        }
                        ancestor = ancestorParent->second;
                        if (ancestor == componentId)
                        {
                            return fail(WorldMutationError::InvalidHierarchy);
                        }
                        --remaining;
                    }
                    if (ancestor.IsValid())
                    {
                        return fail(WorldMutationError::InvalidHierarchy);
                    }
                }
            }

            if (ownerOrderedComponents != componentIds)
            {
                return fail(WorldMutationError::InvalidAuthoredOrder);
            }

            const auto findActorType = [this](
                                           SceneObjectId id,
                                           const Actor& actor)
                -> const Ant::Reflection::TypeInfo*
            {
                if (m_State->m_TypeRegistry == nullptr)
                {
                    return nullptr;
                }
                const auto provisional =
                    m_State->m_ProvisionalActors.find(id);
                return ReflectedSceneObjectTypeAccess::ResolveActor(
                    *m_State->m_TypeRegistry,
                    m_State->m_ActorTypeCatalog,
                    actor,
                    provisional != m_State->m_ProvisionalActors.end()
                        ? std::string_view(
                            provisional->second.m_ReflectedTypeName)
                        : std::string_view{});
            };
            const auto findComponentType = [this](
                                               SceneObjectId id,
                                               const ActorComponent& component)
                -> const Ant::Reflection::TypeInfo*
            {
                if (m_State->m_TypeRegistry == nullptr)
                {
                    return nullptr;
                }
                const auto provisional =
                    m_State->m_ProvisionalComponents.find(id);
                return ReflectedSceneObjectTypeAccess::ResolveComponent(
                    *m_State->m_TypeRegistry,
                    component,
                    provisional != m_State->m_ProvisionalComponents.end()
                        ? std::string_view(
                            provisional->second.m_ReflectedTypeName)
                        : std::string_view{});
            };
            const auto typeDerivesFrom = [this](
                                             const Ant::Reflection::TypeInfo* actual,
                                             const Ant::Reflection::TypeInfo* expected)
            {
                std::size_t remaining = m_State->m_TypeRegistry != nullptr
                    ? m_State->m_TypeRegistry->GetTypes().size() + 1
                    : 0;
                while (actual != nullptr && remaining != 0)
                {
                    if (actual == expected)
                    {
                        return true;
                    }
                    actual = actual->GetBaseType().has_value()
                        ? m_State->m_TypeRegistry->FindType(
                            *actual->GetBaseType())
                        : nullptr;
                    --remaining;
                }
                return false;
            };

            for (const Ant::UniquePtr<State::PropertyWrite>& writeOwner :
                 m_State->m_PropertyWrites)
            {
                const State::PropertyWrite* const write = writeOwner.Get();
                if (write == nullptr || !write->m_bActive)
                {
                    continue;
                }
                const Actor* const ownerActor = ResolveActor(write->m_TargetId);
                const ActorComponent* const ownerComponent =
                    ResolveComponent(write->m_TargetId);
                const void* const owner = ownerActor != nullptr
                    ? static_cast<const void*>(ownerActor)
                    : static_cast<const void*>(ownerComponent);
                const Ant::Reflection::TypeInfo* const ownerType =
                    ownerActor != nullptr
                    ? findActorType(write->m_TargetId, *ownerActor)
                    : ownerComponent != nullptr
                        ? findComponentType(write->m_TargetId, *ownerComponent)
                        : nullptr;
                const std::optional<Ant::Reflection::FrozenPropertyIdentity>
                    resolvedProperty =
                        m_State->m_TypeRegistry->ResolveFrozenPropertyIdentity(
                            write->m_Property.GetDeclaringTypeName(),
                            write->m_Property.GetCanonicalPropertyPath());
                const Ant::Reflection::TypeInfo* const declaringType =
                    m_State->m_TypeRegistry->FindType(
                        write->m_Property.GetDeclaringTypeName());
                const Ant::Reflection::PropertyInfo* const property =
                    declaringType != nullptr
                    ? declaringType->FindProperty(
                        write->m_Property.GetCanonicalPropertyPath())
                    : nullptr;
                if (owner == nullptr || ownerType == nullptr
                    || !resolvedProperty.has_value()
                    || !IsSameFrozenProperty(
                        *resolvedProperty,
                        write->m_Property)
                    || property == nullptr
                    || !typeDerivesFrom(ownerType, declaringType))
                {
                    return fail(
                        WorldMutationError::PropertyIdentityMismatch);
                }

                const Ant::Reflection::PropertyAccessResult finalValue =
                    property->GetValue(owner);
                if (!finalValue.m_bSuccess
                    || finalValue.m_Value.GetType()
                        != property->GetValueType()
                    || !finalValue.m_Value.IsSemanticallyEqual(
                        write->m_Value))
                {
                    return fail(
                        WorldMutationError::PropertyValidationFailed);
                }
                const Ant::Reflection::PropertyValidationResult validation =
                    property->ValidateValue(owner, finalValue.m_Value);
                if (!validation.m_bSuccess)
                {
                    return fail(
                        WorldMutationError::PropertyValidationFailed);
                }

                if (property->GetValueType()
                    != Ant::Reflection::PropertyValueType::SceneObjectReference)
                {
                    continue;
                }
                const auto& metadata =
                    property->GetSceneObjectReferenceMetadata();
                const SceneObjectId targetId =
                    write->m_Value.AsSceneObjectReference().m_Id;
                if (!metadata.has_value()
                    || (metadata->IsRequired() && !targetId.IsValid()))
                {
                    return fail(
                        WorldMutationError::PropertyValidationFailed);
                }
                if (!targetId.IsValid())
                {
                    continue;
                }

                const Ant::Reflection::TypeInfo* targetType = nullptr;
                if (metadata->GetKind()
                    == Ant::Reflection::SceneObjectReferenceKind::Actor)
                {
                    const Actor* const target = ResolveActor(targetId);
                    targetType = target != nullptr
                        ? findActorType(targetId, *target)
                        : nullptr;
                }
                else
                {
                    const ActorComponent* const target =
                        ResolveComponent(targetId);
                    targetType = target != nullptr
                        ? findComponentType(targetId, *target)
                        : nullptr;
                }
                const std::string& expectedTypeName =
                    metadata->GetExpectedReflectedTypeName();
                const Ant::Reflection::TypeInfo* const expectedType =
                    expectedTypeName.empty()
                    ? nullptr
                    : m_State->m_TypeRegistry->FindType(expectedTypeName);
                if (targetType == nullptr
                    || (!expectedTypeName.empty()
                        && (expectedType == nullptr
                            || !typeDerivesFrom(targetType, expectedType))))
                {
                    return fail(
                        WorldMutationError::PropertyValidationFailed);
                }
            }

            const auto hasReferenceDescriptor = [this](
                                                    const Ant::Reflection::TypeInfo* type)
            {
                while (type != nullptr)
                {
                    for (const Ant::Reflection::PropertyInfo& property :
                        type->GetProperties())
                    {
                        if (property.GetValueType()
                            == Ant::Reflection::PropertyValueType::SceneObjectReference)
                        {
                            return true;
                        }
                    }
                    type = type->GetBaseType().has_value()
                        && m_State->m_TypeRegistry != nullptr
                        ? m_State->m_TypeRegistry->FindType(
                            *type->GetBaseType())
                        : nullptr;
                }
                return false;
            };
            bool bReferenceSourceRequired = false;
            for (SceneObjectId actorId : m_State->m_ProjectedActorOrder)
            {
                const Actor* const actor = ResolveActor(actorId);
                if (actor != nullptr
                    && hasReferenceDescriptor(findActorType(actorId, *actor)))
                {
                    bReferenceSourceRequired = true;
                    break;
                }
            }
            if (!bReferenceSourceRequired)
            {
                for (SceneObjectId componentId :
                    m_State->m_ProjectedComponentOrder)
                {
                    const ActorComponent* const component =
                        ResolveComponent(componentId);
                    if (component != nullptr
                        && hasReferenceDescriptor(
                            findComponentType(componentId, *component)))
                    {
                        bReferenceSourceRequired = true;
                        break;
                    }
                }
            }

            std::vector<WorldMutationReferenceFact> referenceFacts(
                std::size_t{0});
            if (m_State->m_References == nullptr)
            {
                if (bReferenceSourceRequired)
                {
                    return fail(WorldMutationError::ReferenceSourceRequired);
                }
            }
            else
            {
                try
                {
                    WorldMutationProjectedReferenceView view(m_State.Get());
                    auto captured = m_State->m_References->Capture(view);
                    if (!captured.HasValue())
                    {
                        return fail(captured.GetError());
                    }
                    referenceFacts = std::move(captured.GetValue());
                }
                catch (const std::bad_alloc&)
                {
                    throw;
                }
                catch (...)
                {
                    return fail(WorldMutationError::ReferenceCaptureFailed);
                }
            }
            for (WorldMutationReferenceFact& fact : referenceFacts)
            {
                fact.m_bApplied = false;
            }

            const auto ownerIndex = [this](SceneObjectId ownerId)
                -> std::optional<std::size_t>
            {
                const auto actor = std::find(
                    m_State->m_ProjectedActorOrder.begin(),
                    m_State->m_ProjectedActorOrder.end(),
                    ownerId);
                if (actor != m_State->m_ProjectedActorOrder.end())
                {
                    return static_cast<std::size_t>(
                        actor - m_State->m_ProjectedActorOrder.begin());
                }
                const auto component = std::find(
                    m_State->m_ProjectedComponentOrder.begin(),
                    m_State->m_ProjectedComponentOrder.end(),
                    ownerId);
                if (component != m_State->m_ProjectedComponentOrder.end())
                {
                    return m_State->m_ProjectedActorOrder.size()
                        + static_cast<std::size_t>(
                            component
                            - m_State->m_ProjectedComponentOrder.begin());
                }
                return std::nullopt;
            };
            const auto unsignedStringLess = [](const std::string& lhs,
                                                const std::string& rhs)
            {
                return std::lexicographical_compare(
                    lhs.begin(),
                    lhs.end(),
                    rhs.begin(),
                    rhs.end(),
                    [](char left, char right)
                    {
                        return static_cast<unsigned char>(left)
                            < static_cast<unsigned char>(right);
                    });
            };
            std::sort(
                referenceFacts.begin(),
                referenceFacts.end(),
                [&](const WorldMutationReferenceFact& lhs,
                    const WorldMutationReferenceFact& rhs)
                {
                    const std::size_t lhsOwner =
                        ownerIndex(lhs.m_OwnerId).value_or(
                            std::numeric_limits<std::size_t>::max());
                    const std::size_t rhsOwner =
                        ownerIndex(rhs.m_OwnerId).value_or(
                            std::numeric_limits<std::size_t>::max());
                    if (lhsOwner != rhsOwner)
                    {
                        return lhsOwner < rhsOwner;
                    }
                    if (lhs.m_DeclaringTypeName
                        != rhs.m_DeclaringTypeName)
                    {
                        return unsignedStringLess(
                            lhs.m_DeclaringTypeName,
                            rhs.m_DeclaringTypeName);
                    }
                    return unsignedStringLess(
                        lhs.m_PropertyPath,
                        rhs.m_PropertyPath);
                });

            using ReferenceKey =
                std::tuple<SceneObjectId, std::string, std::string>;
            std::set<ReferenceKey> keys(std::less<ReferenceKey>{});
            for (const WorldMutationReferenceFact& fact : referenceFacts)
            {
                const Actor* const ownerActor = ResolveActor(fact.m_OwnerId);
                const ActorComponent* const ownerComponent =
                    ResolveComponent(fact.m_OwnerId);
                if ((!fact.m_OwnerId.IsValid())
                    || (ownerActor == nullptr && ownerComponent == nullptr)
                    || fact.m_DeclaringTypeName.empty()
                    || fact.m_PropertyPath.empty()
                    || !keys.emplace(
                            fact.m_OwnerId,
                            fact.m_DeclaringTypeName,
                            fact.m_PropertyPath).second)
                {
                    return fail(WorldMutationError::ReferenceCaptureFailed);
                }
            }
            const auto isTypeCompatible = [this](
                                              const Ant::Reflection::TypeInfo* actual,
                                              Ant::Reflection::TypeId expected)
            {
                if (!expected.IsValid())
                {
                    return true;
                }
                while (actual != nullptr)
                {
                    if (actual->GetId() == expected)
                    {
                        return true;
                    }
                    actual = actual->GetBaseType().has_value()
                        && m_State->m_TypeRegistry != nullptr
                        ? m_State->m_TypeRegistry->FindType(
                            *actual->GetBaseType())
                        : nullptr;
                }
                return false;
            };
            for (const WorldMutationReferenceFact& fact : referenceFacts)
            {
                bool bTargetSurvives = false;
                bool bTargetExistsAtBegin = false;
                bool bTargetTypeMatched = true;
                if (fact.m_TargetId.IsValid())
                {
                    if (fact.m_ExpectedTargetKind == SceneObjectKind::Actor)
                    {
                        const Actor* const finalTarget =
                            ResolveActor(fact.m_TargetId);
                        bTargetSurvives = finalTarget != nullptr;
                        const SceneObjectResolveResult beginTarget =
                            world.m_SceneObjectRegistry.ResolveActor(
                                fact.m_TargetId,
                                fact.m_ExpectedTargetType);
                        bTargetExistsAtBegin = beginTarget.IsResolved();
                        if (finalTarget != nullptr)
                        {
                            bTargetTypeMatched = isTypeCompatible(
                                findActorType(fact.m_TargetId, *finalTarget),
                                fact.m_ExpectedTargetType);
                        }
                    }
                    else
                    {
                        const ActorComponent* const finalTarget =
                            ResolveComponent(fact.m_TargetId);
                        bTargetSurvives = finalTarget != nullptr;
                        const SceneObjectResolveResult beginTarget =
                            world.m_SceneObjectRegistry.ResolveComponent(
                                fact.m_TargetId,
                                {},
                                fact.m_ExpectedTargetType);
                        bTargetExistsAtBegin = beginTarget.IsResolved();
                        if (finalTarget != nullptr)
                        {
                            bTargetTypeMatched = isTypeCompatible(
                                findComponentType(
                                    fact.m_TargetId,
                                    *finalTarget),
                                fact.m_ExpectedTargetType);
                        }
                    }
                    if ((!bTargetSurvives && !bTargetExistsAtBegin)
                        || !bTargetTypeMatched)
                    {
                        return fail(WorldMutationError::ReferenceCaptureFailed);
                    }
                }

                if (fact.m_Policy == WorldMutationReferencePolicy::Required
                    && (!fact.m_TargetId.IsValid() || !bTargetSurvives))
                {
                    return fail(WorldMutationError::RequiredExternalReference);
                }
                if (!fact.m_Access.IsValidFor(
                        fact.m_Policy,
                        !fact.m_TargetId.IsValid(),
                        bTargetSurvives))
                {
                    return fail(WorldMutationError::OptionalReferencePatchMissing);
                }
                ReferencePatchAuthorizationScope authorization(
                    *m_State,
                    fact,
                    PreparedSceneObjectReferenceOperation::ValidateExpected,
                    World::MutationBatchPhase::Preparing);
                if (!fact.m_Access.m_ValidateExpected(
                        fact.m_Access.m_Context,
                        fact.m_OwnerId,
                        fact.m_TargetId))
                {
                    return fail(WorldMutationError::ReferenceStateDiverged);
                }
            }
            m_State->m_ReferenceFacts = std::move(referenceFacts);

            publicationImage =
                Ant::MakeUnique<WorldMutationPublicationImage>(world);

            const auto advanceGeneration = [](std::uint32_t& generation) noexcept
            {
                ++generation;
                if (generation == 0)
                {
                    generation = 1;
                }
            };

            const auto validateActorAllocator = [this, &world]()
            {
                using Corruption =
                    WorldMutationBatchTestAccess::PrepareCorruption;
                const Level& level = world.m_PersistentLevel;
                const std::uint32_t nextFreshGeneration =
                    m_State->m_TestPrepareCorruption
                        == Corruption::ActorNextGenerationZero
                    ? 0
                    : level.m_NextFreshActorGeneration;
                if (level.m_ActorSlots.size()
                        > static_cast<std::size_t>(ActorHandle::InvalidIndex)
                    || nextFreshGeneration == 0)
                {
                    return false;
                }
                std::vector<bool> freeFlags(std::size_t{0});
                freeFlags.resize(level.m_ActorSlots.size(), false);
                const auto invalidFreeIndex = [&level, &freeFlags](
                                                  std::uint32_t index) noexcept
                {
                    return index >= level.m_ActorSlots.size()
                        || freeFlags[index]
                        || level.m_ActorSlots[index].m_Actor != nullptr;
                };
                if (m_State->m_TestPrepareCorruption
                        == Corruption::ActorFreeSlotIndex
                    && invalidFreeIndex(static_cast<std::uint32_t>(
                        level.m_ActorSlots.size())))
                {
                    return false;
                }
                for (std::uint32_t index : level.m_FreeActorSlots)
                {
                    if (invalidFreeIndex(index))
                    {
                        return false;
                    }
                    freeFlags[index] = true;
                }
                std::size_t occupied = 0;
                std::size_t vacant = 0;
                std::size_t slotIndex = 0;
                for (const Level::ActorSlot& slot : level.m_ActorSlots)
                {
                    const std::uint32_t generation =
                        m_State->m_TestPrepareCorruption
                                == Corruption::ActorSlotGenerationZero
                            && slotIndex == 0
                        ? 0
                        : slot.m_Generation;
                    if (generation == 0)
                    {
                        return false;
                    }
                    if (slot.m_Actor != nullptr)
                    {
                        ++occupied;
                    }
                    else
                    {
                        ++vacant;
                    }
                    ++slotIndex;
                }
                return occupied == level.m_ActorCount
                    && vacant == level.m_FreeActorSlots.size();
            };
            if (!validateActorAllocator())
            {
                return fail(WorldMutationError::StateDiverged);
            }

            Level& level = world.m_PersistentLevel;
            publicationImage->m_FinalActorSlots.resize(
                level.m_ActorSlots.size());
            for (std::size_t slotIndex = 0;
                slotIndex < level.m_ActorSlots.size();
                ++slotIndex)
            {
                publicationImage->m_FinalActorSlots[slotIndex].m_Generation =
                    level.m_ActorSlots[slotIndex].m_Generation;
            }
            publicationImage->m_FinalFreeActorSlots =
                level.m_FreeActorSlots;
            publicationImage->m_FinalActorCount = level.m_ActorCount;
            publicationImage->m_FinalNextFreshActorGeneration =
                level.m_NextFreshActorGeneration;

            std::map<SceneObjectId, ActorHandle> beginActorHandles(
                std::less<SceneObjectId>{});
            for (const auto& [id, entry] :
                world.m_SceneObjectRegistry.m_LiveEntries)
            {
                if (entry.m_Kind != SceneObjectKind::Actor)
                {
                    continue;
                }
                const Actor* const actor = level.ResolveActor(entry.m_ActorHandle);
                if (actor == nullptr || actor->GetSceneObjectId() != id
                    || !beginActorHandles.emplace(id, entry.m_ActorHandle).second)
                {
                    return fail(WorldMutationError::StateDiverged);
                }
            }

            for (std::uint32_t slotIndex = 0;
                slotIndex < level.m_ActorSlots.size();
                ++slotIndex)
            {
                const Level::ActorSlot& liveSlot = level.m_ActorSlots[slotIndex];
                if (liveSlot.m_Actor == nullptr
                    || !m_State->m_DeletedIds.contains(
                        liveSlot.m_Actor->GetSceneObjectId()))
                {
                    continue;
                }
                Level::ActorSlot& finalSlot =
                    publicationImage->m_FinalActorSlots[slotIndex];
                advanceGeneration(finalSlot.m_Generation);
                publicationImage->m_FinalFreeActorSlots.push_back(slotIndex);
                --publicationImage->m_FinalActorCount;
            }

            for (SceneObjectId actorId : m_State->m_ProjectedActorOrder)
            {
                if (m_State->m_ProvisionalActors.contains(actorId))
                {
                    continue;
                }
                const auto beginHandle = beginActorHandles.find(actorId);
                if (beginHandle == beginActorHandles.end()
                    || m_State->m_DeletedIds.contains(actorId))
                {
                    return fail(WorldMutationError::StateDiverged);
                }
                publicationImage->m_FinalActorHandles.emplace(
                    actorId,
                    beginHandle->second);
                publicationImage->m_RetainedActorMoves.push_back(
                    WorldMutationPublicationImage::RetainedActorMove{
                        .m_Id = actorId,
                        .m_SourceHandle = beginHandle->second,
                        .m_FinalHandle = beginHandle->second,
                    });
            }

            const auto allocateActorSlot = [&]()
                -> Ant::Result<ActorHandle, WorldMutationError>
            {
                std::uint32_t slotIndex = 0;
                if (!publicationImage->m_FinalFreeActorSlots.empty())
                {
                    slotIndex = publicationImage->m_FinalFreeActorSlots.back();
                    publicationImage->m_FinalFreeActorSlots.pop_back();
                }
                else
                {
                    const std::size_t slotCount =
                        m_State->m_TestPrepareCorruption
                            == WorldMutationBatchTestAccess::
                                PrepareCorruption::ActorSlotCapacity
                        ? static_cast<std::size_t>(ActorHandle::InvalidIndex)
                        : publicationImage->m_FinalActorSlots.size();
                    if (slotCount
                        >= static_cast<std::size_t>(ActorHandle::InvalidIndex))
                    {
                        return Ant::Result<ActorHandle, WorldMutationError>::Failure(
                            WorldMutationError::CapacityOverflow);
                    }
                    slotIndex = static_cast<std::uint32_t>(
                        publicationImage->m_FinalActorSlots.size());
                    publicationImage->m_FinalActorSlots.emplace_back();
                    publicationImage->m_FinalActorSlots.back().m_Generation =
                        publicationImage->m_FinalNextFreshActorGeneration;
                    advanceGeneration(
                        publicationImage->m_FinalNextFreshActorGeneration);
                }
                const std::uint32_t generation =
                    publicationImage->m_FinalActorSlots[slotIndex].m_Generation;
                if (generation == 0)
                {
                    return Ant::Result<ActorHandle, WorldMutationError>::Failure(
                        WorldMutationError::StateDiverged);
                }
                ++publicationImage->m_FinalActorCount;
                return Ant::Result<ActorHandle, WorldMutationError>::Success(
                    ActorHandle(slotIndex, generation));
            };

            for (const State::CreateRecord& create : m_State->m_CreateOrder)
            {
                if (create.m_Kind != SceneObjectKind::Actor
                    || !m_State->m_ProvisionalActors.contains(create.m_Id))
                {
                    continue;
                }
                auto allocated = allocateActorSlot();
                if (!allocated.HasValue())
                {
                    return fail(allocated.GetError());
                }
                if (!publicationImage->m_FinalActorHandles.emplace(
                        create.m_Id,
                        allocated.GetValue()).second)
                {
                    return fail(WorldMutationError::StateDiverged);
                }
            }

            publicationImage->m_ActorImages.reserve(
                m_State->m_ProjectedActorOrder.size());
            for (SceneObjectId actorId : m_State->m_ProjectedActorOrder)
            {
                const auto finalActorHandle =
                    publicationImage->m_FinalActorHandles.find(actorId);
                if (finalActorHandle
                    == publicationImage->m_FinalActorHandles.end())
                {
                    return fail(WorldMutationError::StateDiverged);
                }
                const auto provisionalActor =
                    m_State->m_ProvisionalActors.find(actorId);
                Actor* const actor = provisionalActor
                        != m_State->m_ProvisionalActors.end()
                    ? provisionalActor->second.m_Actor.Get()
                    : level.ResolveActor(beginActorHandles.find(actorId)->second);
                if (actor == nullptr)
                {
                    return fail(WorldMutationError::StateDiverged);
                }

                publicationImage->m_ActorImages.emplace_back();
                WorldMutationPublicationImage::ActorImage& actorImage =
                    publicationImage->m_ActorImages.back();
                actorImage.m_ActorId = actorId;
                actorImage.m_Actor = actor;
                actorImage.m_FinalHandle = finalActorHandle->second;
                actorImage.m_bProvisionalActor =
                    provisionalActor != m_State->m_ProvisionalActors.end();
                actorImage.m_SourceHandle = actorImage.m_bProvisionalActor
                    ? ActorHandle{}
                    : beginActorHandles.find(actorId)->second;
                actorImage.m_OldRoot = actor->m_RootComponent;

                if (!actorImage.m_bProvisionalActor)
                {
                    using Corruption =
                        WorldMutationBatchTestAccess::PrepareCorruption;
                    const std::uint32_t nextFreshGeneration =
                        m_State->m_TestPrepareCorruption
                            == Corruption::ComponentNextGenerationZero
                        ? 0
                        : actor->m_NextFreshComponentGeneration;
                    if (actor->m_ComponentSlots.size()
                            > static_cast<std::size_t>(
                                ComponentHandle::InvalidIndex)
                        || nextFreshGeneration == 0)
                    {
                        return fail(WorldMutationError::StateDiverged);
                    }
                    std::vector<bool> freeFlags(
                        actor->m_ComponentSlots.size(),
                        false);
                    const auto invalidFreeIndex = [&actor, &freeFlags](
                                                      std::uint32_t index)
                        noexcept
                    {
                        return index >= actor->m_ComponentSlots.size()
                            || freeFlags[index]
                            || actor->m_ComponentSlots[index].m_Component
                                != nullptr;
                    };
                    if (m_State->m_TestPrepareCorruption
                            == Corruption::ComponentFreeSlotIndex
                        && invalidFreeIndex(static_cast<std::uint32_t>(
                            actor->m_ComponentSlots.size())))
                    {
                        return fail(WorldMutationError::StateDiverged);
                    }
                    for (std::uint32_t index : actor->m_FreeComponentSlots)
                    {
                        if (invalidFreeIndex(index))
                        {
                            return fail(WorldMutationError::StateDiverged);
                        }
                        freeFlags[index] = true;
                    }
                    std::size_t occupied = 0;
                    std::size_t vacant = 0;
                    std::size_t componentSlotIndex = 0;
                    for (const Actor::ComponentSlot& slot :
                        actor->m_ComponentSlots)
                    {
                        const std::uint32_t generation =
                            m_State->m_TestPrepareCorruption
                                    == Corruption::ComponentSlotGenerationZero
                                && componentSlotIndex == 0
                            ? 0
                            : slot.m_Generation;
                        if (generation == 0)
                        {
                            return fail(WorldMutationError::StateDiverged);
                        }
                        if (slot.m_Component != nullptr)
                        {
                            ++occupied;
                        }
                        else
                        {
                            ++vacant;
                        }
                        ++componentSlotIndex;
                    }
                    if (occupied != actor->m_ComponentCount
                        || vacant != actor->m_FreeComponentSlots.size())
                    {
                        return fail(WorldMutationError::StateDiverged);
                    }
                    actorImage.m_FinalSlots.resize(
                        actor->m_ComponentSlots.size());
                    for (std::size_t slotIndex = 0;
                        slotIndex < actor->m_ComponentSlots.size();
                        ++slotIndex)
                    {
                        actorImage.m_FinalSlots[slotIndex].m_Generation =
                            actor->m_ComponentSlots[slotIndex].m_Generation;
                    }
                    actorImage.m_FinalFreeSlots = actor->m_FreeComponentSlots;
                    actorImage.m_FinalCount = actor->m_ComponentCount;
                    actorImage.m_FinalNextFreshGeneration =
                        actor->m_NextFreshComponentGeneration;

                    for (std::uint32_t slotIndex = 0;
                        slotIndex < actor->m_ComponentSlots.size();
                        ++slotIndex)
                    {
                        const Actor::ComponentSlot& liveSlot =
                            actor->m_ComponentSlots[slotIndex];
                        if (liveSlot.m_Component == nullptr
                            || !m_State->m_DeletedIds.contains(
                                liveSlot.m_Component->GetSceneObjectId()))
                        {
                            continue;
                        }
                        Actor::ComponentSlot& finalSlot =
                            actorImage.m_FinalSlots[slotIndex];
                        advanceGeneration(finalSlot.m_Generation);
                        actorImage.m_FinalFreeSlots.push_back(slotIndex);
                        --actorImage.m_FinalCount;
                    }
                }

                const auto allocateComponentSlot = [&]()
                    -> Ant::Result<ComponentHandle, WorldMutationError>
                {
                    std::uint32_t slotIndex = 0;
                    if (!actorImage.m_FinalFreeSlots.empty())
                    {
                        slotIndex = actorImage.m_FinalFreeSlots.back();
                        actorImage.m_FinalFreeSlots.pop_back();
                    }
                    else
                    {
                        const std::size_t slotCount =
                            m_State->m_TestPrepareCorruption
                                == WorldMutationBatchTestAccess::
                                    PrepareCorruption::ComponentSlotCapacity
                            ? static_cast<std::size_t>(
                                ComponentHandle::InvalidIndex)
                            : actorImage.m_FinalSlots.size();
                        if (slotCount
                            >= static_cast<std::size_t>(
                                ComponentHandle::InvalidIndex))
                        {
                            return Ant::Result<ComponentHandle,
                                WorldMutationError>::Failure(
                                    WorldMutationError::CapacityOverflow);
                        }
                        slotIndex = static_cast<std::uint32_t>(
                            actorImage.m_FinalSlots.size());
                        actorImage.m_FinalSlots.emplace_back();
                        actorImage.m_FinalSlots.back().m_Generation =
                            actorImage.m_FinalNextFreshGeneration;
                        advanceGeneration(
                            actorImage.m_FinalNextFreshGeneration);
                    }
                    const std::uint32_t generation =
                        actorImage.m_FinalSlots[slotIndex].m_Generation;
                    if (generation == 0)
                    {
                        return Ant::Result<ComponentHandle,
                            WorldMutationError>::Failure(
                                WorldMutationError::StateDiverged);
                    }
                    ++actorImage.m_FinalCount;
                    return Ant::Result<ComponentHandle,
                        WorldMutationError>::Success(
                            ComponentHandle(slotIndex, generation));
                };

                const auto ownerOrder =
                    m_State->m_ProjectedOwnerComponentOrders.find(actorId);
                if (ownerOrder
                    == m_State->m_ProjectedOwnerComponentOrders.end())
                {
                    return fail(WorldMutationError::StateDiverged);
                }

                for (SceneObjectId componentId : ownerOrder->second)
                {
                    if (m_State->m_ProvisionalComponents.contains(componentId))
                    {
                        continue;
                    }
                    const auto liveEntry =
                        world.m_SceneObjectRegistry.m_LiveEntries.find(
                            componentId);
                    if (liveEntry
                            == world.m_SceneObjectRegistry.m_LiveEntries.end()
                        || liveEntry->second.m_Kind
                            != SceneObjectKind::Component
                        || liveEntry->second.m_ActorHandle
                            != actorImage.m_SourceHandle
                        || m_State->m_DeletedIds.contains(componentId))
                    {
                        return fail(WorldMutationError::StateDiverged);
                    }
                    const ComponentHandle handle =
                        liveEntry->second.m_ComponentHandle;
                    publicationImage->m_FinalComponentHandles.emplace(
                        componentId,
                        handle);
                    publicationImage->m_FinalComponentOwners.emplace(
                        componentId,
                        actorImage.m_FinalHandle);
                    actorImage.m_RetainedMoves.push_back(
                        WorldMutationPublicationImage::RetainedComponentMove{
                            .m_Id = componentId,
                            .m_SourceHandle = handle,
                            .m_FinalHandle = handle,
                        });
                }

                for (const State::CreateRecord& create :
                    m_State->m_CreateOrder)
                {
                    if (create.m_Kind != SceneObjectKind::Component)
                    {
                        continue;
                    }
                    const auto provisional =
                        m_State->m_ProvisionalComponents.find(create.m_Id);
                    if (provisional
                            == m_State->m_ProvisionalComponents.end()
                        || provisional->second.m_OwnerId != actorId)
                    {
                        continue;
                    }
                    auto allocated = allocateComponentSlot();
                    if (!allocated.HasValue())
                    {
                        return fail(allocated.GetError());
                    }
                    if (!publicationImage->m_FinalComponentHandles.emplace(
                            create.m_Id,
                            allocated.GetValue()).second
                        || !publicationImage->m_FinalComponentOwners.emplace(
                            create.m_Id,
                            actorImage.m_FinalHandle).second)
                    {
                        return fail(WorldMutationError::StateDiverged);
                    }
                }

                actorImage.m_FinalAuthoredOrder.reserve(
                    ownerOrder->second.size());
                for (SceneObjectId componentId : ownerOrder->second)
                {
                    const auto finalHandle =
                        publicationImage->m_FinalComponentHandles.find(
                            componentId);
                    if (finalHandle
                        == publicationImage->m_FinalComponentHandles.end())
                    {
                        return fail(WorldMutationError::StateDiverged);
                    }
                    actorImage.m_FinalAuthoredOrder.push_back(
                        finalHandle->second);
                }

                const SceneObjectId rootId =
                    m_State->m_ProjectedRoots.find(actorId)->second;
                actorImage.m_FinalRoot = rootId.IsValid()
                    ? const_cast<SceneComponent*>(dynamic_cast<
                        const SceneComponent*>(ResolveComponent(rootId)))
                    : nullptr;
                if (rootId.IsValid() && actorImage.m_FinalRoot == nullptr)
                {
                    return fail(WorldMutationError::StateDiverged);
                }
            }

            publicationImage->m_FinalRegistry.m_ActorAuthoredOrder =
                m_State->m_ProjectedActorOrder;
            publicationImage->m_FinalRegistry.m_ComponentAuthoredOrder =
                m_State->m_ProjectedComponentOrder;
            for (SceneObjectId actorId : m_State->m_ProjectedActorOrder)
            {
                const auto handle =
                    publicationImage->m_FinalActorHandles.find(actorId);
                if (handle == publicationImage->m_FinalActorHandles.end()
                    || !publicationImage->m_FinalRegistry.m_LiveEntries.emplace(
                        actorId,
                        SceneObjectRegistry::Entry{
                            .m_Kind = SceneObjectKind::Actor,
                            .m_ActorHandle = handle->second,
                        }).second)
                {
                    return fail(WorldMutationError::StateDiverged);
                }
            }
            for (SceneObjectId componentId :
                m_State->m_ProjectedComponentOrder)
            {
                const auto handle =
                    publicationImage->m_FinalComponentHandles.find(componentId);
                const auto owner =
                    publicationImage->m_FinalComponentOwners.find(componentId);
                if (handle
                        == publicationImage->m_FinalComponentHandles.end()
                    || owner
                        == publicationImage->m_FinalComponentOwners.end()
                    || !publicationImage->m_FinalRegistry.m_LiveEntries.emplace(
                        componentId,
                        SceneObjectRegistry::Entry{
                            .m_Kind = SceneObjectKind::Component,
                            .m_ActorHandle = owner->second,
                            .m_ComponentHandle = handle->second,
                        }).second)
                {
                    return fail(WorldMutationError::StateDiverged);
                }
            }

            publicationImage->m_FinalRegistry.m_Reservations =
                world.m_SceneObjectRegistry.m_Reservations;
            for (const auto& [id, kind] : m_State->m_ReservationIntents)
            {
                publicationImage->m_FinalRegistry.m_Reservations[id] =
                    SceneObjectRegistry::Reservation{
                        .m_Kind = kind,
                        .m_bRestoreInFlight = false,
                    };
            }
            for (const auto& [id, claim] : m_State->m_Claims)
            {
                if (claim.m_ClaimKind
                        == WorldMutationIdClaimKind::ConsumeReservation
                    && (m_State->m_ProvisionalActors.contains(id)
                        || m_State->m_ProvisionalComponents.contains(id)))
                {
                    publicationImage->m_FinalRegistry.m_Reservations.erase(id);
                }
            }

            publicationImage->m_Topology.reserve(
                m_State->m_ProjectedParents.size());
            for (const auto& [componentId, parentId] :
                m_State->m_ProjectedParents)
            {
                SceneComponent* const component =
                    const_cast<SceneComponent*>(dynamic_cast<
                        const SceneComponent*>(ResolveComponent(componentId)));
                if (component == nullptr)
                {
                    return fail(WorldMutationError::StateDiverged);
                }
                publicationImage->m_Topology.emplace_back();
                WorldMutationPublicationImage::TopologyImage& topology =
                    publicationImage->m_Topology.back();
                topology.m_ComponentId = componentId;
                topology.m_Component = component;
                topology.m_OldParent = component->m_Parent;
                topology.m_FinalParent = parentId.IsValid()
                    ? const_cast<SceneComponent*>(dynamic_cast<
                        const SceneComponent*>(ResolveComponent(parentId)))
                    : nullptr;
                if (parentId.IsValid() && topology.m_FinalParent == nullptr)
                {
                    return fail(WorldMutationError::StateDiverged);
                }
                const auto children =
                    m_State->m_ProjectedChildren.find(componentId);
                if (children == m_State->m_ProjectedChildren.end())
                {
                    return fail(WorldMutationError::StateDiverged);
                }
                topology.m_FinalChildren.reserve(children->second.size());
                for (SceneObjectId childId : children->second)
                {
                    SceneComponent* const child =
                        const_cast<SceneComponent*>(dynamic_cast<
                            const SceneComponent*>(ResolveComponent(childId)));
                    if (child == nullptr)
                    {
                        return fail(WorldMutationError::StateDiverged);
                    }
                    topology.m_FinalChildren.push_back(child);
                }
            }

            publicationImage->m_Bindings.Reserve(m_State->m_CreateOrder.size());
            for (const State::CreateRecord& create : m_State->m_CreateOrder)
            {
                if (create.m_Kind == SceneObjectKind::Actor)
                {
                    if (!m_State->m_ProvisionalActors.contains(create.m_Id))
                    {
                        continue;
                    }
                    publicationImage->m_Bindings.Add(
                        WorldMutationObjectBinding{
                            .m_Id = create.m_Id,
                            .m_Kind = SceneObjectKind::Actor,
                            .m_ActorHandle = publicationImage
                                ->m_FinalActorHandles.find(create.m_Id)->second,
                        });
                    continue;
                }
                if (!m_State->m_ProvisionalComponents.contains(create.m_Id))
                {
                    continue;
                }
                publicationImage->m_Bindings.Add(
                    WorldMutationObjectBinding{
                        .m_Id = create.m_Id,
                        .m_Kind = SceneObjectKind::Component,
                        .m_ActorHandle = publicationImage
                            ->m_FinalComponentOwners.find(create.m_Id)->second,
                        .m_ComponentHandle = publicationImage
                            ->m_FinalComponentHandles.find(create.m_Id)->second,
                    });
            }
            publicationImage->m_ExternalHook = m_State->m_ExternalHook;
            publicationImage->m_bHasExternalHook =
                m_State->m_bHasExternalHook;

            const auto addLifecycleAction = [&] (
                SceneObjectId id,
                SceneObjectKind kind,
                SceneLifecycleStage action,
                Actor* actor,
                ActorComponent* component,
                bool bRetirement) -> WorldMutationError
            {
                WorldMutationPublicationImage::LifecycleAction record;
                record.m_Subject = WorldMutationDiagnosticSubject{
                    .m_Id = id,
                    .m_Kind = kind,
                };
                record.m_Action = action;
                record.m_Actor = actor;
                record.m_Component = component;
                record.m_bRetirement = bRetirement;
                if (actor != nullptr)
                {
                    record.m_bPreActorBegunPlay = actor->m_bHasBegunPlay;
                    record.m_bPreActorEndPlayPending =
                        actor->m_bEndPlayPending;
                }
                else
                {
                    record.m_bPreComponentRegistered =
                        component->m_bRegistered;
                    record.m_bPreComponentOwnerBegunPlay =
                        component->m_bOwnerBegunPlay;
                }

                IWorldMutationTransactionalLifecycle* transactional =
                    actor != nullptr
                    ? dynamic_cast<IWorldMutationTransactionalLifecycle*>(actor)
                    : dynamic_cast<IWorldMutationTransactionalLifecycle*>(
                        component);
                if (transactional != nullptr)
                {
                    try
                    {
                        auto compensation =
                            transactional->PrepareCompensator(action);
                        if (!compensation.HasValue())
                        {
                            return compensation.GetError()
                                    == WorldMutationError::AllocationFailed
                                ? WorldMutationError::AllocationFailed
                                : WorldMutationError::
                                    LifecycleCompensationPrepareFailed;
                        }
                        record.m_Compensator =
                            std::move(compensation.GetValue());
                        if (record.m_Compensator == nullptr)
                        {
                            return WorldMutationError::
                                LifecycleCompensationPrepareFailed;
                        }
                    }
                    catch (const std::bad_alloc&)
                    {
                        throw;
                    }
                    catch (...)
                    {
                        return WorldMutationError::
                            LifecycleCompensationPrepareFailed;
                    }
                }
                publicationImage->m_LifecycleActions.push_back(
                    std::move(record));
                return WorldMutationError::None;
            };
            const auto requireLifecycleAction = [&] (
                SceneObjectId id,
                SceneObjectKind kind,
                SceneLifecycleStage action,
                Actor* actor,
                ActorComponent* component,
                bool bRetirement) -> bool
            {
                const WorldMutationError error = addLifecycleAction(
                    id,
                    kind,
                    action,
                    actor,
                    component,
                    bRetirement);
                if (error == WorldMutationError::None)
                {
                    return true;
                }
                throw error;
            };

            for (SceneObjectId actorId :
                world.m_SceneObjectRegistry.m_ActorAuthoredOrder)
            {
                const auto entry =
                    world.m_SceneObjectRegistry.m_LiveEntries.find(actorId);
                if (entry == world.m_SceneObjectRegistry.m_LiveEntries.end()
                    || entry->second.m_Kind != SceneObjectKind::Actor)
                {
                    return fail(WorldMutationError::StateDiverged);
                }
                Actor* const actor = level.ResolveActor(
                    entry->second.m_ActorHandle);
                if (actor == nullptr)
                {
                    return fail(WorldMutationError::StateDiverged);
                }
                const bool bActorDeleted =
                    m_State->m_DeletedIds.contains(actorId);
                if (bActorDeleted
                    && (actor->m_bHasBegunPlay
                        || actor->m_bEndPlayPending))
                {
                    for (ComponentHandle handle :
                        actor->m_ComponentAuthoredOrder)
                    {
                        ActorComponent* const component =
                            actor->ResolveComponentInternal(handle);
                        if (component != nullptr
                            && component->m_bOwnerBegunPlay)
                        {
                            (void)requireLifecycleAction(
                                component->GetSceneObjectId(),
                                SceneObjectKind::Component,
                                SceneLifecycleStage::ComponentEndPlay,
                                nullptr,
                                component,
                                true);
                        }
                    }
                    (void)requireLifecycleAction(
                        actorId,
                        SceneObjectKind::Actor,
                        SceneLifecycleStage::ActorEndPlay,
                        actor,
                        nullptr,
                        true);
                }
                for (ComponentHandle handle : actor->m_ComponentAuthoredOrder)
                {
                    ActorComponent* const component =
                        actor->ResolveComponentInternal(handle);
                    if (component == nullptr)
                    {
                        continue;
                    }
                    const bool bComponentDeleted = bActorDeleted
                        || m_State->m_DeletedIds.contains(
                            component->GetSceneObjectId());
                    if (!bComponentDeleted)
                    {
                        continue;
                    }
                    if (!bActorDeleted && component->m_bOwnerBegunPlay)
                    {
                        (void)requireLifecycleAction(
                            component->GetSceneObjectId(),
                            SceneObjectKind::Component,
                            SceneLifecycleStage::ComponentEndPlay,
                            nullptr,
                            component,
                            true);
                    }
                    if (component->m_bRegistered)
                    {
                        (void)requireLifecycleAction(
                            component->GetSceneObjectId(),
                            SceneObjectKind::Component,
                            SceneLifecycleStage::ComponentUnregister,
                            nullptr,
                            component,
                            true);
                    }
                }
            }

            for (WorldMutationPublicationImage::ActorImage& actorImage :
                publicationImage->m_ActorImages)
            {
                const auto ownerOrder =
                    m_State->m_ProjectedOwnerComponentOrders.find(
                        actorImage.m_ActorId);
                if (ownerOrder
                    == m_State->m_ProjectedOwnerComponentOrders.end())
                {
                    return fail(WorldMutationError::StateDiverged);
                }
                for (SceneObjectId componentId : ownerOrder->second)
                {
                    if (!m_State->m_ProvisionalComponents.contains(componentId))
                    {
                        continue;
                    }
                    ActorComponent* const component =
                        const_cast<ActorComponent*>(ResolveComponent(componentId));
                    if (component == nullptr)
                    {
                        return fail(WorldMutationError::StateDiverged);
                    }
                    (void)requireLifecycleAction(
                        componentId,
                        SceneObjectKind::Component,
                        SceneLifecycleStage::ComponentRegister,
                        nullptr,
                        component,
                        false);
                }
            }

            for (WorldMutationPublicationImage::ActorImage& actorImage :
                publicationImage->m_ActorImages)
            {
                const auto ownerOrder =
                    m_State->m_ProjectedOwnerComponentOrders.find(
                        actorImage.m_ActorId);
                if (ownerOrder
                    == m_State->m_ProjectedOwnerComponentOrders.end())
                {
                    return fail(WorldMutationError::StateDiverged);
                }
                const bool bOwnerWillBegin = actorImage.m_bProvisionalActor
                    ? m_State->m_World->m_bHasBegunPlay
                    : actorImage.m_Actor->m_bHasBegunPlay;
                if (actorImage.m_bProvisionalActor && bOwnerWillBegin)
                {
                    (void)requireLifecycleAction(
                        actorImage.m_ActorId,
                        SceneObjectKind::Actor,
                        SceneLifecycleStage::ActorBeginPlay,
                        actorImage.m_Actor,
                        nullptr,
                        false);
                }
                if (bOwnerWillBegin)
                {
                    for (SceneObjectId componentId : ownerOrder->second)
                    {
                        if (!m_State->m_ProvisionalComponents.contains(
                                componentId))
                        {
                            continue;
                        }
                        ActorComponent* const component =
                            const_cast<ActorComponent*>(
                                ResolveComponent(componentId));
                        (void)requireLifecycleAction(
                            componentId,
                            SceneObjectKind::Component,
                            SceneLifecycleStage::ComponentBeginPlay,
                            nullptr,
                            component,
                            false);
                    }
                }
            }

            constexpr std::size_t maxSize =
                std::numeric_limits<std::size_t>::max();
            const std::size_t actionCount =
                m_State->m_TestPrepareCorruption
                    == WorldMutationBatchTestAccess::PrepareCorruption::
                        LifecycleActionCapacity
                ? maxSize
                : publicationImage->m_LifecycleActions.size();
            const std::size_t factCount =
                m_State->m_TestPrepareCorruption
                    == WorldMutationBatchTestAccess::PrepareCorruption::
                        DiagnosticCapacity
                ? maxSize
                : m_State->m_ReferenceFacts.size();
            if (actionCount > (maxSize - 5) / 3
                || factCount > (maxSize - (actionCount * 3 + 5)) / 2)
            {
                return fail(WorldMutationError::CapacityOverflow);
            }
            publicationImage->m_ReferenceDiagnostics.reserve(factCount);
            for (const WorldMutationReferenceFact& fact :
                m_State->m_ReferenceFacts)
            {
                const SceneObjectKind ownerKind =
                    ResolveActor(fact.m_OwnerId) != nullptr
                    ? SceneObjectKind::Actor
                    : SceneObjectKind::Component;
                publicationImage->m_ReferenceDiagnostics.emplace_back(
                    fact,
                    ownerKind);
            }
            const WorldMutationReferenceDiagnostic* const referenceSlot =
                publicationImage->m_ReferenceDiagnostics.empty()
                ? nullptr
                : &publicationImage->m_ReferenceDiagnostics.front()
                    .m_CommitEntry;
            publicationImage->m_Diagnostics.Reserve(
                actionCount * 3 + factCount * 2 + 5,
                referenceSlot);

            Ant::UniquePtr<PreparedWorldMutation::State> preparedState =
                Ant::MakeUnique<PreparedWorldMutation::State>();
            preparedState->m_World = &world;
            preparedState->m_Generation = m_State->m_Generation;
            preparedState->m_ExpectedRevision = m_State->m_ExpectedRevision;
            preparedState->m_PublicationImage = std::move(publicationImage);

            for (auto& [id, provisional] : m_State->m_ProvisionalActors)
            {
                const ActorHandle handle = preparedState->m_PublicationImage
                    ->m_FinalActorHandles.find(id)->second;
                preparedState->m_PublicationImage
                    ->m_FinalActorSlots[handle.m_Index].m_Actor =
                        std::move(provisional.m_Actor);
            }
            for (auto& [id, provisional] : m_State->m_ProvisionalComponents)
            {
                const ComponentHandle handle = preparedState->m_PublicationImage
                    ->m_FinalComponentHandles.find(id)->second;
                const auto actorImage = std::find_if(
                    preparedState->m_PublicationImage->m_ActorImages.begin(),
                    preparedState->m_PublicationImage->m_ActorImages.end(),
                    [&](const WorldMutationPublicationImage::ActorImage& image)
                    {
                        return image.m_ActorId == provisional.m_OwnerId;
                    });
                ANT_CHECKF(
                    actorImage
                        != preparedState->m_PublicationImage->m_ActorImages.end(),
                    "prepared mutation component owner image disappeared");
                actorImage->m_FinalSlots[handle.m_Index].m_Component =
                    std::move(provisional.m_Component);
            }
            m_State->m_Phase = State::Phase::Consumed;
            preparedState->m_BatchState = std::move(m_State);
            world.m_MutationBatchPhase = World::MutationBatchPhase::Prepared;
            return Ant::Result<PreparedWorldMutation, WorldMutationError>::Success(
                PreparedWorldMutation(std::move(preparedState)));
        }
        catch (const std::bad_alloc&)
        {
            return fail(WorldMutationError::AllocationFailed);
        }
        catch (WorldMutationError error)
        {
            return fail(error);
        }
        catch (...)
        {
            return fail(WorldMutationError::InvalidHierarchy);
        }
    }

    void WorldMutationBatch::Abort() noexcept
    {
        if (m_State == nullptr)
        {
            return;
        }
        World* const world = m_State->m_World;
        const std::uint64_t generation = m_State->m_Generation;
        m_State->m_Phase = State::Phase::Consumed;
        if (world != nullptr)
        {
            World::PublicOperationScope operationScope(*world);
            ++world->m_CandidateDiscardDepth;
            m_State.reset();
            --world->m_CandidateDiscardDepth;
            (void)world->TryReleaseMutationBatchGate(generation);
            return;
        }
        m_State.reset();
    }

    WorldMutationProjectedReferenceView::WorldMutationProjectedReferenceView(
        WorldMutationBatch::State* state) noexcept
        : m_State(state)
    {
    }

    std::span<const SceneObjectId>
    WorldMutationProjectedReferenceView::GetProjectedActorOrder() const noexcept
    {
        return m_State != nullptr
            ? std::span<const SceneObjectId>(m_State->m_ProjectedActorOrder)
            : std::span<const SceneObjectId>{};
    }

    std::span<const SceneObjectId>
    WorldMutationProjectedReferenceView::GetProjectedComponentOrder() const noexcept
    {
        return m_State != nullptr
            ? std::span<const SceneObjectId>(m_State->m_ProjectedComponentOrder)
            : std::span<const SceneObjectId>{};
    }

    const Actor* WorldMutationProjectedReferenceView::ResolveActor(
        SceneObjectId id) const noexcept
    {
        if (m_State == nullptr || m_State->m_World == nullptr)
        {
            return nullptr;
        }
        const auto provisional = m_State->m_ProvisionalActors.find(id);
        if (provisional != m_State->m_ProvisionalActors.end())
        {
            return provisional->second.m_Actor.Get();
        }
        if (m_State->m_DeletedIds.contains(id))
        {
            return nullptr;
        }
        const SceneObjectResolveResult resolved =
            m_State->m_World->GetSceneObjectRegistry().ResolveActor(id);
        return resolved.IsResolved() ? resolved.m_Actor : nullptr;
    }

    const ActorComponent* WorldMutationProjectedReferenceView::ResolveComponent(
        SceneObjectId id) const noexcept
    {
        if (m_State == nullptr || m_State->m_World == nullptr)
        {
            return nullptr;
        }
        const auto provisional = m_State->m_ProvisionalComponents.find(id);
        if (provisional != m_State->m_ProvisionalComponents.end())
        {
            return provisional->second.m_Component.Get();
        }
        if (m_State->m_DeletedIds.contains(id))
        {
            return nullptr;
        }
        const SceneObjectResolveResult resolved =
            m_State->m_World->GetSceneObjectRegistry().ResolveComponent(id);
        return resolved.IsResolved() ? resolved.m_Component : nullptr;
    }

    const Actor* WorldMutationProjectedReferenceView::ResolveBeginEntryActor(
        SceneObjectId id) const noexcept
    {
        if (m_State == nullptr || m_State->m_World == nullptr)
        {
            return nullptr;
        }
        const SceneObjectResolveResult resolved =
            m_State->m_World->GetSceneObjectRegistry().ResolveActor(id);
        return resolved.IsResolved() ? resolved.m_Actor : nullptr;
    }

    const ActorComponent*
    WorldMutationProjectedReferenceView::ResolveBeginEntryComponent(
        SceneObjectId id) const noexcept
    {
        if (m_State == nullptr || m_State->m_World == nullptr)
        {
            return nullptr;
        }
        const SceneObjectResolveResult resolved =
            m_State->m_World->GetSceneObjectRegistry().ResolveComponent(id);
        return resolved.IsResolved() ? resolved.m_Component : nullptr;
    }

    const Ant::Reflection::TypeRegistry*
    WorldMutationProjectedReferenceView::GetCapturedTypeRegistry() const noexcept
    {
        return m_State != nullptr ? m_State->m_TypeRegistry : nullptr;
    }

    const Ant::Reflection::TypeInfo*
    WorldMutationProjectedReferenceView::ResolveActorType(
        SceneObjectId id) const noexcept
    {
        if (m_State == nullptr || m_State->m_TypeRegistry == nullptr)
        {
            return nullptr;
        }
        const Actor* const actor = ResolveActor(id);
        if (actor == nullptr)
        {
            return nullptr;
        }
        std::string_view expectedName;
        const auto provisional = m_State->m_ProvisionalActors.find(id);
        if (provisional != m_State->m_ProvisionalActors.end())
        {
            expectedName = provisional->second.m_ReflectedTypeName;
        }
        return ReflectedSceneObjectTypeAccess::ResolveActor(
            *m_State->m_TypeRegistry,
            m_State->m_ActorTypeCatalog,
            *actor,
            expectedName);
    }

    const Ant::Reflection::TypeInfo*
    WorldMutationProjectedReferenceView::ResolveComponentType(
        SceneObjectId id) const noexcept
    {
        if (m_State == nullptr || m_State->m_TypeRegistry == nullptr)
        {
            return nullptr;
        }
        const ActorComponent* const component = ResolveComponent(id);
        if (component == nullptr)
        {
            return nullptr;
        }
        std::string_view expectedName;
        const auto provisional = m_State->m_ProvisionalComponents.find(id);
        if (provisional != m_State->m_ProvisionalComponents.end())
        {
            expectedName = provisional->second.m_ReflectedTypeName;
        }
        return ReflectedSceneObjectTypeAccess::ResolveComponent(
            *m_State->m_TypeRegistry,
            *component,
            expectedName);
    }

    void* WorldMutationProjectedReferenceView::ResolveMutableOwner(
        SceneObjectId id) const noexcept
    {
        if (m_State == nullptr || m_State->m_World == nullptr)
        {
            return nullptr;
        }
        const auto provisionalActor = m_State->m_ProvisionalActors.find(id);
        if (provisionalActor != m_State->m_ProvisionalActors.end())
        {
            return provisionalActor->second.m_Actor.Get();
        }
        const auto provisionalComponent =
            m_State->m_ProvisionalComponents.find(id);
        if (provisionalComponent != m_State->m_ProvisionalComponents.end())
        {
            return provisionalComponent->second.m_Component.Get();
        }
        if (m_State->m_DeletedIds.contains(id))
        {
            return nullptr;
        }
        const SceneObjectResolveResult actor =
            m_State->m_World->GetSceneObjectRegistry().ResolveActor(id);
        if (actor.IsResolved() && actor.m_Actor != nullptr)
        {
            return m_State->m_World->m_PersistentLevel.ResolveActor(
                actor.m_Actor->GetHandle());
        }
        const SceneObjectResolveResult component =
            m_State->m_World->GetSceneObjectRegistry().ResolveComponent(id);
        if (!component.IsResolved() || component.m_Component == nullptr
            || component.m_Component->GetOwner() == nullptr)
        {
            return nullptr;
        }
        Actor* const mutableOwner =
            m_State->m_World->m_PersistentLevel.ResolveActor(
                component.m_Component->GetOwner()->GetHandle());
        return mutableOwner != nullptr
            ? mutableOwner->ResolveComponentInternal(
                component.m_Component->GetHandle())
            : nullptr;
    }

    Ant::Result<
        Ant::Reflection::PreparedSceneObjectReferenceAccess,
        WorldMutationError>
    WorldMutationProjectedReferenceView::PrepareReflectedReferenceAccess(
        SceneObjectId ownerId,
        void* exactOwner,
        const Ant::Reflection::PropertyInfo& property,
        const Ant::Reflection::FrozenPropertyIdentity& identity,
        SceneObjectId expectedTarget,
        std::uint64_t& contextStamp) const
    {
        using Result = Ant::Result<
            Ant::Reflection::PreparedSceneObjectReferenceAccess,
            WorldMutationError>;
        contextStamp = 0;
        if (m_State == nullptr || exactOwner == nullptr
            || m_State->m_NextReferenceContextStamp
                == std::numeric_limits<std::uint64_t>::max())
        {
            return Result::Failure(
                m_State != nullptr && exactOwner != nullptr
                    ? WorldMutationError::CapacityOverflow
                    : WorldMutationError::ReferenceCaptureFailed);
        }
        const std::uint64_t nextStamp =
            m_State->m_NextReferenceContextStamp + 1;
        WorldMutationBatch::ReferenceAccessPreparationScope preparation(
            *m_State,
            ownerId,
            exactOwner,
            identity,
            expectedTarget,
            nextStamp);
        auto prepared = property.PrepareSceneObjectReferenceAccess(
            exactOwner,
            identity,
            expectedTarget);
        if (!prepared.HasValue() || !preparation.WasClaimed())
        {
            return Result::Failure(WorldMutationError::ReferenceCaptureFailed);
        }
        m_State->m_NextReferenceContextStamp = nextStamp;
        contextStamp = nextStamp;
        return Result::Success(std::move(prepared.GetValue()));
    }

    std::size_t
    WorldMutationProjectedReferenceView::GetReflectedBindingCheckpoint()
        const noexcept
    {
        return m_State != nullptr
            ? m_State->m_ReflectedReferenceBindings.size()
            : 0;
    }

    void WorldMutationProjectedReferenceView::RollbackReflectedBindings(
        std::size_t checkpoint) const noexcept
    {
        if (m_State != nullptr
            && checkpoint <= m_State->m_ReflectedReferenceBindings.size())
        {
            m_State->m_ReflectedReferenceBindings.resize(checkpoint);
        }
    }

    bool WorldMutationProjectedReferenceView::RegisterReflectedBinding(
        void* context,
        std::uint64_t contextStamp,
        SceneObjectId ownerId,
        void* ownerAddress,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        SceneObjectId expectedTarget) const
    {
        if (m_State == nullptr || context == nullptr || contextStamp == 0
            || ownerAddress == nullptr)
        {
            return false;
        }
        for (const auto& binding : m_State->m_ReflectedReferenceBindings)
        {
            if (binding != nullptr
                && (binding->m_Context == context
                    || binding->m_ContextStamp == contextStamp))
            {
                return false;
            }
        }
        auto binding = Ant::MakeUnique<
            WorldMutationBatch::State::ReflectedReferenceBinding>(
            context,
            contextStamp,
            ownerId,
            ownerAddress,
            property,
            expectedTarget);
        m_State->m_ReflectedReferenceBindings.push_back(std::move(binding));
        return true;
    }

    Ant::Result<WorldMutationBatch, WorldMutationError> World::BeginMutationBatch(
        const IWorldMutationReferenceSource* references) noexcept
    {
        if (m_bReplacementSourceInFlight || m_bContentsConsumed)
        {
            return Ant::Result<WorldMutationBatch, WorldMutationError>::Failure(
                WorldMutationError::WorldFrozenOrConsumed);
        }
        if (m_LifecycleMode != WorldLifecycleMode::Immediate)
        {
            return Ant::Result<WorldMutationBatch, WorldMutationError>::Failure(
                WorldMutationError::LifecycleNotImmediate);
        }
        if (m_LifecycleCallbackDepth != 0)
        {
            return Ant::Result<WorldMutationBatch, WorldMutationError>::Failure(
                WorldMutationError::LifecycleCallbackActive);
        }
        if (m_bProcessingPendingDestroy || m_bPendingDestroyFlushRequested)
        {
            return Ant::Result<WorldMutationBatch, WorldMutationError>::Failure(
                WorldMutationError::PendingDestroy);
        }
        if (m_bContentsReplacementInProgress || m_ActiveReplacementPermitId != 0
            || m_ReplacementPhase != ReplacementPhase::Idle
            || m_ActiveMutationBatchGeneration != 0
            || m_MutationBatchPhase != MutationBatchPhase::Idle
            || m_PublicOperationDepth != 0 || m_CandidateDiscardDepth != 0)
        {
            return Ant::Result<WorldMutationBatch, WorldMutationError>::Failure(
                WorldMutationError::WorldBusy);
        }

        PublicOperationScope operationScope(*this);
        try
        {
            std::uint64_t generation = m_NextMutationBatchGeneration;
            ++generation;
            if (generation == 0)
            {
                generation = 1;
            }
            Ant::UniquePtr<WorldMutationBatch::State> state =
                Ant::MakeUnique<WorldMutationBatch::State>(
                    this,
                    generation,
                    0,
                    m_MutationRevision,
                    references);
            state->m_TypeRegistry = m_TypeRegistry;
            state->m_ActorTypeCatalog = m_ActorTypeCatalog;
            state->m_ProjectedActorOrder =
                m_SceneObjectRegistry.m_ActorAuthoredOrder;
            state->m_ProjectedComponentOrder =
                m_SceneObjectRegistry.m_ComponentAuthoredOrder;

            for (SceneObjectId actorId : state->m_ProjectedActorOrder)
            {
                const auto entry = m_SceneObjectRegistry.m_LiveEntries.find(
                    actorId);
                if (entry == m_SceneObjectRegistry.m_LiveEntries.end()
                    || entry->second.m_Kind != SceneObjectKind::Actor)
                {
                    continue;
                }
                Actor* const actor = m_PersistentLevel.ResolveActor(
                    entry->second.m_ActorHandle);
                if (actor == nullptr)
                {
                    continue;
                }

                const auto [ownerOrderIt, ownerOrderInserted] =
                    state->m_ProjectedOwnerComponentOrders.try_emplace(
                        actorId,
                        std::size_t{0});
                (void)ownerOrderInserted;
                std::vector<SceneObjectId>& ownerOrder = ownerOrderIt->second;
                ownerOrder.reserve(actor->m_ComponentAuthoredOrder.size());
                for (ComponentHandle handle : actor->m_ComponentAuthoredOrder)
                {
                    ActorComponent* const component =
                        actor->ResolveComponentInternal(handle);
                    if (component == nullptr)
                    {
                        continue;
                    }
                    const SceneObjectId componentId =
                        component->GetSceneObjectId();
                    ownerOrder.push_back(componentId);
                    state->m_ProjectedComponentOwners.emplace(
                        componentId,
                        actorId);

                    SceneComponent* const sceneComponent =
                        dynamic_cast<SceneComponent*>(component);
                    if (sceneComponent == nullptr)
                    {
                        continue;
                    }
                    state->m_ProjectedParents.emplace(
                        componentId,
                        sceneComponent->GetAttachParent() != nullptr
                            ? sceneComponent->GetAttachParent()->GetSceneObjectId()
                            : SceneObjectId{});
                    const auto [childrenIt, childrenInserted] =
                        state->m_ProjectedChildren.try_emplace(
                            componentId,
                            std::size_t{0});
                    (void)childrenInserted;
                    std::vector<SceneObjectId>& children = childrenIt->second;
                    children.reserve(sceneComponent->GetAttachChildCount());
                    for (std::size_t childIndex = 0;
                        childIndex < sceneComponent->GetAttachChildCount();
                        ++childIndex)
                    {
                        const SceneComponent* const child =
                            sceneComponent->GetAttachChild(childIndex);
                        if (child != nullptr)
                        {
                            children.push_back(child->GetSceneObjectId());
                        }
                    }
                }
                state->m_ProjectedRoots.emplace(
                    actorId,
                    actor->m_RootComponent != nullptr
                        ? actor->m_RootComponent->GetSceneObjectId()
                        : SceneObjectId{});
            }
            const std::uint64_t externalAuthorizationIdentity =
                AcquireExternalPublicationAuthorizationIdentity();
            if (externalAuthorizationIdentity == 0)
            {
                return Ant::Result<
                    WorldMutationBatch,
                    WorldMutationError>::Failure(
                        WorldMutationError::CapacityOverflow);
            }
            state->m_ExternalAuthorizationIdentity =
                externalAuthorizationIdentity;
            m_NextMutationBatchGeneration = generation;
            m_ActiveMutationBatchGeneration = generation;
            m_ActiveMutationExternalAuthorizationIdentity =
                externalAuthorizationIdentity;
            m_MutationBatchPhase = MutationBatchPhase::Recording;
            return Ant::Result<WorldMutationBatch, WorldMutationError>::Success(
                WorldMutationBatch(std::move(state)));
        }
        catch (const std::bad_alloc&)
        {
            return Ant::Result<WorldMutationBatch, WorldMutationError>::Failure(
                WorldMutationError::AllocationFailed);
        }
        catch (...)
        {
            return Ant::Result<WorldMutationBatch, WorldMutationError>::Failure(
                WorldMutationError::AllocationFailed);
        }
    }

    WorldMutationCommitResult World::CommitPreparedMutation(
        PreparedWorldMutation&& prepared) noexcept
    {
        WorldMutationCommitResult result;
        if (prepared.m_State == nullptr)
        {
            return result;
        }
        if (prepared.m_State->m_World != this)
        {
            result.m_Status = WorldMutationCommitStatus::WrongWorld;
            prepared.Reset();
            return result;
        }

        PublicOperationScope operationScope(*this);
        PreparedWorldMutation::State* const inspected = prepared.m_State.Get();
        WorldMutationBatch::State* const batch = inspected->m_BatchState.Get();
        WorldMutationPublicationImage* const image =
            inspected->m_PublicationImage.Get();
        const std::uint64_t generation = inspected->m_Generation;
        const auto reject = [&](WorldMutationCommitStatus status) noexcept
        {
            result.m_Status = status;
            if (image != nullptr)
            {
                result.m_PublicationDiagnostics =
                    std::move(image->m_Diagnostics);
            }
            ++m_CandidateDiscardDepth;
            prepared.m_State.reset();
            --m_CandidateDiscardDepth;
            (void)TryReleaseMutationBatchGate(generation);
            return std::move(result);
        };

        if (generation == 0 || batch == nullptr || image == nullptr
            || inspected->m_ExpectedRevision != m_MutationRevision
            || batch->m_ExpectedRevision != m_MutationRevision
            || batch->m_World != this
            || batch->m_TypeRegistry != m_TypeRegistry
            || batch->m_ActorTypeCatalog != m_ActorTypeCatalog
            || m_ActiveMutationBatchGeneration != generation
            || m_ActiveMutationExternalAuthorizationIdentity
                != batch->m_ExternalAuthorizationIdentity
            || m_MutationBatchPhase != MutationBatchPhase::Prepared
            || m_bContentsReplacementInProgress
            || m_ActiveReplacementPermitId != 0
            || m_ReplacementPhase != ReplacementPhase::Idle
            || m_LifecycleMode != WorldLifecycleMode::Immediate
            || m_LifecycleCallbackDepth != 0
            || m_bProcessingPendingDestroy
            || m_bPendingDestroyFlushRequested)
        {
            return reject(WorldMutationCommitStatus::StateDiverged);
        }
        for (std::size_t factIndex = 0;
            factIndex < batch->m_ReferenceFacts.size();
            ++factIndex)
        {
            const WorldMutationReferenceFact& fact =
                batch->m_ReferenceFacts[factIndex];
            WorldMutationBatch::ReferencePatchAuthorizationScope authorization(
                *batch,
                fact,
                PreparedSceneObjectReferenceOperation::ValidateExpected,
                MutationBatchPhase::Prepared);
            if (!fact.m_Access.m_ValidateExpected(
                    fact.m_Access.m_Context,
                    fact.m_OwnerId,
                    fact.m_TargetId))
            {
                image->m_Diagnostics.Add(
                    image->m_ReferenceDiagnostics[factIndex].m_CommitEntry);
                return reject(WorldMutationCommitStatus::StateDiverged);
            }
        }
        if (image->m_bHasExternalHook
            && !image->m_ExternalHook.m_ValidateExpected(
                image->m_ExternalHook.m_Context))
        {
            image->m_Diagnostics.Add(WorldMutationGlobalDiagnostic{
                .m_Kind = WorldMutationGlobalDiagnosticKind::
                    ExternalExpectedStateDiverged,
            });
            return reject(WorldMutationCommitStatus::StateDiverged);
        }

        Ant::UniquePtr<PreparedWorldMutation::State> state =
            std::move(prepared.m_State);
        m_MutationBatchPhase = MutationBatchPhase::Committing;

        const auto findFinalActor = [&](ActorHandle handle) noexcept -> Actor*
        {
            if (!handle.IsValid()
                || handle.m_Index >= m_PersistentLevel.m_ActorSlots.size())
            {
                return nullptr;
            }
            Level::ActorSlot& slot =
                m_PersistentLevel.m_ActorSlots[handle.m_Index];
            return slot.m_Generation == handle.m_Generation
                ? slot.m_Actor.Get()
                : nullptr;
        };

        bool bForwardFailed = false;
        bool bMechanicalInstalled = false;
        const auto addLifecycleDiagnostic = [&] (
            const WorldMutationPublicationImage::LifecycleAction& action,
            WorldMutationLifecycleDiagnosticPhase phase,
            WorldMutationLifecycleDiagnosticOutcome outcome) noexcept
        {
            image->m_Diagnostics.Add(WorldMutationLifecycleDiagnostic{
                .m_Subject = action.m_Subject,
                .m_Action = action.m_Action,
                .m_Phase = phase,
                .m_Outcome = outcome,
            });
        };
        const auto runLifecycleAction = [&] (std::size_t actionIndex) noexcept
        {
            WorldMutationPublicationImage::LifecycleAction& action =
                image->m_LifecycleActions[actionIndex];
            if (action.m_Compensator != nullptr)
            {
                if (action.m_Compensator->ArmAtActionEntry()
                    != WorldMutationLifecycleArmOutcome::Armed)
                {
                    addLifecycleDiagnostic(
                        action,
                        WorldMutationLifecycleDiagnosticPhase::CompensatorArm,
                        WorldMutationLifecycleDiagnosticOutcome::
                            CompensatorArmFailed);
                    return false;
                }
                action.m_bArmed = true;
            }
            action.m_bEntered = true;
            try
            {
                WorldMutationPublicationImage::DispatchLifecycle(action);
                return true;
            }
            catch (...)
            {
                addLifecycleDiagnostic(
                    action,
                    WorldMutationLifecycleDiagnosticPhase::Forward,
                    WorldMutationLifecycleDiagnosticOutcome::ForwardThrew);
                return false;
            }
        };

        for (std::size_t actionIndex = 0;
            actionIndex < image->m_LifecycleActions.size();
            ++actionIndex)
        {
            if (!image->m_LifecycleActions[actionIndex].m_bRetirement)
            {
                continue;
            }
            if (!runLifecycleAction(actionIndex))
            {
                bForwardFailed = true;
                break;
            }
        }
        if (!bForwardFailed)
        {
            for (std::size_t factIndex = 0;
                factIndex < batch->m_ReferenceFacts.size();
                ++factIndex)
            {
                const WorldMutationReferenceFact& fact =
                    batch->m_ReferenceFacts[factIndex];
                WorldMutationBatch::ReferencePatchAuthorizationScope
                    authorization(
                        *batch,
                        fact,
                        PreparedSceneObjectReferenceOperation::
                            ValidateExpected,
                        MutationBatchPhase::Committing);
                if (!fact.m_Access.m_ValidateExpected(
                        fact.m_Access.m_Context,
                        fact.m_OwnerId,
                        fact.m_TargetId))
                {
                    bForwardFailed = true;
                    image->m_Diagnostics.Add(
                        image->m_ReferenceDiagnostics[factIndex]
                            .m_PostRetirement);
                    break;
                }
            }
        }
        if (!bForwardFailed && image->m_bHasExternalHook
            && !image->m_ExternalHook.m_ValidateExpected(
                image->m_ExternalHook.m_Context))
        {
            bForwardFailed = true;
            image->m_Diagnostics.Add(WorldMutationGlobalDiagnostic{
                .m_Kind = WorldMutationGlobalDiagnosticKind::
                    ExternalExpectedStateDiverged,
            });
        }

        if (!bForwardFailed)
        {
            for (WorldMutationPublicationImage::ActorImage& actorImage :
                image->m_ActorImages)
            {
                Actor* const actor = actorImage.m_Actor;
                for (const auto& move : actorImage.m_RetainedMoves)
                {
                    Actor::ComponentSlot& source =
                        actor->m_ComponentSlots[move.m_SourceHandle.m_Index];
                    Actor::ComponentSlot& destination =
                        actorImage.m_FinalSlots[move.m_FinalHandle.m_Index];
                    destination.m_Component = std::move(source.m_Component);
                }
                using std::swap;
                swap(actor->m_ComponentSlots, actorImage.m_FinalSlots);
                swap(actor->m_FreeComponentSlots,
                    actorImage.m_FinalFreeSlots);
                swap(actor->m_ComponentAuthoredOrder,
                    actorImage.m_FinalAuthoredOrder);
                swap(actor->m_ComponentCount, actorImage.m_FinalCount);
                swap(actor->m_NextFreshComponentGeneration,
                    actorImage.m_FinalNextFreshGeneration);
                actor->m_RootComponent = actorImage.m_FinalRoot;
                actorImage.m_bInstalled = true;
                for (std::uint32_t componentIndex = 0;
                    componentIndex < actor->m_ComponentSlots.size();
                    ++componentIndex)
                {
                    Actor::ComponentSlot& slot =
                        actor->m_ComponentSlots[componentIndex];
                    if (slot.m_Component != nullptr)
                    {
                        WorldMutationPublicationImage::BindComponent(
                            *slot.m_Component,
                            *actor,
                            ComponentHandle(
                                componentIndex,
                                slot.m_Generation));
                    }
                }
            }

            for (const auto& move : image->m_RetainedActorMoves)
            {
                Level::ActorSlot& source =
                    m_PersistentLevel.m_ActorSlots[
                        move.m_SourceHandle.m_Index];
                Level::ActorSlot& destination =
                    image->m_FinalActorSlots[move.m_FinalHandle.m_Index];
                destination.m_Actor = std::move(source.m_Actor);
            }
            using std::swap;
            swap(m_PersistentLevel.m_ActorSlots,
                image->m_FinalActorSlots);
            swap(m_PersistentLevel.m_FreeActorSlots,
                image->m_FinalFreeActorSlots);
            swap(m_PersistentLevel.m_ActorCount,
                image->m_FinalActorCount);
            swap(m_PersistentLevel.m_NextFreshActorGeneration,
                image->m_FinalNextFreshActorGeneration);
            image->m_bLevelInstalled = true;
            for (std::uint32_t actorIndex = 0;
                actorIndex < m_PersistentLevel.m_ActorSlots.size();
                ++actorIndex)
            {
                Level::ActorSlot& slot =
                    m_PersistentLevel.m_ActorSlots[actorIndex];
                if (slot.m_Actor != nullptr)
                {
                    slot.m_Actor->SetWorldAndHandle(
                        this,
                        ActorHandle(actorIndex, slot.m_Generation));
                    slot.m_Actor->m_bSceneObjectRegistered = true;
                }
            }

            m_SceneObjectRegistry.SwapContents(image->m_FinalRegistry);
            image->m_bRegistryInstalled = true;
            for (WorldMutationPublicationImage::TopologyImage& topology :
                image->m_Topology)
            {
                WorldMutationPublicationImage::InstallTopology(topology);
            }
            bMechanicalInstalled = true;

            for (WorldMutationReferenceFact& fact :
                batch->m_ReferenceFacts)
            {
                if (fact.m_Policy == WorldMutationReferencePolicy::Optional
                    && fact.m_TargetId.IsValid()
                    && !m_SceneObjectRegistry.m_LiveEntries.contains(
                        fact.m_TargetId))
                {
                    WorldMutationBatch::ReferencePatchAuthorizationScope
                        authorization(
                            *batch,
                            fact,
                            PreparedSceneObjectReferenceOperation::ApplyNull,
                            MutationBatchPhase::Committing);
                    fact.m_Access.m_ApplyNull(fact.m_Access.m_Context);
                    fact.m_bApplied = true;
                }
            }
            if (image->m_bHasExternalHook)
            {
                {
                    WorldMutationExternalPublicationAuthorizationScope
                        authorization(
                            *this,
                            generation,
                            batch->m_ExternalAuthorizationIdentity,
                            WorldMutationExternalPublicationOperation::
                                Publish);
                    image->m_ExternalHook.m_Publish(
                        image->m_ExternalHook.m_Context);
                }
                image->m_bExternalApplied = true;
            }

            for (std::size_t actionIndex = 0;
                actionIndex < image->m_LifecycleActions.size();
                ++actionIndex)
            {
                if (image->m_LifecycleActions[actionIndex].m_bRetirement)
                {
                    continue;
                }
                if (!runLifecycleAction(actionIndex))
                {
                    bForwardFailed = true;
                    break;
                }
            }
        }

        if (bForwardFailed)
        {
            bool bRecoveryRequired = false;
            const auto compensateAction = [&] (
                WorldMutationPublicationImage::LifecycleAction& action) noexcept
            {
                if (!action.m_bEntered)
                {
                    return;
                }
                if (action.m_Compensator != nullptr && action.m_bArmed)
                {
                    const WorldMutationLifecycleCompensationOutcome outcome =
                        action.m_Compensator->Compensate();
                    if (outcome
                        != WorldMutationLifecycleCompensationOutcome::Restored)
                    {
                        bRecoveryRequired = true;
                        addLifecycleDiagnostic(
                            action,
                            WorldMutationLifecycleDiagnosticPhase::
                                TransactionalCompensation,
                            WorldMutationLifecycleDiagnosticOutcome::
                                CompensatorFailed);
                        return;
                    }
                    if (!action.m_Compensator->ValidateRestored())
                    {
                        bRecoveryRequired = true;
                        addLifecycleDiagnostic(
                            action,
                            WorldMutationLifecycleDiagnosticPhase::
                                TransactionalCompensation,
                            WorldMutationLifecycleDiagnosticOutcome::
                                CompensatorValidationFailed);
                        return;
                    }
                    addLifecycleDiagnostic(
                        action,
                        WorldMutationLifecycleDiagnosticPhase::
                            TransactionalCompensation,
                        WorldMutationLifecycleDiagnosticOutcome::
                            CompensatorRestored);
                    return;
                }

                bRecoveryRequired = true;
                addLifecycleDiagnostic(
                    action,
                    WorldMutationLifecycleDiagnosticPhase::
                        TransactionalCompensation,
                    WorldMutationLifecycleDiagnosticOutcome::
                        CompensatorMissing);
                try
                {
                    WorldMutationPublicationImage::InvokeLegacyInverse(action);
                }
                catch (...)
                {
                    addLifecycleDiagnostic(
                        action,
                        WorldMutationLifecycleDiagnosticPhase::
                            LegacyBestEffortInverse,
                        WorldMutationLifecycleDiagnosticOutcome::
                            LegacyInverseThrew);
                }
            };

            if (bMechanicalInstalled)
            {
                for (auto action = image->m_LifecycleActions.rbegin();
                    action != image->m_LifecycleActions.rend();
                    ++action)
                {
                    if (!action->m_bRetirement)
                    {
                        compensateAction(*action);
                    }
                }
            }
            if (bMechanicalInstalled)
            {
                for (auto topology = image->m_Topology.rbegin();
                    topology != image->m_Topology.rend();
                    ++topology)
                {
                    if (!topology->m_bInstalled)
                    {
                        continue;
                    }
                    WorldMutationPublicationImage::RestoreTopology(*topology);
                }
                for (auto actorImage = image->m_ActorImages.rbegin();
                    actorImage != image->m_ActorImages.rend();
                    ++actorImage)
                {
                    if (!actorImage->m_bInstalled)
                    {
                        continue;
                    }
                    Actor* const actor = actorImage->m_Actor;
                    actor->m_RootComponent = actorImage->m_OldRoot;
                    for (const auto& move : actorImage->m_RetainedMoves)
                    {
                        Actor::ComponentSlot& source =
                            actor->m_ComponentSlots[
                                move.m_FinalHandle.m_Index];
                        Actor::ComponentSlot& destination =
                            actorImage->m_FinalSlots[
                                move.m_SourceHandle.m_Index];
                        destination.m_Component =
                            std::move(source.m_Component);
                    }
                    using std::swap;
                    swap(actor->m_ComponentSlots,
                        actorImage->m_FinalSlots);
                    swap(actor->m_FreeComponentSlots,
                        actorImage->m_FinalFreeSlots);
                    swap(actor->m_ComponentAuthoredOrder,
                        actorImage->m_FinalAuthoredOrder);
                    swap(actor->m_ComponentCount,
                        actorImage->m_FinalCount);
                    swap(actor->m_NextFreshComponentGeneration,
                        actorImage->m_FinalNextFreshGeneration);
                    for (Actor::ComponentSlot& stagedSlot :
                        actorImage->m_FinalSlots)
                    {
                        if (stagedSlot.m_Component != nullptr)
                        {
                            WorldMutationPublicationImage::
                                ResetComponentBinding(
                                    *stagedSlot.m_Component);
                        }
                    }
                    actorImage->m_bInstalled = false;
                }

                for (const auto& move : image->m_RetainedActorMoves)
                {
                    Level::ActorSlot& source =
                        m_PersistentLevel.m_ActorSlots[
                            move.m_FinalHandle.m_Index];
                    Level::ActorSlot& destination =
                        image->m_FinalActorSlots[
                            move.m_SourceHandle.m_Index];
                    destination.m_Actor = std::move(source.m_Actor);
                }
                for (Level::ActorSlot& stagedSlot :
                    m_PersistentLevel.m_ActorSlots)
                {
                    if (stagedSlot.m_Actor != nullptr)
                    {
                        stagedSlot.m_Actor->m_bSceneObjectRegistered = false;
                        stagedSlot.m_Actor->ResetWorldAndHandle();
                    }
                }
                using std::swap;
                swap(m_PersistentLevel.m_ActorSlots,
                    image->m_FinalActorSlots);
                swap(m_PersistentLevel.m_FreeActorSlots,
                    image->m_FinalFreeActorSlots);
                swap(m_PersistentLevel.m_ActorCount,
                    image->m_FinalActorCount);
                swap(m_PersistentLevel.m_NextFreshActorGeneration,
                    image->m_FinalNextFreshActorGeneration);
                image->m_bLevelInstalled = false;
                for (std::uint32_t actorIndex = 0;
                    actorIndex < m_PersistentLevel.m_ActorSlots.size();
                    ++actorIndex)
                {
                    Level::ActorSlot& slot =
                        m_PersistentLevel.m_ActorSlots[actorIndex];
                    if (slot.m_Actor != nullptr)
                    {
                        slot.m_Actor->SetWorldAndHandle(
                            this,
                            ActorHandle(actorIndex, slot.m_Generation));
                        slot.m_Actor->m_bSceneObjectRegistered = true;
                    }
                }
                if (image->m_bRegistryInstalled)
                {
                    m_SceneObjectRegistry.SwapContents(
                        image->m_FinalRegistry);
                    image->m_bRegistryInstalled = false;
                }
                for (auto fact = batch->m_ReferenceFacts.rbegin();
                    fact != batch->m_ReferenceFacts.rend();
                    ++fact)
                {
                    if (fact->m_bApplied)
                    {
                        WorldMutationBatch::ReferencePatchAuthorizationScope
                            authorization(
                                *batch,
                                *fact,
                                PreparedSceneObjectReferenceOperation::
                                    RestoreExpected,
                                MutationBatchPhase::Committing);
                        fact->m_Access.m_RestoreExpected(
                            fact->m_Access.m_Context);
                        fact->m_bApplied = false;
                    }
                }
                image->m_Diagnostics.Add(WorldMutationGlobalDiagnostic{
                    .m_Kind = WorldMutationGlobalDiagnosticKind::
                        MechanicalRestoreCompleted,
                });
                if (image->m_bExternalApplied)
                {
                    WorldMutationExternalRollbackOutcome outcome =
                        WorldMutationExternalRollbackOutcome::Failed;
                    {
                        WorldMutationExternalPublicationAuthorizationScope
                            authorization(
                                *this,
                                generation,
                                batch->m_ExternalAuthorizationIdentity,
                                WorldMutationExternalPublicationOperation::
                                    Rollback);
                        outcome = image->m_ExternalHook.m_Rollback(
                            image->m_ExternalHook.m_Context);
                    }
                    if (outcome
                        == WorldMutationExternalRollbackOutcome::Restored)
                    {
                        image->m_Diagnostics.Add(
                            WorldMutationGlobalDiagnostic{
                                .m_Kind = WorldMutationGlobalDiagnosticKind::
                                    ExternalRollbackCompleted,
                            });
                    }
                    else
                    {
                        bRecoveryRequired = true;
                        image->m_Diagnostics.Add(
                            WorldMutationGlobalDiagnostic{
                                .m_Kind = WorldMutationGlobalDiagnosticKind::
                                    ExternalRollbackFailed,
                            });
                    }
                    image->m_bExternalApplied = false;
                }
            }

            for (auto action = image->m_LifecycleActions.rbegin();
                action != image->m_LifecycleActions.rend();
                ++action)
            {
                if (action->m_bRetirement)
                {
                    compensateAction(*action);
                }
            }
            for (WorldMutationPublicationImage::LifecycleAction& action :
                image->m_LifecycleActions)
            {
                WorldMutationPublicationImage::RestoreLifecycleFlags(action);
                action.m_Compensator.Reset();
            }
            result.m_PublicationDiagnostics =
                std::move(image->m_Diagnostics);
            ++m_CandidateDiscardDepth;
            state.reset();
            --m_CandidateDiscardDepth;
            result.m_PublicationDiagnostics.Add(
                WorldMutationGlobalDiagnostic{
                    .m_Kind = WorldMutationGlobalDiagnosticKind::
                        CandidateCleanupCompleted,
                });
            if (bRecoveryRequired)
            {
                RecordSceneChange();
                ++m_MutationRevision;
                if (m_MutationRevision == 0)
                {
                    m_MutationRevision = 1;
                }
                result.m_ResultMutationRevision = m_MutationRevision;
                result.m_Status = WorldMutationCommitStatus::RecoveryRequired;
            }
            else
            {
                result.m_Status = WorldMutationCommitStatus::
                    PublicationFailedRolledBack;
            }
            (void)TryReleaseMutationBatchGate(generation);
            return result;
        }

        result.m_Bindings = std::move(image->m_Bindings);
        result.m_PublicationDiagnostics = std::move(image->m_Diagnostics);

        for (WorldMutationPublicationImage::LifecycleAction& action :
            image->m_LifecycleActions)
        {
            action.m_Compensator.Reset();
        }

        for (WorldMutationPublicationImage::ActorImage& actorImage :
            image->m_ActorImages)
        {
            for (Actor::ComponentSlot& retiredSlot :
                actorImage.m_FinalSlots)
            {
                if (retiredSlot.m_Component != nullptr)
                {
                    WorldMutationPublicationImage::ResetComponentBinding(
                        *retiredSlot.m_Component);
                }
            }
        }
        for (Level::ActorSlot& retiredSlot : image->m_FinalActorSlots)
        {
            if (retiredSlot.m_Actor != nullptr)
            {
                retiredSlot.m_Actor->m_bSceneObjectRegistered = false;
                retiredSlot.m_Actor->ResetWorldAndHandle();
            }
        }
        ++m_CandidateDiscardDepth;
        state.reset();
        --m_CandidateDiscardDepth;

        RecordSceneChange();
        ++m_MutationRevision;
        if (m_MutationRevision == 0)
        {
            m_MutationRevision = 1;
        }
        result.m_Status = WorldMutationCommitStatus::Published;
        result.m_bPublished = true;
        result.m_ResultMutationRevision = m_MutationRevision;
        for (const WorldMutationObjectBinding& binding :
            result.m_Bindings.GetBindings())
        {
            if (binding.m_Kind == SceneObjectKind::Actor)
            {
                Actor* const actor = findFinalActor(binding.m_ActorHandle);
                if (actor != nullptr)
                {
                    actor->m_bMutationBatchStructuralSeal = false;
                    actor->m_MutationBatchGeneration = 0;
                    actor->m_MutationBatchCandidateAssociation = 0;
                }
                continue;
            }
            Actor* const owner = findFinalActor(binding.m_ActorHandle);
            ActorComponent* const component = owner != nullptr
                ? owner->ResolveComponentInternal(binding.m_ComponentHandle)
                : nullptr;
            if (component != nullptr)
            {
                WorldMutationPublicationImage::ClearCandidateSeal(*component);
            }
        }
        (void)TryReleaseMutationBatchGate(generation);
        return result;
    }

    bool World::TryReleaseMutationBatchGate(
        std::uint64_t expectedGeneration) noexcept
    {
        if (expectedGeneration == 0
            || m_ActiveMutationBatchGeneration != expectedGeneration)
        {
            return false;
        }
        m_ActiveMutationBatchGeneration = 0;
        m_ActiveMutationExternalAuthorizationIdentity = 0;
        m_MutationBatchPhase = MutationBatchPhase::Idle;
        return true;
    }
}
