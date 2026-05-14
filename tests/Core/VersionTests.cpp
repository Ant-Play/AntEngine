#include <Ant/Core/Version.h>

#include <catch_amalgamated.hpp>
#include <string_view>

TEST_CASE("Core version reports engine identity", "[Core][Version]")
{
    CHECK(Ant::Core::GetEngineName() == std::string_view("AntEngine"));
    CHECK(Ant::Core::GetEngineVersion() == std::string_view("0.1.0"));
}
