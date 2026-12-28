#include "ManagedComponent.h"

#include "Actor.h"
#include "AssetImporter.h"
#include "AssetReference.h"
#include "IO/NativeIoPath.h"
#include "ManagedComponentReflection.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <set>
#include <stdexcept>

namespace Ant::Script
{
    using Ant::Json::Value;
    using Ant::Json::ValueType;
    using Ant::Reflection::PropertyValue;
    using Ant::Reflection::PropertyValueType;
    using Ant::Scene::SceneObjectId;
    using Ant::Serialization::SceneComponentRecord;

    namespace
    {
        struct FieldKindDescription
        {
            ManagedFieldKind m_Kind;
            std::string_view m_Name;
            std::string_view m_Component;
            PropertyValueType m_Value;
        };

        constexpr std::array FieldKinds{
            FieldKindDescription{ManagedFieldKind::Boolean, "bool", "ManagedBoolField", PropertyValueType::Bool},
            FieldKindDescription{ManagedFieldKind::Int32, "int32", "ManagedIntField", PropertyValueType::Int64},
            FieldKindDescription{ManagedFieldKind::Int64, "int64", "ManagedIntField", PropertyValueType::Int64},
            FieldKindDescription{ManagedFieldKind::Float32, "float32", "ManagedNumberField", PropertyValueType::Double},
            FieldKindDescription{ManagedFieldKind::Float64, "float64", "ManagedNumberField", PropertyValueType::Double},
            FieldKindDescription{ManagedFieldKind::String, "string", "ManagedStringField", PropertyValueType::String},
            FieldKindDescription{ManagedFieldKind::Actor, "actor", "ManagedActorField", PropertyValueType::SceneObjectReference},
            FieldKindDescription{ManagedFieldKind::Asset, "asset", "ManagedAssetField", PropertyValueType::AssetReference}
        };

        const FieldKindDescription& Describe(ManagedFieldKind kind)
        {
            const auto result = std::ranges::find(FieldKinds, kind, &FieldKindDescription::m_Kind);
            if (result == FieldKinds.end())
                throw std::runtime_error("unknown managed field kind");
            return *result;
        }

        ManagedFieldKind ParseKind(std::string_view name)
        {
            const auto result = std::ranges::find(FieldKinds, name, &FieldKindDescription::m_Name);
            if (result == FieldKinds.end())
                throw std::runtime_error("unknown managed field kind " + std::string(name));
            return result->m_Kind;
        }

        const Value& Member(const Value& value, std::string_view name, ValueType type)
        {
            if (value.GetType() == ValueType::Object)
            {
                const auto it = value.GetObject().find(name);
                if (it != value.GetObject().end() && it->second.GetType() == type)
                    return it->second;
            }
            throw std::runtime_error("invalid managed schema member " + std::string(name));
        }

