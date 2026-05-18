#include <Ant/Math/RealTypes.h>

#include <catch_amalgamated.hpp>

#include <type_traits>

TEST_CASE("RealTypes defines canonical precision aliases", "[Math][RealTypes]")
{
    STATIC_CHECK(std::is_same_v<Ant::Math::Real32, float>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Real64, double>);
    STATIC_CHECK(Ant::Math::IsSupportedRealV<float>);
    STATIC_CHECK(Ant::Math::IsSupportedRealV<double>);
    STATIC_CHECK_FALSE(Ant::Math::IsSupportedRealV<int>);
}

TEST_CASE("RealTraits exposes precision specific tolerances", "[Math][RealTypes]")
{
    CHECK(Ant::Math::RealTraits<float>::SmallNumber == Catch::Approx(Ant::Math::SmallNumber));
    CHECK(Ant::Math::RealTraits<float>::KindaSmallNumber == Catch::Approx(Ant::Math::KindaSmallNumber));
    CHECK(Ant::Math::RealTraits<double>::SmallNumber == Catch::Approx(Ant::Math::DoubleSmallNumber));
    CHECK(Ant::Math::RealTraits<double>::KindaSmallNumber == Catch::Approx(Ant::Math::DoubleKindaSmallNumber));
}

TEST_CASE("Real helper wrappers work for float and double", "[Math][RealTypes]")
{
    CHECK(Ant::Math::RealNearlyEqual(1.0f, 1.0f + (Ant::Math::KindaSmallNumber * 0.5f)));
    CHECK_FALSE(Ant::Math::RealNearlyEqual(1.0f, 1.0f + (Ant::Math::KindaSmallNumber * 4.0f)));

    CHECK(Ant::Math::RealNearlyEqual(1.0, 1.0 + (Ant::Math::DoubleKindaSmallNumber * 0.5)));
    CHECK_FALSE(Ant::Math::RealNearlyEqual(1.0, 1.0 + (Ant::Math::DoubleKindaSmallNumber * 4.0)));

    CHECK(Ant::Math::RealNearlyZero(Ant::Math::SmallNumber * 0.5f));
    CHECK(Ant::Math::RealNearlyZero(Ant::Math::DoubleSmallNumber * 0.5));
}
