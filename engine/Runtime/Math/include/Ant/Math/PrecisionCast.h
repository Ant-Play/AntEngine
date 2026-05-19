#pragma once

#include <Ant/Math/MathFwd.h>

#include <cmath>
#include <limits>

namespace Ant::Math
{
    inline bool TryRealToFloat(double value, float& outValue) noexcept
    {
        constexpr double MaxFloat = static_cast<double>(std::numeric_limits<float>::max());
        if (!std::isfinite(value) || Ant::Math::Abs(value) > MaxFloat)
        {
            return false;
        }

        outValue = static_cast<float>(value);
        return true;
    }

    inline float RealToFloatChecked(double value) noexcept
    {
        float result = 0.0f;
        return TryRealToFloat(value, result) ? result : 0.0f;
    }

    inline float RealToFloatClamped(double value) noexcept
    {
        constexpr float MaxFloat = std::numeric_limits<float>::max();
        if (value != value)
        {
            return 0.0f;
        }

        if (value > static_cast<double>(MaxFloat))
        {
            return MaxFloat;
        }

        if (value < -static_cast<double>(MaxFloat))
        {
            return -MaxFloat;
        }

        return static_cast<float>(value);
    }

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

    template <SupportedReal To, SupportedReal From>
    constexpr TMatrix3x3<To> CastMatrix3x3(const TMatrix3x3<From>& value) noexcept
    {
        return value.template Cast<To>();
    }

    template <SupportedReal To, SupportedReal From>
    constexpr TQuat<To> CastQuat(const TQuat<From>& value) noexcept
    {
        return value.template Cast<To>();
    }

    template <SupportedReal To, SupportedReal From>
    constexpr TRotator<To> CastRotator(const TRotator<From>& value) noexcept
    {
        return value.template Cast<To>();
    }

    template <SupportedReal To, SupportedReal From>
    constexpr TTransform<To> CastTransform(const TTransform<From>& value) noexcept
    {
        return TTransform<To>(
            value.GetPosition().template Cast<To>(),
            value.GetRotation().template Cast<To>(),
            value.GetScale().template Cast<To>());
    }

    template <SupportedReal To, SupportedReal From>
    constexpr TRay<To> CastRay(const TRay<From>& value) noexcept
    {
        return value.template Cast<To>();
    }

    template <SupportedReal To, SupportedReal From>
    constexpr TPlane<To> CastPlane(const TPlane<From>& value) noexcept
    {
        return value.template Cast<To>();
    }

    template <SupportedReal To, SupportedReal From>
    constexpr TSphere<To> CastSphere(const TSphere<From>& value) noexcept
    {
        return value.template Cast<To>();
    }

    template <SupportedReal To, SupportedReal From>
    constexpr TBox<To> CastBox(const TBox<From>& value) noexcept
    {
        return value.template Cast<To>();
    }

    template <SupportedReal To, SupportedReal From>
    constexpr TBox2<To> CastBox2(const TBox2<From>& value) noexcept
    {
        if (value.IsEmpty())
        {
            return TBox2<To>::Empty();
        }

        return TBox2<To>(
            value.Min().template Cast<To>(),
            value.Max().template Cast<To>());
    }

    template <SupportedReal To, SupportedReal ToExtent, SupportedReal From, SupportedReal FromExtent>
    constexpr TBoxSphereBounds<To, ToExtent> CastBoxSphereBounds(const TBoxSphereBounds<From, FromExtent>& value) noexcept
    {
        return TBoxSphereBounds<To, ToExtent>(
            value.Origin().template Cast<To>(),
            value.BoxExtent().template Cast<ToExtent>(),
            static_cast<ToExtent>(value.SphereRadius()));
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

    constexpr Matrix3x3d ToMatrix3x3d(const Matrix3x3f& value) noexcept
    {
        return CastMatrix3x3<double>(value);
    }

    constexpr Matrix3x3f ToMatrix3x3f(const Matrix3x3d& value) noexcept
    {
        return CastMatrix3x3<float>(value);
    }

    constexpr Quaterniond ToQuaterniond(const Quaternionf& value) noexcept
    {
        return CastQuat<double>(value);
    }

    constexpr Quaternionf ToQuaternionf(const Quaterniond& value) noexcept
    {
        return CastQuat<float>(value);
    }

    constexpr Rotatord ToRotatord(const Rotatorf& value) noexcept
    {
        return CastRotator<double>(value);
    }

    constexpr Rotatorf ToRotatorf(const Rotatord& value) noexcept
    {
        return CastRotator<float>(value);
    }

    constexpr Transform3d ToTransform3d(const Transform3f& value) noexcept
    {
        return CastTransform<double>(value);
    }

    constexpr Transform3f ToTransform3f(const Transform3d& value) noexcept
    {
        return CastTransform<float>(value);
    }

    constexpr Rayd ToRayd(const Rayf& value) noexcept
    {
        return CastRay<double>(value);
    }

    constexpr Rayf ToRayf(const Rayd& value) noexcept
    {
        return CastRay<float>(value);
    }

    constexpr Planed ToPlaned(const Planef& value) noexcept
    {
        return CastPlane<double>(value);
    }

    constexpr Planef ToPlanef(const Planed& value) noexcept
    {
        return CastPlane<float>(value);
    }

    constexpr Sphered ToSphered(const Spheref& value) noexcept
    {
        return CastSphere<double>(value);
    }

    constexpr Spheref ToSpheref(const Sphered& value) noexcept
    {
        return CastSphere<float>(value);
    }

    constexpr Boxd ToBoxd(const Boxf& value) noexcept
    {
        return CastBox<double>(value);
    }

    constexpr Boxf ToBoxf(const Boxd& value) noexcept
    {
        return CastBox<float>(value);
    }

    constexpr Box2Dd ToBox2Dd(const Box2Df& value) noexcept
    {
        return CastBox2<double>(value);
    }

    constexpr Box2Df ToBox2Df(const Box2Dd& value) noexcept
    {
        return CastBox2<float>(value);
    }

    constexpr BoxSphereBounds3d ToBoxSphereBounds3d(const BoxSphereBounds3f& value) noexcept
    {
        return CastBoxSphereBounds<double, double>(value);
    }

    constexpr BoxSphereBounds3d ToBoxSphereBounds3d(const CompactBoxSphereBounds3d& value) noexcept
    {
        return CastBoxSphereBounds<double, double>(value);
    }

    constexpr BoxSphereBounds3f ToBoxSphereBounds3f(const BoxSphereBounds3d& value) noexcept
    {
        return CastBoxSphereBounds<float, float>(value);
    }
}
