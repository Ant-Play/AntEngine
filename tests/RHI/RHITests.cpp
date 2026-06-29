#include "RHI.h"

#include <catch_amalgamated.hpp>

#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

namespace
{
    class TestBuffer final : public Ant::RHI::IRHIBuffer
    {
    public:
        explicit TestBuffer(Ant::RHI::BufferDesc desc, std::vector<std::uint8_t> bytes = {})
            : m_Desc(std::move(desc))
            , m_Bytes(std::move(bytes))
        {
        }

        const Ant::RHI::BufferDesc& GetDesc() const noexcept override { return m_Desc; }

        Ant::RHI::BufferDesc m_Desc;
        std::vector<std::uint8_t> m_Bytes;
    };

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
        void Begin() override { m_bBegan = true; }
        void BeginSwapChainRenderPass(Ant::RHI::IRHISwapChain&, const Ant::RHI::ClearColor&) override
        {
            m_bRenderPassActive = true;
        }
        void EndSwapChainRenderPass(Ant::RHI::IRHISwapChain&) override
        {
            m_bRenderPassActive = false;
        }
        void DrawMesh(const Ant::RHI::DrawMeshDesc& desc) override
        {
            m_LastDraw = desc;
            ++m_DrawCount;
        }
        void SetMeshTransformConstants(const Ant::RHI::MeshTransformConstants& constants) override
        {
            m_LastMeshTransformConstants = constants;
            m_bHasMeshTransformConstants = true;
        }
        void End() override { m_bEnded = true; }

        bool m_bBegan = false;
        bool m_bRenderPassActive = false;
        bool m_bEnded = false;
        bool m_bHasMeshTransformConstants = false;
        std::uint32_t m_DrawCount = 0;
        Ant::RHI::DrawMeshDesc m_LastDraw;
        Ant::RHI::MeshTransformConstants m_LastMeshTransformConstants;
    };

    class TestDevice final : public Ant::RHI::IRHIDevice
    {
    public:
        std::string GetAdapterName() const override { return "TestDevice"; }
        std::unique_ptr<Ant::RHI::IRHISwapChain> CreateSwapChain(const Ant::RHI::SwapChainDesc&) override
        {
            return std::make_unique<TestSwapChain>();
        }
        std::unique_ptr<Ant::RHI::IRHICommandList> CreateCommandList() override
        {
            return std::make_unique<TestCommandList>();
        }
        std::unique_ptr<Ant::RHI::IRHIBuffer> CreateBuffer(
            const Ant::RHI::BufferDesc& desc,
            const Ant::RHI::BufferInitialData* initialData) override
        {
            std::vector<std::uint8_t> bytes;
            if (initialData != nullptr && initialData->m_Data != nullptr && initialData->m_SizeInBytes > 0)
            {
                if (initialData->m_SizeInBytes != desc.m_SizeInBytes)
                {
                    throw std::runtime_error("initial data size mismatch");
                }

                const auto* first = static_cast<const std::uint8_t*>(initialData->m_Data);
                bytes.assign(first, first + initialData->m_SizeInBytes);
            }

            return std::make_unique<TestBuffer>(desc, std::move(bytes));
        }
        Ant::RHI::IRHICommandQueue& GetGraphicsQueue() override
        {
            throw std::runtime_error("TestDevice does not expose a command queue");
        }
    };
}

TEST_CASE("RHI buffer creation rejects mismatched initial data sizes", "[RHI]")
{
    TestDevice device;
    const std::uint32_t indices[] = {0u, 1u, 2u};
    const Ant::RHI::BufferDesc desc{
        .m_SizeInBytes = sizeof(indices) - 1,
        .m_Usage = Ant::RHI::BufferUsage::Index,
        .m_DebugName = "BadIndices",
    };
    const Ant::RHI::BufferInitialData initialData{
        .m_Data = indices,
        .m_SizeInBytes = sizeof(indices),
    };

    CHECK_THROWS_AS(device.CreateBuffer(desc, &initialData), std::runtime_error);
}

TEST_CASE("RHI format metadata describes back buffer formats", "[RHI]")
{
    CHECK(Ant::RHI::GetFormatInfo(Ant::RHI::Format::B8G8R8A8Unorm).m_BytesPerPixel == 4);
    CHECK(Ant::RHI::GetFormatInfo(Ant::RHI::Format::R8G8B8A8Unorm).m_BytesPerPixel == 4);
    CHECK(Ant::RHI::GetFormatInfo(Ant::RHI::Format::D24UnormS8Uint).m_bIsDepthStencil);
}

