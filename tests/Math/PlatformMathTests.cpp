#include <Ant/Math/PlatformMath.h>

#include <catch_amalgamated.hpp>

#include <cstdint>
#include <limits>

TEST_CASE("PlatformMath wraps scalar transcendental operations", "[Math][PlatformMath]")
{
    CHECK(Ant::Math::PlatformMath::Sin(Ant::Math::HalfPi) == Catch::Approx(1.0f));
    CHECK(Ant::Math::PlatformMath::Cos(Ant::Math::Pi) == Catch::Approx(-1.0f));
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

    CHECK(Ant::Math::PlatformMath::CountLeadingZeros32(0u) == 32);
    CHECK(Ant::Math::PlatformMath::CountLeadingZeros32(1u) == 31);
    CHECK(Ant::Math::PlatformMath::CountLeadingZeros32(0x80000000u) == 0);
    CHECK(Ant::Math::PlatformMath::CountTrailingZeros32(0u) == 32);
    CHECK(Ant::Math::PlatformMath::CountTrailingZeros32(16u) == 4);
}
