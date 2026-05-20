#include <Ant/Math/ColorList.h>

#include <catch_amalgamated.hpp>

TEST_CASE("ColorList finds named colors case-insensitively", "[Math][ColorList]")
{
    Ant::Math::Color color;
    Ant::Math::LinearColor linear;

    CHECK(Ant::Math::ColorList::GetColorByName("CornflowerBlue", color));
    CHECK(color.R() == 100);
    CHECK(color.G() == 149);
    CHECK(color.B() == 237);
    CHECK(color.A() == 255);

    CHECK(Ant::Math::ColorList::GetColorByName("cornflowerblue", color));
    CHECK(color.B() == 237);
    CHECK(Ant::Math::ColorList::GetLinearColorByName("WHITE", linear));
    CHECK(linear.IsNearlyEqual(Ant::Math::LinearColor::White()));
    CHECK(Ant::Math::ColorList::IsValidColorName("Transparent"));
    CHECK_FALSE(Ant::Math::ColorList::IsValidColorName("not-a-ue-color"));
}

TEST_CASE("ColorList exposes stable indexed names", "[Math][ColorList]")
{
    const std::size_t redIndex = Ant::Math::ColorList::GetColorIndex("red");

    CHECK(Ant::Math::ColorList::GetColorsNum() >= 16u);
    CHECK(redIndex != Ant::Math::ColorList::InvalidColorIndex);
    CHECK(Ant::Math::ColorList::GetColorNameByIndex(redIndex) == "Red");
    CHECK(Ant::Math::ColorList::GetColorIndex("missing") == Ant::Math::ColorList::InvalidColorIndex);
    CHECK(Ant::Math::ColorList::GetColorNameByIndex(Ant::Math::ColorList::GetColorsNum()).empty());
}
