#pragma once

#include "ActorComponent.h"
#include "ActorHandle.h"
#include "Math/Transform.h"
#include "Misc/Assert.h"
#include "Templates/UniquePtr.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace Ant::Scene
{
    class SceneComponent;
    class SceneLifecycleDiagnostics;
    class World;

    class Actor
    {
    public:
        explicit Actor(std::string name);
        virtual ~Actor() noexcept;

        Actor(const Actor&) = delete;
        Actor& operator=(const Actor&) = delete;
        Actor(Actor&&) = delete;
        Actor& operator=(Actor&&) = delete;

        const std::string& GetName() const noexcept;
        const std::string& GetDebugLabel() const noexcept;
        void SetDebugLabel(std::string debugLabel);

        World* GetWorld() noexcept;
        const World* GetWorld() const noexcept;
        ActorHandle GetHandle() const noexcept;
        bool IsPendingKill() const noexcept;
        SceneComponent* GetRootComponent() noexcept;
        const SceneComponent* GetRootComponent() const noexcept;
        void SetRootComponent(SceneComponent* rootComponent);
        Ant::Math::Transform GetActorTransform() const;
        void SetActorTransform(const Ant::Math::Transform& transform);
        Ant::Math::Vector3 GetActorLocation() const;
        void SetActorLocation(const Ant::Math::Vector3& location);

        template <typename TComponent, typename... TArgs>
        TComponent& AddComponent(TArgs&&... args)
        {
            static_assert(std::is_base_of_v<ActorComponent, TComponent>, "TComponent must derive from ActorComponent");
            ANT_CHECKF(!m_bPendingKill, "Cannot add component to pending kill actor '{}'", m_Name);

            auto component = Ant::MakeUnique<TComponent>(std::forward<TArgs>(args)...);
            TComponent& componentRef = *component;
            const ComponentHandle handle(
                static_cast<std::uint32_t>(m_Components.size()),
                1);

            componentRef.SetOwnerAndHandle(this, handle);
            m_Components.emplace_back(std::move(component));
            if (ShouldDispatchLifecycleImmediately())
            {
                componentRef.DispatchRegister();
                if (m_bHasBegunPlay)
                {
                    componentRef.DispatchOwnerBeginPlay();
                }
            }

            return componentRef;
        }

        ActorComponent* AddComponent(Ant::UniquePtr<ActorComponent> component);

        template <typename TComponent>
        TComponent* GetComponent() noexcept
        {
            static_assert(std::is_base_of_v<ActorComponent, TComponent>, "TComponent must derive from ActorComponent");

            for (const Ant::UniquePtr<ActorComponent>& component : m_Components)
            {
                if (TComponent* typedComponent = dynamic_cast<TComponent*>(component.get()))
                {
                    return typedComponent;
                }
            }

            return nullptr;
        }

        template <typename TComponent>
        const TComponent* GetComponent() const noexcept
        {
            static_assert(std::is_base_of_v<ActorComponent, TComponent>, "TComponent must derive from ActorComponent");

            for (const Ant::UniquePtr<ActorComponent>& component : m_Components)
            {
                if (const TComponent* typedComponent = dynamic_cast<const TComponent*>(component.get()))
                {
                    return typedComponent;
                }
            }

            return nullptr;
        }

        template <typename TVisitor>
        void ForEachComponent(TVisitor&& visitor) const
        {
            for (const Ant::UniquePtr<ActorComponent>& component : m_Components)
            {
                if (component != nullptr)
                {
                    visitor(static_cast<const ActorComponent&>(*component));
                }
            }
        }

        template <typename TVisitor>
        void ForEachComponent(TVisitor&& visitor)
        {
            for (Ant::UniquePtr<ActorComponent>& component : m_Components)
            {
                if (component != nullptr)
                {
                    visitor(static_cast<ActorComponent&>(*component));
                }
            }
        }

        std::size_t GetComponentCount() const noexcept;

    protected:
        virtual void OnBeginPlay() {}
        virtual void OnEndPlay() {}

    private:
        friend class Level;
        friend class World;

        void SetWorldAndHandle(World* world, ActorHandle handle) noexcept;
        void ResetWorldAndHandle() noexcept;
        void MarkPendingKill() noexcept;
        [[nodiscard]] bool ShouldDispatchLifecycleImmediately() const noexcept;
        void RegisterComponents(SceneLifecycleDiagnostics* diagnostics = nullptr) noexcept;
        void UnregisterComponents(SceneLifecycleDiagnostics* diagnostics = nullptr) noexcept;
        void DispatchBeginPlay(SceneLifecycleDiagnostics* diagnostics = nullptr) noexcept;
        void DispatchTick(double deltaSeconds);
        void DispatchEndPlay(SceneLifecycleDiagnostics* diagnostics = nullptr) noexcept;
        void Shutdown(SceneLifecycleDiagnostics* diagnostics = nullptr) noexcept;

        std::string m_Name;
        std::string m_DebugLabel;
        World* m_World = nullptr;
        ActorHandle m_Handle;
        std::vector<Ant::UniquePtr<ActorComponent>> m_Components;
        SceneComponent* m_RootComponent = nullptr;
        bool m_bPendingKill = false;
        bool m_bHasBegunPlay = false;
    };
}
