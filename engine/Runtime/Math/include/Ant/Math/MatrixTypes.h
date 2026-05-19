#pragma once

#include <Ant/Math/Geometry.h>
#include <Ant/Math/Matrix.h>
#include <Ant/Math/Vector.h>

namespace Ant::Math
{
    template <SupportedReal T>
    class TTranslationMatrix
    {
    public:
        using FReal = T;
        using MatrixType = TMatrix4x4<T>;
        using VectorType = TVector3<T>;

        constexpr explicit TTranslationMatrix(const VectorType& translation) noexcept
            : m_Matrix(MatrixType::Translation(translation))
        {
        }

        constexpr MatrixType ToMatrix4x4() const noexcept { return m_Matrix; }
        constexpr VectorType TransformPoint(const VectorType& point) const noexcept { return m_Matrix.TransformPoint(point); }
        constexpr VectorType TransformVector(const VectorType& vector) const noexcept { return m_Matrix.TransformVector(vector); }

    private:
        MatrixType m_Matrix = MatrixType::Identity();
    };

    template <SupportedReal T>
    class TScaleMatrix
    {
    public:
        using FReal = T;
        using MatrixType = TMatrix4x4<T>;
        using VectorType = TVector3<T>;

        constexpr explicit TScaleMatrix(const VectorType& scale) noexcept
            : m_Matrix(MatrixType::Scale(scale))
        {
        }

        constexpr MatrixType ToMatrix4x4() const noexcept { return m_Matrix; }
        constexpr VectorType TransformPoint(const VectorType& point) const noexcept { return m_Matrix.TransformPoint(point); }
        constexpr VectorType TransformVector(const VectorType& vector) const noexcept { return m_Matrix.TransformVector(vector); }

    private:
        MatrixType m_Matrix = MatrixType::Identity();
    };

    template <SupportedReal T>
    class TRotationMatrix
    {
    public:
        using FReal = T;
        using MatrixType = TMatrix4x4<T>;
        using VectorType = TVector3<T>;

        constexpr TRotationMatrix() noexcept = default;

        static TRotationMatrix YawPitchRollDegrees(T yawDegrees, T pitchDegrees, T rollDegrees) noexcept
        {
            return TRotationMatrix(MatrixType::RotationYawPitchRollDegrees(yawDegrees, pitchDegrees, rollDegrees));
        }

        constexpr MatrixType ToMatrix4x4() const noexcept { return m_Matrix; }
        constexpr VectorType TransformPoint(const VectorType& point) const noexcept { return m_Matrix.TransformPoint(point); }
        constexpr VectorType TransformVector(const VectorType& vector) const noexcept { return m_Matrix.TransformVector(vector); }

    private:
        constexpr explicit TRotationMatrix(const MatrixType& matrix) noexcept
            : m_Matrix(matrix)
        {
        }

        MatrixType m_Matrix = MatrixType::Identity();
    };

    template <SupportedReal T>
    class TPerspectiveMatrix
    {
    public:
        using FReal = T;
        using MatrixType = TMatrix4x4<T>;
        using VectorType = TVector3<T>;

        TPerspectiveMatrix(T fovYDegrees, T aspectRatio, T nearPlane, T farPlane) noexcept
            : m_Matrix(MatrixType::PerspectiveFovLH(fovYDegrees, aspectRatio, nearPlane, farPlane))
        {
        }

        constexpr MatrixType ToMatrix4x4() const noexcept { return m_Matrix; }
        constexpr VectorType TransformPoint(const VectorType& point) const noexcept { return m_Matrix.TransformPoint(point); }
        constexpr VectorType TransformVector(const VectorType& vector) const noexcept { return m_Matrix.TransformVector(vector); }

    private:
        MatrixType m_Matrix = MatrixType::Identity();
    };

    template <SupportedReal T>
    class TOrthoMatrix
    {
    public:
        using FReal = T;
        using MatrixType = TMatrix4x4<T>;
        using VectorType = TVector3<T>;

        constexpr TOrthoMatrix(T width, T height, T nearPlane, T farPlane) noexcept
            : m_Matrix(MatrixType::OrthographicLH(width, height, nearPlane, farPlane))
        {
        }

        constexpr MatrixType ToMatrix4x4() const noexcept { return m_Matrix; }
        constexpr VectorType TransformPoint(const VectorType& point) const noexcept { return m_Matrix.TransformPoint(point); }
        constexpr VectorType TransformVector(const VectorType& vector) const noexcept { return m_Matrix.TransformVector(vector); }

    private:
        MatrixType m_Matrix = MatrixType::Identity();
    };

    template <SupportedReal T>
    class TMirrorMatrix
    {
    public:
        using FReal = T;
        using MatrixType = TMatrix4x4<T>;
        using PlaneType = TPlane<T>;
        using VectorType = TVector3<T>;

        explicit constexpr TMirrorMatrix(const PlaneType& plane) noexcept
            : m_Matrix(BuildMirrorMatrix(plane))
        {
        }

        constexpr MatrixType ToMatrix4x4() const noexcept { return m_Matrix; }
        constexpr VectorType TransformPoint(const VectorType& point) const noexcept { return m_Matrix.TransformPoint(point); }
        constexpr VectorType TransformVector(const VectorType& vector) const noexcept { return m_Matrix.TransformVector(vector); }

    private:
        static constexpr MatrixType BuildMirrorMatrix(const PlaneType& plane) noexcept
        {
            const VectorType& normal = plane.Normal();
            const T x = normal.X();
            const T y = normal.Y();
            const T z = normal.Z();
            const T d = plane.Distance();

            return MatrixType(
                T{ 1 } - (T{ 2 } * x * x), -T{ 2 } * y * x, -T{ 2 } * z * x, T{},
                -T{ 2 } * x * y, T{ 1 } - (T{ 2 } * y * y), -T{ 2 } * z * y, T{},
                -T{ 2 } * x * z, -T{ 2 } * y * z, T{ 1 } - (T{ 2 } * z * z), T{},
                -T{ 2 } * d * x, -T{ 2 } * d * y, -T{ 2 } * d * z, T{ 1 });
        }

        MatrixType m_Matrix = MatrixType::Identity();
    };

    using TranslationMatrix = TTranslationMatrix<WorldReal>;
    using TranslationMatrixf = TTranslationMatrix<RenderReal>;
    using TranslationMatrixd = TTranslationMatrix<double>;

    using ScaleMatrix = TScaleMatrix<WorldReal>;
    using ScaleMatrixf = TScaleMatrix<RenderReal>;
    using ScaleMatrixd = TScaleMatrix<double>;

    using RotationMatrix = TRotationMatrix<WorldReal>;
    using RotationMatrixf = TRotationMatrix<RenderReal>;
    using RotationMatrixd = TRotationMatrix<double>;

    using PerspectiveMatrix = TPerspectiveMatrix<WorldReal>;
    using PerspectiveMatrixf = TPerspectiveMatrix<RenderReal>;
    using PerspectiveMatrixd = TPerspectiveMatrix<double>;

    using OrthoMatrix = TOrthoMatrix<WorldReal>;
    using OrthoMatrixf = TOrthoMatrix<RenderReal>;
    using OrthoMatrixd = TOrthoMatrix<double>;

    using MirrorMatrix = TMirrorMatrix<WorldReal>;
    using MirrorMatrixf = TMirrorMatrix<RenderReal>;
    using MirrorMatrixd = TMirrorMatrix<double>;
}
