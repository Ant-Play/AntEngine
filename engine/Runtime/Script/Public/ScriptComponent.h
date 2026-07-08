#pragma once

#include "ActorComponent.h"
#include "ScriptContext.h"
#include "Templates/SharedPtr.h"
#include "Templates/UniquePtr.h"

#include <string>

namespace Ant::Reflection
{
    class TypeRegistry;
}

namespace Ant::Script
{
    class IScriptBackend;

    class ScriptComponent final : public Ant::Scene::ActorComponent
    {
    public:
        void SetScriptName(std::string scriptName);
        [[nodiscard]] const std::string& GetScriptName() const noexcept;

        void SetRegistry(const Ant::Reflection::TypeRegistry* registry) noexcept;
        void SetBackend(Ant::SharedPtr<IScriptBackend> backend);
        [[nodiscard]] const ScriptDiagnostics& GetDiagnostics() const noexcept;

    protected:
        void OnUnregister() override;
        void OnOwnerBeginPlay() override;
        void OnOwnerTick(double deltaSeconds) override;
        void OnOwnerEndPlay() override;

    private:
        [[nodiscard]] Ant::UniquePtr<ScriptContext> CreateContext();
        void AddMissingBackendDiagnostic();

        std::string m_ScriptName;
        const Ant::Reflection::TypeRegistry* m_Registry = nullptr;
        Ant::SharedPtr<IScriptBackend> m_Backend;
        ScriptDiagnostics m_Diagnostics;
        bool m_bCreated = false;
        bool m_bBegunPlay = false;
    };
}
