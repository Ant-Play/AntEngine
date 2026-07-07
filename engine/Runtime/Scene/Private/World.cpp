#include "World.h"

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
        return SpawnActorInternal(std::make_unique<Actor>(std::move(name)));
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

    const Level& World::GetPersistentLevel() const noexcept
    {
        return m_PersistentLevel;
    }

    std::size_t World::GetActorCount() const noexcept
    {
        return m_PersistentLevel.GetActorCount();
    }

    ActorHandle World::SpawnActorInternal(std::unique_ptr<Actor> actor)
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
