#pragma once

#include <Ant/Math/PlatformMath.h>
#include <Ant/Math/SimdDetection.h>

#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>

#if ANT_MATH_SIMD_HAS_SSE2
    #include <xmmintrin.h>
#endif

namespace Ant::Math
{
    namespace Detail
    {
        constexpr float VectorMaskTrueFloat() noexcept
        {
            return std::bit_cast<float>(0xffffffffu);
        }

        constexpr float VectorMaskFalseFloat() noexcept
        {
            return 0.0f;
        }

        constexpr double VectorMaskTrueDouble() noexcept
        {
            return std::bit_cast<double>(0xffffffffffffffffull);
        }

        constexpr double VectorMaskFalseDouble() noexcept
        {
            return 0.0;
        }

        constexpr bool VectorMaskLaneIsSet(float value) noexcept
        {
            return std::bit_cast<std::uint32_t>(value) != 0u;
        }

        constexpr bool VectorMaskLaneIsSet(double value) noexcept
        {
            return std::bit_cast<std::uint64_t>(value) != 0ull;
        }
    }

    class VectorMask4f
    {
    public:
        constexpr VectorMask4f() noexcept = default;

        constexpr VectorMask4f(std::uint32_t x, std::uint32_t y, std::uint32_t z, std::uint32_t w) noexcept
            : m_Bits{ x, y, z, w }
        {
        }

        static constexpr VectorMask4f Make(bool x, bool y, bool z, bool w) noexcept
        {
            return VectorMask4f(
                x ? 0xffffffffu : 0u,
                y ? 0xffffffffu : 0u,
                z ? 0xffffffffu : 0u,
                w ? 0xffffffffu : 0u);
        }

        static constexpr VectorMask4f AllTrue() noexcept
        {
            return Make(true, true, true, true);
        }

        static constexpr VectorMask4f AllFalse() noexcept
        {
            return Make(false, false, false, false);
        }

        constexpr bool Lane(std::size_t index) const noexcept
        {
            return Bits(index) != 0u;
        }

        constexpr std::uint32_t Bits(std::size_t index) const noexcept
        {
            return m_Bits[index < 4 ? index : 0];
        }

    private:
        std::array<std::uint32_t, 4> m_Bits{ 0u, 0u, 0u, 0u };
    };

    class VectorMask4d
    {
    public:
        constexpr VectorMask4d() noexcept = default;

        constexpr VectorMask4d(std::uint64_t x, std::uint64_t y, std::uint64_t z, std::uint64_t w) noexcept
            : m_Bits{ x, y, z, w }
        {
        }

        static constexpr VectorMask4d Make(bool x, bool y, bool z, bool w) noexcept
        {
            return VectorMask4d(
                x ? 0xffffffffffffffffull : 0ull,
                y ? 0xffffffffffffffffull : 0ull,
                z ? 0xffffffffffffffffull : 0ull,
                w ? 0xffffffffffffffffull : 0ull);
        }

        static constexpr VectorMask4d AllTrue() noexcept
        {
            return Make(true, true, true, true);
        }

        static constexpr VectorMask4d AllFalse() noexcept
        {
            return Make(false, false, false, false);
        }

        constexpr bool Lane(std::size_t index) const noexcept
        {
            return Bits(index) != 0ull;
        }

        constexpr std::uint64_t Bits(std::size_t index) const noexcept
        {
            return m_Bits[index < 4 ? index : 0];
        }

    private:
        std::array<std::uint64_t, 4> m_Bits{ 0ull, 0ull, 0ull, 0ull };
    };

    enum class VectorRegisterBackend
    {
        Scalar,
        Sse2,
        NeonScalar
    };

    class ScalarVectorRegister4f
    {
    public:
        constexpr ScalarVectorRegister4f() noexcept = default;

        constexpr ScalarVectorRegister4f(float x, float y, float z, float w) noexcept
            : m_Lanes{ x, y, z, w }
        {
        }

        static constexpr ScalarVectorRegister4f Make(float x, float y, float z, float w) noexcept
        {
            return ScalarVectorRegister4f(x, y, z, w);
        }

        static ScalarVectorRegister4f Load(const float* values) noexcept
        {
            return ScalarVectorRegister4f(values[0], values[1], values[2], values[3]);
        }

        static ScalarVectorRegister4f LoadAligned(const float* values) noexcept
        {
            return Load(values);
        }

        static ScalarVectorRegister4f Load1(const float* value) noexcept
        {
            return Replicate(*value);
        }

        static constexpr ScalarVectorRegister4f Load2(const float* values) noexcept
        {
            return ScalarVectorRegister4f(values[0], values[1], 0.0f, 0.0f);
        }

        static constexpr ScalarVectorRegister4f Load3(const float* values) noexcept
        {
            return ScalarVectorRegister4f(values[0], values[1], values[2], 0.0f);
        }

        static constexpr ScalarVectorRegister4f Load3W1(const float* values) noexcept
        {
            return ScalarVectorRegister4f(values[0], values[1], values[2], 1.0f);
        }

        static constexpr ScalarVectorRegister4f Replicate(float value) noexcept
        {
            return ScalarVectorRegister4f(value, value, value, value);
        }

        template <std::size_t X, std::size_t Y, std::size_t Z, std::size_t W>
        static constexpr ScalarVectorRegister4f Swizzle(const ScalarVectorRegister4f& value) noexcept
        {
            static_assert(X < 4 && Y < 4 && Z < 4 && W < 4);
            return ScalarVectorRegister4f(value.m_Lanes[X], value.m_Lanes[Y], value.m_Lanes[Z], value.m_Lanes[W]);
        }

        template <std::size_t AX, std::size_t AY, std::size_t BZ, std::size_t BW>
        static constexpr ScalarVectorRegister4f Shuffle(const ScalarVectorRegister4f& a, const ScalarVectorRegister4f& b) noexcept
        {
            static_assert(AX < 4 && AY < 4 && BZ < 4 && BW < 4);
            return ScalarVectorRegister4f(a.m_Lanes[AX], a.m_Lanes[AY], b.m_Lanes[BZ], b.m_Lanes[BW]);
        }

        constexpr float Lane(std::size_t index) const noexcept
        {
            return m_Lanes[index < 4 ? index : 0];
        }

        void Store(float* values) const noexcept
        {
            values[0] = m_Lanes[0];
            values[1] = m_Lanes[1];
            values[2] = m_Lanes[2];
            values[3] = m_Lanes[3];
        }

        ScalarVectorRegister4f Sqrt() const noexcept
        {
            return ScalarVectorRegister4f(
                PlatformMath::Sqrt(m_Lanes[0]),
                PlatformMath::Sqrt(m_Lanes[1]),
                PlatformMath::Sqrt(m_Lanes[2]),
                PlatformMath::Sqrt(m_Lanes[3]));
        }

        constexpr ScalarVectorRegister4f Reciprocal() const noexcept
        {
            return ScalarVectorRegister4f(
                1.0f / m_Lanes[0],
                1.0f / m_Lanes[1],
                1.0f / m_Lanes[2],
                1.0f / m_Lanes[3]);
        }

