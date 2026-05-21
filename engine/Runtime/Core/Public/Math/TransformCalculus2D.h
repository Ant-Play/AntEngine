#pragma once

#include "Math/MathCommon.h"
#include "Math/RealTypes.h"
#include "Math/Vector.h"

#include <cmath>

namespace Ant::Math
{
    template <SupportedReal T>
    class TMatrix2x2
    {
    public:
        using RealType = T;
        using ValueType = T;
        using VectorType = TVector2<T>;

        constexpr TMatrix2x2() noexcept = default;

        constexpr TMatrix2x2(T m00, T m01, T m10, T m11) noexcept
            : m_Values{
                { m00, m01 },
                { m10, m11 },
            }
        {
        }

        static constexpr TMatrix2x2 Identity() noexcept
        {
            return TMatrix2x2(T{ 1 }, T{}, T{}, T{ 1 });
        }

        static constexpr TMatrix2x2 Scale(const VectorType& scale) noexcept
        {
            return TMatrix2x2(scale.X(), T{}, T{}, scale.Y());
        }

        static constexpr TMatrix2x2 Shear(T shearX, T shearY) noexcept
        {
            return TMatrix2x2(T{ 1 }, shearY, shearX, T{ 1 });
        }

        static TMatrix2x2 RotationRadians(T radians) noexcept
        {
            const T cosine = static_cast<T>(std::cos(radians));
            const T sine = static_cast<T>(std::sin(radians));
            return TMatrix2x2(cosine, sine, -sine, cosine);
        }

        static TMatrix2x2 RotationDegrees(T degrees) noexcept
        {
            return RotationRadians(ToRadians(degrees));
        }

        constexpr T At(int row, int column) const noexcept
        {
            return m_Values[row][column];
        }

        constexpr void Set(int row, int column, T value) noexcept
        {
            m_Values[row][column] = value;
        }

        constexpr TMatrix2x2 operator*(const TMatrix2x2& other) const noexcept
        {
            return TMatrix2x2(
                (m_Values[0][0] * other.m_Values[0][0]) + (m_Values[0][1] * other.m_Values[1][0]),
                (m_Values[0][0] * other.m_Values[0][1]) + (m_Values[0][1] * other.m_Values[1][1]),
                (m_Values[1][0] * other.m_Values[0][0]) + (m_Values[1][1] * other.m_Values[1][0]),
                (m_Values[1][0] * other.m_Values[0][1]) + (m_Values[1][1] * other.m_Values[1][1]));
        }

        constexpr VectorType TransformVector(const VectorType& vector) const noexcept
        {
            return VectorType(
                (vector.X() * m_Values[0][0]) + (vector.Y() * m_Values[1][0]),
                (vector.X() * m_Values[0][1]) + (vector.Y() * m_Values[1][1]));
        }

        constexpr T Determinant() const noexcept
        {
            return (m_Values[0][0] * m_Values[1][1]) - (m_Values[0][1] * m_Values[1][0]);
        }

        TMatrix2x2 Inversed() const noexcept
        {
            const T determinant = Determinant();
            if (RealNearlyZero(determinant, RealTraits<T>::SmallNumber))
            {
                return Identity();
            }

            const T reciprocal = T{ 1 } / determinant;
            return TMatrix2x2(
                m_Values[1][1] * reciprocal,
                -m_Values[0][1] * reciprocal,
                -m_Values[1][0] * reciprocal,
                m_Values[0][0] * reciprocal);
        }

        template <SupportedReal U>
        constexpr TMatrix2x2<U> Cast() const noexcept
        {
            return TMatrix2x2<U>(
                static_cast<U>(m_Values[0][0]),
                static_cast<U>(m_Values[0][1]),
                static_cast<U>(m_Values[1][0]),
                static_cast<U>(m_Values[1][1]));
        }

    private:
        T m_Values[2][2] = {};
    };

    template <SupportedReal T>
    class TScale2
    {
    public:
        using RealType = T;
        using VectorType = TVector2<T>;

        constexpr TScale2() noexcept = default;

        constexpr explicit TScale2(const VectorType& scale) noexcept
            : m_Scale(scale)
        {
        }

        constexpr TScale2(T x, T y) noexcept
            : m_Scale(x, y)
        {
        }

        constexpr const VectorType& Scale() const noexcept { return m_Scale; }

        constexpr VectorType TransformPoint(const VectorType& point) const noexcept
        {
            return TransformVector(point);
        }

        constexpr VectorType TransformVector(const VectorType& vector) const noexcept
        {
            return VectorType(vector.X() * m_Scale.X(), vector.Y() * m_Scale.Y());
        }

        constexpr TScale2 Inversed() const noexcept
        {
            return TScale2(SafeReciprocal(m_Scale.X()), SafeReciprocal(m_Scale.Y()));
        }

        constexpr TMatrix2x2<T> ToMatrix() const noexcept
        {
            return TMatrix2x2<T>::Scale(m_Scale);
        }

    private:
        static constexpr T SafeReciprocal(T value) noexcept
        {
            return RealNearlyZero(value) ? T{} : (T{ 1 } / value);
        }

        VectorType m_Scale = VectorType(T{ 1 }, T{ 1 });
    };

    template <SupportedReal T>
    class TShear2
    {
    public:
        using RealType = T;
        using VectorType = TVector2<T>;

