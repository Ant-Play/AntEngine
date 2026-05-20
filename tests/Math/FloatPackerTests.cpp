#include <Ant/Math/FloatPacker.h>

#include <catch_amalgamated.hpp>

TEST_CASE("FloatPacker encodes zero and representative positive floats", "[Math][FloatPacker]")
{
    using Packer = Ant::Math::TFloatPacker<5, 6, true>;

    CHECK(Packer::Encode(0.0f) == 0u);
    CHECK(Packer::Decode(0u) == Catch::Approx(0.0f));
    CHECK(Packer::Decode(Packer::Encode(1.0f)) == Catch::Approx(1.0f).margin(0.02f));
    CHECK(Packer::Decode(Packer::Encode(0.5f)) == Catch::Approx(0.5f).margin(0.02f));
    CHECK(Packer::Decode(Packer::Encode(128.0f)) == Catch::Approx(128.0f).epsilon(0.02f));
}

TEST_CASE("FloatPacker clamps negative and overlarge values", "[Math][FloatPacker]")
{
    using Packer = Ant::Math::TFloatPacker<5, 6, true>;

    CHECK(Packer::Encode(-1.0f) == 0u);
    CHECK(Packer::Decode(Packer::Encode(1.0e30f)) == Catch::Approx(Packer::MaxValue()).epsilon(0.02f));
    CHECK(Packer::Decode(Packer::MaxBits()) == Catch::Approx(Packer::MaxValue()).epsilon(0.02f));
}
