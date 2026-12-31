#include "World.h"

#include "ActorTypeCatalog.h"
#include "BoxColliderComponent.h"
#include "PropertyValue.h"
#include "SceneComponent.h"
#include "SceneReflection.h"

#include <algorithm>
#include <atomic>
#include <limits>
#include <stdexcept>
#include <unordered_map>
#include <utility>

namespace Ant::Scene
{
    namespace
    {
        const WorldActorHandleRemapCollection::Storage
            GEmptyWorldActorHandleRemaps;
        const std::string GEmptyWorldReplacementErrorMessage;
        std::atomic<std::uint64_t> GNextWorldAuthoringSnapshotIdentity{ 1 };

        std::uint64_t AcquireWorldAuthoringSnapshotIdentity() noexcept
        {
            std::uint64_t current =
                GNextWorldAuthoringSnapshotIdentity.load(
                    std::memory_order_relaxed);
            const std::uint64_t exhausted =
                std::numeric_limits<std::uint64_t>::max();
            while (current != exhausted)
            {
                if (GNextWorldAuthoringSnapshotIdentity.compare_exchange_weak(
                        current,
                        current + 1,
                        std::memory_order_relaxed,
                        std::memory_order_relaxed))
                {
                    return current;
                }
            }
            return 0;
        }

        const char* GetLegacyReplacementPrepareErrorMessage(
            WorldReplacementPrepareError error) noexcept
        {
            switch (error)
            {
            case WorldReplacementPrepareError::SelfReplacement:
                return "cannot replace a World with itself";
            case WorldReplacementPrepareError::DestinationFrozenOrConsumed:
                return "cannot replace contents of a frozen or consumed World";
            case WorldReplacementPrepareError::DestinationReplacementInProgress:
                return "cannot replace a World while another replacement is in progress";
            case WorldReplacementPrepareError::DestinationOperationInProgress:
                return "destination World operation is already in progress";
            case WorldReplacementPrepareError::DestinationLifecycleCallback:
                return "cannot replace a World during a lifecycle callback";
            case WorldReplacementPrepareError::DestinationDeferredLifecycle:
                return "cannot publish into a lifecycle-deferred World";
            case WorldReplacementPrepareError::DestinationLifecycleRetirement:
                return "cannot replace a World during lifecycle retirement";
            case WorldReplacementPrepareError::SourceNotDeferred:
                return "replacement World must use deferred lifecycle";
            case WorldReplacementPrepareError::SourceFrozenOrConsumed:
                return "replacement World is already in flight or consumed";
            case WorldReplacementPrepareError::SourceOperationInProgress:
                return "replacement World operation is already in progress";
            case WorldReplacementPrepareError::TypeRegistryMismatch:
                return "destination and replacement Worlds use different type registries";
            case WorldReplacementPrepareError::None:
            case WorldReplacementPrepareError::ActorTypeCatalogMismatch:
            case WorldReplacementPrepareError::InvalidIdentity:
            case WorldReplacementPrepareError::InvalidRegistry:
            case WorldReplacementPrepareError::InvalidAuthoredOrder:
            case WorldReplacementPrepareError::InvalidRoot:
            case WorldReplacementPrepareError::InvalidHierarchy:
            case WorldReplacementPrepareError::UnknownActorType:
            case WorldReplacementPrepareError::CapacityOverflow:
            case WorldReplacementPrepareError::AllocationFailed:
                return "world replacement preparation failed";
            }
            return "world replacement preparation failed";
        }

        class ScopedFlag final
        {
        public:
            explicit ScopedFlag(bool& flag) noexcept
                : m_Flag(flag)
            {
                m_Flag = true;
            }

            ~ScopedFlag() noexcept
            {
                m_Flag = false;
            }

            ScopedFlag(const ScopedFlag&) = delete;
            ScopedFlag& operator=(const ScopedFlag&) = delete;

        private:
            bool& m_Flag;
        };
    }

    WorldActorHandleRemapCollection::WorldActorHandleRemapCollection(
        const WorldActorHandleRemapCollection& other)
    {
        if (other.m_Storage != nullptr)
        {
            m_Storage = Ant::MakeUnique<Storage>(*other.m_Storage);
        }
    }

    WorldActorHandleRemapCollection&
    WorldActorHandleRemapCollection::operator=(
        const WorldActorHandleRemapCollection& other)
    {
        if (this == &other)
        {
            return *this;
        }

        Ant::UniquePtr<Storage> replacement;
        if (other.m_Storage != nullptr)
        {
            replacement = Ant::MakeUnique<Storage>(*other.m_Storage);
        }
        m_Storage = std::move(replacement);
        return *this;
    }

    void WorldActorHandleRemapCollection::reserve(std::size_t capacity)
    {
        if (capacity != 0)
        {
            GetOrCreateStorage().reserve(capacity);
        }
    }

    void WorldActorHandleRemapCollection::push_back(
        WorldActorHandleRemap remap)
    {
        GetOrCreateStorage().push_back(std::move(remap));
    }

    void WorldActorHandleRemapCollection::clear() noexcept
    {
        if (m_Storage != nullptr)
        {
            m_Storage->clear();
        }
    }

    bool WorldActorHandleRemapCollection::empty() const noexcept
    {
        return m_Storage == nullptr || m_Storage->empty();
    }

    std::size_t WorldActorHandleRemapCollection::size() const noexcept
    {
        return m_Storage != nullptr ? m_Storage->size() : 0;
    }

