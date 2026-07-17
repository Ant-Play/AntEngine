#include "FrameRenderContext.h"
#include "ForwardLightUniformData.h"
#include "MeshBatch.h"
#include "PrimitiveUniformData.h"
#include "RenderCamera.h"
#include "RenderFrame.h"
#include "RenderMesh.h"
#include "ViewUniformData.h"

#include "Math/Color.h"

#include <catch_amalgamated.hpp>

#include <utility>

namespace
{
    class TestSwapChain final : public Ant::RHI::IRHISwapChain
    {
    public:
        std::uint32_t GetCurrentBackBufferIndex() const override { return 0; }
        void Resize(std::uint32_t, std::uint32_t) override {}
        void Present(bool) override {}
    };

    class TestCommandList final : public Ant::RHI::IRHICommandList
    {
    public:
        void Begin() override {}
        void Transition(const Ant::RHI::ResourceTransitionDesc&) override {}
        void BeginSwapChainRenderPass(
            Ant::RHI::IRHISwapChain&,
            const Ant::RHI::SwapChainRenderPassDesc&) override {}
        void EndSwapChainRenderPass(Ant::RHI::IRHISwapChain&) override {}
        void BeginTextureRenderPass(const Ant::RHI::TextureRenderPassDesc&) override {}
        void EndTextureRenderPass() override {}
        void SetMeshTransformConstants(const Ant::RHI::MeshTransformConstants&) override {}
        void SetMeshUniformData(const Ant::RHI::MeshUniformData&) override {}
        void SetMaterialBinding(const Ant::RHI::MaterialBinding&) override {}
        void DrawMesh(const Ant::RHI::DrawMeshDesc&) override {}
        void End() override {}
    };

    class TestBuffer final : public Ant::RHI::IRHIBuffer
    {
    public:
        explicit TestBuffer(Ant::RHI::BufferDesc desc)
            : m_Desc(std::move(desc))
        {
        }

        const Ant::RHI::BufferDesc& GetDesc() const noexcept override { return m_Desc; }

    private:
        Ant::RHI::BufferDesc m_Desc;
    };
}

TEST_CASE("RenderFrame starts with zero frame statistics", "[RenderCore]")
{
    const Ant::Render::RenderFrame frame;

    CHECK(frame.GetFrameIndex() == 0);
    CHECK(frame.GetBackBufferIndex() == 0);
}

TEST_CASE("RenderFrame advances frame statistics", "[RenderCore]")
{
    Ant::Render::RenderFrame frame;

    frame.Advance(1);

    CHECK(frame.GetFrameIndex() == 1);
    CHECK(frame.GetBackBufferIndex() == 1);
}

TEST_CASE("FrameRenderContext stores current RHI frame objects", "[RenderCore]")
{
    TestCommandList commandList;
    TestSwapChain swapChain;

    const Ant::Render::FrameRenderContext context(commandList, swapChain);

    CHECK(context.m_CommandList == &commandList);
    CHECK(context.m_SwapChain == &swapChain);
}

