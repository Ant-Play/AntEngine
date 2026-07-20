#pragma once

#include "ActorHandle.h"

namespace Ant::Scene
{
    class Actor;
    class SceneLifecycleDiagnostics;

    class ActorComponent
    {
    public:
        ActorComponent() = default;
        virtual ~ActorComponent() noexcept;

        ActorComponent(const ActorComponent&) = delete;
        ActorComponent& operator=(const ActorComponent&) = delete;
        ActorComponent(ActorComponent&&) = delete;
        ActorComponent& operator=(ActorComponent&&) = delete;

        Actor* GetOwner() noexcept;
        const Actor* GetOwner() const noexcept;
        ComponentHandle GetHandle() const noexcept;

        bool IsActive() const noexcept;
        void SetActive(bool bActive) noexcept;

    protected:
        virtual void OnRegister() {}
        virtual void OnUnregister() {}
        virtual void OnOwnerBeginPlay() {}
        virtual void OnOwnerTick(double deltaSeconds) { (void)deltaSeconds; }
        virtual void OnOwnerEndPlay() {}

    private:
        friend class Actor;

        void SetOwnerAndHandle(Actor* owner, ComponentHandle handle) noexcept;
        void ResetOwnerAndHandle() noexcept;
        void DispatchRegister(SceneLifecycleDiagnostics* diagnostics = nullptr) noexcept;
        void DispatchUnregister(SceneLifecycleDiagnostics* diagnostics = nullptr) noexcept;
        void DispatchOwnerBeginPlay(SceneLifecycleDiagnostics* diagnostics = nullptr) noexcept;
        void DispatchOwnerTick(double deltaSeconds);
        void DispatchOwnerEndPlay(SceneLifecycleDiagnostics* diagnostics = nullptr) noexcept;

        Actor* m_Owner = nullptr;
        ComponentHandle m_Handle;
        bool m_bActive = true;
        bool m_bRegistered = false;
        bool m_bOwnerBegunPlay = false;
    };
}
