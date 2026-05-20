#pragma once

#include <Ant/Math/Matrix.h>
#include <Ant/Math/Quaternion.h>
#include <Ant/Math/VectorRegister.h>

namespace Ant::Math::Vectorized
{
    inline Matrix4x4 MakeMatrixFromRows(
        VectorRegister4f row0,
        VectorRegister4f row1,
        VectorRegister4f row2,
        VectorRegister4f row3) noexcept
    {
        return Matrix4x4(
            row0.Lane(0), row0.Lane(1), row0.Lane(2), row0.Lane(3),
            row1.Lane(0), row1.Lane(1), row1.Lane(2), row1.Lane(3),
            row2.Lane(0), row2.Lane(1), row2.Lane(2), row2.Lane(3),
            row3.Lane(0), row3.Lane(1), row3.Lane(2), row3.Lane(3));
    }

    inline void LoadMatrixRows(
        const Matrix4x4& matrix,
        VectorRegister4f& row0,
        VectorRegister4f& row1,
        VectorRegister4f& row2,
        VectorRegister4f& row3) noexcept
    {
        row0 = VectorRegister4f::Make(
            static_cast<float>(matrix.At(0, 0)),
            static_cast<float>(matrix.At(0, 1)),
            static_cast<float>(matrix.At(0, 2)),
            static_cast<float>(matrix.At(0, 3)));
        row1 = VectorRegister4f::Make(
            static_cast<float>(matrix.At(1, 0)),
            static_cast<float>(matrix.At(1, 1)),
            static_cast<float>(matrix.At(1, 2)),
            static_cast<float>(matrix.At(1, 3)));
        row2 = VectorRegister4f::Make(
            static_cast<float>(matrix.At(2, 0)),
            static_cast<float>(matrix.At(2, 1)),
            static_cast<float>(matrix.At(2, 2)),
            static_cast<float>(matrix.At(2, 3)));
        row3 = VectorRegister4f::Make(
            static_cast<float>(matrix.At(3, 0)),
            static_cast<float>(matrix.At(3, 1)),
            static_cast<float>(matrix.At(3, 2)),
            static_cast<float>(matrix.At(3, 3)));
    }

    inline Quaternion NormalizeQuaternion(VectorRegister4f quat) noexcept
    {
        return Quaternion(
            static_cast<WorldReal>(quat.Lane(0)),
            static_cast<WorldReal>(quat.Lane(1)),
            static_cast<WorldReal>(quat.Lane(2)),
            static_cast<WorldReal>(quat.Lane(3))).Normalized();
    }

    inline VectorRegister4f MultiplyQuaternion(VectorRegister4f a, VectorRegister4f b) noexcept
    {
        const Quaternion lhs(
            static_cast<WorldReal>(a.Lane(0)),
            static_cast<WorldReal>(a.Lane(1)),
            static_cast<WorldReal>(a.Lane(2)),
            static_cast<WorldReal>(a.Lane(3)));
        const Quaternion rhs(
            static_cast<WorldReal>(b.Lane(0)),
            static_cast<WorldReal>(b.Lane(1)),
            static_cast<WorldReal>(b.Lane(2)),
            static_cast<WorldReal>(b.Lane(3)));
        const Quaternion product = lhs * rhs;

        return VectorRegister4f::Make(
            static_cast<float>(product.X()),
            static_cast<float>(product.Y()),
            static_cast<float>(product.Z()),
            static_cast<float>(product.W()));
    }
}