        constexpr TShear2() noexcept = default;

        constexpr TShear2(T shearX, T shearY) noexcept
            : m_ShearX(shearX)
            , m_ShearY(shearY)
        {
        }

        constexpr T ShearX() const noexcept { return m_ShearX; }
        constexpr T ShearY() const noexcept { return m_ShearY; }

        constexpr VectorType TransformPoint(const VectorType& point) const noexcept
        {
            return TransformVector(point);
        }

        constexpr VectorType TransformVector(const VectorType& vector) const noexcept
        {
            return VectorType(
                vector.X() + (vector.Y() * m_ShearX),
                vector.Y() + (vector.X() * m_ShearY));
        }

        TMatrix2x2<T> Inversed() const noexcept
        {
            return ToMatrix().Inversed();
        }

        constexpr TMatrix2x2<T> ToMatrix() const noexcept
        {
            return TMatrix2x2<T>::Shear(m_ShearX, m_ShearY);
        }

    private:
        T m_ShearX = T{};
        T m_ShearY = T{};
    };

    template <SupportedReal T>
    class TQuat2
    {
    public:
        using RealType = T;
        using VectorType = TVector2<T>;

        constexpr TQuat2() noexcept = default;

        constexpr explicit TQuat2(T radians) noexcept
            : m_Radians(radians)
        {
        }

        static constexpr TQuat2 Identity() noexcept
        {
            return TQuat2(T{});
        }

        static constexpr TQuat2 FromRadians(T radians) noexcept
        {
            return TQuat2(radians);
        }

        static constexpr TQuat2 FromDegrees(T degrees) noexcept
        {
            return TQuat2(ToRadians(degrees));
        }

        constexpr T Radians() const noexcept { return m_Radians; }
        constexpr T Degrees() const noexcept { return ToDegrees(m_Radians); }

        VectorType TransformPoint(const VectorType& point) const noexcept
        {
            return TransformVector(point);
        }

        VectorType TransformVector(const VectorType& vector) const noexcept
        {
            return ToMatrix().TransformVector(vector);
        }

        constexpr TQuat2 Inversed() const noexcept
        {
            return TQuat2(-m_Radians);
        }

        TMatrix2x2<T> ToMatrix() const noexcept
        {
            return TMatrix2x2<T>::RotationRadians(m_Radians);
        }

    private:
        T m_Radians = T{};
    };

    template <SupportedReal T>
    class TTransform2
    {
    public:
        using RealType = T;
        using VectorType = TVector2<T>;
        using MatrixType = TMatrix2x2<T>;
        using QuatType = TQuat2<T>;

        constexpr TTransform2() noexcept = default;

        constexpr TTransform2(const VectorType& translation, const QuatType& rotation, const VectorType& scale) noexcept
            : m_Linear(MatrixType::Scale(scale) * rotation.ToMatrix())
            , m_Translation(translation)
        {
        }

        static constexpr TTransform2 Identity() noexcept
        {
            return TTransform2(MatrixType::Identity(), VectorType::Zero());
        }

        constexpr const MatrixType& LinearMatrix() const noexcept { return m_Linear; }
        constexpr const VectorType& Translation() const noexcept { return m_Translation; }

        constexpr VectorType TransformPoint(const VectorType& point) const noexcept
        {
            return TransformVector(point) + m_Translation;
        }

        constexpr VectorType TransformVector(const VectorType& vector) const noexcept
        {
            return m_Linear.TransformVector(vector);
        }

        VectorType InverseTransformPoint(const VectorType& point) const noexcept
        {
            return Inversed().TransformPoint(point);
        }

        VectorType InverseTransformVector(const VectorType& vector) const noexcept
        {
            return m_Linear.Inversed().TransformVector(vector);
        }

        TTransform2 Inversed() const noexcept
        {
            const MatrixType inverseLinear = m_Linear.Inversed();
            return TTransform2(inverseLinear, inverseLinear.TransformVector(-m_Translation));
        }

        constexpr TTransform2 operator*(const TTransform2& child) const noexcept
        {
            return TTransform2(child.m_Linear * m_Linear, TransformPoint(child.m_Translation));
        }

    private:
        constexpr TTransform2(const MatrixType& linear, const VectorType& translation) noexcept
            : m_Linear(linear)
            , m_Translation(translation)
        {
        }

        MatrixType m_Linear = MatrixType::Identity();
        VectorType m_Translation = VectorType::Zero();
    };

    using Matrix2x2 = TMatrix2x2<WorldReal>;
    using Matrix2x2f = TMatrix2x2<RenderReal>;
    using Matrix2x2d = TMatrix2x2<double>;

    using Scale2 = TScale2<WorldReal>;
    using Scale2f = TScale2<RenderReal>;
    using Scale2d = TScale2<double>;

    using Shear2 = TShear2<WorldReal>;
    using Shear2f = TShear2<RenderReal>;
    using Shear2d = TShear2<double>;

    using Quat2 = TQuat2<WorldReal>;
    using Quat2f = TQuat2<RenderReal>;
    using Quat2d = TQuat2<double>;

    using Transform2 = TTransform2<WorldReal>;
    using Transform2f = TTransform2<RenderReal>;
    using Transform2d = TTransform2<double>;
}