        ScalarVectorRegister4f ReciprocalSqrt() const noexcept
        {
            return ScalarVectorRegister4f(
                1.0f / PlatformMath::Sqrt(m_Lanes[0]),
                1.0f / PlatformMath::Sqrt(m_Lanes[1]),
                1.0f / PlatformMath::Sqrt(m_Lanes[2]),
                1.0f / PlatformMath::Sqrt(m_Lanes[3]));
        }

        static constexpr ScalarVectorRegister4f Min(const ScalarVectorRegister4f& a, const ScalarVectorRegister4f& b) noexcept
        {
            return ScalarVectorRegister4f(
                Ant::Math::Min(a.m_Lanes[0], b.m_Lanes[0]),
                Ant::Math::Min(a.m_Lanes[1], b.m_Lanes[1]),
                Ant::Math::Min(a.m_Lanes[2], b.m_Lanes[2]),
                Ant::Math::Min(a.m_Lanes[3], b.m_Lanes[3]));
        }

        static constexpr ScalarVectorRegister4f Max(const ScalarVectorRegister4f& a, const ScalarVectorRegister4f& b) noexcept
        {
            return ScalarVectorRegister4f(
                Ant::Math::Max(a.m_Lanes[0], b.m_Lanes[0]),
                Ant::Math::Max(a.m_Lanes[1], b.m_Lanes[1]),
                Ant::Math::Max(a.m_Lanes[2], b.m_Lanes[2]),
                Ant::Math::Max(a.m_Lanes[3], b.m_Lanes[3]));
        }

        static constexpr ScalarVectorRegister4f MultiplyAdd(
            const ScalarVectorRegister4f& a,
            const ScalarVectorRegister4f& b,
            const ScalarVectorRegister4f& c) noexcept
        {
            return (a * b) + c;
        }

        static constexpr ScalarVectorRegister4f And(const ScalarVectorRegister4f& a, const ScalarVectorRegister4f& b) noexcept
        {
            return ScalarVectorRegister4f(
                std::bit_cast<float>(std::bit_cast<std::uint32_t>(a.m_Lanes[0]) & std::bit_cast<std::uint32_t>(b.m_Lanes[0])),
                std::bit_cast<float>(std::bit_cast<std::uint32_t>(a.m_Lanes[1]) & std::bit_cast<std::uint32_t>(b.m_Lanes[1])),
                std::bit_cast<float>(std::bit_cast<std::uint32_t>(a.m_Lanes[2]) & std::bit_cast<std::uint32_t>(b.m_Lanes[2])),
                std::bit_cast<float>(std::bit_cast<std::uint32_t>(a.m_Lanes[3]) & std::bit_cast<std::uint32_t>(b.m_Lanes[3])));
        }

        static constexpr ScalarVectorRegister4f Or(const ScalarVectorRegister4f& a, const ScalarVectorRegister4f& b) noexcept
        {
            return ScalarVectorRegister4f(
                std::bit_cast<float>(std::bit_cast<std::uint32_t>(a.m_Lanes[0]) | std::bit_cast<std::uint32_t>(b.m_Lanes[0])),
                std::bit_cast<float>(std::bit_cast<std::uint32_t>(a.m_Lanes[1]) | std::bit_cast<std::uint32_t>(b.m_Lanes[1])),
                std::bit_cast<float>(std::bit_cast<std::uint32_t>(a.m_Lanes[2]) | std::bit_cast<std::uint32_t>(b.m_Lanes[2])),
                std::bit_cast<float>(std::bit_cast<std::uint32_t>(a.m_Lanes[3]) | std::bit_cast<std::uint32_t>(b.m_Lanes[3])));
        }

        static constexpr ScalarVectorRegister4f Xor(const ScalarVectorRegister4f& a, const ScalarVectorRegister4f& b) noexcept
        {
            return ScalarVectorRegister4f(
                std::bit_cast<float>(std::bit_cast<std::uint32_t>(a.m_Lanes[0]) ^ std::bit_cast<std::uint32_t>(b.m_Lanes[0])),
                std::bit_cast<float>(std::bit_cast<std::uint32_t>(a.m_Lanes[1]) ^ std::bit_cast<std::uint32_t>(b.m_Lanes[1])),
                std::bit_cast<float>(std::bit_cast<std::uint32_t>(a.m_Lanes[2]) ^ std::bit_cast<std::uint32_t>(b.m_Lanes[2])),
                std::bit_cast<float>(std::bit_cast<std::uint32_t>(a.m_Lanes[3]) ^ std::bit_cast<std::uint32_t>(b.m_Lanes[3])));
        }

        static constexpr ScalarVectorRegister4f AndNot(const ScalarVectorRegister4f& a, const ScalarVectorRegister4f& b) noexcept
        {
            return ScalarVectorRegister4f(
                std::bit_cast<float>((~std::bit_cast<std::uint32_t>(a.m_Lanes[0])) & std::bit_cast<std::uint32_t>(b.m_Lanes[0])),
                std::bit_cast<float>((~std::bit_cast<std::uint32_t>(a.m_Lanes[1])) & std::bit_cast<std::uint32_t>(b.m_Lanes[1])),
                std::bit_cast<float>((~std::bit_cast<std::uint32_t>(a.m_Lanes[2])) & std::bit_cast<std::uint32_t>(b.m_Lanes[2])),
                std::bit_cast<float>((~std::bit_cast<std::uint32_t>(a.m_Lanes[3])) & std::bit_cast<std::uint32_t>(b.m_Lanes[3])));
        }

        static constexpr ScalarVectorRegister4f CompareGreater(const ScalarVectorRegister4f& a, const ScalarVectorRegister4f& b) noexcept
        {
            return ScalarVectorRegister4f(
                a.m_Lanes[0] > b.m_Lanes[0] ? Detail::VectorMaskTrueFloat() : Detail::VectorMaskFalseFloat(),
                a.m_Lanes[1] > b.m_Lanes[1] ? Detail::VectorMaskTrueFloat() : Detail::VectorMaskFalseFloat(),
                a.m_Lanes[2] > b.m_Lanes[2] ? Detail::VectorMaskTrueFloat() : Detail::VectorMaskFalseFloat(),
                a.m_Lanes[3] > b.m_Lanes[3] ? Detail::VectorMaskTrueFloat() : Detail::VectorMaskFalseFloat());
        }

        static constexpr ScalarVectorRegister4f CompareGreaterEqual(const ScalarVectorRegister4f& a, const ScalarVectorRegister4f& b) noexcept
        {
            return ScalarVectorRegister4f(
                a.m_Lanes[0] >= b.m_Lanes[0] ? Detail::VectorMaskTrueFloat() : Detail::VectorMaskFalseFloat(),
                a.m_Lanes[1] >= b.m_Lanes[1] ? Detail::VectorMaskTrueFloat() : Detail::VectorMaskFalseFloat(),
                a.m_Lanes[2] >= b.m_Lanes[2] ? Detail::VectorMaskTrueFloat() : Detail::VectorMaskFalseFloat(),
                a.m_Lanes[3] >= b.m_Lanes[3] ? Detail::VectorMaskTrueFloat() : Detail::VectorMaskFalseFloat());
        }

