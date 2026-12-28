#pragma once

#include "Math/Vector.h"
#include "Templates/SharedPtr.h"

#include <array>
#include <cstdint>
#include <span>
#include <stop_token>
#include <vector>

namespace Ant::Asset
{
    class StaticMeshAsset;

    enum class MeshGISectionPolicy : std::uint8_t { Excluded, Opaque, Exact };

    inline constexpr std::uint32_t MeshGITraceEscapeMask = 0x0fffffffu;

    struct MeshGITraceNode final
    {
        std::uint32_t m_FirstTriangle = 0;
        std::uint32_t m_CountAndEscape = 0;
    };

    struct MeshGITriangle final
    {
        static constexpr auto NoMaskUV = std::uint32_t{0xffffffffu};
        std::array<std::uint32_t, 3> m_Vertices;
        std::uint32_t m_Section = 0;
        std::uint32_t m_MaskUV = NoMaskUV;
    };

    struct MeshGITraceUV final
    {
        std::array<float, 4> m_UvAndEdgeU;
        std::array<float, 2> m_EdgeV;
    };

    // Geometry-only inputs for an instance's exact current pose and its live trace material.
    struct MeshGIPrototype final
    {
        std::vector<MeshGITriangle> m_Faces;
        std::vector<std::uint32_t> m_SourceVertices;
        std::vector<Ant::Math::Vector3> m_AuthoredNormals;
        std::vector<MeshGITraceUV> m_MaskUVs;
        std::vector<MeshGITraceNode> m_TopologyNodes;
        double m_BindError = 0, m_BindRadius = 0;
        double m_SourceArea = 0, m_RetainedArea = 0;
        std::uint64_t m_ReferenceTriangles = 0;
    };

    struct SkinGITraceData final
    {
        struct Section final
        {
            Ant::SharedPtr<const MeshGIPrototype> m_Exact;
            Ant::SharedPtr<const MeshGIPrototype> m_Opaque;
        };

        float m_CellSize = 0;
        std::vector<Section> m_Sections;
    };

    [[nodiscard]] float EffectiveSkinGICell(float cell) noexcept;

    // Prepared on verified decode workers. Section variants are independent of material
    // dependencies, instance overrides, pose and world origin, and own no source mesh references.
    [[nodiscard]] Ant::SharedPtr<const SkinGITraceData> PrepareSkinGITrace(
        const StaticMeshAsset& mesh, float cellSize, std::stop_token stop = {});

    // Selects material policy at publication. Missing/mismatched derived data uses the same builder.
    [[nodiscard]] Ant::SharedPtr<const MeshGIPrototype> ResolveMeshGIPrototype(const StaticMeshAsset& mesh,
        std::span<const MeshGISectionPolicy> policies, float cellSize, bool& usedPrepared);
}
