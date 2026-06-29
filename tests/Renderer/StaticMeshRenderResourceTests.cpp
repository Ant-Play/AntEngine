#include "RHIDevice.h"
#include "CameraComponent.h"
#include "SceneRenderer.h"
#include "StaticMeshAsset.h"
#include "StaticMeshComponent.h"
#include "StaticMeshRenderResource.h"
#include "World.h"

#include <catch_amalgamated.hpp>

#include <cstdint>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

static_assert(!std::is_copy_constructible_v<Ant::Render::StaticMeshRenderResource>);
static_assert(!std::is_copy_assignable_v<Ant::Render::StaticMeshRenderResource>);
static_assert(!std::is_move_constructible_v<Ant::Render::StaticMeshRenderResource>);
static_assert(!std::is_move_assignable_v<Ant::Render::StaticMeshRenderResource>);

namespace
{
    class TestBuffer final : public Ant::RHI::IRHIBuffer
    {
    public:
        TestBuffer(Ant::RHI::BufferDesc desc, const Ant::RHI::BufferInitialData* initialData)
            : m_Desc(std::move(desc))
        {
            if (initialData != nullptr && initialData->m_Data != nullptr && initialData->m_SizeInBytes > 0)
            {
                const auto* begin = static_cast<const std::uint8_t*>(initialData->m_Data);
                m_Bytes.assign(begin, begin + initialData->m_SizeInBytes);
            }
        }

        const Ant::RHI::BufferDesc& GetDesc() const noexcept override { return m_Desc; }
        const std::vector<std::uint8_t>& GetBytes() const noexcept { return m_Bytes; }

    private:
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
        enum class CommandEvent
        {
            SetMeshTransformConstants,
            DrawMesh,
        };

        void Begin() override {}
        void BeginSwapChainRenderPass(Ant::RHI::IRHISwapChain&, const Ant::RHI::ClearColor&) override {}
        void EndSwapChainRenderPass(Ant::RHI::IRHISwapChain&) override {}
        void SetMeshTransformConstants(const Ant::RHI::MeshTransformConstants& constants) override
        {
            m_Events.push_back(CommandEvent::SetMeshTransformConstants);
            m_MeshTransformConstants.push_back(constants);
        }
        void DrawMesh(const Ant::RHI::DrawMeshDesc& desc) override
        {
            m_Events.push_back(CommandEvent::DrawMesh);
            ++m_DrawMeshCount;
            m_LastDraw = desc;
        }
        void End() override {}

        int m_DrawMeshCount = 0;
        Ant::RHI::DrawMeshDesc m_LastDraw;
        std::vector<Ant::RHI::MeshTransformConstants> m_MeshTransformConstants;
        std::vector<CommandEvent> m_Events;
    };

    class TestCommandQueue final : public Ant::RHI::IRHICommandQueue
    {
    public:
        void Execute(Ant::RHI::IRHICommandList&) override {}
        void WaitForIdle() override {}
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
            ++m_CreateBufferCount;
            if (m_ThrowOnCreateBufferCall == m_CreateBufferCount)
            {
                throw std::runtime_error("Injected CreateBuffer failure");
            }

            return std::make_unique<TestBuffer>(desc, initialData);
        }

        Ant::RHI::IRHICommandQueue& GetGraphicsQueue() override
        {
            return m_Queue;
        }

        int m_CreateBufferCount = 0;
        int m_ThrowOnCreateBufferCall = 0;

    private:
        TestCommandQueue m_Queue;
    };

    struct PackedPosition
    {
        float m_X = 0.0f;
        float m_Y = 0.0f;
        float m_Z = 0.0f;
    };

    PackedPosition ReadPosition(const TestBuffer& buffer, std::size_t index)
    {
        PackedPosition position;
        std::memcpy(
            &position,
            buffer.GetBytes().data() + (index * sizeof(PackedPosition)),
            sizeof(PackedPosition));
        return position;
    }
}

