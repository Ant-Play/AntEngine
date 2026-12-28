#include "../Asset/VirtualAssetFixture.h"

#include "Actor.h"
#include "AntMeshLoader.h"
#include "D3D12RHI.h"
#include "DirectionalLightComponent.h"
#include "MaterialAsset.h"
#include "MeshShaderLayout.h"
#include "RenderAssetResolver.h"
#include "SceneRenderer.h"
#include "ShaderArtifact.h"
#include "StaticMeshComponent.h"
#include "StaticMeshRenderResource.h"
#include "VirtualAsset.h"
#include "VirtualSceneRendering.h"
#include "VirtualShadowMap.h"
#include "World.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>

namespace
{
    using namespace Ant;
    using namespace Ant::Asset;
    using namespace Ant::Render;
    using namespace Ant::RHI;
    constexpr unsigned Size = 256;

    void Require(bool passed, const char* message)
    {
        if (!passed)
            throw std::runtime_error(message);
    }

    void CheckSparseVirtualTextureSamples(IRHIDevice& device, IRHIBuffer& resolved,
        std::span<const std::uint32_t> descriptors, std::span<const std::uint32_t> raw)
    {
        const auto buffer = [&](auto data, BufferUsage usage) {
            const auto bytes = std::as_bytes(data);
            const BufferInitialData initial{bytes.data(), bytes.size()};
            return device.CreateBuffer({bytes.size(), usage, "Sparse VT sample proof"}, &initial);
        };
        std::vector<std::uint32_t> legacyWords(descriptors.begin(), descriptors.end());
        legacyWords[1] &= 0x3fffffffu;
        legacyWords.insert(legacyWords.end(), raw.begin(), raw.end());
        auto legacy = buffer(std::span(legacyWords), BufferUsage::Storage);
        constexpr std::uint32_t width = 9 * 72, height = 3 * 72;
        std::vector<std::uint32_t> pixels(width * height);
        for (std::uint32_t y = 0; y < height; ++y)
            for (std::uint32_t x = 0; x < width; ++x)
                pixels[y * width + x] = 0xff000000u | ((x * 37u) & 255u) | (((y * 23u) & 255u) << 8u);
        const TextureInitialData imageData{pixels.data(), pixels.size() * 4, width * 4};
        auto atlas = device.CreateTexture({.m_Width = width, .m_Height = height, .m_Format = Format::R8G8B8A8Unorm,
            .m_Usage = TextureUsage::ShaderResource, .m_DebugName = "Sparse VT atlas"}, &imageData);
        constexpr std::uint32_t blue = 0xffff0000u;
        const TextureInitialData tailData{&blue, 4, 4};
        auto tail = device.CreateTexture({.m_Format = Format::R8G8B8A8Unorm, .m_Usage = TextureUsage::ShaderResource,
            .m_DebugName = "Sparse VT tail"}, &tailData);
        auto target = device.CreateTexture({.m_Width = 128, .m_Height = 64, .m_Format = Format::R8G8B8A8Unorm,
            .m_Usage = TextureUsage::RenderTarget, .m_DebugName = "Sparse VT result"});
        auto sampler = device.CreateSampler({.m_Filter = SamplerFilter::Linear});
        const std::array<std::uint32_t, 6> indices{0, 1, 2, 2, 1, 3};
        auto ib = buffer(std::span(indices), BufferUsage::Index);
        auto commands = device.CreateCommandList();
        for (const float scale : {.12f, .55f, 1.3f, .81f})
        {
            // A nearly diagonal footprint exercises the off-axis term of J^T J.
            const float shear = scale == .81f ? .467f : 0.f;
            const float u = -.07f, v = .02f;
            const std::array vertices{
                PackedStaticMeshVertex{{-1,-1,.5f}, {u,v}, {0,0,1}},
                PackedStaticMeshVertex{{-1, 1,.5f}, {u+shear,v+scale*.5f}, {0,0,1}},
                PackedStaticMeshVertex{{ 1,-1,.5f}, {u+scale,v+.04f}, {0,0,1}},
                PackedStaticMeshVertex{{ 1, 1,.5f}, {u+scale+shear,v+.04f+scale*.5f}, {0,0,1}}};
            auto vb = buffer(std::span(vertices), BufferUsage::Vertex);
            const auto sample = [&](IRHIBuffer& table) {
                std::vector<std::uint32_t> flags(raw.size());
                auto feedback = buffer(std::span(flags), BufferUsage::Storage);
                auto host = device.CreateBuffer({flags.size() * 4, BufferUsage::HostRead, "Sparse VT requests"});
                MaterialBinding material{.m_BaseColor = {tail->GetDefaultShaderResourceView(), sampler.Get()},
                    .m_Flags = MaterialBindingFlags::HasAlbedoTexture, .m_bDoubleSided = true};
                material.m_VirtualTextures[0] = {atlas->GetDefaultShaderResourceView(), &table, feedback.Get()};
                commands->Begin();
                commands->Transition({&table, table.GetCurrentAccess(), ResourceAccess::ShaderResource});
                commands->Transition({feedback.Get(), feedback->GetCurrentAccess(), ResourceAccess::UnorderedAccess});
                commands->BeginTextureRenderPass({.m_ColorTarget = target.Get(), .m_DepthAttachment = {.m_bEnabled = true}});
                commands->SetMeshUniformData({});
                commands->SetMaterialBinding(material);
                commands->DrawMesh({.m_VertexBuffer = vb.Get(), .m_IndexBuffer = ib.Get(),
                    .m_VertexStrideInBytes = sizeof(PackedStaticMeshVertex), .m_VertexCount = 4, .m_IndexCount = 6});
                commands->EndTextureRenderPass();
                commands->Transition({feedback.Get(), ResourceAccess::UnorderedAccess, ResourceAccess::CopySource});
                commands->CopyBuffer(*feedback, 0, *host, 0, flags.size() * 4);
                commands->End();
                const auto fence = device.GetGraphicsQueue().Execute(*commands);
                device.GetGraphicsQueue().WaitForIdle();
                Require(host->ReadBytes(fence, 0, std::as_writable_bytes(std::span(flags))), "sparse VT feedback readback");
                return std::pair{D3D12::ReadbackTexturePixels(*target).m_Pixels, flags};
            };
            const auto baseline = sample(*legacy);
            Require(std::ranges::count_if(baseline.second, [](auto f) { return f != 0; }) >= 2,
                "sparse UV footprint did not request multiple pages");
            Require(baseline == sample(resolved), "resolved trilinear samples or feedback bits differ from the mip walk");
        }
    }

    void CheckVirtualTextureAncestorTable(IRHIDevice& device, bool principalAxis)
    {
        constexpr std::uint32_t levels = 4, atlasColumns = 9;
        std::array<std::uint32_t, levels> offsets{};
        std::vector<std::uint32_t> words{levels, atlasColumns | 0xc0000000u | (principalAxis ? 0x20000000u : 0u)};
        std::uint32_t pages = 0;
        for (std::uint32_t mip = 0; mip < levels; ++mip)
        {
            const auto width = 1024u >> mip, height = 256u >> mip;
            const auto columns = (width + 63) / 64;
            words.insert(words.end(), {width, height, pages, columns});
            offsets[mip] = pages;
            pages += columns * ((height + 63) / 64);
        }
        const auto header = words.size();
        words.resize(header + 3 * pages);
        std::span raw{words.data() + header + 2 * pages, pages};
        raw[0] = 1;
        raw[offsets[1] + 2] = 19;
        raw[offsets[2] + 1] = 5;
        raw[offsets[3]] = 9;
        const auto bytes = std::as_bytes(std::span(words));
        const BufferInitialData initial{bytes.data(), bytes.size()};
        auto table = device.CreateBuffer({bytes.size(), BufferUsage::Storage, "VT ancestor test table"}, &initial);
        auto readback = device.CreateBuffer({pages * 8ull, BufferUsage::HostRead, "VT ancestor readback"});
        const auto code = LoadBuiltinShaderBytecode(BuiltinShader::VirtualTextureResolveCompute);
        auto resolve = device.CreateComputePipeline({{std::as_bytes(std::span(code))}, "VT ancestor proof"});
        Require(table && readback && resolve, "could not initialize VT ancestor proof");
        auto commands = device.CreateCommandList();
        for (bool replace : {false, true})
        {
            commands->Begin();
            if (replace)
            {
                // Descendants must drop an evicted ancestor and see the newly published finer page immediately.
                raw[offsets[3]] = 0;
                raw[offsets[1] + 1] = 9;
                commands->Transition({table.Get(), table->GetCurrentAccess(), ResourceAccess::CopyDest});
                commands->UploadBufferRange(*table, (header + 2 * pages) * 4, std::as_bytes(raw));
            }
            commands->Transition({table.Get(), table->GetCurrentAccess(), ResourceAccess::UnorderedAccess});
            const std::array bindings{ShaderBinding{.m_Name = "PageTable", .m_Buffer = table.Get()}};
            commands->Dispatch({resolve.Get(), bindings, (pages + 63) / 64, 1, 1});
            commands->Transition({table.Get(), ResourceAccess::UnorderedAccess, ResourceAccess::CopySource});
            commands->CopyBuffer(*table, header * 4, *readback, 0, pages * 8ull);
            commands->End();
            const auto fence = device.GetGraphicsQueue().Execute(*commands);
            device.GetGraphicsQueue().WaitForIdle();
            std::vector<std::uint32_t> actual(2 * pages);
            Require(readback->ReadBytes(fence, 0, std::as_writable_bytes(std::span(actual))), "VT ancestor readback failed");
            for (std::uint32_t mip = 0; mip < levels; ++mip)
            {
                const auto cols = (size_t(1024 >> mip) + 63) / 64, rows = (size_t(256 >> mip) + 63) / 64;
                for (std::size_t y = 0; y < rows; ++y)
                    for (std::size_t x = 0; x < cols; ++x)
                        for (std::uint32_t next : {0u, 1u})
                        {
                            std::uint32_t expected = 0;
                            for (auto selected = mip + next; selected < levels; ++selected)
                            {
                                const auto shift = selected - mip;
                                const auto page = offsets[selected] + (y >> shift) * ((size_t(1024 >> selected) + 63) / 64) + (x >> shift);
                                if (!raw[page]) continue;
                                const auto slot = raw[page] - 1;
                                expected = 0x80000000u | (selected << 16u) | ((slot / atlasColumns) << 8u) | (slot % atlasColumns);
                                break;
                            }
                            Require(actual[2 * (offsets[mip] + y * cols + x) + next] == expected, "VT mapping differs from nearest resident ancestor");
                        }
            }
            CheckSparseVirtualTextureSamples(device, *table, std::span(words).first(header), raw);
        }
    }