TEST_CASE("RenderMesh converts plain render packet data to an RHI draw", "[RenderCore]")
{
    TestBuffer vertices(
        Ant::RHI::BufferDesc{
            .m_SizeInBytes = 36,
            .m_Usage = Ant::RHI::BufferUsage::Vertex,
            .m_DebugName = "RenderMeshVertices",
        });
    TestBuffer indices(
        Ant::RHI::BufferDesc{
            .m_SizeInBytes = 12,
            .m_Usage = Ant::RHI::BufferUsage::Index,
            .m_DebugName = "RenderMeshIndices",
        });

    Ant::Render::RenderMesh mesh{
        .m_VertexBuffer = &vertices,
        .m_IndexBuffer = &indices,
        .m_VertexStrideInBytes = 12,
        .m_VertexCount = 3,
        .m_IndexFormat = Ant::RHI::IndexFormat::Uint32,
        .m_IndexCount = 3,
    };
    mesh.m_LocalToWorld =
        Ant::Math::Matrix4x4::Scale(Ant::Math::Vector3(2.0, 1.0, 0.5)) *
        Ant::Math::Matrix4x4::Translation(Ant::Math::Vector3(10.0, 20.0, 30.0));

    REQUIRE(mesh.IsValid());
    const Ant::RHI::DrawMeshDesc draw = mesh.ToDrawMeshDesc();

    CHECK(draw.m_VertexBuffer == &vertices);
    CHECK(draw.m_IndexBuffer == &indices);
    CHECK(draw.m_VertexStrideInBytes == 12);
    CHECK(draw.m_VertexCount == 3);
    CHECK(draw.m_IndexFormat == Ant::RHI::IndexFormat::Uint32);
    CHECK(draw.m_IndexCount == 3);

    Ant::Render::RenderCamera camera;
    camera.m_ViewProjectionMatrix = Ant::Math::Matrix4x4(
        2.0, 0.0, 0.0, 0.0,
        0.0, 3.0, 0.0, 0.0,
        0.0, 0.0, 4.0, 0.0,
        5.0, 6.0, 7.0, 1.0);

    const Ant::RHI::MeshTransformConstants constants = mesh.ToMeshTransformConstants(camera);

    CHECK(constants.m_LocalToWorld[12] == Catch::Approx(10.0f));
    CHECK(constants.m_LocalToWorld[13] == Catch::Approx(20.0f));
    CHECK(constants.m_LocalToWorld[14] == Catch::Approx(30.0f));
    CHECK(constants.m_NormalToWorld[0] == Catch::Approx(0.5f));
    CHECK(constants.m_NormalToWorld[5] == Catch::Approx(1.0f));
    CHECK(constants.m_NormalToWorld[10] == Catch::Approx(2.0f));
    CHECK(constants.m_ViewProjection[0] == Catch::Approx(2.0f));
    CHECK(constants.m_ViewProjection[5] == Catch::Approx(3.0f));
}

TEST_CASE("RenderMesh validates indexed uint32 triangle buffer metadata", "[RenderCore]")
{
    TestBuffer wrongVertices(
        Ant::RHI::BufferDesc{
            .m_SizeInBytes = 36,
            .m_Usage = Ant::RHI::BufferUsage::Index,
            .m_DebugName = "WrongVertices",
        });
    TestBuffer indices(
        Ant::RHI::BufferDesc{
            .m_SizeInBytes = 12,
            .m_Usage = Ant::RHI::BufferUsage::Index,
            .m_DebugName = "Indices",
        });

    Ant::Render::RenderMesh mesh{
        .m_VertexBuffer = &wrongVertices,
        .m_IndexBuffer = &indices,
        .m_VertexStrideInBytes = 12,
        .m_VertexCount = 3,
        .m_IndexCount = 3,
    };
    CHECK_FALSE(mesh.IsValid());

    TestBuffer vertices(
        Ant::RHI::BufferDesc{
            .m_SizeInBytes = 36,
            .m_Usage = Ant::RHI::BufferUsage::Vertex,
            .m_DebugName = "Vertices",
        });
    mesh.m_VertexBuffer = &vertices;
    mesh.m_IndexCount = 4;

    CHECK_FALSE(mesh.IsValid());
}

TEST_CASE("RenderCamera is a Scene-free render packet", "[RenderCore]")
{
    Ant::Render::RenderCamera camera;
    camera.m_WorldTransform.SetLocation(Ant::Math::Vector3(1.0, 2.0, 3.0));
    camera.m_ViewMatrix = Ant::Math::Matrix4x4::Translation(Ant::Math::Vector3(4.0, 5.0, 6.0));
    camera.m_ProjectionMatrix = Ant::Math::Matrix4x4::Scale(Ant::Math::Vector3(2.0, 3.0, 4.0));
    camera.m_PreviousViewProjectionMatrix = Ant::Math::Matrix4x4::Translation(Ant::Math::Vector3(-1.0, -2.0, -3.0));
    camera.m_ViewportWidth = 1920.0f;
    camera.m_ViewportHeight = 1080.0f;
    camera.m_TemporalJitterX = 0.25f;
    camera.m_TemporalJitterY = -0.5f;

    CHECK(camera.m_WorldTransform.GetLocation().IsNearlyEqual(Ant::Math::Vector3(1.0, 2.0, 3.0)));
    CHECK(camera.m_ViewProjectionMatrix.IsNearlyEqual(Ant::Math::Matrix4x4::Identity()));
    CHECK(camera.m_ViewMatrix.IsNearlyEqual(Ant::Math::Matrix4x4::Translation(Ant::Math::Vector3(4.0, 5.0, 6.0))));
    CHECK(camera.m_ProjectionMatrix.IsNearlyEqual(Ant::Math::Matrix4x4::Scale(Ant::Math::Vector3(2.0, 3.0, 4.0))));
    CHECK(camera.m_PreviousViewProjectionMatrix.At(3, 0) == Catch::Approx(-1.0));
    CHECK(camera.m_ViewportWidth == Catch::Approx(1920.0f));
    CHECK(camera.m_ViewportHeight == Catch::Approx(1080.0f));
    CHECK(camera.m_TemporalJitterX == Catch::Approx(0.25f));
    CHECK(camera.m_TemporalJitterY == Catch::Approx(-0.5f));
}

