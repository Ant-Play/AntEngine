#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif

#include "SceneSerializer.h"

#include "SceneDocument.h"
#include "SceneObjectId.h"
#include "SerializationDiagnostics.h"

#include "AssetReference.h"
#include "Actor.h"
#include "PropertyInfo.h"
#include "SceneReflection.h"
#include "TypeInfo.h"
#include "TypeRegistry.h"
#include "World.h"

#include <algorithm>
#include <charconv>
#include <array>
#include <cctype>
#include <cstdio>
#include <iomanip>
#include <optional>
#include <sstream>
#include <string_view>
#include <unordered_set>

namespace Ant::Serialization
{
    namespace
    {
        struct RedirectRule
        {
            int m_Version = 0;
            std::string_view m_Scope;
            std::string_view m_From;
            std::string_view m_To;
        };

        constexpr std::array<RedirectRule, 1> SceneTypeRedirects{
            RedirectRule{ .m_Version = 0, .m_Scope = "Component", .m_From = "MeshComponent", .m_To = "StaticMeshComponent" },
        };

        constexpr std::array<RedirectRule, 1> ScenePropertyRedirects{
            RedirectRule{ .m_Version = 0, .m_Scope = "StaticMeshComponent", .m_From = "BaseColor", .m_To = "MaterialBaseColor" },
        };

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

        Ant::Reflection::PropertyPath BuildPropertyPath(
            const std::string& componentType,
            const std::string& propertyName)
        {
            Ant::Reflection::PropertyPathParseResult path = Ant::Reflection::PropertyPath::Parse(
                "Actors[1].Components[" + componentType + "]." + propertyName);
            return path.m_Path;
        }

        std::size_t FindColumn(const std::string& rawLine, const std::string& token)
        {
            const std::size_t column = rawLine.find(token);
            return column == std::string::npos ? 1 : column + 1;
        }

        void AddLoadError(
            SerializationDiagnostics& diagnostics,
            const std::string& sourceName,
            std::string message,
            std::size_t line,
            std::size_t column = 1,
            SceneObjectId objectId = {},
            std::string typeName = {},
            Ant::Reflection::PropertyPath propertyPath = {})
        {
            diagnostics.Add(SerializationDiagnostic{
                .m_Severity = SerializationDiagnosticSeverity::Error,
                .m_FilePath = sourceName,
                .m_Line = line,
                .m_Column = column,
                .m_ObjectId = objectId,
                .m_TypeName = std::move(typeName),
                .m_PropertyPath = std::move(propertyPath),
                .m_Message = std::move(message),
            });
        }

        std::optional<int> ParseHeader(
            const std::string& line,
            SerializationDiagnostics& diagnostics,
            const std::string& sourceName)
        {
            std::istringstream header(line);
            std::string kind;
            int version = -1;
            header >> kind >> version;
            if (kind != "AntScene" || version < 0)
            {
                AddLoadError(diagnostics, sourceName, "scene document must start with 'AntScene <version>'", 1);
                return std::nullopt;
            }
            if (version > 1)
            {
                AddLoadError(diagnostics, sourceName, "unsupported scene document version: " + std::to_string(version), 1);
                return std::nullopt;
            }
            return version;
        }

        template <std::size_t Count>
        std::string ResolveRedirect(
            const std::array<RedirectRule, Count>& redirects,
            int version,
            std::string_view scope,
            std::string name)
        {
            std::unordered_set<std::string> visited;
            for (;;)
            {
                bool bChanged = false;
                for (const RedirectRule& redirect : redirects)
                {
                    if (redirect.m_Version == version
                        && redirect.m_Scope == scope
                        && redirect.m_From == name)
                    {
                        if (!visited.insert(name).second)
                        {
                            return name;
                        }
                        name = std::string(redirect.m_To);
                        bChanged = true;
                        break;
                    }
                }

                if (!bChanged)
                {
                    return name;
                }
            }
        }

        std::string ResolveSceneTypeRedirect(int version, std::string typeName)
        {
            return ResolveRedirect(SceneTypeRedirects, version, "Component", std::move(typeName));
        }

        std::string ResolveScenePropertyRedirect(
            int version,
            const std::string& typeName,
            std::string propertyName)
        {
            return ResolveRedirect(ScenePropertyRedirects, version, typeName, std::move(propertyName));
        }

