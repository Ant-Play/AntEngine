#pragma once

#include "Math/Matrix.h"
#include "Math/Quaternion.h"
#include "Math/RealTypes.h"
#include "Math/Vector.h"

#include <cmath>

namespace Ant::Math
{
    template <SupportedReal T>
    class TTransform
    {
    public:
        using RealType = T;
        using ValueType = T;
        using VectorType = TVector3<T>;
        using QuatType = TQuat<T>;
        using MatrixType = TMatrix4x4<T>;

        constexpr TTransform() noexcept = default;

        constexpr TTransform(const TVector3<T>& position, const TQuat<T>& rotation, const TVector3<T>& scale) noexcept
            : m_Position(position)
            , m_Rotation(rotation)
            , m_Scale(scale)
        {
        }

        static constexpr TTransform Identity() noexcept
        {
            return TTransform(TVector3<T>::Zero(), TQuat<T>::Identity(), TVector3<T>(T{ 1 }, T{ 1 }, T{ 1 }));
        }

        constexpr const TVector3<T>& GetPosition() const noexcept { return m_Position; }
        constexpr const TQuat<T>& GetRotation() const noexcept { return m_Rotation; }
        constexpr const TVector3<T>& GetScale() const noexcept { return m_Scale; }
        constexpr const TVector3<T>& GetLocation() const noexcept { return GetPosition(); }
        constexpr const TVector3<T>& GetTranslation() const noexcept { return GetPosition(); }
        constexpr const TVector3<T>& GetScale3D() const noexcept { return GetScale(); }

        constexpr void SetPosition(const TVector3<T>& position) noexcept
        {
            if (m_bHasMatrixOverride)
            {
                m_MatrixOverride.Set(3, 0, position.X());
                m_MatrixOverride.Set(3, 1, position.Y());
                m_MatrixOverride.Set(3, 2, position.Z());
            }

            m_Position = position;
        }

        constexpr void SetLocation(const TVector3<T>& location) noexcept
        {
            SetPosition(location);
        }

        constexpr void SetTranslation(const TVector3<T>& translation) noexcept
        {
            SetPosition(translation);
        }

        constexpr void SetRotation(const TQuat<T>& rotation) noexcept
        {
            ClearMatrixOverride();
            m_Rotation = rotation;
        }

        constexpr void SetScale(const TVector3<T>& scale) noexcept
        {
            ClearMatrixOverride();
            m_Scale = scale;
        }

        constexpr void SetScale3D(const TVector3<T>& scale) noexcept
        {
            SetScale(scale);
        }

        TVector3<T> TransformPoint(const TVector3<T>& point) const noexcept
        {
            if (m_bHasMatrixOverride)
            {
                return m_MatrixOverride.TransformPoint(point);
            }

            return TransformVector(point) + m_Position;
        }

        TVector3<T> TransformPosition(const TVector3<T>& position) const noexcept
        {
            return TransformPoint(position);
        }

        TVector3<T> TransformVector(const TVector3<T>& vector) const noexcept
        {
            if (m_bHasMatrixOverride)
            {
                return m_MatrixOverride.TransformVector(vector);
            }

            return m_Rotation.RotateVector(ScaleVector(vector, m_Scale));
        }

        TVector3<T> InverseTransformPoint(const TVector3<T>& point) const noexcept
        {
            if (m_bHasMatrixOverride)
            {
                return Inversed().TransformPoint(point);
            }

            return InverseTransformVector(point - m_Position);
        }

        TVector3<T> InverseTransformPosition(const TVector3<T>& position) const noexcept
        {
            return InverseTransformPoint(position);
        }

        TVector3<T> InverseTransformVector(const TVector3<T>& vector) const noexcept
        {
            if (m_bHasMatrixOverride)
            {
                return Inversed().TransformVector(vector);
            }

            const TVector3<T> unrotated = m_Rotation.Inversed().RotateVector(vector);
            return ScaleVector(unrotated, SafeReciprocal(m_Scale));
        }

