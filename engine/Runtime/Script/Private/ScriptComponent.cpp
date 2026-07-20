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
        m_ScriptName = std::move(scriptName);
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
        m_Backend = std::move(backend);
        if (m_Backend == nullptr || m_bCreated)
        {
            return;
        }

        Ant::UniquePtr<ScriptContext> context = CreateContext();
        if (context == nullptr)
        {
            return;
        }

        m_Backend->OnCreate(*context);
        m_bCreated = true;
    }

    const ScriptDiagnostics& ScriptComponent::GetDiagnostics() const noexcept
    {
        return m_Diagnostics;
    }

    void ScriptComponent::OnUnregister()
    {
        if (m_Backend != nullptr && m_bCreated)
        {
            if (Ant::UniquePtr<ScriptContext> context = CreateContext())
            {
                m_Backend->OnDestroy(*context);
            }
        }

        m_bCreated = false;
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

        m_Backend->OnBeginPlay(*context);
        m_bBegunPlay = true;
    }

    void ScriptComponent::OnOwnerTick(double deltaSeconds)
    {
        if (!IsActive() || m_Backend == nullptr || !m_bBegunPlay)
        {
            return;
        }

        Ant::UniquePtr<ScriptContext> context = CreateContext();
        if (context == nullptr)
        {
            return;
        }

        m_Backend->OnTick(*context, deltaSeconds);
    }

    void ScriptComponent::OnOwnerEndPlay()
    {
        if (m_Backend == nullptr || !m_bBegunPlay)
        {
            return;
        }

        Ant::UniquePtr<ScriptContext> context = CreateContext();
        if (context == nullptr)
        {
            return;
        }

        m_Backend->OnEndPlay(*context);
        m_bBegunPlay = false;
    }

    Ant::UniquePtr<ScriptContext> ScriptComponent::CreateContext()
    {
        const Ant::Scene::Actor* owner = GetOwner();
        const Ant::Reflection::TypeRegistry* registry = m_Registry;
        if (registry == nullptr && owner != nullptr && owner->GetWorld() != nullptr)
        {
            registry = owner->GetWorld()->GetTypeRegistry();
        }
        if (registry == nullptr)
        {
            m_Diagnostics.AddError("script component has no reflection registry");
            return nullptr;
        }

        if (GetOwner() == nullptr)
        {
            m_Diagnostics.AddError("script component has no owning actor");
            return nullptr;
        }

        return Ant::MakeUnique<ScriptContext>(m_ScriptName, *this, *registry, m_Diagnostics);
    }

    void ScriptComponent::AddMissingBackendDiagnostic()
    {
        m_Diagnostics.AddError("script component '" + m_ScriptName + "' has no backend");
    }
}
