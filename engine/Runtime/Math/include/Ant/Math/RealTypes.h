#pragma once

#include <Ant/Math/DoubleMath.h>
#include <Ant/Math/MathCommon.h>

#include <type_traits>

namespace Ant::Math
{
    using Real32 = float;
    using Real64 = double;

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
        static constexpr double Pi = 3.141592653589793238462643383279502884;
    };

    template <typename T>
    constexpr bool RealNearlyEqual(
        T a,
        T b,
        T tolerance = RealTraits<T>::KindaSmallNumber) noexcept
    {
        static_assert(IsSupportedRealV<T>, "RealNearlyEqual supports float and double only.");
        return Ant::Math::Abs(a - b) <= tolerance;
    }

    template <typename T>
    constexpr bool RealNearlyZero(
        T value,
        T tolerance = RealTraits<T>::KindaSmallNumber) noexcept
    {
        static_assert(IsSupportedRealV<T>, "RealNearlyZero supports float and double only.");
        return Ant::Math::Abs(value) <= tolerance;
    }
}