        static constexpr ScalarVectorRegister4f CompareLess(const ScalarVectorRegister4f& a, const ScalarVectorRegister4f& b) noexcept
        {
            return ScalarVectorRegister4f(
                a.m_Lanes[0] < b.m_Lanes[0] ? Detail::VectorMaskTrueFloat() : Detail::VectorMaskFalseFloat(),
                a.m_Lanes[1] < b.m_Lanes[1] ? Detail::VectorMaskTrueFloat() : Detail::VectorMaskFalseFloat(),
                a.m_Lanes[2] < b.m_Lanes[2] ? Detail::VectorMaskTrueFloat() : Detail::VectorMaskFalseFloat(),
                a.m_Lanes[3] < b.m_Lanes[3] ? Detail::VectorMaskTrueFloat() : Detail::VectorMaskFalseFloat());
        }

        static constexpr ScalarVectorRegister4f CompareLessEqual(const ScalarVectorRegister4f& a, const ScalarVectorRegister4f& b) noexcept
        {
            return ScalarVectorRegister4f(
                a.m_Lanes[0] <= b.m_Lanes[0] ? Detail::VectorMaskTrueFloat() : Detail::VectorMaskFalseFloat(),
                a.m_Lanes[1] <= b.m_Lanes[1] ? Detail::VectorMaskTrueFloat() : Detail::VectorMaskFalseFloat(),
                a.m_Lanes[2] <= b.m_Lanes[2] ? Detail::VectorMaskTrueFloat() : Detail::VectorMaskFalseFloat(),
                a.m_Lanes[3] <= b.m_Lanes[3] ? Detail::VectorMaskTrueFloat() : Detail::VectorMaskFalseFloat());
        }

        static constexpr ScalarVectorRegister4f CompareEqual(const ScalarVectorRegister4f& a, const ScalarVectorRegister4f& b) noexcept
        {
            return ScalarVectorRegister4f(
                a.m_Lanes[0] == b.m_Lanes[0] ? Detail::VectorMaskTrueFloat() : Detail::VectorMaskFalseFloat(),
                a.m_Lanes[1] == b.m_Lanes[1] ? Detail::VectorMaskTrueFloat() : Detail::VectorMaskFalseFloat(),
                a.m_Lanes[2] == b.m_Lanes[2] ? Detail::VectorMaskTrueFloat() : Detail::VectorMaskFalseFloat(),
                a.m_Lanes[3] == b.m_Lanes[3] ? Detail::VectorMaskTrueFloat() : Detail::VectorMaskFalseFloat());
        }

        static constexpr ScalarVectorRegister4f CompareNotEqual(const ScalarVectorRegister4f& a, const ScalarVectorRegister4f& b) noexcept
        {
            return ScalarVectorRegister4f(
                a.m_Lanes[0] != b.m_Lanes[0] ? Detail::VectorMaskTrueFloat() : Detail::VectorMaskFalseFloat(),
                a.m_Lanes[1] != b.m_Lanes[1] ? Detail::VectorMaskTrueFloat() : Detail::VectorMaskFalseFloat(),
                a.m_Lanes[2] != b.m_Lanes[2] ? Detail::VectorMaskTrueFloat() : Detail::VectorMaskFalseFloat(),
                a.m_Lanes[3] != b.m_Lanes[3] ? Detail::VectorMaskTrueFloat() : Detail::VectorMaskFalseFloat());
        }

        static constexpr ScalarVectorRegister4f Select(
            const ScalarVectorRegister4f& mask,
            const ScalarVectorRegister4f& trueValue,
            const ScalarVectorRegister4f& falseValue) noexcept
        {
            return ScalarVectorRegister4f(
                Detail::VectorMaskLaneIsSet(mask.m_Lanes[0]) ? trueValue.m_Lanes[0] : falseValue.m_Lanes[0],
                Detail::VectorMaskLaneIsSet(mask.m_Lanes[1]) ? trueValue.m_Lanes[1] : falseValue.m_Lanes[1],
                Detail::VectorMaskLaneIsSet(mask.m_Lanes[2]) ? trueValue.m_Lanes[2] : falseValue.m_Lanes[2],
                Detail::VectorMaskLaneIsSet(mask.m_Lanes[3]) ? trueValue.m_Lanes[3] : falseValue.m_Lanes[3]);
        }

        static constexpr ScalarVectorRegister4f Cross3(const ScalarVectorRegister4f& a, const ScalarVectorRegister4f& b) noexcept
        {
            return ScalarVectorRegister4f(
                (a.m_Lanes[1] * b.m_Lanes[2]) - (a.m_Lanes[2] * b.m_Lanes[1]),
                (a.m_Lanes[2] * b.m_Lanes[0]) - (a.m_Lanes[0] * b.m_Lanes[2]),
                (a.m_Lanes[0] * b.m_Lanes[1]) - (a.m_Lanes[1] * b.m_Lanes[0]),
                0.0f);
        }

        static ScalarVectorRegister4f Normalize3(const ScalarVectorRegister4f& value) noexcept
        {
            const float lengthSquared = Dot3(value, value);
            if (Ant::Math::IsNearlyZero(lengthSquared, SmallNumber))
            {
                return ScalarVectorRegister4f();
            }

            const float inverseLength = 1.0f / PlatformMath::Sqrt(lengthSquared);
            return ScalarVectorRegister4f(
                value.m_Lanes[0] * inverseLength,
                value.m_Lanes[1] * inverseLength,
                value.m_Lanes[2] * inverseLength,
                0.0f);
        }

        static constexpr float Dot3(const ScalarVectorRegister4f& a, const ScalarVectorRegister4f& b) noexcept
        {
            return (a.m_Lanes[0] * b.m_Lanes[0])
                + (a.m_Lanes[1] * b.m_Lanes[1])
                + (a.m_Lanes[2] * b.m_Lanes[2]);
        }

        static constexpr float Dot4(const ScalarVectorRegister4f& a, const ScalarVectorRegister4f& b) noexcept
        {
            return Dot3(a, b) + (a.m_Lanes[3] * b.m_Lanes[3]);
        }

        friend constexpr ScalarVectorRegister4f operator+(const ScalarVectorRegister4f& a, const ScalarVectorRegister4f& b) noexcept
        {
            return ScalarVectorRegister4f(
                a.m_Lanes[0] + b.m_Lanes[0],
                a.m_Lanes[1] + b.m_Lanes[1],
                a.m_Lanes[2] + b.m_Lanes[2],
                a.m_Lanes[3] + b.m_Lanes[3]);
        }

        friend constexpr ScalarVectorRegister4f operator-(const ScalarVectorRegister4f& a, const ScalarVectorRegister4f& b) noexcept
        {
            return ScalarVectorRegister4f(
                a.m_Lanes[0] - b.m_Lanes[0],
                a.m_Lanes[1] - b.m_Lanes[1],
                a.m_Lanes[2] - b.m_Lanes[2],
                a.m_Lanes[3] - b.m_Lanes[3]);
        }

        friend constexpr ScalarVectorRegister4f operator*(const ScalarVectorRegister4f& a, const ScalarVectorRegister4f& b) noexcept
        {
            return ScalarVectorRegister4f(
                a.m_Lanes[0] * b.m_Lanes[0],
                a.m_Lanes[1] * b.m_Lanes[1],
                a.m_Lanes[2] * b.m_Lanes[2],
                a.m_Lanes[3] * b.m_Lanes[3]);
        }

