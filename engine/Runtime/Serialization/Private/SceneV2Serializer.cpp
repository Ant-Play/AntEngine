#include "SceneSerializer.h"
#include "PrefabDocument.h"

#include "ActorTypeCatalog.h"
#include "AssetReference.h"
#include "BoxColliderComponent.h"
#include "Cryptography/Sha256.h"
#include "Math/Matrix.h"
#include "PropertyInfo.h"
#include "SceneReflection.h"
#include "SceneComponent.h"
#include "Serialization/Json.h"
#include "TypeInfo.h"
#include "TypeRegistry.h"
#include "World.h"
#include "WorldAuthoringSnapshot.h"

#include <algorithm>
#include <stdexcept>
#include <array>
#include <charconv>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <new>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Ant::Serialization
{
    bool IsValidEditorFolderPath(std::string_view path) noexcept
    {
        if (path.empty() || path.size()>256 || path.find('\\')!=path.npos ||
            std::ranges::any_of(path,[](unsigned char c){return c<32 || c==127;})) return false;
        for (;;)
        {
            const auto separator=path.find('/');
            const auto name=path.substr(0,separator);
            if (name.empty() || name=="." || name==".." || name.front()==' ' || name.back()==' ') return false;
            if (separator==path.npos) return true;
            path.remove_prefix(separator+1);
        }
    }

    struct ParsedSceneInput::State final
    {
        SceneInputKind m_Kind = SceneInputKind::CurrentV2;
        int m_SourceVersion = -1;
        std::string m_SourceName;
        std::optional<Ant::Json::Value> m_V2Root;
        std::string m_LegacyText;
    };

    struct ValidatedSceneDocument::State final
    {
        State(
            SceneDocument&& document,
            SceneValidationServices services)
            : m_Document(Ant::MakeShared<SceneDocument>(std::move(document)))
            , m_TypeRegistry(services.m_TypeRegistry)
            , m_ActorTypeCatalog(services.m_ActorTypeCatalog)
        {
        }

        Ant::SharedPtr<const SceneDocument> m_Document;
        const Ant::Reflection::TypeRegistry* m_TypeRegistry = nullptr;
        const Ant::Scene::ActorTypeCatalog* m_ActorTypeCatalog = nullptr;
    };

    struct InstantiatedSceneLoad::State final
    {
        State(
            Ant::UniquePtr<Ant::Scene::World> stagingWorld,
            ValidatedSceneDocument&& document)
            : m_StagingWorld(std::move(stagingWorld))
            , m_Document(std::move(document))
        {
        }

        Ant::UniquePtr<Ant::Scene::World> m_StagingWorld;
        ValidatedSceneDocument m_Document;
        mutable bool m_bResolvedValidated = false;
    };

    class SceneV2SerializerAccess final
    {
    public:
        [[nodiscard]] static ParsedSceneInput MakeParsed(
            Ant::UniquePtr<ParsedSceneInput::State> state) noexcept
        {
            return ParsedSceneInput(std::move(state));
        }

        [[nodiscard]] static const ParsedSceneInput::State* Get(
            const ParsedSceneInput& input) noexcept
        {
            return input.m_State.Get();
        }

        [[nodiscard]] static ValidatedSceneDocument MakeValidated(
            Ant::UniquePtr<ValidatedSceneDocument::State> state) noexcept
        {
            return ValidatedSceneDocument(std::move(state));
        }

        [[nodiscard]] static const ValidatedSceneDocument::State* Get(
            const ValidatedSceneDocument& document) noexcept
        {
            return document.m_State.Get();
        }

        [[nodiscard]] static InstantiatedSceneLoad MakeInstantiated(
            Ant::UniquePtr<InstantiatedSceneLoad::State> state) noexcept
        {
            return InstantiatedSceneLoad(std::move(state));
        }

        [[nodiscard]] static const InstantiatedSceneLoad::State* Get(
            const InstantiatedSceneLoad& load) noexcept
        {
            return load.m_State.Get();
        }

        [[nodiscard]] static InstantiatedSceneLoad::State* Get(
            InstantiatedSceneLoad& load) noexcept
        {
            return load.m_State.Get();
        }
    };

    namespace
    {
        [[nodiscard]] SerializationDiagnosticCode DefaultDiagnosticCode(
            SceneOperationStatus status) noexcept
        {
            switch (status)
            {
            case SceneOperationStatus::ParseFailed:
                return SerializationDiagnosticCode::ParseFailed;
            case SceneOperationStatus::UnsupportedVersion:
                return SerializationDiagnosticCode::UnsupportedVersion;
            case SceneOperationStatus::MissingMigrationContext:
                return SerializationDiagnosticCode::MissingMigrationContext;
            case SceneOperationStatus::InvalidMigrationContext:
                return SerializationDiagnosticCode::InvalidMigrationContext;
            case SceneOperationStatus::MigrationFailed:
                return SerializationDiagnosticCode::MigrationFailed;
            case SceneOperationStatus::InstantiationFailed:
            case SceneOperationStatus::ResolvedValidationFailed:
                return SerializationDiagnosticCode::ValidatorFailed;
            case SceneOperationStatus::ReplacementPrepareFailed:
                return SerializationDiagnosticCode::PrepareReplacementFailed;
            case SceneOperationStatus::CaptureFailed:
                return SerializationDiagnosticCode::CaptureFailed;
            case SceneOperationStatus::AllocationFailed:
                return SerializationDiagnosticCode::AllocationFailed;
            case SceneOperationStatus::WriteFailed:
                return SerializationDiagnosticCode::WriteFailed;
            case SceneOperationStatus::Success:
            case SceneOperationStatus::ValidationFailed:
                return SerializationDiagnosticCode::Unspecified;
            }
            return SerializationDiagnosticCode::Unspecified;
        }

        [[nodiscard]] SerializationDiagnosticPhase DefaultDiagnosticPhase(
            SceneOperationStatus status) noexcept
        {
            switch (status)
            {
            case SceneOperationStatus::ParseFailed:
            case SceneOperationStatus::UnsupportedVersion:
                return SerializationDiagnosticPhase::Parse;
            case SceneOperationStatus::MissingMigrationContext:
            case SceneOperationStatus::InvalidMigrationContext:
            case SceneOperationStatus::MigrationFailed:
                return SerializationDiagnosticPhase::Migrate;
            case SceneOperationStatus::ValidationFailed:
                return SerializationDiagnosticPhase::Validate;
            case SceneOperationStatus::InstantiationFailed:
            case SceneOperationStatus::ResolvedValidationFailed:
                return SerializationDiagnosticPhase::Instantiate;
            case SceneOperationStatus::ReplacementPrepareFailed:
                return SerializationDiagnosticPhase::PrepareReplacement;
            case SceneOperationStatus::CaptureFailed:
                return SerializationDiagnosticPhase::Capture;
            case SceneOperationStatus::WriteFailed:
                return SerializationDiagnosticPhase::Write;
            case SceneOperationStatus::Success:
            case SceneOperationStatus::AllocationFailed:
                return SerializationDiagnosticPhase::None;
            }
            return SerializationDiagnosticPhase::None;
        }

        template <typename TResult>
        [[nodiscard]] TResult Failure(
            SceneOperationStatus status,
            std::string message,
            std::size_t line = 0,
            std::size_t column = 0,
            SerializationDiagnosticCode code =
                SerializationDiagnosticCode::Unspecified,
            SerializationDiagnosticPhase phase =
                SerializationDiagnosticPhase::None,
            std::string sourceName = {},
            std::string fieldPath = {},
            Ant::Scene::SceneObjectId canonicalObjectId = {},
            std::optional<std::uint64_t> legacyNumericObjectId = std::nullopt,
            std::string reflectedType = {},
            std::string propertyName = {})
        {
            TResult result = TResult::FailureInPlace(status);
            try
            {
                result.GetError().m_Diagnostics.Add(
                    SerializationDiagnostic{
                        .m_Severity = SerializationDiagnosticSeverity::Error,
                        .m_Code = code == SerializationDiagnosticCode::Unspecified
                            ? DefaultDiagnosticCode(status)
                            : code,
                        .m_Phase = phase == SerializationDiagnosticPhase::None
                            ? DefaultDiagnosticPhase(status)
                            : phase,
                        .m_SourceName = sourceName,
                        .m_FilePath = std::move(sourceName),
                        .m_FieldPath = std::move(fieldPath),
                        .m_Line = line,
                        .m_Column = column,
                        .m_CanonicalObjectId = canonicalObjectId,
                        .m_LegacyNumericObjectId = legacyNumericObjectId,
                        .m_TypeName = std::move(reflectedType),
                        .m_PropertyName = std::move(propertyName),
                        .m_Message = std::move(message),
                    });
            }
            catch (const std::bad_alloc&)
            {
                result.GetError().m_Diagnostics.AddDroppedDiagnostics();
            }
            return result;
        }

        void AddSceneWarning(
            SceneDocument& document,
            SerializationDiagnosticCode code,
            SerializationDiagnosticPhase phase,
            std::string_view fieldPath,
            Ant::Scene::SceneObjectId canonicalObjectId,
            std::optional<std::uint64_t> legacyNumericObjectId,
            std::string_view reflectedType,
            std::string_view propertyName,
            std::string_view message,
            std::size_t line = 0,
            std::size_t column = 0) noexcept
        {
            try
            {
                document.m_Diagnostics.AddWarning(
                    SerializationDiagnostic{
                        .m_Severity = SerializationDiagnosticSeverity::Warning,
                        .m_Code = code,
                        .m_Phase = phase,
                        .m_SourceName = document.m_SourceName,
                        .m_FilePath = document.m_SourceName,
                        .m_FieldPath = std::string(fieldPath),
                        .m_Line = line,
                        .m_Column = column,
                        .m_CanonicalObjectId = canonicalObjectId,
                        .m_LegacyNumericObjectId = legacyNumericObjectId,
                        .m_TypeName = std::string(reflectedType),
                        .m_PropertyName = std::string(propertyName),
                        .m_Message = std::string(message),
                    });
            }
            catch (const std::bad_alloc&)
            {
                document.m_Diagnostics.AddDroppedDiagnostics();
            }
        }

        [[nodiscard]] std::string_view SkipLeadingWhitespace(
            std::string_view text) noexcept
        {
            while (!text.empty())
            {
                const char value = text.front();
                if (value != ' ' && value != '\t' && value != '\r' && value != '\n')
                {
                    break;
                }
                text.remove_prefix(1);
            }
            return text;
        }

        [[nodiscard]] bool ParseLegacyHeaderVersion(
            std::string_view input,
            int& version)
        {
            const std::size_t lineEnd = input.find_first_of("\r\n");
            const std::string_view line = input.substr(0, lineEnd);
            std::istringstream stream{std::string(line)};
            std::string token;
            if (!(stream >> token >> version) || token != "AntScene")
            {
                return false;
            }
            stream >> std::ws;
            return stream.eof();
        }

        [[nodiscard]] const Ant::Json::Value* FindField(
            const Ant::Json::Value::Object& object,
            std::string_view name) noexcept
        {
            const auto found = object.find(name);
            return found == object.end() ? nullptr : &found->second;
        }

        [[nodiscard]] SceneFieldSource MakeFieldSource(
            const Ant::Json::Value& objectValue,
            std::string_view name,
            std::string path)
        {
            SceneFieldSource source;
            source.m_Path = std::move(path);
            if (const Ant::Json::SourceSpan* keySpan =
                    objectValue.FindObjectKeySpan(name))
            {
                source.m_KeySpan = *keySpan;
            }
            const auto found = objectValue.GetObject().find(name);
            if (found != objectValue.GetObject().end())
            {
                source.m_ValueSpan = found->second.GetSourceSpan();
            }
            return source;
        }

        [[nodiscard]] bool HasExactFields(
            const Ant::Json::Value::Object& object,
            std::initializer_list<std::string_view> expected,
            std::string& unexpected,
            std::initializer_list<std::string_view> optional = {})
        {
            const auto present = std::count_if(optional.begin(), optional.end(),
                [&](std::string_view name) { return object.contains(name); });
            if (object.size() != expected.size() + static_cast<std::size_t>(present))
            {
                for (const auto& [key, value] : object)
                {
                    (void)value;
                    if (std::find(expected.begin(), expected.end(), key) == expected.end() &&
                        std::find(optional.begin(), optional.end(), key) == optional.end())
                    {
                        unexpected = key;
                        return false;
                    }
                }
                unexpected = "<missing>";
                return false;
            }
            for (const std::string_view name : expected)
            {
                if (object.find(name) == object.end())
                {
                    unexpected = std::string(name);
                    return false;
                }
            }
            return true;
        }

        bool ValidGameplayBindingDigest(std::string_view value) noexcept
        {
            return value.size() == 64 && value.find_first_not_of("0123456789abcdef") == value.npos;
        }

        void FillRecordSource(
            SceneRecordSource& output,
            const Ant::Json::Value& value,
            std::string_view path,
            std::initializer_list<std::string_view> fields)
        {
            output.m_RecordSpan = value.GetSourceSpan();
            for (const std::string_view field : fields)
            {
                std::string fieldPath(path);
                fieldPath.push_back('.');
                fieldPath.append(field);
                output.m_Fields.emplace(
                    field,
                    MakeFieldSource(value, field, std::move(fieldPath)));
            }
        }

        [[nodiscard]] std::optional<Ant::Reflection::PropertyValueType>
        ParsePropertyValueType(std::string_view value) noexcept
        {
            using Ant::Reflection::PropertyValueType;
            constexpr std::array Entries{
                std::pair{"Bool", PropertyValueType::Bool},
                std::pair{"Int64", PropertyValueType::Int64},
                std::pair{"UInt64", PropertyValueType::UInt64},
                std::pair{"Float", PropertyValueType::Float},
                std::pair{"Double", PropertyValueType::Double},
                std::pair{"String", PropertyValueType::String},
                std::pair{"Vector2", PropertyValueType::Vector2},
                std::pair{"Vector3", PropertyValueType::Vector3},
                std::pair{"Quaternion", PropertyValueType::Quaternion},
                std::pair{"Transform", PropertyValueType::Transform},
                std::pair{"LinearColor", PropertyValueType::LinearColor},
                std::pair{"AssetReference", PropertyValueType::AssetReference},
                std::pair{
                    "SceneObjectReference",
                    PropertyValueType::SceneObjectReference},
            };
            for (const auto& [name, type] : Entries)
            {
                if (value == name)
                {
                    return type;
                }
            }
            return std::nullopt;
        }

        [[nodiscard]] std::string_view PropertyValueTypeName(
            Ant::Reflection::PropertyValueType type) noexcept
        {
            using Ant::Reflection::PropertyValueType;
            switch (type)
            {
            case PropertyValueType::Bool: return "Bool";
            case PropertyValueType::Int64: return "Int64";
            case PropertyValueType::UInt64: return "UInt64";
            case PropertyValueType::Float: return "Float";
            case PropertyValueType::Double: return "Double";
            case PropertyValueType::String: return "String";
            case PropertyValueType::Vector2: return "Vector2";
            case PropertyValueType::Vector3: return "Vector3";
            case PropertyValueType::Quaternion: return "Quaternion";
            case PropertyValueType::Transform: return "Transform";
            case PropertyValueType::LinearColor: return "LinearColor";
            case PropertyValueType::AssetReference: return "AssetReference";
            case PropertyValueType::SceneObjectReference:
                return "SceneObjectReference";
            case PropertyValueType::None:
            case PropertyValueType::Unsupported:
                return {};
            }
            return {};
        }

        [[nodiscard]] bool ParseCanonicalSceneObjectId(
            const Ant::Json::Value& value,
            bool bAllowNull,
            Ant::Scene::SceneObjectId& output,
            std::string& error)
        {
            if (bAllowNull && value.IsNull())
            {
                output = {};
                return true;
            }
            if (value.GetType() != Ant::Json::ValueType::String)
            {
                error = "scene object id must be a canonical Guid string or null";
                return false;
            }
            const auto parsed = Ant::Scene::SceneObjectId::Parse(value.GetString());
            if (!parsed.HasValue() || parsed.GetValue().ToString() != value.GetString())
            {
                error = "scene object id must be canonical and non-zero";
                return false;
            }
            output = parsed.GetValue();
            return true;
        }

        [[nodiscard]] bool ParseUnsignedInteger(
            const Ant::Json::Value& value,
            std::uint64_t& output) noexcept
        {
            if (value.GetType() == Ant::Json::ValueType::UnsignedInteger)
            {
                output = value.GetUnsignedInteger();
                return true;
            }
            if (value.GetType() == Ant::Json::ValueType::Integer &&
                value.GetInteger() >= 0)
            {
                output = static_cast<std::uint64_t>(value.GetInteger());
                return true;
            }
            return false;
        }

        [[nodiscard]] bool ParseFiniteJsonNumber(
            const Ant::Json::Value& value,
            double& output) noexcept
        {
            switch (value.GetType())
            {
            case Ant::Json::ValueType::Integer:
                output = static_cast<double>(value.GetInteger());
                break;
            case Ant::Json::ValueType::UnsignedInteger:
                output = static_cast<double>(value.GetUnsignedInteger());
                break;
            case Ant::Json::ValueType::Number:
                output = value.GetNumber();
                break;
            default:
                return false;
            }
            return std::isfinite(output);
        }

        template <std::size_t Size>
        [[nodiscard]] bool ParseDoubleArray(
            const Ant::Json::Value& value,
            std::array<double, Size>& output,
            std::string& error)
        {
            if (value.GetType() != Ant::Json::ValueType::Array ||
                value.GetArray().size() != Size)
            {
                error = "property value has the wrong array shape";
                return false;
            }
            for (std::size_t index = 0; index < Size; ++index)
            {
                const Ant::Json::Value& element = value.GetArray()[index];
                if (!ParseFiniteJsonNumber(element, output[index]))
                {
                    error = "property array entries must be finite JSON numbers";
                    return false;
                }
            }
            return true;
        }

        [[nodiscard]] bool ParsePropertyValue(
            Ant::Reflection::PropertyValueType type,
            const Ant::Json::Value& value,
            Ant::Reflection::PropertyValue& output,
            std::string& error)
        {
            using Ant::Reflection::PropertyValue;
            using Ant::Reflection::PropertyValueType;
            switch (type)
            {
            case PropertyValueType::Bool:
                if (value.GetType() != Ant::Json::ValueType::Bool)
                {
                    error = "Bool property requires a JSON boolean";
                    return false;
                }
                output = PropertyValue::FromBool(value.GetBool());
                return true;
            case PropertyValueType::Int64:
                if (value.GetType() != Ant::Json::ValueType::Integer)
                {
                    error = "Int64 property requires a signed JSON integer";
                    return false;
                }
                output = PropertyValue::FromInt64(value.GetInteger());
                return true;
            case PropertyValueType::UInt64:
            {
                std::uint64_t integer = 0;
                if (!ParseUnsignedInteger(value, integer))
                {
                    error = "UInt64 property requires a non-negative JSON integer";
                    return false;
                }
                output = PropertyValue::FromUInt64(integer);
                return true;
            }
            case PropertyValueType::Float:
            {
                double number = 0.0;
                if (!ParseFiniteJsonNumber(value, number) ||
                    !std::isfinite(static_cast<float>(number)))
                {
                    error = "Float property requires a finite float-range JSON number";
                    return false;
                }
                output = PropertyValue::FromFloat(
                    static_cast<float>(number));
                return true;
            }
            case PropertyValueType::Double:
            {
                double number = 0.0;
                if (!ParseFiniteJsonNumber(value, number))
                {
                    error = "Double property requires a finite JSON number";
                    return false;
                }
                output = PropertyValue::FromDouble(number);
                return true;
            }
            case PropertyValueType::String:
                if (value.GetType() != Ant::Json::ValueType::String)
                {
                    error = "String property requires a JSON string";
                    return false;
                }
                output = PropertyValue::FromString(value.GetString());
                return true;
            case PropertyValueType::Vector2:
            {
                std::array<double, 2> entries{};
                if (!ParseDoubleArray(value, entries, error))
                {
                    return false;
                }
                output = PropertyValue::FromVector2(
                    Ant::Math::Vector2(entries[0], entries[1]));
                return true;
            }
            case PropertyValueType::Vector3:
            {
                std::array<double, 3> entries{};
                if (!ParseDoubleArray(value, entries, error))
                {
                    return false;
                }
                output = PropertyValue::FromVector3(
                    Ant::Math::Vector3(entries[0], entries[1], entries[2]));
                return true;
            }
            case PropertyValueType::Quaternion:
            {
                std::array<double, 4> entries{};
                if (!ParseDoubleArray(value, entries, error))
                {
                    return false;
                }
                output = PropertyValue::FromQuaternion(Ant::Math::Quaternion(
                    entries[0], entries[1], entries[2], entries[3]));
                return true;
            }
            case PropertyValueType::Transform:
            {
                if (value.GetType() != Ant::Json::ValueType::Object)
                {
                    error = "Transform property requires a Matrix object";
                    return false;
                }
                std::string unexpected;
                if (!HasExactFields(value.GetObject(), {"Matrix"}, unexpected))
                {
                    error = "Transform property has a missing or unknown field";
                    return false;
                }
                std::array<double, 16> entries{};
                if (!ParseDoubleArray(
                        value.GetObject().at("Matrix"),
                        entries,
                        error))
                {
                    return false;
                }
                Ant::Math::Matrix4x4 matrix;
                for (int row = 0; row < 4; ++row)
                {
                    for (int column = 0; column < 4; ++column)
                    {
                        matrix.Set(
                            row,
                            column,
                            entries[static_cast<std::size_t>(row * 4 + column)]);
                    }
                }
                output = PropertyValue::FromTransform(
                    Ant::Math::Transform::FromMatrix(matrix));
                return true;
            }
            case PropertyValueType::LinearColor:
            {
                std::array<double, 4> entries{};
                if (!ParseDoubleArray(value, entries, error))
                {
                    return false;
                }
                std::array<float, 4> channels{};
                for (std::size_t index = 0; index < channels.size(); ++index)
                {
                    channels[index] = static_cast<float>(entries[index]);
                    if (!std::isfinite(channels[index]))
                    {
                        error = "LinearColor channel is outside finite float range";
                        return false;
                    }
                }
                output = PropertyValue::FromLinearColor(Ant::Math::LinearColor(
                    channels[0], channels[1], channels[2], channels[3]));
                return true;
            }
            case PropertyValueType::AssetReference:
                if (value.IsNull())
                {
                    output = PropertyValue::FromAssetReference({});
                    return true;
                }
                if (value.GetType() != Ant::Json::ValueType::String)
                {
                    error = "AssetReference property requires null or a string";
                    return false;
                }
                {
                    const auto reference =
                        Ant::Asset::AssetReference::Parse(value.GetString());
                    if (!reference.HasValue() || !reference.GetValue().IsValid() ||
                        reference.GetValue().ToSerializedString() != value.GetString())
                    {
                        error = "AssetReference string is invalid or non-canonical";
                        return false;
                    }
                    output = PropertyValue::FromAssetReference(value.GetString());
                    return true;
                }
            case PropertyValueType::SceneObjectReference:
            {
                Ant::Scene::SceneObjectId id;
                if (!ParseCanonicalSceneObjectId(value, true, id, error))
                {
                    return false;
                }
                output = PropertyValue::FromSceneObjectReference(id);
                return true;
            }
            case PropertyValueType::None:
            case PropertyValueType::Unsupported:
                error = "None and Unsupported properties cannot be serialized";
                return false;
            }
            error = "unsupported property value type";
            return false;
        }

        [[nodiscard]] bool ParsePropertyRecord(
            const Ant::Json::Value& value,
            std::string path,
            ScenePropertyRecord& output,
            std::string& error)
        {
            if (value.GetType() != Ant::Json::ValueType::Object)
            {
                error = "property record must be an object";
                return false;
            }
            std::string unexpected;
            if (!HasExactFields(
                    value.GetObject(),
                    {"Name", "Type", "Value"},
                    unexpected))
            {
                error = "property record has a missing or unknown field: " + unexpected;
                return false;
            }
            const Ant::Json::Value& name = value.GetObject().at("Name");
            const Ant::Json::Value& type = value.GetObject().at("Type");
            if (name.GetType() != Ant::Json::ValueType::String ||
                name.GetString().empty() ||
                type.GetType() != Ant::Json::ValueType::String)
            {
                error = "property Name and Type must be non-empty strings";
                return false;
            }
            const auto declaredType = ParsePropertyValueType(type.GetString());
            if (!declaredType.has_value())
            {
                error = "property Type is unknown";
                return false;
            }

            output.m_Name = name.GetString();
            output.m_DeclaredType = *declaredType;
            if (!ParsePropertyValue(
                    *declaredType,
                    value.GetObject().at("Value"),
                    output.m_Value,
                    error))
            {
                return false;
            }
            FillRecordSource(
                output.m_Source,
                value,
                path,
                {"Name", "Type", "Value"});
            return true;
        }

        [[nodiscard]] bool ParseComponentRecord(
            const Ant::Json::Value& value,
            std::string path,
            SceneComponentRecord& output,
            std::string& error)
        {
            if (value.GetType() != Ant::Json::ValueType::Object)
            {
                error = "component record must be an object";
                return false;
            }
            std::string unexpected;
            if (!HasExactFields(
                    value.GetObject(),
                    {"Id", "Owner", "Parent", "Properties", "SiblingOrder", "Type"},
                    unexpected))
            {
                error = "component record has a missing or unknown field: " + unexpected;
                return false;
            }
            const auto& object = value.GetObject();
            if (!ParseCanonicalSceneObjectId(object.at("Id"), false, output.m_Id, error) ||
                !ParseCanonicalSceneObjectId(
                    object.at("Owner"),
                    false,
                    output.m_OwnerId,
                    error) ||
                !ParseCanonicalSceneObjectId(
                    object.at("Parent"),
                    true,
                    output.m_ParentId,
                    error))
            {
                return false;
            }
            if (object.at("Type").GetType() != Ant::Json::ValueType::String ||
                object.at("Type").GetString().empty())
            {
                error = "component Type must be a non-empty string";
                return false;
            }
            output.m_TypeName = object.at("Type").GetString();
            if (!ParseUnsignedInteger(object.at("SiblingOrder"), output.m_SiblingOrder))
            {
                error = "component SiblingOrder must be an unsigned integer";
                return false;
            }
            if (object.at("Properties").GetType() != Ant::Json::ValueType::Array)
            {
                error = "component Properties must be an array";
                return false;
            }
            const auto& properties = object.at("Properties").GetArray();
            for (std::size_t index = 0; index < properties.size(); ++index)
            {
                ScenePropertyRecord property;
                if (!ParsePropertyRecord(
                        properties[index],
                        path + ".Properties[" + std::to_string(index) + "]",
                        property,
                        error))
                {
                    return false;
                }
                output.m_Properties.push_back(std::move(property));
            }
            FillRecordSource(
                output.m_Source,
                value,
                path,
                {"Id", "Owner", "Parent", "Properties", "SiblingOrder", "Type"});
            return true;
        }

        [[nodiscard]] bool ParseActorRecord(
            const Ant::Json::Value& value,
            std::string path,
            SceneActorRecord& output,
            std::string& error)
        {
            if (value.GetType() != Ant::Json::ValueType::Object)
            {
                error = "actor record must be an object";
                return false;
            }
            std::string unexpected;
            if (!HasExactFields(
                    value.GetObject(),
                    {"Components", "Id", "Label", "Properties", "RootComponent", "Type"},
                    unexpected, {"EditorFolder"}))
            {
                error = "actor record has a missing or unknown field: " + unexpected;
                return false;
            }
            const auto& object = value.GetObject();
            if (!ParseCanonicalSceneObjectId(object.at("Id"), false, output.m_Id, error) ||
                !ParseCanonicalSceneObjectId(
                    object.at("RootComponent"),
                    true,
                    output.m_RootComponentId,
                    error))
            {
                return false;
            }
            if (object.at("Type").GetType() != Ant::Json::ValueType::String ||
                object.at("Type").GetString().empty() ||
                object.at("Label").GetType() != Ant::Json::ValueType::String)
            {
                error = "actor Type and Label must be strings";
                return false;
            }
            output.m_TypeName = object.at("Type").GetString();
            output.m_Label = object.at("Label").GetString();
            if (const auto* folder=FindField(object,"EditorFolder"))
            {
                if (folder->GetType()!=Ant::Json::ValueType::String)
                {
                    error="EditorFolder must be a string";
                    return false;
                }
                output.m_EditorFolder=folder->GetString();
            }
            if (object.at("Properties").GetType() != Ant::Json::ValueType::Array ||
                object.at("Components").GetType() != Ant::Json::ValueType::Array)
            {
                error = "actor Properties and Components must be arrays";
                return false;
            }
            const auto& properties = object.at("Properties").GetArray();
            for (std::size_t index = 0; index < properties.size(); ++index)
            {
                ScenePropertyRecord property;
                if (!ParsePropertyRecord(
                        properties[index],
                        path + ".Properties[" + std::to_string(index) + "]",
                        property,
                        error))
                {
                    return false;
                }
                output.m_Properties.push_back(std::move(property));
            }
            const auto& components = object.at("Components").GetArray();
            for (std::size_t index = 0; index < components.size(); ++index)
            {
                SceneComponentRecord component;
                if (!ParseComponentRecord(
                        components[index],
                        path + ".Components[" + std::to_string(index) + "]",
                        component,
                        error))
                {
                    return false;
                }
                output.m_Components.push_back(std::move(component));
            }
            FillRecordSource(
                output.m_Source,
                value,
                path,
                {"Components", "Id", "Label", "Properties", "RootComponent", "Type"});
            return true;
        }

        [[nodiscard]] SceneMigrationResult ConvertCurrentV2(
            const ParsedSceneInput::State& state)
        {
            if (!state.m_V2Root.has_value() ||
                state.m_V2Root->GetType() != Ant::Json::ValueType::Object)
            {
                return Failure<SceneMigrationResult>(
                    SceneOperationStatus::ValidationFailed,
                    "scene v2 root must be an object");
            }

            const Ant::Json::Value& rootValue = *state.m_V2Root;
            const Ant::Json::Value::Object& root = rootValue.GetObject();
            std::string unexpected;
            const auto* instances = FindField(root, "PrefabInstances");
            const bool fieldsValid = HasExactFields(root,
                {"Actors", "ComponentOrder", "FileVersion", "SceneId"}, unexpected,
                {"PrefabInstances", "LegacyGameplayBindingDigest", "EditorFolders"});
            if (!fieldsValid)
            {
                return Failure<SceneMigrationResult>(
                    SceneOperationStatus::ValidationFailed,
                    "scene v2 root has a missing or unknown field: " + unexpected);
            }

            const Ant::Json::Value* fileVersion = FindField(root, "FileVersion");
            if (fileVersion == nullptr ||
                fileVersion->GetType() != Ant::Json::ValueType::Integer ||
                fileVersion->GetInteger() != 2)
            {
                return Failure<SceneMigrationResult>(
                    SceneOperationStatus::UnsupportedVersion,
                    "FileVersion must be the integer 2");
            }

            const Ant::Json::Value* sceneIdValue = FindField(root, "SceneId");
            if (sceneIdValue == nullptr ||
                sceneIdValue->GetType() != Ant::Json::ValueType::String)
            {
                return Failure<SceneMigrationResult>(
                    SceneOperationStatus::ValidationFailed,
                    "SceneId must be a canonical non-zero Guid string");
            }
            const Ant::Result<Ant::Guid, std::string> sceneId =
                Ant::Guid::Parse(sceneIdValue->GetString());
            if (!sceneId.HasValue() || sceneId.GetValue().IsZero() ||
                sceneId.GetValue().ToString() != sceneIdValue->GetString())
            {
                return Failure<SceneMigrationResult>(
                    SceneOperationStatus::ValidationFailed,
                    "SceneId must be a canonical non-zero Guid string");
            }

            const Ant::Json::Value* actors = FindField(root, "Actors");
            if (actors == nullptr || actors->GetType() != Ant::Json::ValueType::Array)
            {
                return Failure<SceneMigrationResult>(
                    SceneOperationStatus::ValidationFailed,
                    "Actors must be an array");
            }
            const Ant::Json::Value* componentOrder = FindField(root, "ComponentOrder");
            if (componentOrder == nullptr ||
                componentOrder->GetType() != Ant::Json::ValueType::Array)
            {
                return Failure<SceneMigrationResult>(
                    SceneOperationStatus::ValidationFailed,
                    "ComponentOrder must be an array");
            }

            SceneDocument document;
            document.m_SceneId = sceneId.GetValue();
            if (const auto* folders=FindField(root,"EditorFolders"))
            {
                if (folders->GetType()!=Ant::Json::ValueType::Object)
                    return Failure<SceneMigrationResult>(SceneOperationStatus::ValidationFailed,
                        "$.EditorFolders must map folder paths to RGB values");
                for (const auto& [path,value]:folders->GetObject())
                {
                    const auto rgb=value.ReadInt();
                    if (!IsValidEditorFolderPath(path) || !rgb || rgb.GetValue()<0 || rgb.GetValue()>0xffffff)
                        return Failure<SceneMigrationResult>(SceneOperationStatus::ValidationFailed,
                            "$.EditorFolders contains an invalid path or RGB value");
                    document.m_EditorFolders.emplace(path,static_cast<std::uint32_t>(rgb.GetValue()));
                }
            }
            if (const auto* digest = FindField(root, "LegacyGameplayBindingDigest"))
            {
                if (digest->GetType() != Ant::Json::ValueType::String ||
                    !ValidGameplayBindingDigest(digest->GetString()))
                    return Failure<SceneMigrationResult>(SceneOperationStatus::ValidationFailed,
                        "$.LegacyGameplayBindingDigest must be a lowercase SHA-256 digest");
                document.m_LegacyGameplayBindingDigest = digest->GetString();
            }
            document.m_SourceName = state.m_SourceName;
            document.m_Source.m_RecordSpan = rootValue.GetSourceSpan();
            document.m_Source.m_Fields.emplace(
                "Actors",
                MakeFieldSource(rootValue, "Actors", "$.Actors"));
            document.m_Source.m_Fields.emplace(
                "ComponentOrder",
                MakeFieldSource(rootValue, "ComponentOrder", "$.ComponentOrder"));
            document.m_Source.m_Fields.emplace(
                "FileVersion",
                MakeFieldSource(rootValue, "FileVersion", "$.FileVersion"));
            document.m_Source.m_Fields.emplace(
                "SceneId",
                MakeFieldSource(rootValue, "SceneId", "$.SceneId"));

            for (std::size_t index = 0; index < actors->GetArray().size(); ++index)
            {
                SceneActorRecord actor;
                std::string error;
                if (!ParseActorRecord(
                        actors->GetArray()[index],
                        "$.Actors[" + std::to_string(index) + "]",
                        actor,
                        error))
                {
                    return Failure<SceneMigrationResult>(
                        SceneOperationStatus::ValidationFailed,
                        std::move(error));
                }
                document.m_Actors.push_back(std::move(actor));
            }

            std::set<Ant::Scene::SceneObjectId> seenComponents;
            for (const Ant::Json::Value& value : componentOrder->GetArray())
            {
                if (value.GetType() != Ant::Json::ValueType::String)
                {
                    return Failure<SceneMigrationResult>(
                        SceneOperationStatus::ValidationFailed,
                        "ComponentOrder entries must be SceneObjectId strings");
                }
                const auto id = Ant::Scene::SceneObjectId::Parse(value.GetString());
                if (!id.HasValue() || id.GetValue().ToString() != value.GetString() ||
                    !seenComponents.insert(id.GetValue()).second)
                {
                    return Failure<SceneMigrationResult>(
                        SceneOperationStatus::ValidationFailed,
                        "ComponentOrder contains an invalid or duplicate id");
                }
                document.m_ComponentOrder.push_back(id.GetValue());
            }

            if (instances)
            {
                const auto prefabs = ParsePrefabInstances(*instances, document);
                if (!prefabs)
                {
                    const auto& position = instances->GetSourceSpan().m_Begin;
                    return Failure<SceneMigrationResult>(SceneOperationStatus::ValidationFailed,
                        prefabs.GetError(), position.m_Line, position.m_Column,
                        SerializationDiagnosticCode::InvalidValue, SerializationDiagnosticPhase::Validate,
                        document.m_SourceName, "$.PrefabInstances");
                }
            }

            try
            {
                return SceneMigrationResult::SuccessInPlace(document);
            }
            catch (const std::bad_alloc&)
            {
                return Failure<SceneMigrationResult>(
                    SceneOperationStatus::AllocationFailed,
                    "scene migration allocation failed");
            }
        }

        [[nodiscard]] bool IsTypeOrDerivedFrom(
            const Ant::Reflection::TypeRegistry& registry,
            const Ant::Reflection::TypeInfo& type,
            Ant::Reflection::TypeId expectedBase) noexcept
        {
            const Ant::Reflection::TypeInfo* current = &type;
            std::size_t depth = 0;
            while (current != nullptr && depth <= registry.GetTypes().size())
            {
                if (current->GetId() == expectedBase)
                {
                    return true;
                }
                const std::optional<Ant::Reflection::TypeId> base =
                    current->GetBaseType();
                current = base.has_value() ? registry.FindType(*base) : nullptr;
                ++depth;
            }
            return false;
        }

        [[nodiscard]] bool CollectSerializableProperties(
            const Ant::Reflection::TypeRegistry& registry,
            const Ant::Reflection::TypeInfo& type,
            std::vector<const Ant::Reflection::PropertyInfo*>& output,
            std::string& error)
        {
            std::vector<const Ant::Reflection::TypeInfo*> hierarchy(
                std::size_t{0});
            const Ant::Reflection::TypeInfo* current = &type;
            while (current != nullptr)
            {
                if (std::find(hierarchy.begin(), hierarchy.end(), current) !=
                    hierarchy.end())
                {
                    error = "reflected type inheritance contains a cycle";
                    return false;
                }
                hierarchy.push_back(current);
                const std::optional<Ant::Reflection::TypeId> base =
                    current->GetBaseType();
                current = base.has_value() ? registry.FindType(*base) : nullptr;
                if (base.has_value() && current == nullptr)
                {
                    error = "reflected type has an unresolved base type";
                    return false;
                }
            }

            for (auto typeIt = hierarchy.rbegin(); typeIt != hierarchy.rend();
                 ++typeIt)
            {
                for (const Ant::Reflection::PropertyInfo& property :
                     (*typeIt)->GetProperties())
                {
                    if (property.HasFlag(
                            Ant::Reflection::PropertyFlags::Serializable))
                    {
                        output.push_back(&property);
                    }
                }
            }
            return true;
        }

        struct SceneValidationIssue final
        {
            SerializationDiagnosticCode m_Code =
                SerializationDiagnosticCode::Unspecified;
            std::string m_FieldPath;
            Ant::Scene::SceneObjectId m_ObjectId;
            std::string m_TypeName;
            std::string m_PropertyName;
            std::size_t m_Line = 0;
            std::size_t m_Column = 0;
        };

        void SetValidationIssue(
            SceneValidationIssue* issue,
            SerializationDiagnosticCode code,
            std::string fieldPath,
            Ant::Scene::SceneObjectId objectId,
            std::string_view typeName = {},
            std::string_view propertyName = {},
            std::size_t line = 0,
            std::size_t column = 0)
        {
            if (issue == nullptr)
            {
                return;
            }
            issue->m_Code = code;
            issue->m_FieldPath = std::move(fieldPath);
            issue->m_ObjectId = objectId;
            issue->m_TypeName = std::string(typeName);
            issue->m_PropertyName = std::string(propertyName);
            issue->m_Line = line;
            issue->m_Column = column;
        }

        [[nodiscard]] std::string IndexedPropertyPath(
            std::string_view ownerPath,
            std::size_t propertyIndex,
            std::string_view field = {})
        {
            if (ownerPath.empty())
            {
                return {};
            }
            std::string path(ownerPath);
            path.append(".Properties[");
            path.append(std::to_string(propertyIndex));
            path.push_back(']');
            if (!field.empty())
            {
                path.push_back('.');
                path.append(field);
            }
            return path;
        }

        void NormalizeNullAssetReference(Ant::Reflection::PropertyValue& value)
        {
            // Runtime reflection and legacy text use the AssetReference spelling "None".
            // The v2 DTO represents the same null reference with an empty value.
            if (value.GetType() == Ant::Reflection::PropertyValueType::AssetReference &&
                value.AsAssetReference().m_Path == "None")
            {
                value = Ant::Reflection::PropertyValue::FromAssetReference({});
            }
        }

        [[nodiscard]] bool ValidateAndCanonicalizeProperties(
            const Ant::Reflection::TypeRegistry& registry,
            const Ant::Reflection::TypeInfo& type,
            std::vector<ScenePropertyRecord>& records,
            std::string& error,
            SceneValidationIssue* issue = nullptr,
            Ant::Scene::SceneObjectId ownerId = {},
            std::string_view ownerPath = {},
            bool useComponentDefaults = false)
        {
            std::vector<const Ant::Reflection::PropertyInfo*> descriptors(
                std::size_t{0});
            if (!CollectSerializableProperties(
                    registry,
                    type,
                    descriptors,
                    error))
            {
                return false;
            }
            if (useComponentDefaults && records.size() < descriptors.size())
            {
                Ant::UniquePtr<Ant::Scene::ActorComponent> defaults;
                for (const auto* field : descriptors)
                {
                    if (!field->HasFlag(Ant::Reflection::PropertyFlags::DefaultIfMissing) ||
                        std::ranges::any_of(records, [&](const auto& row) { return row.m_Name == field->GetName(); }))
                        continue;
                    if (!defaults) defaults = Ant::Scene::CreateDetachedComponentForSceneLoad(registry, type.GetName());
                    if (!defaults) { error = "missing default factory for " + type.GetName(); return false; }
                    auto initial = field->GetValue(defaults.Get());
                    if (!initial.m_bSuccess) { error = initial.m_Message; return false; }
                    records.push_back({field->GetName(), field->GetValueType(), std::move(initial.m_Value), {}});
                }
            }
            if (records.size() != descriptors.size())
            {
                error = "serialized property set is incomplete or contains extras";
                SetValidationIssue(
                    issue,
                    SerializationDiagnosticCode::MissingProperty,
                    ownerPath.empty()
                        ? std::string{}
                        : std::string(ownerPath) + ".Properties",
                    ownerId,
                    type.GetName());
                return false;
            }

            std::set<std::string, std::less<>> seen;
            for (std::size_t recordIndex = 0;
                 recordIndex < records.size();
                 ++recordIndex)
            {
                ScenePropertyRecord& record = records[recordIndex];
                NormalizeNullAssetReference(record.m_Value);
                if (!seen.insert(record.m_Name).second)
                {
                    error = "serialized property name is duplicated: " +
                        record.m_Name;
                    SetValidationIssue(
                        issue,
                        SerializationDiagnosticCode::DuplicateProperty,
                        IndexedPropertyPath(ownerPath, recordIndex, "Name"),
                        ownerId,
                        type.GetName(),
                        record.m_Name);
                    return false;
                }
                const auto descriptor = std::find_if(
                    descriptors.begin(),
                    descriptors.end(),
                    [&record](const Ant::Reflection::PropertyInfo* property)
                    {
                        return property->GetName() == record.m_Name;
                    });
                if (descriptor == descriptors.end())
                {
                    error = "serialized property is unknown or non-Serializable: " +
                        record.m_Name;
                    SetValidationIssue(
                        issue,
                        SerializationDiagnosticCode::UnknownProperty,
                        IndexedPropertyPath(ownerPath, recordIndex, "Name"),
                        ownerId,
                        type.GetName(),
                        record.m_Name);
                    return false;
                }
                const Ant::Reflection::PropertyInfo& property = **descriptor;
                if (record.m_DeclaredType != property.GetValueType() ||
                    record.m_Value.GetType() != property.GetValueType())
                {
                    error = "serialized property declared type does not match schema: " +
                        record.m_Name;
                    SetValidationIssue(
                        issue,
                        SerializationDiagnosticCode::PropertyTypeMismatch,
                        IndexedPropertyPath(ownerPath, recordIndex, "Type"),
                        ownerId,
                        type.GetName(),
                        record.m_Name);
                    return false;
                }
                if (property.GetValueType() ==
                        Ant::Reflection::PropertyValueType::None ||
                    property.GetValueType() ==
                        Ant::Reflection::PropertyValueType::Unsupported ||
                    !property.HasGetter() || !property.HasSetter())
                {
                    error = "Serializable property does not satisfy the writable schema: " +
                        record.m_Name;
                    SetValidationIssue(
                        issue,
                        SerializationDiagnosticCode::InvalidValue,
                        IndexedPropertyPath(ownerPath, recordIndex),
                        ownerId,
                        type.GetName(),
                        record.m_Name);
                    return false;
                }
                const bool bSceneObjectReference = property.GetValueType() ==
                    Ant::Reflection::PropertyValueType::SceneObjectReference;
                if (bSceneObjectReference)
                {
                    if (!property.GetSceneObjectReferenceMetadata().has_value() ||
                        !property.HasPreparedSceneObjectReferenceAccess())
                    {
                        error = "Serializable scene reference lacks Task 4 metadata: " +
                            record.m_Name;
                        SetValidationIssue(
                            issue,
                            SerializationDiagnosticCode::InvalidValue,
                            IndexedPropertyPath(ownerPath, recordIndex),
                            ownerId,
                            type.GetName(),
                            record.m_Name);
                        return false;
                    }
                }
                else if (!property.HasPreparedStagedWrite())
                {
                    error = "Serializable property lacks a prepared staged write: " +
                        record.m_Name;
                    SetValidationIssue(
                        issue,
                        SerializationDiagnosticCode::InvalidValue,
                        IndexedPropertyPath(ownerPath, recordIndex),
                        ownerId,
                        type.GetName(),
                        record.m_Name);
                    return false;
                }
                const Ant::Reflection::PropertyValidationResult domain =
                    property.ValidateValueDomain(record.m_Value);
                if (!domain.m_bSuccess)
                {
                    error = "serialized property failed value-domain validation: " +
                        record.m_Name;
                    const bool bRequiredReferenceNull =
                        bSceneObjectReference &&
                        property.GetSceneObjectReferenceMetadata()->IsRequired() &&
                        record.m_Value.AsSceneObjectReference().m_Id.IsZero();
                    SetValidationIssue(
                        issue,
                        bRequiredReferenceNull
                            ? SerializationDiagnosticCode::RequiredReferenceNull
                            : SerializationDiagnosticCode::InvalidValue,
                        IndexedPropertyPath(ownerPath, recordIndex, "Value"),
                        ownerId,
                        type.GetName(),
                        record.m_Name);
                    return false;
                }
            }

            std::vector<ScenePropertyRecord> canonical(std::size_t{0});
            canonical.reserve(records.size());
            for (const Ant::Reflection::PropertyInfo* descriptor : descriptors)
            {
                const auto record = std::find_if(
                    records.begin(),
                    records.end(),
                    [descriptor](const ScenePropertyRecord& value)
                    {
                        return value.m_Name == descriptor->GetName();
                    });
                if (record == records.end())
                {
                    error = "serialized property is missing: " +
                        descriptor->GetName();
                    SetValidationIssue(
                        issue,
                        SerializationDiagnosticCode::MissingProperty,
                        ownerPath.empty()
                            ? std::string{}
                            : std::string(ownerPath) + ".Properties",
                        ownerId,
                        type.GetName(),
                        descriptor->GetName());
                    return false;
                }
                canonical.push_back(*record);
            }
            records.swap(canonical);
            return true;
        }

        [[nodiscard]] bool ValidateActorRecord(
            SceneActorRecord& actor,
            SceneValidationServices services,
            std::string& error,
            SceneValidationIssue* issue,
            std::string_view actorPath)
        {
            const auto& folder=actor.m_EditorFolder;
            if (!folder.empty() && !IsValidEditorFolderPath(folder))
            {
                error="Use slash-separated folder names without empty segments, dot paths or surrounding spaces";
                return false;
            }
            const Ant::Scene::ActorTypeDescriptor* catalogType =
                services.m_ActorTypeCatalog->FindType(actor.m_TypeName);
            const Ant::Reflection::TypeInfo* reflectedType =
                services.m_TypeRegistry->FindType(actor.m_TypeName);
            const Ant::Reflection::TypeInfo* actorBase =
                services.m_TypeRegistry->FindType("Actor");
            if (catalogType == nullptr || reflectedType == nullptr ||
                actorBase == nullptr ||
                catalogType->GetReflectedTypeName() != actor.m_TypeName ||
                catalogType->GetTypeId() != reflectedType->GetId() ||
                !reflectedType->IsConstructible() ||
                !IsTypeOrDerivedFrom(
                    *services.m_TypeRegistry,
                    *reflectedType,
                    actorBase->GetId()))
            {
                error = "Actor type is not an exact constructible catalog type: " +
                    actor.m_TypeName;
                SetValidationIssue(
                    issue,
                    catalogType == nullptr || reflectedType == nullptr
                        ? SerializationDiagnosticCode::UnknownType
                        : SerializationDiagnosticCode::WrongDynamicType,
                    std::string(actorPath) + ".Type",
                    actor.m_Id,
                    actor.m_TypeName);
                return false;
            }
            if (!ValidateAndCanonicalizeProperties(
                    *services.m_TypeRegistry,
                    *reflectedType,
                    actor.m_Properties,
                    error,
                    issue,
                    actor.m_Id,
                    actorPath))
            {
                return false;
            }
            return true;
        }

        [[nodiscard]] bool ValidateComponentRecord(
            SceneComponentRecord& component,
            SceneValidationServices services,
            bool& bSceneComponent,
            std::string& error,
            SceneValidationIssue* issue,
            std::string_view componentPath)
        {
            const Ant::Reflection::TypeInfo* reflectedType =
                services.m_TypeRegistry->FindType(component.m_TypeName);
            const Ant::Scene::SceneComponentTypeDescriptor* descriptor =
                Ant::Scene::FindSceneComponentTypeDescriptor(
                    *services.m_TypeRegistry,
                    component.m_TypeName);
            const Ant::Reflection::TypeInfo* componentBase =
                services.m_TypeRegistry->FindType("ActorComponent");
            const Ant::Reflection::TypeInfo* sceneComponentBase =
                services.m_TypeRegistry->FindType("SceneComponent");
            if (reflectedType == nullptr || descriptor == nullptr ||
                componentBase == nullptr || sceneComponentBase == nullptr ||
                descriptor->GetReflectedTypeName() != component.m_TypeName ||
                descriptor->GetTypeId() != reflectedType->GetId() ||
                !reflectedType->IsConstructible() ||
                !IsTypeOrDerivedFrom(
                    *services.m_TypeRegistry,
                    *reflectedType,
                    componentBase->GetId()))
            {
                error =
                    "Component type is not an exact constructible catalog type: " +
                    component.m_TypeName;
                SetValidationIssue(
                    issue,
                    reflectedType == nullptr || descriptor == nullptr
                        ? SerializationDiagnosticCode::UnknownType
                        : SerializationDiagnosticCode::WrongDynamicType,
                    std::string(componentPath) + ".Type",
                    component.m_Id,
                    component.m_TypeName);
                return false;
            }
            bSceneComponent = IsTypeOrDerivedFrom(
                *services.m_TypeRegistry,
                *reflectedType,
                sceneComponentBase->GetId());
            return ValidateAndCanonicalizeProperties(
                *services.m_TypeRegistry,
                *reflectedType,
                component.m_Properties,
                error,
                issue,
                component.m_Id,
                componentPath,
                true);
        }

        struct ComponentValidationEntry final
        {
            SceneComponentRecord* m_Record = nullptr;
            SceneActorRecord* m_Owner = nullptr;
            std::size_t m_OwnerIndex = 0;
            std::size_t m_ComponentIndex = 0;
            bool m_bSceneComponent = false;
        };

        struct ReferenceTargetValidationEntry final
        {
            Ant::Reflection::SceneObjectReferenceKind m_Kind =
                Ant::Reflection::SceneObjectReferenceKind::Actor;
            const Ant::Reflection::TypeInfo* m_Type = nullptr;
        };

        [[nodiscard]] bool ValidateAndNormalizeObjectReferences(
            SceneDocument& document,
            const Ant::Reflection::TypeRegistry& registry,
            const std::map<
                Ant::Scene::SceneObjectId,
                ReferenceTargetValidationEntry>& targets,
            const Ant::Reflection::TypeInfo& ownerType,
            Ant::Scene::SceneObjectId ownerId,
            std::string_view ownerPath,
            std::vector<ScenePropertyRecord>& properties,
            std::string& error,
            SceneValidationIssue* issue)
        {
            const Ant::Reflection::TypeInfo* actorBase =
                registry.FindType("Actor");
            const Ant::Reflection::TypeInfo* componentBase =
                registry.FindType("ActorComponent");
            if (actorBase == nullptr || componentBase == nullptr)
            {
                error = "scene reference kind bases are unavailable";
                SetValidationIssue(
                    issue,
                    SerializationDiagnosticCode::ReferenceTypeMismatch,
                    std::string(ownerPath),
                    ownerId,
                    ownerType.GetName());
                return false;
            }

            for (std::size_t propertyIndex = 0;
                 propertyIndex < properties.size();
                 ++propertyIndex)
            {
                ScenePropertyRecord& record = properties[propertyIndex];
                if (record.m_DeclaredType !=
                    Ant::Reflection::PropertyValueType::SceneObjectReference)
                {
                    continue;
                }
                const Ant::Reflection::PropertyInfo* property =
                    ownerType.FindPropertyRecursive(registry, record.m_Name);
                if (property == nullptr ||
                    !property->GetSceneObjectReferenceMetadata().has_value())
                {
                    error = "validated scene reference descriptor disappeared: " +
                        record.m_Name;
                    SetValidationIssue(
                        issue,
                        SerializationDiagnosticCode::UnknownProperty,
                        IndexedPropertyPath(ownerPath, propertyIndex),
                        ownerId,
                        ownerType.GetName(),
                        record.m_Name);
                    return false;
                }
                const Ant::Reflection::SceneObjectReferenceMetadata& metadata =
                    *property->GetSceneObjectReferenceMetadata();
                const Ant::Reflection::TypeInfo* kindBase =
                    metadata.GetKind() ==
                            Ant::Reflection::SceneObjectReferenceKind::Actor
                        ? actorBase
                        : componentBase;
                const std::string& expectedName =
                    metadata.GetExpectedReflectedTypeName();
                const Ant::Reflection::TypeInfo* expectedType =
                    expectedName.empty() ? nullptr : registry.FindType(expectedName);
                if ((!expectedName.empty() && expectedType == nullptr) ||
                    (expectedType != nullptr &&
                     !IsTypeOrDerivedFrom(
                         registry,
                         *expectedType,
                         kindBase->GetId())))
                {
                    error = "scene reference expected type is incompatible with its kind: " +
                        record.m_Name;
                    SetValidationIssue(
                        issue,
                        SerializationDiagnosticCode::ReferenceTypeMismatch,
                        IndexedPropertyPath(ownerPath, propertyIndex, "Value"),
                        ownerId,
                        ownerType.GetName(),
                        record.m_Name);
                    return false;
                }

                const Ant::Scene::SceneObjectId targetId =
                    record.m_Value.AsSceneObjectReference().m_Id;
                if (targetId.IsZero())
                {
                    if (metadata.IsRequired())
                    {
                        error = "required scene reference is null: " +
                            record.m_Name;
                        SetValidationIssue(
                            issue,
                            SerializationDiagnosticCode::RequiredReferenceNull,
                            IndexedPropertyPath(
                                ownerPath,
                                propertyIndex,
                                "Value"),
                            ownerId,
                            ownerType.GetName(),
                            record.m_Name);
                        return false;
                    }
                    continue;
                }

                const auto target = targets.find(targetId);
                if (target == targets.end())
                {
                    if (metadata.IsRequired())
                    {
                        error = "required scene reference target was not found: " +
                            record.m_Name;
                        SetValidationIssue(
                            issue,
                            SerializationDiagnosticCode::ReferenceNotFound,
                            IndexedPropertyPath(
                                ownerPath,
                                propertyIndex,
                                "Value"),
                            ownerId,
                            ownerType.GetName(),
                            record.m_Name);
                        return false;
                    }
                    record.m_Value =
                        Ant::Reflection::PropertyValue::FromSceneObjectReference({});
                    document.m_bNormalized = true;
                    document.m_bRequiresV2Save = true;
                    try
                    {
                        std::string fieldPath(ownerPath);
                        fieldPath.append(".Properties[");
                        fieldPath.append(std::to_string(propertyIndex));
                        fieldPath.append("].Value");
                        document.m_Diagnostics.AddWarning(
                            SerializationDiagnostic{
                                .m_Severity =
                                    SerializationDiagnosticSeverity::Warning,
                                .m_Code = SerializationDiagnosticCode::
                                    ReferenceNotFound,
                                .m_Phase =
                                    SerializationDiagnosticPhase::Validate,
                                .m_SourceName = document.m_SourceName,
                                .m_FilePath = document.m_SourceName,
                                .m_FieldPath = std::move(fieldPath),
                                .m_CanonicalObjectId = ownerId,
                                .m_TypeName = ownerType.GetName(),
                                .m_PropertyName = record.m_Name,
                                .m_Message =
                                    "optional scene reference target was not found and was normalized to null",
                            });
                    }
                    catch (const std::bad_alloc&)
                    {
                        document.m_Diagnostics.AddDroppedDiagnostics();
                    }
                    continue;
                }
                if (target->second.m_Kind != metadata.GetKind())
                {
                    error = "scene reference target kind does not match metadata: " +
                        record.m_Name;
                    SetValidationIssue(
                        issue,
                        SerializationDiagnosticCode::ReferenceKindMismatch,
                        IndexedPropertyPath(ownerPath, propertyIndex, "Value"),
                        ownerId,
                        ownerType.GetName(),
                        record.m_Name);
                    return false;
                }
                if (expectedType != nullptr &&
                    (target->second.m_Type == nullptr ||
                     !IsTypeOrDerivedFrom(
                         registry,
                         *target->second.m_Type,
                         expectedType->GetId())))
                {
                    error = "scene reference target reflected type is incompatible: " +
                        record.m_Name;
                    SetValidationIssue(
                        issue,
                        SerializationDiagnosticCode::ReferenceTypeMismatch,
                        IndexedPropertyPath(ownerPath, propertyIndex, "Value"),
                        ownerId,
                        ownerType.GetName(),
                        record.m_Name);
                    return false;
                }
            }
            return true;
        }

        [[nodiscard]] bool ValidateDocumentBoxColliders(
            const std::map<Ant::Scene::SceneObjectId, ComponentValidationEntry>& components,
            std::string& error,
            SceneValidationIssue* issue)
        {
            using namespace Ant::Scene;
            using Ant::Math::Matrix4x4;
            using Ant::Math::Vector3;
            std::map<SceneObjectId, Matrix4x4> worldMatrices;
            std::vector<const SceneComponentRecord*> ancestors;
            // The graph is already checked for valid parent links and cycles.
            const auto worldMatrix = [&](SceneObjectId target) -> std::optional<Matrix4x4> {
                ancestors.clear();
                auto current = target;
                auto matrix = Matrix4x4::Identity();
                while (current.IsValid())
                {
                    const auto cached = worldMatrices.find(current);
                    if (cached != worldMatrices.end())
                    {
                        matrix = cached->second;
                        break;
                    }
                    const auto* record = components.at(current).m_Record;
                    ancestors.push_back(record);
                    current = record->m_ParentId;
                }
                for (auto node = ancestors.rbegin(); node != ancestors.rend(); ++node)
                {
                    const auto& record = **node;
                    const auto transform = std::ranges::find(record.m_Properties, "RelativeTransform",
                        &ScenePropertyRecord::m_Name);
                    if (transform == record.m_Properties.end() ||
                        transform->m_Value.GetType() != Ant::Reflection::PropertyValueType::Transform)
                        return std::nullopt;
                    const auto relative = transform->m_Value.AsTransform().ToMatrixWithScale();
                    matrix = record.m_ParentId.IsValid() ? relative * matrix : relative;
                    worldMatrices.emplace(record.m_Id, matrix);
                }
                return matrix;
            };
            for (const auto& [id, entry] : components)
            {
                const auto& component = *entry.m_Record;
                if (component.m_TypeName != "BoxColliderComponent")
                    continue;
                const auto property = [&](std::string_view name) -> const Ant::Reflection::PropertyValue& {
                    return std::ranges::find(component.m_Properties, name, &ScenePropertyRecord::m_Name)->m_Value;
                };
                const BoxColliderSettings settings{
                    .m_Center = property("Center").AsVector3(),
                    .m_HalfExtents = property("HalfExtents").AsVector3(),
                    .m_Kind = static_cast<CollisionKind>(property("Kind").AsInt64()),
                    .m_Space = static_cast<BoxColliderSpace>(property("CoordinateSpace").AsInt64()),
                };
                const bool legacy = settings.m_Space == BoxColliderSpace::LegacyWorldAxes;
                std::string_view geometryError = "could not read RelativeTransform on the component or its parents";
                if (const auto matrix = worldMatrix(legacy ? entry.m_Owner->m_RootComponentId : id))
                {
                    const auto geometry = ResolveBoxCollider(settings, *matrix,
                        legacy ? std::optional{Vector3(matrix->At(3, 0), matrix->At(3, 1), matrix->At(3, 2))}
                               : std::nullopt);
                    if (geometry)
                        continue;
                    geometryError = geometry.GetError();
                }
                error = FormatBoxColliderDiagnostic(entry.m_Owner->m_Id, id, geometryError);
                SetValidationIssue(issue, SerializationDiagnosticCode::InvalidValue,
                    "$.Actors[" + std::to_string(entry.m_OwnerIndex) + "].Components[" +
                    std::to_string(entry.m_ComponentIndex) + "].Properties",
                    id, component.m_TypeName, "RelativeTransform");
                return false;
            }
            return true;
        }

        [[nodiscard]] bool ValidateDocumentGraph(
            SceneDocument& document,
            SceneValidationServices services,
            std::string& error,
            SceneValidationIssue* issue)
        {
            std::set<Ant::Scene::SceneObjectId> objectIds;
            for (std::size_t actorIndex = 0;
                 actorIndex < document.m_Actors.size();
                 ++actorIndex)
            {
                SceneActorRecord& actor = document.m_Actors[actorIndex];
                const std::string actorPath =
                    "$.Actors[" + std::to_string(actorIndex) + "]";
                if (actor.m_Id.IsZero() ||
                    actor.m_Id.GetGuid() == document.m_SceneId)
                {
                    error = "Actor ID is zero, duplicates another object, or equals SceneId";
                    SetValidationIssue(
                        issue,
                        SerializationDiagnosticCode::InvalidId,
                        actorPath + ".Id",
                        actor.m_Id,
                        actor.m_TypeName);
                    return false;
                }
                if (!objectIds.insert(actor.m_Id).second)
                {
                    error = "Actor ID is zero, duplicates another object, or equals SceneId";
                    SetValidationIssue(
                        issue,
                        SerializationDiagnosticCode::DuplicateId,
                        actorPath + ".Id",
                        actor.m_Id,
                        actor.m_TypeName);
                    return false;
                }
                if (!ValidateActorRecord(
                        actor,
                        services,
                        error,
                        issue,
                        actorPath))
                {
                    return false;
                }
            }

            std::map<Ant::Scene::SceneObjectId, ComponentValidationEntry>
                components;
            for (std::size_t actorIndex = 0;
                 actorIndex < document.m_Actors.size();
                 ++actorIndex)
            {
                SceneActorRecord& actor = document.m_Actors[actorIndex];
                for (std::size_t componentIndex = 0;
                     componentIndex < actor.m_Components.size();
                     ++componentIndex)
                {
                    SceneComponentRecord& component =
                        actor.m_Components[componentIndex];
                    const std::string componentPath =
                        "$.Actors[" + std::to_string(actorIndex) +
                        "].Components[" + std::to_string(componentIndex) + "]";
                    if (component.m_Id.IsZero() ||
                        component.m_Id.GetGuid() == document.m_SceneId)
                    {
                        error = "Component ID is zero, duplicates another object, or equals SceneId";
                        SetValidationIssue(
                            issue,
                            SerializationDiagnosticCode::InvalidId,
                            componentPath + ".Id",
                            component.m_Id,
                            component.m_TypeName);
                        return false;
                    }
                    if (!objectIds.insert(component.m_Id).second)
                    {
                        error = "Component ID is zero, duplicates another object, or equals SceneId";
                        SetValidationIssue(
                            issue,
                            SerializationDiagnosticCode::DuplicateId,
                            componentPath + ".Id",
                            component.m_Id,
                            component.m_TypeName);
                        return false;
                    }
                    if (component.m_OwnerId != actor.m_Id)
                    {
                        error = "Component Owner does not equal its containing Actor";
                        SetValidationIssue(
                            issue,
                            SerializationDiagnosticCode::MissingOwner,
                            componentPath + ".Owner",
                            component.m_Id,
                            component.m_TypeName,
                            "Owner");
                        return false;
                    }
                    bool bSceneComponent = false;
                    if (!ValidateComponentRecord(
                            component,
                            services,
                            bSceneComponent,
                            error,
                            issue,
                            componentPath))
                    {
                        return false;
                    }
                    components.emplace(
                        component.m_Id,
                        ComponentValidationEntry{
                            .m_Record = &component,
                            .m_Owner = &actor,
                            .m_OwnerIndex = actorIndex,
                            .m_ComponentIndex = componentIndex,
                            .m_bSceneComponent = bSceneComponent,
                        });
                }
            }

            if (document.m_ComponentOrder.size() != components.size())
            {
                error = "ComponentOrder must contain every Component exactly once";
                SetValidationIssue(
                    issue,
                    SerializationDiagnosticCode::InvalidComponentOrder,
                    "$.ComponentOrder",
                    {});
                return false;
            }
            std::set<Ant::Scene::SceneObjectId> orderedComponents;
            // Each Actor's projection of the global order must match its nested component order.
            std::vector<std::size_t> projectedCounts(document.m_Actors.size());
            std::vector<bool> badProjection(document.m_Actors.size());
            for (const Ant::Scene::SceneObjectId id : document.m_ComponentOrder)
            {
                const auto component = components.find(id);
                if (component == components.end() ||
                    !orderedComponents.insert(id).second)
                {
                    error = "ComponentOrder contains an unknown, Actor, or duplicate ID";
                    SetValidationIssue(
                        issue,
                        SerializationDiagnosticCode::InvalidComponentOrder,
                        "$.ComponentOrder",
                        id);
                    return false;
                }
                const auto& entry = component->second;
                if (entry.m_ComponentIndex != projectedCounts[entry.m_OwnerIndex]++)
                    badProjection[entry.m_OwnerIndex] = true;
            }
            for (std::size_t actorIndex = 0; actorIndex < document.m_Actors.size(); ++actorIndex)
            {
                if (badProjection[actorIndex])
                {
                    const auto& actor = document.m_Actors[actorIndex];
                    error = "ComponentOrder per-Actor projection does not match nested Component order";
                    SetValidationIssue(
                        issue,
                        SerializationDiagnosticCode::InvalidComponentOrder,
                        "$.ComponentOrder",
                        actor.m_Id,
                        actor.m_TypeName);
                    return false;
                }
            }

            std::map<
                Ant::Scene::SceneObjectId,
                std::set<std::uint64_t>>
                siblingOrders;
            for (SceneActorRecord& actor : document.m_Actors)
            {
                std::size_t sceneComponentCount = 0;
                for (const SceneComponentRecord& component : actor.m_Components)
                {
                    if (components.at(component.m_Id).m_bSceneComponent)
                    {
                        ++sceneComponentCount;
                    }
                }
                if (sceneComponentCount == 0)
                {
                    if (!actor.m_RootComponentId.IsZero())
                    {
                        error = "Actor without SceneComponents must have a null RootComponent";
                        return false;
                    }
                }
                else
                {
                    const auto root = components.find(actor.m_RootComponentId);
                    if (actor.m_RootComponentId.IsZero() ||
                        root == components.end() ||
                        root->second.m_Owner != &actor ||
                        !root->second.m_bSceneComponent ||
                        !root->second.m_Record->m_ParentId.IsZero())
                    {
                        error = "Actor RootComponent must name an owned parentless SceneComponent";
                        return false;
                    }
                }

                for (const SceneComponentRecord& component : actor.m_Components)
                {
                    const ComponentValidationEntry& entry =
                        components.at(component.m_Id);
                    if (!entry.m_bSceneComponent)
                    {
                        if (!component.m_ParentId.IsZero() ||
                            component.m_SiblingOrder != 0)
                        {
                            error = "non-Scene ActorComponent must have null Parent and SiblingOrder zero";
                            return false;
                        }
                        continue;
                    }
                    if (component.m_ParentId.IsZero())
                    {
                        if (component.m_SiblingOrder != 0)
                        {
                            error = "parentless SceneComponent must have SiblingOrder zero";
                            return false;
                        }
                        continue;
                    }
                    const auto parent = components.find(component.m_ParentId);
                    if (parent == components.end() ||
                        parent->second.m_Owner != &actor ||
                        !parent->second.m_bSceneComponent ||
                        component.m_ParentId == component.m_Id)
                    {
                        error = "Component Parent must name a different same-Actor SceneComponent";
                        return false;
                    }
                    if (!siblingOrders[component.m_ParentId]
                             .insert(component.m_SiblingOrder)
                             .second)
                    {
                        error = "Component siblings have a duplicate SiblingOrder";
                        return false;
                    }
                }
            }
            for (const auto& [parent, orders] : siblingOrders)
            {
                (void)parent;
                std::uint64_t expected = 0;
                for (const std::uint64_t order : orders)
                {
                    if (order != expected)
                    {
                        error = "Component sibling orders must be contiguous from zero";
                        return false;
                    }
                    ++expected;
                }
            }

            for (const auto& [id, entry] : components)
            {
                if (!entry.m_bSceneComponent)
                {
                    continue;
                }
                std::set<Ant::Scene::SceneObjectId> path;
                Ant::Scene::SceneObjectId current = id;
                while (!current.IsZero())
                {
                    if (!path.insert(current).second)
                    {
                        error = "Component attachment graph contains a cycle";
                        return false;
                    }
                    current = components.at(current).m_Record->m_ParentId;
                }
            }

            if (!ValidateDocumentBoxColliders(components, error, issue))
                return false;

            std::map<
                Ant::Scene::SceneObjectId,
                ReferenceTargetValidationEntry>
                referenceTargets;
            for (const SceneActorRecord& actor : document.m_Actors)
            {
                referenceTargets.emplace(
                    actor.m_Id,
                    ReferenceTargetValidationEntry{
                        .m_Kind =
                            Ant::Reflection::SceneObjectReferenceKind::Actor,
                        .m_Type = services.m_TypeRegistry->FindType(
                            actor.m_TypeName),
                    });
                for (const SceneComponentRecord& component : actor.m_Components)
                {
                    referenceTargets.emplace(
                        component.m_Id,
                        ReferenceTargetValidationEntry{
                            .m_Kind = Ant::Reflection::
                                SceneObjectReferenceKind::Component,
                            .m_Type = services.m_TypeRegistry->FindType(
                                component.m_TypeName),
                        });
                }
            }
            for (std::size_t actorIndex = 0;
                 actorIndex < document.m_Actors.size();
                 ++actorIndex)
            {
                SceneActorRecord& actor = document.m_Actors[actorIndex];
                const Ant::Reflection::TypeInfo* actorType =
                    services.m_TypeRegistry->FindType(actor.m_TypeName);
                if (actorType == nullptr ||
                    !ValidateAndNormalizeObjectReferences(
                        document,
                        *services.m_TypeRegistry,
                        referenceTargets,
                        *actorType,
                        actor.m_Id,
                        "$.Actors[" + std::to_string(actorIndex) + "]",
                        actor.m_Properties,
                        error,
                        issue))
                {
                    return false;
                }
                for (std::size_t componentIndex = 0;
                     componentIndex < actor.m_Components.size();
                     ++componentIndex)
                {
                    SceneComponentRecord& component =
                        actor.m_Components[componentIndex];
                    const Ant::Reflection::TypeInfo* componentType =
                        services.m_TypeRegistry->FindType(component.m_TypeName);
                    if (componentType == nullptr ||
                        !ValidateAndNormalizeObjectReferences(
                            document,
                            *services.m_TypeRegistry,
                            referenceTargets,
                            *componentType,
                            component.m_Id,
                            "$.Actors[" + std::to_string(actorIndex) +
                                "].Components[" +
                                std::to_string(componentIndex) + "]",
                            component.m_Properties,
                            error,
                            issue))
                    {
                        return false;
                    }
                }
            }
            return true;
        }

        [[nodiscard]] Ant::Json::Value ToJsonNumberArray(
            std::initializer_list<double> values)
        {
            Ant::Json::Value::Array output;
            output.reserve(values.size());
            for (const double value : values)
            {
                output.push_back(Ant::Json::Value::FromDouble(value));
            }
            return Ant::Json::Value::FromArray(std::move(output));
        }

        [[nodiscard]] Ant::Json::Value PropertyValueToJson(
            const Ant::Reflection::PropertyValue& value)
        {
            using Ant::Reflection::PropertyValueType;
            switch (value.GetType())
            {
            case PropertyValueType::Bool:
                return Ant::Json::Value::FromBool(value.AsBool());
            case PropertyValueType::Int64:
                return Ant::Json::Value::FromInt64(value.AsInt64());
            case PropertyValueType::UInt64:
                return Ant::Json::Value::FromUInt64(value.AsUInt64());
            case PropertyValueType::Float:
                return Ant::Json::Value::FromFloat(value.AsFloat());
            case PropertyValueType::Double:
                return Ant::Json::Value::FromDouble(value.AsDouble());
            case PropertyValueType::String:
                return Ant::Json::Value::FromString(value.AsString());
            case PropertyValueType::Vector2:
            {
                const Ant::Math::Vector2& vector = value.AsVector2();
                return ToJsonNumberArray({vector.X(), vector.Y()});
            }
            case PropertyValueType::Vector3:
            {
                const Ant::Math::Vector3& vector = value.AsVector3();
                return ToJsonNumberArray({vector.X(), vector.Y(), vector.Z()});
            }
            case PropertyValueType::Quaternion:
            {
                const Ant::Math::Quaternion& quaternion = value.AsQuaternion();
                return ToJsonNumberArray({
                    quaternion.X(), quaternion.Y(), quaternion.Z(), quaternion.W()});
            }
            case PropertyValueType::Transform:
            {
                const Ant::Math::Matrix4x4 matrix = value.AsTransform().ToMatrix();
                Ant::Json::Value::Array entries;
                entries.reserve(16);
                for (int row = 0; row < 4; ++row)
                {
                    for (int column = 0; column < 4; ++column)
                    {
                        entries.push_back(Ant::Json::Value::FromDouble(
                            matrix.At(row, column)));
                    }
                }
                Ant::Json::Value::Object object;
                object.emplace(
                    "Matrix",
                    Ant::Json::Value::FromArray(std::move(entries)));
                return Ant::Json::Value::FromObject(std::move(object));
            }
            case PropertyValueType::LinearColor:
            {
                const Ant::Math::LinearColor& color = value.AsLinearColor();
                Ant::Json::Value::Array entries;
                entries.reserve(4);
                entries.push_back(Ant::Json::Value::FromFloat(color.R()));
                entries.push_back(Ant::Json::Value::FromFloat(color.G()));
                entries.push_back(Ant::Json::Value::FromFloat(color.B()));
                entries.push_back(Ant::Json::Value::FromFloat(color.A()));
                return Ant::Json::Value::FromArray(std::move(entries));
            }
            case PropertyValueType::AssetReference:
                return value.AsAssetReference().m_Path.empty()
                    ? Ant::Json::Value::Null()
                    : Ant::Json::Value::FromString(
                          value.AsAssetReference().m_Path);
            case PropertyValueType::SceneObjectReference:
                return value.AsSceneObjectReference().m_Id.IsZero()
                    ? Ant::Json::Value::Null()
                    : Ant::Json::Value::FromString(
                          value.AsSceneObjectReference().m_Id.ToString());
            case PropertyValueType::None:
            case PropertyValueType::Unsupported:
                return Ant::Json::Value::Null();
            }
            return Ant::Json::Value::Null();
        }

        [[nodiscard]] Ant::Json::Value PropertyRecordToJson(
            const ScenePropertyRecord& property)
        {
            Ant::Json::Value::Object object;
            object.emplace(
                "Name",
                Ant::Json::Value::FromString(property.m_Name));
            object.emplace(
                "Type",
                Ant::Json::Value::FromString(std::string(
                    PropertyValueTypeName(property.m_DeclaredType))));
            object.emplace("Value", PropertyValueToJson(property.m_Value));
            return Ant::Json::Value::FromObject(std::move(object));
        }

        [[nodiscard]] Ant::Json::Value ActorRecordToJson(
            const SceneActorRecord& actor)
        {
            Ant::Json::Value::Array properties;
            properties.reserve(actor.m_Properties.size());
            for (const ScenePropertyRecord& property : actor.m_Properties)
            {
                properties.push_back(PropertyRecordToJson(property));
            }

            Ant::Json::Value::Array components;
            components.reserve(actor.m_Components.size());
            for (const SceneComponentRecord& component : actor.m_Components)
            {
                Ant::Json::Value::Array componentProperties;
                componentProperties.reserve(component.m_Properties.size());
                for (const ScenePropertyRecord& property : component.m_Properties)
                {
                    componentProperties.push_back(PropertyRecordToJson(property));
                }
                Ant::Json::Value::Object componentObject;
                componentObject.emplace(
                    "Id",
                    Ant::Json::Value::FromString(component.m_Id.ToString()));
                componentObject.emplace(
                    "Owner",
                    Ant::Json::Value::FromString(component.m_OwnerId.ToString()));
                componentObject.emplace(
                    "Parent",
                    component.m_ParentId.IsZero()
                        ? Ant::Json::Value::Null()
                        : Ant::Json::Value::FromString(
                              component.m_ParentId.ToString()));
                componentObject.emplace(
                    "Properties",
                    Ant::Json::Value::FromArray(std::move(componentProperties)));
                componentObject.emplace(
                    "SiblingOrder",
                    Ant::Json::Value::FromUInt64(component.m_SiblingOrder));
                componentObject.emplace(
                    "Type",
                    Ant::Json::Value::FromString(component.m_TypeName));
                components.push_back(
                    Ant::Json::Value::FromObject(std::move(componentObject)));
            }

            Ant::Json::Value::Object object;
            object.emplace(
                "Components",
                Ant::Json::Value::FromArray(std::move(components)));
            object.emplace("Id", Ant::Json::Value::FromString(actor.m_Id.ToString()));
            object.emplace("Label", Ant::Json::Value::FromString(actor.m_Label));
            if (!actor.m_EditorFolder.empty())
                object.emplace("EditorFolder", Ant::Json::Value::FromString(actor.m_EditorFolder));
            object.emplace(
                "Properties",
                Ant::Json::Value::FromArray(std::move(properties)));
            object.emplace(
                "RootComponent",
                actor.m_RootComponentId.IsZero()
                    ? Ant::Json::Value::Null()
                    : Ant::Json::Value::FromString(
                          actor.m_RootComponentId.ToString()));
            object.emplace("Type", Ant::Json::Value::FromString(actor.m_TypeName));
            return Ant::Json::Value::FromObject(std::move(object));
        }

        [[nodiscard]] bool ApplyObjectProperties(
            void* object,
            const Ant::Reflection::TypeInfo& type,
            const std::vector<ScenePropertyRecord>& records,
            const Ant::Reflection::TypeRegistry& registry,
            bool bApplySceneObjectReferences,
            std::string& error)
        {
            for (const ScenePropertyRecord& record : records)
            {
                const bool bSceneObjectReference = record.m_DeclaredType ==
                    Ant::Reflection::PropertyValueType::SceneObjectReference;
                if (bSceneObjectReference != bApplySceneObjectReferences)
                {
                    continue;
                }
                const Ant::Reflection::PropertyInfo* property =
                    type.FindPropertyRecursive(registry, record.m_Name);
                if (property == nullptr)
                {
                    error = "validated property descriptor disappeared: " +
                        record.m_Name;
                    return false;
                }
                const Ant::Reflection::PropertyValidationResult validation =
                    property->ValidateValue(object, record.m_Value);
                if (!validation.m_bSuccess)
                {
                    error = "object-aware property validation failed: " +
                        record.m_Name;
                    return false;
                }
                const Ant::Reflection::PropertyAccessResult applied =
                    property->SetValue(object, record.m_Value);
                if (!applied.m_bSuccess)
                {
                    error = "property setter failed: " + record.m_Name;
                    return false;
                }
            }
            return true;
        }

        [[nodiscard]] bool ResolvedObjectReferencesMatch(
            const Ant::Reflection::TypeInfo& ownerType,
            const std::vector<ScenePropertyRecord>& records,
            const Ant::Reflection::TypeRegistry& reflectionRegistry,
            const Ant::Scene::SceneObjectRegistry& sceneRegistry,
            std::string& error)
        {
            for (const ScenePropertyRecord& record : records)
            {
                if (record.m_DeclaredType !=
                    Ant::Reflection::PropertyValueType::SceneObjectReference)
                {
                    continue;
                }
                const Ant::Reflection::PropertyInfo* property =
                    ownerType.FindPropertyRecursive(
                        reflectionRegistry,
                        record.m_Name);
                if (property == nullptr ||
                    !property->GetSceneObjectReferenceMetadata().has_value())
                {
                    error = "resolved scene reference descriptor disappeared: " +
                        record.m_Name;
                    return false;
                }
                const auto& metadata =
                    *property->GetSceneObjectReferenceMetadata();
                const std::string& expectedName =
                    metadata.GetExpectedReflectedTypeName();
                const Ant::Reflection::TypeInfo* expectedType =
                    expectedName.empty()
                        ? nullptr
                        : reflectionRegistry.FindType(expectedName);
                if (!expectedName.empty() && expectedType == nullptr)
                {
                    error = "resolved scene reference expected type disappeared: " +
                        record.m_Name;
                    return false;
                }
                const Ant::Scene::SceneObjectId targetId =
                    record.m_Value.AsSceneObjectReference().m_Id;
                if (targetId.IsZero())
                {
                    if (metadata.IsRequired())
                    {
                        error = "resolved required scene reference became null: " +
                            record.m_Name;
                        return false;
                    }
                    continue;
                }
                const Ant::Reflection::TypeId expectedTypeId =
                    expectedType != nullptr
                        ? expectedType->GetId()
                        : Ant::Reflection::TypeId{};
                const Ant::Scene::SceneObjectResolveResult resolved =
                    metadata.GetKind() ==
                            Ant::Reflection::SceneObjectReferenceKind::Actor
                        ? sceneRegistry.ResolveActor(targetId, expectedTypeId)
                        : sceneRegistry.ResolveComponent(
                              targetId,
                              {},
                              expectedTypeId);
                if (!resolved.IsResolved())
                {
                    error = "resolved scene reference disagrees with the validated DTO: " +
                        record.m_Name;
                    return false;
                }
            }
            return true;
        }

        [[nodiscard]] bool ObjectPropertiesMatch(
            const void* object,
            const Ant::Reflection::TypeInfo& type,
            const std::vector<ScenePropertyRecord>& records,
            const Ant::Reflection::TypeRegistry& registry,
            std::string& error)
        {
            for (const ScenePropertyRecord& record : records)
            {
                const Ant::Reflection::PropertyInfo* property =
                    type.FindPropertyRecursive(registry, record.m_Name);
                if (property == nullptr)
                {
                    error = "resolved property descriptor disappeared: " +
                        record.m_Name;
                    return false;
                }
                Ant::Reflection::PropertyAccessResult value =
                    property->GetValue(object);
                NormalizeNullAssetReference(value.m_Value);
                if (!value.m_bSuccess ||
                    value.m_Value.GetType() != property->GetValueType() ||
                    !value.m_Value.IsSemanticallyEqual(record.m_Value))
                {
                    error = "resolved property value diverged: " + record.m_Name;
                    return false;
                }
            }
            return true;
        }

        [[nodiscard]] bool CaptureObjectProperties(
            const void* object,
            const Ant::Reflection::TypeInfo& type,
            const Ant::Reflection::TypeRegistry& registry,
            std::vector<ScenePropertyRecord>& output,
            std::string& error)
        {
            std::vector<const Ant::Reflection::PropertyInfo*> descriptors(
                std::size_t{0});
            if (!CollectSerializableProperties(
                    registry,
                    type,
                    descriptors,
                    error))
            {
                return false;
            }
            output.reserve(descriptors.size());
            for (const Ant::Reflection::PropertyInfo* property : descriptors)
            {
                const Ant::Reflection::PropertyAccessResult value =
                    property->GetValue(object);
                if (!value.m_bSuccess ||
                    value.m_Value.GetType() != property->GetValueType())
                {
                    error = "Serializable getter failed or returned the wrong type: " +
                        property->GetName();
                    return false;
                }
                const Ant::Reflection::PropertyValidationResult validation =
                    property->ValidateValue(object, value.m_Value);
                if (!validation.m_bSuccess)
                {
                    error = "live Serializable property failed validation: " +
                        property->GetName();
                    return false;
                }
                ScenePropertyRecord record;
                record.m_Name = property->GetName();
                record.m_DeclaredType = property->GetValueType();
                record.m_Value = value.m_Value;
                output.push_back(record);
            }
            return ValidateAndCanonicalizeProperties(
                registry,
                type,
                output,
                error);
        }

        [[nodiscard]] bool ServicesAreValid(
            SceneValidationServices services) noexcept;

        [[nodiscard]] bool ValidatedServicesMatch(
            const ValidatedSceneDocument::State& state,
            SceneValidationServices services) noexcept
        {
            return ServicesAreValid(services) &&
                state.m_TypeRegistry == services.m_TypeRegistry &&
                state.m_ActorTypeCatalog == services.m_ActorTypeCatalog;
        }

        [[nodiscard]] bool ServicesAreValid(SceneValidationServices services) noexcept
        {
            return services.m_TypeRegistry != nullptr &&
                services.m_ActorTypeCatalog != nullptr &&
                services.m_TypeRegistry->IsFrozen() &&
                services.m_ActorTypeCatalog->IsFrozenAgainst(
                    *services.m_TypeRegistry);
        }

        void UpdateBigEndian32(
            Ant::Sha256Hasher& hasher,
            std::uint32_t value) noexcept
        {
            const std::array<std::byte, 4> bytes{
                static_cast<std::byte>((value >> 24u) & 0xffu),
                static_cast<std::byte>((value >> 16u) & 0xffu),
                static_cast<std::byte>((value >> 8u) & 0xffu),
                static_cast<std::byte>(value & 0xffu),
            };
            hasher.Update(bytes);
        }

        void UpdateBigEndian64(
            Ant::Sha256Hasher& hasher,
            std::uint64_t value) noexcept
        {
            std::array<std::byte, 8> bytes{};
            for (std::size_t index = 0; index < bytes.size(); ++index)
            {
                bytes[index] = static_cast<std::byte>(
                    (value >> ((bytes.size() - 1 - index) * 8u)) & 0xffu);
            }
            hasher.Update(bytes);
        }

        [[nodiscard]] Ant::Guid MakeLegacyGuid(
            const Ant::Asset::AssetId& assetId,
            std::uint8_t kind,
            std::uint64_t legacyId,
            std::string_view suffix) noexcept
        {
            Ant::Sha256Hasher hasher;
            UpdateBigEndian32(hasher, assetId.m_Guid.m_A);
            UpdateBigEndian32(hasher, assetId.m_Guid.m_B);
            UpdateBigEndian32(hasher, assetId.m_Guid.m_C);
            UpdateBigEndian32(hasher, assetId.m_Guid.m_D);
            const std::array<std::byte, 1> kindBytes{
                static_cast<std::byte>(kind),
            };
            hasher.Update(kindBytes);
            UpdateBigEndian64(hasher, legacyId);
            hasher.Update(std::span<const std::byte>(
                reinterpret_cast<const std::byte*>(suffix.data()),
                suffix.size()));
            const Ant::Sha256Digest digest = hasher.Finalize();
            std::array<std::uint8_t, 16> bytes{};
            std::copy_n(digest.begin(), bytes.size(), bytes.begin());
            bytes[6] = static_cast<std::uint8_t>((bytes[6] & 0x0fu) | 0x50u);
            bytes[8] = static_cast<std::uint8_t>((bytes[8] & 0x3fu) | 0x80u);
            const auto word = [&bytes](std::size_t offset) noexcept
            {
                return (static_cast<std::uint32_t>(bytes[offset]) << 24u) |
                    (static_cast<std::uint32_t>(bytes[offset + 1]) << 16u) |
                    (static_cast<std::uint32_t>(bytes[offset + 2]) << 8u) |
                    static_cast<std::uint32_t>(bytes[offset + 3]);
            };
            return Ant::Guid{
                .m_A = word(0),
                .m_B = word(4),
                .m_C = word(8),
                .m_D = word(12),
            };
        }

        [[nodiscard]] std::string LegacyComponentTypeName(
            int version,
            std::string_view sourceName)
        {
            return version == 0 && sourceName == "MeshComponent"
                ? std::string("StaticMeshComponent")
                : std::string(sourceName);
        }

        [[nodiscard]] std::string LegacyPropertyName(
            int version,
            std::string_view componentType,
            std::string_view sourceName)
        {
            return version == 0 && componentType == "StaticMeshComponent" &&
                    sourceName == "BaseColor"
                ? std::string("MaterialBaseColor")
                : std::string(sourceName);
        }

        [[nodiscard]] SceneMigrationResult ConvertLegacy(
            const ParsedSceneInput::State& state,
            const SceneMigrationContext& context,
            SceneValidationServices services)
        {
            SceneDocumentLoadResult parsed = SceneSerializer::ParseDocument(
                state.m_LegacyText,
                *services.m_TypeRegistry,
                state.m_SourceName);
            if (parsed.m_Diagnostics.HasErrors())
            {
                SceneMigrationResult failure =
                    SceneMigrationResult::FailureInPlace(
                        SceneOperationStatus::MigrationFailed);
                failure.GetError().m_Diagnostics =
                    std::move(parsed.m_Diagnostics);
                return failure;
            }

            SceneDocument document;
            document.m_SceneId = MakeLegacyGuid(
                context.m_SceneAssetId,
                0x00u,
                0,
                "AntSceneLegacySceneIdV1");
            document.m_SourceName = state.m_SourceName;
            document.m_bMigratedFromLegacy = true;
            document.m_bRequiresV2Save = true;
            document.m_Diagnostics = std::move(parsed.m_Diagnostics);

            std::set<Ant::Guid> generatedIds;
            if (document.m_SceneId.IsZero() ||
                !generatedIds.insert(document.m_SceneId).second)
            {
                return Failure<SceneMigrationResult>(
                    SceneOperationStatus::MigrationFailed,
                    "legacy SceneId generation failed");
            }
            std::map<std::uint64_t, Ant::Scene::SceneObjectId> idMap;
            const auto generateObjectId =
                [&](std::uint8_t kind, std::uint64_t legacyId)
                -> std::optional<Ant::Scene::SceneObjectId>
            {
                const Ant::Guid guid = MakeLegacyGuid(
                    context.m_SceneAssetId,
                    kind,
                    legacyId,
                    "AntSceneLegacyIdV1");
                const auto id = Ant::Scene::SceneObjectId::Create(guid);
                if (!id.HasValue() || !generatedIds.insert(guid).second)
                {
                    return std::nullopt;
                }
                idMap.emplace(legacyId, id.GetValue());
                return id.GetValue();
            };

            std::string error;
            document.m_Actors.reserve(parsed.m_Document.m_Actors.size());
            for (std::size_t actorIndex = 0;
                 actorIndex < parsed.m_Document.m_Actors.size();
                 ++actorIndex)
            {
                const LegacySceneActorRecord& legacyActor =
                    parsed.m_Document.m_Actors[actorIndex];
                const std::optional<Ant::Scene::SceneObjectId> actorId =
                    generateObjectId(0x01u, legacyActor.m_Id.GetValue());
                if (!actorId.has_value())
                {
                    return Failure<SceneMigrationResult>(
                        SceneOperationStatus::MigrationFailed,
                        "legacy Actor ID generation collided");
                }

                SceneActorRecord actor;
                actor.m_Id = *actorId;
                actor.m_TypeName = "Actor";
                actor.m_Label = legacyActor.m_Label.empty()
                    ? std::string("Actor")
                    : legacyActor.m_Label;
                Ant::UniquePtr<Ant::Scene::Actor> actorProbe =
                    services.m_ActorTypeCatalog->CreateDetachedActorShell(
                        "Actor",
                        actor.m_Label);
                const Ant::Reflection::TypeInfo* actorType =
                    services.m_TypeRegistry->FindType("Actor");
                if (actorProbe == nullptr || actorType == nullptr ||
                    !CaptureObjectProperties(
                        actorProbe.Get(),
                        *actorType,
                        *services.m_TypeRegistry,
                        actor.m_Properties,
                        error))
                {
                    return Failure<SceneMigrationResult>(
                        SceneOperationStatus::MigrationFailed,
                        error.empty()
                            ? "legacy Actor default materialization failed"
                            : std::move(error));
                }
                const auto debugLabel = std::find_if(
                    actor.m_Properties.begin(),
                    actor.m_Properties.end(),
                    [](const ScenePropertyRecord& property)
                    {
                        return property.m_Name == "DebugLabel";
                    });
                if (debugLabel == actor.m_Properties.end())
                {
                    return Failure<SceneMigrationResult>(
                        SceneOperationStatus::MigrationFailed,
                        "legacy Actor schema has no DebugLabel");
                }
                debugLabel->m_Value =
                    Ant::Reflection::PropertyValue::FromString(
                        legacyActor.m_Label);

                for (const ScenePropertyRecord& property : actor.m_Properties)
                {
                    if (property.m_Name == "DebugLabel")
                    {
                        continue;
                    }
                    AddSceneWarning(
                        document,
                        SerializationDiagnosticCode::DefaultedField,
                        SerializationDiagnosticPhase::Migrate,
                        "$.Actors[" + std::to_string(actorIndex) +
                            "].Properties." + property.m_Name,
                        actor.m_Id,
                        legacyActor.m_Id.GetValue(),
                        actor.m_TypeName,
                        property.m_Name,
                        "legacy Actor Serializable property was materialized from its factory default",
                        legacyActor.m_SourceLocation.m_Line,
                        legacyActor.m_SourceLocation.m_Column);
                }

                bool bRootSelected = false;
                for (std::size_t componentIndex = 0;
                     componentIndex < legacyActor.m_Components.size();
                     ++componentIndex)
                {
                    const LegacySceneComponentRecord& legacyComponent =
                        legacyActor.m_Components[componentIndex];
                    const std::optional<Ant::Scene::SceneObjectId> componentId =
                        generateObjectId(
                            0x02u,
                            legacyComponent.m_Id.GetValue());
                    if (!componentId.has_value())
                    {
                        return Failure<SceneMigrationResult>(
                            SceneOperationStatus::MigrationFailed,
                            "legacy Component ID generation collided");
                    }
                    SceneComponentRecord component;
                    component.m_Id = *componentId;
                    component.m_TypeName = LegacyComponentTypeName(
                        parsed.m_Document.m_Version,
                        legacyComponent.m_TypeName);
                    component.m_OwnerId = actor.m_Id;
                    const std::string componentPath =
                        "$.Actors[" + std::to_string(actorIndex) +
                        "].Components[" + std::to_string(componentIndex) + "]";
                    if (component.m_TypeName != legacyComponent.m_TypeName)
                    {
                        AddSceneWarning(
                            document,
                            SerializationDiagnosticCode::TypeRedirected,
                            SerializationDiagnosticPhase::Migrate,
                            componentPath + ".Type",
                            component.m_Id,
                            legacyComponent.m_Id.GetValue(),
                            component.m_TypeName,
                            {},
                            "legacy Component type was redirected to its canonical v2 type",
                            legacyComponent.m_SourceLocation.m_Line,
                            legacyComponent.m_SourceLocation.m_Column);
                    }

                    Ant::UniquePtr<Ant::Scene::ActorComponent> componentProbe =
                        Ant::Scene::CreateDetachedComponentForSceneLoad(
                            *services.m_TypeRegistry,
                            component.m_TypeName);
                    const Ant::Reflection::TypeInfo* componentType =
                        services.m_TypeRegistry->FindType(component.m_TypeName);
                    if (componentProbe == nullptr || componentType == nullptr ||
                        !CaptureObjectProperties(
                            componentProbe.Get(),
                            *componentType,
                            *services.m_TypeRegistry,
                            component.m_Properties,
                            error))
                    {
                        return Failure<SceneMigrationResult>(
                            SceneOperationStatus::MigrationFailed,
                            error.empty()
                                ? "legacy Component default materialization failed"
                                : std::move(error));
                    }
                    std::set<std::string, std::less<>> providedProperties;
                    for (std::size_t propertyIndex = 0;
                         propertyIndex < legacyComponent.m_Properties.size();
                         ++propertyIndex)
                    {
                        const LegacyScenePropertyRecord& legacyProperty =
                            legacyComponent.m_Properties[propertyIndex];
                        const std::string propertyName = LegacyPropertyName(
                            parsed.m_Document.m_Version,
                            component.m_TypeName,
                            legacyProperty.m_Name);
                        const auto property = std::find_if(
                            component.m_Properties.begin(),
                            component.m_Properties.end(),
                            [&propertyName](const ScenePropertyRecord& candidate)
                            {
                                return candidate.m_Name == propertyName;
                            });
                        if (property == component.m_Properties.end())
                        {
                            return Failure<SceneMigrationResult>(
                                SceneOperationStatus::MigrationFailed,
                                "legacy property redirect did not resolve");
                        }
                        property->m_Value = legacyProperty.m_Value;
                        providedProperties.insert(propertyName);
                        if (propertyName != legacyProperty.m_Name)
                        {
                            AddSceneWarning(
                                document,
                                SerializationDiagnosticCode::PropertyRedirected,
                                SerializationDiagnosticPhase::Migrate,
                                componentPath + ".Properties[" +
                                    std::to_string(propertyIndex) + "].Name",
                                component.m_Id,
                                legacyComponent.m_Id.GetValue(),
                                component.m_TypeName,
                                propertyName,
                                "legacy property was redirected to its canonical v2 name",
                                legacyProperty.m_SourceLocation.m_Line,
                                legacyProperty.m_SourceLocation.m_Column);
                        }
                    }
                    if (!ValidateAndCanonicalizeProperties(
                            *services.m_TypeRegistry,
                            *componentType,
                            component.m_Properties,
                            error))
                    {
                        return Failure<SceneMigrationResult>(
                            SceneOperationStatus::MigrationFailed,
                            std::move(error));
                    }

                    AddSceneWarning(
                        document,
                        SerializationDiagnosticCode::DefaultedField,
                        SerializationDiagnosticPhase::Migrate,
                        componentPath + ".Owner",
                        component.m_Id,
                        legacyComponent.m_Id.GetValue(),
                        component.m_TypeName,
                        "Owner",
                        "legacy Component owner was made explicit",
                        legacyComponent.m_SourceLocation.m_Line,
                        legacyComponent.m_SourceLocation.m_Column);
                    AddSceneWarning(
                        document,
                        SerializationDiagnosticCode::DefaultedField,
                        SerializationDiagnosticPhase::Migrate,
                        componentPath + ".Parent",
                        component.m_Id,
                        legacyComponent.m_Id.GetValue(),
                        component.m_TypeName,
                        "Parent",
                        "legacy Component parent was defaulted to null",
                        legacyComponent.m_SourceLocation.m_Line,
                        legacyComponent.m_SourceLocation.m_Column);
                    AddSceneWarning(
                        document,
                        SerializationDiagnosticCode::DefaultedField,
                        SerializationDiagnosticPhase::Migrate,
                        componentPath + ".SiblingOrder",
                        component.m_Id,
                        legacyComponent.m_Id.GetValue(),
                        component.m_TypeName,
                        "SiblingOrder",
                        "legacy Component sibling order was defaulted to zero",
                        legacyComponent.m_SourceLocation.m_Line,
                        legacyComponent.m_SourceLocation.m_Column);
                    for (const ScenePropertyRecord& property :
                         component.m_Properties)
                    {
                        if (providedProperties.contains(property.m_Name))
                        {
                            continue;
                        }
                        AddSceneWarning(
                            document,
                            SerializationDiagnosticCode::DefaultedField,
                            SerializationDiagnosticPhase::Migrate,
                            componentPath + ".Properties." + property.m_Name,
                            component.m_Id,
                            legacyComponent.m_Id.GetValue(),
                            component.m_TypeName,
                            property.m_Name,
                            "legacy Component Serializable property was materialized from its factory default",
                            legacyComponent.m_SourceLocation.m_Line,
                            legacyComponent.m_SourceLocation.m_Column);
                    }

                    const Ant::Reflection::TypeInfo* sceneComponentType =
                        services.m_TypeRegistry->FindType("SceneComponent");
                    if (!bRootSelected && sceneComponentType != nullptr &&
                        IsTypeOrDerivedFrom(
                            *services.m_TypeRegistry,
                            *componentType,
                            sceneComponentType->GetId()))
                    {
                        actor.m_RootComponentId = component.m_Id;
                        bRootSelected = true;
                    }
                    document.m_ComponentOrder.push_back(component.m_Id);
                    actor.m_Components.push_back(component);
                }
                AddSceneWarning(
                    document,
                    SerializationDiagnosticCode::DefaultedField,
                    SerializationDiagnosticPhase::Migrate,
                    "$.Actors[" + std::to_string(actorIndex) +
                        "].RootComponent",
                    actor.m_Id,
                    legacyActor.m_Id.GetValue(),
                    actor.m_TypeName,
                    "RootComponent",
                    bRootSelected
                        ? "legacy Actor root was selected from its first SceneComponent"
                        : "legacy Actor root was defaulted to null",
                    legacyActor.m_SourceLocation.m_Line,
                    legacyActor.m_SourceLocation.m_Column);
                document.m_Actors.push_back(actor);
            }
            return SceneMigrationResult::SuccessInPlace(document);
        }
    }

    bool SceneValidationServices::IsValid() const noexcept
    {
        return ServicesAreValid(*this);
    }

    ParsedSceneInput::ParsedSceneInput(Ant::UniquePtr<State> state) noexcept
        : m_State(std::move(state))
    {
    }

    ParsedSceneInput::ParsedSceneInput(ParsedSceneInput&&) noexcept = default;
    ParsedSceneInput& ParsedSceneInput::operator=(ParsedSceneInput&&) noexcept = default;
    ParsedSceneInput::~ParsedSceneInput() = default;

    SceneInputKind ParsedSceneInput::GetKind() const noexcept
    {
        return m_State != nullptr ? m_State->m_Kind : SceneInputKind::Legacy;
    }

    int ParsedSceneInput::GetSourceVersion() const noexcept
    {
        return m_State != nullptr ? m_State->m_SourceVersion : -1;
    }

    ValidatedSceneDocument::ValidatedSceneDocument(
        Ant::UniquePtr<State> state) noexcept
        : m_State(std::move(state))
    {
    }

    ValidatedSceneDocument::ValidatedSceneDocument(
        ValidatedSceneDocument&&) noexcept = default;
    ValidatedSceneDocument& ValidatedSceneDocument::operator=(
        ValidatedSceneDocument&&) noexcept = default;
    ValidatedSceneDocument::~ValidatedSceneDocument() = default;

    const SceneDocument& ValidatedSceneDocument::GetDocument() const noexcept
    {
        ANT_CHECKF(m_State != nullptr, "Validated scene document token is invalid");
        return *m_State->m_Document;
    }

    Ant::SharedPtr<const SceneDocument> ValidatedSceneDocument::GetDocumentSnapshot() const noexcept
    {
        ANT_CHECKF(m_State != nullptr, "Validated scene document token is invalid");
        return m_State->m_Document;
    }

    InstantiatedSceneLoad::InstantiatedSceneLoad(
        Ant::UniquePtr<State> state) noexcept
        : m_State(std::move(state))
    {
    }

    InstantiatedSceneLoad::InstantiatedSceneLoad(
        InstantiatedSceneLoad&&) noexcept = default;
    InstantiatedSceneLoad& InstantiatedSceneLoad::operator=(
        InstantiatedSceneLoad&&) noexcept = default;
    InstantiatedSceneLoad::~InstantiatedSceneLoad() = default;

    const SceneDocument& InstantiatedSceneLoad::GetDocument() const noexcept
    {
        ANT_CHECKF(m_State != nullptr, "Instantiated scene load token is invalid");
        return m_State->m_Document.GetDocument();
    }

    void InstantiatedSceneLoad::VisitStagedActors(const std::function<void(const Ant::Scene::Actor&)>& visitor) const
    {
        if (!m_State || !m_State->m_StagingWorld || !m_State->m_bResolvedValidated)
            throw std::logic_error("inspection requires a resolved staged scene");
        static_cast<const Ant::Scene::World&>(*m_State->m_StagingWorld).ForEachActor(visitor);
    }

    Ant::Result<void, SceneOperationFailure> InstantiatedSceneLoad::Enrich(
        ISceneStagingEnrichment& enrichment)
    {
        if (m_State == nullptr || m_State->m_StagingWorld == nullptr)
        {
            return Failure<Ant::Result<void, SceneOperationFailure>>(
                SceneOperationStatus::InstantiationFailed,
                "instantiated scene load token is invalid");
        }
        m_State->m_bResolvedValidated = false;
        try
        {
            return enrichment.Enrich(*m_State->m_StagingWorld);
        }
        catch (const std::bad_alloc&)
        {
            return Failure<Ant::Result<void, SceneOperationFailure>>(
                SceneOperationStatus::AllocationFailed,
                "scene staging enrichment allocation failed");
        }
        catch (...)
        {
            return Failure<Ant::Result<void, SceneOperationFailure>>(
                SceneOperationStatus::InstantiationFailed,
                "scene staging enrichment threw");
        }
    }

    Ant::Result<Ant::Scene::ActorHandle, std::string> InstantiatedSceneLoad::PublishSingleActor(
        Ant::Scene::World& destination,
        const std::function<void(Ant::Scene::Actor&)>& beforeActivation,
        const std::function<void(Ant::Scene::Actor&)>& validateActivation)
    {
        using Result = Ant::Result<Ant::Scene::ActorHandle, std::string>;
        if (!m_State || !m_State->m_StagingWorld || !m_State->m_bResolvedValidated ||
            GetDocument().m_Actors.size() != 1)
            return Result::Failure("single actor publication requires a resolved staged actor");
        auto& staging = *m_State->m_StagingWorld;
        const auto resolved = staging.GetSceneObjectRegistry().ResolveActor(GetDocument().m_Actors.front().m_Id);
        if (!resolved.IsResolved())
            return Result::Failure("staged actor is missing");
        try
        {
            const auto published = destination.SpawnStagedActor(staging, resolved.m_Actor->GetHandle(),
                beforeActivation, validateActivation);
            return published.IsValid() ? Result::Success(published)
                                       : Result::Failure("could not publish staged actor identity");
        }
        catch (const std::exception& error)
        {
            return Result::Failure(error.what());
        }
    }

    std::vector<Ant::Scene::ActorHandle> InstantiatedSceneLoad::PublishAdditive(
        Ant::Scene::World& destination, const std::function<void(Ant::Scene::Actor&)>& prepare,
        const std::function<void(Ant::Scene::Actor&)>& validateActivation)
    {
        if (!m_State || !m_State->m_StagingWorld || !m_State->m_bResolvedValidated)
            throw std::runtime_error("additive publication requires a resolved staged scene");
        return destination.SpawnStagedActors(*m_State->m_StagingWorld, prepare, validateActivation);
    }

    SceneParseResult ParseSceneInput(
        std::span<const std::byte> bytes,
        std::string sourceName)
    {
        try
        {
            const std::string_view text(
                reinterpret_cast<const char*>(bytes.data()),
                bytes.size());
            std::string_view input = SkipLeadingWhitespace(text);
            if (input.size() >= 3u &&
                static_cast<unsigned char>(input[0]) == 0xEFu &&
                static_cast<unsigned char>(input[1]) == 0xBBu &&
                static_cast<unsigned char>(input[2]) == 0xBFu)
            {
                return Failure<SceneParseResult>(
                    SceneOperationStatus::ParseFailed,
                    "UTF-8 BOM is not allowed");
            }

            Ant::UniquePtr<ParsedSceneInput::State> state =
                Ant::MakeUnique<ParsedSceneInput::State>();
            state->m_SourceName = sourceName;
            if (!input.empty() && input.front() == '{')
            {
                Ant::Json::ParseResult parsed = Ant::Json::Parse(input, sourceName);
                if (!parsed.HasValue())
                {
                    return Failure<SceneParseResult>(
                        SceneOperationStatus::ParseFailed,
                        parsed.GetError().m_Message,
                        parsed.GetError().m_Line,
                        parsed.GetError().m_Column);
                }
                state->m_Kind = SceneInputKind::CurrentV2;
                state->m_SourceVersion = 2;
                state->m_V2Root.emplace(parsed.GetValue());
            }
            else if (input.starts_with("AntScene") &&
                (input.size() == 8 ||
                 std::isspace(static_cast<unsigned char>(input[8])) != 0))
            {
                int version = -1;
                if (!ParseLegacyHeaderVersion(input, version))
                {
                    return Failure<SceneParseResult>(
                        SceneOperationStatus::ParseFailed,
                        "invalid legacy scene header");
                }
                if (version != 0 && version != 1)
                {
                    return Failure<SceneParseResult>(
                        SceneOperationStatus::UnsupportedVersion,
                        "unsupported legacy scene version",
                        1,
                        1,
                        SerializationDiagnosticCode::UnsupportedVersion,
                        SerializationDiagnosticPhase::Parse,
                        sourceName,
                        "$.FileVersion");
                }
                state->m_Kind = SceneInputKind::Legacy;
                state->m_SourceVersion = version;
                state->m_LegacyText.assign(input);
            }
            else
            {
                return Failure<SceneParseResult>(
                    SceneOperationStatus::ParseFailed,
                    "scene input must begin with '{' or 'AntScene'");
            }

            return SceneParseResult::Success(
                SceneV2SerializerAccess::MakeParsed(std::move(state)));
        }
        catch (const std::bad_alloc&)
        {
            return Failure<SceneParseResult>(
                SceneOperationStatus::AllocationFailed,
                "scene parse allocation failed");
        }
    }

    SceneMigrationResult MigrateSceneInputToV2(
        ParsedSceneInput&& parsed,
        const SceneMigrationContext* migrationContext,
        SceneValidationServices services)
    {
        const ParsedSceneInput::State* state = SceneV2SerializerAccess::Get(parsed);
        if (state == nullptr)
        {
            return Failure<SceneMigrationResult>(
                SceneOperationStatus::MigrationFailed,
                "parsed scene token is invalid");
        }
        if (state->m_Kind == SceneInputKind::CurrentV2)
        {
            return ConvertCurrentV2(*state);
        }
        if (migrationContext == nullptr)
        {
            return Failure<SceneMigrationResult>(
                SceneOperationStatus::MissingMigrationContext,
                "legacy scene migration requires a persistent asset context");
        }
        if (!migrationContext->m_SceneAssetId.IsPersistent() ||
            migrationContext->m_SceneAssetId.m_Guid.IsZero() ||
            migrationContext->m_SourceVersion != state->m_SourceVersion ||
            (migrationContext->m_SourceVersion != 0 &&
             migrationContext->m_SourceVersion != 1))
        {
            return Failure<SceneMigrationResult>(
                SceneOperationStatus::InvalidMigrationContext,
                "legacy migration context is transient, mismatched, or unsupported");
        }
        if (!ServicesAreValid(services))
        {
            return Failure<SceneMigrationResult>(
                SceneOperationStatus::MigrationFailed,
                "legacy migration requires exact frozen validation services");
        }
        try
        {
            return ConvertLegacy(*state, *migrationContext, services);
        }
        catch (const std::bad_alloc&)
        {
            return Failure<SceneMigrationResult>(
                SceneOperationStatus::AllocationFailed,
                "legacy migration allocation failed");
        }
        catch (...)
        {
            return Failure<SceneMigrationResult>(
                SceneOperationStatus::MigrationFailed,
                "legacy migration factory, getter, or parser threw", 0, 0, SerializationDiagnosticCode::FactoryFailed);
        }
    }

    SceneValidationResult ValidateSceneDocument(
        SceneDocument&& draft,
        SceneValidationServices services)
    {
        if (!ServicesAreValid(services))
        {
            return Failure<SceneValidationResult>(
                SceneOperationStatus::ValidationFailed,
                "scene validation requires the exact frozen registry and actor catalog");
        }
        if (draft.m_FileVersion != 2 || draft.m_SceneId.IsZero())
        {
            return Failure<SceneValidationResult>(
                SceneOperationStatus::ValidationFailed,
                "scene document identity or version is invalid");
        }
        for (const auto& [path,rgb]:draft.m_EditorFolders)
            if (!IsValidEditorFolderPath(path) || rgb>0xffffff)
                return Failure<SceneValidationResult>(SceneOperationStatus::ValidationFailed,
                    "$.EditorFolders contains an invalid path or RGB value");
        if (!draft.m_LegacyGameplayBindingDigest.empty() &&
            !ValidGameplayBindingDigest(draft.m_LegacyGameplayBindingDigest))
            return Failure<SceneValidationResult>(SceneOperationStatus::ValidationFailed,
                "$.LegacyGameplayBindingDigest must be a lowercase SHA-256 digest");
        try
        {
            std::string validationError;
            SceneValidationIssue validationIssue;
            if (!ValidateDocumentGraph(
                    draft,
                    services,
                    validationError,
                    &validationIssue))
            {
                return Failure<SceneValidationResult>(
                    SceneOperationStatus::ValidationFailed,
                    std::move(validationError),
                    validationIssue.m_Line,
                    validationIssue.m_Column,
                    validationIssue.m_Code,
                    SerializationDiagnosticPhase::Validate,
                    draft.m_SourceName,
                    std::move(validationIssue.m_FieldPath),
                    validationIssue.m_ObjectId,
                    std::nullopt,
                    std::move(validationIssue.m_TypeName),
                    std::move(validationIssue.m_PropertyName));
            }
            auto prefabs = ValidatePrefabInstances(draft, services);
            if (!prefabs)
            {
                return Failure<SceneValidationResult>(SceneOperationStatus::ValidationFailed,
                    prefabs.GetError(), 0, 0, SerializationDiagnosticCode::InvalidValue,
                    SerializationDiagnosticPhase::Validate, draft.m_SourceName, "$.PrefabInstances");
            }
            Ant::UniquePtr<ValidatedSceneDocument::State> state =
                Ant::MakeUnique<ValidatedSceneDocument::State>(std::move(draft), services);
            return SceneValidationResult::Success(
                SceneV2SerializerAccess::MakeValidated(std::move(state)));
        }
        catch (const std::bad_alloc&)
        {
            return Failure<SceneValidationResult>(
                SceneOperationStatus::AllocationFailed,
                "scene validation allocation failed");
        }
    }

    SceneDocumentPreparationResult ParseMigrateValidateSceneDocument(
        std::span<const std::byte> bytes,
        SceneValidationServices services,
        const SceneMigrationContext* migrationContext,
        std::string sourceName)
    {
        SceneParseResult parsed = ParseSceneInput(bytes, std::move(sourceName));
        if (!parsed.HasValue())
        {
            return SceneDocumentPreparationResult::Failure(
                std::move(parsed.GetError()));
        }
        SceneMigrationResult migrated = MigrateSceneInputToV2(
            std::move(parsed.GetValue()),
            migrationContext,
            services);
        if (!migrated.HasValue())
        {
            return SceneDocumentPreparationResult::Failure(
                std::move(migrated.GetError()));
        }
        return ValidateSceneDocument(std::move(migrated.GetValue()), services);
    }

    SceneInstantiationResult InstantiateSceneDocument(
        ValidatedSceneDocument&& document,
        SceneValidationServices services)
    {
        const ValidatedSceneDocument::State* documentState =
            SceneV2SerializerAccess::Get(document);
        if (documentState == nullptr ||
            !ValidatedServicesMatch(*documentState, services))
        {
            return Failure<SceneInstantiationResult>(
                SceneOperationStatus::InstantiationFailed,
                "scene instantiation requires the exact validation services");
        }

        try
        {
            Ant::UniquePtr<Ant::Scene::World> staging =
                Ant::MakeUnique<Ant::Scene::World>(
                    Ant::Scene::WorldLifecycleMode::Deferred);
            staging->SetTypeRegistry(services.m_TypeRegistry);
            if (!staging->SetActorTypeCatalog(services.m_ActorTypeCatalog))
            {
                return Failure<SceneInstantiationResult>(
                    SceneOperationStatus::InstantiationFailed,
                    "staging World rejected the exact Actor catalog");
            }

            const SceneDocument& source = *documentState->m_Document;
            std::map<Ant::Scene::SceneObjectId, Ant::Scene::Actor*> actors;
            std::map<Ant::Scene::SceneObjectId, const SceneComponentRecord*> componentRecords;
            std::map<
                Ant::Scene::SceneObjectId,
                Ant::Scene::ActorComponent*> components;

            for (const SceneActorRecord& actorRecord : source.m_Actors)
            {
                const Ant::Scene::ActorHandle handle =
                    staging->SpawnActorByTypeWithId(
                        actorRecord.m_TypeName,
                        actorRecord.m_Label,
                        actorRecord.m_Id);
                Ant::Scene::Actor* actor = staging->ResolveActor(handle);
                if (actor == nullptr || actor->GetSceneObjectId() != actorRecord.m_Id ||
                    actor->GetName() != actorRecord.m_Label ||
                    !actors.emplace(actorRecord.m_Id, actor).second)
                {
                    return Failure<SceneInstantiationResult>(
                        SceneOperationStatus::InstantiationFailed,
                        "Actor load factory returned an invalid detached shell");
                }
                for (const auto& component : actorRecord.m_Components)
                    componentRecords.emplace(component.m_Id, &component);
            }

            for (const Ant::Scene::SceneObjectId componentId :
                 source.m_ComponentOrder)
            {
                const auto record = componentRecords.find(componentId);
                if (record == componentRecords.end())
                {
                    return Failure<SceneInstantiationResult>(
                        SceneOperationStatus::InstantiationFailed,
                        "validated ComponentOrder record disappeared");
                }
                const auto* componentRecord = record->second;
                const auto owner = actors.find(componentRecord->m_OwnerId);
                if (owner == actors.end())
                {
                    return Failure<SceneInstantiationResult>(
                        SceneOperationStatus::InstantiationFailed,
                        "validated Component owner disappeared");
                }
                Ant::UniquePtr<Ant::Scene::ActorComponent> componentOwner =
                    Ant::Scene::CreateDetachedComponentForSceneLoad(
                        *services.m_TypeRegistry,
                        componentRecord->m_TypeName);
                Ant::Scene::ActorComponent* component =
                    owner->second->AddComponentWithId(
                        std::move(componentOwner),
                        componentRecord->m_Id);
                if (component == nullptr ||
                    component->GetSceneObjectId() != componentRecord->m_Id ||
                    !components.emplace(componentRecord->m_Id, component).second)
                {
                    return Failure<SceneInstantiationResult>(
                        SceneOperationStatus::InstantiationFailed,
                        "Component load factory returned an invalid detached shell");
                }
            }

            std::string propertyError;
            for (const SceneActorRecord& actorRecord : source.m_Actors)
            {
                Ant::Scene::Actor* actor = actors.at(actorRecord.m_Id);
                const Ant::Reflection::TypeInfo* actorType =
                    services.m_TypeRegistry->FindType(actorRecord.m_TypeName);
                if (actorType == nullptr ||
                    !ApplyObjectProperties(
                        actor,
                        *actorType,
                        actorRecord.m_Properties,
                        *services.m_TypeRegistry,
                        false,
                        propertyError))
                {
                    return Failure<SceneInstantiationResult>(
                        SceneOperationStatus::InstantiationFailed,
                        std::move(propertyError));
                }
                for (const SceneComponentRecord& componentRecord :
                     actorRecord.m_Components)
                {
                    Ant::Scene::ActorComponent* component =
                        components.at(componentRecord.m_Id);
                    const Ant::Reflection::TypeInfo* componentType =
                        services.m_TypeRegistry->FindType(
                            componentRecord.m_TypeName);
                    if (componentType == nullptr ||
                        !ApplyObjectProperties(
                            component,
                            *componentType,
                            componentRecord.m_Properties,
                            *services.m_TypeRegistry,
                            false,
                            propertyError))
                    {
                        return Failure<SceneInstantiationResult>(
                            SceneOperationStatus::InstantiationFailed,
                            std::move(propertyError));
                    }
                }
            }

            for (const SceneActorRecord& actorRecord : source.m_Actors)
            {
                Ant::Scene::Actor* actor = actors.at(actorRecord.m_Id);
                if (!actorRecord.m_RootComponentId.IsZero())
                {
                    Ant::Scene::ActorComponent* rootBase =
                        components.at(actorRecord.m_RootComponentId);
                    Ant::Scene::SceneComponent* root =
                        Ant::Scene::TryGetSceneComponent(*rootBase);
                    if (root == nullptr)
                    {
                        return Failure<SceneInstantiationResult>(
                            SceneOperationStatus::InstantiationFailed,
                            "validated root is not a SceneComponent at runtime");
                    }
                    actor->SetRootComponent(root);
                }

                for (const SceneComponentRecord& parentRecord :
                     actorRecord.m_Components)
                {
                    std::vector<std::pair<
                        std::uint64_t,
                        Ant::Scene::SceneComponent*>> children;
                    for (const SceneComponentRecord& childRecord :
                         actorRecord.m_Components)
                    {
                        if (childRecord.m_ParentId != parentRecord.m_Id)
                        {
                            continue;
                        }
                        Ant::Scene::SceneComponent* child =
                            Ant::Scene::TryGetSceneComponent(
                                *components.at(childRecord.m_Id));
                        if (child == nullptr)
                        {
                            return Failure<SceneInstantiationResult>(
                                SceneOperationStatus::InstantiationFailed,
                                "validated child is not a SceneComponent at runtime");
                        }
                        children.emplace_back(childRecord.m_SiblingOrder, child);
                    }
                    std::sort(
                        children.begin(),
                        children.end(),
                        [](const auto& left, const auto& right)
                        {
                            return left.first < right.first;
                        });
                    if (!children.empty())
                    {
                        Ant::Scene::SceneComponent* parent =
                            Ant::Scene::TryGetSceneComponent(
                                *components.at(parentRecord.m_Id));
                        if (parent == nullptr)
                        {
                            return Failure<SceneInstantiationResult>(
                                SceneOperationStatus::InstantiationFailed,
                                "validated parent is not a SceneComponent at runtime");
                        }
                        for (const auto& [order, child] : children)
                        {
                            (void)order;
                            child->AttachTo(*parent);
                        }
                    }
                }
            }

            for (const SceneActorRecord& actorRecord : source.m_Actors)
            {
                Ant::Scene::Actor* actor = actors.at(actorRecord.m_Id);
                const Ant::Reflection::TypeInfo* actorType =
                    services.m_TypeRegistry->FindType(actorRecord.m_TypeName);
                if (actorType == nullptr ||
                    !ApplyObjectProperties(
                        actor,
                        *actorType,
                        actorRecord.m_Properties,
                        *services.m_TypeRegistry,
                        true,
                        propertyError))
                {
                    return Failure<SceneInstantiationResult>(
                        SceneOperationStatus::InstantiationFailed,
                        std::move(propertyError));
                }
                for (const SceneComponentRecord& componentRecord :
                     actorRecord.m_Components)
                {
                    Ant::Scene::ActorComponent* component =
                        components.at(componentRecord.m_Id);
                    const Ant::Reflection::TypeInfo* componentType =
                        services.m_TypeRegistry->FindType(
                            componentRecord.m_TypeName);
                    if (componentType == nullptr ||
                        !ApplyObjectProperties(
                            component,
                            *componentType,
                            componentRecord.m_Properties,
                            *services.m_TypeRegistry,
                            true,
                            propertyError))
                    {
                        return Failure<SceneInstantiationResult>(
                            SceneOperationStatus::InstantiationFailed,
                            std::move(propertyError));
                    }
                }
            }

            Ant::UniquePtr<InstantiatedSceneLoad::State> state =
                Ant::MakeUnique<InstantiatedSceneLoad::State>(
                    std::move(staging),
                    std::move(document));
            return SceneInstantiationResult::Success(
                SceneV2SerializerAccess::MakeInstantiated(std::move(state)));
        }
        catch (const std::bad_alloc&)
        {
            return Failure<SceneInstantiationResult>(
                SceneOperationStatus::AllocationFailed,
                "scene instantiation allocation failed");
        }
        catch (...)
        {
            return Failure<SceneInstantiationResult>(
                SceneOperationStatus::InstantiationFailed,
                "scene instantiation threw");
        }
    }

    SceneResolvedValidationResult ValidateResolvedStagingScene(
        const InstantiatedSceneLoad& load,
        SceneValidationServices services)
    {
        const InstantiatedSceneLoad::State* state =
            SceneV2SerializerAccess::Get(load);
        const ValidatedSceneDocument::State* documentState = state != nullptr
            ? SceneV2SerializerAccess::Get(state->m_Document)
            : nullptr;
        if (state == nullptr || state->m_StagingWorld == nullptr ||
            documentState == nullptr ||
            !ValidatedServicesMatch(*documentState, services) ||
            state->m_StagingWorld->GetTypeRegistry() != services.m_TypeRegistry ||
            state->m_StagingWorld->GetActorTypeCatalog() !=
                services.m_ActorTypeCatalog)
        {
            return Failure<SceneResolvedValidationResult>(
                SceneOperationStatus::ResolvedValidationFailed,
                "resolved staging validation requires the exact captured services");
        }

        try
        {
            const SceneDocument& document = *documentState->m_Document;
            const Ant::Scene::SceneObjectRegistry& registry =
                state->m_StagingWorld->GetSceneObjectRegistry();
            std::vector<Ant::Scene::SceneObjectId> expectedActors;
            expectedActors.reserve(document.m_Actors.size());
            for (const SceneActorRecord& actor : document.m_Actors)
            {
                expectedActors.push_back(actor.m_Id);
            }
            if (registry.GetActorAuthoredOrderSnapshot() != expectedActors ||
                registry.GetComponentAuthoredOrderSnapshot() !=
                    document.m_ComponentOrder)
            {
                return Failure<SceneResolvedValidationResult>(
                    SceneOperationStatus::ResolvedValidationFailed,
                    "resolved staging authored order diverged");
            }

            std::string error;
            for (const SceneActorRecord& actorRecord : document.m_Actors)
            {
                const Ant::Scene::SceneObjectResolveResult actorResolved =
                    registry.ResolveActor(actorRecord.m_Id);
                const Ant::Scene::Actor* actor = actorResolved.m_Actor;
                const Ant::Reflection::TypeInfo* actorType =
                    services.m_TypeRegistry->FindType(actorRecord.m_TypeName);
                if (!actorResolved.IsResolved() || actor == nullptr ||
                    actorType == nullptr || actor->GetName() != actorRecord.m_Label ||
                    services.m_ActorTypeCatalog->GetReflectedTypeName(*actor) !=
                        actorRecord.m_TypeName ||
                    !ObjectPropertiesMatch(
                        actor,
                        *actorType,
                        actorRecord.m_Properties,
                        *services.m_TypeRegistry,
                        error) ||
                    !ResolvedObjectReferencesMatch(
                        *actorType,
                        actorRecord.m_Properties,
                        *services.m_TypeRegistry,
                        registry,
                        error))
                {
                    return Failure<SceneResolvedValidationResult>(
                        SceneOperationStatus::ResolvedValidationFailed,
                        error.empty() ? "resolved Actor diverged" : std::move(error));
                }

                std::vector<Ant::Scene::SceneObjectId> localOrder;
                actor->ForEachComponent(
                    [&localOrder](const Ant::Scene::ActorComponent& component)
                    {
                        localOrder.push_back(component.GetSceneObjectId());
                    });
                if (localOrder.size() != actorRecord.m_Components.size() ||
                    !std::equal(
                        localOrder.begin(),
                        localOrder.end(),
                        actorRecord.m_Components.begin(),
                        actorRecord.m_Components.end(),
                        [](Ant::Scene::SceneObjectId id,
                           const SceneComponentRecord& component)
                        {
                            return id == component.m_Id;
                        }))
                {
                    return Failure<SceneResolvedValidationResult>(
                        SceneOperationStatus::ResolvedValidationFailed,
                        "resolved per-Actor Component order diverged");
                }

                const Ant::Scene::SceneComponent* root = actor->GetRootComponent();
                if ((actorRecord.m_RootComponentId.IsZero() && root != nullptr) ||
                    (!actorRecord.m_RootComponentId.IsZero() &&
                     (root == nullptr || root->GetSceneObjectId() !=
                         actorRecord.m_RootComponentId)))
                {
                    return Failure<SceneResolvedValidationResult>(
                        SceneOperationStatus::ResolvedValidationFailed,
                        "resolved Actor root diverged");
                }

                for (const SceneComponentRecord& componentRecord :
                     actorRecord.m_Components)
                {
                    const Ant::Scene::SceneObjectResolveResult componentResolved =
                        registry.ResolveComponent(componentRecord.m_Id);
                    const Ant::Scene::ActorComponent* component =
                        componentResolved.m_Component;
                    const Ant::Reflection::TypeInfo* componentType =
                        services.m_TypeRegistry->FindType(
                            componentRecord.m_TypeName);
                    const Ant::Scene::SceneComponentTypeDescriptor* descriptor =
                        component != nullptr
                            ? Ant::Scene::FindSceneComponentTypeDescriptor(
                                  *services.m_TypeRegistry,
                                  *component)
                            : nullptr;
                    if (!componentResolved.IsResolved() || component == nullptr ||
                        componentType == nullptr || descriptor == nullptr ||
                        descriptor->GetReflectedTypeName() !=
                            componentRecord.m_TypeName ||
                        component->GetOwner() != actor ||
                        !ObjectPropertiesMatch(
                            component,
                            *componentType,
                            componentRecord.m_Properties,
                            *services.m_TypeRegistry,
                            error) ||
                        !ResolvedObjectReferencesMatch(
                            *componentType,
                            componentRecord.m_Properties,
                            *services.m_TypeRegistry,
                            registry,
                            error))
                    {
                        return Failure<SceneResolvedValidationResult>(
                            SceneOperationStatus::ResolvedValidationFailed,
                            error.empty()
                                ? "resolved Component diverged"
                                : std::move(error));
                    }

                    const Ant::Scene::SceneComponent* sceneComponent =
                        Ant::Scene::TryGetSceneComponent(*component);
                    if (sceneComponent == nullptr)
                    {
                        if (!componentRecord.m_ParentId.IsZero())
                        {
                            return Failure<SceneResolvedValidationResult>(
                                SceneOperationStatus::ResolvedValidationFailed,
                                "ordinary ActorComponent gained a parent");
                        }
                        continue;
                    }
                    const Ant::Scene::SceneComponent* parent =
                        sceneComponent->GetAttachParent();
                    if (componentRecord.m_ParentId.IsZero())
                    {
                        if (parent != nullptr)
                        {
                            return Failure<SceneResolvedValidationResult>(
                                SceneOperationStatus::ResolvedValidationFailed,
                                "parentless Component gained a parent");
                        }
                    }
                    else
                    {
                        if (parent == nullptr ||
                            parent->GetSceneObjectId() !=
                                componentRecord.m_ParentId ||
                            componentRecord.m_SiblingOrder >=
                                parent->GetAttachChildCount() ||
                            parent->GetAttachChild(static_cast<std::size_t>(
                                componentRecord.m_SiblingOrder)) != sceneComponent)
                        {
                            return Failure<SceneResolvedValidationResult>(
                                SceneOperationStatus::ResolvedValidationFailed,
                                "resolved Component parent or sibling order diverged");
                        }
                    }
                    if (const auto* box = dynamic_cast<const Ant::Scene::BoxColliderComponent*>(sceneComponent))
                    {
                        const auto geometry = Ant::Scene::ResolveBoxCollider(*box);
                        if (!geometry)
                        {
                            return Failure<SceneResolvedValidationResult>(
                                SceneOperationStatus::ResolvedValidationFailed,
                                Ant::Scene::FormatBoxColliderDiagnostic(actorRecord.m_Id, componentRecord.m_Id,
                                    geometry.GetError()));
                        }
                    }
                }
            }
            state->m_bResolvedValidated = true;
            return SceneResolvedValidationResult::Success();
        }
        catch (const std::bad_alloc&)
        {
            return Failure<SceneResolvedValidationResult>(
                SceneOperationStatus::AllocationFailed,
                "resolved staging validation allocation failed");
        }
        catch (...)
        {
            return Failure<SceneResolvedValidationResult>(
                SceneOperationStatus::ResolvedValidationFailed,
                "resolved staging validation threw");
        }
    }

    SceneReplacementPreparationResult PrepareSceneReplacement(
        InstantiatedSceneLoad&& load,
        Ant::Scene::World& destination)
    {
        InstantiatedSceneLoad::State* state = SceneV2SerializerAccess::Get(load);
        const ValidatedSceneDocument::State* documentState = state != nullptr
            ? SceneV2SerializerAccess::Get(state->m_Document)
            : nullptr;
        if (state == nullptr || state->m_StagingWorld == nullptr ||
            documentState == nullptr || !state->m_bResolvedValidated ||
            destination.GetTypeRegistry() != documentState->m_TypeRegistry ||
            destination.GetActorTypeCatalog() !=
                documentState->m_ActorTypeCatalog)
        {
            return Failure<SceneReplacementPreparationResult>(
                SceneOperationStatus::ReplacementPrepareFailed,
                "scene replacement requires a resolved token and exact destination services");
        }

        Ant::Scene::WorldReplacementPreparation prepared =
            destination.PrepareReplacement(std::move(*state->m_StagingWorld));
        if (!prepared.HasValue())
        {
            return Failure<SceneReplacementPreparationResult>(
                prepared.GetError() ==
                        Ant::Scene::WorldReplacementPrepareError::AllocationFailed
                    ? SceneOperationStatus::AllocationFailed
                    : SceneOperationStatus::ReplacementPrepareFailed,
                "World rejected the prepared scene replacement");
        }
        return SceneReplacementPreparationResult::Success(
            std::move(prepared.GetValue()));
    }

    SceneCaptureResult CaptureSceneDocument(
        const Ant::Scene::World& world,
        Ant::Guid sceneId,
        SceneValidationServices services)
    {
        if (sceneId.IsZero() || !ServicesAreValid(services) ||
            world.GetTypeRegistry() != services.m_TypeRegistry ||
            world.GetActorTypeCatalog() != services.m_ActorTypeCatalog)
        {
            return Failure<SceneCaptureResult>(
                SceneOperationStatus::CaptureFailed,
                "scene capture requires a non-zero SceneId and exact World services");
        }

        Ant::Scene::WorldAuthoringSnapshotCaptureResult captured =
            world.CaptureAuthoringSnapshot(
                *services.m_TypeRegistry,
                *services.m_ActorTypeCatalog);
        if (captured.m_Status !=
                Ant::Scene::WorldAuthoringSnapshotCaptureStatus::Captured ||
            captured.m_Snapshot == nullptr)
        {
            return Failure<SceneCaptureResult>(
                captured.m_Status ==
                        Ant::Scene::WorldAuthoringSnapshotCaptureStatus::
                            AllocationFailed
                    ? SceneOperationStatus::AllocationFailed
                    : SceneOperationStatus::CaptureFailed,
                "World authoring snapshot capture failed");
        }

        try
        {
            const Ant::Scene::WorldAuthoringSnapshot& snapshot =
                *captured.m_Snapshot;
            SceneDocument document;
            document.m_SceneId = sceneId;
            document.m_Actors.reserve(snapshot.GetActors().size());
            document.m_ComponentOrder.assign(
                snapshot.GetGlobalComponentOrder().begin(),
                snapshot.GetGlobalComponentOrder().end());

            std::string error;
            for (const Ant::Scene::WorldAuthoringSnapshotActor& actorSnapshot :
                 snapshot.GetActors())
            {
                if (actorSnapshot.m_Object == nullptr)
                {
                    return Failure<SceneCaptureResult>(
                        SceneOperationStatus::CaptureFailed,
                        "World snapshot contains a null Actor");
                }
                const std::string_view typeName =
                    services.m_ActorTypeCatalog->GetReflectedTypeName(
                        *actorSnapshot.m_Object);
                const Ant::Scene::ActorTypeDescriptor* actorDescriptor =
                    services.m_ActorTypeCatalog->FindType(typeName);
                const Ant::Reflection::TypeInfo* actorType =
                    services.m_TypeRegistry->FindType(typeName);
                if (typeName.empty() || actorDescriptor == nullptr ||
                    actorType == nullptr ||
                    actorDescriptor->GetTypeId() != actorType->GetId())
                {
                    return Failure<SceneCaptureResult>(
                        SceneOperationStatus::CaptureFailed,
                        "World snapshot Actor has no exact reflected type");
                }

                SceneActorRecord actor;
                actor.m_Id = actorSnapshot.m_Id;
                actor.m_TypeName = std::string(typeName);
                actor.m_Label = actorSnapshot.m_Object->GetName();
                actor.m_RootComponentId = actorSnapshot.m_RootComponentId;
                if (!CaptureObjectProperties(
                        actorSnapshot.m_Object,
                        *actorType,
                        *services.m_TypeRegistry,
                        actor.m_Properties,
                        error))
                {
                    return Failure<SceneCaptureResult>(
                        SceneOperationStatus::CaptureFailed,
                        std::move(error));
                }

                for (const std::size_t componentIndex :
                     actorSnapshot.m_ComponentIndices)
                {
                    if (componentIndex >= snapshot.GetComponents().size())
                    {
                        return Failure<SceneCaptureResult>(
                            SceneOperationStatus::CaptureFailed,
                            "World snapshot Component index is out of range");
                    }
                    const Ant::Scene::WorldAuthoringSnapshotComponent&
                        componentSnapshot =
                            snapshot.GetComponents()[componentIndex];
                    if (componentSnapshot.m_Object == nullptr)
                    {
                        return Failure<SceneCaptureResult>(
                            SceneOperationStatus::CaptureFailed,
                            "World snapshot contains a null Component");
                    }
                    const Ant::Scene::SceneComponentTypeDescriptor* descriptor =
                        Ant::Scene::FindSceneComponentTypeDescriptor(
                            *services.m_TypeRegistry,
                            *componentSnapshot.m_Object);
                    if (descriptor == nullptr)
                    {
                        return Failure<SceneCaptureResult>(
                            SceneOperationStatus::CaptureFailed,
                            "World snapshot Component has no exact reflected type");
                    }
                    const Ant::Reflection::TypeInfo* componentType =
                        services.m_TypeRegistry->FindType(
                            descriptor->GetReflectedTypeName());
                    if (componentType == nullptr ||
                        componentType->GetId() != descriptor->GetTypeId())
                    {
                        return Failure<SceneCaptureResult>(
                            SceneOperationStatus::CaptureFailed,
                            "World snapshot Component descriptor diverged");
                    }

                    SceneComponentRecord component;
                    component.m_Id = componentSnapshot.m_Id;
                    component.m_TypeName =
                        std::string(descriptor->GetReflectedTypeName());
                    component.m_OwnerId = componentSnapshot.m_OwnerId;
                    component.m_ParentId = componentSnapshot.m_ParentId;
                    component.m_SiblingOrder = componentSnapshot.m_SiblingOrder;
                    if (!CaptureObjectProperties(
                            componentSnapshot.m_Object,
                            *componentType,
                            *services.m_TypeRegistry,
                            component.m_Properties,
                            error))
                    {
                        return Failure<SceneCaptureResult>(
                            SceneOperationStatus::CaptureFailed,
                            std::move(error));
                    }
                    actor.m_Components.push_back(component);
                }
                document.m_Actors.push_back(actor);
            }

            if (world.ValidateAuthoringSnapshot(snapshot) !=
                Ant::Scene::WorldAuthoringSnapshotValidationStatus::Valid)
            {
                return Failure<SceneCaptureResult>(
                    SceneOperationStatus::CaptureFailed,
                    "World changed while Serializable properties were captured");
            }
            return ValidateSceneDocument(std::move(document), services);
        }
        catch (const std::bad_alloc&)
        {
            return Failure<SceneCaptureResult>(
                SceneOperationStatus::AllocationFailed,
                "scene capture allocation failed");
        }
        catch (...)
        {
            return Failure<SceneCaptureResult>(
                SceneOperationStatus::CaptureFailed,
                "scene capture getter or validation threw");
        }
    }

    SceneWriteResult WriteSceneDocument(
        const ValidatedSceneDocument& validated)
    {
        const ValidatedSceneDocument::State* state =
            SceneV2SerializerAccess::Get(validated);
        if (state == nullptr)
        {
            return Failure<SceneWriteResult>(
                SceneOperationStatus::WriteFailed,
                "validated scene document token is invalid");
        }
        const SceneDocument& document = *state->m_Document;
        try
        {
            Ant::Json::Value::Array actors;
            actors.reserve(document.m_Actors.size());
            for (const SceneActorRecord& actor : document.m_Actors)
            {
                actors.push_back(ActorRecordToJson(actor));
            }
            Ant::Json::Value::Array componentOrder;
            componentOrder.reserve(document.m_ComponentOrder.size());
            for (const Ant::Scene::SceneObjectId id : document.m_ComponentOrder)
            {
                componentOrder.push_back(
                    Ant::Json::Value::FromString(id.ToString()));
            }
            Ant::Json::Value::Object root;
            root.emplace("Actors", Ant::Json::Value::FromArray(std::move(actors)));
            root.emplace(
                "ComponentOrder",
                Ant::Json::Value::FromArray(std::move(componentOrder)));
            root.emplace("FileVersion", Ant::Json::Value::FromInt64(2));
            if (!document.m_EditorFolders.empty())
            {
                Ant::Json::Value::Object folders;
                for (const auto& [path,rgb]:document.m_EditorFolders)
                    folders.emplace(path,Ant::Json::Value::FromUInt64(rgb));
                root.emplace("EditorFolders",Ant::Json::Value::FromObject(std::move(folders)));
            }
            if (!document.m_LegacyGameplayBindingDigest.empty())
                root.emplace("LegacyGameplayBindingDigest",
                    Ant::Json::Value::FromString(document.m_LegacyGameplayBindingDigest));
            if (!document.m_PrefabInstances.empty())
                root.emplace("PrefabInstances", WritePrefabInstances(document));
            root.emplace(
                "SceneId",
                Ant::Json::Value::FromString(document.m_SceneId.ToString()));
            const Ant::Json::WriteResult written = Ant::Json::TryWrite(
                Ant::Json::Value::FromObject(std::move(root)),
                true);
            if (!written.HasValue())
            {
                return Failure<SceneWriteResult>(
                    SceneOperationStatus::WriteFailed,
                    written.GetError().m_Message);
            }
            std::string output = written.GetValue();
            output.push_back('\n');
            return SceneWriteResult::SuccessInPlace(output);
        }
        catch (const std::bad_alloc&)
        {
            return Failure<SceneWriteResult>(
                SceneOperationStatus::AllocationFailed,
                "scene write allocation failed");
        }
    }

    SceneSaveResult SaveWorld(
        const Ant::Scene::World& world,
        Ant::Guid sceneId,
        SceneValidationServices services)
    {
        SceneSaveResult result;
        if (sceneId.IsZero())
        {
            result.m_Status = SceneSaveStatus::InvalidSceneId;
            result.m_Diagnostics.AddError(
                "scene save requires a non-zero SceneId",
                0);
            return result;
        }

        SceneCaptureResult captured =
            CaptureSceneDocument(world, sceneId, services);
        if (!captured.HasValue())
        {
            result.m_Status = captured.GetError().m_Status ==
                    SceneOperationStatus::AllocationFailed
                ? SceneSaveStatus::AllocationFailed
                : SceneSaveStatus::CaptureFailed;
            result.m_Diagnostics =
                std::move(captured.GetError().m_Diagnostics);
            return result;
        }
        SceneWriteResult written = WriteSceneDocument(captured.GetValue());
        if (!written.HasValue())
        {
            result.m_Status = written.GetError().m_Status ==
                    SceneOperationStatus::AllocationFailed
                ? SceneSaveStatus::AllocationFailed
                : SceneSaveStatus::WriteFailed;
            result.m_Diagnostics =
                std::move(written.GetError().m_Diagnostics);
            return result;
        }
        result.m_Status = SceneSaveStatus::Saved;
        result.m_Text = std::move(written.GetValue());
        return result;
    }
}
