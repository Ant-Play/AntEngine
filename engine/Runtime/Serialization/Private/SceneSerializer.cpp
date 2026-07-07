#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif

#include "SceneSerializer.h"

#include "SceneDocument.h"
#include "SceneObjectId.h"
#include "SerializationDiagnostics.h"

#include "Actor.h"
#include "CameraComponent.h"
#include "DirectionalLightComponent.h"
#include "PropertyInfo.h"
#include "SceneReflection.h"
#include "SceneComponent.h"
#include "StaticMeshComponent.h"
#include "TypeInfo.h"
#include "TypeRegistry.h"
#include "World.h"

#include <algorithm>
#include <charconv>
#include <cctype>
#include <cstdio>
#include <iomanip>
#include <sstream>
#include <string_view>
#include <unordered_set>

namespace Ant::Serialization
{
    namespace
    {
        std::string Trim(std::string_view text)
        {
            while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())) != 0)
            {
                text.remove_prefix(1);
            }
            while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())) != 0)
            {
                text.remove_suffix(1);
            }
            return std::string(text);
        }

        bool StartsWith(std::string_view text, std::string_view prefix)
        {
            return text.substr(0, prefix.size()) == prefix;
        }

        std::string EscapeString(std::string_view text)
        {
            std::string escaped;
            escaped.reserve(text.size());
            for (const char character : text)
            {
                if (character == '"' || character == '\\')
                {
                    escaped.push_back('\\');
                }
                escaped.push_back(character);
            }
            return escaped;
        }

        std::string Unquote(std::string_view text)
        {
            std::string trimmed = Trim(text);
            if (trimmed.size() < 2 || trimmed.front() != '"' || trimmed.back() != '"')
            {
                return trimmed;
            }

            std::string output;
            for (std::size_t index = 1; index + 1 < trimmed.size(); ++index)
            {
                if (trimmed[index] == '\\' && index + 1 < trimmed.size() - 1)
                {
                    ++index;
                }
                output.push_back(trimmed[index]);
            }
            return output;
        }

        std::string FormatNumber(double value)
        {
            std::ostringstream output;
            output << std::setprecision(9) << value;
            return output.str();
        }

        std::string FormatVector3(const Ant::Math::Vector3& value)
        {
            return "(" + FormatNumber(value.X()) + ", " + FormatNumber(value.Y()) + ", " + FormatNumber(value.Z()) + ")";
        }

        std::string FormatPropertyValue(const Ant::Reflection::PropertyValue& value)
        {
            switch (value.GetType())
            {
            case Ant::Reflection::PropertyValueType::Bool:
                return value.AsBool() ? "true" : "false";
            case Ant::Reflection::PropertyValueType::Int64:
                return std::to_string(value.AsInt64());
            case Ant::Reflection::PropertyValueType::UInt64:
                return std::to_string(value.AsUInt64());
            case Ant::Reflection::PropertyValueType::Float:
                return FormatNumber(value.AsFloat());
            case Ant::Reflection::PropertyValueType::Double:
                return FormatNumber(value.AsDouble());
            case Ant::Reflection::PropertyValueType::String:
                return "\"" + EscapeString(value.AsString()) + "\"";
            case Ant::Reflection::PropertyValueType::Vector3:
                return "Vector3" + FormatVector3(value.AsVector3());
            case Ant::Reflection::PropertyValueType::Transform:
            {
                const Ant::Math::Transform& transform = value.AsTransform();
                const Ant::Math::Quaternion& rotation = transform.GetRotation();
                return "Transform(Location=" + FormatVector3(transform.GetLocation())
                    + ", Rotation=(" + FormatNumber(rotation.X()) + ", " + FormatNumber(rotation.Y()) + ", "
                    + FormatNumber(rotation.Z()) + ", " + FormatNumber(rotation.W()) + "), Scale="
                    + FormatVector3(transform.GetScale3D()) + ")";
            }
            case Ant::Reflection::PropertyValueType::LinearColor:
            {
                const Ant::Math::LinearColor& color = value.AsLinearColor();
                return "Color(" + FormatNumber(color.R()) + ", " + FormatNumber(color.G()) + ", "
                    + FormatNumber(color.B()) + ", " + FormatNumber(color.A()) + ")";
            }
            case Ant::Reflection::PropertyValueType::AssetReference:
                return value.AsAssetReference().m_Path;
            default:
                return {};
            }
        }

        std::string ComponentTypeName(const Ant::Scene::ActorComponent& component)
        {
            if (dynamic_cast<const Ant::Scene::CameraComponent*>(&component) != nullptr)
            {
                return "CameraComponent";
            }
            if (dynamic_cast<const Ant::Scene::DirectionalLightComponent*>(&component) != nullptr)
            {
                return "DirectionalLightComponent";
            }
            if (dynamic_cast<const Ant::Scene::StaticMeshComponent*>(&component) != nullptr)
            {
                return "StaticMeshComponent";
            }
            if (dynamic_cast<const Ant::Scene::SceneComponent*>(&component) != nullptr)
            {
                return "SceneComponent";
            }
            return "ActorComponent";
        }

        void GatherSerializableProperties(
            const Ant::Reflection::TypeInfo& type,
            const Ant::Reflection::TypeRegistry& registry,
            std::vector<const Ant::Reflection::PropertyInfo*>& properties)
        {
            if (type.GetBaseType().has_value())
            {
                if (const Ant::Reflection::TypeInfo* baseType = registry.FindType(*type.GetBaseType()))
                {
                    GatherSerializableProperties(*baseType, registry, properties);
                }
            }

            for (const Ant::Reflection::PropertyInfo& property : type.GetProperties())
            {
                if (property.HasFlag(Ant::Reflection::PropertyFlags::Serializable)
                    && !property.HasFlag(Ant::Reflection::PropertyFlags::ReadOnly))
                {
                    properties.push_back(&property);
                }
            }
        }

        bool ParseHeader(const std::string& line, SerializationDiagnostics& diagnostics)
        {
            if (line != "AntScene 1")
            {
                diagnostics.AddError("scene document must start with 'AntScene 1'", 1);
                return false;
            }
            return true;
        }

        std::uint64_t ParseUnsigned(std::string_view text)
        {
            std::uint64_t value = 0;
            std::from_chars(text.data(), text.data() + text.size(), value);
            return value;
        }

        std::string ExtractTokenValue(const std::string& line, std::string_view token)
        {
            const std::size_t start = line.find(token);
            if (start == std::string::npos)
            {
                return {};
            }
            const std::size_t valueStart = start + token.size();
            if (valueStart < line.size() && line[valueStart] == '"')
            {
                const std::size_t valueEnd = line.find('"', valueStart + 1);
                if (valueEnd == std::string::npos)
                {
                    return {};
                }
                return line.substr(valueStart, valueEnd - valueStart + 1);
            }
            const std::size_t valueEnd = line.find(' ', valueStart);
            return line.substr(valueStart, valueEnd == std::string::npos ? std::string::npos : valueEnd - valueStart);
        }

        bool ParseBool(const std::string& text)
        {
            return text == "true" || text == "1";
        }

        bool ParseColor(const std::string& text, Ant::Math::LinearColor& color)
        {
            float r = 0.0f;
            float g = 0.0f;
            float b = 0.0f;
            float a = 1.0f;
            if (std::sscanf(text.c_str(), "Color(%f, %f, %f, %f)", &r, &g, &b, &a) != 4)
            {
                return false;
            }
            color = Ant::Math::LinearColor(r, g, b, a);
            return true;
        }

        bool ParseTransform(const std::string& text, Ant::Math::Transform& transform)
        {
            double lx = 0.0;
            double ly = 0.0;
            double lz = 0.0;
            double rx = 0.0;
            double ry = 0.0;
            double rz = 0.0;
            double rw = 1.0;
            double sx = 1.0;
            double sy = 1.0;
            double sz = 1.0;
            if (std::sscanf(
                    text.c_str(),
                    "Transform(Location=(%lf, %lf, %lf), Rotation=(%lf, %lf, %lf, %lf), Scale=(%lf, %lf, %lf))",
                    &lx,
                    &ly,
                    &lz,
                    &rx,
                    &ry,
                    &rz,
                    &rw,
                    &sx,
                    &sy,
                    &sz) != 10)
            {
                return false;
            }

            transform = Ant::Math::Transform(
                Ant::Math::Vector3(lx, ly, lz),
                Ant::Math::Quaternion(rx, ry, rz, rw),
                Ant::Math::Vector3(sx, sy, sz));
            return true;
        }

        bool ParseValue(
            const std::string& text,
            Ant::Reflection::PropertyValueType type,
            Ant::Reflection::PropertyValue& value)
        {
            try
            {
                switch (type)
                {
                case Ant::Reflection::PropertyValueType::Bool:
                    value = Ant::Reflection::PropertyValue::FromBool(ParseBool(text));
                    return true;
                case Ant::Reflection::PropertyValueType::Float:
                    value = Ant::Reflection::PropertyValue::FromFloat(std::stof(text));
                    return true;
                case Ant::Reflection::PropertyValueType::Double:
                    value = Ant::Reflection::PropertyValue::FromDouble(std::stod(text));
                    return true;
                case Ant::Reflection::PropertyValueType::String:
                    value = Ant::Reflection::PropertyValue::FromString(Unquote(text));
                    return true;
                case Ant::Reflection::PropertyValueType::LinearColor:
                {
                    Ant::Math::LinearColor color;
                    if (!ParseColor(text, color))
                    {
                        return false;
                    }
                    value = Ant::Reflection::PropertyValue::FromLinearColor(color);
                    return true;
                }
                case Ant::Reflection::PropertyValueType::Transform:
                {
                    Ant::Math::Transform transform;
                    if (!ParseTransform(text, transform))
                    {
                        return false;
                    }
                    value = Ant::Reflection::PropertyValue::FromTransform(transform);
                    return true;
                }
                case Ant::Reflection::PropertyValueType::AssetReference:
                    if (!StartsWith(text, "asset://"))
                    {
                        return false;
                    }
                    value = Ant::Reflection::PropertyValue::FromAssetReference(text);
                    return true;
                default:
                    return false;
                }
            }
            catch (...)
            {
                return false;
            }
        }
    }

    SceneObjectId SceneObjectIdAllocator::Allocate() noexcept
    {
        return SceneObjectId(m_NextId++);
    }

    void SceneObjectRemap::AddActor(SceneObjectId id, Ant::Scene::ActorHandle handle)
    {
        m_Actors[id] = handle;
    }

    Ant::Scene::ActorHandle SceneObjectRemap::ResolveActor(SceneObjectId id) const noexcept
    {
        const auto actorIt = m_Actors.find(id);
        if (actorIt == m_Actors.end())
        {
            return {};
        }
        return actorIt->second;
    }

    void SerializationDiagnostics::Add(SerializationDiagnostic diagnostic)
    {
        m_Records.emplace_back(std::move(diagnostic));
    }

    void SerializationDiagnostics::AddError(std::string message, std::size_t line, SceneObjectId objectId)
    {
        Add(SerializationDiagnostic{
            .m_Severity = SerializationDiagnosticSeverity::Error,
            .m_Line = line,
            .m_ObjectId = objectId,
            .m_Message = std::move(message),
        });
    }

    bool SerializationDiagnostics::HasErrors() const noexcept
    {
        return std::any_of(
            m_Records.begin(),
            m_Records.end(),
            [](const SerializationDiagnostic& diagnostic)
            {
                return diagnostic.m_Severity == SerializationDiagnosticSeverity::Error;
            });
    }

    const std::vector<SerializationDiagnostic>& SerializationDiagnostics::GetRecords() const noexcept
    {
        return m_Records;
    }

    SceneSaveResult SceneSerializer::SaveWorld(
        const Ant::Scene::World& world,
        const Ant::Reflection::TypeRegistry& registry)
    {
        SceneSaveResult result;
        std::ostringstream output;
        output << "AntScene 1\n";

        SceneObjectIdAllocator idAllocator;
        world.ForEachActor(
            [&](const Ant::Scene::Actor& actor)
            {
                const SceneObjectId actorId = idAllocator.Allocate();
                output << "Actor " << actorId.GetValue() << " type=Actor label=\""
                       << EscapeString(actor.GetDebugLabel()) << "\"\n";

                actor.ForEachComponent(
                    [&](const Ant::Scene::ActorComponent& component)
                    {
                        const std::string typeName = ComponentTypeName(component);
                        const Ant::Reflection::TypeInfo* type = registry.FindType(typeName);
                        if (type == nullptr)
                        {
                            result.m_Diagnostics.AddError("unregistered component type: " + typeName, 0, actorId);
                            return;
                        }

                        const SceneObjectId componentId = idAllocator.Allocate();
                        output << "  Component " << componentId.GetValue() << " type=" << typeName << "\n";

                        std::vector<const Ant::Reflection::PropertyInfo*> properties;
                        GatherSerializableProperties(*type, registry, properties);
                        for (const Ant::Reflection::PropertyInfo* property : properties)
                        {
                            Ant::Reflection::PropertyAccessResult propertyValue = property->GetValue(&component);
                            if (!propertyValue.m_bSuccess)
                            {
                                result.m_Diagnostics.AddError(propertyValue.m_Message, 0, componentId);
                                continue;
                            }
                            output << "    " << property->GetName() << " = "
                                   << FormatPropertyValue(propertyValue.m_Value) << "\n";
                        }
                    });
            });

        result.m_Text = output.str();
        return result;
    }

    SceneLoadResult SceneSerializer::LoadWorld(
        const std::string& text,
        Ant::Scene::World& world,
        const Ant::Reflection::TypeRegistry& registry)
    {
        SceneLoadResult result;
        std::istringstream input(text);
        std::string rawLine;
        std::size_t lineNumber = 0;
        Ant::Scene::Actor* currentActor = nullptr;
        Ant::Scene::ActorComponent* currentComponent = nullptr;
        std::string currentComponentTypeName;
        SceneObjectId currentComponentId;
        std::unordered_set<SceneObjectId, SceneObjectIdHash> seenIds;

        while (std::getline(input, rawLine))
        {
            ++lineNumber;
            const std::string line = Trim(rawLine);
            if (line.empty())
            {
                continue;
            }

            if (lineNumber == 1)
            {
                ParseHeader(line, result.m_Diagnostics);
                continue;
            }

            if (StartsWith(line, "Actor "))
            {
                const std::size_t idStart = 6;
                const std::size_t idEnd = line.find(' ', idStart);
                const SceneObjectId actorId(ParseUnsigned(std::string_view(line).substr(idStart, idEnd - idStart)));
                if (!actorId.IsValid() || seenIds.contains(actorId))
                {
                    result.m_Diagnostics.AddError("duplicate or invalid actor id", lineNumber, actorId);
                    continue;
                }
                seenIds.insert(actorId);

                const std::string typeName = ExtractTokenValue(line, "type=");
                if (typeName != "Actor")
                {
                    result.m_Diagnostics.AddError("unknown actor type: " + typeName, lineNumber, actorId);
                    continue;
                }

                const std::string label = Unquote(ExtractTokenValue(line, "label="));
                const Ant::Scene::ActorHandle handle = world.SpawnActor(label.empty() ? "Actor" : label);
                currentActor = world.ResolveActor(handle);
                currentComponent = nullptr;
                currentComponentTypeName.clear();
                if (currentActor != nullptr)
                {
                    currentActor->SetDebugLabel(label);
                    result.m_Remap.AddActor(actorId, handle);
                }
                continue;
            }

            if (StartsWith(line, "Component "))
            {
                if (currentActor == nullptr)
                {
                    result.m_Diagnostics.AddError("component record appears before actor", lineNumber);
                    continue;
                }

                const std::size_t idStart = 10;
                const std::size_t idEnd = line.find(' ', idStart);
                currentComponentId = SceneObjectId(ParseUnsigned(std::string_view(line).substr(idStart, idEnd - idStart)));
                if (!currentComponentId.IsValid() || seenIds.contains(currentComponentId))
                {
                    result.m_Diagnostics.AddError("duplicate or invalid component id", lineNumber, currentComponentId);
                    continue;
                }
                seenIds.insert(currentComponentId);

                currentComponentTypeName = ExtractTokenValue(line, "type=");
                std::unique_ptr<Ant::Scene::ActorComponent> component =
                    Ant::Scene::CreateComponentByTypeName(registry, currentComponentTypeName);
                if (!component)
                {
                    result.m_Diagnostics.Add(SerializationDiagnostic{
                        .m_Severity = SerializationDiagnosticSeverity::Error,
                        .m_Line = lineNumber,
                        .m_ObjectId = currentComponentId,
                        .m_TypeName = currentComponentTypeName,
                        .m_Message = "unknown component type: " + currentComponentTypeName,
                    });
                    currentComponent = nullptr;
                    continue;
                }

                currentComponent = currentActor->AddComponent(std::move(component));
                if (auto* sceneComponent = dynamic_cast<Ant::Scene::SceneComponent*>(currentComponent);
                    sceneComponent != nullptr && currentActor->GetRootComponent() == nullptr)
                {
                    currentActor->SetRootComponent(sceneComponent);
                }
                continue;
            }

            const std::size_t equals = line.find('=');
            if (equals == std::string::npos || currentComponent == nullptr)
            {
                result.m_Diagnostics.AddError("malformed property record", lineNumber, currentComponentId);
                continue;
            }

            const std::string propertyName = Trim(std::string_view(line).substr(0, equals));
            const std::string propertyText = Trim(std::string_view(line).substr(equals + 1));
            const Ant::Reflection::TypeInfo* componentType = registry.FindType(currentComponentTypeName);
            const Ant::Reflection::PropertyInfo* property =
                componentType != nullptr ? componentType->FindPropertyRecursive(registry, propertyName) : nullptr;
            if (property == nullptr)
            {
                Ant::Reflection::PropertyPathParseResult path = Ant::Reflection::PropertyPath::Parse(
                    "Actors[1].Components[" + currentComponentTypeName + "]." + propertyName);
                result.m_Diagnostics.Add(SerializationDiagnostic{
                    .m_Severity = SerializationDiagnosticSeverity::Error,
                    .m_Line = lineNumber,
                    .m_ObjectId = currentComponentId,
                    .m_TypeName = currentComponentTypeName,
                    .m_PropertyPath = path.m_Path,
                    .m_Message = "unknown property: " + propertyName,
                });
                continue;
            }

            Ant::Reflection::PropertyValue parsedValue;
            if (!ParseValue(propertyText, property->GetValueType(), parsedValue))
            {
                result.m_Diagnostics.Add(SerializationDiagnostic{
                    .m_Severity = SerializationDiagnosticSeverity::Error,
                    .m_Line = lineNumber,
                    .m_ObjectId = currentComponentId,
                    .m_TypeName = currentComponentTypeName,
                    .m_Message = "invalid value for property: " + propertyName,
                });
                continue;
            }

            Ant::Reflection::PropertyAccessResult setResult = property->SetValue(currentComponent, parsedValue);
            if (!setResult.m_bSuccess)
            {
                result.m_Diagnostics.Add(SerializationDiagnostic{
                    .m_Severity = SerializationDiagnosticSeverity::Error,
                    .m_Line = lineNumber,
                    .m_ObjectId = currentComponentId,
                    .m_TypeName = currentComponentTypeName,
                    .m_Message = setResult.m_Message,
                });
            }
        }

        return result;
    }
}