        friend constexpr ScalarVectorRegister4f operator/(const ScalarVectorRegister4f& a, const ScalarVectorRegister4f& b) noexcept
        {
            return ScalarVectorRegister4f(
                a.m_Lanes[0] / b.m_Lanes[0],
                a.m_Lanes[1] / b.m_Lanes[1],
                a.m_Lanes[2] / b.m_Lanes[2],
                a.m_Lanes[3] / b.m_Lanes[3]);
        }

    private:
        std::array<float, 4> m_Lanes{ 0.0f, 0.0f, 0.0f, 0.0f };
    };

    class ScalarVectorRegister4d
    {
    public:
        constexpr ScalarVectorRegister4d() noexcept = default;

        constexpr ScalarVectorRegister4d(double x, double y, double z, double w) noexcept
            : m_Lanes{ x, y, z, w }
        {
        }

        static constexpr ScalarVectorRegister4d Make(double x, double y, double z, double w) noexcept
        {
            return ScalarVectorRegister4d(x, y, z, w);
        }

        static ScalarVectorRegister4d Load(const double* values) noexcept
        {
            return ScalarVectorRegister4d(values[0], values[1], values[2], values[3]);
        }

        static ScalarVectorRegister4d LoadAligned(const double* values) noexcept
        {
            return Load(values);
        }

        static constexpr ScalarVectorRegister4d Load1(const double* value) noexcept
        {
            return Replicate(*value);
        }

        static constexpr ScalarVectorRegister4d Load2(const double* values) noexcept
        {
            return ScalarVectorRegister4d(values[0], values[1], 0.0, 0.0);
        }

        static constexpr ScalarVectorRegister4d Load3(const double* values) noexcept
        {
            return ScalarVectorRegister4d(values[0], values[1], values[2], 0.0);
        }

        static constexpr ScalarVectorRegister4d Load3W1(const double* values) noexcept
        {
            return ScalarVectorRegister4d(values[0], values[1], values[2], 1.0);
        }

        static constexpr ScalarVectorRegister4d Replicate(double value) noexcept
        {
            return ScalarVectorRegister4d(value, value, value, value);
        }

        template <std::size_t X, std::size_t Y, std::size_t Z, std::size_t W>
        static constexpr ScalarVectorRegister4d Swizzle(const ScalarVectorRegister4d& value) noexcept
        {
            static_assert(X < 4 && Y < 4 && Z < 4 && W < 4);
            return ScalarVectorRegister4d(value.m_Lanes[X], value.m_Lanes[Y], value.m_Lanes[Z], value.m_Lanes[W]);
        }

        template <std::size_t AX, std::size_t AY, std::size_t BZ, std::size_t BW>
        static constexpr ScalarVectorRegister4d Shuffle(const ScalarVectorRegister4d& a, const ScalarVectorRegister4d& b) noexcept
        {
            static_assert(AX < 4 && AY < 4 && BZ < 4 && BW < 4);
            return ScalarVectorRegister4d(a.m_Lanes[AX], a.m_Lanes[AY], b.m_Lanes[BZ], b.m_Lanes[BW]);
        }

        constexpr double Lane(std::size_t index) const noexcept
        {
            return m_Lanes[index < 4 ? index : 0];
        }

        void Store(double* values) const noexcept
        {
            values[0] = m_Lanes[0];
            values[1] = m_Lanes[1];
            values[2] = m_Lanes[2];
            values[3] = m_Lanes[3];
        }

        ScalarVectorRegister4d Sqrt() const noexcept
        {
            return ScalarVectorRegister4d(
                std::sqrt(m_Lanes[0]),
                std::sqrt(m_Lanes[1]),
                std::sqrt(m_Lanes[2]),
                std::sqrt(m_Lanes[3]));
        }

        constexpr ScalarVectorRegister4d Reciprocal() const noexcept
        {
            return ScalarVectorRegister4d(
                1.0 / m_Lanes[0],
                1.0 / m_Lanes[1],
                1.0 / m_Lanes[2],
                1.0 / m_Lanes[3]);
        }

        ScalarVectorRegister4d ReciprocalSqrt() const noexcept
        {
            return ScalarVectorRegister4d(
                1.0 / std::sqrt(m_Lanes[0]),
                1.0 / std::sqrt(m_Lanes[1]),
                1.0 / std::sqrt(m_Lanes[2]),
                1.0 / std::sqrt(m_Lanes[3]));
        }

        static constexpr ScalarVectorRegister4d Min(const ScalarVectorRegister4d& a, const ScalarVectorRegister4d& b) noexcept
        {
            return ScalarVectorRegister4d(
                Ant::Math::Min(a.m_Lanes[0], b.m_Lanes[0]),
                Ant::Math::Min(a.m_Lanes[1], b.m_Lanes[1]),
                Ant::Math::Min(a.m_Lanes[2], b.m_Lanes[2]),
                Ant::Math::Min(a.m_Lanes[3], b.m_Lanes[3]));
        }

        static constexpr ScalarVectorRegister4d Max(const ScalarVectorRegister4d& a, const ScalarVectorRegister4d& b) noexcept
        {
            return ScalarVectorRegister4d(
                Ant::Math::Max(a.m_Lanes[0], b.m_Lanes[0]),
                Ant::Math::Max(a.m_Lanes[1], b.m_Lanes[1]),
                Ant::Math::Max(a.m_Lanes[2], b.m_Lanes[2]),
                Ant::Math::Max(a.m_Lanes[3], b.m_Lanes[3]));
        }

        static constexpr ScalarVectorRegister4d MultiplyAdd(
            const ScalarVectorRegister4d& a,
            const ScalarVectorRegister4d& b,
            const ScalarVectorRegister4d& c) noexcept
        {
            return (a * b) + c;
        }

        static constexpr ScalarVectorRegister4d CompareGreater(const ScalarVectorRegister4d& a, const ScalarVectorRegister4d& b) noexcept
        {
            return ScalarVectorRegister4d(
                a.m_Lanes[0] > b.m_Lanes[0] ? Detail::VectorMaskTrueDouble() : Detail::VectorMaskFalseDouble(),
                a.m_Lanes[1] > b.m_Lanes[1] ? Detail::VectorMaskTrueDouble() : Detail::VectorMaskFalseDouble(),
                a.m_Lanes[2] > b.m_Lanes[2] ? Detail::VectorMaskTrueDouble() : Detail::VectorMaskFalseDouble(),
                a.m_Lanes[3] > b.m_Lanes[3] ? Detail::VectorMaskTrueDouble() : Detail::VectorMaskFalseDouble());
        }

        static constexpr ScalarVectorRegister4d CompareGreaterEqual(const ScalarVectorRegister4d& a, const ScalarVectorRegister4d& b) noexcept
        {
            return ScalarVectorRegister4d(
                a.m_Lanes[0] >= b.m_Lanes[0] ? Detail::VectorMaskTrueDouble() : Detail::VectorMaskFalseDouble(),
                a.m_Lanes[1] >= b.m_Lanes[1] ? Detail::VectorMaskTrueDouble() : Detail::VectorMaskFalseDouble(),
                a.m_Lanes[2] >= b.m_Lanes[2] ? Detail::VectorMaskTrueDouble() : Detail::VectorMaskFalseDouble(),
                a.m_Lanes[3] >= b.m_Lanes[3] ? Detail::VectorMaskTrueDouble() : Detail::VectorMaskFalseDouble());
        }

