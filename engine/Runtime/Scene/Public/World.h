#pragma once

#include "Actor.h"
#include "ActorHandle.h"
#include "Level.h"
#include "PreparedWorldReplacement.h"
#include "SceneLifecycle.h"
#include "SceneObjectRegistry.h"
#include "WorldMutationBatch.h"
#include "WorldChangeJournal.h"

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Ant::Reflection
{
    class TypeRegistry;
}

namespace Ant::Scene
{
    class ActorTypeCatalog;
    class WorldAuthoringSnapshot;
    struct WorldAuthoringSnapshotCaptureResult;
    enum class WorldAuthoringSnapshotValidationStatus : std::uint8_t;
    class PreparedWorldReplacementTestAccess;
    class PreparedAuthoredPropertyAccess;
    class WorldAuthoringSnapshotTestAccess;
    class WorldMutationBatchTestAccess;

    struct WorldActorHandleRemap
    {
        ActorHandle m_StagingHandle;
        ActorHandle m_PublishedHandle;
    };

    class WorldActorHandleRemapCollection final
    {
    public:
        using Storage = std::vector<WorldActorHandleRemap>;
        using value_type = Storage::value_type;
        using size_type = Storage::size_type;
        using iterator = Storage::iterator;
        using const_iterator = Storage::const_iterator;

        WorldActorHandleRemapCollection() noexcept = default;
        WorldActorHandleRemapCollection(
            const WorldActorHandleRemapCollection& other);
        WorldActorHandleRemapCollection& operator=(
            const WorldActorHandleRemapCollection& other);
        WorldActorHandleRemapCollection(
            WorldActorHandleRemapCollection&&) noexcept = default;
        WorldActorHandleRemapCollection& operator=(
            WorldActorHandleRemapCollection&&) noexcept = default;
        ~WorldActorHandleRemapCollection() noexcept = default;

        void reserve(std::size_t capacity);
        void push_back(WorldActorHandleRemap remap);
        void clear() noexcept;

        [[nodiscard]] bool empty() const noexcept;
        [[nodiscard]] std::size_t size() const noexcept;
        [[nodiscard]] std::size_t capacity() const noexcept;
        [[nodiscard]] WorldActorHandleRemap* data();
        [[nodiscard]] const WorldActorHandleRemap* data() const noexcept;
        [[nodiscard]] WorldActorHandleRemap& front();
        [[nodiscard]] const WorldActorHandleRemap& front() const noexcept;
        [[nodiscard]] WorldActorHandleRemap& back();
        [[nodiscard]] const WorldActorHandleRemap& back() const noexcept;
        [[nodiscard]] WorldActorHandleRemap& at(std::size_t index);
        [[nodiscard]] const WorldActorHandleRemap& at(
            std::size_t index) const;
        [[nodiscard]] WorldActorHandleRemap& operator[](
            std::size_t index);
        [[nodiscard]] const WorldActorHandleRemap& operator[](
            std::size_t index) const noexcept;
        [[nodiscard]] iterator begin();
        [[nodiscard]] iterator end();
        [[nodiscard]] const_iterator begin() const noexcept;
        [[nodiscard]] const_iterator end() const noexcept;
        [[nodiscard]] const_iterator cbegin() const noexcept;
        [[nodiscard]] const_iterator cend() const noexcept;

        [[nodiscard]] operator Storage&();
        [[nodiscard]] operator const Storage&() const noexcept;

    private:
        [[nodiscard]] Storage& GetOrCreateStorage();
        [[nodiscard]] const Storage& GetStorage() const noexcept;

        Ant::UniquePtr<Storage> m_Storage;
    };

    class WorldReplacementErrorMessage final
    {
    public:
        using size_type = std::string::size_type;
        static constexpr size_type npos = std::string::npos;

