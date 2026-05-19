#include <Ant/Math/MathCommon.h>

#include <catch_amalgamated.hpp>

#include <cmath>
#include <cstdint>

TEST_CASE("FMath scalar parity covers grid snap and powers of two", "[Math][ScalarParity]")
{
    CHECK(Ant::Math::GridSnap(13.0, 5.0) == Catch::Approx(15.0));
    CHECK(Ant::Math::GridSnap(12.2f, 5.0f) == Catch::Approx(10.0f));
    CHECK(Ant::Math::GridSnap(-2.4, 5.0) == Catch::Approx(0.0));
    CHECK(Ant::Math::GridSnap(7.25, 0.0) == Catch::Approx(7.25));

    CHECK_FALSE(Ant::Math::IsPowerOfTwo(0));
    CHECK(Ant::Math::IsPowerOfTwo(1));
    CHECK(Ant::Math::IsPowerOfTwo(64u));
    CHECK_FALSE(Ant::Math::IsPowerOfTwo(70u));
    CHECK_FALSE(Ant::Math::IsPowerOfTwo(-8));
}

TEST_CASE("FMath scalar parity exposes trig and logarithm helpers", "[Math][ScalarParity]")
{
    float sinValue = 0.0f;
    float cosValue = 0.0f;
    Ant::Math::SinCos(&sinValue, &cosValue, Ant::Math::HalfPi);
    CHECK(sinValue == Catch::Approx(1.0f).epsilon(0.000001f));
    CHECK(std::abs(cosValue) < 0.000001f);

    double sinDouble = 0.0;
    double cosDouble = 0.0;
    Ant::Math::SinCos(&sinDouble, &cosDouble, Ant::Math::Pi);
    CHECK(std::abs(sinDouble) < 0.000001);
    CHECK(cosDouble == Catch::Approx(-1.0).epsilon(0.000001));

    CHECK(Ant::Math::FastAsin(0.0f) == Catch::Approx(0.0f).margin(0.000001f));
    CHECK(Ant::Math::FastAsin(1.0f) == Catch::Approx(Ant::Math::HalfPi).epsilon(0.00001f));
    CHECK(Ant::Math::FastAsin(-2.0f) == Catch::Approx(-Ant::Math::HalfPi).epsilon(0.00001f));
    CHECK(Ant::Math::FastAsin(0.5) == Catch::Approx(std::asin(0.5)).epsilon(0.000001));

    CHECK(Ant::Math::Log2(8.0f) == Catch::Approx(3.0f).epsilon(0.000001f));
    CHECK(Ant::Math::Log2(32.0) == Catch::Approx(5.0).epsilon(0.000001));
}

TEST_CASE("FMath scalar parity covers quantization and infinity-direction rounding", "[Math][ScalarParity]")
{
    CHECK(Ant::Math::Quantize8UnsignedByte(0.0f) == static_cast<std::uint8_t>(0));
    CHECK(Ant::Math::Quantize8UnsignedByte(0.5f) == static_cast<std::uint8_t>(128));
    CHECK(Ant::Math::Quantize8UnsignedByte(1.0f) == static_cast<std::uint8_t>(255));
    CHECK(Ant::Math::Quantize8UnsignedByte(2.0f) == static_cast<std::uint8_t>(255));

    CHECK(Ant::Math::Quantize8SignedByte(-1.0f) == static_cast<std::uint8_t>(0));
    CHECK(Ant::Math::Quantize8SignedByte(0.0f) == static_cast<std::uint8_t>(128));
    CHECK(Ant::Math::Quantize8SignedByte(1.0f) == static_cast<std::uint8_t>(255));

    CHECK(Ant::Math::RoundToNegativeInfinity(1.9f) == Catch::Approx(1.0f));
    CHECK(Ant::Math::RoundToNegativeInfinity(-1.1) == Catch::Approx(-2.0));
    CHECK(Ant::Math::RoundToPositiveInfinity(1.1f) == Catch::Approx(2.0f));
    CHECK(Ant::Math::RoundToPositiveInfinity(-1.9) == Catch::Approx(-1.0));
}

TEST_CASE("FMath scalar parity covers moving averages", "[Math][ScalarParity]")
{
    CHECK(Ant::Math::WeightedMovingAverage(10.0f, 0.0f, 0.25f) == Catch::Approx(2.5f));
    CHECK(Ant::Math::WeightedMovingAverage(10.0, 0.0, 2.0) == Catch::Approx(10.0));
    CHECK(Ant::Math::WeightedMovingAverage(10.0, 0.0, -1.0) == Catch::Approx(0.0));

    CHECK(Ant::Math::DynamicWeightedMovingAverage(10.0f, 0.0f, 100.0f, 0.1f, 0.9f) == Catch::Approx(1.8f));
    CHECK(Ant::Math::DynamicWeightedMovingAverage(10.0, 0.0, 0.0, 0.1, 0.9) == Catch::Approx(1.0));
}

TEST_CASE("FMath scalar parity covers spring damper smoothing", "[Math][ScalarParity]")
{
    double value = 3.0;
    double rate = 2.0;
    Ant::Math::SpringDamper(value, rate, 10.0, 0.0, 0.0f, 1.0f, 1.0f);
    CHECK(value == Catch::Approx(3.0));
    CHECK(rate == Catch::Approx(2.0));

    Ant::Math::SpringDamper(value, rate, 10.0, 0.0, 0.5f, 0.0f, 1.0f);
    CHECK(value == Catch::Approx(4.0));
    CHECK(rate == Catch::Approx(2.0));

    value = 0.0;
    rate = 0.0;
    Ant::Math::SpringDamper(value, rate, 10.0, 0.0, 0.1f, 1.0f, 1.0f);
    CHECK(value > 0.0);
    CHECK(value < 10.0);
    CHECK(rate > 0.0);

    value = 2.0;
    rate = 0.0;
    Ant::Math::SpringDamperSmoothing(value, rate, 6.0, 0.0, 0.25f, 0.0f, 1.0f);
    CHECK(value == Catch::Approx(6.0));
    CHECK(rate == Catch::Approx(16.0));
}
