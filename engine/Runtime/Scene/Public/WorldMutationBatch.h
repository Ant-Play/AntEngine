#pragma once

#include "ActorHandle.h"
#include "AssetHandle.h"
#include "Identifiers/SceneObjectId.h"
#include "Misc/Result.h"
#include "SceneLifecycle.h"
#include "SceneObjectRegistry.h"
#include "Templates/UniquePtr.h"
#include "TypeId.h"
#include "FrozenPropertyIdentity.h"
#include "PropertyValue.h"
#include "PreparedSceneObjectReferenceAccess.h"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <variant>
#include <vector>

namespace Ant::Scene
{
    class Actor;
    class ActorComponent;
    class World;
    class WorldMutationProjectedReferenceView;
    class WorldMutationBatchTestAccess;
    class ReflectedWorldMutationReferenceSource;

}

namespace Ant::Reflection
{
    class PropertyInfo;
    class TypeInfo;
    class TypeRegistry;
}

namespace Ant::Scene
{

    enum class WorldMutationIdClaimKind : std::uint8_t
    {
        Generated,
        FreshExplicit,
        ConsumeReservation,
    };

    struct WorldMutationIdClaim final
    {
        [[nodiscard]] static WorldMutationIdClaim Generated() noexcept;
        [[nodiscard]] static WorldMutationIdClaim FreshExplicit(
            SceneObjectId id) noexcept;
        [[nodiscard]] static WorldMutationIdClaim ConsumeReservation(
            SceneObjectId id) noexcept;

        WorldMutationIdClaimKind m_Kind = WorldMutationIdClaimKind::Generated;
        SceneObjectId m_Id;
    };

    inline constexpr std::size_t WorldMutationAppend =
        std::numeric_limits<std::size_t>::max();

    struct WorldMutationActorCreate final
    {
        std::string m_ReflectedTypeName;
        std::string m_AuthoredName;
        WorldMutationIdClaim m_IdClaim;
        std::size_t m_ActorAuthoredIndex = WorldMutationAppend;
    };

    struct WorldMutationComponentCreate final
    {
        SceneObjectId m_OwnerId;
        std::string m_ReflectedTypeName;
        WorldMutationIdClaim m_IdClaim;
        std::size_t m_OwnerAuthoredIndex = WorldMutationAppend;
        std::size_t m_GlobalAuthoredIndex = WorldMutationAppend;
    };

    struct WorldMutationReparent final
    {
        SceneObjectId m_ChildId;
        SceneObjectId m_NewParentId;
        std::size_t m_NewSiblingIndex = WorldMutationAppend;
    };

    struct WorldMutationAuthoredProperty final
    {
        SceneObjectId m_TargetId;
        Ant::Reflection::FrozenPropertyIdentity m_Property;
        Ant::Reflection::PropertyValue m_Value;
    };

    enum class WorldMutationError : std::uint8_t
    {
        None,
        InvalidOrConsumedBatch,
        WrongWorld,
        WorldFrozenOrConsumed,
        WorldBusy,
        LifecycleNotImmediate,
        LifecycleCallbackActive,
        PendingDestroy,
        ReferenceSourceRequired,
        ReferenceCaptureFailed,
        LifecycleCompensationPrepareFailed,
        InvalidExternalPublicationHook,
        InvalidArgument,
        UnknownActorType,
        InvalidActorFactoryProduct,
        UnknownComponentType,
        IdentityConflict,
        ReservationMissing,
        ReservationKindMismatch,
        ObjectNotFound,
        ObjectKindMismatch,
        OwnerMismatch,
        InvalidAuthoredOrder,
        InvalidRoot,
        InvalidHierarchy,
        RequiredExternalReference,
        OptionalReferencePatchMissing,
        ReferenceStateDiverged,
        NoChanges,
        StateDiverged,
        CapacityOverflow,
        AllocationFailed,
        TargetNotProvisional,
        PropertyIdentityMismatch,
        PropertyNotStageable,
        PropertyValidationFailed,
    };

    enum class WorldMutationCommitStatus : std::uint8_t
    {
        InvalidOrConsumedToken,
        WrongWorld,
        StateDiverged,
        Published,
        PublicationFailedRolledBack,
        RecoveryRequired,
    };

