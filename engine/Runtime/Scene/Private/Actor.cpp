#include "Actor.h"

#include <utility>

namespace Ant::Scene
{
    Actor::Actor(std::string name)
        : m_Name(std::move(name))
        , m_DebugLabel(m_Name)
    {
    }

    Actor::~Actor()
    {
        Shutdown();
    }

    const std::string& Actor::GetName() const noexcept
    {
        return m_Name;
    }

    const std::string& Actor::GetDebugLabel() const noexcept
    {
        return m_DebugLabel;
    }

    void Actor::SetDebugLabel(std::string debugLabel)
    {
        m_DebugLabel = std::move(debugLabel);
    }

    World* Actor::GetWorld() noexcept
    {
        return m_World;
    }

    const World* Actor::GetWorld() const noexcept
    {
        return m_World;
    }

    ActorHandle Actor::GetHandle() const noexcept
    {
        return m_Handle;
    }

    bool Actor::IsPendingKill() const noexcept
    {
        return m_bPendingKill;
    }

    std::size_t Actor::GetComponentCount() const noexcept
    {
        return m_Components.size();
    }

    void Actor::SetWorldAndHandle(World* world, ActorHandle handle) noexcept
    {
        m_World = world;
        m_Handle = handle;
        m_bPendingKill = false;
    }

    void Actor::ResetWorldAndHandle() noexcept
    {
        m_World = nullptr;
        m_Handle = {};
        m_bPendingKill = false;
    }

    void Actor::MarkPendingKill() noexcept
    {
        m_bPendingKill = true;
    }

    void Actor::RegisterComponents()
    {
        for (std::size_t componentIndex = 0; componentIndex < m_Components.size(); ++componentIndex)
        {
            if (ActorComponent* component = m_Components[componentIndex].get())
            {
                component->DispatchRegister();
            }
        }
    }

    void Actor::DispatchBeginPlay()
    {
        if (m_bPendingKill || m_bHasBegunPlay)
        {
            return;
        }

        m_bHasBegunPlay = true;
        OnBeginPlay();
        const std::size_t componentCount = m_Components.size();
        for (std::size_t componentIndex = 0; componentIndex < componentCount; ++componentIndex)
        {
            if (ActorComponent* component = m_Components[componentIndex].get())
            {
                component->DispatchOwnerBeginPlay();
            }
        }
    }

    void Actor::DispatchEndPlay()
    {
        if (!m_bHasBegunPlay)
        {
            return;
        }

        m_bHasBegunPlay = false;

        const std::size_t componentCount = m_Components.size();
        for (std::size_t componentIndex = 0; componentIndex < componentCount; ++componentIndex)
        {
            if (ActorComponent* component = m_Components[componentIndex].get())
            {
                component->DispatchOwnerEndPlay();
            }
        }
        OnEndPlay();
    }

    void Actor::Shutdown()
    {
        DispatchEndPlay();

        for (std::size_t componentIndex = 0; componentIndex < m_Components.size(); ++componentIndex)
        {
            if (ActorComponent* component = m_Components[componentIndex].get())
            {
                component->DispatchUnregister();
                component->ResetOwnerAndHandle();
            }
        }
        m_Components.clear();

        ResetWorldAndHandle();
    }
}
