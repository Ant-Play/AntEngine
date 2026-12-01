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
    };

    using MeshViewShaderConstants = Ant::RHI::MeshViewUniformData;
    using ForwardLightShaderConstants = Ant::RHI::MeshForwardLightUniformData;

    struct ImGuiVertexShaderConstants
    {
        float m_ProjectionMatrix[16];
    };
}
