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

        constexpr explicit TranslationTransform3(const Vector3f& offset) noexcept
            : m_Offset(offset)
        {
        }

        constexpr const Vector3f& Offset() const noexcept { return m_Offset; }

        constexpr Vector3f TransformPoint(const Vector3f& point) const noexcept
        {
            return point + m_Offset;
        }

        constexpr Vector3f TransformVector(const Vector3f& vector) const noexcept
        {
            return vector;
        }

        constexpr TranslationTransform3 Inversed() const noexcept
        {
            return TranslationTransform3(-m_Offset);
        }

        constexpr Transform3f ToTransform() const noexcept
        {
            return Transform3f(m_Offset, Quaternionf::Identity(), Vector3f(1.0f, 1.0f, 1.0f));
        }

    private:
        Vector3f m_Offset = Vector3f::Zero();
    };

    class ScaleTransform3
    {
    public:
        constexpr ScaleTransform3() noexcept = default;

        constexpr explicit ScaleTransform3(const Vector3f& scale) noexcept
            : m_Scale(scale)
        {
        }

        constexpr const Vector3f& Scale() const noexcept { return m_Scale; }

        constexpr Vector3f TransformPoint(const Vector3f& point) const noexcept
        {
            return ScaleVector(point, m_Scale);
        }

        constexpr Vector3f TransformVector(const Vector3f& vector) const noexcept
        {
            return ScaleVector(vector, m_Scale);
        }

        constexpr ScaleTransform3 Inversed() const noexcept
        {
            return ScaleTransform3(SafeReciprocal(m_Scale));
        }

        constexpr Transform3f ToTransform() const noexcept
        {
            return Transform3f(Vector3f::Zero(), Quaternionf::Identity(), m_Scale);
        }

    private:
        static constexpr Vector3f ScaleVector(const Vector3f& value, const Vector3f& scale) noexcept
        {
            return Vector3f(value.X() * scale.X(), value.Y() * scale.Y(), value.Z() * scale.Z());
        }

        static constexpr float SafeReciprocal(float value) noexcept
        {
            return IsNearlyZero(value) ? 0.0f : (1.0f / value);
        }

        static constexpr Vector3f SafeReciprocal(const Vector3f& value) noexcept
        {
            return Vector3f(SafeReciprocal(value.X()), SafeReciprocal(value.Y()), SafeReciprocal(value.Z()));
        }

        Vector3f m_Scale = Vector3f(1.0f, 1.0f, 1.0f);
    };

    class RotationTransform3
    {
    public:
        constexpr RotationTransform3() noexcept = default;

        explicit RotationTransform3(const Quaternionf& rotation) noexcept
            : m_Rotation(rotation.Normalized())
        {
        }

        constexpr const Quaternionf& Rotation() const noexcept { return m_Rotation; }

        Vector3f TransformPoint(const Vector3f& point) const noexcept
        {
            return m_Rotation.RotateVector(point);
        }

        Vector3f TransformVector(const Vector3f& vector) const noexcept
        {
            return m_Rotation.RotateVector(vector);
        }

        RotationTransform3 Inversed() const noexcept
        {
            return RotationTransform3(m_Rotation.Inversed());
        }

        constexpr Transform3f ToTransform() const noexcept
        {
            return Transform3f(Vector3f::Zero(), m_Rotation, Vector3f(1.0f, 1.0f, 1.0f));
        }

    private:
        Quaternionf m_Rotation = Quaternionf::Identity();
    };

    class RigidTransform3
    {
    public:
        constexpr RigidTransform3() noexcept = default;

        RigidTransform3(const Vector3f& translation, const Quaternionf& rotation) noexcept
            : m_Translation(translation)
            , m_Rotation(rotation.Normalized())
        {
        }

        constexpr const Vector3f& Translation() const noexcept { return m_Translation; }
        constexpr const Quaternionf& Rotation() const noexcept { return m_Rotation; }

        Vector3f TransformPoint(const Vector3f& point) const noexcept
        {
            return TransformVector(point) + m_Translation;
        }

        Vector3f TransformVector(const Vector3f& vector) const noexcept
        {
            return m_Rotation.RotateVector(vector);
        }

        RigidTransform3 Inversed() const noexcept
        {
            const Quaternionf inverseRotation = m_Rotation.Inversed();
            return RigidTransform3(inverseRotation.RotateVector(-m_Translation), inverseRotation);
        }

        constexpr Transform3f ToTransform() const noexcept
        {
            return Transform3f(m_Translation, m_Rotation, Vector3f(1.0f, 1.0f, 1.0f));
        }

        static RigidTransform3 FromTransform(const Transform3f& transform) noexcept
        {
            return RigidTransform3(transform.GetPosition(), transform.GetRotation());
        }

    private:
        Vector3f m_Translation = Vector3f::Zero();
        Quaternionf m_Rotation = Quaternionf::Identity();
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