        bool ValidId(std::string_view id)
        {
            return !id.empty() && id.size() <= 128 && std::ranges::all_of(id, [](unsigned char c) {
                return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                    (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.';
            });
        }

        Value::Object ReadArguments(std::string_view json)
        {
            auto parsed = Ant::Json::Parse(json);
            if (!parsed || parsed.GetValue().GetType() != ValueType::Object)
                throw std::runtime_error("LegacyArguments must be a JSON object");
            return parsed.GetValue().GetObject();
        }

        struct ActorBindings
        {
            std::vector<ManagedAuthoredComponent> m_Components;
            std::vector<std::pair<SceneObjectId, ManagedAuthoredField>> m_Fields;

            void AssignFields(bool validate)
            {
                for (auto& [binding, field] : m_Fields)
                {
                    const auto target = std::ranges::find(m_Components, binding, &ManagedAuthoredComponent::m_Id);
                    if (target != m_Components.end())
                        target->m_Fields.push_back(std::move(field));
                    else if (validate)
                        throw std::runtime_error("managed field " + field.m_Id.ToString()
                            + " refers to a binding on a different actor");
                }
            }
        };

        ActorBindings ReadActor(const Ant::Scene::Actor& actor, bool validate)
        {
            ActorBindings result;
            actor.ForEachComponent([&](const Ant::Scene::ActorComponent& component) {
                if (const auto* binding = dynamic_cast<const SceneManagedBinding*>(&component))
                    result.m_Components.push_back({binding->GetSceneObjectId(), binding->m_Key.AsString(),
                        binding->m_Value.AsString(), {}, binding->IsActive()});
                else if (const auto* field = dynamic_cast<const SceneManagedField*>(&component))
                    result.m_Fields.emplace_back(field->m_Binding.AsSceneObjectReference().m_Id,
                        ManagedAuthoredField{field->GetSceneObjectId(), field->m_Key.AsString(), field->m_Value});
            });
            result.AssignFields(validate);
            return result;
        }

        const PropertyValue& RecordValue(const SceneComponentRecord& record, std::string_view name)
        {
            const auto property = std::ranges::find(record.m_Properties, name,
                &Ant::Serialization::ScenePropertyRecord::m_Name);
            if (property == record.m_Properties.end())
                throw std::runtime_error("managed scene component " + record.m_Id.ToString() +
                    " is missing property " + std::string(name));
            return property->m_Value;
        }

        ActorBindings ReadActor(const Ant::Serialization::SceneActorRecord& actor)
        {
            ActorBindings result;
            for (const auto& component : actor.m_Components)
            {
                if (component.m_TypeName == ManagedComponentTypeName)
                    result.m_Components.push_back({component.m_Id, RecordValue(component, "TypeId").AsString(),
                        RecordValue(component, "LegacyArguments").AsString(), {}});
                else if (IsManagedFieldComponentType(component.m_TypeName))
                    result.m_Fields.emplace_back(RecordValue(component, "Binding").AsSceneObjectReference().m_Id,
                        ManagedAuthoredField{component.m_Id, RecordValue(component, "FieldId").AsString(),
                            RecordValue(component, "Value")});
            }
            result.AssignFields(true);
            return result;
        }

        ManagedBinding ResolveBinding(const ManagedAuthoredComponent& component,
            const ManagedComponentSchema& schema)
        {
            const auto context = component.m_Type + " at component " + component.m_Id.ToString();
            try
            {
                const auto* type = schema.FindType(component.m_Type);
                if (!type)
                    type = schema.FindClrType(component.m_Type);
                if (!type)
                    throw std::runtime_error("type is missing from the current managed assembly; restore the C# type or update the scene binding");
                auto args = ReadArguments(component.m_LegacyArguments);
                std::set<std::string_view> seen;
                for (const auto& stored : component.m_Fields)
                {
                    if (!ValidId(stored.m_Field) || !seen.insert(stored.m_Field).second)
                        throw std::runtime_error("empty, invalid or duplicate field ID " + stored.m_Field);
                    if (const auto* field = type->FindField(stored.m_Field))
                    {
                        try
                        {
                            ValidateManagedFieldValue(field->m_Kind, stored.m_Value);
                        }
                        catch (const std::exception& error)
                        {
                            throw std::runtime_error("field " + field->m_Id + " has incompatible data: " + error.what());
                        }
                        args.insert_or_assign(stored.m_Field, WriteManagedFieldValue(stored.m_Value));
                    }
                }
                for (const auto& field : type->m_Fields)
                {
                    const auto it = args.find(field.m_Id);
                    if (it == args.end())
                        args.emplace(field.m_Id, WriteManagedFieldValue(field.m_Default));
                    else
                    {
                        try
                        {
                            (void)ReadManagedFieldValue(field.m_Kind, it->second);
                        }
                        catch (const std::exception& error)
                        {
                            throw std::runtime_error("field " + field.m_Id + " has incompatible data: " + error.what());
                        }
                    }
                }
                return {component.m_Id, type->m_Id, type->m_ClrType,
                    type->m_bLegacy ? type->m_ClrType : "@" + type->m_Id,
                    Ant::Json::Write(Value::FromObject(std::move(args)), false)};
            }
            catch (const std::exception& error)
            {
                throw std::runtime_error("managed component " + context + ": " + error.what());
            }
        }

        void AppendRecord(Ant::Serialization::SceneDocument& document, Ant::Serialization::SceneActorRecord& actor,
            SceneObjectId id, std::string_view type,
            std::initializer_list<std::pair<const char*, PropertyValue>> properties)
        {
            SceneComponentRecord record;
            record.m_Id = id;
            record.m_TypeName = type;
            record.m_OwnerId = actor.m_Id;
            record.m_Properties.push_back({"Active", PropertyValueType::Bool, PropertyValue::FromBool(true), {}});
            for (const auto& [name, value] : properties)
                record.m_Properties.push_back({name, value.GetType(), value, {}});
            actor.m_Components.push_back(std::move(record));
            document.m_ComponentOrder.push_back(id);
        }
    }

