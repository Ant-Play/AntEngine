#include "PropertyValue.h"

namespace Ant::Reflection
{
    namespace
    {
        bool Equal(const Ant::Math::Vector2& lhs, const Ant::Math::Vector2& rhs) noexcept
        {
            return lhs.X() == rhs.X() && lhs.Y() == rhs.Y();
        }

        bool Equal(const Ant::Math::Vector3& lhs, const Ant::Math::Vector3& rhs) noexcept
        {
            return lhs.X() == rhs.X() && lhs.Y() == rhs.Y() && lhs.Z() == rhs.Z();
        }

        bool Equal(const Ant::Math::Quaternion& lhs, const Ant::Math::Quaternion& rhs) noexcept
        {
            return lhs.X() == rhs.X()
                && lhs.Y() == rhs.Y()
                && lhs.Z() == rhs.Z()
                && lhs.W() == rhs.W();
        }

        bool Equal(const Ant::Math::Transform& lhs, const Ant::Math::Transform& rhs) noexcept
        {
            const Ant::Math::Matrix4x4 lhsMatrix = lhs.ToMatrix();
            const Ant::Math::Matrix4x4 rhsMatrix = rhs.ToMatrix();
            for (int row = 0; row < 4; ++row)
            {
                for (int column = 0; column < 4; ++column)
                {
                    if (lhsMatrix.At(row, column) != rhsMatrix.At(row, column))
                    {
                        return false;
                    }
                }
            }
            return true;
        }

        bool Equal(const Ant::Math::LinearColor& lhs, const Ant::Math::LinearColor& rhs) noexcept
        {
            return lhs.R() == rhs.R()
                && lhs.G() == rhs.G()
                && lhs.B() == rhs.B()
                && lhs.A() == rhs.A();
        }
    }

    bool PropertyValue::IsSemanticallyEqual(const PropertyValue& other) const noexcept
    {
        if (m_Type != other.m_Type)
        {
            return false;
        }

        switch (m_Type)
        {
        case PropertyValueType::None:
            return true;
        case PropertyValueType::Bool:
            return AsBool() == other.AsBool();
        case PropertyValueType::Int64:
            return AsInt64() == other.AsInt64();
        case PropertyValueType::UInt64:
            return AsUInt64() == other.AsUInt64();
        case PropertyValueType::Float:
            return AsFloat() == other.AsFloat();
        case PropertyValueType::Double:
            return AsDouble() == other.AsDouble();
        case PropertyValueType::String:
            return AsString() == other.AsString();
        case PropertyValueType::Vector2:
            return Equal(AsVector2(), other.AsVector2());
        case PropertyValueType::Vector3:
            return Equal(AsVector3(), other.AsVector3());
        case PropertyValueType::Quaternion:
            return Equal(AsQuaternion(), other.AsQuaternion());
        case PropertyValueType::Transform:
            return Equal(AsTransform(), other.AsTransform());
        case PropertyValueType::LinearColor:
            return Equal(AsLinearColor(), other.AsLinearColor());
        case PropertyValueType::AssetReference:
            return AsAssetReference().m_Path == other.AsAssetReference().m_Path;
        case PropertyValueType::SceneObjectReference:
            return AsSceneObjectReference().m_Id == other.AsSceneObjectReference().m_Id;
        case PropertyValueType::Unsupported:
        default:
            return false;
        }
    }

    std::size_t PropertyValue::GetAccountedMemoryCost() const noexcept
    {
        switch (m_Type)
        {
        case PropertyValueType::String:
            return sizeof(PropertyValue) + AsString().capacity() + 1u;
        case PropertyValueType::AssetReference:
            return sizeof(PropertyValue) + AsAssetReference().m_Path.capacity() + 1u;
        default:
            return sizeof(PropertyValue);
        }
    }
}