    std::size_t WorldActorHandleRemapCollection::capacity() const noexcept
    {
        return m_Storage != nullptr ? m_Storage->capacity() : 0;
    }

    WorldActorHandleRemap* WorldActorHandleRemapCollection::data()
    {
        return GetOrCreateStorage().data();
    }

    const WorldActorHandleRemap*
    WorldActorHandleRemapCollection::data() const noexcept
    {
        return GetStorage().data();
    }

    WorldActorHandleRemap& WorldActorHandleRemapCollection::front()
    {
        return GetOrCreateStorage().front();
    }

    const WorldActorHandleRemap&
    WorldActorHandleRemapCollection::front() const noexcept
    {
        return GetStorage().front();
    }

    WorldActorHandleRemap& WorldActorHandleRemapCollection::back()
    {
        return GetOrCreateStorage().back();
    }

    const WorldActorHandleRemap&
    WorldActorHandleRemapCollection::back() const noexcept
    {
        return GetStorage().back();
    }

    WorldActorHandleRemap& WorldActorHandleRemapCollection::at(
        std::size_t index)
    {
        return GetOrCreateStorage().at(index);
    }

    const WorldActorHandleRemap& WorldActorHandleRemapCollection::at(
        std::size_t index) const
    {
        return GetStorage().at(index);
    }

    WorldActorHandleRemap& WorldActorHandleRemapCollection::operator[](
        std::size_t index)
    {
        return GetOrCreateStorage()[index];
    }

    const WorldActorHandleRemap&
    WorldActorHandleRemapCollection::operator[](
        std::size_t index) const noexcept
    {
        return GetStorage()[index];
    }

    WorldActorHandleRemapCollection::iterator
    WorldActorHandleRemapCollection::begin()
    {
        return GetOrCreateStorage().begin();
    }

    WorldActorHandleRemapCollection::iterator
    WorldActorHandleRemapCollection::end()
    {
        return GetOrCreateStorage().end();
    }

    WorldActorHandleRemapCollection::const_iterator
    WorldActorHandleRemapCollection::begin() const noexcept
    {
        return GetStorage().begin();
    }

    WorldActorHandleRemapCollection::const_iterator
    WorldActorHandleRemapCollection::end() const noexcept
    {
        return GetStorage().end();
    }

    WorldActorHandleRemapCollection::const_iterator
    WorldActorHandleRemapCollection::cbegin() const noexcept
    {
        return GetStorage().cbegin();
    }

    WorldActorHandleRemapCollection::const_iterator
    WorldActorHandleRemapCollection::cend() const noexcept
    {
        return GetStorage().cend();
    }

    WorldActorHandleRemapCollection::operator Storage&()
    {
        return GetOrCreateStorage();
    }

    WorldActorHandleRemapCollection::operator const Storage&() const noexcept
    {
        return GetStorage();
    }

    WorldActorHandleRemapCollection::Storage&
    WorldActorHandleRemapCollection::GetOrCreateStorage()
    {
        if (m_Storage == nullptr)
        {
            m_Storage = Ant::MakeUnique<Storage>();
        }
        return *m_Storage;
    }

    const WorldActorHandleRemapCollection::Storage&
    WorldActorHandleRemapCollection::GetStorage() const noexcept
    {
        return m_Storage != nullptr
            ? *m_Storage
            : GEmptyWorldActorHandleRemaps;
    }

    WorldReplacementErrorMessage::WorldReplacementErrorMessage(
        const WorldReplacementErrorMessage& other)
        : m_StaticLiteral(other.m_StaticLiteral)
    {
        if (other.m_Storage != nullptr)
        {
            m_Storage = Ant::MakeUnique<std::string>(*other.m_Storage);
            m_StaticLiteral = nullptr;
        }
    }

    WorldReplacementErrorMessage& WorldReplacementErrorMessage::operator=(
        const WorldReplacementErrorMessage& other)
    {
        if (this == &other)
        {
            return *this;
        }

        Ant::UniquePtr<std::string> replacement;
        if (other.m_Storage != nullptr)
        {
            replacement = Ant::MakeUnique<std::string>(*other.m_Storage);
        }
        m_Storage = std::move(replacement);
        m_StaticLiteral = other.m_StaticLiteral;
        return *this;
    }

    WorldReplacementErrorMessage& WorldReplacementErrorMessage::operator=(
        const char* message)
    {
        Ant::UniquePtr<std::string> replacement =
            Ant::MakeUnique<std::string>(message != nullptr ? message : "");
        m_Storage = std::move(replacement);
        m_StaticLiteral = nullptr;
        return *this;
    }

    WorldReplacementErrorMessage& WorldReplacementErrorMessage::operator=(
        std::string message)
    {
        Ant::UniquePtr<std::string> replacement =
            Ant::MakeUnique<std::string>(std::move(message));
        m_Storage = std::move(replacement);
        m_StaticLiteral = nullptr;
        return *this;
    }

    void WorldReplacementErrorMessage::clear() noexcept
    {
        m_Storage.reset();
        m_StaticLiteral = nullptr;
    }

    bool WorldReplacementErrorMessage::empty() const noexcept
    {
        return GetView().empty();
    }

    WorldReplacementErrorMessage::size_type
    WorldReplacementErrorMessage::size() const noexcept
    {
        return GetView().size();
    }

