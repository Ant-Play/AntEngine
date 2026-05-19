#include <Ant/Math/MatrixTypes.h>

#include <catch_amalgamated.hpp>

namespace
{
    void CheckVector3(const Ant::Math::Vector3f& value, float x, float y, float z)
    {
        CHECK(value.X() == Catch::Approx(x).margin(0.00001f));
        CHECK(value.Y() == Catch::Approx(y).margin(0.00001f));
        CHECK(value.Z() == Catch::Approx(z).margin(0.00001f));
    }
}

TEST_CASE("Matrix wrapper types match Matrix4x4 construction helpers", "[Math][MatrixTypes]")
{
    const Ant::Math::Vector3f point(1.0f, 2.0f, 3.0f);
    const Ant::Math::TranslationMatrix translation(Ant::Math::Vector3f(10.0f, 20.0f, 30.0f));
    const Ant::Math::ScaleMatrix scale(Ant::Math::Vector3f(2.0f, 3.0f, 4.0f));
    const Ant::Math::RotationMatrix rotation = Ant::Math::RotationMatrix::YawPitchRollDegrees(90.0f, 0.0f, 0.0f);

    CheckVector3(translation.TransformPoint(point), 11.0f, 22.0f, 33.0f);
    CheckVector3(translation.ToMatrix4x4().TransformPoint(point), 11.0f, 22.0f, 33.0f);
    CheckVector3(scale.TransformVector(point), 2.0f, 6.0f, 12.0f);
    CheckVector3(rotation.TransformVector(Ant::Math::Vector3f(1.0f, 0.0f, 0.0f)), 0.0f, 1.0f, 0.0f);
}

TEST_CASE("Projection matrix wrappers expose D3D left handed matrices", "[Math][MatrixTypes]")
{
    const Ant::Math::PerspectiveMatrix perspective(90.0f, 2.0f, 0.5f, 100.5f);
    const Ant::Math::OrthoMatrix orthographic(8.0f, 4.0f, 0.5f, 100.5f);

    CHECK(perspective.ToMatrix4x4().At(0, 0) == Catch::Approx(0.5f));
    CHECK(perspective.ToMatrix4x4().At(2, 3) == Catch::Approx(1.0f));
    CHECK(perspective.ToMatrix4x4().At(3, 2) == Catch::Approx(-0.5025f));
    CHECK(orthographic.ToMatrix4x4().At(0, 0) == Catch::Approx(0.25f));
    CHECK(orthographic.ToMatrix4x4().At(1, 1) == Catch::Approx(0.5f));
    CHECK(orthographic.ToMatrix4x4().At(3, 3) == Catch::Approx(1.0f));
}

TEST_CASE("MirrorMatrix reflects points and vectors across planes", "[Math][MatrixTypes]")
{
    const Ant::Math::MirrorMatrix mirrorX(Ant::Math::Planef(Ant::Math::Vector3f(1.0f, 0.0f, 0.0f), 0.0f));
    const Ant::Math::MirrorMatrix mirrorOffset(Ant::Math::Planef(Ant::Math::Vector3f(1.0f, 0.0f, 0.0f), -2.0f));

    CheckVector3(mirrorX.TransformPoint(Ant::Math::Vector3f(3.0f, 4.0f, 5.0f)), -3.0f, 4.0f, 5.0f);
    CheckVector3(mirrorX.TransformVector(Ant::Math::Vector3f(3.0f, 4.0f, 5.0f)), -3.0f, 4.0f, 5.0f);
    CheckVector3(mirrorOffset.TransformPoint(Ant::Math::Vector3f(5.0f, 1.0f, 1.0f)), -1.0f, 1.0f, 1.0f);
}
