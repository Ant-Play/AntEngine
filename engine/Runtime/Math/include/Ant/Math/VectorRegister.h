#pragma once

#include <Ant/Math/PlatformMath.h>

#include <array>
#include <cmath>
#include <cstddef>

#if defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
    #define ANT_MATH_VECTOR_REGISTER_HAS_SSE2 1
    #include <xmmintrin.h>
#else
    #define ANT_MATH_VECTOR_REGISTER_HAS_SSE2 0
#endif

namespace Ant::Math
{
    enum class VectorRegisterBackend
    {
        Scalar,
        Sse2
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

        static constexpr ScalarVectorRegister4f CompareGreater(const ScalarVectorRegister4f& a, const ScalarVectorRegister4f& b) noexcept
        {
            return ScalarVectorRegister4f(
                a.m_Lanes[0] > b.m_Lanes[0] ? 1.0f : 0.0f,
                a.m_Lanes[1] > b.m_Lanes[1] ? 1.0f : 0.0f,
                a.m_Lanes[2] > b.m_Lanes[2] ? 1.0f : 0.0f,
                a.m_Lanes[3] > b.m_Lanes[3] ? 1.0f : 0.0f);
        }

        static constexpr ScalarVectorRegister4f CompareGreaterEqual(const ScalarVectorRegister4f& a, const ScalarVectorRegister4f& b) noexcept
        {
            return ScalarVectorRegister4f(
                a.m_Lanes[0] >= b.m_Lanes[0] ? 1.0f : 0.0f,
                a.m_Lanes[1] >= b.m_Lanes[1] ? 1.0f : 0.0f,
                a.m_Lanes[2] >= b.m_Lanes[2] ? 1.0f : 0.0f,
                a.m_Lanes[3] >= b.m_Lanes[3] ? 1.0f : 0.0f);
        }

        static constexpr ScalarVectorRegister4f CompareLess(const ScalarVectorRegister4f& a, const ScalarVectorRegister4f& b) noexcept
        {
            return ScalarVectorRegister4f(
                a.m_Lanes[0] < b.m_Lanes[0] ? 1.0f : 0.0f,
                a.m_Lanes[1] < b.m_Lanes[1] ? 1.0f : 0.0f,
                a.m_Lanes[2] < b.m_Lanes[2] ? 1.0f : 0.0f,
                a.m_Lanes[3] < b.m_Lanes[3] ? 1.0f : 0.0f);
        }

        static constexpr ScalarVectorRegister4f CompareEqual(const ScalarVectorRegister4f& a, const ScalarVectorRegister4f& b) noexcept
        {
            return ScalarVectorRegister4f(
                a.m_Lanes[0] == b.m_Lanes[0] ? 1.0f : 0.0f,
                a.m_Lanes[1] == b.m_Lanes[1] ? 1.0f : 0.0f,
                a.m_Lanes[2] == b.m_Lanes[2] ? 1.0f : 0.0f,
                a.m_Lanes[3] == b.m_Lanes[3] ? 1.0f : 0.0f);
        }

