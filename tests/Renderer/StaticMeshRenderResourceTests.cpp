#include "RHIDevice.h"
#include "AssetImporter.h"
#include "AssetManager.h"
#include "AssetRegistry.h"
#include "CameraComponent.h"
#include "DirectionalLightComponent.h"
#include "MaterialAsset.h"
#include "SceneRenderer.h"
#include "StaticMeshAsset.h"
#include "StaticMeshComponent.h"
#include "StaticMeshRenderResource.h"
#include "TextureAsset.h"
#include "World.h"

#include "Logging/Log.h"

#include <catch_amalgamated.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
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

    class TestTexture final : public Ant::RHI::IRHITexture
    {
    public:
        class TestShaderResourceView final : public Ant::RHI::IRHIShaderResourceView
        {
        public:
            TestShaderResourceView(const Ant::RHI::IRHITexture& texture, std::string debugName)
                : m_Texture(texture)
                , m_DebugName(std::move(debugName))
            {
            }

            const Ant::RHI::IRHITexture& GetTexture() const noexcept override { return m_Texture; }
            std::string_view GetDebugName() const noexcept override { return m_DebugName; }

        private:
            const Ant::RHI::IRHITexture& m_Texture;
            std::string m_DebugName;
        };

        TestTexture(
            Ant::RHI::TextureDesc desc,
            const Ant::RHI::TextureInitialData* initialData)
            : m_Desc(std::move(desc))
        {
            if (Ant::RHI::HasTextureUsage(m_Desc.m_Usage, Ant::RHI::TextureUsage::ShaderResource))
            {
                m_DefaultShaderResourceView =
                    std::make_unique<TestShaderResourceView>(*this, m_Desc.m_DebugName + ".SRV");
            }
            if (initialData != nullptr && initialData->m_Data != nullptr)
            {
                const auto* begin = static_cast<const std::uint8_t*>(initialData->m_Data);
                m_Bytes.assign(begin, begin + initialData->m_SizeInBytes);
            }
        }

        const Ant::RHI::TextureDesc& GetDesc() const noexcept override { return m_Desc; }
        const Ant::RHI::IRHIShaderResourceView* GetDefaultShaderResourceView() const noexcept override
        {
            return m_DefaultShaderResourceView.get();
        }

        Ant::RHI::TextureDesc m_Desc;
        std::unique_ptr<TestShaderResourceView> m_DefaultShaderResourceView;
        std::vector<std::uint8_t> m_Bytes;
    };

    class TestSampler final : public Ant::RHI::IRHISampler
    {
    public:
        explicit TestSampler(Ant::RHI::SamplerDesc desc)
            : m_Desc(std::move(desc))
        {
        }

        const Ant::RHI::SamplerDesc& GetDesc() const noexcept override { return m_Desc; }

        Ant::RHI::SamplerDesc m_Desc;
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
            m_MeshTransformConstants.push_back(constants);
        }
        void SetMeshUniformData(const Ant::RHI::MeshUniformData& uniformData) override
        {
            m_Events.push_back(CommandEvent::SetMeshUniformData);
            m_MeshUniformData.push_back(uniformData);
        }
        void SetMaterialBinding(const Ant::RHI::MaterialBinding& binding) override
        {
            m_Events.push_back(CommandEvent::SetMaterialBinding);
            m_MaterialBindings.push_back(binding);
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
        std::vector<Ant::RHI::MeshUniformData> m_MeshUniformData;
        std::vector<Ant::RHI::MaterialBinding> m_MaterialBindings;
        std::vector<CommandEvent> m_Events;
    };

    class TestCommandQueue final : public Ant::RHI::IRHICommandQueue
    {
    public:
        std::uint64_t Execute(Ant::RHI::IRHICommandList&) override { return ++m_LastSubmittedFenceValue; }
        std::uint64_t GetCompletedFenceValue() const override { return m_LastSubmittedFenceValue; }
        void WaitForIdle() override {}

        std::uint64_t m_LastSubmittedFenceValue = 0;
    };

    class TestDevice final : public Ant::RHI::IRHIDevice
    {
    public:
        std::string GetAdapterName() const override { return "TestDevice"; }

        Ant::UniquePtr<Ant::RHI::IRHISwapChain> CreateSwapChain(const Ant::RHI::SwapChainDesc&) override
        {
            return Ant::MakeUnique<TestSwapChain>();
        }

        Ant::UniquePtr<Ant::RHI::IRHICommandList> CreateCommandList() override
        {
            return Ant::MakeUnique<TestCommandList>();
        }

        Ant::UniquePtr<Ant::RHI::IRHIBuffer> CreateBuffer(
            const Ant::RHI::BufferDesc& desc,
            const Ant::RHI::BufferInitialData* initialData) override
        {
            ++m_CreateBufferCount;
            if (m_ThrowOnCreateBufferCall == m_CreateBufferCount)
            {
                throw std::runtime_error("Injected CreateBuffer failure");
            }

            return Ant::MakeUnique<TestBuffer>(desc, initialData);
        }

        Ant::UniquePtr<Ant::RHI::IRHITexture> CreateTexture(
            const Ant::RHI::TextureDesc& desc,
            const Ant::RHI::TextureInitialData* initialData = nullptr) override
        {
            ++m_CreateTextureCount;
            return Ant::MakeUnique<TestTexture>(desc, initialData);
        }

        Ant::UniquePtr<Ant::RHI::IRHISampler> CreateSampler(
            const Ant::RHI::SamplerDesc& desc) override
        {
            ++m_CreateSamplerCount;
            return Ant::MakeUnique<TestSampler>(desc);
        }

        Ant::RHI::IRHICommandQueue& GetGraphicsQueue() override
        {
            return m_Queue;
        }

        int m_CreateBufferCount = 0;
        int m_CreateTextureCount = 0;
        int m_CreateSamplerCount = 0;
        int m_ThrowOnCreateBufferCall = 0;

    private:
        TestCommandQueue m_Queue;
    };

    struct PackedStaticMeshVertex
    {
        float m_Position[3] = {};
        float m_UV[2] = {};
        float m_Normal[3] = {};
        float m_Tangent[4] = {};
    };

    PackedStaticMeshVertex ReadPackedVertex(const TestBuffer& buffer, std::size_t index)
    {
        PackedStaticMeshVertex vertex;
        std::memcpy(
            &vertex,
            buffer.GetBytes().data() + (index * sizeof(PackedStaticMeshVertex)),
            sizeof(PackedStaticMeshVertex));
        return vertex;
    }

    class RendererAssetLibrary final
    {
    public:
        RendererAssetLibrary()
            : m_Root(
                std::filesystem::temp_directory_path() /
                ("AntRendererAssetLibrary-" + std::to_string(++s_Sequence)))
            , m_Manager(m_Registry, m_Importer)
        {
            std::filesystem::create_directories(m_Root);
            m_Importer.Register(
                Ant::Asset::AssetType::StaticMesh,
                ".antmesh",
                [this](const Ant::Asset::AssetImportRequest& request)
                {
                    const auto found = m_StaticMeshes.find(Key(request.m_Data.m_SourceFile));
                    if (found == m_StaticMeshes.end())
                    {
                        return Ant::Asset::AssetImportResult{
                            .m_ErrorMessage = "missing test static mesh payload",
                        };
                    }

                    Ant::Asset::LoadedAsset loaded;
                    loaded.m_Data = request.m_Data;
                    loaded.m_Type = Ant::Asset::AssetType::StaticMesh;
                    loaded.m_StaticMesh = found->second;
                    return Ant::Asset::AssetImportResult{
                        .m_bSuccess = true,
                        .m_LoadedAsset = std::move(loaded),
                    };
                });
            m_Importer.Register(
                Ant::Asset::AssetType::Material,
                ".antmat",
                [this](const Ant::Asset::AssetImportRequest& request)
                {
                    const auto found = m_Materials.find(Key(request.m_Data.m_SourceFile));
                    if (found == m_Materials.end())
                    {
                        return Ant::Asset::AssetImportResult{
                            .m_ErrorMessage = "missing test material payload",
                        };
                    }

                    Ant::Asset::LoadedAsset loaded;
                    loaded.m_Data = request.m_Data;
                    loaded.m_Type = Ant::Asset::AssetType::Material;
                    loaded.m_Material = found->second;
                    return Ant::Asset::AssetImportResult{
                        .m_bSuccess = true,
                        .m_LoadedAsset = std::move(loaded),
                    };
                });
            m_Importer.Register(
                Ant::Asset::AssetType::Texture,
                ".anttex",
                [this](const Ant::Asset::AssetImportRequest& request)
                {
                    const auto found = m_Textures.find(Key(request.m_Data.m_SourceFile));
                    if (found == m_Textures.end())
                    {
                        return Ant::Asset::AssetImportResult{
                            .m_ErrorMessage = "missing test texture payload",
                        };
                    }

                    Ant::Asset::LoadedAsset loaded;
                    loaded.m_Data = request.m_Data;
                    loaded.m_Type = Ant::Asset::AssetType::Texture;
                    loaded.m_Texture = found->second;
                    return Ant::Asset::AssetImportResult{
                        .m_bSuccess = true,
                        .m_LoadedAsset = std::move(loaded),
                    };
                });
        }

        ~RendererAssetLibrary()
        {
            std::error_code error;
            std::filesystem::remove_all(m_Root, error);
        }

        RendererAssetLibrary(const RendererAssetLibrary&) = delete;
        RendererAssetLibrary& operator=(const RendererAssetLibrary&) = delete;

        void RegisterStaticMesh(
            std::string relativePath,
            Ant::SharedPtr<Ant::Asset::StaticMeshAsset> mesh)
        {
            const std::filesystem::path sourceFile = WriteAssetFile(relativePath);
            m_StaticMeshes[Key(sourceFile)] = std::move(mesh);
            m_bDirty = true;
        }

        void RegisterMaterial(
            std::string relativePath,
            Ant::SharedPtr<Ant::Asset::MaterialAsset> material)
        {
            const std::filesystem::path sourceFile = WriteAssetFile(relativePath);
            m_Materials[Key(sourceFile)] = std::move(material);
            m_bDirty = true;
        }

        void RegisterTexture(
            std::string relativePath,
            Ant::SharedPtr<Ant::Asset::TextureAsset> texture)
        {
            const std::filesystem::path sourceFile = WriteAssetFile(relativePath);
            m_Textures[Key(sourceFile)] = std::move(texture);
            m_bDirty = true;
        }

        Ant::Asset::AssetHandle Load(std::string relativePath)
        {
            EnsureScanned();
            std::replace(relativePath.begin(), relativePath.end(), '\\', '/');
            Ant::Result<Ant::Asset::AssetPath, std::string> path =
                Ant::Asset::AssetPath::Parse("asset://Game/" + relativePath);
            REQUIRE(path.HasValue());
            Ant::Asset::AssetLoadResult load = m_Manager.Load(path.GetValue());
            REQUIRE(load.IsValid());
            return load.m_Handle;
        }

        Ant::Asset::AssetManager& GetManager() noexcept
        {
            EnsureScanned();
            return m_Manager;
        }

    private:
        std::filesystem::path WriteAssetFile(const std::string& relativePath)
        {
            const std::filesystem::path sourceFile = m_Root / std::filesystem::path(relativePath);
            std::filesystem::create_directories(sourceFile.parent_path());
            std::ofstream output(sourceFile, std::ios::binary);
            output << "test asset";
            return sourceFile;
        }

        void EnsureScanned()
        {
            if (!m_bDirty)
            {
                return;
            }

            m_Registry.ScanContentRoots(
                "RendererTests",
                std::vector<Ant::Asset::AssetContentRoot>{
                    Ant::Asset::AssetContentRoot{
                        .m_Name = "Game",
                        .m_Path = m_Root,
                    },
                });
            m_Manager.Reset(m_Registry, m_Importer);
            m_bDirty = false;
        }

        static std::string Key(const std::filesystem::path& path)
        {
            return std::filesystem::absolute(path).lexically_normal().string();
        }

        inline static std::uint64_t s_Sequence = 0;

        std::filesystem::path m_Root;
        Ant::Asset::AssetRegistry m_Registry;
        Ant::Asset::AssetImporter m_Importer;
        Ant::Asset::AssetManager m_Manager;
        std::map<std::string, Ant::SharedPtr<Ant::Asset::StaticMeshAsset>> m_StaticMeshes;
        std::map<std::string, Ant::SharedPtr<Ant::Asset::MaterialAsset>> m_Materials;
        std::map<std::string, Ant::SharedPtr<Ant::Asset::TextureAsset>> m_Textures;
        bool m_bDirty = false;
    };
}