        static constexpr ScalarVectorRegister4d CompareLess(const ScalarVectorRegister4d& a, const ScalarVectorRegister4d& b) noexcept
        {
            return ScalarVectorRegister4d(
                a.m_Lanes[0] < b.m_Lanes[0] ? Detail::VectorMaskTrueDouble() : Detail::VectorMaskFalseDouble(),
                a.m_Lanes[1] < b.m_Lanes[1] ? Detail::VectorMaskTrueDouble() : Detail::VectorMaskFalseDouble(),
                a.m_Lanes[2] < b.m_Lanes[2] ? Detail::VectorMaskTrueDouble() : Detail::VectorMaskFalseDouble(),
                a.m_Lanes[3] < b.m_Lanes[3] ? Detail::VectorMaskTrueDouble() : Detail::VectorMaskFalseDouble());
        }

        static constexpr ScalarVectorRegister4d CompareLessEqual(const ScalarVectorRegister4d& a, const ScalarVectorRegister4d& b) noexcept
        {
            return ScalarVectorRegister4d(
                a.m_Lanes[0] <= b.m_Lanes[0] ? Detail::VectorMaskTrueDouble() : Detail::VectorMaskFalseDouble(),
                a.m_Lanes[1] <= b.m_Lanes[1] ? Detail::VectorMaskTrueDouble() : Detail::VectorMaskFalseDouble(),
                a.m_Lanes[2] <= b.m_Lanes[2] ? Detail::VectorMaskTrueDouble() : Detail::VectorMaskFalseDouble(),
                a.m_Lanes[3] <= b.m_Lanes[3] ? Detail::VectorMaskTrueDouble() : Detail::VectorMaskFalseDouble());
        }

        static constexpr ScalarVectorRegister4d CompareEqual(const ScalarVectorRegister4d& a, const ScalarVectorRegister4d& b) noexcept
        {
            return ScalarVectorRegister4d(
                a.m_Lanes[0] == b.m_Lanes[0] ? Detail::VectorMaskTrueDouble() : Detail::VectorMaskFalseDouble(),
                a.m_Lanes[1] == b.m_Lanes[1] ? Detail::VectorMaskTrueDouble() : Detail::VectorMaskFalseDouble(),
                a.m_Lanes[2] == b.m_Lanes[2] ? Detail::VectorMaskTrueDouble() : Detail::VectorMaskFalseDouble(),
                a.m_Lanes[3] == b.m_Lanes[3] ? Detail::VectorMaskTrueDouble() : Detail::VectorMaskFalseDouble());
        }

        static constexpr ScalarVectorRegister4d CompareNotEqual(const ScalarVectorRegister4d& a, const ScalarVectorRegister4d& b) noexcept
        {
            return ScalarVectorRegister4d(
                a.m_Lanes[0] != b.m_Lanes[0] ? Detail::VectorMaskTrueDouble() : Detail::VectorMaskFalseDouble(),
                a.m_Lanes[1] != b.m_Lanes[1] ? Detail::VectorMaskTrueDouble() : Detail::VectorMaskFalseDouble(),
                a.m_Lanes[2] != b.m_Lanes[2] ? Detail::VectorMaskTrueDouble() : Detail::VectorMaskFalseDouble(),
                a.m_Lanes[3] != b.m_Lanes[3] ? Detail::VectorMaskTrueDouble() : Detail::VectorMaskFalseDouble());
        }

        static constexpr ScalarVectorRegister4d Select(
            const ScalarVectorRegister4d& mask,
            const ScalarVectorRegister4d& trueValue,
            const ScalarVectorRegister4d& falseValue) noexcept
        {
            return ScalarVectorRegister4d(
                Detail::VectorMaskLaneIsSet(mask.m_Lanes[0]) ? trueValue.m_Lanes[0] : falseValue.m_Lanes[0],
                Detail::VectorMaskLaneIsSet(mask.m_Lanes[1]) ? trueValue.m_Lanes[1] : falseValue.m_Lanes[1],
                Detail::VectorMaskLaneIsSet(mask.m_Lanes[2]) ? trueValue.m_Lanes[2] : falseValue.m_Lanes[2],
                Detail::VectorMaskLaneIsSet(mask.m_Lanes[3]) ? trueValue.m_Lanes[3] : falseValue.m_Lanes[3]);
        }

        static constexpr ScalarVectorRegister4d Cross3(const ScalarVectorRegister4d& a, const ScalarVectorRegister4d& b) noexcept
        {
            return ScalarVectorRegister4d(
                (a.m_Lanes[1] * b.m_Lanes[2]) - (a.m_Lanes[2] * b.m_Lanes[1]),
                (a.m_Lanes[2] * b.m_Lanes[0]) - (a.m_Lanes[0] * b.m_Lanes[2]),
                (a.m_Lanes[0] * b.m_Lanes[1]) - (a.m_Lanes[1] * b.m_Lanes[0]),
                0.0);
        }

        static ScalarVectorRegister4d Normalize3(const ScalarVectorRegister4d& value) noexcept
        {
            const double lengthSquared = Dot3(value, value);
            if (std::abs(lengthSquared) <= static_cast<double>(SmallNumber))
            {
                return ScalarVectorRegister4d();
            }

            const double inverseLength = 1.0 / std::sqrt(lengthSquared);
            return ScalarVectorRegister4d(
                value.m_Lanes[0] * inverseLength,
                value.m_Lanes[1] * inverseLength,
                value.m_Lanes[2] * inverseLength,
                0.0);
        }

        static constexpr double Dot3(const ScalarVectorRegister4d& a, const ScalarVectorRegister4d& b) noexcept
        {
            return (a.m_Lanes[0] * b.m_Lanes[0])
                + (a.m_Lanes[1] * b.m_Lanes[1])
                + (a.m_Lanes[2] * b.m_Lanes[2]);
        }

        static constexpr double Dot4(const ScalarVectorRegister4d& a, const ScalarVectorRegister4d& b) noexcept
        {
            return Dot3(a, b) + (a.m_Lanes[3] * b.m_Lanes[3]);
        }

        friend constexpr ScalarVectorRegister4d operator+(const ScalarVectorRegister4d& a, const ScalarVectorRegister4d& b) noexcept
        {
            return ScalarVectorRegister4d(
                a.m_Lanes[0] + b.m_Lanes[0],
                a.m_Lanes[1] + b.m_Lanes[1],
                a.m_Lanes[2] + b.m_Lanes[2],
                a.m_Lanes[3] + b.m_Lanes[3]);
        }

        friend constexpr ScalarVectorRegister4d operator-(const ScalarVectorRegister4d& a, const ScalarVectorRegister4d& b) noexcept
        {
            return ScalarVectorRegister4d(
                a.m_Lanes[0] - b.m_Lanes[0],
                a.m_Lanes[1] - b.m_Lanes[1],
                a.m_Lanes[2] - b.m_Lanes[2],
                a.m_Lanes[3] - b.m_Lanes[3]);
        }

