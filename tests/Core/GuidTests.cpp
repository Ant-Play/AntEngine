#include "Misc/Guid.h"

#include <catch_amalgamated.hpp>

#include <algorithm>
#include <array>
#include <thread>
#include <vector>

TEST_CASE("Concurrent authored IDs have the UUID-v4 layout and remain distinct at scale", "[Core][Guid][Scale]")
{
    constexpr std::size_t countPerThread = 32768;
    std::vector<Ant::Guid> ids(4 * countPerThread);
    std::array<std::jthread,4> workers;
    for (std::size_t i=0; i<workers.size(); ++i)
    {
        workers[i] = std::jthread([&,i] {
            auto first = ids.begin() + static_cast<std::ptrdiff_t>(i * countPerThread);
            std::generate_n(first,countPerThread,&Ant::Guid::NewGuid);
        });
    }
    for (auto& worker : workers) worker.join();
    CHECK(std::ranges::all_of(ids, [](const Ant::Guid& value) {
        return (value.m_B & 0x0000f000u) == 0x00004000u && (value.m_C >> 30) == 2u;
    }));
    std::ranges::sort(ids);
    CHECK(std::adjacent_find(ids.begin(),ids.end()) == ids.end());
    const auto encoded=ids.front().ToString();
    CHECK(encoded[14]=='4');
    CHECK(std::string_view("89ab").find(encoded[19]) != std::string_view::npos);
}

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
