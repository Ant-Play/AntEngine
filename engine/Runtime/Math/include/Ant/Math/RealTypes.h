#pragma once

#include <Ant/Math/MathCommon.h>

#include <concepts>
#include <type_traits>

namespace Ant::Math
{
    using Real32 = float;
    using Real64 = double;
    using RenderReal = Real32;
    using WorldReal = Real64;

    inline constexpr double DoublePi = 3.141592653589793238462643383279502884;
    inline constexpr double DoubleSmallNumber = 1.0e-12;
    inline constexpr double DoubleKindaSmallNumber = 1.0e-8;

    template <typename T>
    struct IsSupportedReal : std::false_type
    {
    };

    template <>
    struct IsSupportedReal<float> : std::true_type
    {
    };

    template <>
    struct IsSupportedReal<double> : std::true_type
    {
    };

    template <typename T>
    inline constexpr bool IsSupportedRealV = IsSupportedReal<T>::value;

    template <typename T>
    concept SupportedReal = IsSupportedRealV<T>;

    template <SupportedReal T>
    struct RealTraits;

    template <>
    struct RealTraits<float>
    {
        using ValueType = float;

        static constexpr float SmallNumber = Ant::Math::SmallNumber;
        static constexpr float KindaSmallNumber = Ant::Math::KindaSmallNumber;
        static constexpr float Pi = Ant::Math::Pi;
    };

    template <>
    struct RealTraits<double>
    {
        using ValueType = double;

        static constexpr double SmallNumber = Ant::Math::DoubleSmallNumber;
        static constexpr double KindaSmallNumber = Ant::Math::DoubleKindaSmallNumber;
        static constexpr double Pi = Ant::Math::DoublePi;
    };

    template <SupportedReal T>
    constexpr bool RealNearlyEqual(
        T a,
        T b,
        T tolerance = RealTraits<T>::KindaSmallNumber) noexcept
    {
        return Ant::Math::Abs(a - b) <= tolerance;
    }

    template <SupportedReal T>
    constexpr bool RealNearlyZero(
        T value,
        T tolerance = RealTraits<T>::KindaSmallNumber) noexcept
    {
        return Ant::Math::Abs(value) <= tolerance;
    }

    constexpr bool IsNearlyEqual(double a, double b, double tolerance = DoubleKindaSmallNumber) noexcept
    {
        return Ant::Math::Abs(a - b) <= tolerance;
    }

    constexpr bool IsNearlyZero(double value, double tolerance = DoubleKindaSmallNumber) noexcept
    {
        return Ant::Math::Abs(value) <= tolerance;
    }

    template <SupportedReal T>
    constexpr T ToRadians(T degrees) noexcept
    {
        return degrees * (RealTraits<T>::Pi / T{ 180 });
    }

    template <SupportedReal T>
    constexpr T ToDegrees(T radians) noexcept
    {
        return radians * (T{ 180 } / RealTraits<T>::Pi);
    }
}