        friend constexpr ScalarVectorRegister4d operator*(const ScalarVectorRegister4d& a, const ScalarVectorRegister4d& b) noexcept
        {
            return ScalarVectorRegister4d(
                a.m_Lanes[0] * b.m_Lanes[0],
                a.m_Lanes[1] * b.m_Lanes[1],
                a.m_Lanes[2] * b.m_Lanes[2],
                a.m_Lanes[3] * b.m_Lanes[3]);
        }

        friend constexpr ScalarVectorRegister4d operator/(const ScalarVectorRegister4d& a, const ScalarVectorRegister4d& b) noexcept
        {
            return ScalarVectorRegister4d(
                a.m_Lanes[0] / b.m_Lanes[0],
                a.m_Lanes[1] / b.m_Lanes[1],
                a.m_Lanes[2] / b.m_Lanes[2],
                a.m_Lanes[3] / b.m_Lanes[3]);
        }

    private:
        std::array<double, 4> m_Lanes{ 0.0, 0.0, 0.0, 0.0 };
    };

    class ScalarVectorRegister4i
    {
    public:
        constexpr ScalarVectorRegister4i() noexcept = default;

        constexpr ScalarVectorRegister4i(std::int32_t x, std::int32_t y, std::int32_t z, std::int32_t w) noexcept
            : m_Lanes{ x, y, z, w }
        {
        }

        static constexpr ScalarVectorRegister4i Make(std::int32_t x, std::int32_t y, std::int32_t z, std::int32_t w) noexcept
        {
            return ScalarVectorRegister4i(x, y, z, w);
        }

        static ScalarVectorRegister4i Load(const std::int32_t* values) noexcept
        {
            return ScalarVectorRegister4i(values[0], values[1], values[2], values[3]);
        }

        static ScalarVectorRegister4i LoadAligned(const std::int32_t* values) noexcept
        {
            return Load(values);
        }

        static constexpr ScalarVectorRegister4i Load1(const std::int32_t* value) noexcept
        {
            return Replicate(*value);
        }

        static constexpr ScalarVectorRegister4i Load2(const std::int32_t* values) noexcept
        {
            return ScalarVectorRegister4i(values[0], values[1], 0, 0);
        }

        static constexpr ScalarVectorRegister4i Load3(const std::int32_t* values) noexcept
        {
            return ScalarVectorRegister4i(values[0], values[1], values[2], 0);
        }

        static constexpr ScalarVectorRegister4i Load3W1(const std::int32_t* values) noexcept
        {
            return ScalarVectorRegister4i(values[0], values[1], values[2], 1);
        }

        static constexpr ScalarVectorRegister4i Replicate(std::int32_t value) noexcept
        {
            return ScalarVectorRegister4i(value, value, value, value);
        }

        template <std::size_t X, std::size_t Y, std::size_t Z, std::size_t W>
        static constexpr ScalarVectorRegister4i Swizzle(const ScalarVectorRegister4i& value) noexcept
        {
            static_assert(X < 4 && Y < 4 && Z < 4 && W < 4);
            return ScalarVectorRegister4i(value.m_Lanes[X], value.m_Lanes[Y], value.m_Lanes[Z], value.m_Lanes[W]);
        }

        template <std::size_t AX, std::size_t AY, std::size_t BZ, std::size_t BW>
        static constexpr ScalarVectorRegister4i Shuffle(const ScalarVectorRegister4i& a, const ScalarVectorRegister4i& b) noexcept
        {
            static_assert(AX < 4 && AY < 4 && BZ < 4 && BW < 4);
            return ScalarVectorRegister4i(a.m_Lanes[AX], a.m_Lanes[AY], b.m_Lanes[BZ], b.m_Lanes[BW]);
        }

        constexpr std::int32_t Lane(std::size_t index) const noexcept
        {
            return m_Lanes[index < 4 ? index : 0];
        }

        void Store(std::int32_t* values) const noexcept
        {
            values[0] = m_Lanes[0];
            values[1] = m_Lanes[1];
            values[2] = m_Lanes[2];
            values[3] = m_Lanes[3];
        }

        static constexpr ScalarVectorRegister4i Min(const ScalarVectorRegister4i& a, const ScalarVectorRegister4i& b) noexcept
        {
            return ScalarVectorRegister4i(
                a.m_Lanes[0] < b.m_Lanes[0] ? a.m_Lanes[0] : b.m_Lanes[0],
                a.m_Lanes[1] < b.m_Lanes[1] ? a.m_Lanes[1] : b.m_Lanes[1],
                a.m_Lanes[2] < b.m_Lanes[2] ? a.m_Lanes[2] : b.m_Lanes[2],
                a.m_Lanes[3] < b.m_Lanes[3] ? a.m_Lanes[3] : b.m_Lanes[3]);
        }

        static constexpr ScalarVectorRegister4i Max(const ScalarVectorRegister4i& a, const ScalarVectorRegister4i& b) noexcept
        {
            return ScalarVectorRegister4i(
                a.m_Lanes[0] > b.m_Lanes[0] ? a.m_Lanes[0] : b.m_Lanes[0],
                a.m_Lanes[1] > b.m_Lanes[1] ? a.m_Lanes[1] : b.m_Lanes[1],
                a.m_Lanes[2] > b.m_Lanes[2] ? a.m_Lanes[2] : b.m_Lanes[2],
                a.m_Lanes[3] > b.m_Lanes[3] ? a.m_Lanes[3] : b.m_Lanes[3]);
        }

        static constexpr ScalarVectorRegister4i And(const ScalarVectorRegister4i& a, const ScalarVectorRegister4i& b) noexcept
        {
            return ScalarVectorRegister4i(
                a.m_Lanes[0] & b.m_Lanes[0],
                a.m_Lanes[1] & b.m_Lanes[1],
                a.m_Lanes[2] & b.m_Lanes[2],
                a.m_Lanes[3] & b.m_Lanes[3]);
        }

        static constexpr ScalarVectorRegister4i Or(const ScalarVectorRegister4i& a, const ScalarVectorRegister4i& b) noexcept
        {
            return ScalarVectorRegister4i(
                a.m_Lanes[0] | b.m_Lanes[0],
                a.m_Lanes[1] | b.m_Lanes[1],
                a.m_Lanes[2] | b.m_Lanes[2],
                a.m_Lanes[3] | b.m_Lanes[3]);
        }

        static constexpr ScalarVectorRegister4i Xor(const ScalarVectorRegister4i& a, const ScalarVectorRegister4i& b) noexcept
        {
            return ScalarVectorRegister4i(
                a.m_Lanes[0] ^ b.m_Lanes[0],
                a.m_Lanes[1] ^ b.m_Lanes[1],
                a.m_Lanes[2] ^ b.m_Lanes[2],
                a.m_Lanes[3] ^ b.m_Lanes[3]);
        }

        static constexpr ScalarVectorRegister4i AndNot(const ScalarVectorRegister4i& a, const ScalarVectorRegister4i& b) noexcept
        {
            return ScalarVectorRegister4i(
                (~a.m_Lanes[0]) & b.m_Lanes[0],
                (~a.m_Lanes[1]) & b.m_Lanes[1],
                (~a.m_Lanes[2]) & b.m_Lanes[2],
                (~a.m_Lanes[3]) & b.m_Lanes[3]);
        }