    const ManagedField* ManagedType::FindField(std::string_view id) const
    {
        const auto found = std::ranges::find(m_Fields, id, &ManagedField::m_Id);
        return found == m_Fields.end() ? nullptr : &*found;
    }

    const ManagedType* ManagedComponentSchema::FindType(std::string_view id) const
    {
        const auto found = std::ranges::find(m_Types, id, &ManagedType::m_Id);
        return found == m_Types.end() ? nullptr : &*found;
    }

    const ManagedType* ManagedComponentSchema::FindClrType(std::string_view name) const
    {
        const auto found = std::ranges::find(m_Types, name, &ManagedType::m_ClrType);
        return found == m_Types.end() ? nullptr : &*found;
    }

    PropertyValue ManagedAuthoredComponent::GetFieldValue(const ManagedField& field) const
    {
        const auto stored = std::ranges::find(m_Fields, field.m_Id, &ManagedAuthoredField::m_Field);
        if (stored != m_Fields.end())
            return stored->m_Value;
        const auto arguments = ReadArguments(m_LegacyArguments);
        const auto legacy = arguments.find(field.m_Id);
        return legacy == arguments.end() ? field.m_Default : ReadManagedFieldValue(field.m_Kind, legacy->second);
    }

    std::string_view ManagedFieldKindName(ManagedFieldKind kind) { return Describe(kind).m_Name; }
    std::string_view ManagedFieldComponentType(ManagedFieldKind kind) { return Describe(kind).m_Component; }
    PropertyValueType ManagedFieldValueType(ManagedFieldKind kind) { return Describe(kind).m_Value; }

    bool IsManagedFieldComponentType(std::string_view name)
    {
        return std::ranges::find(FieldKinds, name, &FieldKindDescription::m_Component) != FieldKinds.end();
    }

