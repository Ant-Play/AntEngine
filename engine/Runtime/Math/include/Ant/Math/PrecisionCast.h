#pragma once

#include <Ant/Math/MathFwd.h>

namespace Ant::Math
{
    template <SupportedReal To, SupportedReal From>
    constexpr TVector2<To> CastVector2(const TVector2<From>& value) noexcept
    {
        return value.template Cast<To>();
    }

    template <SupportedReal To, SupportedReal From>
    constexpr TVector3<To> CastVector3(const TVector3<From>& value) noexcept
    {
        return value.template Cast<To>();
    }

    template <SupportedReal To, SupportedReal From>
    constexpr TVector4<To> CastVector4(const TVector4<From>& value) noexcept
    {
        return value.template Cast<To>();
    }

    template <SupportedReal To, SupportedReal From>
    constexpr TMatrix4x4<To> CastMatrix4x4(const TMatrix4x4<From>& value) noexcept
    {
        return value.template Cast<To>();
    }

    constexpr Vector2d ToVector2d(const Vector2f& value) noexcept
    {
        return CastVector2<double>(value);
    }

    constexpr Vector3d ToVector3d(const Vector3f& value) noexcept
    {
        return CastVector3<double>(value);
    }

    constexpr Vector4d ToVector4d(const Vector4f& value) noexcept
    {
        return CastVector4<double>(value);
    }

    constexpr Vector2f ToVector2f(const Vector2d& value) noexcept
    {
        return CastVector2<float>(value);
    }

    constexpr Vector3f ToVector3f(const Vector3d& value) noexcept
    {
        return CastVector3<float>(value);
    }

    constexpr Vector4f ToVector4f(const Vector4d& value) noexcept
    {
        return CastVector4<float>(value);
    }

    constexpr Matrix4x4d ToMatrix4x4d(const Matrix4x4f& value) noexcept
    {
        return CastMatrix4x4<double>(value);
    }

    constexpr Matrix4x4f ToMatrix4x4f(const Matrix4x4d& value) noexcept
    {
        return CastMatrix4x4<float>(value);
    }
}
