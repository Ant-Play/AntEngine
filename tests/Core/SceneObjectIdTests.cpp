#include "Identifiers/SceneObjectId.h"

#include <catch_amalgamated.hpp>

#include <functional>
#include <type_traits>
#include <unordered_set>

TEST_CASE("SceneObjectId Create accepts non-zero Guid values and rejects zero", "[Core][SceneObjectId]")
{
    STATIC_REQUIRE_FALSE(std::is_constructible_v<Ant::Scene::SceneObjectId, Ant::Guid>);

    const auto guid = Ant::Guid::Parse("00112233-4455-6677-8899-aabbccddeeff");
    REQUIRE(guid.HasValue());

    const auto created = Ant::Scene::SceneObjectId::Create(guid.GetValue());
    REQUIRE(created.HasValue());
    const Ant::Scene::SceneObjectId& id = created.GetValue();
    CHECK_FALSE(id.IsZero());
    CHECK(id.GetGuid() == guid.GetValue());

    const Ant::Scene::SceneObjectId zero;
    CHECK(zero.IsZero());

    const auto rejected = Ant::Scene::SceneObjectId::Create(Ant::Guid::Zero());
    CHECK_FALSE(rejected.HasValue());
    CHECK(rejected.GetError().find("non-zero") != std::string::npos);
}

TEST_CASE("SceneObjectId parses and formats canonical text", "[Core][SceneObjectId]")
{
    constexpr std::string_view canonical = "00112233-4455-6677-8899-aabbccddeeff";
    const auto parsed = Ant::Scene::SceneObjectId::Parse(canonical);

    REQUIRE(parsed.HasValue());
    CHECK(parsed.GetValue().ToString() == canonical);

    Ant::Scene::SceneObjectId tryParsed;
    CHECK(Ant::Scene::SceneObjectId::TryParse(canonical, tryParsed));
    CHECK(tryParsed == parsed.GetValue());
    const Ant::Scene::SceneObjectId validOutput = tryParsed;

    CHECK_FALSE(Ant::Scene::SceneObjectId::TryParse("not-a-guid", tryParsed));
    CHECK(tryParsed == validOutput);
    CHECK_FALSE(Ant::Scene::SceneObjectId::TryParse(
        "00000000-0000-0000-0000-000000000000",
        tryParsed));
    CHECK(tryParsed == validOutput);
    CHECK_FALSE(Ant::Scene::SceneObjectId::Parse(
                    "00000000-0000-0000-0000-000000000000")
                    .HasValue());
}

TEST_CASE("SceneObjectId has equality ordering and standard hash value semantics", "[Core][SceneObjectId]")
{
    const auto first = Ant::Scene::SceneObjectId::Parse(
        "00112233-4455-6677-8899-aabbccddeeff");
    const auto same = Ant::Scene::SceneObjectId::Parse(
        "00112233-4455-6677-8899-aabbccddeeff");
    const auto second = Ant::Scene::SceneObjectId::Parse(
        "10112233-4455-6677-8899-aabbccddeeff");
    REQUIRE(first.HasValue());
    REQUIRE(same.HasValue());
    REQUIRE(second.HasValue());

    CHECK(first.GetValue() == same.GetValue());
    CHECK(first.GetValue() < second.GetValue());
    CHECK(std::hash<Ant::Scene::SceneObjectId>{}(first.GetValue()) ==
          std::hash<Ant::Scene::SceneObjectId>{}(same.GetValue()));

    const std::unordered_set<Ant::Scene::SceneObjectId> ids = {
        first.GetValue(),
        same.GetValue(),
        second.GetValue(),
    };
    CHECK(ids.size() == 2);
}
