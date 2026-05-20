#include <Ant/Math/Color.h>
#include <Ant/Math/Float16.h>

#include <catch_amalgamated.hpp>

#include <cmath>
#include <limits>

TEST_CASE("Color and LinearColor construct default and named colors", "[Math][Color]")
{
    const Ant::Math::LinearColor defaultLinear;
    const Ant::Math::LinearColor explicitLinear(0.25f, 0.5f, 0.75f, 0.8f);
    const Ant::Math::Color defaultColor;
    const Ant::Math::Color explicitColor(16, 32, 64, 128);

    CHECK(defaultLinear.R() == Catch::Approx(0.0f));
    CHECK(defaultLinear.G() == Catch::Approx(0.0f));
    CHECK(defaultLinear.B() == Catch::Approx(0.0f));
    CHECK(defaultLinear.A() == Catch::Approx(0.0f));
    CHECK(explicitLinear.R() == Catch::Approx(0.25f));
    CHECK(explicitLinear.G() == Catch::Approx(0.5f));
    CHECK(explicitLinear.B() == Catch::Approx(0.75f));
    CHECK(explicitLinear.A() == Catch::Approx(0.8f));

    CHECK(defaultColor.R() == 0);
    CHECK(defaultColor.G() == 0);
    CHECK(defaultColor.B() == 0);
    CHECK(defaultColor.A() == 0);
    CHECK(explicitColor.R() == 16);
    CHECK(explicitColor.G() == 32);
    CHECK(explicitColor.B() == 64);
    CHECK(explicitColor.A() == 128);

    CHECK(Ant::Math::LinearColor::Black().IsNearlyEqual(Ant::Math::LinearColor(0.0f, 0.0f, 0.0f, 1.0f)));
    CHECK(Ant::Math::LinearColor::White().IsNearlyEqual(Ant::Math::LinearColor(1.0f, 1.0f, 1.0f, 1.0f)));
    CHECK(Ant::Math::LinearColor::Transparent().IsNearlyEqual(Ant::Math::LinearColor()));
    CHECK(Ant::Math::Color::Black().R() == 0);
    CHECK(Ant::Math::Color::Black().A() == 255);
    CHECK(Ant::Math::Color::White().R() == 255);
    CHECK(Ant::Math::Color::White().A() == 255);
    CHECK(Ant::Math::Color::Transparent().A() == 0);
}

TEST_CASE("LinearColor clamps interpolates and compares nearly equal values", "[Math][Color]")
{
    const Ant::Math::LinearColor clamped = Ant::Math::LinearColor(-0.5f, 0.25f, 1.5f, 2.0f).Clamp01();
    const Ant::Math::LinearColor lerped = Ant::Math::LinearColor::Lerp(
        Ant::Math::LinearColor(0.0f, 0.25f, 0.5f, 0.75f),
        Ant::Math::LinearColor(1.0f, 0.75f, 0.0f, 0.25f),
        0.5f);

    CHECK(clamped.R() == Catch::Approx(0.0f));
    CHECK(clamped.G() == Catch::Approx(0.25f));
    CHECK(clamped.B() == Catch::Approx(1.0f));
    CHECK(clamped.A() == Catch::Approx(1.0f));

    CHECK(lerped.R() == Catch::Approx(0.5f));
    CHECK(lerped.G() == Catch::Approx(0.5f));
    CHECK(lerped.B() == Catch::Approx(0.25f));
    CHECK(lerped.A() == Catch::Approx(0.5f));
    CHECK(lerped.IsNearlyEqual(Ant::Math::LinearColor(0.50001f, 0.49999f, 0.25001f, 0.49999f)));
    CHECK_FALSE(lerped.IsNearlyEqual(Ant::Math::LinearColor(0.6f, 0.5f, 0.25f, 0.5f)));
}

TEST_CASE("Color converts between byte sRGB and linear colors", "[Math][Color]")
{
    const Ant::Math::Color black = Ant::Math::LinearColor(0.0f, 0.0f, 0.0f, 0.25f).ToColorSRGB();
    const Ant::Math::Color white = Ant::Math::LinearColor(1.0f, 1.0f, 1.0f, 0.5f).ToColorSRGB();
    const Ant::Math::Color mid = Ant::Math::LinearColor(0.5f, 0.5f, 0.5f, 0.75f).ToColorSRGB();
    const Ant::Math::LinearColor midLinear = mid.ToLinearSRGB();

    CHECK(black.R() == 0);
    CHECK(black.G() == 0);
    CHECK(black.B() == 0);
    CHECK(black.A() == 64);
    CHECK(white.R() == 255);
    CHECK(white.G() == 255);
    CHECK(white.B() == 255);
    CHECK(white.A() == 128);

    CHECK(mid.R() == 188);
    CHECK(mid.G() == 188);
    CHECK(mid.B() == 188);
    CHECK(mid.A() == 191);
    CHECK(midLinear.R() == Catch::Approx(0.5f).margin(0.01f));
    CHECK(midLinear.G() == Catch::Approx(0.5f).margin(0.01f));
    CHECK(midLinear.B() == Catch::Approx(0.5f).margin(0.01f));
    CHECK(midLinear.A() == Catch::Approx(191.0f / 255.0f));
}