    struct WorldMutationDiagnosticSubject final
    {
        SceneObjectId m_Id;
        SceneObjectKind m_Kind = SceneObjectKind::Actor;
    };

    enum class WorldMutationLifecycleDiagnosticPhase : std::uint8_t
    {
        Forward,
        CompensatorArm,
        TransactionalCompensation,
        LegacyBestEffortInverse,
    };

    enum class WorldMutationLifecycleDiagnosticOutcome : std::uint8_t
    {
        ForwardThrew,
        CompensatorArmFailed,
        CompensatorRestored,
        CompensatorMissing,
        CompensatorFailed,
        CompensatorValidationFailed,
        LegacyInverseThrew,
    };

    struct WorldMutationLifecycleDiagnostic final
    {
        WorldMutationDiagnosticSubject m_Subject;
        SceneLifecycleStage m_Action = SceneLifecycleStage::ActorBeginPlay;
        WorldMutationLifecycleDiagnosticPhase m_Phase =
            WorldMutationLifecycleDiagnosticPhase::Forward;
        WorldMutationLifecycleDiagnosticOutcome m_Outcome =
            WorldMutationLifecycleDiagnosticOutcome::ForwardThrew;
    };

    enum class WorldMutationReferenceDetectionPhase : std::uint8_t
    {
        CommitEntry,
        PostRetirement,
    };

    struct WorldMutationReferenceDiagnostic final
    {
        WorldMutationDiagnosticSubject m_Owner;
        std::string m_DeclaringTypeName;
        std::string m_PropertyPath;
        SceneObjectId m_ExpectedTargetId;
        SceneObjectKind m_ExpectedTargetKind = SceneObjectKind::Actor;
        Ant::Reflection::TypeId m_ExpectedTargetType;
        WorldMutationReferenceDetectionPhase m_DetectionPhase =
            WorldMutationReferenceDetectionPhase::CommitEntry;
    };

    enum class WorldMutationGlobalDiagnosticKind : std::uint8_t
    {
        ExternalExpectedStateDiverged,
        ExternalRollbackCompleted,
        ExternalRollbackFailed,
        MechanicalRestoreCompleted,
        CandidateCleanupCompleted,
    };

    struct WorldMutationGlobalDiagnostic final
    {
        WorldMutationGlobalDiagnosticKind m_Kind =
            WorldMutationGlobalDiagnosticKind::MechanicalRestoreCompleted;
        std::optional<WorldMutationDiagnosticSubject> m_Subject;
    };

    using WorldMutationPublicationDiagnostic = std::variant<
        WorldMutationLifecycleDiagnostic,
        WorldMutationReferenceDiagnostic,
        WorldMutationGlobalDiagnostic>;

    class WorldMutationPublicationDiagnostics final
    {
    public:
        WorldMutationPublicationDiagnostics() noexcept = default;
        WorldMutationPublicationDiagnostics(
            WorldMutationPublicationDiagnostics&&) noexcept = default;
        WorldMutationPublicationDiagnostics& operator=(
            WorldMutationPublicationDiagnostics&&) noexcept = default;
        WorldMutationPublicationDiagnostics(
            const WorldMutationPublicationDiagnostics&) = delete;
        WorldMutationPublicationDiagnostics& operator=(
            const WorldMutationPublicationDiagnostics&) = delete;
        ~WorldMutationPublicationDiagnostics() noexcept = default;

        [[nodiscard]] std::span<const WorldMutationPublicationDiagnostic>
        GetRecords() const noexcept;
        [[nodiscard]] std::size_t GetDroppedCount() const noexcept;

    private:
        friend class World;
        friend class WorldMutationBatch;
        friend class WorldMutationBatchTestAccess;

        using Storage = std::vector<WorldMutationPublicationDiagnostic>;

        void Reserve(
            std::size_t capacity,
            const WorldMutationReferenceDiagnostic* referenceSlot);
        void Add(WorldMutationLifecycleDiagnostic diagnostic) noexcept;
        void Add(WorldMutationReferenceDiagnostic& diagnostic) noexcept;
        void Add(WorldMutationGlobalDiagnostic diagnostic) noexcept;

