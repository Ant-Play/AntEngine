#include "ActorComponent.h"

namespace Ant::Scene
{
    ActorComponent::~ActorComponent() = default;

    Actor* ActorComponent::GetOwner() noexcept
    {
        return m_Owner;
    }

    const Actor* ActorComponent::GetOwner() const noexcept
    {
        return m_Owner;
    }

    ComponentHandle ActorComponent::GetHandle() const noexcept
    {
        return m_Handle;
    }

    bool ActorComponent::IsActive() const noexcept
    {
        return m_bActive;
    }

    void ActorComponent::SetActive(bool bActive) noexcept
    {
        m_bActive = bActive;
    }

    void ActorComponent::SetOwnerAndHandle(Actor* owner, ComponentHandle handle) noexcept
    {
        m_Owner = owner;
        m_Handle = handle;
    }

    void ActorComponent::ResetOwnerAndHandle() noexcept
    {
        m_Owner = nullptr;
        m_Handle = {};
    }

    void ActorComponent::DispatchRegister()
    {
        if (m_bRegistered)
        {
            return;
        }

        m_bRegistered = true;
        OnRegister();
    }

    void ActorComponent::DispatchUnregister()
    {
        DispatchOwnerEndPlay();

        if (!m_bRegistered)
        {
            return;
        }

        OnUnregister();
        m_bRegistered = false;
    }

    void ActorComponent::DispatchOwnerBeginPlay()
    {
        if (m_bOwnerBegunPlay)
        {
            return;
        }

        m_bOwnerBegunPlay = true;
        OnOwnerBeginPlay();
    }

    void ActorComponent::DispatchOwnerTick(double deltaSeconds)
    {
        if (!m_bOwnerBegunPlay)
        {
            return;
        }

        OnOwnerTick(deltaSeconds);
    }

    void ActorComponent::DispatchOwnerEndPlay()
    {
        if (!m_bOwnerBegunPlay)
        {
            return;
        }

        OnOwnerEndPlay();
        m_bOwnerBegunPlay = false;
    }
}