TEST_CASE("StaticMeshRenderResource uploads StaticMeshAsset data into render mesh buffers", "[Renderer]")
{
    Ant::Asset::StaticMeshAsset asset(
        std::vector<Ant::Asset::StaticMeshVertex>{
            Ant::Asset::StaticMeshVertex{
                .m_Position = Ant::Math::Vector3(0.0, 0.0, 0.0),
                .m_UV = Ant::Math::Vector2(0.0, 0.0),
                .m_Normal = Ant::Math::Vector3(0.0, 0.0, 1.0),
            },
            Ant::Asset::StaticMeshVertex{
                .m_Position = Ant::Math::Vector3(2.0, 0.0, 0.0),
                .m_UV = Ant::Math::Vector2(1.0, 0.0),
                .m_Normal = Ant::Math::Vector3(0.0, 1.0, 0.0),
            },
            Ant::Asset::StaticMeshVertex{
                .m_Position = Ant::Math::Vector3(0.0, 3.0, 0.0),
                .m_UV = Ant::Math::Vector2(0.0, 1.0),
                .m_Normal = Ant::Math::Vector3(1.0, 0.0, 0.0),
            },
        },
        std::vector<std::uint32_t>{ 0u, 1u, 2u });

    TestDevice device;
    Ant::Render::StaticMeshRenderResource resource;

    REQUIRE(resource.Init(device, asset, "Triangle"));
    REQUIRE(resource.IsValid());
    CHECK(resource.IsInitialized());
    CHECK(resource.GetState() == Ant::Render::RenderResourceState::Initialized);
    CHECK(resource.GetDebugName() == "Triangle");
    CHECK(device.m_CreateBufferCount == 2);

    const Ant::Render::RenderMesh& mesh = resource.GetRenderMesh();
    REQUIRE(mesh.IsValid());
    CHECK(mesh.m_VertexStrideInBytes == sizeof(PackedStaticMeshVertex));
    CHECK(mesh.m_VertexCount == 3);
    CHECK(mesh.m_IndexFormat == Ant::RHI::IndexFormat::Uint32);
    CHECK(mesh.m_IndexCount == 3);

    const Ant::Math::Bounds& bounds = resource.GetLocalBounds();
    CHECK(bounds.Origin().X() == Catch::Approx(1.0));
    CHECK(bounds.Origin().Y() == Catch::Approx(1.5));
    CHECK(bounds.Origin().Z() == Catch::Approx(0.0));
    CHECK(bounds.BoxExtent().X() == Catch::Approx(1.0));
    CHECK(bounds.BoxExtent().Y() == Catch::Approx(1.5));
    CHECK(bounds.BoxExtent().Z() == Catch::Approx(0.0));
    CHECK(bounds.SphereRadius() == Catch::Approx(std::sqrt(3.25)));

    const auto* vertexBuffer = dynamic_cast<const TestBuffer*>(mesh.m_VertexBuffer);
    const auto* indexBuffer = dynamic_cast<const TestBuffer*>(mesh.m_IndexBuffer);
    REQUIRE(vertexBuffer != nullptr);
    REQUIRE(indexBuffer != nullptr);

    CHECK(vertexBuffer->GetDesc().m_Usage == Ant::RHI::BufferUsage::Vertex);
    CHECK(vertexBuffer->GetDesc().m_SizeInBytes == sizeof(PackedStaticMeshVertex) * 3);
    CHECK(vertexBuffer->GetDesc().m_DebugName == "Triangle.Vertices");
    CHECK(indexBuffer->GetDesc().m_Usage == Ant::RHI::BufferUsage::Index);
    CHECK(indexBuffer->GetDesc().m_SizeInBytes == sizeof(std::uint32_t) * 3);
    CHECK(indexBuffer->GetDesc().m_DebugName == "Triangle.Indices");

    const PackedStaticMeshVertex second = ReadPackedVertex(*vertexBuffer, 1);
    CHECK(second.m_Position[0] == Catch::Approx(2.0f));
    CHECK(second.m_Position[1] == Catch::Approx(0.0f));
    CHECK(second.m_Position[2] == Catch::Approx(0.0f));
    CHECK(second.m_UV[0] == Catch::Approx(1.0f));
    CHECK(second.m_UV[1] == Catch::Approx(0.0f));
    CHECK(second.m_Normal[0] == Catch::Approx(0.0f));
    CHECK(second.m_Normal[1] == Catch::Approx(1.0f));
    CHECK(second.m_Normal[2] == Catch::Approx(0.0f));

    std::uint32_t uploadedIndices[3] = {};
    std::memcpy(uploadedIndices, indexBuffer->GetBytes().data(), sizeof(uploadedIndices));
    CHECK(uploadedIndices[0] == 0u);
    CHECK(uploadedIndices[1] == 1u);
    CHECK(uploadedIndices[2] == 2u);

    resource.ReleaseResource();
    CHECK_FALSE(resource.IsValid());
    CHECK_FALSE(resource.IsInitialized());
    CHECK(resource.GetState() == Ant::Render::RenderResourceState::Released);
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
    CHECK(resource.IsInitialized());
    CHECK(resource.GetRenderMesh().m_VertexBuffer == initialVertexBuffer);
    CHECK(resource.GetRenderMesh().m_IndexBuffer == initialIndexBuffer);
}

