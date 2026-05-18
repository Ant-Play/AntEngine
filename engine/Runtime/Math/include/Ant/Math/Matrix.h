#pragma once

#include <Ant/Math/MathCommon.h>
#include <Ant/Math/Vector.h>

#include <cmath>

namespace Ant::Math
{
    class Matrix3x3
    {
    public:
        constexpr Matrix3x3() noexcept = default;

        constexpr Matrix3x3(
            float m00, float m01, float m02,
            float m10, float m11, float m12,
            float m20, float m21, float m22) noexcept
            : m_Values{
                { m00, m01, m02 },
                { m10, m11, m12 },
                { m20, m21, m22 },
            }
        {
        }

        static constexpr Matrix3x3 Identity() noexcept
        {
            return Matrix3x3(
                1.0f, 0.0f, 0.0f,
                0.0f, 1.0f, 0.0f,
                0.0f, 0.0f, 1.0f);
        }

        constexpr float At(int row, int column) const noexcept
        {
            return m_Values[row][column];
        }

        constexpr void Set(int row, int column, float value) noexcept
        {
            m_Values[row][column] = value;
        }

        constexpr Matrix3x3 Transposed() const noexcept
        {
            return Matrix3x3(
                m_Values[0][0], m_Values[1][0], m_Values[2][0],
                m_Values[0][1], m_Values[1][1], m_Values[2][1],
                m_Values[0][2], m_Values[1][2], m_Values[2][2]);
        }

        constexpr Matrix3x3 operator*(const Matrix3x3& other) const noexcept
        {
            Matrix3x3 result;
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

        constexpr Vector3 TransformVector(const Vector3& vector) const noexcept
        {
            return Vector3(
                (vector.X() * m_Values[0][0]) + (vector.Y() * m_Values[1][0]) + (vector.Z() * m_Values[2][0]),
                (vector.X() * m_Values[0][1]) + (vector.Y() * m_Values[1][1]) + (vector.Z() * m_Values[2][1]),
                (vector.X() * m_Values[0][2]) + (vector.Y() * m_Values[1][2]) + (vector.Z() * m_Values[2][2]));
        }

    private:
        float m_Values[3][3] = {};
    };

    class Matrix4x4
    {
    public:
        constexpr Matrix4x4() noexcept = default;

        constexpr Matrix4x4(
            float m00, float m01, float m02, float m03,
            float m10, float m11, float m12, float m13,
            float m20, float m21, float m22, float m23,
            float m30, float m31, float m32, float m33) noexcept
            : m_Values{
                { m00, m01, m02, m03 },
                { m10, m11, m12, m13 },
                { m20, m21, m22, m23 },
                { m30, m31, m32, m33 },
            }
        {
        }

        static constexpr Matrix4x4 Identity() noexcept
        {
            return Matrix4x4(
                1.0f, 0.0f, 0.0f, 0.0f,
                0.0f, 1.0f, 0.0f, 0.0f,
                0.0f, 0.0f, 1.0f, 0.0f,
                0.0f, 0.0f, 0.0f, 1.0f);
        }

        static constexpr Matrix4x4 Translation(const Vector3& translation) noexcept
        {
            return Matrix4x4(
                1.0f, 0.0f, 0.0f, 0.0f,
                0.0f, 1.0f, 0.0f, 0.0f,
                0.0f, 0.0f, 1.0f, 0.0f,
                translation.X(), translation.Y(), translation.Z(), 1.0f);
        }

        static constexpr Matrix4x4 Scale(const Vector3& scale) noexcept
        {
            return Matrix4x4(
                scale.X(), 0.0f, 0.0f, 0.0f,
                0.0f, scale.Y(), 0.0f, 0.0f,
                0.0f, 0.0f, scale.Z(), 0.0f,
                0.0f, 0.0f, 0.0f, 1.0f);
        }

        static Matrix4x4 RotationYawPitchRollDegrees(float yawDegrees, float pitchDegrees, float rollDegrees) noexcept
        {
            const float yaw = ToRadians(yawDegrees);
            const float pitch = ToRadians(pitchDegrees);
            const float roll = ToRadians(rollDegrees);

            const float cy = std::cos(yaw);
            const float sy = std::sin(yaw);
            const float cp = std::cos(pitch);
            const float sp = std::sin(pitch);
            const float cr = std::cos(roll);
            const float sr = std::sin(roll);

            const Matrix4x4 yawMatrix(
                cy, sy, 0.0f, 0.0f,
                -sy, cy, 0.0f, 0.0f,
                0.0f, 0.0f, 1.0f, 0.0f,
                0.0f, 0.0f, 0.0f, 1.0f);
            const Matrix4x4 pitchMatrix(
                cp, 0.0f, -sp, 0.0f,
                0.0f, 1.0f, 0.0f, 0.0f,
                sp, 0.0f, cp, 0.0f,
                0.0f, 0.0f, 0.0f, 1.0f);
            const Matrix4x4 rollMatrix(
                1.0f, 0.0f, 0.0f, 0.0f,
                0.0f, cr, sr, 0.0f,
                0.0f, -sr, cr, 0.0f,
                0.0f, 0.0f, 0.0f, 1.0f);

            return rollMatrix * pitchMatrix * yawMatrix;
        }

