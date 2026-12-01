#include "D3D12RHI.h"
#include "D3D12Texture.h"
#include "ForwardLightUniformData.h"
#include "MeshShaderLayout.h"

#include <catch_amalgamated.hpp>

#include <array>
#include <cstddef>
#include <cstdint>

TEST_CASE("D3D12 material shader evaluates normals and PBR lighting numerically",
    "[RHI][D3D12][Material][Pixel]")
{
    using namespace Ant::RHI;
    using Ant::Render::LightingDebugView;
    using Ant::Render::PackedStaticMeshVertex;

    auto device = Ant::D3D12::CreateD3D12Device(DeviceDesc{.m_bEnableDebugLayer = false});
    auto target = device->CreateTexture(TextureDesc{
        .m_Width = 16,
        .m_Height = 16,
        .m_Format = Format::B8G8R8A8Unorm,
        .m_Usage = TextureUsage::RenderTarget | TextureUsage::ShaderResource,
        .m_ClearColor = ClearColor(0.0f, 0.0f, 0.0f, 1.0f),
        .m_DebugName = "PBR.Readback.Target",
    });
    auto* nativeTarget = dynamic_cast<Ant::D3D12::D3D12Texture*>(target.get());
    REQUIRE(nativeTarget != nullptr);

    constexpr float planeNormal = 0.70710678f;
    const PackedStaticMeshVertex vertices[] = {
        {{-1.0f, -1.0f, 0.25f}, {0.0f, 1.0f}, {planeNormal, 0.0f, planeNormal}},
        {{-1.0f,  5.0f, 0.25f}, {0.0f, -2.0f}, {planeNormal, 0.0f, planeNormal}},
        {{ 3.0f, -1.0f, 0.25f}, {2.0f, 1.0f}, {planeNormal, 0.0f, planeNormal}},
    };
    const std::uint32_t indices[] = {0u, 1u, 2u};
    const BufferInitialData vertexData{.m_Data = vertices, .m_SizeInBytes = sizeof(vertices)};
    const BufferInitialData indexData{.m_Data = indices, .m_SizeInBytes = sizeof(indices)};
    auto vertexBuffer = device->CreateBuffer(BufferDesc{
        .m_SizeInBytes = sizeof(vertices), .m_Usage = BufferUsage::Vertex,
        .m_DebugName = "PBR.Readback.Vertices"}, &vertexData);
    auto indexBuffer = device->CreateBuffer(BufferDesc{
        .m_SizeInBytes = sizeof(indices), .m_Usage = BufferUsage::Index,
        .m_DebugName = "PBR.Readback.Indices"}, &indexData);
    REQUIRE(vertexBuffer != nullptr);
    REQUIRE(indexBuffer != nullptr);

    auto sampler = device->CreateSampler(SamplerDesc{
        .m_Filter = SamplerFilter::Point,
        .m_AddressU = SamplerAddressMode::Clamp,
        .m_AddressV = SamplerAddressMode::Clamp,
        .m_DebugName = "PBR.Readback.Sampler",
    });
    REQUIRE(sampler != nullptr);
    const std::array<std::uint8_t, 4> tangentX{255, 128, 128, 255};
    const TextureInitialData normalData{
        .m_Data = tangentX.data(), .m_SizeInBytes = tangentX.size(), .m_RowPitchInBytes = 4,
    };
    auto normalMap = device->CreateTexture(TextureDesc{
        .m_Width = 1, .m_Height = 1, .m_Format = Format::R8G8B8A8Unorm,
        .m_Usage = TextureUsage::ShaderResource, .m_DebugName = "PBR.Readback.TangentX",
    }, &normalData);
    REQUIRE(normalMap != nullptr);

    auto draw = [&](const MeshUniformData& uniform, const MaterialBinding& material)
    {
        auto command = device->CreateCommandList();
        command->Begin();
        command->BeginTextureRenderPass(TextureRenderPassDesc{.m_ColorTarget = target.get()});
        command->SetMeshUniformData(uniform);
        command->SetMaterialBinding(material);
        command->DrawMesh(DrawMeshDesc{
            .m_VertexBuffer = vertexBuffer.get(),
            .m_IndexBuffer = indexBuffer.get(),
            .m_VertexStrideInBytes = sizeof(PackedStaticMeshVertex),
            .m_VertexCount = 3,
            .m_IndexCount = 3,
        });
        command->EndTextureRenderPass();
        command->End();
        device->GetGraphicsQueue().Execute(*command);
        device->GetGraphicsQueue().WaitForIdle();

        const auto result = nativeTarget->ReadbackPixels();
        const std::size_t pixel = 8u * result.m_RowPitchInBytes + 8u * 4u;
        REQUIRE(result.m_Pixels.size() > pixel + 3);
        return std::array{result.m_Pixels[pixel + 2], result.m_Pixels[pixel + 1],
            result.m_Pixels[pixel], result.m_Pixels[pixel + 3]};
    };

    MeshUniformData uniform;
    uniform.m_Primitive.m_LocalToWorld[0] = 2.0f;
    uniform.m_Primitive.m_LocalToWorld[5] = 0.5f;
    uniform.m_Primitive.m_NormalToWorld[0] = 0.5f;
    uniform.m_Primitive.m_NormalToWorld[5] = 2.0f;
    uniform.m_ForwardLight.m_LightingOptions[0] = static_cast<std::uint32_t>(LightingDebugView::Normals);

    // For diag(2, 0.5, 1), inverse-transpose maps (1, 0, 1) to
    // (1, 0, 2) / sqrt(5), which encodes as (185, 128, 242).
    const auto geometric = draw(uniform, {});
    CHECK(geometric[0] >= 182);
    CHECK(geometric[0] <= 188);
    CHECK(geometric[1] >= 125);
    CHECK(geometric[1] <= 130);
    CHECK(geometric[2] >= 239);
    CHECK(geometric[2] <= 245);

    // +X tangent projected onto the normal plane is (2, 0, -1) / sqrt(5).
    const auto mapped = draw(uniform, MaterialBinding{
        .m_Normal = {.m_View = normalMap->GetDefaultShaderResourceView(), .m_Sampler = sampler.get()},
        .m_Flags = MaterialBindingFlags::HasNormalTexture,
    });
    CHECK(mapped[0] >= 239);
    CHECK(mapped[0] <= 245);
    CHECK(mapped[1] >= 125);
    CHECK(mapped[1] <= 130);
    CHECK(mapped[2] >= 67);
    CHECK(mapped[2] <= 74);

    uniform.m_ForwardLight.m_LightingOptions[0] = static_cast<std::uint32_t>(LightingDebugView::Lit);
    // Enter the tone-mapped lighting path with black incoming ambient color.
    uniform.m_ForwardLight.m_SkyColorAndIntensity[3] = 1.0f;
    const auto emitted = draw(uniform, MaterialBinding{.m_Emissive = {1.0f, 0.0f, 0.0f}});
    CHECK(emitted[0] >= 184);
    CHECK(emitted[0] <= 192);
    CHECK(emitted[1] == 0);
    CHECK(emitted[2] == 0);
    CHECK(emitted[3] == 255);

    const std::array<std::uint8_t, 4> ormPixel{128, 128, 128, 255};
    const TextureInitialData ormData{
        .m_Data = ormPixel.data(), .m_SizeInBytes = ormPixel.size(), .m_RowPitchInBytes = 4,
    };
    auto ormTexture = device->CreateTexture(TextureDesc{
        .m_Width = 1, .m_Height = 1, .m_Format = Format::R8G8B8A8Unorm,
        .m_Usage = TextureUsage::ShaderResource, .m_DebugName = "PBR.Readback.Orm",
    }, &ormData);
    REQUIRE(ormTexture != nullptr);
    for (std::size_t color = 0; color < 3; ++color)
    {
        uniform.m_Primitive.m_MaterialBaseColor[color] = 1.0f;
        uniform.m_ForwardLight.m_SkyColorAndIntensity[color] = 1.0f;
        uniform.m_ForwardLight.m_GroundColor[color] = 1.0f;
    }
    uniform.m_Primitive.m_MaterialBaseColor[1] = 0.25f;
    // White sky/ground eliminates direction and filtering from this check.
    // N dot V clamps to zero, so F = 1 - (0.5 * 128/255) = 0.749.
    // AO * (F + (1-F) * (1-0.8*AO) * baseColor) gives (0.451, 0.395, 0.451).
    // After tone mapping and sRGB the independent reference is (151, 145, 151).
    const auto ambient = draw(uniform, MaterialBinding{
        .m_Orm = {.m_View = ormTexture->GetDefaultShaderResourceView(), .m_Sampler = sampler.get()},
        .m_Flags = MaterialBindingFlags::HasOrmTexture,
        .m_Metallic = 0.8f,
    });
    CHECK(ambient[0] >= 149);
    CHECK(ambient[0] <= 153);
    CHECK(ambient[1] >= 143);
    CHECK(ambient[1] <= 147);
    CHECK(ambient[0] == ambient[2]);

    uniform.m_Primitive.m_LocalToWorld[14] = -0.5f;
    uniform.m_View.m_ViewProjection[14] = 0.5f;
    {
        MeshUniformData environmentOnly = uniform;
        environmentOnly.m_Primitive.m_MaterialBaseColor[1] = 1.0f;
        environmentOnly.m_ForwardLight.m_SkyColorAndIntensity[1] = 0.0f;
        environmentOnly.m_ForwardLight.m_SkyColorAndIntensity[2] = 0.0f;
        environmentOnly.m_ForwardLight.m_GroundColor[0] = 0.0f;
        environmentOnly.m_ForwardLight.m_GroundColor[1] = 0.0f;
        const MaterialBinding smoothMetal{.m_Metallic = 1.0f, .m_Roughness = 0.2f};
        const MaterialBinding roughMetal{.m_Metallic = 1.0f, .m_Roughness = 1.0f};

        // The camera-relative center pixel reflects toward +Z (R.z = 0.377).
        // With no direct light, the white conductor picks up mainly the red sky.
        const auto reflectsSky = draw(environmentOnly, smoothMetal);
        CHECK(reflectsSky[0] >= 168);
        CHECK(reflectsSky[0] <= 173);
        CHECK(reflectsSky[1] == 0);
        CHECK(reflectsSky[2] >= 132);
        CHECK(reflectsSky[2] <= 138);

        // The rough lobe averages equal incoming red and blue radiance to 0.5.
        const auto reflectsAverage = draw(environmentOnly, roughMetal);
        CHECK(reflectsAverage[0] >= 154);
        CHECK(reflectsAverage[0] <= 158);
        CHECK(reflectsAverage[0] == reflectsAverage[2]);

        // Rotate the shading normal to -X without moving the sampled surface.
        // This reflects toward -Z (R.z = -0.943), so the blue ground dominates.
        auto& normalMatrix = environmentOnly.m_Primitive.m_NormalToWorld;
        normalMatrix[0] = -planeNormal;
        normalMatrix[2] = planeNormal;
        normalMatrix[5] = 1.0f;
        normalMatrix[8] = -planeNormal;
        normalMatrix[10] = -planeNormal;
        const auto reflectsGround = draw(environmentOnly, smoothMetal);
        CHECK(reflectsGround[0] >= 57);
        CHECK(reflectsGround[0] <= 63);
        CHECK(reflectsGround[1] == 0);
        CHECK(reflectsGround[2] >= 183);
        CHECK(reflectsGround[2] <= 188);

        // White environment intensity 0.5 times conductor F0 gives
        // (0.40, 0.20, 0.10) regardless of view angle at roughness 1.
        environmentOnly.m_Primitive.m_MaterialBaseColor[0] = 0.8f;
        environmentOnly.m_Primitive.m_MaterialBaseColor[1] = 0.4f;
        environmentOnly.m_Primitive.m_MaterialBaseColor[2] = 0.2f;
        environmentOnly.m_ForwardLight.m_SkyColorAndIntensity[1] = 1.0f;
        environmentOnly.m_ForwardLight.m_SkyColorAndIntensity[2] = 1.0f;
        environmentOnly.m_ForwardLight.m_GroundColor[0] = 1.0f;
        environmentOnly.m_ForwardLight.m_GroundColor[1] = 1.0f;
        environmentOnly.m_ForwardLight.m_SkyColorAndIntensity[3] = 0.5f;
        const auto tintedMetal = draw(environmentOnly, roughMetal);
        CHECK(tintedMetal[0] >= 143);
        CHECK(tintedMetal[0] <= 148);
        CHECK(tintedMetal[1] >= 111);
        CHECK(tintedMetal[1] <= 116);
        CHECK(tintedMetal[2] >= 83);
        CHECK(tintedMetal[2] <= 88);
    }

    uniform.m_ForwardLight.m_SkyColorAndIntensity[3] = 0.0f;
    // Choose L so H aligns with the inverse-transpose normal at this pixel.
    uniform.m_ForwardLight.m_DirectionAndEnabled[0] = 0.8956f;
    uniform.m_ForwardLight.m_DirectionAndEnabled[1] = -0.2357f;
    uniform.m_ForwardLight.m_DirectionAndEnabled[2] = 0.3769f;
    uniform.m_ForwardLight.m_DirectionAndEnabled[3] = 1.0f;
    uniform.m_ForwardLight.m_ColorAndIntensity[3] = 1.0f;
    const auto smooth = draw(uniform, MaterialBinding{.m_Metallic = 1.0f, .m_Roughness = 0.2f});
    const auto rough = draw(uniform, MaterialBinding{.m_Metallic = 1.0f, .m_Roughness = 0.9f});
    CHECK(smooth[0] > rough[0] + 80);
    CHECK(rough[0] > 0);
}