TEST_CASE("SceneRenderer extracts camera and static mesh components into drawable render resources", "[Renderer]")
{
    auto mesh = Ant::MakeShared<Ant::Asset::StaticMeshAsset>(
        std::vector<Ant::Asset::StaticMeshVertex>{
            Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(0.0, 0.0, 0.0) },
            Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(1.0, 0.0, 0.0) },
            Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(0.0, 1.0, 0.0) },
        },
        std::vector<std::uint32_t>{ 0u, 1u, 2u });
    RendererAssetLibrary assets;
    assets.RegisterStaticMesh("Meshes/Triangle.antmesh", mesh);
    const Ant::Asset::AssetHandle meshAssetHandle = assets.Load("Meshes/Triangle.antmesh");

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
    Ant::Math::Transform meshTransform = Ant::Math::Transform::Identity();
    meshTransform.SetPosition(Ant::Math::Vector3(0.0, 0.0, 6.0));
    meshTransform.SetScale(Ant::Math::Vector3(2.0, 1.0, 0.5));
    staticMesh.SetRelativeTransform(meshTransform);
    staticMesh.SetLoadedStaticMeshHandle(meshAssetHandle);
    staticMesh.SetMaterialBaseColor(Ant::Math::LinearColor(0.1f, 0.3f, 0.7f, 1.0f));

    TestDevice device;
    Ant::Render::SceneRenderer sceneRenderer;
    sceneRenderer.SetAssetManager(&assets.GetManager());

    REQUIRE(sceneRenderer.Build(device, world));
    CHECK(sceneRenderer.HasCamera());
    CHECK(sceneRenderer.GetStaticMeshDrawCount() == 1);
    REQUIRE(sceneRenderer.GetCamera() != nullptr);
    CHECK(sceneRenderer.GetCamera()->m_ViewProjectionMatrix.IsNearlyEqual(camera.BuildViewProjectionMatrix()));

    TestCommandList commandList;
    sceneRenderer.Draw(commandList);

    REQUIRE(commandList.m_Events.size() == 3);
    CHECK(commandList.m_Events[0] == TestCommandList::CommandEvent::SetMeshUniformData);
    CHECK(commandList.m_Events[1] == TestCommandList::CommandEvent::SetMaterialBinding);
    CHECK(commandList.m_Events[2] == TestCommandList::CommandEvent::DrawMesh);
    CHECK(commandList.m_DrawMeshCount == 1);
    CHECK(commandList.m_LastDraw.m_VertexCount == 3);
    CHECK(commandList.m_LastDraw.m_IndexCount == 3);
    REQUIRE(commandList.m_MeshUniformData.size() == 1);
    CHECK(commandList.m_MeshUniformData[0].m_Primitive.m_LocalToWorld[12] == Catch::Approx(0.0f));
    CHECK(commandList.m_MeshUniformData[0].m_Primitive.m_LocalToWorld[13] == Catch::Approx(0.0f));
    CHECK(commandList.m_MeshUniformData[0].m_Primitive.m_LocalToWorld[14] == Catch::Approx(6.0f));
    CHECK(commandList.m_MeshUniformData[0].m_Primitive.m_NormalToWorld[0] == Catch::Approx(0.5f));
    CHECK(commandList.m_MeshUniformData[0].m_Primitive.m_NormalToWorld[5] == Catch::Approx(1.0f));
    CHECK(commandList.m_MeshUniformData[0].m_Primitive.m_NormalToWorld[10] == Catch::Approx(2.0f));
    CHECK(commandList.m_MeshUniformData[0].m_Primitive.m_PreviousLocalToWorld[12] == Catch::Approx(0.0f));
    CHECK(commandList.m_MeshUniformData[0].m_Primitive.m_BoundsOrigin[0] == Catch::Approx(1.0f));
    CHECK(commandList.m_MeshUniformData[0].m_Primitive.m_BoundsOrigin[1] == Catch::Approx(0.5f));
    CHECK(commandList.m_MeshUniformData[0].m_Primitive.m_BoundsOrigin[2] == Catch::Approx(6.0f));
    CHECK(commandList.m_MeshUniformData[0].m_Primitive.m_BoundsExtent[0] == Catch::Approx(1.0f));
    CHECK(commandList.m_MeshUniformData[0].m_Primitive.m_BoundsExtent[1] == Catch::Approx(0.5f));
    CHECK(commandList.m_MeshUniformData[0].m_Primitive.m_BoundsExtent[2] == Catch::Approx(0.0f));
    CHECK(commandList.m_MeshUniformData[0].m_Primitive.m_BoundsRadius == Catch::Approx(std::sqrt(1.25f)));
    CHECK(commandList.m_MeshUniformData[0].m_Primitive.m_MaterialBaseColor[0] == Catch::Approx(0.1f));
    CHECK(commandList.m_MeshUniformData[0].m_Primitive.m_MaterialBaseColor[1] == Catch::Approx(0.3f));
    CHECK(commandList.m_MeshUniformData[0].m_Primitive.m_MaterialBaseColor[2] == Catch::Approx(0.7f));
    CHECK(commandList.m_MeshUniformData[0].m_Primitive.m_MaterialBaseColor[3] == Catch::Approx(1.0f));
    CHECK(commandList.m_MeshUniformData[0].m_View.m_ViewProjection[0] ==
        Catch::Approx(static_cast<float>(sceneRenderer.GetCamera()->m_ViewProjectionMatrix.At(0, 0))));
    CHECK(sceneRenderer.GetLastRenderStats().m_PrimitiveCount == 1u);
    CHECK(sceneRenderer.GetLastRenderStats().m_VisiblePrimitiveCount == 1u);
    CHECK(sceneRenderer.GetLastRenderStats().m_DrawCount == 1u);
    CHECK(sceneRenderer.GetLastRenderStats().m_UniformUploadBytes == sizeof(Ant::RHI::MeshUniformData));
}

