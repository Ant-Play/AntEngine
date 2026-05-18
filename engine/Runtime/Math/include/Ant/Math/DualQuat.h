#pragma once

#include <Ant/Math/MathCommon.h>
#include <Ant/Math/Quaternion.h>
#include <Ant/Math/Transform.h>
#include <Ant/Math/Vector.h>

namespace Ant::Math
{
    class DualQuaternion
    {
    public:
        constexpr DualQuaternion() noexcept = default;

        constexpr DualQuaternion(const Quaternion& real, const Quaternion& dual) noexcept
            : m_Real(real)
            , m_Dual(dual)
        {
        }

        static constexpr DualQuaternion Identity() noexcept
        {
            return DualQuaternion(Quaternion::Identity(), Quaternion(0.0f, 0.0f, 0.0f, 0.0f));
        }

        static DualQuaternion FromRotationTranslation(const Quaternion& rotation, const Vector3& translation) noexcept
        {
            const Quaternion real = rotation.Normalized();
            const Quaternion translationQuat(translation.X(), translation.Y(), translation.Z(), 0.0f);
            return DualQuaternion(real, Scale(translationQuat * real, 0.5f));
        }

        // Dual quaternions in this module represent rigid transforms only; scale and shear are intentionally ignored.
        static DualQuaternion FromTransform(const Transform& transform) noexcept
        {
            return FromRotationTranslation(transform.GetRotation(), transform.GetPosition());
        }

        constexpr const Quaternion& Real() const noexcept { return m_Real; }
        constexpr const Quaternion& Dual() const noexcept { return m_Dual; }

        Vector3 Translation() const noexcept
        {
            const DualQuaternion normalized = Normalized();
            const Quaternion translationQuat = Scale(normalized.m_Dual * normalized.m_Real.Conjugated(), 2.0f);
            return Vector3(translationQuat.X(), translationQuat.Y(), translationQuat.Z());
        }

        Vector3 TransformPoint(const Vector3& point) const noexcept
        {
            const DualQuaternion normalized = Normalized();
            return normalized.m_Real.RotateVector(point) + normalized.Translation();
        }

        DualQuaternion Normalized() const noexcept
        {
            const float length = m_Real.Length();
            if (IsNearlyZero(length, SmallNumber))
            {
                return Identity();
            }

            return DualQuaternion(Scale(m_Real, 1.0f / length), Scale(m_Dual, 1.0f / length));
        }

        bool IsNearlyEqual(const DualQuaternion& other, float tolerance = KindaSmallNumber) const noexcept
        {
            const DualQuaternion a = Normalized();
            const DualQuaternion b = other.Normalized();
            const bool direct = QuaternionNearlyEqualDirect(a.m_Real, b.m_Real, tolerance)
                && QuaternionNearlyEqualDirect(a.m_Dual, b.m_Dual, tolerance);
            const bool negated = QuaternionNearlyEqualDirect(a.m_Real, Scale(b.m_Real, -1.0f), tolerance)
                && QuaternionNearlyEqualDirect(a.m_Dual, Scale(b.m_Dual, -1.0f), tolerance);
            return direct || negated;
        }

        static DualQuaternion LerpNormalized(const DualQuaternion& a, const DualQuaternion& b, float alpha) noexcept
        {
            const DualQuaternion start = a.Normalized();
            DualQuaternion end = b.Normalized();
            if (start.m_Real.Dot(end.m_Real) < 0.0f)
            {
                end = DualQuaternion(Scale(end.m_Real, -1.0f), Scale(end.m_Dual, -1.0f));
            }

            return DualQuaternion(
                Lerp(start.m_Real, end.m_Real, alpha),
                Lerp(start.m_Dual, end.m_Dual, alpha))
                .Normalized();
        }

    private:
        static constexpr Quaternion Scale(const Quaternion& value, float scalar) noexcept
        {
            return Quaternion(value.X() * scalar, value.Y() * scalar, value.Z() * scalar, value.W() * scalar);
        }

        static constexpr Quaternion Lerp(const Quaternion& a, const Quaternion& b, float alpha) noexcept
        {
            return Quaternion(
                Ant::Math::Lerp(a.X(), b.X(), alpha),
                Ant::Math::Lerp(a.Y(), b.Y(), alpha),
                Ant::Math::Lerp(a.Z(), b.Z(), alpha),
                Ant::Math::Lerp(a.W(), b.W(), alpha));
        }

        static constexpr bool QuaternionNearlyEqualDirect(const Quaternion& a, const Quaternion& b, float tolerance) noexcept
        {
            return Ant::Math::IsNearlyEqual(a.X(), b.X(), tolerance)
                && Ant::Math::IsNearlyEqual(a.Y(), b.Y(), tolerance)
                && Ant::Math::IsNearlyEqual(a.Z(), b.Z(), tolerance)
                && Ant::Math::IsNearlyEqual(a.W(), b.W(), tolerance);
        }

        Quaternion m_Real = Quaternion::Identity();
        Quaternion m_Dual = Quaternion(0.0f, 0.0f, 0.0f, 0.0f);
    };
}