        WorldReplacementErrorMessage() noexcept = default;
        WorldReplacementErrorMessage(const WorldReplacementErrorMessage& other);
        WorldReplacementErrorMessage& operator=(
            const WorldReplacementErrorMessage& other);
        WorldReplacementErrorMessage(
            WorldReplacementErrorMessage&&) noexcept = default;
        WorldReplacementErrorMessage& operator=(
            WorldReplacementErrorMessage&&) noexcept = default;
        ~WorldReplacementErrorMessage() noexcept = default;

        WorldReplacementErrorMessage& operator=(const char* message);
        WorldReplacementErrorMessage& operator=(std::string message);

        void clear() noexcept;
        [[nodiscard]] bool empty() const noexcept;
        [[nodiscard]] size_type size() const noexcept;
        [[nodiscard]] size_type length() const noexcept;
        [[nodiscard]] const char* c_str() const noexcept;
        [[nodiscard]] const char* data() const noexcept;
        [[nodiscard]] size_type find(
            std::string_view value,
            size_type position = 0) const noexcept;
        [[nodiscard]] size_type find(
            char value,
            size_type position = 0) const noexcept;
        [[nodiscard]] char operator[](size_type index) const noexcept;
        [[nodiscard]] operator const std::string&() const;

        friend bool operator==(
            const WorldReplacementErrorMessage& left,
            std::string_view right) noexcept;
        friend bool operator==(
            std::string_view left,
            const WorldReplacementErrorMessage& right) noexcept;

    private:
        friend class World;

        void AssignStaticLiteral(const char* message) noexcept;
        [[nodiscard]] std::string_view GetView() const noexcept;
        [[nodiscard]] std::string& GetOrCreateStorage() const;
        [[nodiscard]] const std::string& GetStorage() const;

        mutable Ant::UniquePtr<std::string> m_Storage;
        const char* m_StaticLiteral = nullptr;
    };

    struct WorldReplacementResult
    {
        WorldReplacementCommitStatus m_Status =
            WorldReplacementCommitStatus::InvalidOrConsumedToken;
        bool m_bPublished = false;
        WorldActorHandleRemapCollection m_HandleRemaps;
        SceneLifecycleDiagnostics m_LifecycleDiagnostics;
        WorldReplacementErrorMessage m_ErrorMessage;
        std::uint64_t m_PublishedMutationRevision = 0;
        bool m_bAuthoredMutationDuringActivation = false;
    };

    struct WorldRelativeTransformEdit final
    {
        SceneObjectId m_Component;
        Ant::Math::Transform m_Expected;
        Ant::Math::Transform m_Value;
    };

    class World final
    {
    public:
        explicit World(WorldLifecycleMode lifecycleMode = WorldLifecycleMode::Immediate);
        ~World() noexcept;

        World(const World&) = delete;
        World& operator=(const World&) = delete;
        World(World&&) = delete;
        World& operator=(World&&) = delete;

        ActorHandle SpawnActor(std::string name);
        // Publish a staged actor hierarchy as a unit. Hooks see its final live handle.
        ActorHandle SpawnStagedActor(World& staging, ActorHandle actor,
                                     const std::function<void(Actor&)>& beforeActivation,
                                     const std::function<void(Actor&)>& validateActivation);
        [[nodiscard]] std::vector<ActorHandle> SpawnStagedActors(
            World& staging, const std::function<void(Actor&)>& prepare,
            const std::function<void(Actor&)>& validateActivation);
        ActorHandle SpawnActorWithId(std::string name, SceneObjectId id);
        ActorHandle RestoreActor(std::string name, SceneObjectId id);
        ActorHandle SpawnActorByType(
            std::string_view reflectedTypeName,
            std::string authoredName);
        ActorHandle SpawnActorByTypeWithId(
            std::string_view reflectedTypeName,
            std::string authoredName,
            SceneObjectId id);
        ActorHandle RestoreActorByType(
            std::string_view reflectedTypeName,
            std::string authoredName,
            SceneObjectId id);

