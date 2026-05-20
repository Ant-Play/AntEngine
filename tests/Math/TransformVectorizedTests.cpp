#include <Ant/Math/TransformVectorized.h>

#include <catch_amalgamated.hpp>

namespace
{
    Ant::Math::Transform MakeSampleTransform()
    {
        return Ant::Math::Transform(
            Ant::Math::Vector3(10.0, 20.0, 30.0),
            Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3::UnitZ(), 90.0),
            Ant::Math::Vector3(2.0, 3.0, 4.0));
    }

    void CheckTransformNearlyEqual(
        const Ant::Math::Transform& value,
        const Ant::Math::Transform& expected,
        double tolerance = 1.0e-5)
    {
        CHECK(value.GetPosition().IsNearlyEqual(expected.GetPosition(), tolerance));
        CHECK(value.GetRotation().IsNearlyEqual(expected.GetRotation(), tolerance));
        CHECK(value.GetScale().IsNearlyEqual(expected.GetScale(), tolerance));
    }
}

TEST_CASE("TransformVectorized round-trips canonical Transform TRS data", "[Math][TransformVectorized]")
{
    const Ant::Math::Transform transform = MakeSampleTransform();
    const Ant::Math::TransformVectorized vectorized = Ant::Math::TransformVectorized::FromTransform(transform);

    CHECK(vectorized.Translation.Lane(0) == Catch::Approx(10.0f));
    CHECK(vectorized.Translation.Lane(1) == Catch::Approx(20.0f));
    CHECK(vectorized.Translation.Lane(2) == Catch::Approx(30.0f));
    CHECK(vectorized.Translation.Lane(3) == Catch::Approx(1.0f));
    CHECK(vectorized.Scale3D.Lane(0) == Catch::Approx(2.0f));
    CHECK(vectorized.Scale3D.Lane(1) == Catch::Approx(3.0f));
    CHECK(vectorized.Scale3D.Lane(2) == Catch::Approx(4.0f));

    CheckTransformNearlyEqual(vectorized.ToTransform(), transform);
}

TEST_CASE("TransformVectorized transform helpers match scalar Transform", "[Math][TransformVectorized]")
{
    const Ant::Math::Transform transform = MakeSampleTransform();
    const Ant::Math::TransformVectorized vectorized = Ant::Math::TransformVectorized::FromTransform(transform);
    const Ant::Math::Vector3 point(1.0, 2.0, 3.0);
    const Ant::Math::Vector3 vector(4.0, 5.0, 6.0);

    CHECK(vectorized.TransformPosition(point).IsNearlyEqual(transform.TransformPoint(point), 1.0e-5));
    CHECK(vectorized.TransformVector(vector).IsNearlyEqual(transform.TransformVector(vector), 1.0e-5));
}

TEST_CASE("TransformVectorized blend and multiply match scalar Transform", "[Math][TransformVectorized]")
{
    const Ant::Math::Transform a = Ant::Math::Transform::Identity();
    const Ant::Math::Transform b = MakeSampleTransform();
    const Ant::Math::TransformVectorized vectorA = Ant::Math::TransformVectorized::FromTransform(a);
    const Ant::Math::TransformVectorized vectorB = Ant::Math::TransformVectorized::FromTransform(b);

    const Ant::Math::TransformVectorized blended = Ant::Math::TransformVectorized::Blend(vectorA, vectorB, 0.5);
    CheckTransformNearlyEqual(blended.ToTransform(), Ant::Math::Transform::Blend(a, b, 0.5), 1.0e-5);

    const Ant::Math::Transform child(
        Ant::Math::Vector3(0.0, 2.0, 0.0),
        Ant::Math::Quaternion::Identity(),
        Ant::Math::Vector3(1.0, 2.0, 1.0));
    const Ant::Math::TransformVectorized vectorChild = Ant::Math::TransformVectorized::FromTransform(child);
    const Ant::Math::TransformVectorized multiplied = Ant::Math::TransformVectorized::Multiply(vectorB, vectorChild);

    CHECK(multiplied.ToTransform().ToMatrix().IsNearlyEqual((b * child).ToMatrix(), 1.0e-5));
}
