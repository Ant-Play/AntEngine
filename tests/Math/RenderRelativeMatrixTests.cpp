#include <Ant/Math/RenderRelativeMatrix.h>

#include <catch_amalgamated.hpp>

#include <limits>

TEST_CASE("RenderRelativeMatrix subtracts large world origins before float demotion", "[Math][RenderRelativeMatrix]")
{
    const Ant::Math::Vector3d origin(100000000.0, -50000000.0, 25000000.0);
    const Ant::Math::Matrix4x4d world = Ant::Math::Matrix4x4d::Translation(
        Ant::Math::Vector3d(100000012.5, -49999996.0, 25000003.0));
    Ant::Math::Matrix4x4f tryRelative = Ant::Math::Matrix4x4f::Identity();

    const Ant::Math::Matrix4x4f relative = Ant::Math::MakeRenderRelativeMatrix(world, origin);

    CHECK(Ant::Math::TryMakeRenderRelativeMatrix(world, origin, tryRelative));
    CHECK(tryRelative.At(3, 0) == Catch::Approx(12.5f));
    CHECK(relative.At(3, 0) == Catch::Approx(12.5f));
    CHECK(relative.At(3, 1) == Catch::Approx(4.0f));
    CHECK(relative.At(3, 2) == Catch::Approx(3.0f));
    CHECK(relative.At(3, 3) == Catch::Approx(1.0f));
}

TEST_CASE("RenderRelativeMatrix builds inverse matrices for row-vector relative coordinates", "[Math][RenderRelativeMatrix]")
{
    const Ant::Math::Vector3d origin(100.0, 200.0, -50.0);
    const Ant::Math::Matrix4x4d inverseWorld = Ant::Math::Matrix4x4d::Translation(
        Ant::Math::Vector3d(-10.0, 5.0, 2.0));
    Ant::Math::Matrix4x4f tryRelativeInverse = Ant::Math::Matrix4x4f::Identity();

    const Ant::Math::Matrix4x4f relativeInverse = Ant::Math::MakeRenderRelativeInverseMatrix(inverseWorld, origin);
    const Ant::Math::Vector3f local = relativeInverse.TransformPoint(Ant::Math::Vector3f(1.0f, 2.0f, 3.0f));

    CHECK(Ant::Math::TryMakeRenderRelativeInverseMatrix(inverseWorld, origin, tryRelativeInverse));
    CHECK(tryRelativeInverse.At(3, 0) == Catch::Approx(90.0f));
    CHECK(relativeInverse.At(3, 0) == Catch::Approx(90.0f));
    CHECK(relativeInverse.At(3, 1) == Catch::Approx(205.0f));
    CHECK(relativeInverse.At(3, 2) == Catch::Approx(-48.0f));
    CHECK(local.IsNearlyEqual(Ant::Math::Vector3f(91.0f, 207.0f, -45.0f)));
}

TEST_CASE("RenderRelativeMatrix rejects unsafe matrix casts", "[Math][RenderRelativeMatrix]")
{
    Ant::Math::Matrix4x4f output = Ant::Math::Matrix4x4f::Identity();
    const Ant::Math::Matrix4x4d safeMatrix = Ant::Math::Matrix4x4d::Translation(Ant::Math::Vector3d(4.0, 5.0, 6.0));
    const Ant::Math::Matrix4x4d hugeMatrix = Ant::Math::Matrix4x4d::Translation(Ant::Math::Vector3d(1.0e20, 0.0, 0.0));
    const Ant::Math::Matrix4x4d nanMatrix(
        std::numeric_limits<double>::quiet_NaN(), 0.0, 0.0, 0.0,
        0.0, 1.0, 0.0, 0.0,
        0.0, 0.0, 1.0, 0.0,
        0.0, 0.0, 0.0, 1.0);

    CHECK(Ant::Math::TrySafeCastMatrix(safeMatrix, output));
    CHECK(output.At(3, 0) == Catch::Approx(4.0f));
    CHECK_FALSE(Ant::Math::TrySafeCastMatrix(hugeMatrix, output));
    CHECK_FALSE(Ant::Math::TrySafeCastMatrix(nanMatrix, output));
    CHECK_FALSE(Ant::Math::TryMakeRenderRelativeMatrix(hugeMatrix, Ant::Math::Vector3d::Zero(), output));
    CHECK_FALSE(Ant::Math::TryMakeRenderRelativeInverseMatrix(hugeMatrix, Ant::Math::Vector3d::Zero(), output));

    const Ant::Math::Matrix4x4f safeFallback = Ant::Math::MakeRenderRelativeMatrix(hugeMatrix, Ant::Math::Vector3d::Zero());
    CHECK(safeFallback.At(0, 0) == Catch::Approx(1.0f));
    CHECK(safeFallback.At(3, 0) == Catch::Approx(0.0f));
}

