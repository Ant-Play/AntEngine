#pragma once

#include <Ant/Math/MathCommon.h>
#include <Ant/Math/Matrix.h>
#include <Ant/Math/Quaternion.h>
#include <Ant/Math/Vector.h>

#include <cmath>

namespace Ant::Math
{
    class Transform
    {
    public:
        constexpr Transform() noexcept = default;

        constexpr Transform(const Vector3& position, const Quaternion& rotation, const Vector3& scale) noexcept
            : m_Position(position)
            , m_Rotation(rotation)
            , m_Scale(scale)
        {
        }

        static constexpr Transform Identity() noexcept
        {
            return Transform(Vector3::Zero(), Quaternion::Identity(), Vector3(1.0f, 1.0f, 1.0f));
        }

        constexpr const Vector3& GetPosition() const noexcept { return m_Position; }
        constexpr const Quaternion& GetRotation() const noexcept { return m_Rotation; }
        constexpr const Vector3& GetScale() const noexcept { return m_Scale; }

        constexpr void SetPosition(const Vector3& position) noexcept
        {
            if (m_bHasMatrixOverride)
            {
                m_MatrixOverride.Set(3, 0, position.X());
                m_MatrixOverride.Set(3, 1, position.Y());
                m_MatrixOverride.Set(3, 2, position.Z());
            }

            m_Position = position;
        }

        constexpr void SetRotation(const Quaternion& rotation) noexcept
        {
            ClearMatrixOverride();
            m_Rotation = rotation;
        }

        constexpr void SetScale(const Vector3& scale) noexcept
        {
            ClearMatrixOverride();
            m_Scale = scale;
        }

        Vector3 TransformPoint(const Vector3& point) const noexcept
        {
            if (m_bHasMatrixOverride)
            {
                return m_MatrixOverride.TransformPoint(point);
            }

            return TransformVector(point) + m_Position;
        }

        Vector3 TransformVector(const Vector3& vector) const noexcept
        {
            if (m_bHasMatrixOverride)
            {
                return m_MatrixOverride.TransformVector(vector);
            }

            return m_Rotation.RotateVector(ScaleVector(vector, m_Scale));
        }

        Vector3 InverseTransformPoint(const Vector3& point) const noexcept
        {
            if (m_bHasMatrixOverride)
            {
                return Inversed().TransformPoint(point);
            }

            return InverseTransformVector(point - m_Position);
        }

        Vector3 InverseTransformVector(const Vector3& vector) const noexcept
        {
            if (m_bHasMatrixOverride)
            {
                return Inversed().TransformVector(vector);
            }

            const Vector3 unrotated = m_Rotation.Inversed().RotateVector(vector);
            return ScaleVector(unrotated, SafeReciprocal(m_Scale));
        }

        Matrix4x4 ToMatrix() const noexcept
        {
            if (m_bHasMatrixOverride)
            {
                return m_MatrixOverride;
            }

            return Matrix4x4::Scale(m_Scale) * RotationMatrix(m_Rotation) * Matrix4x4::Translation(m_Position);
        }

        static Transform FromMatrix(const Matrix4x4& matrix) noexcept
        {
            const Vector3 position(matrix.At(3, 0), matrix.At(3, 1), matrix.At(3, 2));
            const Vector3 row0(matrix.At(0, 0), matrix.At(0, 1), matrix.At(0, 2));
            const Vector3 row1(matrix.At(1, 0), matrix.At(1, 1), matrix.At(1, 2));
            const Vector3 row2(matrix.At(2, 0), matrix.At(2, 1), matrix.At(2, 2));
            const Vector3 scale(row0.Length(), row1.Length(), row2.Length());
            const Vector3 reciprocalScale = SafeReciprocal(scale);

            const Matrix4x4 rotationMatrix(
                row0.X() * reciprocalScale.X(), row0.Y() * reciprocalScale.X(), row0.Z() * reciprocalScale.X(), 0.0f,
                row1.X() * reciprocalScale.Y(), row1.Y() * reciprocalScale.Y(), row1.Z() * reciprocalScale.Y(), 0.0f,
                row2.X() * reciprocalScale.Z(), row2.Y() * reciprocalScale.Z(), row2.Z() * reciprocalScale.Z(), 0.0f,
                0.0f, 0.0f, 0.0f, 1.0f);

            Transform result(position, QuaternionFromRotationMatrix(rotationMatrix), scale);
            result.m_MatrixOverride = matrix;
            result.m_bHasMatrixOverride = true;
            return result;
        }

