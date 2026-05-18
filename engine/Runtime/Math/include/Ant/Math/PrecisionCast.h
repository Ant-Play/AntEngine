#pragma once

#include <Ant/Math/MathFwd.h>

namespace Ant::Math
{
    constexpr Vector2d ToVector2d(const Vector2f& value) noexcept
    {
        return Vector2d::FromVector2(value);
    }

    constexpr Vector3d ToVector3d(const Vector3f& value) noexcept
    {
        return Vector3d::FromVector3(value);
    }

    constexpr Vector4d ToVector4d(const Vector4f& value) noexcept
    {
        return Vector4d::FromVector4(value);
    }

    constexpr Vector2f ToVector2f(const Vector2d& value) noexcept
    {
        return value.ToVector2();
    }

    constexpr Vector3f ToVector3f(const Vector3d& value) noexcept
    {
        return value.ToVector3();
    }

    constexpr Vector4f ToVector4f(const Vector4d& value) noexcept
    {
        return value.ToVector4();
    }

    constexpr Matrix4x4d ToMatrix4x4d(const Matrix4x4f& value) noexcept
    {
        return Matrix4x4d(
            value.At(0, 0), value.At(0, 1), value.At(0, 2), value.At(0, 3),
            value.At(1, 0), value.At(1, 1), value.At(1, 2), value.At(1, 3),
            value.At(2, 0), value.At(2, 1), value.At(2, 2), value.At(2, 3),
            value.At(3, 0), value.At(3, 1), value.At(3, 2), value.At(3, 3));
    }

    constexpr Matrix4x4f ToMatrix4x4f(const Matrix4x4d& value) noexcept
    {
        return value.ToMatrix4x4();
    }
}
