#pragma once

#include <Ant/Math/RealTypes.h>
#include <Ant/Math/Vector.h>

#include <cmath>

namespace Ant::Math
{
    template <SupportedReal T>
    class TMatrix3x3
    {
    public:
        using FReal = T;
        using ValueType = T;
        using VectorType = TVector3<T>;

        constexpr TMatrix3x3() noexcept = default;

        constexpr TMatrix3x3(
            T m00, T m01, T m02,
            T m10, T m11, T m12,
            T m20, T m21, T m22) noexcept
            : m_Values{
                { m00, m01, m02 },
                { m10, m11, m12 },
                { m20, m21, m22 },
            }
        {
        }

        static constexpr TMatrix3x3 Identity() noexcept
        {
            return TMatrix3x3(
                T{ 1 }, T{}, T{},
                T{}, T{ 1 }, T{},
                T{}, T{}, T{ 1 });
        }

        constexpr T At(int row, int column) const noexcept
        {
            return m_Values[row][column];
        }

        constexpr void Set(int row, int column, T value) noexcept
        {
            m_Values[row][column] = value;
        }

        constexpr TMatrix3x3 Transposed() const noexcept
        {
            return TMatrix3x3(
                m_Values[0][0], m_Values[1][0], m_Values[2][0],
                m_Values[0][1], m_Values[1][1], m_Values[2][1],
                m_Values[0][2], m_Values[1][2], m_Values[2][2]);
        }

        constexpr TMatrix3x3 operator*(const TMatrix3x3& other) const noexcept
        {
            TMatrix3x3 result;
            for (int row = 0; row < 3; ++row)
            {
                for (int column = 0; column < 3; ++column)
                {
                    result.m_Values[row][column] =
                        (m_Values[row][0] * other.m_Values[0][column])
                        + (m_Values[row][1] * other.m_Values[1][column])
                        + (m_Values[row][2] * other.m_Values[2][column]);
                }
            }

            return result;
        }

        constexpr TVector3<T> TransformVector(const TVector3<T>& vector) const noexcept
        {
            return TVector3<T>(
                (vector.X() * m_Values[0][0]) + (vector.Y() * m_Values[1][0]) + (vector.Z() * m_Values[2][0]),
                (vector.X() * m_Values[0][1]) + (vector.Y() * m_Values[1][1]) + (vector.Z() * m_Values[2][1]),
                (vector.X() * m_Values[0][2]) + (vector.Y() * m_Values[1][2]) + (vector.Z() * m_Values[2][2]));
        }

        template <SupportedReal U>
        constexpr TMatrix3x3<U> Cast() const noexcept
        {
            return TMatrix3x3<U>(
                static_cast<U>(m_Values[0][0]), static_cast<U>(m_Values[0][1]), static_cast<U>(m_Values[0][2]),
                static_cast<U>(m_Values[1][0]), static_cast<U>(m_Values[1][1]), static_cast<U>(m_Values[1][2]),
                static_cast<U>(m_Values[2][0]), static_cast<U>(m_Values[2][1]), static_cast<U>(m_Values[2][2]));
        }

    private:
        T m_Values[3][3] = {};
    };

    template <SupportedReal T>
    class TMatrix4x4
    {
    public:
        using FReal = T;
        using ValueType = T;
        using VectorType = TVector3<T>;

        constexpr TMatrix4x4() noexcept = default;

        constexpr TMatrix4x4(
            T m00, T m01, T m02, T m03,
            T m10, T m11, T m12, T m13,
            T m20, T m21, T m22, T m23,
            T m30, T m31, T m32, T m33) noexcept
            : m_Values{
                { m00, m01, m02, m03 },
                { m10, m11, m12, m13 },
                { m20, m21, m22, m23 },
                { m30, m31, m32, m33 },
            }
        {
        }

        static constexpr TMatrix4x4 Identity() noexcept
        {
            return TMatrix4x4(
                T{ 1 }, T{}, T{}, T{},
                T{}, T{ 1 }, T{}, T{},
                T{}, T{}, T{ 1 }, T{},
                T{}, T{}, T{}, T{ 1 });
        }