        template <typename TActor, typename... TArgs>
            requires std::derived_from<TActor, Actor>
        ActorHandle RestoreActor(
            std::string name,
            SceneObjectId id,
            TArgs&&... args)
        {
            PublicOperationScope operationScope(*this);
            CheckCanSpawnActor();
            if (!id.IsValid())
            {
                return {};
            }
            if (!m_SceneObjectRegistry.BeginRestore(
                    id,
                    SceneObjectKind::Actor))
            {
                return {};
            }
            try
            {
                const ActorHandle handle = SpawnActorInternal(
                    Ant::MakeUnique<TActor>(
                        std::move(name),
                        std::forward<TArgs>(args)...),
                    id,
                    true,
                    true);
                m_SceneObjectRegistry.CancelRestore(id, SceneObjectKind::Actor);
                return handle;
            }
            catch (...)
            {
                m_SceneObjectRegistry.CancelRestore(id, SceneObjectKind::Actor);
                throw;
            }
        }

        template <typename TActor, typename... TArgs>
            requires std::derived_from<TActor, Actor>
        ActorHandle SpawnActor(std::string name, TArgs&&... args)
        {
            PublicOperationScope operationScope(*this);
            CheckCanSpawnActor();
            return SpawnActorInternal(
                Ant::MakeUnique<TActor>(std::move(name), std::forward<TArgs>(args)...));
        }

        template <typename TActor, typename... TArgs>
            requires std::derived_from<TActor, Actor>
        ActorHandle SpawnActorWithId(
            std::string name,
            SceneObjectId id,
            TArgs&&... args)
        {
            PublicOperationScope operationScope(*this);
            CheckCanSpawnActor();
            if (!id.IsValid())
            {
                return {};
            }
            return SpawnActorInternal(
                Ant::MakeUnique<TActor>(
                    std::move(name),
                    std::forward<TArgs>(args)...),
                id,
                true,
                false);
        }

        Actor* ResolveActor(ActorHandle handle) noexcept;
        const Actor* ResolveActor(ActorHandle handle) const noexcept;
        ActorComponent* ResolveComponent(
            ActorHandle owner,
            ComponentHandle component) noexcept;
        const ActorComponent* ResolveComponent(
            ActorHandle owner,
            ComponentHandle component) const noexcept;

        template <typename TVisitor>
        void ForEachActor(TVisitor&& visitor) const
        {
            if (!CanInvokePublicVisitor())
            {
                return;
            }
            PublicOperationScope operationScope(
                const_cast<World&>(*this));
            m_PersistentLevel.ForEachActor(std::forward<TVisitor>(visitor));
        }

        bool DestroyActor(ActorHandle handle);
        void ProcessPendingDestroy();
        void EndFrame();
        void BeginPlay();
        void Tick(double deltaSeconds);
        void EndPlay();

        [[nodiscard]] WorldReplacementResult ReplaceContents(World&& replacement) noexcept;
        [[nodiscard]] WorldReplacementPreparation PrepareReplacement(
            World&& staging) noexcept;
        [[nodiscard]] WorldReplacementCommitPreflight
        PreflightPreparedReplacement(
            PreparedWorldReplacement&& prepared) noexcept;
        [[nodiscard]] WorldReplacementResult CommitPreparedReplacement(
            WorldReplacementCommitPermit&& permit,
            WorldReplacementPublicationHook publication) noexcept;
        [[nodiscard]] WorldReplacementResult CommitPreparedReplacement(
            PreparedWorldReplacement&& prepared) noexcept;
        [[nodiscard]] Ant::Result<WorldMutationBatch, WorldMutationError>
        BeginMutationBatch(
            const IWorldMutationReferenceSource* references = nullptr) noexcept;
        [[nodiscard]] WorldMutationCommitResult CommitPreparedMutation(
            PreparedWorldMutation&& prepared) noexcept;

