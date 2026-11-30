#pragma once

#include "ActorComponent.h"
#include "ScriptContext.h"
#include "Templates/SharedPtr.h"
#include "Templates/UniquePtr.h"

#include <string>
#include <cstdint>

namespace Ant::Reflection
{
    class FrozenPropertyIdentity;
    class PropertyValue;
    struct RegistrationResult;
    class TypeRegistry;
}

namespace Ant::Script
{
    class IScriptBackend;
    class ScriptComponentTestAccess;
    Ant::Reflection::RegistrationResult RegisterScriptReflection(
        Ant::Reflection::TypeRegistry& registry);

    class ScriptComponent final : public Ant::Scene::ActorComponent
    {
    public:
        void SetScriptName(std::string scriptName);
        [[nodiscard]] const std::string& GetScriptName() const noexcept;

        void SetRegistry(const Ant::Reflection::TypeRegistry* registry) noexcept;
        void SetBackend(Ant::SharedPtr<IScriptBackend> backend);
        [[nodiscard]] const ScriptDiagnostics& GetDiagnostics() const noexcept;

    protected:
        void OnRegister() override;
        void OnUnregister() override;
        void OnOwnerBeginPlay() override;
        void OnOwnerTick(double deltaSeconds) override;
        void OnOwnerEndPlay() override;

    private:
        friend class ScriptComponentTestAccess;
        friend Ant::Reflection::RegistrationResult RegisterScriptReflection(
            Ant::Reflection::TypeRegistry& registry);

        bool SetScriptNameConcrete(
            std::string& scriptName,
            bool bPrepared) noexcept;
        static bool CapturePreparedScriptNameAuthorization(
            const void* target,
            const Ant::Reflection::FrozenPropertyIdentity& property,
            const Ant::Reflection::PropertyValue& currentValue,
            std::uint64_t& authorizationIdentity,
            std::uint64_t& candidateAssociation);
        static bool ApplyPreparedScriptName(
            void* target,
            std::string&& value,
            const Ant::Reflection::FrozenPropertyIdentity& property,
            std::uint64_t authorizationIdentity,
            std::uint64_t candidateAssociation) noexcept;

        bool EnsureBackendCreated(ScriptContext& context);
        bool BeginBackendPlay(ScriptContext& context);
        [[nodiscard]] Ant::UniquePtr<ScriptContext> CreateContext(bool reportErrors = true);
        void AddMissingBackendDiagnostic();

        std::string m_ScriptName;
        const Ant::Reflection::TypeRegistry* m_Registry = nullptr;
        Ant::SharedPtr<IScriptBackend> m_Backend;
        ScriptDiagnostics m_Diagnostics;
        bool m_bCreated = false;
        bool m_bBegunPlay = false;
    };
}
