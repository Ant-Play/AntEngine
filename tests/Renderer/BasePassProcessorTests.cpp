#include "BasePassProcessor.h"
#include "ForwardLightUniformData.h"
#include "MeshBatch.h"
#include "PrimitiveUniformData.h"
#include "RenderMesh.h"
#include "RHIDevice.h"
#include "ViewUniformData.h"

#include "Math/Color.h"

#include <catch_amalgamated.hpp>

#include <utility>
#include <vector>

namespace
{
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
            SetMeshUniformData,
            SetMaterialBinding,
            DrawMesh,
        };

        void Begin() override {}
        void Transition(const Ant::RHI::ResourceTransitionDesc&) override {}
        void BeginSwapChainRenderPass(
            Ant::RHI::IRHISwapChain&,
            const Ant::RHI::SwapChainRenderPassDesc&) override {}
        void EndSwapChainRenderPass(Ant::RHI::IRHISwapChain&) override {}
        void BeginTextureRenderPass(const Ant::RHI::TextureRenderPassDesc&) override {}
        void EndTextureRenderPass() override {}
        void SetMeshTransformConstants(const Ant::RHI::MeshTransformConstants& constants) override
        {
            m_Events.push_back(CommandEvent::SetMeshTransformConstants);
            m_LastMeshTransformConstants = constants;
        }
        void SetMeshUniformData(const Ant::RHI::MeshUniformData& uniformData) override
        {
            m_Events.push_back(CommandEvent::SetMeshUniformData);
            m_LastMeshUniformData = uniformData;
        }
        void SetMaterialBinding(const Ant::RHI::MaterialBinding& binding) override
        {
            m_Events.push_back(CommandEvent::SetMaterialBinding);
            m_LastMaterialBinding = binding;
        }
        void DrawMesh(const Ant::RHI::DrawMeshDesc& desc) override
        {
            m_Events.push_back(CommandEvent::DrawMesh);
            m_LastDraw = desc;
        }
        void End() override {}

        Ant::RHI::DrawMeshDesc m_LastDraw;
        Ant::RHI::MeshTransformConstants m_LastMeshTransformConstants;
        Ant::RHI::MeshUniformData m_LastMeshUniformData;
        Ant::RHI::MaterialBinding m_LastMaterialBinding;
        std::vector<CommandEvent> m_Events;
    };
}