TEST_CASE("SceneRenderer can derive camera aspect from the active viewport size", "[Renderer][Viewport]")
{
    Ant::Scene::World world;
    Ant::Scene::Actor* cameraActor = world.ResolveActor(world.SpawnActor("Camera"));
    REQUIRE(cameraActor != nullptr);

    Ant::Scene::CameraComponent& camera = cameraActor->AddComponent<Ant::Scene::CameraComponent>();
    camera.SetPerspective(70.0, 16.0 / 9.0, 0.1, 1000.0);

    TestDevice device;
    Ant::Render::SceneRenderer sceneRenderer;
    sceneRenderer.SetViewportSize(800, 600);

    REQUIRE(sceneRenderer.Build(device, world));
    REQUIRE(sceneRenderer.GetCamera() != nullptr);

    const Ant::Math::Matrix4x4 expectedProjection = Ant::Math::Matrix4x4::PerspectiveFovLH(
        camera.GetFieldOfViewYDegrees(),
        800.0 / 600.0,
        camera.GetNearClipPlane(),
        camera.GetFarClipPlane());
    const Ant::Math::Matrix4x4 expectedViewProjection =
        camera.BuildViewMatrix() * expectedProjection;

    CHECK(sceneRenderer.GetCamera()->m_ProjectionMatrix.IsNearlyEqual(expectedProjection));
    CHECK(sceneRenderer.GetCamera()->m_ViewProjectionMatrix.IsNearlyEqual(expectedViewProjection));
    CHECK(sceneRenderer.GetCamera()->m_ViewportWidth == Catch::Approx(800.0f));
    CHECK(sceneRenderer.GetCamera()->m_ViewportHeight == Catch::Approx(600.0f));
}

