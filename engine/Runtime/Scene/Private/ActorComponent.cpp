#include "ActorComponent.h"

#include "Actor.h"
#include "Misc/Guid.h"
#include "SceneLifecycle.h"
#include "PreparedAuthoredPropertyAccess.h"
#include "PreparedSceneObjectReferenceAccessBridge.h"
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

    ActorComponent::ActorComponent()
        : m_SceneObjectId(SceneObjectId::Create(Ant::Guid::NewGuid()).GetValue())
    {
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

    const SceneObjectId& ActorComponent::GetSceneObjectId() const noexcept
    {
        return m_SceneObjectId;
    }

    bool ActorComponent::IsActive() const noexcept
    {
        return m_bActive;
    }

    void ActorComponent::SetActive(bool bActive) noexcept
    {
        (void)SetActiveConcrete(bActive, false);
    }

    bool ActorComponent::SetActiveConcrete(
        bool bActive,
        bool bPrepared) noexcept
    {
        if (bPrepared
                ? !IsPreparedAuthoredPropertyClaimed()
                : !CanMutateAuthoredProperty())
        {
            return false;
        }
        if (!bPrepared && m_bActive == bActive)
        {
            return false;
        }
        m_bActive = bActive;
        NotifySerializedAuthoredPropertyChanged();
        return true;
    }

    bool ActorComponent::CanMutateAuthoredProperty() const noexcept
    {
        if (m_bMutationBatchStructuralSeal)
        {
            return false;
        }
        const World* const world =
            m_Owner != nullptr ? m_Owner->GetWorld() : nullptr;
        return world == nullptr || world->CanMutateAuthoredProperty();
    }

    void ActorComponent::NotifySerializedAuthoredPropertyChanged() noexcept
    {
        if (m_Owner != nullptr)
        {
            m_Owner->NotifySerializedAuthoredPropertyChanged();
        }
    }

    void ActorComponent::NotifyDerivedComponentChanged() noexcept
    {
        if (m_Owner && m_Owner->m_World && m_Owner->m_bSceneObjectRegistered)
            m_Owner->m_World->RecordSceneChange(m_Owner->GetHandle());
    }

    bool ActorComponent::CapturePreparedAuthoredPropertyAuthorization(
        const void* target,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        const Ant::Reflection::PropertyValue& currentValue,
        std::uint64_t& authorizationIdentity,
        std::uint64_t& candidateAssociation)
    {
        return PreparedAuthoredPropertyAccess::CaptureComponentAuthorization(
            target,
            property,
            currentValue,
            authorizationIdentity,
            candidateAssociation);
    }

    bool ActorComponent::ClaimPreparedAuthoredPropertyAuthorization(
        void* target,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        std::uint64_t authorizationIdentity,
        std::uint64_t candidateAssociation) noexcept
    {
        return PreparedAuthoredPropertyAccess::ClaimComponentAuthorization(
            target,
            property,
            authorizationIdentity,
            candidateAssociation) != nullptr;
    }

    bool ActorComponent::IsPreparedAuthoredPropertyClaimed() const noexcept
    {
        return PreparedAuthoredPropertyAccess::IsClaimedComponent(*this);
    }

    bool ActorComponent::CapturePreparedReferenceAuthorization(
        const void* target, const Ant::Reflection::FrozenPropertyIdentity& property,
        SceneObjectId expectedTarget, std::uint64_t& identity, std::uint64_t& context)
    {
        return PreparedSceneObjectReferenceAccessBridge::CaptureAuthorization(
            target, property, expectedTarget, identity, context);
    }

    bool ActorComponent::ClaimPreparedReferenceAuthorization(
        const void* target, const Ant::Reflection::FrozenPropertyIdentity& property,
        SceneObjectId expectedTarget, std::uint64_t identity, std::uint64_t context,
        PreparedSceneObjectReferenceOperation operation) noexcept
    {
        return PreparedSceneObjectReferenceAccessBridge::ClaimOwnerAuthorization(
            target, property, expectedTarget, identity, context, operation) != nullptr;
    }

    void ActorComponent::SetSceneObjectId(SceneObjectId id) noexcept
    {
        m_SceneObjectId = id;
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

    void ActorComponent::MutationBatchDispatch(SceneLifecycleStage action)
    {
        World* const world = m_Owner != nullptr
            ? m_Owner->GetWorld()
            : nullptr;
        World::LifecycleCallbackScope lifecycleScope(world);
        switch (action)
        {
        case SceneLifecycleStage::ComponentRegister:
            OnRegister();
            m_bRegistered = true;
            break;
        case SceneLifecycleStage::ComponentUnregister:
            m_bRegistered = false;
            OnUnregister();
            break;
        case SceneLifecycleStage::ComponentBeginPlay:
            OnOwnerBeginPlay();
            m_bOwnerBegunPlay = true;
            break;
        case SceneLifecycleStage::ComponentEndPlay:
            m_bOwnerBegunPlay = false;
            OnOwnerEndPlay();
            break;
        case SceneLifecycleStage::ActorBeginPlay:
        case SceneLifecycleStage::ActorEndPlay:
            break;
        }
    }

    void ActorComponent::MutationBatchInvokeLegacyInverse(
        SceneLifecycleStage action)
    {
        World* const world = m_Owner != nullptr
            ? m_Owner->GetWorld()
            : nullptr;
        World::LifecycleCallbackScope lifecycleScope(world);
        switch (action)
        {
        case SceneLifecycleStage::ComponentRegister:
            OnUnregister();
            break;
        case SceneLifecycleStage::ComponentUnregister:
            OnRegister();
            break;
        case SceneLifecycleStage::ComponentBeginPlay:
            OnOwnerEndPlay();
            break;
        case SceneLifecycleStage::ComponentEndPlay:
            OnOwnerBeginPlay();
            break;
        case SceneLifecycleStage::ActorBeginPlay:
        case SceneLifecycleStage::ActorEndPlay:
            break;
        }
    }
}
