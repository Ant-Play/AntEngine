#include "AntMeshLoader.h"
#include "Misc/Assert.h"
#include "StaticMeshAsset.h"

#include <catch_amalgamated.hpp>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace
{
    std::filesystem::path AssetFixturePath(std::string_view fileName)
    {
        return std::filesystem::path(ANT_ASSET_TEST_FIXTURE_DIR) / fileName;
    }

    bool Contains(std::string_view text, std::string_view needle)
    {
        return text.find(needle) != std::string_view::npos;
    }

    void CheckVector3(const Ant::Math::Vector3& value, double x, double y, double z)
    {
        CHECK(value.X() == Catch::Approx(x));
        CHECK(value.Y() == Catch::Approx(y));
        CHECK(value.Z() == Catch::Approx(z));
    }

    void ThrowingAssertHandler(const Ant::Core::AssertContext& context)
    {
        throw Ant::Core::AssertionException(context.Message);
    }

    struct ScopedThrowingAssertHandler
    {
        ScopedThrowingAssertHandler()
        {
            Ant::Core::Debug::SetAssertHandler(&ThrowingAssertHandler);
        }

        ~ScopedThrowingAssertHandler()
        {
            Ant::Core::Debug::SetAssertHandler(nullptr);
        }
    };
}

TEST_CASE("AntMesh loader loads a triangle mesh", "[Asset][AntMesh]")
{
    const Ant::Asset::AntMeshLoadResult result = Ant::Asset::LoadAntMesh(AssetFixturePath("Triangle.antmesh"));

    REQUIRE(result.IsValid());
    CHECK(result.GetErrorMessage().empty());

    const Ant::Asset::StaticMeshAsset& mesh = result.GetAsset();
    CHECK(mesh.GetVertexCount() == 3);
    CHECK(mesh.GetIndexCount() == 3);
    REQUIRE(mesh.GetVertices().size() == 3);
    REQUIRE(mesh.GetIndices().size() == 3);

    CheckVector3(mesh.GetVertices()[0].m_Position, 0.0, 0.0, 0.0);
    CheckVector3(mesh.GetVertices()[1].m_Position, 1.0, 0.0, 0.0);
    CheckVector3(mesh.GetVertices()[2].m_Position, 0.0, 1.0, 0.0);
    CHECK(mesh.GetVertices()[0].m_UV.IsNearlyEqual(Ant::Math::Vector2::Zero()));
    CheckVector3(mesh.GetVertices()[0].m_Normal, 0.0, 0.0, 1.0);
    CHECK(mesh.GetIndices() == std::vector<std::uint32_t>{ 0u, 1u, 2u });
    CHECK(mesh.Validate().IsValid());
}

TEST_CASE("AntMesh loader reads version 2 UV and normal sections", "[Asset][AntMesh]")
{
    std::istringstream input(
        "ANTMESH 2\n"
        "positions 3\n"
        "0 0 0\n"
        "1 0 0\n"
        "0 1 0\n"
        "texcoords 3\n"
        "0 0\n"
        "1 0\n"
        "0 1\n"
        "normals 3\n"
        "0 0 1\n"
        "0 0 1\n"
        "0 0 1\n"
        "indices 3\n"
        "0 1 2\n"
        "end\n");

    const Ant::Asset::AntMeshLoadResult result = Ant::Asset::LoadAntMesh(input);

    REQUIRE(result.IsValid());
    const Ant::Asset::StaticMeshAsset& mesh = result.GetAsset();
    REQUIRE(mesh.GetVertices().size() == 3);
    CHECK(mesh.GetVertices()[1].m_UV.X() == Catch::Approx(1.0));
    CHECK(mesh.GetVertices()[1].m_UV.Y() == Catch::Approx(0.0));
    CheckVector3(mesh.GetVertices()[2].m_Normal, 0.0, 0.0, 1.0);
    CHECK(mesh.Validate().IsValid());
}

