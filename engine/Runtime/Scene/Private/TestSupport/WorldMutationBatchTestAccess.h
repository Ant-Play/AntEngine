#pragma once

#include "World.h"
#include "WorldMutationBatch.h"
#include "WorldMutationExternalPublicationAuthorization.h"
#include "PreparedPropertyWrite.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <span>
#include <string>
#include <vector>

namespace Ant::Scene
{
    class ReflectedWorldMutationReferenceContextOwner;

    class WorldMutationBatchTestAccess final
    {
    public:
        using StageEntryCallback = void (*)(void*) noexcept;
        using PreparedPropertyClaimCallback = void (*)(void*) noexcept;
        using ReflectedCaptureReturnCallback = void (*)(void*) noexcept;
        using DestroyPreparedActorForStorageReuseFn =
            void (*)(void*) noexcept;

        using ExternalPublicationOperation =
            WorldMutationExternalPublicationOperation;
        using ExternalPublicationAuthorizationToken =
            WorldMutationExternalPublicationAuthorizationToken;

        enum class PrepareCorruption : std::uint8_t
        {
            None,
            ActorFreeSlotIndex,
            ActorSlotGenerationZero,
            ActorNextGenerationZero,
            ActorSlotCapacity,
            ComponentFreeSlotIndex,
            ComponentSlotGenerationZero,
            ComponentNextGenerationZero,
            ComponentSlotCapacity,
            LifecycleActionCapacity,
            DiagnosticCapacity,
        };

        struct RecordingClaimFingerprint final
        {
            SceneObjectId m_Id;
            SceneObjectKind m_Kind = SceneObjectKind::Actor;
            WorldMutationIdClaimKind m_ClaimKind =
                WorldMutationIdClaimKind::Generated;

            bool operator==(
                const RecordingClaimFingerprint&) const = default;
        };

        struct RecordingPropertyValueFingerprint final
        {
            std::string m_DeclaringTypeName;
            std::string m_CanonicalPropertyPath;
            Ant::Reflection::PropertyValueType m_ValueType =
                Ant::Reflection::PropertyValueType::Unsupported;
            Ant::Reflection::PropertyTransactionPolicy m_TransactionPolicy =
                Ant::Reflection::PropertyTransactionPolicy::
                    NotTransactional;
            Ant::Reflection::SchemaFingerprint m_DeclaringTypeFingerprint;
            bool m_bSuccess = false;
            Ant::Reflection::PropertyValue m_Value;
            std::string m_Message;

            bool operator==(
                const RecordingPropertyValueFingerprint& other) const
                noexcept
            {
                return m_DeclaringTypeName == other.m_DeclaringTypeName
                    && m_CanonicalPropertyPath
                        == other.m_CanonicalPropertyPath
                    && m_ValueType == other.m_ValueType
                    && m_TransactionPolicy == other.m_TransactionPolicy
                    && m_DeclaringTypeFingerprint
                        == other.m_DeclaringTypeFingerprint
                    && m_bSuccess == other.m_bSuccess
                    && m_Message == other.m_Message
                    && (!m_bSuccess
                        || m_Value.IsSemanticallyEqual(other.m_Value));
            }
        };

        struct RecordingActorCandidateFingerprint final
        {
            SceneObjectId m_Id;
            const Actor* m_Actor = nullptr;
            std::string m_ReflectedTypeName;
            std::string m_DebugLabel;
            std::uint64_t m_Generation = 0;
            std::uint64_t m_CandidateAssociation = 0;
            std::size_t m_AuthoredWriteDepth = 0;
            bool m_bStructuralSeal = false;
            std::vector<RecordingPropertyValueFingerprint>
                m_AuthoredProperties;

            bool operator==(
                const RecordingActorCandidateFingerprint&) const = default;
        };

