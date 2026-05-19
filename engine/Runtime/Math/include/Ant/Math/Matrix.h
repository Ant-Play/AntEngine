#pragma once

#include <Ant/Math/Geometry.h>
#include <Ant/Math/RealTypes.h>
#include <Ant/Math/Vector.h>

#include <cmath>

namespace Ant::Math
{
    enum class MatrixAxis
    {
        None,
        X,
        Y,
        Z,
    };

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

        static TMatrix4x4 ReversedZPerspectiveFovLH(T fovYDegrees, T aspectRatio, T nearPlane, T farPlane) noexcept
        {
            const T yScale = T{ 1 } / static_cast<T>(std::tan(ToRadians(fovYDegrees) * T{ 0.5 }));
            const T xScale = yScale / aspectRatio;
            const bool infiniteFarPlane = RealNearlyEqual(nearPlane, farPlane, RealTraits<T>::SmallNumber);
            const T depthScale = infiniteFarPlane ? T{} : nearPlane / (nearPlane - farPlane);
            const T depthOffset = infiniteFarPlane ? nearPlane : ((-farPlane * nearPlane) / (nearPlane - farPlane));

            return TMatrix4x4(
                xScale, T{}, T{}, T{},
                T{}, yScale, T{}, T{},
                T{}, T{}, depthScale, T{ 1 },
                T{}, T{}, depthOffset, T{});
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

        static constexpr TMatrix4x4 ReversedZOrthographicLH(T width, T height, T nearPlane, T farPlane) noexcept
        {
            const T depthScale = T{ 1 } / (farPlane - nearPlane);
            return TMatrix4x4(
                T{ 2 } / width, T{}, T{}, T{},
                T{}, T{ 2 } / height, T{}, T{},
                T{}, T{}, -depthScale, T{},
                T{}, T{}, farPlane * depthScale, T{ 1 });
        }

        static constexpr TMatrix4x4 ReversedZOrthographicOffCenterLH(T left, T right, T bottom, T top, T nearPlane, T farPlane) noexcept
        {
            const T depthScale = T{ 1 } / (farPlane - nearPlane);
            return TMatrix4x4(
                T{ 2 } / (right - left), T{}, T{}, T{},
                T{}, T{ 2 } / (top - bottom), T{}, T{},
                T{}, T{}, -depthScale, T{},
                (left + right) / (left - right), (top + bottom) / (bottom - top), farPlane * depthScale, T{ 1 });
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

        constexpr bool IsNearlyEqual(const TMatrix4x4& other, T tolerance = RealTraits<T>::KindaSmallNumber) const noexcept
        {
            for (int row = 0; row < 4; ++row)
            {
                for (int column = 0; column < 4; ++column)
                {
                    if (!RealNearlyEqual(m_Values[row][column], other.m_Values[row][column], tolerance))
                    {
                        return false;
                    }
                }
            }

            return true;
        }

        bool ContainsNaN() const noexcept
        {
            for (int row = 0; row < 4; ++row)
            {
                for (int column = 0; column < 4; ++column)
                {
                    if (std::isnan(m_Values[row][column]) || !std::isfinite(m_Values[row][column]))
                    {
                        return true;
                    }
                }
            }

            return false;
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

        T RotDeterminant() const noexcept
        {
            return (m_Values[0][0] * ((m_Values[1][1] * m_Values[2][2]) - (m_Values[1][2] * m_Values[2][1])))
                - (m_Values[0][1] * ((m_Values[1][0] * m_Values[2][2]) - (m_Values[1][2] * m_Values[2][0])))
                + (m_Values[0][2] * ((m_Values[1][0] * m_Values[2][1]) - (m_Values[1][1] * m_Values[2][0])));
        }

        T Determinant() const noexcept
        {
            const T a0 = m_Values[0][0] * m_Values[1][1] - m_Values[0][1] * m_Values[1][0];
            const T a1 = m_Values[0][0] * m_Values[1][2] - m_Values[0][2] * m_Values[1][0];
            const T a2 = m_Values[0][0] * m_Values[1][3] - m_Values[0][3] * m_Values[1][0];
            const T a3 = m_Values[0][1] * m_Values[1][2] - m_Values[0][2] * m_Values[1][1];
            const T a4 = m_Values[0][1] * m_Values[1][3] - m_Values[0][3] * m_Values[1][1];
            const T a5 = m_Values[0][2] * m_Values[1][3] - m_Values[0][3] * m_Values[1][2];
            const T b0 = m_Values[2][0] * m_Values[3][1] - m_Values[2][1] * m_Values[3][0];
            const T b1 = m_Values[2][0] * m_Values[3][2] - m_Values[2][2] * m_Values[3][0];
            const T b2 = m_Values[2][0] * m_Values[3][3] - m_Values[2][3] * m_Values[3][0];
            const T b3 = m_Values[2][1] * m_Values[3][2] - m_Values[2][2] * m_Values[3][1];
            const T b4 = m_Values[2][1] * m_Values[3][3] - m_Values[2][3] * m_Values[3][1];
            const T b5 = m_Values[2][2] * m_Values[3][3] - m_Values[2][3] * m_Values[3][2];

            return (a0 * b5) - (a1 * b4) + (a2 * b3) + (a3 * b2) - (a4 * b1) + (a5 * b0);
        }

        TMatrix4x4 InverseFast() const noexcept
        {
            TMatrix4x4 result = Identity();
            TryInvert(*this, result);
            return result;
        }

        TMatrix4x4 Inverse() const noexcept
        {
            if (ContainsNaN())
            {
                return Identity();
            }

            TMatrix4x4 result = Identity();
            if (!TryInvert(*this, result))
            {
                return Identity();
            }

            return result;
        }

        constexpr TVector3<T> GetScaledAxis(MatrixAxis axis) const noexcept
        {
            switch (axis)
            {
            case MatrixAxis::X:
                return TVector3<T>(m_Values[0][0], m_Values[0][1], m_Values[0][2]);
            case MatrixAxis::Y:
                return TVector3<T>(m_Values[1][0], m_Values[1][1], m_Values[1][2]);
            case MatrixAxis::Z:
                return TVector3<T>(m_Values[2][0], m_Values[2][1], m_Values[2][2]);
            case MatrixAxis::None:
            default:
                return TVector3<T>::Zero();
            }
        }

        TVector3<T> GetUnitAxis(MatrixAxis axis) const noexcept
        {
            return GetScaledAxis(axis).Normalized();
        }

        constexpr void SetAxis(MatrixAxis axis, const TVector3<T>& value) noexcept
        {
            const int row = AxisToRow(axis);
            if (row < 0)
            {
                return;
            }

            m_Values[row][0] = value.X();
            m_Values[row][1] = value.Y();
            m_Values[row][2] = value.Z();
        }

        void RemoveScaling(T tolerance = RealTraits<T>::SmallNumber) noexcept
        {
            ExtractScaling(tolerance);
        }

        TVector3<T> ExtractScaling(T tolerance = RealTraits<T>::SmallNumber) noexcept
        {
            T scale[3] = {};
            for (int row = 0; row < 3; ++row)
            {
                const TVector3<T> axis(m_Values[row][0], m_Values[row][1], m_Values[row][2]);
                scale[row] = axis.Length();
                if (scale[row] > tolerance)
                {
                    const T invScale = T{ 1 } / scale[row];
                    m_Values[row][0] *= invScale;
                    m_Values[row][1] *= invScale;
                    m_Values[row][2] *= invScale;
                }
                else
                {
                    scale[row] = T{};
                }
            }

            return TVector3<T>(scale[0], scale[1], scale[2]);
        }

        TVector3<T> GetScaleVector(T tolerance = RealTraits<T>::SmallNumber) const noexcept
        {
            TMatrix4x4 copy = *this;
            return copy.ExtractScaling(tolerance);
        }

        T GetMaximumAxisScale() const noexcept
        {
            const TVector3<T> scale = GetScaleVector();
            return Max(Max(scale.X(), scale.Y()), scale.Z());
        }

        T GetMinimumAxisScale() const noexcept
        {
            const TVector3<T> scale = GetScaleVector();
            return Min(Min(scale.X(), scale.Y()), scale.Z());
        }

        void Mirror(MatrixAxis mirrorAxis, MatrixAxis flipAxis) noexcept
        {
            const int mirrorColumn = AxisToColumn(mirrorAxis);
            if (mirrorColumn >= 0)
            {
                m_Values[0][mirrorColumn] *= T{ -1 };
                m_Values[1][mirrorColumn] *= T{ -1 };
                m_Values[2][mirrorColumn] *= T{ -1 };
                m_Values[3][mirrorColumn] *= T{ -1 };
            }

            const int flipRow = AxisToRow(flipAxis);
            if (flipRow >= 0)
            {
                m_Values[flipRow][0] *= T{ -1 };
                m_Values[flipRow][1] *= T{ -1 };
                m_Values[flipRow][2] *= T{ -1 };
            }
        }

        bool GetFrustumNearPlane(TPlane<T>& outPlane) const noexcept
        {
            return MakeFrustumPlane(
                m_Values[0][3] - m_Values[0][2],
                m_Values[1][3] - m_Values[1][2],
                m_Values[2][3] - m_Values[2][2],
                m_Values[3][3] - m_Values[3][2],
                outPlane);
        }

        bool GetFrustumFarPlane(TPlane<T>& outPlane) const noexcept
        {
            return MakeFrustumPlane(
                m_Values[0][2],
                m_Values[1][2],
                m_Values[2][2],
                m_Values[3][2],
                outPlane);
        }

        bool GetFrustumLeftPlane(TPlane<T>& outPlane) const noexcept
        {
            return MakeFrustumPlane(
                m_Values[0][3] + m_Values[0][0],
                m_Values[1][3] + m_Values[1][0],
                m_Values[2][3] + m_Values[2][0],
                m_Values[3][3] + m_Values[3][0],
                outPlane);
        }

        bool GetFrustumRightPlane(TPlane<T>& outPlane) const noexcept
        {
            return MakeFrustumPlane(
                m_Values[0][3] - m_Values[0][0],
                m_Values[1][3] - m_Values[1][0],
                m_Values[2][3] - m_Values[2][0],
                m_Values[3][3] - m_Values[3][0],
                outPlane);
        }

        bool GetFrustumTopPlane(TPlane<T>& outPlane) const noexcept
        {
            return MakeFrustumPlane(
                m_Values[0][3] - m_Values[0][1],
                m_Values[1][3] - m_Values[1][1],
                m_Values[2][3] - m_Values[2][1],
                m_Values[3][3] - m_Values[3][1],
                outPlane);
        }

        bool GetFrustumBottomPlane(TPlane<T>& outPlane) const noexcept
        {
            return MakeFrustumPlane(
                m_Values[0][3] + m_Values[0][1],
                m_Values[1][3] + m_Values[1][1],
                m_Values[2][3] + m_Values[2][1],
                m_Values[3][3] + m_Values[3][1],
                outPlane);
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
        static constexpr int AxisToRow(MatrixAxis axis) noexcept
        {
            switch (axis)
            {
            case MatrixAxis::X:
                return 0;
            case MatrixAxis::Y:
                return 1;
            case MatrixAxis::Z:
                return 2;
            case MatrixAxis::None:
            default:
                return -1;
            }
        }

        static constexpr int AxisToColumn(MatrixAxis axis) noexcept
        {
            return AxisToRow(axis);
        }

        static bool TryInvert(const TMatrix4x4& matrix, TMatrix4x4& outInverse) noexcept
        {
            T augmented[4][8] = {};
            for (int row = 0; row < 4; ++row)
            {
                for (int column = 0; column < 4; ++column)
                {
                    augmented[row][column] = matrix.m_Values[row][column];
                }

                augmented[row][row + 4] = T{ 1 };
            }

            for (int column = 0; column < 4; ++column)
            {
                int pivotRow = column;
                T pivotAbs = Abs(augmented[pivotRow][column]);
                for (int row = column + 1; row < 4; ++row)
                {
                    const T candidateAbs = Abs(augmented[row][column]);
                    if (candidateAbs > pivotAbs)
                    {
                        pivotAbs = candidateAbs;
                        pivotRow = row;
                    }
                }

                if (RealNearlyZero(pivotAbs, RealTraits<T>::SmallNumber))
                {
                    return false;
                }

                if (pivotRow != column)
                {
                    for (int valueColumn = 0; valueColumn < 8; ++valueColumn)
                    {
                        const T temp = augmented[column][valueColumn];
                        augmented[column][valueColumn] = augmented[pivotRow][valueColumn];
                        augmented[pivotRow][valueColumn] = temp;
                    }
                }

                const T pivot = augmented[column][column];
                for (int valueColumn = 0; valueColumn < 8; ++valueColumn)
                {
                    augmented[column][valueColumn] /= pivot;
                }

                for (int row = 0; row < 4; ++row)
                {
                    if (row == column)
                    {
                        continue;
                    }

                    const T factor = augmented[row][column];
                    if (RealNearlyZero(factor, RealTraits<T>::SmallNumber))
                    {
                        continue;
                    }

                    for (int valueColumn = 0; valueColumn < 8; ++valueColumn)
                    {
                        augmented[row][valueColumn] -= factor * augmented[column][valueColumn];
                    }
                }
            }

            for (int row = 0; row < 4; ++row)
            {
                for (int column = 0; column < 4; ++column)
                {
                    outInverse.m_Values[row][column] = augmented[row][column + 4];
                }
            }

            return true;
        }

        static bool MakeFrustumPlane(T a, T b, T c, T d, TPlane<T>& outPlane) noexcept
        {
            const T lengthSquared = (a * a) + (b * b) + (c * c);
            if (lengthSquared <= RealTraits<T>::SmallNumber * RealTraits<T>::SmallNumber)
            {
                outPlane = TPlane<T>();
                return false;
            }

            outPlane = TPlane<T>(TVector3<T>(a, b, c), d);
            return true;
        }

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
