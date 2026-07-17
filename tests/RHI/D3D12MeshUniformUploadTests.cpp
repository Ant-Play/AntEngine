#include "D3D12MeshUniformUpload.h"

#include <catch_amalgamated.hpp>

TEST_CASE("D3D12 mesh uniform upload aligns constant buffer slices", "[RHI][D3D12]")
{
    CHECK(Ant::D3D12::D3D12ConstantBufferAlignment == 256u);
    CHECK(Ant::D3D12::AlignConstantBufferSize(0) == 0u);
    CHECK(Ant::D3D12::AlignConstantBufferSize(1) == 256u);
    CHECK(Ant::D3D12::AlignConstantBufferSize(255) == 256u);
    CHECK(Ant::D3D12::AlignConstantBufferSize(256) == 256u);
    CHECK(Ant::D3D12::AlignConstantBufferSize(257) == 512u);

    CHECK(
        Ant::D3D12::AlignConstantBufferSize(sizeof(Ant::D3D12::D3D12MeshPrimitiveUniformConstants)) %
            Ant::D3D12::D3D12ConstantBufferAlignment ==
        0u);
    CHECK(
        Ant::D3D12::AlignConstantBufferSize(sizeof(Ant::D3D12::D3D12MeshViewUniformConstants)) %
            Ant::D3D12::D3D12ConstantBufferAlignment ==
        0u);
    CHECK(
        Ant::D3D12::AlignConstantBufferSize(sizeof(Ant::D3D12::D3D12ForwardLightUniformConstants)) %
            Ant::D3D12::D3D12ConstantBufferAlignment ==
        0u);
}

TEST_CASE("D3D12 mesh uniform upload packs explicit primitive and view fields", "[RHI][D3D12]")
{
    Ant::RHI::MeshUniformData uniformData;
    uniformData.m_Primitive.m_LocalToWorld[12] = 4.0f;
    uniformData.m_Primitive.m_NormalToWorld[0] = 0.5f;
    uniformData.m_Primitive.m_NormalToWorld[5] = 1.0f;
    uniformData.m_Primitive.m_NormalToWorld[10] = 2.0f;
    uniformData.m_Primitive.m_PreviousLocalToWorld[13] = -2.0f;
    uniformData.m_Primitive.m_BoundsOrigin[1] = 5.0f;
    uniformData.m_Primitive.m_BoundsExtent[2] = 6.0f;
    uniformData.m_Primitive.m_BoundsRadius = 7.0f;
    uniformData.m_Primitive.m_MaterialBaseColor[0] = 0.125f;
    uniformData.m_Primitive.m_MaterialBaseColor[1] = 0.25f;
    uniformData.m_Primitive.m_MaterialBaseColor[2] = 0.5f;
    uniformData.m_Primitive.m_MaterialBaseColor[3] = 1.0f;
    uniformData.m_Primitive.m_PrimitiveIndex = 42u;
    uniformData.m_Primitive.m_PrimitiveGeneration = 9u;
    uniformData.m_Primitive.m_Flags = 3u;
    uniformData.m_View.m_View[0] = 11.0f;
    uniformData.m_View.m_Projection[5] = 12.0f;
    uniformData.m_View.m_ViewProjection[10] = 13.0f;
    uniformData.m_View.m_PreviousViewProjection[15] = 14.0f;
    uniformData.m_View.m_CameraWorldPosition[0] = 15.0f;
    uniformData.m_View.m_ViewportSize[2] = 640.0f;
    uniformData.m_View.m_TemporalJitter[0] = 0.25f;
    uniformData.m_ForwardLight.m_DirectionAndEnabled[2] = -1.0f;
    uniformData.m_ForwardLight.m_DirectionAndEnabled[3] = 1.0f;
    uniformData.m_ForwardLight.m_ColorAndIntensity[0] = 0.75f;
    uniformData.m_ForwardLight.m_ColorAndIntensity[3] = 2.0f;

    const Ant::D3D12::D3D12MeshPrimitiveUniformConstants primitiveConstants =
        Ant::D3D12::MakeD3D12MeshPrimitiveUniformConstants(uniformData.m_Primitive);
    const Ant::D3D12::D3D12MeshViewUniformConstants viewConstants =
        Ant::D3D12::MakeD3D12MeshViewUniformConstants(uniformData.m_View);
    const Ant::D3D12::D3D12ForwardLightUniformConstants lightConstants =
        Ant::D3D12::MakeD3D12ForwardLightUniformConstants(uniformData.m_ForwardLight);

    CHECK(primitiveConstants.m_LocalToWorld[12] == Catch::Approx(4.0f));
    CHECK(primitiveConstants.m_NormalToWorld[0] == Catch::Approx(0.5f));
    CHECK(primitiveConstants.m_NormalToWorld[5] == Catch::Approx(1.0f));
    CHECK(primitiveConstants.m_NormalToWorld[10] == Catch::Approx(2.0f));
    CHECK(primitiveConstants.m_PreviousLocalToWorld[13] == Catch::Approx(-2.0f));
    CHECK(primitiveConstants.m_BoundsOrigin[1] == Catch::Approx(5.0f));
    CHECK(primitiveConstants.m_BoundsExtent[2] == Catch::Approx(6.0f));
    CHECK(primitiveConstants.m_BoundsRadiusAndPadding[0] == Catch::Approx(7.0f));
    CHECK(primitiveConstants.m_MaterialBaseColor[0] == Catch::Approx(0.125f));
    CHECK(primitiveConstants.m_MaterialBaseColor[1] == Catch::Approx(0.25f));
    CHECK(primitiveConstants.m_MaterialBaseColor[2] == Catch::Approx(0.5f));
    CHECK(primitiveConstants.m_MaterialBaseColor[3] == Catch::Approx(1.0f));
    CHECK(primitiveConstants.m_PrimitiveIds[0] == 42u);
    CHECK(primitiveConstants.m_PrimitiveIds[1] == 9u);
    CHECK(primitiveConstants.m_PrimitiveIds[2] == 3u);

    CHECK(viewConstants.m_View[0] == Catch::Approx(11.0f));
    CHECK(viewConstants.m_Projection[5] == Catch::Approx(12.0f));
    CHECK(viewConstants.m_ViewProjection[10] == Catch::Approx(13.0f));
    CHECK(viewConstants.m_PreviousViewProjection[15] == Catch::Approx(14.0f));
    CHECK(viewConstants.m_CameraWorldPosition[0] == Catch::Approx(15.0f));
    CHECK(viewConstants.m_ViewportSize[2] == Catch::Approx(640.0f));
    CHECK(viewConstants.m_TemporalJitter[0] == Catch::Approx(0.25f));

    CHECK(lightConstants.m_DirectionAndEnabled[2] == Catch::Approx(-1.0f));
    CHECK(lightConstants.m_DirectionAndEnabled[3] == Catch::Approx(1.0f));
    CHECK(lightConstants.m_ColorAndIntensity[0] == Catch::Approx(0.75f));
    CHECK(lightConstants.m_ColorAndIntensity[3] == Catch::Approx(2.0f));
}
