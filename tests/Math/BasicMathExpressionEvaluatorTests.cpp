#include <Ant/Math/BasicMathExpressionEvaluator.h>

#include <catch_amalgamated.hpp>

TEST_CASE("BasicMathExpressionEvaluator honors arithmetic precedence", "[Math][Expression]")
{
    const Ant::Math::MathExpressionResult result = Ant::Math::EvaluateMathExpression("1 + 2 * 3 - 4 / 2");

    REQUIRE(result.Succeeded);
    CHECK(result.Value == Catch::Approx(5.0f));
}

TEST_CASE("BasicMathExpressionEvaluator handles parentheses and unary operators", "[Math][Expression]")
{
    const Ant::Math::MathExpressionResult result = Ant::Math::EvaluateMathExpression("-(2 + 3) * +4");

    REQUIRE(result.Succeeded);
    CHECK(result.Value == Catch::Approx(-20.0f));
}

TEST_CASE("BasicMathExpressionEvaluator resolves constants and single-argument functions", "[Math][Expression]")
{
    const Ant::Math::MathExpressionResult result =
        Ant::Math::EvaluateMathExpression("sin(pi / 2) + cos(0) + sqrt(9) + abs(-2) + tan(0) + e");

    REQUIRE(result.Succeeded);
    CHECK(result.Value == Catch::Approx(1.0f + 1.0f + 3.0f + 2.0f + 0.0f + 2.71828183f));
}

TEST_CASE("BasicMathExpressionEvaluator handles min max and clamp functions", "[Math][Expression]")
{
    const Ant::Math::MathExpressionResult result =
        Ant::Math::EvaluateMathExpression("min(4, 7) + max(4, 7) + clamp(12, 0, 10)");

    REQUIRE(result.Succeeded);
    CHECK(result.Value == Catch::Approx(21.0f));
}

TEST_CASE("BasicMathExpressionEvaluator reports divide by zero as a failure", "[Math][Expression]")
{
    const Ant::Math::MathExpressionResult result = Ant::Math::EvaluateMathExpression("4 / (2 - 2)");

    CHECK_FALSE(result.Succeeded);
    CHECK(result.ErrorOffset < 11u);
}

TEST_CASE("BasicMathExpressionEvaluator reports unknown identifiers as a failure", "[Math][Expression]")
{
    const Ant::Math::MathExpressionResult result = Ant::Math::EvaluateMathExpression("foo + 1");

    CHECK_FALSE(result.Succeeded);
    CHECK(result.ErrorOffset == 0u);
}

TEST_CASE("BasicMathExpressionEvaluator reports trailing text as a failure", "[Math][Expression]")
{
    const Ant::Math::MathExpressionResult result = Ant::Math::EvaluateMathExpression("1 + 2 xyz");

    CHECK_FALSE(result.Succeeded);
    CHECK(result.ErrorOffset == 6u);
}

TEST_CASE("BasicMathExpressionEvaluator reports malformed function arguments", "[Math][Expression]")
{
    CHECK_FALSE(Ant::Math::EvaluateMathExpression("min(1,)").Succeeded);
    CHECK_FALSE(Ant::Math::EvaluateMathExpression("sqrt(1, 2)").Succeeded);
    CHECK_FALSE(Ant::Math::EvaluateMathExpression("clamp(1, 0)").Succeeded);
}
