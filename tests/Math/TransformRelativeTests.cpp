#include <Ant/Math/Transform.h>

#include <catch_amalgamated.hpp>

namespace
{
    Ant::Math::Quaternion ZRotation(double degrees)
    {
        return Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3(0.0, 0.0, 1.0), degrees);
    }
}

TEST_CASE("Transform matrix-with-scale helpers round-trip points", "[Math][Transform][Relative]")
{
    const Ant::Math::Transform transform(
        Ant::Math::Vector3(10.0, -4.0, 3.0),
        ZRotation(30.0),
        Ant::Math::Vector3(2.0, 3.0, 4.0));
    const Ant::Math::Matrix4x4 matrix = transform.ToMatrixWithScale();
    const Ant::Math::Matrix4x4 inverse = transform.ToInverseMatrixWithScale();
    const Ant::Math::Vector3 point(5.0, 6.0, 7.0);

    CHECK(matrix.IsNearlyEqual(transform.ToMatrix()));
    CHECK((matrix * inverse).IsNearlyEqual(Ant::Math::Matrix4x4::Identity(), 1.0e-8));
    CHECK(inverse.TransformPoint(matrix.TransformPoint(point)).IsNearlyEqual(point, 1.0e-8));
}

TEST_CASE("Transform relative transform composes back to the child world transform", "[Math][Transform][Relative]")
{
    const Ant::Math::Transform parent(
        Ant::Math::Vector3(10.0, 0.0, 0.0),
        ZRotation(90.0),
        Ant::Math::Vector3(2.0, 2.0, 2.0));
    const Ant::Math::Transform local(
        Ant::Math::Vector3(1.0, 2.0, 3.0),
        ZRotation(30.0),
        Ant::Math::Vector3(0.5, 1.5, 2.0));
    const Ant::Math::Transform childWorld = parent * local;

    const Ant::Math::Transform relative = childWorld.GetRelativeTransform(parent);
    CHECK((parent * relative).IsNearlyEqual(childWorld, 1.0e-8));

    Ant::Math::Transform mutableRelative = childWorld;
    mutableRelative.SetToRelativeTransform(parent);
    CHECK(mutableRelative.IsNearlyEqual(relative, 1.0e-8));
}

TEST_CASE("Transform relative reverse exposes the opposite matrix order", "[Math][Transform][Relative]")
{
    const Ant::Math::Transform a(
        Ant::Math::Vector3(3.0, 4.0, 5.0),
        ZRotation(15.0),
        Ant::Math::Vector3(1.0, 2.0, 1.0));
    const Ant::Math::Transform b(
        Ant::Math::Vector3(-2.0, 1.0, 7.0),
        ZRotation(-40.0),
        Ant::Math::Vector3(2.0, 1.0, 3.0));

    const Ant::Math::Transform reverse = a.GetRelativeTransformReverse(b);
    const Ant::Math::Transform expected = Ant::Math::Transform::FromMatrix(a.ToInverseMatrixWithScale() * b.ToMatrixWithScale());
    CHECK(reverse.IsNearlyEqual(expected, 1.0e-8));
}

TEST_CASE("Transform matrix-with-scale path preserves negative-scale composition", "[Math][Transform][Relative]")
{
    const Ant::Math::Transform parent(
        Ant::Math::Vector3(5.0, 0.0, 0.0),
        ZRotation(45.0),
        Ant::Math::Vector3(-2.0, 1.0, 1.5));
    const Ant::Math::Transform local(
        Ant::Math::Vector3(2.0, -3.0, 1.0),
        ZRotation(-20.0),
        Ant::Math::Vector3(1.0, -0.5, 2.0));
    const Ant::Math::Transform childWorld = parent * local;

    CHECK(Ant::Math::Transform::AnyHasNegativeScale(parent.GetScale(), local.GetScale()));

    Ant::Math::Transform multiplied;
    Ant::Math::Transform::MultiplyUsingMatrixWithScale(&multiplied, &parent, &local);
    CHECK(multiplied.IsNearlyEqual(childWorld, 1.0e-8));

    const Ant::Math::Transform relative = childWorld.GetRelativeTransform(parent);
    CHECK((parent * relative).IsNearlyEqual(childWorld, 1.0e-8));

    Ant::Math::Transform staticRelative;
    Ant::Math::Transform::GetRelativeTransformUsingMatrixWithScale(&staticRelative, &childWorld, &parent);
    CHECK(staticRelative.IsNearlyEqual(relative, 1.0e-8));
}