        std::optional<std::uint64_t> ParseUnsigned(std::string_view text)
        {
            std::uint64_t value = 0;
            const char* const begin = text.data();
            const char* const end = text.data() + text.size();
            const std::from_chars_result result = std::from_chars(begin, end, value);
            if (result.ec != std::errc{} || result.ptr != end)
            {
                return std::nullopt;
            }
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

        std::optional<bool> ParseBool(const std::string& text)
        {
            if (text == "true" || text == "1")
            {
                return true;
            }
            if (text == "false" || text == "0")
            {
                return false;
            }
            return std::nullopt;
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
                {
                    std::optional<bool> parsedBool = ParseBool(text);
                    if (!parsedBool.has_value())
                    {
                        return false;
                    }
                    value = Ant::Reflection::PropertyValue::FromBool(*parsedBool);
                    return true;
                }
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
                {
                    Ant::Result<Ant::Asset::AssetReference, std::string> reference =
                        Ant::Asset::AssetReference::Parse(text);
                    if (!reference.HasValue())
                    {
                        return false;
                    }
                    value = Ant::Reflection::PropertyValue::FromAssetReference(reference.GetValue().ToSerializedString());
                    return true;
                }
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
                        const std::string typeName = Ant::Scene::GetComponentReflectionTypeName(component);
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
        return LoadWorld(text, world, registry, {});
    }

    SceneLoadResult SceneSerializer::LoadWorld(
        const std::string& text,
        Ant::Scene::World& world,
        const Ant::Reflection::TypeRegistry& registry,
        const std::string& sourceName)
    {
        SceneLoadResult result;
        std::istringstream input(text);
        std::string rawLine;
        std::size_t lineNumber = 0;
        int documentVersion = 1;
        Ant::Scene::Actor* currentActor = nullptr;
        Ant::Scene::ActorComponent* currentComponent = nullptr;
        SceneActorRecord* currentActorRecord = nullptr;
        SceneComponentRecord* currentComponentRecord = nullptr;
        std::string currentComponentType;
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
                if (std::optional<int> parsedVersion = ParseHeader(line, result.m_Diagnostics, sourceName))
                {
                    documentVersion = *parsedVersion;
                    result.m_Document.m_Version = documentVersion;
                }
                else
                {
                    return result;
                }
                continue;
            }

            if (StartsWith(line, "Actor "))
            {
                currentActor = nullptr;
                currentComponent = nullptr;
                currentActorRecord = nullptr;
                currentComponentRecord = nullptr;
                currentComponentType.clear();

                const std::size_t idStart = 6;
                const std::size_t idEnd = line.find(' ', idStart);
                const std::optional<std::uint64_t> parsedActorId =
                    ParseUnsigned(std::string_view(line).substr(idStart, idEnd - idStart));
                const SceneObjectId actorId(parsedActorId.value_or(0));
                if (!parsedActorId.has_value() || !actorId.IsValid() || seenIds.contains(actorId))
                {
                    AddLoadError(
                        result.m_Diagnostics,
                        sourceName,
                        "duplicate or invalid actor id",
                        lineNumber,
                        1,
                        actorId);
                    continue;
                }
                seenIds.insert(actorId);

                const std::string typeName = ExtractTokenValue(line, "type=");
                if (typeName != "Actor")
                {
                    AddLoadError(
                        result.m_Diagnostics,
                        sourceName,
                        "unknown actor type: " + typeName,
                        lineNumber,
                        FindColumn(rawLine, "type="),
                        actorId,
                        typeName);
                    continue;
                }

                const std::string label = Unquote(ExtractTokenValue(line, "label="));
                const Ant::Scene::ActorHandle handle = world.SpawnActor(label.empty() ? "Actor" : label);
                currentActor = world.ResolveActor(handle);
                if (currentActor != nullptr)
                {
                    currentActor->SetDebugLabel(label);
                    result.m_Remap.AddActor(actorId, handle);
                    result.m_Document.m_Actors.push_back(SceneActorRecord{
                        .m_Id = actorId,
                        .m_TypeName = typeName,
                        .m_Label = label,
                    });
                    currentActorRecord = &result.m_Document.m_Actors.back();
                }
                continue;
            }

            if (StartsWith(line, "Component "))
            {
                currentComponent = nullptr;
                currentComponentRecord = nullptr;

                if (currentActor == nullptr)
                {
                    AddLoadError(result.m_Diagnostics, sourceName, "component record appears before actor", lineNumber);
                    continue;
                }

                const std::size_t idStart = 10;
                const std::size_t idEnd = line.find(' ', idStart);
                const std::optional<std::uint64_t> parsedComponentId =
                    ParseUnsigned(std::string_view(line).substr(idStart, idEnd - idStart));
                currentComponentId = SceneObjectId(parsedComponentId.value_or(0));
                if (!parsedComponentId.has_value() || !currentComponentId.IsValid() || seenIds.contains(currentComponentId))
                {
                    AddLoadError(
                        result.m_Diagnostics,
                        sourceName,
                        "duplicate or invalid component id",
                        lineNumber,
                        1,
                        currentComponentId);
                    continue;
                }
                seenIds.insert(currentComponentId);

                const std::string sourceComponentType = ExtractTokenValue(line, "type=");
                currentComponentType = ResolveSceneTypeRedirect(
                    documentVersion,
                    sourceComponentType);
                Ant::UniquePtr<Ant::Scene::ActorComponent> component =
                    Ant::Scene::CreateComponentByTypeName(registry, currentComponentType);
                if (!component)
                {
                    AddLoadError(
                        result.m_Diagnostics,
                        sourceName,
                        "unknown component type: " + currentComponentType,
                        lineNumber,
                        FindColumn(rawLine, "type="),
                        currentComponentId,
                        currentComponentType);
                    currentComponent = nullptr;
                    continue;
                }

                currentComponent = currentActor->AddComponent(std::move(component));
                currentActorRecord->m_Components.push_back(SceneComponentRecord{
                    .m_Id = currentComponentId,
                    .m_TypeName = sourceComponentType,
                });
                currentComponentRecord = &currentActorRecord->m_Components.back();
                if (auto* sceneComponent = Ant::Scene::TryGetSceneComponent(*currentComponent);
                    sceneComponent != nullptr && currentActor->GetRootComponent() == nullptr)
                {
                    currentActor->SetRootComponent(sceneComponent);
                }
                continue;
            }

            const std::size_t equals = line.find('=');
            if (equals == std::string::npos || currentComponent == nullptr)
            {
                AddLoadError(
                    result.m_Diagnostics,
                    sourceName,
                    "malformed property record",
                    lineNumber,
                    1,
                    currentComponentId,
                    currentComponentType);
                continue;
            }

            const std::string rawPropertyName = Trim(std::string_view(line).substr(0, equals));
            const std::string propertyName = ResolveScenePropertyRedirect(
                documentVersion,
                currentComponentType,
                rawPropertyName);
            const std::string propertyText = Trim(std::string_view(line).substr(equals + 1));
            const Ant::Reflection::TypeInfo* componentType = registry.FindType(currentComponentType);
            const Ant::Reflection::PropertyInfo* property =
                componentType != nullptr ? componentType->FindPropertyRecursive(registry, propertyName) : nullptr;
            if (property == nullptr)
            {
                AddLoadError(
                    result.m_Diagnostics,
                    sourceName,
                    "unknown property: " + rawPropertyName,
                    lineNumber,
                    FindColumn(rawLine, rawPropertyName),
                    currentComponentId,
                    currentComponentType,
                    BuildPropertyPath(currentComponentType, rawPropertyName));
                continue;
            }

            Ant::Reflection::PropertyValue parsedValue;
            if (!ParseValue(propertyText, property->GetValueType(), parsedValue))
            {
                AddLoadError(
                    result.m_Diagnostics,
                    sourceName,
                    "invalid value for property: " + propertyName,
                    lineNumber,
                    FindColumn(rawLine, rawPropertyName),
                    currentComponentId,
                    currentComponentType,
                    BuildPropertyPath(currentComponentType, propertyName));
                continue;
            }

            Ant::Reflection::PropertyAccessResult setResult = property->SetValue(currentComponent, parsedValue);
            if (!setResult.m_bSuccess)
            {
                AddLoadError(
                    result.m_Diagnostics,
                    sourceName,
                    setResult.m_Message,
                    lineNumber,
                    FindColumn(rawLine, rawPropertyName),
                    currentComponentId,
                    currentComponentType,
                    BuildPropertyPath(currentComponentType, propertyName));
                continue;
            }

            currentComponentRecord->m_Properties.push_back(ScenePropertyRecord{
                .m_Name = rawPropertyName,
                .m_Value = std::move(parsedValue),
            });
        }

        return result;
    }
}