TEST_CASE("SceneRenderer gathers visible mesh batches and reports render stats", "[Renderer]")
{
    auto mesh = Ant::MakeShared<Ant::Asset::StaticMeshAsset>(
        std::vector<Ant::Asset::StaticMeshVertex>{
            Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(0.0, 0.0, 0.0) },
            Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(1.0, 0.0, 0.0) },
            Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(0.0, 1.0, 0.0) },
        },
        std::vector<std::uint32_t>{ 0u, 1u, 2u });
    RendererAssetLibrary assets;
    assets.RegisterStaticMesh("Meshes/Triangle.antmesh", mesh);
    const Ant::Asset::AssetHandle meshAssetHandle = assets.Load("Meshes/Triangle.antmesh");

    Ant::Scene::World world;
    Ant::Scene::Actor* cameraActor = world.ResolveActor(world.SpawnActor("Camera"));
    Ant::Scene::Actor* visibleActor = world.ResolveActor(world.SpawnActor("VisibleMesh"));
    Ant::Scene::Actor* hiddenActor = world.ResolveActor(world.SpawnActor("HiddenMesh"));
    REQUIRE(cameraActor != nullptr);
    REQUIRE(visibleActor != nullptr);
    REQUIRE(hiddenActor != nullptr);

    Ant::Scene::CameraComponent& camera = cameraActor->AddComponent<Ant::Scene::CameraComponent>();
    camera.SetPerspective(70.0, 16.0 / 9.0, 0.1, 1000.0);

    Ant::Scene::StaticMeshComponent& visibleMesh = visibleActor->AddComponent<Ant::Scene::StaticMeshComponent>();
    visibleMesh.SetLoadedStaticMeshHandle(meshAssetHandle);
    visibleMesh.SetRelativeLocation(Ant::Math::Vector3(0.0, 0.0, 5.0));

    Ant::Scene::StaticMeshComponent& hiddenMesh = hiddenActor->AddComponent<Ant::Scene::StaticMeshComponent>();
    hiddenMesh.SetLoadedStaticMeshHandle(meshAssetHandle);
    hiddenMesh.SetRelativeLocation(Ant::Math::Vector3(0.0, 0.0, 2000.0));

    TestDevice device;
    Ant::Render::SceneRenderer sceneRenderer;
    sceneRenderer.SetAssetManager(&assets.GetManager());
    REQUIRE(sceneRenderer.Build(device, world));
    CHECK(sceneRenderer.GetStaticMeshDrawCount() == 2);

    TestCommandList commandList;
    sceneRenderer.Draw(commandList);

    CHECK(commandList.m_DrawMeshCount == 1);
    CHECK(sceneRenderer.GetLastRenderStats().m_PrimitiveCount == 2u);
    CHECK(sceneRenderer.GetLastRenderStats().m_VisiblePrimitiveCount == 1u);
    CHECK(sceneRenderer.GetLastRenderStats().m_DrawCount == 1u);
    CHECK(sceneRenderer.GetLastRenderStats().m_UniformUploadBytes == sizeof(Ant::RHI::MeshUniformData));
}

TEST_CASE("SceneRenderer SyncWorld updates transforms without rebuilding mesh buffers", "[Renderer]")
{
    auto mesh = Ant::MakeShared<Ant::Asset::StaticMeshAsset>(
        std::vector<Ant::Asset::StaticMeshVertex>{
            Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(0.0, 0.0, 0.0) },
            Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(1.0, 0.0, 0.0) },
            Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(0.0, 1.0, 0.0) },
        },
        std::vector<std::uint32_t>{ 0u, 1u, 2u });
    RendererAssetLibrary assets;
    assets.RegisterStaticMesh("Meshes/Triangle.antmesh", mesh);
    const Ant::Asset::AssetHandle meshAssetHandle = assets.Load("Meshes/Triangle.antmesh");

    Ant::Scene::World world;
    const Ant::Scene::ActorHandle cameraHandle = world.SpawnActor("Camera");
    const Ant::Scene::ActorHandle meshHandle = world.SpawnActor("Mesh");
    Ant::Scene::Actor* cameraActor = world.ResolveActor(cameraHandle);
    Ant::Scene::Actor* meshActor = world.ResolveActor(meshHandle);
    REQUIRE(cameraActor != nullptr);
    REQUIRE(meshActor != nullptr);

    Ant::Scene::CameraComponent& camera = cameraActor->AddComponent<Ant::Scene::CameraComponent>();
    Ant::Scene::StaticMeshComponent& staticMesh = meshActor->AddComponent<Ant::Scene::StaticMeshComponent>();
    staticMesh.SetLoadedStaticMeshHandle(meshAssetHandle);
    staticMesh.SetRelativeLocation(Ant::Math::Vector3(1.0, 2.0, 3.0));

    TestDevice device;
    Ant::Render::SceneRenderer sceneRenderer;
    sceneRenderer.SetAssetManager(&assets.GetManager());
    REQUIRE(sceneRenderer.Build(device, world));
    CHECK(device.m_CreateBufferCount == 2);

    staticMesh.SetRelativeLocation(Ant::Math::Vector3(8.0, 9.0, 10.0));
    staticMesh.SetMaterialBaseColor(Ant::Math::LinearColor(0.9f, 0.2f, 0.1f, 1.0f));
    camera.SetRelativeLocation(Ant::Math::Vector3(0.0, 1.0, -4.0));

    REQUIRE(sceneRenderer.SyncWorld(device, world));
    CHECK(device.m_CreateBufferCount == 2);
    REQUIRE(sceneRenderer.GetCamera() != nullptr);
    CHECK(sceneRenderer.GetCamera()->m_ViewProjectionMatrix.IsNearlyEqual(camera.BuildViewProjectionMatrix()));

    TestCommandList commandList;
    sceneRenderer.Draw(commandList);

    REQUIRE(commandList.m_MeshUniformData.size() == 1);
    const auto cameraOrigin = camera.GetWorldLocation();
    CHECK(commandList.m_MeshUniformData[0].m_Primitive.m_LocalToWorld[12] + cameraOrigin.X() == Catch::Approx(8.0));
    CHECK(commandList.m_MeshUniformData[0].m_Primitive.m_LocalToWorld[13] + cameraOrigin.Y() == Catch::Approx(9.0));
    CHECK(commandList.m_MeshUniformData[0].m_Primitive.m_LocalToWorld[14] + cameraOrigin.Z() == Catch::Approx(10.0));
    CHECK(commandList.m_MeshUniformData[0].m_Primitive.m_PreviousLocalToWorld[12] == Catch::Approx(1.0f));
    CHECK(commandList.m_MeshUniformData[0].m_Primitive.m_MaterialBaseColor[0] == Catch::Approx(0.9f));
    CHECK(commandList.m_MeshUniformData[0].m_Primitive.m_MaterialBaseColor[1] == Catch::Approx(0.2f));
    CHECK(commandList.m_MeshUniformData[0].m_Primitive.m_MaterialBaseColor[2] == Catch::Approx(0.1f));
    CHECK(commandList.m_MeshUniformData[0].m_Primitive.m_MaterialBaseColor[3] == Catch::Approx(1.0f));

    REQUIRE(sceneRenderer.SyncWorld(device, world));
    TestCommandList stationaryFrame;
    sceneRenderer.Draw(stationaryFrame);
    REQUIRE(stationaryFrame.m_MeshUniformData.size() == 1);
    const auto& stationary = stationaryFrame.m_MeshUniformData[0].m_Primitive;
    CHECK(std::equal(std::begin(stationary.m_LocalToWorld), std::end(stationary.m_LocalToWorld),
        std::begin(stationary.m_PreviousLocalToWorld)));
    CHECK(device.m_CreateBufferCount == 2);
}

