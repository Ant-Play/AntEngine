#pragma once

#include "Math/Color.h"
#include "Math/Quaternion.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Identifiers/SceneObjectId.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <variant>

namespace Ant::Reflection
{
    enum class PropertyValueType : std::uint8_t
    {
        None,
        Unsupported,
        Bool,
        Int64,
        UInt64,
        Float,
        Double,
        String,
        Vector2,
        Vector3,
        Quaternion,
        Transform,
        LinearColor,
        AssetReference,
        SceneObjectReference,
    };

    struct AssetReferenceValue
    {
        explicit AssetReferenceValue(const std::string& path)
            : m_Path(path)
        {
        }

        std::string m_Path;
    };

    struct SceneObjectReferenceValue
    {
        Ant::Scene::SceneObjectId m_Id;
    };

    struct EmptyPropertyValue
    {
    };

    class PropertyValue final
    {
    public:
        using Storage = std::variant<
            EmptyPropertyValue,
            bool,
            std::int64_t,
            std::uint64_t,
            float,
            double,
            std::string,
            Ant::Math::Vector2,
            Ant::Math::Vector3,
            Ant::Math::Quaternion,
            Ant::Math::Transform,
            Ant::Math::LinearColor,
            AssetReferenceValue,
            SceneObjectReferenceValue>;

        PropertyValue() = default;

        [[nodiscard]] PropertyValueType GetType() const noexcept
        {
            return m_Type;
        }

        [[nodiscard]] bool IsNone() const noexcept
        {
            return m_Type == PropertyValueType::None;
        }

        [[nodiscard]] bool AsBool() const { return std::get<bool>(m_Value); }
        [[nodiscard]] std::int64_t AsInt64() const { return std::get<std::int64_t>(m_Value); }
        [[nodiscard]] std::uint64_t AsUInt64() const { return std::get<std::uint64_t>(m_Value); }
        [[nodiscard]] float AsFloat() const { return std::get<float>(m_Value); }
        [[nodiscard]] double AsDouble() const { return std::get<double>(m_Value); }
        [[nodiscard]] const std::string& AsString() const { return std::get<std::string>(m_Value); }
        [[nodiscard]] const Ant::Math::Vector2& AsVector2() const { return std::get<Ant::Math::Vector2>(m_Value); }
        [[nodiscard]] const Ant::Math::Vector3& AsVector3() const { return std::get<Ant::Math::Vector3>(m_Value); }
        [[nodiscard]] const Ant::Math::Quaternion& AsQuaternion() const { return std::get<Ant::Math::Quaternion>(m_Value); }
        [[nodiscard]] const Ant::Math::Transform& AsTransform() const { return std::get<Ant::Math::Transform>(m_Value); }
        [[nodiscard]] const Ant::Math::LinearColor& AsLinearColor() const { return std::get<Ant::Math::LinearColor>(m_Value); }
        [[nodiscard]] const AssetReferenceValue& AsAssetReference() const { return std::get<AssetReferenceValue>(m_Value); }
        [[nodiscard]] const SceneObjectReferenceValue& AsSceneObjectReference() const { return std::get<SceneObjectReferenceValue>(m_Value); }

        [[nodiscard]] bool IsSemanticallyEqual(const PropertyValue& other) const noexcept;
        [[nodiscard]] std::size_t GetAccountedMemoryCost() const noexcept;

        static PropertyValue None() { return PropertyValue(); }
        static PropertyValue FromBool(bool value) { return PropertyValue(PropertyValueType::Bool, value); }
        static PropertyValue FromInt64(std::int64_t value) { return PropertyValue(PropertyValueType::Int64, value); }
        static PropertyValue FromUInt64(std::uint64_t value) { return PropertyValue(PropertyValueType::UInt64, value); }
        static PropertyValue FromFloat(float value) { return PropertyValue(PropertyValueType::Float, value); }
        static PropertyValue FromDouble(double value) { return PropertyValue(PropertyValueType::Double, value); }
        static PropertyValue FromString(const std::string& value)
        {
            return PropertyValue(
                PropertyValueType::String,
                std::in_place_type<std::string>,
                value);
        }
        static PropertyValue FromVector2(const Ant::Math::Vector2& value) { return PropertyValue(PropertyValueType::Vector2, value); }
        static PropertyValue FromVector3(const Ant::Math::Vector3& value) { return PropertyValue(PropertyValueType::Vector3, value); }
        static PropertyValue FromQuaternion(const Ant::Math::Quaternion& value) { return PropertyValue(PropertyValueType::Quaternion, value); }
        static PropertyValue FromTransform(const Ant::Math::Transform& value) { return PropertyValue(PropertyValueType::Transform, value); }
        static PropertyValue FromLinearColor(const Ant::Math::LinearColor& value) { return PropertyValue(PropertyValueType::LinearColor, value); }
        static PropertyValue FromAssetReference(const std::string& path)
        {
            return PropertyValue(
                PropertyValueType::AssetReference,
                std::in_place_type<AssetReferenceValue>,
                path);
        }
        static PropertyValue FromSceneObjectReference(Ant::Scene::SceneObjectId id)
        {
            return PropertyValue(
                PropertyValueType::SceneObjectReference,
                SceneObjectReferenceValue{ id });
        }