        TMatrix4x4<T> ToMatrix() const noexcept
        {
            if (m_bHasMatrixOverride)
            {
                return m_MatrixOverride;
            }

            // Row vectors, S * R * T. Scale the three rows of R directly.
            // The fourth row holds the translation, even with a collapsed axis.
            auto basis = RotationMatrix(m_Rotation);
            if (m_Position.ContainsNaN() || m_Scale.ContainsNaN())
            {
                // Preserve the diagnostic behaviour for non-finite authored values.
                return TMatrix4x4<T>::Scale(m_Scale) * basis * TMatrix4x4<T>::Translation(m_Position);
            }
            // Adding zero folds signed zero as in the original dense matrix product.
            for (int column = 0; column < 3; ++column)
            {
                basis.Set(0, column, basis.At(0, column) * m_Scale.X() + T{});
                basis.Set(1, column, basis.At(1, column) * m_Scale.Y() + T{});
                basis.Set(2, column, basis.At(2, column) * m_Scale.Z() + T{});
            }
            basis.Set(3, 0, m_Position.X() + T{});
            basis.Set(3, 1, m_Position.Y() + T{});
            basis.Set(3, 2, m_Position.Z() + T{});
            return basis;
        }

        // Reflected property equality is exact matrix equality, including cached
        // affine matrices with shear. A different translation disproves equality
        // without normalizing two quaternions on every gizmo sample.
        [[nodiscard]] bool HasSameMatrix(const TTransform& other) const noexcept
        {
            if (m_Position.X() != other.m_Position.X() || m_Position.Y() != other.m_Position.Y() ||
                m_Position.Z() != other.m_Position.Z())
            {
                return false;
            }
            // The common check is a copied authored transform against its
            // live component. Equal, valid TRS inputs imply equal row products.
            // Keep matrix equality for shear, sign-equivalent rotations,
            // collapsed axes, and all non-finite inputs.
            if (!m_bHasMatrixOverride && !other.m_bHasMatrixOverride &&
                m_Scale.X() == other.m_Scale.X() && m_Scale.Y() == other.m_Scale.Y() &&
                m_Scale.Z() == other.m_Scale.Z() && m_Rotation.X() == other.m_Rotation.X() &&
                m_Rotation.Y() == other.m_Rotation.Y() && m_Rotation.Z() == other.m_Rotation.Z() &&
                m_Rotation.W() == other.m_Rotation.W() && IsValid())
                return true;
            const auto a = ToMatrix();
            const auto b = other.ToMatrix();
            for (int i = 0; i < 4; ++i)
                for (int j = 0; j < 4; ++j)
                    if (a.At(i, j) != b.At(i, j)) return false;
            return true;
        }

        TMatrix4x4<T> ToMatrixWithScale() const noexcept
        {
            return ToMatrix();
        }

        TMatrix4x4<T> ToInverseMatrixWithScale() const noexcept
        {
            return ToMatrixWithScale().Inverse();
        }

        static TTransform FromMatrix(const TMatrix4x4<T>& matrix) noexcept
        {
            const TVector3<T> position(matrix.At(3, 0), matrix.At(3, 1), matrix.At(3, 2));
            TMatrix4x4<T> basis = matrix;
            TVector3<T> scale = basis.ExtractScaling(T{});
            TQuat<T> rotation;
            if (scale.X() == T{} || scale.Y() == T{} || scale.Z() == T{})
            {
                rotation = RotationFromCollapsedAxes(basis, scale);
            }
            else
            {
                // A reflection has many equivalent TRS representations. Keep its sign on X
                // so the quaternion describes a proper rotation when an editor changes the TRS.
                if (basis.RotDeterminant() < T{})
                {
                    scale = TVector3<T>(-scale.X(), scale.Y(), scale.Z());
                    basis.SetAxis(MatrixAxis::X, -basis.GetScaledAxis(MatrixAxis::X));
                }
                rotation = QuaternionFromRotationMatrix(basis);
            }

            TTransform result(position, rotation, scale);
            result.m_MatrixOverride = matrix;
            result.m_bHasMatrixOverride = true;
            return result;
        }