        static constexpr ScalarVectorRegister4i CompareEqual(const ScalarVectorRegister4i& a, const ScalarVectorRegister4i& b) noexcept
        {
            return ScalarVectorRegister4i(
                a.m_Lanes[0] == b.m_Lanes[0] ? -1 : 0,
                a.m_Lanes[1] == b.m_Lanes[1] ? -1 : 0,
                a.m_Lanes[2] == b.m_Lanes[2] ? -1 : 0,
                a.m_Lanes[3] == b.m_Lanes[3] ? -1 : 0);
        }

        static constexpr ScalarVectorRegister4i CompareGreater(const ScalarVectorRegister4i& a, const ScalarVectorRegister4i& b) noexcept
        {
            return ScalarVectorRegister4i(
                a.m_Lanes[0] > b.m_Lanes[0] ? -1 : 0,
                a.m_Lanes[1] > b.m_Lanes[1] ? -1 : 0,
                a.m_Lanes[2] > b.m_Lanes[2] ? -1 : 0,
                a.m_Lanes[3] > b.m_Lanes[3] ? -1 : 0);
        }

        static constexpr ScalarVectorRegister4i Select(
            const ScalarVectorRegister4i& mask,
            const ScalarVectorRegister4i& trueValue,
            const ScalarVectorRegister4i& falseValue) noexcept
        {
            return ScalarVectorRegister4i(
                mask.m_Lanes[0] != 0 ? trueValue.m_Lanes[0] : falseValue.m_Lanes[0],
                mask.m_Lanes[1] != 0 ? trueValue.m_Lanes[1] : falseValue.m_Lanes[1],
                mask.m_Lanes[2] != 0 ? trueValue.m_Lanes[2] : falseValue.m_Lanes[2],
                mask.m_Lanes[3] != 0 ? trueValue.m_Lanes[3] : falseValue.m_Lanes[3]);
        }

        friend constexpr ScalarVectorRegister4i operator+(const ScalarVectorRegister4i& a, const ScalarVectorRegister4i& b) noexcept
        {
            return ScalarVectorRegister4i(
                a.m_Lanes[0] + b.m_Lanes[0],
                a.m_Lanes[1] + b.m_Lanes[1],
                a.m_Lanes[2] + b.m_Lanes[2],
                a.m_Lanes[3] + b.m_Lanes[3]);
        }

        friend constexpr ScalarVectorRegister4i operator-(const ScalarVectorRegister4i& a, const ScalarVectorRegister4i& b) noexcept
        {
            return ScalarVectorRegister4i(
                a.m_Lanes[0] - b.m_Lanes[0],
                a.m_Lanes[1] - b.m_Lanes[1],
                a.m_Lanes[2] - b.m_Lanes[2],
                a.m_Lanes[3] - b.m_Lanes[3]);
        }

        friend constexpr ScalarVectorRegister4i operator*(const ScalarVectorRegister4i& a, const ScalarVectorRegister4i& b) noexcept
        {
            return ScalarVectorRegister4i(
                a.m_Lanes[0] * b.m_Lanes[0],
                a.m_Lanes[1] * b.m_Lanes[1],
                a.m_Lanes[2] * b.m_Lanes[2],
                a.m_Lanes[3] * b.m_Lanes[3]);
        }

    private:
        std::array<std::int32_t, 4> m_Lanes{ 0, 0, 0, 0 };
    };

#if ANT_MATH_SIMD_HAS_SSE2
    class Sse2VectorRegister4f
    {
    public:
        Sse2VectorRegister4f() noexcept
            : m_Value(_mm_setzero_ps())
        {
        }

        explicit Sse2VectorRegister4f(__m128 value) noexcept
            : m_Value(value)
        {
        }

        static Sse2VectorRegister4f Make(float x, float y, float z, float w) noexcept
        {
            return Sse2VectorRegister4f(_mm_set_ps(w, z, y, x));
        }

        static Sse2VectorRegister4f Load(const float* values) noexcept
        {
            return Sse2VectorRegister4f(_mm_loadu_ps(values));
        }

        static Sse2VectorRegister4f LoadAligned(const float* values) noexcept
        {
            return Sse2VectorRegister4f(_mm_load_ps(values));
        }

        static Sse2VectorRegister4f Load1(const float* value) noexcept
        {
            return Replicate(*value);
        }

        static Sse2VectorRegister4f Load2(const float* values) noexcept
        {
            return Sse2VectorRegister4f(_mm_set_ps(0.0f, 0.0f, values[1], values[0]));
        }

        static Sse2VectorRegister4f Load3(const float* values) noexcept
        {
            return Sse2VectorRegister4f(_mm_set_ps(0.0f, values[2], values[1], values[0]));
        }

        static Sse2VectorRegister4f Load3W1(const float* values) noexcept
        {
            return Sse2VectorRegister4f(_mm_set_ps(1.0f, values[2], values[1], values[0]));
        }

        static Sse2VectorRegister4f Replicate(float value) noexcept
        {
            return Sse2VectorRegister4f(_mm_set1_ps(value));
        }

        template <std::size_t X, std::size_t Y, std::size_t Z, std::size_t W>
        static Sse2VectorRegister4f Swizzle(const Sse2VectorRegister4f& value) noexcept
        {
            static_assert(X < 4 && Y < 4 && Z < 4 && W < 4);
            return Sse2VectorRegister4f(_mm_shuffle_ps(value.m_Value, value.m_Value, _MM_SHUFFLE(W, Z, Y, X)));
        }

        template <std::size_t AX, std::size_t AY, std::size_t BZ, std::size_t BW>
        static Sse2VectorRegister4f Shuffle(const Sse2VectorRegister4f& a, const Sse2VectorRegister4f& b) noexcept
        {
            static_assert(AX < 4 && AY < 4 && BZ < 4 && BW < 4);
            return Sse2VectorRegister4f(_mm_shuffle_ps(a.m_Value, b.m_Value, _MM_SHUFFLE(BW, BZ, AY, AX)));
        }

        float Lane(std::size_t index) const noexcept
        {
            alignas(16) float lanes[4]{};
            Store(lanes);
            return lanes[index < 4 ? index : 0];
        }

        void Store(float* values) const noexcept
        {
            _mm_storeu_ps(values, m_Value);
        }

        Sse2VectorRegister4f Sqrt() const noexcept
        {
            return Sse2VectorRegister4f(_mm_sqrt_ps(m_Value));
        }

        Sse2VectorRegister4f Reciprocal() const noexcept
        {
            return Sse2VectorRegister4f(_mm_div_ps(_mm_set1_ps(1.0f), m_Value));
        }

        Sse2VectorRegister4f ReciprocalSqrt() const noexcept
        {
            return Sse2VectorRegister4f(_mm_div_ps(_mm_set1_ps(1.0f), _mm_sqrt_ps(m_Value)));
        }

        static Sse2VectorRegister4f Min(const Sse2VectorRegister4f& a, const Sse2VectorRegister4f& b) noexcept
        {
            return Sse2VectorRegister4f(_mm_min_ps(a.m_Value, b.m_Value));
        }

        static Sse2VectorRegister4f Max(const Sse2VectorRegister4f& a, const Sse2VectorRegister4f& b) noexcept
        {
            return Sse2VectorRegister4f(_mm_max_ps(a.m_Value, b.m_Value));
        }