    WorldReplacementErrorMessage::size_type
    WorldReplacementErrorMessage::length() const noexcept
    {
        return GetView().length();
    }

    const char* WorldReplacementErrorMessage::c_str() const noexcept
    {
        if (m_Storage != nullptr)
        {
            return m_Storage->c_str();
        }
        return m_StaticLiteral != nullptr ? m_StaticLiteral : "";
    }

    const char* WorldReplacementErrorMessage::data() const noexcept
    {
        return c_str();
    }

    WorldReplacementErrorMessage::size_type
    WorldReplacementErrorMessage::find(
        std::string_view value,
        size_type position) const noexcept
    {
        return GetView().find(value, position);
    }

    WorldReplacementErrorMessage::size_type
    WorldReplacementErrorMessage::find(
        char value,
        size_type position) const noexcept
    {
        return GetView().find(value, position);
    }

    char WorldReplacementErrorMessage::operator[](
        size_type index) const noexcept
    {
        return GetView()[index];
    }

    WorldReplacementErrorMessage::operator const std::string&() const
    {
        return GetStorage();
    }

    bool operator==(
        const WorldReplacementErrorMessage& left,
        std::string_view right) noexcept
    {
        return left.GetView() == right;
    }

    bool operator==(
        std::string_view left,
        const WorldReplacementErrorMessage& right) noexcept
    {
        return left == right.GetView();
    }

    void WorldReplacementErrorMessage::AssignStaticLiteral(
        const char* message) noexcept
    {
        m_Storage.reset();
        m_StaticLiteral = message;
    }

    std::string_view WorldReplacementErrorMessage::GetView() const noexcept
    {
        if (m_Storage != nullptr)
        {
            return *m_Storage;
        }
        return m_StaticLiteral != nullptr
            ? std::string_view(m_StaticLiteral)
            : std::string_view();
    }

    std::string& WorldReplacementErrorMessage::GetOrCreateStorage() const
    {
        if (m_Storage == nullptr)
        {
            m_Storage = Ant::MakeUnique<std::string>(
                m_StaticLiteral != nullptr ? m_StaticLiteral : "");
        }
        return *m_Storage;
    }

    const std::string& WorldReplacementErrorMessage::GetStorage() const
    {
        return m_Storage != nullptr
            ? *m_Storage
            : (m_StaticLiteral == nullptr
                ? GEmptyWorldReplacementErrorMessage
                : GetOrCreateStorage());
    }

    World::World(WorldLifecycleMode lifecycleMode)
        : m_SceneObjectRegistry(*this)
        , m_PersistentLevel(*this)
        , m_AuthoringSnapshotIdentity(
            AcquireWorldAuthoringSnapshotIdentity())
        , m_LifecycleMode(lifecycleMode)
    {
    }

    World::~World() noexcept
    {
        for (DestructionObserver* observer = m_DestructionObservers;
             observer != nullptr;
             observer = observer->m_Previous)
        {
            observer->m_bWorldAlive = false;
        }
        m_DestructionObservers = nullptr;

        PublicOperationScope operationScope(*this);
        ANT_CHECKF(
            m_ActiveReplacementPermitId == 0,
            "World destroyed while a replacement permit is armed");
        ANT_CHECKF(
            m_ActiveMutationBatchGeneration == 0,
            "World destroyed while a mutation batch is active");
        SceneLifecycleDiagnostics diagnostics;
        EndPlayInternal(&diagnostics);
        m_PersistentLevel.Clear(&diagnostics);
    }

    ActorHandle World::SpawnActor(std::string name)
    {
        PublicOperationScope operationScope(*this);
        CheckCanSpawnActor();
        return SpawnActorInternal(Ant::MakeUnique<Actor>(std::move(name)));
    }

    ActorHandle World::SpawnActorWithId(std::string name, SceneObjectId id)
    {
        PublicOperationScope operationScope(*this);
        CheckCanSpawnActor();
        if (!id.IsValid())
        {
            return {};
        }
        return SpawnActorInternal(
            Ant::MakeUnique<Actor>(std::move(name)),
            id,
            true,
            false);
    }

