#include <Ant/Math/PolynomialRootSolver.h>

#include <catch_amalgamated.hpp>

#include <cmath>
#include <cstddef>
#include <initializer_list>
#include <vector>

namespace
{
    void CheckRoots(const std::vector<float>& roots, std::initializer_list<float> expected)
    {
        REQUIRE(roots.size() == expected.size());

        std::size_t index = 0u;
        for (float value : expected)
        {
            CHECK(roots[index] == Catch::Approx(value).margin(1.0e-4f));
            ++index;
        }
    }
}

TEST_CASE("PolynomialRootSolver solves linear equations", "[Math][PolynomialRootSolver]")
{
    CheckRoots(Ant::Math::SolveLinear(2.0f, -6.0f), {3.0f});
    CHECK(Ant::Math::SolveLinear(0.0f, 4.0f).empty());
    CHECK(Ant::Math::SolveLinear(0.0f, 0.0f).empty());
}

TEST_CASE("PolynomialRootSolver solves quadratic equations with two real roots", "[Math][PolynomialRootSolver]")
{
    CheckRoots(Ant::Math::SolveQuadratic(1.0f, -5.0f, 6.0f), {2.0f, 3.0f});
}

TEST_CASE("PolynomialRootSolver collapses quadratic double roots", "[Math][PolynomialRootSolver]")
{
    CheckRoots(Ant::Math::SolveQuadratic(1.0f, -4.0f, 4.0f), {2.0f});
}

TEST_CASE("PolynomialRootSolver returns no quadratic roots when none are real", "[Math][PolynomialRootSolver]")
{
    CHECK(Ant::Math::SolveQuadratic(1.0f, 0.0f, 1.0f).empty());
    CHECK(Ant::Math::SolveQuadratic(1.0f, 0.0f, 1.0e-9f).empty());
}

TEST_CASE("PolynomialRootSolver falls back from degenerate quadratic equations", "[Math][PolynomialRootSolver]")
{
    CheckRoots(Ant::Math::SolveQuadratic(0.0f, 2.0f, -8.0f), {4.0f});
}

TEST_CASE("PolynomialRootSolver solves cubics with three real roots", "[Math][PolynomialRootSolver]")
{
    CheckRoots(Ant::Math::SolveCubic(1.0f, -6.0f, 11.0f, -6.0f), {1.0f, 2.0f, 3.0f});
}

TEST_CASE("PolynomialRootSolver solves cubics with one real root", "[Math][PolynomialRootSolver]")
{
    CheckRoots(Ant::Math::SolveCubic(1.0f, 0.0f, 0.0f, -8.0f), {2.0f});

    const std::vector<float> smallRoots = Ant::Math::SolveCubic(1.0f, 0.0f, 0.0f, 1.0e-5f);
    REQUIRE(smallRoots.size() == 1u);
    CHECK(smallRoots[0] == Catch::Approx(-std::cbrt(1.0e-5f)).margin(1.0e-5f));
}

TEST_CASE("PolynomialRootSolver sorts and uniquely collapses repeated cubic roots", "[Math][PolynomialRootSolver]")
{
    CheckRoots(Ant::Math::SolveCubic(1.0f, -1.0f, -1.0f, 1.0f), {-1.0f, 1.0f});
}
