#pragma once

#include "Math/Geometry.h"
#include "Math/Matrix.h"
#include "Math/Quaternion.h"
#include "Math/Rotator.h"
#include "Math/Vector.h"

namespace Ant::Math
{
    namespace Detail
    {
        template <SupportedReal T>
        TMatrix4x4<T> BuildQuatRotationMatrix(const TQuat<T>& rotation) noexcept
        {
            const TQuat<T> q = rotation.Normalized();
            const T xx = q.X() * q.X();
            const T yy = q.Y() * q.Y();
            const T zz = q.Z() * q.Z();
            const T xy = q.X() * q.Y();
            const T xz = q.X() * q.Z();
            const T yz = q.Y() * q.Z();
            const T wx = q.W() * q.X();
            const T wy = q.W() * q.Y();
            const T wz = q.W() * q.Z();

            return TMatrix4x4<T>(
                T{ 1 } - (T{ 2 } * (yy + zz)), T{ 2 } * (xy + wz), T{ 2 } * (xz - wy), T{},
                T{ 2 } * (xy - wz), T{ 1 } - (T{ 2 } * (xx + zz)), T{ 2 } * (yz + wx), T{},
                T{ 2 } * (xz + wy), T{ 2 } * (yz - wx), T{ 1 } - (T{ 2 } * (xx + yy)), T{},
                T{}, T{}, T{}, T{ 1 });
        }

        template <SupportedReal T>
        TMatrix4x4<T> BuildRotatorMatrix(const TRotator<T>& rotation) noexcept
        {
            return BuildQuatRotationMatrix(rotation.Quaternion());
        }
    }

    template <SupportedReal T>
    class TTranslationMatrix
    {
    public:
        using RealType = T;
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
        using RealType = T;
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
        using RealType = T;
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
    class TRotationTranslationMatrix
    {
    public:
        using RealType = T;
        using MatrixType = TMatrix4x4<T>;
        using RotatorType = TRotator<T>;
        using VectorType = TVector3<T>;

        TRotationTranslationMatrix(const RotatorType& rotation, const VectorType& translation) noexcept
            : m_Matrix(Detail::BuildRotatorMatrix(rotation) * MatrixType::Translation(translation))
        {
        }

        constexpr MatrixType ToMatrix4x4() const noexcept { return m_Matrix; }
        constexpr VectorType TransformPoint(const VectorType& point) const noexcept { return m_Matrix.TransformPoint(point); }
        constexpr VectorType TransformVector(const VectorType& vector) const noexcept { return m_Matrix.TransformVector(vector); }

    private:
        MatrixType m_Matrix = MatrixType::Identity();
    };

    template <SupportedReal T>
    class TScaleRotationTranslationMatrix
    {
    public:
        using RealType = T;
        using MatrixType = TMatrix4x4<T>;
        using RotatorType = TRotator<T>;
        using VectorType = TVector3<T>;

        TScaleRotationTranslationMatrix(const VectorType& scale, const RotatorType& rotation, const VectorType& translation) noexcept
            : m_Matrix(MatrixType::Scale(scale) * Detail::BuildRotatorMatrix(rotation) * MatrixType::Translation(translation))
        {
        }

        constexpr MatrixType ToMatrix4x4() const noexcept { return m_Matrix; }
        constexpr VectorType TransformPoint(const VectorType& point) const noexcept { return m_Matrix.TransformPoint(point); }
        constexpr VectorType TransformVector(const VectorType& vector) const noexcept { return m_Matrix.TransformVector(vector); }

    private:
        MatrixType m_Matrix = MatrixType::Identity();
    };

    template <SupportedReal T>
    class TQuatRotationTranslationMatrix
    {
    public:
        using RealType = T;
        using MatrixType = TMatrix4x4<T>;
        using QuatType = TQuat<T>;
        using VectorType = TVector3<T>;

        TQuatRotationTranslationMatrix(const QuatType& rotation, const VectorType& translation) noexcept
            : m_Matrix(Detail::BuildQuatRotationMatrix(rotation) * MatrixType::Translation(translation))
        {
        }

        constexpr MatrixType ToMatrix4x4() const noexcept { return m_Matrix; }
        constexpr VectorType TransformPoint(const VectorType& point) const noexcept { return m_Matrix.TransformPoint(point); }
        constexpr VectorType TransformVector(const VectorType& vector) const noexcept { return m_Matrix.TransformVector(vector); }

    private:
        MatrixType m_Matrix = MatrixType::Identity();
    };

