#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif

#include "SceneSerializer.h"

#include "SceneDocument.h"
#include "LegacySceneDocument.h"
#include "LegacySceneObjectId.h"
#include "SerializationDiagnostics.h"

#include "AssetReference.h"
#include "Actor.h"
#include "PropertyInfo.h"
#include "SceneReflection.h"
#include "TypeInfo.h"
#include "TypeRegistry.h"
#include "World.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <exception>
#include <iomanip>
#include <limits>
#include <new>
#include <optional>
#include <sstream>
#include <string_view>
#include <unordered_set>
#include <utility>

namespace Ant::Serialization
{
    namespace
    {
        thread_local bool g_bFailNextWarningAddForTesting = false;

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

        class LineCursor final
        {
        public:
            explicit LineCursor(std::string_view text) noexcept
                : m_Text(text)
            {
            }

            bool Consume(std::string_view token) noexcept
            {
                SkipWhitespace();
                if (m_Text.substr(m_Position, token.size()) != token)
                {
                    return false;
                }
                m_Position += token.size();
                return true;
            }

            std::optional<std::string> ParseBareToken()
            {
                SkipWhitespace();
                const std::size_t start = m_Position;
                while (m_Position < m_Text.size()
                    && std::isspace(static_cast<unsigned char>(m_Text[m_Position])) == 0)
                {
                    ++m_Position;
                }
                if (start == m_Position)
                {
                    return std::nullopt;
                }
                return std::string(m_Text.substr(start, m_Position - start));
            }

            std::optional<std::string> ParseQuotedString()
            {
                SkipWhitespace();
                if (m_Position >= m_Text.size() || m_Text[m_Position] != '"')
                {
                    return std::nullopt;
                }
                ++m_Position;

                std::string value;
                while (m_Position < m_Text.size())
                {
                    const char character = m_Text[m_Position++];
                    if (character == '"')
                    {
                        return value;
                    }
                    if (character == '\\')
                    {
                        if (m_Position >= m_Text.size())
                        {
                            return std::nullopt;
                        }
                        const char escaped = m_Text[m_Position++];
                        if (escaped != '"' && escaped != '\\')
                        {
                            return std::nullopt;
                        }
                        value.push_back(escaped);
                        continue;
                    }
                    value.push_back(character);
                }
                return std::nullopt;
            }

            bool AtEnd() noexcept
            {
                SkipWhitespace();
                return m_Position == m_Text.size();
            }

        private:
            void SkipWhitespace() noexcept
            {
                while (m_Position < m_Text.size()
                    && std::isspace(static_cast<unsigned char>(m_Text[m_Position])) != 0)
                {
                    ++m_Position;
                }
            }

            std::string_view m_Text;
            std::size_t m_Position = 0;
        };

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
                        && !property.HasFlag(Ant::Reflection::PropertyFlags::DefaultIfMissing)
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
            LegacySceneObjectId objectId = {},
            std::string typeName = {},
            Ant::Reflection::PropertyPath propertyPath = {},
            SerializationDiagnosticCode code = SerializationDiagnosticCode::Unspecified)
        {
            diagnostics.Add(SerializationDiagnostic{
                .m_Severity = SerializationDiagnosticSeverity::Error,
                .m_Code = code,
                .m_FilePath = sourceName,
                .m_Line = line,
                .m_Column = column,
                .m_ObjectId = objectId,
                .m_TypeName = std::move(typeName),
                .m_PropertyPath = std::move(propertyPath),
                .m_Message = std::move(message),
            });
        }

        const char* GetLifecycleStageName(Ant::Scene::SceneLifecycleStage stage) noexcept
        {
            switch (stage)
            {
            case Ant::Scene::SceneLifecycleStage::ActorBeginPlay:
                return "ActorBeginPlay";
            case Ant::Scene::SceneLifecycleStage::ActorEndPlay:
                return "ActorEndPlay";
            case Ant::Scene::SceneLifecycleStage::ComponentRegister:
                return "ComponentRegister";
            case Ant::Scene::SceneLifecycleStage::ComponentUnregister:
                return "ComponentUnregister";
            case Ant::Scene::SceneLifecycleStage::ComponentBeginPlay:
                return "ComponentBeginPlay";
            case Ant::Scene::SceneLifecycleStage::ComponentEndPlay:
                return "ComponentEndPlay";
            }
            return "Unknown";
        }

        std::string BuildLifecycleWarningMessage(
            const Ant::Scene::SceneLifecycleWarning& warning)
        {
            std::string message = "scene lifecycle callback failed at ";
            message += GetLifecycleStageName(warning.m_Stage);
            message += " (actor=";
            message += std::to_string(warning.m_ActorHandle.m_Index);
            message += ":";
            message += std::to_string(warning.m_ActorHandle.m_Generation);
            if (warning.m_ComponentHandle.IsValid())
            {
                message += ", component=";
                message += std::to_string(warning.m_ComponentHandle.m_Index);
                message += ":";
                message += std::to_string(warning.m_ComponentHandle.m_Generation);
            }
            message += ")";
            return message;
        }

        void AddLifecycleWarningNoThrow(
            SerializationDiagnostics& diagnostics,
            const Ant::Scene::SceneLifecycleWarning& warning) noexcept
        {
            try
            {
                diagnostics.AddWarning(BuildLifecycleWarningMessage(warning));
            }
            catch (...)
            {
                diagnostics.AddDroppedDiagnostics();
            }
        }

