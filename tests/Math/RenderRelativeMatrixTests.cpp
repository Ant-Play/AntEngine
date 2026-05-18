#include <Ant/Math/RenderRelativeMatrix.h>

#include <catch_amalgamated.hpp>

#include <limits>

TEST_CASE("RenderRelativeMatrix subtracts large world origins before float demotion", "[Math][RenderRelativeMatrix]")
{
    const Ant::Math::DoubleVector3 origin(100000000.0, -50000000.0, 25000000.0);
    const Ant::Math::DoubleMatrix4x4 world = Ant::Math::DoubleMatrix4x4::Translation(
        Ant::Math::DoubleVector3(100000012.5, -49999996.0, 25000003.0));
    Ant::Math::Matrix4x4 tryRelative = Ant::Math::Matrix4x4::Identity();

    const Ant::Math::Matrix4x4 relative = Ant::Math::MakeRenderRelativeMatrix(world, origin);

    CHECK(Ant::Math::TryMakeRenderRelativeMatrix(world, origin, tryRelative));
    CHECK(tryRelative.At(3, 0) == Catch::Approx(12.5f));
    CHECK(relative.At(3, 0) == Catch::Approx(12.5f));
    CHECK(relative.At(3, 1) == Catch::Approx(4.0f));
    CHECK(relative.At(3, 2) == Catch::Approx(3.0f));
    CHECK(relative.At(3, 3) == Catch::Approx(1.0f));
}

TEST_CASE("RenderRelativeMatrix builds inverse matrices for row-vector relative coordinates", "[Math][RenderRelativeMatrix]")
{
    const Ant::Math::DoubleVector3 origin(100.0, 200.0, -50.0);
    const Ant::Math::DoubleMatrix4x4 inverseWorld = Ant::Math::DoubleMatrix4x4::Translation(
        Ant::Math::DoubleVector3(-10.0, 5.0, 2.0));
    Ant::Math::Matrix4x4 tryRelativeInverse = Ant::Math::Matrix4x4::Identity();

    const Ant::Math::Matrix4x4 relativeInverse = Ant::Math::MakeRenderRelativeInverseMatrix(inverseWorld, origin);
    const Ant::Math::Vector3 local = relativeInverse.TransformPoint(Ant::Math::Vector3(1.0f, 2.0f, 3.0f));

    CHECK(Ant::Math::TryMakeRenderRelativeInverseMatrix(inverseWorld, origin, tryRelativeInverse));
    CHECK(tryRelativeInverse.At(3, 0) == Catch::Approx(90.0f));
    CHECK(relativeInverse.At(3, 0) == Catch::Approx(90.0f));
    CHECK(relativeInverse.At(3, 1) == Catch::Approx(205.0f));
    CHECK(relativeInverse.At(3, 2) == Catch::Approx(-48.0f));
    CHECK(local.IsNearlyEqual(Ant::Math::Vector3(91.0f, 207.0f, -45.0f)));
}

TEST_CASE("RenderRelativeMatrix rejects unsafe matrix casts", "[Math][RenderRelativeMatrix]")
{
    Ant::Math::Matrix4x4 output = Ant::Math::Matrix4x4::Identity();
    const Ant::Math::DoubleMatrix4x4 safeMatrix = Ant::Math::DoubleMatrix4x4::Translation(Ant::Math::DoubleVector3(4.0, 5.0, 6.0));
    const Ant::Math::DoubleMatrix4x4 hugeMatrix = Ant::Math::DoubleMatrix4x4::Translation(Ant::Math::DoubleVector3(1.0e20, 0.0, 0.0));
    const Ant::Math::DoubleMatrix4x4 nanMatrix(
        std::numeric_limits<double>::quiet_NaN(), 0.0, 0.0, 0.0,
        0.0, 1.0, 0.0, 0.0,
        0.0, 0.0, 1.0, 0.0,
        0.0, 0.0, 0.0, 1.0);

    CHECK(Ant::Math::TrySafeCastMatrix(safeMatrix, output));
    CHECK(output.At(3, 0) == Catch::Approx(4.0f));
    CHECK_FALSE(Ant::Math::TrySafeCastMatrix(hugeMatrix, output));
    CHECK_FALSE(Ant::Math::TrySafeCastMatrix(nanMatrix, output));
    CHECK_FALSE(Ant::Math::TryMakeRenderRelativeMatrix(hugeMatrix, Ant::Math::DoubleVector3::Zero(), output));
    CHECK_FALSE(Ant::Math::TryMakeRenderRelativeInverseMatrix(hugeMatrix, Ant::Math::DoubleVector3::Zero(), output));

    const Ant::Math::Matrix4x4 safeFallback = Ant::Math::MakeRenderRelativeMatrix(hugeMatrix, Ant::Math::DoubleVector3::Zero());
    CHECK(safeFallback.At(0, 0) == Catch::Approx(1.0f));
    CHECK(safeFallback.At(3, 0) == Catch::Approx(0.0f));
}
