#include "Misc/Guid.h"

#include <catch_amalgamated.hpp>

TEST_CASE("Guid zero is invalid identity", "[Core][Guid]")
{
    constexpr Ant::Guid zero = Ant::Guid::Zero();

    CHECK(zero.IsZero());
    CHECK(zero.ToString() == "00000000-0000-0000-0000-000000000000");
}

TEST_CASE("Guid generation produces non-zero identity", "[Core][Guid]")
{
    const Ant::Guid guid = Ant::Guid::NewGuid();

    CHECK(!guid.IsZero());
}

TEST_CASE("Guid parses and formats canonical text", "[Core][Guid]")
{
    const auto parsed = Ant::Guid::Parse("00112233-4455-6677-8899-aabbccddeeff");

    REQUIRE(parsed.HasValue());
    CHECK(parsed.GetValue().ToString() == "00112233-4455-6677-8899-aabbccddeeff");
}

TEST_CASE("Guid supports comparison", "[Core][Guid]")
{
    const auto first = Ant::Guid::Parse("00112233-4455-6677-8899-aabbccddeeff");
    const auto second = Ant::Guid::Parse("10112233-4455-6677-8899-aabbccddeeff");

    REQUIRE(first.HasValue());
    REQUIRE(second.HasValue());
    CHECK(first.GetValue() == first.GetValue());
    CHECK(first.GetValue() < second.GetValue());
}

TEST_CASE("Guid rejects malformed text", "[Core][Guid]")
{
    const auto parsed = Ant::Guid::Parse("not-a-guid");

    REQUIRE(!parsed.HasValue());
    CHECK(parsed.GetError().find("guid") != std::string::npos);
}
