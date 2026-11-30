#include "ScriptComponent.h"

#include "Actor.h"
#include "ScriptBackend.h"
#include "TypeRegistry.h"
#include "World.h"

#include <utility>

namespace Ant::Script
{
    void ScriptComponent::SetScriptName(std::string scriptName)
    {
        (void)SetScriptNameConcrete(scriptName, false);
    }

    bool ScriptComponent::SetScriptNameConcrete(
        std::string& scriptName,
        bool bPrepared) noexcept
    {
        if (bPrepared
                ? !IsPreparedAuthoredPropertyClaimed()
                : !CanMutateAuthoredProperty())
        {
            return false;
        }
        if (!bPrepared && m_ScriptName == scriptName)
        {
            return false;
        }
        m_ScriptName.swap(scriptName);
        NotifySerializedAuthoredPropertyChanged();
        return true;
    }

    bool ScriptComponent::CapturePreparedScriptNameAuthorization(
        const void* target,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        const Ant::Reflection::PropertyValue& currentValue,
        std::uint64_t& authorizationIdentity,
        std::uint64_t& candidateAssociation)
    {
        return CapturePreparedAuthoredPropertyAuthorization(
            target,
            property,
            currentValue,
            authorizationIdentity,
            candidateAssociation);
    }

    bool ScriptComponent::ApplyPreparedScriptName(
        void* target,
        std::string&& value,
        const Ant::Reflection::FrozenPropertyIdentity& property,
        std::uint64_t authorizationIdentity,
        std::uint64_t candidateAssociation) noexcept
    {
        if (!ClaimPreparedAuthoredPropertyAuthorization(
                target,
                property,
                authorizationIdentity,
                candidateAssociation))
        {
            return false;
        }
        return static_cast<ScriptComponent*>(target)
            ->SetScriptNameConcrete(value, true);
    }

    const std::string& ScriptComponent::GetScriptName() const noexcept
    {
        return m_ScriptName;
    }

    void ScriptComponent::SetRegistry(const Ant::Reflection::TypeRegistry* registry) noexcept
    {
        m_Registry = registry;
    }

    void ScriptComponent::SetBackend(Ant::SharedPtr<IScriptBackend> backend)
    {
        if (backend == m_Backend)
        {
            return;
        }

        // A teardown callback may install another backend through its context.
        const auto previous = m_Backend;
        OnOwnerEndPlay();
        if (m_Backend != previous)
        {
            return;
        }
        OnUnregister();
        if (m_Backend != previous)
        {
            return;
        }
        m_Backend = std::move(backend);
        if (IsRegistered())
        {
            OnRegister();
        }
    }

    void ScriptComponent::OnRegister()
    {
        if (m_Backend != nullptr && !m_bCreated)
        {
            if (auto context = CreateContext())
            {
                EnsureBackendCreated(*context);
            }
        }
    }

    const ScriptDiagnostics& ScriptComponent::GetDiagnostics() const noexcept
    {
        return m_Diagnostics;
    }

    void ScriptComponent::OnUnregister()
    {
        const auto backend = m_Backend;
        if (backend != nullptr && std::exchange(m_bCreated, false))
        {
            if (Ant::UniquePtr<ScriptContext> context = CreateContext())
            {
                backend->OnDestroy(*context);
            }
        }
    }

    void ScriptComponent::OnOwnerBeginPlay()
    {
        if (!IsActive())
        {
            return;
        }

        if (m_Backend == nullptr)
        {
            AddMissingBackendDiagnostic();
            return;
        }

        Ant::UniquePtr<ScriptContext> context = CreateContext();
        if (context == nullptr)
        {
            return;
        }

        BeginBackendPlay(*context);
    }

    void ScriptComponent::OnOwnerTick(double deltaSeconds)
    {
        if (!IsActive() || m_Backend == nullptr)
        {
            return;
        }

        Ant::UniquePtr<ScriptContext> context = CreateContext(false);
        if (context == nullptr || !BeginBackendPlay(*context))
        {
            return;
        }

        const auto backend = m_Backend;
        backend->OnTick(*context, deltaSeconds);
    }

    void ScriptComponent::OnOwnerEndPlay()
    {
        const auto backend = m_Backend;
        if (backend == nullptr || !std::exchange(m_bBegunPlay, false))
        {
            return;
        }

        Ant::UniquePtr<ScriptContext> context = CreateContext();
        if (context == nullptr)
        {
            return;
        }

        backend->OnEndPlay(*context);
    }

    bool ScriptComponent::EnsureBackendCreated(ScriptContext& context)
    {
        if (m_bCreated)
        {
            return true;
        }
        const auto backend = m_Backend;
        m_bCreated = true;
        try
        {
            backend->OnCreate(context);
        }
        catch (...)
        {
            if (m_Backend == backend)
            {
                m_bCreated = false;
            }
            throw;
        }
        return m_Backend == backend && m_bCreated;
    }

    bool ScriptComponent::BeginBackendPlay(ScriptContext& context)
    {
        if (!EnsureBackendCreated(context) || !IsActive())
        {
            return false;
        }
        if (m_bBegunPlay)
        {
            return true;
        }
        const auto backend = m_Backend;
        m_bBegunPlay = true;
        try
        {
            backend->OnBeginPlay(context);
        }
        catch (...)
        {
            if (m_Backend == backend)
            {
                m_bBegunPlay = false;
            }
            throw;
        }
        return m_Backend == backend && m_bBegunPlay && IsActive();
    }

    Ant::UniquePtr<ScriptContext> ScriptComponent::CreateContext(bool reportErrors)
    {
        const Ant::Scene::Actor* owner = GetOwner();
        const Ant::Reflection::TypeRegistry* registry = m_Registry;
        if (registry == nullptr && owner != nullptr && owner->GetWorld() != nullptr)
        {
            registry = owner->GetWorld()->GetTypeRegistry();
        }
        if (registry == nullptr)
        {
            if (reportErrors)
            {
                m_Diagnostics.AddError("script component has no reflection registry");
            }
            return nullptr;
        }

        if (GetOwner() == nullptr)
        {
            if (reportErrors)
            {
                m_Diagnostics.AddError("script component has no owning actor");
            }
            return nullptr;
        }

        return Ant::MakeUnique<ScriptContext>(m_ScriptName, *this, *registry, m_Diagnostics);
    }

    void ScriptComponent::AddMissingBackendDiagnostic()
    {
        m_Diagnostics.AddError("script component '" + m_ScriptName + "' has no backend");
    }
}
