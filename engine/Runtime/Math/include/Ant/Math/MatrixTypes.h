#pragma once

#include <Ant/Math/Geometry.h>
#include <Ant/Math/Matrix.h>
#include <Ant/Math/Vector.h>

namespace Ant::Math
{
    class TranslationMatrix
    {
    public:
        constexpr explicit TranslationMatrix(const Vector3& translation) noexcept
            : m_Matrix(Matrix4x4::Translation(translation))
        {
        }

        constexpr Matrix4x4 ToMatrix4x4() const noexcept { return m_Matrix; }
        constexpr Vector3 TransformPoint(const Vector3& point) const noexcept { return m_Matrix.TransformPoint(point); }
        constexpr Vector3 TransformVector(const Vector3& vector) const noexcept { return m_Matrix.TransformVector(vector); }

    private:
        Matrix4x4 m_Matrix = Matrix4x4::Identity();
    };

    class ScaleMatrix
    {
    public:
        constexpr explicit ScaleMatrix(const Vector3& scale) noexcept
            : m_Matrix(Matrix4x4::Scale(scale))
        {
        }

        constexpr Matrix4x4 ToMatrix4x4() const noexcept { return m_Matrix; }
        constexpr Vector3 TransformPoint(const Vector3& point) const noexcept { return m_Matrix.TransformPoint(point); }
        constexpr Vector3 TransformVector(const Vector3& vector) const noexcept { return m_Matrix.TransformVector(vector); }

    private:
        Matrix4x4 m_Matrix = Matrix4x4::Identity();
    };

    class RotationMatrix
    {
    public:
        constexpr RotationMatrix() noexcept = default;

        static RotationMatrix YawPitchRollDegrees(float yawDegrees, float pitchDegrees, float rollDegrees) noexcept
        {
            return RotationMatrix(Matrix4x4::RotationYawPitchRollDegrees(yawDegrees, pitchDegrees, rollDegrees));
        }

        constexpr Matrix4x4 ToMatrix4x4() const noexcept { return m_Matrix; }
        constexpr Vector3 TransformPoint(const Vector3& point) const noexcept { return m_Matrix.TransformPoint(point); }
        constexpr Vector3 TransformVector(const Vector3& vector) const noexcept { return m_Matrix.TransformVector(vector); }

    private:
        constexpr explicit RotationMatrix(const Matrix4x4& matrix) noexcept
            : m_Matrix(matrix)
        {
        }

        Matrix4x4 m_Matrix = Matrix4x4::Identity();
    };

    class PerspectiveMatrix
    {
    public:
        PerspectiveMatrix(float fovYDegrees, float aspectRatio, float nearPlane, float farPlane) noexcept
            : m_Matrix(Matrix4x4::PerspectiveFovLH(fovYDegrees, aspectRatio, nearPlane, farPlane))
        {
        }

        constexpr Matrix4x4 ToMatrix4x4() const noexcept { return m_Matrix; }
        constexpr Vector3 TransformPoint(const Vector3& point) const noexcept { return m_Matrix.TransformPoint(point); }
        constexpr Vector3 TransformVector(const Vector3& vector) const noexcept { return m_Matrix.TransformVector(vector); }

    private:
        Matrix4x4 m_Matrix = Matrix4x4::Identity();
    };

    class OrthoMatrix
    {
    public:
        constexpr OrthoMatrix(float width, float height, float nearPlane, float farPlane) noexcept
            : m_Matrix(Matrix4x4::OrthographicLH(width, height, nearPlane, farPlane))
        {
        }

        constexpr Matrix4x4 ToMatrix4x4() const noexcept { return m_Matrix; }
        constexpr Vector3 TransformPoint(const Vector3& point) const noexcept { return m_Matrix.TransformPoint(point); }
        constexpr Vector3 TransformVector(const Vector3& vector) const noexcept { return m_Matrix.TransformVector(vector); }

    private:
        Matrix4x4 m_Matrix = Matrix4x4::Identity();
    };

    class MirrorMatrix
    {
    public:
        explicit constexpr MirrorMatrix(const Plane& plane) noexcept
            : m_Matrix(BuildMirrorMatrix(plane))
        {
        }

        constexpr Matrix4x4 ToMatrix4x4() const noexcept { return m_Matrix; }
        constexpr Vector3 TransformPoint(const Vector3& point) const noexcept { return m_Matrix.TransformPoint(point); }
        constexpr Vector3 TransformVector(const Vector3& vector) const noexcept { return m_Matrix.TransformVector(vector); }

    private:
        static constexpr Matrix4x4 BuildMirrorMatrix(const Plane& plane) noexcept
        {
            const Vector3& normal = plane.Normal();
            const float x = normal.X();
            const float y = normal.Y();
            const float z = normal.Z();
            const float d = plane.Distance();

            return Matrix4x4(
                1.0f - (2.0f * x * x), -2.0f * y * x, -2.0f * z * x, 0.0f,
                -2.0f * x * y, 1.0f - (2.0f * y * y), -2.0f * z * y, 0.0f,
                -2.0f * x * z, -2.0f * y * z, 1.0f - (2.0f * z * z), 0.0f,
                -2.0f * d * x, -2.0f * d * y, -2.0f * d * z, 1.0f);
        }

        Matrix4x4 m_Matrix = Matrix4x4::Identity();
    };
}