        Transform Inversed() const noexcept
        {
            return FromMatrix(InverseAffineMatrix(ToMatrix()));
        }

        Transform operator*(const Transform& child) const noexcept
        {
            return FromMatrix(child.ToMatrix() * ToMatrix());
        }

        bool IsNearlyEqual(const Transform& other, float tolerance = KindaSmallNumber) const noexcept
        {
            if (m_bHasMatrixOverride || other.m_bHasMatrixOverride)
            {
                return MatrixNearlyEqual(ToMatrix(), other.ToMatrix(), tolerance);
            }

            return m_Position.IsNearlyEqual(other.m_Position, tolerance)
                && m_Rotation.IsNearlyEqual(other.m_Rotation, tolerance)
                && m_Scale.IsNearlyEqual(other.m_Scale, tolerance);
        }

    private:
        static constexpr Vector3 ScaleVector(const Vector3& value, const Vector3& scale) noexcept
        {
            return Vector3(value.X() * scale.X(), value.Y() * scale.Y(), value.Z() * scale.Z());
        }

        constexpr void ClearMatrixOverride() noexcept
        {
            m_bHasMatrixOverride = false;
            m_MatrixOverride = Matrix4x4::Identity();
        }

        static constexpr float SafeReciprocal(float value) noexcept
        {
            return IsNearlyZero(value) ? 0.0f : (1.0f / value);
        }

        static constexpr Vector3 SafeReciprocal(const Vector3& value) noexcept
        {
            return Vector3(SafeReciprocal(value.X()), SafeReciprocal(value.Y()), SafeReciprocal(value.Z()));
        }

        static Matrix4x4 RotationMatrix(const Quaternion& rotation) noexcept
        {
            const Quaternion q = rotation.Normalized();
            const float xx = q.X() * q.X();
            const float yy = q.Y() * q.Y();
            const float zz = q.Z() * q.Z();
            const float xy = q.X() * q.Y();
            const float xz = q.X() * q.Z();
            const float yz = q.Y() * q.Z();
            const float wx = q.W() * q.X();
            const float wy = q.W() * q.Y();
            const float wz = q.W() * q.Z();

            return Matrix4x4(
                1.0f - (2.0f * (yy + zz)), 2.0f * (xy + wz), 2.0f * (xz - wy), 0.0f,
                2.0f * (xy - wz), 1.0f - (2.0f * (xx + zz)), 2.0f * (yz + wx), 0.0f,
                2.0f * (xz + wy), 2.0f * (yz - wx), 1.0f - (2.0f * (xx + yy)), 0.0f,
                0.0f, 0.0f, 0.0f, 1.0f);
        }

        static bool MatrixNearlyEqual(const Matrix4x4& a, const Matrix4x4& b, float tolerance) noexcept
        {
            for (int row = 0; row < 4; ++row)
            {
                for (int column = 0; column < 4; ++column)
                {
                    if (!Ant::Math::IsNearlyEqual(a.At(row, column), b.At(row, column), tolerance))
                    {
                        return false;
                    }
                }
            }

            return true;
        }