TEST_CASE("BasePassProcessor submits mesh uniform data before drawing a batch", "[Renderer]")
{
    TestBuffer vertices(
        Ant::RHI::BufferDesc{
            .m_SizeInBytes = 36,
            .m_Usage = Ant::RHI::BufferUsage::Vertex,
            .m_DebugName = "BasePassVertices",
        });
    TestBuffer indices(
        Ant::RHI::BufferDesc{
            .m_SizeInBytes = 12,
            .m_Usage = Ant::RHI::BufferUsage::Index,
            .m_DebugName = "BasePassIndices",
        });
    const Ant::Render::RenderMesh mesh{
        .m_VertexBuffer = &vertices,
        .m_IndexBuffer = &indices,
        .m_VertexStrideInBytes = 12,
        .m_VertexCount = 3,
        .m_IndexCount = 3,
    };
    Ant::Render::ViewUniformData view;
    view.m_ViewProjectionMatrix = Ant::Math::Matrix4x4::Scale(Ant::Math::Vector3(2.0, 3.0, 4.0));
    Ant::Render::PrimitiveUniformData primitive;
    primitive.m_LocalToWorld = Ant::Math::Matrix4x4::Translation(Ant::Math::Vector3(5.0, 6.0, 7.0));
    primitive.m_PreviousLocalToWorld = Ant::Math::Matrix4x4::Translation(Ant::Math::Vector3(1.0, 2.0, 3.0));
    primitive.m_MaterialBaseColor = Ant::Math::LinearColor(0.3f, 0.6f, 0.9f, 1.0f);
    primitive.m_PrimitiveIndex = 8u;
    primitive.m_PrimitiveGeneration = 2u;
    const Ant::Render::MeshMaterialData material{
        .m_BaseColor = Ant::Math::LinearColor(0.8f, 0.4f, 0.2f, 1.0f),
    };
    Ant::Render::ForwardLightUniformData light;
    light.m_Direction = Ant::Math::Vector3(0.0, 0.0, -1.0);
    light.m_Color = Ant::Math::LinearColor(0.5f, 0.75f, 1.0f, 1.0f);
    light.m_Intensity = 2.0f;
    light.m_bEnabled = true;
    const Ant::Render::MeshBatch batch{
        .m_Mesh = &mesh,
        .m_PrimitiveUniformData = &primitive,
        .m_Material = &material,
        .m_PassFlags = Ant::Render::MeshPassFlags::BasePass,
    };

    TestCommandList commandList;
    const Ant::Render::BasePassProcessor processor;

    REQUIRE(processor.Submit(commandList, view, light, batch));

    REQUIRE(commandList.m_Events.size() == 3);
    CHECK(commandList.m_Events[0] == TestCommandList::CommandEvent::SetMeshUniformData);
    CHECK(commandList.m_Events[1] == TestCommandList::CommandEvent::SetMaterialBinding);
    CHECK(commandList.m_Events[2] == TestCommandList::CommandEvent::DrawMesh);
    CHECK(commandList.m_LastMaterialBinding.m_Flags == Ant::RHI::MaterialBindingFlags::None);
    CHECK(commandList.m_LastDraw.m_VertexBuffer == &vertices);
    CHECK(commandList.m_LastDraw.m_IndexBuffer == &indices);
    CHECK(commandList.m_LastMeshUniformData.m_View.m_ViewProjection[0] == Catch::Approx(2.0f));
    CHECK(commandList.m_LastMeshUniformData.m_Primitive.m_LocalToWorld[12] == Catch::Approx(5.0f));
    CHECK(commandList.m_LastMeshUniformData.m_Primitive.m_PreviousLocalToWorld[12] == Catch::Approx(1.0f));
    CHECK(commandList.m_LastMeshUniformData.m_Primitive.m_MaterialBaseColor[0] == Catch::Approx(0.8f));
    CHECK(commandList.m_LastMeshUniformData.m_Primitive.m_MaterialBaseColor[1] == Catch::Approx(0.4f));
    CHECK(commandList.m_LastMeshUniformData.m_Primitive.m_MaterialBaseColor[2] == Catch::Approx(0.2f));
    CHECK(commandList.m_LastMeshUniformData.m_Primitive.m_MaterialBaseColor[3] == Catch::Approx(1.0f));
    CHECK(commandList.m_LastMeshUniformData.m_Primitive.m_PrimitiveIndex == 8u);
    CHECK(commandList.m_LastMeshUniformData.m_Primitive.m_PrimitiveGeneration == 2u);
    CHECK(commandList.m_LastMeshUniformData.m_ForwardLight.m_DirectionAndEnabled[2] == Catch::Approx(-1.0f));
    CHECK(commandList.m_LastMeshUniformData.m_ForwardLight.m_DirectionAndEnabled[3] == Catch::Approx(1.0f));
    CHECK(commandList.m_LastMeshUniformData.m_ForwardLight.m_ColorAndIntensity[0] == Catch::Approx(0.5f));
    CHECK(commandList.m_LastMeshUniformData.m_ForwardLight.m_ColorAndIntensity[3] == Catch::Approx(2.0f));
}

TEST_CASE("BasePassProcessor skips invalid batches", "[Renderer]")
{
    TestCommandList commandList;
    const Ant::Render::BasePassProcessor processor;

    CHECK_FALSE(processor.Submit(
        commandList,
        Ant::Render::ViewUniformData(),
        Ant::Render::ForwardLightUniformData::Disabled(),
        Ant::Render::MeshBatch{}));
    CHECK(commandList.m_Events.empty());
}