    private:
        template <typename TValue>
        PropertyValue(PropertyValueType type, TValue&& value)
            : m_Type(type)
            , m_Value(std::forward<TValue>(value))
        {
        }

        template <typename TValue, typename... TArgs>
        PropertyValue(
            PropertyValueType type,
            std::in_place_type_t<TValue> tag,
            TArgs&&... args)
            : m_Type(type)
            , m_Value(tag, std::forward<TArgs>(args)...)
        {
        }

        PropertyValueType m_Type = PropertyValueType::None;
        Storage m_Value;
    };

    template <typename T>
    struct PropertyValueTraits
    {
        static constexpr bool Supported = false;
    };

    template <>
    struct PropertyValueTraits<bool>
    {
        static constexpr bool Supported = true;
        static PropertyValue ToValue(bool value) { return PropertyValue::FromBool(value); }
        static bool FromValue(const PropertyValue& value) { return value.AsBool(); }
    };

    template <>
    struct PropertyValueTraits<std::int64_t>
    {
        static constexpr bool Supported = true;
        static PropertyValue ToValue(std::int64_t value) { return PropertyValue::FromInt64(value); }
        static std::int64_t FromValue(const PropertyValue& value) { return value.AsInt64(); }
    };

    template <>
    struct PropertyValueTraits<std::uint64_t>
    {
        static constexpr bool Supported = true;
        static PropertyValue ToValue(std::uint64_t value) { return PropertyValue::FromUInt64(value); }
        static std::uint64_t FromValue(const PropertyValue& value) { return value.AsUInt64(); }
    };

    template <>
    struct PropertyValueTraits<float>
    {
        static constexpr bool Supported = true;
        static PropertyValue ToValue(float value) { return PropertyValue::FromFloat(value); }
        static float FromValue(const PropertyValue& value) { return value.AsFloat(); }
    };

    template <>
    struct PropertyValueTraits<double>
    {
        static constexpr bool Supported = true;
        static PropertyValue ToValue(double value) { return PropertyValue::FromDouble(value); }
        static double FromValue(const PropertyValue& value) { return value.AsDouble(); }
    };

    template <>
    struct PropertyValueTraits<std::string>
    {
        static constexpr bool Supported = true;
        static PropertyValue ToValue(const std::string& value) { return PropertyValue::FromString(value); }
        static std::string FromValue(const PropertyValue& value) { return value.AsString(); }
    };

    template <>
    struct PropertyValueTraits<Ant::Math::Vector2>
    {
        static constexpr bool Supported = true;
        static PropertyValue ToValue(const Ant::Math::Vector2& value) { return PropertyValue::FromVector2(value); }
        static Ant::Math::Vector2 FromValue(const PropertyValue& value) { return value.AsVector2(); }
    };

    template <>
    struct PropertyValueTraits<Ant::Math::Vector3>
    {
        static constexpr bool Supported = true;
        static PropertyValue ToValue(const Ant::Math::Vector3& value) { return PropertyValue::FromVector3(value); }
        static Ant::Math::Vector3 FromValue(const PropertyValue& value) { return value.AsVector3(); }
    };

    template <>
    struct PropertyValueTraits<Ant::Math::Quaternion>
    {
        static constexpr bool Supported = true;
        static PropertyValue ToValue(const Ant::Math::Quaternion& value) { return PropertyValue::FromQuaternion(value); }
        static Ant::Math::Quaternion FromValue(const PropertyValue& value) { return value.AsQuaternion(); }
    };

    template <>
    struct PropertyValueTraits<Ant::Math::Transform>
    {
        static constexpr bool Supported = true;
        static PropertyValue ToValue(const Ant::Math::Transform& value) { return PropertyValue::FromTransform(value); }
        static Ant::Math::Transform FromValue(const PropertyValue& value) { return value.AsTransform(); }
    };

    template <>
    struct PropertyValueTraits<Ant::Math::LinearColor>
    {
        static constexpr bool Supported = true;
        static PropertyValue ToValue(const Ant::Math::LinearColor& value) { return PropertyValue::FromLinearColor(value); }
        static Ant::Math::LinearColor FromValue(const PropertyValue& value) { return value.AsLinearColor(); }
    };

    template <>
    struct PropertyValueTraits<Ant::Scene::SceneObjectId>
    {
        static constexpr bool Supported = true;
        static PropertyValue ToValue(Ant::Scene::SceneObjectId value)
        {
            return PropertyValue::FromSceneObjectReference(value);
        }
        static Ant::Scene::SceneObjectId FromValue(const PropertyValue& value)
        {
            return value.AsSceneObjectReference().m_Id;
        }
    };
}