        static constexpr TMatrix4x4 Translation(const TVector3<T>& translation) noexcept
        {
            return TMatrix4x4(
                T{ 1 }, T{}, T{}, T{},
                T{}, T{ 1 }, T{}, T{},
                T{}, T{}, T{ 1 }, T{},
                translation.X(), translation.Y(), translation.Z(), T{ 1 });
        }

        static constexpr TMatrix4x4 Scale(const TVector3<T>& scale) noexcept
        {
            return TMatrix4x4(
                scale.X(), T{}, T{}, T{},
                T{}, scale.Y(), T{}, T{},
                T{}, T{}, scale.Z(), T{},
                T{}, T{}, T{}, T{ 1 });
        }

        static TMatrix4x4 RotationYawPitchRollDegrees(T yawDegrees, T pitchDegrees, T rollDegrees) noexcept
        {
            const T yaw = ToRadians(yawDegrees);
            const T pitch = ToRadians(pitchDegrees);
            const T roll = ToRadians(rollDegrees);

            const T cy = static_cast<T>(std::cos(yaw));
            const T sy = static_cast<T>(std::sin(yaw));
            const T cp = static_cast<T>(std::cos(pitch));
            const T sp = static_cast<T>(std::sin(pitch));
            const T cr = static_cast<T>(std::cos(roll));
            const T sr = static_cast<T>(std::sin(roll));

            const TMatrix4x4 yawMatrix(
                cy, sy, T{}, T{},
                -sy, cy, T{}, T{},
                T{}, T{}, T{ 1 }, T{},
                T{}, T{}, T{}, T{ 1 });
            const TMatrix4x4 pitchMatrix(
                cp, T{}, -sp, T{},
                T{}, T{ 1 }, T{}, T{},
                sp, T{}, cp, T{},
                T{}, T{}, T{}, T{ 1 });
            const TMatrix4x4 rollMatrix(
                T{ 1 }, T{}, T{}, T{},
                T{}, cr, sr, T{},
                T{}, -sr, cr, T{},
                T{}, T{}, T{}, T{ 1 });

            return rollMatrix * pitchMatrix * yawMatrix;
        }

        static TMatrix4x4 PerspectiveFovLH(T fovYDegrees, T aspectRatio, T nearPlane, T farPlane) noexcept
        {
            const T yScale = T{ 1 } / static_cast<T>(std::tan(ToRadians(fovYDegrees) * T{ 0.5 }));
            const T xScale = yScale / aspectRatio;
            const T depthScale = farPlane / (farPlane - nearPlane);

            return TMatrix4x4(
                xScale, T{}, T{}, T{},
                T{}, yScale, T{}, T{},
                T{}, T{}, depthScale, T{ 1 },
                T{}, T{}, -nearPlane * depthScale, T{});
        }

        static constexpr TMatrix4x4 OrthographicLH(T width, T height, T nearPlane, T farPlane) noexcept
        {
            const T depthScale = T{ 1 } / (farPlane - nearPlane);
            return TMatrix4x4(
                T{ 2 } / width, T{}, T{}, T{},
                T{}, T{ 2 } / height, T{}, T{},
                T{}, T{}, depthScale, T{},
                T{}, T{}, -nearPlane * depthScale, T{ 1 });
        }

        static TMatrix4x4 LookAtLH(const TVector3<T>& eye, const TVector3<T>& target, const TVector3<T>& up) noexcept
        {
            const TVector3<T> forward = (target - eye).Normalized();
            const TVector3<T> right = up.Cross(forward).Normalized();
            const TVector3<T> trueUp = forward.Cross(right);

            return TMatrix4x4(
                right.X(), trueUp.X(), forward.X(), T{},
                right.Y(), trueUp.Y(), forward.Y(), T{},
                right.Z(), trueUp.Z(), forward.Z(), T{},
                -eye.Dot(right), -eye.Dot(trueUp), -eye.Dot(forward), T{ 1 });
        }

        constexpr T At(int row, int column) const noexcept
        {
            return m_Values[row][column];
        }

        constexpr void Set(int row, int column, T value) noexcept
        {
            m_Values[row][column] = value;
        }