        Ant::UniquePtr<Storage> m_Records;
        std::size_t m_RecordCount = 0;
        std::size_t m_DroppedCount = 0;
    };

    struct WorldMutationObjectBinding final
    {
        SceneObjectId m_Id;
        SceneObjectKind m_Kind = SceneObjectKind::Actor;
        ActorHandle m_ActorHandle;
        ComponentHandle m_ComponentHandle;
    };

    class WorldMutationObjectBindingCollection final
    {
    public:
        WorldMutationObjectBindingCollection() noexcept = default;
        WorldMutationObjectBindingCollection(
            WorldMutationObjectBindingCollection&&) noexcept = default;
        WorldMutationObjectBindingCollection& operator=(
            WorldMutationObjectBindingCollection&&) noexcept = default;
        WorldMutationObjectBindingCollection(
            const WorldMutationObjectBindingCollection&) = delete;
        WorldMutationObjectBindingCollection& operator=(
            const WorldMutationObjectBindingCollection&) = delete;
        ~WorldMutationObjectBindingCollection() noexcept = default;

        [[nodiscard]] std::span<const WorldMutationObjectBinding>
        GetBindings() const noexcept;

    private:
        friend class World;
        friend class WorldMutationBatch;

        using Storage = std::vector<WorldMutationObjectBinding>;

        void Reserve(std::size_t capacity);
        void Add(WorldMutationObjectBinding binding);

        Ant::UniquePtr<Storage> m_Storage;
    };

    enum class WorldMutationExternalRollbackOutcome : std::uint8_t
    {
        Restored,
        Failed,
    };

    struct WorldMutationExternalPublicationHook final
    {
        using ValidateFn = bool (*)(void* context) noexcept;
        using PublishFn = void (*)(void* context) noexcept;
        using RollbackFn = WorldMutationExternalRollbackOutcome (*)(
            void* context) noexcept;

        void* m_Context = nullptr;
        ValidateFn m_ValidateExpected = nullptr;
        PublishFn m_Publish = nullptr;
        RollbackFn m_Rollback = nullptr;

        [[nodiscard]] bool IsValid() const noexcept;
    };

    struct WorldMutationCommitResult final
    {
        WorldMutationCommitResult() noexcept = default;
        WorldMutationCommitResult(WorldMutationCommitResult&&) noexcept = default;
        WorldMutationCommitResult& operator=(
            WorldMutationCommitResult&&) noexcept = default;
        WorldMutationCommitResult(const WorldMutationCommitResult&) = delete;
        WorldMutationCommitResult& operator=(
            const WorldMutationCommitResult&) = delete;

        WorldMutationCommitStatus m_Status =
            WorldMutationCommitStatus::InvalidOrConsumedToken;
        bool m_bPublished = false;
        std::uint64_t m_ResultMutationRevision = 0;
        WorldMutationObjectBindingCollection m_Bindings;
        WorldMutationPublicationDiagnostics m_PublicationDiagnostics;
    };

    enum class WorldMutationReferencePolicy : std::uint8_t
    {
        Optional,
        Required,
    };

    struct WorldMutationReferencePatch final
    {
        using ValidateFn = bool (*)(
            void* context,
            SceneObjectId owner,
            SceneObjectId expectedTarget) noexcept;
        using ApplyFn = void (*)(void* context) noexcept;

        void* m_Context = nullptr;
        ValidateFn m_ValidateExpected = nullptr;
        ApplyFn m_ApplyNull = nullptr;
        ApplyFn m_RestoreExpected = nullptr;

        [[nodiscard]] bool IsValidFor(
            WorldMutationReferencePolicy policy,
            bool expectedTargetIsNull,
            bool targetSurvives) const noexcept;
    };

    struct WorldMutationReferenceFact final
    {
        SceneObjectId m_OwnerId;
        std::string m_DeclaringTypeName;
        std::string m_PropertyPath;
        SceneObjectId m_TargetId;
        SceneObjectKind m_ExpectedTargetKind = SceneObjectKind::Actor;
        Ant::Reflection::TypeId m_ExpectedTargetType;
        WorldMutationReferencePolicy m_Policy =
            WorldMutationReferencePolicy::Optional;
        WorldMutationReferencePatch m_Access;
        bool m_bApplied = false;
    };

