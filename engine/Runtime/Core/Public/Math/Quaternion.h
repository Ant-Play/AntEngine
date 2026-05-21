#pragma once

#include "Math/Angle.h"
#include "Math/RealTypes.h"
#include "Math/Rotator.h"
#include "Math/Vector.h"

#include <cmath>

namespace Ant::Math
{
    template <SupportedReal T>
    class TQuat
    {
    public:
        using RealType = T;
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

        TRotator<T> Rotator() const noexcept
        {
            return ToRotator();
        }

        constexpr T LengthSquared() const noexcept
        {
            return Dot(*this);
        }

        T Length() const noexcept
        {
            return static_cast<T>(std::sqrt(LengthSquared()));
        }

        constexpr T SizeSquared() const noexcept
        {
            return LengthSquared();
        }

        T Size() const noexcept
        {
            return Length();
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

        TQuat GetNormalized() const noexcept
        {
            return Normalized();
        }

        void Normalize(T tolerance = RealTraits<T>::SmallNumber) noexcept
        {
            const T lengthSquared = LengthSquared();
            if (lengthSquared <= (tolerance * tolerance))
            {
                *this = Identity();
                return;
            }

            const T scale = T{ 1 } / static_cast<T>(std::sqrt(lengthSquared));
            m_X *= scale;
            m_Y *= scale;
            m_Z *= scale;
            m_W *= scale;
        }

        constexpr bool IsNormalized(T tolerance = RealTraits<T>::KindaSmallNumber) const noexcept
        {
            return Ant::Math::RealNearlyEqual(LengthSquared(), T{ 1 }, tolerance);
        }

        constexpr bool IsUnit(T tolerance = RealTraits<T>::KindaSmallNumber) const noexcept
        {
            return IsNormalized(tolerance);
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

        TQuat Inverse() const noexcept
        {
            return Inversed();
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

        TVector3<T> UnrotateVector(const TVector3<T>& vector) const noexcept
        {
            return Inversed().RotateVector(vector);
        }

        bool ContainsNaN() const noexcept
        {
            return !std::isfinite(m_X) || !std::isfinite(m_Y) || !std::isfinite(m_Z) || !std::isfinite(m_W);
        }

        T AngularDistance(const TQuat& other) const noexcept
        {
            const T dot = Ant::Math::Abs(Normalized().Dot(other.Normalized()));
            return T{ 2 } * static_cast<T>(std::acos(Clamp(dot, T{}, T{ 1 })));
        }

        TQuat Log() const noexcept
        {
            const TQuat q = Normalized();
            const T vectorLength = static_cast<T>(std::sqrt((q.m_X * q.m_X) + (q.m_Y * q.m_Y) + (q.m_Z * q.m_Z)));
            if (Ant::Math::RealNearlyZero(vectorLength, RealTraits<T>::SmallNumber))
            {
                return TQuat(T{}, T{}, T{}, T{});
            }

            const T scale = static_cast<T>(std::atan2(vectorLength, q.m_W)) / vectorLength;
            return TQuat(q.m_X * scale, q.m_Y * scale, q.m_Z * scale, T{});
        }

        TQuat Exp() const noexcept
        {
            const T angle = static_cast<T>(std::sqrt((m_X * m_X) + (m_Y * m_Y) + (m_Z * m_Z)));
            const T sinAngle = static_cast<T>(std::sin(angle));
            const T cosAngle = static_cast<T>(std::cos(angle));
            const T scale = Ant::Math::RealNearlyZero(angle, RealTraits<T>::SmallNumber) ? T{ 1 } : (sinAngle / angle);

            return TQuat(m_X * scale, m_Y * scale, m_Z * scale, cosAngle).Normalized();
        }

        void ToSwingTwist(const TVector3<T>& twistAxis, TQuat& outSwing, TQuat& outTwist) const noexcept
        {
            const TVector3<T> axis = twistAxis.Normalized();
            const TQuat q = Normalized();
            if (axis.IsNearlyZero())
            {
                outSwing = q;
                outTwist = Identity();
                return;
            }

            const TVector3<T> qVector(q.m_X, q.m_Y, q.m_Z);
            const TVector3<T> projected = axis * qVector.Dot(axis);
            outTwist = TQuat(projected.X(), projected.Y(), projected.Z(), q.m_W).Normalized();
            outSwing = (q * outTwist.Inversed()).Normalized();
        }

        T GetTwistAngle(const TVector3<T>& twistAxis) const noexcept
        {
            const TVector3<T> axis = twistAxis.Normalized();
            if (axis.IsNearlyZero())
            {
                return T{};
            }

            TQuat swing;
            TQuat twist;
            ToSwingTwist(axis, swing, twist);
            const T signedVectorLength = TVector3<T>(twist.m_X, twist.m_Y, twist.m_Z).Dot(axis);
            return UnwindRadians(T{ 2 } * static_cast<T>(std::atan2(signedVectorLength, twist.m_W)));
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

        static TQuat FindBetween(const TVector3<T>& vector1, const TVector3<T>& vector2) noexcept
        {
            return FindBetweenVectors(vector1, vector2);
        }

        static TQuat FindBetweenVectors(const TVector3<T>& vector1, const TVector3<T>& vector2) noexcept
        {
            const TVector3<T> normal1 = vector1.Normalized();
            const TVector3<T> normal2 = vector2.Normalized();
            if (normal1.IsNearlyZero() || normal2.IsNearlyZero())
            {
                return Identity();
            }

            return FindBetweenNormals(normal1, normal2);
        }

        static TQuat FindBetweenNormals(const TVector3<T>& normal1, const TVector3<T>& normal2) noexcept
        {
            const T dot = Clamp(normal1.Dot(normal2), T{ -1 }, T{ 1 });
            if (dot >= T{ 1 } - RealTraits<T>::KindaSmallNumber)
            {
                return Identity();
            }

            if (dot <= T{ -1 } + RealTraits<T>::KindaSmallNumber)
            {
                TVector3<T> axis1;
                TVector3<T> axis2;
                normal1.FindBestAxisVectors(axis1, axis2);
                return FromAxisAngleDegrees(axis1, T{ 180 });
            }

            const TVector3<T> cross = normal1.Cross(normal2);
            return TQuat(cross.X(), cross.Y(), cross.Z(), T{ 1 } + dot).Normalized();
        }

        static TQuat Squad(const TQuat& quat1, const TQuat& tang1, const TQuat& quat2, const TQuat& tang2, T alpha) noexcept
        {
            const TQuat slerpP = Slerp(quat1, quat2, alpha);
            const TQuat slerpQ = Slerp(tang1, tang2, alpha);
            return Slerp(slerpP, slerpQ, T{ 2 } * alpha * (T{ 1 } - alpha));
        }

        static TQuat SquadFullPath(const TQuat& quat1, const TQuat& tang1, const TQuat& quat2, const TQuat& tang2, T alpha) noexcept
        {
            const TQuat slerpP = SlerpFullPathNoFlip(quat1, quat2, alpha);
            const TQuat slerpQ = SlerpFullPathNoFlip(tang1, tang2, alpha);
            return SlerpFullPathNoFlip(slerpP, slerpQ, T{ 2 } * alpha * (T{ 1 } - alpha));
        }

        static void CalcTangents(const TQuat& prev, const TQuat& current, const TQuat& next, T tension, TQuat& outTan) noexcept
        {
            const TQuat normalizedCurrent = current.Normalized();
            const TQuat invCurrent = normalizedCurrent.Inversed();
            const TQuat part1 = (invCurrent * prev.Normalized()).Log();
            const TQuat part2 = (invCurrent * next.Normalized()).Log();
            const T scale = T{ -0.25 } * (T{ 1 } - tension);
            const TQuat preExp(
                (part1.m_X + part2.m_X) * scale,
                (part1.m_Y + part2.m_Y) * scale,
                (part1.m_Z + part2.m_Z) * scale,
                T{});
            outTan = (normalizedCurrent * preExp.Exp()).Normalized();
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

        constexpr bool Equals(const TQuat& other, T tolerance = RealTraits<T>::KindaSmallNumber) const noexcept
        {
            return IsNearlyEqual(other, tolerance);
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
        static TQuat SlerpFullPathNoFlip(const TQuat& a, const TQuat& b, T alpha) noexcept
        {
            const TQuat start = a.Normalized();
            const TQuat end = b.Normalized();
            const T dot = Clamp(start.Dot(end), T{ -1 }, T{ 1 });
            if (Ant::Math::Abs(dot) > T{ 0.9995 })
            {
                return TQuat(
                    Lerp(start.m_X, end.m_X, alpha),
                    Lerp(start.m_Y, end.m_Y, alpha),
                    Lerp(start.m_Z, end.m_Z, alpha),
                    Lerp(start.m_W, end.m_W, alpha)).Normalized();
            }

            const T theta = static_cast<T>(std::acos(dot));
            const T sinTheta = static_cast<T>(std::sin(theta));
            const T startWeight = static_cast<T>(std::sin((T{ 1 } - alpha) * theta)) / sinTheta;
            const T endWeight = static_cast<T>(std::sin(alpha * theta)) / sinTheta;
            return TQuat(
                (start.m_X * startWeight) + (end.m_X * endWeight),
                (start.m_Y * startWeight) + (end.m_Y * endWeight),
                (start.m_Z * startWeight) + (end.m_Z * endWeight),
                (start.m_W * startWeight) + (end.m_W * endWeight)).Normalized();
        }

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
    inline TRotator<T> TRotator<T>::GetInverse() const noexcept
    {
        return Quaternion().Inversed().ToRotator();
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
