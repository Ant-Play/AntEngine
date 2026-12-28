#include "AssetManager.h"
#include "AssetMetadata.h"
#include "HeightfieldAsset.h"

#include <catch_amalgamated.hpp>

#include <algorithm>
#include <bit>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>

namespace
{
    using namespace Ant::Asset;

    HeightfieldData MakeTile()
    {
        return {
            .m_Width = 3,
            .m_Height = 2,
            .m_Origin = { 1'000'000'000.125, -2'000'000'000.5, 9'000'000'000.25 },
            .m_Spacing = { 2.0, 6.0 },
            .m_HeightScale = 0.125,
            .m_Samples = { 100, 100, 0, 100, 300, 0 },
            .m_CellFlags = { 0, HeightfieldHole },
        };
    }

    struct ContentRoot final
    {
        std::filesystem::path m_Path = std::filesystem::current_path() /
            ("HeightfieldAssetTests-" + Ant::Guid::NewGuid().ToString());

        ~ContentRoot()
        {
            std::error_code ignored;
            std::filesystem::remove(m_Path / "Tile.antheight", ignored);
            std::filesystem::remove(m_Path / "Tile.antmeta", ignored);
            std::filesystem::remove(m_Path, ignored);
        }
    };
}

TEST_CASE("heightfield v1 reconstructs double coordinates and stored triangle surfaces", "[asset][heightfield]")
{
    auto data = MakeTile();
    const auto origin = data.m_Origin;
    const auto created = HeightfieldAsset::Create(data);
    REQUIRE(created);
    const auto bytes = SaveAntHeightfield(created.GetValue());
    REQUIRE(bytes.starts_with("ANTHEIGHT 1\n"));
    CHECK(bytes.substr(AntHeightfieldHeader.size(), 8) == std::string("\3\0\0\0\2\0\0\0", 8));
    CHECK(bytes.substr(AntHeightfieldHeader.size() + 56 + 8, 2) == std::string("\x2c\x01", 2));

    const auto loaded = LoadAntHeightfield(bytes);
    REQUIRE(loaded);
    const auto& tile = loaded.GetValue();
    CHECK(SaveAntHeightfield(tile) == bytes);
    CHECK(tile.GetWidth() == 3);
    CHECK(tile.GetHeight() == 2);
    CHECK(tile.GetLocalBounds().Min().X() == origin.X());
    CHECK(tile.GetLocalBounds().Min().Z() == origin.Z());
    CHECK(tile.GetLocalBounds().Max().X() == origin.X() + 4.0);
    CHECK(tile.GetLocalBounds().Max().Y() == origin.Y() + 6.0);
    CHECK(tile.GetLocalBounds().Max().Z() == origin.Z() + 37.5);

    const auto tris = tile.GetCellTriangles(0, 0);
    REQUIRE(tris);
    for (const auto& tri : *tris)
        CHECK((tri[1] - tri[0]).Cross(tri[2] - tri[0]).Z() > 0.0);
    CHECK_FALSE(tile.GetCellTriangles(1, 0));
    CHECK_FALSE(tile.GetCellTriangles(2, 0));

    const auto center = tile.SampleLocal({ origin.X() + 1.0, origin.Y() + 3.0 });
    REQUIRE(center);
    CHECK(center->m_Position.Z() == origin.Z() + 25.0);
    CHECK(center->m_TriangleIndex == 0);
    CHECK(center->m_Normal.Length() == Catch::Approx(1.0));
    CHECK(center->m_Normal.Z() > 0.0);

    const auto wall = tile.SampleLocal({ origin.X() + 2.0, origin.Y() + 3.0 });
    REQUIRE(wall);
    CHECK(wall->m_CellX == 0);
    CHECK(wall->m_Position.Z() == origin.Z() + 25.0);
    CHECK_FALSE(tile.SampleLocal({ std::nextafter(origin.X() + 2.0, origin.X() + 4.0), origin.Y() + 3.0 }));
    CHECK_FALSE(tile.SampleLocal({ origin.X() - 1.0, origin.Y() + 3.0 }));
    CHECK_FALSE(tile.SampleLocal({ origin.X(), std::numeric_limits<double>::quiet_NaN() }));

    data.m_CellFlags[0] = HeightfieldAlternateDiagonal;
    const auto otherDiagonal = HeightfieldAsset::Create(std::move(data));
    REQUIRE(otherDiagonal);
    const auto alternateCenter = otherDiagonal.GetValue().SampleLocal({ origin.X() + 1.0, origin.Y() + 3.0 });
    REQUIRE(alternateCenter);
    CHECK(alternateCenter->m_Position.Z() == origin.Z() + 12.5);
    const auto alternateTopRight = otherDiagonal.GetValue().SampleLocal({ origin.X() + 2.0, origin.Y() + 6.0 });
    REQUIRE(alternateTopRight);
    CHECK(alternateTopRight->m_TriangleIndex == 1);
    CHECK(alternateTopRight->m_Position.Z() == origin.Z() + 37.5);
}

TEST_CASE("heightfield rejects malformed dimensions, reals, and payloads", "[asset][heightfield]")
{
    const auto tile = HeightfieldAsset::Create(MakeTile());
    REQUIRE(tile);
    const auto bytes = SaveAntHeightfield(tile.GetValue());
    for (std::size_t length = 0; length < bytes.size(); ++length)
        CHECK_FALSE(LoadAntHeightfield(std::string_view(bytes).substr(0, length)));

    auto bad = bytes;
    bad.push_back('\0');
    CHECK_FALSE(LoadAntHeightfield(bad));
    bad = bytes;
    bad[AntHeightfieldHeader.size() - 2] = '2';
    CHECK_FALSE(LoadAntHeightfield(bad));
    bad = bytes;
    const auto width = bad.begin() + static_cast<std::ptrdiff_t>(AntHeightfieldHeader.size());
    std::reverse(width, width + 4);
    std::reverse(width + 4, width + 8);
    CHECK_FALSE(LoadAntHeightfield(bad));
    bad = bytes;
    bad.back() = static_cast<char>(0x80);
    CHECK_FALSE(LoadAntHeightfield(bad));

    bad = bytes;
    const auto nonfinite = std::bit_cast<std::uint64_t>(std::numeric_limits<double>::infinity());
    for (std::size_t i = 0; i < sizeof(nonfinite); ++i)
        bad[AntHeightfieldHeader.size() + 8 + i] = static_cast<char>((nonfinite >> (8 * i)) & 0xff);
    CHECK_FALSE(LoadAntHeightfield(bad));

    auto invalid = MakeTile();
    invalid.m_Width = std::numeric_limits<std::uint32_t>::max();
    CHECK_FALSE(HeightfieldAsset::Create(std::move(invalid)));
    invalid = MakeTile();
    invalid.m_Spacing = { std::numeric_limits<double>::min(), 4.0 };
    CHECK_FALSE(HeightfieldAsset::Create(std::move(invalid)));
    invalid = MakeTile();
    invalid.m_HeightScale = std::numeric_limits<double>::max();
    CHECK_FALSE(HeightfieldAsset::Create(std::move(invalid)));
    invalid = MakeTile();
    invalid.m_HeightScale = 0.0;
    CHECK_FALSE(HeightfieldAsset::Create(std::move(invalid)));
}

TEST_CASE("heightfield is discovered and resolved through the source asset manager", "[asset][heightfield]")
{
    const auto tile = HeightfieldAsset::Create(MakeTile());
    REQUIRE(tile);
    const auto bytes = SaveAntHeightfield(tile.GetValue());
    const auto id = AssetId::Persistent(Ant::Guid::NewGuid());
    REQUIRE(id);
    const ContentRoot root;
    REQUIRE(std::filesystem::create_directory(root.m_Path));
    const auto path = root.m_Path / "Tile.antheight";
    {
        std::ofstream file(path, std::ios::binary);
        file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        file.close();
        REQUIRE(file.good());
    }
    REQUIRE(AssetMetadataSerializer::SaveToFile(root.m_Path / "Tile.antmeta", {
        .m_Id = id.GetValue(), .m_Type = AssetType::Heightfield }));

    AssetRegistry registry;
    REQUIRE(registry.ScanContentRoots("HeightfieldTest", { { "Game", root.m_Path } }).m_bPublished);
    const auto* asset = registry.FindById(id.GetValue());
    REQUIRE(asset);
    CHECK(asset->m_Type == AssetType::Heightfield);
    CHECK(asset->m_Path.ToString() == "asset://Game/Tile.antheight");

    const auto importer = AssetImporter::CreateDefault();
    AssetManager manager(std::cref(registry), std::cref(importer));
    const auto loaded = manager.Load(AssetReference::FromIdAndPath(id.GetValue(), asset->m_Path, AssetType::Heightfield));
    REQUIRE(loaded.IsValid());
    const auto payload = manager.ResolveHeightfield(loaded.m_Handle);
    REQUIRE(payload);
    CHECK_FALSE(manager.ResolveTexture(loaded.m_Handle));
    REQUIRE(manager.Release(loaded.m_Handle));
    CHECK_FALSE(manager.ResolveHeightfield(loaded.m_Handle));
    CHECK(SaveAntHeightfield(*payload) == bytes);
}
