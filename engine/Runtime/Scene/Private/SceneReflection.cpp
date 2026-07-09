#include "SceneReflection.h"

#include "Actor.h"
#include "CameraComponent.h"
#include "DirectionalLightComponent.h"
#include "SceneComponent.h"
#include "StaticMeshComponent.h"

#include "FunctionInfo.h"
#include "PropertyInfo.h"
#include "PropertyValue.h"
#include "TypeId.h"
#include "TypeInfo.h"

#include <functional>
#include <string>
#include <unordered_map>
#include <utility>

namespace Ant::Scene
{
    namespace
    {
        using ComponentFactory = std::function<Ant::UniquePtr<ActorComponent>()>;

        std::unordered_map<std::string, ComponentFactory>& ComponentFactories()
        {
            static std::unordered_map<std::string, ComponentFactory> factories;
            return factories;
        }

        void RegisterComponentFactory(std::string typeName, ComponentFactory factory)
        {
            ComponentFactories()[std::move(typeName)] = std::move(factory);
        }

        Ant::Reflection::RegistrationResult MergeRegistration(
            Ant::Reflection::RegistrationResult current,
            Ant::Reflection::RegistrationResult next)
        {
            if (!current.m_bSuccess)
            {
                return current;
            }

            return next;
        }

        Ant::Reflection::PropertyInfo AssetReferenceProperty(
            std::string name,
            Ant::Reflection::PropertyFlags flags,
            std::function<Ant::Asset::AssetReference(const StaticMeshComponent&)> getter,
            std::function<void(StaticMeshComponent&, Ant::Asset::AssetReference)> setter,
            Ant::Reflection::PropertyEditorMetadata metadata)
        {
            return Ant::Reflection::PropertyInfo(
                std::move(name),
                Ant::Reflection::PropertyValueType::AssetReference,
                flags,
                [getter = std::move(getter)](const void* object)
                {
                    const auto& component = *static_cast<const StaticMeshComponent*>(object);
                    return Ant::Reflection::PropertyAccessResult::Success(
                        Ant::Reflection::PropertyValue::FromAssetReference(getter(component).ToSerializedString()));
                },
                [setter = std::move(setter)](void* object, const Ant::Reflection::PropertyValue& value)
                {
                    auto& component = *static_cast<StaticMeshComponent*>(object);
                    Ant::Result<Ant::Asset::AssetReference, std::string> reference =
                        Ant::Asset::AssetReference::Parse(value.AsAssetReference().m_Path);
                    if (!reference.HasValue())
                    {
                        return Ant::Reflection::PropertyAccessResult::Failure(reference.GetError());
                    }
                    setter(component, reference.GetValue());
                    return Ant::Reflection::PropertyAccessResult::Success();
                },
                std::move(metadata));
        }

        void AddSceneComponentProperties(Ant::Reflection::TypeInfo& type)
        {
            type.AddProperty(Ant::Reflection::PropertyInfo::Create<SceneComponent, Ant::Math::Transform>(
                "RelativeTransform",
                Ant::Reflection::PropertyValueType::Transform,
                Ant::Reflection::PropertyFlags::Editable
                    | Ant::Reflection::PropertyFlags::Serializable
                    | Ant::Reflection::PropertyFlags::ScriptVisible,
                [](const SceneComponent& component) { return component.GetRelativeTransform(); },
                [](SceneComponent& component, const Ant::Math::Transform& transform) { component.SetRelativeTransform(transform); },
                Ant::Reflection::PropertyEditorMetadata{
                    .m_DisplayName = "Relative Transform",
                    .m_Category = "Transform",
                }));
        }
    }

