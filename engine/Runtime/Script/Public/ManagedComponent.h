#pragma once

#include "PropertyValue.h"
#include "SceneDocument.h"
#include "Serialization/Json.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Ant::Reflection
{
    struct RegistrationResult;
    class TypeRegistry;
}

namespace Ant::Scene { class Actor; }

namespace Ant::Script
{
    inline constexpr std::string_view ManagedComponentTypeName = "ManagedComponent";
    inline constexpr std::string_view ManagedSchemaFileName = "managed.schema.json";
    inline constexpr std::string_view ManagedSchemaPackagePath = "Game/managed.schema.json";

    enum class ManagedFieldKind { Boolean, Int32, Int64, Float32, Float64, String, Actor, Asset };

    struct ManagedField final
    {
        std::string m_Id;
        std::string m_DisplayName;
        ManagedFieldKind m_Kind;
        Ant::Reflection::PropertyValue m_Default;
    };

    struct ManagedType final
    {
        std::string m_Id;
        std::string m_DisplayName;
        std::string m_ClrType;
        bool m_bLegacy = false;
        std::vector<ManagedField> m_Fields;

        [[nodiscard]] const ManagedField* FindField(std::string_view id) const;
    };

    struct ManagedComponentSchema final
    {
        std::vector<ManagedType> m_Types;

        [[nodiscard]] const ManagedType* FindType(std::string_view id) const;
        [[nodiscard]] const ManagedType* FindClrType(std::string_view name) const;
    };

    struct ManagedBinding final
    {
        Ant::Scene::SceneObjectId m_Id;
        std::string m_TypeId;
        std::string m_ClrType;
        // Authored dispatch is distinct from legacy dispatch by CLR name.
        std::string m_DispatchType;
        std::string m_Arguments;
    };

    struct ManagedAuthoredField final
    {
        Ant::Scene::SceneObjectId m_Id;
        std::string m_Field;
        Ant::Reflection::PropertyValue m_Value;
    };

    struct ManagedAuthoredComponent final
    {
        Ant::Scene::SceneObjectId m_Id;
        std::string m_Type;
        std::string m_LegacyArguments;
        std::vector<ManagedAuthoredField> m_Fields;
        bool m_bActive = true;

        [[nodiscard]] Ant::Reflection::PropertyValue GetFieldValue(const ManagedField& field) const;
    };

    [[nodiscard]] ManagedComponentSchema ParseManagedComponentSchema(std::string_view json);
    [[nodiscard]] ManagedComponentSchema LoadManagedComponentSchema(const std::filesystem::path& path);
    [[nodiscard]] std::string_view ManagedFieldKindName(ManagedFieldKind kind);
    [[nodiscard]] std::string_view ManagedFieldComponentType(ManagedFieldKind kind);
    [[nodiscard]] bool IsManagedFieldComponentType(std::string_view name);
    [[nodiscard]] Ant::Reflection::PropertyValueType ManagedFieldValueType(ManagedFieldKind kind);
    [[nodiscard]] Ant::Reflection::PropertyValue ReadManagedFieldValue(
        ManagedFieldKind kind, const Ant::Json::Value& value);
    [[nodiscard]] Ant::Json::Value WriteManagedFieldValue(
        const Ant::Reflection::PropertyValue& value);
    void ValidateManagedFieldValue(
        ManagedFieldKind kind, const Ant::Reflection::PropertyValue& value);

    // The caller supplies stable IDs. Both new edits and old-scene migration use
    // these helpers to create ordinary reflected scene components.
    void AppendManagedComponentRecord(
        Ant::Serialization::SceneDocument& document, Ant::Serialization::SceneActorRecord& actor,
        Ant::Scene::SceneObjectId id, std::string type, std::string legacyArguments = "{}");
    void AppendManagedFieldRecord(
        Ant::Serialization::SceneDocument& document, Ant::Serialization::SceneActorRecord& actor,
        Ant::Scene::SceneObjectId id, Ant::Scene::SceneObjectId binding, const ManagedField& field,
        const Ant::Reflection::PropertyValue& value);

    [[nodiscard]] std::vector<ManagedBinding> ReadManagedBindings(
        const Ant::Scene::Actor& actor, const ManagedComponentSchema& schema);
    [[nodiscard]] std::optional<ManagedAuthoredComponent> ReadAuthoredManagedComponent(
        const Ant::Scene::Actor& actor, Ant::Scene::SceneObjectId id);
    void ValidateManagedScene(
        const Ant::Serialization::SceneDocument& document, const ManagedComponentSchema& schema);
    [[nodiscard]] Ant::Reflection::RegistrationResult RegisterManagedComponentReflection(
        Ant::Reflection::TypeRegistry& registry);
}
