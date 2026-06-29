#include "FrameRenderContext.h"
#include "RenderCamera.h"
#include "RenderFrame.h"
#include "RenderMesh.h"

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
        void BeginSwapChainRenderPass(Ant::RHI::IRHISwapChain&, const Ant::RHI::ClearColor&) override {}
        void EndSwapChainRenderPass(Ant::RHI::IRHISwapChain&) override {}
        void SetMeshTransformConstants(const Ant::RHI::MeshTransformConstants&) override {}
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
    mesh.m_LocalToWorld = Ant::Math::Matrix4x4::Translation(Ant::Math::Vector3(10.0, 20.0, 30.0));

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

    CHECK(camera.m_WorldTransform.GetLocation().IsNearlyEqual(Ant::Math::Vector3(1.0, 2.0, 3.0)));
    CHECK(camera.m_ViewProjectionMatrix.IsNearlyEqual(Ant::Math::Matrix4x4::Identity()));
}
