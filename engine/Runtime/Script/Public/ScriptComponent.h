#pragma once

#include "ActorComponent.h"
#include "ScriptContext.h"

#include <memory>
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
        void SetBackend(std::shared_ptr<IScriptBackend> backend);
        [[nodiscard]] const ScriptDiagnostics& GetDiagnostics() const noexcept;

    protected:
        void OnUnregister() override;
        void OnOwnerBeginPlay() override;
        void OnOwnerTick(double deltaSeconds) override;
        void OnOwnerEndPlay() override;

    private:
        [[nodiscard]] std::unique_ptr<ScriptContext> CreateContext();
        void AddMissingBackendDiagnostic();

        std::string m_ScriptName;
        const Ant::Reflection::TypeRegistry* m_Registry = nullptr;
        std::shared_ptr<IScriptBackend> m_Backend;
        ScriptDiagnostics m_Diagnostics;
        bool m_bCreated = false;
        bool m_bBegunPlay = false;
    };
}