        TTransform Inversed() const noexcept
        {
            return FromMatrix(InverseAffineMatrix(ToMatrix()));
        }

        TTransform Inverse() const noexcept
        {
            return Inversed();
        }

        TTransform GetRelativeTransform(const TTransform& other) const noexcept
        {
            return FromMatrix(ToMatrixWithScale() * other.ToInverseMatrixWithScale());
        }

        TTransform GetRelativeTransformReverse(const TTransform& other) const noexcept
        {
            return FromMatrix(ToInverseMatrixWithScale() * other.ToMatrixWithScale());
        }

        void SetToRelativeTransform(const TTransform& parentTransform) noexcept
        {
            *this = GetRelativeTransform(parentTransform);
        }

        TTransform operator*(const TTransform& child) const noexcept
        {
            return FromMatrix(child.ToMatrix() * ToMatrix());
        }

        bool ContainsNaN() const noexcept
        {
            return m_Position.ContainsNaN()
                || m_Rotation.ContainsNaN()
                || m_Scale.ContainsNaN()
                || (m_bHasMatrixOverride && m_MatrixOverride.ContainsNaN());
        }

        bool IsRotationNormalized(T tolerance = RealTraits<T>::KindaSmallNumber) const noexcept
        {
            return Ant::Math::RealNearlyEqual(m_Rotation.LengthSquared(), T{ 1 }, tolerance);
        }

        bool IsValid() const noexcept
        {
            return !ContainsNaN() && IsRotationNormalized();
        }

        void NormalizeRotation() noexcept
        {
            ClearMatrixOverride();
            m_Rotation = m_Rotation.Normalized();
        }

        static TTransform Blend(const TTransform& transformA, const TTransform& transformB, T alpha) noexcept
        {
            if (alpha <= T{})
            {
                return transformA;
            }

            if (alpha >= T{ 1 })
            {
                return transformB;
            }

            return TTransform(
                LerpVector(transformA.m_Position, transformB.m_Position, alpha),
                TQuat<T>::Slerp(transformA.m_Rotation, transformB.m_Rotation, alpha),
                LerpVector(transformA.m_Scale, transformB.m_Scale, alpha));
        }

        void BlendWith(const TTransform& other, T alpha) noexcept
        {
            *this = Blend(*this, other, alpha);
        }

        void Accumulate(const TTransform& sourceAtom) noexcept
        {
            ClearMatrixOverride();
            m_Position = m_Position + sourceAtom.m_Position;
            m_Rotation = (m_Rotation * sourceAtom.m_Rotation).Normalized();
            m_Scale = ScaleVector(m_Scale, sourceAtom.m_Scale);
        }

        void Accumulate(const TTransform& sourceAtom, T weight) noexcept
        {
            ClearMatrixOverride();
            m_Position = m_Position + (sourceAtom.m_Position * weight);
            m_Rotation = (m_Rotation * TQuat<T>::Slerp(TQuat<T>::Identity(), sourceAtom.m_Rotation, weight)).Normalized();
            m_Scale = ScaleVector(m_Scale, LerpVector(TVector3<T>(T{ 1 }, T{ 1 }, T{ 1 }), sourceAtom.m_Scale, weight));
        }

        void AccumulateWithShortestRotation(const TTransform& deltaAtom, T weight) noexcept
        {
            TTransform adjustedDelta = deltaAtom;
            if (m_Rotation.Dot(deltaAtom.m_Rotation) < T{})
            {
                adjustedDelta.m_Rotation = TQuat<T>(
                    -deltaAtom.m_Rotation.X(),
                    -deltaAtom.m_Rotation.Y(),
                    -deltaAtom.m_Rotation.Z(),
                    -deltaAtom.m_Rotation.W());
            }

            Accumulate(adjustedDelta, weight);
        }

