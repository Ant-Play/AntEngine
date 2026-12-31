#include "Math/Transform.h"

#include <catch_amalgamated.hpp>
#include <limits>

namespace
{
    void CheckVector3(const Ant::Math::Vector3& value, float x, float y, float z, float tolerance = 0.00001f)
    {
        CHECK(value.X() == Catch::Approx(x).margin(tolerance));
        CHECK(value.Y() == Catch::Approx(y).margin(tolerance));
        CHECK(value.Z() == Catch::Approx(z).margin(tolerance));
    }

    void CheckTransformNearlyEqual(
        const Ant::Math::Transform& value,
        const Ant::Math::Transform& expected,
        float tolerance = 0.00001f)
    {
        CHECK(value.GetPosition().IsNearlyEqual(expected.GetPosition(), tolerance));
        CHECK(value.GetRotation().IsNearlyEqual(expected.GetRotation(), tolerance));
        CHECK(value.GetScale().IsNearlyEqual(expected.GetScale(), tolerance));
    }
}

TEMPLATE_TEST_CASE("Affine construction matches the full row-vector product and preserves overrides",
    "[Math][Transform][Affine]", float, double)
{
    using Real = TestType;
    using Transform = Ant::Math::TTransform<Real>;
    using Matrix = typename Transform::MatrixType;
    using Quat = typename Transform::QuatType;
    using Vec = typename Transform::VectorType;
    for (int step = 0; step <= 48; ++step)
    {
        const auto axis = Vec(Real(1), Real(2), Real(-1)).Normalized();
        const auto rotation = Quat::FromAxisAngleDegrees(axis, Real(step * 15 - 360));
        const Vec position(Real(32.5 * step), Real(1.0 - step * step), Real(-.375));
        const Vec scale(Real(step % 3 - 1), Real(step * .01), Real(-7.25));
        const auto unit = Transform(Vec::Zero(), rotation, Vec(1,1,1)).ToMatrix();
        const auto product = Matrix::Scale(scale) * unit * Matrix::Translation(position);
        const Transform value(position, rotation, scale);
        CHECK(value.HasSameMatrix(Transform(position,rotation,scale)));
        const auto direct = value.ToMatrix();
        for (int r = 0; r < 4; ++r)
            for (int c = 0; c < 4; ++c)
                REQUIRE(direct.At(r, c) == product.At(r, c));
        auto cached = Transform::FromMatrix(product);
        CHECK(cached.HasSameMatrix(value));
        cached.SetLocation(position + Vec(1, 0, 0));
        CHECK_FALSE(cached.HasSameMatrix(value));
        auto shear = product;
        shear.Set(2, 1, shear.At(2, 1) + Real(.125));
        CHECK_FALSE(Transform::FromMatrix(shear).HasSameMatrix(value));
    }
    auto changed = Transform::Identity();
    changed.SetScale(Vec(std::nextafter(Real(1),Real(2)),Real(1),Real(1)));
    CHECK_FALSE(changed.HasSameMatrix(Transform::Identity()));
    auto invalid = Transform::Identity();
    invalid.SetScale(Vec(std::numeric_limits<Real>::quiet_NaN(),1,1));
    CHECK_FALSE(invalid.HasSameMatrix(invalid));
    const auto q = Quat::FromAxisAngleDegrees(Vec(0,0,1), Real(67));
    CHECK(Transform(Vec::Zero(), q, Vec::Zero()).HasSameMatrix(
        Transform(Vec::Zero(), Quat::Identity(), Vec::Zero())));
    CHECK(Transform(Vec::Zero(), q, Vec(1,1,1)).HasSameMatrix(
        Transform(Vec::Zero(), Quat(-q.X(),-q.Y(),-q.Z(),-q.W()), Vec(1,1,1))));
}

TEST_CASE("Transform default and identity are no-op transforms", "[Math][Transform]")
{
    const Ant::Math::Transform defaultTransform;
    const Ant::Math::Transform identity = Ant::Math::Transform::Identity();
    const Ant::Math::Vector3 point(1.0f, 2.0f, 3.0f);

    CheckVector3(defaultTransform.GetPosition(), 0.0f, 0.0f, 0.0f);
    CHECK(defaultTransform.GetRotation().IsNearlyEqual(Ant::Math::Quaternion::Identity()));
    CheckVector3(defaultTransform.GetScale(), 1.0f, 1.0f, 1.0f);
    CHECK(defaultTransform.IsNearlyEqual(identity));
    CheckVector3(identity.TransformPoint(point), 1.0f, 2.0f, 3.0f);
    CheckVector3(identity.TransformVector(point), 1.0f, 2.0f, 3.0f);
}

