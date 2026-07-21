#include "Actor.h"

#include "SceneComponent.h"
#include "SceneLifecycle.h"
#include "World.h"

#include <stdexcept>
#include <utility>

namespace Ant::Scene
{
    namespace
    {
        void AddActorLifecycleWarning(
            SceneLifecycleDiagnostics* diagnostics,
            SceneLifecycleStage stage,
            const Actor& actor) noexcept
        {
            if (diagnostics == nullptr)
            {
                return;
            }

            diagnostics->Add(SceneLifecycleWarning{
                .m_Stage = stage,
                .m_ActorHandle = actor.GetHandle(),
                .m_ComponentHandle = {},
            });
        }
    }

    Actor::Actor(std::string name)
        : m_Name(std::move(name))
        , m_DebugLabel(m_Name)
    {
    }

    Actor::~Actor() noexcept
    {
        SceneLifecycleDiagnostics diagnostics;
        Shutdown(&diagnostics);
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

    SceneComponent* Actor::GetRootComponent() noexcept
    {
        return m_RootComponent;
    }

    const SceneComponent* Actor::GetRootComponent() const noexcept
    {
        return m_RootComponent;
    }

    void Actor::SetRootComponent(SceneComponent* rootComponent)
    {
        if (rootComponent == nullptr)
        {
            m_RootComponent = nullptr;
            return;
        }

        ANT_CHECKF(rootComponent->GetOwner() == this, "Cannot set a root SceneComponent owned by another actor");

        rootComponent->DetachFromParent();
        m_RootComponent = rootComponent;
    }

    Ant::Math::Transform Actor::GetActorTransform() const
    {
        if (m_RootComponent == nullptr)
        {
            return Ant::Math::Transform::Identity();
        }

        return m_RootComponent->GetWorldTransform();
    }

    void Actor::SetActorTransform(const Ant::Math::Transform& transform)
    {
        if (m_RootComponent == nullptr)
        {
            return;
        }

        m_RootComponent->SetRelativeTransform(transform);
    }

    Ant::Math::Vector3 Actor::GetActorLocation() const
    {
        if (m_RootComponent == nullptr)
        {
            return Ant::Math::Vector3::Zero();
        }

        return m_RootComponent->GetWorldLocation();
    }

    void Actor::SetActorLocation(const Ant::Math::Vector3& location)
    {
        if (m_RootComponent == nullptr)
        {
            return;
        }

        m_RootComponent->SetRelativeLocation(location);
    }

    ActorComponent* Actor::AddComponent(Ant::UniquePtr<ActorComponent> component)
    {
        CheckCanMutateStructure();
        if (!component)
        {
            return nullptr;
        }

        ANT_CHECKF(!m_bPendingKill, "Cannot add component to pending kill actor '{}'", m_Name);

        ActorComponent* componentPtr = component.get();
        const ComponentHandle handle(
            static_cast<std::uint32_t>(m_Components.size()),
            1);

        componentPtr->SetOwnerAndHandle(this, handle);
        m_Components.emplace_back(std::move(component));
        if (ShouldDispatchLifecycleImmediately())
        {
            componentPtr->DispatchRegister();
            if (m_bHasBegunPlay)
            {
                try
                {
                    componentPtr->DispatchOwnerBeginPlay();
                }
                catch (...)
                {
                    SceneLifecycleDiagnostics cleanupDiagnostics;
                    componentPtr->DispatchUnregister(&cleanupDiagnostics);
                    throw;
                }
            }
        }

        return componentPtr;
    }

    std::size_t Actor::GetComponentCount() const noexcept
    {
        return m_Components.size();
    }

    void Actor::SetWorldAndHandle(World* world, ActorHandle handle) noexcept
    {
        m_World = world;
        m_Handle = handle;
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

    void Actor::CheckCanMutateStructure() const
    {
        if (m_World != nullptr && !m_World->CanMutateActorStructure())
        {
            throw std::logic_error(
                "cannot add components while the owning World is frozen or consumed");
        }
    }

    bool Actor::ShouldDispatchLifecycleImmediately() const noexcept
    {
        return m_World != nullptr
            && m_Handle.IsValid()
            && !m_World->IsLifecycleDeferred();
    }

    void Actor::RegisterComponents(SceneLifecycleDiagnostics* diagnostics)
    {
        for (std::size_t componentIndex = 0; componentIndex < m_Components.size(); ++componentIndex)
        {
            if (ActorComponent* component = m_Components[componentIndex].get())
            {
                component->DispatchRegister(diagnostics);
            }
        }
    }

    void Actor::UnregisterComponents(SceneLifecycleDiagnostics* diagnostics)
    {
        for (std::size_t componentIndex = 0; componentIndex < m_Components.size(); ++componentIndex)
        {
            if (ActorComponent* component = m_Components[componentIndex].get())
            {
                component->DispatchUnregister(diagnostics);
            }
        }
    }

    void Actor::DispatchBeginPlay(SceneLifecycleDiagnostics* diagnostics)
    {
        if (m_bPendingKill || m_bEndPlayPending)
        {
            return;
        }

        if (!m_bHasBegunPlay)
        {
            if (diagnostics == nullptr)
            {
                World* world = m_World;
                World::LifecycleCallbackScope lifecycleScope(world);
                OnBeginPlay();
                m_bHasBegunPlay = true;
            }
            else
            {
                try
                {
                    World* world = m_World;
                    World::LifecycleCallbackScope lifecycleScope(world);
                    OnBeginPlay();
                    m_bHasBegunPlay = true;
                }
                catch (...)
                {
                    AddActorLifecycleWarning(
                        diagnostics,
                        SceneLifecycleStage::ActorBeginPlay,
                        *this);
                    return;
                }
            }
        }

        const std::size_t componentCount = m_Components.size();
        for (std::size_t componentIndex = 0; componentIndex < componentCount; ++componentIndex)
        {
            if (ActorComponent* component = m_Components[componentIndex].get())
            {
                component->DispatchOwnerBeginPlay(diagnostics);
            }
        }
    }

    void Actor::DispatchTick(double deltaSeconds)
    {
        if (m_bPendingKill || !m_bHasBegunPlay)
        {
            return;
        }

        const std::size_t componentCount = m_Components.size();
        for (std::size_t componentIndex = 0; componentIndex < componentCount; ++componentIndex)
        {
            if (ActorComponent* component = m_Components[componentIndex].get())
            {
                component->DispatchOwnerTick(deltaSeconds);
            }
        }
    }

    void Actor::DispatchEndPlay(SceneLifecycleDiagnostics* diagnostics)
    {
        if (!m_bHasBegunPlay && !m_bEndPlayPending)
        {
            return;
        }

        if (!m_bEndPlayPending)
        {
            m_bHasBegunPlay = false;
            m_bEndPlayPending = true;
        }

        const std::size_t componentCount = m_Components.size();
        for (std::size_t componentIndex = 0; componentIndex < componentCount; ++componentIndex)
        {
            if (ActorComponent* component = m_Components[componentIndex].get())
            {
                component->DispatchOwnerEndPlay(diagnostics);
            }
        }

        m_bEndPlayPending = false;

        if (diagnostics == nullptr)
        {
            World* world = m_World;
            World::LifecycleCallbackScope lifecycleScope(world);
            OnEndPlay();
        }
        else
        {
            try
            {
                World* world = m_World;
                World::LifecycleCallbackScope lifecycleScope(world);
                OnEndPlay();
            }
            catch (...)
            {
                AddActorLifecycleWarning(
                    diagnostics,
                    SceneLifecycleStage::ActorEndPlay,
                    *this);
            }
        }
    }

    void Actor::Shutdown(SceneLifecycleDiagnostics* diagnostics)
    {
        DispatchEndPlay(diagnostics);
        UnregisterComponents(diagnostics);

        m_RootComponent = nullptr;

        for (std::size_t componentIndex = 0; componentIndex < m_Components.size(); ++componentIndex)
        {
            if (ActorComponent* component = m_Components[componentIndex].get())
            {
                component->ResetOwnerAndHandle();
            }
        }
        m_Components.clear();

        ResetWorldAndHandle();
    }
}