TEST_CASE("AntMesh loader rejects version 2 UV and normal count mismatches", "[Asset][AntMesh]")
{
    SECTION("texcoord count")
    {
        std::istringstream input(
            "ANTMESH 2\n"
            "positions 3\n"
            "0 0 0\n"
            "1 0 0\n"
            "0 1 0\n"
            "texcoords 2\n"
            "0 0\n"
            "1 0\n"
            "normals 3\n"
            "0 0 1\n"
            "0 0 1\n"
            "0 0 1\n"
            "indices 3\n"
            "0 1 2\n"
            "end\n");

        const Ant::Asset::AntMeshLoadResult result = Ant::Asset::LoadAntMesh(input);

        CHECK_FALSE(result.IsValid());
        CHECK(Contains(result.GetErrorMessage(), "texcoord"));
    }

    SECTION("normal count")
    {
        std::istringstream input(
            "ANTMESH 2\n"
            "positions 3\n"
            "0 0 0\n"
            "1 0 0\n"
            "0 1 0\n"
            "texcoords 3\n"
            "0 0\n"
            "1 0\n"
            "0 1\n"
            "normals 2\n"
            "0 0 1\n"
            "0 0 1\n"
            "indices 3\n"
            "0 1 2\n"
            "end\n");

        const Ant::Asset::AntMeshLoadResult result = Ant::Asset::LoadAntMesh(input);

        CHECK_FALSE(result.IsValid());
        CHECK(Contains(result.GetErrorMessage(), "normal"));
    }
}

TEST_CASE("AntMesh loader rejects missing or invalid header version", "[Asset][AntMesh]")
{
    SECTION("missing magic")
    {
        std::istringstream input("positions 0\nindices 0\nend\n");

        const Ant::Asset::AntMeshLoadResult result = Ant::Asset::LoadAntMesh(input);

        CHECK_FALSE(result.IsValid());
        CHECK(Contains(result.GetErrorMessage(), "ANTMESH 1"));
    }

    SECTION("unsupported version")
    {
        std::istringstream input("ANTMESH 3\npositions 0\nindices 0\nend\n");

        const Ant::Asset::AntMeshLoadResult result = Ant::Asset::LoadAntMesh(input);

        CHECK_FALSE(result.IsValid());
        CHECK(Contains(result.GetErrorMessage(), "version"));
    }
}

TEST_CASE("AntMesh loader rejects indices that reference missing vertices", "[Asset][AntMesh]")
{
    std::istringstream input(
        "ANTMESH 1\n"
        "positions 2\n"
        "0 0 0\n"
        "1 0 0\n"
        "indices 3\n"
        "0 1 2\n"
        "end\n");

    const Ant::Asset::AntMeshLoadResult result = Ant::Asset::LoadAntMesh(input);

    CHECK_FALSE(result.IsValid());
    CHECK(Contains(result.GetErrorMessage(), "out of range"));
}

TEST_CASE("AntMesh loader rejects malformed numeric values and truncated sections", "[Asset][AntMesh]")
{
    SECTION("malformed position")
    {
        std::istringstream input(
            "ANTMESH 1\n"
            "positions 1\n"
            "0 nope 0\n"
            "indices 0\n"
            "end\n");

        const Ant::Asset::AntMeshLoadResult result = Ant::Asset::LoadAntMesh(input);

        CHECK_FALSE(result.IsValid());
        CHECK(Contains(result.GetErrorMessage(), "position"));
    }

    SECTION("truncated indices")
    {
        std::istringstream input(
            "ANTMESH 1\n"
            "positions 3\n"
            "0 0 0\n"
            "1 0 0\n"
            "0 1 0\n"
            "indices 3\n"
            "0 1\n");

        const Ant::Asset::AntMeshLoadResult result = Ant::Asset::LoadAntMesh(input);

        CHECK_FALSE(result.IsValid());
        CHECK(Contains(result.GetErrorMessage(), "index"));
    }

    SECTION("non-finite position")
    {
        std::istringstream input(
            "ANTMESH 1\n"
            "positions 1\n"
            "1e309 0 0\n"
            "indices 0\n"
            "end\n");

        const Ant::Asset::AntMeshLoadResult result = Ant::Asset::LoadAntMesh(input);

        CHECK_FALSE(result.IsValid());
        CHECK(Contains(result.GetErrorMessage(), "position"));
    }
}

