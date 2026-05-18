#pragma once

#include <Ant/Math/MathCommon.h>
#include <Ant/Math/Quaternion.h>
#include <Ant/Math/Transform.h>
#include <Ant/Math/Vector.h>

namespace Ant::Math
{
    class TranslationTransform3
    {
    public:
        constexpr TranslationTransform3() noexcept = default;

        constexpr explicit TranslationTransform3(const Vector3& offset) noexcept
            : m_Offset(offset)
        {
        }

        constexpr const Vector3& Offset() const noexcept { return m_Offset; }

        constexpr Vector3 TransformPoint(const Vector3& point) const noexcept
        {
            return point + m_Offset;
        }

        constexpr Vector3 TransformVector(const Vector3& vector) const noexcept
        {
            return vector;
        }

        constexpr TranslationTransform3 Inversed() const noexcept
        {
            return TranslationTransform3(-m_Offset);
        }

        constexpr Transform ToTransform() const noexcept
        {
            return Transform(m_Offset, Quaternion::Identity(), Vector3(1.0f, 1.0f, 1.0f));
        }

    private:
        Vector3 m_Offset = Vector3::Zero();
    };

    class ScaleTransform3
    {
    public:
        constexpr ScaleTransform3() noexcept = default;

        constexpr explicit ScaleTransform3(const Vector3& scale) noexcept
            : m_Scale(scale)
        {
        }

        constexpr const Vector3& Scale() const noexcept { return m_Scale; }

        constexpr Vector3 TransformPoint(const Vector3& point) const noexcept
        {
            return ScaleVector(point, m_Scale);
        }

        constexpr Vector3 TransformVector(const Vector3& vector) const noexcept
        {
            return ScaleVector(vector, m_Scale);
        }

        constexpr ScaleTransform3 Inversed() const noexcept
        {
            return ScaleTransform3(SafeReciprocal(m_Scale));
        }

        constexpr Transform ToTransform() const noexcept
        {
            return Transform(Vector3::Zero(), Quaternion::Identity(), m_Scale);
        }

    private:
        static constexpr Vector3 ScaleVector(const Vector3& value, const Vector3& scale) noexcept
        {
            return Vector3(value.X() * scale.X(), value.Y() * scale.Y(), value.Z() * scale.Z());
        }

        static constexpr float SafeReciprocal(float value) noexcept
        {
            return IsNearlyZero(value) ? 0.0f : (1.0f / value);
        }

        static constexpr Vector3 SafeReciprocal(const Vector3& value) noexcept
        {
            return Vector3(SafeReciprocal(value.X()), SafeReciprocal(value.Y()), SafeReciprocal(value.Z()));
        }

        Vector3 m_Scale = Vector3(1.0f, 1.0f, 1.0f);
    };

    class RotationTransform3
    {
    public:
        constexpr RotationTransform3() noexcept = default;

        explicit RotationTransform3(const Quaternion& rotation) noexcept
            : m_Rotation(rotation.Normalized())
        {
        }

        constexpr const Quaternion& Rotation() const noexcept { return m_Rotation; }

        Vector3 TransformPoint(const Vector3& point) const noexcept
        {
            return m_Rotation.RotateVector(point);
        }

        Vector3 TransformVector(const Vector3& vector) const noexcept
        {
            return m_Rotation.RotateVector(vector);
        }

        RotationTransform3 Inversed() const noexcept
        {
            return RotationTransform3(m_Rotation.Inversed());
        }

        constexpr Transform ToTransform() const noexcept
        {
            return Transform(Vector3::Zero(), m_Rotation, Vector3(1.0f, 1.0f, 1.0f));
        }

    private:
        Quaternion m_Rotation = Quaternion::Identity();
    };

    class RigidTransform3
    {
    public:
        constexpr RigidTransform3() noexcept = default;

        RigidTransform3(const Vector3& translation, const Quaternion& rotation) noexcept
            : m_Translation(translation)
            , m_Rotation(rotation.Normalized())
        {
        }

        constexpr const Vector3& Translation() const noexcept { return m_Translation; }
        constexpr const Quaternion& Rotation() const noexcept { return m_Rotation; }

        Vector3 TransformPoint(const Vector3& point) const noexcept
        {
            return TransformVector(point) + m_Translation;
        }

        Vector3 TransformVector(const Vector3& vector) const noexcept
        {
            return m_Rotation.RotateVector(vector);
        }

        RigidTransform3 Inversed() const noexcept
        {
            const Quaternion inverseRotation = m_Rotation.Inversed();
            return RigidTransform3(inverseRotation.RotateVector(-m_Translation), inverseRotation);
        }

        constexpr Transform ToTransform() const noexcept
        {
            return Transform(m_Translation, m_Rotation, Vector3(1.0f, 1.0f, 1.0f));
        }

        static RigidTransform3 FromTransform(const Transform& transform) noexcept
        {
            return RigidTransform3(transform.GetPosition(), transform.GetRotation());
        }

    private:
        Vector3 m_Translation = Vector3::Zero();
        Quaternion m_Rotation = Quaternion::Identity();
    };

    inline RigidTransform3 Compose(const TranslationTransform3& parent, const RotationTransform3& child) noexcept
    {
        return RigidTransform3(parent.Offset(), child.Rotation());
    }

    inline RigidTransform3 Compose(const RigidTransform3& parent, const RigidTransform3& child) noexcept
    {
        return RigidTransform3(
            parent.TransformPoint(child.Translation()),
            child.Rotation() * parent.Rotation());
    }
}
