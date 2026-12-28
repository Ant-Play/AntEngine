#include "AntMeshLoader.h"
#include "Misc/Assert.h"
#include "StaticMeshAsset.h"

#include <catch_amalgamated.hpp>

#include <algorithm>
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
        std::istringstream input("ANTMESH 99\npositions 0\nindices 0\nend\n");

        const Ant::Asset::AntMeshLoadResult result = Ant::Asset::LoadAntMesh(input);

        CHECK_FALSE(result.IsValid());
        CHECK(Contains(result.GetErrorMessage(), "version"));
    }
}

TEST_CASE("binary rigid AntMesh retains all vertex attributes, section order, and index winding", "[Asset][AntMesh]")
{
    using namespace Ant::Asset;
    const auto material = AssetReference::Parse("asset://Game/Materials/Facade.antmat");
    REQUIRE(material);
    const std::vector<StaticMeshVertex> vertices{
        {{0.00000000000037, -0.0, 1.5}, {0.2, 0.3}, {0.0, 0.0, 1.0}, {1.0, 0.0, 0.0, -1.0}},
        {{1.000000000003, 0.0000001, 1.5}, {0.7, 0.3}, {0.0, 0.0, 1.0}, {1.0, 0.0, 0.0, -1.0}},
        {{1.0, 1.0, 1.5}, {0.7, 0.8}, {0.0, 0.0, 1.0}, {1.0, 0.0, 0.0, -1.0}},
        {{0.0, 1.0, 1.5}, {0.2, 0.8}, {0.0, 0.0, 1.0}, {1.0, 0.0, 0.0, -1.0}},
    };
    const StaticMeshAsset source(vertices, {0, 1, 2, 2, 3, 0}, {{0, 3, material.GetValue()}, {3, 3, {}}});
    const auto encoded = SaveBinaryRigidAntMesh(source);
    REQUIRE(encoded);
    REQUIRE(encoded.GetValue().starts_with(AntMeshBinaryHeader));
    auto decoded = LoadAntMeshBytes(encoded.GetValue());
    REQUIRE(decoded.IsValid());
    CHECK(decoded.GetAsset().GetIndices() == source.GetIndices());
    const auto originalText = SaveAntMesh(source);
    REQUIRE(originalText);
    const auto restoredText = SaveAntMesh(decoded.TakeAsset());
    REQUIRE(restoredText);
    CHECK(originalText.GetValue() == restoredText.GetValue());

    const auto& raw = encoded.GetValue();
    CHECK_FALSE(LoadAntMeshBytes(std::string_view(raw).substr(0, raw.size() - 1)).IsValid());
    CHECK_FALSE(LoadAntMeshBytes(raw + '\0').IsValid());
    const auto indexOffset = AntMeshBinaryHeader.size() + 3 * sizeof(std::uint32_t) + vertices.size() * AntMeshBinaryVertexBytes;
    auto outOfRange = raw;
    std::fill_n(outOfRange.data() + indexOffset, sizeof(std::uint32_t), '\xff');
    CHECK_FALSE(LoadAntMeshBytes(outOfRange).IsValid());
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

TEST_CASE("Cooked deformation preserves bind matrices, four weights and clips", "[Asset][AntMesh]")
{
    using namespace Ant::Asset;
    using namespace Ant::Math;
    MeshSkeleton skeleton;
    skeleton.m_Joints = {{"Root"}, {"Eye left", 0}, {"Eye right", 0}, {"Lower lid", 2}};
    skeleton.m_Joints[1].m_LocalBind = Transform(Vector3(.01, .17, 1.622), Quaternion::Identity(), Vector3(1, 1, 1));
    skeleton.m_Joints[1].m_InverseBind = Matrix4x4::Translation(Vector3(-.01, -.17, -1.622));
    MeshAnimationClip clip;
    clip.m_Name = "At the counter";
    clip.m_Duration = 1.73;
    clip.m_Tracks.push_back({1, MeshAnimationPath::Translation, MeshAnimationInterpolation::Step,
        {{0, Vector4(0, .13, .2, 0)}, {1.73, Vector4(.05, .24, .3, 0)}}});
    clip.m_Tracks.push_back({2, MeshAnimationPath::Rotation, MeshAnimationInterpolation::Linear,
        {{0, Vector4(0, 0, 0, 1)}, {1.73, Vector4(0, .6, 0, .8)}}});
    skeleton.m_Clips.push_back(std::move(clip));
    std::vector<MeshSkinVertex> skin(3, MeshSkinVertex{{0,1,2,3}, {.2f, .15f, .25f, .4f}});
    const StaticMeshAsset mesh({{{.117, 0, 0}}, {{1, .911, 0}}, {{0, 1, .735}}}, {0,1,2},
        {{0,3,{}}}, std::move(skin), std::move(skeleton));
    REQUIRE(mesh.Validate().IsValid());
    REQUIRE_FALSE(SaveBinaryRigidAntMesh(mesh));
    auto binary = SaveCookedAntMesh(mesh);
    REQUIRE(binary);
    const auto& bytes = binary.GetValue();
    CHECK(bytes.starts_with(AntMeshSkinBinaryHeader));
    const auto restored = LoadAntMeshBytes(bytes);
    REQUIRE(restored.IsValid());
    REQUIRE(restored.GetAsset().GetSkeleton());
    const auto text = SaveAntMesh(mesh);
    const auto roundtrip = SaveAntMesh(restored.GetAsset());
    REQUIRE(text);
    REQUIRE(roundtrip);
    CHECK(text.GetValue() == roundtrip.GetValue());
    auto again = SaveCookedAntMesh(restored.GetAsset());
    REQUIRE(again);
    CHECK(bytes == again.GetValue());
    const auto start = AntMeshSkinBinaryHeader.size() + 12 + 3*AntMeshBinaryVertexBytes + 12 + 12;
    for (auto size : {start, start + 3 * sizeof(MeshSkinVertex), bytes.size() - 1})
        CHECK_FALSE(LoadAntMeshBytes(std::string_view(bytes).substr(0, size)).IsValid());
    CHECK_FALSE(LoadAntMeshBytes(bytes + '\0').IsValid());
    auto invalid = bytes;
    invalid[start] = 7;
    CHECK_FALSE(LoadAntMeshBytes(invalid).IsValid());
    invalid = bytes;
    std::fill_n(invalid.data() + start + 8, 4, '\xff');
    CHECK_FALSE(LoadAntMeshBytes(invalid).IsValid());
    invalid = bytes;
    invalid[start + 3 * sizeof(MeshSkinVertex)] = 65;
    CHECK_FALSE(LoadAntMeshBytes(invalid).IsValid());
}