    template <SupportedReal T>
    class TQuatRotationMatrix
    {
    public:
        using RealType = T;
        using MatrixType = TMatrix4x4<T>;
        using QuatType = TQuat<T>;
        using VectorType = TVector3<T>;

        explicit TQuatRotationMatrix(const QuatType& rotation) noexcept
            : m_Matrix(Detail::BuildQuatRotationMatrix(rotation))
        {
        }

        constexpr MatrixType ToMatrix4x4() const noexcept { return m_Matrix; }
        constexpr VectorType TransformPoint(const VectorType& point) const noexcept { return m_Matrix.TransformPoint(point); }
        constexpr VectorType TransformVector(const VectorType& vector) const noexcept { return m_Matrix.TransformVector(vector); }

    private:
        MatrixType m_Matrix = MatrixType::Identity();
    };

    template <SupportedReal T>
    class TInverseRotationMatrix
    {
    public:
        using RealType = T;
        using MatrixType = TMatrix4x4<T>;
        using RotatorType = TRotator<T>;
        using VectorType = TVector3<T>;

        explicit TInverseRotationMatrix(const RotatorType& rotation) noexcept
            : m_Matrix(Detail::BuildRotatorMatrix(rotation).Transposed())
        {
        }

        constexpr MatrixType ToMatrix4x4() const noexcept { return m_Matrix; }
        constexpr VectorType TransformPoint(const VectorType& point) const noexcept { return m_Matrix.TransformPoint(point); }
        constexpr VectorType TransformVector(const VectorType& vector) const noexcept { return m_Matrix.TransformVector(vector); }

    private:
        MatrixType m_Matrix = MatrixType::Identity();
    };

    template <SupportedReal T>
    class TRotationAboutPointMatrix
    {
    public:
        using RealType = T;
        using MatrixType = TMatrix4x4<T>;
        using RotatorType = TRotator<T>;
        using VectorType = TVector3<T>;

        TRotationAboutPointMatrix(const RotatorType& rotation, const VectorType& point) noexcept
            : m_Matrix(MatrixType::Translation(-point) * Detail::BuildRotatorMatrix(rotation) * MatrixType::Translation(point))
        {
        }

        constexpr MatrixType ToMatrix4x4() const noexcept { return m_Matrix; }
        constexpr VectorType TransformPoint(const VectorType& point) const noexcept { return m_Matrix.TransformPoint(point); }
        constexpr VectorType TransformVector(const VectorType& vector) const noexcept { return m_Matrix.TransformVector(vector); }

    private:
        MatrixType m_Matrix = MatrixType::Identity();
    };

    template <SupportedReal T>
    class TPerspectiveMatrix
    {
    public:
        using RealType = T;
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
    class TReversedZPerspectiveMatrix
    {
    public:
        using RealType = T;
        using MatrixType = TMatrix4x4<T>;
        using VectorType = TVector3<T>;

        TReversedZPerspectiveMatrix(T fovYDegrees, T aspectRatio, T nearPlane, T farPlane) noexcept
            : m_Matrix(MatrixType::ReversedZPerspectiveFovLH(fovYDegrees, aspectRatio, nearPlane, farPlane))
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
        using RealType = T;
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
    class TReversedZOrthoMatrix
    {
    public:
        using RealType = T;
        using MatrixType = TMatrix4x4<T>;
        using VectorType = TVector3<T>;

        constexpr TReversedZOrthoMatrix(T width, T height, T nearPlane, T farPlane) noexcept
            : m_Matrix(MatrixType::ReversedZOrthographicLH(width, height, nearPlane, farPlane))
        {
        }

        constexpr TReversedZOrthoMatrix(T left, T right, T bottom, T top, T nearPlane, T farPlane) noexcept
            : m_Matrix(MatrixType::ReversedZOrthographicOffCenterLH(left, right, bottom, top, nearPlane, farPlane))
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
        using RealType = T;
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

    template <SupportedReal T>
    class TClipProjectionMatrix
    {
    public:
        using RealType = T;
        using MatrixType = TMatrix4x4<T>;
        using PlaneType = TPlane<T>;
        using VectorType = TVector3<T>;

        TClipProjectionMatrix(const MatrixType& sourceProjection, const PlaneType& plane) noexcept
            : m_Matrix(BuildClipProjectionMatrix(sourceProjection, plane))
        {
        }

        constexpr MatrixType ToMatrix4x4() const noexcept { return m_Matrix; }
        constexpr VectorType TransformPoint(const VectorType& point) const noexcept { return m_Matrix.TransformPoint(point); }
        constexpr VectorType TransformVector(const VectorType& vector) const noexcept { return m_Matrix.TransformVector(vector); }

