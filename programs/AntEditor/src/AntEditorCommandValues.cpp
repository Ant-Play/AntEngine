#include "AntEditorCommandValues.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace Ant::Editor::CommandJson
{
    namespace
    {
        double Number(const Json& value)
        {
            switch (value.GetType())
            {
            case JsonType::Integer: return static_cast<double>(value.GetInteger());
            case JsonType::UnsignedInteger: return static_cast<double>(value.GetUnsignedInteger());
            case JsonType::Number: return value.GetNumber();
            default: throw std::runtime_error("Expected a JSON number");
            }
        }

        float Float(double number)
        {
            if (std::abs(number) > std::numeric_limits<float>::max()) throw std::runtime_error("Number exceeds Float range");
            return static_cast<float>(number);
        }

        template<std::size_t N>
        std::array<double, N> Numbers(const Json& value)
        {
            if (value.GetType() != JsonType::Array || value.GetArray().size() != N)
                throw std::runtime_error("Expected an array of " + std::to_string(N) + " numbers");
            std::array<double, N> result{};
            std::ranges::transform(value.GetArray(), result.begin(), Number);
            return result;
        }

        Json Array(std::initializer_list<double> numbers)
        {
            Json::Array result;
            for (double n : numbers) result.push_back(Json::FromDouble(n));
            return Json::FromArray(std::move(result));
        }

        Ant::Math::Vector3 ReadVector(const Json& value)
        {
            const auto v = Numbers<3>(value);
            return {v[0], v[1], v[2]};
        }

        Json WriteVector(const Ant::Math::Vector3& v) { return Array({v.X(), v.Y(), v.Z()}); }

        Ant::Math::Quaternion ReadQuaternion(const Json& value)
        {
            const auto v = Numbers<4>(value);
            return {v[0], v[1], v[2], v[3]};
        }

        Json WriteQuaternion(const Ant::Math::Quaternion& q) { return Array({q.X(), q.Y(), q.Z(), q.W()}); }
    }

    const Json* OptionalField(const Json& object, std::string_view key)
    {
        if (object.GetType() != JsonType::Object) throw std::runtime_error("Expected a JSON object");
        const auto& fields = object.GetObject();
        auto it = fields.find(key);
        return it == fields.end() ? nullptr : &it->second;
    }

    const Json& Field(const Json& object, std::string_view key)
    {
        if (const Json* value = OptionalField(object, key)) return *value;
        throw std::runtime_error("Missing field '" + std::string(key) + "'");
    }

    void CheckFields(const Json& object, std::initializer_list<std::string_view> allowed)
    {
        if (object.GetType() != JsonType::Object) throw std::runtime_error("Expected a JSON object");
        for (const auto& [key, value] : object.GetObject())
            if (std::find(allowed.begin(), allowed.end(), key) == allowed.end())
                throw std::runtime_error("Unknown field '" + key + "'");
    }

    const std::string& String(const Json& value)
    {
        if (value.GetType() != JsonType::String) throw std::runtime_error("Expected a JSON string");
        return value.GetString();
    }

    std::filesystem::path Path(const std::string& text)
    {
        if (text.empty() || text.find('\0') != std::string::npos) throw std::runtime_error("Expected a non-empty file path");
        const auto* first = reinterpret_cast<const char8_t*>(text.data());
        return std::filesystem::path(std::u8string_view(first, text.size()));
    }

    std::string PathText(const std::filesystem::path& path)
    {
        const auto text = path.generic_u8string();
        return {reinterpret_cast<const char*>(text.data()), text.size()};
    }

    Ant::Math::Transform ReadTransform(const Json& value, Ant::Math::Transform base)
    {
        CheckFields(value, {"location", "rotation", "scale"});
        if (value.GetObject().empty()) throw std::runtime_error("Expected location, rotation or scale");
        if (const Json* field = OptionalField(value, "location")) base.SetLocation(ReadVector(*field));
        if (const Json* field = OptionalField(value, "rotation")) base.SetRotation(ReadQuaternion(*field));
        if (const Json* field = OptionalField(value, "scale")) base.SetScale(ReadVector(*field));
        return base;
    }

    Ant::Reflection::PropertyValue ReadProperty(Ant::Reflection::PropertyValueType type, const Json& value)
    {
        using Value = Ant::Reflection::PropertyValue;
        using Type = Ant::Reflection::PropertyValueType;
        switch (type)
        {
        case Type::Bool:
            if (value.GetType() == JsonType::Bool) return Value::FromBool(value.GetBool());
            break;
        case Type::Int64:
            if (value.GetType() == JsonType::Integer) return Value::FromInt64(value.GetInteger());
            if (value.IsUnsignedInteger() && std::in_range<std::int64_t>(value.GetUnsignedInteger()))
                return Value::FromInt64(static_cast<std::int64_t>(value.GetUnsignedInteger()));
            break;
        case Type::UInt64:
            if (value.IsUnsignedInteger()) return Value::FromUInt64(value.GetUnsignedInteger());
            if (value.GetType() == JsonType::Integer && value.GetInteger() >= 0)
                return Value::FromUInt64(static_cast<std::uint64_t>(value.GetInteger()));
            break;
        case Type::Float: return Value::FromFloat(Float(Number(value)));
        case Type::Double: return Value::FromDouble(Number(value));
        case Type::String: return Value::FromString(String(value));
        case Type::Vector2:
        {
            const auto v = Numbers<2>(value);
            return Value::FromVector2(Ant::Math::Vector2(v[0], v[1]));
        }
        case Type::Vector3: return Value::FromVector3(ReadVector(value));
        case Type::Quaternion: return Value::FromQuaternion(ReadQuaternion(value));
        case Type::LinearColor:
        {
            const auto v = Numbers<4>(value);
            return Value::FromLinearColor(Ant::Math::LinearColor(Float(v[0]), Float(v[1]), Float(v[2]), Float(v[3])));
        }
        case Type::Transform:
            for (auto key : {"location", "rotation", "scale"}) (void)Field(value, key);
            return Value::FromTransform(ReadTransform(value, Ant::Math::Transform::Identity()));
        case Type::AssetReference: return Value::FromAssetReference(value.IsNull() ? "" : String(value));
        case Type::SceneObjectReference:
        {
            Ant::Scene::SceneObjectId id;
            if (!value.IsNull() && !Ant::Scene::SceneObjectId::TryParse(String(value), id))
                throw std::runtime_error("Expected a scene object GUID or null");
            return Value::FromSceneObjectReference(id);
        }
        default: break;
        }
        throw std::runtime_error("JSON value does not match the reflected property type");
    }

    Json WriteProperty(const Ant::Reflection::PropertyValue& value)
    {
        using Type = Ant::Reflection::PropertyValueType;
        switch (value.GetType())
        {
        case Type::Bool: return Json::FromBool(value.AsBool());
        case Type::Int64: return Json::FromInt64(value.AsInt64());
        case Type::UInt64: return Json::FromUInt64(value.AsUInt64());
        case Type::Float: return Json::FromFloat(value.AsFloat());
        case Type::Double: return Json::FromDouble(value.AsDouble());
        case Type::String: return Json::FromString(value.AsString());
        case Type::Vector2: return Array({value.AsVector2().X(), value.AsVector2().Y()});
        case Type::Vector3: return WriteVector(value.AsVector3());
        case Type::Quaternion: return WriteQuaternion(value.AsQuaternion());
        case Type::LinearColor:
        {
            const auto& c = value.AsLinearColor();
            return Array({c.R(), c.G(), c.B(), c.A()});
        }
        case Type::Transform:
        {
            const auto& t = value.AsTransform();
            return Json::FromObject({{"location", WriteVector(t.GetLocation())}, {"rotation", WriteQuaternion(t.GetRotation())},
                {"scale", WriteVector(t.GetScale())}});
        }
        case Type::AssetReference: return Json::FromString(value.AsAssetReference().m_Path);
        case Type::SceneObjectReference:
            return value.AsSceneObjectReference().m_Id.IsValid() ? Json::FromString(value.AsSceneObjectReference().m_Id.ToString()) : Json::Null();
        default: return Json::Null();
        }
    }
}