TEST_CASE("AntMesh loader rejects oversized section counts without allocating", "[Asset][AntMesh]")
{
    SECTION("positions")
    {
        std::istringstream input(
            "ANTMESH 1\n"
            "positions 4294967296\n");

        const Ant::Asset::AntMeshLoadResult result = Ant::Asset::LoadAntMesh(input);

        CHECK_FALSE(result.IsValid());
        CHECK(Contains(result.GetErrorMessage(), "count"));
    }

    SECTION("indices")
    {
        std::istringstream input(
            "ANTMESH 1\n"
            "positions 1\n"
            "0 0 0\n"
            "indices 4294967296\n");

        const Ant::Asset::AntMeshLoadResult result = Ant::Asset::LoadAntMesh(input);

        CHECK_FALSE(result.IsValid());
        CHECK(Contains(result.GetErrorMessage(), "count"));
    }
}

TEST_CASE("AntMesh loader rejects non-renderable index buffers", "[Asset][AntMesh]")
{
    SECTION("empty indices")
    {
        std::istringstream input(
            "ANTMESH 1\n"
            "positions 1\n"
            "0 0 0\n"
            "indices 0\n"
            "end\n");

        const Ant::Asset::AntMeshLoadResult result = Ant::Asset::LoadAntMesh(input);

        CHECK_FALSE(result.IsValid());
        CHECK(Contains(result.GetErrorMessage(), "index"));
    }

    SECTION("not a triangle list")
    {
        std::istringstream input(
            "ANTMESH 1\n"
            "positions 3\n"
            "0 0 0\n"
            "1 0 0\n"
            "0 1 0\n"
            "indices 4\n"
            "0 1 2 0\n"
            "end\n");

        const Ant::Asset::AntMeshLoadResult result = Ant::Asset::LoadAntMesh(input);

        CHECK_FALSE(result.IsValid());
        CHECK(Contains(result.GetErrorMessage(), "triangle"));
    }
}

TEST_CASE("AntMesh loader rejects index values above uint32 range", "[Asset][AntMesh]")
{
    std::istringstream input(
        "ANTMESH 1\n"
        "positions 3\n"
        "0 0 0\n"
        "1 0 0\n"
        "0 1 0\n"
        "indices 3\n"
        "0 1 4294967296\n"
        "end\n");

    const Ant::Asset::AntMeshLoadResult result = Ant::Asset::LoadAntMesh(input);

    CHECK_FALSE(result.IsValid());
    CHECK(Contains(result.GetErrorMessage(), "index"));
}

TEST_CASE("AntMesh loader rejects trailing tokens after end", "[Asset][AntMesh]")
{
    std::istringstream input(
        "ANTMESH 1\n"
        "positions 3\n"
        "0 0 0\n"
        "1 0 0\n"
        "0 1 0\n"
        "indices 3\n"
        "0 1 2\n"
        "end extra\n");

    const Ant::Asset::AntMeshLoadResult result = Ant::Asset::LoadAntMesh(input);

    CHECK_FALSE(result.IsValid());
    CHECK(Contains(result.GetErrorMessage(), "Unexpected token"));
}

TEST_CASE("AntMesh load result asserts before exposing an invalid asset", "[Asset][AntMesh]")
{
    std::istringstream input("not-a-mesh\n");
    const Ant::Asset::AntMeshLoadResult result = Ant::Asset::LoadAntMesh(input);
    REQUIRE_FALSE(result.IsValid());

    ScopedThrowingAssertHandler assertHandler;

    CHECK_THROWS_AS(result.GetAsset(), Ant::Core::AssertionException);
}

TEST_CASE("Asset public headers do not include rendering or scene modules", "[Asset][Headers]")
{
    const std::filesystem::path publicDir = std::filesystem::path(ANT_ASSET_PUBLIC_DIR);
    const std::vector<std::filesystem::path> headers = {
        publicDir / "AntMeshLoader.h",
        publicDir / "MaterialAsset.h",
        publicDir / "TextureAsset.h",
        publicDir / "StaticMeshAsset.h"
    };

    for (const std::filesystem::path& header : headers)
    {
        std::ifstream input(header);
        REQUIRE(input.is_open());

        const std::string contents(
            (std::istreambuf_iterator<char>(input)),
            std::istreambuf_iterator<char>());

        CHECK_FALSE(Contains(contents, "#include \"RHI"));
        CHECK_FALSE(Contains(contents, "#include \"Renderer"));
        CHECK_FALSE(Contains(contents, "#include \"RenderCore"));
        CHECK_FALSE(Contains(contents, "#include \"Scene"));
    }
}