TEST_CASE("Transform constructor and setters expose position rotation and scale", "[Math][Transform]")
{
    const Ant::Math::Quaternion yaw90 = Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3(0.0f, 0.0f, 1.0f), 90.0f);
    Ant::Math::Transform transform(Ant::Math::Vector3(1.0f, 2.0f, 3.0f), yaw90, Ant::Math::Vector3(2.0f, 3.0f, 4.0f));

    CheckVector3(transform.GetPosition(), 1.0f, 2.0f, 3.0f);
    CHECK(transform.GetRotation().IsNearlyEqual(yaw90));
    CheckVector3(transform.GetScale(), 2.0f, 3.0f, 4.0f);

    const Ant::Math::Quaternion pitch90 = Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3(0.0f, 1.0f, 0.0f), 90.0f);
    transform.SetPosition(Ant::Math::Vector3(4.0f, 5.0f, 6.0f));
    transform.SetRotation(pitch90);
    transform.SetScale(Ant::Math::Vector3(5.0f, 6.0f, 7.0f));

    CheckVector3(transform.GetPosition(), 4.0f, 5.0f, 6.0f);
    CHECK(transform.GetRotation().IsNearlyEqual(pitch90));
    CheckVector3(transform.GetScale(), 5.0f, 6.0f, 7.0f);
}

TEST_CASE("Transform exposes location translation scale and inverse synonyms", "[Math][Transform]")
{
    const Ant::Math::Quaternion yaw90 = Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3(0.0f, 0.0f, 1.0f), 90.0f);
    Ant::Math::Transform transform(Ant::Math::Vector3(1.0f, 2.0f, 3.0f), yaw90, Ant::Math::Vector3(2.0f, 2.0f, 2.0f));

    CheckVector3(transform.GetLocation(), 1.0f, 2.0f, 3.0f);
    CheckVector3(transform.GetTranslation(), 1.0f, 2.0f, 3.0f);
    CheckVector3(transform.GetScale3D(), 2.0f, 2.0f, 2.0f);

    transform.SetLocation(Ant::Math::Vector3(4.0f, 5.0f, 6.0f));
    transform.SetTranslation(Ant::Math::Vector3(7.0f, 8.0f, 9.0f));
    transform.SetScale3D(Ant::Math::Vector3(3.0f, 3.0f, 3.0f));

    CheckVector3(transform.GetPosition(), 7.0f, 8.0f, 9.0f);
    CheckVector3(transform.GetScale(), 3.0f, 3.0f, 3.0f);

    const Ant::Math::Vector3 point(1.0f, 0.0f, 0.0f);
    const Ant::Math::Vector3 transformed = transform.TransformPosition(point);
    CheckVector3(transform.InverseTransformPosition(transformed), 1.0f, 0.0f, 0.0f);
    CHECK(transform.Inverse().TransformPoint(transform.TransformPoint(point)).IsNearlyEqual(point, 0.00001f));
    CHECK(transform.Equals(transform));
}

TEST_CASE("Transform applies scale rotation and translation to points and vectors", "[Math][Transform]")
{
    const Ant::Math::Quaternion yaw90 = Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3(0.0f, 0.0f, 1.0f), 90.0f);
    const Ant::Math::Transform transform(Ant::Math::Vector3(10.0f, 20.0f, 30.0f), yaw90, Ant::Math::Vector3(2.0f, 3.0f, 4.0f));

    CheckVector3(transform.TransformVector(Ant::Math::Vector3(1.0f, 2.0f, 3.0f)), -6.0f, 2.0f, 12.0f);
    CheckVector3(transform.TransformPoint(Ant::Math::Vector3(1.0f, 2.0f, 3.0f)), 4.0f, 22.0f, 42.0f);
}

TEST_CASE("Transform inverse paths undo point and vector transforms", "[Math][Transform]")
{
    const Ant::Math::Quaternion yaw90 = Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3(0.0f, 0.0f, 1.0f), 90.0f);
    const Ant::Math::Transform transform(Ant::Math::Vector3(10.0f, 20.0f, 30.0f), yaw90, Ant::Math::Vector3(2.0f, 3.0f, 4.0f));
    const Ant::Math::Vector3 point(1.0f, 2.0f, 3.0f);
    const Ant::Math::Vector3 vector(4.0f, 5.0f, 6.0f);

    CheckVector3(transform.InverseTransformPoint(transform.TransformPoint(point)), 1.0f, 2.0f, 3.0f);
    CheckVector3(transform.InverseTransformVector(transform.TransformVector(vector)), 4.0f, 5.0f, 6.0f);

    const Ant::Math::Transform zeroScale(Ant::Math::Vector3::Zero(), Ant::Math::Quaternion::Identity(), Ant::Math::Vector3(0.0f, 2.0f, 0.0f));
    CheckVector3(zeroScale.InverseTransformVector(Ant::Math::Vector3(5.0f, 6.0f, 7.0f)), 0.0f, 3.0f, 0.0f);
}