        void AccumulateWithAdditiveScale(const TTransform& atom, T weight) noexcept
        {
            ClearMatrixOverride();
            m_Position = m_Position + (atom.m_Position * weight);
            m_Rotation = (m_Rotation * TQuat<T>::Slerp(TQuat<T>::Identity(), atom.m_Rotation, weight)).Normalized();
            m_Scale = ScaleVector(
                m_Scale,
                TVector3<T>(
                    T{ 1 } + (atom.m_Scale.X() * weight),
                    T{ 1 } + (atom.m_Scale.Y() * weight),
                    T{ 1 } + (atom.m_Scale.Z() * weight)));
        }

        void BlendFromIdentityAndAccumulate(const TTransform& sourceAtom, T blendWeight) noexcept
        {
            Accumulate(Blend(Identity(), sourceAtom, blendWeight));
        }

        static void BlendFromIdentityAndAccumulate(TTransform& finalAtom, const TTransform& sourceAtom, T blendWeight) noexcept
        {
            finalAtom.BlendFromIdentityAndAccumulate(sourceAtom, blendWeight);
        }

        static constexpr bool AnyHasNegativeScale(const TVector3<T>& scaleA, const TVector3<T>& scaleB) noexcept
        {
            return (scaleA.X() < T{}) || (scaleA.Y() < T{}) || (scaleA.Z() < T{})
                || (scaleB.X() < T{}) || (scaleB.Y() < T{}) || (scaleB.Z() < T{});
        }

        static void MultiplyUsingMatrixWithScale(TTransform* outTransform, const TTransform* transformA, const TTransform* transformB) noexcept
        {
            if ((outTransform == nullptr) || (transformA == nullptr) || (transformB == nullptr))
            {
                return;
            }

            *outTransform = (*transformA) * (*transformB);
        }

        static void GetRelativeTransformUsingMatrixWithScale(TTransform* outTransform, const TTransform* base, const TTransform* relativeTo) noexcept
        {
            if ((outTransform == nullptr) || (base == nullptr) || (relativeTo == nullptr))
            {
                return;
            }

            *outTransform = base->GetRelativeTransform(*relativeTo);
        }

        bool IsNearlyEqual(const TTransform& other, T tolerance = RealTraits<T>::KindaSmallNumber) const noexcept
        {
            if (m_bHasMatrixOverride || other.m_bHasMatrixOverride)
            {
                return MatrixNearlyEqual(ToMatrix(), other.ToMatrix(), tolerance);
            }

            return m_Position.IsNearlyEqual(other.m_Position, tolerance)
                && m_Rotation.IsNearlyEqual(other.m_Rotation, tolerance)
                && m_Scale.IsNearlyEqual(other.m_Scale, tolerance);
        }

        bool Equals(const TTransform& other, T tolerance = RealTraits<T>::KindaSmallNumber) const noexcept
        {
            return IsNearlyEqual(other, tolerance);
        }

        template <SupportedReal U>
        TTransform<U> Cast() const noexcept
        {
            if (m_bHasMatrixOverride)
            {
                return TTransform<U>::FromMatrix(m_MatrixOverride.template Cast<U>());
            }

            return TTransform<U>(
                m_Position.template Cast<U>(),
                m_Rotation.template Cast<U>(),
                m_Scale.template Cast<U>());
        }

    private:
        static constexpr TVector3<T> ScaleVector(const TVector3<T>& value, const TVector3<T>& scale) noexcept
        {
            return TVector3<T>(value.X() * scale.X(), value.Y() * scale.Y(), value.Z() * scale.Z());
        }

