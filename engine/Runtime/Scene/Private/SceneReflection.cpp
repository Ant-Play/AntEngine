#include "SceneReflection.h"
#include "ScenePropertyValidation.h"
#include "PreparedAuthoredPropertyAccess.h"
#include "ReflectedSceneObjectTypeAccess.h"

#include "Actor.h"
#include "ActorTypeCatalog.h"
#include "BoxColliderPropertyAccess.h"
#include "FoliagePropertyAccess.h"
#include "RigidBodyPropertyAccess.h"
#include "DetachedSceneObjectValidator.h"
#include "CameraComponent.h"
#include "DirectionalLightComponent.h"
#include "HeightfieldColliderComponent.h"
#include "LightingPropertyAccess.h"
#include "SceneComponent.h"
#include "StaticMeshComponent.h"

#include "FunctionInfo.h"
#include "PropertyInfo.h"
#include "PropertyValue.h"
#include "TypeId.h"
#include "TypeInfo.h"

#include <cmath>
#include <map>
#include <string>
#include <stdexcept>
#include <typeindex>
#include <utility>

namespace Ant::Scene
{
    SceneComponentTypeDescriptor::SceneComponentTypeDescriptor(
        std::string reflectedTypeName,
        Ant::Reflection::TypeId typeId,
        std::type_index runtimeType)
        : m_ReflectedTypeName(std::move(reflectedTypeName))
        , m_TypeId(typeId)
        , m_RuntimeType(runtimeType)
    {
    }

    std::string_view SceneComponentTypeDescriptor::GetReflectedTypeName()
        const noexcept
    {
        return m_ReflectedTypeName;
    }

    Ant::Reflection::TypeId SceneComponentTypeDescriptor::GetTypeId()
        const noexcept
    {
        return m_TypeId;
    }

    std::type_index SceneComponentTypeDescriptor::GetRuntimeType()
        const noexcept
    {
        return m_RuntimeType;
    }

    namespace
    {
        struct ComponentCatalogEntry
        {
            SceneComponentTypeDescriptor m_Descriptor;
            Ant::Reflection::TypeId m_TypeId;
            std::type_index m_RuntimeType;
            SceneComponentFactory m_Factory = nullptr;
        };

