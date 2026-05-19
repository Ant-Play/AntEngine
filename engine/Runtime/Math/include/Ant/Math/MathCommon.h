#pragma once

#include <bit>
#include <cmath>
#include <cstdint>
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

    template <typename T>
        requires std::is_arithmetic_v<T>
    constexpr T Square(T value) noexcept
    {
        return value * value;
    }

    template <typename T>
        requires std::is_arithmetic_v<T>
    constexpr T Cube(T value) noexcept
    {
        return value * value * value;
    }

    template <typename T>
        requires std::is_integral_v<T>
    constexpr T DivideAndRoundUp(T dividend, T divisor) noexcept
    {
        return (dividend + divisor - T{ 1 }) / divisor;
    }

    template <typename T>
        requires std::is_integral_v<T>
    constexpr T DivideAndRoundDown(T dividend, T divisor) noexcept
    {
        return dividend / divisor;
    }

    template <typename T>
        requires std::is_integral_v<T>
    constexpr T DivideAndRoundNearest(T dividend, T divisor) noexcept
    {
        return dividend >= T{}
            ? (dividend + (divisor / T{ 2 })) / divisor
            : (dividend - (divisor / T{ 2 }) + T{ 1 }) / divisor;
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

    template <typename T, typename U, typename V>
        requires(std::is_arithmetic_v<T> && std::is_arithmetic_v<U> && std::is_arithmetic_v<V>)
    constexpr auto LerpStable(T a, U b, V alpha) noexcept -> std::common_type_t<T, U, V>
    {
        using Result = std::common_type_t<T, U, V>;
        const Result start = static_cast<Result>(a);
        const Result end = static_cast<Result>(b);
        const Result blend = static_cast<Result>(alpha);
        return (start * (Result{ 1 } - blend)) + (end * blend);
    }

    template <typename T>
        requires std::is_arithmetic_v<T>
    constexpr T GetRangePct(T minValue, T maxValue, T value) noexcept
    {
        const T span = maxValue - minValue;
        if (span == T{})
        {
            return T{};
        }

        return (value - minValue) / span;
    }

    template <typename T>
        requires std::is_arithmetic_v<T>
    constexpr T GetRangePctClamped(T minValue, T maxValue, T value) noexcept
    {
        return Clamp(GetRangePct(minValue, maxValue, value), T{}, T{ 1 });
    }

    template <typename T, typename Alpha>
        requires(std::is_arithmetic_v<T> && std::is_arithmetic_v<Alpha>)
    constexpr auto GetRangeValue(T minValue, T maxValue, Alpha pct) noexcept -> std::common_type_t<T, Alpha>
    {
        return Lerp(minValue, maxValue, pct);
    }

    template <typename T>
        requires std::is_arithmetic_v<T>
    constexpr T GetMappedRangeValueUnclamped(T inputMin, T inputMax, T outputMin, T outputMax, T value) noexcept
    {
        return GetRangeValue(outputMin, outputMax, GetRangePct(inputMin, inputMax, value));
    }

    template <typename T>
        requires std::is_arithmetic_v<T>
    constexpr T GetMappedRangeValueClamped(T inputMin, T inputMax, T outputMin, T outputMax, T value) noexcept
    {
        return GetRangeValue(outputMin, outputMax, GetRangePctClamped(inputMin, inputMax, value));
    }

    template <typename T, typename Alpha>
        requires(std::is_arithmetic_v<T> && std::is_arithmetic_v<Alpha>)
    constexpr T BiLerp(T p00, T p10, T p01, T p11, Alpha fracX, Alpha fracY) noexcept
    {
        return Lerp(Lerp(p00, p10, fracX), Lerp(p01, p11, fracX), fracY);
    }

    template <typename T, typename Alpha>
        requires(std::is_arithmetic_v<T> && std::is_arithmetic_v<Alpha>)
    constexpr T CubicInterp(T p0, T t0, T p1, T t1, Alpha alpha) noexcept
    {
        const Alpha alpha2 = alpha * alpha;
        const Alpha alpha3 = alpha2 * alpha;
        return static_cast<T>(
            (((Alpha{ 2 } * alpha3) - (Alpha{ 3 } * alpha2) + Alpha{ 1 }) * p0)
            + ((alpha3 - (Alpha{ 2 } * alpha2) + alpha) * t0)
            + ((alpha3 - alpha2) * t1)
            + (((Alpha{ -2 } * alpha3) + (Alpha{ 3 } * alpha2)) * p1));
    }

    template <typename T, typename Alpha>
        requires(std::is_arithmetic_v<T> && std::is_arithmetic_v<Alpha>)
    constexpr T CubicInterpDerivative(T p0, T t0, T p1, T t1, Alpha alpha) noexcept
    {
        const T a = (T{ 6 } * p0) + (T{ 3 } * t0) + (T{ 3 } * t1) - (T{ 6 } * p1);
        const T b = (T{ -6 } * p0) - (T{ 4 } * t0) - (T{ 2 } * t1) + (T{ 6 } * p1);
        const Alpha alpha2 = alpha * alpha;
        return static_cast<T>((a * alpha2) + (b * alpha) + t0);
    }

    template <typename T, typename Alpha>
        requires(std::is_arithmetic_v<T> && std::is_arithmetic_v<Alpha>)
    constexpr T CubicInterpSecondDerivative(T p0, T t0, T p1, T t1, Alpha alpha) noexcept
    {
        const T a = (T{ 12 } * p0) + (T{ 6 } * t0) + (T{ 6 } * t1) - (T{ 12 } * p1);
        const T b = (T{ -6 } * p0) - (T{ 4 } * t0) - (T{ 2 } * t1) + (T{ 6 } * p1);
        return static_cast<T>((a * alpha) + b);
    }

    template <typename T>
        requires std::is_arithmetic_v<T>
    inline T InterpEaseIn(T a, T b, float alpha, float exponent) noexcept
    {
        return static_cast<T>(Lerp(a, b, static_cast<float>(std::pow(Clamp(alpha, 0.0f, 1.0f), exponent))));
    }

    template <typename T>
        requires std::is_arithmetic_v<T>
    inline T InterpEaseOut(T a, T b, float alpha, float exponent) noexcept
    {
        const float modifiedAlpha = 1.0f - static_cast<float>(std::pow(1.0f - Clamp(alpha, 0.0f, 1.0f), exponent));
        return static_cast<T>(Lerp(a, b, modifiedAlpha));
    }

    template <typename T>
        requires std::is_arithmetic_v<T>
    inline T InterpEaseInOut(T a, T b, float alpha, float exponent) noexcept
    {
        const float clampedAlpha = Clamp(alpha, 0.0f, 1.0f);
        const float modifiedAlpha = clampedAlpha < 0.5f
            ? static_cast<float>(std::pow(clampedAlpha * 2.0f, exponent)) * 0.5f
            : (1.0f - (static_cast<float>(std::pow(2.0f - (clampedAlpha * 2.0f), exponent)) * 0.5f));
        return static_cast<T>(Lerp(a, b, modifiedAlpha));
    }

    template <typename T>
        requires std::is_arithmetic_v<T>
    constexpr T InterpStep(T a, T b, float alpha, int steps) noexcept
    {
        if (steps <= 1 || alpha <= 0.0f)
        {
            return a;
        }

        if (alpha >= 1.0f)
        {
            return b;
        }

        const float stepsAsFloat = static_cast<float>(steps);
        const float intervals = stepsAsFloat - 1.0f;
        const float modifiedAlpha = static_cast<float>(static_cast<int>(alpha * stepsAsFloat)) / intervals;
        return static_cast<T>(Lerp(a, b, modifiedAlpha));
    }

    template <typename T>
        requires std::is_arithmetic_v<T>
    inline T InterpSinIn(T a, T b, float alpha) noexcept
    {
        const float modifiedAlpha = -std::cos(Clamp(alpha, 0.0f, 1.0f) * HalfPi) + 1.0f;
        return static_cast<T>(Lerp(a, b, modifiedAlpha));
    }

    template <typename T>
        requires std::is_arithmetic_v<T>
    inline T InterpSinOut(T a, T b, float alpha) noexcept
    {
        const float modifiedAlpha = std::sin(Clamp(alpha, 0.0f, 1.0f) * HalfPi);
        return static_cast<T>(Lerp(a, b, modifiedAlpha));
    }

    template <typename T>
        requires std::is_arithmetic_v<T>
    inline T InterpSinInOut(T a, T b, float alpha) noexcept
    {
        const float modifiedAlpha = -0.5f * (std::cos(Pi * Clamp(alpha, 0.0f, 1.0f)) - 1.0f);
        return static_cast<T>(Lerp(a, b, modifiedAlpha));
    }

    template <typename T>
        requires std::is_arithmetic_v<T>
    inline T InterpExpoIn(T a, T b, float alpha) noexcept
    {
        const float clampedAlpha = Clamp(alpha, 0.0f, 1.0f);
        const float modifiedAlpha = clampedAlpha == 0.0f ? 0.0f : static_cast<float>(std::pow(2.0f, 10.0f * (clampedAlpha - 1.0f)));
        return static_cast<T>(Lerp(a, b, modifiedAlpha));
    }

    template <typename T>
        requires std::is_arithmetic_v<T>
    inline T InterpExpoOut(T a, T b, float alpha) noexcept
    {
        const float clampedAlpha = Clamp(alpha, 0.0f, 1.0f);
        const float modifiedAlpha = clampedAlpha == 1.0f ? 1.0f : 1.0f - static_cast<float>(std::pow(2.0f, -10.0f * clampedAlpha));
        return static_cast<T>(Lerp(a, b, modifiedAlpha));
    }

    template <typename T>
        requires std::is_arithmetic_v<T>
    inline T InterpExpoInOut(T a, T b, float alpha) noexcept
    {
        const float clampedAlpha = Clamp(alpha, 0.0f, 1.0f);
        const float modifiedAlpha = clampedAlpha < 0.5f
            ? (InterpExpoIn(0.0f, 1.0f, clampedAlpha * 2.0f) * 0.5f)
            : (InterpExpoOut(0.0f, 1.0f, (clampedAlpha * 2.0f) - 1.0f) * 0.5f) + 0.5f;
        return static_cast<T>(Lerp(a, b, modifiedAlpha));
    }

    template <typename T>
        requires std::is_arithmetic_v<T>
    inline T InterpCircularIn(T a, T b, float alpha) noexcept
    {
        const float clampedAlpha = Clamp(alpha, 0.0f, 1.0f);
        const float modifiedAlpha = 1.0f - std::sqrt(Clamp(1.0f - (clampedAlpha * clampedAlpha), 0.0f, 1.0f));
        return static_cast<T>(Lerp(a, b, modifiedAlpha));
    }

    template <typename T>
        requires std::is_arithmetic_v<T>
    inline T InterpCircularOut(T a, T b, float alpha) noexcept
    {
        const float offsetAlpha = Clamp(alpha, 0.0f, 1.0f) - 1.0f;
        const float modifiedAlpha = std::sqrt(Clamp(1.0f - (offsetAlpha * offsetAlpha), 0.0f, 1.0f));
        return static_cast<T>(Lerp(a, b, modifiedAlpha));
    }

    template <typename T>
        requires std::is_arithmetic_v<T>
    inline T InterpCircularInOut(T a, T b, float alpha) noexcept
    {
        const float clampedAlpha = Clamp(alpha, 0.0f, 1.0f);
        const float modifiedAlpha = clampedAlpha < 0.5f
            ? InterpCircularIn(0.0f, 1.0f, clampedAlpha * 2.0f) * 0.5f
            : (InterpCircularOut(0.0f, 1.0f, (clampedAlpha * 2.0f) - 1.0f) * 0.5f) + 0.5f;
        return static_cast<T>(Lerp(a, b, modifiedAlpha));
    }

    template <typename T1, typename T2 = T1, typename T3 = T2, typename T4 = T3>
        requires(std::is_arithmetic_v<T1> && std::is_arithmetic_v<T2> && std::is_arithmetic_v<T3> && std::is_arithmetic_v<T4>)
    constexpr auto FInterpConstantTo(T1 current, T2 target, T3 deltaTime, T4 interpSpeed) noexcept -> decltype(T1{} * T2{} * T3{} * T4{})
    {
        using Result = decltype(T1{} * T2{} * T3{} * T4{});
        const Result dist = static_cast<Result>(target - current);
        if ((dist * dist) < static_cast<Result>(SmallNumber))
        {
            return static_cast<Result>(target);
        }

        const Result step = static_cast<Result>(interpSpeed * deltaTime);
        return static_cast<Result>(current) + Clamp(dist, -step, step);
    }

    template <typename T1, typename T2 = T1, typename T3 = T2, typename T4 = T3>
        requires(std::is_arithmetic_v<T1> && std::is_arithmetic_v<T2> && std::is_arithmetic_v<T3> && std::is_arithmetic_v<T4>)
    constexpr auto FInterpTo(T1 current, T2 target, T3 deltaTime, T4 interpSpeed) noexcept -> decltype(T1{} * T2{} * T3{} * T4{})
    {
        using Result = decltype(T1{} * T2{} * T3{} * T4{});
        if (interpSpeed <= T4{})
        {
            return static_cast<Result>(target);
        }

        const Result dist = static_cast<Result>(target - current);
        if ((dist * dist) < static_cast<Result>(SmallNumber))
        {
            return static_cast<Result>(target);
        }

        const Result deltaMove = dist * Clamp(static_cast<Result>(deltaTime * interpSpeed), Result{}, Result{ 1 });
        return static_cast<Result>(current) + deltaMove;
    }

    template <typename T>
        requires std::is_arithmetic_v<T>
    constexpr T SmoothStep(T a, T b, T value) noexcept
    {
        if (value <= a)
        {
            return T{};
        }

        if (value >= b)
        {
            return T{ 1 };
        }

        const T interpFraction = (value - a) / (b - a);
        return interpFraction * interpFraction * (T{ 3 } - (T{ 2 } * interpFraction));
    }

    template <typename T>
        requires std::is_arithmetic_v<T>
    constexpr T InvExpApprox(T value) noexcept
    {
        constexpr T A = static_cast<T>(1.00746054);
        constexpr T B = static_cast<T>(0.45053901);
        constexpr T C = static_cast<T>(0.25724632);
        return T{ 1 } / (T{ 1 } + (A * value) + (B * value * value) + (C * value * value * value));
    }

    template <typename T>
        requires std::is_arithmetic_v<T>
    constexpr void ExponentialSmoothingApprox(T& inOutValue, const T& targetValue, float deltaTime, float smoothingTime) noexcept
    {
        if (smoothingTime > KindaSmallNumber)
        {
            const float alpha = deltaTime / smoothingTime;
            const float exp = InvExpApprox(alpha);
            inOutValue = static_cast<T>(targetValue + ((inOutValue - targetValue) * exp));
        }
        else
        {
            inOutValue = targetValue;
        }
    }

    template <typename T>
        requires std::is_floating_point_v<T>
    inline T RoundHalfToEven(T value) noexcept
    {
        const T lower = static_cast<T>(std::floor(value));
        const T fraction = value - lower;
        if (fraction < T{ 0.5 })
        {
            return lower;
        }

        if (fraction > T{ 0.5 })
        {
            return lower + T{ 1 };
        }

        const auto lowerAsLongLong = static_cast<long long>(lower);
        return (lowerAsLongLong % 2ll) == 0ll ? lower : lower + T{ 1 };
    }

    template <typename T>
        requires std::is_floating_point_v<T>
    inline T RoundHalfFromZero(T value) noexcept
    {
        return value < T{} ? static_cast<T>(std::ceil(value - T{ 0.5 })) : static_cast<T>(std::floor(value + T{ 0.5 }));
    }

    template <typename T>
        requires std::is_floating_point_v<T>
    inline T RoundHalfToZero(T value) noexcept
    {
        const T magnitude = static_cast<T>(std::ceil(std::abs(value) - T{ 0.5 }));
        return value < T{} ? -magnitude : magnitude;
    }

    template <typename T>
        requires std::is_floating_point_v<T>
    inline T RoundFromZero(T value) noexcept
    {
        return value < T{} ? static_cast<T>(std::floor(value)) : static_cast<T>(std::ceil(value));
    }

    template <typename T>
        requires std::is_floating_point_v<T>
    inline T RoundToZero(T value) noexcept
    {
        return value < T{} ? static_cast<T>(std::ceil(value)) : static_cast<T>(std::floor(value));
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

    template <typename T>
        requires std::is_integral_v<T>
    constexpr T GreatestCommonDivisor(T a, T b) noexcept
    {
        a = Abs(a);
        b = Abs(b);
        while (b != T{})
        {
            const T next = static_cast<T>(a % b);
            a = b;
            b = next;
        }

        return a;
    }

    template <typename T>
        requires std::is_integral_v<T>
    constexpr T LeastCommonMultiplier(T a, T b) noexcept
    {
        const T gcd = GreatestCommonDivisor(a, b);
        return gcd == T{} ? T{} : Abs(static_cast<T>((a / gcd) * b));
    }

    template <typename T, typename U>
        requires(std::is_arithmetic_v<T> && std::is_arithmetic_v<U>)
    constexpr bool IsWithin(const T& testValue, const U& minValue, const U& maxValue) noexcept
    {
        return (testValue >= minValue) && (testValue < maxValue);
    }

    template <typename T, typename U>
        requires(std::is_arithmetic_v<T> && std::is_arithmetic_v<U>)
    constexpr bool IsWithinInclusive(const T& testValue, const U& minValue, const U& maxValue) noexcept
    {
        return (testValue >= minValue) && (testValue <= maxValue);
    }

    namespace Detail
    {
        template <typename FloatType, typename IntegralType, IntegralType SignedBit>
        inline bool IsNearlyEqualByULPImpl(FloatType a, FloatType b, int maxUlps) noexcept
        {
            if (std::isnan(a) || std::isnan(b))
            {
                return false;
            }

            if (!std::isfinite(a) || !std::isfinite(b))
            {
                return a == b;
            }

            const auto toSignedNumber = [](IntegralType value) constexpr
            {
                return (value & SignedBit) != IntegralType{}
                    ? static_cast<IntegralType>(~value + IntegralType{ 1 })
                    : static_cast<IntegralType>(SignedBit | value);
            };

            const IntegralType signedA = toSignedNumber(std::bit_cast<IntegralType>(a));
            const IntegralType signedB = toSignedNumber(std::bit_cast<IntegralType>(b));
            const IntegralType distance = signedA >= signedB ? signedA - signedB : signedB - signedA;
            return distance <= static_cast<IntegralType>(Max(maxUlps, 0));
        }
    }

    inline bool IsNearlyEqualByULP(float a, float b, int maxUlps = 4) noexcept
    {
        return Detail::IsNearlyEqualByULPImpl<float, std::uint32_t, std::uint32_t{ 1u << 31u }>(a, b, maxUlps);
    }

    inline bool IsNearlyEqualByULP(double a, double b, int maxUlps = 4) noexcept
    {
        return Detail::IsNearlyEqualByULPImpl<double, std::uint64_t, std::uint64_t{ 1ull << 63u }>(a, b, maxUlps);
    }

    template <typename T>
        requires std::is_arithmetic_v<T>
    constexpr T FloatSelect(T comparand, T valueGEZero, T valueLTZero) noexcept
    {
        return comparand >= T{} ? valueGEZero : valueLTZero;
    }

    template <typename T>
        requires std::is_arithmetic_v<T>
    constexpr T Sign(T value) noexcept
    {
        if constexpr (std::is_unsigned_v<T>)
        {
            return value > T{} ? T{ 1 } : T{};
        }
        else
        {
            return value > T{} ? T{ 1 } : (value < T{} ? T{ -1 } : T{});
        }
    }

    template <typename T, typename U>
        requires(std::is_arithmetic_v<T> && std::is_arithmetic_v<U>)
    inline auto GridSnap(T location, U grid) noexcept -> std::common_type_t<T, U>
    {
        using Result = std::common_type_t<T, U>;
        const Result gridValue = static_cast<Result>(grid);
        if (gridValue == Result{})
        {
            return static_cast<Result>(location);
        }

        return static_cast<Result>(std::floor((static_cast<Result>(location) + (gridValue / Result{ 2 })) / gridValue) * gridValue);
    }

    template <typename T>
        requires std::is_integral_v<T>
    constexpr bool IsPowerOfTwo(T value) noexcept
    {
        if constexpr (std::is_signed_v<T>)
        {
            if (value <= T{})
            {
                return false;
            }
        }
        else if (value == T{})
        {
            return false;
        }

        using Unsigned = std::make_unsigned_t<T>;
        const Unsigned unsignedValue = static_cast<Unsigned>(value);
        return (unsignedValue & (unsignedValue - Unsigned{ 1 })) == Unsigned{};
    }

    template <typename OutT, typename InT>
        requires(std::is_floating_point_v<OutT> && std::is_arithmetic_v<InT>)
    inline void SinCos(OutT* scalarSin, OutT* scalarCos, InT value) noexcept
    {
        const OutT castValue = static_cast<OutT>(value);
        *scalarSin = static_cast<OutT>(std::sin(castValue));
        *scalarCos = static_cast<OutT>(std::cos(castValue));
    }

    inline float FastAsin(float value) noexcept
    {
        constexpr float FastAsinHalfPi = 1.5707963050f;
        const bool nonnegative = value >= 0.0f;
        const float x = Clamp(Abs(value), 0.0f, 1.0f);
        const float root = static_cast<float>(std::sqrt(1.0f - x));
        float result = ((((((-0.0012624911f * x + 0.0066700901f) * x - 0.0170881256f) * x + 0.0308918810f) * x
            - 0.0501743046f) * x + 0.0889789874f) * x - 0.2145988016f) * x + FastAsinHalfPi;
        result *= root;
        return nonnegative ? FastAsinHalfPi - result : result - FastAsinHalfPi;
    }

    inline double FastAsin(double value) noexcept
    {
        return std::asin(Clamp(value, -1.0, 1.0));
    }

    inline float Log2(float value) noexcept
    {
        constexpr float LogToLog2 = 1.44269502f;
        return static_cast<float>(std::log(value) * LogToLog2);
    }

    inline double Log2(double value) noexcept
    {
        constexpr double LogToLog2 = 1.4426950408889634;
        return std::log(value) * LogToLog2;
    }

    inline std::uint8_t Quantize8UnsignedByte(float value) noexcept
    {
        const float clampedValue = Clamp(value, 0.0f, 1.0f);
        return static_cast<std::uint8_t>(Clamp(static_cast<int>(clampedValue * 255.0f + 0.5f), 0, 255));
    }

    inline std::uint8_t Quantize8SignedByte(float value) noexcept
    {
        return Quantize8UnsignedByte((Clamp(value, -1.0f, 1.0f) * 0.5f) + 0.5f);
    }

    template <typename T>
        requires std::is_floating_point_v<T>
    inline T RoundToNegativeInfinity(T value) noexcept
    {
        return static_cast<T>(std::floor(value));
    }

    template <typename T>
        requires std::is_floating_point_v<T>
    inline T RoundToPositiveInfinity(T value) noexcept
    {
        return static_cast<T>(std::ceil(value));
    }

    template <typename T, typename WeightT>
        requires(std::is_arithmetic_v<T> && std::is_arithmetic_v<WeightT>)
    inline auto WeightedMovingAverage(T currentSample, T previousSample, WeightT weight) noexcept -> std::common_type_t<T, WeightT>
    {
        using Result = std::common_type_t<T, WeightT>;
        const Result clampedWeight = Clamp(static_cast<Result>(weight), Result{}, Result{ 1 });
        return (static_cast<Result>(currentSample) * clampedWeight) + (static_cast<Result>(previousSample) * (Result{ 1 } - clampedWeight));
    }

    template <typename T, typename WeightT>
        requires(std::is_arithmetic_v<T> && std::is_arithmetic_v<WeightT>)
    inline auto DynamicWeightedMovingAverage(T currentSample, T previousSample, T maxDistance, WeightT minWeight, WeightT maxWeight) noexcept
        -> std::common_type_t<T, WeightT>
    {
        using Result = std::common_type_t<T, WeightT>;
        Result weight = static_cast<Result>(minWeight);
        if (maxDistance > T{})
        {
            const Result distance = static_cast<Result>(Abs(currentSample - previousSample));
            const Result lerpAlpha = Clamp(distance / static_cast<Result>(maxDistance), Result{}, Result{ 1 });
            weight = Lerp(static_cast<Result>(minWeight), static_cast<Result>(maxWeight), lerpAlpha);
        }

        return WeightedMovingAverage(currentSample, previousSample, weight);
    }

    template <typename T>
        requires std::is_arithmetic_v<T>
    inline void SpringDamper(
        T& inOutValue,
        T& inOutValueRate,
        const T& targetValue,
        const T& targetValueRate,
        float deltaTime,
        float undampedFrequency,
        float dampingRatio) noexcept
    {
        if (deltaTime <= 0.0f)
        {
            return;
        }

        const float w = undampedFrequency * TwoPi;
        if (w < SmallNumber)
        {
            inOutValue = static_cast<T>(inOutValue + (inOutValueRate * static_cast<T>(deltaTime)));
            return;
        }

        if (dampingRatio < SmallNumber)
        {
            const T error = static_cast<T>(inOutValue - targetValue);
            const T b = static_cast<T>(inOutValueRate / static_cast<T>(w));
            float s = 0.0f;
            float c = 0.0f;
            SinCos(&s, &c, w * deltaTime);
            inOutValue = static_cast<T>(targetValue + (error * static_cast<T>(c)) + (b * static_cast<T>(s)));
            inOutValueRate = static_cast<T>((inOutValueRate * static_cast<T>(c)) - (error * static_cast<T>(w * s)));
            return;
        }

        const float smoothingTime = 2.0f / w;
        const T adjustedTarget = static_cast<T>(targetValue + (targetValueRate * static_cast<T>(dampingRatio * smoothingTime)));
        const T error = static_cast<T>(inOutValue - adjustedTarget);

        if (dampingRatio > 1.0f)
        {
            const float wd = w * static_cast<float>(std::sqrt(Square(dampingRatio) - 1.0f));
            const T c2 = static_cast<T>(-(inOutValueRate + static_cast<T>((w * dampingRatio - wd)) * error) / static_cast<T>(2.0f * wd));
            const T c1 = static_cast<T>(error - c2);
            const float a1 = wd - dampingRatio * w;
            const float a2 = -(wd + dampingRatio * w);
            const float e1 = InvExpApprox(-a1 * deltaTime);
            const float e2 = InvExpApprox(-a2 * deltaTime);
            inOutValue = static_cast<T>(adjustedTarget + (c1 * static_cast<T>(e1)) + (c2 * static_cast<T>(e2)));
            inOutValueRate = static_cast<T>((c1 * static_cast<T>(e1 * a1)) + (c2 * static_cast<T>(e2 * a2)));
        }
        else if (dampingRatio < 1.0f)
        {
            const float wd = w * static_cast<float>(std::sqrt(1.0f - Square(dampingRatio)));
            const T a = error;
            const T b = static_cast<T>((inOutValueRate + (error * static_cast<T>(dampingRatio * w))) / static_cast<T>(wd));
            float s = 0.0f;
            float c = 0.0f;
            SinCos(&s, &c, wd * deltaTime);
            const float e = InvExpApprox(dampingRatio * w * deltaTime);
            inOutValue = static_cast<T>(static_cast<T>(e) * ((a * static_cast<T>(c)) + (b * static_cast<T>(s))));
            inOutValueRate = static_cast<T>(-inOutValue * static_cast<T>(dampingRatio * w));
            inOutValueRate = static_cast<T>(inOutValueRate + static_cast<T>(e) * ((b * static_cast<T>(wd * c)) - (a * static_cast<T>(wd * s))));
            inOutValue = static_cast<T>(inOutValue + adjustedTarget);
        }
        else
        {
            const T c1 = error;
            const T c2 = static_cast<T>(inOutValueRate + error * static_cast<T>(w));
            const float e = InvExpApprox(w * deltaTime);
            inOutValue = static_cast<T>(adjustedTarget + (c1 + (c2 * static_cast<T>(deltaTime))) * static_cast<T>(e));
            inOutValueRate = static_cast<T>((c2 - (c1 * static_cast<T>(w)) - (c2 * static_cast<T>(w * deltaTime))) * static_cast<T>(e));
        }
    }

    template <typename T>
        requires std::is_arithmetic_v<T>
    inline void SpringDamperSmoothing(
        T& inOutValue,
        T& inOutValueRate,
        const T& targetValue,
        const T& targetValueRate,
        float deltaTime,
        float smoothingTime,
        float dampingRatio) noexcept
    {
        if (smoothingTime < SmallNumber)
        {
            if (deltaTime <= 0.0f)
            {
                return;
            }

            inOutValueRate = static_cast<T>((targetValue - inOutValue) / static_cast<T>(deltaTime));
            inOutValue = targetValue;
            return;
        }

        SpringDamper(inOutValue, inOutValueRate, targetValue, targetValueRate, deltaTime, 1.0f / (Pi * smoothingTime), dampingRatio);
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