    void CheckCurrentFrameCoverage(IRHIDevice& device)
    {
        // Odd extents exercise the two incomplete edge tiles. Eight synthetic
        // bounds sample near clipping, depth equality, a one-pixel hole and
        // completely hidden geometry at both hierarchy levels.
        constexpr std::uint32_t width = 131, height = 73, count = 8;
        std::vector<std::uint32_t> pixels(width * height, 0xff333333u);
        pixels[36 * width + 65] = 0xffffffffu;
        const TextureInitialData initial{pixels.data(), pixels.size() * 4, width * 4};
        auto depth = device.CreateTexture({.m_Width = width, .m_Height = height,
            .m_Format = Format::R8G8B8A8Unorm, .m_Usage = TextureUsage::ShaderResource,
            .m_DebugName = "Camera test depth in red"}, &initial);
        const auto data = [&](auto& values) {
            const auto bytes = std::as_bytes(std::span(values));
            const BufferInitialData input{bytes.data(), bytes.size()};
            return device.CreateBuffer({bytes.size(), BufferUsage::Storage, "VG coverage input"}, &input);
        };
        const auto pipeline = [&](BuiltinShader shader) {
            const auto code = LoadBuiltinShaderBytecode(shader);
            return device.CreateComputePipeline({{std::as_bytes(std::span(code))}, "VG coverage test"});
        };
        auto reduce = pipeline(BuiltinShader::CoverageDepthCompute);
        auto test = pipeline(BuiltinShader::GeometryCoverageCompute);
        auto hierarchy = device.CreateBuffer({(33 * 19 + 5 * 3) * 4, BufferUsage::Storage, "Visibility hierarchy"});
        struct View
        {
            float matrix[16]{1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
            float viewport[4]{width,height,1,0};
            std::uint32_t range[4]{0,count,0,count};
        } constants;
        static_assert(sizeof(constants) == 96);
        std::array<float, count * 24> bounds{};
        const auto box = [&](std::size_t i, float x, float y, float radius, float z) {
            auto* p = bounds.data() + i * 24;
            p[0] = x-radius; p[1] = y-radius; p[2] = z;
            p[4] = x+radius; p[5] = y+radius; p[6] = z + .03f;
        };
        box(0, -.6f, .5f, .02f, .7f);
        box(1, 0.f, 0.f, .02f, .9f);
        box(2, .6f, .5f, .05f, .2f);
        box(3, .6f, -.5f, .21f, .08f);
        box(4, -.61f, .39f, .28f, .86f);
        box(5, .995f, -.99f, .013f, .8f);
        box(6, -.59f, .4f, .03f, -.001f);
        box(7, 0.f, 0.f, .52f, .7f);
        constexpr std::array hidden{true,false,false,false,true,true,false,false};
        std::array<std::uint32_t, count> ids{}, flags{};
        std::array<std::uint32_t, count * 10> args{};
        for (std::uint32_t i = 0; i < count; ++i)
        {
            ids[i] = i;
            flags[i] = 0x0316020bu;
            for (const auto at : {i, i + count})
            {
                args[5 * at] = 12u;
                args[5 * at + 1] = 1;
                args[5 * at + 2] = 73;
            }
        }
        auto clusters = data(bounds), candidates = data(ids), feedback = data(flags), draws = data(args);
        auto host = device.CreateBuffer({sizeof(args)+sizeof(flags), BufferUsage::HostRead, "VG coverage result"});
        Require(depth && hierarchy && reduce && test && clusters && candidates && feedback && draws && host,
                "could not create coverage fixture");
        auto commands = device.CreateCommandList();
        commands->Begin();
        commands->Transition({depth.Get(),depth->GetCurrentAccess(),ResourceAccess::ShaderResource});
        commands->Transition({hierarchy.Get(),hierarchy->GetCurrentAccess(),ResourceAccess::UnorderedAccess});
        const std::array build{ShaderBinding{.m_Name = "CameraDepth", .m_Texture = depth.Get()},
            ShaderBinding{.m_Name = "FarDepth", .m_Buffer = hierarchy.Get()}};
        commands->Dispatch({reduce.Get(), build, 5,3,1});
        commands->Transition({hierarchy.Get(),ResourceAccess::UnorderedAccess,ResourceAccess::ShaderResource});
        for (auto* b : {clusters.Get(), candidates.Get()})
            commands->Transition({b,b->GetCurrentAccess(),ResourceAccess::ShaderResource});
        for (auto* b : {feedback.Get(), draws.Get()})
            commands->Transition({b,b->GetCurrentAccess(),ResourceAccess::UnorderedAccess});
        const std::array query{
            ShaderBinding{.m_Name = "GeometryView", .m_Constants = std::as_bytes(std::span(&constants,1))},
            ShaderBinding{.m_Name = "Clusters", .m_Buffer = clusters.Get()},
            ShaderBinding{.m_Name = "Candidates", .m_Buffer = candidates.Get()},
            ShaderBinding{.m_Name = "FarDepth", .m_Buffer = hierarchy.Get()},
            ShaderBinding{.m_Name = "DrawArgs", .m_Buffer = draws.Get()},
            ShaderBinding{.m_Name = "Feedback", .m_Buffer = feedback.Get()}};
        commands->Dispatch({test.Get(), query, 1,1,1});
        for (auto* b : {feedback.Get(), draws.Get()})
            commands->Transition({b,ResourceAccess::UnorderedAccess,ResourceAccess::CopySource});
        commands->CopyBuffer(*feedback,0,*host,0,sizeof(flags));
        commands->CopyBuffer(*draws,0,*host,sizeof(flags),sizeof(args));
        commands->End();
        const auto fence=device.GetGraphicsQueue().Execute(*commands);
        device.GetGraphicsQueue().WaitForIdle();
        Require(host->ReadBytes(fence,0,std::as_writable_bytes(std::span(flags))) &&
            host->ReadBytes(fence,sizeof(flags),std::as_writable_bytes(std::span(args))), "coverage readback failed");
        for (std::uint32_t i=0; i<count; ++i)
        {
            Require(flags[i] == (0x0316020bu | (hidden[i] ? 0x80000000u : 0)), "coverage flag lost or incorrect");
            for (const auto at : {i,i+count})
                Require(args[5*at] == (hidden[i] ? 0u : 12u) && args[5*at+1] == (hidden[i] ? 0u : 1u) &&
                    args[5*at+2] == 73, "coverage corrupted an indirect argument");
        }
    }

    class ProofAssets final : public IRenderAssetResolver
    {
    public:
        ProofAssets(const std::filesystem::path& output)
        {
            m_FullMesh = MakeShared<StaticMeshAsset>(Ant::Tests::VirtualGrid());
            m_FullTexture = MakeShared<TextureAsset>(TexturePixelFormat::R8G8B8A8Srgb,
                std::vector<TextureMip>{Ant::Tests::PatternMip(128, 128, 250, 10),
                    Ant::Tests::PatternMip(64, 64, 35, 230)});
            m_Material = MakeShared<MaterialAsset>(Ant::Math::LinearColor(1, 1, 1, 1),
                AssetReference{}, AssetHandle{2, 1});
            const auto mesh = SaveAntMesh(*m_FullMesh);
            Require(mesh.HasValue(), "source grid did not serialize");
            auto geometry = BuildVirtualAsset(AssetType::StaticMesh, mesh.GetValue());
            auto texture = BuildVirtualAsset(AssetType::Texture, SaveAntTexture(*m_FullTexture));
            Require(geometry.HasValue() && texture.HasValue(), "virtual fixture cook failed");
            m_Geometry = WriteAndOpen(output / "Proof.Mesh.antvpages", AssetType::StaticMesh, geometry.GetValue());
            m_Texture = WriteAndOpen(output / "Proof.Texture.antvpages", AssetType::Texture, texture.GetValue());
            std::istringstream coarse(geometry.GetValue().m_Fallback);
            const auto coarseMesh = LoadAntMesh(coarse);
            auto coarseTexture = LoadAntTexture(texture.GetValue().m_Fallback);
            Require(coarseMesh.IsValid() && coarseTexture.HasValue(), "virtual fixture fallbacks failed");
            m_CoarseMesh = MakeShared<StaticMeshAsset>(coarseMesh.GetAsset());
            m_CoarseTexture = MakeShared<TextureAsset>(std::move(coarseTexture.GetValue()));
            auto coverage = Ant::Tests::PatternMip(128, 128, 230, 10);
            for (std::uint32_t y = 0; y < coverage.m_Height; ++y)
                for (std::uint32_t x = 0; x < coverage.m_Width; ++x)
                    if ((x / 16) % 2u == 0)
                        coverage.m_Pixels[4 * (y * coverage.m_Width + x) + 3] = 0;
            m_FullCoverage = MakeShared<TextureAsset>(TexturePixelFormat::R8G8B8A8Srgb,
                std::vector<TextureMip>{std::move(coverage), Ant::Tests::PatternMip(64, 64, 230, 10)});
            const auto coverageCook = BuildVirtualAsset(AssetType::Texture, SaveAntTexture(*m_FullCoverage));
            Require(coverageCook.HasValue(), "virtual MASK texture cook failed");
            m_Coverage = WriteAndOpen(output / "Proof.Mask.antvpages", AssetType::Texture, coverageCook.GetValue());
            auto coverageTail = LoadAntTexture(coverageCook.GetValue().m_Fallback);
            Require(coverageTail.HasValue(), "MASK mip tail decode failed");
            m_CoarseCoverage = MakeShared<TextureAsset>(std::move(coverageTail.GetValue()));
            m_Masked = MakeShared<MaterialAsset>(Ant::Math::LinearColor(1, 1, 1, 1),
                AssetReference{}, AssetHandle{2, 1}, "Masked strips",
                MaterialSurfaceParameters{.m_bAlphaMasked = true, .m_bDoubleSided = true});
            m_Receiver = MakeShared<StaticMeshAsset>(std::vector<StaticMeshVertex>{
                {{-1, -1, 0}, {}, {0, 0, -1}}, {{-1, 1, 0}, {}, {0, 0, -1}},
                {{1, 1, 0}, {}, {0, 0, -1}}, {{1, -1, 0}, {}, {0, 0, -1}}},
                std::vector<std::uint32_t>{0, 1, 2, 0, 2, 3});
            m_SectionMesh = MakeShared<StaticMeshAsset>(m_Receiver->GetVertices(), m_Receiver->GetIndices(),
                std::vector<StaticMeshSection>{{0, 3, AssetReference("asset://Game/Materials/Section.antmat")},
                    {3, 3, {}}});
        }

        SharedPtr<StaticMeshAsset> ResolveStaticMesh(AssetHandle handle) const noexcept override
        {
            return handle == AssetHandle(0, 1) ? (m_bReference ? m_FullMesh : m_CoarseMesh) :
                handle == AssetHandle(3, 1) ? m_Receiver :
                handle == AssetHandle(4, 1) ? m_SectionMesh : nullptr;
        }

        AssetHandle ResolveMeshSectionMaterial(AssetHandle handle, std::size_t section) const noexcept override
        {
            return handle == AssetHandle(4, 1) && section == 0 ? AssetHandle{1, 1} : AssetHandle{};
        }

        SharedPtr<MaterialAsset> ResolveMaterial(AssetHandle handle) const noexcept override
        {
            return handle == AssetHandle(1, 1) ? (m_bMask ? m_Masked : m_Material) : nullptr;
        }

        SharedPtr<TextureAsset> ResolveTexture(AssetHandle handle) const noexcept override
        {
            if (handle != AssetHandle(2, 1))
                return nullptr;
            return m_bMask ? (m_bReference ? m_FullCoverage : m_CoarseCoverage) :
                m_bReference ? m_FullTexture : m_CoarseTexture;
        }

        SharedPtr<const VirtualAssetIndex> ResolveVirtualAsset(AssetHandle handle) const noexcept override
        {
            return m_bReference ? nullptr : handle == AssetHandle(0, 1) ? m_Geometry :
                handle == AssetHandle(2, 1) ? (m_bMask ? m_Coverage : m_Texture) : nullptr;
        }

        std::uint64_t GetMutationRevision() const noexcept override
        {
            return 1 + (m_bReference ? 1u : 0u) + (m_bMask ? 2u : 0u) + m_ReimportRevision;
        }

        static SharedPtr<const VirtualAssetIndex> WriteAndOpen(
            const std::filesystem::path& path, AssetType type, const VirtualAssetBuild& build)
        {
            {
                std::ofstream output(path, std::ios::binary);
                output.write(build.m_Pages.data(), static_cast<std::streamsize>(build.m_Pages.size()));
                Require(output.good(), "virtual fixture page write failed");
            }
            auto parsed = LoadVirtualAssetIndex(type, build.m_Index, path);
            Require(parsed.HasValue(), "virtual fixture index could not open");
            return MakeShared<const VirtualAssetIndex>(std::move(parsed.GetValue()));
        }

        bool m_bReference = false;
        bool m_bMask = false;
        SharedPtr<StaticMeshAsset> m_FullMesh, m_CoarseMesh;
        SharedPtr<StaticMeshAsset> m_Receiver, m_SectionMesh;
        SharedPtr<TextureAsset> m_FullTexture, m_CoarseTexture;
        SharedPtr<TextureAsset> m_FullCoverage, m_CoarseCoverage;
        SharedPtr<MaterialAsset> m_Material, m_Masked;
        SharedPtr<const VirtualAssetIndex> m_Geometry, m_Texture, m_Coverage;
        std::uint64_t m_ReimportRevision = 0;
    };

    class PagePressureAssets final : public IRenderAssetResolver
    {
    public:
        PagePressureAssets(const ProofAssets& assets, const std::filesystem::path& output)
            : m_Mesh(assets.m_CoarseMesh), m_Geometry(assets.m_Geometry)
        {
            const std::array formats{TexturePixelFormat::R8G8B8A8Srgb, TexturePixelFormat::R8G8B8A8Unorm};
            const std::array names{"PagePressure.Srgb.antvpages", "PagePressure.Linear.antvpages"};
            for (std::size_t i = 0; i < formats.size(); ++i)
            {
                const TextureAsset source(formats[i],
                    {Ant::Tests::PatternMip(768, 768, 245, 92)});
                const auto cooked = BuildVirtualAsset(AssetType::Texture, SaveAntTexture(source));
                Require(cooked.HasValue(), "page pressure fixture cook failed");
                m_TexturePages[i] = ProofAssets::WriteAndOpen(output / names[i], AssetType::Texture,
                    cooked.GetValue());
                auto tail = LoadAntTexture(cooked.GetValue().m_Fallback);
                Require(tail.HasValue(), "page pressure fallback texture did not decode");
                m_Textures[i] = MakeShared<TextureAsset>(std::move(tail.GetValue()));
            }
            const auto color = Ant::Math::LinearColor(1, 1, 1, 1);
            m_Material = MakeShared<MaterialAsset>(color, AssetReference{}, AssetHandle{2, 1});
            m_MixedMaterial = MakeShared<MaterialAsset>(color, AssetReference{}, AssetHandle{2, 1});
            m_MixedMaterial->SetLoadedTextureHandle(MaterialTextureSlot::Orm, {3, 1});
        }

        SharedPtr<StaticMeshAsset> ResolveStaticMesh(AssetHandle handle) const noexcept override
        {
            return handle == AssetHandle(0, 1) ? m_Mesh : nullptr;
        }

        SharedPtr<MaterialAsset> ResolveMaterial(AssetHandle handle) const noexcept override
        {
            return handle == AssetHandle(1, 1) ? (m_bMixed ? m_MixedMaterial : m_Material) : nullptr;
        }

        SharedPtr<TextureAsset> ResolveTexture(AssetHandle handle) const noexcept override
        {
            return handle == AssetHandle(2, 1) ? m_Textures[0] :
                handle == AssetHandle(3, 1) ? m_Textures[1] : nullptr;
        }

        SharedPtr<const VirtualAssetIndex> ResolveVirtualAsset(AssetHandle handle) const noexcept override
        {
            return handle == AssetHandle(2, 1) ? m_TexturePages[0] :
                handle == AssetHandle(3, 1) ? m_TexturePages[1] :
                handle == AssetHandle(0, 1) && m_bMixed ? m_Geometry : nullptr;
        }

        std::uint64_t GetMutationRevision() const noexcept override { return m_bMixed ? 2 : 1; }

        bool m_bMixed = false;

    private:
        SharedPtr<StaticMeshAsset> m_Mesh;
        SharedPtr<const VirtualAssetIndex> m_Geometry;
        std::array<SharedPtr<const VirtualAssetIndex>, 2> m_TexturePages;
        std::array<SharedPtr<TextureAsset>, 2> m_Textures;
        SharedPtr<MaterialAsset> m_Material, m_MixedMaterial;
    };

    void CheckPageFairness(IRHIDevice& device, const ProofAssets& assets, const std::filesystem::path& output)
    {
        constexpr std::uint32_t extent = 896;
        constexpr std::uint64_t sharedQueueCapacity = 96;
        PagePressureAssets pressure(assets, output);
        Scene::World world;
        auto& mesh = world.ResolveActor(world.SpawnActor("Page pressure grid"))->AddComponent<Scene::StaticMeshComponent>();
        mesh.SetLoadedStaticMeshHandle({0, 1});
        mesh.SetLoadedMaterialHandle({1, 1});
        mesh.SetRelativeTransform({{0, 0, .5}, Ant::Math::Quaternion::Identity(), {.95, .95, .95}});
        auto commands = device.CreateCommandList();
        auto target = device.CreateTexture({.m_Width = extent, .m_Height = extent, .m_Format = Format::B8G8R8A8Unorm,
            .m_Usage = TextureUsage::RenderTarget | TextureUsage::ShaderResource, .m_DebugName = "PagePressure.Color"});
        VirtualRenderingOptions options;
        options.m_TexturePoolPages = 2;
        options.m_GeometryPoolPages = 32;
        options.m_GeometryPixelError = 0;
        options.m_UploadBytesPerFrame = 2 * 1024 * 1024;
        SceneRenderer renderer;
        renderer.SetAssetManager(&pressure);
        renderer.SetVirtualRenderingOptions(options);
        Require(renderer.Build(device, world), "page pressure renderer setup failed");
        const RenderCamera camera;
        std::array<std::uint64_t, 3> uploaded{}, readyPeak{}, pendingPeak{};
        std::uint64_t queuePeak = 0;
        const auto frame = [&]() -> VirtualRenderingStats {
            Require(renderer.SyncWorld(device, world), "page pressure scene sync failed");
            RenderGraphBuilder graph("Proof.PagePressure");
            SceneBasePassGraphDesc pass;
            pass.m_ColorTarget = graph.ImportTexture({.m_Texture = target.Get(), .m_FinalAccess = ResourceAccess::ShaderResource});
            pass.m_DepthAttachment.m_bEnabled = true;
            pass.m_Viewport = ViewportDesc(extent, extent);
            pass.m_ViewOverride = &camera;
            renderer.AddBasePass(graph, pass);
            commands->Begin();
            graph.Execute(device, *commands);
            commands->End();
            device.GetGraphicsQueue().Execute(*commands);
            device.GetGraphicsQueue().WaitForIdle();
            if (const auto validation = device.CheckValidationErrors(); !validation)
                throw std::runtime_error(validation.GetError());
            const auto stats = renderer.GetVirtualRenderingStats();
            std::uint64_t pending = 0;
            for (std::size_t pool = 0; pool < stats.m_PagePools.size(); ++pool)
            {
                const auto& sample = stats.m_PagePools[pool];
                uploaded[pool] += sample.m_UploadedBytes;
                pendingPeak[pool] = std::max(pendingPeak[pool], sample.m_PendingReads);
                readyPeak[pool] = std::max(readyPeak[pool], sample.m_ReadyPages);
                pending += sample.m_PendingReads + sample.m_ReadyPages;
                Require(sample.m_ResidentPages <= (pool < 2 ? options.m_TexturePoolPages : options.m_GeometryPoolPages),
                    "page pressure exceeded a physical page pool");
            }
            queuePeak = std::max(queuePeak, pending);
            Require(pending <= sharedQueueCapacity &&
                stats.m_TextureUploadedBytes + stats.m_GeometryUploadedBytes <= options.m_UploadBytesPerFrame &&
                stats.m_StreamFailedPages == 0,
                "page pressure exceeded a shared budget or failed its range read");
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            return stats;
        };

        VirtualRenderingStats stats;
        for (unsigned attempt = 0; attempt < 30; ++attempt)
        {
            stats = frame();
            if (stats.m_PagePools[1].m_ReadyPages == sharedQueueCapacity)
                break;
        }
        Require(stats.m_TextureMissingPages > sharedQueueCapacity &&
            stats.m_PagePools[1].m_ReadyPages == sharedQueueCapacity &&
            stats.m_PagePools[1].m_ResidentPages == options.m_TexturePoolPages &&
            stats.m_PagePools[0].m_ReadRequests == 0 && stats.m_PagePools[2].m_ReadRequests == 0,
            "one oversubscribed sRGB pool could not borrow the idle shared queue");

        // Introduce two competing pools without moving the view or invalidating the sRGB texture.
        pressure.m_bMixed = true;
        std::uint64_t fallbackClusters = 0;
        unsigned consecutiveDetailed = 0;
        for (unsigned attempt = 0; attempt < 40; ++attempt)
        {
            stats = frame();
            fallbackClusters = std::max(fallbackClusters, stats.m_GeometryFallbackClusters);
            if (stats.m_TextureMissingPages > sharedQueueCapacity &&
                stats.m_PagePools[0].m_ResidentPages == options.m_TexturePoolPages &&
                stats.m_PagePools[1].m_ResidentPages == options.m_TexturePoolPages &&
                stats.m_GeometrySelectedTriangles == assets.m_FullMesh->GetIndexCount() / 3 &&
                stats.m_GeometryFallbackClusters == 0)
                ++consecutiveDetailed;
            else
                consecutiveDetailed = 0;
            if (consecutiveDetailed >= 8)
                break;
        }
        Require(consecutiveDetailed >= 8 && fallbackClusters > 0 &&
            stats.m_PagePools[1].m_ReclaimedReadyPages > 0 &&
            std::ranges::all_of(uploaded, [](auto bytes) { return bytes > 0; }),
            "fixed-view texture pressure prevented independent pool and detailed geometry progress");
        std::cout << "VirtualPageFairnessProof {\"peakQueue\":" << queuePeak << ",\"srgbReclaimed\":"
                  << stats.m_PagePools[1].m_ReclaimedReadyPages << ",\"pendingPeak\":[" << pendingPeak[0] << ','
                  << pendingPeak[1] << ',' << pendingPeak[2] << "],\"readyPeak\":[" << readyPeak[0] << ','
                  << readyPeak[1] << ',' << readyPeak[2] << "],\"poolUploadedBytes\":[" << uploaded[0] << ','
                  << uploaded[1] << ',' << uploaded[2] << "],\"missingTexturePages\":" << stats.m_TextureMissingPages
                  << ",\"originalFallbackClusters\":" << fallbackClusters << ",\"geometryFallbackClusters\":"
                  << stats.m_GeometryFallbackClusters << ",\"detailedFrames\":" << consecutiveDetailed << "}\n";
    }

    void CheckVirtualProxyPayload(IRHIDevice& device, ProofAssets& assets)
    {
        Scene::World world;
        SceneRenderer renderer;
        renderer.SetAssetManager(&assets);
        const auto make = [&](const char* name, AssetHandle geometry, AssetHandle material) {
            const auto actor = world.SpawnActor(name);
            auto& mesh = world.ResolveActor(actor)->AddComponent<Scene::StaticMeshComponent>();
            mesh.SetLoadedStaticMeshHandle(geometry);
            mesh.SetLoadedMaterialHandle(material);
            mesh.SetRelativeLocation({0, 0, .5});
            return actor;
        };
        const auto ordinary = make("Ordinary proxy", {3, 1}, {});
        const auto tagged = make("Virtual geometry and default material", {0, 1}, {1, 1});
        const auto section = make("Virtual texture in one section", {4, 1}, {});
        Require(renderer.Build(device, world), "mixed proxy fixture did not build");
        VisiblePrimitiveList visible;
        const auto proxy = [&](Scene::ActorHandle actor) -> const RenderPrimitive& {
            renderer.QueryVisibility(Ant::Math::Matrix4x4::Identity(), visible);
            for (const auto id : visible.m_Ids)
                if (const auto* found = renderer.ResolveProxy(id); found && found->m_Key.m_Actor == actor)
                    return *found;
            throw std::runtime_error("mixed proxy fixture lost a visible primitive");
        };
        const auto* taggedData = proxy(tagged).GetVirtualData();
        const auto* sectionData = proxy(section).GetVirtualData();
        Require(!proxy(ordinary).GetVirtualData() && taggedData && taggedData->m_Geometry &&
            taggedData->m_Textures.front() && taggedData->m_SectionTextures.empty() &&
            sectionData && !sectionData->m_Geometry && sectionData->m_SectionTextures.size() == 1 &&
            proxy(section).GetSectionVirtualTextures(0).front() && !proxy(section).GetSectionVirtualTextures(1).front(),
            "virtual proxy payload did not match the tagged geometry and sparse sections");
        const auto sectionBytes = sectionData->GetPayloadBytes();
        const auto mixedBytes = 3 * sizeof(RenderPrimitive) + taggedData->GetPayloadBytes() + sectionBytes;
        Require(renderer.GetLastSyncStats().m_ProxyPayloadBytes == mixedBytes,
            "mixed proxy payload omitted its virtual object or section capacity");
        world.ResolveActor(section)->ForEachComponent([](Scene::ActorComponent& component) {
            if (auto* mesh = dynamic_cast<Scene::StaticMeshComponent*>(&component))
                mesh->SetRelativeLocation({.1, 0, .5});
        });
        Require(renderer.SyncWorld(device, world) && proxy(section).GetVirtualData() == sectionData &&
            renderer.GetLastSyncStats().m_ProxyPayloadBytes == mixedBytes,
            "steady virtual section sync replaced or grew its sidecar");

        const auto previousIndex = assets.m_Geometry;
        assets.m_Geometry = MakeShared<const VirtualAssetIndex>(*previousIndex);
        ++assets.m_ReimportRevision;
        Require(renderer.SyncWorld(device, world) && proxy(tagged).GetVirtualData() == taggedData &&
            proxy(tagged).GetVirtualGeometry() == assets.m_Geometry,
            "reimport did not replace the virtual index inside the existing payload");
        assets.m_bReference = true;
        Require(renderer.SyncWorld(device, world) && !proxy(tagged).GetVirtualData() &&
            !proxy(section).GetVirtualData() && renderer.GetLastSyncStats().m_ProxyPayloadBytes == 3 * sizeof(RenderPrimitive),
            "clearing the tags retained dedicated proxy bytes");
        assets.m_bReference = false;
        Require(renderer.SyncWorld(device, world) && world.DestroyActor(tagged) && renderer.SyncWorld(device, world) &&
            renderer.GetLastSyncStats().m_ProxyPayloadBytes == 2 * sizeof(RenderPrimitive) + sectionBytes,
            "removing the tagged primitive retained its sidecar bytes");
        assets.m_Geometry = previousIndex;
        ++assets.m_ReimportRevision;
        std::cout << "VirtualProxyPayloadProof {\"ordinaryBytes\":" << sizeof(RenderPrimitive)
                  << ",\"mixedBytes\":" << mixedBytes << ",\"sparseSectionBytes\":" << sectionBytes << "}\n";
    }

    double Error(const D3D12::D3D12TextureReadback& a, const D3D12::D3D12TextureReadback& b,
        unsigned firstX = 52, unsigned lastX = 204, unsigned firstY = 52, unsigned lastY = 204)
    {
        std::uint64_t difference = 0;
        for (unsigned y = firstY; y < lastY; ++y)
            for (unsigned x = firstX; x < lastX; ++x)
                for (unsigned c = 0; c < 3; ++c)
                    difference += std::abs(static_cast<int>(a.m_Pixels.at(a.m_RowPitchInBytes * y + 4 * x + c)) -
                        b.m_Pixels.at(b.m_RowPitchInBytes * y + 4 * x + c));
        return static_cast<double>(difference) / (3 * (lastX - firstX) * (lastY - firstY));
    }

    std::uint8_t Red(const D3D12::D3D12TextureReadback& image)
    {
        return image.m_Pixels.at(image.m_RowPitchInBytes * (Size / 2) + 4 * (Size / 2) + 2);
    }

    void CheckNonadjacentGroupDraws(IRHIDevice& device)
    {
        struct Assets final : IRenderAssetResolver
        {
            SharedPtr<StaticMeshAsset> m_Mesh;
            SharedPtr<MaterialAsset> m_Material = MakeShared<MaterialAsset>();
            SharedPtr<const VirtualAssetIndex> m_Geometry;
            SharedPtr<StaticMeshAsset> ResolveStaticMesh(AssetHandle) const noexcept override { return m_Mesh; }
            SharedPtr<MaterialAsset> ResolveMaterial(AssetHandle) const noexcept override { return m_Material; }
            SharedPtr<TextureAsset> ResolveTexture(AssetHandle) const noexcept override { return {}; }
            SharedPtr<const VirtualAssetIndex> ResolveVirtualAsset(AssetHandle handle) const noexcept override
            {
                return handle == AssetHandle(10, 1) ? m_Geometry : nullptr;
            }
            std::uint64_t GetMutationRevision() const noexcept override { return 1; }
        } assets;

        VirtualAssetIndex index{.m_Type = AssetType::StaticMesh};
        std::vector<StaticMeshVertex> vertices;
        std::vector<std::uint32_t> indices;
        const auto addGroup = [&](std::uint32_t first, std::uint32_t count, std::uint32_t level,
            const std::array<std::uint32_t, 4>& corners) {
            index.m_GeometryGroups.push_back({first, count,
                static_cast<std::uint32_t>(index.m_GeometryGroupIndices.size()), 6, 0.0f, level});
            for (const auto corner : {0, 1, 2, 0, 2, 3})
                index.m_GeometryGroupIndices.push_back(corners[corner]);
        };
        const auto addHalf = [&](double x, double y, double width, double height) {
            using Ant::Math::Vector3;
            constexpr float Depth = .55f;
            const std::array points{Vector3{x, y, Depth}, Vector3{x, y + height, Depth},
                Vector3{x + width, y + height, Depth}, Vector3{x + width, y, Depth},
                Vector3{x + width / 2, y + height / 2, Depth}};
            const auto first = static_cast<std::uint32_t>(index.m_GeometryClusters.size());
            std::array<std::uint32_t, 4> corners{};
            for (std::uint32_t edge = 0; edge < corners.size(); ++edge)
            {
                corners[edge] = static_cast<std::uint32_t>(vertices.size());
                const auto next = (edge + 1) % 4;
                for (const auto point : {edge, next, 4u})
                {
                    indices.push_back(static_cast<std::uint32_t>(vertices.size()));
                    vertices.push_back({points[point], {}, {0, 0, -1}});
                }
                const auto page = static_cast<std::uint32_t>(index.m_Pages.size());
                index.m_Pages.push_back({.m_VertexCount = 3});
                index.m_GeometryClusters.push_back({
                    .m_Min = {static_cast<float>(x), static_cast<float>(y), Depth},
                    .m_Max = {static_cast<float>(x + width), static_cast<float>(y + height), Depth},
                    .m_Lods = {{page, 3, 3, 0.0f}}});
            }
            addGroup(first, 4, 1, corners);
            return corners;
        };

        constexpr unsigned Side = 64;
        constexpr unsigned ParentCount = Side * Side;
        constexpr auto Cell = 1.9 / Side;
        for (unsigned y = 0; y < Side; ++y)
            for (unsigned x = 0; x < Side; ++x)
            {
                const auto first = static_cast<std::uint32_t>(index.m_GeometryClusters.size());
                const auto left = addHalf(-.95 + x * Cell, -.95 + y * Cell, .4 * Cell, .8 * Cell);
                const auto right = addHalf(-.95 + (x + .4) * Cell, -.95 + y * Cell, .4 * Cell, .8 * Cell);
                // Each selected parent range is separated from the next by two unselected child ranges.
                addGroup(first, 8, 2, {left[0], left[1], right[2], right[3]});
            }
        assets.m_Mesh = MakeShared<StaticMeshAsset>(std::move(vertices), std::move(indices));
        assets.m_Geometry = MakeShared<const VirtualAssetIndex>(std::move(index));
        Scene::World world;
        auto& component = world.ResolveActor(world.SpawnActor("Nonadjacent VG parents"))->AddComponent<Scene::StaticMeshComponent>();
        component.SetLoadedStaticMeshHandle({10, 1});
        component.SetLoadedMaterialHandle({11, 1});
        SceneRenderer renderer;
        renderer.SetAssetManager(&assets);
        VirtualRenderingOptions options{.m_bEnableVirtualTexture = false};
        renderer.SetVirtualRenderingOptions(options);
        Require(renderer.Build(device, world), "nonadjacent VG fixture setup failed");
        auto commands = device.CreateCommandList();
        auto target = device.CreateTexture({.m_Width = Size, .m_Height = Size, .m_Format = Format::B8G8R8A8Unorm,
            .m_Usage = TextureUsage::RenderTarget | TextureUsage::ShaderResource, .m_DebugName = "VirtualGroupBatch.Color"});
        const RenderCamera camera;
        const auto frame = [&] {
            Require(renderer.SyncWorld(device, world), "nonadjacent VG fixture sync failed");
            RenderGraphBuilder graph("Proof.VirtualGroupBatch");
            SceneBasePassGraphDesc pass;
            pass.m_ColorTarget = graph.ImportTexture({.m_Texture = target.Get(), .m_FinalAccess = ResourceAccess::ShaderResource});
            pass.m_DepthAttachment.m_bEnabled = true;
            pass.m_Viewport = ViewportDesc(Size, Size);
            pass.m_ViewOverride = &camera;
            renderer.AddBasePass(graph, pass);
            commands->Begin();
            graph.Execute(device, *commands);
            commands->End();
            device.GetGraphicsQueue().Execute(*commands);
            device.GetGraphicsQueue().WaitForIdle();
            if (const auto validation = device.CheckValidationErrors(); !validation)
                throw std::runtime_error(validation.GetError());
        };

        frame();
        frame();
        const auto grouped = D3D12::ReadbackTexturePixels(*target);
        const auto stats = renderer.GetVirtualRenderingStats();
        const auto submissions = renderer.GetLastRenderStats().m_DrawCount;
        Require(stats.m_GeometrySelectedGroups == ParentCount && stats.m_GeometryCandidateClusters == 0 &&
            stats.m_GeometryGroupLodTriangles[1] == 2 * ParentCount && submissions == 1,
            "nonadjacent parent ranges did not produce one material-section submission");
        options.m_bEnableVirtualGeometry = false;
        renderer.SetVirtualRenderingOptions(options);
        frame();
        const auto reference = D3D12::ReadbackTexturePixels(*target);
        double referenceContrast = 0;
        for (unsigned y = 0; y < Size; ++y)
            for (unsigned x = 0; x < Size; ++x)
                referenceContrast += std::abs(static_cast<int>(reference.m_Pixels[y * reference.m_RowPitchInBytes + 4 * x + 2]) -
                    reference.m_Pixels[2]);
        Require(referenceContrast > Size * Size && Error(grouped, reference, 0, Size, 0, Size) < 0.02,
            "nonadjacent parent batch differs from the fallback mesh pixels");
        std::cout << "VirtualGroupBatchProof {\"parentRanges\":" << ParentCount << ",\"submissions\":"
                  << submissions << ",\"selectedTriangles\":" << stats.m_GeometrySelectedTriangles << "}\n";
    }

    void CheckGeometryTableWarmup(IRHIDevice& device, const ProofAssets& assets)
    {
        VirtualRenderingOptions options;
        options.m_bEnableVirtualTexture = false;
        options.m_GeometryPoolPages = 32;
        VirtualSceneRendering streaming(device, options);
        constexpr auto budget = 4u << 20;
        const auto geometry = MakeShared<const VirtualAssetIndex>(*assets.m_Geometry);
        Require(!streaming.PrimeGeometry(geometry, budget), "a hint created an entire geometry pool");
        const auto use = [&](const SharedPtr<const VirtualAssetIndex>& index) {
            auto view = streaming.BeginView();
            view->Use({}, {}, index, 0, Ant::Math::Matrix4x4::Identity(),
                {Ant::Math::Matrix4x4::Identity(), 256, 256, false});
        };
        use(assets.m_Geometry);
        Require(!streaming.PrimeGeometry(geometry, 1), "a geometry hint exceeded the view's remaining upload budget");
        const auto bytes = streaming.PrimeGeometry(geometry, budget);
        Require(bytes > 0 && bytes <= budget && !streaming.PrimeGeometry(geometry, budget),
            "duplicate speculative geometry table");
        const auto& stats = streaming.Stats();
        Require(stats.m_GeometryTablesPrimed == 1 && stats.m_GeometryTableWarmHits == 0 &&
            stats.m_GeometryPrimeUploadBytes == bytes && stats.m_GeometryResidentPages == 0,
            "geometry warmup touched page residency or reported an early hit");
        use(geometry);
        use(geometry);
        Require(stats.m_GeometryTableWarmHits == 1 && stats.m_GeometryTablesCreated == 0,
            "initial use should adopt the warmed table exactly once");
        // No view ever uses the cancelled hint. It must expire and be eligible again.
        const auto cancelled = MakeShared<const VirtualAssetIndex>(*assets.m_Geometry);
        Require(streaming.PrimeGeometry(cancelled, budget) == bytes, "could not prime cancellable entry");
        for (unsigned frame = 0; frame < 100; ++frame)
            (void)streaming.BeginView();
        Require(streaming.PrimeGeometry(cancelled, budget) == bytes && stats.m_GeometryTableWarmHits == 1,
            "unused geometry hint remained pinned");
        device.GetGraphicsQueue().WaitForIdle();
    }

    void CheckIndependentShadowResidency(IRHIDevice& device, const ProofAssets& assets)
    {
        using namespace Ant::Math;
        RenderScene scene;
        const auto newCaster = [&](std::uint32_t i, double x, const SharedPtr<const VirtualAssetIndex>& index) {
            auto& primitive = scene.AddPrimitive({Scene::ActorHandle{i, 1}, Scene::ComponentHandle{i, 1}});
            auto data = MakeUnique<RenderPrimitiveVirtualData>();
            data->m_Geometry = index;
            scene.SetVirtualData(primitive, std::move(data));
            primitive.m_LocalToWorld = Matrix4x4::Translation({x, 0, .5});
            primitive.m_WorldBounds = Bounds::FromBox(Box({x - 1, -1, .45}, {x + 1, 1, .55}));
            return primitive.m_Id;
        };
        const auto firstCaster = newCaster(0, -3, assets.m_Geometry);
        const auto independentAsset = MakeShared<const VirtualAssetIndex>(*assets.m_Geometry);
        const auto secondCaster = newCaster(1, 3, independentAsset);
        auto mesh = MakeShared<StaticMeshRenderResource>();
        Require(mesh->Init(device, *assets.m_CoarseMesh, "Scoped shadow caster fallback"),
            "could not initialize the scoped shadow fixture");
        const std::array receivers{
            VirtualShadowReceiver{{-4.4, -1.4, 1}, {-1.6, 1.4, 2}, 1},
            VirtualShadowReceiver{{1.6, -1.4, 1}, {4.4, 1.4, 2}, 1},
        };
        VirtualRenderingOptions options;
        options.m_bEnableVirtualTexture = false;
        options.m_GeometryPoolPages = 32;
        options.m_GeometryPixelError = 0;
        VirtualSceneRendering streaming(device, options);
        VirtualShadowMap shadows;
        auto commands = device.CreateCommandList();
        std::size_t firstCoverage = 0;
        std::size_t secondCoverage = 0;
        std::size_t refreshedSinceUpload = 0;
        std::uint64_t observedRevision = 0;
        bool sawSubmittedUpload = false;
        for (std::uint32_t step = 0; step < 80; ++step)
        {
            const auto view = streaming.BeginView();
            const auto revision = view->GetShadowResidencyRevision(*assets.m_Geometry);
            const unsigned budget = !step ? 64u : revision && !observedRevision ? 0u : 1u;
            auto light = ForwardLightUniformData::Disabled();
            light.m_Direction = {0, 0, -1};
            VirtualShadowStats stats;
            const auto shadow = shadows.Prepare(device, scene, Matrix4x4::Identity(), {},
                {-4.4, -1.4, 1}, {4.4, 1.4, 2}, receivers, {0, 0, 1}, false, 2048, 64,
                view.get(), budget, step + 1, false, light, stats);
            Require(shadow != nullptr, "scoped shadow fixture could not prepare pages");

            const auto contains = [](const VirtualShadowTile& tile, RenderPrimitiveId caster) {
                return std::ranges::find(tile.m_Casters, caster) != tile.m_Casters.end();
            };
            const auto firstUpdates = static_cast<std::size_t>(std::ranges::count_if(shadow->m_Tiles,
                [&](const auto& tile) { return contains(tile, firstCaster); }));
            const auto secondUpdates = static_cast<std::size_t>(std::ranges::count_if(shadow->m_Tiles,
                [&](const auto& tile) { return contains(tile, secondCaster); }));
            if (!step)
            {
                firstCoverage = firstUpdates;
                secondCoverage = secondUpdates;
                Require(firstCoverage > 1 && secondCoverage > 0 && stats.m_FallbackPages == 0,
                    "cold fixture did not draw both disjoint casters");
            }
            else if (revision)
            {
                if (revision != observedRevision)
                {
                    observedRevision = revision;
                    refreshedSinceUpload = 0;
                    Require(firstUpdates + stats.m_DeferredResidencyPages == firstCoverage,
                        "an upload did not queue all affected pages for bounded refresh");
                }
                refreshedSinceUpload += firstUpdates;
                Require(firstUpdates <= budget && firstUpdates == stats.m_ResidencyRefreshPages &&
                    secondUpdates == 0 && stats.m_ReusedPages >= secondCoverage &&
                    stats.m_InvalidatedPages == 0 && stats.m_FallbackPages == 0 &&
                    stats.m_PageTableUploadBytes == 0 &&
                    view->GetShadowResidencyRevision(*independentAsset) == 0,
                    "geometry residency changes withdrew verified depth or redrew unrelated shadow pages");
            }

            std::vector<VirtualDraw> virtualCasters;
            for (const auto& tile : shadow->m_Tiles)
            {
                const auto selection = VirtualGeometrySelection{tile.m_RenderToClip, tile.m_Viewport.m_Width,
                    tile.m_Viewport.m_Height, true};
                for (const auto id : tile.m_Casters)
                    virtualCasters.push_back(id == firstCaster ? view->Use({}, {}, assets.m_Geometry, 0,
                        scene.FindPrimitive(id)->m_LocalToWorld, selection) : VirtualDraw{});
            }
            RenderGraphBuilder graph("Proof.ScopedShadowResidency");
            view->AddPassesBefore(graph);
            if (!shadow->m_Tiles.empty())
            {
                RenderGraphRasterPassDesc raster{.m_Name = "Proof.ShadowPages"};
                auto& atlas = shadow->GetAtlas();
                raster.m_DepthTarget = graph.ImportTexture({.m_Texture = &atlas,
                    .m_FinalAccess = ResourceAccess::ShaderResource});
                raster.m_DepthAttachment.m_bEnabled = true;
                raster.m_DepthAttachment.m_Format = Format::D32Float;
                raster.m_DepthLoad = shadow->m_bClearAtlas ? AttachmentLoadOp::Clear : AttachmentLoadOp::Load;
                const auto& fallback = mesh->GetRenderMesh();
                for (auto* buffer : {fallback.m_VertexBuffer, fallback.m_IndexBuffer})
                    raster.m_ReadBuffers.push_back(graph.ImportBuffer({.m_Buffer = buffer,
                        .m_UploadDependency = buffer->GetUploadDependency()}));
                for (const auto& draw : virtualCasters)
                    view->DeclareInputs(graph, raster, draw);
                graph.AddRasterPass(std::move(raster), [&](RenderGraphRasterEncoder& encoder) {
                    encoder.SetGraphicsPipeline(GraphicsPipeline::DepthOnly);
                    encoder.SetMaterialBinding({.m_bDoubleSided = true});
                    std::size_t draw = 0;
                    for (const auto& tile : shadow->m_Tiles)
                    {
                        encoder.BeginDepthTile(tile.m_Viewport);
                        RenderCamera lightCamera;
                        lightCamera.m_ViewProjectionMatrix = tile.m_RenderToClip;
                        for (const auto id : tile.m_Casters)
                        {
                            auto geometry = mesh->GetRenderMesh();
                            geometry.m_LocalToWorld = scene.FindPrimitive(id)->m_LocalToWorld;
                            encoder.SetMeshTransformConstants(geometry.ToMeshTransformConstants(lightCamera));
                            const auto& virtualDraw = virtualCasters[draw++];
                            if (virtualDraw.UsesGeometry())
                                view->DrawGeometry(encoder, virtualDraw, geometry);
                            else
                                encoder.DrawMesh(geometry.ToDrawMeshDesc());
                        }
                    }
                });
            }
            view->AddPassesAfter(graph);
            commands->Begin();
            graph.Execute(device, *commands);
            commands->End();
            device.GetGraphicsQueue().Execute(*commands);
            device.GetGraphicsQueue().WaitForIdle();
            shadow->Commit();
            if (const auto validation = device.CheckValidationErrors(); !validation)
                throw std::runtime_error(validation.GetError());
            sawSubmittedUpload |= streaming.Stats().m_GeometryUploadedBytes > 0;
            if (revision && !stats.m_DeferredResidencyPages && !firstUpdates)
            {
                Require(sawSubmittedUpload && refreshedSinceUpload == firstCoverage,
                    "the residency refresh queue did not complete each affected page once");

                auto replacement = MakeUnique<RenderPrimitiveVirtualData>();
                replacement->m_Geometry = MakeShared<const VirtualAssetIndex>(*assets.m_Geometry);
                scene.SetVirtualData(*scene.FindPrimitive(firstCaster), std::move(replacement));
                VirtualShadowStats sourceReplacement;
                const auto replaced = shadows.Prepare(device, scene, Matrix4x4::Identity(), {},
                    {-4.4, -1.4, 1}, {4.4, 1.4, 2}, receivers, {0, 0, 1}, false, 2048, 64,
                    view.get(), 0, step + 2, false, light, sourceReplacement);
                Require(replaced && sourceReplacement.m_InvalidatedPages == firstCoverage &&
                    sourceReplacement.m_DeferredPages == firstCoverage &&
                    sourceReplacement.m_FallbackPages == firstCoverage &&
                    sourceReplacement.m_DeferredResidencyPages == 0 && sourceReplacement.m_ReusedPages >= secondCoverage,
                    "a new caster source reused incompatible shadow depth");
                std::cout << "ScopedShadowResidencyProof {\"casterAUpdatedPages\":" << refreshedSinceUpload
                          << ",\"casterBReusedPages\":" << secondCoverage
                          << ",\"sourceReplacementInvalidated\":" << sourceReplacement.m_InvalidatedPages
                          << ",\"totalReusedPages\":" << stats.m_ReusedPages << "}\n";
                return;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        throw std::runtime_error("scoped shadow fixture did not stream and finish refreshing geometry pages");
    }

    int Run(const std::filesystem::path& output)
    {
        std::filesystem::create_directories(output);
        ProofAssets assets(output);
        Scene::World world;
        auto& mesh = world.ResolveActor(world.SpawnActor("Virtual Grid"))->AddComponent<Scene::StaticMeshComponent>();
        mesh.SetLoadedStaticMeshHandle({0, 1});
        mesh.SetLoadedMaterialHandle({1, 1});
        const auto pose = [&mesh](double x, double y, double scale) {
            mesh.SetRelativeTransform({{x, y, 0.55}, Ant::Math::Quaternion::Identity(), {scale, scale, scale}});
        };
        pose(0, 0, 0.8);
        auto device = D3D12::CreateD3D12Device({.m_Backend = RHIBackendType::D3D12,
            .m_bEnableDebugLayer = true, .m_bRequireValidation = true});
        CheckVirtualProxyPayload(*device, assets);
        CheckVirtualTextureAncestorTable(*device, false);
        CheckVirtualTextureAncestorTable(*device, true);
        CheckCurrentFrameCoverage(*device);
        CheckNonadjacentGroupDraws(*device);
        auto commands = device->CreateCommandList();
        auto target = device->CreateTexture({.m_Width = Size, .m_Height = Size, .m_Format = Format::B8G8R8A8Unorm,
            .m_Usage = TextureUsage::RenderTarget | TextureUsage::ShaderResource, .m_DebugName = "VirtualProof.Color"});
        SceneRenderer renderer;
        renderer.SetAssetManager(&assets);
        Require(renderer.Build(*device, world), "virtual test renderer setup failed");
        const RenderCamera camera;
        const auto frame = [&](bool drain = true) {
            Require(renderer.SyncWorld(*device, world), "virtual test scene sync failed");
            RenderGraphBuilder graph("VirtualRenderingProof");
            const auto color = graph.ImportTexture({.m_Texture = target.Get(), .m_FinalAccess = ResourceAccess::ShaderResource});
            SceneBasePassGraphDesc pass;
            pass.m_ColorTarget = color;
            pass.m_DepthAttachment.m_bEnabled = true;
            pass.m_Viewport = ViewportDesc(Size, Size);
            pass.m_ViewOverride = &camera;
            renderer.AddBasePass(graph, pass);
            commands->Begin();
            graph.Execute(*device, *commands);
            commands->End();
            device->GetGraphicsQueue().Execute(*commands);
            if (drain)
            {
                device->GetGraphicsQueue().WaitForIdle();
                const auto validation = device->CheckValidationErrors();
                if (!validation)
                    throw std::runtime_error(validation.GetError());
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        };

        VirtualRenderingOptions options;
        options.m_TexturePoolPages = 8;
        options.m_GeometryPoolPages = 32;
        options.m_GeometryPixelError = 0;
        options.m_UploadBytesPerFrame = 72 * 1024;
        renderer.SetVirtualRenderingOptions(options);
        frame();
        const auto cold = D3D12::ReadbackTexturePixels(*target);
        frame();
        const auto coldStats = renderer.GetVirtualRenderingStats();
        Require(coldStats.m_FeedbackBlocks > 0 && coldStats.m_FeedbackBlocks <= coldStats.m_FeedbackTextures,
            "virtual feedback was not recorded in view-owned blocks");
        Require(coldStats.m_TextureMissingPages > 0 && coldStats.m_GeometryFallbackClusters > 0,
            "GPU did not report cold texture and geometry misses");
        Require(coldStats.m_GeometrySelectedTriangles == assets.m_CoarseMesh->GetIndexCount() / 3,
            "geometry fallback did not select the cooked coarse clusters");

        for (unsigned attempt = 0; attempt < 40; ++attempt)
        {
            frame();
            const auto& stats = renderer.GetVirtualRenderingStats();
            Require(stats.m_TextureUploadedBytes + stats.m_GeometryUploadedBytes <= options.m_UploadBytesPerFrame,
                "page upload exceeded the physical transfer budget");
            if (stats.m_TextureMissingPages == 0 &&
                stats.m_GeometrySelectedTriangles == assets.m_FullMesh->GetIndexCount() / 3)
                break;
        }
        const auto resolved = D3D12::ReadbackTexturePixels(*target);
        const auto fullStats = renderer.GetVirtualRenderingStats();
        Require(fullStats.m_TextureResidentPages == 4 && fullStats.m_TextureMissingPages == 0 &&
            fullStats.m_GeometryFallbackClusters == 0 &&
            fullStats.m_GeometrySelectedTriangles == assets.m_FullMesh->GetIndexCount() / 3,
            "required detail did not recover from streamed pages");
        Require(Red(resolved) > Red(cold) + 100, "virtual page sampling did not replace the mip tail");
        bool committed = false;
        std::uint64_t abandonedFence = 1;
        commands->Begin();
        commands->OnSuccessfulSubmit([&] { committed = true; });
        commands->OnSubmitFence([&](std::uint64_t fence) { abandonedFence = fence; });
        commands->Abandon();
        Require(!committed && abandonedFence == 0, "abandoned recording published virtual cache state");
        for (unsigned queued = 0; queued < 18; ++queued)
            frame(false);
        frame();
        Require(renderer.GetVirtualRenderingStats().m_FeedbackFrame > fullStats.m_FeedbackFrame &&
            renderer.GetVirtualRenderingStats().m_TextureResidentPages == fullStats.m_TextureResidentPages,
            "in-flight feedback did not retain page residency and advance completed observations");

        options.m_bResolveTexturePages = false;
        options.m_bCoalesceTextureFeedback = false;
        renderer.SetVirtualRenderingOptions(options);
        frame();
        const auto legacyCold = D3D12::ReadbackTexturePixels(*target);
        frame();
        const auto legacyMisses = renderer.GetVirtualRenderingStats();
        Require(legacyCold.m_Pixels == cold.m_Pixels &&
            legacyMisses.m_TextureFeedbackPages == coldStats.m_TextureFeedbackPages &&
            legacyMisses.m_TextureMissingPages == coldStats.m_TextureMissingPages,
            "indirect page lookup or wave feedback changed cold color or demand");
        for (unsigned attempt = 0; attempt < 40; ++attempt)
        {
            frame();
            const auto& stats = renderer.GetVirtualRenderingStats();
            if (stats.m_TextureResidentPages == fullStats.m_TextureResidentPages &&
                stats.m_GeometrySelectedTriangles == fullStats.m_GeometrySelectedTriangles && stats.m_TextureMissingPages == 0)
                break;
        }
        const auto legacy = D3D12::ReadbackTexturePixels(*target);
        const auto legacyStats = renderer.GetVirtualRenderingStats();
        Require(legacy.m_Pixels == resolved.m_Pixels &&
            legacyStats.m_TextureFeedbackPages == fullStats.m_TextureFeedbackPages &&
            legacyStats.m_TextureResidentPages == fullStats.m_TextureResidentPages &&
            legacyStats.m_TextureMissingPages == 0 && legacyStats.m_TextureAncestorTableBytes == 0 &&
            fullStats.m_TextureAncestorTableBytes > 0, "resolved VT changed resident color or visible page feedback");
        options.m_bResolveTexturePages = true;
        options.m_bCoalesceTextureFeedback = true;
        assets.m_bReference = true;
        renderer.Reset();
        frame();
        const auto reference = D3D12::ReadbackTexturePixels(*target);
        const auto error = Error(resolved, reference);
        Require(error < 3.0, "resolved virtual draw deviates from the full texture and source mesh");

        assets.m_bReference = false;
        renderer.Reset();
        options.m_TexturePoolPages = 1;
        options.m_GeometryPoolPages = 1;
        renderer.SetVirtualRenderingOptions(options);
        for (unsigned route = 0; route < 3; ++route)
        {
            const double direction = route == 1 ? -1 : 1;
            pose(direction * 2.8, direction * 2.8, 4);
            for (unsigned attempt = 0; attempt < 20; ++attempt)
            {
                frame();
                const auto& stats = renderer.GetVirtualRenderingStats();
                Require(stats.m_TextureResidentPages <= 1 && stats.m_GeometryResidentPages <= 1,
                    "a physical pool exceeded its configured slot capacity");
            }
        }
        const auto returningCorner = renderer.GetVirtualRenderingStats();
        Require(returningCorner.m_TextureEvictions > 0 && returningCorner.m_GeometryEvictions > 0,
            "the camera return route did not exercise page eviction");
        // The clipped corner can fit in one page. The centered grid exposes several independent leaves.
        pose(0, 0, 0.8);
        for (unsigned attempt = 0; attempt < 20; ++attempt)
            frame();
        const auto constrained = renderer.GetVirtualRenderingStats();
        Require(constrained.m_GeometryWantedPages > constrained.m_GeometryAdmittedPages &&
            constrained.m_GeometryResidentPages == 1 && constrained.m_GeometryFallbackClusters > 0 &&
            constrained.m_GeometrySelectedClusters > 1,
            "constrained geometry did not draw a visible fallback cut");

        pose(9, 9, 0.8);
        for (unsigned attempt = 0; attempt < 4; ++attempt)
            frame();
        const auto away = renderer.GetVirtualRenderingStats();
        Require(away.m_FeedbackFrame > constrained.m_FeedbackFrame && away.m_GeometryWantedPages == 0 &&
            away.m_GeometryInputClusters == 0 && away.m_GeometryCandidateClusters == 0 &&
            away.m_GeometrySelectedTriangles == 0 && away.m_GeometryFeedbackBytes == 0,
            "offscreen geometry did not publish an empty completed view");
        pose(0, 0, 0.8);
        for (unsigned attempt = 0; attempt < 4; ++attempt)
            frame();
        const auto returned = renderer.GetVirtualRenderingStats();
        Require(returned.m_FeedbackFrame > away.m_FeedbackFrame && returned.m_GeometryWantedPages > 1 &&
            returned.m_GeometrySelectedTriangles > 0 && returned.m_GeometryFallbackClusters > 0,
            "returning to visible geometry did not recover demand after an empty view");

        // Keep the receiver ROI outside the raster footprint of the masked caster.
        // The oblique light moves its shadow from x = [-.76,-.20] to x = [-.36,.20].
        auto& receiver = world.ResolveActor(world.SpawnActor("Shadow receiver"))->AddComponent<Scene::StaticMeshComponent>();
        receiver.SetLoadedStaticMeshHandle({3, 1});
        receiver.SetRelativeTransform({{0, 0, .75}, Ant::Math::Quaternion::Identity(), {1.1, 1.1, 1}});
        auto& sun = world.ResolveActor(world.SpawnActor("Shadow sun"))->AddComponent<Scene::DirectionalLightComponent>();
        const auto aim = [&](double side) {
            mesh.SetRelativeTransform({{side * .48, 0, .35},
                Ant::Math::Quaternion::Identity(), {.28, .46, .28}});
            sun.SetRelativeTransform({Ant::Math::Vector3::Zero(),
                Ant::Math::Quaternion::FindBetween(Ant::Math::Vector3::ForwardVector(),
                    Ant::Math::Vector3(side, 0, -1).Normalized()), {1, 1, 1}});
        };
        aim(-1);
        auto shadow = sun.GetLightingSettings();
        shadow.m_CastShadows = true;
        shadow.m_Resolution = 4096;
        Require(sun.SetLightingSettings(shadow), "joint test could not enable shadows");
        SceneLightingOptions lighting;
        lighting.m_bEnableDiffuseGI = true;
        lighting.m_bEnableVirtualShadowMaps = true;
        lighting.m_DiffuseGIProbeSpacing = 1;
        lighting.m_VirtualShadowPhysicalPages = 128;
        lighting.m_VirtualShadowUpdatesPerFrame = 0;
        renderer.SetLightingOptions(lighting);
        renderer.SetLightingDebugView(LightingDebugView::ShadowFactor);
        assets.m_bMask = true;
        renderer.Reset();
        options.m_TexturePoolPages = 8;
        options.m_GeometryPoolPages = 32;
        options.m_UploadBytesPerFrame = 256 * 1024;
        renderer.SetVirtualRenderingOptions(options);
        frame();
        const auto coldShadow = D3D12::ReadbackTexturePixels(*target);
        std::uint64_t detailedShadow = 0;
        std::uint64_t fallbackShadow = 0;
        std::uint64_t residentMaskPages = 0;
        std::uint64_t refreshedShadowPages = 0;
        std::uint64_t reusedShadowPages = 0;
        std::uint64_t feedbackBytes = 0;
        double feedbackReadMS = 0;
        double feedbackProcessMS = 0;
        for (unsigned attempt = 0; attempt < 45; ++attempt)
        {
            frame();
            const auto& stats = renderer.GetVirtualRenderingStats();
            const auto& shadowStats = renderer.GetLastRenderStats().m_VirtualShadow;
            detailedShadow = std::max(detailedShadow, stats.m_ShadowGeometryDetailedClusters);
            fallbackShadow = std::max(fallbackShadow, stats.m_ShadowGeometryFallbackClusters);
            residentMaskPages = std::max(residentMaskPages, stats.m_ShadowTextureResidentFeedbackPages);
            refreshedShadowPages += shadowStats.m_ResidencyRefreshPages;
            reusedShadowPages += shadowStats.m_ReusedPages;
            feedbackBytes = std::max(feedbackBytes, stats.m_FeedbackHostBytes);
            feedbackReadMS = std::max(feedbackReadMS, stats.m_FeedbackReadMilliseconds);
            feedbackProcessMS = std::max(feedbackProcessMS, stats.m_FeedbackProcessMilliseconds);
        }
        const auto virtualShadow = D3D12::ReadbackTexturePixels(*target);
        const auto gi = renderer.GetLastRenderStats().m_DiffuseGI;
        Require(detailedShadow > 0 && fallbackShadow > 0 && residentMaskPages > 0 &&
            refreshedShadowPages > 0 && reusedShadowPages > 0,
            "combined pages did not draw resident GPU geometry/MASK and refresh cached shadow pages");
        Require(gi.m_VirtualProxyTriangles > 0 && gi.m_VirtualProxyTriangles < gi.m_VirtualReferenceTriangles &&
            gi.m_VirtualProxyMaxLocalError > 0, "GI did not report its coarsest virtual geometry proxy error");
        aim(1);
        frame();
        const auto reverseShadow = D3D12::ReadbackTexturePixels(*target);
        Require(renderer.GetLastRenderStats().m_VirtualShadow.m_RenderedPages > 0,
            "changing the light direction reused its old shadow page layout");
        aim(-1);

        options.m_bEnableVirtualTexture = options.m_bEnableVirtualGeometry = false;
        renderer.SetVirtualRenderingOptions(options);
        renderer.Reset();
        frame();
        const auto disabledShadow = D3D12::ReadbackTexturePixels(*target);
        Require(renderer.GetVirtualRenderingStats().m_ShadowTextureResidentFeedbackPages == 0 &&
            renderer.GetVirtualRenderingStats().m_ShadowGeometrySelectedClusters == 0,
            "disabling the virtual asset paths did not disable their shadow passes");
        assets.m_bReference = true;
        renderer.Reset();
        frame();
        const auto referenceShadow = D3D12::ReadbackTexturePixels(*target);
        const auto shadowError = Error(virtualShadow, referenceShadow, 105, 145, 108, 148);
        const auto coldShadowError = Error(coldShadow, referenceShadow, 105, 145, 108, 148);
        const auto disabledShadowError = Error(disabledShadow, referenceShadow, 105, 145, 108, 148);
        Require(shadowError < coldShadowError && shadowError < disabledShadowError,
            "streamed MASK/geometry shadow did not improve against full-detail receiver pixels");
        aim(1);
        frame();
        const auto reverseReference = D3D12::ReadbackTexturePixels(*target);
        shadow.m_CastShadows = false;
        Require(sun.SetLightingSettings(shadow), "joint test could not disable shadows");
        frame();
        const auto unshadowed = D3D12::ReadbackTexturePixels(*target);
        const auto reverseError = Error(reverseShadow, reverseReference, 111, 151, 108, 148);
        const auto reverseContrast = Error(reverseReference, unshadowed, 111, 151, 108, 148);
        Require(reverseContrast > 8 && reverseError < reverseContrast,
            "opposite light direction lost the reference receiver occlusion");

        CheckGeometryTableWarmup(*device, assets);
        CheckIndependentShadowResidency(*device, assets);
        CheckPageFairness(*device, assets, output);
        std::ofstream report(output / "VirtualRenderingProof.txt");
        report << "reference_mae=" << error << '\n'
            << "cold_texture_misses=" << coldStats.m_TextureMissingPages << '\n'
            << "cold_triangles=" << coldStats.m_GeometrySelectedTriangles << '\n'
            << "resolved_triangles=" << fullStats.m_GeometrySelectedTriangles << '\n'
            << "texture_evictions=" << constrained.m_TextureEvictions << '\n'
            << "geometry_evictions=" << constrained.m_GeometryEvictions << '\n'
            << "shadow_reference_mae=" << shadowError << '\n'
            << "shadow_cold_mae=" << coldShadowError << '\n'
            << "shadow_disabled_mae=" << disabledShadowError << '\n'
            << "shadow_detailed_clusters=" << detailedShadow << '\n'
            << "shadow_fallback_clusters=" << fallbackShadow << '\n'
            << "shadow_sampled_resident_mask_pages=" << residentMaskPages << '\n'
            << "shadow_residency_refreshed_pages=" << refreshedShadowPages << '\n'
            << "shadow_reused_pages=" << reusedShadowPages << '\n'
            << "shadow_opposite_reference_mae=" << reverseError << '\n'
            << "shadow_opposite_without_occlusion_mae=" << reverseContrast << '\n'
            << "feedback_peak_host_bytes=" << feedbackBytes << '\n'
            << "feedback_peak_host_read_ms=" << feedbackReadMS << '\n'
            << "feedback_peak_cpu_processing_ms=" << feedbackProcessMS << '\n'
            << "gi_proxy_triangles=" << gi.m_VirtualProxyTriangles << '\n'
            << "gi_full_triangles=" << gi.m_VirtualReferenceTriangles << '\n'
            << "gi_max_local_error=" << gi.m_VirtualProxyMaxLocalError << '\n';
        Require(report.good(), "virtual proof receipt could not be written");
        return 0;
    }
}

int main(int argc, char** argv)
{
    try
    {
        if (argc != 2)
            throw std::invalid_argument("VirtualRenderingProof requires an output directory");
        return Run(argv[1]);
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
