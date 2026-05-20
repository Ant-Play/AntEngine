#include <Ant/Math/PackedTypes.h>

#include <catch_amalgamated.hpp>

#include <cstdint>
#include <limits>

TEST_CASE("Float16Color stores and restores linear colors", "[Math][PackedTypes]")
{
    const Ant::Math::LinearColor source(0.25f, 0.5f, 0.75f, 1.0f);
    const Ant::Math::Float16Color packed(source);
    const Ant::Math::LinearColor roundTrip = packed.ToLinearColor();

    CHECK(packed.R().ToFloat() == Catch::Approx(0.25f).margin(0.001f));
    CHECK(packed.G().ToFloat() == Catch::Approx(0.5f).margin(0.001f));
    CHECK(packed.B().ToFloat() == Catch::Approx(0.75f).margin(0.001f));
    CHECK(packed.A().ToFloat() == Catch::Approx(1.0f).margin(0.001f));
    CHECK(roundTrip.R() == Catch::Approx(0.25f).margin(0.001f));
    CHECK(roundTrip.G() == Catch::Approx(0.5f).margin(0.001f));
    CHECK(roundTrip.B() == Catch::Approx(0.75f).margin(0.001f));
    CHECK(roundTrip.A() == Catch::Approx(1.0f).margin(0.001f));
}

TEST_CASE("PackedUNorm8 clamps and sanitizes values", "[Math][PackedTypes]")
{
    const Ant::Math::PackedUNorm8 low(-1.0f);
    const Ant::Math::PackedUNorm8 mid(0.5f);
    const Ant::Math::PackedUNorm8 high(2.0f);
    const Ant::Math::PackedUNorm8 positiveInfinity(std::numeric_limits<float>::infinity());
    const Ant::Math::PackedUNorm8 nan(std::numeric_limits<float>::quiet_NaN());

    CHECK(low.Bits() == 0);
    CHECK(mid.Bits() == 128);
    CHECK(mid.ToFloat() == Catch::Approx(128.0f / 255.0f));
    CHECK(high.Bits() == 255);
    CHECK(positiveInfinity.Bits() == 255);
    CHECK(nan.Bits() == 0);
}

TEST_CASE("PackedSNorm8 clamps and sanitizes signed unit values", "[Math][PackedTypes]")
{
    const Ant::Math::PackedSNorm8 low(-2.0f);
    const Ant::Math::PackedSNorm8 mid(0.5f);
    const Ant::Math::PackedSNorm8 high(2.0f);
    const Ant::Math::PackedSNorm8 negativeInfinity(-std::numeric_limits<float>::infinity());
    const Ant::Math::PackedSNorm8 nan(std::numeric_limits<float>::quiet_NaN());

    CHECK(low.Bits() == -127);
    CHECK(mid.Bits() == 64);
    CHECK(mid.ToFloat() == Catch::Approx(64.0f / 127.0f));
    CHECK(high.Bits() == 127);
    CHECK(negativeInfinity.Bits() == -127);
    CHECK(nan.Bits() == 0);
}

TEST_CASE("PackedNormal8 normalizes and restores vectors", "[Math][PackedTypes]")
{
    const Ant::Math::PackedNormal8 zNormal(Ant::Math::Vector3f(0.0f, 0.0f, 5.0f));
    const Ant::Math::PackedNormal8 diagonal(Ant::Math::Vector3f(1.0f, -1.0f, 0.0f));
    const Ant::Math::Vector3f zVector = zNormal.ToVector3();
    const Ant::Math::Vector3f diagonalVector = diagonal.ToVector3();

    CHECK(zNormal.X().Bits() == 0);
    CHECK(zNormal.Y().Bits() == 0);
    CHECK(zNormal.Z().Bits() == 127);
    CHECK(zVector.X() == Catch::Approx(0.0f));
    CHECK(zVector.Y() == Catch::Approx(0.0f));
    CHECK(zVector.Z() == Catch::Approx(1.0f));
    CHECK(diagonalVector.X() == Catch::Approx(0.707f).margin(0.01f));
    CHECK(diagonalVector.Y() == Catch::Approx(-0.707f).margin(0.01f));
    CHECK(diagonalVector.Z() == Catch::Approx(0.0f));
}

