#include "ScriptReflection.h"

#include "AssetReflection.h"
#include "ManagedComponent.h"
#include "PropertyInfo.h"
#include "SceneReflection.h"
#include "ScriptComponent.h"
#include "TypeId.h"
#include "TypeInfo.h"

#include <typeindex>
#include <utility>

namespace Ant::Script
{
    namespace
    {
        Ant::UniquePtr<Ant::Scene::ActorComponent> MakeScriptComponent()
        {
            return Ant::MakeUnique<ScriptComponent>();
        }
    }

    Ant::Reflection::RegistrationResult RegisterScriptReflection(
        Ant::Reflection::TypeRegistry& registry)
    {
        Ant::Reflection::TypeInfo type(
            Ant::Reflection::TypeId::For<ScriptComponent>(),
            "ScriptComponent",
            "Script",
            sizeof(ScriptComponent));
        type.SetBaseType(
            Ant::Reflection::TypeId::For<Ant::Scene::ActorComponent>(),
            "ActorComponent");
        type.SetConstructible(true);
        type.AddProperty(
            Ant::Reflection::PropertyInfo::CreateWithPreparedWrite<ScriptComponent, std::string>(
                "ScriptName",
                Ant::Reflection::PropertyValueType::String,
                Ant::Reflection::PropertyFlags::Editable
                    | Ant::Reflection::PropertyFlags::Serializable
                    | Ant::Reflection::PropertyFlags::ScriptVisible,
                Ant::Reflection::PropertyTransactionPolicy::AutomaticValue,
                [](const ScriptComponent& component)
                {
                    return component.GetScriptName();
                },
                [](ScriptComponent& component, const std::string& scriptName)
                {
                    component.SetScriptName(scriptName);
                },
                Ant::Reflection::PreparedPropertyWriteAccess<
                    ScriptComponent,
                    std::string>{
                    .m_CaptureAuthorization =
                        &ScriptComponent::
                            CapturePreparedScriptNameAuthorization,
                    .m_Apply = &ScriptComponent::ApplyPreparedScriptName,
                },
                Ant::Reflection::PropertyEditorMetadata{
                    .m_DisplayName = "Script Name",
                    .m_Category = "Script",
                }));

        return Ant::Scene::RegisterSceneComponentReflection(
            registry,
            Ant::Scene::SceneComponentReflectionDescriptor{
                .m_TypeInfo = std::move(type),
                .m_RuntimeType = std::type_index(typeid(ScriptComponent)),
                .m_Factory = &MakeScriptComponent,
            });
    }

    Ant::Reflection::RegistrationResult RegisterRuntimeReflection(
        Ant::Reflection::TypeRegistry& registry)
    {
        Ant::Reflection::RegistrationResult result =
            Ant::Asset::RegisterAssetReflection(registry);
        if (!result.m_bSuccess)
        {
            return result;
        }

        result = Ant::Scene::RegisterSceneReflection(registry);
        if (!result.m_bSuccess)
        {
            return result;
        }

        result = RegisterScriptReflection(registry);
        if (!result.m_bSuccess)
        {
            return result;
        }
        return RegisterManagedComponentReflection(registry);
    }
}