TEST_CASE("SceneRenderer warns once for each singular transform revision", "[Renderer][NormalTransform][Log]")
{
    auto mesh = Ant::MakeShared<Ant::Asset::StaticMeshAsset>(
        std::vector<Ant::Asset::StaticMeshVertex>{
            Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(0.0, 0.0, 0.0) },
            Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(1.0, 0.0, 0.0) },
            Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(0.0, 1.0, 0.0) },
        },
        std::vector<std::uint32_t>{ 0u, 1u, 2u });
    RendererAssetLibrary assets;
    assets.RegisterStaticMesh("Meshes/Singular.antmesh", mesh);
    const Ant::Asset::AssetHandle meshAssetHandle = assets.Load("Meshes/Singular.antmesh");

    Ant::Scene::World world;
    Ant::Scene::Actor* meshActor = world.ResolveActor(world.SpawnActor("SingularMesh"));
    REQUIRE(meshActor != nullptr);
    Ant::Scene::StaticMeshComponent& staticMesh =
        meshActor->AddComponent<Ant::Scene::StaticMeshComponent>();
    staticMesh.SetLoadedStaticMeshHandle(meshAssetHandle);
    Ant::Math::Transform transform = Ant::Math::Transform::Identity();
    transform.SetPosition(Ant::Math::Vector3(0.0, 0.0, 6.0));
    transform.SetScale(Ant::Math::Vector3(0.0, 1.0, 0.5));
    staticMesh.SetRelativeTransform(transform);

    struct LoggerReset final
    {
        ~LoggerReset() { Ant::Core::Logger::Get().ResetToDefaultSinks(); }
    } loggerReset;
    Ant::SharedPtr<Ant::Core::RingBufferLogSink> logSink =
        Ant::Core::MakeRingBufferLogSink(16);
    Ant::Core::Logger::Get().ClearSinks();
    Ant::Core::Logger::Get().AddSink(logSink);

    TestDevice device;
    Ant::Render::SceneRenderer sceneRenderer;
    sceneRenderer.SetAssetManager(&assets.GetManager());
    REQUIRE(sceneRenderer.Build(device, world));
    REQUIRE(sceneRenderer.SyncWorld(device, world));
    staticMesh.SetRelativeLocation(Ant::Math::Vector3(0.0, 0.0, 7.0));
    REQUIRE(sceneRenderer.SyncWorld(device, world));

    const std::vector<Ant::Core::LogRecord> records = logSink->Snapshot();
    const std::size_t warningCount = static_cast<std::size_t>(std::count_if(
        records.begin(),
        records.end(),
        [](const Ant::Core::LogRecord& record)
        {
            return record.m_Message.starts_with("Singular normal transform fallback actor=SingularMesh revision=");
        }));
    CHECK(warningCount == 2u);
}

TEST_CASE("SceneRenderer SyncWorld updates material assets without rebuilding mesh buffers", "[Renderer][Material]")
{
    auto mesh = Ant::MakeShared<Ant::Asset::StaticMeshAsset>(
        std::vector<Ant::Asset::StaticMeshVertex>{
            Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(0.0, 0.0, 0.0) },
            Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(1.0, 0.0, 0.0) },
            Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(0.0, 1.0, 0.0) },
        },
        std::vector<std::uint32_t>{ 0u, 1u, 2u });
    auto firstMaterial = Ant::MakeShared<Ant::Asset::MaterialAsset>(
        Ant::Math::LinearColor(0.1f, 0.2f, 0.3f, 1.0f),
        Ant::Asset::AssetReference{},
        Ant::Asset::AssetHandle{},
        "FirstMaterial");
    auto secondMaterial = Ant::MakeShared<Ant::Asset::MaterialAsset>(
        Ant::Math::LinearColor(0.7f, 0.5f, 0.3f, 1.0f),
        Ant::Asset::AssetReference{},
        Ant::Asset::AssetHandle{},
        "SecondMaterial");
    RendererAssetLibrary assets;
    assets.RegisterStaticMesh("Meshes/Triangle.antmesh", mesh);
    assets.RegisterMaterial("Materials/First.antmat", firstMaterial);
    assets.RegisterMaterial("Materials/Second.antmat", secondMaterial);
    const Ant::Asset::AssetHandle meshAssetHandle = assets.Load("Meshes/Triangle.antmesh");
    const Ant::Asset::AssetHandle firstMaterialHandle = assets.Load("Materials/First.antmat");
    const Ant::Asset::AssetHandle secondMaterialHandle = assets.Load("Materials/Second.antmat");

    Ant::Scene::World world;
    Ant::Scene::Actor* meshActor = world.ResolveActor(world.SpawnActor("Mesh"));
    REQUIRE(meshActor != nullptr);
    Ant::Scene::StaticMeshComponent& staticMesh = meshActor->AddComponent<Ant::Scene::StaticMeshComponent>();
    staticMesh.SetLoadedStaticMeshHandle(meshAssetHandle);
    staticMesh.SetLoadedMaterialHandle(firstMaterialHandle);

    TestDevice device;
    Ant::Render::SceneRenderer sceneRenderer;
    sceneRenderer.SetAssetManager(&assets.GetManager());
    REQUIRE(sceneRenderer.Build(device, world));
    CHECK(device.m_CreateBufferCount == 2);

    staticMesh.SetLoadedMaterialHandle(secondMaterialHandle);

    REQUIRE(sceneRenderer.SyncWorld(device, world));
    CHECK(device.m_CreateBufferCount == 2);

    TestCommandList commandList;
    sceneRenderer.Draw(commandList);

    REQUIRE(commandList.m_MeshUniformData.size() == 1);
    CHECK(commandList.m_MeshUniformData[0].m_Primitive.m_MaterialBaseColor[0] == Catch::Approx(0.7f));
    CHECK(commandList.m_MeshUniformData[0].m_Primitive.m_MaterialBaseColor[1] == Catch::Approx(0.5f));
    CHECK(commandList.m_MeshUniformData[0].m_Primitive.m_MaterialBaseColor[2] == Catch::Approx(0.3f));
}