        struct RecordingComponentCandidateFingerprint final
        {
            SceneObjectId m_Id;
            const ActorComponent* m_Component = nullptr;
            SceneObjectId m_OwnerId;
            std::string m_ReflectedTypeName;
            bool m_bActive = false;
            std::uint64_t m_Generation = 0;
            std::uint64_t m_CandidateAssociation = 0;
            std::size_t m_AuthoredWriteDepth = 0;
            std::uint64_t m_TransformRevision = 0;
            std::uint64_t m_StaticMeshRevision = 0;
            std::uint64_t m_MaterialRevision = 0;
            std::uint64_t m_LightRevision = 0;
            bool m_bStructuralSeal = false;
            std::vector<RecordingPropertyValueFingerprint>
                m_AuthoredProperties;

            bool operator==(
                const RecordingComponentCandidateFingerprint&) const =
                default;
        };

        struct RecordingCreateFingerprint final
        {
            SceneObjectId m_Id;
            SceneObjectKind m_Kind = SceneObjectKind::Actor;

            bool operator==(
                const RecordingCreateFingerprint&) const = default;
        };

        struct RecordingPropertyWriteFingerprint final
        {
            SceneObjectId m_TargetId;
            RecordingPropertyValueFingerprint m_Property;
            Ant::Reflection::PropertyValue m_Baseline;
            Ant::Reflection::PropertyValue m_Value;
            bool m_bActive = false;

            bool operator==(
                const RecordingPropertyWriteFingerprint& other) const
                noexcept
            {
                return m_TargetId == other.m_TargetId
                    && m_Property == other.m_Property
                    && m_Baseline.IsSemanticallyEqual(other.m_Baseline)
                    && m_Value.IsSemanticallyEqual(other.m_Value)
                    && m_bActive == other.m_bActive;
            }
        };

        struct RecordingExternalHookFingerprint final
        {
            void* m_Context = nullptr;
            WorldMutationExternalPublicationHook::ValidateFn
                m_ValidateExpected = nullptr;
            WorldMutationExternalPublicationHook::PublishFn m_Publish = nullptr;
            WorldMutationExternalPublicationHook::RollbackFn m_Rollback =
                nullptr;

            bool operator==(
                const RecordingExternalHookFingerprint&) const = default;
        };

        struct PreparedReferenceFactFingerprint final
        {
            SceneObjectId m_OwnerId;
            std::string m_DeclaringTypeName;
            std::string m_PropertyPath;
            SceneObjectId m_TargetId;
            SceneObjectKind m_ExpectedTargetKind = SceneObjectKind::Actor;
            Ant::Reflection::TypeId m_ExpectedTargetType;
            WorldMutationReferencePolicy m_Policy =
                WorldMutationReferencePolicy::Optional;
            const void* m_Context = nullptr;
            bool m_bHasValidator = false;
            bool m_bHasPatch = false;

            bool operator==(
                const PreparedReferenceFactFingerprint&) const = default;
        };

        enum class PreparedReferenceActionOperation : std::uint8_t
        {
            ValidateExpected,
            ApplyNull,
            RestoreExpected,
        };

        struct PreparedReferenceAction final
        {
            const World* m_World = nullptr;
            std::uint64_t m_Generation = 0;
            std::uint64_t m_AuthorizationIdentity = 0;
            SceneObjectId m_OwnerId;
            void* m_OwnerAddress = nullptr;
            std::string m_DeclaringTypeName;
            std::string m_PropertyPath;
            SceneObjectId m_TargetId;
            void* m_Context = nullptr;
            std::uint64_t m_ContextStamp = 0;
            WorldMutationReferencePatch::ValidateFn m_ValidateExpected =
                nullptr;
            WorldMutationReferencePatch::ApplyFn m_ApplyNull = nullptr;
            WorldMutationReferencePatch::ApplyFn m_RestoreExpected = nullptr;
        };

