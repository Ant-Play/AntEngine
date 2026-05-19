#pragma once

#include <Ant/Math/RealTypes.h>
#include <Ant/Math/Rotator.h>
#include <Ant/Math/Vector.h>

#include <cmath>

namespace Ant::Math
{
    template <SupportedReal T>
    class TQuat
    {
    public:
        using FReal = T;
        using ValueType = T;
        using VectorType = TVector3<T>;
        using RotatorType = TRotator<T>;

        constexpr TQuat() noexcept = default;
        constexpr TQuat(T x, T y, T z, T w) noexcept
            : m_X(x)
            , m_Y(y)
            , m_Z(z)
            , m_W(w)
        {
        }

        constexpr T X() const noexcept { return m_X; }
        constexpr T Y() const noexcept { return m_Y; }
        constexpr T Z() const noexcept { return m_Z; }
        constexpr T W() const noexcept { return m_W; }

        static constexpr TQuat Identity() noexcept
        {
            return TQuat(T{}, T{}, T{}, T{ 1 });
        }

        static TQuat FromAxisAngleDegrees(const TVector3<T>& axis, T angleDegrees) noexcept
        {
            const TVector3<T> normalizedAxis = axis.Normalized();
            if (normalizedAxis.IsNearlyZero())
            {
                return Identity();
            }

            const T halfAngle = ToRadians(angleDegrees) * T{ 0.5 };
            const T sinHalfAngle = static_cast<T>(std::sin(halfAngle));
            const T cosHalfAngle = static_cast<T>(std::cos(halfAngle));
            return TQuat(
                normalizedAxis.X() * sinHalfAngle,
                normalizedAxis.Y() * sinHalfAngle,
                normalizedAxis.Z() * sinHalfAngle,
                cosHalfAngle).Normalized();
        }

        static TQuat FromRotator(const TRotator<T>& rotator) noexcept
        {
            const TQuat roll = FromAxisAngleDegrees(TVector3<T>(T{ 1 }, T{}, T{}), rotator.Roll());
            const TQuat pitch = FromAxisAngleDegrees(TVector3<T>(T{}, T{ 1 }, T{}), rotator.Pitch());
            const TQuat yaw = FromAxisAngleDegrees(TVector3<T>(T{}, T{}, T{ 1 }), rotator.Yaw());
            return (roll * pitch * yaw).Normalized();
        }

        TRotator<T> ToRotator() const noexcept
        {
            const TQuat q = Normalized();

            const T xx = q.m_X * q.m_X;
            const T yy = q.m_Y * q.m_Y;
            const T zz = q.m_Z * q.m_Z;
            const T xy = q.m_X * q.m_Y;
            const T xz = q.m_X * q.m_Z;
            const T yz = q.m_Y * q.m_Z;
            const T wx = q.m_W * q.m_X;
            const T wy = q.m_W * q.m_Y;
            const T wz = q.m_W * q.m_Z;

            const T m00 = T{ 1 } - (T{ 2 } * (yy + zz));
            const T m01 = T{ 2 } * (xy + wz);
            const T m02 = T{ 2 } * (xz - wy);
            const T m10 = T{ 2 } * (xy - wz);
            const T m11 = T{ 1 } - (T{ 2 } * (xx + zz));
            const T m12 = T{ 2 } * (yz + wx);
            const T m22 = T{ 1 } - (T{ 2 } * (xx + yy));

            const T pitchRadians = static_cast<T>(std::asin(Clamp(-m02, T{ -1 }, T{ 1 })));
            const bool bIsSingular = Ant::Math::RealNearlyEqual(
                Abs(m02),
                T{ 1 },
                RealTraits<T>::SmallNumber * T{ 100 });

            T yawRadians = T{};
            T rollRadians = T{};
            if (!bIsSingular)
            {
                yawRadians = static_cast<T>(std::atan2(m01, m00));
                rollRadians = static_cast<T>(std::atan2(m12, m22));
            }
            else
            {
                yawRadians = static_cast<T>(std::atan2(-m10, m11));
            }

            return TRotator<T>(ToDegrees(pitchRadians), ToDegrees(yawRadians), ToDegrees(rollRadians));
        }

        constexpr T LengthSquared() const noexcept
        {
            return Dot(*this);
        }

        T Length() const noexcept
        {
            return static_cast<T>(std::sqrt(LengthSquared()));
        }

        TQuat Normalized() const noexcept
        {
            const T length = Length();
            if (Ant::Math::RealNearlyZero(length))
            {
                return Identity();
            }

            return TQuat(m_X / length, m_Y / length, m_Z / length, m_W / length);
        }

        constexpr TQuat Conjugated() const noexcept
        {
            return TQuat(-m_X, -m_Y, -m_Z, m_W);
        }

        TQuat Inversed() const noexcept
        {
            const T lengthSquared = LengthSquared();
            if (Ant::Math::RealNearlyZero(lengthSquared, RealTraits<T>::SmallNumber))
            {
                return Identity();
            }

            const TQuat conjugate = Conjugated();
            return TQuat(
                conjugate.m_X / lengthSquared,
                conjugate.m_Y / lengthSquared,
                conjugate.m_Z / lengthSquared,
                conjugate.m_W / lengthSquared);
        }

        constexpr T Dot(const TQuat& other) const noexcept
        {
            return (m_X * other.m_X) + (m_Y * other.m_Y) + (m_Z * other.m_Z) + (m_W * other.m_W);
        }