TEST_CASE("SceneRenderer binds textured material resources without rebuilding mesh buffers", "[Renderer][Material]")
{
    auto mesh = Ant::MakeShared<Ant::Asset::StaticMeshAsset>(
        std::vector<Ant::Asset::StaticMeshVertex>{
            Ant::Asset::StaticMeshVertex{
                .m_Position = Ant::Math::Vector3(0.0, 0.0, 0.0),
                .m_UV = Ant::Math::Vector2(0.0, 0.0),
            },
            Ant::Asset::StaticMeshVertex{
                .m_Position = Ant::Math::Vector3(1.0, 0.0, 0.0),
                .m_UV = Ant::Math::Vector2(1.0, 0.0),
            },
            Ant::Asset::StaticMeshVertex{
                .m_Position = Ant::Math::Vector3(0.0, 1.0, 0.0),
                .m_UV = Ant::Math::Vector2(0.0, 1.0),
            },
        },
        std::vector<std::uint32_t>{ 0u, 1u, 2u });
    auto texture = Ant::MakeShared<Ant::Asset::TextureAsset>(
        2,
        2,
        Ant::Asset::TexturePixelFormat::R8G8B8A8Unorm,
        8,
        std::vector<std::uint8_t>{
            255, 0, 0, 255,
            0, 255, 0, 255,
            0, 0, 255, 255,
            255, 255, 255, 255,
        },
        "Checker");
    auto material = Ant::MakeShared<Ant::Asset::MaterialAsset>(
        Ant::Math::LinearColor(1.0f, 1.0f, 1.0f, 1.0f),
        Ant::Asset::AssetReference("asset://Game/Textures/Checker.anttex"),
        Ant::Asset::AssetHandle{},
        "TexturedMaterial");
    RendererAssetLibrary assets;
    assets.RegisterStaticMesh("Meshes/Triangle.antmesh", mesh);
    assets.RegisterTexture("Textures/Checker.anttex", texture);
    assets.RegisterMaterial("Materials/Textured.antmat", material);
    const Ant::Asset::AssetHandle meshAssetHandle = assets.Load("Meshes/Triangle.antmesh");
    const Ant::Asset::AssetHandle materialHandle = assets.Load("Materials/Textured.antmat");

    Ant::Scene::World world;
    Ant::Scene::Actor* meshActor = world.ResolveActor(world.SpawnActor("TexturedMesh"));
    REQUIRE(meshActor != nullptr);
    Ant::Scene::StaticMeshComponent& staticMesh = meshActor->AddComponent<Ant::Scene::StaticMeshComponent>();
    staticMesh.SetLoadedStaticMeshHandle(meshAssetHandle);
    staticMesh.SetLoadedMaterialHandle(materialHandle);

    TestDevice device;
    Ant::Render::SceneRenderer sceneRenderer;
    sceneRenderer.SetAssetManager(&assets.GetManager());
    REQUIRE(sceneRenderer.Build(device, world));
    CHECK(device.m_CreateBufferCount == 2);
    CHECK(device.m_CreateTextureCount == 1);
    CHECK(device.m_CreateSamplerCount == 1);

    TestCommandList commandList;
    sceneRenderer.Draw(commandList);

    REQUIRE(commandList.m_MaterialBindings.size() == 1);
    CHECK(Ant::RHI::HasMaterialBindingFlag(
        commandList.m_MaterialBindings[0].m_Flags,
        Ant::RHI::MaterialBindingFlags::HasAlbedoTexture));
    REQUIRE(commandList.m_MaterialBindings[0].m_BaseColor.m_View != nullptr);
    CHECK(commandList.m_MaterialBindings[0].m_BaseColor.m_View->GetTexture().GetDesc().m_Width == 2u);
    CHECK(commandList.m_MaterialBindings[0].m_BaseColor.m_View->GetTexture().GetDesc().m_Format ==
        Ant::RHI::Format::R8G8B8A8Unorm);
    CHECK(commandList.m_MaterialBindings[0].m_BaseColor.m_Sampler != nullptr);

    auto loadedMaterial = assets.GetManager().ResolveMaterial(materialHandle);
    REQUIRE(loadedMaterial != nullptr);
    const auto textureHandle = loadedMaterial->GetLoadedAlbedoTextureHandle();
    loadedMaterial->SetLoadedAlbedoTextureHandle({});
    REQUIRE(sceneRenderer.SyncWorld(device, world));
    TestCommandList untextured;
    sceneRenderer.Draw(untextured);
    REQUIRE(untextured.m_MaterialBindings.size() == 1);
    CHECK_FALSE(Ant::RHI::HasMaterialBindingFlag(
        untextured.m_MaterialBindings[0].m_Flags,
        Ant::RHI::MaterialBindingFlags::HasAlbedoTexture));

    loadedMaterial->SetLoadedAlbedoTextureHandle(textureHandle);
    REQUIRE(sceneRenderer.SyncWorld(device, world));
    TestCommandList restored;
    sceneRenderer.Draw(restored);
    REQUIRE(restored.m_MaterialBindings.size() == 1);
    CHECK(restored.m_MaterialBindings[0].m_BaseColor.m_View != nullptr);
    CHECK(device.m_CreateTextureCount == 2);
    CHECK(device.m_CreateBufferCount == 2);
}

TEST_CASE("SceneRenderer syncs the first enabled directional light into mesh uniforms", "[Renderer][Lighting]")
{
    auto mesh = Ant::MakeShared<Ant::Asset::StaticMeshAsset>(
        std::vector<Ant::Asset::StaticMeshVertex>{
            Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(0.0, 0.0, 0.0) },
            Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(1.0, 0.0, 0.0) },
            Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(0.0, 1.0, 0.0) },
        },
        std::vector<std::uint32_t>{ 0u, 1u, 2u });
    RendererAssetLibrary assets;
    assets.RegisterStaticMesh("Meshes/Triangle.antmesh", mesh);
    const Ant::Asset::AssetHandle meshAssetHandle = assets.Load("Meshes/Triangle.antmesh");

    Ant::Scene::World world;
    Ant::Scene::Actor* disabledLightActor = world.ResolveActor(world.SpawnActor("DisabledLight"));
    Ant::Scene::Actor* enabledLightActor = world.ResolveActor(world.SpawnActor("EnabledLight"));
    Ant::Scene::Actor* meshActor = world.ResolveActor(world.SpawnActor("LitMesh"));
    REQUIRE(disabledLightActor != nullptr);
    REQUIRE(enabledLightActor != nullptr);
    REQUIRE(meshActor != nullptr);

    Ant::Scene::DirectionalLightComponent& disabledLight =
        disabledLightActor->AddComponent<Ant::Scene::DirectionalLightComponent>();
    disabledLight.SetLightEnabled(false);
    disabledLight.SetIntensity(9.0f);

    Ant::Scene::DirectionalLightComponent& enabledLight =
        enabledLightActor->AddComponent<Ant::Scene::DirectionalLightComponent>();
    enabledLight.SetLightColor(Ant::Math::LinearColor(0.25f, 0.5f, 1.0f, 1.0f));
    enabledLight.SetIntensity(2.0f);
    Ant::Math::Transform lightTransform = Ant::Math::Transform::Identity();
    lightTransform.SetRotation(Ant::Math::Quaternion::FromAxisAngleDegrees(
        Ant::Math::Vector3::UpVector(),
        90.0f));
    enabledLight.SetRelativeTransform(lightTransform);

    Ant::Scene::StaticMeshComponent& staticMesh =
        meshActor->AddComponent<Ant::Scene::StaticMeshComponent>();
    staticMesh.SetLoadedStaticMeshHandle(meshAssetHandle);

    TestDevice device;
    Ant::Render::SceneRenderer sceneRenderer;
    sceneRenderer.SetAssetManager(&assets.GetManager());
    REQUIRE(sceneRenderer.Build(device, world));

    TestCommandList commandList;
    sceneRenderer.Draw(commandList);

    REQUIRE(commandList.m_MeshUniformData.size() == 1);
    CHECK(commandList.m_MeshUniformData[0].m_ForwardLight.m_DirectionAndEnabled[0] ==
        Catch::Approx(0.0f).margin(1.0e-5f));
    CHECK(commandList.m_MeshUniformData[0].m_ForwardLight.m_DirectionAndEnabled[1] ==
        Catch::Approx(1.0f).margin(1.0e-5f));
    CHECK(commandList.m_MeshUniformData[0].m_ForwardLight.m_DirectionAndEnabled[3] == Catch::Approx(1.0f));
    CHECK(commandList.m_MeshUniformData[0].m_ForwardLight.m_ColorAndIntensity[0] == Catch::Approx(0.25f));
    CHECK(commandList.m_MeshUniformData[0].m_ForwardLight.m_ColorAndIntensity[1] == Catch::Approx(0.5f));
    CHECK(commandList.m_MeshUniformData[0].m_ForwardLight.m_ColorAndIntensity[2] == Catch::Approx(1.0f));
    CHECK(commandList.m_MeshUniformData[0].m_ForwardLight.m_ColorAndIntensity[3] == Catch::Approx(2.0f));
}