        static constexpr TVector3<T> LerpVector(const TVector3<T>& a, const TVector3<T>& b, T alpha) noexcept
        {
            return TVector3<T>(
                Ant::Math::Lerp(a.X(), b.X(), alpha),
                Ant::Math::Lerp(a.Y(), b.Y(), alpha),
                Ant::Math::Lerp(a.Z(), b.Z(), alpha));
        }

        constexpr void ClearMatrixOverride() noexcept
        {
            m_bHasMatrixOverride = false;
            m_MatrixOverride = TMatrix4x4<T>::Identity();
        }

        static constexpr T SafeReciprocal(T value) noexcept
        {
            return RealNearlyZero(value) ? T{} : (T{ 1 } / value);
        }

        static constexpr TVector3<T> SafeReciprocal(const TVector3<T>& value) noexcept
        {
            return TVector3<T>(SafeReciprocal(value.X()), SafeReciprocal(value.Y()), SafeReciprocal(value.Z()));
        }

        static TMatrix4x4<T> RotationMatrix(const TQuat<T>& rotation) noexcept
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

        static bool MatrixNearlyEqual(const TMatrix4x4<T>& a, const TMatrix4x4<T>& b, T tolerance) noexcept
        {
            for (int row = 0; row < 4; ++row)
            {
                for (int column = 0; column < 4; ++column)
                {
                    if (!Ant::Math::RealNearlyEqual(a.At(row, column), b.At(row, column), tolerance))
                    {
                        return false;
                    }
                }
            }

            return true;
        }

        static TMatrix4x4<T> InverseAffineMatrix(const TMatrix4x4<T>& matrix) noexcept
        {
            const T a00 = matrix.At(0, 0);
            const T a01 = matrix.At(0, 1);
            const T a02 = matrix.At(0, 2);
            const T a10 = matrix.At(1, 0);
            const T a11 = matrix.At(1, 1);
            const T a12 = matrix.At(1, 2);
            const T a20 = matrix.At(2, 0);
            const T a21 = matrix.At(2, 1);
            const T a22 = matrix.At(2, 2);

            const T determinant =
                (a00 * ((a11 * a22) - (a12 * a21)))
                - (a01 * ((a10 * a22) - (a12 * a20)))
                + (a02 * ((a10 * a21) - (a11 * a20)));
            if (RealNearlyZero(determinant, RealTraits<T>::SmallNumber))
            {
                return TMatrix4x4<T>::Identity();
            }

            const T invDeterminant = T{ 1 } / determinant;
            const T b00 = ((a11 * a22) - (a12 * a21)) * invDeterminant;
            const T b01 = ((a02 * a21) - (a01 * a22)) * invDeterminant;
            const T b02 = ((a01 * a12) - (a02 * a11)) * invDeterminant;
            const T b10 = ((a12 * a20) - (a10 * a22)) * invDeterminant;
            const T b11 = ((a00 * a22) - (a02 * a20)) * invDeterminant;
            const T b12 = ((a02 * a10) - (a00 * a12)) * invDeterminant;
            const T b20 = ((a10 * a21) - (a11 * a20)) * invDeterminant;
            const T b21 = ((a01 * a20) - (a00 * a21)) * invDeterminant;
            const T b22 = ((a00 * a11) - (a01 * a10)) * invDeterminant;

            const TVector3<T> translation(matrix.At(3, 0), matrix.At(3, 1), matrix.At(3, 2));
            const TVector3<T> inverseTranslation(
                ((-translation.X()) * b00) + ((-translation.Y()) * b10) + ((-translation.Z()) * b20),
                ((-translation.X()) * b01) + ((-translation.Y()) * b11) + ((-translation.Z()) * b21),
                ((-translation.X()) * b02) + ((-translation.Y()) * b12) + ((-translation.Z()) * b22));

            return TMatrix4x4<T>(
                b00, b01, b02, T{},
                b10, b11, b12, T{},
                b20, b21, b22, T{},
                inverseTranslation.X(), inverseTranslation.Y(), inverseTranslation.Z(), T{ 1 });
        }