    private:
        static constexpr T Sign(T value) noexcept
        {
            return (value > T{}) ? T{ 1 } : ((value < T{}) ? T{ -1 } : T{});
        }

        static MatrixType BuildClipProjectionMatrix(const MatrixType& sourceProjection, const PlaneType& plane) noexcept
        {
            MatrixType result = sourceProjection;
            const VectorType& normal = plane.Normal();
            const T cornerX = Sign(normal.X()) / sourceProjection.At(0, 0);
            const T cornerY = Sign(normal.Y()) / sourceProjection.At(1, 1);
            const T cornerZ = T{ 1 };
            const T cornerW = -(T{ 1 } - sourceProjection.At(2, 2)) / sourceProjection.At(3, 2);
            const T dot = (normal.X() * cornerX)
                + (normal.Y() * cornerY)
                + (normal.Z() * cornerZ)
                + (plane.Distance() * cornerW);

            if (RealNearlyZero(dot, RealTraits<T>::SmallNumber))
            {
                return result;
            }

            const T scale = T{ 1 } / dot;
            result.Set(0, 2, normal.X() * scale);
            result.Set(1, 2, normal.Y() * scale);
            result.Set(2, 2, normal.Z() * scale);
            result.Set(3, 2, plane.Distance() * scale);
            return result;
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

    using RotationTranslationMatrix = TRotationTranslationMatrix<WorldReal>;
    using RotationTranslationMatrixf = TRotationTranslationMatrix<RenderReal>;
    using RotationTranslationMatrixd = TRotationTranslationMatrix<double>;

    using ScaleRotationTranslationMatrix = TScaleRotationTranslationMatrix<WorldReal>;
    using ScaleRotationTranslationMatrixf = TScaleRotationTranslationMatrix<RenderReal>;
    using ScaleRotationTranslationMatrixd = TScaleRotationTranslationMatrix<double>;

    using QuatRotationTranslationMatrix = TQuatRotationTranslationMatrix<WorldReal>;
    using QuatRotationTranslationMatrixf = TQuatRotationTranslationMatrix<RenderReal>;
    using QuatRotationTranslationMatrixd = TQuatRotationTranslationMatrix<double>;

    using QuatRotationMatrix = TQuatRotationMatrix<WorldReal>;
    using QuatRotationMatrixf = TQuatRotationMatrix<RenderReal>;
    using QuatRotationMatrixd = TQuatRotationMatrix<double>;

    using InverseRotationMatrix = TInverseRotationMatrix<WorldReal>;
    using InverseRotationMatrixf = TInverseRotationMatrix<RenderReal>;
    using InverseRotationMatrixd = TInverseRotationMatrix<double>;

    using RotationAboutPointMatrix = TRotationAboutPointMatrix<WorldReal>;
    using RotationAboutPointMatrixf = TRotationAboutPointMatrix<RenderReal>;
    using RotationAboutPointMatrixd = TRotationAboutPointMatrix<double>;

    using PerspectiveMatrix = TPerspectiveMatrix<WorldReal>;
    using PerspectiveMatrixf = TPerspectiveMatrix<RenderReal>;
    using PerspectiveMatrixd = TPerspectiveMatrix<double>;

    using ReversedZPerspectiveMatrix = TReversedZPerspectiveMatrix<WorldReal>;
    using ReversedZPerspectiveMatrixf = TReversedZPerspectiveMatrix<RenderReal>;
    using ReversedZPerspectiveMatrixd = TReversedZPerspectiveMatrix<double>;

    using OrthoMatrix = TOrthoMatrix<WorldReal>;
    using OrthoMatrixf = TOrthoMatrix<RenderReal>;
    using OrthoMatrixd = TOrthoMatrix<double>;

    using ReversedZOrthoMatrix = TReversedZOrthoMatrix<WorldReal>;
    using ReversedZOrthoMatrixf = TReversedZOrthoMatrix<RenderReal>;
    using ReversedZOrthoMatrixd = TReversedZOrthoMatrix<double>;

    using MirrorMatrix = TMirrorMatrix<WorldReal>;
    using MirrorMatrixf = TMirrorMatrix<RenderReal>;
    using MirrorMatrixd = TMirrorMatrix<double>;

    using ClipProjectionMatrix = TClipProjectionMatrix<WorldReal>;
    using ClipProjectionMatrixf = TClipProjectionMatrix<RenderReal>;
    using ClipProjectionMatrixd = TClipProjectionMatrix<double>;
}
