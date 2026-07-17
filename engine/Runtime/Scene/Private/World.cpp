#include "World.h"

#include <algorithm>
#include <utility>

namespace Ant::Scene
{
    World::World()
        : m_PersistentLevel(*this)
    {
    }

    World::~World()
    {
        EndPlay();
        m_PersistentLevel.Clear();
    }

    ActorHandle World::SpawnActor(std::string name)
    {
        return SpawnActorInternal(Ant::MakeUnique<Actor>(std::move(name)));
    }

    Actor* World::ResolveActor(ActorHandle handle) noexcept
    {
        return m_PersistentLevel.ResolveActor(handle);
    }

    const Actor* World::ResolveActor(ActorHandle handle) const noexcept
    {
        return m_PersistentLevel.ResolveActor(handle);
    }

    bool World::DestroyActor(ActorHandle handle)
    {
        return m_PersistentLevel.DestroyActor(handle);
    }

    void World::ProcessPendingDestroy()
    {
        m_PersistentLevel.ProcessPendingDestroy();
    }

    void World::EndFrame()
    {
        ProcessPendingDestroy();
    }

    void World::BeginPlay()
    {
        if (m_bHasBegunPlay)
        {
            return;
        }

        m_bHasBegunPlay = true;
        m_PersistentLevel.BeginPlay();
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
        if (!m_bHasBegunPlay)
        {
            return;
        }

        m_PersistentLevel.EndPlay();
        m_bHasBegunPlay = false;
    }

    std::vector<WorldActorHandleRemap> World::ReplaceContents(World&& replacement)
    {
        if (this == &replacement)
        {
            return {};
        }

        const bool bResumePlay = m_bHasBegunPlay;
        EndPlay();
        replacement.EndPlay();
        m_PersistentLevel.UnregisterComponents();
        replacement.m_PersistentLevel.UnregisterComponents();

        using std::swap;
        swap(m_PersistentLevel.m_ActorSlots, replacement.m_PersistentLevel.m_ActorSlots);
        swap(m_PersistentLevel.m_FreeActorSlots, replacement.m_PersistentLevel.m_FreeActorSlots);
        swap(m_PersistentLevel.m_ActorCount, replacement.m_PersistentLevel.m_ActorCount);

        const std::size_t publishedSlotCount = std::max(
            m_PersistentLevel.m_ActorSlots.size(),
            replacement.m_PersistentLevel.m_ActorSlots.size());
        m_PersistentLevel.m_ActorSlots.resize(publishedSlotCount);
        m_PersistentLevel.m_FreeActorSlots.clear();

        std::vector<WorldActorHandleRemap> handleRemaps;
        handleRemaps.reserve(m_PersistentLevel.m_ActorCount);
        for (std::uint32_t slotIndex = 0;
             slotIndex < m_PersistentLevel.m_ActorSlots.size();
             ++slotIndex)
        {
            Level::ActorSlot& slot = m_PersistentLevel.m_ActorSlots[slotIndex];
            const ActorHandle stagingHandle(slotIndex, slot.m_Generation);
            if (slotIndex < replacement.m_PersistentLevel.m_ActorSlots.size())
            {
                slot.m_Generation =
                    replacement.m_PersistentLevel.m_ActorSlots[slotIndex].m_Generation;
                Level::AdvanceGeneration(slot.m_Generation);
            }

            if (slot.m_Actor != nullptr)
            {
                const ActorHandle publishedHandle(slotIndex, slot.m_Generation);
                slot.m_Actor->SetWorldAndHandle(
                    this,
                    publishedHandle);
                handleRemaps.push_back(WorldActorHandleRemap{
                    .m_StagingHandle = stagingHandle,
                    .m_PublishedHandle = publishedHandle,
                });
            }
            else
            {
                m_PersistentLevel.m_FreeActorSlots.push_back(slotIndex);
            }
        }

        replacement.m_PersistentLevel.Clear();
        m_PersistentLevel.RegisterComponents();
        if (bResumePlay)
        {
            BeginPlay();
        }
        return handleRemaps;
    }

    const Level& World::GetPersistentLevel() const noexcept
    {
        return m_PersistentLevel;
    }

    std::size_t World::GetActorCount() const noexcept
    {
        return m_PersistentLevel.GetActorCount();
    }

    ActorHandle World::SpawnActorInternal(Ant::UniquePtr<Actor> actor)
    {
        const ActorHandle handle = m_PersistentLevel.AddActor(std::move(actor));
        if (m_bHasBegunPlay)
        {
            if (Actor* spawnedActor = m_PersistentLevel.ResolveActor(handle))
            {
                spawnedActor->DispatchBeginPlay();
            }
        }

        return handle;
    }
}