    class IWorldMutationReferenceSource
    {
    public:
        virtual ~IWorldMutationReferenceSource() = default;
        [[nodiscard]] virtual Ant::Result<
            std::vector<WorldMutationReferenceFact>,
            WorldMutationError>
        Capture(const WorldMutationProjectedReferenceView& view) const = 0;
    };

    enum class WorldMutationLifecycleCompensationOutcome : std::uint8_t
    {
        Restored,
        Failed,
    };

    enum class WorldMutationLifecycleArmOutcome : std::uint8_t
    {
        Armed,
        Failed,
    };

    class IWorldMutationLifecycleCompensator
    {
    public:
        virtual ~IWorldMutationLifecycleCompensator() noexcept = default;
        [[nodiscard]] virtual WorldMutationLifecycleArmOutcome
        ArmAtActionEntry() noexcept = 0;
        [[nodiscard]] virtual WorldMutationLifecycleCompensationOutcome
        Compensate() noexcept = 0;
        [[nodiscard]] virtual bool ValidateRestored() const noexcept = 0;
    };

    class IWorldMutationTransactionalLifecycle
    {
    public:
        virtual ~IWorldMutationTransactionalLifecycle() = default;
        [[nodiscard]] virtual Ant::Result<
            Ant::UniquePtr<IWorldMutationLifecycleCompensator>,
            WorldMutationError>
        PrepareCompensator(SceneLifecycleStage forwardAction) = 0;
    };

    class PreparedWorldMutation final
    {
    public:
        PreparedWorldMutation(PreparedWorldMutation&&) noexcept;
        PreparedWorldMutation& operator=(PreparedWorldMutation&&) noexcept;
        ~PreparedWorldMutation() noexcept;

        PreparedWorldMutation(const PreparedWorldMutation&) = delete;
        PreparedWorldMutation& operator=(const PreparedWorldMutation&) = delete;

        [[nodiscard]] bool IsPrepared() const noexcept;

    private:
        class State;

        explicit PreparedWorldMutation(Ant::UniquePtr<State> state) noexcept;
        void Reset() noexcept;

        Ant::UniquePtr<State> m_State;

        friend class World;
        friend class WorldMutationBatch;
        friend class WorldMutationBatchTestAccess;
    };

    class WorldMutationBatch final
    {
    public:
        WorldMutationBatch(WorldMutationBatch&&) noexcept;
        WorldMutationBatch& operator=(WorldMutationBatch&&) noexcept;
        ~WorldMutationBatch() noexcept;

        WorldMutationBatch(const WorldMutationBatch&) = delete;
        WorldMutationBatch& operator=(const WorldMutationBatch&) = delete;

        [[nodiscard]] bool IsRecording() const noexcept;
        [[nodiscard]] Ant::Result<SceneObjectId, WorldMutationError> StageCreate(
            WorldMutationActorCreate request);
        [[nodiscard]] Ant::Result<SceneObjectId, WorldMutationError> StageCreate(
            WorldMutationComponentCreate request);
        [[nodiscard]] Ant::Result<void, WorldMutationError> StageDelete(
            SceneObjectId id);
        [[nodiscard]] Ant::Result<void, WorldMutationError> Reserve(
            SceneObjectId id);
        [[nodiscard]] Ant::Result<void, WorldMutationError> SetRoot(
            SceneObjectId actorId,
            SceneObjectId rootComponentId);
        [[nodiscard]] Ant::Result<void, WorldMutationError> Reparent(
            WorldMutationReparent request);
        [[nodiscard]] Ant::Result<void, WorldMutationError> StageAuthoredProperty(
            WorldMutationAuthoredProperty request);
        [[nodiscard]] Ant::Result<void, WorldMutationError> BindProvisionalMeshAssets(
            SceneObjectId id, Ant::Asset::AssetHandle mesh, Ant::Asset::AssetHandle material) noexcept;
        [[nodiscard]] Ant::Result<void, WorldMutationError> BindProvisionalHeightfieldAsset(
            SceneObjectId id, Ant::Asset::AssetHandle handle) noexcept;
        [[nodiscard]] Ant::Result<void, WorldMutationError>
        SetExternalPublicationHook(WorldMutationExternalPublicationHook hook);

