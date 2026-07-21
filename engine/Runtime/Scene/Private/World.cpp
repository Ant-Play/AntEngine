#include "World.h"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <utility>

namespace Ant::Scene
{
    namespace
    {
        void SetReplacementErrorNoThrow(
            WorldReplacementResult& result,
            const char* message) noexcept
        {
            try
            {
                result.m_ErrorMessage = message;
            }
            catch (...)
            {
                result.m_ErrorMessage.clear();
            }
        }

        std::size_t AddCapacityOrThrow(std::size_t left, std::size_t right)
        {
            if (right > std::numeric_limits<std::size_t>::max() - left)
            {
                throw std::length_error("world lifecycle warning capacity overflow");
            }
            return left + right;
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

    World::World(WorldLifecycleMode lifecycleMode)
        : m_PersistentLevel(*this)
        , m_LifecycleMode(lifecycleMode)
    {
    }

    World::~World() noexcept
    {
        SceneLifecycleDiagnostics diagnostics;
        EndPlayInternal(&diagnostics);
        m_PersistentLevel.Clear(&diagnostics);
    }

    ActorHandle World::SpawnActor(std::string name)
    {
        CheckCanSpawnActor();
        return SpawnActorInternal(Ant::MakeUnique<Actor>(std::move(name)));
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

    bool World::DestroyActor(ActorHandle handle)
    {
        if (!CanMutateActorStructure())
        {
            return false;
        }
        return m_PersistentLevel.DestroyActor(handle);
    }

    void World::ProcessPendingDestroy()
    {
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
        ProcessPendingDestroy();
    }

    void World::BeginPlay()
    {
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
        if (!m_bHasBegunPlay)
        {
            return;
        }

        m_PersistentLevel.Tick(deltaSeconds);
    }

    void World::EndPlay()
    {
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
        WorldReplacementResult result;
        if (this == &replacement)
        {
            SetReplacementErrorNoThrow(result, "cannot replace a World with itself");
            return result;
        }
        if (m_bReplacementSourceInFlight || m_bContentsConsumed)
        {
            SetReplacementErrorNoThrow(
                result,
                "cannot replace contents of a frozen or consumed World");
            return result;
        }
        if (m_bContentsReplacementInProgress)
        {
            SetReplacementErrorNoThrow(
                result,
                "cannot replace a World while another replacement is in progress");
            return result;
        }
        if (m_LifecycleCallbackDepth != 0)
        {
            SetReplacementErrorNoThrow(
                result,
                "cannot replace a World during a lifecycle callback");
            return result;
        }
        if (m_LifecycleMode == WorldLifecycleMode::Deferred)
        {
            SetReplacementErrorNoThrow(
                result,
                "cannot publish into a lifecycle-deferred World");
            return result;
        }
        if (m_bLifecycleDispatchSuppressed)
        {
            SetReplacementErrorNoThrow(
                result,
                "cannot replace a World during lifecycle retirement");
            return result;
        }
        if (replacement.m_LifecycleMode != WorldLifecycleMode::Deferred)
        {
            SetReplacementErrorNoThrow(
                result,
                "replacement World must use deferred lifecycle");
            return result;
        }
        if (replacement.m_bReplacementSourceInFlight
            || replacement.m_bContentsConsumed)
        {
            SetReplacementErrorNoThrow(
                result,
                "replacement World is already in flight or consumed");
            return result;
        }
        if (m_TypeRegistry != nullptr
            && replacement.m_TypeRegistry != nullptr
            && m_TypeRegistry != replacement.m_TypeRegistry)
        {
            SetReplacementErrorNoThrow(
                result,
                "destination and replacement Worlds use different type registries");
            return result;
        }

        ScopedFlag sourceInFlight(replacement.m_bReplacementSourceInFlight);

        const bool bResumePlay = m_bHasBegunPlay || m_bBeginPlayPending;
        const Ant::Reflection::TypeRegistry* const publishedTypeRegistry =
            m_TypeRegistry != nullptr ? m_TypeRegistry : replacement.m_TypeRegistry;
        bool bReplacementHasPendingDestroy = false;

        try
        {
            const std::size_t publishedSlotCount = std::max(
                m_PersistentLevel.m_ActorSlots.size(),
                replacement.m_PersistentLevel.m_ActorSlots.size());
            replacement.m_PersistentLevel.EnsureActorRecycleCapacity(
                publishedSlotCount);
            replacement.m_PersistentLevel.m_ActorSlots.resize(publishedSlotCount);
            replacement.m_PersistentLevel.m_FreeActorSlots.clear();
            result.m_HandleRemaps.reserve(
                replacement.m_PersistentLevel.m_ActorCount);

            const std::size_t warningCapacity = AddCapacityOrThrow(
                m_PersistentLevel.GetLifecycleWarningCapacity(),
                replacement.m_PersistentLevel.GetLifecycleWarningCapacity());
            result.m_LifecycleDiagnostics.Reserve(warningCapacity);

            for (std::uint32_t slotIndex = 0;
                 slotIndex < replacement.m_PersistentLevel.m_ActorSlots.size();
                 ++slotIndex)
            {
                Level::ActorSlot& slot =
                    replacement.m_PersistentLevel.m_ActorSlots[slotIndex];
                const ActorHandle stagingHandle(slotIndex, slot.m_Generation);

                if (slot.m_Actor != nullptr)
                {
                    bReplacementHasPendingDestroy =
                        bReplacementHasPendingDestroy
                        || slot.m_Actor->IsPendingKill();
                    result.m_HandleRemaps.push_back(WorldActorHandleRemap{
                        .m_StagingHandle = stagingHandle,
                        .m_PublishedHandle = ActorHandle(slotIndex, slot.m_Generation),
                    });
                }
                else
                {
                    replacement.m_PersistentLevel.m_FreeActorSlots.push_back(slotIndex);
                }
            }
        }
        catch (...)
        {
            result.m_HandleRemaps.clear();
            SetReplacementErrorNoThrow(
                result,
                "world replacement preparation failed");
            return result;
        }

        result.m_bPublished = true;
        replacement.m_bContentsConsumed = true;
        m_bContentsReplacementInProgress = true;
        // Retirement callbacks may mutate the old World. Keep actors and
        // components created by those callbacks lifecycle-silent so retired
        // resources cannot overlap the replacement's activation.
        m_bLifecycleDispatchSuppressed = true;
        EndPlayInternal(&result.m_LifecycleDiagnostics);
        m_PersistentLevel.UnregisterComponents(&result.m_LifecycleDiagnostics);

        std::size_t remapIndex = 0;
        for (std::uint32_t slotIndex = 0;
             slotIndex < replacement.m_PersistentLevel.m_ActorSlots.size();
             ++slotIndex)
        {
            Level::ActorSlot& slot =
                replacement.m_PersistentLevel.m_ActorSlots[slotIndex];
            if (slotIndex < m_PersistentLevel.m_ActorSlots.size())
            {
                slot.m_Generation =
                    m_PersistentLevel.m_ActorSlots[slotIndex].m_Generation;
                Level::AdvanceGeneration(slot.m_Generation);
            }

            if (slot.m_Actor != nullptr)
            {
                result.m_HandleRemaps[remapIndex].m_PublishedHandle =
                    ActorHandle(slotIndex, slot.m_Generation);
                ++remapIndex;
            }
        }

        using std::swap;
        swap(m_PersistentLevel.m_ActorSlots, replacement.m_PersistentLevel.m_ActorSlots);
        swap(m_PersistentLevel.m_FreeActorSlots, replacement.m_PersistentLevel.m_FreeActorSlots);
        swap(m_PersistentLevel.m_ActorCount, replacement.m_PersistentLevel.m_ActorCount);

        for (std::uint32_t slotIndex = 0;
             slotIndex < m_PersistentLevel.m_ActorSlots.size();
             ++slotIndex)
        {
            Level::ActorSlot& slot = m_PersistentLevel.m_ActorSlots[slotIndex];
            if (slot.m_Actor != nullptr)
            {
                const ActorHandle publishedHandle(slotIndex, slot.m_Generation);
                slot.m_Actor->SetWorldAndHandle(
                    this,
                    publishedHandle);
            }
        }
        if (bReplacementHasPendingDestroy)
        {
            m_bPendingDestroyFlushRequested = true;
        }

        m_TypeRegistry = publishedTypeRegistry;
        m_bLifecycleDispatchSuppressed = false;
        m_PersistentLevel.RegisterComponents(&result.m_LifecycleDiagnostics);
        if (bResumePlay)
        {
            BeginPlayInternal(&result.m_LifecycleDiagnostics);
        }
        replacement.m_PersistentLevel.Clear(&result.m_LifecycleDiagnostics);
        if (m_bPendingDestroyFlushRequested)
        {
            ProcessPendingDestroyInternal(&result.m_LifecycleDiagnostics);
        }
        m_bContentsReplacementInProgress = false;
        return result;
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
        m_TypeRegistry = registry;
    }

    const Ant::Reflection::TypeRegistry* World::GetTypeRegistry() const noexcept
    {
        return m_TypeRegistry;
    }

    ActorHandle World::SpawnActorInternal(Ant::UniquePtr<Actor> actor)
    {
        CheckCanSpawnActor();

        const ActorHandle handle = m_PersistentLevel.AddActor(std::move(actor));
        Actor* spawnedActor = m_PersistentLevel.ResolveActor(handle);
        if (spawnedActor == nullptr)
        {
            return handle;
        }

        try
        {
            if (!IsLifecycleDeferred())
            {
                spawnedActor->RegisterComponents();
            }
            if (m_bHasBegunPlay || m_bBeginPlayTraversalActive)
            {
                spawnedActor->DispatchBeginPlay();
            }
        }
        catch (...)
        {
            m_PersistentLevel.RollbackAddedActor(handle);
            throw;
        }

        return handle;
    }

    bool World::CanMutateActorStructure() const noexcept
    {
        return !m_bReplacementSourceInFlight && !m_bContentsConsumed;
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