TEST_CASE("Transform Inversed returns a transform that undoes simple TRS", "[Math][Transform]")
{
    const Ant::Math::Quaternion yaw90 = Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3(0.0f, 0.0f, 1.0f), 90.0f);
    const Ant::Math::Transform transform(Ant::Math::Vector3(10.0f, 20.0f, 30.0f), yaw90, Ant::Math::Vector3(2.0f, 2.0f, 2.0f));
    const Ant::Math::Transform inverse = transform.Inversed();
    const Ant::Math::Vector3 point(1.0f, 2.0f, 3.0f);
    const Ant::Math::Vector3 vector(4.0f, 5.0f, 6.0f);

    CheckVector3(inverse.TransformPoint(transform.TransformPoint(point)), 1.0f, 2.0f, 3.0f);
    CheckVector3(inverse.TransformVector(transform.TransformVector(vector)), 4.0f, 5.0f, 6.0f);
}

TEST_CASE("Transform Inversed preserves non-uniform scale with rotation", "[Math][Transform]")
{
    const Ant::Math::Quaternion yaw90 = Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3(0.0f, 0.0f, 1.0f), 90.0f);
    const Ant::Math::Transform transform(Ant::Math::Vector3(3.0f, 4.0f, 5.0f), yaw90, Ant::Math::Vector3(2.0f, 3.0f, 4.0f));
    const Ant::Math::Transform inverse = transform.Inversed();
    const Ant::Math::Vector3 point(1.0f, 2.0f, 3.0f);
    const Ant::Math::Vector3 vector(1.0f, 0.0f, 0.0f);

    CheckVector3(inverse.TransformPoint(transform.TransformPoint(point)), 1.0f, 2.0f, 3.0f);
    CheckVector3(inverse.TransformVector(transform.TransformVector(vector)), 1.0f, 0.0f, 0.0f);
}

TEST_CASE("Transform ToMatrix matches point and vector transforms", "[Math][Transform]")
{
    const Ant::Math::Quaternion yaw90 = Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3(0.0f, 0.0f, 1.0f), 90.0f);
    const Ant::Math::Transform transform(Ant::Math::Vector3(10.0f, 20.0f, 30.0f), yaw90, Ant::Math::Vector3(2.0f, 3.0f, 4.0f));
    const Ant::Math::Matrix4x4 matrix = transform.ToMatrix();
    const Ant::Math::Vector3 point(1.0f, 2.0f, 3.0f);
    const Ant::Math::Vector3 vector(4.0f, 5.0f, 6.0f);

    CHECK(matrix.At(3, 0) == Catch::Approx(10.0f));
    CHECK(matrix.At(3, 1) == Catch::Approx(20.0f));
    CHECK(matrix.At(3, 2) == Catch::Approx(30.0f));
    CHECK(matrix.At(3, 3) == Catch::Approx(1.0f));
    CHECK(matrix.TransformPoint(point).IsNearlyEqual(transform.TransformPoint(point)));
    CHECK(matrix.TransformVector(vector).IsNearlyEqual(transform.TransformVector(vector)));
}

TEST_CASE("Transform FromMatrix round-trips simple TRS matrices", "[Math][Transform]")
{
    const Ant::Math::Quaternion rotation = Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3(0.0f, 0.0f, 1.0f), 45.0f);
    const Ant::Math::Transform transform(Ant::Math::Vector3(3.0f, 4.0f, 5.0f), rotation, Ant::Math::Vector3(2.0f, 3.0f, 4.0f));

    const Ant::Math::Transform roundTrip = Ant::Math::Transform::FromMatrix(transform.ToMatrix());

    CheckTransformNearlyEqual(roundTrip, transform, 0.0001f);
}

TEST_CASE("Transform FromMatrix preserves negative scale matrices", "[Math][Transform]")
{
    const Ant::Math::Transform transform(
        Ant::Math::Vector3(3.0f, 4.0f, 5.0f),
        Ant::Math::Quaternion::Identity(),
        Ant::Math::Vector3(-2.0f, 3.0f, 4.0f));
    const Ant::Math::Transform roundTrip = Ant::Math::Transform::FromMatrix(transform.ToMatrix());
    const Ant::Math::Vector3 vector(1.0f, 2.0f, 3.0f);

    CHECK(roundTrip.ToMatrix().TransformVector(vector).IsNearlyEqual(transform.ToMatrix().TransformVector(vector)));
    CHECK(roundTrip.ToMatrix().TransformPoint(vector).IsNearlyEqual(transform.ToMatrix().TransformPoint(vector)));
}

