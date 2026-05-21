#include "Math/MatrixTypes.h"

#include <catch_amalgamated.hpp>

#include <type_traits>

namespace
{
    template <typename VectorType, typename T>
    void CheckVector3(const VectorType& value, T x, T y, T z)
    {
        CHECK(value.X() == Catch::Approx(x).margin(static_cast<double>(Ant::Math::RealTraits<T>::KindaSmallNumber * T{ 10 })));
        CHECK(value.Y() == Catch::Approx(y).margin(static_cast<double>(Ant::Math::RealTraits<T>::KindaSmallNumber * T{ 10 })));
        CHECK(value.Z() == Catch::Approx(z).margin(static_cast<double>(Ant::Math::RealTraits<T>::KindaSmallNumber * T{ 10 })));
    }
}

TEST_CASE("Matrix wrapper aliases default to double and expose explicit float aliases", "[Math][MatrixTypes]")
{
    STATIC_REQUIRE(std::is_same_v<Ant::Math::TranslationMatrix, Ant::Math::TTranslationMatrix<double>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::ScaleMatrix, Ant::Math::TScaleMatrix<double>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::RotationMatrix, Ant::Math::TRotationMatrix<double>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::RotationTranslationMatrix, Ant::Math::TRotationTranslationMatrix<double>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::ScaleRotationTranslationMatrix, Ant::Math::TScaleRotationTranslationMatrix<double>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::QuatRotationTranslationMatrix, Ant::Math::TQuatRotationTranslationMatrix<double>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::QuatRotationMatrix, Ant::Math::TQuatRotationMatrix<double>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::InverseRotationMatrix, Ant::Math::TInverseRotationMatrix<double>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::RotationAboutPointMatrix, Ant::Math::TRotationAboutPointMatrix<double>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::PerspectiveMatrix, Ant::Math::TPerspectiveMatrix<double>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::OrthoMatrix, Ant::Math::TOrthoMatrix<double>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::MirrorMatrix, Ant::Math::TMirrorMatrix<double>>);

    STATIC_REQUIRE(std::is_same_v<Ant::Math::TranslationMatrixf::RealType, float>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::ScaleMatrixf::RealType, float>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::RotationMatrixf::RealType, float>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::RotationTranslationMatrixf::RealType, float>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::ScaleRotationTranslationMatrixf::RealType, float>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::QuatRotationTranslationMatrixf::RealType, float>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::QuatRotationMatrixf::RealType, float>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::InverseRotationMatrixf::RealType, float>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::RotationAboutPointMatrixf::RealType, float>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::PerspectiveMatrixf::RealType, float>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::OrthoMatrixf::RealType, float>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::MirrorMatrixf::RealType, float>);

    STATIC_REQUIRE(std::is_same_v<Ant::Math::TranslationMatrixd::RealType, double>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::ScaleMatrixd::RealType, double>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::RotationMatrixd::RealType, double>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::RotationTranslationMatrixd::RealType, double>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::ScaleRotationTranslationMatrixd::RealType, double>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::QuatRotationTranslationMatrixd::RealType, double>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::QuatRotationMatrixd::RealType, double>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::InverseRotationMatrixd::RealType, double>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::RotationAboutPointMatrixd::RealType, double>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::PerspectiveMatrixd::RealType, double>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::OrthoMatrixd::RealType, double>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::MirrorMatrixd::RealType, double>);
}

TEST_CASE("Matrix wrapper types match Matrix4x4 construction helpers", "[Math][MatrixTypes]")
{
    const Ant::Math::Vector3 point(1.0, 2.0, 3.0);
    const Ant::Math::TranslationMatrix translation(Ant::Math::Vector3(10.0, 20.0, 30.0));
    const Ant::Math::ScaleMatrix scale(Ant::Math::Vector3(2.0, 3.0, 4.0));
    const Ant::Math::RotationMatrix rotation = Ant::Math::RotationMatrix::YawPitchRollDegrees(90.0, 0.0, 0.0);

    STATIC_REQUIRE(std::is_same_v<decltype(translation.ToMatrix4x4()), Ant::Math::Matrix4x4>);
    STATIC_REQUIRE(std::is_same_v<decltype(translation.TransformPoint(point)), Ant::Math::Vector3>);

    CheckVector3(translation.TransformPoint(point), 11.0, 22.0, 33.0);
    CheckVector3(translation.ToMatrix4x4().TransformPoint(point), 11.0, 22.0, 33.0);
    CheckVector3(scale.TransformVector(point), 2.0, 6.0, 12.0);
    CheckVector3(rotation.TransformVector(Ant::Math::Vector3(1.0, 0.0, 0.0)), 0.0, 1.0, 0.0);
}