        [[nodiscard]] const Actor* ResolveActor(SceneObjectId id) const noexcept;
        [[nodiscard]] const ActorComponent* ResolveComponent(
            SceneObjectId id) const noexcept;
        [[nodiscard]] SceneObjectId GetProjectedRoot(
            SceneObjectId actorId) const noexcept;
        [[nodiscard]] SceneObjectId GetProjectedParent(
            SceneObjectId componentId) const noexcept;
        [[nodiscard]] std::span<const SceneObjectId> GetProjectedChildren(
            SceneObjectId componentId) const noexcept;

        [[nodiscard]] Ant::Result<PreparedWorldMutation, WorldMutationError>
        PrepareCommit() && noexcept;
        void Abort() noexcept;

    private:
        class State;
        class PreparedPropertyAuthorizationScope;
        class PreparedPropertyPreparationScope;
        class ReferenceAccessPreparationScope;
        class ReferencePatchAuthorizationScope;

        explicit WorldMutationBatch(Ant::UniquePtr<State> state) noexcept;

        Ant::UniquePtr<State> m_State;

        friend class World;
        friend class PreparedWorldMutation;
        friend class WorldMutationProjectedReferenceView;
        friend class WorldMutationBatchTestAccess;
        friend class WorldMutationExternalPublicationAuthorization;
        friend class ReflectedWorldMutationReferenceSource;
    };

    class WorldMutationProjectedReferenceView final
    {
    public:
        [[nodiscard]] std::span<const SceneObjectId>
        GetProjectedActorOrder() const noexcept;
        [[nodiscard]] std::span<const SceneObjectId>
        GetProjectedComponentOrder() const noexcept;
        [[nodiscard]] const Actor* ResolveActor(SceneObjectId id) const noexcept;
        [[nodiscard]] const ActorComponent* ResolveComponent(
            SceneObjectId id) const noexcept;
        [[nodiscard]] const Actor* ResolveBeginEntryActor(
            SceneObjectId id) const noexcept;
        [[nodiscard]] const ActorComponent* ResolveBeginEntryComponent(
            SceneObjectId id) const noexcept;

    private:
        explicit WorldMutationProjectedReferenceView(
            WorldMutationBatch::State* state) noexcept;

        [[nodiscard]] const Ant::Reflection::TypeRegistry*
        GetCapturedTypeRegistry() const noexcept;
        [[nodiscard]] const Ant::Reflection::TypeInfo* ResolveActorType(
            SceneObjectId id) const noexcept;
        [[nodiscard]] const Ant::Reflection::TypeInfo* ResolveComponentType(
            SceneObjectId id) const noexcept;
        [[nodiscard]] void* ResolveMutableOwner(
            SceneObjectId id) const noexcept;
        [[nodiscard]] Ant::Result<
            Ant::Reflection::PreparedSceneObjectReferenceAccess,
            WorldMutationError>
        PrepareReflectedReferenceAccess(
            SceneObjectId ownerId,
            void* exactOwner,
            const Ant::Reflection::PropertyInfo& property,
            const Ant::Reflection::FrozenPropertyIdentity& identity,
            SceneObjectId expectedTarget,
            std::uint64_t& contextStamp) const;
        [[nodiscard]] std::size_t GetReflectedBindingCheckpoint() const noexcept;
        void RollbackReflectedBindings(std::size_t checkpoint) const noexcept;
        [[nodiscard]] bool RegisterReflectedBinding(
            void* context,
            std::uint64_t contextStamp,
            SceneObjectId ownerId,
            void* ownerAddress,
            const Ant::Reflection::FrozenPropertyIdentity& property,
            SceneObjectId expectedTarget) const;

        WorldMutationBatch::State* m_State = nullptr;

        friend class WorldMutationBatch;
        friend class ReflectedWorldMutationReferenceSource;
    };
}