        std::optional<int> ParseHeader(
            const std::string& line,
            SerializationDiagnostics& diagnostics,
            const std::string& sourceName,
            std::size_t lineNumber)
        {
            std::istringstream header(line);
            std::string kind;
            int version = -1;
            header >> kind >> version;
            header >> std::ws;
            if (kind != "AntScene" || version < 0 || !header.eof())
            {
                AddLoadError(
                    diagnostics,
                    sourceName,
                    "scene document must start with exactly 'AntScene <version>'",
                    lineNumber);
                return std::nullopt;
            }
            if (version > 1)
            {
                AddLoadError(
                    diagnostics,
                    sourceName,
                    "unsupported scene document version: " + std::to_string(version),
                    lineNumber);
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

        bool ParseActorRecordHeader(
            std::string_view line,
            LegacySceneObjectId& actorId,
            std::string& typeName,
            std::string& label)
        {
            if (line.size() <= 5
                || std::isspace(static_cast<unsigned char>(line[5])) == 0)
            {
                return false;
            }

            LineCursor cursor(line);
            if (!cursor.Consume("Actor"))
            {
                return false;
            }
            const std::optional<std::string> idToken = cursor.ParseBareToken();
            if (!idToken.has_value())
            {
                return false;
            }
            const std::optional<std::uint64_t> parsedId = ParseUnsigned(*idToken);
            if (!parsedId.has_value())
            {
                return false;
            }
            actorId = LegacySceneObjectId(*parsedId);

            if (!cursor.Consume("type="))
            {
                return false;
            }
            const std::optional<std::string> parsedType = cursor.ParseBareToken();
            if (!parsedType.has_value())
            {
                return false;
            }
            typeName = *parsedType;

            if (!cursor.Consume("label="))
            {
                return false;
            }
            const std::optional<std::string> parsedLabel = cursor.ParseQuotedString();
            if (!parsedLabel.has_value() || !cursor.AtEnd())
            {
                return false;
            }
            label = *parsedLabel;
            return true;
        }

        bool ParseComponentRecordHeader(
            std::string_view line,
            LegacySceneObjectId& componentId,
            std::string& typeName)
        {
            if (line.size() <= 9
                || std::isspace(static_cast<unsigned char>(line[9])) == 0)
            {
                return false;
            }

            LineCursor cursor(line);
            if (!cursor.Consume("Component"))
            {
                return false;
            }
            const std::optional<std::string> idToken = cursor.ParseBareToken();
            if (!idToken.has_value())
            {
                return false;
            }
            const std::optional<std::uint64_t> parsedId = ParseUnsigned(*idToken);
            if (!parsedId.has_value())
            {
                return false;
            }
            componentId = LegacySceneObjectId(*parsedId);

            if (!cursor.Consume("type="))
            {
                return false;
            }
            const std::optional<std::string> parsedType = cursor.ParseBareToken();
            if (!parsedType.has_value() || !cursor.AtEnd())
            {
                return false;
            }
            typeName = *parsedType;
            return true;
        }

        template <typename TValue>
        bool ParseFiniteNumber(std::string_view text, TValue& value)
        {
            const std::string trimmed = Trim(text);
            const char* const begin = trimmed.data();
            const char* const end = begin + trimmed.size();
            const std::from_chars_result parsed =
                std::from_chars(begin, end, value, std::chars_format::general);
            return parsed.ec == std::errc{}
                && parsed.ptr == end
                && std::isfinite(static_cast<double>(value));
        }

        template <typename TValue>
        bool ParseInteger(std::string_view text, TValue& value)
        {
            const std::string trimmed = Trim(text);
            const char* const begin = trimmed.data();
            const char* const end = begin + trimmed.size();
            const std::from_chars_result parsed = std::from_chars(begin, end, value);
            return parsed.ec == std::errc{} && parsed.ptr == end;
        }

        std::optional<std::string> ParseQuotedValue(std::string_view text)
        {
            LineCursor cursor(text);
            std::optional<std::string> value = cursor.ParseQuotedString();
            if (!value.has_value() || !cursor.AtEnd())
            {
                return std::nullopt;
            }
            return value;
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
            int consumed = 0;
            if (std::sscanf(
                    text.c_str(),
                    "Color(%f, %f, %f, %f)%n",
                    &r,
                    &g,
                    &b,
                    &a,
                    &consumed) != 4
                || !Trim(std::string_view(text).substr(static_cast<std::size_t>(consumed))).empty()
                || !std::isfinite(r)
                || !std::isfinite(g)
                || !std::isfinite(b)
                || !std::isfinite(a))
            {
                return false;
            }
            color = Ant::Math::LinearColor(r, g, b, a);
            return true;
        }

        bool ParseVector3(const std::string& text, Ant::Math::Vector3& vector)
        {
            double x = 0.0;
            double y = 0.0;
            double z = 0.0;
            int consumed = 0;
            if (std::sscanf(
                    text.c_str(),
                    "Vector3(%lf, %lf, %lf)%n",
                    &x,
                    &y,
                    &z,
                    &consumed) != 3
                || !Trim(std::string_view(text).substr(static_cast<std::size_t>(consumed))).empty()
                || !std::isfinite(x)
                || !std::isfinite(y)
                || !std::isfinite(z))
            {
                return false;
            }
            vector = Ant::Math::Vector3(x, y, z);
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
            int consumed = 0;
            if (std::sscanf(
                    text.c_str(),
                    "Transform(Location=(%lf, %lf, %lf), Rotation=(%lf, %lf, %lf, %lf), Scale=(%lf, %lf, %lf))%n",
                    &lx,
                    &ly,
                    &lz,
                    &rx,
                    &ry,
                    &rz,
                    &rw,
                    &sx,
                    &sy,
                    &sz,
                    &consumed) != 10
                || !Trim(std::string_view(text).substr(static_cast<std::size_t>(consumed))).empty()
                || !std::isfinite(lx)
                || !std::isfinite(ly)
                || !std::isfinite(lz)
                || !std::isfinite(rx)
                || !std::isfinite(ry)
                || !std::isfinite(rz)
                || !std::isfinite(rw)
                || !std::isfinite(sx)
                || !std::isfinite(sy)
                || !std::isfinite(sz))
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
                case Ant::Reflection::PropertyValueType::Int64:
                {
                    std::int64_t parsed = 0;
                    if (!ParseInteger(text, parsed))
                    {
                        return false;
                    }
                    value = Ant::Reflection::PropertyValue::FromInt64(parsed);
                    return true;
                }
                case Ant::Reflection::PropertyValueType::UInt64:
                {
                    std::uint64_t parsed = 0;
                    if (!ParseInteger(text, parsed))
                    {
                        return false;
                    }
                    value = Ant::Reflection::PropertyValue::FromUInt64(parsed);
                    return true;
                }
                case Ant::Reflection::PropertyValueType::Float:
                {
                    float parsed = 0.0f;
                    if (!ParseFiniteNumber(text, parsed))
                    {
                        return false;
                    }
                    value = Ant::Reflection::PropertyValue::FromFloat(parsed);
                    return true;
                }
                case Ant::Reflection::PropertyValueType::Double:
                {
                    double parsed = 0.0;
                    if (!ParseFiniteNumber(text, parsed))
                    {
                        return false;
                    }
                    value = Ant::Reflection::PropertyValue::FromDouble(parsed);
                    return true;
                }
                case Ant::Reflection::PropertyValueType::String:
                {
                    std::optional<std::string> parsed = ParseQuotedValue(text);
                    if (!parsed.has_value())
                    {
                        return false;
                    }
                    value = Ant::Reflection::PropertyValue::FromString(std::move(*parsed));
                    return true;
                }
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
                case Ant::Reflection::PropertyValueType::Vector3:
                {
                    Ant::Math::Vector3 vector;
                    if (!ParseVector3(text, vector))
                    {
                        return false;
                    }
                    value = Ant::Reflection::PropertyValue::FromVector3(vector);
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
            catch (const std::bad_alloc&)
            {
                throw;
            }
            catch (...)
            {
                return false;
            }
        }

        bool ValidatePropertyValue(
            const Ant::Reflection::PropertyInfo& property,
            const std::string& componentType,
            const Ant::Reflection::PropertyValue& value,
            std::string& error)
        {
            if (value.GetType() != property.GetValueType())
            {
                error = "property value type mismatch";
                return false;
            }

            std::optional<double> numericValue;
            switch (value.GetType())
            {
            case Ant::Reflection::PropertyValueType::Float:
                numericValue = static_cast<double>(value.AsFloat());
                break;
            case Ant::Reflection::PropertyValueType::Double:
                numericValue = value.AsDouble();
                break;
            case Ant::Reflection::PropertyValueType::Int64:
                numericValue = static_cast<double>(value.AsInt64());
                break;
            case Ant::Reflection::PropertyValueType::UInt64:
                numericValue = static_cast<double>(value.AsUInt64());
                break;
            case Ant::Reflection::PropertyValueType::LinearColor:
            {
                const Ant::Math::LinearColor& color = value.AsLinearColor();
                if (!std::isfinite(color.R())
                    || !std::isfinite(color.G())
                    || !std::isfinite(color.B())
                    || !std::isfinite(color.A()))
                {
                    error = "color property must contain only finite values";
                    return false;
                }
                break;
            }
            case Ant::Reflection::PropertyValueType::Vector3:
            {
                const Ant::Math::Vector3& vector = value.AsVector3();
                if (!std::isfinite(vector.X())
                    || !std::isfinite(vector.Y())
                    || !std::isfinite(vector.Z()))
                {
                    error = "vector property must contain only finite values";
                    return false;
                }
                break;
            }
            case Ant::Reflection::PropertyValueType::Transform:
            {
                const Ant::Math::Transform& transform = value.AsTransform();
                const Ant::Math::Vector3& location = transform.GetLocation();
                const Ant::Math::Quaternion& rotation = transform.GetRotation();
                const Ant::Math::Vector3& scale = transform.GetScale3D();
                if (!std::isfinite(location.X())
                    || !std::isfinite(location.Y())
                    || !std::isfinite(location.Z())
                    || !std::isfinite(rotation.X())
                    || !std::isfinite(rotation.Y())
                    || !std::isfinite(rotation.Z())
                    || !std::isfinite(rotation.W())
                    || !std::isfinite(scale.X())
                    || !std::isfinite(scale.Y())
                    || !std::isfinite(scale.Z()))
                {
                    error = "transform property must contain only finite values";
                    return false;
                }
                break;
            }
            case Ant::Reflection::PropertyValueType::AssetReference:
            {
                const Ant::Result<Ant::Asset::AssetReference, std::string> reference =
                    Ant::Asset::AssetReference::Parse(value.AsAssetReference().m_Path);
                if (!reference.HasValue())
                {
                    error = reference.GetError();
                    return false;
                }
                break;
            }
            default:
                break;
            }

            if (numericValue.has_value())
            {
                if (!std::isfinite(*numericValue))
                {
                    error = "numeric property must be finite";
                    return false;
                }
                const Ant::Reflection::PropertyEditorMetadata& metadata = property.GetMetadata();
                if (metadata.m_MinValue.has_value() && *numericValue < *metadata.m_MinValue)
                {
                    error = "numeric property is below its minimum";
                    return false;
                }
                if (metadata.m_MaxValue.has_value() && *numericValue > *metadata.m_MaxValue)
                {
                    error = "numeric property is above its maximum";
                    return false;
                }
            }

            if (componentType == "CameraComponent")
            {
                if (property.GetName() == "FieldOfViewYDegrees"
                    && (!numericValue.has_value()
                        || *numericValue <= 0.0
                        || *numericValue >= 180.0))
                {
                    error = "camera field of view must be finite and in (0, 180)";
                    return false;
                }
                if (property.GetName() == "AspectRatio"
                    && (!numericValue.has_value() || *numericValue <= 0.0))
                {
                    error = "camera aspect ratio must be finite and positive";
                    return false;
                }
            }
            if (componentType == "DirectionalLightComponent"
                && property.GetName() == "Intensity"
                && (!numericValue.has_value() || *numericValue < 0.0))
            {
                error = "directional light intensity must be finite and non-negative";
                return false;
            }

            return true;
        }
    }

    LegacySceneObjectId LegacySceneObjectIdAllocator::Allocate() noexcept
    {
        return LegacySceneObjectId(m_NextId++);
    }

    void SceneObjectRemap::AddActor(LegacySceneObjectId id, Ant::Scene::ActorHandle handle)
    {
        m_Actors[id] = handle;
    }

    void SceneObjectRemap::ReplaceActorHandle(
        Ant::Scene::ActorHandle stagingHandle,
        Ant::Scene::ActorHandle publishedHandle) noexcept
    {
        for (auto& [id, handle] : m_Actors)
        {
            (void)id;
            if (handle == stagingHandle)
            {
                handle = publishedHandle;
            }
        }
    }

    Ant::Scene::ActorHandle SceneObjectRemap::ResolveActor(LegacySceneObjectId id) const noexcept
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

    void SerializationDiagnostics::AddError(
        std::string message,
        std::size_t line,
        LegacySceneObjectId objectId)
    {
        Add(SerializationDiagnostic{
            .m_Severity = SerializationDiagnosticSeverity::Error,
            .m_Line = line,
            .m_ObjectId = objectId,
            .m_Message = std::move(message),
        });
    }

    void SerializationDiagnostics::AddWarning(
        SerializationDiagnostic diagnostic)
    {
        if (g_bFailNextWarningAddForTesting)
        {
            g_bFailNextWarningAddForTesting = false;
            throw std::bad_alloc();
        }
        diagnostic.m_Severity = SerializationDiagnosticSeverity::Warning;
        Add(std::move(diagnostic));
    }

    void SerializationDiagnostics::AddWarning(
        std::string message,
        std::size_t line,
        LegacySceneObjectId objectId)
    {
        AddWarning(SerializationDiagnostic{
            .m_Severity = SerializationDiagnosticSeverity::Warning,
            .m_Line = line,
            .m_ObjectId = objectId,
            .m_Message = std::move(message),
        });
    }

    void SerializationDiagnostics::AddDroppedDiagnostics(std::size_t count) noexcept
    {
        constexpr std::size_t MaxCount = std::numeric_limits<std::size_t>::max();
        if (count > MaxCount - m_DroppedDiagnosticCount)
        {
            m_DroppedDiagnosticCount = MaxCount;
            return;
        }
        m_DroppedDiagnosticCount += count;
    }

    std::size_t SerializationDiagnostics::GetDroppedDiagnosticCount() const noexcept
    {
        return m_DroppedDiagnosticCount;
    }

    void SerializationDiagnostics::InjectNextWarningAddFailureForTesting() noexcept
    {
        g_bFailNextWarningAddForTesting = true;
    }

    void SerializationDiagnostics::ClearWarningAddFailureForTesting() noexcept
    {
        g_bFailNextWarningAddForTesting = false;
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

    SceneSaveResult SceneSerializer::SaveLegacyWorldForTesting(
        const Ant::Scene::World& world,
        const Ant::Reflection::TypeRegistry& registry)
    {
        SceneSaveResult result;
        std::ostringstream output;
        output << "AntScene 1\n";

        LegacySceneObjectIdAllocator idAllocator;
        world.ForEachActor(
            [&](const Ant::Scene::Actor& actor)
            {
                const LegacySceneObjectId actorId = idAllocator.Allocate();
                output << "Actor " << actorId.GetValue() << " type=Actor label=\""
                       << EscapeString(actor.GetDebugLabel()) << "\"\n";

                actor.ForEachComponent(
                    [&](const Ant::Scene::ActorComponent& component)
                    {
                        const std::string typeName = Ant::Scene::GetComponentReflectionTypeName(component);
                        if (typeName.empty())
                        {
                            result.m_Diagnostics.AddError(
                                "unregistered dynamic component type",
                                0,
                                actorId);
                            return;
                        }
                        const Ant::Reflection::TypeInfo* type = registry.FindType(typeName);
                        if (type == nullptr)
                        {
                            result.m_Diagnostics.AddError("unregistered component type: " + typeName, 0, actorId);
                            return;
                        }

                        const LegacySceneObjectId componentId = idAllocator.Allocate();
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

    SceneDocumentLoadResult SceneSerializer::ParseDocument(
        std::string_view text,
        const Ant::Reflection::TypeRegistry& registry,
        std::string sourceName)
    {
        SceneDocumentLoadResult result;
        result.m_Document.m_SourceName = std::move(sourceName);

        std::istringstream input{ std::string(text) };
        std::string rawLine;
        std::size_t lineNumber = 0;
        bool bHasHeader = false;
        LegacySceneActorRecord* currentActor = nullptr;
        LegacySceneComponentRecord* currentComponent = nullptr;
        std::string currentComponentType;
        LegacySceneObjectId currentComponentId;
        std::unordered_set<LegacySceneObjectId, LegacySceneObjectIdHash> seenIds;
        std::unordered_set<std::string> seenProperties;

        while (std::getline(input, rawLine))
        {
            ++lineNumber;
            const std::string line = Trim(rawLine);
            if (line.empty())
            {
                continue;
            }

            if (!bHasHeader)
            {
                bHasHeader = true;
                const std::optional<int> parsedVersion = ParseHeader(
                    line,
                    result.m_Diagnostics,
                    result.m_Document.m_SourceName,
                    lineNumber);
                if (!parsedVersion.has_value())
                {
                    return result;
                }
                result.m_Document.m_Version = *parsedVersion;
                continue;
            }

            const bool bActorRecord = line == "Actor"
                || (line.size() > 5
                    && line.substr(0, 5) == "Actor"
                    && std::isspace(static_cast<unsigned char>(line[5])) != 0);
            if (bActorRecord)
            {
                currentActor = nullptr;
                currentComponent = nullptr;
                currentComponentType.clear();
                currentComponentId = {};
                seenProperties.clear();

                LegacySceneObjectId actorId;
                std::string typeName;
                std::string label;
                if (!ParseActorRecordHeader(line, actorId, typeName, label))
                {
                    AddLoadError(
                        result.m_Diagnostics,
                        result.m_Document.m_SourceName,
                        "invalid actor record header",
                        lineNumber);
                    continue;
                }
                if (!actorId.IsValid() || seenIds.contains(actorId))
                {
                    AddLoadError(
                        result.m_Diagnostics,
                        result.m_Document.m_SourceName,
                        "duplicate or invalid actor id",
                        lineNumber,
                        1,
                        actorId);
                    continue;
                }
                seenIds.insert(actorId);
                if (typeName != "Actor")
                {
                    AddLoadError(
                        result.m_Diagnostics,
                        result.m_Document.m_SourceName,
                        "unknown actor type: " + typeName,
                        lineNumber,
                        FindColumn(rawLine, "type="),
                        actorId,
                        typeName);
                    continue;
                }

                result.m_Document.m_Actors.push_back(LegacySceneActorRecord{
                    .m_Id = actorId,
                    .m_TypeName = std::move(typeName),
                    .m_Label = std::move(label),
                    .m_SourceLocation = LegacySceneSourceLocation{
                        .m_Line = lineNumber,
                        .m_Column = FindColumn(rawLine, "Actor"),
                    },
                });
                currentActor = &result.m_Document.m_Actors.back();
                continue;
            }

            const bool bComponentRecord = line == "Component"
                || (line.size() > 9
                    && line.substr(0, 9) == "Component"
                    && std::isspace(static_cast<unsigned char>(line[9])) != 0);
            if (bComponentRecord)
            {
                currentComponent = nullptr;
                currentComponentType.clear();
                currentComponentId = {};
                seenProperties.clear();

                LegacySceneObjectId componentId;
                std::string sourceComponentType;
                if (!ParseComponentRecordHeader(line, componentId, sourceComponentType))
                {
                    AddLoadError(
                        result.m_Diagnostics,
                        result.m_Document.m_SourceName,
                        "invalid component record header",
                        lineNumber);
                    continue;
                }
                if (currentActor == nullptr)
                {
                    AddLoadError(
                        result.m_Diagnostics,
                        result.m_Document.m_SourceName,
                        "component record appears before actor",
                        lineNumber,
                        1,
                        componentId,
                        sourceComponentType);
                    continue;
                }
                if (!componentId.IsValid() || seenIds.contains(componentId))
                {
                    AddLoadError(
                        result.m_Diagnostics,
                        result.m_Document.m_SourceName,
                        "duplicate or invalid component id",
                        lineNumber,
                        1,
                        componentId);
                    continue;
                }
                seenIds.insert(componentId);

                currentComponentType = ResolveSceneTypeRedirect(
                    result.m_Document.m_Version,
                    sourceComponentType);
                const Ant::Reflection::TypeInfo* type = registry.FindType(currentComponentType);
                bool bConstructible = type != nullptr && type->IsConstructible();
                bool bConstructionFailureReported = false;
                if (bConstructible)
                {
                    try
                    {
                        Ant::UniquePtr<Ant::Scene::ActorComponent> probe =
                            Ant::Scene::CreateComponentByTypeName(registry, currentComponentType);
                        bConstructible = probe != nullptr;
                    }
                    catch (const std::bad_alloc&)
                    {
                        throw;
                    }
                    catch (const std::exception& exception)
                    {
                        bConstructible = false;
                        bConstructionFailureReported = true;
                        AddLoadError(
                            result.m_Diagnostics,
                            result.m_Document.m_SourceName,
                            "component construction failed: " + std::string(exception.what()),
                            lineNumber,
                            FindColumn(rawLine, "type="),
                            componentId,
                            currentComponentType, {}, SerializationDiagnosticCode::FactoryFailed);
                    }
                    catch (...)
                    {
                        bConstructible = false;
                        bConstructionFailureReported = true;
                        AddLoadError(
                            result.m_Diagnostics,
                            result.m_Document.m_SourceName,
                            "component construction failed",
                            lineNumber,
                            FindColumn(rawLine, "type="),
                            componentId,
                            currentComponentType, {}, SerializationDiagnosticCode::FactoryFailed);
                    }
                }
                if (!bConstructible)
                {
                    if (!bConstructionFailureReported)
                    {
                        AddLoadError(
                            result.m_Diagnostics,
                            result.m_Document.m_SourceName,
                            "unknown or non-constructible component type: " + currentComponentType,
                            lineNumber,
                            FindColumn(rawLine, "type="),
                            componentId,
                            currentComponentType);
                    }
                    continue;
                }

                currentActor->m_Components.push_back(LegacySceneComponentRecord{
                    .m_Id = componentId,
                    .m_TypeName = std::move(sourceComponentType),
                    .m_SourceLocation = LegacySceneSourceLocation{
                        .m_Line = lineNumber,
                        .m_Column = FindColumn(rawLine, "Component"),
                    },
                });
                currentComponent = &currentActor->m_Components.back();
                currentComponentId = componentId;
                continue;
            }

            const std::size_t equals = line.find('=');
            if (equals == std::string::npos || currentComponent == nullptr)
            {
                AddLoadError(
                    result.m_Diagnostics,
                    result.m_Document.m_SourceName,
                    "malformed property record",
                    lineNumber,
                    1,
                    currentComponentId,
                    currentComponentType);
                continue;
            }

            const std::string rawPropertyName = Trim(std::string_view(line).substr(0, equals));
            const std::string propertyName = ResolveScenePropertyRedirect(
                result.m_Document.m_Version,
                currentComponentType,
                rawPropertyName);
            const std::size_t propertyColumn = FindColumn(rawLine, rawPropertyName);
            const Ant::Reflection::TypeInfo* componentType = registry.FindType(currentComponentType);
            const Ant::Reflection::PropertyInfo* property = componentType != nullptr
                ? componentType->FindPropertyRecursive(registry, propertyName)
                : nullptr;
            if (rawPropertyName.empty()
                || property == nullptr
                || !property->HasFlag(Ant::Reflection::PropertyFlags::Serializable)
                || property->HasFlag(Ant::Reflection::PropertyFlags::ReadOnly))
            {
                AddLoadError(
                    result.m_Diagnostics,
                    result.m_Document.m_SourceName,
                    "unknown or non-writable property: " + rawPropertyName,
                    lineNumber,
                    propertyColumn,
                    currentComponentId,
                    currentComponentType,
                    BuildPropertyPath(currentComponentType, rawPropertyName));
                continue;
            }
            if (!seenProperties.insert(propertyName).second)
            {
                AddLoadError(
                    result.m_Diagnostics,
                    result.m_Document.m_SourceName,
                    "duplicate property: " + rawPropertyName,
                    lineNumber,
                    propertyColumn,
                    currentComponentId,
                    currentComponentType,
                    BuildPropertyPath(currentComponentType, propertyName));
                continue;
            }

            Ant::Reflection::PropertyValue parsedValue;
            const std::string propertyText = Trim(std::string_view(line).substr(equals + 1));
            if (!ParseValue(propertyText, property->GetValueType(), parsedValue))
            {
                AddLoadError(
                    result.m_Diagnostics,
                    result.m_Document.m_SourceName,
                    "invalid value for property: " + propertyName,
                    lineNumber,
                    propertyColumn,
                    currentComponentId,
                    currentComponentType,
                    BuildPropertyPath(currentComponentType, propertyName));
                continue;
            }

            std::string validationError;
            if (!ValidatePropertyValue(*property, currentComponentType, parsedValue, validationError))
            {
                AddLoadError(
                    result.m_Diagnostics,
                    result.m_Document.m_SourceName,
                    validationError,
                    lineNumber,
                    propertyColumn,
                    currentComponentId,
                    currentComponentType,
                    BuildPropertyPath(currentComponentType, propertyName));
                continue;
            }

            currentComponent->m_Properties.push_back(LegacyScenePropertyRecord{
                .m_Name = rawPropertyName,
                .m_Value = std::move(parsedValue),
                .m_SourceLocation = LegacySceneSourceLocation{
                    .m_Line = lineNumber,
                    .m_Column = propertyColumn,
                },
            });
        }

        if (!bHasHeader)
        {
            AddLoadError(
                result.m_Diagnostics,
                result.m_Document.m_SourceName,
                "scene document is empty",
                1);
        }
        return result;
    }

    SceneLoadResult SceneSerializer::InstantiateDocument(
        const LegacySceneDocument& document,
        Ant::Scene::World& stagingWorld,
        const Ant::Reflection::TypeRegistry& registry)
    {
        SceneLoadResult result;
        const auto finalizeResult = [&result]() -> SceneLoadResult
        {
            if (result.m_Diagnostics.HasErrors())
            {
                result.m_Remap = SceneObjectRemap{};
            }
            return std::move(result);
        };
        result.m_Document = document;
        const std::string& sourceName = document.m_SourceName;

        if (stagingWorld.GetActorCount() != 0)
        {
            AddLoadError(
                result.m_Diagnostics,
                sourceName,
                "scene staging world must be empty",
                0);
            return finalizeResult();
        }
        if (!stagingWorld.IsLifecycleDeferred())
        {
            AddLoadError(
                result.m_Diagnostics,
                sourceName,
                "scene staging world must use deferred lifecycle",
                0);
            return finalizeResult();
        }
        if (document.m_Version < 0 || document.m_Version > 1)
        {
            AddLoadError(
                result.m_Diagnostics,
                sourceName,
                "unsupported scene document version: " + std::to_string(document.m_Version),
                0);
            return finalizeResult();
        }

        std::unordered_set<LegacySceneObjectId, LegacySceneObjectIdHash> seenIds;
        for (const LegacySceneActorRecord& actorRecord : document.m_Actors)
        {
            if (!actorRecord.m_Id.IsValid() || !seenIds.insert(actorRecord.m_Id).second)
            {
                AddLoadError(
                    result.m_Diagnostics,
                    sourceName,
                    "duplicate or invalid actor id",
                    actorRecord.m_SourceLocation.m_Line,
                    actorRecord.m_SourceLocation.m_Column,
                    actorRecord.m_Id,
                    actorRecord.m_TypeName);
                continue;
            }
            if (actorRecord.m_TypeName != "Actor")
            {
                AddLoadError(
                    result.m_Diagnostics,
                    sourceName,
                    "unknown actor type: " + actorRecord.m_TypeName,
                    actorRecord.m_SourceLocation.m_Line,
                    actorRecord.m_SourceLocation.m_Column,
                    actorRecord.m_Id,
                    actorRecord.m_TypeName);
                continue;
            }

            for (const LegacySceneComponentRecord& componentRecord : actorRecord.m_Components)
            {
                const std::string componentTypeName = ResolveSceneTypeRedirect(
                    document.m_Version,
                    componentRecord.m_TypeName);
                if (!componentRecord.m_Id.IsValid() || !seenIds.insert(componentRecord.m_Id).second)
                {
                    AddLoadError(
                        result.m_Diagnostics,
                        sourceName,
                        "duplicate or invalid component id",
                        componentRecord.m_SourceLocation.m_Line,
                        componentRecord.m_SourceLocation.m_Column,
                        componentRecord.m_Id,
                        componentTypeName);
                    continue;
                }

                const Ant::Reflection::TypeInfo* componentType = registry.FindType(componentTypeName);
                bool bConstructible = componentType != nullptr && componentType->IsConstructible();
                if (bConstructible)
                {
                    try
                    {
                        Ant::UniquePtr<Ant::Scene::ActorComponent> probe =
                            Ant::Scene::CreateComponentByTypeName(registry, componentTypeName);
                        bConstructible = probe != nullptr;
                    }
                    catch (...)
                    {
                        bConstructible = false;
                    }
                }
                if (!bConstructible)
                {
                    AddLoadError(
                        result.m_Diagnostics,
                        sourceName,
                        "unknown or non-constructible component type: " + componentTypeName,
                        componentRecord.m_SourceLocation.m_Line,
                        componentRecord.m_SourceLocation.m_Column,
                        componentRecord.m_Id,
                        componentTypeName);
                    continue;
                }

                std::unordered_set<std::string> seenProperties;
                for (const LegacyScenePropertyRecord& propertyRecord : componentRecord.m_Properties)
                {
                    const std::string propertyName = ResolveScenePropertyRedirect(
                        document.m_Version,
                        componentTypeName,
                        propertyRecord.m_Name);
                    const Ant::Reflection::PropertyInfo* property =
                        componentType->FindPropertyRecursive(registry, propertyName);
                    const Ant::Reflection::PropertyPath propertyPath =
                        BuildPropertyPath(componentTypeName, propertyName);
                    if (property == nullptr
                        || !property->HasFlag(Ant::Reflection::PropertyFlags::Serializable)
                        || property->HasFlag(Ant::Reflection::PropertyFlags::ReadOnly))
                    {
                        AddLoadError(
                            result.m_Diagnostics,
                            sourceName,
                            "unknown or non-writable property: " + propertyRecord.m_Name,
                            propertyRecord.m_SourceLocation.m_Line,
                            propertyRecord.m_SourceLocation.m_Column,
                            componentRecord.m_Id,
                            componentTypeName,
                            propertyPath);
                        continue;
                    }
                    if (!seenProperties.insert(propertyName).second)
                    {
                        AddLoadError(
                            result.m_Diagnostics,
                            sourceName,
                            "duplicate property: " + propertyRecord.m_Name,
                            propertyRecord.m_SourceLocation.m_Line,
                            propertyRecord.m_SourceLocation.m_Column,
                            componentRecord.m_Id,
                            componentTypeName,
                            propertyPath);
                        continue;
                    }

                    std::string validationError;
                    if (!ValidatePropertyValue(
                            *property,
                            componentTypeName,
                            propertyRecord.m_Value,
                            validationError))
                    {
                        AddLoadError(
                            result.m_Diagnostics,
                            sourceName,
                            validationError,
                            propertyRecord.m_SourceLocation.m_Line,
                            propertyRecord.m_SourceLocation.m_Column,
                            componentRecord.m_Id,
                            componentTypeName,
                            propertyPath);
                    }
                }
            }
        }

        if (result.m_Diagnostics.HasErrors())
        {
            return finalizeResult();
        }

        for (const LegacySceneActorRecord& actorRecord : document.m_Actors)
        {
            Ant::Scene::ActorHandle actorHandle;
            Ant::Scene::Actor* actor = nullptr;
            try
            {
                actorHandle = stagingWorld.SpawnActor(
                    actorRecord.m_Label.empty() ? "Actor" : actorRecord.m_Label);
                actor = stagingWorld.ResolveActor(actorHandle);
                if (actor != nullptr)
                {
                    actor->SetDebugLabel(actorRecord.m_Label);
                }
            }
            catch (const std::exception& exception)
            {
                AddLoadError(
                    result.m_Diagnostics,
                    sourceName,
                    "actor construction failed: " + std::string(exception.what()),
                    actorRecord.m_SourceLocation.m_Line,
                    actorRecord.m_SourceLocation.m_Column,
                    actorRecord.m_Id,
                    actorRecord.m_TypeName);
                return finalizeResult();
            }
            catch (...)
            {
                AddLoadError(
                    result.m_Diagnostics,
                    sourceName,
                    "actor construction failed",
                    actorRecord.m_SourceLocation.m_Line,
                    actorRecord.m_SourceLocation.m_Column,
                    actorRecord.m_Id,
                    actorRecord.m_TypeName);
                return finalizeResult();
            }
            if (actor == nullptr)
            {
                AddLoadError(
                    result.m_Diagnostics,
                    sourceName,
                    "actor construction returned an invalid handle",
                    actorRecord.m_SourceLocation.m_Line,
                    actorRecord.m_SourceLocation.m_Column,
                    actorRecord.m_Id,
                    actorRecord.m_TypeName);
                return finalizeResult();
            }
            result.m_Remap.AddActor(actorRecord.m_Id, actorHandle);

            for (const LegacySceneComponentRecord& componentRecord : actorRecord.m_Components)
            {
                const std::string componentTypeName = ResolveSceneTypeRedirect(
                    document.m_Version,
                    componentRecord.m_TypeName);
                Ant::Scene::ActorComponent* component = nullptr;
                try
                {
                    Ant::UniquePtr<Ant::Scene::ActorComponent> componentOwner =
                        Ant::Scene::CreateComponentByTypeName(registry, componentTypeName);
                    component = actor->AddComponent(std::move(componentOwner));
                }
                catch (const std::exception& exception)
                {
                    AddLoadError(
                        result.m_Diagnostics,
                        sourceName,
                        "component construction failed: " + std::string(exception.what()),
                        componentRecord.m_SourceLocation.m_Line,
                        componentRecord.m_SourceLocation.m_Column,
                        componentRecord.m_Id,
                        componentTypeName);
                    return finalizeResult();
                }
                catch (...)
                {
                    AddLoadError(
                        result.m_Diagnostics,
                        sourceName,
                        "component construction failed",
                        componentRecord.m_SourceLocation.m_Line,
                        componentRecord.m_SourceLocation.m_Column,
                        componentRecord.m_Id,
                        componentTypeName);
                    return finalizeResult();
                }
                if (component == nullptr)
                {
                    AddLoadError(
                        result.m_Diagnostics,
                        sourceName,
                        "component construction returned no instance",
                        componentRecord.m_SourceLocation.m_Line,
                        componentRecord.m_SourceLocation.m_Column,
                        componentRecord.m_Id,
                        componentTypeName);
                    return finalizeResult();
                }

                const Ant::Reflection::TypeInfo* componentType = registry.FindType(componentTypeName);
                for (const LegacyScenePropertyRecord& propertyRecord : componentRecord.m_Properties)
                {
                    const std::string propertyName = ResolveScenePropertyRedirect(
                        document.m_Version,
                        componentTypeName,
                        propertyRecord.m_Name);
                    const Ant::Reflection::PropertyInfo* property =
                        componentType->FindPropertyRecursive(registry, propertyName);
                    Ant::Reflection::PropertyAccessResult setResult;
                    try
                    {
                        setResult = property->SetValue(component, propertyRecord.m_Value);
                    }
                    catch (const std::exception& exception)
                    {
                        setResult = Ant::Reflection::PropertyAccessResult::Failure(
                            "property setter threw: " + std::string(exception.what()));
                    }
                    catch (...)
                    {
                        setResult = Ant::Reflection::PropertyAccessResult::Failure(
                            "property setter threw an unknown exception");
                    }
                    if (!setResult.m_bSuccess)
                    {
                        AddLoadError(
                            result.m_Diagnostics,
                            sourceName,
                            setResult.m_Message,
                            propertyRecord.m_SourceLocation.m_Line,
                            propertyRecord.m_SourceLocation.m_Column,
                            componentRecord.m_Id,
                            componentTypeName,
                            BuildPropertyPath(componentTypeName, propertyName));
                        return finalizeResult();
                    }
                }

                if (auto* sceneComponent = Ant::Scene::TryGetSceneComponent(*component);
                    sceneComponent != nullptr && actor->GetRootComponent() == nullptr)
                {
                    actor->SetRootComponent(sceneComponent);
                }
            }
        }

        return finalizeResult();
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
        SceneDocumentLoadResult parsed = ParseDocument(text, registry, sourceName);
        if (parsed.m_Diagnostics.HasErrors())
        {
            SceneLoadResult result;
            result.m_Document = std::move(parsed.m_Document);
            result.m_Diagnostics = std::move(parsed.m_Diagnostics);
            return result;
        }

        Ant::Scene::World stagingWorld(Ant::Scene::WorldLifecycleMode::Deferred);
        stagingWorld.SetTypeRegistry(&registry);
        if (const Ant::Scene::ActorTypeCatalog* const actorTypeCatalog =
                world.GetActorTypeCatalog();
            actorTypeCatalog != nullptr
            && !stagingWorld.SetActorTypeCatalog(actorTypeCatalog))
        {
            SceneLoadResult result;
            result.m_Document = std::move(parsed.m_Document);
            AddLoadError(
                result.m_Diagnostics,
                sourceName,
                "scene staging world rejected the destination actor type catalog",
                0);
            return result;
        }
        SceneLoadResult result = InstantiateDocument(parsed.m_Document, stagingWorld, registry);
        if (result.m_Diagnostics.HasErrors())
        {
            result.m_Remap = SceneObjectRemap{};
            return result;
        }

        Ant::Scene::WorldReplacementResult replacement =
            world.ReplaceContents(std::move(stagingWorld));
        if (!replacement.m_bPublished)
        {
            result.m_Remap = SceneObjectRemap{};
            std::string replacementError = replacement.m_ErrorMessage.empty()
                ? std::string("world replacement was rejected")
                : static_cast<std::string>(
                    std::move(replacement.m_ErrorMessage));
            AddLoadError(
                result.m_Diagnostics,
                sourceName,
                std::move(replacementError),
                0);
            return result;
        }

        result.m_bPublished = true;
        for (const Ant::Scene::WorldActorHandleRemap& handleRemap : replacement.m_HandleRemaps)
        {
            result.m_Remap.ReplaceActorHandle(
                handleRemap.m_StagingHandle,
                handleRemap.m_PublishedHandle);
        }
        for (const Ant::Scene::SceneLifecycleWarning& warning :
             replacement.m_LifecycleDiagnostics.GetWarnings())
        {
            AddLifecycleWarningNoThrow(result.m_Diagnostics, warning);
        }
        result.m_Diagnostics.AddDroppedDiagnostics(
            replacement.m_LifecycleDiagnostics.GetDroppedWarningCount());
        return result;
    }
}