        struct RecordingSnapshot final
        {
            const World* m_World = nullptr;
            std::uint64_t m_Generation = 0;
            std::uint64_t m_ExternalAuthorizationIdentity = 0;
            std::uint64_t m_ExpectedRevision = 0;
            const Ant::Reflection::TypeRegistry* m_TypeRegistry = nullptr;
            const ActorTypeCatalog* m_ActorTypeCatalog = nullptr;
            const IWorldMutationReferenceSource* m_References = nullptr;
            std::vector<RecordingClaimFingerprint> m_Claims;
            std::vector<RecordingActorCandidateFingerprint>
                m_ActorCandidates;
            std::vector<RecordingComponentCandidateFingerprint>
                m_ComponentCandidates;
            std::set<SceneObjectId> m_DeletedIds;
            std::map<SceneObjectId, SceneObjectKind> m_ReservationIntents;
            std::vector<SceneObjectId> m_ProjectedActorOrder;
            std::vector<SceneObjectId> m_ProjectedComponentOrder;
            std::map<SceneObjectId, std::vector<SceneObjectId>>
                m_ProjectedOwnerComponentOrders;
            std::map<SceneObjectId, SceneObjectId>
                m_ProjectedComponentOwners;
            std::map<SceneObjectId, SceneObjectId> m_ProjectedRoots;
            std::map<SceneObjectId, SceneObjectId> m_ProjectedParents;
            std::map<SceneObjectId, std::vector<SceneObjectId>>
                m_ProjectedChildren;
            std::vector<RecordingCreateFingerprint> m_CreateOrder;
            std::vector<RecordingPropertyWriteFingerprint> m_PropertyWrites;
            RecordingExternalHookFingerprint m_ExternalHook;
            bool m_bHasExternalHook = false;
            std::uint8_t m_StatePhase = 0;
            std::uint64_t m_WorldActiveGeneration = 0;
            std::uint64_t m_WorldActiveAuthorizationIdentity = 0;
            std::uint64_t m_WorldNextGeneration = 0;
            std::uint64_t m_NextCandidateAssociation = 0;
            std::uint8_t m_WorldPhase = 0;
            std::size_t m_WorldPublicOperationDepth = 0;
            std::size_t m_WorldCandidateDiscardDepth = 0;

            bool operator==(const RecordingSnapshot&) const = default;
        };

        struct CapturedServices final
        {
            World* m_World = nullptr;
            const Ant::Reflection::TypeRegistry* m_TypeRegistry = nullptr;
            const ActorTypeCatalog* m_ActorTypeCatalog = nullptr;
            bool m_bApplied = false;
        };

        [[nodiscard]] static std::uint64_t GetNextGeneration(
            const World& world) noexcept
        {
            return world.m_NextMutationBatchGeneration;
        }

        [[nodiscard]] static std::uint64_t GetActiveGeneration(
            const World& world) noexcept
        {
            return world.m_ActiveMutationBatchGeneration;
        }

        [[nodiscard]] static std::uint64_t
        GetActiveExternalAuthorizationIdentity(
            const World& world) noexcept
        {
            return world.m_ActiveMutationExternalAuthorizationIdentity;
        }

        [[nodiscard]] static std::uint8_t GetPhase(const World& world) noexcept
        {
            return static_cast<std::uint8_t>(world.m_MutationBatchPhase);
        }

        static void SetNextGeneration(
            World& world,
            std::uint64_t generation) noexcept
        {
            world.m_NextMutationBatchGeneration = generation;
        }

        [[nodiscard]] static bool TryReleaseGate(
            World& world,
            std::uint64_t expectedGeneration) noexcept
        {
            return world.TryReleaseMutationBatchGate(expectedGeneration);
        }

        static void SetContentsConsumed(World& world, bool value) noexcept
        {
            world.m_bContentsConsumed = value;
        }

        static void SetLifecycleCallbackDepth(
            World& world,
            std::size_t depth) noexcept
        {
            world.m_LifecycleCallbackDepth = depth;
        }

        static void SetProcessingPendingDestroy(
            World& world,
            bool value) noexcept
        {
            world.m_bProcessingPendingDestroy = value;
        }

        static void SetPublicOperationDepth(
            World& world,
            std::size_t depth) noexcept
        {
            world.m_PublicOperationDepth = depth;
        }

        static void SetCandidateDiscardDepth(
            World& world,
            std::size_t depth) noexcept
        {
            world.m_CandidateDiscardDepth = depth;
        }