        constexpr TQuat operator*(const TQuat& other) const noexcept
        {
            return TQuat(
                (other.m_W * m_X) + (other.m_X * m_W) + (other.m_Y * m_Z) - (other.m_Z * m_Y),
                (other.m_W * m_Y) - (other.m_X * m_Z) + (other.m_Y * m_W) + (other.m_Z * m_X),
                (other.m_W * m_Z) + (other.m_X * m_Y) - (other.m_Y * m_X) + (other.m_Z * m_W),
                (other.m_W * m_W) - (other.m_X * m_X) - (other.m_Y * m_Y) - (other.m_Z * m_Z));
        }

        TVector3<T> RotateVector(const TVector3<T>& vector) const noexcept
        {
            const TQuat q = Normalized();
            const TVector3<T> qVector(q.m_X, q.m_Y, q.m_Z);
            const TVector3<T> t = qVector.Cross(vector) * T{ 2 };
            return vector + (t * q.m_W) + qVector.Cross(t);
        }

        static TQuat Slerp(const TQuat& a, const TQuat& b, T alpha) noexcept
        {
            TQuat start = a.Normalized();
            TQuat end = b.Normalized();

            T dot = start.Dot(end);
            if (dot < T{})
            {
                end = TQuat(-end.m_X, -end.m_Y, -end.m_Z, -end.m_W);
                dot = -dot;
            }

            if (dot > T{ 0.9995 })
            {
                return TQuat(
                    Lerp(start.m_X, end.m_X, alpha),
                    Lerp(start.m_Y, end.m_Y, alpha),
                    Lerp(start.m_Z, end.m_Z, alpha),
                    Lerp(start.m_W, end.m_W, alpha)).Normalized();
            }

            const T theta = static_cast<T>(std::acos(Clamp(dot, T{ -1 }, T{ 1 })));
            const T sinTheta = static_cast<T>(std::sin(theta));
            const T startWeight = static_cast<T>(std::sin((T{ 1 } - alpha) * theta)) / sinTheta;
            const T endWeight = static_cast<T>(std::sin(alpha * theta)) / sinTheta;

            return TQuat(
                (start.m_X * startWeight) + (end.m_X * endWeight),
                (start.m_Y * startWeight) + (end.m_Y * endWeight),
                (start.m_Z * startWeight) + (end.m_Z * endWeight),
                (start.m_W * startWeight) + (end.m_W * endWeight)).Normalized();
        }

        constexpr bool IsNearlyEqual(const TQuat& other, T tolerance = RealTraits<T>::KindaSmallNumber) const noexcept
        {
            const bool direct = Ant::Math::RealNearlyEqual(m_X, other.m_X, tolerance)
                && Ant::Math::RealNearlyEqual(m_Y, other.m_Y, tolerance)
                && Ant::Math::RealNearlyEqual(m_Z, other.m_Z, tolerance)
                && Ant::Math::RealNearlyEqual(m_W, other.m_W, tolerance);
            const bool negated = Ant::Math::RealNearlyEqual(m_X, -other.m_X, tolerance)
                && Ant::Math::RealNearlyEqual(m_Y, -other.m_Y, tolerance)
                && Ant::Math::RealNearlyEqual(m_Z, -other.m_Z, tolerance)
                && Ant::Math::RealNearlyEqual(m_W, -other.m_W, tolerance);
            return direct || negated;
        }

        template <SupportedReal U>
        constexpr TQuat<U> Cast() const noexcept
        {
            return TQuat<U>(
                static_cast<U>(m_X),
                static_cast<U>(m_Y),
                static_cast<U>(m_Z),
                static_cast<U>(m_W));
        }

    private:
        T m_X = T{};
        T m_Y = T{};
        T m_Z = T{};
        T m_W = T{ 1 };
    };

    template <SupportedReal T>
    inline TQuat<T> TRotator<T>::Quaternion() const noexcept
    {
        return TQuat<T>::FromRotator(*this);
    }

    template <SupportedReal T>
    inline TVector3<T> TRotator<T>::RotateVector(const TVector3<T>& vector) const noexcept
    {
        return Quaternion().RotateVector(vector);
    }

    template <SupportedReal T>
    inline TVector3<T> TRotator<T>::UnrotateVector(const TVector3<T>& vector) const noexcept
    {
        return Quaternion().Inversed().RotateVector(vector);
    }

    template <SupportedReal T>
    inline bool TRotator<T>::EqualsOrientation(const TRotator& other, T tolerance) const noexcept
    {
        return Quaternion().IsNearlyEqual(other.Quaternion(), tolerance);
    }

    template <SupportedReal T>
    inline TRotator<T> TVector3<T>::ToOrientationRotator() const noexcept
    {
        return TRotator<T>(
            ToDegrees(static_cast<T>(std::atan2(m_Z, static_cast<T>(std::sqrt((m_X * m_X) + (m_Y * m_Y)))))),
            ToDegrees(static_cast<T>(std::atan2(m_Y, m_X))),
            T{});
    }

    template <SupportedReal T>
    inline TQuat<T> TVector3<T>::ToOrientationQuat() const noexcept
    {
        return TQuat<T>::FromRotator(ToOrientationRotator());
    }

    template <SupportedReal T>
    using TQuaternion = TQuat<T>;

    using Quaternion = TQuat<WorldReal>;
    using Quaternionf = TQuat<RenderReal>;
    using Quaterniond = TQuat<double>;
}