        static Matrix4x4 InverseAffineMatrix(const Matrix4x4& matrix) noexcept
        {
            const float a00 = matrix.At(0, 0);
            const float a01 = matrix.At(0, 1);
            const float a02 = matrix.At(0, 2);
            const float a10 = matrix.At(1, 0);
            const float a11 = matrix.At(1, 1);
            const float a12 = matrix.At(1, 2);
            const float a20 = matrix.At(2, 0);
            const float a21 = matrix.At(2, 1);
            const float a22 = matrix.At(2, 2);

            const float determinant =
                (a00 * ((a11 * a22) - (a12 * a21)))
                - (a01 * ((a10 * a22) - (a12 * a20)))
                + (a02 * ((a10 * a21) - (a11 * a20)));
            if (IsNearlyZero(determinant, SmallNumber))
            {
                return Matrix4x4::Identity();
            }

            const float invDeterminant = 1.0f / determinant;
            const float b00 = ((a11 * a22) - (a12 * a21)) * invDeterminant;
            const float b01 = ((a02 * a21) - (a01 * a22)) * invDeterminant;
            const float b02 = ((a01 * a12) - (a02 * a11)) * invDeterminant;
            const float b10 = ((a12 * a20) - (a10 * a22)) * invDeterminant;
            const float b11 = ((a00 * a22) - (a02 * a20)) * invDeterminant;
            const float b12 = ((a02 * a10) - (a00 * a12)) * invDeterminant;
            const float b20 = ((a10 * a21) - (a11 * a20)) * invDeterminant;
            const float b21 = ((a01 * a20) - (a00 * a21)) * invDeterminant;
            const float b22 = ((a00 * a11) - (a01 * a10)) * invDeterminant;

            const Vector3 translation(matrix.At(3, 0), matrix.At(3, 1), matrix.At(3, 2));
            const Vector3 inverseTranslation(
                ((-translation.X()) * b00) + ((-translation.Y()) * b10) + ((-translation.Z()) * b20),
                ((-translation.X()) * b01) + ((-translation.Y()) * b11) + ((-translation.Z()) * b21),
                ((-translation.X()) * b02) + ((-translation.Y()) * b12) + ((-translation.Z()) * b22));

            return Matrix4x4(
                b00, b01, b02, 0.0f,
                b10, b11, b12, 0.0f,
                b20, b21, b22, 0.0f,
                inverseTranslation.X(), inverseTranslation.Y(), inverseTranslation.Z(), 1.0f);
        }

        static Quaternion QuaternionFromRotationMatrix(const Matrix4x4& matrix) noexcept
        {
            const float m00 = matrix.At(0, 0);
            const float m01 = matrix.At(0, 1);
            const float m02 = matrix.At(0, 2);
            const float m10 = matrix.At(1, 0);
            const float m11 = matrix.At(1, 1);
            const float m12 = matrix.At(1, 2);
            const float m20 = matrix.At(2, 0);
            const float m21 = matrix.At(2, 1);
            const float m22 = matrix.At(2, 2);
            const float trace = m00 + m11 + m22;

            if (trace > 0.0f)
            {
                const float s = std::sqrt(trace + 1.0f) * 2.0f;
                return Quaternion((m12 - m21) / s, (m20 - m02) / s, (m01 - m10) / s, 0.25f * s).Normalized();
            }

            if ((m00 > m11) && (m00 > m22))
            {
                const float s = std::sqrt(1.0f + m00 - m11 - m22) * 2.0f;
                return Quaternion(0.25f * s, (m01 + m10) / s, (m20 + m02) / s, (m12 - m21) / s).Normalized();
            }

            if (m11 > m22)
            {
                const float s = std::sqrt(1.0f + m11 - m00 - m22) * 2.0f;
                return Quaternion((m01 + m10) / s, 0.25f * s, (m12 + m21) / s, (m20 - m02) / s).Normalized();
            }

            const float s = std::sqrt(1.0f + m22 - m00 - m11) * 2.0f;
            return Quaternion((m20 + m02) / s, (m12 + m21) / s, 0.25f * s, (m01 - m10) / s).Normalized();
        }

        Vector3 m_Position = Vector3::Zero();
        Quaternion m_Rotation = Quaternion::Identity();
        Vector3 m_Scale = Vector3(1.0f, 1.0f, 1.0f);
        Matrix4x4 m_MatrixOverride = Matrix4x4::Identity();
        bool m_bHasMatrixOverride = false;
    };
}