TEST_CASE("Float matrix wrapper aliases preserve render-space behavior", "[Math][MatrixTypes]")
{
    const Ant::Math::Vector3f point(1.0f, 2.0f, 3.0f);
    const Ant::Math::TranslationMatrixf translation(Ant::Math::Vector3f(10.0f, 20.0f, 30.0f));
    const Ant::Math::ScaleMatrixf scale(Ant::Math::Vector3f(2.0f, 3.0f, 4.0f));
    const Ant::Math::RotationMatrixf rotation = Ant::Math::RotationMatrixf::YawPitchRollDegrees(90.0f, 0.0f, 0.0f);

    STATIC_REQUIRE(std::is_same_v<decltype(translation.ToMatrix4x4()), Ant::Math::Matrix4x4f>);
    STATIC_REQUIRE(std::is_same_v<decltype(translation.TransformPoint(point)), Ant::Math::Vector3f>);

    CheckVector3(translation.TransformPoint(point), 11.0f, 22.0f, 33.0f);
    CheckVector3(translation.ToMatrix4x4().TransformPoint(point), 11.0f, 22.0f, 33.0f);
    CheckVector3(scale.TransformVector(point), 2.0f, 6.0f, 12.0f);
    CheckVector3(rotation.TransformVector(Ant::Math::Vector3f(1.0f, 0.0f, 0.0f)), 0.0f, 1.0f, 0.0f);
}

TEST_CASE("Named transform matrix builders follow row-vector TRS order", "[Math][MatrixTypes]")
{
    const Ant::Math::Rotator rotation(0.0, 90.0, 0.0);
    const Ant::Math::Quaternion quat = Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3::UnitZ(), 90.0);
    const Ant::Math::Vector3 translation(10.0, 20.0, 30.0);
    const Ant::Math::Vector3 point(1.0, 0.0, 0.0);

    const Ant::Math::RotationTranslationMatrix rotationTranslation(rotation, translation);
    const Ant::Math::ScaleRotationTranslationMatrix scaleRotationTranslation(
        Ant::Math::Vector3(2.0, 3.0, 4.0),
        rotation,
        translation);
    const Ant::Math::QuatRotationTranslationMatrix quatRotationTranslation(quat, translation);

    CheckVector3(rotationTranslation.TransformPoint(point), 10.0, 21.0, 30.0);
    CheckVector3(scaleRotationTranslation.TransformPoint(point), 10.0, 22.0, 30.0);
    CheckVector3(quatRotationTranslation.TransformPoint(point), 10.0, 21.0, 30.0);
}

TEST_CASE("Named rotation matrix builders expose quat inverse and pivot helpers", "[Math][MatrixTypes]")
{
    const Ant::Math::Rotator yaw(0.0, 90.0, 0.0);
    const Ant::Math::Quaternion quat = Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3::UnitZ(), 90.0);

    const Ant::Math::QuatRotationMatrix quatRotation(quat);
    const Ant::Math::InverseRotationMatrix inverseRotation(yaw);
    const Ant::Math::RotationAboutPointMatrix aboutPoint(yaw, Ant::Math::Vector3(10.0, 0.0, 0.0));

    CheckVector3(quatRotation.TransformVector(Ant::Math::Vector3(1.0, 0.0, 0.0)), 0.0, 1.0, 0.0);
    CheckVector3(inverseRotation.TransformVector(Ant::Math::Vector3(0.0, 1.0, 0.0)), 1.0, 0.0, 0.0);
    CheckVector3(aboutPoint.TransformPoint(Ant::Math::Vector3(11.0, 0.0, 0.0)), 10.0, 1.0, 0.0);
}

TEST_CASE("Projection matrix wrappers expose D3D left handed matrices", "[Math][MatrixTypes]")
{
    const Ant::Math::PerspectiveMatrix perspective(90.0, 2.0, 0.5, 100.5);
    const Ant::Math::OrthoMatrix orthographic(8.0, 4.0, 0.5, 100.5);

    CHECK(perspective.ToMatrix4x4().At(0, 0) == Catch::Approx(0.5));
    CHECK(perspective.ToMatrix4x4().At(2, 3) == Catch::Approx(1.0));
    CHECK(perspective.ToMatrix4x4().At(3, 2) == Catch::Approx(-0.5025));
    CHECK(orthographic.ToMatrix4x4().At(0, 0) == Catch::Approx(0.25));
    CHECK(orthographic.ToMatrix4x4().At(1, 1) == Catch::Approx(0.5));
    CHECK(orthographic.ToMatrix4x4().At(3, 3) == Catch::Approx(1.0));
}

TEST_CASE("MirrorMatrix reflects points and vectors across planes", "[Math][MatrixTypes]")
{
    const Ant::Math::MirrorMatrix mirrorX(Ant::Math::Plane(Ant::Math::Vector3(1.0, 0.0, 0.0), 0.0));
    const Ant::Math::MirrorMatrix mirrorOffset(Ant::Math::Plane(Ant::Math::Vector3(1.0, 0.0, 0.0), -2.0));

    CheckVector3(mirrorX.TransformPoint(Ant::Math::Vector3(3.0, 4.0, 5.0)), -3.0, 4.0, 5.0);
    CheckVector3(mirrorX.TransformVector(Ant::Math::Vector3(3.0, 4.0, 5.0)), -3.0, 4.0, 5.0);
    CheckVector3(mirrorOffset.TransformPoint(Ant::Math::Vector3(5.0, 1.0, 1.0)), -1.0, 1.0, 1.0);
}