    Ant::Reflection::RegistrationResult RegisterSceneReflection(Ant::Reflection::TypeRegistry& registry)
    {
        Ant::Reflection::RegistrationResult result = Ant::Reflection::RegistrationResult::Success();

        Ant::Reflection::TypeInfo actorType(
            Ant::Reflection::TypeId::For<Actor>(),
            "Actor",
            "Scene",
            sizeof(Actor));
        actorType.AddProperty(Ant::Reflection::PropertyInfo::Create<Actor, std::string>(
            "DebugLabel",
            Ant::Reflection::PropertyValueType::String,
            Ant::Reflection::PropertyFlags::Editable | Ant::Reflection::PropertyFlags::Serializable | Ant::Reflection::PropertyFlags::ScriptVisible,
            [](const Actor& actor) { return actor.GetDebugLabel(); },
            [](Actor& actor, const std::string& label) { actor.SetDebugLabel(label); },
            Ant::Reflection::PropertyEditorMetadata{
                .m_DisplayName = "Debug Label",
                .m_Category = "Actor",
            }));
        actorType.AddFunction(Ant::Reflection::FunctionInfo(
            "SetDebugLabel",
            Ant::Reflection::FunctionFlags::ScriptCallable,
            { Ant::Reflection::FunctionArgumentInfo{ "Label", Ant::Reflection::PropertyValueType::String } },
            Ant::Reflection::PropertyValueType::None,
            [](void* object, std::span<const Ant::Reflection::PropertyValue> arguments)
            {
                static_cast<Actor*>(object)->SetDebugLabel(arguments[0].AsString());
                return Ant::Reflection::FunctionCallResult::Success();
            }));
        result = MergeRegistration(result, registry.RegisterType(std::move(actorType)));

        Ant::Reflection::TypeInfo actorComponentType(
            Ant::Reflection::TypeId::For<ActorComponent>(),
            "ActorComponent",
            "Scene",
            sizeof(ActorComponent));
        actorComponentType.AddProperty(Ant::Reflection::PropertyInfo::Create<ActorComponent, bool>(
            "Active",
            Ant::Reflection::PropertyValueType::Bool,
            Ant::Reflection::PropertyFlags::Editable | Ant::Reflection::PropertyFlags::Serializable,
            [](const ActorComponent& component) { return component.IsActive(); },
            [](ActorComponent& component, bool bActive) { component.SetActive(bActive); },
            Ant::Reflection::PropertyEditorMetadata{
                .m_DisplayName = "Active",
                .m_Category = "Component",
            }));
        result = MergeRegistration(result, registry.RegisterType(std::move(actorComponentType)));

        Ant::Reflection::TypeInfo sceneComponentType(
            Ant::Reflection::TypeId::For<SceneComponent>(),
            "SceneComponent",
            "Scene",
            sizeof(SceneComponent));
        sceneComponentType.SetBaseType(Ant::Reflection::TypeId::For<ActorComponent>(), "ActorComponent");
        sceneComponentType.SetConstructible(true);
        AddSceneComponentProperties(sceneComponentType);
        result = MergeRegistration(result, registry.RegisterType(std::move(sceneComponentType)));
        RegisterComponentFactory("SceneComponent", [] { return Ant::MakeUnique<SceneComponent>(); });

        Ant::Reflection::TypeInfo meshComponentType(
            Ant::Reflection::TypeId::For<StaticMeshComponent>(),
            "StaticMeshComponent",
            "Scene",
            sizeof(StaticMeshComponent));
        meshComponentType.SetBaseType(Ant::Reflection::TypeId::For<SceneComponent>(), "SceneComponent");
        meshComponentType.SetConstructible(true);
        meshComponentType.AddProperty(AssetReferenceProperty(
            "StaticMesh",
            Ant::Reflection::PropertyFlags::Editable | Ant::Reflection::PropertyFlags::Serializable,
            [](const StaticMeshComponent& component) { return component.GetStaticMeshReference(); },
            [](StaticMeshComponent& component, Ant::Asset::AssetReference reference) { component.SetStaticMeshReference(std::move(reference)); },
            Ant::Reflection::PropertyEditorMetadata{
                .m_DisplayName = "Static Mesh",
                .m_Category = "Mesh",
            }));
        meshComponentType.AddProperty(AssetReferenceProperty(
            "Material",
            Ant::Reflection::PropertyFlags::Editable | Ant::Reflection::PropertyFlags::Serializable,
            [](const StaticMeshComponent& component) { return component.GetMaterialReference(); },
            [](StaticMeshComponent& component, Ant::Asset::AssetReference reference) { component.SetMaterialReference(std::move(reference)); },
            Ant::Reflection::PropertyEditorMetadata{
                .m_DisplayName = "Material",
                .m_Category = "Material",
            }));
        meshComponentType.AddProperty(Ant::Reflection::PropertyInfo::Create<StaticMeshComponent, Ant::Math::LinearColor>(
            "MaterialBaseColor",
            Ant::Reflection::PropertyValueType::LinearColor,
            Ant::Reflection::PropertyFlags::Editable | Ant::Reflection::PropertyFlags::Serializable | Ant::Reflection::PropertyFlags::ScriptVisible,
            [](const StaticMeshComponent& component) { return component.GetMaterialBaseColor(); },
            [](StaticMeshComponent& component, const Ant::Math::LinearColor& baseColor) { component.SetMaterialBaseColor(baseColor); },
            Ant::Reflection::PropertyEditorMetadata{
                .m_DisplayName = "Material Base Color",
                .m_Category = "Material",
            }));
        meshComponentType.AddFunction(Ant::Reflection::FunctionInfo(
            "SetMaterialBaseColor",
            Ant::Reflection::FunctionFlags::ScriptCallable,
            { Ant::Reflection::FunctionArgumentInfo{ "BaseColor", Ant::Reflection::PropertyValueType::LinearColor } },
            Ant::Reflection::PropertyValueType::None,
            [](void* object, std::span<const Ant::Reflection::PropertyValue> arguments)
            {
                static_cast<StaticMeshComponent*>(object)->SetMaterialBaseColor(arguments[0].AsLinearColor());
                return Ant::Reflection::FunctionCallResult::Success();
            }));
        result = MergeRegistration(result, registry.RegisterType(std::move(meshComponentType)));
        RegisterComponentFactory("StaticMeshComponent", [] { return Ant::MakeUnique<StaticMeshComponent>(); });

        Ant::Reflection::TypeInfo cameraComponentType(
            Ant::Reflection::TypeId::For<CameraComponent>(),
            "CameraComponent",
            "Scene",
            sizeof(CameraComponent));
        cameraComponentType.SetBaseType(Ant::Reflection::TypeId::For<SceneComponent>(), "SceneComponent");
        cameraComponentType.SetConstructible(true);
        cameraComponentType.AddProperty(Ant::Reflection::PropertyInfo::Create<CameraComponent, double>(
            "FieldOfViewYDegrees",
            Ant::Reflection::PropertyValueType::Double,
            Ant::Reflection::PropertyFlags::Editable | Ant::Reflection::PropertyFlags::Serializable,
            [](const CameraComponent& camera) { return camera.GetFieldOfViewYDegrees(); },
            [](CameraComponent& camera, double value)
            {
                camera.SetPerspective(value, camera.GetAspectRatio(), camera.GetNearClipPlane(), camera.GetFarClipPlane());
            },
            Ant::Reflection::PropertyEditorMetadata{
                .m_DisplayName = "Field Of View",
                .m_Category = "Camera",
            }));
        cameraComponentType.AddProperty(Ant::Reflection::PropertyInfo::Create<CameraComponent, double>(
            "AspectRatio",
            Ant::Reflection::PropertyValueType::Double,
            Ant::Reflection::PropertyFlags::Editable | Ant::Reflection::PropertyFlags::Serializable,
            [](const CameraComponent& camera) { return camera.GetAspectRatio(); },
            [](CameraComponent& camera, double value)
            {
                camera.SetPerspective(camera.GetFieldOfViewYDegrees(), value, camera.GetNearClipPlane(), camera.GetFarClipPlane());
            },
            Ant::Reflection::PropertyEditorMetadata{
                .m_DisplayName = "Aspect Ratio",
                .m_Category = "Camera",
            }));
        result = MergeRegistration(result, registry.RegisterType(std::move(cameraComponentType)));
        RegisterComponentFactory("CameraComponent", [] { return Ant::MakeUnique<CameraComponent>(); });

        Ant::Reflection::TypeInfo lightComponentType(
            Ant::Reflection::TypeId::For<DirectionalLightComponent>(),
            "DirectionalLightComponent",
            "Scene",
            sizeof(DirectionalLightComponent));
        lightComponentType.SetBaseType(Ant::Reflection::TypeId::For<SceneComponent>(), "SceneComponent");
        lightComponentType.SetConstructible(true);
        lightComponentType.AddProperty(Ant::Reflection::PropertyInfo::Create<DirectionalLightComponent, bool>(
            "Enabled",
            Ant::Reflection::PropertyValueType::Bool,
            Ant::Reflection::PropertyFlags::Editable | Ant::Reflection::PropertyFlags::Serializable,
            [](const DirectionalLightComponent& light) { return light.IsLightEnabled(); },
            [](DirectionalLightComponent& light, bool bEnabled) { light.SetLightEnabled(bEnabled); },
            Ant::Reflection::PropertyEditorMetadata{
                .m_DisplayName = "Enabled",
                .m_Category = "Light",
            }));
        lightComponentType.AddProperty(Ant::Reflection::PropertyInfo::Create<DirectionalLightComponent, Ant::Math::LinearColor>(
            "Color",
            Ant::Reflection::PropertyValueType::LinearColor,
            Ant::Reflection::PropertyFlags::Editable | Ant::Reflection::PropertyFlags::Serializable,
            [](const DirectionalLightComponent& light) { return light.GetLightColor(); },
            [](DirectionalLightComponent& light, const Ant::Math::LinearColor& color) { light.SetLightColor(color); },
            Ant::Reflection::PropertyEditorMetadata{
                .m_DisplayName = "Color",
                .m_Category = "Light",
            }));
        lightComponentType.AddProperty(Ant::Reflection::PropertyInfo::Create<DirectionalLightComponent, float>(
            "Intensity",
            Ant::Reflection::PropertyValueType::Float,
            Ant::Reflection::PropertyFlags::Editable | Ant::Reflection::PropertyFlags::Serializable,
            [](const DirectionalLightComponent& light) { return light.GetIntensity(); },
            [](DirectionalLightComponent& light, float intensity) { light.SetIntensity(intensity); },
            Ant::Reflection::PropertyEditorMetadata{
                .m_DisplayName = "Intensity",
                .m_Category = "Light",
                .m_MinValue = 0.0,
            }));
        lightComponentType.AddProperty(Ant::Reflection::PropertyInfo::CreateReadOnly<DirectionalLightComponent, Ant::Math::Vector3>(
            "Direction",
            Ant::Reflection::PropertyValueType::Vector3,
            Ant::Reflection::PropertyFlags::Serializable
                | Ant::Reflection::PropertyFlags::ReadOnly
                | Ant::Reflection::PropertyFlags::Advanced,
            [](const DirectionalLightComponent& light) { return light.GetDirection(); },
            Ant::Reflection::PropertyEditorMetadata{
                .m_DisplayName = "Direction",
                .m_Category = "Light",
            }));
        result = MergeRegistration(result, registry.RegisterType(std::move(lightComponentType)));
        RegisterComponentFactory("DirectionalLightComponent", [] { return Ant::MakeUnique<DirectionalLightComponent>(); });

        return result;
    }

