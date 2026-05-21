#include "Math/TransformCalculus2D.h"

#include <catch_amalgamated.hpp>

#include <type_traits>

namespace
{
    template <typename T>
    void CheckVectorNear(const Ant::Math::TVector2<T>& actual, T expectedX, T expectedY, T tolerance)
    {
        CHECK(actual.X() == Catch::Approx(expectedX).margin(tolerance));
        CHECK(actual.Y() == Catch::Approx(expectedY).margin(tolerance));
    }
}

TEST_CASE("2D transform calculus exposes template and precision aliases", "[Math][TransformCalculus2D]")
{
    STATIC_CHECK(std::is_same_v<Ant::Math::Scale2, Ant::Math::TScale2<Ant::Math::WorldReal>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Scale2f, Ant::Math::TScale2<Ant::Math::RenderReal>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Scale2d, Ant::Math::TScale2<double>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Shear2, Ant::Math::TShear2<Ant::Math::WorldReal>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Quat2, Ant::Math::TQuat2<Ant::Math::WorldReal>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Matrix2x2, Ant::Math::TMatrix2x2<Ant::Math::WorldReal>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Transform2, Ant::Math::TTransform2<Ant::Math::WorldReal>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Transform2f, Ant::Math::TTransform2<Ant::Math::RenderReal>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Transform2d, Ant::Math::TTransform2<double>>);
}

TEST_CASE("2D scale shear rotation and matrix transforms preserve row-vector semantics", "[Math][TransformCalculus2D]")
{
    using Vector = Ant::Math::TVector2<double>;

    const Ant::Math::TScale2<double> scale(Vector(2.0, 3.0));
    CheckVectorNear(scale.TransformPoint(Vector(4.0, 5.0)), 8.0, 15.0, 1.0e-12);
    CheckVectorNear(scale.Inversed().TransformPoint(Vector(8.0, 15.0)), 4.0, 5.0, 1.0e-12);

    const Ant::Math::TShear2<double> shear(2.0, -0.5);
    CheckVectorNear(shear.TransformVector(Vector(4.0, 5.0)), 14.0, 3.0, 1.0e-12);
    CheckVectorNear(shear.Inversed().TransformVector(shear.TransformVector(Vector(4.0, 5.0))), 4.0, 5.0, 1.0e-12);

    const Ant::Math::TQuat2<double> quarterTurn = Ant::Math::TQuat2<double>::FromDegrees(90.0);
    CheckVectorNear(quarterTurn.TransformVector(Vector(1.0, 0.0)), 0.0, 1.0, 1.0e-12);
    CheckVectorNear(quarterTurn.Inversed().TransformVector(Vector(0.0, 1.0)), 1.0, 0.0, 1.0e-12);

    const Ant::Math::TMatrix2x2<double> matrix =
        Ant::Math::TMatrix2x2<double>::Scale(Vector(2.0, 3.0))
        * Ant::Math::TMatrix2x2<double>::RotationDegrees(90.0);
    CheckVectorNear(matrix.TransformVector(Vector(1.0, 0.0)), 0.0, 2.0, 1.0e-12);
    CheckVectorNear(matrix.Inversed().TransformVector(matrix.TransformVector(Vector(1.0, 0.0))), 1.0, 0.0, 1.0e-12);
}

TEST_CASE("2D transform applies inverse and composition consistently", "[Math][TransformCalculus2D]")
{
    using Vector = Ant::Math::TVector2<double>;
    using Rotation = Ant::Math::TQuat2<double>;
    using Transform = Ant::Math::TTransform2<double>;

    const Transform transform(Vector(3.0, 4.0), Rotation::FromDegrees(90.0), Vector(2.0, 2.0));
    const Vector transformed = transform.TransformPoint(Vector(1.0, 0.0));
    CheckVectorNear(transformed, 3.0, 6.0, 1.0e-12);
    CheckVectorNear(transform.InverseTransformPoint(transformed), 1.0, 0.0, 1.0e-12);

    const Transform parent(Vector::Zero(), Rotation::FromDegrees(90.0), Vector(1.0, 1.0));
    const Transform child(Vector(2.0, 0.0), Rotation::FromDegrees(0.0), Vector(1.0, 1.0));
    const Transform combined = parent * child;
    CheckVectorNear(combined.TransformPoint(Vector::Zero()), 0.0, 2.0, 1.0e-12);
}
