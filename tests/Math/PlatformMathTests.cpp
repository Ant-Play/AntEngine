#include <Ant/Math/PlatformMath.h>
#include <Ant/Math/SimdDetection.h>
#include <Ant/Math/VectorRegister.h>

#include <catch_amalgamated.hpp>

#include <cmath>
#include <cstdint>
#include <limits>

TEST_CASE("PlatformMath wraps scalar transcendental operations", "[Math][PlatformMath]")
{
    float sinValue = 0.0f;
    float cosValue = 0.0f;
    Ant::Math::PlatformMath::SinCos(0.5f, sinValue, cosValue);

    CHECK(Ant::Math::PlatformMath::Sin(Ant::Math::HalfPi) == Catch::Approx(1.0f));
    CHECK(Ant::Math::PlatformMath::Cos(Ant::Math::Pi) == Catch::Approx(-1.0f));
    CHECK(sinValue == Catch::Approx(std::sin(0.5f)));
    CHECK(cosValue == Catch::Approx(std::cos(0.5f)));
    CHECK(Ant::Math::PlatformMath::Tan(0.0f) == Catch::Approx(0.0f));
    CHECK(Ant::Math::PlatformMath::Atan2(1.0f, 0.0f) == Catch::Approx(Ant::Math::HalfPi));
    CHECK(Ant::Math::PlatformMath::Sqrt(25.0f) == Catch::Approx(5.0f));
    CHECK(Ant::Math::PlatformMath::InvSqrt(25.0f) == Catch::Approx(0.2f));
    CHECK(Ant::Math::PlatformMath::Pow(2.0f, 5.0f) == Catch::Approx(32.0f));
}

TEST_CASE("PlatformMath rounds and extracts fractional values", "[Math][PlatformMath]")
{
    CHECK(Ant::Math::PlatformMath::FloorToInt(3.75f) == 3);
    CHECK(Ant::Math::PlatformMath::FloorToInt(-3.25f) == -4);
    CHECK(Ant::Math::PlatformMath::CeilToInt(3.25f) == 4);
    CHECK(Ant::Math::PlatformMath::CeilToInt(-3.75f) == -3);
    CHECK(Ant::Math::PlatformMath::RoundToInt(2.5f) == 3);
    CHECK(Ant::Math::PlatformMath::RoundToInt(-2.5f) == -3);
    CHECK(Ant::Math::PlatformMath::TruncToInt(-2.9f) == -2);
    CHECK(Ant::Math::PlatformMath::Fractional(3.75f) == Catch::Approx(0.75f));
    CHECK(Ant::Math::PlatformMath::Fractional(-2.25f) == Catch::Approx(0.75f));
    CHECK(Ant::Math::PlatformMath::Modulo(-5.5f, 2.0f) == Catch::Approx(-1.5f));
}

TEST_CASE("PlatformMath reports finite and NaN states", "[Math][PlatformMath]")
{
    CHECK(Ant::Math::PlatformMath::IsFinite(1.0f));
    CHECK_FALSE(Ant::Math::PlatformMath::IsFinite(std::numeric_limits<float>::infinity()));
    CHECK(Ant::Math::PlatformMath::IsNaN(std::numeric_limits<float>::quiet_NaN()));
    CHECK_FALSE(Ant::Math::PlatformMath::IsNaN(0.0f));
    CHECK(Ant::Math::PlatformMath::IsNearlyZero(0.00001f, 0.0001f));
}

TEST_CASE("PlatformMath exposes integer bit helpers", "[Math][PlatformMath]")
{
    CHECK(Ant::Math::PlatformMath::IsPowerOfTwo(1u));
    CHECK(Ant::Math::PlatformMath::IsPowerOfTwo(1024u));
    CHECK_FALSE(Ant::Math::PlatformMath::IsPowerOfTwo(0u));
    CHECK_FALSE(Ant::Math::PlatformMath::IsPowerOfTwo(1023u));

    CHECK(Ant::Math::PlatformMath::RoundUpToPowerOfTwo(0u) == 1u);
    CHECK(Ant::Math::PlatformMath::RoundUpToPowerOfTwo(17u) == 32u);
    CHECK(Ant::Math::PlatformMath::RoundUpToPowerOfTwo(32u) == 32u);
    CHECK(Ant::Math::PlatformMath::RoundUpToPowerOfTwo64(65ull) == 128ull);

    CHECK(Ant::Math::PlatformMath::CountLeadingZeros32(0u) == 32);
    CHECK(Ant::Math::PlatformMath::CountLeadingZeros32(1u) == 31);
    CHECK(Ant::Math::PlatformMath::CountLeadingZeros32(0x80000000u) == 0);
    CHECK(Ant::Math::PlatformMath::CountLeadingZeros64(0ull) == 64);
    CHECK(Ant::Math::PlatformMath::CountLeadingZeros64(0x10ull) == 59);
    CHECK(Ant::Math::PlatformMath::CountLeadingZeros64(0x8000000000000000ull) == 0);
    CHECK(Ant::Math::PlatformMath::CountTrailingZeros32(0u) == 32);
    CHECK(Ant::Math::PlatformMath::CountTrailingZeros32(16u) == 4);
    CHECK(Ant::Math::PlatformMath::CountTrailingZeros64(0ull) == 64);
    CHECK(Ant::Math::PlatformMath::CountTrailingZeros64(0x10ull) == 4);
    CHECK(Ant::Math::PlatformMath::FloorLog2(0u) == -1);
    CHECK(Ant::Math::PlatformMath::FloorLog2(16u) == 4);
    CHECK(Ant::Math::PlatformMath::FloorLog2(0x100000000ull) == 32);
    CHECK(Ant::Math::PlatformMath::CeilLogTwo(1u) == 0);
    CHECK(Ant::Math::PlatformMath::CeilLogTwo(17u) == 5);
    CHECK(Ant::Math::PlatformMath::CeilLogTwo(0x100000001ull) == 33);
}

TEST_CASE("PlatformMath reports SIMD capability flags", "[Math][PlatformMath]")
{
    const Ant::Math::PlatformMathCapabilities capabilities = Ant::Math::PlatformMath::GetCapabilities();

    CHECK(capabilities.HasSse2 == Ant::Math::SimdDetection::HasSse2);
    CHECK(capabilities.HasNeon == Ant::Math::SimdDetection::HasNeon);
    CHECK(capabilities.HasVectorRegister4f);
    CHECK(capabilities.HasVectorRegister4d);

    if constexpr (Ant::Math::SimdDetection::HasSse2)
    {
        CHECK(Ant::Math::GetVectorRegisterBackend() == Ant::Math::VectorRegisterBackend::Sse2);
    }
    else if constexpr (Ant::Math::SimdDetection::HasNeon)
    {
        CHECK(Ant::Math::GetVectorRegisterBackend() == Ant::Math::VectorRegisterBackend::NeonScalar);
    }
    else
    {
        CHECK(Ant::Math::GetVectorRegisterBackend() == Ant::Math::VectorRegisterBackend::Scalar);
    }
}