        const Level& GetPersistentLevel() const noexcept;
        std::size_t GetActorCount() const noexcept;
        [[nodiscard]] bool IsLifecycleDeferred() const noexcept;
        void SetTypeRegistry(const Ant::Reflection::TypeRegistry* registry) noexcept;
        [[nodiscard]] const Ant::Reflection::TypeRegistry* GetTypeRegistry() const noexcept;
        [[nodiscard]] bool SetActorTypeCatalog(
            const ActorTypeCatalog* catalog) noexcept;
        [[nodiscard]] const ActorTypeCatalog* GetActorTypeCatalog() const noexcept;
        [[nodiscard]] WorldAuthoringSnapshotCaptureResult CaptureAuthoringSnapshot(
            const Ant::Reflection::TypeRegistry& expectedRegistry,
            const ActorTypeCatalog& expectedCatalog) const noexcept;
        [[nodiscard]] WorldAuthoringSnapshotValidationStatus
        ValidateAuthoringSnapshot(
            const WorldAuthoringSnapshot& snapshot) const noexcept;
        [[nodiscard]] std::uint64_t GetMutationRevision() const noexcept;
        [[nodiscard]] Ant::Status ApplyRelativeTransforms(
            std::uint64_t expectedRevision, std::span<const WorldRelativeTransformEdit> edits);
        [[nodiscard]] const WorldChangeJournal& GetChangeJournal() const;
        [[nodiscard]] const SceneObjectRegistry& GetSceneObjectRegistry() const noexcept;
        [[nodiscard]] bool ReserveSceneObjectId(SceneObjectId id) noexcept;
        [[nodiscard]] bool ReleaseSceneObjectIdReservation(SceneObjectId id) noexcept;
        [[nodiscard]] bool IsSceneObjectIdReserved(SceneObjectId id) const noexcept;

    private:
        friend class Actor;
        friend class ActorComponent;
        friend class PreparedWorldReplacement;
        friend class WorldReplacementCommitPermit;
        friend class SceneComponent;
        friend class PreparedWorldReplacementTestAccess;
        friend class PreparedAuthoredPropertyAccess;
        friend class PreparedWorldMutation;
        friend class WorldMutationBatch;
        friend class WorldMutationBatchTestAccess;
        friend class WorldMutationProjectedReferenceView;
        friend class WorldMutationExternalPublicationAuthorization;
        friend class WorldAuthoringSnapshot;
        friend class WorldAuthoringSnapshotTestAccess;

        using OwnedPreflightOutcome = Ant::Result<
            WorldReplacementCommitPermit,
            WorldReplacementResult>;

        struct DestructionObserver final
        {
            DestructionObserver* m_Previous = nullptr;
            bool m_bWorldAlive = true;
        };

        class PublicOperationScope final
        {
        public:
            explicit PublicOperationScope(World& world) noexcept
                : m_World(&world)
            {
                ++m_World->m_PublicOperationDepth;
            }

            ~PublicOperationScope() noexcept
            {
                --m_World->m_PublicOperationDepth;
            }

            PublicOperationScope(const PublicOperationScope&) = delete;
            PublicOperationScope& operator=(
                const PublicOperationScope&) = delete;

        private:
            World* m_World = nullptr;
        };

        enum class ReplacementPhase : std::uint8_t
        {
            Idle,
            PermitArmed,
            RetiringCallbacks,
            PublishingExternal,
            Swapping,
            ActivatingCallbacks,
            RetiredCleanup,
            Finalizing,
        };

        enum class MutationBatchPhase : std::uint8_t
        {
            Idle,
            Recording,
            Preparing,
            Prepared,
            Committing,
        };

        class LifecycleCallbackScope final
        {
        public:
            explicit LifecycleCallbackScope(World* world) noexcept
                : m_World(world)
            {
                if (m_World != nullptr)
                {
                    ++m_World->m_LifecycleCallbackDepth;
                }
            }

            ~LifecycleCallbackScope() noexcept
            {
                if (m_World != nullptr)
                {
                    --m_World->m_LifecycleCallbackDepth;
                }
            }

        private:
            World* m_World = nullptr;
        };