TEST_CASE("StaticMeshRenderResource uploads StaticMeshAsset data into render mesh buffers", "[Renderer]")
{
    Ant::Asset::StaticMeshAsset asset(
        std::vector<Ant::Asset::StaticMeshVertex>{
            Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(0.0, 0.0, 0.0) },
            Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(2.0, 0.0, 0.0) },
            Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(0.0, 3.0, 0.0) },
        },
        std::vector<std::uint32_t>{ 0u, 1u, 2u });

    TestDevice device;
    Ant::Render::StaticMeshRenderResource resource;

    REQUIRE(resource.Init(device, asset, "Triangle"));
    REQUIRE(resource.IsValid());
    CHECK(device.m_CreateBufferCount == 2);

    const Ant::Render::RenderMesh& mesh = resource.GetRenderMesh();
    REQUIRE(mesh.IsValid());
    CHECK(mesh.m_VertexStrideInBytes == sizeof(PackedPosition));
    CHECK(mesh.m_VertexCount == 3);
    CHECK(mesh.m_IndexFormat == Ant::RHI::IndexFormat::Uint32);
    CHECK(mesh.m_IndexCount == 3);

    const auto* vertexBuffer = dynamic_cast<const TestBuffer*>(mesh.m_VertexBuffer);
    const auto* indexBuffer = dynamic_cast<const TestBuffer*>(mesh.m_IndexBuffer);
    REQUIRE(vertexBuffer != nullptr);
    REQUIRE(indexBuffer != nullptr);

    CHECK(vertexBuffer->GetDesc().m_Usage == Ant::RHI::BufferUsage::Vertex);
    CHECK(vertexBuffer->GetDesc().m_SizeInBytes == sizeof(PackedPosition) * 3);
    CHECK(vertexBuffer->GetDesc().m_DebugName == "Triangle.Vertices");
    CHECK(indexBuffer->GetDesc().m_Usage == Ant::RHI::BufferUsage::Index);
    CHECK(indexBuffer->GetDesc().m_SizeInBytes == sizeof(std::uint32_t) * 3);
    CHECK(indexBuffer->GetDesc().m_DebugName == "Triangle.Indices");

    const PackedPosition second = ReadPosition(*vertexBuffer, 1);
    CHECK(second.m_X == Catch::Approx(2.0f));
    CHECK(second.m_Y == Catch::Approx(0.0f));
    CHECK(second.m_Z == Catch::Approx(0.0f));

    std::uint32_t uploadedIndices[3] = {};
    std::memcpy(uploadedIndices, indexBuffer->GetBytes().data(), sizeof(uploadedIndices));
    CHECK(uploadedIndices[0] == 0u);
    CHECK(uploadedIndices[1] == 1u);
    CHECK(uploadedIndices[2] == 2u);
}

TEST_CASE("StaticMeshRenderResource rejects invalid assets before creating RHI buffers", "[Renderer]")
{
    TestDevice device;
    Ant::Render::StaticMeshRenderResource resource;

    CHECK_FALSE(resource.Init(device, Ant::Asset::StaticMeshAsset(), "Invalid"));
    CHECK_FALSE(resource.IsValid());
    CHECK(device.m_CreateBufferCount == 0);
}

TEST_CASE("StaticMeshRenderResource preserves the previous mesh when reinitialization throws", "[Renderer]")
{
    Ant::Asset::StaticMeshAsset asset(
        std::vector<Ant::Asset::StaticMeshVertex>{
            Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(0.0, 0.0, 0.0) },
            Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(1.0, 0.0, 0.0) },
            Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(0.0, 1.0, 0.0) },
        },
        std::vector<std::uint32_t>{ 0u, 1u, 2u });

    TestDevice device;
    Ant::Render::StaticMeshRenderResource resource;
    REQUIRE(resource.Init(device, asset, "Initial"));
    const Ant::RHI::IRHIBuffer* initialVertexBuffer = resource.GetRenderMesh().m_VertexBuffer;
    const Ant::RHI::IRHIBuffer* initialIndexBuffer = resource.GetRenderMesh().m_IndexBuffer;

    device.m_ThrowOnCreateBufferCall = device.m_CreateBufferCount + 2;

    CHECK_THROWS_AS(resource.Init(device, asset, "Replacement"), std::runtime_error);
    REQUIRE(resource.IsValid());
    CHECK(resource.GetRenderMesh().m_VertexBuffer == initialVertexBuffer);
    CHECK(resource.GetRenderMesh().m_IndexBuffer == initialIndexBuffer);
}

