#include "ScriptContext.h"

#include "Actor.h"
#include "PropertyInfo.h"
#include "PropertyFlags.h"
#include "SceneReflection.h"
#include "SceneComponent.h"
#include "TypeInfo.h"
#include "TypeRegistry.h"

#include <utility>

namespace Ant::Script
{
    namespace
    {
        bool SplitPath(const std::string& path, std::string& targetName, std::string& memberName)
        {
            const std::size_t dot = path.rfind('.');
            if (dot == std::string::npos || dot == 0 || dot + 1 >= path.size())
            {
                return false;
            }

            targetName = path.substr(0, dot);
            memberName = path.substr(dot + 1);
            return true;
        }
    }

    void ScriptDiagnostics::AddError(std::string message)
    {
        m_Records.push_back(ScriptDiagnostic{ .m_Message = std::move(message) });
    }

    bool ScriptDiagnostics::HasErrors() const noexcept
    {
        return !m_Records.empty();
    }

    const std::vector<ScriptDiagnostic>& ScriptDiagnostics::GetRecords() const noexcept
    {
        return m_Records;
    }

    void ScriptDiagnostics::Clear()
    {
        m_Records.clear();
    }

    ScriptContext::ScriptContext(
        std::string scriptName,
        Ant::Scene::ActorComponent& component,
        const Ant::Reflection::TypeRegistry& registry,
        ScriptDiagnostics& diagnostics)
        : m_ScriptName(std::move(scriptName))
        , m_Component(component)
        , m_Registry(registry)
        , m_Diagnostics(diagnostics)
    {
    }

    const std::string& ScriptContext::GetScriptName() const noexcept
    {
        return m_ScriptName;
    }

    Ant::Scene::ActorComponent& ScriptContext::GetComponent() const noexcept
    {
        return m_Component;
    }

    const Ant::Reflection::TypeRegistry& ScriptContext::GetTypeRegistry() const noexcept
    {
        return m_Registry;
    }

    void ScriptContext::ReportError(std::string message) const
    {
        m_Diagnostics.AddError(std::move(message));
    }

    Ant::Scene::Actor* ScriptContext::GetOwner() const noexcept
    {
        return m_Component.GetOwner();
    }

    void* ScriptContext::ResolveTarget(const std::string& targetName, std::string& typeName) const
    {
        Ant::Scene::Actor* owner = GetOwner();
        if (owner == nullptr)
        {
            return nullptr;
        }

        if (targetName == "Actor")
        {
            typeName = "Actor";
            return owner;
        }

        if (targetName == "Root")
        {
            if (auto* root = owner->GetRootComponent())
            {
                typeName = Ant::Scene::GetComponentReflectionTypeName(*root);
                return root;
            }
            return nullptr;
        }

        void* target = nullptr;
        owner->ForEachComponent(
            [&](Ant::Scene::ActorComponent& component)
            {
                if (target != nullptr)
                {
                    return;
                }

                const std::string componentType = Ant::Scene::GetComponentReflectionTypeName(component);
                if (componentType == targetName)
                {
                    typeName = componentType;
                    target = &component;
                }
            });

        return target;
    }

    ScriptPropertyResult ScriptContext::ReadProperty(const std::string& propertyPath) const
    {
        std::string targetName;
        std::string propertyName;
        if (!SplitPath(propertyPath, targetName, propertyName))
        {
            return ScriptPropertyResult{ .m_bSuccess = false, .m_Message = "script property path is malformed" };
        }

        std::string typeName;
        void* target = ResolveTarget(targetName, typeName);
        const Ant::Reflection::TypeInfo* type = m_Registry.FindType(typeName);
        const Ant::Reflection::PropertyInfo* property =
            type != nullptr ? type->FindPropertyRecursive(m_Registry, propertyName) : nullptr;
        if (target == nullptr || property == nullptr)
        {
            return ScriptPropertyResult{ .m_bSuccess = false, .m_Message = "script property not found: " + propertyPath };
        }
        if (!property->HasFlag(Ant::Reflection::PropertyFlags::ScriptVisible))
        {
            return ScriptPropertyResult{ .m_bSuccess = false, .m_Message = "script property is not visible: " + propertyPath };
        }

        Ant::Reflection::PropertyAccessResult value = property->GetValue(target);
        if (!value.m_bSuccess)
        {
            return ScriptPropertyResult{ .m_bSuccess = false, .m_Message = value.m_Message };
        }

        return ScriptPropertyResult{ .m_bSuccess = true, .m_Value = value.m_Value };
    }

    ScriptPropertyResult ScriptContext::WriteProperty(
        const std::string& propertyPath,
        const Ant::Reflection::PropertyValue& value) const
    {
        std::string targetName;
        std::string propertyName;
        if (!SplitPath(propertyPath, targetName, propertyName))
        {
            return ScriptPropertyResult{ .m_bSuccess = false, .m_Message = "script property path is malformed" };
        }

        std::string typeName;
        void* target = ResolveTarget(targetName, typeName);
        const Ant::Reflection::TypeInfo* type = m_Registry.FindType(typeName);
        const Ant::Reflection::PropertyInfo* property =
            type != nullptr ? type->FindPropertyRecursive(m_Registry, propertyName) : nullptr;
        if (target == nullptr || property == nullptr)
        {
            return ScriptPropertyResult{ .m_bSuccess = false, .m_Message = "script property not found: " + propertyPath };
        }
        if (!property->HasFlag(Ant::Reflection::PropertyFlags::ScriptVisible))
        {
            return ScriptPropertyResult{ .m_bSuccess = false, .m_Message = "script property is not visible: " + propertyPath };
        }

        Ant::Reflection::PropertyAccessResult setResult = property->SetValue(target, value);
        if (!setResult.m_bSuccess)
        {
            return ScriptPropertyResult{ .m_bSuccess = false, .m_Message = setResult.m_Message };
        }

        return ScriptPropertyResult{ .m_bSuccess = true };
    }

    Ant::Reflection::FunctionCallResult ScriptContext::InvokeFunction(
        const std::string& functionPath,
        std::initializer_list<Ant::Reflection::PropertyValue> arguments) const
    {
        std::string targetName;
        std::string functionName;
        if (!SplitPath(functionPath, targetName, functionName))
        {
            return Ant::Reflection::FunctionCallResult::Failure("script function path is malformed");
        }

        std::string typeName;
        void* target = ResolveTarget(targetName, typeName);
        const Ant::Reflection::TypeInfo* type = m_Registry.FindType(typeName);
        const Ant::Reflection::FunctionInfo* function =
            type != nullptr ? type->FindFunctionRecursive(m_Registry, functionName) : nullptr;
        if (target == nullptr || function == nullptr)
        {
            return Ant::Reflection::FunctionCallResult::Failure("script function not found: " + functionPath);
        }
        if (!function->HasFlag(Ant::Reflection::FunctionFlags::ScriptCallable))
        {
            return Ant::Reflection::FunctionCallResult::Failure("script function is not callable: " + functionPath);
        }

        return function->Invoke(target, arguments);
    }
}