TEST_CASE("Editing a rotation after matrix decomposition preserves mirrored scale", "[Math][Transform]")
{
    using namespace Ant::Math;
    const Vector3 position(3.0, 4.0, 5.0);
    const auto rotation = Quaternion::FromAxisAngleDegrees(Vector3(1.0, -2.0, 3.0).Normalized(), 79.0);
    const auto editedRotation = Quaternion::FromAxisAngleDegrees(Vector3::UnitY(), 32.0);
    const Vector3 signedScale(-2.0, 3.0, 4.0);
    for (const Vector3 scale : {signedScale, Vector3(2.0, -3.0, 4.0),
        Vector3(2.0, 3.0, -4.0), Vector3(-2.0, -3.0, -4.0)})
    {
        const auto matrix = Transform(position, rotation, scale).ToMatrix();
        auto loaded = Transform::FromMatrix(matrix);
        CHECK(loaded.GetScale().IsNearlyEqual(signedScale));
        CHECK(loaded.GetRotation().IsNormalized());
        const Transform pureRotation(Vector3::Zero(), loaded.GetRotation(), Vector3(1.0, 1.0, 1.0));
        CHECK(pureRotation.ToMatrix().RotDeterminant() == Catch::Approx(1.0));
        CHECK(Transform(position, loaded.GetRotation(), loaded.GetScale()).ToMatrix().IsNearlyEqual(matrix));

        loaded.SetRotation(editedRotation);
        const auto expected = Transform(position, editedRotation, signedScale).ToMatrix();
        CHECK(loaded.ToMatrix().IsNearlyEqual(expected));
        CHECK(loaded.ToMatrix().RotDeterminant() == Catch::Approx(-24.0));
    }
}

TEST_CASE("Decomposition of collapsed axes retains the surviving transform directions", "[Math][Transform]")
{
    using namespace Ant::Math;
    const auto rotation = Quaternion::FromAxisAngleDegrees(Vector3(1.0, 2.0, 3.0).Normalized(), 58.0);
    for (const Vector3 scale : {Vector3(0.0, -3.0, 4.0), Vector3(-2.0, 0.0, 4.0),
        Vector3(2.0, -3.0, 0.0), Vector3(0.0, 0.0, -4.0), Vector3(0.0, 3.0, 0.0),
        Vector3(-2.0, 0.0, 0.0), Vector3::Zero()})
    {
        const auto matrix = Transform(Vector3::Zero(), rotation, scale).ToMatrix();
        auto loaded = Transform::FromMatrix(matrix);
        REQUIRE(loaded.IsValid());
        CHECK(loaded.GetScale().IsNearlyEqual(Vector3(std::abs(scale.X()), std::abs(scale.Y()), std::abs(scale.Z()))));
        loaded.SetRotation(loaded.GetRotation());
        CHECK(loaded.ToMatrix().IsNearlyEqual(matrix));
        CHECK(loaded.ToMatrix().RotDeterminant() == Catch::Approx(0.0).margin(1.0e-12));
    }
}

TEST_CASE("Transform setters clear matrix override state", "[Math][Transform]")
{
    Ant::Math::Transform transform = Ant::Math::Transform::FromMatrix(
        Ant::Math::Matrix4x4::Translation(Ant::Math::Vector3(1.0f, 2.0f, 3.0f)));

    transform.SetPosition(Ant::Math::Vector3(10.0f, 20.0f, 30.0f));
    CheckVector3(transform.TransformPoint(Ant::Math::Vector3::Zero()), 10.0f, 20.0f, 30.0f);

    transform = Ant::Math::Transform::FromMatrix(Ant::Math::Matrix4x4::Translation(Ant::Math::Vector3(1.0f, 2.0f, 3.0f)));
    transform.SetScale(Ant::Math::Vector3(2.0f, 3.0f, 4.0f));
    CheckVector3(transform.TransformVector(Ant::Math::Vector3(1.0f, 1.0f, 1.0f)), 2.0f, 3.0f, 4.0f);

    transform = Ant::Math::Transform::FromMatrix(Ant::Math::Matrix4x4::Translation(Ant::Math::Vector3(1.0f, 2.0f, 3.0f)));
    transform.SetRotation(Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3(0.0f, 0.0f, 1.0f), 90.0f));
    CheckVector3(transform.TransformVector(Ant::Math::Vector3(1.0f, 0.0f, 0.0f)), 0.0f, 1.0f, 0.0f);
}

