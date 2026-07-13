#include "AssetId.h"
#include "AssetPath.h"
#include "AssetReference.h"
#include "AssetType.h"
#include "Misc/Guid.h"

#include <catch_amalgamated.hpp>

TEST_CASE("AssetPath parses canonical asset URLs and rejects unsafe paths", "[Asset][Identity]")
{
    const auto parsed = Ant::Asset::AssetPath::Parse("asset://Game\\Meshes/Triangle.antmesh");
    REQUIRE(parsed.HasValue());
    CHECK(parsed.GetValue().GetRootName() == "Game");
    CHECK(parsed.GetValue().GetRelativePath() == "Meshes/Triangle.antmesh");
    CHECK(parsed.GetValue().ToString() == "asset://Game/Meshes/Triangle.antmesh");

    CHECK_FALSE(Ant::Asset::AssetPath::Parse("asset:///Triangle.antmesh").HasValue());
    CHECK_FALSE(Ant::Asset::AssetPath::Parse("asset://Game/").HasValue());
    CHECK_FALSE(Ant::Asset::AssetPath::Parse("asset://Game/C:/Triangle.antmesh").HasValue());
    CHECK_FALSE(Ant::Asset::AssetPath::Parse("asset://Game/Meshes/../Triangle.antmesh").HasValue());
    CHECK_FALSE(Ant::Asset::AssetPath::Parse("asset://Game/Meshes//Triangle.antmesh").HasValue());
    CHECK_FALSE(Ant::Asset::AssetPath::Parse("Content/Meshes/Triangle.antmesh").HasValue());
}

TEST_CASE("AssetId wraps persistent Guid identity", "[Asset][Identity]")
{
    const auto guid = Ant::Guid::Parse("11111111-2222-3333-4444-555555555555");
    REQUIRE(guid.HasValue());

    const auto id = Ant::Asset::AssetId::Persistent(guid.GetValue());
    REQUIRE(id.HasValue());
    CHECK(id.GetValue().m_bPersistent);
    CHECK(id.GetValue().ToString() == "11111111-2222-3333-4444-555555555555");

    CHECK(Ant::Asset::AssetId::Parse("11111111-2222-3333-4444-555555555555").HasValue());
    CHECK_FALSE(Ant::Asset::AssetId::Parse("not-a-guid").HasValue());
    CHECK_FALSE(Ant::Asset::AssetId::Persistent(Ant::Guid::Zero()).HasValue());
}

TEST_CASE("AssetReference keeps path compatibility while carrying stable identity", "[Asset][Identity]")
{
    const Ant::Asset::AssetReference legacy("asset://Materials\\Checker.antmat");
    CHECK(legacy.IsValid());
    CHECK(legacy.GetPath() == "asset://Materials/Checker.antmat");
    REQUIRE(legacy.GetAssetPath().IsValid());
    CHECK(legacy.GetAssetPath().ToString() == "asset://Materials/Checker.antmat");
    CHECK_FALSE(legacy.IsPersistent());

    const auto id = Ant::Asset::AssetId::Parse("22222222-3333-4444-5555-666666666666");
    const auto path = Ant::Asset::AssetPath::Parse("asset://Game/Materials/Checker.antmat");
    REQUIRE(id.HasValue());
    REQUIRE(path.HasValue());

    const Ant::Asset::AssetReference reference =
        Ant::Asset::AssetReference::FromIdAndPath(
            id.GetValue(),
            path.GetValue(),
            Ant::Asset::AssetType::Material);

    CHECK(reference.IsPersistent());
    CHECK(reference.GetId() == id.GetValue());
    CHECK(reference.GetAssetPath() == path.GetValue());
    CHECK(reference.GetTypeHint() == Ant::Asset::AssetType::Material);
    CHECK(reference.GetPath() == "asset://Game/Materials/Checker.antmat");
}

TEST_CASE("AssetReference parses and serializes optional references", "[Asset][Identity][M9]")
{
    const auto none = Ant::Asset::AssetReference::Parse("None");
    REQUIRE(none.HasValue());
    CHECK_FALSE(none.GetValue().IsValid());

    const auto empty = Ant::Asset::AssetReference::Parse("");
    REQUIRE(empty.HasValue());
    CHECK_FALSE(empty.GetValue().IsValid());

    const auto whitespace = Ant::Asset::AssetReference::Parse(" \t\r\n");
    REQUIRE(whitespace.HasValue());
    CHECK_FALSE(whitespace.GetValue().IsValid());

    CHECK(Ant::Asset::AssetReference{}.ToSerializedString() == "None");
}

TEST_CASE("AssetReference round-trips comma-containing paths with ordered fields", "[Asset][Identity][M9]")
{
    const auto id = Ant::Asset::AssetId::Parse("aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee");
    const auto path = Ant::Asset::AssetPath::Parse("asset://Game/Materials/Checker,High.antmat");
    REQUIRE(id.HasValue());
    REQUIRE(path.HasValue());

    const Ant::Asset::AssetReference reference = Ant::Asset::AssetReference::FromIdAndPath(
        id.GetValue(),
        path.GetValue(),
        Ant::Asset::AssetType::Material);
    const auto roundTrip = Ant::Asset::AssetReference::Parse(reference.ToSerializedString());

    REQUIRE(roundTrip.HasValue());
    CHECK(roundTrip.GetValue() == reference);

    const auto ambiguousPath =
        Ant::Asset::AssetPath::Parse("asset://Game/Materials/Checker, Junk=x.antmat");
    REQUIRE(ambiguousPath.HasValue());
    const Ant::Asset::AssetReference ambiguousReference =
        Ant::Asset::AssetReference::FromIdAndPath(
            id.GetValue(),
            ambiguousPath.GetValue(),
            Ant::Asset::AssetType::Material);
    const std::string ambiguousSerialized = ambiguousReference.ToSerializedString();
    CHECK(ambiguousSerialized.find("Path=\"") != std::string::npos);
    const auto ambiguousRoundTrip =
        Ant::Asset::AssetReference::Parse(ambiguousSerialized);
    REQUIRE(ambiguousRoundTrip.HasValue());
    CHECK(ambiguousRoundTrip.GetValue() == ambiguousReference);

    CHECK_FALSE(Ant::Asset::AssetReference::Parse(
        "AssetRef(Path=asset://Game/Materials/Checker.antmat, Id=aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee, Type=Material)").HasValue());
    CHECK_FALSE(Ant::Asset::AssetReference::Parse(
        "AssetRef(Id=aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee, Type=Material, Path=asset://Game/Materials/Checker.antmat)").HasValue());
    CHECK_FALSE(Ant::Asset::AssetReference::Parse(
        "AssetRef(Id=aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee, Path=asset://Game/Materials/Checker.antmat, Type=Material, Id=aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee)").HasValue());
    CHECK_FALSE(Ant::Asset::AssetReference::Parse(
        "AssetRef(Id=aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee, Path=asset://Game/Materials/Checker.antmat, Junk=x, Type=Material)").HasValue());
    CHECK_FALSE(Ant::Asset::AssetReference::Parse(
        "AssetRef(Id=aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee, Path=asset://Game/Materials/Checker.antmat, Path=asset://Game/Other.antmat, Type=Material)").HasValue());
}
