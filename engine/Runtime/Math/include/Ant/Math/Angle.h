#pragma once

#include <Ant/Math/MathCommon.h>

#include <cmath>
#include <type_traits>

namespace Ant::Math
{
    template <typename T>
        requires std::is_arithmetic_v<T>
    constexpr T Modulo(T value, T base) noexcept
    {
        if (base == T{})
        {
            return T{};
        }

        if constexpr (std::is_floating_point_v<T>)
        {
            return std::fmod(value, base);
        }
        else
        {
            return value % base;
        }
    }

    template <typename T>
        requires std::is_arithmetic_v<T>
    constexpr T Wrap(T value, T minValue, T maxValue) noexcept
    {
        const T size = maxValue - minValue;
        if (size == T{})
        {
            return maxValue;
        }

        T result = value;
        if (result < minValue)
        {
            const T mod = Modulo(minValue - result, size);
            result = (mod != T{}) ? maxValue - mod : minValue;
        }
        else if (result > maxValue)
        {
            const T mod = Modulo(result - maxValue, size);
            result = (mod != T{}) ? minValue + mod : maxValue;
        }

        return result;
    }

    template <typename T>
        requires std::is_integral_v<T>
    constexpr T WrapExclusive(T value, T minValue, T maxValue) noexcept
    {
        const T size = maxValue - minValue;
        if (size == T{})
        {
            return maxValue;
        }

        T mod = (value - minValue) % size;
        if (mod < T{})
        {
            mod += size;
        }

        return minValue + mod;
    }

    template <typename T>
        requires std::is_floating_point_v<T>
    constexpr T WrapExclusive(T value, T minValue, T maxValue) noexcept
    {
        const T size = maxValue - minValue;
        if (size == T{})
        {
            return maxValue;
        }

        T mod = std::fmod(value - minValue, size);
        if (mod < T{})
        {
            mod += size;
        }

        return minValue + mod;
    }

    template <typename T>
        requires std::is_floating_point_v<T>
    constexpr T ClampAxis(T angleDegrees) noexcept
    {
        angleDegrees = WrapExclusive(angleDegrees, T{}, T{ 360 });
        return angleDegrees < T{} ? angleDegrees + T{ 360 } : angleDegrees;
    }

    template <typename T>
        requires std::is_floating_point_v<T>
    constexpr T NormalizeAxis(T angleDegrees) noexcept
    {
        angleDegrees = ClampAxis(angleDegrees);
        if (angleDegrees > T{ 180 })
        {
            angleDegrees -= T{ 360 };
        }

        return angleDegrees;
    }

    template <typename T>
        requires std::is_floating_point_v<T>
    constexpr T UnwindDegrees(T angleDegrees) noexcept
    {
        while (angleDegrees > T{ 180 })
        {
            angleDegrees -= T{ 360 };
        }

        while (angleDegrees < T{ -180 })
        {
            angleDegrees += T{ 360 };
        }

        return angleDegrees;
    }

    template <typename T>
        requires std::is_floating_point_v<T>
    constexpr T UnwindRadians(T angleRadians) noexcept
    {
        const T pi = static_cast<T>(Pi);
        const T twoPi = static_cast<T>(TwoPi);
        while (angleRadians > pi)
        {
            angleRadians -= twoPi;
        }

        while (angleRadians < -pi)
        {
            angleRadians += twoPi;
        }

        return angleRadians;
    }

    template <typename T, typename U>
        requires(std::is_floating_point_v<T> || std::is_floating_point_v<U>)
    constexpr auto FindDeltaAngleDegrees(T a1, U a2) noexcept -> decltype(a1 - a2)
    {
        using Result = decltype(a1 - a2);
        return Wrap(static_cast<Result>(a2 - a1), Result{ -180 }, Result{ 180 });
    }

    template <typename T, typename U>
        requires(std::is_floating_point_v<T> || std::is_floating_point_v<U>)
    constexpr auto FindDeltaAngleRadians(T a1, U a2) noexcept -> decltype(a1 - a2)
    {
        using Result = decltype(a1 - a2);
        return Wrap(static_cast<Result>(a2 - a1), static_cast<Result>(-Pi), static_cast<Result>(Pi));
    }

    template <typename T>
        requires std::is_floating_point_v<T>
    constexpr T ClampAngle(T angleDegrees, T minAngleDegrees, T maxAngleDegrees) noexcept
    {
        const T maxDelta = ClampAxis(maxAngleDegrees - minAngleDegrees) * T{ 0.5 };
        const T rangeCenter = ClampAxis(minAngleDegrees + maxDelta);
        const T deltaFromCenter = NormalizeAxis(angleDegrees - rangeCenter);

        if (deltaFromCenter > maxDelta)
        {
            return NormalizeAxis(rangeCenter + maxDelta);
        }

        if (deltaFromCenter < -maxDelta)
        {
            return NormalizeAxis(rangeCenter - maxDelta);
        }

        return NormalizeAxis(angleDegrees);
    }

    template <typename T>
        requires std::is_floating_point_v<T>
    constexpr T FixedTurn(T currentDegrees, T desiredDegrees, T deltaRateDegrees) noexcept
    {
        if (deltaRateDegrees == T{})
        {
            return ClampAxis(currentDegrees);
        }

        if (deltaRateDegrees >= T{ 360 })
        {
            return ClampAxis(desiredDegrees);
        }

        T result = ClampAxis(currentDegrees);
        currentDegrees = result;
        desiredDegrees = ClampAxis(desiredDegrees);
        const T absDelta = Abs(deltaRateDegrees);

        if (currentDegrees > desiredDegrees)
        {
            if (currentDegrees - desiredDegrees < T{ 180 })
            {
                result -= Min(currentDegrees - desiredDegrees, absDelta);
            }
            else
            {
                result += Min((desiredDegrees + T{ 360 }) - currentDegrees, absDelta);
            }
        }
        else
        {
            if (desiredDegrees - currentDegrees < T{ 180 })
            {
                result += Min(desiredDegrees - currentDegrees, absDelta);
            }
            else
            {
                result -= Min((currentDegrees + T{ 360 }) - desiredDegrees, absDelta);
            }
        }

        return ClampAxis(result);
    }
}
