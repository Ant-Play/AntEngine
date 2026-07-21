#include "Level.h"

#include "SceneLifecycle.h"
#include "World.h"

#include <limits>
#include <utility>

namespace Ant::Scene
{
    Level::Level(World& world) noexcept
        : m_World(world)
    {
    }

    Level::~Level() noexcept
    {
        SceneLifecycleDiagnostics diagnostics;
        Clear(&diagnostics);
    }

    ActorHandle Level::AddActor(Ant::UniquePtr<Actor> actor)
    {
        if (!actor)
        {
            return {};
        }

        std::uint32_t slotIndex = 0;
        if (!m_FreeActorSlots.empty())
        {
            slotIndex = m_FreeActorSlots.back();
            m_FreeActorSlots.pop_back();
        }
        else
        {
            EnsureActorRecycleCapacity(m_ActorSlots.size() + 1);
            slotIndex = static_cast<std::uint32_t>(m_ActorSlots.size());
            m_ActorSlots.emplace_back();
            m_ActorSlots.back().m_Generation = m_NextFreshActorGeneration;
            AdvanceGeneration(m_NextFreshActorGeneration);
        }

        ActorSlot& slot = m_ActorSlots[slotIndex];
        const ActorHandle handle(slotIndex, slot.m_Generation);
        actor->SetWorldAndHandle(&m_World, handle);
        slot.m_Actor = std::move(actor);
        ++m_ActorCount;
        return handle;
    }

    void Level::RollbackAddedActor(ActorHandle handle) noexcept
    {
        if (!handle.IsValid() || handle.m_Index >= m_ActorSlots.size())
        {
            return;
        }

        ActorSlot& slot = m_ActorSlots[handle.m_Index];
        if (slot.m_Generation != handle.m_Generation || slot.m_Actor == nullptr)
        {
            return;
        }

        SceneLifecycleDiagnostics diagnostics;
        slot.m_Actor->Shutdown(&diagnostics);

        ActorSlot& refreshedSlot = m_ActorSlots[handle.m_Index];
        refreshedSlot.m_Actor.reset();
        AdvanceGeneration(refreshedSlot.m_Generation);
        m_FreeActorSlots.push_back(handle.m_Index);
        --m_ActorCount;
    }

    Actor* Level::ResolveActor(ActorHandle handle) noexcept
    {
        if (!handle.IsValid() || handle.m_Index >= m_ActorSlots.size())
        {
            return nullptr;
        }

        ActorSlot& slot = m_ActorSlots[handle.m_Index];
        if (slot.m_Generation != handle.m_Generation)
        {
            return nullptr;
        }

        return slot.m_Actor.get();
    }

    const Actor* Level::ResolveActor(ActorHandle handle) const noexcept
    {
        if (!handle.IsValid() || handle.m_Index >= m_ActorSlots.size())
        {
            return nullptr;
        }

        const ActorSlot& slot = m_ActorSlots[handle.m_Index];
        if (slot.m_Generation != handle.m_Generation)
        {
            return nullptr;
        }

        return slot.m_Actor.get();
    }

    bool Level::DestroyActor(ActorHandle handle)
    {
        Actor* actor = ResolveActor(handle);
        if (actor == nullptr || actor->IsPendingKill())
        {
            return false;
        }

        actor->MarkPendingKill();
        return true;
    }

    void Level::ProcessPendingDestroy(SceneLifecycleDiagnostics* diagnostics)
    {
        for (std::uint32_t slotIndex = 0; slotIndex < m_ActorSlots.size(); ++slotIndex)
        {
            ActorSlot& slot = m_ActorSlots[slotIndex];
            if (slot.m_Actor == nullptr || !slot.m_Actor->IsPendingKill())
            {
                continue;
            }

            Actor* actor = slot.m_Actor.get();
            actor->Shutdown(diagnostics);

            ActorSlot& refreshedSlot = m_ActorSlots[slotIndex];
            refreshedSlot.m_Actor.reset();
            AdvanceGeneration(refreshedSlot.m_Generation);
            m_FreeActorSlots.push_back(slotIndex);
            --m_ActorCount;
        }
    }

