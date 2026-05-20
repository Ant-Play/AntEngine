#include <Ant/Math/SoAMath.h>

#include <catch_amalgamated.hpp>

#include <array>

namespace
{
    void CheckVector3(const Ant::Math::Vector3& value, const Ant::Math::Vector3& expected, double tolerance = 1.0e-5)
    {
        CHECK(value.IsNearlyEqual(expected, tolerance));
    }
}

TEST_CASE("SoAFloat3x4 round-trips four Vector3 values", "[Math][SoA]")
{
    const std::array<Ant::Math::Vector3, 4> source{
        Ant::Math::Vector3(1.0, 2.0, 3.0),
        Ant::Math::Vector3(4.0, 5.0, 6.0),
        Ant::Math::Vector3(7.0, 8.0, 9.0),
        Ant::Math::Vector3(10.0, 11.0, 12.0)
    };

    const Ant::Math::SoAFloat3x4 packed = Ant::Math::SoAFloat3x4::Load(source.data());

    CHECK(packed.X.Lane(0) == Catch::Approx(1.0f));
    CHECK(packed.X.Lane(3) == Catch::Approx(10.0f));
    CHECK(packed.Y.Lane(2) == Catch::Approx(8.0f));
    CHECK(packed.Z.Lane(1) == Catch::Approx(6.0f));

    std::array<Ant::Math::Vector3, 4> roundTrip{};
    packed.Store(roundTrip.data());

    for (std::size_t index = 0; index < source.size(); ++index)
    {
        CheckVector3(roundTrip[index], source[index]);
    }
}

TEST_CASE("SoAFloat3x4 performs four-wide vector add and multiply", "[Math][SoA]")
{
    const std::array<Ant::Math::Vector3, 4> a{
        Ant::Math::Vector3(1.0, 2.0, 3.0),
        Ant::Math::Vector3(4.0, 5.0, 6.0),
        Ant::Math::Vector3(7.0, 8.0, 9.0),
        Ant::Math::Vector3(10.0, 11.0, 12.0)
    };
    const std::array<Ant::Math::Vector3, 4> b{
        Ant::Math::Vector3(2.0, 3.0, 4.0),
        Ant::Math::Vector3(5.0, 6.0, 7.0),
        Ant::Math::Vector3(8.0, 9.0, 10.0),
        Ant::Math::Vector3(11.0, 12.0, 13.0)
    };

    const Ant::Math::SoAFloat3x4 packedA = Ant::Math::SoAFloat3x4::Load(a.data());
    const Ant::Math::SoAFloat3x4 packedB = Ant::Math::SoAFloat3x4::Load(b.data());

    std::array<Ant::Math::Vector3, 4> sum{};
    std::array<Ant::Math::Vector3, 4> product{};
    Ant::Math::SoAFloat3x4::Add(packedA, packedB).Store(sum.data());
    Ant::Math::SoAFloat3x4::Multiply(packedA, packedB).Store(product.data());

    for (std::size_t index = 0; index < a.size(); ++index)
    {
        CheckVector3(sum[index], a[index] + b[index]);
        CheckVector3(
            product[index],
            Ant::Math::Vector3(a[index].X() * b[index].X(), a[index].Y() * b[index].Y(), a[index].Z() * b[index].Z()));
    }
}

TEST_CASE("SoAQuat4 round-trips and multiplies four quaternions", "[Math][SoA]")
{
    const std::array<Ant::Math::Quaternion, 4> rotationsA{
        Ant::Math::Quaternion::Identity(),
        Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3::UnitX(), 30.0),
        Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3::UnitY(), 45.0),
        Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3::UnitZ(), 60.0)
    };
    const std::array<Ant::Math::Quaternion, 4> rotationsB{
        Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3::UnitZ(), 10.0),
        Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3::UnitY(), 20.0),
        Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3::UnitX(), 30.0),
        Ant::Math::Quaternion::Identity()
    };

    const Ant::Math::SoAQuat4 packedA = Ant::Math::SoAQuat4::Load(rotationsA.data());
    const Ant::Math::SoAQuat4 packedB = Ant::Math::SoAQuat4::Load(rotationsB.data());

    std::array<Ant::Math::Quaternion, 4> roundTrip{};
    packedA.Store(roundTrip.data());
    for (std::size_t index = 0; index < rotationsA.size(); ++index)
    {
        CHECK(roundTrip[index].IsNearlyEqual(rotationsA[index], 1.0e-5));
    }

    std::array<Ant::Math::Quaternion, 4> products{};
    Ant::Math::SoAQuat4::Multiply(packedA, packedB).Store(products.data());
    for (std::size_t index = 0; index < rotationsA.size(); ++index)
    {
        CHECK(products[index].IsNearlyEqual(rotationsA[index] * rotationsB[index], 1.0e-5));
    }
}
