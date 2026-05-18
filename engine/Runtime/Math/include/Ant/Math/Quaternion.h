#pragma once

#include <Ant/Math/MathCommon.h>
#include <Ant/Math/Rotator.h>
#include <Ant/Math/Vector.h>

#include <cmath>

namespace Ant::Math
{
    class Quaternion
    {
    public:
        constexpr Quaternion() noexcept = default;
        constexpr Quaternion(float x, float y, float z, float w) noexcept
            : m_X(x)
            , m_Y(y)
            , m_Z(z)
            , m_W(w)
        {
        }

        constexpr float X() const noexcept { return m_X; }
        constexpr float Y() const noexcept { return m_Y; }
        constexpr float Z() const noexcept { return m_Z; }
        constexpr float W() const noexcept { return m_W; }

        static constexpr Quaternion Identity() noexcept
        {
            return Quaternion(0.0f, 0.0f, 0.0f, 1.0f);
        }

        static Quaternion FromAxisAngleDegrees(const Vector3& axis, float angleDegrees) noexcept
        {
            const Vector3 normalizedAxis = axis.Normalized();
            if (normalizedAxis.IsNearlyZero())
            {
                return Identity();
            }

            const float halfAngle = ToRadians(angleDegrees) * 0.5f;
            const float sinHalfAngle = std::sin(halfAngle);
            const float cosHalfAngle = std::cos(halfAngle);
            return Quaternion(
                normalizedAxis.X() * sinHalfAngle,
                normalizedAxis.Y() * sinHalfAngle,
                normalizedAxis.Z() * sinHalfAngle,
                cosHalfAngle).Normalized();
        }

        static Quaternion FromRotator(const Rotator& rotator) noexcept
        {
            const Quaternion roll = FromAxisAngleDegrees(Vector3(1.0f, 0.0f, 0.0f), rotator.Roll());
            const Quaternion pitch = FromAxisAngleDegrees(Vector3(0.0f, 1.0f, 0.0f), rotator.Pitch());
            const Quaternion yaw = FromAxisAngleDegrees(Vector3(0.0f, 0.0f, 1.0f), rotator.Yaw());
            return (roll * pitch * yaw).Normalized();
        }

        Rotator ToRotator() const noexcept
        {
            const Quaternion q = Normalized();

            const float xx = q.m_X * q.m_X;
            const float yy = q.m_Y * q.m_Y;
            const float zz = q.m_Z * q.m_Z;
            const float xy = q.m_X * q.m_Y;
            const float xz = q.m_X * q.m_Z;
            const float yz = q.m_Y * q.m_Z;
            const float wx = q.m_W * q.m_X;
            const float wy = q.m_W * q.m_Y;
            const float wz = q.m_W * q.m_Z;

            const float m00 = 1.0f - (2.0f * (yy + zz));
            const float m01 = 2.0f * (xy + wz);
            const float m02 = 2.0f * (xz - wy);
            const float m10 = 2.0f * (xy - wz);
            const float m11 = 1.0f - (2.0f * (xx + zz));
            const float m12 = 2.0f * (yz + wx);
            const float m22 = 1.0f - (2.0f * (xx + yy));

            const float pitchRadians = std::asin(Clamp(-m02, -1.0f, 1.0f));
            const bool bIsSingular = Ant::Math::IsNearlyEqual(Abs(m02), 1.0f, SmallNumber * 100.0f);

            float yawRadians = 0.0f;
            float rollRadians = 0.0f;
            if (!bIsSingular)
            {
                yawRadians = std::atan2(m01, m00);
                rollRadians = std::atan2(m12, m22);
            }
            else
            {
                yawRadians = std::atan2(-m10, m11);
            }

            return Rotator(ToDegrees(pitchRadians), ToDegrees(yawRadians), ToDegrees(rollRadians));
        }

        constexpr float LengthSquared() const noexcept
        {
            return Dot(*this);
        }

        float Length() const noexcept
        {
            return std::sqrt(LengthSquared());
        }

        Quaternion Normalized() const noexcept
        {
            const float length = Length();
            if (Ant::Math::IsNearlyZero(length))
            {
                return Identity();
            }

            return Quaternion(m_X / length, m_Y / length, m_Z / length, m_W / length);
        }