    Ant::UniquePtr<ActorComponent> CreateComponentByTypeName(
        const Ant::Reflection::TypeRegistry& registry,
        const std::string& typeName)
    {
        const Ant::Reflection::TypeInfo* typeInfo = registry.FindType(typeName);
        if (typeInfo == nullptr || !typeInfo->IsConstructible())
        {
            return nullptr;
        }

        const auto factoryIt = ComponentFactories().find(typeName);
        if (factoryIt == ComponentFactories().end())
        {
            return nullptr;
        }

        return factoryIt->second();
    }

    std::string GetComponentReflectionTypeName(const ActorComponent& component)
    {
        if (dynamic_cast<const CameraComponent*>(&component) != nullptr)
        {
            return "CameraComponent";
        }
        if (dynamic_cast<const DirectionalLightComponent*>(&component) != nullptr)
        {
            return "DirectionalLightComponent";
        }
        if (dynamic_cast<const StaticMeshComponent*>(&component) != nullptr)
        {
            return "StaticMeshComponent";
        }
        if (dynamic_cast<const SceneComponent*>(&component) != nullptr)
        {
            return "SceneComponent";
        }
        return "ActorComponent";
    }

    SceneComponent* TryGetSceneComponent(ActorComponent& component) noexcept
    {
        return dynamic_cast<SceneComponent*>(&component);
    }

    const SceneComponent* TryGetSceneComponent(const ActorComponent& component) noexcept
    {
        return dynamic_cast<const SceneComponent*>(&component);
    }
}