        static constexpr ScalarVectorRegister4f Select(
            const ScalarVectorRegister4f& mask,
            const ScalarVectorRegister4f& trueValue,
            const ScalarVectorRegister4f& falseValue) noexcept
        {
            return ScalarVectorRegister4f(
                mask.m_Lanes[0] != 0.0f ? trueValue.m_Lanes[0] : falseValue.m_Lanes[0],
                mask.m_Lanes[1] != 0.0f ? trueValue.m_Lanes[1] : falseValue.m_Lanes[1],
                mask.m_Lanes[2] != 0.0f ? trueValue.m_Lanes[2] : falseValue.m_Lanes[2],
                mask.m_Lanes[3] != 0.0f ? trueValue.m_Lanes[3] : falseValue.m_Lanes[3]);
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

#if ANT_MATH_VECTOR_REGISTER_HAS_SSE2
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

        static Sse2VectorRegister4f CompareGreater(const Sse2VectorRegister4f& a, const Sse2VectorRegister4f& b) noexcept
        {
            alignas(16) float aLanes[4]{};
            alignas(16) float bLanes[4]{};
            a.Store(aLanes);
            b.Store(bLanes);
            return Make(
                aLanes[0] > bLanes[0] ? 1.0f : 0.0f,
                aLanes[1] > bLanes[1] ? 1.0f : 0.0f,
                aLanes[2] > bLanes[2] ? 1.0f : 0.0f,
                aLanes[3] > bLanes[3] ? 1.0f : 0.0f);
        }

        static Sse2VectorRegister4f CompareGreaterEqual(const Sse2VectorRegister4f& a, const Sse2VectorRegister4f& b) noexcept
        {
            alignas(16) float aLanes[4]{};
            alignas(16) float bLanes[4]{};
            a.Store(aLanes);
            b.Store(bLanes);
            return Make(
                aLanes[0] >= bLanes[0] ? 1.0f : 0.0f,
                aLanes[1] >= bLanes[1] ? 1.0f : 0.0f,
                aLanes[2] >= bLanes[2] ? 1.0f : 0.0f,
                aLanes[3] >= bLanes[3] ? 1.0f : 0.0f);
        }

        static Sse2VectorRegister4f CompareLess(const Sse2VectorRegister4f& a, const Sse2VectorRegister4f& b) noexcept
        {
            alignas(16) float aLanes[4]{};
            alignas(16) float bLanes[4]{};
            a.Store(aLanes);
            b.Store(bLanes);
            return Make(
                aLanes[0] < bLanes[0] ? 1.0f : 0.0f,
                aLanes[1] < bLanes[1] ? 1.0f : 0.0f,
                aLanes[2] < bLanes[2] ? 1.0f : 0.0f,
                aLanes[3] < bLanes[3] ? 1.0f : 0.0f);
        }

        static Sse2VectorRegister4f CompareEqual(const Sse2VectorRegister4f& a, const Sse2VectorRegister4f& b) noexcept
        {
            alignas(16) float aLanes[4]{};
            alignas(16) float bLanes[4]{};
            a.Store(aLanes);
            b.Store(bLanes);
            return Make(
                aLanes[0] == bLanes[0] ? 1.0f : 0.0f,
                aLanes[1] == bLanes[1] ? 1.0f : 0.0f,
                aLanes[2] == bLanes[2] ? 1.0f : 0.0f,
                aLanes[3] == bLanes[3] ? 1.0f : 0.0f);
        }

        static Sse2VectorRegister4f Select(
            const Sse2VectorRegister4f& mask,
            const Sse2VectorRegister4f& trueValue,
            const Sse2VectorRegister4f& falseValue) noexcept
        {
            alignas(16) float maskLanes[4]{};
            alignas(16) float trueLanes[4]{};
            alignas(16) float falseLanes[4]{};
            mask.Store(maskLanes);
            trueValue.Store(trueLanes);
            falseValue.Store(falseLanes);
            return Make(
                maskLanes[0] != 0.0f ? trueLanes[0] : falseLanes[0],
                maskLanes[1] != 0.0f ? trueLanes[1] : falseLanes[1],
                maskLanes[2] != 0.0f ? trueLanes[2] : falseLanes[2],
                maskLanes[3] != 0.0f ? trueLanes[3] : falseLanes[3]);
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

    inline constexpr VectorRegisterBackend GetVectorRegisterBackend() noexcept
    {
#if ANT_MATH_VECTOR_REGISTER_HAS_SSE2
        return VectorRegisterBackend::Sse2;
#else
        return VectorRegisterBackend::Scalar;
#endif
    }

    inline constexpr const char* GetVectorRegisterBackendName() noexcept
    {
#if ANT_MATH_VECTOR_REGISTER_HAS_SSE2
        return "SSE2";
#else
        return "Scalar";
#endif
    }
}

#undef ANT_MATH_VECTOR_REGISTER_HAS_SSE2