    PropertyValue ReadManagedFieldValue(ManagedFieldKind kind, const Value& json)
    {
        const auto input = json.GetType();
        PropertyValue value;
        switch (kind)
        {
        case ManagedFieldKind::Boolean:
            if (input == ValueType::Bool) value = PropertyValue::FromBool(json.GetBool());
            break;
        case ManagedFieldKind::Int32:
        case ManagedFieldKind::Int64:
            if (input == ValueType::Integer) value = PropertyValue::FromInt64(json.GetInteger());
            else if (input == ValueType::UnsignedInteger && json.GetUnsignedInteger() <=
                static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
                value = PropertyValue::FromInt64(static_cast<std::int64_t>(json.GetUnsignedInteger()));
            break;
        case ManagedFieldKind::Float32:
        case ManagedFieldKind::Float64:
            if (input == ValueType::Number) value = PropertyValue::FromDouble(json.GetNumber());
            else if (input == ValueType::Integer)
                value = PropertyValue::FromDouble(static_cast<double>(json.GetInteger()));
            else if (input == ValueType::UnsignedInteger)
                value = PropertyValue::FromDouble(static_cast<double>(json.GetUnsignedInteger()));
            break;
        case ManagedFieldKind::String:
            if (input == ValueType::String) value = PropertyValue::FromString(json.GetString());
            break;
        case ManagedFieldKind::Actor:
            if (json.IsNull() || (input == ValueType::String && json.GetString().empty()))
                value = PropertyValue::FromSceneObjectReference({});
            else if (input == ValueType::String)
            {
                const auto actor = SceneObjectId::Parse(json.GetString());
                if (!actor) throw std::runtime_error(actor.GetError());
                value = PropertyValue::FromSceneObjectReference(actor.GetValue());
            }
            break;
        case ManagedFieldKind::Asset:
            if (json.IsNull())
                value = PropertyValue::FromAssetReference("");
            else if (input == ValueType::String)
            {
                const auto asset = Ant::Asset::AssetReference::Parse(json.GetString());
                if (!asset) throw std::runtime_error(asset.GetError());
                value = PropertyValue::FromAssetReference(asset.GetValue().ToSerializedString());
            }
            break;
        }
        ValidateManagedFieldValue(kind, value);
        return value;
    }

    Value WriteManagedFieldValue(const PropertyValue& value)
    {
        switch (value.GetType())
        {
        case PropertyValueType::Bool: return Value::FromBool(value.AsBool());
        case PropertyValueType::Int64: return Value::FromInt64(value.AsInt64());
        case PropertyValueType::Double: return Value::FromDouble(value.AsDouble());
        case PropertyValueType::String: return Value::FromString(value.AsString());
        case PropertyValueType::SceneObjectReference:
        {
            const auto id = value.AsSceneObjectReference().m_Id;
            return id.IsValid() ? Value::FromString(id.ToString()) : Value::Null();
        }
        case PropertyValueType::AssetReference:
        {
            const auto& path = value.AsAssetReference().m_Path;
            return path.empty() ? Value::Null() : Value::FromString(path);
        }
        default: throw std::runtime_error("unsupported managed field value");
        }
    }

    void ValidateManagedFieldValue(ManagedFieldKind kind, const PropertyValue& value)
    {
        if (value.GetType() != ManagedFieldValueType(kind))
            throw std::runtime_error("expected managed field kind " + std::string(ManagedFieldKindName(kind)));
        if (kind == ManagedFieldKind::Int32 &&
            (value.AsInt64() < std::numeric_limits<std::int32_t>::min() ||
             value.AsInt64() > std::numeric_limits<std::int32_t>::max()))
            throw std::runtime_error("integer must fit System.Int32");
        if ((kind == ManagedFieldKind::Float32 || kind == ManagedFieldKind::Float64) && !std::isfinite(value.AsDouble()))
            throw std::runtime_error("number must be finite");
        if (kind == ManagedFieldKind::Float32 && std::abs(value.AsDouble()) > std::numeric_limits<float>::max())
            throw std::runtime_error("number must fit System.Single");
        if (kind == ManagedFieldKind::Asset)
        {
            const auto asset = Ant::Asset::AssetReference::Parse(value.AsAssetReference().m_Path);
            if (!asset) throw std::runtime_error(asset.GetError());
        }
    }

    ManagedComponentSchema ParseManagedComponentSchema(std::string_view json)
    {
        auto parsed = Ant::Json::Parse(json);
        if (!parsed || Member(parsed.GetValue(), "version", ValueType::Integer).GetInteger() != 1)
            throw std::runtime_error("invalid managed component schema version");
        ManagedComponentSchema schema;
        std::set<std::string> clrNames;
        for (const auto& row : Member(parsed.GetValue(), "types", ValueType::Array).GetArray())
        {
            ManagedType type;
            type.m_Id = Member(row, "id", ValueType::String).GetString();
            type.m_DisplayName = Member(row, "displayName", ValueType::String).GetString();
            type.m_ClrType = Member(row, "clrType", ValueType::String).GetString();
            type.m_bLegacy = Member(row, "legacy", ValueType::Bool).GetBool();
            if ((!type.m_bLegacy && !ValidId(type.m_Id)) || type.m_Id.empty() || type.m_ClrType.empty() ||
                schema.FindType(type.m_Id) || !clrNames.insert(type.m_ClrType).second)
                throw std::runtime_error("invalid or duplicate managed type ID " + type.m_Id);
            for (const auto& entry : Member(row, "fields", ValueType::Array).GetArray())
            {
                ManagedField field;
                field.m_Id = Member(entry, "id", ValueType::String).GetString();
                field.m_DisplayName = Member(entry, "displayName", ValueType::String).GetString();
                field.m_Kind = ParseKind(Member(entry, "kind", ValueType::String).GetString());
                const auto value = entry.GetObject().find("default");
                if (!ValidId(field.m_Id) || type.FindField(field.m_Id) || value == entry.GetObject().end())
                    throw std::runtime_error("invalid or duplicate managed field ID " + type.m_Id + "/" + field.m_Id);
                field.m_Default = ReadManagedFieldValue(field.m_Kind, value->second);
                type.m_Fields.push_back(std::move(field));
            }
            schema.m_Types.push_back(std::move(type));
        }
        return schema;
    }

    ManagedComponentSchema LoadManagedComponentSchema(const std::filesystem::path& path)
    {
        const auto bytes = Ant::Asset::ReadAssetSourceFile(Ant::Core::ToNativeIoPath(path));
        if (!bytes) throw std::runtime_error(bytes.GetError());
        return ParseManagedComponentSchema(bytes.GetValue());
    }

    void AppendManagedComponentRecord(Ant::Serialization::SceneDocument& document,
        Ant::Serialization::SceneActorRecord& actor, SceneObjectId id, std::string type, std::string legacyArguments)
    {
        (void)ReadArguments(legacyArguments);
        AppendRecord(document, actor, id, ManagedComponentTypeName,
            {{"TypeId", PropertyValue::FromString(type)},
             {"LegacyArguments", PropertyValue::FromString(legacyArguments)}});
    }

    void AppendManagedFieldRecord(Ant::Serialization::SceneDocument& document,
        Ant::Serialization::SceneActorRecord& actor, SceneObjectId id, SceneObjectId binding,
        const ManagedField& field, const PropertyValue& value)
    {
        ValidateManagedFieldValue(field.m_Kind, value);
        AppendRecord(document, actor, id, ManagedFieldComponentType(field.m_Kind),
            {{"Binding", PropertyValue::FromSceneObjectReference(binding)},
             {"FieldId", PropertyValue::FromString(field.m_Id)}, {"Value", value}});
    }

    std::vector<ManagedBinding> ReadManagedBindings(
        const Ant::Scene::Actor& actor, const ManagedComponentSchema& schema)
    {
        std::vector<ManagedBinding> result;
        for (const auto& component : ReadActor(actor, true).m_Components)
            if (component.m_bActive)
                result.push_back(ResolveBinding(component, schema));
        return result;
    }

    std::optional<ManagedAuthoredComponent> ReadAuthoredManagedComponent(
        const Ant::Scene::Actor& actor, SceneObjectId id)
    {
        auto bindings = ReadActor(actor, false);
        const auto found = std::ranges::find(bindings.m_Components, id, &ManagedAuthoredComponent::m_Id);
        if (found == bindings.m_Components.end())
            return {};
        return std::move(*found);
    }

    void ValidateManagedScene(const Ant::Serialization::SceneDocument& document, const ManagedComponentSchema& schema)
    {
        for (const auto& actor : document.m_Actors)
        {
            for (const auto& component : ReadActor(actor).m_Components)
                (void)ResolveBinding(component, schema);
        }
    }
}