TEST_CASE("RHI viewport desc carries dimensions and depth range", "[RHI]")
{
    const Ant::RHI::ViewportDesc viewport(1280.0f, 720.0f);

    CHECK(viewport.m_Width == Catch::Approx(1280.0f));
    CHECK(viewport.m_Height == Catch::Approx(720.0f));
    CHECK(viewport.m_MinDepth == Catch::Approx(0.0f));
    CHECK(viewport.m_MaxDepth == Catch::Approx(1.0f));
}

TEST_CASE("RHI clear color stores normalized rgba values", "[RHI]")
{
    const Ant::RHI::ClearColor color(0.1f, 0.2f, 0.3f, 1.0f);

    CHECK(color.m_R == Catch::Approx(0.1f));
    CHECK(color.m_G == Catch::Approx(0.2f));
    CHECK(color.m_B == Catch::Approx(0.3f));
    CHECK(color.m_A == Catch::Approx(1.0f));
}

TEST_CASE("RHI command list exposes swap-chain render pass boundaries", "[RHI]")
{
    TestSwapChain swapChain;
    TestCommandList commandList;

    commandList.Begin();
    commandList.BeginSwapChainRenderPass(swapChain, Ant::RHI::ClearColor(0.0f, 0.0f, 0.0f, 1.0f));
    CHECK(commandList.m_bBegan);
    CHECK(commandList.m_bRenderPassActive);

    commandList.EndSwapChainRenderPass(swapChain);
    commandList.End();

    CHECK_FALSE(commandList.m_bRenderPassActive);
    CHECK(commandList.m_bEnded);
}

TEST_CASE("RHI buffers describe CPU-to-GPU mesh data", "[RHI]")
{
    TestDevice device;
    const std::uint32_t indices[] = {0u, 1u, 2u};
    const Ant::RHI::BufferDesc desc{
        .m_SizeInBytes = sizeof(indices),
        .m_Usage = Ant::RHI::BufferUsage::Index,
        .m_DebugName = "TriangleIndices",
    };
    const Ant::RHI::BufferInitialData initialData{
        .m_Data = indices,
        .m_SizeInBytes = sizeof(indices),
    };

    std::unique_ptr<Ant::RHI::IRHIBuffer> buffer = device.CreateBuffer(desc, &initialData);

    REQUIRE(buffer != nullptr);
    CHECK(buffer->GetDesc().m_SizeInBytes == sizeof(indices));
    CHECK(buffer->GetDesc().m_Usage == Ant::RHI::BufferUsage::Index);
    CHECK(buffer->GetDesc().m_DebugName == "TriangleIndices");

    const auto* testBuffer = dynamic_cast<const TestBuffer*>(buffer.get());
    REQUIRE(testBuffer != nullptr);
    CHECK(testBuffer->m_Bytes.size() == sizeof(indices));
}

TEST_CASE("RHI command list records generic mesh draw descriptions", "[RHI]")
{
    TestBuffer vertices(
        Ant::RHI::BufferDesc{
            .m_SizeInBytes = 36,
            .m_Usage = Ant::RHI::BufferUsage::Vertex,
            .m_DebugName = "TriangleVertices",
        });
    TestBuffer indices(
        Ant::RHI::BufferDesc{
            .m_SizeInBytes = 12,
            .m_Usage = Ant::RHI::BufferUsage::Index,
            .m_DebugName = "TriangleIndices",
        });
    TestCommandList commandList;
    const Ant::RHI::DrawMeshDesc desc{
        .m_VertexBuffer = &vertices,
        .m_IndexBuffer = &indices,
        .m_VertexStrideInBytes = 12,
        .m_VertexCount = 3,
        .m_IndexFormat = Ant::RHI::IndexFormat::Uint32,
        .m_IndexCount = 3,
    };

    commandList.DrawMesh(desc);

    CHECK(commandList.m_DrawCount == 1);
    CHECK(commandList.m_LastDraw.m_VertexBuffer == &vertices);
    CHECK(commandList.m_LastDraw.m_IndexBuffer == &indices);
    CHECK(commandList.m_LastDraw.m_VertexStrideInBytes == 12);
    CHECK(commandList.m_LastDraw.m_IndexFormat == Ant::RHI::IndexFormat::Uint32);
    CHECK(commandList.m_LastDraw.m_IndexCount == 3);
}

TEST_CASE("RHI command list records mesh transform constants", "[RHI]")
{
    TestCommandList commandList;
    Ant::RHI::MeshTransformConstants constants;
    constants.m_LocalToWorld[12] = 10.0f;
    constants.m_ViewProjection[0] = 2.0f;

    commandList.SetMeshTransformConstants(constants);

    REQUIRE(commandList.m_bHasMeshTransformConstants);
    CHECK(commandList.m_LastMeshTransformConstants.m_LocalToWorld[12] == Catch::Approx(10.0f));
    CHECK(commandList.m_LastMeshTransformConstants.m_ViewProjection[0] == Catch::Approx(2.0f));
}
