#include <Ant/Math/VectorizedMath.h>

#include <catch_amalgamated.hpp>

namespace
{
    void CheckRegister(const Ant::Math::VectorRegister4f& value, float x, float y, float z, float w)
    {
        CHECK(value.Lane(0) == Catch::Approx(x).margin(0.00001f));
        CHECK(value.Lane(1) == Catch::Approx(y).margin(0.00001f));
        CHECK(value.Lane(2) == Catch::Approx(z).margin(0.00001f));
        CHECK(value.Lane(3) == Catch::Approx(w).margin(0.00001f));
    }

    Ant::Math::VectorRegister4f MakeRegister(const Ant::Math::Quaternion& value)
    {
        return Ant::Math::VectorRegister4f::Make(
            static_cast<float>(value.X()),
            static_cast<float>(value.Y()),
            static_cast<float>(value.Z()),
            static_cast<float>(value.W()));
    }
}

TEST_CASE("VectorizedMath round-trips Matrix4x4 rows through vector registers", "[Math][VectorizedMath]")
{
    const Ant::Math::VectorRegister4f row0 = Ant::Math::VectorRegister4f::Make(1.0f, 2.0f, 3.0f, 4.0f);
    const Ant::Math::VectorRegister4f row1 = Ant::Math::VectorRegister4f::Make(5.0f, 6.0f, 7.0f, 8.0f);
    const Ant::Math::VectorRegister4f row2 = Ant::Math::VectorRegister4f::Make(9.0f, 10.0f, 11.0f, 12.0f);
    const Ant::Math::VectorRegister4f row3 = Ant::Math::VectorRegister4f::Make(13.0f, 14.0f, 15.0f, 16.0f);

    const Ant::Math::Matrix4x4 matrix = Ant::Math::Vectorized::MakeMatrixFromRows(row0, row1, row2, row3);

    CHECK(matrix.At(0, 0) == Catch::Approx(1.0f));
    CHECK(matrix.At(1, 2) == Catch::Approx(7.0f));
    CHECK(matrix.At(2, 3) == Catch::Approx(12.0f));
    CHECK(matrix.At(3, 1) == Catch::Approx(14.0f));

    Ant::Math::VectorRegister4f loaded0;
    Ant::Math::VectorRegister4f loaded1;
    Ant::Math::VectorRegister4f loaded2;
    Ant::Math::VectorRegister4f loaded3;
    Ant::Math::Vectorized::LoadMatrixRows(matrix, loaded0, loaded1, loaded2, loaded3);

    CheckRegister(loaded0, 1.0f, 2.0f, 3.0f, 4.0f);
    CheckRegister(loaded1, 5.0f, 6.0f, 7.0f, 8.0f);
    CheckRegister(loaded2, 9.0f, 10.0f, 11.0f, 12.0f);
    CheckRegister(loaded3, 13.0f, 14.0f, 15.0f, 16.0f);
}

TEST_CASE("VectorizedMath quaternion helpers match scalar Quaternion behavior", "[Math][VectorizedMath]")
{
    const Ant::Math::Quaternion yaw = Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3(0.0f, 0.0f, 1.0f), 90.0f);
    const Ant::Math::Quaternion pitch = Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3(0.0f, 1.0f, 0.0f), 45.0f);

    const Ant::Math::VectorRegister4f unnormalized = Ant::Math::VectorRegister4f::Make(
        static_cast<float>(yaw.X() * 2.0),
        static_cast<float>(yaw.Y() * 2.0),
        static_cast<float>(yaw.Z() * 2.0),
        static_cast<float>(yaw.W() * 2.0));
    const Ant::Math::Quaternion normalized = Ant::Math::Vectorized::NormalizeQuaternion(unnormalized);
    CHECK(normalized.IsNearlyEqual(yaw));

    const Ant::Math::VectorRegister4f yawRegister = MakeRegister(yaw);
    const Ant::Math::VectorRegister4f pitchRegister = MakeRegister(pitch);
    const Ant::Math::VectorRegister4f combinedRegister = Ant::Math::Vectorized::MultiplyQuaternion(pitchRegister, yawRegister);
    const Ant::Math::Quaternion combinedScalar = pitch * yaw;

    CheckRegister(
        combinedRegister,
        static_cast<float>(combinedScalar.X()),
        static_cast<float>(combinedScalar.Y()),
        static_cast<float>(combinedScalar.Z()),
        static_cast<float>(combinedScalar.W()));
}