TEST_CASE("ViewUniformData captures camera matrices and viewport state", "[RenderCore]")
{
    Ant::Render::RenderCamera camera;
    camera.m_WorldTransform.SetLocation(Ant::Math::Vector3(11.0, 12.0, 13.0));
    camera.m_ViewProjectionMatrix = Ant::Math::Matrix4x4::Scale(Ant::Math::Vector3(2.0, 3.0, 4.0));
    camera.m_PreviousViewProjectionMatrix =
        Ant::Math::Matrix4x4::Translation(Ant::Math::Vector3(5.0, 6.0, 7.0));
    camera.m_ViewportWidth = 1280.0f;
    camera.m_ViewportHeight = 720.0f;
    camera.m_TemporalJitterX = 0.125f;
    camera.m_TemporalJitterY = -0.25f;

    const Ant::Render::ViewUniformData uniform = Ant::Render::ViewUniformData::FromCamera(camera);
    const Ant::RHI::MeshViewUniformData rhi = uniform.ToRHI();

    CHECK(uniform.m_ViewProjectionMatrix.IsNearlyEqual(camera.m_ViewProjectionMatrix));
    CHECK(uniform.m_PreviousViewProjectionMatrix.IsNearlyEqual(camera.m_PreviousViewProjectionMatrix));
    CHECK(uniform.m_CameraWorldPosition.IsNearlyEqual(Ant::Math::Vector3(11.0, 12.0, 13.0)));
    CHECK(uniform.m_ViewportWidth == Catch::Approx(1280.0f));
    CHECK(uniform.m_ViewportHeight == Catch::Approx(720.0f));
    CHECK(uniform.m_TemporalJitterX == Catch::Approx(0.125f));
    CHECK(uniform.m_TemporalJitterY == Catch::Approx(-0.25f));
    CHECK(rhi.m_ViewProjection[0] == Catch::Approx(2.0f));
    CHECK(rhi.m_PreviousViewProjection[12] == Catch::Approx(5.0f));
    CHECK(rhi.m_CameraWorldPosition[0] == Catch::Approx(11.0f));
    CHECK(rhi.m_ViewportSize[0] == Catch::Approx(1280.0f));
    CHECK(rhi.m_TemporalJitter[1] == Catch::Approx(-0.25f));
}