TEST_CASE("PackedRGBA16UNorm stores linear color channels", "[Math][PackedTypes]")
{
    const Ant::Math::PackedRGBA16UNorm packed(Ant::Math::LinearColor(0.5f, 1.0f, 0.0f, 0.25f));
    const Ant::Math::LinearColor roundTrip = packed.ToLinearColor();

    CHECK(packed.R() == 32768);
    CHECK(packed.G() == 65535);
    CHECK(packed.B() == 0);
    CHECK(packed.A() == 16384);
    CHECK(roundTrip.R() == Catch::Approx(32768.0f / 65535.0f));
    CHECK(roundTrip.G() == Catch::Approx(1.0f));
    CHECK(roundTrip.B() == Catch::Approx(0.0f));
    CHECK(roundTrip.A() == Catch::Approx(16384.0f / 65535.0f));
}

TEST_CASE("PackedRGB10A2UNorm exposes raw bits and round trips", "[Math][PackedTypes]")
{
    const Ant::Math::PackedRGB10A2UNorm packed(Ant::Math::LinearColor(1.0f, 0.5f, 0.0f, 1.0f));
    const std::uint32_t expectedBits = 1023u | (512u << 10u) | (0u << 20u) | (3u << 30u);
    const Ant::Math::LinearColor roundTrip = packed.ToLinearColor();

    CHECK(packed.Bits() == expectedBits);
    CHECK(packed.R() == 1023);
    CHECK(packed.G() == 512);
    CHECK(packed.B() == 0);
    CHECK(packed.A() == 3);
    CHECK(roundTrip.R() == Catch::Approx(1.0f));
    CHECK(roundTrip.G() == Catch::Approx(512.0f / 1023.0f));
    CHECK(roundTrip.B() == Catch::Approx(0.0f));
    CHECK(roundTrip.A() == Catch::Approx(1.0f));

    const Ant::Math::PackedRGB10A2UNorm fromBits(expectedBits);
    CHECK(fromBits.G() == 512);
}

TEST_CASE("Packed float vector formats round trip HDR colors", "[Math][PackedTypes]")
{
    const Ant::Math::PackedFloat3R11G11B10 r11g11b10(Ant::Math::LinearColor(1.0f, 0.5f, 0.25f));
    const Ant::Math::PackedFloat3RGB9E5 rgb9e5(Ant::Math::LinearColor(4.0f, 2.0f, 1.0f));

    CHECK(r11g11b10.Bits() != 0u);
    CHECK(r11g11b10.ToLinearColor().R() == Catch::Approx(1.0f).margin(0.03f));
    CHECK(r11g11b10.ToLinearColor().G() == Catch::Approx(0.5f).margin(0.03f));
    CHECK(r11g11b10.ToLinearColor().B() == Catch::Approx(0.25f).margin(0.03f));
    CHECK(rgb9e5.Bits() != 0u);
    CHECK(rgb9e5.ToLinearColor().R() == Catch::Approx(4.0f).margin(0.04f));
    CHECK(rgb9e5.ToLinearColor().G() == Catch::Approx(2.0f).margin(0.04f));
    CHECK(rgb9e5.ToLinearColor().B() == Catch::Approx(1.0f).margin(0.04f));
}

TEST_CASE("Packed signed color and normal aliases expose UE shaped formats", "[Math][PackedTypes]")
{
    const Ant::Math::PackedRGBA8SNorm signedColor(Ant::Math::Vector4f(-1.0f, -0.5f, 0.5f, 1.0f));
    const Ant::Math::PackedNormal packedNormal(Ant::Math::Vector3f(0.0f, 0.0f, 5.0f));
    const Ant::Math::PackedRGB10A2N rgb10a2(Ant::Math::Vector3f(-1.0f, 0.0f, 1.0f), 0.5f);
    const Ant::Math::PackedRGBA16N rgba16(Ant::Math::Vector4f(-1.0f, 0.0f, 0.5f, 1.0f));

    CHECK(signedColor.ToVector4().X() == Catch::Approx(-1.0f));
    CHECK(signedColor.ToVector4().Y() == Catch::Approx(-0.5f).margin(0.01f));
    CHECK(signedColor.ToVector4().Z() == Catch::Approx(0.5f).margin(0.01f));
    CHECK(signedColor.ToVector4().W() == Catch::Approx(1.0f));
    CHECK(packedNormal.ToVector3().Z() == Catch::Approx(1.0f));
    CHECK(rgb10a2.ToVector4().X() == Catch::Approx(-1.0f));
    CHECK(rgb10a2.ToVector4().Y() == Catch::Approx(0.0f).margin(0.002f));
    CHECK(rgb10a2.ToVector4().Z() == Catch::Approx(1.0f));
    CHECK(rgb10a2.ToVector4().W() == Catch::Approx(2.0f / 3.0f));
    CHECK(rgba16.ToVector4().X() == Catch::Approx(-1.0f));
    CHECK(rgba16.ToVector4().Z() == Catch::Approx(0.5f).margin(0.001f));
}
