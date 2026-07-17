#include "Level.h"

#include "World.h"

#include <utility>

namespace Ant::Scene
{
    Level::Level(World& world) noexcept
        : m_World(world)
    {
    }

    Level::~Level()
    {
        Clear();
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
            slotIndex = static_cast<std::uint32_t>(m_ActorSlots.size());
            m_ActorSlots.emplace_back();
        }

        ActorSlot& slot = m_ActorSlots[slotIndex];
        const ActorHandle handle(slotIndex, slot.m_Generation);
        actor->SetWorldAndHandle(&m_World, handle);
        Actor* actorPtr = actor.get();
        slot.m_Actor = std::move(actor);
        ++m_ActorCount;
        actorPtr->RegisterComponents();
        return handle;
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

    void Level::ProcessPendingDestroy()
    {
        for (std::uint32_t slotIndex = 0; slotIndex < m_ActorSlots.size(); ++slotIndex)
        {
            ActorSlot& slot = m_ActorSlots[slotIndex];
            if (slot.m_Actor == nullptr || !slot.m_Actor->IsPendingKill())
            {
                continue;
            }

            Actor* actor = slot.m_Actor.get();
            actor->Shutdown();

            ActorSlot& refreshedSlot = m_ActorSlots[slotIndex];
            refreshedSlot.m_Actor.reset();
            AdvanceGeneration(refreshedSlot.m_Generation);
            m_FreeActorSlots.push_back(slotIndex);
            --m_ActorCount;
        }
    }

    void Level::BeginPlay()
    {
        const std::size_t actorSlotCount = m_ActorSlots.size();
        for (std::size_t slotIndex = 0; slotIndex < actorSlotCount; ++slotIndex)
        {
            if (Actor* actor = m_ActorSlots[slotIndex].m_Actor.get();
                actor != nullptr && !actor->IsPendingKill())
            {
                actor->DispatchBeginPlay();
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

    void Level::EndPlay()
    {
        const std::size_t actorSlotCount = m_ActorSlots.size();
        for (std::size_t slotIndex = 0; slotIndex < actorSlotCount; ++slotIndex)
        {
            if (Actor* actor = m_ActorSlots[slotIndex].m_Actor.get())
            {
                actor->DispatchEndPlay();
            }
        }
    }

    void Level::RegisterComponents()
    {
        for (ActorSlot& slot : m_ActorSlots)
        {
            if (slot.m_Actor != nullptr && !slot.m_Actor->IsPendingKill())
            {
                slot.m_Actor->RegisterComponents();
            }
        }
    }

    void Level::UnregisterComponents()
    {
        for (ActorSlot& slot : m_ActorSlots)
        {
            if (slot.m_Actor != nullptr)
            {
                slot.m_Actor->UnregisterComponents();
            }
        }
    }

    void Level::Clear()
    {
        m_FreeActorSlots.clear();

        for (std::uint32_t slotIndex = 0; slotIndex < m_ActorSlots.size(); ++slotIndex)
        {
            ActorSlot& slot = m_ActorSlots[slotIndex];
            if (slot.m_Actor != nullptr)
            {
                Actor* actor = slot.m_Actor.get();
                actor->Shutdown();

                ActorSlot& refreshedSlot = m_ActorSlots[slotIndex];
                refreshedSlot.m_Actor.reset();
                AdvanceGeneration(refreshedSlot.m_Generation);
            }

            m_FreeActorSlots.push_back(slotIndex);
        }

        m_ActorCount = 0;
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
