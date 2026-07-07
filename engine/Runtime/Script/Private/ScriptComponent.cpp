#include "ScriptComponent.h"

#include "ScriptBackend.h"
#include "TypeRegistry.h"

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

    void ScriptComponent::SetBackend(std::shared_ptr<IScriptBackend> backend)
    {
        m_Backend = std::move(backend);
        if (m_Backend == nullptr || m_bCreated)
        {
            return;
        }

        std::unique_ptr<ScriptContext> context = CreateContext();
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
            if (std::unique_ptr<ScriptContext> context = CreateContext())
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

        std::unique_ptr<ScriptContext> context = CreateContext();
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

        std::unique_ptr<ScriptContext> context = CreateContext();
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

        std::unique_ptr<ScriptContext> context = CreateContext();
        if (context == nullptr)
        {
            return;
        }

        m_Backend->OnEndPlay(*context);
        m_bBegunPlay = false;
    }

    std::unique_ptr<ScriptContext> ScriptComponent::CreateContext()
    {
        if (m_Registry == nullptr)
        {
            m_Diagnostics.AddError("script component has no reflection registry");
            return nullptr;
        }

        if (GetOwner() == nullptr)
        {
            m_Diagnostics.AddError("script component has no owning actor");
            return nullptr;
        }

        return std::make_unique<ScriptContext>(m_ScriptName, *this, *m_Registry, m_Diagnostics);
    }

    void ScriptComponent::AddMissingBackendDiagnostic()
    {
        m_Diagnostics.AddError("script component '" + m_ScriptName + "' has no backend");
    }
}
