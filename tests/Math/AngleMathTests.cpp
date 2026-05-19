#include <Ant/Math/Angle.h>
#include <Ant/Math/Rotator.h>

#include <catch_amalgamated.hpp>

TEST_CASE("Angle helpers wrap values using UE-style inclusive and exclusive ranges", "[Math][Angle]")
{
    CHECK(Ant::Math::Wrap(370.0f, 0.0f, 360.0f) == Catch::Approx(10.0f));
    CHECK(Ant::Math::Wrap(-10.0f, 0.0f, 360.0f) == Catch::Approx(350.0f));
    CHECK(Ant::Math::Wrap(720.0f, 0.0f, 360.0f) == Catch::Approx(360.0f));
    CHECK(Ant::Math::Wrap(-360.0f, 0.0f, 360.0f) == Catch::Approx(0.0f));

    CHECK(Ant::Math::WrapExclusive(10, 0, 4) == 2);
    CHECK(Ant::Math::WrapExclusive(-1, 0, 4) == 3);
}

TEST_CASE("Angle helpers unwind and find shortest deltas", "[Math][Angle]")
{
    CHECK(Ant::Math::UnwindDegrees(540.0f) == Catch::Approx(180.0f));
    CHECK(Ant::Math::UnwindDegrees(-540.0f) == Catch::Approx(-180.0f));
    CHECK(Ant::Math::UnwindRadians(Ant::Math::Pi * 1.5f) == Catch::Approx(-Ant::Math::HalfPi));

    CHECK(Ant::Math::FindDeltaAngleDegrees(10.0f, 350.0f) == Catch::Approx(-20.0f));
    CHECK(Ant::Math::FindDeltaAngleDegrees(350.0f, 10.0f) == Catch::Approx(20.0f));
    CHECK(Ant::Math::FindDeltaAngleRadians(0.0f, Ant::Math::Pi * 1.5f) == Catch::Approx(-Ant::Math::HalfPi));
}

TEST_CASE("Angle helpers clamp and turn headings", "[Math][Angle]")
{
    CHECK(Ant::Math::ClampAngle(45.0f, -30.0f, 30.0f) == Catch::Approx(30.0f));
    CHECK(Ant::Math::ClampAngle(-45.0f, -30.0f, 30.0f) == Catch::Approx(-30.0f));
    CHECK(Ant::Math::ClampAngle(350.0f, -30.0f, 30.0f) == Catch::Approx(-10.0f));

    CHECK(Ant::Math::FixedTurn(10.0f, 350.0f, 5.0f) == Catch::Approx(5.0f));
    CHECK(Ant::Math::FixedTurn(350.0f, 10.0f, 5.0f) == Catch::Approx(355.0f));
    CHECK(Ant::Math::FixedTurn(0.0f, 3.0f, 5.0f) == Catch::Approx(3.0f));
}

TEST_CASE("Rotator exposes UE-style axis normalization helpers", "[Math][Rotator]")
{
    CHECK(Ant::Math::Rotator::ClampAxis(725.0) == Catch::Approx(5.0));
    CHECK(Ant::Math::Rotator::NormalizeAxis(350.0) == Catch::Approx(-10.0));
    CHECK(Ant::Math::Rotator::NormalizeAxis(-190.0) == Catch::Approx(170.0));

    const Ant::Math::Rotator rotator(725.0, 350.0, -190.0);
    const Ant::Math::Rotator normalized = rotator.Normalized();
    CHECK(normalized.Pitch() == Catch::Approx(5.0));
    CHECK(normalized.Yaw() == Catch::Approx(-10.0));
    CHECK(normalized.Roll() == Catch::Approx(170.0));
}
