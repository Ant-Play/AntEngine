#include "ActorComponent.h"

#include "Actor.h"
#include "SceneLifecycle.h"
#include "World.h"

namespace Ant::Scene
{
    namespace
    {
        void AddComponentLifecycleWarning(
            SceneLifecycleDiagnostics* diagnostics,
            SceneLifecycleStage stage,
            const ActorComponent& component) noexcept
        {
            if (diagnostics == nullptr)
            {
                return;
            }

            const Actor* owner = component.GetOwner();
            diagnostics->Add(SceneLifecycleWarning{
                .m_Stage = stage,
                .m_ActorHandle = owner != nullptr ? owner->GetHandle() : ActorHandle{},
                .m_ComponentHandle = component.GetHandle(),
            });
        }
    }

    ActorComponent::~ActorComponent() noexcept = default;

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

    void ActorComponent::DispatchRegister(SceneLifecycleDiagnostics* diagnostics)
    {
        if (m_bRegistered)
        {
            return;
        }

        World* world = m_Owner != nullptr ? m_Owner->GetWorld() : nullptr;
        World::LifecycleCallbackScope lifecycleScope(world);
        if (diagnostics == nullptr)
        {
            OnRegister();
            m_bRegistered = true;
            return;
        }

        try
        {
            OnRegister();
            m_bRegistered = true;
        }
        catch (...)
        {
            AddComponentLifecycleWarning(
                diagnostics,
                SceneLifecycleStage::ComponentRegister,
                *this);
        }
    }

    void ActorComponent::DispatchUnregister(SceneLifecycleDiagnostics* diagnostics)
    {
        DispatchOwnerEndPlay(diagnostics);

        if (!m_bRegistered)
        {
            return;
        }

        m_bRegistered = false;
        World* world = m_Owner != nullptr ? m_Owner->GetWorld() : nullptr;
        World::LifecycleCallbackScope lifecycleScope(world);
        if (diagnostics == nullptr)
        {
            OnUnregister();
            return;
        }

        try
        {
            OnUnregister();
        }
        catch (...)
        {
            AddComponentLifecycleWarning(
                diagnostics,
                SceneLifecycleStage::ComponentUnregister,
                *this);
        }
    }

    void ActorComponent::DispatchOwnerBeginPlay(SceneLifecycleDiagnostics* diagnostics)
    {
        if (!m_bRegistered || m_bOwnerBegunPlay)
        {
            return;
        }

        World* world = m_Owner != nullptr ? m_Owner->GetWorld() : nullptr;
        World::LifecycleCallbackScope lifecycleScope(world);
        if (diagnostics == nullptr)
        {
            OnOwnerBeginPlay();
            m_bOwnerBegunPlay = true;
            return;
        }

        try
        {
            OnOwnerBeginPlay();
            m_bOwnerBegunPlay = true;
        }
        catch (...)
        {
            AddComponentLifecycleWarning(
                diagnostics,
                SceneLifecycleStage::ComponentBeginPlay,
                *this);
        }
    }

    void ActorComponent::DispatchOwnerTick(double deltaSeconds)
    {
        if (!m_bOwnerBegunPlay)
        {
            return;
        }

        World* world = m_Owner != nullptr ? m_Owner->GetWorld() : nullptr;
        World::LifecycleCallbackScope lifecycleScope(world);
        OnOwnerTick(deltaSeconds);
    }

    void ActorComponent::DispatchOwnerEndPlay(SceneLifecycleDiagnostics* diagnostics)
    {
        if (!m_bOwnerBegunPlay)
        {
            return;
        }

        m_bOwnerBegunPlay = false;
        World* world = m_Owner != nullptr ? m_Owner->GetWorld() : nullptr;
        World::LifecycleCallbackScope lifecycleScope(world);
        if (diagnostics == nullptr)
        {
            OnOwnerEndPlay();
            return;
        }

        try
        {
            OnOwnerEndPlay();
        }
        catch (...)
        {
            AddComponentLifecycleWarning(
                diagnostics,
                SceneLifecycleStage::ComponentEndPlay,
                *this);
        }
    }
}