TEST_CASE("SceneRenderer SyncWorld rebuilds only primitives whose mesh asset changes", "[Renderer]")
{
    auto firstMesh = Ant::MakeShared<Ant::Asset::StaticMeshAsset>(
        std::vector<Ant::Asset::StaticMeshVertex>{
            Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(0.0, 0.0, 0.0) },
            Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(1.0, 0.0, 0.0) },
            Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(0.0, 1.0, 0.0) },
        },
        std::vector<std::uint32_t>{ 0u, 1u, 2u });
    auto replacementMesh = Ant::MakeShared<Ant::Asset::StaticMeshAsset>(
        std::vector<Ant::Asset::StaticMeshVertex>{
            Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(0.0, 0.0, 0.0) },
            Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(2.0, 0.0, 0.0) },
            Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(0.0, 2.0, 0.0) },
        },
        std::vector<std::uint32_t>{ 0u, 1u, 2u });
    RendererAssetLibrary assets;
    assets.RegisterStaticMesh("Meshes/First.antmesh", firstMesh);
    assets.RegisterStaticMesh("Meshes/Replacement.antmesh", replacementMesh);
    const Ant::Asset::AssetHandle firstMeshHandle = assets.Load("Meshes/First.antmesh");
    const Ant::Asset::AssetHandle replacementMeshHandle = assets.Load("Meshes/Replacement.antmesh");

    Ant::Scene::World world;
    Ant::Scene::Actor* firstActor = world.ResolveActor(world.SpawnActor("FirstMesh"));
    Ant::Scene::Actor* secondActor = world.ResolveActor(world.SpawnActor("SecondMesh"));
    REQUIRE(firstActor != nullptr);
    REQUIRE(secondActor != nullptr);

    Ant::Scene::StaticMeshComponent& firstStaticMesh =
        firstActor->AddComponent<Ant::Scene::StaticMeshComponent>();
    Ant::Scene::StaticMeshComponent& secondStaticMesh =
        secondActor->AddComponent<Ant::Scene::StaticMeshComponent>();
    firstStaticMesh.SetLoadedStaticMeshHandle(firstMeshHandle);
    secondStaticMesh.SetLoadedStaticMeshHandle(firstMeshHandle);

    TestDevice device;
    Ant::Render::SceneRenderer sceneRenderer;
    sceneRenderer.SetAssetManager(&assets.GetManager());
    REQUIRE(sceneRenderer.Build(device, world));
    CHECK(sceneRenderer.GetStaticMeshDrawCount() == 2);
    CHECK(device.m_CreateBufferCount == 2);
    CHECK(sceneRenderer.GetLastSyncStats().m_MeshUploads == 1);

    firstStaticMesh.SetLoadedStaticMeshHandle(replacementMeshHandle);

    REQUIRE(sceneRenderer.SyncWorld(device, world));
    CHECK(sceneRenderer.GetStaticMeshDrawCount() == 2);
    CHECK(device.m_CreateBufferCount == 4);
    CHECK(sceneRenderer.GetLastSyncStats().m_ActorsVisited == 1);
    CHECK(sceneRenderer.GetLastSyncStats().m_MeshUploads == 1);
}

TEST_CASE("SceneRenderer SyncWorld removes inactive and destroyed mesh primitives", "[Renderer]")
{
    auto mesh = Ant::MakeShared<Ant::Asset::StaticMeshAsset>(
        std::vector<Ant::Asset::StaticMeshVertex>{
            Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(0.0, 0.0, 0.0) },
            Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(1.0, 0.0, 0.0) },
            Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(0.0, 1.0, 0.0) },
        },
        std::vector<std::uint32_t>{ 0u, 1u, 2u });
    RendererAssetLibrary assets;
    assets.RegisterStaticMesh("Meshes/Triangle.antmesh", mesh);
    const Ant::Asset::AssetHandle meshAssetHandle = assets.Load("Meshes/Triangle.antmesh");

    Ant::Scene::World world;
    const Ant::Scene::ActorHandle firstHandle = world.SpawnActor("FirstMesh");
    const Ant::Scene::ActorHandle secondHandle = world.SpawnActor("SecondMesh");
    Ant::Scene::Actor* firstActor = world.ResolveActor(firstHandle);
    Ant::Scene::Actor* secondActor = world.ResolveActor(secondHandle);
    REQUIRE(firstActor != nullptr);
    REQUIRE(secondActor != nullptr);

    Ant::Scene::StaticMeshComponent& firstStaticMesh =
        firstActor->AddComponent<Ant::Scene::StaticMeshComponent>();
    Ant::Scene::StaticMeshComponent& secondStaticMesh =
        secondActor->AddComponent<Ant::Scene::StaticMeshComponent>();
    firstStaticMesh.SetLoadedStaticMeshHandle(meshAssetHandle);
    secondStaticMesh.SetLoadedStaticMeshHandle(meshAssetHandle);

    TestDevice device;
    Ant::Render::SceneRenderer sceneRenderer;
    sceneRenderer.SetAssetManager(&assets.GetManager());
    REQUIRE(sceneRenderer.Build(device, world));
    CHECK(sceneRenderer.GetStaticMeshDrawCount() == 2);

    firstStaticMesh.SetActive(false);
    REQUIRE(world.DestroyActor(secondHandle));
    world.ProcessPendingDestroy();

    REQUIRE(sceneRenderer.SyncWorld(device, world));
    CHECK(sceneRenderer.GetStaticMeshDrawCount() == 0);

    TestCommandList commandList;
    sceneRenderer.Draw(commandList);
    CHECK(commandList.m_DrawMeshCount == 0);
}