TEST_CASE("RenderRelativeMatrix builds render-space vectors and transforms", "[Math][RenderRelativeMatrix]")
{
    const Ant::Math::Vector3d origin(100000000.0, -50000000.0, 25000000.0);
    const Ant::Math::Vector3d worldPoint(100000012.5, -49999996.0, 25000003.0);
    const Ant::Math::Transform3d worldTransform(
        worldPoint,
        Ant::Math::Quaterniond::Identity(),
        Ant::Math::Vector3d(2.0, 3.0, 4.0));

    Ant::Math::Vector3f relativePoint = Ant::Math::Vector3f::Zero();
    Ant::Math::Transform3f relativeTransform = Ant::Math::Transform3f::Identity();

    CHECK(Ant::Math::TryMakeRenderRelativeVector(worldPoint, origin, relativePoint));
    CHECK(Ant::Math::TryMakeRenderRelativeTransform(worldTransform, origin, relativeTransform));
    CHECK(relativePoint.IsNearlyEqual(Ant::Math::Vector3f(12.5f, 4.0f, 3.0f)));
    CHECK(relativeTransform.GetPosition().IsNearlyEqual(relativePoint));
    CHECK(relativeTransform.GetScale().IsNearlyEqual(Ant::Math::Vector3f(2.0f, 3.0f, 4.0f)));
    CHECK(Ant::Math::MakeRenderRelativeVector(worldPoint, origin).IsNearlyEqual(relativePoint));
}

TEST_CASE("RenderRelativeMatrix rejects unsafe vector and transform narrowing", "[Math][RenderRelativeMatrix]")
{
    const Ant::Math::Vector3d origin = Ant::Math::Vector3d::Zero();
    const Ant::Math::Vector3d unsafePoint(static_cast<double>(std::numeric_limits<float>::max()) * 2.0, 0.0, 0.0);
    const Ant::Math::Transform3d unsafeTransform(
        unsafePoint,
        Ant::Math::Quaterniond::Identity(),
        Ant::Math::Vector3d(1.0, 1.0, 1.0));
    Ant::Math::Vector3f relativePoint = Ant::Math::Vector3f::Zero();
    Ant::Math::Transform3f relativeTransform = Ant::Math::Transform3f::Identity();

    CHECK_FALSE(Ant::Math::TryMakeRenderRelativeVector(unsafePoint, origin, relativePoint));
    CHECK_FALSE(Ant::Math::TryMakeRenderRelativeTransform(unsafeTransform, origin, relativeTransform));
}

TEST_CASE("RenderRelativeMatrix builds explicit matrix pairs with origin metadata", "[Math][RenderRelativeMatrix]")
{
    const Ant::Math::Vector3d origin(1000.0, 2000.0, -3000.0);
    const Ant::Math::Matrix4x4d world = Ant::Math::Matrix4x4d::Translation(Ant::Math::Vector3d(1012.0, 1996.0, -2990.0));
    const Ant::Math::RenderRelativeMatrixPair pair = Ant::Math::MakeRenderRelativeMatrixPair(world, origin);

    CHECK(pair.Origin.IsNearlyEqual(origin));
    CHECK(pair.WorldToRender.At(3, 0) == Catch::Approx(12.0f));
    CHECK(pair.WorldToRender.At(3, 1) == Catch::Approx(-4.0f));
    CHECK(pair.WorldToRender.At(3, 2) == Catch::Approx(10.0f));
    CHECK(pair.RenderToWorld.TransformPoint(Ant::Math::Vector3f(12.0f, -4.0f, 10.0f)).IsNearlyEqual(
        Ant::Math::Vector3f(1012.0f, 1996.0f, -2990.0f)));
}
