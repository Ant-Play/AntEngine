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

#include <map>
#include <string>
#include <typeindex>
#include <utility>

namespace Ant::Scene
{
    namespace
    {
        struct ComponentCatalogEntry
        {
            Ant::Reflection::TypeId m_TypeId;
            std::type_index m_RuntimeType;
            SceneComponentFactory m_Factory = nullptr;
        };

        std::map<std::string, ComponentCatalogEntry>& ComponentCatalogByName()
        {
            static std::map<std::string, ComponentCatalogEntry> catalog;
            return catalog;
        }

        std::map<std::type_index, std::string>& ComponentCatalogByRuntimeType()
        {
            static std::map<std::type_index, std::string> catalog;
            return catalog;
        }

        Ant::UniquePtr<ActorComponent> MakeSceneComponent()
        {
            return Ant::MakeUnique<SceneComponent>();
        }

        Ant::UniquePtr<ActorComponent> MakeStaticMeshComponent()
        {
            return Ant::MakeUnique<StaticMeshComponent>();
        }

        Ant::UniquePtr<ActorComponent> MakeCameraComponent()
        {
            return Ant::MakeUnique<CameraComponent>();
        }

        Ant::UniquePtr<ActorComponent> MakeDirectionalLightComponent()
        {
            return Ant::MakeUnique<DirectionalLightComponent>();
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

    Ant::Reflection::RegistrationResult RegisterSceneComponentReflection(
        Ant::Reflection::TypeRegistry& registry,
        SceneComponentReflectionDescriptor descriptor)
    {
        const std::string typeName = descriptor.m_TypeInfo.GetName();
        const Ant::Reflection::TypeId typeId = descriptor.m_TypeInfo.GetId();
        if (typeName.empty())
        {
            return Ant::Reflection::RegistrationResult::Failure(
                "scene component reflection type name cannot be empty");
        }
        if (descriptor.m_TypeInfo.IsConstructible() && descriptor.m_Factory == nullptr)
        {
            return Ant::Reflection::RegistrationResult::Failure(
                "constructible scene component type '" + typeName + "' has no factory");
        }
        if (!descriptor.m_TypeInfo.IsConstructible() && descriptor.m_Factory != nullptr)
        {
            return Ant::Reflection::RegistrationResult::Failure(
                "non-constructible scene component type '" + typeName + "' has a factory");
        }

        auto& byName = ComponentCatalogByName();
        auto& byRuntimeType = ComponentCatalogByRuntimeType();
        const auto nameIt = byName.find(typeName);
        const auto runtimeIt = byRuntimeType.find(descriptor.m_RuntimeType);

        if (nameIt != byName.end())
        {
            if (nameIt->second.m_TypeId != typeId
                || nameIt->second.m_RuntimeType != descriptor.m_RuntimeType
                || nameIt->second.m_Factory != descriptor.m_Factory)
            {
                return Ant::Reflection::RegistrationResult::Failure(
                    "scene component reflection name already has a different canonical TypeId, runtime type, or factory: "
                    + typeName);
            }
            if (runtimeIt == byRuntimeType.end() || runtimeIt->second != typeName)
            {
                return Ant::Reflection::RegistrationResult::Failure(
                    "scene component reflection catalog is inconsistent for type: " + typeName);
            }
        }
        else if (runtimeIt != byRuntimeType.end())
        {
            return Ant::Reflection::RegistrationResult::Failure(
                "scene component runtime type already registered as: " + runtimeIt->second);
        }

        const bool bCatalogAlreadyRegistered = nameIt != byName.end();
        bool bNameInserted = false;
        bool bRuntimeTypeInserted = false;
        if (!bCatalogAlreadyRegistered)
        {
            try
            {
                bNameInserted = byName.emplace(
                    typeName,
                    ComponentCatalogEntry{
                        .m_TypeId = typeId,
                        .m_RuntimeType = descriptor.m_RuntimeType,
                        .m_Factory = descriptor.m_Factory,
                    }).second;
                bRuntimeTypeInserted = byRuntimeType.emplace(
                    descriptor.m_RuntimeType,
                    typeName).second;
            }
            catch (...)
            {
                if (bRuntimeTypeInserted)
                {
                    byRuntimeType.erase(descriptor.m_RuntimeType);
                }
                if (bNameInserted)
                {
                    byName.erase(typeName);
                }
                throw;
            }
        }

        Ant::Reflection::RegistrationResult registration;
        try
        {
            registration = registry.RegisterType(std::move(descriptor.m_TypeInfo));
        }
        catch (...)
        {
            if (!bCatalogAlreadyRegistered)
            {
                byRuntimeType.erase(descriptor.m_RuntimeType);
                byName.erase(typeName);
            }
            throw;
        }

        if (!registration.m_bSuccess && !bCatalogAlreadyRegistered)
        {
            byRuntimeType.erase(descriptor.m_RuntimeType);
            byName.erase(typeName);
        }
        return registration;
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
        result = MergeRegistration(
            result,
            RegisterSceneComponentReflection(
                registry,
                SceneComponentReflectionDescriptor{
                    .m_TypeInfo = std::move(actorComponentType),
                    .m_RuntimeType = std::type_index(typeid(ActorComponent)),
                    .m_Factory = nullptr,
                }));

        Ant::Reflection::TypeInfo sceneComponentType(
            Ant::Reflection::TypeId::For<SceneComponent>(),
            "SceneComponent",
            "Scene",
            sizeof(SceneComponent));
        sceneComponentType.SetBaseType(Ant::Reflection::TypeId::For<ActorComponent>(), "ActorComponent");
        sceneComponentType.SetConstructible(true);
        AddSceneComponentProperties(sceneComponentType);
        result = MergeRegistration(
            result,
            RegisterSceneComponentReflection(
                registry,
                SceneComponentReflectionDescriptor{
                    .m_TypeInfo = std::move(sceneComponentType),
                    .m_RuntimeType = std::type_index(typeid(SceneComponent)),
                    .m_Factory = &MakeSceneComponent,
                }));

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
        result = MergeRegistration(
            result,
            RegisterSceneComponentReflection(
                registry,
                SceneComponentReflectionDescriptor{
                    .m_TypeInfo = std::move(meshComponentType),
                    .m_RuntimeType = std::type_index(typeid(StaticMeshComponent)),
                    .m_Factory = &MakeStaticMeshComponent,
                }));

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
        result = MergeRegistration(
            result,
            RegisterSceneComponentReflection(
                registry,
                SceneComponentReflectionDescriptor{
                    .m_TypeInfo = std::move(cameraComponentType),
                    .m_RuntimeType = std::type_index(typeid(CameraComponent)),
                    .m_Factory = &MakeCameraComponent,
                }));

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
        result = MergeRegistration(
            result,
            RegisterSceneComponentReflection(
                registry,
                SceneComponentReflectionDescriptor{
                    .m_TypeInfo = std::move(lightComponentType),
                    .m_RuntimeType = std::type_index(typeid(DirectionalLightComponent)),
                    .m_Factory = &MakeDirectionalLightComponent,
                }));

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

        const auto catalogIt = ComponentCatalogByName().find(typeName);
        if (catalogIt == ComponentCatalogByName().end()
            || catalogIt->second.m_TypeId != typeInfo->GetId()
            || catalogIt->second.m_Factory == nullptr)
        {
            return nullptr;
        }

        Ant::UniquePtr<ActorComponent> component = catalogIt->second.m_Factory();
        if (component != nullptr
            && std::type_index(typeid(*component)) != catalogIt->second.m_RuntimeType)
        {
            return nullptr;
        }
        return component;
    }

    std::string GetComponentReflectionTypeName(const ActorComponent& component)
    {
        const auto found = ComponentCatalogByRuntimeType().find(
            std::type_index(typeid(component)));
        return found != ComponentCatalogByRuntimeType().end()
            ? found->second
            : std::string{};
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