        constexpr TMatrix4x4 Transposed() const noexcept
        {
            return TMatrix4x4(
                m_Values[0][0], m_Values[1][0], m_Values[2][0], m_Values[3][0],
                m_Values[0][1], m_Values[1][1], m_Values[2][1], m_Values[3][1],
                m_Values[0][2], m_Values[1][2], m_Values[2][2], m_Values[3][2],
                m_Values[0][3], m_Values[1][3], m_Values[2][3], m_Values[3][3]);
        }

        constexpr TMatrix4x4 operator*(const TMatrix4x4& other) const noexcept
        {
            TMatrix4x4 result;
            for (int row = 0; row < 4; ++row)
            {
                for (int column = 0; column < 4; ++column)
                {
                    result.m_Values[row][column] =
                        (m_Values[row][0] * other.m_Values[0][column])
                        + (m_Values[row][1] * other.m_Values[1][column])
                        + (m_Values[row][2] * other.m_Values[2][column])
                        + (m_Values[row][3] * other.m_Values[3][column]);
                }
            }

            return result;
        }

        constexpr TVector3<T> TransformPoint(const TVector3<T>& point) const noexcept
        {
            const T x = (point.X() * m_Values[0][0]) + (point.Y() * m_Values[1][0]) + (point.Z() * m_Values[2][0]) + m_Values[3][0];
            const T y = (point.X() * m_Values[0][1]) + (point.Y() * m_Values[1][1]) + (point.Z() * m_Values[2][1]) + m_Values[3][1];
            const T z = (point.X() * m_Values[0][2]) + (point.Y() * m_Values[1][2]) + (point.Z() * m_Values[2][2]) + m_Values[3][2];
            const T w = (point.X() * m_Values[0][3]) + (point.Y() * m_Values[1][3]) + (point.Z() * m_Values[2][3]) + m_Values[3][3];

            if (!RealNearlyZero(w, RealTraits<T>::SmallNumber) && !RealNearlyEqual(w, T{ 1 }))
            {
                return TVector3<T>(x / w, y / w, z / w);
            }

            return TVector3<T>(x, y, z);
        }

        constexpr TVector3<T> TransformVector(const TVector3<T>& vector) const noexcept
        {
            return TVector3<T>(
                (vector.X() * m_Values[0][0]) + (vector.Y() * m_Values[1][0]) + (vector.Z() * m_Values[2][0]),
                (vector.X() * m_Values[0][1]) + (vector.Y() * m_Values[1][1]) + (vector.Z() * m_Values[2][1]),
                (vector.X() * m_Values[0][2]) + (vector.Y() * m_Values[1][2]) + (vector.Z() * m_Values[2][2]));
        }

        template <SupportedReal U>
        constexpr TMatrix4x4<U> Cast() const noexcept
        {
            return TMatrix4x4<U>(
                static_cast<U>(m_Values[0][0]), static_cast<U>(m_Values[0][1]), static_cast<U>(m_Values[0][2]), static_cast<U>(m_Values[0][3]),
                static_cast<U>(m_Values[1][0]), static_cast<U>(m_Values[1][1]), static_cast<U>(m_Values[1][2]), static_cast<U>(m_Values[1][3]),
                static_cast<U>(m_Values[2][0]), static_cast<U>(m_Values[2][1]), static_cast<U>(m_Values[2][2]), static_cast<U>(m_Values[2][3]),
                static_cast<U>(m_Values[3][0]), static_cast<U>(m_Values[3][1]), static_cast<U>(m_Values[3][2]), static_cast<U>(m_Values[3][3]));
        }

    private:
        T m_Values[4][4] = {};
    };

    template <SupportedReal T>
    using TMatrix = TMatrix4x4<T>;

    using Matrix3x3 = TMatrix3x3<WorldReal>;
    using Matrix4x4 = TMatrix4x4<WorldReal>;

    using Matrix3x3f = TMatrix3x3<RenderReal>;
    using Matrix4x4f = TMatrix4x4<RenderReal>;

    using Matrix3x3d = TMatrix3x3<double>;
    using Matrix4x4d = TMatrix4x4<double>;
}