        static Matrix4x4 PerspectiveFovLH(float fovYDegrees, float aspectRatio, float nearPlane, float farPlane) noexcept
        {
            const float yScale = 1.0f / std::tan(ToRadians(fovYDegrees) * 0.5f);
            const float xScale = yScale / aspectRatio;
            const float depthScale = farPlane / (farPlane - nearPlane);

            return Matrix4x4(
                xScale, 0.0f, 0.0f, 0.0f,
                0.0f, yScale, 0.0f, 0.0f,
                0.0f, 0.0f, depthScale, 1.0f,
                0.0f, 0.0f, -nearPlane * depthScale, 0.0f);
        }

        static constexpr Matrix4x4 OrthographicLH(float width, float height, float nearPlane, float farPlane) noexcept
        {
            const float depthScale = 1.0f / (farPlane - nearPlane);
            return Matrix4x4(
                2.0f / width, 0.0f, 0.0f, 0.0f,
                0.0f, 2.0f / height, 0.0f, 0.0f,
                0.0f, 0.0f, depthScale, 0.0f,
                0.0f, 0.0f, -nearPlane * depthScale, 1.0f);
        }

        static Matrix4x4 LookAtLH(const Vector3& eye, const Vector3& target, const Vector3& up) noexcept
        {
            const Vector3 forward = (target - eye).Normalized();
            const Vector3 right = up.Cross(forward).Normalized();
            const Vector3 trueUp = forward.Cross(right);

            return Matrix4x4(
                right.X(), trueUp.X(), forward.X(), 0.0f,
                right.Y(), trueUp.Y(), forward.Y(), 0.0f,
                right.Z(), trueUp.Z(), forward.Z(), 0.0f,
                -eye.Dot(right), -eye.Dot(trueUp), -eye.Dot(forward), 1.0f);
        }

        constexpr float At(int row, int column) const noexcept
        {
            return m_Values[row][column];
        }

        constexpr void Set(int row, int column, float value) noexcept
        {
            m_Values[row][column] = value;
        }

        constexpr Matrix4x4 Transposed() const noexcept
        {
            return Matrix4x4(
                m_Values[0][0], m_Values[1][0], m_Values[2][0], m_Values[3][0],
                m_Values[0][1], m_Values[1][1], m_Values[2][1], m_Values[3][1],
                m_Values[0][2], m_Values[1][2], m_Values[2][2], m_Values[3][2],
                m_Values[0][3], m_Values[1][3], m_Values[2][3], m_Values[3][3]);
        }

        constexpr Matrix4x4 operator*(const Matrix4x4& other) const noexcept
        {
            Matrix4x4 result;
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

        constexpr Vector3 TransformPoint(const Vector3& point) const noexcept
        {
            const float x = (point.X() * m_Values[0][0]) + (point.Y() * m_Values[1][0]) + (point.Z() * m_Values[2][0]) + m_Values[3][0];
            const float y = (point.X() * m_Values[0][1]) + (point.Y() * m_Values[1][1]) + (point.Z() * m_Values[2][1]) + m_Values[3][1];
            const float z = (point.X() * m_Values[0][2]) + (point.Y() * m_Values[1][2]) + (point.Z() * m_Values[2][2]) + m_Values[3][2];
            const float w = (point.X() * m_Values[0][3]) + (point.Y() * m_Values[1][3]) + (point.Z() * m_Values[2][3]) + m_Values[3][3];

            if (!IsNearlyZero(w, SmallNumber) && !IsNearlyEqual(w, 1.0f))
            {
                return Vector3(x / w, y / w, z / w);
            }

            return Vector3(x, y, z);
        }

        constexpr Vector3 TransformVector(const Vector3& vector) const noexcept
        {
            return Vector3(
                (vector.X() * m_Values[0][0]) + (vector.Y() * m_Values[1][0]) + (vector.Z() * m_Values[2][0]),
                (vector.X() * m_Values[0][1]) + (vector.Y() * m_Values[1][1]) + (vector.Z() * m_Values[2][1]),
                (vector.X() * m_Values[0][2]) + (vector.Y() * m_Values[1][2]) + (vector.Z() * m_Values[2][2]));
        }

    private:
        float m_Values[4][4] = {};
    };
}
