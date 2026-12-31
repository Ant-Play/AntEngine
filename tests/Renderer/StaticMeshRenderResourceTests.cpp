#include "RHIDevice.h"
#include "AssetImporter.h"
#include "AntMeshLoader.h"
#include "AssetManager.h"
#include "AssetRegistry.h"
#include "CameraComponent.h"
#include "DirectionalLightComponent.h"
#include "GameInstance.h"
#include "MaterialAsset.h"
#include "MaterialRenderResource.h"
#include "MeshShaderLayout.h"
#include "PackageAssetStream.h"
#include "SceneAssetServices.h"
#include "SceneRenderer.h"
#include "StaticMeshAsset.h"
#include "StaticMeshComponent.h"
#include "StaticMeshRenderResource.h"
#include "TextureAsset.h"
#include "VirtualAsset.h"
#include "World.h"

#include "Logging/Log.h"

#include <catch_amalgamated.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <limits>
#include <sstream>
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
        bool m_Virtual = false;
        bool SupportsVirtualRendering() const noexcept override { return m_Virtual; }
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

TEST_CASE("StaticMesh byte packing reuses immutable mesh inspection across copy and reload", "[Renderer][Mesh]")
{
    using namespace Ant::Asset;
    using namespace Ant::Math;
    MeshSkeleton skeleton;
    skeleton.m_Joints.push_back({"Root", -1, Transform::Identity(), Matrix4x4::Identity()});
    skeleton.m_Joints.push_back({"Child", 0, Transform::Identity(), Matrix4x4::Identity()});
    const std::vector<StaticMeshVertex> vertices{
        {{8.8, -9.6, 5.7}, {.25, .75}, {0, 0, 1}, {1, 0, 0, -1}},
        {{12.4, -10.8, 5.75}, {.75, .25}, {0, 1, 0}, {0, 0, -1, 1}},
        {{10.4, -6.9, 4.4}, {.5, 1}, {1, 0, 0}, {0, 1, 0, 0}},
    };
    const std::vector<MeshSkinVertex> skin{
        {{0, 1, 0, 1}, {.125f, .375f, .25f, .25f}},
        {{1, 0, 1, 0}, {.625f, .125f, .125f, .125f}},
        {{1, 1, 0, 0}, {.75f, .25f, 0, 0}},
    };
    const StaticMeshAsset native(vertices, {0, 1, 2}, {}, skin, skeleton);
    REQUIRE(native.Validate().IsValid());
    REQUIRE(native.CanPackRenderVertices());
    auto encoded = SaveAntMesh(native);
    REQUIRE(encoded.HasValue());
    std::istringstream file(encoded.GetValue());
    const auto snapshot = LoadAntMesh(file);
    REQUIRE(snapshot.IsValid());
    auto copied = snapshot.GetAsset();
    auto loaded = std::move(copied);
    CHECK_FALSE(copied.CanPackRenderVertices());
    CHECK_FALSE(copied.Validate().IsValid());
    REQUIRE(loaded.Validate().IsValid());
    REQUIRE(loaded.CanPackRenderVertices());

    TestDevice device;
    Ant::Render::StaticMeshRenderResource draw;
    REQUIRE(draw.Init(device, loaded, "Immutable skeletal draw"));
    const auto& mesh = draw.GetRenderMesh();
    REQUIRE(mesh.m_VertexStrideInBytes == sizeof(Ant::Render::PackedSkinnedMeshVertex));
    const auto* buffer = dynamic_cast<const TestBuffer*>(mesh.m_VertexBuffer);
    REQUIRE(buffer);
    REQUIRE(buffer->GetBytes().size() == vertices.size() * sizeof(Ant::Render::PackedSkinnedMeshVertex));
    for (std::size_t i = 0; i < vertices.size(); ++i)
    {
        Ant::Render::PackedSkinnedMeshVertex packed{};
        std::memcpy(&packed, buffer->GetBytes().data() + i * sizeof(packed), sizeof(packed));
        const auto& v = vertices[i];
        const std::array positions{v.m_Position.X(), v.m_Position.Y(), v.m_Position.Z()};
        const std::array normals{v.m_Normal.X(), v.m_Normal.Y(), v.m_Normal.Z()};
        const std::array tangents{v.m_Tangent.X(), v.m_Tangent.Y(), v.m_Tangent.Z(), v.m_Tangent.W()};
        for (std::size_t axis = 0; axis < positions.size(); ++axis)
        {
            CHECK(packed.m_Surface.m_Position[axis] == static_cast<float>(positions[axis]));
            CHECK(packed.m_Surface.m_Normal[axis] == static_cast<float>(normals[axis]));
        }
        CHECK(packed.m_Surface.m_UV[0] == static_cast<float>(v.m_UV.X()));
        CHECK(packed.m_Surface.m_UV[1] == static_cast<float>(v.m_UV.Y()));
        for (std::size_t axis = 0; axis < tangents.size(); ++axis)
        {
            CHECK(packed.m_Surface.m_Tangent[axis] == static_cast<float>(tangents[axis]));
            CHECK(packed.m_Joints[axis] == skin[i].m_Joints[axis]);
            CHECK(packed.m_Weights[axis] == skin[i].m_Weights[axis]);
        }
    }
    const auto expected = Bounds::FromBox(Box({8.8, -10.8, 4.4}, {12.4, -6.9, 5.75}));
    CHECK(draw.GetLocalBounds().Origin().IsNearlyEqual(expected.Origin()));
    CHECK(draw.GetLocalBounds().BoxExtent().IsNearlyEqual(expected.BoxExtent()));
    CHECK(draw.GetLocalBounds().SphereRadius() == Catch::Approx(expected.SphereRadius()));

    auto overflowVertices = vertices;
    overflowVertices[0].m_UV = {2.0 * std::numeric_limits<float>::max(), .75};
    const StaticMeshAsset overflow(std::move(overflowVertices), {0, 1, 2});
    CHECK(overflow.Validate().IsValid());
    CHECK_FALSE(overflow.CanPackRenderVertices());
    CHECK_FALSE(draw.Init(device, overflow, "Unrepresentable vertex"));
    const StaticMeshAsset invalid(vertices, {0, 1, 3});
    CHECK_FALSE(invalid.Validate().IsValid());
    CHECK_FALSE(draw.Init(device, invalid, "Out-of-range index"));
    CHECK(device.m_CreateBufferCount == 2);
    CHECK(draw.GetRenderMesh().m_VertexBuffer == buffer);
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

TEST_CASE("SceneRenderer reuses verified sampled payloads across region materials", "[Renderer][Material][Streaming]")
{
    using namespace Ant;
    using namespace Ant::Asset;
    namespace fs = std::filesystem;
    struct Stage
    {
        fs::path m_Root = fs::absolute("TextureReuse-" + Guid::NewGuid().ToString());
        ~Stage()
        {
            std::error_code ignored;
            fs::remove_all(m_Root, ignored);
        }
    } stage;
    fs::create_directories(stage.m_Root);
    Game::RuntimeManifest manifest;
    std::vector<AssetData> entries;
    const auto stageTexture = [&](const char* name, TexturePixelFormat format, std::uint8_t first) {
        const auto id = AssetId::Persistent(Guid::NewGuid()).GetValue();
        const auto path = AssetPath::Parse("asset://Game/Textures/" + std::string(name) + ".anttex").GetValue();
        const auto rel = Game::MakeCookedAssetPath(id, AssetType::Texture);
        const auto file = stage.m_Root / rel;
        fs::create_directories(file.parent_path());
        const auto bytes = SaveAntTexture(TextureAsset(2, 1, format, 8,
            {first, 20, 30, 255, 40, 50, 60, 255}));
        std::ofstream(file, std::ios::binary).write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        entries.push_back({.m_Id = id, .m_Path = path, .m_Type = AssetType::Texture,
            .m_SourceFile = file, .m_DisplayName = name, .m_bPackageEntry = true});
        manifest.m_Assets.push_back({.m_Id = id, .m_LogicalPath = path, .m_Type = AssetType::Texture,
            .m_File = {rel, Game::ComputeContentSha256(bytes), 2}});
        return id;
    };
    const auto originalId = stageTexture("Original", TexturePixelFormat::R8G8B8A8Srgb, 10);
    const auto aliasId = stageTexture("Alias", TexturePixelFormat::R8G8B8A8Srgb, 10);
    const auto linearId = stageTexture("Linear", TexturePixelFormat::R8G8B8A8Unorm, 10);
    const auto changedId = stageTexture("Changed", TexturePixelFormat::R8G8B8A8Srgb, 99);
    REQUIRE(originalId != aliasId);
    auto registry = AssetRegistry::FromRuntimeEntries(std::move(entries));
    REQUIRE(registry);
    Game::PackageAssetStream stream(stage.m_Root, manifest, registry.GetValue(), AssetImporter::CreateDefault());
    const auto obtain = [&](AssetId id) {
        const auto ticket = stream.Request(id);
        std::string error;
        REQUIRE(stream.Wait(ticket, error) == Game::StreamRequestState::Ready);
        auto decoded = stream.Import(*registry.GetValue().FindById(id));
        REQUIRE(decoded.IsValid());
        auto texture = decoded.m_LoadedAsset.m_Texture;
        stream.Release(ticket);
        return texture;
    };
    const auto original = obtain(originalId);
    const auto alias = obtain(aliasId);
    const auto linear = obtain(linearId);
    const auto changed = obtain(changedId);
    CHECK(original != alias);
    REQUIRE_FALSE(original->GetVerifiedNativePayloadSha256().empty());
    CHECK(original->GetVerifiedNativePayloadSha256() == alias->GetVerifiedNativePayloadSha256());
    CHECK(original->GetVerifiedNativePayloadSha256() != linear->GetVerifiedNativePayloadSha256());
    CHECK(original->GetVerifiedNativePayloadSha256() != changed->GetVerifiedNativePayloadSha256());

    RendererAssetLibrary library;
    library.RegisterStaticMesh("Meshes/Card.antmesh", MakeShared<StaticMeshAsset>(
        std::vector<StaticMeshVertex>{{{0, 0, .5}}, {{.5, 0, .5}}, {{0, .5, .5}}},
        std::vector<std::uint32_t>{0, 1, 2}));
    library.RegisterTexture("Textures/Original.anttex", original);
    library.RegisterTexture("Textures/Alias.anttex", alias);
    library.RegisterTexture("Textures/Linear.anttex", linear);
    library.RegisterTexture("Textures/Changed.anttex", changed);
    for (const std::string name : {"Original", "Alias", "Linear"})
        library.RegisterMaterial("Materials/" + name + ".antmat", MakeShared<MaterialAsset>(
            Math::LinearColor(1, 1, 1, 1), AssetReference("asset://Game/Textures/" + name + ".anttex")));
    const auto mesh = library.Load("Meshes/Card.antmesh");
    const auto originalMaterial = library.Load("Materials/Original.antmat");
    const auto aliasMaterial = library.Load("Materials/Alias.antmat");
    const auto linearMaterial = library.Load("Materials/Linear.antmat");
    const auto changedTexture = library.Load("Textures/Changed.anttex");
    Scene::World world;
    const auto place = [&](const char* name, AssetHandle material) {
        auto handle = world.SpawnActor(name);
        auto& component = world.ResolveActor(handle)->AddComponent<Scene::StaticMeshComponent>();
        component.SetLoadedStaticMeshHandle(mesh);
        component.SetLoadedMaterialHandle(material);
        return handle;
    };
    const auto first = place("Startup material", originalMaterial);
    TestDevice device;
    Render::SceneRenderer renderer;
    renderer.SetAssetManager(&library.GetManager());
    REQUIRE(renderer.Build(device, world));
    CHECK(renderer.GetLastSyncStats().m_TextureUploadBytes == 8);
    const auto second = place("Additive alias", aliasMaterial);
    const auto third = place("Additive linear", linearMaterial);
    REQUIRE(renderer.SyncWorld(device, world));
    CHECK(device.m_CreateTextureCount == 2);
    const auto& joined = renderer.GetLastSyncStats();
    CHECK(joined.m_TextureUploads == 1);
    CHECK(joined.m_TextureContentReuses == 1);
    CHECK(joined.m_TextureUploadBytes == 8);
    CHECK(joined.m_TextureReusedBytes == 8);
    TestCommandList drawn;
    renderer.Draw(drawn);
    REQUIRE(drawn.m_MaterialBindings.size() == 3);
    CHECK(drawn.m_MaterialBindings[0].m_BaseColor.m_View == drawn.m_MaterialBindings[1].m_BaseColor.m_View);
    CHECK(drawn.m_MaterialBindings[0].m_BaseColor.m_View != drawn.m_MaterialBindings[2].m_BaseColor.m_View);

    REQUIRE(library.GetManager().ResolveMaterial(aliasMaterial));
    library.GetManager().ResolveMaterial(aliasMaterial)->SetLoadedAlbedoTextureHandle(changedTexture);
    REQUIRE(renderer.SyncWorld(device, world));
    CHECK(renderer.GetLastSyncStats().m_TextureUploads == 1);
    CHECK(renderer.GetLastSyncStats().m_TextureContentReuses == 0);
    REQUIRE(world.DestroyActor(first));
    REQUIRE(world.DestroyActor(second));
    REQUIRE(world.DestroyActor(third));
    REQUIRE(renderer.SyncWorld(device, world));
    TestCommandList empty;
    renderer.Draw(empty);
    place("Return after all draw owners retired", originalMaterial);
    REQUIRE(renderer.SyncWorld(device, world));
    CHECK(renderer.GetLastSyncStats().m_TextureUploads == 1);

    const std::array<SharedPtr<const TextureAsset>, 1> pendingTextures{linear};
    renderer.BeginStreamedTextureWarmup(device, world);
    const auto beforeWarm = device.m_CreateTextureCount;
    REQUIRE(renderer.WarmStreamedTextures(device, pendingTextures));
    REQUIRE(renderer.SyncWorld(device, world));
    CHECK(renderer.GetLastSyncStats().m_TextureWarmup.m_Bytes == 8);
    CHECK(device.m_CreateTextureCount == beforeWarm + 1);

    renderer.BeginStreamedTextureWarmup(device, world);
    REQUIRE(renderer.WarmStreamedTextures(device, pendingTextures));
    place("Publish prewarmed material", linearMaterial);
    renderer.MarkStreamedTexturesPublished(pendingTextures);
    // A newly suspended surface may skip several syncs after publication.
    renderer.BeginStreamedTextureWarmup(device, world);
    renderer.BeginStreamedTextureWarmup(device, world);
    REQUIRE(renderer.SyncWorld(device, world));
    CHECK(renderer.GetLastSyncStats().m_TextureWarmup.m_Uploads == 0);
    CHECK(renderer.GetLastSyncStats().m_TextureUploads == 0);
    CHECK(renderer.GetLastSyncStats().m_TextureReuses == 1);
    CHECK(device.m_CreateTextureCount == beforeWarm + 1);

    const std::array<SharedPtr<const TextureAsset>, 1> canceledTextures{changed};
    renderer.BeginStreamedTextureWarmup(device, world);
    REQUIRE(renderer.WarmStreamedTextures(device, canceledTextures));
    REQUIRE(renderer.SyncWorld(device, world));
    CHECK(renderer.GetLastSyncStats().m_TextureWarmup.m_Uploads == 1);
    renderer.BeginStreamedTextureWarmup(device, world);
    // With no further warm request, synchronization can retire the canceled lease.
    REQUIRE(renderer.SyncWorld(device, world));
    place("Material requested again after cancellation", aliasMaterial);
    REQUIRE(renderer.SyncWorld(device, world));
    CHECK(renderer.GetLastSyncStats().m_TextureUploads == 1);
}

TEST_CASE("Package workers share exact effective MASK alpha without preparing other texture slots",
    "[Renderer][Material][Streaming][TraceAlpha]")
{
    using namespace Ant;
    using namespace Ant::Asset;
    namespace fs = std::filesystem;
    struct Stage
    {
        fs::path m_Root = fs::absolute("TraceAlpha-" + Guid::NewGuid().ToString());
        ~Stage() { std::error_code ignored; fs::remove_all(m_Root, ignored); }
    } stage;
    Game::RuntimeManifest manifest;
    std::vector<AssetData> entries;
    const auto append = [&](const std::string& pathText, AssetType type, int version, const std::string& bytes,
        std::vector<AssetId> dependencies = {}) {
        const auto id = AssetId::Persistent(Guid::NewGuid()).GetValue();
        const auto path = AssetPath::Parse(pathText).GetValue();
        const auto rel = Game::MakeCookedAssetPath(id, type);
        const auto file = stage.m_Root / rel;
        fs::create_directories(file.parent_path());
        std::ofstream(file, std::ios::binary).write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        entries.push_back({.m_Id = id, .m_Path = path, .m_Type = type, .m_SourceFile = file, .m_bPackageEntry = true});
        std::ranges::sort(dependencies);
        manifest.m_Assets.push_back({.m_Id = id, .m_LogicalPath = path, .m_Type = type,
            .m_File = {rel, Game::ComputeContentSha256(bytes), version}, .m_Dependencies = std::move(dependencies)});
        return id;
    };
    const auto texture = [&](std::string name, std::array<std::uint8_t, 4> values, std::uint8_t red) {
        std::vector<std::uint8_t> rgba;
        for (const auto value : values)
            rgba.insert(rgba.end(), {red, 15, 20, value});
        return append("asset://Game/" + name + ".anttex", AssetType::Texture, 2,
            SaveAntTexture(TextureAsset(2, 2, TexturePixelFormat::R8G8B8A8Srgb, 8, std::move(rgba))));
    };
    const std::array<std::uint8_t, 4> alpha{0, 177, 255, 14};
    const auto base = texture("Base", alpha, 12);
    const auto alias = texture("Alias", alpha, 12);
    const auto normal = texture("Normal", alpha, 32);
    const auto opaque = texture("Opaque", {255, 255, 255, 255}, 12);
    const auto unused = texture("Unmasked", alpha, 52);
    const auto parent = append("asset://Game/Base.antmat", AssetType::Material, 3,
        "AntMaterial 3\nAlphaMode = MASK\nAlbedoTexture = asset://Game/Base.anttex\n"
        "NormalTexture = asset://Game/Normal.anttex\n", {base, normal});
    const auto instance = [&](const std::string& name, const std::string& overrides, AssetId dependency) {
        return append("asset://Game/" + name + ".antmat", AssetType::Material, 4,
            "AntMaterial 4\nParent = asset://Game/Base.antmat\n" + overrides, {parent, dependency});
    };
    const auto masked = instance("Masked", "Override.AlbedoTexture = asset://Game/Alias.anttex\n", alias);
    const auto unmasked = instance("Unmasked", "Override.AlbedoTexture = asset://Game/Unmasked.anttex\n"
        "Override.AlphaMode = OPAQUE\n", unused);
    const auto allOpaque = instance("AllOpaque", "Override.AlbedoTexture = asset://Game/Opaque.anttex\n", opaque);

    auto registry = AssetRegistry::FromRuntimeEntries(std::move(entries));
    REQUIRE(registry);
    const Game::RuntimeSceneServices services;
    Game::PackageAssetStream stream(stage.m_Root, manifest, registry.GetValue(),
        Serialization::CreateRuntimeAssetImporter(services.Get()));
    const auto maskedRequest = stream.Request(masked);
    const auto unmaskedRequest = stream.Request(unmasked);
    const auto opaqueRequest = stream.Request(allOpaque);
    std::string error;
    for (const auto ticket : {maskedRequest, unmaskedRequest, opaqueRequest})
    {
        const auto result = stream.Wait(ticket, error);
        INFO(error);
        REQUIRE(result == Game::StreamRequestState::Ready);
    }
    const auto stats = stream.GetStats();
    CHECK(stats.m_TraceAlphaPreparedTextures == 2);
    CHECK(stats.m_TraceAlphaPrepareBytes == 8);
    const auto read = [&](AssetId id) {
        auto result = stream.Import(*registry.GetValue().FindById(id));
        REQUIRE(result.IsValid());
        return std::move(result.m_LoadedAsset);
    };
    const auto baseTexture = read(base).m_Texture;
    const auto aliasTexture = read(alias).m_Texture;
    const auto prepared = baseTexture->GetOrExtractTraceAlpha();
    REQUIRE(prepared.m_Alpha);
    CHECK(prepared.m_Alpha->m_Width == 2);
    CHECK(prepared.m_Alpha->m_Height == 2);
    CHECK(std::ranges::equal(prepared.m_Alpha->GetTexels(), alpha));
    CHECK(prepared.m_bReusedBackgroundPreparation);
    CHECK(prepared.m_ExtractedBytes == 0);
    const auto opaqueResult = read(opaque).m_Texture->GetOrExtractTraceAlpha();
    CHECK_FALSE(opaqueResult.m_Alpha);
    CHECK(opaqueResult.m_bReusedBackgroundPreparation);
    CHECK(read(normal).m_Texture->GetOrExtractTraceAlpha().m_ExtractedBytes == 4);
    CHECK(read(unused).m_Texture->GetOrExtractTraceAlpha().m_ExtractedBytes == 4);

    TestDevice device;
    Render::MaterialRenderResource render;
    const auto inherited = read(masked).m_Material->WithResolvedParent(*read(parent).m_Material);
    REQUIRE(render.Init(device, inherited, aliasTexture.Get(), 5, "Cooked mask"));
    CHECK(render.ShareTraceAlpha().Get() == prepared.m_Alpha.Get());
    CHECK(render.GetTraceAlphaInitStats().m_bReusedBackgroundPreparation);
    CHECK(render.GetTraceAlphaInitStats().m_ExtractedBytes == 0);

    const TextureAsset editor(2, 2, TexturePixelFormat::R8G8B8A8Unorm, 12,
        {1, 2, 3, 42, 4, 5, 6, 51, 9, 9, 9, 9, 7, 8, 9, 62, 10, 11, 12, 73, 9, 9, 9, 9});
    Render::MaterialRenderResource first, second;
    REQUIRE(first.Init(device, *read(parent).m_Material, &editor, 6, "Local source"));
    REQUIRE(second.Init(device, *read(parent).m_Material, &editor, 7, "Local source again"));
    CHECK(std::ranges::equal(first.GetTraceAlpha().GetTexels(), std::array<std::uint8_t, 4>{42, 51, 62, 73}));
    CHECK(first.GetTraceAlphaInitStats().m_ExtractedBytes == 4);
    CHECK(second.GetTraceAlphaInitStats().m_ExtractedBytes == 0);
    CHECK_FALSE(second.GetTraceAlphaInitStats().m_bReusedBackgroundPreparation);
    CHECK(first.ShareTraceAlpha().Get() == second.ShareTraceAlpha().Get());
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

TEST_CASE("A preview borrows complete mesh and texture payloads only on the resident device",
          "[Renderer][Preview][Resource]")
{
    using namespace Ant;
    using namespace Ant::Asset;
    RendererAssetLibrary assets;
    auto mesh = MakeShared<StaticMeshAsset>(
        std::vector<StaticMeshVertex>{{{0,0,0}},{{1,0,0}},{{0,1,0}}}, std::vector<std::uint32_t>{0,1,2});
    assets.RegisterStaticMesh("Meshes/Panel.antmesh", mesh);
    assets.RegisterTexture("Textures/Panel.anttex", MakeShared<TextureAsset>(2, 2,
        TexturePixelFormat::R8G8B8A8Unorm, 8, std::vector<std::uint8_t>(16, 120), "Pattern"));
    assets.RegisterMaterial("Materials/Panel.antmat", MakeShared<MaterialAsset>(Math::LinearColor(1,1,1,1),
        AssetReference("asset://Game/Textures/Panel.anttex"), AssetHandle{}, "Surface"));
    Scene::World world, studio;
    const auto model = assets.Load("Meshes/Panel.antmesh"), surface = assets.Load("Materials/Panel.antmat");
    for (auto* scene : {&world, &studio})
    {
        auto& component = scene->ResolveActor(scene->SpawnActor("Mesh"))->AddComponent<Scene::StaticMeshComponent>();
        component.SetLoadedStaticMeshHandle(model);
        component.SetLoadedMaterialHandle(surface);
    }
    TestDevice device, other;
    Render::SceneRenderer level, preview, independent;
    for (auto* renderer : {&level, &preview, &independent}) renderer->SetAssetManager(&assets.GetManager());
    REQUIRE(level.Build(device, world));
    REQUIRE(preview.SyncWorld(device, studio, &level));
    const auto& joined = preview.GetLastSyncStats();
    CHECK(joined.m_ResidentMeshesReused == 1);
    CHECK(joined.m_ResidentTexturesReused == 1);
    CHECK(joined.m_MeshUploadBytes == 0);
    CHECK(joined.m_TextureUploadBytes == 0);
    CHECK(joined.m_MaterialUploads == 1);
    CHECK(device.m_CreateBufferCount == 2);
    CHECK(device.m_CreateTextureCount == 1);
    REQUIRE(independent.SyncWorld(other, studio, &level));
    CHECK(independent.GetLastSyncStats().m_ResidentMeshesReused == 0);
    CHECK(independent.GetLastSyncStats().m_ResidentTexturesReused == 0);
    CHECK(other.m_CreateBufferCount == 2);
    CHECK(other.m_CreateTextureCount == 1);

    // Dropping a suspended world cannot invalidate the preview's own leases.
    level.Reset();
    TestCommandList commands;
    preview.Draw(commands);
    REQUIRE(commands.m_MaterialBindings.size() == 1);
    CHECK(commands.m_MaterialBindings.front().m_BaseColor.m_View != nullptr);
}

TEST_CASE("A virtual publication refreshes mesh and section consumers without removing siblings",
          "[Renderer][Virtual][Sync]")
{
    using namespace Ant;
    using namespace Ant::Asset;
    struct Resolver final : IRenderAssetResolver
    {
        SharedPtr<StaticMeshAsset> main, section, coarse;
        SharedPtr<MaterialAsset> material;
        SharedPtr<TextureAsset> image, tail;
        SharedPtr<VirtualAssetIndex> geometry, tiles;
        VirtualAssetPublication delta;
        std::uint64_t revision = 1;
        mutable std::array<int, 16> reads{};

        const VirtualAssetPublication* LastVirtualPublication() const noexcept override { return &delta; }
        std::uint64_t GetMutationRevision() const noexcept override { return revision; }
        SharedPtr<StaticMeshAsset> ResolveStaticMesh(AssetHandle h) const noexcept override
        {
            return h.m_Index == 4 ? section : main;
        }
        SharedPtr<StaticMeshAsset> ResolveVirtualMeshFallback(AssetHandle) const noexcept override { return coarse; }
        AssetHandle ResolveMeshSectionMaterial(AssetHandle h, std::size_t i) const noexcept override
        {
            return h.m_Index == 4 && i == 0 ? AssetHandle(6, 1) : AssetHandle{};
        }
        SharedPtr<MaterialAsset> ResolveMaterial(AssetHandle h) const noexcept override
        {
            return h == AssetHandle(6, 1) ? material : nullptr;
        }
        SharedPtr<TextureAsset> ResolveTexture(AssetHandle) const noexcept override { return image; }
        SharedPtr<TextureAsset> ResolveVirtualTextureFallback(AssetHandle) const noexcept override { return tail; }
        SharedPtr<const VirtualAssetIndex> ResolveVirtualAsset(AssetHandle h) const noexcept override
        {
            if (h.m_Index < reads.size()) ++reads[h.m_Index];
            if (h == AssetHandle(1, 1)) return geometry;
            if (h == AssetHandle(7, 1)) return tiles;
            return {};
        }
        void Publish(AssetHandle h)
        {
            reads.fill(0);
            delta = {revision, revision+1, {h}};
            ++revision;
        }
    } assets;
    const auto triangle = [](double extent, bool section) {
        std::vector<StaticMeshSection> sections;
        if (section) sections.push_back({0, 3, AssetReference("asset://Game/Stone.antmat")});
        return MakeShared<StaticMeshAsset>(
            std::vector<StaticMeshVertex>{{{0,0,0}},{{extent,0,0}},{{0,extent,0}}},
            std::vector<std::uint32_t>{0,1,2}, std::move(sections));
    };
    assets.main = triangle(1, false);
    assets.coarse = triangle(1.25, false);
    assets.section = triangle(2, true);
    assets.material = MakeShared<MaterialAsset>(Math::LinearColor(1,1,1,1),
        AssetReference("asset://Game/Moss.anttex"), AssetHandle(7, 1));
    assets.image = MakeShared<TextureAsset>(2, 2, TexturePixelFormat::R8G8B8A8Unorm, 8,
        std::vector<std::uint8_t>(16, 191), "Moss");
    assets.tail = MakeShared<TextureAsset>(1, 1, TexturePixelFormat::R8G8B8A8Unorm, 4,
        std::vector<std::uint8_t>(4, 121), "Tail");

    TestDevice device;
    device.m_Virtual = true;
    Render::SceneRenderer renderer;
    renderer.SetAssetManager(&assets);
    Scene::World world;
    const auto addMesh = [&](Scene::ActorHandle h, unsigned index) -> Scene::StaticMeshComponent& {
        auto& mesh = world.ResolveActor(h)->AddComponent<Scene::StaticMeshComponent>();
        mesh.SetLoadedStaticMeshHandle({index, 1});
        return mesh;
    };
    const auto a = world.SpawnActor("A");
    const auto b = world.SpawnActor("B");
    const auto c = world.SpawnActor("C");
    auto& primary = addMesh(a, 1);
    primary.SetLoadedMaterialHandle({6, 1});
    auto& sibling = addMesh(a, 2);
    addMesh(b, 3);
    addMesh(c, 4);
    REQUIRE(renderer.Build(device, world));
    REQUIRE(renderer.GetStaticMeshDrawCount() == 4);
    CHECK(assets.reads[7] >= 2);

    assets.geometry = MakeShared<VirtualAssetIndex>();
    assets.geometry->m_Type = AssetType::StaticMesh;
    assets.Publish({1, 1});
    REQUIRE(renderer.SyncWorld(device, world));
    CHECK_FALSE(renderer.GetLastSyncStats().m_FullScan);
    CHECK(renderer.GetLastSyncStats().m_ActorsVisited == 1);
    CHECK(renderer.GetLastSyncStats().m_PrimitivesUpdated == 1);
    CHECK(renderer.GetLastSyncStats().m_MeshUploads == 1);
    CHECK(renderer.GetStaticMeshDrawCount() == 4);
    CHECK(assets.reads[1] == 1);
    CHECK(assets.reads[2] + assets.reads[3] + assets.reads[4] == 0);

    assets.tiles = MakeShared<VirtualAssetIndex>();
    assets.tiles->m_Type = AssetType::Texture;
    assets.Publish({7, 1});
    REQUIRE(renderer.SyncWorld(device, world));
    CHECK_FALSE(renderer.GetLastSyncStats().m_FullScan);
    CHECK(renderer.GetLastSyncStats().m_ActorsVisited == 2);
    CHECK(renderer.GetLastSyncStats().m_PrimitivesUpdated == 2);
    CHECK(renderer.GetLastSyncStats().m_TextureUploads == 1);
    CHECK(assets.reads[2] + assets.reads[3] == 0);

    // A reused slot with another generation is not a dependency.
    assets.Publish({7, 2});
    REQUIRE(renderer.SyncWorld(device, world));
    CHECK(renderer.GetLastSyncStats().m_ActorsVisited == 0);

    // A normal dirty actor takes precedence over a partial update.
    sibling.SetActive(false);
    assets.Publish({1, 1});
    REQUIRE(renderer.SyncWorld(device, world));
    CHECK(renderer.GetLastSyncStats().m_ActorsVisited == 1);
    CHECK(renderer.GetLastSyncStats().m_PrimitivesRemoved == 1);
    CHECK(renderer.GetStaticMeshDrawCount() == 3);
    assets.Publish({2, 1});
    REQUIRE(renderer.SyncWorld(device, world));
    CHECK(renderer.GetLastSyncStats().m_ActorsVisited == 0);

    // A skipped revision forces a full reconciliation.
    assets.Publish({1, 1});
    assets.Publish({4, 1});
    REQUIRE(renderer.SyncWorld(device, world));
    CHECK(renderer.GetLastSyncStats().m_FullScan);
    CHECK(renderer.GetLastSyncStats().m_ActorsVisited == 3);
    CHECK(renderer.GetStaticMeshDrawCount() == 3);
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

TEST_CASE("GI transport integrates the ORM blue channel before averaging the diffuse response", "[Renderer][GI]")
{
    using namespace Ant;
    using namespace Ant::Asset;
    TestDevice device;
    const TextureAsset orm(2, 1, TexturePixelFormat::R8G8B8A8Unorm, 8,
        {255, 170, 0, 255, 255, 170, 255, 255});
    const TextureAsset albedo(2, 1, TexturePixelFormat::R8G8B8A8Srgb, 8,
        {255, 0, 0, 255, 0, 255, 0, 255});
    MaterialSurfaceParameters parameters;
    parameters.m_Metallic = 1;
    MaterialAsset finish({1, 1, 1, 1}, {}, {}, "Two finishes", parameters);
    Render::MaterialRenderResource material;
    REQUIRE(material.Init(device, finish, Render::MaterialTextureSet{&albedo, nullptr, &orm}, 1, "Patch"));
    CHECK(material.GetBinding().m_Metallic == 1);
    CHECK(material.GetDiffuseTraceColor().R() == Catch::Approx(.5f));
    CHECK(material.GetDiffuseTraceColor().G() == 0);
    CHECK(material.TracePatch(.25, .5, .1).R() > .8f);
    CHECK(material.TracePatch(-.25, .5, .1).R() < .2f);
    CHECK(material.TracePatch(.25, .5, 2).R() == Catch::Approx(.5f));
    CHECK(material.TracePatch(.5, .5, .04).R() == Catch::Approx(.5f).margin(.001f));
    CHECK(material.TracePatch(-1.e-5, .5, .16).R() == Catch::Approx(
        material.TracePatch(1.e-5, .5, .16).R()).margin(.001f));
    CHECK(material.TracePatch(.171, .44, .9).R() == Catch::Approx(.5f).margin(.085f));
}