TEST_CASE("SceneRenderer extracts camera and static mesh components into drawable render resources", "[Renderer]")
{
    auto mesh = std::make_shared<Ant::Asset::StaticMeshAsset>(
        std::vector<Ant::Asset::StaticMeshVertex>{
            Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(0.0, 0.0, 0.0) },
            Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(1.0, 0.0, 0.0) },
            Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(0.0, 1.0, 0.0) },
        },
        std::vector<std::uint32_t>{ 0u, 1u, 2u });

    Ant::Scene::World world;
    const Ant::Scene::ActorHandle cameraHandle = world.SpawnActor("Camera");
    const Ant::Scene::ActorHandle meshHandle = world.SpawnActor("Mesh");
    Ant::Scene::Actor* cameraActor = world.ResolveActor(cameraHandle);
    Ant::Scene::Actor* meshActor = world.ResolveActor(meshHandle);
    REQUIRE(cameraActor != nullptr);
    REQUIRE(meshActor != nullptr);

    Ant::Scene::CameraComponent& camera = cameraActor->AddComponent<Ant::Scene::CameraComponent>();
    camera.SetPerspective(70.0, 16.0 / 9.0, 0.1, 1000.0);
    Ant::Scene::StaticMeshComponent& staticMesh = meshActor->AddComponent<Ant::Scene::StaticMeshComponent>();
    staticMesh.SetRelativeLocation(Ant::Math::Vector3(4.0, 5.0, 6.0));
    staticMesh.SetStaticMesh(mesh);

    TestDevice device;
    Ant::Render::SceneRenderer sceneRenderer;

    REQUIRE(sceneRenderer.Build(device, world));
    CHECK(sceneRenderer.HasCamera());
    CHECK(sceneRenderer.GetStaticMeshDrawCount() == 1);
    REQUIRE(sceneRenderer.GetCamera() != nullptr);
    CHECK(sceneRenderer.GetCamera()->m_ViewProjectionMatrix.IsNearlyEqual(camera.BuildViewProjectionMatrix()));

    TestCommandList commandList;
    sceneRenderer.Draw(commandList);

    REQUIRE(commandList.m_Events.size() == 2);
    CHECK(commandList.m_Events[0] == TestCommandList::CommandEvent::SetMeshTransformConstants);
    CHECK(commandList.m_Events[1] == TestCommandList::CommandEvent::DrawMesh);
    CHECK(commandList.m_DrawMeshCount == 1);
    CHECK(commandList.m_LastDraw.m_VertexCount == 3);
    CHECK(commandList.m_LastDraw.m_IndexCount == 3);
    REQUIRE(commandList.m_MeshTransformConstants.size() == 1);
    CHECK(commandList.m_MeshTransformConstants[0].m_LocalToWorld[12] == Catch::Approx(4.0f));
    CHECK(commandList.m_MeshTransformConstants[0].m_LocalToWorld[13] == Catch::Approx(5.0f));
    CHECK(commandList.m_MeshTransformConstants[0].m_LocalToWorld[14] == Catch::Approx(6.0f));
    CHECK(commandList.m_MeshTransformConstants[0].m_ViewProjection[0] ==
        Catch::Approx(static_cast<float>(sceneRenderer.GetCamera()->m_ViewProjectionMatrix.At(0, 0))));
}
