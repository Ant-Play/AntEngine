#pragma once

#include <limits>
#include <type_traits>

namespace Ant::Math
{
    inline constexpr float Pi = 3.14159265358979323846f;
    inline constexpr float TwoPi = Pi * 2.0f;
    inline constexpr float HalfPi = Pi * 0.5f;
    inline constexpr float DegreesToRadians = Pi / 180.0f;
    inline constexpr float RadiansToDegrees = 180.0f / Pi;
    inline constexpr float SmallNumber = 1.0e-8f;
    inline constexpr float KindaSmallNumber = 1.0e-4f;

    constexpr float ToRadians(float degrees) noexcept
    {
        return degrees * DegreesToRadians;
    }

    constexpr float ToDegrees(float radians) noexcept
    {
        return radians * RadiansToDegrees;
    }

    template <typename T>
        requires std::is_arithmetic_v<T>
    constexpr T Min(T a, T b) noexcept
    {
        return (b < a) ? b : a;
    }

    template <typename T>
        requires std::is_arithmetic_v<T>
    constexpr T Max(T a, T b) noexcept
    {
        return (a < b) ? b : a;
    }

    template <typename T>
        requires std::is_arithmetic_v<T>
    constexpr T Clamp(T value, T minValue, T maxValue) noexcept
    {
        return (value < minValue) ? minValue : ((maxValue < value) ? maxValue : value);
    }

    template <typename T, typename Alpha>
        requires(std::is_arithmetic_v<T> && std::is_arithmetic_v<Alpha>)
    constexpr auto Lerp(T a, T b, Alpha alpha) noexcept -> std::common_type_t<T, Alpha>
    {
        using Result = std::common_type_t<T, Alpha>;

        const long double start = static_cast<long double>(a);
        const long double end = static_cast<long double>(b);
        const long double blend = static_cast<long double>(alpha);
        return static_cast<Result>(start + ((end - start) * blend));
    }

    template <typename T>
        requires std::is_arithmetic_v<T>
    constexpr T Abs(T value) noexcept
    {
        if constexpr (std::is_unsigned_v<T>)
        {
            return value;
        }
        else if constexpr (std::is_integral_v<T>)
        {
            if (value == std::numeric_limits<T>::lowest())
            {
                return std::numeric_limits<T>::max();
            }

            return (value < T{}) ? static_cast<T>(-value) : value;
        }
        else
        {
            return (value < T{}) ? static_cast<T>(-value) : ((value == T{}) ? T{} : value);
        }
    }

    constexpr bool IsNearlyEqual(float a, float b, float tolerance = KindaSmallNumber) noexcept
    {
        return Abs(a - b) <= tolerance;
    }

    constexpr bool IsNearlyZero(float value, float tolerance = KindaSmallNumber) noexcept
    {
        return Abs(value) <= tolerance;
    }
}
