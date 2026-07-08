#include "Misc/SourceLocation.h"

#include <catch_amalgamated.hpp>

#include <string_view>

namespace
{
    consteval Ant::SourceLocation CaptureSourceLocationForTest()
    {
        return Ant::SourceLocation::Current();
    }
}

TEST_CASE("SourceLocation captures current call site", "[Core][SourceLocation]")
{
    const Ant::SourceLocation location = CaptureSourceLocationForTest();

    CHECK(std::string_view(location.GetFile()).find("SourceLocationTests.cpp") !=
          std::string_view::npos);
    CHECK(location.GetLine() > 0);
    CHECK(std::string_view(location.GetFunction()).find("SourceLocation") !=
          std::string_view::npos);
}

TEST_CASE("SourceLocation supports explicit values", "[Core][SourceLocation]")
{
    constexpr Ant::SourceLocation location("File.cpp", 17, "Func");

    CHECK(location.GetFile() == std::string_view("File.cpp"));
    CHECK(location.GetLine() == 17);
    CHECK(location.GetFunction() == std::string_view("Func"));
}