    void Level::BeginPlay(SceneLifecycleDiagnostics* diagnostics)
    {
        const std::size_t actorSlotCount = m_ActorSlots.size();
        for (std::size_t slotIndex = 0; slotIndex < actorSlotCount; ++slotIndex)
        {
            if (Actor* actor = m_ActorSlots[slotIndex].m_Actor.get();
                actor != nullptr && !actor->IsPendingKill())
            {
                actor->DispatchBeginPlay(diagnostics);
            }
        }
    }

    void Level::Tick(double deltaSeconds)
    {
        const std::size_t actorSlotCount = m_ActorSlots.size();
        for (std::size_t slotIndex = 0; slotIndex < actorSlotCount; ++slotIndex)
        {
            if (Actor* actor = m_ActorSlots[slotIndex].m_Actor.get();
                actor != nullptr && !actor->IsPendingKill())
            {
                actor->DispatchTick(deltaSeconds);
            }
        }
    }

    void Level::EndPlay(SceneLifecycleDiagnostics* diagnostics)
    {
        const std::size_t actorSlotCount = m_ActorSlots.size();
        for (std::size_t slotIndex = 0; slotIndex < actorSlotCount; ++slotIndex)
        {
            if (Actor* actor = m_ActorSlots[slotIndex].m_Actor.get())
            {
                actor->DispatchEndPlay(diagnostics);
            }
        }
    }

    void Level::RegisterComponents(SceneLifecycleDiagnostics* diagnostics)
    {
        const std::size_t actorSlotCount = m_ActorSlots.size();
        for (std::size_t slotIndex = 0; slotIndex < actorSlotCount; ++slotIndex)
        {
            Actor* actor = m_ActorSlots[slotIndex].m_Actor.get();
            if (actor != nullptr && !actor->IsPendingKill())
            {
                actor->RegisterComponents(diagnostics);
            }
        }
    }

    void Level::UnregisterComponents(SceneLifecycleDiagnostics* diagnostics)
    {
        const std::size_t actorSlotCount = m_ActorSlots.size();
        for (std::size_t slotIndex = 0; slotIndex < actorSlotCount; ++slotIndex)
        {
            Actor* actor = m_ActorSlots[slotIndex].m_Actor.get();
            if (actor != nullptr)
            {
                actor->UnregisterComponents(diagnostics);
            }
        }
    }

    void Level::Clear(SceneLifecycleDiagnostics* diagnostics)
    {
        m_FreeActorSlots.clear();

        for (std::uint32_t slotIndex = 0; slotIndex < m_ActorSlots.size(); ++slotIndex)
        {
            ActorSlot& slot = m_ActorSlots[slotIndex];
            if (slot.m_Actor != nullptr)
            {
                Actor* actor = slot.m_Actor.get();
                actor->Shutdown(diagnostics);

                ActorSlot& refreshedSlot = m_ActorSlots[slotIndex];
                refreshedSlot.m_Actor.reset();
                AdvanceGeneration(refreshedSlot.m_Generation);
            }

        }

        m_ActorSlots.clear();
        m_ActorCount = 0;
    }

    std::size_t Level::GetLifecycleWarningCapacity() const noexcept
    {
        constexpr std::size_t maxValue = std::numeric_limits<std::size_t>::max();
        std::size_t capacity = 0;
        for (const ActorSlot& slot : m_ActorSlots)
        {
            if (slot.m_Actor == nullptr)
            {
                continue;
            }

            if (capacity == maxValue)
            {
                return maxValue;
            }
            ++capacity;

            const std::size_t componentCount = slot.m_Actor->GetComponentCount();
            if (componentCount > (maxValue - capacity) / 2)
            {
                return maxValue;
            }
            capacity += componentCount * 2;
        }
        return capacity;
    }

    void Level::EnsureActorRecycleCapacity(std::size_t requiredSlotCount)
    {
        if (m_FreeActorSlots.capacity() < requiredSlotCount)
        {
            m_FreeActorSlots.reserve(requiredSlotCount);
        }
    }

    std::size_t Level::GetActorCount() const noexcept
    {
        return m_ActorCount;
    }

    void Level::AdvanceGeneration(std::uint32_t& generation) noexcept
    {
        ++generation;
        if (generation == 0)
        {
            generation = 1;
        }
    }
}