        [[nodiscard]] static bool HasBegunPlay(const World& world) noexcept
        {
            return world.m_bHasBegunPlay;
        }

        static void EnsureActorRecycleCapacity(
            World& world,
            std::size_t requiredSlotCount)
        {
            world.m_PersistentLevel.EnsureActorRecycleCapacity(
                requiredSlotCount);
        }

        [[nodiscard]] static std::size_t GetActorRecycleCapacity(
            const World& world) noexcept
        {
            return world.m_PersistentLevel.m_FreeActorSlots.capacity();
        }

        [[nodiscard]] static std::span<const SceneObjectId>
        GetProjectedActorOrder(const WorldMutationBatch& batch) noexcept;

        [[nodiscard]] static std::span<const SceneObjectId>
        GetProjectedComponentOrder(const WorldMutationBatch& batch) noexcept;

        [[nodiscard]] static std::span<const SceneObjectId>
        GetProjectedOwnerComponentOrder(
            const WorldMutationBatch& batch,
            SceneObjectId ownerId) noexcept;

        [[nodiscard]] static std::size_t GetClaimCount(
            const WorldMutationBatch& batch) noexcept;

        [[nodiscard]] static RecordingSnapshot CaptureRecordingSnapshot(
            const WorldMutationBatch& batch);

        [[nodiscard]] static CapturedServices
        OverrideCapturedServicesForTest(
            WorldMutationBatch& batch,
            const Ant::Reflection::TypeRegistry& registry,
            const ActorTypeCatalog& catalog) noexcept;

        [[nodiscard]] static bool
        SubstituteBatchCapturedServicesForTest(
            WorldMutationBatch& batch,
            const Ant::Reflection::TypeRegistry& registry,
            const ActorTypeCatalog& catalog) noexcept;

        static void RestoreWorldServicesForTest(
            World& world,
            CapturedServices services) noexcept;

        [[nodiscard]] static std::vector<PreparedReferenceFactFingerprint>
        CapturePreparedReferenceFacts(const PreparedWorldMutation& prepared);

        [[nodiscard]] static std::vector<PreparedReferenceAction>
        CapturePreparedReferenceActions(
            const PreparedWorldMutation& prepared);

        [[nodiscard]] static void*
        RetainPreparedActorStorageForReuseForTest(
            PreparedWorldMutation& prepared,
            SceneObjectId id,
            DestroyPreparedActorForStorageReuseFn destroy) noexcept;

        [[nodiscard]] static bool InvokePreparedReferenceActionWithScope(
            const PreparedWorldMutation& prepared,
            PreparedReferenceAction action,
            PreparedReferenceActionOperation scopeOperation,
            PreparedReferenceActionOperation invokeOperation,
            bool bNested = false,
            bool bWrongPhase = false,
            bool bCorruptStamp = false,
            void* overrideOwnerAddress = nullptr,
            World* overrideWorld = nullptr,
            bool bCorruptGeneration = false,
            bool bCorruptAuthorizationIdentity = false,
            bool bSubstituteBindingContext = false,
            bool* contextClaimed = nullptr,
            bool* ownerClaimed = nullptr);

        [[nodiscard]] static std::size_t GetReflectedContextCount(
            const ReflectedWorldMutationReferenceContextOwner& owner) noexcept;

        [[nodiscard]] static bool
        FailNextReflectedContextNodeAllocationForTest() noexcept;
        [[nodiscard]] static bool
        ClearReflectedContextNodeAllocationFailureForTest() noexcept;

        [[nodiscard]] static bool
        TryArmReflectedCaptureReturnCallbackForTest(
            ReflectedCaptureReturnCallback callback,
            void* context) noexcept;
        [[nodiscard]] static bool
        ClearReflectedCaptureReturnCallbackForTest() noexcept;

        static void SetPrepareCorruption(
            WorldMutationBatch& batch,
            PrepareCorruption corruption) noexcept;

        static void SetNextActorRuntimeGeneration(
            World& world,
            std::uint32_t generation) noexcept
        {
            world.m_PersistentLevel.m_NextFreshActorGeneration = generation;
        }