    ActorHandle World::RestoreActor(std::string name, SceneObjectId id)
    {
        PublicOperationScope operationScope(*this);
        CheckCanSpawnActor();
        if (!id.IsValid())
        {
            return {};
        }
        if (!m_SceneObjectRegistry.BeginRestore(id, SceneObjectKind::Actor))
        {
            return {};
        }
        try
        {
            const ActorHandle handle = SpawnActorInternal(
                Ant::MakeUnique<Actor>(std::move(name)),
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

    ActorHandle World::SpawnActorByType(
        std::string_view reflectedTypeName,
        std::string authoredName)
    {
        PublicOperationScope operationScope(*this);
        CheckCanSpawnActor();
        if (m_ActorTypeCatalog == nullptr)
        {
            return {};
        }
        return SpawnActorInternal(
            m_ActorTypeCatalog->CreateActor(
                reflectedTypeName,
                std::move(authoredName)));
    }

    ActorHandle World::SpawnActorByTypeWithId(
        std::string_view reflectedTypeName,
        std::string authoredName,
        SceneObjectId id)
    {
        PublicOperationScope operationScope(*this);
        CheckCanSpawnActor();
        if (m_ActorTypeCatalog == nullptr || !id.IsValid())
        {
            return {};
        }
        return SpawnActorInternal(
            m_ActorTypeCatalog->CreateDetachedActorShell(
                reflectedTypeName,
                std::move(authoredName)),
            id,
            true,
            false);
    }

    ActorHandle World::RestoreActorByType(
        std::string_view reflectedTypeName,
        std::string authoredName,
        SceneObjectId id)
    {
        PublicOperationScope operationScope(*this);
        CheckCanSpawnActor();
        if (m_ActorTypeCatalog == nullptr
            || !id.IsValid()
            || !m_SceneObjectRegistry.BeginRestore(
                id,
                SceneObjectKind::Actor))
        {
            return {};
        }

        try
        {
            Ant::UniquePtr<Actor> actor =
                m_ActorTypeCatalog->CreateDetachedActorShell(
                reflectedTypeName,
                std::move(authoredName));
            if (actor == nullptr)
            {
                m_SceneObjectRegistry.CancelRestore(
                    id,
                    SceneObjectKind::Actor);
                return {};
            }

            const ActorHandle handle = SpawnActorInternal(
                std::move(actor),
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

    Actor* World::ResolveActor(ActorHandle handle) noexcept
    {
        if (!CanMutateActorStructure())
        {
            return nullptr;
        }
        return m_PersistentLevel.ResolveActor(handle);
    }

    const Actor* World::ResolveActor(ActorHandle handle) const noexcept
    {
        return m_PersistentLevel.ResolveActor(handle);
    }

    ActorComponent* World::ResolveComponent(
        ActorHandle owner,
        ComponentHandle component) noexcept
    {
        Actor* actor = ResolveActor(owner);
        return actor != nullptr ? actor->ResolveComponent(component) : nullptr;
    }

    const ActorComponent* World::ResolveComponent(
        ActorHandle owner,
        ComponentHandle component) const noexcept
    {
        const Actor* actor = ResolveActor(owner);
        return actor != nullptr ? actor->ResolveComponent(component) : nullptr;
    }

    bool World::DestroyActor(ActorHandle handle)
    {
        PublicOperationScope operationScope(*this);
        if (!CanMutateActorStructure())
        {
            return false;
        }
        if (!m_PersistentLevel.DestroyActor(handle))
        {
            return false;
        }
        AdvanceMutationRevision(handle);
        return true;
    }

    void World::ProcessPendingDestroy()
    {
        PublicOperationScope operationScope(*this);
        if (!CanMutateActorStructure())
        {
            return;
        }
        if (m_LifecycleCallbackDepth != 0
            || m_bContentsReplacementInProgress
            || m_bProcessingPendingDestroy)
        {
            m_bPendingDestroyFlushRequested = true;
            return;
        }

        ProcessPendingDestroyInternal(nullptr);
    }

    void World::ProcessPendingDestroyInternal(SceneLifecycleDiagnostics* diagnostics)
    {
        m_bProcessingPendingDestroy = true;
        try
        {
            do
            {
                m_bPendingDestroyFlushRequested = false;
                m_PersistentLevel.ProcessPendingDestroy(diagnostics);
            } while (m_bPendingDestroyFlushRequested);
        }
        catch (...)
        {
            m_bProcessingPendingDestroy = false;
            throw;
        }
        m_bProcessingPendingDestroy = false;
    }

    void World::EndFrame()
    {
        PublicOperationScope operationScope(*this);
        ProcessPendingDestroy();
    }

    void World::BeginPlay()
    {
        PublicOperationScope operationScope(*this);
        if (!CanRunPublicLifecycle())
        {
            return;
        }
        BeginPlayInternal(nullptr);
    }

    void World::BeginPlayInternal(SceneLifecycleDiagnostics* diagnostics)
    {
        if (IsLifecycleDeferred()
            || m_bHasBegunPlay
            || m_LifecycleCallbackDepth != 0
            || m_bEndPlayPending)
        {
            return;
        }

        m_bBeginPlayPending = true;
        {
            ScopedFlag beginPlayTraversalScope(m_bBeginPlayTraversalActive);
            m_PersistentLevel.BeginPlay(diagnostics);
        }
        m_bBeginPlayPending = false;
        m_bHasBegunPlay = true;
    }

    void World::Tick(double deltaSeconds)
    {
        PublicOperationScope operationScope(*this);
        if (!CanRunPublicLifecycle() || !m_bHasBegunPlay)
        {
            return;
        }

        m_PersistentLevel.Tick(deltaSeconds);
    }

    void World::EndPlay()
    {
        PublicOperationScope operationScope(*this);
        if (!CanRunPublicLifecycle())
        {
            return;
        }
        EndPlayInternal(nullptr);
    }

    void World::EndPlayInternal(SceneLifecycleDiagnostics* diagnostics)
    {
        if (m_LifecycleCallbackDepth != 0
            || (!m_bHasBegunPlay
                && !m_bBeginPlayPending
                && !m_bEndPlayPending))
        {
            return;
        }

        if (!m_bEndPlayPending)
        {
            m_bHasBegunPlay = false;
            m_bBeginPlayPending = false;
            m_bEndPlayPending = true;
        }
        m_PersistentLevel.EndPlay(diagnostics);
        m_bEndPlayPending = false;
    }

    WorldReplacementResult World::ReplaceContents(World&& replacement) noexcept
    {
        WorldReplacementPreparation preparation =
            PrepareReplacement(std::move(replacement));
        if (!preparation)
        {
            WorldReplacementResult result;
            result.m_ErrorMessage.AssignStaticLiteral(
                GetLegacyReplacementPrepareErrorMessage(
                    preparation.GetError()));
            return result;
        }

        return CommitPreparedReplacement(
            std::move(preparation.GetValue()));
    }

    const Level& World::GetPersistentLevel() const noexcept
    {
        return m_PersistentLevel;
    }

    std::size_t World::GetActorCount() const noexcept
    {
        return m_PersistentLevel.GetActorCount();
    }

    bool World::IsLifecycleDeferred() const noexcept
    {
        return m_LifecycleMode == WorldLifecycleMode::Deferred
            || m_bLifecycleDispatchSuppressed;
    }

    void World::SetTypeRegistry(const Ant::Reflection::TypeRegistry* registry) noexcept
    {
        PublicOperationScope operationScope(*this);
        if (!CanRebindServices())
        {
            return;
        }
        if (m_TypeRegistry == registry)
        {
            return;
        }

        m_TypeRegistry = registry;
        if (m_ActorTypeCatalog != nullptr
            && (registry == nullptr
                || !m_ActorTypeCatalog->IsFrozenAgainst(*registry)))
        {
            m_ActorTypeCatalog = nullptr;
        }
        AdvanceMutationRevision();
    }

    const Ant::Reflection::TypeRegistry* World::GetTypeRegistry() const noexcept
    {
        return m_TypeRegistry;
    }

    bool World::SetActorTypeCatalog(
        const ActorTypeCatalog* catalog) noexcept
    {
        PublicOperationScope operationScope(*this);
        if (!CanRebindServices())
        {
            return false;
        }
        if (m_ActorTypeCatalog == catalog)
        {
            return true;
        }
        if (catalog != nullptr
            && (m_TypeRegistry == nullptr
                || !catalog->IsFrozenAgainst(*m_TypeRegistry)))
        {
            return false;
        }

        m_ActorTypeCatalog = catalog;
        AdvanceMutationRevision();
        return true;
    }

    const ActorTypeCatalog* World::GetActorTypeCatalog() const noexcept
    {
        return m_ActorTypeCatalog;
    }

    std::uint64_t World::GetMutationRevision() const noexcept
    {
        return m_MutationRevision;
    }

    Ant::Status World::ApplyRelativeTransforms(
        std::uint64_t expectedRevision, std::span<const WorldRelativeTransformEdit> edits)
    {
        if (!CanRunPublicLifecycle() || m_MutationRevision != expectedRevision)
            return Ant::Status::Failure("the World changed or has another publication in progress");

        // A gizmo drag, Undo and Redo normally visit the same ordered IDs. Keep
        // only generational handles for the last large batch. A different World
        // revision discards the shortcut. The component owner, ID and authored
        // value are still checked before any writes, even when handles hit.
        const bool keep = edits.size() >= 64 && edits.size() <= 65536;
        const bool reuse = keep && m_TransformLookupRevision == expectedRevision &&
            m_TransformLookup.size() == edits.size();
        std::vector<TransformLookup> lookup;
        // Preserve the last proven unique order when every generational
        // handle still resolves. Rebuild the hints on the first miss only.
        bool sameOrder = reuse;
        if (keep && !reuse) lookup.reserve(edits.size());
        std::vector<SceneComponent*> targets;
        targets.reserve(edits.size());
        bool hierarchy = false;
        for (const auto& edit : edits)
        {
            const ActorComponent* resolved = nullptr;
            if (reuse)
            {
                const auto& hint = m_TransformLookup[targets.size()];
                if (hint.m_Id == edit.m_Component)
                {
                    const auto* owner = static_cast<const World&>(*this).ResolveActor(hint.m_Owner);
                    if (owner)
                    {
                        const auto* candidate = owner->ResolveComponent(hint.m_Part);
                        if (candidate && candidate->GetOwner() == owner &&
                            candidate->GetSceneObjectId() == edit.m_Component)
                            resolved = candidate;
                    }
                }
            }
            if (!resolved)
            {
                if (sameOrder)
                {
                    sameOrder = false;
                    lookup.reserve(edits.size());
                    lookup.insert(lookup.end(), m_TransformLookup.begin(), m_TransformLookup.begin()+targets.size());
                }
                const auto found = m_SceneObjectRegistry.ResolveComponent(edit.m_Component);
                if (found.IsResolved()) resolved = found.m_Component;
            }
            const auto* component = resolved ? TryGetSceneComponent(*resolved) : nullptr;
            if (!component || !component->CanMutateAuthoredProperty() ||
                !component->GetRelativeTransform().HasSameMatrix(edit.m_Expected))
                return Ant::Status::Failure("the live transform diverged from the document");
            if (!edit.m_Value.IsValid() || edit.m_Value.ToMatrix().ContainsNaN())
                return Ant::Status::Failure("relative transform must have a finite matrix and normalized rotation");
            if (keep && !sameOrder)
                lookup.push_back({edit.m_Component, component->GetOwner()->GetHandle(), component->GetHandle()});
            if (!hierarchy)
                hierarchy = component->GetAttachChildCount() != 0 || dynamic_cast<const BoxColliderComponent*>(component);
            targets.push_back(const_cast<SceneComponent*>(component));
        }
        std::unordered_map<const SceneComponent*, const Ant::Math::Transform*> proposed;
        if (hierarchy)
        {
            proposed.reserve(edits.size());
            for (std::size_t i=0; i<targets.size(); ++i)
                if (!proposed.emplace(targets[i], &edits[i].m_Value).second)
                    return Ant::Status::Failure("each transform must address a distinct component");
        }
        else if (!sameOrder && targets.size() > 1)
        {
            auto distinct = targets;
            std::ranges::sort(distinct, std::less<SceneComponent*>{});
            if (std::adjacent_find(distinct.begin(), distinct.end()) != distinct.end())
                return Ant::Status::Failure("each transform must address a distinct component");
        }

        struct TransformNode
        {
            const SceneComponent* m_Component;
            Ant::Math::Matrix4x4 m_ParentWorld;
        };
        std::vector<TransformNode> pending;
        for (const auto* target : targets)
        {
            if (!hierarchy) break;
            if (target->GetAttachChildCount() == 0 && !dynamic_cast<const BoxColliderComponent*>(target))
                continue;
            // Visit each affected subtree once. An edited ancestor supplies the final
            // matrix for nested edits in the same transaction.
            const auto* parent = target->GetAttachParent();
            auto* ancestor = parent;
            while (ancestor && !proposed.contains(ancestor))
                ancestor = ancestor->GetAttachParent();
            if (ancestor)
                continue;
            pending.push_back({target, parent ? parent->GetWorldTransform().ToMatrixWithScale()
                                              : Ant::Math::Matrix4x4::Identity()});
            while (!pending.empty())
            {
                const auto node = pending.back();
                pending.pop_back();
                const auto next = proposed.find(node.m_Component);
                const auto& transform = next == proposed.end() ? node.m_Component->GetRelativeTransform()
                                                                : *next->second;
                auto worldMatrix = transform.ToMatrixWithScale();
                if (node.m_Component->GetAttachParent())
                    worldMatrix = worldMatrix * node.m_ParentWorld;
                if (const auto* box = dynamic_cast<const BoxColliderComponent*>(node.m_Component);
                    box && box->GetSettings().m_Space == BoxColliderSpace::ComponentLocal)
                {
                    const auto geometry = ResolveBoxCollider(box->GetSettings(), worldMatrix);
                    if (!geometry)
                        return Ant::Status::Failure(FormatBoxColliderDiagnostic(
                            box->GetOwner()->GetSceneObjectId(), box->GetSceneObjectId(), geometry.GetError()));
                }
                for (std::size_t child = 0; child < node.m_Component->GetAttachChildCount(); ++child)
                    pending.push_back({node.m_Component->GetAttachChild(child), worldMatrix});
            }
        }
        // Publishing these built-in values invokes no lifecycle or reflected setters.
        // All target resolution and validation must succeed before the first write.
        for (std::size_t i = 0; i < edits.size(); ++i)
            targets[i]->PublishRelativeTransform(edits[i].m_Value);
        if (!sameOrder) m_TransformLookup.swap(lookup);
        m_TransformLookupRevision = m_MutationRevision;
        return Ant::Status::Success();
    }

    const SceneObjectRegistry& World::GetSceneObjectRegistry() const noexcept
    {
        return m_SceneObjectRegistry;
    }

    bool World::ReserveSceneObjectId(SceneObjectId id) noexcept
    {
        PublicOperationScope operationScope(*this);
        if (!CanMutateActorStructure() || !m_SceneObjectRegistry.Reserve(id))
        {
            return false;
        }
        AdvanceMutationRevision();
        return true;
    }

    bool World::ReleaseSceneObjectIdReservation(SceneObjectId id) noexcept
    {
        PublicOperationScope operationScope(*this);
        if (!CanMutateActorStructure()
            || !m_SceneObjectRegistry.ReleaseReservation(id))
        {
            return false;
        }
        AdvanceMutationRevision();
        return true;
    }

    bool World::IsSceneObjectIdReserved(SceneObjectId id) const noexcept
    {
        return m_SceneObjectRegistry.IsReserved(id);
    }

    ActorHandle World::SpawnActorInternal(
        Ant::UniquePtr<Actor> actor,
        SceneObjectId explicitId,
        bool bHasExplicitId,
        bool bRestore,
        const std::function<void(Actor&)>* beforeActivation,
        const std::function<void(Actor&)>* validateActivation,
        bool deferActivation)
    {
        CheckCanSpawnActor();
        if (!actor || (bHasExplicitId && !explicitId.IsValid()))
        {
            return {};
        }
        if (bHasExplicitId)
        {
            actor->SetSceneObjectId(explicitId);
        }

        const bool bReusedActorSlot =
            !m_PersistentLevel.m_FreeActorSlots.empty();
        const std::uint32_t previousNextFreshGeneration =
            m_PersistentLevel.m_NextFreshActorGeneration;
        const ActorHandle handle = m_PersistentLevel.AddActor(std::move(actor));
        Actor* spawnedActor = m_PersistentLevel.ResolveActor(handle);
        if (spawnedActor == nullptr)
        {
            return handle;
        }

        bool bLifecycleMayHaveObservedHandle = false;
        try
        {
            if (!m_SceneObjectRegistry.RegisterActor(
                    spawnedActor->GetSceneObjectId(),
                    handle,
                    bRestore))
            {
                RollbackUnpublishedActor(
                    handle,
                    bReusedActorSlot,
                    previousNextFreshGeneration);
                return {};
            }
            spawnedActor->m_bSceneObjectRegistered = true;
            if (!spawnedActor->RegisterComponentIdentities())
            {
                RollbackUnpublishedActor(
                    handle,
                    bReusedActorSlot,
                    previousNextFreshGeneration);
                return {};
            }
            if (beforeActivation && *beforeActivation)
            {
                bLifecycleMayHaveObservedHandle = true;
                (*beforeActivation)(*spawnedActor);
            }
            if (!deferActivation && !IsLifecycleDeferred())
            {
                bLifecycleMayHaveObservedHandle |= spawnedActor->GetComponentCount() != 0;
                spawnedActor->RegisterComponents();
            }
            if (!deferActivation && (m_bHasBegunPlay || m_bBeginPlayTraversalActive))
            {
                bLifecycleMayHaveObservedHandle = true;
                spawnedActor->DispatchBeginPlay();
            }
            if (validateActivation && *validateActivation)
            {
                bLifecycleMayHaveObservedHandle = true;
                (*validateActivation)(*spawnedActor);
            }
            if (bRestore
                && !m_SceneObjectRegistry.ConsumeReservation(
                    spawnedActor->GetSceneObjectId(),
                    SceneObjectKind::Actor))
            {
                if (bLifecycleMayHaveObservedHandle)
                {
                    m_PersistentLevel.RollbackAddedActor(handle);
                    AdvanceMutationRevision();
                }
                else
                {
                    RollbackUnpublishedActor(
                        handle,
                        bReusedActorSlot,
                        previousNextFreshGeneration);
                }
                return {};
            }
        }
        catch (...)
        {
            if (bLifecycleMayHaveObservedHandle)
            {
                m_PersistentLevel.RollbackAddedActor(handle);
                AdvanceMutationRevision();
            }
            else
            {
                RollbackUnpublishedActor(
                    handle,
                    bReusedActorSlot,
                    previousNextFreshGeneration);
            }
            throw;
        }

        AdvanceMutationRevision(handle);
        return handle;
    }

    ActorHandle World::SpawnStagedActor(World& staging, ActorHandle handle,
                                       const std::function<void(Actor&)>& beforeActivation,
                                       const std::function<void(Actor&)>& validateActivation)
    {
        PublicOperationScope operationScope(*this);
        CheckCanSpawnActor();
        if (this == &staging || IsLifecycleDeferred() || !staging.IsLifecycleDeferred() ||
            !staging.CanRebindServices() || staging.m_PublicOperationDepth != 0 ||
            staging.GetActorCount() != 1 || m_TypeRegistry != staging.m_TypeRegistry ||
            m_ActorTypeCatalog != staging.m_ActorTypeCatalog)
            return {};
        auto* actor = staging.m_PersistentLevel.ResolveActor(handle);
        if (!actor || actor->IsPendingKill())
            return {};

        actor->UnregisterComponentIdentities();
        staging.m_SceneObjectRegistry.UnregisterActor(actor->GetSceneObjectId(), handle);
        actor->m_bSceneObjectRegistered = false;
        actor->ResetWorldAndHandle();
        auto owned = std::move(staging.m_PersistentLevel.m_ActorSlots[handle.m_Index].m_Actor);
        staging.m_PersistentLevel.m_ActorCount = 0;
        staging.m_bContentsConsumed = true;
        return SpawnActorInternal(std::move(owned), {}, false, false,
                                  &beforeActivation, &validateActivation);
    }

    std::vector<ActorHandle> World::SpawnStagedActors(
        World& staging, const std::function<void(Actor&)>& prepare,
        const std::function<void(Actor&)>& validateActivation)
    {
        PublicOperationScope operationScope(*this);
        CheckCanSpawnActor();
        if (this == &staging || IsLifecycleDeferred() || !staging.IsLifecycleDeferred() ||
            !staging.CanRebindServices() || staging.m_PublicOperationDepth != 0 || m_LifecycleCallbackDepth != 0 ||
            m_TypeRegistry != staging.m_TypeRegistry || m_ActorTypeCatalog != staging.m_ActorTypeCatalog)
            throw std::runtime_error("invalid staging world for additive publication");

        const auto authoredOrder = staging.m_SceneObjectRegistry.GetActorAuthoredOrderSnapshot();
        const auto checkIdentity = [&](SceneObjectId id) {
            if (m_SceneObjectRegistry.m_LiveEntries.contains(id) || m_SceneObjectRegistry.IsReserved(id))
                throw std::runtime_error("additive scene identity collides with live world: " + id.ToString());
        };
        for (const auto id : authoredOrder) checkIdentity(id);
        for (const auto id : staging.m_SceneObjectRegistry.GetComponentAuthoredOrderSnapshot()) checkIdentity(id);

        std::vector<ActorHandle> published;
        published.reserve(authoredOrder.size());
        try
        {
            for (const auto id : authoredOrder)
            {
                const auto resolved = staging.m_SceneObjectRegistry.ResolveActor(id);
                if (!resolved.IsResolved())
                    throw std::runtime_error("additive staged actor is missing: " + id.ToString());
                const auto handle = resolved.m_Actor->GetHandle();
                auto& slot = staging.m_PersistentLevel.m_ActorSlots[handle.m_Index];
                slot.m_Actor->UnregisterComponentIdentities();
                staging.m_SceneObjectRegistry.UnregisterActor(id, handle);
                slot.m_Actor->m_bSceneObjectRegistered = false;
                slot.m_Actor->ResetWorldAndHandle();
                --staging.m_PersistentLevel.m_ActorCount;
                auto added = SpawnActorInternal(std::move(slot.m_Actor), {}, false, false, nullptr, nullptr, true);
                if (!added.IsValid())
                    throw std::runtime_error("could not attach additive actor: " + id.ToString());
                published.push_back(added);
            }
            staging.m_bContentsConsumed = true;

            for (const auto handle : published)
                if (prepare) prepare(*m_PersistentLevel.ResolveActor(handle));
            for (const auto handle : published)
            {
                auto& actor = *m_PersistentLevel.ResolveActor(handle);
                actor.RegisterComponents();
                if (m_bHasBegunPlay || m_bBeginPlayTraversalActive) actor.DispatchBeginPlay();
                if (validateActivation) validateActivation(actor);
            }
        }
        catch (...)
        {
            for (auto it = published.rbegin(); it != published.rend(); ++it)
                m_PersistentLevel.RollbackAddedActor(*it);
            AdvanceMutationRevision();
            throw;
        }
        return published;
    }

    void World::RollbackUnpublishedActor(
        ActorHandle handle,
        bool bReusedSlot,
        std::uint32_t previousNextFreshGeneration) noexcept
    {
        m_PersistentLevel.RollbackAddedActor(handle);
        if (bReusedSlot)
        {
            m_PersistentLevel.m_ActorSlots[handle.m_Index].m_Generation =
                handle.m_Generation;
            return;
        }

        m_PersistentLevel.m_FreeActorSlots.pop_back();
        m_PersistentLevel.m_ActorSlots.pop_back();
        m_PersistentLevel.m_NextFreshActorGeneration =
            previousNextFreshGeneration;
    }

    bool World::CanMutateActorStructure() const noexcept
    {
        if (m_bReplacementSourceInFlight
            || m_bContentsConsumed
            || m_CandidateDiscardDepth != 0
            || m_ActiveReplacementPermitId != 0
            || m_ActiveMutationBatchGeneration != 0)
        {
            return false;
        }
        if (m_ReplacementPhase == ReplacementPhase::Idle)
        {
            return !m_bContentsReplacementInProgress;
        }
        return (m_ReplacementPhase == ReplacementPhase::RetiringCallbacks
                || m_ReplacementPhase
                    == ReplacementPhase::ActivatingCallbacks)
            && m_LifecycleCallbackDepth != 0;
    }

    bool World::CanRebindServices() const noexcept
    {
        return CanMutateActorStructure()
            && m_ReplacementPhase == ReplacementPhase::Idle
            && m_MutationBatchPhase == MutationBatchPhase::Idle
            && !m_bContentsReplacementInProgress;
    }

    bool World::CanMutateAuthoredProperty() const noexcept
    {
        if (m_ActiveMutationBatchGeneration != 0
            || m_MutationBatchPhase != MutationBatchPhase::Idle)
        {
            return false;
        }
        return CanMutateActorStructure();
    }

    const WorldChangeJournal& World::GetChangeJournal() const
    {
        if (!m_ChangeJournal)
            m_ChangeJournal = Ant::MakeUnique<WorldChangeJournal>(m_AuthoringSnapshotIdentity);
        return *m_ChangeJournal;
    }

    void World::RecordSceneChange(ActorHandle actor) noexcept
    {
        if (m_ChangeJournal) m_ChangeJournal->Record(actor);
    }

    void World::NotifySerializedAuthoredPropertyChanged(ActorHandle actor) noexcept
    {
        if (m_LifecycleMode == WorldLifecycleMode::Deferred)
        {
            return;
        }
        AdvanceMutationRevision(actor);
    }

    bool World::CanRunPublicLifecycle() const noexcept
    {
        return !m_bReplacementSourceInFlight
            && !m_bContentsConsumed
            && m_CandidateDiscardDepth == 0
            && m_ActiveReplacementPermitId == 0
            && m_ActiveMutationBatchGeneration == 0
            && m_ReplacementPhase == ReplacementPhase::Idle
            && m_MutationBatchPhase == MutationBatchPhase::Idle
            && !m_bContentsReplacementInProgress
            && m_LifecycleCallbackDepth == 0;
    }

    bool World::CanInvokePublicVisitor() const noexcept
    {
        if (m_CandidateDiscardDepth != 0
            || m_ActiveReplacementPermitId != 0)
        {
            return false;
        }
        if (m_ReplacementPhase == ReplacementPhase::Idle)
        {
            return true;
        }
        return (m_ReplacementPhase == ReplacementPhase::RetiringCallbacks
                || m_ReplacementPhase
                    == ReplacementPhase::ActivatingCallbacks)
            && m_LifecycleCallbackDepth != 0;
    }

    void World::AdvanceMutationRevision(ActorHandle actor) noexcept
    {
        ANT_CHECKF(
            m_ActiveReplacementPermitId == 0
                && m_ActiveMutationBatchGeneration == 0,
            "World mutation bypassed an armed publication gate");
        if (m_ReplacementPhase == ReplacementPhase::ActivatingCallbacks)
        {
            m_bAuthoredMutationDuringActivation = true;
        }
        RecordSceneChange(actor);
        ++m_MutationRevision;
        if (m_MutationRevision == 0)
        {
            m_MutationRevision = 1;
        }
    }

    void World::CheckCanSpawnActor() const
    {
        if (!CanMutateActorStructure())
        {
            throw std::logic_error(
                "cannot spawn actors in a frozen or consumed World");
        }
    }
}
