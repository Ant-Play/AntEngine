#include <Ant/Math/InterpCurve.h>

#include <catch_amalgamated.hpp>

TEST_CASE("InterpCurve evaluates sorted float points with constant and linear modes", "[Math][InterpCurve]")
{
    Ant::Math::FloatInterpCurve linearCurve;
    linearCurve.AddPoint(10.0f, 20.0f);
    linearCurve.AddPoint(0.0f, 0.0f);

    CHECK(linearCurve.Num() == 2);
    CHECK(linearCurve.Evaluate(-1.0f) == Catch::Approx(0.0f));
    CHECK(linearCurve.Evaluate(5.0f) == Catch::Approx(10.0f));
    CHECK(linearCurve.Evaluate(11.0f) == Catch::Approx(20.0f));

    Ant::Math::FloatInterpCurve constantCurve;
    constantCurve.AddPoint(0.0f, 3.0f, Ant::Math::InterpCurveMode::Constant);
    constantCurve.AddPoint(1.0f, 9.0f);
    CHECK(constantCurve.Evaluate(0.5f) == Catch::Approx(3.0f));
}

TEST_CASE("InterpCurve evaluates cubic and easing modes", "[Math][InterpCurve]")
{
    Ant::Math::FloatInterpCurve cubicCurve;
    cubicCurve.AddPoint(0.0f, 0.0f, Ant::Math::InterpCurveMode::Cubic);
    cubicCurve.AddPoint(1.0f, 1.0f, Ant::Math::InterpCurveMode::Cubic);
    cubicCurve.AddPoint(2.0f, 2.0f);
    cubicCurve.AutoSetTangents();

    CHECK(cubicCurve.Evaluate(0.5f) == Catch::Approx(0.5f));

    Ant::Math::FloatInterpCurve easeInCurve;
    easeInCurve.AddPoint(0.0f, 0.0f, Ant::Math::InterpCurveMode::EaseIn);
    easeInCurve.AddPoint(1.0f, 1.0f);
    CHECK(easeInCurve.Evaluate(0.5f) == Catch::Approx(0.25f));

    Ant::Math::FloatInterpCurve easeOutCurve;
    easeOutCurve.AddPoint(0.0f, 0.0f, Ant::Math::InterpCurveMode::EaseOut);
    easeOutCurve.AddPoint(1.0f, 1.0f);
    CHECK(easeOutCurve.Evaluate(0.5f) == Catch::Approx(0.75f));
}

TEST_CASE("InterpCurve evaluates Vector3 points", "[Math][InterpCurve]")
{
    Ant::Math::VectorInterpCurve curve;
    curve.AddPoint(0.0f, Ant::Math::Vector3::Zero());
    curve.AddPoint(2.0f, Ant::Math::Vector3(2.0f, 4.0f, 0.0f));

    CHECK(curve.Evaluate(1.0f).IsNearlyEqual(Ant::Math::Vector3(1.0f, 2.0f, 0.0f)));
}