        ActorHandle SpawnActorInternal(
            Ant::UniquePtr<Actor> actor,
            SceneObjectId explicitId = {},
            bool bHasExplicitId = false,
            bool bRestore = false,
            const std::function<void(Actor&)>* beforeActivation = nullptr,
            const std::function<void(Actor&)>* validateActivation = nullptr,
            bool deferActivation = false);
        void RollbackUnpublishedActor(
            ActorHandle handle,
            bool bReusedSlot,
            std::uint32_t previousNextFreshGeneration) noexcept;
        [[nodiscard]] bool CanMutateActorStructure() const noexcept;
        [[nodiscard]] bool CanMutateAuthoredProperty() const noexcept;
        [[nodiscard]] bool CanRebindServices() const noexcept;
        [[nodiscard]] bool CanRunPublicLifecycle() const noexcept;
        [[nodiscard]] bool CanInvokePublicVisitor() const noexcept;
        void NotifySerializedAuthoredPropertyChanged(ActorHandle actor) noexcept;
        void RecordSceneChange(ActorHandle actor = {}) noexcept;
        [[nodiscard]] WorldReplacementPrepareError ValidateReplacementCandidate(
            const World& staging) const noexcept;
        [[nodiscard]] OwnedPreflightOutcome PreflightOwned(
            Ant::UniquePtr<PreparedWorldReplacement::State> state) noexcept;
        static void DiscardOwnedStateNoThrow(
            Ant::UniquePtr<PreparedWorldReplacement::State> state,
            World* callReceiver) noexcept;
        [[nodiscard]] bool TryReleasePermitGate(
            std::uint64_t expectedPermitId) noexcept;
        [[nodiscard]] bool TryReleaseMutationBatchGate(
            std::uint64_t expectedGeneration) noexcept;
        void AdvanceMutationRevision(ActorHandle actor = {}) noexcept;
        void CheckCanSpawnActor() const;
        void ProcessPendingDestroyInternal(SceneLifecycleDiagnostics* diagnostics);
        void BeginPlayInternal(SceneLifecycleDiagnostics* diagnostics);
        void EndPlayInternal(SceneLifecycleDiagnostics* diagnostics);

        SceneObjectRegistry m_SceneObjectRegistry;
        Level m_PersistentLevel;
        const Ant::Reflection::TypeRegistry* m_TypeRegistry = nullptr;
        const ActorTypeCatalog* m_ActorTypeCatalog = nullptr;
        std::uint64_t m_MutationRevision = 1;
        std::uint64_t m_AuthoringSnapshotIdentity = 0;
        struct TransformLookup
        {
            SceneObjectId m_Id;
            ActorHandle m_Owner;
            ComponentHandle m_Part;
        };
        std::vector<TransformLookup> m_TransformLookup;
        std::uint64_t m_TransformLookupRevision = 0;
        mutable Ant::UniquePtr<WorldChangeJournal> m_ChangeJournal;
        std::uint64_t m_NextReplacementPermitId = 0;
        std::uint64_t m_ActiveReplacementPermitId = 0;
        std::uint64_t m_NextMutationBatchGeneration = 0;
        std::uint64_t m_ActiveMutationBatchGeneration = 0;
        std::uint64_t m_ActiveMutationExternalAuthorizationIdentity = 0;
        WorldLifecycleMode m_LifecycleMode = WorldLifecycleMode::Immediate;
        ReplacementPhase m_ReplacementPhase = ReplacementPhase::Idle;
        MutationBatchPhase m_MutationBatchPhase = MutationBatchPhase::Idle;
        bool m_bContentsReplacementInProgress = false;
        bool m_bReplacementSourceInFlight = false;
        bool m_bContentsConsumed = false;
        bool m_bLifecycleDispatchSuppressed = false;
        std::size_t m_PublicOperationDepth = 0;
        std::size_t m_CandidateDiscardDepth = 0;
        DestructionObserver* m_DestructionObservers = nullptr;
        std::size_t m_LifecycleCallbackDepth = 0;
        bool m_bProcessingPendingDestroy = false;
        bool m_bPendingDestroyFlushRequested = false;
        bool m_bBeginPlayPending = false;
        bool m_bBeginPlayTraversalActive = false;
        bool m_bEndPlayPending = false;
        bool m_bHasBegunPlay = false;
        bool m_bAuthoredMutationDuringActivation = false;
    };
}