TEST_CASE("Transform position setter preserves matrix override linear part", "[Math][Transform]")
{
    Ant::Math::Transform transform = Ant::Math::Transform::FromMatrix(
        Ant::Math::Matrix4x4::Scale(Ant::Math::Vector3(-2.0f, 3.0f, 4.0f))
        * Ant::Math::Matrix4x4::Translation(Ant::Math::Vector3(1.0f, 2.0f, 3.0f)));

    transform.SetPosition(Ant::Math::Vector3(10.0f, 20.0f, 30.0f));

    CheckVector3(transform.TransformVector(Ant::Math::Vector3(1.0f, 2.0f, 3.0f)), -2.0f, 6.0f, 12.0f);
    CheckVector3(transform.TransformPoint(Ant::Math::Vector3::Zero()), 10.0f, 20.0f, 30.0f);
}

TEST_CASE("Transform parent child composition applies child then parent", "[Math][Transform]")
{
    const Ant::Math::Quaternion yaw90 = Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3(0.0f, 0.0f, 1.0f), 90.0f);
    const Ant::Math::Transform parent(Ant::Math::Vector3(10.0f, 0.0f, 0.0f), yaw90, Ant::Math::Vector3(1.0f, 1.0f, 1.0f));
    const Ant::Math::Transform child(Ant::Math::Vector3(0.0f, 2.0f, 0.0f), Ant::Math::Quaternion::Identity(), Ant::Math::Vector3(2.0f, 2.0f, 2.0f));
    const Ant::Math::Transform combined = parent * child;
    const Ant::Math::Vector3 point(1.0f, 0.0f, 0.0f);

    CHECK(combined.TransformPoint(point).IsNearlyEqual(parent.TransformPoint(child.TransformPoint(point))));
    CheckVector3(combined.GetPosition(), 8.0f, 0.0f, 0.0f);
    CheckVector3(combined.GetScale(), 2.0f, 2.0f, 2.0f);
}

TEST_CASE("Transform parent child composition preserves shear-producing matrices", "[Math][Transform]")
{
    const Ant::Math::Transform parent(
        Ant::Math::Vector3(5.0f, 0.0f, 0.0f),
        Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3(0.0f, 0.0f, 1.0f), 90.0f),
        Ant::Math::Vector3(2.0f, 3.0f, 4.0f));
    const Ant::Math::Transform child(
        Ant::Math::Vector3(0.0f, 2.0f, 0.0f),
        Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3(0.0f, 1.0f, 0.0f), 45.0f),
        Ant::Math::Vector3(1.0f, 2.0f, 1.0f));
    const Ant::Math::Transform combined = parent * child;
    const Ant::Math::Vector3 point(1.0f, 0.0f, 3.0f);

    CHECK(combined.TransformPoint(point).IsNearlyEqual(parent.TransformPoint(child.TransformPoint(point)), 0.0001f));
}

TEST_CASE("Transform handles non-uniform scale with rotation", "[Math][Transform]")
{
    const Ant::Math::Quaternion pitch90 = Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3(0.0f, 1.0f, 0.0f), 90.0f);
    const Ant::Math::Transform transform(Ant::Math::Vector3::Zero(), pitch90, Ant::Math::Vector3(2.0f, 3.0f, 4.0f));

    CheckVector3(transform.TransformVector(Ant::Math::Vector3(1.0f, 1.0f, 1.0f)), 4.0f, 3.0f, -2.0f);
    CheckVector3(transform.InverseTransformVector(Ant::Math::Vector3(4.0f, 3.0f, -2.0f)), 1.0f, 1.0f, 1.0f);
}

TEST_CASE("Transform nearly-equal checks compare position rotation and scale", "[Math][Transform]")
{
    const Ant::Math::Transform base(
        Ant::Math::Vector3(1.0f, 2.0f, 3.0f),
        Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3(0.0f, 0.0f, 1.0f), 30.0f),
        Ant::Math::Vector3(4.0f, 5.0f, 6.0f));
    const Ant::Math::Transform close(
        Ant::Math::Vector3(1.000000001, 1.999999999, 3.000000001),
        Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3(0.0f, 0.0f, 1.0f), 30.000000001),
        Ant::Math::Vector3(4.000000001, 4.999999999, 6.000000001));
    const Ant::Math::Transform differentScale(
        base.GetPosition(),
        base.GetRotation(),
        Ant::Math::Vector3(4.0f, 5.0f, 7.0f));

    CHECK(base.IsNearlyEqual(close));
    CHECK_FALSE(base.IsNearlyEqual(differentScale));
}
