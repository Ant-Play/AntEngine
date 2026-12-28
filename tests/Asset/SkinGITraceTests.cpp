#include "SkinGITrace.h"
#include "StaticMeshAsset.h"

#include <catch_amalgamated.hpp>

#include <algorithm>
#include <array>
#include <set>

namespace
{
    using namespace Ant::Asset;

    StaticMeshAsset TraceMesh()
    {
        std::vector<StaticMeshVertex> vertices{
            {{.001, .001, 0}}, {{.061, .001, 0}}, {{.001, .061, 0}},
            {{.002, .002, 0}, {.25, .25}}, {{.062, .002, 0}, {.75, .25}}, {{.002, .062, 0}, {.25, .75}},
        };
        const MeshSkinVertex influence{{0, 0, 0, 0}, {1, 0, 0, 0}};
        MeshSkeleton skeleton;
        skeleton.m_Joints.push_back({.m_Name = "Root"});
        return StaticMeshAsset(std::move(vertices), {0, 1, 2, 3, 4, 5, 0, 1, 2, 3, 4, 5, 0, 1, 2},
            {{0, 6, {}}, {6, 6, {}}, {12, 3, {}}}, std::vector<MeshSkinVertex>(6, influence), std::move(skeleton));
    }

    using SourceFace = std::pair<std::uint32_t, std::array<std::uint32_t, 3>>;

    std::multiset<SourceFace> SourceFaces(const MeshGIPrototype& prototype)
    {
        std::multiset<SourceFace> result;
        for (const auto& face : prototype.m_Faces)
        {
            const auto [a, b, c] = face.m_Vertices;
            const auto& vertices = prototype.m_SourceVertices;
            result.emplace(face.m_Section, std::array{vertices.at(a), vertices.at(b), vertices.at(c)});
        }
        return result;
    }

    void CheckNode(const MeshGIPrototype& prototype, std::uint32_t index, std::uint32_t escape,
        std::set<std::uint32_t>& covered)
    {
        const auto& node = prototype.m_TopologyNodes.at(index);
        REQUIRE((node.m_CountAndEscape & MeshGITraceEscapeMask) == escape);
        const auto count = node.m_CountAndEscape >> 28;
        if (count)
        {
            REQUIRE(count <= 4);
            for (auto i = node.m_FirstTriangle; i < node.m_FirstTriangle + count; ++i)
            {
                REQUIRE(i < prototype.m_Faces.size());
                REQUIRE(covered.insert(i).second);
            }
            return;
        }
        const auto right = prototype.m_TopologyNodes.at(index + 1).m_CountAndEscape & MeshGITraceEscapeMask;
        REQUIRE(right > index + 1);
        REQUIRE(right < escape);
        CheckNode(prototype, index + 1, right, covered);
        CheckNode(prototype, right, escape, covered);
    }
}

TEST_CASE("Skin GI preparation preserves section policy and deterministic source topology", "[asset][gi]")
{
    const auto mesh = TraceMesh();
    REQUIRE(mesh.Validate().IsValid());
    const auto prepared = PrepareSkinGITrace(mesh, .025f);
    const auto again = PrepareSkinGITrace(mesh, .025f);
    REQUIRE(prepared);
    REQUIRE(again);
    REQUIRE(prepared->m_CellSize == .025f);
    REQUIRE(prepared->m_Sections.size() == 3);
    const auto& opaque = *prepared->m_Sections[0].m_Opaque;
    const auto& exact = *prepared->m_Sections[1].m_Exact;
    REQUIRE(opaque.m_Faces.size() == 1);
    REQUIRE(opaque.m_BindError > 0);
    REQUIRE(exact.m_Faces.size() == 2);
    REQUIRE(exact.m_BindError == 0);
    REQUIRE(opaque.m_MaskUVs.empty());
    REQUIRE(exact.m_MaskUVs.size() == exact.m_Faces.size());
    const auto maskedFace = std::ranges::find_if(exact.m_Faces, [&](const auto& face) {
        return exact.m_SourceVertices[face.m_Vertices[0]] == 3;
    });
    REQUIRE(maskedFace != exact.m_Faces.end());
    const auto& alphaUV = exact.m_MaskUVs.at(maskedFace->m_MaskUV);
    REQUIRE(alphaUV.m_UvAndEdgeU == std::array{.25f, .25f, .5f, 0.f});
    REQUIRE(alphaUV.m_EdgeV == std::array{0.f, .5f});
    REQUIRE(SourceFaces(exact) == SourceFaces(*again->m_Sections[1].m_Exact));
    REQUIRE(exact.m_SourceVertices == again->m_Sections[1].m_Exact->m_SourceVertices);
    const std::array policies{MeshGISectionPolicy::Opaque, MeshGISectionPolicy::Exact, MeshGISectionPolicy::Excluded};
    bool usedPrepared = true;
    const auto fallback = ResolveMeshGIPrototype(mesh, policies, .025f, usedPrepared);
    REQUIRE_FALSE(usedPrepared);
    auto expected = SourceFaces(opaque);
    expected.merge(SourceFaces(exact));
    REQUIRE(SourceFaces(*fallback) == expected);
    REQUIRE(fallback->m_ReferenceTriangles == 4);
    REQUIRE(fallback->m_MaskUVs.size() == exact.m_MaskUVs.size());
    std::set<std::uint32_t> covered;
    CheckNode(*fallback, 0, static_cast<std::uint32_t>(fallback->m_TopologyNodes.size()), covered);
    REQUIRE(covered.size() == fallback->m_Faces.size());

    const auto reference = PrepareSkinGITrace(mesh, 0);
    REQUIRE(reference->m_Sections[0].m_Exact == reference->m_Sections[0].m_Opaque);
    const auto full = ResolveMeshGIPrototype(mesh, policies, 0, usedPrepared);
    REQUIRE(full->m_Faces.size() == 4);
    REQUIRE(full->m_BindError == 0);

    std::stop_source canceled;
    canceled.request_stop();
    REQUIRE_FALSE(PrepareSkinGITrace(mesh, .025f, canceled.get_token()));
}
