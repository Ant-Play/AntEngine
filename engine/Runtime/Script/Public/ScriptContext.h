#pragma once

#include "FunctionCall.h"
#include "PropertyValue.h"

#include <string>
#include <vector>

namespace Ant::Reflection
{
    class TypeRegistry;
}

namespace Ant::Scene
{
    class Actor;
    class ActorComponent;
}

namespace Ant::Script
{
    struct ScriptDiagnostic
    {
        std::string m_Message;
    };

    class ScriptDiagnostics final
    {
    public:
        void AddError(std::string message);
        [[nodiscard]] bool HasErrors() const noexcept;
        [[nodiscard]] const std::vector<ScriptDiagnostic>& GetRecords() const noexcept;
        void Clear();

    private:
        std::vector<ScriptDiagnostic> m_Records;
    };

    struct ScriptPropertyResult
    {
        bool m_bSuccess = false;
        Ant::Reflection::PropertyValue m_Value;
        std::string m_Message;
    };

    class ScriptContext final
    {
    public:
        ScriptContext(
            std::string scriptName,
            Ant::Scene::ActorComponent& component,
            const Ant::Reflection::TypeRegistry& registry,
            ScriptDiagnostics& diagnostics);

        [[nodiscard]] const std::string& GetScriptName() const noexcept;
        [[nodiscard]] Ant::Scene::ActorComponent& GetComponent() const noexcept;
        [[nodiscard]] const Ant::Reflection::TypeRegistry& GetTypeRegistry() const noexcept;
        void ReportError(std::string message) const;
        [[nodiscard]] ScriptPropertyResult ReadProperty(const std::string& propertyPath) const;
        [[nodiscard]] ScriptPropertyResult WriteProperty(
            const std::string& propertyPath,
            const Ant::Reflection::PropertyValue& value) const;
        [[nodiscard]] Ant::Reflection::FunctionCallResult InvokeFunction(
            const std::string& functionPath,
            std::initializer_list<Ant::Reflection::PropertyValue> arguments) const;

    private:
        [[nodiscard]] Ant::Scene::Actor* GetOwner() const noexcept;
        [[nodiscard]] void* ResolveTarget(const std::string& targetName, std::string& typeName) const;

        std::string m_ScriptName;
        Ant::Scene::ActorComponent& m_Component;
        const Ant::Reflection::TypeRegistry& m_Registry;
        ScriptDiagnostics& m_Diagnostics;
    };
}