        std::map<std::string, ComponentCatalogEntry, std::less<>>&
        ComponentCatalogByName()
        {
            static std::map<
                std::string,
                ComponentCatalogEntry,
                std::less<>> catalog;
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

        Ant::Reflection::PropertyValidationResult ValidateRelativeTransformValue(
            const Ant::Reflection::PropertyValue& value)
        {
            if (!value.AsTransform().IsValid())
            {
                return Ant::Reflection::PropertyValidationResult::Failure(
                    "relative transform must be finite and have a normalized rotation");
            }
            return Ant::Reflection::PropertyValidationResult::Success();
        }

        Ant::Reflection::PropertyValidationResult ValidateFiniteColorValue(
            const Ant::Reflection::PropertyValue& value)
        {
            const Ant::Math::LinearColor& color = value.AsLinearColor();
            if (!IsFiniteSceneColor(color))
            {
                return Ant::Reflection::PropertyValidationResult::Failure(
                    "color channels must be finite");
            }
            return Ant::Reflection::PropertyValidationResult::Success();
        }

        Ant::Reflection::PropertyValidationResult ValidateCameraFieldOfViewValue(
            const Ant::Reflection::PropertyValue& value)
        {
            const double fieldOfViewYDegrees = value.AsDouble();
            if (!std::isfinite(fieldOfViewYDegrees)
                || fieldOfViewYDegrees <= 0.0
                || fieldOfViewYDegrees >= 180.0)
            {
                return Ant::Reflection::PropertyValidationResult::Failure(
                    "camera field of view must be finite and in (0, 180)");
            }
            return Ant::Reflection::PropertyValidationResult::Success();
        }

        Ant::Reflection::PropertyValidationResult ValidateCameraAspectRatioValue(
            const Ant::Reflection::PropertyValue& value)
        {
            const double aspectRatio = value.AsDouble();
            if (!std::isfinite(aspectRatio) || aspectRatio <= 0.0)
            {
                return Ant::Reflection::PropertyValidationResult::Failure(
                    "camera aspect ratio must be finite and positive");
            }
            return Ant::Reflection::PropertyValidationResult::Success();
        }

        Ant::Reflection::PropertyValidationResult ValidateCameraNearClipPlaneValue(
            const Ant::Reflection::PropertyValue& value)
        {
            const double nearClipPlane = value.AsDouble();
            if (!std::isfinite(nearClipPlane) || nearClipPlane <= 0.0)
            {
                return Ant::Reflection::PropertyValidationResult::Failure(
                    "camera near clip plane must be finite and positive");
            }
            return Ant::Reflection::PropertyValidationResult::Success();
        }

        Ant::Reflection::PropertyValidationResult ValidateCameraFarClipPlaneValue(
            const Ant::Reflection::PropertyValue& value)
        {
            const double farClipPlane = value.AsDouble();
            if (!std::isfinite(farClipPlane) || farClipPlane <= 0.0)
            {
                return Ant::Reflection::PropertyValidationResult::Failure(
                    "camera far clip plane must be finite and positive");
            }
            return Ant::Reflection::PropertyValidationResult::Success();
        }

        Ant::Reflection::PropertyValidationResult ValidateCameraPerspectiveTuple(
            double fieldOfViewYDegrees,
            double aspectRatio,
            double nearClipPlane,
            double farClipPlane)
        {
            if (!std::isfinite(fieldOfViewYDegrees)
                || !std::isfinite(aspectRatio)
                || !std::isfinite(nearClipPlane)
                || !std::isfinite(farClipPlane)
                || fieldOfViewYDegrees <= 0.0
                || fieldOfViewYDegrees >= 180.0
                || aspectRatio <= 0.0
                || nearClipPlane <= 0.0
                || farClipPlane <= nearClipPlane)
            {
                return Ant::Reflection::PropertyValidationResult::Failure(
                    "camera perspective tuple must satisfy 0 < FOV < 180, aspect > 0, near > 0, and far > near");
            }
            return Ant::Reflection::PropertyValidationResult::Success();
        }

        Ant::Reflection::PropertyValidationResult ValidateNonNegativeFiniteFloatValue(
            const Ant::Reflection::PropertyValue& value)
        {
            const float number = value.AsFloat();
            if (!std::isfinite(number) || number < 0.0f)
            {
                return Ant::Reflection::PropertyValidationResult::Failure(
                    "value must be finite and non-negative");
            }
            return Ant::Reflection::PropertyValidationResult::Success();
        }

        template <class Component>
        Ant::Reflection::PropertyInfo AssetReferenceProperty(
            std::string name,
            Ant::Reflection::PropertyFlags flags,
            std::function<Ant::Asset::AssetReference(const Component&)> getter,
            std::function<void(Component&, Ant::Asset::AssetReference)> setter,
            Ant::Reflection::PreparedPropertyWriteAccess<Component, Ant::Asset::AssetReference> preparedAccess,
            Ant::Reflection::PropertyEditorMetadata metadata,
            Ant::Asset::AssetType expectedType = Ant::Asset::AssetType::Unknown)
        {
            Ant::Reflection::PropertyInfo property(
                std::move(name),
                Ant::Reflection::PropertyValueType::AssetReference,
                flags,
                Ant::Reflection::PropertyTransactionPolicy::CustomChange,
                [getter = std::move(getter)](const void* object)
                {
                    const auto& component = *static_cast<const Component*>(object);
                    return Ant::Reflection::PropertyAccessResult::Success(
                        Ant::Reflection::PropertyValue::FromAssetReference(getter(component).ToSerializedString()));
                },
                [setter = std::move(setter)](void* object, const Ant::Reflection::PropertyValue& value)
                {
                    auto& component = *static_cast<Component*>(object);
                    Ant::Result<Ant::Asset::AssetReference, std::string> reference =
                        Ant::Asset::AssetReference::Parse(value.AsAssetReference().m_Path);
                    if (!reference.HasValue())
                    {
                        return Ant::Reflection::PropertyAccessResult::Failure(reference.GetError());
                    }
                    setter(component, reference.GetValue());
                    return Ant::Reflection::PropertyAccessResult::Success();
                },
                std::move(metadata),
                [expectedType](const Ant::Reflection::PropertyValue& value)
                {
                    const auto parsed = Ant::Asset::AssetReference::Parse(
                        value.AsAssetReference().m_Path);
                    if (!parsed)
                        return Ant::Reflection::PropertyValidationResult::Failure(parsed.GetError());
                    const auto hint = parsed.GetValue().GetTypeHint();
                    if (expectedType != Ant::Asset::AssetType::Unknown &&
                        hint != Ant::Asset::AssetType::Unknown && hint != expectedType)
                        return Ant::Reflection::PropertyValidationResult::Failure("asset reference has the wrong type");
                    return Ant::Reflection::PropertyValidationResult::Success();
                });
            return Ant::Reflection::PropertyInfo::WithPreparedWrite<
                Component,
                Ant::Asset::AssetReference>(
                std::move(property),
                preparedAccess,
                [](const Ant::Reflection::PropertyValue& value)
                {
                    auto parsed = Ant::Asset::AssetReference::Parse(
                        value.AsAssetReference().m_Path);
                    if (!parsed.HasValue())
                    {
                        throw std::invalid_argument(parsed.GetError());
                    }
                    return std::move(parsed.GetValue());
                });
        }

        void AddSceneComponentProperties(Ant::Reflection::TypeInfo& type)
        {
            type.AddProperty(Ant::Reflection::PropertyInfo::CreateWithPreparedWrite<SceneComponent, Ant::Math::Transform>(
                "RelativeTransform",
                Ant::Reflection::PropertyValueType::Transform,
                Ant::Reflection::PropertyFlags::Editable
                    | Ant::Reflection::PropertyFlags::Serializable
                    | Ant::Reflection::PropertyFlags::ScriptVisible,
                Ant::Reflection::PropertyTransactionPolicy::AutomaticValue,
                [](const SceneComponent& component) { return component.GetRelativeTransform(); },
                [](SceneComponent& component, const Ant::Math::Transform& transform) { component.SetRelativeTransform(transform); },
                Ant::Reflection::PreparedPropertyWriteAccess<
                    SceneComponent,
                    Ant::Math::Transform>{
                    .m_CaptureAuthorization =
                        &PreparedAuthoredPropertyAccess::
                            CaptureComponentAuthorization,
                    .m_Apply = &PreparedAuthoredPropertyAccess::
                        ApplySceneRelativeTransform,
                },
                Ant::Reflection::PropertyEditorMetadata{
                    .m_DisplayName = "Relative Transform",
                    .m_Category = "Transform",
                },
                &ValidateRelativeTransformValue));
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
                        .m_Descriptor = SceneComponentTypeDescriptor(
                            typeName,
                            typeId,
                            descriptor.m_RuntimeType),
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
        actorType.SetConstructible(true);
        actorType.AddProperty(Ant::Reflection::PropertyInfo::CreateWithPreparedWrite<Actor, std::string>(
            "DebugLabel",
            Ant::Reflection::PropertyValueType::String,
            Ant::Reflection::PropertyFlags::Editable | Ant::Reflection::PropertyFlags::Serializable | Ant::Reflection::PropertyFlags::ScriptVisible,
            Ant::Reflection::PropertyTransactionPolicy::AutomaticValue,
            [](const Actor& actor) { return actor.GetDebugLabel(); },
            [](Actor& actor, const std::string& label) { actor.SetDebugLabel(label); },
            Ant::Reflection::PreparedPropertyWriteAccess<Actor, std::string>{
                .m_CaptureAuthorization =
                    &PreparedAuthoredPropertyAccess::CaptureActorAuthorization,
                .m_Apply =
                    &PreparedAuthoredPropertyAccess::ApplyActorDebugLabel,
            },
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
        actorComponentType.AddProperty(Ant::Reflection::PropertyInfo::CreateWithPreparedWrite<ActorComponent, bool>(
            "Active",
            Ant::Reflection::PropertyValueType::Bool,
            Ant::Reflection::PropertyFlags::Editable | Ant::Reflection::PropertyFlags::Serializable,
            Ant::Reflection::PropertyTransactionPolicy::AutomaticValue,
            [](const ActorComponent& component) { return component.IsActive(); },
            [](ActorComponent& component, bool bActive) { component.SetActive(bActive); },
            Ant::Reflection::PreparedPropertyWriteAccess<
                ActorComponent,
                bool>{
                .m_CaptureAuthorization =
                    &PreparedAuthoredPropertyAccess::
                        CaptureComponentAuthorization,
                .m_Apply =
                    &PreparedAuthoredPropertyAccess::ApplyComponentActive,
            },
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
        meshComponentType.AddProperty(AssetReferenceProperty<StaticMeshComponent>(
            "StaticMesh",
            Ant::Reflection::PropertyFlags::Editable | Ant::Reflection::PropertyFlags::Serializable,
            [](const StaticMeshComponent& component) { return component.GetStaticMeshReference(); },
            [](StaticMeshComponent& component, Ant::Asset::AssetReference reference) { component.SetStaticMeshReference(std::move(reference)); },
            Ant::Reflection::PreparedPropertyWriteAccess<
                StaticMeshComponent,
                Ant::Asset::AssetReference>{
                .m_CaptureAuthorization = &PreparedAuthoredPropertyAccess::CaptureComponentAuthorization,
                .m_Apply = &PreparedAuthoredPropertyAccess::ApplyStaticMeshReference,
            },
            Ant::Reflection::PropertyEditorMetadata{
                .m_DisplayName = "Static Mesh",
                .m_Category = "Mesh",
            }));
        meshComponentType.AddProperty(AssetReferenceProperty<StaticMeshComponent>(
            "Material",
            Ant::Reflection::PropertyFlags::Editable | Ant::Reflection::PropertyFlags::Serializable,
            [](const StaticMeshComponent& component) { return component.GetMaterialReference(); },
            [](StaticMeshComponent& component, Ant::Asset::AssetReference reference) { component.SetMaterialReference(std::move(reference)); },
            Ant::Reflection::PreparedPropertyWriteAccess<
                StaticMeshComponent,
                Ant::Asset::AssetReference>{
                .m_CaptureAuthorization = &PreparedAuthoredPropertyAccess::CaptureComponentAuthorization,
                .m_Apply = &PreparedAuthoredPropertyAccess::ApplyMaterialReference,
            },
            Ant::Reflection::PropertyEditorMetadata{
                .m_DisplayName = "Material",
                .m_Category = "Material",
            }));
        meshComponentType.AddProperty(Ant::Reflection::PropertyInfo::CreateWithPreparedWrite<StaticMeshComponent, Ant::Math::LinearColor>(
            "MaterialBaseColor",
            Ant::Reflection::PropertyValueType::LinearColor,
            Ant::Reflection::PropertyFlags::Editable | Ant::Reflection::PropertyFlags::Serializable | Ant::Reflection::PropertyFlags::ScriptVisible,
            Ant::Reflection::PropertyTransactionPolicy::AutomaticValue,
            [](const StaticMeshComponent& component) { return component.GetMaterialBaseColor(); },
            [](StaticMeshComponent& component, const Ant::Math::LinearColor& baseColor) { component.SetMaterialBaseColor(baseColor); },
            Ant::Reflection::PreparedPropertyWriteAccess<
                StaticMeshComponent,
                Ant::Math::LinearColor>{
                .m_CaptureAuthorization =
                    &PreparedAuthoredPropertyAccess::
                        CaptureComponentAuthorization,
                .m_Apply = &PreparedAuthoredPropertyAccess::
                    ApplyMaterialBaseColor,
            },
            Ant::Reflection::PropertyEditorMetadata{
                .m_DisplayName = "Material Base Color",
                .m_Category = "Material",
            },
            &ValidateFiniteColorValue));
        meshComponentType.AddFunction(Ant::Reflection::FunctionInfo(
            "SetMaterialBaseColor",
            Ant::Reflection::FunctionFlags::ScriptCallable,
            { Ant::Reflection::FunctionArgumentInfo{ "BaseColor", Ant::Reflection::PropertyValueType::LinearColor } },
            Ant::Reflection::PropertyValueType::None,
            [](void* object, std::span<const Ant::Reflection::PropertyValue> arguments)
            {
                const auto validation = ValidateFiniteColorValue(arguments[0]);
                if (!validation.m_bSuccess)
                {
                    return Ant::Reflection::FunctionCallResult::Failure(validation.m_Message);
                }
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

        Ant::Reflection::TypeInfo foliageType(Ant::Reflection::TypeId::For<FoliageComponent>(),
            "FoliageComponent","Scene",sizeof(FoliageComponent));
        foliageType.SetBaseType(Ant::Reflection::TypeId::For<StaticMeshComponent>(),"StaticMeshComponent");
        foliageType.SetConstructible(true);
        FoliagePropertyAccess::AddProperties(foliageType);
        result=MergeRegistration(result,RegisterSceneComponentReflection(registry,{
            .m_TypeInfo=std::move(foliageType),.m_RuntimeType=std::type_index(typeid(FoliageComponent)),
            .m_Factory=[]()->Ant::UniquePtr<ActorComponent>{return Ant::MakeUnique<FoliageComponent>();}}));

        Ant::Reflection::TypeInfo cameraComponentType(
            Ant::Reflection::TypeId::For<CameraComponent>(),
            "CameraComponent",
            "Scene",
            sizeof(CameraComponent));
        cameraComponentType.SetBaseType(Ant::Reflection::TypeId::For<SceneComponent>(), "SceneComponent");
        cameraComponentType.SetConstructible(true);
        cameraComponentType.AddProperty(Ant::Reflection::PropertyInfo::CreateWithPreparedWrite<CameraComponent, double>(
            "FieldOfViewYDegrees",
            Ant::Reflection::PropertyValueType::Double,
            Ant::Reflection::PropertyFlags::Editable | Ant::Reflection::PropertyFlags::Serializable,
            Ant::Reflection::PropertyTransactionPolicy::AutomaticValue,
            [](const CameraComponent& camera) { return camera.GetFieldOfViewYDegrees(); },
            [](CameraComponent& camera, double value)
            {
                camera.SetPerspective(value, camera.GetAspectRatio(), camera.GetNearClipPlane(), camera.GetFarClipPlane());
            },
            Ant::Reflection::PreparedPropertyWriteAccess<CameraComponent, double>{
                .m_CaptureAuthorization = &PreparedAuthoredPropertyAccess::CaptureComponentAuthorization,
                .m_Apply = &PreparedAuthoredPropertyAccess::ApplyCameraFieldOfView,
            },
            Ant::Reflection::PropertyEditorMetadata{
                .m_DisplayName = "Field Of View",
                .m_Category = "Camera",
            },
            &ValidateCameraFieldOfViewValue,
            [](const void* object, const Ant::Reflection::PropertyValue& value)
            {
                const auto& camera = *static_cast<const CameraComponent*>(object);
                return ValidateCameraPerspectiveTuple(
                    value.AsDouble(),
                    camera.GetAspectRatio(),
                    camera.GetNearClipPlane(),
                    camera.GetFarClipPlane());
            }));
        cameraComponentType.AddProperty(Ant::Reflection::PropertyInfo::CreateWithPreparedWrite<CameraComponent, double>(
            "AspectRatio",
            Ant::Reflection::PropertyValueType::Double,
            Ant::Reflection::PropertyFlags::Editable | Ant::Reflection::PropertyFlags::Serializable,
            Ant::Reflection::PropertyTransactionPolicy::AutomaticValue,
            [](const CameraComponent& camera) { return camera.GetAspectRatio(); },
            [](CameraComponent& camera, double value)
            {
                camera.SetPerspective(camera.GetFieldOfViewYDegrees(), value, camera.GetNearClipPlane(), camera.GetFarClipPlane());
            },
            Ant::Reflection::PreparedPropertyWriteAccess<CameraComponent, double>{
                .m_CaptureAuthorization = &PreparedAuthoredPropertyAccess::CaptureComponentAuthorization,
                .m_Apply = &PreparedAuthoredPropertyAccess::ApplyCameraAspectRatio,
            },
            Ant::Reflection::PropertyEditorMetadata{
                .m_DisplayName = "Aspect Ratio",
                .m_Category = "Camera",
            },
            &ValidateCameraAspectRatioValue,
            [](const void* object, const Ant::Reflection::PropertyValue& value)
            {
                const auto& camera = *static_cast<const CameraComponent*>(object);
                return ValidateCameraPerspectiveTuple(
                    camera.GetFieldOfViewYDegrees(),
                    value.AsDouble(),
                    camera.GetNearClipPlane(),
                    camera.GetFarClipPlane());
            }));
        cameraComponentType.AddProperty(Ant::Reflection::PropertyInfo::CreateWithPreparedWrite<CameraComponent, double>(
            "NearClipPlane",
            Ant::Reflection::PropertyValueType::Double,
            Ant::Reflection::PropertyFlags::Editable | Ant::Reflection::PropertyFlags::Serializable,
            Ant::Reflection::PropertyTransactionPolicy::AutomaticValue,
            [](const CameraComponent& camera) { return camera.GetNearClipPlane(); },
            [](CameraComponent& camera, double value)
            {
                camera.SetPerspective(camera.GetFieldOfViewYDegrees(), camera.GetAspectRatio(), value, camera.GetFarClipPlane());
            },
            Ant::Reflection::PreparedPropertyWriteAccess<CameraComponent, double>{
                .m_CaptureAuthorization = &PreparedAuthoredPropertyAccess::CaptureComponentAuthorization,
                .m_Apply = &PreparedAuthoredPropertyAccess::ApplyCameraNearClipPlane,
            },
            Ant::Reflection::PropertyEditorMetadata{
                .m_DisplayName = "Near Clip Plane",
                .m_Category = "Camera",
            },
            &ValidateCameraNearClipPlaneValue,
            [](const void* object, const Ant::Reflection::PropertyValue& value)
            {
                const auto& camera = *static_cast<const CameraComponent*>(object);
                return ValidateCameraPerspectiveTuple(
                    camera.GetFieldOfViewYDegrees(),
                    camera.GetAspectRatio(),
                    value.AsDouble(),
                    camera.GetFarClipPlane());
            }));
        cameraComponentType.AddProperty(Ant::Reflection::PropertyInfo::CreateWithPreparedWrite<CameraComponent, double>(
            "FarClipPlane",
            Ant::Reflection::PropertyValueType::Double,
            Ant::Reflection::PropertyFlags::Editable | Ant::Reflection::PropertyFlags::Serializable,
            Ant::Reflection::PropertyTransactionPolicy::AutomaticValue,
            [](const CameraComponent& camera) { return camera.GetFarClipPlane(); },
            [](CameraComponent& camera, double value)
            {
                camera.SetPerspective(camera.GetFieldOfViewYDegrees(), camera.GetAspectRatio(), camera.GetNearClipPlane(), value);
            },
            Ant::Reflection::PreparedPropertyWriteAccess<CameraComponent, double>{
                .m_CaptureAuthorization = &PreparedAuthoredPropertyAccess::CaptureComponentAuthorization,
                .m_Apply = &PreparedAuthoredPropertyAccess::ApplyCameraFarClipPlane,
            },
            Ant::Reflection::PropertyEditorMetadata{
                .m_DisplayName = "Far Clip Plane",
                .m_Category = "Camera",
            },
            &ValidateCameraFarClipPlaneValue,
            [](const void* object, const Ant::Reflection::PropertyValue& value)
            {
                const auto& camera = *static_cast<const CameraComponent*>(object);
                return ValidateCameraPerspectiveTuple(
                    camera.GetFieldOfViewYDegrees(),
                    camera.GetAspectRatio(),
                    camera.GetNearClipPlane(),
                    value.AsDouble());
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
        LightingPropertyAccess::AddDirectional(lightComponentType);
        lightComponentType.AddProperty(Ant::Reflection::PropertyInfo::CreateWithPreparedWrite<DirectionalLightComponent, bool>(
            "Enabled",
            Ant::Reflection::PropertyValueType::Bool,
            Ant::Reflection::PropertyFlags::Editable | Ant::Reflection::PropertyFlags::Serializable,
            Ant::Reflection::PropertyTransactionPolicy::AutomaticValue,
            [](const DirectionalLightComponent& light) { return light.IsLightEnabled(); },
            [](DirectionalLightComponent& light, bool bEnabled) { light.SetLightEnabled(bEnabled); },
            Ant::Reflection::PreparedPropertyWriteAccess<DirectionalLightComponent, bool>{
                .m_CaptureAuthorization = &PreparedAuthoredPropertyAccess::CaptureComponentAuthorization,
                .m_Apply = &PreparedAuthoredPropertyAccess::ApplyDirectionalLightEnabled,
            },
            Ant::Reflection::PropertyEditorMetadata{
                .m_DisplayName = "Enabled",
                .m_Category = "Light",
            }));
        lightComponentType.AddProperty(Ant::Reflection::PropertyInfo::CreateWithPreparedWrite<DirectionalLightComponent, Ant::Math::LinearColor>(
            "Color",
            Ant::Reflection::PropertyValueType::LinearColor,
            Ant::Reflection::PropertyFlags::Editable | Ant::Reflection::PropertyFlags::Serializable,
            Ant::Reflection::PropertyTransactionPolicy::AutomaticValue,
            [](const DirectionalLightComponent& light) { return light.GetLightColor(); },
            [](DirectionalLightComponent& light, const Ant::Math::LinearColor& color) { light.SetLightColor(color); },
            Ant::Reflection::PreparedPropertyWriteAccess<DirectionalLightComponent, Ant::Math::LinearColor>{
                .m_CaptureAuthorization = &PreparedAuthoredPropertyAccess::CaptureComponentAuthorization,
                .m_Apply = &PreparedAuthoredPropertyAccess::ApplyDirectionalLightColor,
            },
            Ant::Reflection::PropertyEditorMetadata{
                .m_DisplayName = "Color",
                .m_Category = "Light",
            },
            &ValidateFiniteColorValue));
        lightComponentType.AddProperty(Ant::Reflection::PropertyInfo::CreateWithPreparedWrite<DirectionalLightComponent, float>(
            "Intensity",
            Ant::Reflection::PropertyValueType::Float,
            Ant::Reflection::PropertyFlags::Editable | Ant::Reflection::PropertyFlags::Serializable,
            Ant::Reflection::PropertyTransactionPolicy::AutomaticValue,
            [](const DirectionalLightComponent& light) { return light.GetIntensity(); },
            [](DirectionalLightComponent& light, float intensity) { light.SetIntensity(intensity); },
            Ant::Reflection::PreparedPropertyWriteAccess<DirectionalLightComponent, float>{
                .m_CaptureAuthorization = &PreparedAuthoredPropertyAccess::CaptureComponentAuthorization,
                .m_Apply = &PreparedAuthoredPropertyAccess::ApplyDirectionalLightIntensity,
            },
            Ant::Reflection::PropertyEditorMetadata{
                .m_DisplayName = "Intensity",
                .m_Category = "Light",
                .m_MinValue = 0.0,
            },
            &ValidateNonNegativeFiniteFloatValue));
        lightComponentType.AddProperty(Ant::Reflection::PropertyInfo::CreateReadOnly<DirectionalLightComponent, Ant::Math::Vector3>(
            "Direction",
            Ant::Reflection::PropertyValueType::Vector3,
            Ant::Reflection::PropertyFlags::ReadOnly
                | Ant::Reflection::PropertyFlags::Advanced,
            Ant::Reflection::PropertyTransactionPolicy::NotTransactional,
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

        Ant::Reflection::TypeInfo skyType(Ant::Reflection::TypeId::For<SkyLightComponent>(), "SkyLightComponent", "Scene", sizeof(SkyLightComponent));
        skyType.SetBaseType(Ant::Reflection::TypeId::For<SceneComponent>(), "SceneComponent");
        skyType.SetConstructible(true);
        LightingPropertyAccess::AddSky(skyType);
        skyType.AddProperty(AssetReferenceProperty<SkyLightComponent>(
            "Environment",
            Ant::Reflection::PropertyFlags::Editable | Ant::Reflection::PropertyFlags::Serializable |
                Ant::Reflection::PropertyFlags::DefaultIfMissing,
            [](const SkyLightComponent& sky) { return sky.GetEnvironmentReference(); },
            [](SkyLightComponent& sky, Ant::Asset::AssetReference reference) {
                sky.SetEnvironmentReference(std::move(reference));
            },
            {.m_CaptureAuthorization = &PreparedAuthoredPropertyAccess::CaptureComponentAuthorization,
             .m_Apply = &LightingPropertyAccess::ApplySkyEnvironment},
            {.m_DisplayName = "Environment", .m_Category = "Lighting"}));
        result = MergeRegistration(result, RegisterSceneComponentReflection(registry, {
            .m_TypeInfo = std::move(skyType), .m_RuntimeType = std::type_index(typeid(SkyLightComponent)),
            .m_Factory = []() -> Ant::UniquePtr<ActorComponent> { return Ant::MakeUnique<SkyLightComponent>(); }}));

        Ant::Reflection::TypeInfo pointType(Ant::Reflection::TypeId::For<PointLightComponent>(),
            "PointLightComponent", "Scene", sizeof(PointLightComponent));
        pointType.SetBaseType(Ant::Reflection::TypeId::For<SceneComponent>(), "SceneComponent");
        pointType.SetConstructible(true);
        LightingPropertyAccess::AddPoint(pointType);
        result = MergeRegistration(result, RegisterSceneComponentReflection(registry, {
            .m_TypeInfo = std::move(pointType), .m_RuntimeType = std::type_index(typeid(PointLightComponent)),
            .m_Factory = []() -> Ant::UniquePtr<ActorComponent> { return Ant::MakeUnique<PointLightComponent>(); }}));

        Ant::Reflection::TypeInfo spotType(Ant::Reflection::TypeId::For<SpotLightComponent>(),
            "SpotLightComponent", "Scene", sizeof(SpotLightComponent));
        spotType.SetBaseType(Ant::Reflection::TypeId::For<PointLightComponent>(), "PointLightComponent");
        spotType.SetConstructible(true);
        LightingPropertyAccess::AddSpot(spotType);
        result = MergeRegistration(result, RegisterSceneComponentReflection(registry, {
            .m_TypeInfo = std::move(spotType), .m_RuntimeType = std::type_index(typeid(SpotLightComponent)),
            .m_Factory = []() -> Ant::UniquePtr<ActorComponent> { return Ant::MakeUnique<SpotLightComponent>(); }}));

        Ant::Reflection::TypeInfo boxColliderType(Ant::Reflection::TypeId::For<BoxColliderComponent>(),
            "BoxColliderComponent", "Scene", sizeof(BoxColliderComponent));
        boxColliderType.SetBaseType(Ant::Reflection::TypeId::For<SceneComponent>(), "SceneComponent");
        boxColliderType.SetConstructible(true);
        BoxColliderPropertyAccess::AddProperties(boxColliderType);
        result = MergeRegistration(result, RegisterSceneComponentReflection(registry, {
            .m_TypeInfo = std::move(boxColliderType), .m_RuntimeType = std::type_index(typeid(BoxColliderComponent)),
            .m_Factory = []() -> Ant::UniquePtr<ActorComponent> { return Ant::MakeUnique<BoxColliderComponent>(); }}));

        Ant::Reflection::TypeInfo rigidBodyType(Ant::Reflection::TypeId::For<RigidBodyComponent>(),
            "RigidBodyComponent", "Scene", sizeof(RigidBodyComponent));
        rigidBodyType.SetBaseType(Ant::Reflection::TypeId::For<ActorComponent>(), "ActorComponent");
        rigidBodyType.SetConstructible(true);
        RigidBodyPropertyAccess::AddProperties(rigidBodyType);
        result = MergeRegistration(result, RegisterSceneComponentReflection(registry, {
            .m_TypeInfo = std::move(rigidBodyType), .m_RuntimeType = std::type_index(typeid(RigidBodyComponent)),
            .m_Factory = []() -> Ant::UniquePtr<ActorComponent> { return Ant::MakeUnique<RigidBodyComponent>(); }}));

        Ant::Reflection::TypeInfo heightfieldType(Ant::Reflection::TypeId::For<HeightfieldColliderComponent>(),
            "HeightfieldColliderComponent", "Scene", sizeof(HeightfieldColliderComponent));
        heightfieldType.SetBaseType(Ant::Reflection::TypeId::For<SceneComponent>(), "SceneComponent");
        heightfieldType.SetConstructible(true);
        heightfieldType.AddProperty(AssetReferenceProperty<HeightfieldColliderComponent>(
            "Heightfield",
            Ant::Reflection::PropertyFlags::Editable | Ant::Reflection::PropertyFlags::Serializable,
            [](const HeightfieldColliderComponent& component) { return component.GetHeightfieldReference(); },
            [](HeightfieldColliderComponent& component, Ant::Asset::AssetReference reference) {
                component.SetHeightfieldReference(std::move(reference));
            },
            {.m_CaptureAuthorization = &PreparedAuthoredPropertyAccess::CaptureComponentAuthorization,
             .m_Apply = &PreparedAuthoredPropertyAccess::ApplyHeightfieldReference},
            {.m_DisplayName = "Heightfield", .m_Category = "Collision"}, Ant::Asset::AssetType::Heightfield));
        result = MergeRegistration(result, RegisterSceneComponentReflection(registry, {
            .m_TypeInfo = std::move(heightfieldType),
            .m_RuntimeType = std::type_index(typeid(HeightfieldColliderComponent)),
            .m_Factory = []() -> Ant::UniquePtr<ActorComponent> { return Ant::MakeUnique<HeightfieldColliderComponent>(); }}));

        return result;
    }

    Ant::UniquePtr<ActorComponent> CreateComponentByTypeName(
        const Ant::Reflection::TypeRegistry& registry,
        const std::string& typeName)
    {
        return CreateDetachedComponentForSceneLoad(registry, typeName);
    }

    const SceneComponentTypeDescriptor* FindSceneComponentTypeDescriptor(
        const Ant::Reflection::TypeRegistry& registry,
        std::string_view reflectedTypeName) noexcept
    {
        if (!registry.IsFrozen())
        {
            return nullptr;
        }
        const auto found = ComponentCatalogByName().find(reflectedTypeName);
        const Ant::Reflection::TypeInfo* const reflected =
            registry.FindType(reflectedTypeName);
        if (found == ComponentCatalogByName().end()
            || reflected == nullptr
            || reflected->GetId() != found->second.m_TypeId
            || found->second.m_Descriptor.GetReflectedTypeName()
                != reflectedTypeName)
        {
            return nullptr;
        }
        return &found->second.m_Descriptor;
    }

    const SceneComponentTypeDescriptor* FindSceneComponentTypeDescriptor(
        const Ant::Reflection::TypeRegistry& registry,
        const ActorComponent& component) noexcept
    {
        const auto runtime = ComponentCatalogByRuntimeType().find(
            std::type_index(typeid(component)));
        if (runtime == ComponentCatalogByRuntimeType().end())
        {
            return nullptr;
        }
        const SceneComponentTypeDescriptor* const descriptor =
            FindSceneComponentTypeDescriptor(registry, runtime->second);
        return descriptor != nullptr
                && descriptor->GetRuntimeType()
                    == std::type_index(typeid(component))
            ? descriptor
            : nullptr;
    }

    Ant::UniquePtr<ActorComponent> CreateDetachedComponentForSceneLoad(
        const Ant::Reflection::TypeRegistry& registry,
        std::string_view reflectedTypeName)
    {
        const SceneComponentTypeDescriptor* const descriptor =
            FindSceneComponentTypeDescriptor(registry, reflectedTypeName);
        const auto catalog = ComponentCatalogByName().find(reflectedTypeName);
        const Ant::Reflection::TypeInfo* const reflected =
            registry.FindType(reflectedTypeName);
        if (descriptor == nullptr
            || catalog == ComponentCatalogByName().end()
            || reflected == nullptr
            || !reflected->IsConstructible()
            || catalog->second.m_Factory == nullptr)
        {
            return nullptr;
        }

        Ant::UniquePtr<ActorComponent> component =
            catalog->second.m_Factory();
        if (component == nullptr
            || std::type_index(typeid(*component))
                != descriptor->GetRuntimeType()
            || component->GetOwner() != nullptr
            || component->GetHandle().IsValid()
            || !DetachedSceneObjectValidator::
                IsCanonicalComponentShell(*component)
            || !DetachedSceneObjectValidator::HasValidSerializableDefaults(
                registry,
                *reflected,
                component.Get()))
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

    const Ant::Reflection::TypeInfo*
    ReflectedSceneObjectTypeAccess::ResolveActor(
        const Ant::Reflection::TypeRegistry& registry,
        const ActorTypeCatalog* catalog,
        const Actor& actor,
        std::string_view expectedReflectedTypeName) noexcept
    {
        if (!registry.IsFrozen())
        {
            return nullptr;
        }
        if (catalog == nullptr
            || !catalog->IsFrozen()
            || !catalog->IsFrozenAgainst(registry))
        {
            return nullptr;
        }
        const std::string_view canonicalName =
            catalog->GetReflectedTypeName(actor);
        if (canonicalName.empty()
            || (!expectedReflectedTypeName.empty()
                && expectedReflectedTypeName != canonicalName))
        {
            return nullptr;
        }
        const ActorTypeDescriptor* const descriptor =
            catalog->FindType(canonicalName);
        const Ant::Reflection::TypeInfo* const reflected =
            registry.FindType(canonicalName);
        return descriptor != nullptr && reflected != nullptr
                && descriptor->GetRuntimeType()
                    == std::type_index(typeid(actor))
                && descriptor->GetReflectedTypeName() == canonicalName
                && descriptor->GetTypeId() == reflected->GetId()
                && reflected->GetName() == canonicalName
            ? reflected
            : nullptr;
    }

    const Ant::Reflection::TypeInfo*
    ReflectedSceneObjectTypeAccess::ResolveComponent(
        const Ant::Reflection::TypeRegistry& registry,
        const ActorComponent& component,
        std::string_view expectedReflectedTypeName) noexcept
    {
        if (!registry.IsFrozen())
        {
            return nullptr;
        }
        const std::type_index runtimeType(typeid(component));
        const auto runtime = ComponentCatalogByRuntimeType().find(runtimeType);
        if (runtime == ComponentCatalogByRuntimeType().end()
            || (!expectedReflectedTypeName.empty()
                && expectedReflectedTypeName != runtime->second))
        {
            return nullptr;
        }
        const auto canonical = ComponentCatalogByName().find(runtime->second);
        const Ant::Reflection::TypeInfo* const reflected =
            registry.FindType(std::string_view(runtime->second));
        return canonical != ComponentCatalogByName().end()
                && reflected != nullptr
                && canonical->second.m_RuntimeType == runtimeType
                && canonical->second.m_TypeId == reflected->GetId()
                && reflected->GetName() == runtime->second
            ? reflected
            : nullptr;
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