        constexpr Quaternion Conjugated() const noexcept
        {
            return Quaternion(-m_X, -m_Y, -m_Z, m_W);
        }

        Quaternion Inversed() const noexcept
        {
            const float lengthSquared = LengthSquared();
            if (Ant::Math::IsNearlyZero(lengthSquared, SmallNumber))
            {
                return Identity();
            }

            const Quaternion conjugate = Conjugated();
            return Quaternion(
                conjugate.m_X / lengthSquared,
                conjugate.m_Y / lengthSquared,
                conjugate.m_Z / lengthSquared,
                conjugate.m_W / lengthSquared);
        }

        constexpr float Dot(const Quaternion& other) const noexcept
        {
            return (m_X * other.m_X) + (m_Y * other.m_Y) + (m_Z * other.m_Z) + (m_W * other.m_W);
        }

        constexpr Quaternion operator*(const Quaternion& other) const noexcept
        {
            return Quaternion(
                (other.m_W * m_X) + (other.m_X * m_W) + (other.m_Y * m_Z) - (other.m_Z * m_Y),
                (other.m_W * m_Y) - (other.m_X * m_Z) + (other.m_Y * m_W) + (other.m_Z * m_X),
                (other.m_W * m_Z) + (other.m_X * m_Y) - (other.m_Y * m_X) + (other.m_Z * m_W),
                (other.m_W * m_W) - (other.m_X * m_X) - (other.m_Y * m_Y) - (other.m_Z * m_Z));
        }

        Vector3 RotateVector(const Vector3& vector) const noexcept
        {
            const Quaternion q = Normalized();
            const Vector3 qVector(q.m_X, q.m_Y, q.m_Z);
            const Vector3 t = qVector.Cross(vector) * 2.0f;
            return vector + (t * q.m_W) + qVector.Cross(t);
        }

        static Quaternion Slerp(const Quaternion& a, const Quaternion& b, float alpha) noexcept
        {
            Quaternion start = a.Normalized();
            Quaternion end = b.Normalized();

            float dot = start.Dot(end);
            if (dot < 0.0f)
            {
                end = Quaternion(-end.m_X, -end.m_Y, -end.m_Z, -end.m_W);
                dot = -dot;
            }

            if (dot > 0.9995f)
            {
                return Quaternion(
                    Lerp(start.m_X, end.m_X, alpha),
                    Lerp(start.m_Y, end.m_Y, alpha),
                    Lerp(start.m_Z, end.m_Z, alpha),
                    Lerp(start.m_W, end.m_W, alpha)).Normalized();
            }

            const float theta = std::acos(Clamp(dot, -1.0f, 1.0f));
            const float sinTheta = std::sin(theta);
            const float startWeight = std::sin((1.0f - alpha) * theta) / sinTheta;
            const float endWeight = std::sin(alpha * theta) / sinTheta;

            return Quaternion(
                (start.m_X * startWeight) + (end.m_X * endWeight),
                (start.m_Y * startWeight) + (end.m_Y * endWeight),
                (start.m_Z * startWeight) + (end.m_Z * endWeight),
                (start.m_W * startWeight) + (end.m_W * endWeight)).Normalized();
        }

        constexpr bool IsNearlyEqual(const Quaternion& other, float tolerance = KindaSmallNumber) const noexcept
        {
            const bool direct = Ant::Math::IsNearlyEqual(m_X, other.m_X, tolerance)
                && Ant::Math::IsNearlyEqual(m_Y, other.m_Y, tolerance)
                && Ant::Math::IsNearlyEqual(m_Z, other.m_Z, tolerance)
                && Ant::Math::IsNearlyEqual(m_W, other.m_W, tolerance);
            const bool negated = Ant::Math::IsNearlyEqual(m_X, -other.m_X, tolerance)
                && Ant::Math::IsNearlyEqual(m_Y, -other.m_Y, tolerance)
                && Ant::Math::IsNearlyEqual(m_Z, -other.m_Z, tolerance)
                && Ant::Math::IsNearlyEqual(m_W, -other.m_W, tolerance);
            return direct || negated;
        }

    private:
        float m_X = 0.0f;
        float m_Y = 0.0f;
        float m_Z = 0.0f;
        float m_W = 1.0f;
    };
}
