#pragma once

#include "RHIFrame.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace Ant::Render
{
    struct PackedStaticMeshVertex
    {
        float m_Position[3];
        float m_UV[2];
        float m_Normal[3];
        float m_Tangent[4] = {};
    };

    struct PackedSkinnedMeshVertex
    {
        PackedStaticMeshVertex m_Surface;
        std::uint16_t m_Joints[4];
        float m_Weights[4];
    };

    struct ShaderVertexElement
    {
        const char* m_Semantic;
        std::size_t m_Offset;
        std::size_t m_Components;
    };

    inline constexpr std::array StaticMeshVertexElements{
        ShaderVertexElement{"POSITION", offsetof(PackedStaticMeshVertex, m_Position),
            std::extent_v<decltype(PackedStaticMeshVertex::m_Position)>},
        ShaderVertexElement{"TEXCOORD", offsetof(PackedStaticMeshVertex, m_UV),
            std::extent_v<decltype(PackedStaticMeshVertex::m_UV)>},
        ShaderVertexElement{"NORMAL", offsetof(PackedStaticMeshVertex, m_Normal),
            std::extent_v<decltype(PackedStaticMeshVertex::m_Normal)>},
        ShaderVertexElement{"TANGENT", offsetof(PackedStaticMeshVertex, m_Tangent),
            std::extent_v<decltype(PackedStaticMeshVertex::m_Tangent)>},
    };

    struct MeshPrimitiveShaderConstants
    {
        float m_LocalToWorld[16] = {};
        float m_NormalToWorld[16] = {};
        float m_PreviousLocalToWorld[16] = {};
        float m_BoundsOrigin[4] = {};
        float m_BoundsExtent[4] = {};
        float m_BoundsRadiusAndPadding[4] = {};
        float m_MaterialBaseColor[4] = {};
        std::uint32_t m_PrimitiveIds[4] = {};
        float m_MaterialParameters[4] = {};
        float m_MaterialEmissive[4] = {};
        float m_MaterialSpecular[4] = {1, 1, 1, 1};
        float m_MaterialClearcoat[4] = {};
        float m_MaterialTransmission[4] = {};
    };

    using MeshViewShaderConstants = Ant::RHI::MeshViewUniformData;
    using ForwardLightShaderConstants = Ant::RHI::MeshForwardLightUniformData;

    struct DaylightSkyShaderConstants
    {
        float m_ClipToWorld[16] = {};
        std::array<float, 4> m_ToSunAndIntensity{}, m_SunColor{}, m_ZenithAndIntensity{}, m_Ground{};
    };

    inline constexpr std::uint32_t DiffuseGIPrimaryRays = 96;
    inline constexpr std::uint32_t DiffuseGISecondaryRays = DiffuseGIPrimaryRays / 4;
    inline constexpr std::uint32_t DiffuseGISecondaryRayResultBytes = 3 * sizeof(float);
    inline constexpr float DiffuseGISecondaryRangeInCells = 2.5f;
    inline constexpr std::uint32_t DiffuseGILocalGroups = 4;
    // History stores sixteen distance pairs, validity (padded), and the six
    // secondary lobes. The current secondary endpoint stays at the very end.
    inline constexpr std::uint32_t DiffuseGIVisibilityHistoryBytes = 16 * 8 + 16;
    inline constexpr std::uint32_t DiffuseGIPrimaryProbeBytes = 22 * 16 + 2 * 6 * 12 +
        DiffuseGILocalGroups * (2 * 6 * 12 + 8) + DiffuseGIVisibilityHistoryBytes + 6 * 12;
    inline constexpr std::uint32_t DiffuseGIProbeBytes = DiffuseGIPrimaryProbeBytes + 6 * 12;
    inline constexpr std::uint32_t DiffuseGITraceGroupSize = 32;
    inline constexpr std::uint32_t DiffuseGIRayResultBytes = (1 + DiffuseGILocalGroups) * 16;
    // A tour of adjacent Fibonacci directions (maximum dot product at each step).
    // This changes dispatch order only. Ray results and reduction use sample index.
    inline constexpr std::array<std::uint32_t, DiffuseGIPrimaryRays> DiffuseGIRayOrder{
        0, 3, 8, 16, 24, 37, 50, 63, 76, 84, 92, 95,
        93, 88, 80, 72, 59, 46, 33, 20, 12, 4, 1, 6,
        14, 22, 35, 48, 61, 74, 82, 90, 85, 77, 69, 56,
        43, 30, 17, 9, 25, 38, 51, 64, 67, 54, 41, 28,
        15, 7, 2, 5, 13, 21, 34, 47, 60, 73, 81, 89,
        94, 91, 86, 78, 70, 57, 44, 31, 18, 10, 23, 36,
        49, 62, 75, 83, 65, 52, 39, 26, 42, 55, 68, 71,
        79, 87, 66, 53, 40, 27, 19, 11, 32, 45, 58, 29,
    };
    static_assert([] {
        std::array<bool, DiffuseGIPrimaryRays> seen{};
        for (const auto sample : DiffuseGIRayOrder)
        {
            if (sample >= seen.size() || seen[sample])
                return false;
            seen[sample] = true;
        }
        return true;
    }());

    struct DiffuseGIUpdateConstants
    {
        float m_ProbeOriginSpacing[4] = {};
        std::uint32_t m_ProbeGridAndNodes[4] = {};
        float m_TraceDistanceAndBias[4] = {}; // Primary range, surface bias, secondary segment range, emission scale delta.
        float m_SunDirection[4] = {};
        float m_SunRadiance[4] = {};
        std::uint32_t m_TraceCounts[4] = {};
        // X = update count. YZW = physical offset in the reduction pass.
        // In CSMain only, Y is the active group width (see ForTrace below).
        std::uint32_t m_TraceBatch[4] = {};
        float m_SkyHorizon[4] = {};
        float m_SkyZenith[4] = {};
    };

    // A small ray batch otherwise occupies only a few waves, each waiting
    // for its longest BVH walk. Spread it across more independent groups.
    // For large updates restore full waves to bound dispatch and issue cost.
    struct DiffuseGITraceDispatch
    {
        std::uint32_t m_ActiveLanes;
        std::uint32_t m_Groups;

        [[nodiscard]] static constexpr DiffuseGITraceDispatch Plan(std::uint32_t probes, std::uint32_t rays)
        {
            const auto count = probes * rays;
            const auto width = count <= 6144u ? 4u : count <= 12288u ? 8u :
                count <= 24576u ? 16u : DiffuseGITraceGroupSize;
            return {width, (count + width - 1u) / width};
        }

        [[nodiscard]] constexpr DiffuseGIUpdateConstants ForTrace(DiffuseGIUpdateConstants constants) const
        {
            constants.m_TraceBatch[1] = m_ActiveLanes;
            return constants;
        }
    };

    struct DiffuseGIInvalidateLocalConstants
    {
        std::uint32_t m_ProbeLayout[4] = {}; // Candidate count, probe stride, reserved, reserved.
        std::uint32_t m_RemovedLights[4] = {};
    };

    struct ImGuiVertexShaderConstants
    {
        float m_ProjectionMatrix[16];
    };
}