        [[nodiscard]] static std::uint32_t GetNextActorRuntimeGeneration(
            const World& world) noexcept
        {
            return world.m_PersistentLevel.m_NextFreshActorGeneration;
        }

        static void SetNextComponentRuntimeGeneration(
            Actor& actor,
            std::uint32_t generation) noexcept
        {
            actor.m_NextFreshComponentGeneration = generation;
        }

        [[nodiscard]] static std::uint32_t GetNextComponentRuntimeGeneration(
            const Actor& actor) noexcept
        {
            return actor.m_NextFreshComponentGeneration;
        }

        [[nodiscard]] static std::uint64_t GetExternalAuthorizationIdentity(
            const WorldMutationBatch& batch) noexcept;

        [[nodiscard]] static std::uint64_t
        GetLastExternalAuthorizationIdentityForTest() noexcept;

        static void SetLastExternalAuthorizationIdentityForTest(
            std::uint64_t identity) noexcept;

        [[nodiscard]] static ExternalPublicationAuthorizationToken
        CaptureExternalPublicationAuthorization(
            const WorldMutationBatch& batch) noexcept;

        [[nodiscard]] static bool TryExternalPublicationAction(
            World& world,
            const ExternalPublicationAuthorizationToken& token,
            ExternalPublicationOperation operation,
            int* target) noexcept;

        [[nodiscard]] static bool TryExternalPublicationAction(
            World& world,
            std::uint64_t generation,
            std::uint64_t authorizationIdentity,
            ExternalPublicationOperation operation,
            int* target) noexcept;

        [[nodiscard]] static bool TryExternalPublicationActionAtWrongPhase(
            World& world,
            std::uint64_t generation,
            std::uint64_t authorizationIdentity,
            ExternalPublicationOperation operation,
            int* target) noexcept;

        [[nodiscard]] static bool TryExternalPublicationActionAtDepth(
            World& world,
            std::uint64_t generation,
            std::uint64_t authorizationIdentity,
            ExternalPublicationOperation operation,
            std::size_t depth,
            int* target) noexcept;

        [[nodiscard]] static bool TryNestedExternalPublicationAction(
            World& world,
            std::uint64_t generation,
            std::uint64_t authorizationIdentity,
            ExternalPublicationOperation operation,
            int* target) noexcept;

        [[nodiscard]] static bool TryArmStageEntryCallbackForTest(
            StageEntryCallback callback,
            void* context) noexcept;

        [[nodiscard]] static bool ClearStageEntryCallbackForTest() noexcept;

        [[nodiscard]] static Ant::Result<
            Ant::Reflection::PreparedPropertyWrite,
            WorldMutationError>
        PrepareAuthoredPropertyWriteForTest(
            WorldMutationBatch& batch,
            WorldMutationAuthoredProperty request);

        [[nodiscard]] static bool ApplyPreparedPropertyWriteForTest(
            WorldMutationBatch& batch,
            SceneObjectId targetId,
            const Ant::Reflection::FrozenPropertyIdentity& property,
            Ant::Reflection::PreparedPropertyWrite prepared) noexcept;

        [[nodiscard]] static bool
        TryArmPreparedPropertyClaimCallbackForTest(
            PreparedPropertyClaimCallback callback,
            void* context) noexcept;

        [[nodiscard]] static bool
        ClearPreparedPropertyClaimCallbackForTest() noexcept;

        [[nodiscard]] static Actor* ResolveMutableActor(
            WorldMutationBatch& batch,
            SceneObjectId id) noexcept;

        [[nodiscard]] static ActorComponent* ResolveMutableComponent(
            WorldMutationBatch& batch,
            SceneObjectId id) noexcept;

        [[nodiscard]] static bool OverrideProvisionalReflectedTypeNameForTest(
            WorldMutationBatch& batch,
            SceneObjectId id,
            std::string reflectedTypeName);

        [[nodiscard]] static bool
        FailNextPropertyOverlayAllocationForTest() noexcept;

        [[nodiscard]] static bool
        ClearPropertyOverlayAllocationFailureForTest() noexcept;
    };
}