        static Sse2VectorRegister4f MultiplyAdd(
            const Sse2VectorRegister4f& a,
            const Sse2VectorRegister4f& b,
            const Sse2VectorRegister4f& c) noexcept
        {
            return Sse2VectorRegister4f(_mm_add_ps(_mm_mul_ps(a.m_Value, b.m_Value), c.m_Value));
        }

        static Sse2VectorRegister4f And(const Sse2VectorRegister4f& a, const Sse2VectorRegister4f& b) noexcept
        {
            return Sse2VectorRegister4f(_mm_and_ps(a.m_Value, b.m_Value));
        }

        static Sse2VectorRegister4f Or(const Sse2VectorRegister4f& a, const Sse2VectorRegister4f& b) noexcept
        {
            return Sse2VectorRegister4f(_mm_or_ps(a.m_Value, b.m_Value));
        }

        static Sse2VectorRegister4f Xor(const Sse2VectorRegister4f& a, const Sse2VectorRegister4f& b) noexcept
        {
            return Sse2VectorRegister4f(_mm_xor_ps(a.m_Value, b.m_Value));
        }

        static Sse2VectorRegister4f AndNot(const Sse2VectorRegister4f& a, const Sse2VectorRegister4f& b) noexcept
        {
            return Sse2VectorRegister4f(_mm_andnot_ps(a.m_Value, b.m_Value));
        }

        static Sse2VectorRegister4f CompareGreater(const Sse2VectorRegister4f& a, const Sse2VectorRegister4f& b) noexcept
        {
            return Sse2VectorRegister4f(_mm_cmpgt_ps(a.m_Value, b.m_Value));
        }

        static Sse2VectorRegister4f CompareGreaterEqual(const Sse2VectorRegister4f& a, const Sse2VectorRegister4f& b) noexcept
        {
            return Sse2VectorRegister4f(_mm_cmpge_ps(a.m_Value, b.m_Value));
        }

        static Sse2VectorRegister4f CompareLess(const Sse2VectorRegister4f& a, const Sse2VectorRegister4f& b) noexcept
        {
            return Sse2VectorRegister4f(_mm_cmplt_ps(a.m_Value, b.m_Value));
        }

        static Sse2VectorRegister4f CompareLessEqual(const Sse2VectorRegister4f& a, const Sse2VectorRegister4f& b) noexcept
        {
            return Sse2VectorRegister4f(_mm_cmple_ps(a.m_Value, b.m_Value));
        }

        static Sse2VectorRegister4f CompareEqual(const Sse2VectorRegister4f& a, const Sse2VectorRegister4f& b) noexcept
        {
            return Sse2VectorRegister4f(_mm_cmpeq_ps(a.m_Value, b.m_Value));
        }

        static Sse2VectorRegister4f CompareNotEqual(const Sse2VectorRegister4f& a, const Sse2VectorRegister4f& b) noexcept
        {
            return Sse2VectorRegister4f(_mm_cmpneq_ps(a.m_Value, b.m_Value));
        }

        static Sse2VectorRegister4f Select(
            const Sse2VectorRegister4f& mask,
            const Sse2VectorRegister4f& trueValue,
            const Sse2VectorRegister4f& falseValue) noexcept
        {
            return Sse2VectorRegister4f(_mm_or_ps(
                _mm_and_ps(mask.m_Value, trueValue.m_Value),
                _mm_andnot_ps(mask.m_Value, falseValue.m_Value)));
        }

        static Sse2VectorRegister4f Cross3(const Sse2VectorRegister4f& a, const Sse2VectorRegister4f& b) noexcept
        {
            alignas(16) float aLanes[4]{};
            alignas(16) float bLanes[4]{};
            a.Store(aLanes);
            b.Store(bLanes);
            return Make(
                (aLanes[1] * bLanes[2]) - (aLanes[2] * bLanes[1]),
                (aLanes[2] * bLanes[0]) - (aLanes[0] * bLanes[2]),
                (aLanes[0] * bLanes[1]) - (aLanes[1] * bLanes[0]),
                0.0f);
        }

        static Sse2VectorRegister4f Normalize3(const Sse2VectorRegister4f& value) noexcept
        {
            alignas(16) float lanes[4]{};
            value.Store(lanes);
            const float lengthSquared = (lanes[0] * lanes[0]) + (lanes[1] * lanes[1]) + (lanes[2] * lanes[2]);
            if (Ant::Math::IsNearlyZero(lengthSquared, SmallNumber))
            {
                return Sse2VectorRegister4f();
            }

            const float inverseLength = 1.0f / PlatformMath::Sqrt(lengthSquared);
            return Make(lanes[0] * inverseLength, lanes[1] * inverseLength, lanes[2] * inverseLength, 0.0f);
        }

        static float Dot3(const Sse2VectorRegister4f& a, const Sse2VectorRegister4f& b) noexcept
        {
            alignas(16) float lanes[4]{};
            (a * b).Store(lanes);
            return lanes[0] + lanes[1] + lanes[2];
        }

        static float Dot4(const Sse2VectorRegister4f& a, const Sse2VectorRegister4f& b) noexcept
        {
            alignas(16) float lanes[4]{};
            (a * b).Store(lanes);
            return lanes[0] + lanes[1] + lanes[2] + lanes[3];
        }

        friend Sse2VectorRegister4f operator+(const Sse2VectorRegister4f& a, const Sse2VectorRegister4f& b) noexcept
        {
            return Sse2VectorRegister4f(_mm_add_ps(a.m_Value, b.m_Value));
        }

        friend Sse2VectorRegister4f operator-(const Sse2VectorRegister4f& a, const Sse2VectorRegister4f& b) noexcept
        {
            return Sse2VectorRegister4f(_mm_sub_ps(a.m_Value, b.m_Value));
        }

        friend Sse2VectorRegister4f operator*(const Sse2VectorRegister4f& a, const Sse2VectorRegister4f& b) noexcept
        {
            return Sse2VectorRegister4f(_mm_mul_ps(a.m_Value, b.m_Value));
        }

        friend Sse2VectorRegister4f operator/(const Sse2VectorRegister4f& a, const Sse2VectorRegister4f& b) noexcept
        {
            return Sse2VectorRegister4f(_mm_div_ps(a.m_Value, b.m_Value));
        }

    private:
        __m128 m_Value;
    };

    using VectorRegister4f = Sse2VectorRegister4f;
#else
    using VectorRegister4f = ScalarVectorRegister4f;
#endif

    using VectorRegister4d = ScalarVectorRegister4d;
    using VectorRegister4i = ScalarVectorRegister4i;

    inline constexpr VectorRegisterBackend GetVectorRegisterBackend() noexcept
    {
#if ANT_MATH_SIMD_HAS_SSE2
        return VectorRegisterBackend::Sse2;
#elif ANT_MATH_SIMD_HAS_NEON
        return VectorRegisterBackend::NeonScalar;
#else
        return VectorRegisterBackend::Scalar;
#endif
    }

    inline constexpr const char* GetVectorRegisterBackendName() noexcept
    {
#if ANT_MATH_SIMD_HAS_SSE2
        return "SSE2";
#elif ANT_MATH_SIMD_HAS_NEON
        return "NEON-Scalar";
#else
        return "Scalar";
#endif
    }
}