        static TQuat<T> RotationFromCollapsedAxes(TMatrix4x4<T>& basis, const TVector3<T>& scale) noexcept
        {
            const TVector3<T> x = basis.GetScaledAxis(MatrixAxis::X);
            const TVector3<T> y = basis.GetScaledAxis(MatrixAxis::Y);
            const TVector3<T> z = basis.GetScaledAxis(MatrixAxis::Z);
            if (scale.X() != T{} && scale.Y() != T{})
            {
                basis.SetAxis(MatrixAxis::Z, x.Cross(y).Normalized());
            }
            else if (scale.Y() != T{} && scale.Z() != T{})
            {
                basis.SetAxis(MatrixAxis::X, y.Cross(z).Normalized());
            }
            else if (scale.Z() != T{} && scale.X() != T{})
            {
                basis.SetAxis(MatrixAxis::Y, z.Cross(x).Normalized());
            }
            else if (scale.X() != T{})
            {
                return TQuat<T>::FindBetweenNormals(TVector3<T>::UnitX(), x);
            }
            else if (scale.Y() != T{})
            {
                return TQuat<T>::FindBetweenNormals(TVector3<T>::UnitY(), y);
            }
            else if (scale.Z() != T{})
            {
                return TQuat<T>::FindBetweenNormals(TVector3<T>::UnitZ(), z);
            }
            else
            {
                return TQuat<T>::Identity();
            }
            return QuaternionFromRotationMatrix(basis);
        }

        static TQuat<T> QuaternionFromRotationMatrix(const TMatrix4x4<T>& matrix) noexcept
        {
            const T m00 = matrix.At(0, 0);
            const T m01 = matrix.At(0, 1);
            const T m02 = matrix.At(0, 2);
            const T m10 = matrix.At(1, 0);
            const T m11 = matrix.At(1, 1);
            const T m12 = matrix.At(1, 2);
            const T m20 = matrix.At(2, 0);
            const T m21 = matrix.At(2, 1);
            const T m22 = matrix.At(2, 2);
            const T trace = m00 + m11 + m22;

            if (trace > T{})
            {
                const T s = static_cast<T>(std::sqrt(trace + T{ 1 })) * T{ 2 };
                return TQuat<T>((m12 - m21) / s, (m20 - m02) / s, (m01 - m10) / s, T{ 0.25 } * s).Normalized();
            }

            if ((m00 > m11) && (m00 > m22))
            {
                const T s = static_cast<T>(std::sqrt(T{ 1 } + m00 - m11 - m22)) * T{ 2 };
                return TQuat<T>(T{ 0.25 } * s, (m01 + m10) / s, (m20 + m02) / s, (m12 - m21) / s).Normalized();
            }

            if (m11 > m22)
            {
                const T s = static_cast<T>(std::sqrt(T{ 1 } + m11 - m00 - m22)) * T{ 2 };
                return TQuat<T>((m01 + m10) / s, T{ 0.25 } * s, (m12 + m21) / s, (m20 - m02) / s).Normalized();
            }

            const T s = static_cast<T>(std::sqrt(T{ 1 } + m22 - m00 - m11)) * T{ 2 };
            return TQuat<T>((m20 + m02) / s, (m12 + m21) / s, T{ 0.25 } * s, (m01 - m10) / s).Normalized();
        }

        TVector3<T> m_Position = TVector3<T>::Zero();
        TQuat<T> m_Rotation = TQuat<T>::Identity();
        TVector3<T> m_Scale = TVector3<T>(T{ 1 }, T{ 1 }, T{ 1 });
        TMatrix4x4<T> m_MatrixOverride = TMatrix4x4<T>::Identity();
        bool m_bHasMatrixOverride = false;
    };

    using Transform = TTransform<WorldReal>;
    using Transform3f = TTransform<RenderReal>;
    using Transform3d = TTransform<double>;
}