TEST_CASE("Color quantizes and reinterprets linear channels", "[Math][Color]")
{
    const Ant::Math::LinearColor color(0.5f, 0.25f, 1.0f, 0.0f);
    const Ant::Math::Color rounded = color.QuantizeRound();
    const Ant::Math::Color floored = color.QuantizeFloor();
    const Ant::Math::Color linearPacked = color.ToColor(false);
    const Ant::Math::LinearColor reinterpreted = Ant::Math::Color(128, 64, 255, 0).ReinterpretAsLinear();

    CHECK(rounded.R() == 128);
    CHECK(rounded.G() == 64);
    CHECK(rounded.B() == 255);
    CHECK(rounded.A() == 0);
    CHECK(floored.R() == 127);
    CHECK(floored.G() == 63);
    CHECK(floored.B() == 255);
    CHECK(linearPacked.R() == rounded.R());
    CHECK(color.ToColor(true).R() == color.ToColorSRGB().R());
    CHECK(reinterpreted.R() == Catch::Approx(128.0f / 255.0f));
    CHECK(reinterpreted.G() == Catch::Approx(64.0f / 255.0f));
    CHECK(reinterpreted.B() == Catch::Approx(1.0f));
    CHECK(Ant::Math::QuantizeUNormFloatTo8(0.5f) == 128);
    CHECK(Ant::Math::QuantizeUNormFloatTo8Floor(0.5f) == 127);
    CHECK(Ant::Math::QuantizeUNormFloatTo16(0.5f) == 32768);
    CHECK(Ant::Math::DequantizeUNorm8(128) == Catch::Approx(128.0f / 255.0f));
    CHECK(Ant::Math::DequantizeUNorm16(32768) == Catch::Approx(32768.0f / 65535.0f));
}

TEST_CASE("Color clamps linear values before byte packing", "[Math][Color]")
{
    const Ant::Math::Color packed = Ant::Math::Color::FromLinearSRGB(
        Ant::Math::LinearColor(-1.0f, 2.0f, 0.0031308f, 1.25f));
    const Ant::Math::LinearColor roundTrip = Ant::Math::LinearColor::FromColorSRGB(packed);

    CHECK(packed.R() == 0);
    CHECK(packed.G() == 255);
    CHECK(packed.B() == 10);
    CHECK(packed.A() == 255);
    CHECK(roundTrip.A() == Catch::Approx(1.0f));
}

TEST_CASE("Color sanitizes non finite values before byte packing", "[Math][Color]")
{
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const Ant::Math::Color packed = Ant::Math::LinearColor(
        nan,
        std::numeric_limits<float>::infinity(),
        -std::numeric_limits<float>::infinity(),
        nan).ToColorSRGB();

    CHECK(packed.R() == 0);
    CHECK(packed.G() == 255);
    CHECK(packed.B() == 0);
    CHECK(packed.A() == 0);
}

TEST_CASE("Float16 stores known half precision bit patterns", "[Math][Float16]")
{
    CHECK(Ant::Math::Float16(0.0f).Bits() == 0x0000);
    CHECK(Ant::Math::Float16(-0.0f).Bits() == 0x8000);
    CHECK(Ant::Math::Float16(1.0f).Bits() == 0x3c00);
    CHECK(Ant::Math::Float16(-2.0f).Bits() == 0xc000);
    CHECK(Ant::Math::Float16(std::numeric_limits<float>::infinity()).Bits() == 0x7c00);
    CHECK(Ant::Math::Float16(-std::numeric_limits<float>::infinity()).Bits() == 0xfc00);
    CHECK((Ant::Math::Float16(std::numeric_limits<float>::quiet_NaN()).Bits() & 0x7c00) == 0x7c00);
    CHECK((Ant::Math::Float16(std::numeric_limits<float>::quiet_NaN()).Bits() & 0x03ff) != 0);
}

TEST_CASE("Float16 converts bits back to approximate floats", "[Math][Float16]")
{
    CHECK(Ant::Math::Float16::FromBits(0x0000).ToFloat() == Catch::Approx(0.0f));
    CHECK(std::signbit(Ant::Math::Float16::FromBits(0x8000).ToFloat()));
    CHECK(Ant::Math::Float16::FromBits(0x3c00).ToFloat() == Catch::Approx(1.0f));
    CHECK(Ant::Math::Float16::FromBits(0xc000).ToFloat() == Catch::Approx(-2.0f));
    CHECK(std::isinf(Ant::Math::Float16::FromBits(0x7c00).ToFloat()));
    CHECK(std::isnan(Ant::Math::Float16::FromBits(0x7e00).ToFloat()));

    CHECK(Ant::Math::Float16(0.33325f).ToFloat() == Catch::Approx(0.33325f).margin(0.001f));
    CHECK(Ant::Math::Float16(65504.0f).ToFloat() == Catch::Approx(65504.0f));
    CHECK(Ant::Math::Float16(1.0e-5f).ToFloat() == Catch::Approx(1.0e-5f).margin(1.0e-5f));
}

