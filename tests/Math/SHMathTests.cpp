#include <Ant/Math/SHMath.h>

#include <catch_amalgamated.hpp>

TEST_CASE("SH3 basis has constant Y00 term", "[Math][SHMath]")
{
    const Ant::Math::SH3Basis basis = Ant::Math::EvaluateSH3Basis(Ant::Math::Vector3(2.0f, 0.0f, 0.0f));

    REQUIRE(basis.size() == Ant::Math::SHOrder3CoefficientCount);
    CHECK(basis[0] == Catch::Approx(0.2820947918f));
}

TEST_CASE("SH3 linear basis terms flip sign for opposite directions", "[Math][SHMath]")
{
    const Ant::Math::SH3Basis forward = Ant::Math::EvaluateSH3Basis(Ant::Math::Vector3(1.0f, -2.0f, 3.0f));
    const Ant::Math::SH3Basis backward = Ant::Math::EvaluateSH3Basis(Ant::Math::Vector3(-1.0f, 2.0f, -3.0f));

    CHECK(forward[1] == Catch::Approx(-backward[1]));
    CHECK(forward[2] == Catch::Approx(-backward[2]));
    CHECK(forward[3] == Catch::Approx(-backward[3]));
}

TEST_CASE("SH3 scalar evaluates coefficient-set constant reconstruction", "[Math][SHMath]")
{
    Ant::Math::SH3Scalar sh;
    sh.SetCoefficient(0, 2.0f / 0.2820947918f);

    CHECK(sh.Coefficient(0) == Catch::Approx(2.0f / 0.2820947918f));
    CHECK(sh.Evaluate(Ant::Math::Vector3(1.0f, 0.0f, 0.0f)) == Catch::Approx(2.0f));
    CHECK(sh.Evaluate(Ant::Math::Vector3(0.0f, 1.0f, 0.0f)) == Catch::Approx(2.0f));
    CHECK(sh.Evaluate(Ant::Math::Vector3(0.0f, 0.0f, 1.0f)) == Catch::Approx(2.0f));
}

TEST_CASE("SH3 scalar accumulates weighted directional samples", "[Math][SHMath]")
{
    Ant::Math::SH3Scalar sh;
    sh.AddDirectionalSample(Ant::Math::Vector3(0.0f, 0.0f, 2.0f), 4.0f, 0.25f);
    sh.AddDirectionalSample(Ant::Math::Vector3(0.0f, 0.0f, 1.0f), 2.0f, 0.5f);

    const Ant::Math::SH3Basis basis = Ant::Math::EvaluateSH3Basis(Ant::Math::Vector3(0.0f, 0.0f, 1.0f));

    for (int index = 0; index < Ant::Math::SHOrder3CoefficientCount; ++index)
    {
        CHECK(sh.Coefficient(index) == Catch::Approx(2.0f * basis[static_cast<std::size_t>(index)]));
    }

    sh.Clear();

    for (int index = 0; index < Ant::Math::SHOrder3CoefficientCount; ++index)
    {
        CHECK(sh.Coefficient(index) == Catch::Approx(0.0f));
    }
}