TEST_CASE("PrimitiveUniformData preserves current and previous primitive transforms", "[RenderCore]")
{
    Ant::Render::PrimitiveUniformData primitive;
    primitive.m_LocalToWorld = Ant::Math::Matrix4x4::Translation(Ant::Math::Vector3(1.0, 2.0, 3.0));
    primitive.m_PreviousLocalToWorld = Ant::Math::Matrix4x4::Translation(Ant::Math::Vector3(-1.0, -2.0, -3.0));
    primitive.m_MaterialBaseColor = Ant::Math::LinearColor(0.2f, 0.4f, 0.6f, 0.8f);
    primitive.m_PrimitiveIndex = 7;
    primitive.m_PrimitiveGeneration = 3;
    primitive.m_Flags = 0x10u;
    primitive.m_BoundsRadius = 4.5f;

    const Ant::RHI::MeshPrimitiveUniformData rhi = primitive.ToRHI();

    CHECK(rhi.m_LocalToWorld[12] == Catch::Approx(1.0f));
    CHECK(rhi.m_LocalToWorld[13] == Catch::Approx(2.0f));
    CHECK(rhi.m_LocalToWorld[14] == Catch::Approx(3.0f));
    CHECK(rhi.m_PreviousLocalToWorld[12] == Catch::Approx(-1.0f));
    CHECK(rhi.m_MaterialBaseColor[0] == Catch::Approx(0.2f));
    CHECK(rhi.m_MaterialBaseColor[1] == Catch::Approx(0.4f));
    CHECK(rhi.m_MaterialBaseColor[2] == Catch::Approx(0.6f));
    CHECK(rhi.m_MaterialBaseColor[3] == Catch::Approx(0.8f));
    CHECK(rhi.m_PrimitiveIndex == 7u);
    CHECK(rhi.m_PrimitiveGeneration == 3u);
    CHECK(rhi.m_Flags == 0x10u);
    CHECK(rhi.m_BoundsRadius == Catch::Approx(4.5f));
}

TEST_CASE("ForwardLightUniformData converts directional light payloads to RHI fields", "[RenderCore][Lighting]")
{
    Ant::Render::ForwardLightUniformData light;
    light.m_Direction = Ant::Math::Vector3(0.0, 0.0, -2.0);
    light.m_Color = Ant::Math::LinearColor(0.25f, 0.5f, 1.0f, 1.0f);
    light.m_Intensity = 3.0f;
    light.m_bEnabled = true;

    const Ant::RHI::MeshForwardLightUniformData rhi = light.ToRHI();

    CHECK(rhi.m_DirectionAndEnabled[0] == Catch::Approx(0.0f));
    CHECK(rhi.m_DirectionAndEnabled[1] == Catch::Approx(0.0f));
    CHECK(rhi.m_DirectionAndEnabled[2] == Catch::Approx(-1.0f));
    CHECK(rhi.m_DirectionAndEnabled[3] == Catch::Approx(1.0f));
    CHECK(rhi.m_ColorAndIntensity[0] == Catch::Approx(0.25f));
    CHECK(rhi.m_ColorAndIntensity[1] == Catch::Approx(0.5f));
    CHECK(rhi.m_ColorAndIntensity[2] == Catch::Approx(1.0f));
    CHECK(rhi.m_ColorAndIntensity[3] == Catch::Approx(3.0f));

    const Ant::RHI::MeshForwardLightUniformData disabled =
        Ant::Render::ForwardLightUniformData::Disabled().ToRHI();
    CHECK(disabled.m_DirectionAndEnabled[3] == Catch::Approx(0.0f));
    CHECK(disabled.m_ColorAndIntensity[3] == Catch::Approx(0.0f));
}

TEST_CASE("MeshBatch validates base pass mesh payloads", "[RenderCore]")
{
    TestBuffer vertices(
        Ant::RHI::BufferDesc{
            .m_SizeInBytes = 36,
            .m_Usage = Ant::RHI::BufferUsage::Vertex,
            .m_DebugName = "BatchVertices",
        });
    TestBuffer indices(
        Ant::RHI::BufferDesc{
            .m_SizeInBytes = 12,
            .m_Usage = Ant::RHI::BufferUsage::Index,
            .m_DebugName = "BatchIndices",
        });
    const Ant::Render::RenderMesh mesh{
        .m_VertexBuffer = &vertices,
        .m_IndexBuffer = &indices,
        .m_VertexStrideInBytes = 12,
        .m_VertexCount = 3,
        .m_IndexCount = 3,
    };
    const Ant::Render::PrimitiveUniformData primitive;

    Ant::Render::MeshBatch batch{
        .m_Mesh = &mesh,
        .m_PrimitiveUniformData = &primitive,
        .m_PassFlags = Ant::Render::MeshPassFlags::BasePass,
        .m_DebugLabel = "Triangle",
    };

    CHECK(batch.IsValid());
    batch.m_PrimitiveUniformData = nullptr;
    CHECK_FALSE(batch.IsValid());
}