TEST_CASE("Float16 rounds halfway cases to nearest even", "[Math][Float16]")
{
    CHECK(Ant::Math::Float16(1.00048828125f).Bits() == 0x3c00);
    CHECK(Ant::Math::Float16(1.00146484375f).Bits() == 0x3c02);
    CHECK(Ant::Math::Float16(std::ldexp(1.0f, -25)).Bits() == 0x0000);
}

TEST_CASE("LinearColor converts through HSV and interpolates hue wraps", "[Math][Color]")
{
    const Ant::Math::LinearColor red = Ant::Math::LinearColor::MakeFromHSV8(0, 255, 255);
    const Ant::Math::LinearColor green = Ant::Math::LinearColor::MakeFromHSV8(85, 255, 255);
    const Ant::Math::LinearColor hsvRed = Ant::Math::LinearColor(1.0f, 0.0f, 0.0f).LinearRGBToHSV();
    const Ant::Math::LinearColor roundTrip = hsvRed.HSVToLinearRGB();
    const Ant::Math::LinearColor hue350 = Ant::Math::LinearColor(350.0f, 1.0f, 1.0f).HSVToLinearRGB();
    const Ant::Math::LinearColor hue10 = Ant::Math::LinearColor(10.0f, 1.0f, 1.0f).HSVToLinearRGB();
    const Ant::Math::LinearColor wrapped = Ant::Math::LinearColor::LerpUsingHSV(hue350, hue10, 0.5f);

    CHECK(red.R() == Catch::Approx(1.0f));
    CHECK(red.G() == Catch::Approx(0.0f).margin(0.01f));
    CHECK(red.B() == Catch::Approx(0.0f).margin(0.01f));
    CHECK(green.G() == Catch::Approx(1.0f).margin(0.02f));
    CHECK(hsvRed.R() == Catch::Approx(0.0f));
    CHECK(hsvRed.G() == Catch::Approx(1.0f));
    CHECK(hsvRed.B() == Catch::Approx(1.0f));
    CHECK(roundTrip.IsNearlyEqual(Ant::Math::LinearColor(1.0f, 0.0f, 0.0f, 1.0f)));
    CHECK(wrapped.R() == Catch::Approx(1.0f));
    CHECK(wrapped.G() == Catch::Approx(0.0f).margin(0.02f));
    CHECK(wrapped.B() == Catch::Approx(0.0f).margin(0.02f));
}

TEST_CASE("Color supports UE style temperature RGBE hex and requantize helpers", "[Math][Color]")
{
    const Ant::Math::LinearColor warm = Ant::Math::LinearColor::MakeFromColorTemperature(1000.0f);
    const Ant::Math::LinearColor cool = Ant::Math::LinearColor::MakeFromColorTemperature(12000.0f);
    const Ant::Math::Color rgbe = Ant::Math::LinearColor(2.0f, 1.0f, 0.5f).ToRGBE();
    const Ant::Math::LinearColor hdrRoundTrip = Ant::Math::Color::FromRGBE(rgbe);
    const Ant::Math::Color hex = Ant::Math::Color::FromHex("#336699cc");
    const std::uint32_t rgb10a2 = 1023u | (512u << 10u) | (0u << 20u) | (3u << 30u);
    const Ant::Math::Color requantized = Ant::Math::Color::MakeRequantizeFrom1010102(rgb10a2);
    const Ant::Math::Color random = Ant::Math::Color::MakeRandomColor(1234u);

    CHECK(warm.R() >= warm.G());
    CHECK(warm.G() >= warm.B());
    CHECK(cool.B() > cool.R());
    CHECK(hdrRoundTrip.R() == Catch::Approx(2.0f).margin(0.02f));
    CHECK(hdrRoundTrip.G() == Catch::Approx(1.0f).margin(0.02f));
    CHECK(hdrRoundTrip.B() == Catch::Approx(0.5f).margin(0.02f));
    CHECK(hex.R() == 0x33);
    CHECK(hex.G() == 0x66);
    CHECK(hex.B() == 0x99);
    CHECK(hex.A() == 0xcc);
    CHECK(hex.ToHex(true) == "336699cc");
    CHECK(Ant::Math::Color::FromHex("bad").A() == 0);
    CHECK(requantized.R() == 255);
    CHECK(requantized.G() == 128);
    CHECK(requantized.B() == 0);
    CHECK(requantized.A() == 255);
    CHECK(random.A() == 255);
}
