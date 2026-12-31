#include "Actor.h"
#include "D3D12RHI.h"
#include "DirectionalLightComponent.h"
#include "DiffuseGIProbeSchedule.h"
#include "MaterialAsset.h"
#include "Math/Float16.h"
#include <cstring>
#include "PointLightComponent.h"
#include "RenderAssetResolver.h"
#include "SceneRenderer.h"
#include "ShadowReceiverClip.h"
#include "SkyLightComponent.h"
#include "SpotLightComponent.h"
#include "StaticMeshAsset.h"
#include "StaticMeshComponent.h"
#include "TextureAsset.h"
#include "World.h"

#include <algorithm>
#include <array>
#include <bit>
#include <functional>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace Ant::Tests { void CheckDiffuseGIRayScheduling(Ant::RHI::IRHIDevice&); }

namespace
{
    using namespace Ant;
    using namespace Ant::Asset;
    using namespace Ant::Math;
    using namespace Ant::Render;
    using namespace Ant::RHI;
    constexpr std::uint32_t Extent = 128;
    const AssetHandle ScreenOcclusionReceiverMaterial{24, 1};
    constexpr std::uint32_t ClearcoatProofMaterialBase = 25;
    constexpr std::uint32_t LightBenchMaterialBase = 48;
    constexpr AssetHandle LightBenchSphere{54, 1};
    constexpr std::uint32_t PortraitProofMaterialBase = 56;
    constexpr AssetHandle CornealChartMesh{59, 1};
    constexpr AssetHandle CornealChartMaterial{60, 1};
    constexpr AssetHandle ShadowSurface{80, 1};
    constexpr AssetHandle DiffuserMaterial{61, 1}, MatteEmitterMaterial{62, 1};

    void Check(bool condition, const char* failure)
    {
        if (!condition)
            throw std::runtime_error(failure);
    }

    class ProofAssets final : public IRenderAssetResolver
    {
      public:
        ProofAssets()
        {
            const Vector3 normal(0, 0, -1);
            m_Plane = MakeShared<StaticMeshAsset>(
                std::vector<StaticMeshVertex>{{{-1, -1, 0}, {0, 1}, normal}, {{-1, 1, 0}, {0, 0}, normal},
                                              {{1, 1, 0}, {1, 0}, normal}, {{1, -1, 0}, {1, 1}, normal}},
                std::vector<std::uint32_t>{0, 1, 2, 0, 2, 3});
            // Top-down texture V, normal-map +Y up. Give the eye a full
            // authored frame so neither handedness nor UV orientation is implicit.
            const Vector4 east{1, 0, 0, -1};
            m_CornealChartMesh = MakeShared<StaticMeshAsset>(
                std::vector<StaticMeshVertex>{{{-1, -1, 0}, {0, 1}, normal, east}, {{-1, 1, 0}, {0, 0}, normal, east},
                                              {{1, 1, 0}, {1, 0}, normal, east}, {{1, -1, 0}, {1, 1}, normal, east}},
                std::vector<std::uint32_t>{0, 1, 2, 0, 2, 3});
            const auto emitter = [](float roughness) {
                return MakeShared<MaterialAsset>(LinearColor(0, 0, 0, 1), AssetReference{}, AssetHandle{},
                    "Emissive card", MaterialSurfaceParameters{.m_Roughness = roughness,
                        .m_Emissive = {.6f,.4f,.2f,1}, .m_SpecularFactor = 0});
            };
            m_Diffuser = emitter(.2f);
            m_MatteEmitter = emitter(.95f);
            m_CornealChartMaterial = MakeShared<MaterialAsset>(LinearColor(0, 0, 0, 1), AssetReference{}, AssetHandle{},
                "Isolated corneal film", MaterialSurfaceParameters{.m_Roughness = .9f, .m_SpecularFactor = 0,
                    .m_ClearcoatFactor = 1, .m_ClearcoatRoughness = .19f, .m_IrisDepth = .55f, .m_PortraitResponse = 1});
            constexpr std::uint32_t subdivisions = 32;
            constexpr auto stride = subdivisions + 1;
            std::vector<StaticMeshVertex> grid;
            std::vector<std::uint32_t> gridIndices;
            for (std::uint32_t y = 0; y <= subdivisions; ++y)
                for (std::uint32_t x = 0; x <= subdivisions; ++x)
                {
                    const Vector2 uv{static_cast<double>(x) / subdivisions, static_cast<double>(y) / subdivisions};
                    grid.push_back({{uv.X() * .4 - .2, uv.Y() * .4 - .2, 0}, uv, normal});
                    if (x == subdivisions || y == subdivisions) continue;
                    const auto a = y * stride + x;
                    gridIndices.insert(gridIndices.end(), {a, a + stride, a + stride + 1, a, a + stride + 1, a + 1});
                }
            MeshSkinVertex influence;
            influence.m_Weights[0] = 1;
            std::vector<MeshSkinVertex> skin(grid.size(), influence);
            MeshSkeleton skeleton;
            skeleton.m_Joints.push_back({.m_Name = "Root"});
            m_SkinGrid = MakeShared<StaticMeshAsset>(std::move(grid), std::move(gridIndices),
                std::vector<StaticMeshSection>{}, std::move(skin), std::move(skeleton));
            // Three consecutive batches. The middle batch has no rigid
            // owner and stays visible between two out-of-frame joint images.
            std::vector<StaticMeshVertex> strips;
            std::vector<std::uint32_t> stripIndices;
            std::vector<MeshSkinVertex> stripSkin;
            for (unsigned group = 0; group < 3; ++group)
                for (unsigned y = 0; y <= 32; ++y)
                    for (unsigned x = 0; x <= 64; ++x)
                    {
                        const auto index = static_cast<std::uint32_t>(strips.size());
                        const Vector2 uv{x / 64., y / 32.};
                        strips.push_back({{uv.X() * .5 - .25, uv.Y() * .5 - .25, 0}, uv, normal});
                        MeshSkinVertex weights{};
                        weights.m_Joints[1] = 1;
                        weights.m_Weights[0] = 1.f - group * .5f;
                        weights.m_Weights[1] = group * .5f;
                        stripSkin.push_back(weights);
                        if (x < 64 && y < 32)
                            stripIndices.insert(stripIndices.end(), {index,index+65,index+66,index,index+66,index+1});
                    }
            MeshSkeleton pair;
            pair.m_Joints.push_back({.m_Name = "Left"});
            pair.m_Joints.push_back({.m_Name = "Right", .m_Parent = 0});
            m_WeightedGrid = MakeShared<StaticMeshAsset>(std::move(strips), std::move(stripIndices),
                std::vector<StaticMeshSection>{}, std::move(stripSkin), std::move(pair));
            constexpr unsigned wallDivisions = 48;
            constexpr unsigned wallStride = wallDivisions + 1;
            std::vector<StaticMeshVertex> wall;
            std::vector<std::uint32_t> wallIndices;
            for (unsigned y = 0; y <= wallDivisions; ++y)
                for (unsigned x = 0; x <= wallDivisions; ++x)
                {
                    const Vector2 uv{static_cast<double>(x) / wallDivisions, static_cast<double>(y) / wallDivisions};
                    wall.push_back({{uv.X() * 2 - 1, uv.Y() * 2 - 1, 0}, uv, normal});
                    if (x == wallDivisions || y == wallDivisions) continue;
                    const auto a = y * wallStride + x;
                    wallIndices.insert(wallIndices.end(), {a, a + wallStride, a + wallStride + 1, a, a + wallStride + 1, a + 1});
                }
            m_StaticWall = MakeShared<StaticMeshAsset>(std::move(wall), std::move(wallIndices));
            constexpr auto width = 64u;
            std::vector<std::uint8_t> pixels(width * width * 4, 255);
            for (auto y = 2u; y < width - 2; ++y)
                for (auto x = 2u; x < width - 2; ++x)
                    pixels[(y * width + x) * 4 + 3] = 0;
            m_Mask = MakeShared<TextureAsset>(width, width, TexturePixelFormat::R8G8B8A8Unorm,
                width * 4, std::move(pixels), "Open-center mask");
            m_Cutout = MakeShared<MaterialAsset>(LinearColor(0, 0, 0, 1), AssetReference{}, AssetHandle(2, 1),
                "Open-center blocker", MaterialSurfaceParameters{.m_bAlphaMasked = true, .m_AlphaCutoff = .5f});
            const MaterialSurfaceParameters glass{.m_Roughness = .18f, .m_bDoubleSided = true, .m_bThinGlass = true};
            m_RedGlass = MakeShared<MaterialAsset>(LinearColor(1, .04f, .04f, .62f), AssetReference{}, AssetHandle{}, "Red glass", glass);
            m_BlueGlass = MakeShared<MaterialAsset>(LinearColor(.04f, .04f, 1, .62f), AssetReference{}, AssetHandle{}, "Blue glass", glass);
            m_ClearGlass = MakeShared<MaterialAsset>(LinearColor(.96f, .99f, 1, .10f), AssetReference{}, AssetHandle{}, "Clear glass", glass);
            std::vector<std::uint8_t> glassPixels(width * width * 4, 255);
            for (auto y = 0u; y < width; ++y)
                for (auto x = 0u; x < width / 2; ++x)
                    glassPixels[(y * width + x) * 4 + 3] = 0;
            m_GlassAlpha = MakeShared<TextureAsset>(width, width, TexturePixelFormat::R8G8B8A8Srgb,
                width * 4, std::move(glassPixels), "Glass opacity test");
            m_PatternedGlass = MakeShared<MaterialAsset>(LinearColor(1, .10f, .1f, .62f), AssetReference{},
                AssetHandle(6, 1), "Patterned glass", glass);
            const auto finish = [](float factor, LinearColor specularColor, bool metal) {
                const auto body = metal ? LinearColor(.28f, .34f, .46f, 1) : LinearColor(0, 0, 0, 1);
                return MakeShared<MaterialAsset>(body, AssetReference{}, AssetHandle{}, "Specular proof finish",
                    MaterialSurfaceParameters{.m_Metallic = metal ? 1.f : 0.f, .m_Roughness = .34f,
                        .m_SpecularFactor = factor, .m_SpecularColor = specularColor});
            };
            m_SpecularMaterials = {finish(1, {1,1,1,1}, false), finish(.2f, {1,1,1,1}, false),
                finish(.4f, {3,.2f,.2f,1}, false), finish(1, {1,1,1,1}, true), finish(0, {2,0,0,1}, true)};
            const auto environmentFinish = [](float metallic, float roughness) {
                return MakeShared<MaterialAsset>(LinearColor(1, 1, 1, 1), AssetReference{}, AssetHandle{}, "HDR proof finish",
                    MaterialSurfaceParameters{.m_Metallic = metallic, .m_Roughness = roughness});
            };
            m_EnvironmentMaterials = {environmentFinish(1, .05f), environmentFinish(1, 1), environmentFinish(0, 1)};
            m_Wind = MakeShared<MaterialAsset>(LinearColor(.3f,.6f,.1f,1), AssetReference{}, AssetHandle{},
                "Wind test leaf", MaterialSurfaceParameters{.m_bAlphaMasked = true, .m_bDoubleSided = true, .m_DiffuseWrap = .3f});
            m_GrayCard = MakeShared<MaterialAsset>(LinearColor(.5f, .5f, .5f, 1), AssetReference{}, AssetHandle{},
                "Matte grey card", MaterialSurfaceParameters{.m_Roughness = 1, .m_SpecularFactor = 0});
            for (std::size_t i = 0; i < 3; ++i)
            {
                constexpr float albedos[]{.04f, .18f, .72f}, roughness[]{.12f, .4f, .8f};
                const auto a = albedos[i];
                m_BenchFinishes[i] = MakeShared<MaterialAsset>(LinearColor(a,a,a,1), AssetReference{},
                    AssetHandle{}, "Neutral reflectance", MaterialSurfaceParameters{.m_Roughness = 1, .m_SpecularFactor = 0});
                m_BenchFinishes[3+i] = MakeShared<MaterialAsset>(LinearColor(.32f,.32f,.32f,1), AssetReference{},
                    AssetHandle{}, "Reference metal", MaterialSurfaceParameters{.m_Metallic = 1, .m_Roughness = roughness[i]});
            }
            std::vector<StaticMeshVertex> sphere;
            std::vector<std::uint32_t> elements;
            constexpr unsigned slices = 96, bands = 48;
            constexpr double pi = 3.141592653589793;
            for (unsigned j = 0; j <= bands; ++j)
                for (unsigned i = 0; i <= slices; ++i)
                {
                    const double u = double(i) / slices, v = double(j) / bands;
                    const double r = std::sin(pi * v);
                    const Vector3 n{r * std::cos(2*pi*u), r * std::sin(2*pi*u), -std::cos(pi*v)};
                    sphere.push_back({n, {u, v}, n});
                    if (i == slices || j == bands) continue;
                    const auto a = j * (slices+1) + i, b = a + slices+1;
                    if (j) elements.insert(elements.end(), {a, a+1, b});
                    if (j+1 < bands) elements.insert(elements.end(), {a+1, b+1, b});
                }
            m_BenchSphere = MakeShared<StaticMeshAsset>(std::move(sphere), std::move(elements));
            m_ScreenOcclusionReceiver = MakeShared<MaterialAsset>(LinearColor(.6f, .6f, .6f, 1), AssetReference{},
                AssetHandle{}, "Matte receiver with red emission",
                MaterialSurfaceParameters{.m_Roughness = 1, .m_Emissive = {.18f, 0, 0, 1}, .m_SpecularFactor = 0});
            const auto varnish = [](float coverage, float roughness, float substrate) {
                return MakeShared<MaterialAsset>(LinearColor(0, substrate, 0, 1), AssetReference{}, AssetHandle{},
                    "Clearcoat proof surface", MaterialSurfaceParameters{.m_Roughness = 1, .m_Emissive = {.12f, 0, 0, 1},
                        .m_SpecularFactor = 0, .m_ClearcoatFactor = coverage, .m_ClearcoatRoughness = roughness});
            };
            for (std::uint32_t i = 0; i < m_PortraitMaterials.size(); ++i)
            {
                m_PortraitMaterials[i] = MakeShared<MaterialAsset>(LinearColor(.54f, .54f, .54f, 1),
                    AssetReference{}, AssetHandle{}, "Portrait response",
                    MaterialSurfaceParameters{.m_Roughness = .5f, .m_SpecularFactor = 0,
                        .m_DiffuseWrap = .34f, .m_PortraitResponse = .5f * static_cast<float>(i)});
            }
            m_ClearcoatMaterials = {varnish(0, 0, 0), varnish(0, .85f, 0), varnish(1, .28f, 0), varnish(1, .85f, 0),
                varnish(0, .28f, .9f), varnish(1, .28f, .9f)};
        }
        SharedPtr<StaticMeshAsset> ResolveStaticMesh(AssetHandle handle) const noexcept override
        {
            if (handle == CornealChartMesh) return m_CornealChartMesh;
            if (handle == LightBenchSphere) return m_BenchSphere;
            if (handle == AssetHandle(0, 1)) return m_Plane;
            if (handle == AssetHandle(13, 1)) return m_StaticWall;
            if (handle == AssetHandle(424, 1)) return m_WeightedGrid;
            return handle == AssetHandle(12, 1) ? m_SkinGrid : nullptr;
        }
        SharedPtr<MaterialAsset> ResolveMaterial(AssetHandle handle) const noexcept override
        {
            if (handle == ShadowSurface) return m_ShadowSurface;
            if (handle == DiffuserMaterial) return m_Diffuser;
            if (handle == MatteEmitterMaterial) return m_MatteEmitter;
            if (handle == CornealChartMaterial) return m_CornealChartMaterial;
            if (handle == AssetHandle(1, 1)) return m_Cutout;
            if (handle == AssetHandle(3, 1)) return m_RedGlass;
            if (handle == AssetHandle(4, 1)) return m_BlueGlass;
            if (handle == AssetHandle(5, 1)) return m_ClearGlass;
            if (handle == AssetHandle(6, 1)) return m_PatternedGlass;
            for (std::size_t i = 0; i < m_BenchFinishes.size(); ++i)
                if (handle == AssetHandle(LightBenchMaterialBase + static_cast<std::uint32_t>(i),1))
                    return m_BenchFinishes[i];
            if (handle == AssetHandle(55,1)) return m_Wind;
            for (std::size_t i = 0; i < m_PortraitMaterials.size(); ++i)
                if (handle == AssetHandle(PortraitProofMaterialBase + static_cast<std::uint32_t>(i), 1)) return m_PortraitMaterials[i];
            if (handle == AssetHandle(17, 1)) return m_GrayCard;
            if (handle == ScreenOcclusionReceiverMaterial) return m_ScreenOcclusionReceiver;
            for (std::size_t i = 0; i < m_ClearcoatMaterials.size(); ++i)
                if (handle == AssetHandle(ClearcoatProofMaterialBase + static_cast<std::uint32_t>(i), 1)) return m_ClearcoatMaterials[i];
            for (std::size_t i = 0; i < m_SpecularMaterials.size(); ++i)
                if (handle == AssetHandle(7 + static_cast<std::uint32_t>(i), 1)) return m_SpecularMaterials[i];
            for (std::size_t i = 0; i < m_EnvironmentMaterials.size(); ++i)
                if (handle == AssetHandle(14 + static_cast<std::uint32_t>(i), 1)) return m_EnvironmentMaterials[i];
            return {};
        }
        SharedPtr<TextureAsset> ResolveTexture(AssetHandle handle) const noexcept override
        {
            if (handle == AssetHandle(2, 1)) return m_Mask;
            if (handle == AssetHandle(6, 1)) return m_GlassAlpha;
            return {};
        }
        std::uint64_t GetMutationRevision() const noexcept override { return m_Revision; }
        std::uint64_t m_Revision = 1;
        SharedPtr<MaterialAsset> m_ShadowSurface;

      private:
        SharedPtr<StaticMeshAsset> m_Plane, m_SkinGrid, m_WeightedGrid, m_StaticWall, m_BenchSphere;
        std::array<SharedPtr<MaterialAsset>, 6> m_BenchFinishes;
        SharedPtr<MaterialAsset> m_Cutout;
        SharedPtr<TextureAsset> m_Mask, m_GlassAlpha;
        SharedPtr<MaterialAsset> m_RedGlass, m_BlueGlass, m_ClearGlass, m_PatternedGlass;
        std::array<SharedPtr<MaterialAsset>, 5> m_SpecularMaterials;
        std::array<SharedPtr<MaterialAsset>, 6> m_ClearcoatMaterials;
        std::array<SharedPtr<MaterialAsset>, 3> m_PortraitMaterials;
        SharedPtr<StaticMeshAsset> m_CornealChartMesh;
        SharedPtr<MaterialAsset> m_CornealChartMaterial;
        SharedPtr<MaterialAsset> m_Diffuser, m_MatteEmitter;
        std::array<SharedPtr<MaterialAsset>, 3> m_EnvironmentMaterials;
        SharedPtr<MaterialAsset> m_GrayCard, m_ScreenOcclusionReceiver, m_Wind;
    };

    Scene::StaticMeshComponent& Plane(Scene::World& world, const char* name, Vector3 position,
        double scale, LinearColor color, Vector3 normal = {0, 0, -1})
    {
        auto& mesh = world.ResolveActor(world.SpawnActor(name))->AddComponent<Scene::StaticMeshComponent>();
        mesh.SetLoadedStaticMeshHandle({0, 1});
        mesh.SetMaterialBaseColor(color);
        mesh.SetRelativeTransform(Transform(position, Quaternion::FindBetween(Vector3(0, 0, -1), normal),
            Vector3(scale, scale, 1)));
        return mesh;
    }

    Scene::DirectionalLightComponent& Sun(Scene::World& world, Vector3 direction, float intensity)
    {
        auto& light = world.ResolveActor(world.SpawnActor("Directional source"))
                          ->AddComponent<Scene::DirectionalLightComponent>();
        light.SetRelativeTransform(Transform(Vector3::Zero(), Quaternion::FindBetween(
            Vector3::ForwardVector(), direction.Normalized()), Vector3(1, 1, 1)));
        light.SetIntensity(intensity);
        return light;
    }

    struct Capture
    {
        std::vector<std::uint8_t> m_Bgra;
        std::size_t m_RowPitch = 0;
        SceneRenderStats m_Stats;

        std::array<unsigned, 3> Average(double x, double y) const
        {
            const int column = static_cast<int>((x + 1) * 0.5 * Extent);
            const int row = static_cast<int>((1 - y) * 0.5 * Extent);
            std::array<unsigned, 3> sum{};
            for (int dy = -2; dy <= 2; ++dy)
                for (int dx = -2; dx <= 2; ++dx)
                {
                    const auto* pixel = m_Bgra.data() + (row + dy) * m_RowPitch + (column + dx) * 4;
                    for (std::size_t channel = 0; channel < sum.size(); ++channel)
                        sum[channel] += pixel[2 - channel];
                }
            for (auto& channel : sum)
                channel /= 25;
            return sum;
        }

        unsigned PeakRed(double x, double y) const
        {
            const int column = static_cast<int>((x + 1) * .5 * Extent);
            const int row = static_cast<int>((1 - y) * .5 * Extent);
            unsigned peak = 0;
            for (int dy = -3; dy <= 3; ++dy)
                for (int dx = -3; dx <= 3; ++dx)
                    peak = std::max(peak, static_cast<unsigned>(m_Bgra[(row + dy) * m_RowPitch + (column + dx) * 4 + 2]));
            return peak;
        }
    };

    class ProofRenderer final
    {
      public:
        explicit ProofRenderer(const std::filesystem::path& receipts) : m_Receipts(receipts)
        {
            std::filesystem::create_directories(receipts);
            m_Device = D3D12::CreateD3D12Device({.m_Backend = RHIBackendType::D3D12,
                .m_bEnableDebugLayer = true, .m_bRequireValidation = true});
            Check(m_Device && m_Device->IsValidationAvailable(), "D3D12 validation is required for lighting proof");
            m_Target = m_Device->CreateTexture({.m_Width = Extent, .m_Height = Extent,
                .m_Format = Format::B8G8R8A8Unorm, .m_Usage = TextureUsage::RenderTarget | TextureUsage::ShaderResource,
                .m_DebugName = "DynamicLighting.Readback"});
            m_Renderer.SetAssetManager(&m_Assets);
        }

        void Build(const Scene::World& world)
        {
            Check(m_Renderer.Build(*m_Device, world), "could not build proof scene");
        }

        void UsePreviewCache(SharedPtr<DiffuseGIPreviewCache>& cache)
        {
            m_Renderer.EnablePreviewCache(cache);
        }

        void UpdateShadowSurface(LinearColor color, MaterialSurfaceParameters parameters)
        {
            m_Assets.m_ShadowSurface = MakeShared<MaterialAsset>(color, AssetReference{}, AssetHandle{},
                "Scripted surface replacement", parameters);
            ++m_Assets.m_Revision;
        }

        void CheckRayScheduling()
        {
            Ant::Tests::CheckDiffuseGIRayScheduling(*m_Device);
        }

        void Select(Scene::ActorHandle actor) { m_Renderer.SetSelectedActor(actor); }

        Capture Render(const Scene::World& world, const SceneLightingOptions& options, LightingDebugView debug,
            const char* name, double cameraX = 0, const RenderCamera* view = nullptr, std::uint64_t frameNumber = 0,
            double worldSeconds = 0, D3D12::D3D12TextureReadback* motion = nullptr,
            const std::function<void()>& beforeRecording = {})
        {
            m_Renderer.SetLightingOptions(options);
            m_Renderer.SetLightingDebugView(debug);
            Check(m_Renderer.SyncWorld(*m_Device, world), "could not sync proof scene");
            RenderCamera camera;
            camera.m_WorldTransform.SetLocation({cameraX, 0, 0});
            camera.m_ViewMatrix = Matrix4x4::Translation({-cameraX, 0, 0});
            camera.m_ViewProjectionMatrix = camera.m_ViewMatrix;
            RenderGraphBuilder graph("DynamicLightingProof");
            SceneBasePassGraphDesc base;
            base.m_ColorTarget = graph.ImportTexture({name, m_Target.Get(), m_Target->GetCurrentAccess(),
                ResourceAccess::ShaderResource});
            base.m_DepthAttachment.m_bEnabled = true;
            base.m_Viewport = ViewportDesc(Extent, Extent);
            base.m_ViewOverride = view ? view : &camera;
            base.m_FrameNumber = frameNumber;
            base.m_WorldTimeSeconds = worldSeconds;
            UniquePtr<IRHITexture> vectors;
            if (motion)
            {
                vectors = m_Device->CreateTexture({.m_Width = Extent, .m_Height = Extent,
                    .m_Format = Format::R16G16B16A16Float,
                    .m_Usage = TextureUsage::RenderTarget | TextureUsage::ShaderResource, .m_DebugName = "Proof.Motion"});
                base.m_MotionTarget = graph.ImportTexture({"Proof.Motion", vectors.Get(),
                    vectors->GetCurrentAccess(), ResourceAccess::ShaderResource});
            }
            base.m_bSpatialAntialiasing = options.m_bTemporalAA;
            m_Renderer.AddBasePass(graph, base);
            if (beforeRecording) beforeRecording();
            if (*name)
                std::ofstream(m_Receipts / (std::string(name) + "-graph.json")) << graph.DumpJson();
            // Each readback waits for the queue below. Reuse that completed
            // command list so its PSO cache survives the next recorded frame,
            // as it does in the player. Never skip a render or a validation read.
            if (!m_Commands)
                m_Commands = m_Device->CreateCommandList();
            m_Commands->Begin();
            graph.Execute(*m_Device, *m_Commands);
            m_Commands->End();
            m_Device->GetGraphicsQueue().Execute(*m_Commands);
            m_Device->GetGraphicsQueue().WaitForIdle();
            if (motion) *motion = D3D12::ReadbackTexturePixels(*vectors);
            auto image = D3D12::ReadbackTexturePixels(*m_Target);
            Check(image.m_RowPitchInBytes >= Extent * 4 && image.m_Pixels.size() >= Extent * image.m_RowPitchInBytes,
                "incomplete lighting readback");
            const auto validation = m_Device->CheckValidationErrors();
            if (!validation)
                throw std::runtime_error(validation.GetError());
            if (*name)
            {
                std::ofstream ppm(m_Receipts / (std::string(name) + ".ppm"), std::ios::binary);
                ppm << "P6\n" << Extent << ' ' << Extent << "\n255\n";
                for (std::size_t y = 0; y < Extent; ++y)
                    for (std::size_t x = 0; x < Extent; ++x)
                    {
                        const auto* pixel = image.m_Pixels.data() + y * image.m_RowPitchInBytes + x * 4;
                        const char rgb[]{static_cast<char>(pixel[2]), static_cast<char>(pixel[1]), static_cast<char>(pixel[0])};
                        ppm.write(rgb, 3);
                    }
                Check(static_cast<bool>(ppm), "lighting readback receipt could not be written");
            }
            return {std::move(image.m_Pixels), image.m_RowPitchInBytes, m_Renderer.GetLastRenderStats()};
        }

      private:
        std::filesystem::path m_Receipts;
        ProofAssets m_Assets;
        UniquePtr<IRHIDevice> m_Device;
        UniquePtr<IRHITexture> m_Target;
        SceneRenderer m_Renderer;
        UniquePtr<IRHICommandList> m_Commands;
    };

    void CheckAnnouncedMotion(ProofRenderer& renderer)
    {
        Scene::World world;
        Plane(world, "Static receiver", {.55, 0, .85}, .42, {1, 1, 1, 1});
        auto& carriage = Plane(world, "Moving screen", {1.015, 2, .65}, .65, {0, 0, 0, 1}, {-1, 0, 0});
        Sun(world, {0, 0, 1}, 12);
        const auto revision = carriage.GetTransformRevision();
        carriage.PrepareForMotion();
        carriage.PrepareForMotion();
        Check(carriage.IsMotionExpected() && carriage.GetTransformRevision() == revision,
              "motion hint must not change an actor transform");
        renderer.Build(world);
        SceneLightingOptions options;
        options.m_bEnableDiffuseGI = true;
        options.m_DiffuseGIProbeSpacing = .25f;
        options.m_DiffuseGIProbesPerFrame = 0;
        const auto first = renderer.Render(world, options, LightingDebugView::DiffuseGI, "motion-announced");
        const auto idle = renderer.Render(world, options, LightingDebugView::DiffuseGI, "motion-dwell");
        auto transform = carriage.GetRelativeTransform();
        transform.SetLocation({1.015, 0, .65});
        carriage.SetRelativeTransform(transform);
        const auto moved = renderer.Render(world, options, LightingDebugView::DiffuseGI, "motion-departure");
        const auto& departure = moved.m_Stats.m_DiffuseGI;
        Check(first.m_Stats.m_DiffuseGI.m_MovingTracedTriangles > 0 &&
              idle.m_Stats.m_DiffuseGI.m_DynamicTopologyBuilds == 0 &&
              departure.m_DynamicTopologyBuilds == 0 && departure.m_DynamicRefitPrimitives == 1 &&
              departure.m_DynamicPrototypeBuilds == 0 && departure.m_StaticGeometryUploadBytes == 0,
              "an announced move rebuilt GI topology on departure");
    }

    void CheckPreviewTraceReuse(ProofRenderer& renderer)
    {
        SharedPtr<DiffuseGIPreviewCache> cache;
        Scene::World world;
        Plane(world, "Receiver", {.55, 0, .85}, .42, {1, 1, 1, 1});
        auto& panel = Plane(world, "Bounce panel", {1.55, 0, .15}, .5, {1, 1, 1, 1}, {0, 0, 1});
        panel.SetLoadedMaterialHandle(ShadowSurface);
        auto& blocker = Plane(world, "Movable", {1.015, 2, .65}, .65, {0, 0, 0, 1}, {-1, 0, 0});
        blocker.PrepareForMotion();
        Sun(world, {0, 0, 1}, 12);
        SceneLightingOptions options;
        options.m_bEnableDiffuseGI = true;
        options.m_DiffuseGIProbeSpacing = .25f;
        options.m_DiffuseGIProbesPerFrame = 0;
        const auto open = [&](const char* name, bool reuse = true) {
            renderer.Build(world);
            if (reuse) renderer.UsePreviewCache(cache);
            return renderer.Render(world, options, LightingDebugView::DiffuseGI, name);
        };
        const auto compare = [&](const char* name, unsigned staticHits, unsigned movingHits) {
            auto current = open(name);
            const auto baseline = open((std::string(name) + "-rebuilt").c_str(), false);
            const auto& stats = current.m_Stats.m_DiffuseGI;
            Check(current.m_Bgra == baseline.m_Bgra &&
                stats.m_TracedTriangles == baseline.m_Stats.m_DiffuseGI.m_TracedTriangles &&
                !baseline.m_Stats.m_DiffuseGI.m_PreviewCacheBytes,
                "preview trace reuse changed pixels or geometry");
            std::cout << "PreviewTrace " << name << " static=" << stats.m_PreviewStaticHits
                      << " moving=" << stats.m_PreviewMovingHits << " bytes=" << stats.m_PreviewCacheBytes << '\n';
            Check(stats.m_PreviewCacheBytes > 0 && stats.m_PreviewCacheBytes <= (16u << 20) &&
                stats.m_PreviewStaticHits == staticHits && stats.m_PreviewMovingHits == movingHits,
                "unexpected preview GI hit, invalidation, or retention");
            return current;
        };

        renderer.UpdateShadowSurface({1, .02f, .02f, 1}, {});
        const auto red = compare("preview-first", 0, 0);
        compare("preview-return", 2, 1);
        renderer.UpdateShadowSurface({.02f, 1, .02f, 1}, {});
        const auto green = compare("preview-repaint", 1, 1);
        Check(red.m_Bgra != green.m_Bgra, "bounce color test did not change visible pixels");
        auto transform = blocker.GetRelativeTransform();
        transform.SetLocation({1.015, 0, .65});
        blocker.SetRelativeTransform(transform);
        // The blocker shifts the bounds center across the Y=1 trace origin.
        // Static positions are relative to that origin. The moving topology is not.
        compare("preview-blocked", 0, 1);
        compare("preview-blocked-again", 2, 1);
        blocker.SetLoadedStaticMeshHandle(CornealChartMesh);
        compare("preview-new-mesh", 2, 0);
        transform = panel.GetRelativeTransform();
        transform.SetLocation({1.45, 0, .15});
        panel.SetRelativeTransform(transform);
        compare("preview-moved", 1, 1);
        renderer.UpdateShadowSurface({1, 1, 1, 1}, {.m_bAlphaMasked = true, .m_AlphaCutoff = .5f});
        compare("preview-cutout", 1, 1);
        compare("preview-cutout-again", 1, 1);
    }

    void CheckDiffuseGI(ProofRenderer& renderer)
    {
        Scene::World world;
        Plane(world, "White receiver", {.55, 0, .85}, .42, {1, 1, 1, 1});
        auto& panel = Plane(world, "Offscreen bounce panel", {1.55, 0, .15}, .5, {1, .02f, .02f, 1}, {0, 0, 1});
        auto& sun = Sun(world, {0, 0, 1}, 12);
        renderer.Build(world);
        SceneLightingOptions options;
        const auto disabled = renderer.Render(world, options, LightingDebugView::DiffuseGI, "gi-disabled");
        options.m_bEnableDiffuseGI = true;
        options.m_DiffuseGIProbeSpacing = .25f;
        options.m_DiffuseGIProbesPerFrame = 0;
        const auto bounce = renderer.Render(world, options, LightingDebugView::DiffuseGI, "gi-offscreen-red");
        const auto stationary = renderer.Render(world, options, LightingDebugView::DiffuseGI, "gi-stationary");
        panel.SetMaterialBaseColor({.02f, 1, .02f, 1});
        const auto green = renderer.Render(world, options, LightingDebugView::DiffuseGI, "gi-offscreen-green");
        sun.SetLightEnabled(false);
        const auto lightOff = renderer.Render(world, options, LightingDebugView::DiffuseGI, "gi-light-off");
        sun.SetLightEnabled(true);
        auto lightTransform = sun.GetRelativeTransform();
        sun.SetRelativeTransform(Transform(Vector3::Zero(), Quaternion::FindBetween(Vector3::ForwardVector(), {0, 1, 0}),
            Vector3(1, 1, 1)));
        const auto lightMoved = renderer.Render(world, options, LightingDebugView::DiffuseGI, "gi-light-redirected");
        sun.SetRelativeTransform(lightTransform);
        auto& blocker = Plane(world, "Offscreen movable blocker", {1.015, 2, .65}, .65, {0, 0, 0, 1}, {-1, 0, 0});
        const auto clear = renderer.Render(world, options, LightingDebugView::DiffuseGI, "gi-blocker-away");
        auto transform = blocker.GetRelativeTransform();
        transform.SetLocation({1.015, 0, .65});
        blocker.SetRelativeTransform(transform);
        const auto blocked = renderer.Render(world, options, LightingDebugView::DiffuseGI, "gi-blocker-moved");
        transform.SetScale({-.65, .65, 1});
        blocker.SetRelativeTransform(transform);
        const auto mirrored = renderer.Render(world, options, LightingDebugView::DiffuseGI, "gi-blocker-mirrored-refit");
        blocker.SetLoadedMaterialHandle({1, 1});
        const auto cutout = renderer.Render(world, options, LightingDebugView::DiffuseGI, "gi-blocker-cutout");
        blocker.SetLoadedMaterialHandle({5, 1});
        const auto glass = renderer.Render(world, options, LightingDebugView::DiffuseGI, "gi-blocker-glass");
        blocker.SetLoadedMaterialHandle({});
        transform.SetLocation({1.015, 2, .65});
        blocker.SetRelativeTransform(transform);
        const auto restored = renderer.Render(world, options, LightingDebugView::DiffuseGI, "gi-blocker-restored");
        options.m_DiffuseGIProbeSpacing = .5f;
        const auto coarse = renderer.Render(world, options, LightingDebugView::DiffuseGI, "gi-coarse-grid");
        const auto coarseAgain = renderer.Render(world, options, LightingDebugView::DiffuseGI, "gi-coarse-grid-reused");

        const auto off = disabled.Average(.8, 0), on = bounce.Average(.8, 0), recolored = green.Average(.8, 0);
        const auto dark = lightOff.Average(.8, 0), clearColor = clear.Average(.8, 0), blockedColor = blocked.Average(.8, 0);
        const auto cutoutColor = cutout.Average(.8, 0), restoredColor = restored.Average(.8, 0);
        const auto mirrorColor = mirrored.Average(.8, 0);
        const auto& mirrorStats = mirrored.m_Stats.m_DiffuseGI;
        Check(std::abs(static_cast<int>(mirrorColor[1]) - static_cast<int>(blockedColor[1])) <= 2 &&
            mirrorStats.m_DynamicTopologyBuilds == 0 && mirrorStats.m_DynamicRefitPrimitives == 1 &&
            mirrorStats.m_DynamicUploadRanges > 0 && mirrorStats.m_StaticGeometryUploadBytes == 0,
            "mirrored blocker did not preserve occlusion through a rigid-range refit");
        std::cout << "DiffuseGIProof {\"disabled_R\":" << off[0] << ",\"bounce_R\":" << on[0]
                  << ",\"bounce_G\":" << on[1] << ",\"recolored_G\":" << recolored[1]
                  << ",\"light_off_G\":" << dark[1] << ",\"clear_G\":" << clearColor[1]
                  << ",\"blocked_G\":" << blockedColor[1] << ",\"cutout_G\":" << cutoutColor[1]
                  << ",\"restored_G\":" << restoredColor[1] << ",\"probes\":" << bounce.m_Stats.m_DiffuseGI.m_ProbeCount
                  << ",\"rays\":" << bounce.m_Stats.m_DiffuseGI.m_PrimaryRays << "}\n";
        Check(off[0] <= 1 && on[0] > on[1] + 6 && recolored[1] > recolored[0] + 6 && dark[1] <= 1 &&
            lightMoved.Average(.8, 0)[1] <= 1 && clearColor[1] > blockedColor[1] + 4 &&
            cutoutColor[1] > blockedColor[1] + 4 && restoredColor[1] > blockedColor[1] + 4,
            "diffuse GI offscreen, recolor, light motion, mask or blocker pixels failed");
        Check(bounce.m_Stats.m_VisiblePrimitiveCount == 1 && bounce.m_Stats.m_DiffuseGI.m_TracedTriangles == 4 &&
            bounce.m_Stats.m_DiffuseGI.m_UpdatedProbes > 0 && stationary.m_Stats.m_DiffuseGI.m_UpdatedProbes == 0 &&
            stationary.Average(.8, 0) == on && green.m_Stats.m_DiffuseGI.m_GeometryUploadBytes > 0 &&
            lightOff.m_Stats.m_DiffuseGI.m_UpdatedProbes > 0 && lightOff.m_Stats.m_DiffuseGI.m_GeometryUploadBytes == 0 &&
            lightMoved.m_Stats.m_DiffuseGI.m_UpdatedProbes > 0 && lightMoved.m_Stats.m_DiffuseGI.m_GeometryUploadBytes == 0 &&
            blocked.m_Stats.m_DiffuseGI.m_UpdatedProbes > 0 && restored.m_Stats.m_DiffuseGI.m_StaticGeometryUploadBytes == 0 &&
            restored.m_Stats.m_DiffuseGI.m_MovingGeometryUploadBytes > 0, "diffuse GI scene and submitted cache counters failed");
        Check(coarse.m_Stats.m_DiffuseGI.m_ProbeCount < restored.m_Stats.m_DiffuseGI.m_ProbeCount &&
            coarse.m_Stats.m_DiffuseGI.m_ProbeBufferBytes < restored.m_Stats.m_DiffuseGI.m_ProbeBufferBytes &&
            coarse.m_Stats.m_DiffuseGI.m_PrimaryRays < restored.m_Stats.m_DiffuseGI.m_PrimaryRays &&
            coarse.m_Stats.m_DiffuseGI.m_GeometryUploadBytes == 0 && coarseAgain.m_Stats.m_DiffuseGI.m_UpdatedProbes == 0,
            "diffuse GI grid spacing or stationary update budget failed");
        Check(glass.Average(.8, 0)[1] > blockedColor[1] + 4 && glass.m_Stats.m_DiffuseGI.m_TracedTriangles == 4,
            "thin glass blocked diffuse GI as an opaque wall");
    }

    void CheckReceiverClipping()
    {
        using ShadowReceiver::ClipEdges;
        using ShadowReceiver::ClipResult;
        const auto box = [](Vector3 half) {
            std::array<Vector3, 8> corners;
            for (unsigned i = 0; i < 8; ++i)
                corners[i] = {i & 1 ? half.X() : -half.X(), i & 2 ? half.Y() : -half.Y(),
                              i & 4 ? half.Z() : -half.Z()};
            return corners;
        };
        const auto unit = box({1, 1, 1});
        unsigned evaluations = 0, points = 0;
        const auto bounds = [&](Vector3 p) {
            ++evaluations;
            return std::array{1 + p.X(), 1 - p.X(), 1 + p.Y(), 1 - p.Y(), 1 + p.Z(), 1 - p.Z()};
        };
        const auto count = [&](Vector3) { ++points; };
        Check(ClipEdges(unit, bounds, count) == ClipResult::Inside && evaluations == 8 && points == 8,
            "boundary vertices must be included exactly once");
        auto beyond = unit;
        for (auto& p : beyond) p = p + Vector3(3, 0, 0);
        points = 0;
        Check(ClipEdges(beyond, bounds, count) == ClipResult::Outside && points == 0,
            "receiver outside a common plane survived clipping");
        // Both endpoints of each crossing edge are outside, but on different sides.
        bool low = false, high = false;
        const auto collect = [&](Vector3 p) {
            ++points;
            Check(std::abs(p.X()) <= 1.0000001, "receiver exceeded the clipping face");
            low |= std::abs(p.X() + 1) < 1e-7;
            high |= std::abs(p.X() - 1) < 1e-7;
        };
        Check(ClipEdges(box({2, .3, .7}), bounds, collect) == ClipResult::Partial &&
                low && high && points == 8, "straddling receiver lost an edge intersection");
        // No vertex of the large receiver is inside. The frustum contributes all the vertices.
        points = 0;
        Check(ClipEdges(box({2, 2, 2}), bounds, count) == ClipResult::Partial && points == 0,
            "containing receiver skipped the reciprocal clip");
        const auto slice = [](Vector3 p) { return std::array{.125 - p.Z()}; };
        unsigned cuts = 0;
        const auto near = [&](Vector3 p) { cuts += std::abs(.125 - p.Z()) < 1e-7; };
        Check(ClipEdges(unit, slice, near) == ClipResult::Partial && cuts == 4,
            "near virtual-shadow slice lost boundary vertices");
    }

    void CheckTwoSidedLeaf(ProofRenderer& renderer)
    {
        Scene::World world;
        // A downward-facing leaf can receive sky through its upper side.
        // Reversing the winding must not change the result for a two-sided sheet.
        Plane(world, "Leaf", {-.52, 0, .5}, .21, {1, 1, 1, 1}).SetLoadedMaterialHandle({55, 1});
        Plane(world, "Reversed leaf", {.52, 0, .5}, .21, {1, 1, 1, 1}, {0, 0, 1})
            .SetLoadedMaterialHandle({55, 1});
        Plane(world, "Opaque control", {0, 0, .5}, .21, {1, 1, 1, 1}).SetLoadedMaterialHandle({17, 1});
        auto& sky = world.ResolveActor(world.SpawnActor("Sky only"))->AddComponent<Scene::SkyLightComponent>();
        auto lighting = sky.GetLightingSettings();
        lighting.m_SkyColor = {1, 1, 1, 1};
        lighting.m_GroundColor = {0, 0, 0, 1};
        lighting.m_Intensity = 1;
        Check(sky.SetLightingSettings(lighting), "cannot set sky-only leaf fixture");
        renderer.Build(world);
        SceneLightingOptions options;
        const auto lit = renderer.Render(world, options, LightingDebugView::Lit, "foliage-transmitted-sky");
        const auto a = lit.Average(-.52, 0), b = lit.Average(.52, 0), opaque = lit.Average(0, 0);
        Check(a[1] > 60 && b[1] > 60 && opaque[1] < 8, "leaf did not transmit sky or opaque surface leaked");
        Check(std::abs(int(a[1]) - int(b[1])) < 5, "two-sided leaf changed with winding");
        lighting.m_SkyColor = {0, 0, 0, 1};
        Check(sky.SetLightingSettings(lighting), "cannot darken sky for leaf control");
        const auto dark = renderer.Render(world, options, LightingDebugView::Lit, "foliage-no-sky");
        Check(dark.Average(-.52, 0)[1] < 8 && dark.Average(.52, 0)[1] < 8,
            "leaf transmission added light without a source");
    }

    void CheckSkyDrivenDiffuseGI(ProofRenderer& renderer)
    {
        Scene::World world;
        Plane(world, "Indoor GI receiver", {0, 0, .8}, .5, {1, 1, 1, 1});
        auto& relay = Plane(world, "Sky-facing diffuse relay", {.58, 0, 0}, .65, {1, 1, 1, 1}, {0, 0, 1});
        auto& sky = world.ResolveActor(world.SpawnActor("Visible white sky"))->AddComponent<Scene::SkyLightComponent>();
        auto hemisphere = sky.GetLightingSettings();
        hemisphere.m_SkyColor = hemisphere.m_GroundColor = {1, 1, 1, 1};
        hemisphere.m_Intensity = 1.5f;
        Check(sky.SetLightingSettings(hemisphere), "could not configure sky transport fixture");
        renderer.Build(world);
        SceneLightingOptions options;
        options.m_bEnableDiffuseGI = true;
        options.m_DiffuseGIProbeSpacing = .5f;
        options.m_DiffuseGIProbesPerFrame = 0;
        const auto capture = [&](const char* name) {
            return renderer.Render(world, options, LightingDebugView::DiffuseGI, name);
        };
        options.m_bEnableDiffuseGISecondBounce = false;
        const auto first = capture("gi-sky-primary-only");
        options.m_bEnableDiffuseGISecondBounce = true;
        const auto white = capture("gi-sky-white-relay");
        relay.SetMaterialBaseColor({1, .05f, .05f, 1});
        const auto red = capture("gi-sky-red-relay");
        // With half-metre probes the near segment is 1.25 m. The roof is
        // 2.6 m above the relay and outside the camera's depth range.
        auto& roof = Plane(world, "Distant sky blocker", {0, 0, 2.6}, 18, {0, 0, 0, 1});
        const auto blocked = capture("gi-sky-roof-beyond-near-trace");
        auto roofTransform = roof.GetRelativeTransform();
        roofTransform.SetLocation({0, 39, 2.6});
        roof.SetRelativeTransform(roofTransform);
        const auto restored = capture("gi-sky-roof-away");
        hemisphere.m_Intensity = 0;
        Check(sky.SetLightingSettings(hemisphere), "could not disable sky transport fixture");
        options.m_DiffuseGIProbesPerFrame = 1;
        const auto off = capture("gi-sky-off-budgeted");
        const auto pixel = [](const Capture& frame) { return frame.Average(.43, 0); };
        const auto w = pixel(white), r = pixel(red);
        std::cout << "DiffuseGISkyTransportProof {\"first\":" << pixel(first)[0] << ",\"white\":" << w[0]
                  << ",\"red\":" << r[0] << ",\"redGreen\":" << r[1] << ",\"roof\":" << pixel(blocked)[0]
                  << ",\"restored\":" << pixel(restored)[0] << ",\"skyOff\":" << pixel(off)[0]
                  << ",\"secondaryOnlyUpdates\":" << off.m_Stats.m_DiffuseGI.m_SecondaryOnlyUpdatedProbes << "}\n";
        Check(pixel(first)[0] <= 1 && w[0] > 12 && w[0] == w[1] && r[0] > r[1] + 10 &&
            std::abs(static_cast<int>(r[0]) - static_cast<int>(w[0])) <= 2,
            "sky transport bypassed a material reflection or appeared in the first-only trace");
        Check(pixel(blocked)[0] <= 2 && std::abs(static_cast<int>(pixel(restored)[0]) - static_cast<int>(r[0])) <= 2 &&
            pixel(off)[0] <= 1 && off.m_Stats.m_DiffuseGI.m_UpdatedProbes == 0 &&
            off.m_Stats.m_DiffuseGI.m_SecondaryOnlyUpdatedProbes == 1 && off.m_Stats.m_DiffuseGI.m_SecondaryPublishedProbes == 0,
            "a roof beyond the secondary surface range or a budgeted sky-off frame leaked sky transport");
    }

    void CheckSecondaryProbeScheduling()
    {
        const GIProbeGrid grid{Vector3::Zero(), {9, 2, 2}, 1};
        GIProbeSource pose{.m_Id = {1, 1, 1}, .m_Bounds = Box({-.1, -.1, -.1}, {.1, .1, .1}),
            .m_Signature = 1, .m_SurfaceSignature = 1, .m_PoseMotion = .01, .m_bSkinned = true, .m_bMoving = true};
        const auto tick = [&](const GIProbeHistory* previous, std::uint64_t frame, std::uint32_t budget,
            DiffuseGIStats& stats, bool secondBounce, std::uint64_t skyStamp = 0) {
            return ScheduleGIProbes(previous, grid, {pose}, 1, Vector3::Zero(), Vector3::Zero(), frame, budget,
                stats, false, {}, 16, secondBounce, skyStamp, skyStamp != 0);
        };
        constexpr std::uint32_t primaryMask = ~0xfcu;
        const auto secondaryVisibility = [](const GIProbeSchedule& frame) { return (frame.m_PixelStatus[4] >> 2u) & 63u; };
        DiffuseGIStats firstStats, secondStats;
        auto first = tick(nullptr, 1, 0, firstStats, false);
        auto second = tick(nullptr, 1, 0, secondStats, true);
        Check(secondaryVisibility(second) == 63, "secondary-only schedule did not start with a settled cache");
        for (std::uint64_t frame = 2; frame <= 34; ++frame)
        {
            pose.m_Signature = frame;
            firstStats = secondStats = {};
            first = tick(&first.m_History, frame, 1, firstStats, false);
            second = tick(&second.m_History, frame, 1, secondStats, true);
            const auto samePrimary = std::equal(first.m_PixelStatus.begin(), first.m_PixelStatus.end(),
                second.m_PixelStatus.begin(), [](auto a, auto b) { return (a & primaryMask) == (b & primaryMask); });
            // Identical primary index, blend flag and progress. Only the second run
            // has secondary endpoints that can be carried over into the pose update.
            const bool sameUpdates = std::equal(first.m_Updates.begin(), first.m_Updates.end(),
                second.m_Updates.begin(), second.m_Updates.end(), [](auto a, auto b) {
                    return (a & GIProbeBlendSecondary) == 0 && a == (b & ~GIProbeBlendSecondary);
                });
            if (frame == 2)
                Check(second.m_Updates.size() == 1 && (second.m_Updates.front() & GIProbeBlendSecondary) != 0u,
                    "a warm secondary lobe lost its previous endpoint");
            Check(sameUpdates && samePrimary && secondStats.m_PrimaryRays == DiffuseGIPrimaryRays &&
                secondStats.m_SecondaryOnlyUpdatedProbes == 0 && secondStats.m_SecondaryOnlyDeferredProbes > 0,
                "continuous pose work evicted primary probe work from the budget");
            if (frame == 2)
                Check(secondaryVisibility(second) == 63 && secondStats.m_SecondaryInvalidatedProbes == 0,
                    "a comparable pose immediately erased secondary transport");
            if (frame == 18)
                Check(secondaryVisibility(second) > 0 && secondaryVisibility(second) < 63,
                    "continuously stale secondary transport did not decay");
        }
        Check(secondaryVisibility(second) == 0 && secondStats.m_SecondaryExpiredProbes > 0,
            "continuously changing geometry indefinitely retained secondary transport");

        bool republished = false;
        for (std::uint64_t frame = 35; frame < 95; ++frame)
        {
            secondStats = {};
            second = tick(&second.m_History, frame, 1, secondStats, true);
            if (secondStats.m_SecondaryOnlyUpdatedProbes)
                Check(secondStats.m_PrimaryRays == 0 && secondStats.m_SecondaryRayBudget == DiffuseGISecondaryRays &&
                    (second.m_Updates.front() & 0x40000000u) != 0,
                    "a secondary-only refresh wrote primary trace work");
            republished |= secondaryVisibility(second) != 0;
        }
        Check(republished && secondStats.m_SecondaryDeferredProbes == 0,
            "stopping pose motion did not allow secondary-only work to converge");
        secondStats = {};
        const auto skyAdded = tick(&second.m_History, 95, 0, secondStats, true, 42);
        secondStats = {};
        const auto skyOff = tick(&skyAdded.m_History, 96, 1, secondStats, true, 0);
        Check(secondStats.m_SecondaryPublishedProbes == 0 && secondStats.m_SecondaryInvalidatedProbes == grid.Count() &&
            secondStats.m_UpdatedProbes == 0 && secondStats.m_SecondaryOnlyUpdatedProbes == 1 && (skyOff.m_PixelStatus[4] & 1u),
            "turning off sky lighting retained stale secondary light or invalidated primary lighting");
        std::cout << "DiffuseGISecondaryBudgetProof {\"poseFrames\":33,\"primaryBudget\":1,\"staleFrames\":32,\"skyInvalidated\":"
                  << secondStats.m_SecondaryInvalidatedProbes << "}\n";
    }

    void CheckPosedRangeVisibility(ProofRenderer& renderer)
    {
        Scene::World world;
        auto& mesh = Plane(world, "Joint boundaries", {0,0,.5}, 1., {1,.1f,.05f,1});
        mesh.SetLoadedStaticMeshHandle({424,1});
        const auto pose = [&](double left, double right) {
            mesh.SetSkinPose({{Matrix4x4::Translation({left,0,0}), Matrix4x4::Translation({right,0,0})},
                Bounds::FromBox(Box({left-.25,-.25,0}, {right+.25,.25,0}))});
        };
        pose(0,0);
        renderer.Build(world);
        const auto base = renderer.Render(world, {}, LightingDebugView::Lit, "ranges-rest");
        pose(-4,4);
        const auto mixed = renderer.Render(world, {}, LightingDebugView::Lit, "ranges-mixed");
        pose(0,4);
        const auto left = renderer.Render(world, {}, LightingDebugView::Lit, "ranges-left");
        pose(-4,0);
        const auto right = renderer.Render(world, {}, LightingDebugView::Lit, "ranges-right");
        Check(base.PeakRed(0,0) > 160 && mixed.m_Bgra == base.m_Bgra && left.m_Bgra == base.m_Bgra &&
            right.m_Bgra == base.m_Bgra && base.m_Stats.m_CameraRejectedTriangles == 0 &&
            mixed.m_Stats.m_CameraRejectedTriangles == 8192 && left.m_Stats.m_CameraRejectedTriangles == 4096 &&
            right.m_Stats.m_CameraRejectedTriangles == 4096 && mixed.m_Stats.m_RasterRangeBuildTriangles == 0,
            "joint bounds dropped a blended vertex or retained an earlier pose");
        std::cout << "PosedRangeProof {\"rejected\":" << mixed.m_Stats.m_CameraRejectedTriangles
                  << ",\"matchingViews\":3}\n";
    }

    void CheckMovingSkinGeometry(ProofRenderer& renderer)
    {
        Scene::World world;
        Plane(world, "Moving geometry receiver", {.40, 0, .85}, .42, {1, 1, 1, 1});
        Sun(world, {0, 0, 1}, 12);
        const auto skinned = [&](const char* name, Vector3 location, bool cutout) -> Scene::StaticMeshComponent& {
            auto& mesh = Plane(world, name, location, 1, {1, .2f, .1f, 1}, {0, 0, 1});
            mesh.SetLoadedStaticMeshHandle({12, 1});
            if (cutout) mesh.SetLoadedMaterialHandle({1, 1});
            mesh.SetSkinPose({{Matrix4x4::Identity()}, Bounds::FromBox(Box({-.2, -.2, 0}, {.2, .2, 0}))});
            return mesh;
        };
        auto& first = skinned("Skinned opaque first", {1.10, 0, .20}, false);
        skinned("Skinned opaque second", {1.30, .5, .20}, false);
        auto& masked = skinned("Skinned masked", {1.30, -.5, .20}, true);
        renderer.Build(world);
        SceneLightingOptions options;
        options.m_bEnableDiffuseGI = true;
        options.m_DiffuseGIProbeSpacing = .5f;
        options.m_DiffuseGIProbesPerFrame = 8;
        options.m_DiffuseGISkinProxyCell = .05f;
        options.m_DiffuseGISkinUpdateInterval = 1;
        const auto packed = renderer.Render(world, options, LightingDebugView::DiffuseGI, "gi-skin-proxy");
        first.SetSkinPose({{Matrix4x4::Translation({.1, 0, 0})}, Bounds::FromBox(Box({-.1, -.2, 0}, {.3, .2, 0}))});
        const auto posed = renderer.Render(world, options, LightingDebugView::DiffuseGI, "gi-skin-range-refit");
        options.m_DiffuseGISkinProxyCell = 0;
        const auto reference = renderer.Render(world, options, LightingDebugView::DiffuseGI, "gi-skin-reference");
        const auto& proxyStats = packed.m_Stats.m_DiffuseGI;
        const auto& posedStats = posed.m_Stats.m_DiffuseGI;
        const auto& referenceStats = reference.m_Stats.m_DiffuseGI;
        constexpr auto triangles = 32 * 32 * 2;
        Check(proxyStats.m_DynamicTopologyBuilds == 1 && proxyStats.m_DynamicSharedPrototypeCount == 2 &&
            proxyStats.m_DynamicReferenceTriangles == triangles * 3 && proxyStats.m_MovingTracedTriangles > triangles &&
            proxyStats.m_MovingTracedTriangles < proxyStats.m_DynamicReferenceTriangles &&
            proxyStats.m_DynamicMaxProxyPoseError > 0 && proxyStats.m_DynamicOpaqueAreaRatio > .5 &&
            referenceStats.m_MovingTracedTriangles == triangles * 3 && referenceStats.m_DynamicMaxProxyPoseError == 0,
            "shared skinned source, exact MASK, proxy error or full reference counters failed");
        Check(posedStats.m_DynamicTopologyBuilds == 0 && posedStats.m_DynamicRefitPrimitives == 1 &&
            posedStats.m_DynamicUploadRanges >= 2 && posedStats.m_StaticGeometryUploadBytes == 0 &&
            posedStats.m_MovingGeometryUploadBytes > 0 && posedStats.m_MovingGeometryUploadBytes < proxyStats.m_MovingGeometryUploadBytes,
            "skinned pose refit did not limit upload to its existing geometry ranges");

        // Refitting an exact, masked 32x32 grid must not resend its material,
        // texels or three copies of every shared vertex with each triangle.
        masked.SetSkinPose({{Matrix4x4::Translation({.06, 0, 0})}, Bounds::FromBox(Box({-.14, -.2, 0}, {.26, .2, 0}))});
        const auto compact = renderer.Render(world, options, LightingDebugView::DiffuseGI, "gi-skin-indexed-refit");
        const auto& upload = compact.m_Stats.m_DiffuseGI;
        Check(upload.m_DynamicRefitPrimitives == 1 && upload.m_DynamicTopologyBuilds == 0 &&
            upload.m_MovingGeometryUploadBytes > 0 && upload.m_MovingGeometryUploadBytes < triangles * 64 &&
            upload.m_MovingBorrowedOpacityBytes == 0 && upload.m_DynamicMovingBufferAllocations == 0,
            "indexed GI pose update repacked static triangle attributes");

        skinned("Skinned masked membership growth", {1.50, -.35, .36}, true);
        const auto grown = renderer.Render(world, options, LightingDebugView::DiffuseGI, "gi-skin-membership-growth");
        const auto& growth = grown.m_Stats.m_DiffuseGI;
        Check(growth.m_DynamicTopologyBuilds == 1 && growth.m_DynamicRetainedEntries == 3 &&
            growth.m_DynamicEntryBuilds == 1 && growth.m_DynamicInitialRefits == 1 &&
            growth.m_MovingTracedTriangles == triangles * 4 && growth.m_DynamicMovingGpuCopyBytes > 0 &&
            growth.m_DynamicReusedMovingBytes >= growth.m_DynamicMovingGpuCopyBytes &&
            growth.m_MovingGeometryUploadBytes < growth.m_DynamicMovingGpuCopyBytes,
            "moving GI arena growth did not migrate retained masked geometry without uploading it again");
    }

    void CheckPendingPoseIsolation(ProofRenderer& renderer)
    {
        // A moving red reflector is behind the near plane. Its only path to the
        // camera is indirect light, so identical surface draws cannot mask stale GI.
        const auto run = [&](bool overlap) {
            Scene::World world;
            Plane(world, "White receiver", {0, 0, .8}, .94, {1, 1, 1, 1});
            auto& relay = Plane(world, "Moving red reflector", {0, 0, -.12}, 3.5, {1, .005f, .002f, 1}, {0, 0, 1});
            relay.SetLoadedStaticMeshHandle({12, 1});
            const auto pose = [&](double offset) {
                relay.SetSkinPose({{Matrix4x4::Translation({offset, 0, 0})},
                    Bounds::FromBox(Box({offset-.2, -.2, 0}, {offset+.2, .2, 0}))});
            };
            pose(.37);
            renderer.Build(world);
            SceneLightingOptions options;
            options.m_bEnableDiffuseGI = true;
            options.m_DiffuseGIProbeSpacing = .28f;
            options.m_DiffuseGISkinUpdateInterval = 1;
            options.m_DiffuseGIProbesPerFrame = 0;
            options.m_LocalLights.push_back({.m_Position = {0, 0, .36}, .m_Intensity = 4, .m_Range = 1.35f});
            const auto warmup = renderer.Render(world, options, LightingDebugView::DiffuseGI, "");
            pose(0.);
            const auto next = [&] {
                if (!overlap) return;
                pose(-.38);
                const auto other = renderer.Render(world, options, LightingDebugView::DiffuseGI, "gi-pending-other");
                Check(other.m_Stats.m_DiffuseGI.m_DynamicTopologyBuilds == 1,
                    "second unsubmitted view did not isolate its moving geometry");
            };
            const auto held = renderer.Render(world, options, LightingDebugView::DiffuseGI,
                overlap ? "gi-pending-retained" : "gi-pending-reference", 0, nullptr, 0, 0, nullptr, next);
            Check(held.Average(0,0)[0] > warmup.Average(0,0)[0] + 4, "pose test lacks a visible indirect contribution");
            return held.Average(0,0);
        };
        const auto reference = run(false);
        const auto deferred = run(true);
        Check(reference == deferred, "a second view overwrote unrecorded GI pose data");
    }

    void CheckDiffuseGISecondBounce(ProofRenderer& renderer)
    {
        Scene::World world;
        Plane(world, "Probe-lit receiver", {0, 0, .8}, .5, {1, 1, 1, 1});
        // Sunlight travels along the horizontal axis. The floor relay is
        // perpendicular to its incoming direction and lights only by reflection.
        auto& relay = Plane(world, "Diffuse relay", {.58, 0, 0}, .65, {1, 1, 1, 1}, {0, 0, 1});
        Plane(world, "Sunlit offscreen wall", {1.2, 0, .46}, .65, {1, 1, 1, 1}, {-1, 0, 0});
        auto& blocker = Plane(world, "Movable absorber", {.84, 2.5, .42}, .55, {0, 0, 0, 1}, {-1, 0, 0});
        auto& sun = Sun(world, {-1, 0, 0}, 15);
        renderer.Build(world);

        SceneLightingOptions options;
        options.m_bEnableDiffuseGI = true;
        options.m_DiffuseGIProbeSpacing = .5f;
        options.m_DiffuseGIProbesPerFrame = 0;
        const auto capture = [&](const char* name) {
            return renderer.Render(world, options, LightingDebugView::DiffuseGI, name);
        };
        const auto white = capture("gi-two-bounce-white");
        const auto still = capture("gi-two-bounce-stationary");
        options.m_bEnableDiffuseGISecondBounce = false;
        const auto first = capture("gi-one-bounce-reference");
        relay.SetMaterialBaseColor({1, .04f, .04f, 1});
        const auto firstTint = capture("gi-one-bounce-tint-control");
        options.m_bEnableDiffuseGISecondBounce = true;
        const auto tint = capture("gi-two-bounce-tint");

        auto transform = blocker.GetRelativeTransform();
        transform.SetLocation({.84, 0, .42});
        blocker.SetRelativeTransform(transform);
        options.m_DiffuseGIProbesPerFrame = 1;
        const auto lag = capture("gi-two-bounce-blocked-budgeted");
        options.m_DiffuseGIProbesPerFrame = 0;
        const auto blocked = capture("gi-two-bounce-blocked-full");
        transform.SetLocation({.84, 2.5, .42});
        blocker.SetRelativeTransform(transform);
        const auto restored = capture("gi-two-bounce-restored");
        sun.SetLightEnabled(false);
        options.m_DiffuseGIProbesPerFrame = 1;
        const auto dark = capture("gi-two-bounce-light-off");

        Scene::World darkWorld;
        Plane(darkWorld, "New unlit receiver", {0, 0, .8}, .5, {1, 1, 1, 1});
        const auto switched = renderer.Render(darkWorld, options, LightingDebugView::DiffuseGI, "gi-two-bounce-scene-switch");
        const auto pixel = [](const Capture& frame) { return frame.Average(.43, 0); };
        const auto a = pixel(first), b = pixel(white), aTint = pixel(firstTint), bTint = pixel(tint);
        const auto difference = [](unsigned x, unsigned y) { return static_cast<int>(x) - static_cast<int>(y); };
        const int whiteGain = difference(b[0], a[0]);
        const int redGain = difference(bTint[0], aTint[0]);
        const int greenGain = difference(bTint[1], aTint[1]);
        const int blueGain = difference(bTint[2], aTint[2]);
        std::cout << "DiffuseGISecondBounceProof {\"first\":" << a[0] << ",\"whiteGain\":" << whiteGain
                  << ",\"redGain\":" << redGain << ",\"greenGain\":" << greenGain << ",\"blueGain\":" << blueGain
                  << ",\"budgetedBlocked\":" << pixel(lag)[0] << ",\"blocked\":" << pixel(blocked)[0]
                  << ",\"lightOff\":" << pixel(dark)[0] << ",\"sceneSwitch\":" << pixel(switched)[0]
                  << ",\"invalidatedProbes\":" << lag.m_Stats.m_DiffuseGI.m_SecondaryInvalidatedProbes << "}\n";
        Check(a[0] > 20 && aTint == a && whiteGain >= 4 && whiteGain < static_cast<int>(a[0]) &&
            b[0] == b[1] && b[1] == b[2] && std::abs(whiteGain - redGain) <= 1 &&
            greenGain >= 0 && blueGain >= 0 && redGain >= greenGain + 3 && redGain >= blueGain + 3,
            "two-bounce GI did not add bounded RGB transport distinct from one-bounce GI");
        Check(white.m_Stats.m_DiffuseGI.m_SecondaryRayBudget == white.m_Stats.m_DiffuseGI.m_UpdatedProbes * DiffuseGISecondaryRays &&
            white.m_Stats.m_DiffuseGI.m_SecondaryPublishedProbes > 0 && first.m_Stats.m_DiffuseGI.m_SecondaryPublishedProbes == 0 &&
            first.m_Stats.m_DiffuseGI.m_SecondaryRayBudget == 0 && still.m_Stats.m_DiffuseGI.m_UpdatedProbes == 0 &&
            still.m_Bgra == white.m_Bgra && lag.m_Stats.m_DiffuseGI.m_UpdatedProbes == 1 &&
            lag.m_Stats.m_DiffuseGI.m_SecondaryInvalidatedProbes > 0 && pixel(lag)[0] < bTint[0] / 3 &&
            pixel(blocked)[0] < bTint[0] / 3 && std::abs(difference(pixel(restored)[0], bTint[0])) <= 2 &&
            dark.m_Stats.m_DiffuseGI.m_SecondaryPublishedProbes == 0 && pixel(dark)[0] <= 1 && pixel(switched)[0] <= 1,
            "two-bounce GI failed the disabled, budgeted blocker, stable, light-off or world-reset case");
    }

    void CheckGIHistorySchedule()
    {
        const GIProbeGrid grid{{0, 0, 0}, {6, 2, 2}, 1};
        const GIProbeSource pose{.m_Id = {1, 1, 1}, .m_Bounds = Box({-.1, -.1, -.1}, {.1, .1, .1}),
            .m_Signature = 1, .m_SurfaceSignature = 11, .m_bSkinned = true, .m_bMoving = true};
        const auto tick = [&](const GIProbeHistory* previous, std::vector<GIProbeSource> sources,
                              std::uint64_t frame, std::uint64_t light, std::uint32_t budget, DiffuseGIStats& stats,
                              bool skyVisibility = false) {
            return ScheduleGIProbes(previous, grid, std::move(sources), light, Vector3::Zero(), Vector3::Zero(), frame, budget,
                stats, skyVisibility);
        };
        DiffuseGIStats stats;
        const auto warm = tick(nullptr, {pose}, 1, 1, 0, stats);
        auto changed = pose;
        changed.m_Signature = 2;
        stats = {};
        const auto identical = tick(&warm.m_History, {changed}, 2, 1, 1, stats);
        const auto available = [](std::uint32_t status) { return status & 0x00ffffffu; };
        Check(stats.m_StaleHistoryProbes > 0 && std::equal(identical.m_PixelStatus.begin(), identical.m_PixelStatus.end(),
            warm.m_PixelStatus.begin(), [&](auto a, auto b) { return available(a) == available(b); }),
            "pending probes published a different pixel weight for an identical pose");

        changed.m_Signature = 3;
        changed.m_PoseMotion = .05;
        stats = {};
        const auto firstSmallStep = tick(&warm.m_History, {changed}, 2, 1, 1, stats);
        Check((firstSmallStep.m_PixelStatus[1] & 1u) != 0 && stats.m_ContinuousPoseChanges == 1,
            "a bounded pose refit removed valid probe history");
        changed.m_Signature = 4;
        stats = {};
        const auto accumulated = tick(&firstSmallStep.m_History, {changed}, 3, 1, 1, stats);
        Check((accumulated.m_PixelStatus[1] & 1u) != 0 && (accumulated.m_PixelStatus[5] & 1u) != 0 &&
            stats.m_ProbeHistoriesDiscarded == 0,
            "continuous small pose refits accumulated into a discontinuous history drop");
        auto teleported = changed;
        ++teleported.m_Signature;
        teleported.m_InstanceOrigin = {.75, 0, 0};
        stats = {};
        const auto afterTeleport = tick(&accumulated.m_History, {teleported}, 4, 1, 1, stats);
        Check(afterTeleport.m_PixelStatus[1] == 0 && (afterTeleport.m_PixelStatus[5] & 1u) != 0 &&
            stats.m_DiscontinuousPoseChanges == 1 && stats.m_ProbeHistoriesDiscarded > 0,
            "a skinned teleport kept obsolete lighting or cleared an unrelated probe");

        changed.m_SurfaceSignature = 12;
        changed.m_PoseMotion = 0;
        stats = {};
        const auto changedSurface = tick(&warm.m_History, {changed}, 2, 1, 1, stats);
        Check(changedSurface.m_PixelStatus[1] == 0 && (changedSurface.m_PixelStatus[5] & 1u) != 0,
            "a material or proxy change was accepted as a small pose refit");

        auto wall = pose;
        wall.m_Id = {2, 1, 1};
        wall.m_bSkinned = false;
        wall.m_bMoving = false;
        wall.m_bPending = true;
        stats = {};
        const auto newWall = tick(&warm.m_History, {pose, wall}, 2, 1, 1, stats);
        Check(newWall.m_Updates.empty() && newWall.m_PixelStatus[1] == 0 && (newWall.m_PixelStatus[5] & 1u) != 0,
            "an unpublished static occluder kept old light or invalidated a remote probe");
        wall.m_bPending = false;
        stats = {};
        const auto completeWall = tick(nullptr, {wall}, 1, 1, 0, stats);
        ++wall.m_Signature;
        stats = {};
        const auto movedWall = tick(&completeWall.m_History, {wall}, 2, 1, 1, stats);
        Check(movedWall.m_PixelStatus[1] == 0 && (movedWall.m_PixelStatus[5] & 1u) != 0,
            "a moved door or other rigid occluder kept obsolete lighting history");
        stats = {};
        const auto lightOff = tick(&warm.m_History, {pose}, 2, 2, 1, stats);
        Check(lightOff.m_PixelStatus[1] == 0 && lightOff.m_PixelStatus[5] == 0 && stats.m_StaleHistoryProbes == 0 &&
            stats.m_DirectionalLightInvalidatedProbes == grid.Count(),
            "a changed directional light exposed the previous lighting stamp's radiance");

        stats = {};
        const auto skyWarm = tick(nullptr, {pose}, 1, 1, 0, stats, true);
        stats = {};
        const auto skyRelight = tick(&skyWarm.m_History, {pose}, 2, 2, 1, stats, true);
        Check(available(skyRelight.m_PixelStatus[1]) == 0xff02u,
            "a light-only change discarded sky visibility from valid geometry");
        wall.m_bPending = true;
        stats = {};
        const auto skyNewWall = tick(&skyWarm.m_History, {pose, wall}, 2, 1, 1, stats, true);
        Check(skyNewWall.m_PixelStatus[1] == 0 && available(skyNewWall.m_PixelStatus[5]) == 0x00ffff03u,
            "unpublished geometry did not clear local sky history or spilled invalidation into its neighbour");
        wall.m_bPending = false;
        stats = {};
        const auto skyReadyWall = tick(&skyNewWall.m_History, {pose, wall}, 3, 1, 1, stats, true);
        Check(stats.m_RemoteStaticProbeRefreshes > 0 && available(skyReadyWall.m_PixelStatus[5]) == 0x00ffff03u &&
            skyReadyWall.m_History.m_Slots[5].m_PendingSince != 0,
            "published static geometry did not schedule a bounded-budget repair of existing distant bounce history");
        auto drained = skyReadyWall;
        for (std::uint64_t frame = 4; frame <= grid.Count() + 4u && stats.m_DeferredProbes; ++frame)
        {
            const auto remaining = stats.m_DeferredProbes;
            stats = {};
            drained = tick(&drained.m_History, {pose, wall}, frame, 1, 1, stats, true);
            Check(stats.m_RemoteStaticProbeRefreshes == 0 && stats.m_UpdatedProbes <= 1 && stats.m_DeferredProbes < remaining,
                "unchanged static geometry rescheduled or exceeded its distant refresh budget");
        }
        Check(stats.m_DeferredProbes == 0, "deferred distant static probes did not converge after publication");
        stats = {};
        const auto skyCold = tick(nullptr, {pose}, 1, 1, 1, stats, true);
        Check(available(skyCold.m_PixelStatus[0]) == 3 && skyCold.m_PixelStatus[1] == 0,
            "a new sky probe appeared at full strength or an unwritten slot was marked valid");
        stats = {};
        const auto skyNext = tick(&skyCold.m_History, {pose}, 2, 1, 1, stats, true);
        Check(available(skyNext.m_PixelStatus[0]) == 0x00151503u && available(skyNext.m_PixelStatus[1]) == 3,
            "sky and radiance history did not gain their first fade step while new coverage started at zero");

        auto largerGrid = grid;
        ++largerGrid.m_Size[2];
        stats = {};
        const auto grew = ScheduleGIProbes(&skyWarm.m_History, largerGrid, {pose}, 1, Vector3::Zero(),
            Vector3::Zero(), 2, 1, stats, true);
        Check(stats.m_ProbeHistoriesMigrated == grid.Count() && grew.m_HistoryCopies.size() == 1 &&
            grew.m_HistoryCopies[0].m_Count == grid.Count() && available(grew.m_PixelStatus[1]) == 0x00ffff03u,
            "probe grid growth restarted a previously converged neighbourhood");
    }

    void CheckGILocalLightHistorySchedule()
    {
        const Vector3 origin{1000000000.0, -1000000000.0, 1000000000.0};
        const GIProbeGrid grid{origin, {9, 2, 2}, 1};
        std::vector<LocalLight> lights;
        for (unsigned i = 0; i < 8; ++i)
            lights.push_back({.m_Position = origin + Vector3{80.0 + i, 0, 0}, .m_Range = .75f});
        lights.push_back({.m_Position = origin + Vector3{.125, 0, 0}, .m_Range = .75f});
        const auto tick = [&](const GIProbeHistory* previous, GIProbeGrid viewGrid, Vector3 focus,
                              std::uint64_t frame, std::uint32_t budget, DiffuseGIStats& stats) {
            return ScheduleGIProbes(previous, viewGrid, {}, 1, Vector3::Zero(), focus, frame, budget,
                stats, true, lights, 2.0);
        };
        DiffuseGIStats stats;
        const auto warm = tick(nullptr, grid, origin, 1, 0, stats);
        const auto& source = warm.m_History.m_LocalLights.front();
        Check(stats.m_LocalLightCount == lights.size() && source.PackForTrace(origin).m_PositionAndRange[0] == .125f &&
            source.PackForTrace(origin + Vector3{10, 0, 0}).m_PositionAndRange[0] == -9.875f,
            "large world local light lost its submeter position when packed for the trace origin");

        std::reverse(lights.begin(), lights.end());
        stats = {};
        const auto movedView = tick(&warm.m_History, grid, origin + Vector3{80, 0, 0}, 2, 1, stats);
        Check(movedView.m_Updates.empty() && movedView.m_PixelStatus == warm.m_PixelStatus &&
            stats.m_ProbeHistoriesDiscarded == 0 && stats.m_AddedLocalLights == 0 && stats.m_RemovedLocalLights == 0,
            "camera movement or local light permutation discarded valid GI history");

        lights.back().m_Intensity = 0;
        stats = {};
        const auto remoteUnload = tick(&movedView.m_History, grid, origin, 3, 1, stats);
        Check(stats.m_RemovedLocalLights == 1 && stats.m_LocalLightInvalidatedProbes == 0 &&
            remoteUnload.m_Updates.empty() && remoteUnload.m_PixelStatus == movedView.m_PixelStatus,
            "unloading an unreachable local light disturbed valid probe history");
        lights.back().m_Intensity = 1;

        auto scrolledGrid = grid;
        scrolledGrid.m_Origin = origin + Vector3{1, 0, 0};
        stats = {};
        const auto scrolled = tick(&movedView.m_History, scrolledGrid, origin, 3, 1, stats);
        Check(stats.m_ScrolledProbes == 4 && stats.m_HistoryReusedProbes == grid.Count() - 4 &&
            stats.m_ProbeHistoriesDiscarded == 0 && (scrolled.m_PixelStatus[1] & 3u) == 3u,
            "the scrolling GI grid failed to retain its previously lit overlap");

        lights.front().m_Position = lights.front().m_Position + Vector3{.125, 0, 0};
        stats = {};
        const auto movedLight = tick(&movedView.m_History, grid, origin, 3, 1, stats);
        Check(stats.m_AddedLocalLights == 1 && stats.m_RemovedLocalLights == 1 &&
            stats.m_LocalLightInvalidatedProbes > 1 && stats.m_LocalLightInvalidatedProbes < grid.Count() &&
            stats.m_ProbeHistoriesDiscarded == 0 && movedLight.m_LocalInvalidations.size() == grid.Count() &&
            movedLight.m_RemovedLights[source.m_ContributionSlot % DiffuseGILocalGroups] == 1u,
            "a submeter world-space light edit did not retain base history and schedule contribution removal");

        lights.front().m_Intensity = 0;
        stats = {};
        const auto quenched = tick(&movedView.m_History, grid, origin, 3, 1, stats);
        Check(stats.m_RemovedLocalLights == 1 && stats.m_AddedLocalLights == 0 && stats.m_ProbeHistoriesDiscarded == 0 &&
            (quenched.m_PixelStatus[1] & 3u) == 3u && (quenched.m_PixelStatus[7] & 3u) == 3u &&
            quenched.m_LocalInvalidations.size() == grid.Count() &&
            quenched.m_RemovedLights[source.m_ContributionSlot % DiffuseGILocalGroups] == 1u,
            "a turned-off local light did not queue its GPU contributor bit while keeping base radiance and sky");

        stats = {};
        const auto noNearLight = tick(nullptr, grid, origin, 1, 0, stats);
        lights.front().m_Intensity = 1;
        stats = {};
        const auto added = tick(&noNearLight.m_History, grid, origin, 2, 1, stats);
        Check(stats.m_AddedLocalLights == 1 && stats.m_ProbeHistoriesDiscarded == 0 && added.m_Updates.size() == 1 &&
            (added.m_Updates.front() & 0x80000000u) && (added.m_PixelStatus[1] & 3u) == 3u,
            "a newly streamed local light did not blend into existing valid radiance under the probe budget");
    }

    void CheckGICrowdedLocalLights()
    {
        constexpr std::uint32_t exactSlots = 31u * DiffuseGILocalGroups;
        const GIProbeGrid grid{Vector3::Zero(), {3, 2, 2}, 1};
        std::vector<LocalLight> lights;
        for (std::uint32_t i = 0; i < exactSlots + 2 * DiffuseGILocalGroups; ++i)
            lights.push_back({.m_Position = {double(i), 0, 0}, .m_Range = 1});
        const auto schedule = [&](const GIProbeHistory* history, std::uint64_t frame, DiffuseGIStats& stats) {
            return ScheduleGIProbes(history, grid, {}, 1, Vector3::Zero(), Vector3::Zero(), frame, 0, stats, true, lights, 2);
        };
        DiffuseGIStats stats;
        const auto warm = schedule(nullptr, 1, stats);
        Check(warm.m_History.m_LocalLights.size() == lights.size(), "GI truncated a crowded light list");
        const auto slot = warm.m_History.m_LocalLights[exactSlots].m_ContributionSlot;
        Check(slot >= exactSlots && std::ranges::count(warm.m_History.m_LocalLights, slot,
            &GIProbeLocalLight::m_ContributionSlot) > 1, "crowded scene did not exercise a shared contributor bit");
        lights.erase(lights.begin() + exactSlots);
        stats = {};
        const auto removed = schedule(&warm.m_History, 2, stats);
        Check(stats.m_RemovedLocalLights == 1 && stats.m_AddedLocalLights == 0 && stats.m_ProbeHistoriesDiscarded == 0 &&
            removed.m_RemovedLights[slot % DiffuseGILocalGroups] == (1u << 31),
            "removing a shared contributor failed to invalidate its local group or cleared base lighting");
        std::reverse(lights.begin(), lights.end());
        stats = {};
        const auto reordered = schedule(&removed.m_History, 3, stats);
        Check(stats.m_LocalLightCount == lights.size() && stats.m_RemovedLocalLights == 0 &&
            stats.m_AddedLocalLights == 0 && std::ranges::all_of(reordered.m_RemovedLights, [](auto mask) { return mask == 0; }),
            "unchanged crowded lights repeated a local invalidation after reordering");
    }

    void CheckGILocalLightViewContinuity(ProofRenderer& renderer)
    {
        Scene::World world;
        const Vector3 worldOrigin{1000000000.0, -1000000000.0, 1000000000.0};
        Plane(world, "Local bounce receiver", worldOrigin + Vector3{.55, 0, .85}, .42, {1, 1, 1, 1});
        Plane(world, "Local bounce panel", worldOrigin + Vector3{1.55, 0, .15}, .5, {1, 1, 1, 1}, {0, 0, 1});
        Sun(world, {0, 0, 1}, 9).SetLightColor({1, 0, 0, 1});
        renderer.Build(world);

        SceneLightingOptions options;
        options.m_bEnableDiffuseGI = true;
        options.m_DiffuseGIProbeSpacing = .25f;
        options.m_DiffuseGIProbesPerFrame = 0;
        // Two regions provide lights inside the conservative primary-ray reach
        // whose ranges do not actually touch any traced surface.
        for (unsigned i = 0; i < 8; ++i)
            options.m_LocalLights.push_back({.m_Position = worldOrigin + Vector3{-1.55, .01 * i, .75}, .m_Range = .1f});
        const LocalLight blue{.m_Position = worldOrigin + Vector3{1.55, 0, .75},
            .m_Color = {0, 0, 1, 1}, .m_Intensity = 60, .m_Range = 1.1f};
        options.m_LocalLights.push_back(blue);
        options.m_LocalLights.push_back({.m_Position = worldOrigin + Vector3{1.60, 0, .75},
            .m_Color = {0, 1, 0, 1}, .m_Intensity = 25, .m_Range = 1.1f});
        const auto capture = [&](const char* name, double x) {
            RenderCamera camera;
            const auto eye = worldOrigin + Vector3{x, 0, 0};
            camera.m_WorldTransform.SetLocation(eye);
            camera.m_ViewMatrix = Matrix4x4::Translation(-eye);
            camera.m_ViewProjectionMatrix = camera.m_ViewMatrix;
            return renderer.Render(world, options, LightingDebugView::DiffuseGI, name, 0, &camera);
        };
        const auto warm = capture("gi-local-lights-warm", .1);
        options.m_DiffuseGIProbesPerFrame = 1;
        std::reverse(options.m_LocalLights.begin(), options.m_LocalLights.end());
        const auto moved = capture("gi-local-lights-camera-crossed", -.1);
        const auto firstBlue = warm.Average(.70, 0)[2];
        const auto movedPixel = moved.Average(.90, 0);
        const auto& movedStats = moved.m_Stats.m_DiffuseGI;
        Check(firstBlue > 12 && movedPixel[0] > 8 && movedPixel[1] > 8 &&
            std::abs(static_cast<int>(firstBlue) - static_cast<int>(movedPixel[2])) <= 5 &&
            movedStats.m_LocalLightCount == 10 && movedStats.m_ProbeHistoriesDiscarded == 0 &&
            movedStats.m_AddedLocalLights == 0 && movedStats.m_RemovedLocalLights == 0 && movedStats.m_UpdatedProbes == 0 &&
            movedStats.m_LocalLightUploadBytes == 0 && movedStats.m_HistoryReusedProbes == movedStats.m_ProbeCount,
            "moving across the old nearest-light boundary changed stable local bounce or refreshed valid GI probes");

        const auto near = [&](const LocalLight& light) { return light.m_Position.X() >= worldOrigin.X(); };
        std::erase_if(options.m_LocalLights, [&](const LocalLight& light) { return !near(light) && light.m_Position.Y() < worldOrigin.Y() + .04; });
        const auto firstUnload = capture("gi-local-lights-first-region-unloaded", -.1);
        std::erase_if(options.m_LocalLights, [&](const LocalLight& light) { return !near(light); });
        const auto secondUnload = capture("gi-local-lights-second-region-unloaded", -.1);
        const auto retained = secondUnload.Average(.90, 0);
        Check(firstUnload.m_Stats.m_DiffuseGI.m_RemovedLocalLights == 4 && firstUnload.Average(.90, 0) == movedPixel &&
            secondUnload.m_Stats.m_DiffuseGI.m_RemovedLocalLights == 4 && retained == movedPixel &&
            firstUnload.m_Stats.m_DiffuseGI.m_ProbeHistoriesDiscarded == 0 && secondUnload.m_Stats.m_DiffuseGI.m_ProbeHistoriesDiscarded == 0,
            "unloading two sets of lights that reached no traced surface changed published bounce");

        options.m_LocalLights.back().m_Intensity = 0;
        const auto removed = capture("gi-local-lights-off", -.1);
        const auto removedPixel = removed.Average(.90, 0);
        const auto& removedStats = removed.m_Stats.m_DiffuseGI;
        Check(removedStats.m_LocalLightCount == 1 && removedStats.m_RemovedLocalLights == 1 &&
            removedStats.m_LocalLightInvalidatedProbes > 0 && removedStats.m_ProbeHistoriesDiscarded == 0 &&
            removedStats.m_UpdatedProbes == 1 && removedPixel[2] < 3 && removedPixel[0] == retained[0] && removedPixel[1] == retained[1],
            "removing the blue bounce light left stale energy or removed unrelated directional or local bounce");

        options.m_DiffuseGIProbesPerFrame = 0;
        options.m_LocalLights.back().m_Intensity = blue.m_Intensity;
        const auto restored = capture("gi-local-lights-restored", -.1);
        const auto restoredBlue = restored.Average(.90, 0)[2];
        Check(restored.m_Stats.m_DiffuseGI.m_AddedLocalLights == 1 &&
            std::abs(static_cast<int>(restoredBlue) - static_cast<int>(movedPixel[2])) <= 1,
            "reintroducing a real local light did not restore the expected bounce");
        std::cout << "DiffuseGILocalLightViewProof {\"warmBlue\":" << firstBlue << ",\"movedBlue\":" << movedPixel[2]
                  << ",\"removedBlue\":" << removedPixel[2] << ",\"restoredBlue\":" << restoredBlue
                  << ",\"retainedDirectionalRed\":" << removedPixel[0] << ",\"retainedLocalGreen\":" << removedPixel[1]
                  << ",\"reusedProbes\":" << movedStats.m_HistoryReusedProbes << "}\n";
    }

    void CheckGIPoseHistoryContinuity(ProofRenderer& renderer)
    {
        Scene::World world;
        Plane(world, "Constant-radiance receiver", {.55, 0, .85}, .42, {1, 1, 1, 1});
        Plane(world, "Constant offscreen bounce", {1.55, 0, .15}, .5, {.02f, 1, .02f, 1}, {0, 0, 1});
        auto& skin = Plane(world, "Nearby unchanged pose", {1.125, .28, .55}, 1, {0, 0, 0, 1});
        skin.SetLoadedStaticMeshHandle({12, 1});
        const auto submitSamePose = [&] {
            skin.SetSkinPose({{Matrix4x4::Identity()}, Bounds::FromBox(Box({-.2, -.2, 0}, {.2, .2, 0}))});
        };
        submitSamePose();
        Sun(world, {0, 0, 1}, 12);
        renderer.Build(world);
        SceneLightingOptions options;
        options.m_bEnableDiffuseGI = true;
        options.m_DiffuseGIProbeSpacing = .25f;
        options.m_DiffuseGIProbesPerFrame = 0;
        options.m_DiffuseGISkinUpdateInterval = 1;
        const auto capture = [&](const char* name) { return renderer.Render(world, options, LightingDebugView::DiffuseGI, name); };
        const auto reference = capture("gi-history-constant-reference");
        options.m_DiffuseGIProbesPerFrame = 1;
        submitSamePose();
        const auto deferred = capture("gi-history-constant-deferred");
        const auto reuse = capture("gi-history-constant-reuse");
        submitSamePose();
        const auto next = capture("gi-history-constant-refit-again");
        Check(reference.Average(.8, 0)[1] > 4 && deferred.m_Stats.m_DiffuseGI.m_DynamicRefitPrimitives == 1 &&
            deferred.m_Stats.m_DiffuseGI.m_StaleHistoryProbes > 8 &&
            deferred.m_Stats.m_DiffuseGI.m_UpdatedProbes == 1 && next.m_Stats.m_DiffuseGI.m_DynamicRefitPrimitives == 1 &&
            deferred.m_Stats.m_DiffuseGI.m_SecondaryInvalidatedProbes == 0 && next.m_Stats.m_DiffuseGI.m_SecondaryInvalidatedProbes == 0,
            "constant-radiance fixture did not reach delayed probe history after an identical pose refit");
        Check(reference.m_Bgra == deferred.m_Bgra && deferred.m_Bgra == reuse.m_Bgra && reuse.m_Bgra == next.m_Bgra,
            "identical geometry changed diffuse irradiance while available probe history waited for a refresh");
        std::cout << "DiffuseGIHistoryContinuityProof {\"receiver_g\":" << reference.Average(.8, 0)[1]
                  << ",\"deferred_with_history\":" << deferred.m_Stats.m_DiffuseGI.m_StaleHistoryProbes
                  << ",\"refreshed\":" << deferred.m_Stats.m_DiffuseGI.m_UpdatedProbes << ",\"changed_pixels\":0}\n";
    }

    void CheckBudgetedDiffuseGI(ProofRenderer& renderer)
    {
        Scene::World world;
        Plane(world, "Budgeted receiver", {.55, 0, .85}, .42, {1, 1, 1, 1});
        Plane(world, "Budgeted bounce panel", {1.55, 0, .15}, .5, {.02f, 1, .02f, 1}, {0, 0, 1});
        auto& blocker = Plane(world, "Budgeted occluder", {1.015, 1.5, .65}, .65, {0, 0, 0, 1}, {-1, 0, 0});
        Plane(world, "West grid extent", {-12, -2.25, .25}, .1, {0, 0, 0, 1});
        Plane(world, "East grid extent", {12, 2.25, .25}, .1, {0, 0, 0, 1});
        auto& sun = Sun(world, {0, 0, 1}, 12);
        renderer.Build(world);
        SceneLightingOptions options;
        options.m_bEnableDiffuseGI = true;
        options.m_DiffuseGIProbeSpacing = .25f;
        options.m_DiffuseGIProbesPerFrame = 32;
        const auto render = [&](const char* name = "", double x = 0) {
            return renderer.Render(world, options, LightingDebugView::DiffuseGI, name, x);
        };
        const auto verifyBudget = [&](const Capture& frame) {
            const auto& stats = frame.m_Stats.m_DiffuseGI;
            const auto submitted = stats.m_UpdatedProbes + stats.m_SecondaryOnlyUpdatedProbes;
            Check(submitted <= options.m_DiffuseGIProbesPerFrame &&
                stats.m_PrimaryRays == DiffuseGIPrimaryRays * stats.m_UpdatedProbes &&
                stats.m_SecondaryRayBudget == DiffuseGISecondaryRays * submitted &&
                stats.m_UpdatedProbes + stats.m_HistoryReusedProbes + stats.m_UninitializedProbes == stats.m_ProbeCount,
                "budgeted GI dispatch or history accounting did not match the frame");
        };
        std::uint32_t maxSecondaryDrainFrames = 0;
        const auto drain = [&](Capture last, double x = 0.0) {
            auto remaining = last.m_Stats.m_DiffuseGI.m_DeferredProbes;
            while (remaining)
            {
                const auto previous = remaining;
                last = render("", x);
                verifyBudget(last);
                remaining = last.m_Stats.m_DiffuseGI.m_DeferredProbes;
                Check(remaining < previous, "stable lighting did not make progress toward probe convergence");
            }
            const auto advanceAfterPrimaryQueue = [&] {
                const auto secondaryBefore = last.m_Stats.m_DiffuseGI.m_SecondaryOnlyDeferredProbes;
                last = render("", x);
                verifyBudget(last);
                const auto& stats = last.m_Stats.m_DiffuseGI;
                const auto expectedUpdates = std::min(secondaryBefore, options.m_DiffuseGIProbesPerFrame);
                Check(stats.m_UpdatedProbes == 0 && stats.m_DeferredProbes == 0 &&
                    stats.m_SecondaryOnlyUpdatedProbes == expectedUpdates &&
                    stats.m_SecondaryDeferredProbes == secondaryBefore - expectedUpdates,
                    "stationary secondary refresh did not use the spare budget without reopening primary probes");
            };
            constexpr std::uint32_t publicationFrames = 13;
            for (std::uint32_t frame = 0; frame < publicationFrames && last.m_Stats.m_DiffuseGI.m_TransitioningGIProbes; ++frame)
                advanceAfterPrimaryQueue();
            Check(last.m_Stats.m_DiffuseGI.m_TransitioningGIProbes == 0, "static primary GI publication did not settle");

            // The secondary queue can outlive primary publication. Its exact
            // per-frame decrement bounds this phase by pending / budget.
            std::uint32_t secondaryDrain = 0;
            while (last.m_Stats.m_DiffuseGI.m_SecondaryDeferredProbes)
            {
                advanceAfterPrimaryQueue();
                ++secondaryDrain;
            }
            maxSecondaryDrainFrames = std::max(maxSecondaryDrainFrames, secondaryDrain);
            for (std::uint32_t frame = 0; frame < publicationFrames && last.m_Stats.m_DiffuseGI.m_SecondaryTransitioningProbes; ++frame)
                advanceAfterPrimaryQueue();
            Check(last.m_Stats.m_DiffuseGI.m_SecondaryTransitioningProbes == 0, "static secondary GI publication did not settle");
            return last;
        };
        auto cold = render("gi-budget-cold");
        verifyBudget(cold);
        Check(cold.m_Stats.m_DiffuseGI.m_UpdatedProbes == 32 &&
            cold.m_Stats.m_DiffuseGI.m_UninitializedProbes > 0 &&
            cold.m_Stats.m_DiffuseGI.m_ProbeConvergence < 1,
            "cold GI did not leave deferred probes explicitly uninitialized");
        const auto warmed = drain(std::move(cold));
        const auto still = render("gi-budget-reuse");
        Check(still.m_Stats.m_DiffuseGI.m_UpdatedProbes == 0 &&
            still.m_Stats.m_DiffuseGI.m_HistoryReusedProbes == still.m_Stats.m_DiffuseGI.m_ProbeCount &&
            still.Average(.8, 0) == warmed.Average(.8, 0) && warmed.Average(.8, 0)[1] > 4,
            "stationary budgeted GI did not reuse its converged radiance");

        auto moved = blocker.GetRelativeTransform();
        moved.SetLocation({1.015, 0, .65});
        blocker.SetRelativeTransform(moved);
        const auto dirtied = render("gi-budget-local-dirty");
        verifyBudget(dirtied);
        const auto local = dirtied.m_Stats.m_DiffuseGI;
        Check(local.m_InvalidatedProbes > 0 && local.m_InvalidatedProbes < local.m_ProbeCount &&
            local.m_HistoryReusedProbes > local.m_StaleHistoryProbes,
            "small occluder motion invalidated remote probe history");
        const auto blocked = drain(dirtied);
        Check(warmed.Average(.8, 0)[1] > blocked.Average(.8, 0)[1] + 3,
            "budgeted occlusion failed to converge at the receiver");

        const auto movedView = render("gi-budget-scrolled", .75);
        verifyBudget(movedView);
        const auto& scroll = movedView.m_Stats.m_DiffuseGI;
        Check(scroll.m_ScrolledProbes > 0 && scroll.m_ScrolledProbes < scroll.m_ProbeCount &&
            scroll.m_HistoryReusedProbes > 0,
            "a snapped camera move discarded overlapping probe history");
        (void)drain(movedView, .75);
        sun.SetLightEnabled(false);
        const auto lightOff = render("gi-budget-light-off", .75);
        verifyBudget(lightOff);
        Check(lightOff.m_Stats.m_DiffuseGI.m_UninitializedProbes > 0 &&
            lightOff.m_Stats.m_DiffuseGI.m_StaleHistoryProbes == 0 && lightOff.Average(.05, 0)[1] <= 1,
            "uninitialized/newly invalid lighting fell back to stale bright history");
        (void)drain(lightOff, .75);

        sun.SetLightEnabled(true);
        const auto final = drain(render("gi-budget-relight"));
        const auto budgetedPixel = final.Average(.8, 0);
        renderer.Build(world);
        options.m_DiffuseGIProbesPerFrame = 0;
        const auto reference = render("gi-budget-unsliced-reference");
        const auto referencePixel = reference.Average(.8, 0);
        Check(reference.m_Stats.m_DiffuseGI.m_UpdatedProbes == reference.m_Stats.m_DiffuseGI.m_ProbeCount &&
            std::equal(budgetedPixel.begin(), budgetedPixel.end(), referencePixel.begin(),
                [](auto a, auto b) { return std::abs(static_cast<int>(a) - static_cast<int>(b)) <= 2; }),
            "budgeted lighting did not converge to the unsliced GPU reference");
        std::cout << "BudgetedDiffuseGIProof {\"probes\":" << local.m_ProbeCount
                  << ",\"frame_budget\":32,\"local_dirty\":" << local.m_InvalidatedProbes
                  << ",\"local_deferred\":" << local.m_DeferredProbes
                  << ",\"history_reused\":" << local.m_HistoryReusedProbes
                  << ",\"scroll_probes\":" << scroll.m_ScrolledProbes
                  << ",\"secondary_drain_after_primary_frames\":" << maxSecondaryDrainFrames
                  << ",\"unoccluded_g\":" << warmed.Average(.8, 0)[1]
                  << ",\"occluded_g\":" << blocked.Average(.8, 0)[1]
                  << ",\"final_g\":" << budgetedPixel[1]
                  << ",\"reference_g\":" << referencePixel[1] << "}\n";
    }

    void CheckVirtualShadows(ProofRenderer& renderer)
    {
        Scene::World world;
        Plane(world, "White receiver", {0, 0, .75}, 2.5, {1, 1, 1, 1});
        auto& caster = Plane(world, "Offscreen moving caster", {-1.18, 0, .12}, .10, {.5f, .5f, .5f, 1});
        auto& sun = Sun(world, {-1, 0, -1}, 2);
        auto shadow = sun.GetLightingSettings();
        shadow.m_CastShadows = true;
        shadow.m_Resolution = 2048;
        Check(sun.SetLightingSettings(shadow), "could not configure directional shadow source");
        renderer.Build(world);
        SceneLightingOptions options;
        const auto legacy = renderer.Render(world, options, LightingDebugView::ShadowFactor, "vsm-legacy");
        options.m_bEnableVirtualShadowMaps = true;
        options.m_VirtualShadowUpdatesPerFrame = 0;
        const auto first = renderer.Render(world, options, LightingDebugView::ShadowFactor, "vsm-offscreen-caster");
        const auto second = renderer.Render(world, options, LightingDebugView::ShadowFactor, "vsm-stationary");
        auto transform = caster.GetRelativeTransform();
        transform.SetLocation({-1.18, .47, .12});
        caster.SetRelativeTransform(transform);
        const auto moved = renderer.Render(world, options, LightingDebugView::ShadowFactor, "vsm-caster-moved");
        const auto crossed = renderer.Render(world, options, LightingDebugView::ShadowFactor, "vsm-camera-crossed-page", 1.2);
        options.m_VirtualShadowPhysicalPages = 1;
        const auto constrained = renderer.Render(world, options, LightingDebugView::ShadowFactor, "vsm-single-physical-page");
        const auto constrainedAgain = renderer.Render(world, options, LightingDebugView::ShadowFactor, "vsm-single-physical-page-reused");
        caster.SetLoadedMaterialHandle({5, 1});
        const auto glass = renderer.Render(world, options, LightingDebugView::ShadowFactor, "vsm-glass-caster-skipped");

        const auto old = first.Average(-.55, 0)[0], oldAfterMove = moved.Average(-.55, 0)[0];
        const auto newAfterMove = moved.Average(-.55, .47)[0];
        std::cout << "VirtualShadowProof {\"legacy_shadow\":" << legacy.Average(-.55, 0)[0]
                  << ",\"virtual_shadow\":" << old << ",\"old_position_after_move\":" << oldAfterMove
                  << ",\"new_position_after_move\":" << newAfterMove
                  << ",\"constrained_shadow\":" << constrained.Average(-.55, .47)[0]
                  << ",\"initial_pages\":" << first.m_Stats.m_VirtualShadow.m_RenderedPages
                  << ",\"static_reused\":" << second.m_Stats.m_VirtualShadow.m_ReusedPages
                  << ",\"moved_invalidated\":" << moved.m_Stats.m_VirtualShadow.m_InvalidatedPages
                  << ",\"crossed_rendered\":" << crossed.m_Stats.m_VirtualShadow.m_RenderedPages
                  << ",\"fallback_pages\":" << constrained.m_Stats.m_VirtualShadow.m_FallbackPages << "}\n";
        Check(first.m_Stats.m_VirtualShadow.m_PageTableAllocations == 1 &&
            first.m_Stats.m_VirtualShadow.m_PageTableUploadBytes > 0 &&
            first.m_Stats.m_VirtualShadow.m_PageTableUploadBytes <= 4096 &&
            second.m_Stats.m_VirtualShadow.m_PageTableAllocations == 0 &&
            constrained.m_Stats.m_VirtualShadow.m_PageTableAllocations == 1 &&
            constrainedAgain.m_Stats.m_VirtualShadow.m_PageTableAllocations == 0,
            "shadow table storage should follow the atlas, not the number of views");
        Check(legacy.Average(-.55, 0)[0] < 30 && old < 30 && first.Average(.7, 0)[0] > 232 &&
            first.m_Stats.m_VisiblePrimitiveCount == 1 && oldAfterMove > 232 && newAfterMove < 30 &&
            constrained.Average(-.55, 0)[0] > 232 && constrained.Average(-.55, .47)[0] < 30,
            "directional shadow offscreen, moved or fallback pixels failed");
        Check(first.m_Stats.m_VirtualShadow.m_RenderedPages > 0 && second.m_Stats.m_VirtualShadow.m_ReusedPages > 0 &&
            second.m_Stats.m_VirtualShadow.m_RenderedPages == 0 && second.m_Stats.m_ShadowDrawCount == 0 &&
            second.m_Stats.m_VirtualShadow.m_PageTableUploadBytes == 0 && second.Average(-.55, 0)[0] == old &&
            moved.m_Stats.m_VirtualShadow.m_InvalidatedPages > 0 && moved.m_Stats.m_VirtualShadow.m_RenderedPages > 0 &&
            crossed.m_Stats.m_VirtualShadow.m_RenderedPages > 0 && crossed.m_Stats.m_VirtualShadow.m_ReusedPages > 0 &&
            constrained.m_Stats.m_VirtualShadow.m_PhysicalCapacity == 1 &&
            constrained.m_Stats.m_VirtualShadow.m_FallbackPages > 0 && constrained.m_Stats.m_VirtualShadow.m_RenderedPages == 1 &&
            constrained.m_Stats.m_VirtualShadow.m_CoarseFallbackResolution == 512 &&
            constrainedAgain.m_Stats.m_VirtualShadow.m_RenderedPages == 0 &&
            constrainedAgain.m_Stats.m_VirtualShadow.m_AtlasBytes == constrained.m_Stats.m_VirtualShadow.m_AtlasBytes,
            "directional shadow page invalidation, reuse or pool capacity failed");
        Check(glass.Average(-.55, .47)[0] > 232, "thin glass left an opaque directional shadow");
    }

    void CheckThinGlass(ProofRenderer& renderer)
    {
        Scene::World world;
        auto& background = Plane(world, "Background visible through glass", {0, 0, .86}, .98, {.52f, .78f, .52f, 1});
        Plane(world, "Opaque foreground crosses both sheets", {-.34, 0, .13}, .10, {.91f, .68f, .32f, 1});
        auto& red = Plane(world, "Red glass", {0, 0, .25}, .72, {1, 1, 1, 1});
        auto& blue = Plane(world, "Blue glass", {0, 0, .52}, .72, {1, 1, 1, 1});
        auto blueTransform = blue.GetRelativeTransform();
        blueTransform.SetLocation({0, 2, .52});
        blue.SetRelativeTransform(blueTransform);
        auto redTransform = red.GetRelativeTransform();
        redTransform.SetLocation({0, 2, .25});
        red.SetRelativeTransform(redTransform);
        renderer.Build(world);
        SceneLightingOptions options;
        const auto open = renderer.Render(world, options, LightingDebugView::Lit, "glass-unobstructed");
        red.SetLoadedMaterialHandle({3, 1});
        blue.SetLoadedMaterialHandle({4, 1});
        redTransform.SetLocation({0, 0, .25});
        blueTransform.SetLocation({0, 0, .52});
        red.SetRelativeTransform(redTransform);
        blue.SetRelativeTransform(blueTransform);
        const auto redNear = renderer.Render(world, options, LightingDebugView::Lit, "glass-red-nearest");
        redTransform.SetLocation({0, 0, .52});
        blueTransform.SetLocation({0, 0, .25});
        red.SetRelativeTransform(redTransform);
        blue.SetRelativeTransform(blueTransform);
        const auto blueNear = renderer.Render(world, options, LightingDebugView::Lit, "glass-blue-nearest");
        const auto centerAlpha = redNear.m_Bgra[(Extent / 2) * redNear.m_RowPitch + (Extent / 2) * 4 + 3];
        Check(redNear.Average(0, 0)[0] > redNear.Average(0, 0)[2] + 20 &&
            blueNear.Average(0, 0)[2] > blueNear.Average(0, 0)[0] + 20 &&
            redNear.Average(0, 0)[1] > 60 && blueNear.Average(0, 0)[1] > 60 &&
            centerAlpha == 255 &&
            open.Average(-.34, 0) == redNear.Average(-.34, 0) && open.Average(-.34, 0) == blueNear.Average(-.34, 0) &&
            redNear.m_Stats.m_ThinGlassDrawCount == 2 && blueNear.m_Stats.m_ThinGlassDrawCount == 2,
            "thin glass ordering, transmission or opaque depth failed");

        blueTransform.SetLocation({0, 2, .25});
        blue.SetRelativeTransform(blueTransform);
        red.SetLoadedMaterialHandle({6, 1});
        const auto patterned = renderer.Render(world, options, LightingDebugView::Lit, "glass-textured-opacity");
        Check(patterned.Average(-.53, 0)[1] > patterned.Average(.53, 0)[1] + 35,
            "thin glass did not sample ordinary texture alpha");
        background.SetMaterialBaseColor({.03f, .03f, .03f, 1});
        red.SetLoadedMaterialHandle({5, 1});
        auto& sky = world.ResolveActor(world.SpawnActor("Reflected environment"))->AddComponent<Scene::SkyLightComponent>();
        auto environment = sky.GetLightingSettings();
        environment.m_SkyColor = {.15f, .28f, 1, 1};
        environment.m_GroundColor = environment.m_SkyColor;
        environment.m_Intensity = 1.35f;
        Check(sky.SetLightingSettings(environment), "could not configure glass reflection environment");
        red.SetRelativeTransform(Transform({0, 0, .46}, Quaternion::Identity(), {.72, .72, 1}));
        const auto headOn = renderer.Render(world, options, LightingDebugView::Lit, "glass-reflection-normal");
        red.SetRelativeTransform(Transform({0, 0, .46}, Quaternion::FindBetween({0, 0, -1}, Vector3(.968, 0, -.25).Normalized()), {.72, .72, 1}));
        const auto grazing = renderer.Render(world, options, LightingDebugView::Lit, "glass-reflection-grazing");
        const auto reflectionNormal = headOn.Average(0, 0)[2];
        const auto reflectionGrazing = grazing.Average(0, 0)[2];
        std::cout << "ThinGlassProof {\"behind_green\":" << redNear.Average(0, 0)[1]
                  << ",\"red_after_sort\":" << redNear.Average(0, 0)[0]
                  << ",\"blue_after_sort\":" << blueNear.Average(0, 0)[2]
                  << ",\"reflection_normal\":" << reflectionNormal
                  << ",\"reflection_grazing\":" << reflectionGrazing << "}\n";
        Check(reflectionGrazing > reflectionNormal + 20, "thin glass did not strengthen reflection at grazing angles");
    }

    void CheckWideVirtualShadows(ProofRenderer& renderer)
    {
        Scene::World world;
        Plane(world, "Nearby building facade", {18, 0, 0}, 3.5, {1, 1, 1, 1}, {-1, 0, 0});
        Plane(world, "Far mountainside", {350, 0, 0}, 220, {1, 1, 1, 1}, {-1, 0, 0});
        auto& nearCaster = Plane(world, "Nearby facade occluder", {15.5, 0, -2.5}, .75,
            {.5f, .5f, .5f, 1}, {-1, 0, 0});
        Plane(world, "Far mountainside occluder", {300, 160, -50}, 19, {.5f, .5f, .5f, 1}, {-1, 0, 0});
        auto& sun = Sun(world, {-1, 0, -1}, 2);
        auto shadow = sun.GetLightingSettings();
        shadow.m_CastShadows = true;
        shadow.m_Resolution = 2048;
        Check(sun.SetLightingSettings(shadow), "could not configure wide-view shadow source");
        renderer.Build(world);

        const auto view = [](double y) {
            RenderCamera camera;
            camera.m_WorldTransform.SetLocation({0, y, 0});
            camera.m_ViewMatrix = Matrix4x4::LookAtLH({0, y, 0}, {1, y, 0}, {0, 0, 1});
            camera.m_ProjectionMatrix = Matrix4x4::PerspectiveFovLH(65, 1, .15, 600);
            camera.m_ViewProjectionMatrix = camera.m_ViewMatrix * camera.m_ProjectionMatrix;
            return camera;
        };
        const auto mainView = view(0);
        SceneLightingOptions options;
        options.m_bEnableVirtualShadowMaps = true;
        options.m_VirtualShadowUpdatesPerFrame = 0;
        options.m_VirtualShadowPhysicalPages = 96;
        const auto first = renderer.Render(world, options, LightingDebugView::ShadowFactor, "vsm-wide-near-and-far", 0, &mainView);
        const auto stationary = renderer.Render(world, options, LightingDebugView::ShadowFactor, "vsm-wide-reuse", 0, &mainView);
        const auto shifted = view(.40);
        const auto shiftedFrame = renderer.Render(world, options, LightingDebugView::ShadowFactor, "vsm-wide-camera-shift", 0, &shifted);
        auto transform = nearCaster.GetRelativeTransform();
        transform.SetLocation({15.5, 1.85, -2.5});
        nearCaster.SetRelativeTransform(transform);
        const auto moved = renderer.Render(world, options, LightingDebugView::ShadowFactor, "vsm-wide-caster-motion", 0, &mainView);
        const auto shadowedNear = first.Average(0, 0)[0];
        const auto shadowedFar = first.Average(.715, 0)[0];
        const auto oldNear = moved.Average(0, 0)[0];
        const auto newNear = moved.Average(.161, 0)[0];
        const auto& stats = first.m_Stats.m_VirtualShadow;
        const auto& cache = stationary.m_Stats.m_VirtualShadow;
        const auto& update = moved.m_Stats.m_VirtualShadow;
        std::cout << "WideVirtualShadowProof {\"near_shadow\":" << shadowedNear << ",\"far_coarse_shadow\":" << shadowedFar
                  << ",\"old_near_after_move\":" << oldNear << ",\"new_near_after_move\":" << newNear
                  << ",\"near_requested\":" << stats.m_NearRequestedPages << ",\"outside_fallback\":" << stats.m_OutsideWindowFallbackPages
                  << ",\"pool_fallback\":" << stats.m_PoolFallbackPages << ",\"rendered\":" << stats.m_RenderedPages
                  << ",\"reused\":" << cache.m_ReusedPages << ",\"invalidated\":" << update.m_InvalidatedPages << "}\n";
        Check(stats.m_RequestedPages > 1024 && stats.m_NearRequestedPages > 0 && stats.m_NearRequestedPages <= 1024 &&
            stats.m_OutsideWindowFallbackPages > 1024 && stats.m_PhysicalCapacity == 96 && stats.m_RenderedPages > 0 &&
            stats.m_AtlasBytes > 0 && stats.m_CoarseFallbackResolution == 512 &&
            cache.m_RenderedPages == 0 && cache.m_ReusedPages == stats.m_RenderedPages &&
            shiftedFrame.m_Stats.m_VirtualShadow.m_ReusedPages > 0 && update.m_InvalidatedPages > 0 && update.m_RenderedPages > 0,
            "wide shadow view lost local requests, coarse coverage, cache reuse or invalidation");
        Check(shadowedNear < 35 && shadowedFar < 35 && first.Average(.84, .17)[0] > 225 &&
            stationary.Average(0, 0)[0] == shadowedNear && oldNear > 225 && newNear < 35,
            "wide shadow view lost near virtual or far coarse projection");

        // At this distance the near shadow edge resolves differently in the
        // finite coarse map and the physical pages. Keep camera and geometry fixed.
        renderer.Build(world);
        options.m_VirtualShadowUpdatesPerFrame = 96;
        const auto temporal = [&](const char* name, std::uint64_t frameNumber) {
            return renderer.Render(world, options, LightingDebugView::ShadowFactor, name, 0, &mainView, frameNumber);
        };
        const auto cold = temporal("vsm-temporal-frame-1", 1);
        const auto sameFrame = temporal("vsm-temporal-frame-1-secondary", 1);
        Check(cold.m_Stats.m_VirtualShadow.m_RenderedPages > 0 &&
            cold.m_Stats.m_VirtualShadow.m_TransitioningPages == cold.m_Stats.m_VirtualShadow.m_RenderedPages &&
            sameFrame.m_Stats.m_VirtualShadow.m_TransitioningPages == cold.m_Stats.m_VirtualShadow.m_TransitioningPages &&
            sameFrame.m_Stats.m_VirtualShadow.m_RenderedPages == 0 &&
            sameFrame.m_Stats.m_VirtualShadow.m_PageTableUploadBytes == 0 && cold.m_Bgra == sameFrame.m_Bgra,
            "a secondary view advanced or re-rendered the same physical shadow transition");
        const std::array sequence{temporal("vsm-temporal-frame-2", 2), temporal("vsm-temporal-frame-3", 3),
            temporal("vsm-temporal-frame-4", 4), temporal("vsm-temporal-frame-5", 5)};
        const auto quiet = temporal("vsm-temporal-frame-6", 6);
        const auto& settled = sequence.back();
        for (std::size_t i = 0; i < sequence.size(); ++i)
        {
            const auto& age = sequence[i].m_Stats.m_VirtualShadow;
            Check(age.m_PageTableUploadBytes > 0 && age.m_PageTableAllocations == 0,
                "a fade step needs a table update but must keep the existing GPU buffer");
            Check(age.m_RenderedPages == 0 && age.m_ReusedPages == cold.m_Stats.m_VirtualShadow.m_RenderedPages &&
                age.m_TransitioningPages == (i + 1 < sequence.size() ? age.m_ReusedPages : 0),
                "a stationary shadow page was rerasterized or failed to converge");
        }
        Check(settled.m_Bgra == quiet.m_Bgra && quiet.m_Stats.m_VirtualShadow.m_PageTableUploadBytes == 0,
            "settled virtual shadows or their mapping changed in a fully static view");
        // Search a fixed facade ROI for a pixel that distinguishes coarse and
        // fine, then require the known linear blend at each intermediate frame.
        unsigned maxChange = 0, witnessX = 0, witnessY = 0;
        for (unsigned y = 52; y < 76; ++y)
            for (unsigned x = 52; x < 86; ++x)
            {
                const auto coarse = cold.m_Bgra[y * cold.m_RowPitch + x * 4 + 2];
                const auto fine = settled.m_Bgra[y * settled.m_RowPitch + x * 4 + 2];
                const auto change = static_cast<unsigned>(std::abs(fine - coarse));
                if (change > maxChange)
                {
                    maxChange = change;
                    witnessX = x;
                    witnessY = y;
                }
            }
        Check(maxChange > 24, "temporal shadow fixture did not distinguish the coarse and fine edge");
        const auto sample = [&](const Capture& frame) -> int {
            return frame.m_Bgra[witnessY * frame.m_RowPitch + witnessX * 4 + 2];
        };
        const int start = sample(cold), end = sample(settled);
        for (std::size_t i = 0; i < sequence.size(); ++i)
        {
            const auto step = (i + 1) * 255 / sequence.size();
            const int expected = static_cast<int>(std::lround(start + (end - start) * (step / 255.0)));
            Check(std::abs(sample(sequence[i]) - expected) <= 3,
                "coarse-to-fine shadow edge jumped or regressed during four-frame publication");
        }
        std::cout << "VirtualShadowTemporalProof {\"pixel\":[" << witnessX << ',' << witnessY
                  << "],\"factor_sequence\":[" << start << ',' << sample(sequence[0]) << ',' << sample(sequence[1]) << ','
                  << sample(sequence[2]) << ',' << end << ',' << sample(quiet) << "],\"changed_span\":" << maxChange
                  << ",\"cold_transitioning\":" << cold.m_Stats.m_VirtualShadow.m_TransitioningPages << "}\n";

        transform.SetLocation({15.5, 0, -2.5});
        nearCaster.SetRelativeTransform(transform);
        const auto refreshed = temporal("vsm-temporal-dirty-page-without-gap", 7);
        const auto& refresh = refreshed.m_Stats.m_VirtualShadow;
        Check(refresh.m_InvalidatedPages > 0 && refresh.m_RenderedPages > 0 && refresh.m_DeferredPages == 0 &&
            refresh.m_TransitioningPages == 0 && refreshed.Average(0, 0)[0] < 35 && refreshed.Average(.161, 0)[0] > 225,
            "an uninterrupted dirty page restarted the coarse blend or retained its stale shadow");

        renderer.Build(world);
        options.m_VirtualShadowPhysicalPages = 4;
        options.m_VirtualShadowUpdatesPerFrame = 1;
        const auto pressured = renderer.Render(world, options, LightingDebugView::ShadowFactor,
            "vsm-wide-pool-and-update-pressure", 0, &mainView);
        const auto& limited = pressured.m_Stats.m_VirtualShadow;
        Check(limited.m_RenderedPages == 1 && limited.m_DeferredPages == 3 && limited.m_PoolFallbackPages > 0 &&
            limited.m_OutsideWindowFallbackPages > 1024 && pressured.Average(.715, 0)[0] < 35,
            "near page pressure exhausted the update limit or displaced distant coarse projection");
    }

    void CheckVirtualShadowCameraJitter(ProofRenderer& renderer)
    {
        Scene::World world;
        Plane(world, "Continuous receiver in four pages", {0, 0, .75}, .94, {1, 1, 1, 1});
        Plane(world, "Static receiver occluder", {-.45, -.22, .40}, .11, {.5f, .5f, .5f, 1});
        auto& sun = Sun(world, {0, 0, -1}, 2);
        auto shadow = sun.GetLightingSettings();
        shadow.m_CastShadows = true;
        shadow.m_Resolution = 2048;
        Check(sun.SetLightingSettings(shadow), "could not configure the camera-jitter shadow proof");
        renderer.Build(world);
        SceneLightingOptions options;
        options.m_bEnableVirtualShadowMaps = true;
        options.m_VirtualShadowPhysicalPages = 1;
        options.m_VirtualShadowUpdatesPerFrame = 1;
        const auto pose = [&](const char* name, double x, std::uint64_t frame) {
            return renderer.Render(world, options, LightingDebugView::ShadowFactor, name, x, nullptr, frame);
        };
        const auto initial = pose("vsm-jitter-initial", -.001, 1);
        const auto nearTie = pose("vsm-jitter-opposite", .001, 2);
        const auto returned = pose("vsm-jitter-returned", -.001, 3);
        pose("", -.001, 4);
        pose("vsm-jitter-settled", -.001, 5);
        const auto crossing = pose("vsm-jitter-actual-crossing", .25, 6);
        const auto sameFrame = pose("vsm-jitter-crossing-same-frame", .25, 6);
        const auto reversed = pose("vsm-jitter-crossing-reversed", -.001, 7);
        Check(initial.m_Stats.m_VirtualShadow.m_RenderedPages == 1 &&
            initial.m_Stats.m_VirtualShadow.m_PoolFallbackPages > 0 &&
            nearTie.m_Stats.m_VirtualShadow.m_RenderedPages == 0 && nearTie.m_Stats.m_VirtualShadow.m_ReusedPages == 1 &&
            returned.m_Stats.m_VirtualShadow.m_RenderedPages == 0 && returned.m_Stats.m_VirtualShadow.m_ReusedPages == 1,
            "a near-tie camera moved the physical page");
        Check(crossing.m_Stats.m_VirtualShadow.m_RenderedPages == 0 &&
            crossing.m_Stats.m_VirtualShadow.m_ReusedPages == 1 &&
            crossing.m_Stats.m_VirtualShadow.m_DeferredPages == 1 &&
            crossing.m_Stats.m_VirtualShadow.m_TransitioningPages == 1 &&
            sameFrame.m_Stats.m_VirtualShadow.m_PageTableUploadBytes == 0 && crossing.m_Bgra == sameFrame.m_Bgra &&
            reversed.m_Stats.m_VirtualShadow.m_RenderedPages == 0 &&
            reversed.m_Stats.m_VirtualShadow.m_TransitioningPages == 0,
            "an outgoing shadow page snapped to coarse, advanced twice, or rerasterized after returning");
        for (std::uint64_t frame = 8; frame <= 10; ++frame)
        {
            const auto retiring = pose("", .25, frame);
            const auto& stats = retiring.m_Stats.m_VirtualShadow;
            Check(stats.m_EvictedPages == 0 && stats.m_TransitioningPages == 1 && stats.m_DeferredPages == 1,
                "a physical slot was overwritten before its outgoing shadow reached zero weight");
        }
        const auto replacement = pose("vsm-jitter-crossing-replacement", .25, 11);
        Check(replacement.m_Stats.m_VirtualShadow.m_RenderedPages == 1 &&
            replacement.m_Stats.m_VirtualShadow.m_EvictedPages == 1 &&
            replacement.m_Stats.m_VirtualShadow.m_DeferredPages == 0,
            "an outgoing page blocked the replacement after fading out");
        std::cout << "VirtualShadowCameraJitterProof {\"retained_across_tie\":"
                  << nearTie.m_Stats.m_VirtualShadow.m_ReusedPages + returned.m_Stats.m_VirtualShadow.m_ReusedPages
                  << ",\"retiring_on_crossing\":" << crossing.m_Stats.m_VirtualShadow.m_TransitioningPages
                  << ",\"evicted_after_fade\":" << replacement.m_Stats.m_VirtualShadow.m_EvictedPages << "}\n";
    }

    void CheckNearVirtualShadowMotion(ProofRenderer& renderer)
    {
        Scene::World world;
        Plane(world, "Near facade receiver", {4, 0, 0}, 3.5, {1, 1, 1, 1}, {-1, 0, 0});
        Plane(world, "Far facade receiver", {350, 0, 0}, 220, {1, 1, 1, 1}, {-1, 0, 0});
        Plane(world, "Street receiver spanning the local page window", {45, 0, -4}, 38,
            {1, 1, 1, 1}, {0, 0, 1});
        Plane(world, "Static near detail", {3, 0, -1}, .12, {.5f, .5f, .5f, 1}, {-1, 0, 0});
        auto& sun = Sun(world, {-1, 0, -1}, 2);
        auto shadow = sun.GetLightingSettings();
        shadow.m_CastShadows = true;
        shadow.m_Resolution = 2048;
        Check(sun.SetLightingSettings(shadow), "could not configure the near virtual shadow proof");
        renderer.Build(world);

        SceneLightingOptions options;
        options.m_bEnableVirtualShadowMaps = true;
        options.m_VirtualShadowPhysicalPages = 96;
        options.m_VirtualShadowUpdatesPerFrame = 12;
        const auto view = [](double y, double yaw) {
            RenderCamera camera;
            const Vector3 eye{0, y, 0};
            camera.m_WorldTransform.SetLocation(eye);
            camera.m_ViewMatrix = Matrix4x4::LookAtLH(eye, eye + Vector3{1, yaw, 0}, {0, 0, 1});
            camera.m_ProjectionMatrix = Matrix4x4::PerspectiveFovLH(65, 1, .15, 600);
            camera.m_ViewProjectionMatrix = camera.m_ViewMatrix * camera.m_ProjectionMatrix;
            return camera;
        };
        const auto getRed = [](const Capture& image, const RenderCamera& camera, const Vector3& worldPoint) {
            const auto position = camera.m_ViewProjectionMatrix.TransformPoint(worldPoint);
            return image.Average(position.X(), position.Y())[0];
        };
        const auto initialView = view(0, 0);
        const auto cold = renderer.Render(world, options, LightingDebugView::ShadowFactor,
            "vsm-near-detail-coarse", 0, &initialView, 1);
        for (std::uint64_t frame = 2; frame <= 13; ++frame)
            renderer.Render(world, options, LightingDebugView::ShadowFactor, "", 0, &initialView, frame);
        const auto settled = renderer.Render(world, options, LightingDebugView::ShadowFactor,
            "vsm-near-detail-settled", 0, &initialView, 14);
        const auto coarse = getRed(cold, initialView, {4, 0, 0});
        const auto fine = getRed(settled, initialView, {4, 0, 0});
        Check(settled.m_Stats.m_VirtualShadow.m_PoolFallbackPages > 0 && coarse > fine + 35 && fine < 35,
            "the near receiver stayed at coarse resolution under a full-distance shadow workload");
        unsigned largestMotionDelta = 0;
        for (std::uint64_t step = 1; step <= 8; ++step)
        {
            const auto movedView = view(step * .021, step * .004);
            const auto captureName = "vsm-near-detail-motion-" + std::to_string(step);
            const auto moved = renderer.Render(world, options, LightingDebugView::ShadowFactor,
                captureName.c_str(), 0, &movedView, 14 + step);
            const auto& stats = moved.m_Stats.m_VirtualShadow;
            const auto fixedWorldShadow = getRed(moved, movedView, {4, 0, 0});
            largestMotionDelta = std::max(largestMotionDelta,
                static_cast<unsigned>(std::abs(static_cast<int>(fixedWorldShadow) - static_cast<int>(fine))));
            Check(stats.m_ReusedPages > 0 && stats.m_InvalidatedPages == 0 &&
                getRed(moved, movedView, {4, .45, 0}) > 225,
                "camera-only motion invalidated static near shadows or made lit control pixels dark");
        }
        Check(largestMotionDelta <= 10, "a static near shadow changed at the same world point under small camera motion");
        std::cout << "NearVirtualShadowMotionProof {\"coarse_factor\":" << coarse << ",\"fine_factor\":" << fine
                  << ",\"max_motion_delta\":" << largestMotionDelta << ",\"motion_steps\":8}\n";
    }

    void CheckScreenOcclusion(ProofRenderer& renderer)
    {
        Scene::World world;
        auto& floor = Plane(world, "Screen occlusion receiver", {0, 0, 3}, 2, {1, 1, 1, 1});
        floor.SetLoadedMaterialHandle(ScreenOcclusionReceiverMaterial);
        auto& blocker = Plane(world, "Raised plinth", {3, 0, 2.82}, .22, {.4f, .4f, .4f, 1});
        const Vector3 sunDirection{.92, 0, -.392};
        auto& sun = Sun(world, sunDirection, 4);
        sun.SetLightColor({0, 0, 1, 1});
        auto shadow = sun.GetLightingSettings();
        // Leave the map's receiver lit so the contact term is measurable by itself.
        shadow.m_CastShadows = true;
        shadow.m_Resolution = 128;
        shadow.m_ConstantBias = 1;
        Check(sun.SetLightingSettings(shadow), "could not configure the screen contact shadow source");
        auto& sky = world.ResolveActor(world.SpawnActor("Green hemisphere"))->AddComponent<Scene::SkyLightComponent>();
        auto hemisphere = sky.GetLightingSettings();
        hemisphere.m_SkyColor = hemisphere.m_GroundColor = {0, 1, 0, 1};
        hemisphere.m_Intensity = 1;
        Check(sky.SetLightingSettings(hemisphere), "could not configure the screen AO environment");
        renderer.Build(world);

        constexpr double viewSpan = 3.2;
        const auto cameraAt = [&](double x) {
            RenderCamera camera;
            camera.m_WorldTransform.SetLocation({x, 0, 0});
            camera.m_ViewMatrix = Matrix4x4::Translation({-x, 0, 0});
            camera.m_ProjectionMatrix = Matrix4x4::OrthographicLH(viewSpan, viewSpan, .2, 8);
            camera.m_ViewProjectionMatrix = camera.m_ViewMatrix * camera.m_ProjectionMatrix;
            return camera;
        };
        SceneLightingOptions options;
        options.m_AmbientOcclusionRadius = .55f;
        options.m_AmbientOcclusionStrength = 1.5f;
        const auto capture = [&](LightingDebugView debug, const char* name, double x = 0.0) {
            const auto camera = cameraAt(x);
            return renderer.Render(world, options, debug, name, 0, &camera);
        };
        const auto pixel = [&](const Capture& frame, Vector3 point, double cameraX = 0.0) {
            const auto screen = cameraAt(cameraX).m_ViewProjectionMatrix.TransformPoint(point);
            return frame.Average(screen.X(), screen.Y());
        };
        const Vector3 aoNear{.36, 0, 3}, aoFar{.96, 0, 3};
        const Vector3 awayFromSun{-.48, 0, 3}, towardSun{.48, 0, 3}, pastContact{-.96, 0, 3};
        options.m_bEnableAmbientOcclusion = true;
        const auto flat = capture(LightingDebugView::AmbientOcclusion, "screen-ao-flat");
        options.m_SunContactShadowLength = .75f;
        const auto flatContact = capture(LightingDebugView::ContactShadows, "screen-contact-flat");
        options.m_SunContactShadowLength = 0;
        auto transform = blocker.GetRelativeTransform();
        transform.SetLocation({0, 0, 2.82});
        blocker.SetRelativeTransform(transform);
        const auto ao = capture(LightingDebugView::AmbientOcclusion, "screen-ao-raised-plinth");
        const auto ambientOnly = capture(LightingDebugView::Lit, "screen-ao-lit");
        options.m_bEnableAmbientOcclusion = false;
        const auto baseline = capture(LightingDebugView::Lit, "screen-occlusion-legacy");
        const auto disabledAO = capture(LightingDebugView::AmbientOcclusion, "screen-ao-disabled");
        const auto disabledContact = capture(LightingDebugView::ContactShadows, "screen-contact-disabled");

        options.m_SunContactShadowLength = .20f;
        const auto shortContact = capture(LightingDebugView::ContactShadows, "screen-contact-short");
        options.m_SunContactShadowLength = .75f;
        const auto contact = capture(LightingDebugView::ContactShadows, "screen-contact-east-light");
        const auto still = capture(LightingDebugView::ContactShadows, "screen-contact-stationary");
        constexpr double shift = 2 * viewSpan / Extent;
        const auto moved = capture(LightingDebugView::ContactShadows, "screen-contact-camera-shift", shift);
        const auto contactOnly = capture(LightingDebugView::Lit, "screen-contact-lit");
        options.m_bEnableAmbientOcclusion = true;
        const auto both = capture(LightingDebugView::Lit, "screen-occlusion-both");
        options.m_bEnableAmbientOcclusion = false;

        const auto sunTransform = sun.GetRelativeTransform();
        sun.SetRelativeTransform(Transform(Vector3::Zero(), Quaternion::FindBetween(Vector3::ForwardVector(),
            Vector3{-.92, 0, -.392}.Normalized()), {1, 1, 1}));
        const auto reversed = capture(LightingDebugView::ContactShadows, "screen-contact-west-light");
        sun.SetRelativeTransform(sunTransform);
        options.m_SunContactShadowLength = 0;
        const auto restored = capture(LightingDebugView::Lit, "screen-occlusion-restored");

        unsigned flatMin = 255, flatContactMin = 255;
        for (const double y : {-1.0, -.5, 0.0, .5, 1.0})
            for (const double x : {-1.0, -.5, 0.0, .5, 1.0})
            {
                flatMin = std::min(flatMin, pixel(flat, {x, y, 3})[0]);
                flatContactMin = std::min(flatContactMin, pixel(flatContact, {x, y, 3})[0]);
            }
        const auto nearAO = pixel(ao, aoNear)[0], farAO = pixel(ao, aoFar)[0];
        const auto inContact = pixel(contact, awayFromSun)[0], toward = pixel(contact, towardSun)[0];
        const auto movedContact = pixel(moved, awayFromSun, shift)[0];
        const auto reverseShadow = pixel(reversed, towardSun)[0], reverseLit = pixel(reversed, awayFromSun)[0];
        const auto baseAO = pixel(baseline, aoNear), litAO = pixel(ambientOnly, aoNear);
        const auto baseContact = pixel(baseline, awayFromSun), litContact = pixel(contactOnly, awayFromSun);
        const auto combined = pixel(both, awayFromSun), contactAO = pixel(ambientOnly, awayFromSun);
        const auto difference = [](unsigned a, unsigned b) { return std::abs(static_cast<int>(a) - static_cast<int>(b)); };
        std::cout << "ScreenOcclusionProof {\"flatMin\":" << flatMin << ",\"flatContactMin\":" << flatContactMin
                  << ",\"nearAO\":" << nearAO << ",\"farAO\":" << farAO
                  << ",\"longContact\":" << inContact << ",\"shortContact\":" << pixel(shortContact, awayFromSun)[0]
                  << ",\"towardSun\":" << toward << ",\"pastContact\":" << pixel(contact, pastContact)[0]
                  << ",\"reverseShadow\":" << reverseShadow << ",\"reverseLit\":" << reverseLit
                  << ",\"cameraShiftDelta\":" << difference(inContact, movedContact)
                  << ",\"ambientGreenBefore\":" << baseAO[1] << ",\"ambientGreenAfter\":" << litAO[1]
                  << ",\"directBlueBefore\":" << baseContact[2] << ",\"directBlueAfter\":" << litContact[2]
                  << ",\"baselineEmissionRed\":" << baseAO[0] << ",\"aoEmissionRed\":" << litAO[0]
                  << ",\"contactEmissionRed\":" << litContact[0] << "}\n";
        Check(flatMin >= 254 && farAO >= 254 && nearAO + 10 < farAO && pixel(disabledAO, aoNear)[0] == 255 &&
            ao.m_Stats.m_ScreenOcclusionWidth == Extent / 2 && ao.m_Stats.m_ScreenOcclusionHeight == Extent / 2 &&
            ao.m_Stats.m_ScreenAORadius == .55f && ao.m_Stats.m_SunContactLength == 0,
            "screen AO failed the coplanar, nearby-plinth, distant or disabled control");
        Check(flatContactMin >= 254 && inContact < 155 && toward >= 250 && pixel(contact, pastContact)[0] >= 250 &&
            pixel(shortContact, awayFromSun)[0] >= 250 && pixel(disabledContact, awayFromSun)[0] == 255 &&
            reverseShadow < 155 && reverseLit >= 250 && contact.m_Bgra == still.m_Bgra &&
            difference(inContact, movedContact) <= 4 && contact.m_Stats.m_ScreenAORadius == 0 &&
            contact.m_Stats.m_SunContactLength == .75f,
            "screen contact shadows failed the sun direction, distance, disable or camera stability control");
        Check(baseAO[0] > 35 && baseAO[2] > 80 && baseAO[1] > litAO[1] + 3 &&
            baseAO[0] == litAO[0] && baseAO[2] == litAO[2] && pixel(ambientOnly, aoFar) == pixel(baseline, aoFar) &&
            baseContact[2] > litContact[2] + 25 && baseContact[0] == litContact[0] && baseContact[1] == litContact[1] &&
            combined[0] == baseContact[0] && combined[1] == contactAO[1] && combined[2] == litContact[2] &&
            baseline.m_Bgra == restored.m_Bgra && restored.m_Stats.m_ScreenOcclusionWidth == 0,
            "screen visibility changed an unrelated lighting term or failed to restore the legacy frame");
    }

    void CheckSunSoftShadows(ProofRenderer& renderer)
    {
        Scene::World world;
        Plane(world, "Receiver behind both shadow casters", {0, 0, 10}, 2, {1, 1, 1, 1});
        Plane(world, "Close blocker", {-.22, .52, 9.92}, .28, {1, 1, 1, 1});
        Plane(world, "Distant blocker", {-.22, -.52, 2}, .28, {1, 1, 1, 1});
        auto& sun = Sun(world, {0, 0, -1}, 2);
        auto settings = sun.GetLightingSettings();
        settings.m_CastShadows = true;
        settings.m_Resolution = 2048;
        Check(sun.SetLightingSettings(settings), "could not configure the solar penumbra proof");
        renderer.Build(world);

        SceneLightingOptions options;
        options.m_bEnableVirtualShadowMaps = true;
        options.m_VirtualShadowPhysicalPages = 32;
        options.m_VirtualShadowUpdatesPerFrame = 0;
        const auto capture = [&](const char* name, int columnShift = 0) {
            const double eyeX = 2.0 * columnShift / Extent;
            RenderCamera camera;
            camera.m_WorldTransform.SetLocation({eyeX, 0, 0});
            camera.m_ViewMatrix = Matrix4x4::Translation({-eyeX, 0, 0});
            // The blockers are clipped by the camera, but still cast into the visible receiver.
            camera.m_ProjectionMatrix = Matrix4x4::OrthographicLH(2, 2, 9.96, 11);
            camera.m_ViewProjectionMatrix = camera.m_ViewMatrix * camera.m_ProjectionMatrix;
            return renderer.Render(world, options, LightingDebugView::ShadowFactor, name, 0, &camera);
        };
        const auto red = [](const Capture& image, int x, int y) {
            return static_cast<int>(image.m_Bgra[y * image.m_RowPitch + x * 4 + 2]);
        };
        const auto penumbraWidth = [&](const Capture& image, double worldY) {
            const int row = static_cast<int>((1.0 - worldY) * 0.5 * Extent);
            int shadedPixels = 0;
            for (int column = 54; column <= 83; ++column)
            {
                const int visibility = red(image, column, row);
                shadedPixels += visibility > 25 && visibility < 230 ? 1 : 0;
            }
            return shadedPixels;
        };

        const auto hard = capture("sun-hard-reference");
        options.m_SunShadowAngularRadiusDegrees = .75f;
        const auto narrow = capture("sun-narrow-disk");
        options.m_SunShadowAngularRadiusDegrees = 1.5f;
        const auto soft = capture("sun-wide-disk");
        const auto stationary = capture("sun-wide-disk-stationary");
        const int hardWidth = penumbraWidth(hard, -.52);
        const int narrowWidth = penumbraWidth(narrow, -.52);
        const int softWidth = penumbraWidth(soft, -.52);
        const int contactWidth = penumbraWidth(soft, .52);
        Check(hard.m_Stats.m_VisiblePrimitiveCount == 1 && hard.m_Stats.m_VirtualShadow.m_RenderedPages > 1 &&
            hard.m_Stats.m_VirtualShadow.m_FallbackPages == 0 && soft.m_Stats.m_VirtualShadow.m_RenderedPages == 0,
            "the penumbra proof did not keep the offscreen casters and reuse the fine pages");

        int maxMotionDelta = 0;
        for (const int shift : {-4, -2, 2, 4})
        {
            const auto moved = capture("", shift);
            Check(moved.m_Stats.m_VirtualShadow.m_ReusedPages > 0 && moved.m_Stats.m_VirtualShadow.m_InvalidatedPages == 0,
                "camera movement invalidated the static solar shadow pages");
            for (const int row : {31, 97})
                for (int column = 54; column <= 83; ++column)
                    maxMotionDelta = std::max(maxMotionDelta,
                        std::abs(red(soft, column, row) - red(moved, column - shift, row)));
        }

        options.m_VirtualShadowPhysicalPages = 1;
        const auto constrained = capture("sun-wide-disk-coarse-fallback");
        const auto fallbackWidth = penumbraWidth(constrained, -.52);
        options.m_VirtualShadowPhysicalPages = 32;
        options.m_SunShadowAngularRadiusDegrees = 0;
        const auto restoredHard = capture("sun-hard-restored");
        std::cout << "SunSoftShadowProof {\"hard_width_pixels\":" << hardWidth
                  << ",\"narrow_width_pixels\":" << narrowWidth << ",\"wide_width_pixels\":" << softWidth
                  << ",\"near_width_pixels\":" << contactWidth << ",\"fallback_width_pixels\":" << fallbackWidth
                  << ",\"max_moved_delta\":" << maxMotionDelta << "}\n";
        Check(soft.Average(-.25, .52)[0] < 20 && soft.Average(-.25, -.52)[0] < 20 &&
            soft.Average(.45, -.52)[0] > 235 && contactWidth <= hardWidth + 2 &&
            narrowWidth >= hardWidth + 4 && softWidth >= narrowWidth + 5,
            "solar penumbra failed to contact-harden and grow with blocker distance and source angle");
        Check(constrained.m_Stats.m_VirtualShadow.m_PoolFallbackPages > 0 && fallbackWidth >= narrowWidth,
            "soft shadows lost their penumbra when the physical page pool fell back to coarse depth");
        Check(soft.m_Bgra == stationary.m_Bgra && hard.m_Bgra == restoredHard.m_Bgra && maxMotionDelta <= 6,
            "a stationary frame, fine-page boundary or zero-angle toggle changed the solar shadow unexpectedly");
    }

    void CheckVirtualShadowBudget(ProofRenderer& renderer)
    {
        Scene::World world;
        Plane(world, "Shadow budget receiver", {0, 0, .75}, .94, {1, 1, 1, 1});
        auto& priorityCaster = Plane(world, "Higher priority offscreen caster", {-1.18, -.33, .12}, .07, {.5f, .5f, .5f, 1});
        auto& deferredCaster = Plane(world, "Deferred offscreen caster", {-1.18, .33, .12}, .07, {.5f, .5f, .5f, 1});
        auto& sun = Sun(world, {-1, 0, -1}, 2);
        auto shadow = sun.GetLightingSettings();
        shadow.m_CastShadows = true;
        shadow.m_Resolution = 2048;
        Check(sun.SetLightingSettings(shadow), "could not configure the budget test shadow source");
        renderer.Build(world);
        SceneLightingOptions options;
        options.m_bEnableVirtualShadowMaps = true;
        options.m_VirtualShadowPhysicalPages = 16;
        options.m_VirtualShadowUpdatesPerFrame = 1;
        std::uint64_t frameNumber = 1;
        const auto capture = [&](const char* name) {
            return renderer.Render(world, options, LightingDebugView::ShadowFactor, name, 0, nullptr, frameNumber);
        };
        const auto cold = capture("vsm-budget-cold");
        const auto secondary = capture("vsm-budget-same-frame-secondary-view");
        const auto& first = cold.m_Stats.m_VirtualShadow;
        const auto& repeat = secondary.m_Stats.m_VirtualShadow;
        Check(first.m_UpdateBudget == 1 && first.m_ScheduledPages == 1 && first.m_RenderedPages == 1 &&
            first.m_UpdateCandidates == first.m_DeferredPages + 1 && first.m_DeferredPages > 0 &&
            repeat.m_UpdateBudget == 0 && repeat.m_RenderedPages == 0 && repeat.m_ReusedPages == 1 &&
            repeat.m_DeferredPages == first.m_DeferredPages && repeat.m_CoarseFallbackResolution == 512,
            "virtual shadow budget was exceeded by a cold view or a second view on the same frame");

        auto converged = cold;
        for (std::uint32_t update = 0; update < first.m_NearRequestedPages && converged.m_Stats.m_VirtualShadow.m_DeferredPages; ++update)
        {
            ++frameNumber;
            converged = capture(("vsm-budget-convergence-" + std::to_string(frameNumber)).c_str());
            const auto& data = converged.m_Stats.m_VirtualShadow;
            Check(data.m_RenderedPages == 1 && data.m_RenderedPages == data.m_ScheduledPages &&
                data.m_UpdateCandidates == data.m_RenderedPages + data.m_DeferredPages,
                "static virtual shadows did not consume exactly their admitted page updates");
        }
        Check(converged.m_Stats.m_VirtualShadow.m_DeferredPages == 0 &&
            converged.m_Stats.m_VirtualShadow.m_RenderedPages + converged.m_Stats.m_VirtualShadow.m_ReusedPages == first.m_NearRequestedPages &&
            converged.Average(-.55, -.33)[0] < 35 && converged.Average(-.55, .33)[0] < 35,
            "static virtual shadows did not converge to both offscreen shadows");

        auto firstTransform = priorityCaster.GetRelativeTransform();
        firstTransform.SetLocation({-1.18, -.70, .12});
        priorityCaster.SetRelativeTransform(firstTransform);
        auto laterTransform = deferredCaster.GetRelativeTransform();
        laterTransform.SetLocation({-1.18, .70, .12});
        deferredCaster.SetRelativeTransform(laterTransform);
        ++frameNumber;
        const auto deferred = capture("vsm-budget-deferred-old-shadow-cleared");
        ++frameNumber;
        const auto updated = capture("vsm-budget-deferred-page-published");
        ++frameNumber;
        const auto idle = capture("vsm-budget-idle");
        const auto& motion = deferred.m_Stats.m_VirtualShadow;
        std::cout << "VirtualShadowBudgetProof {\"candidates\":" << first.m_UpdateCandidates
                  << ",\"cold_deferred\":" << first.m_DeferredPages << ",\"motion_invalidated\":" << motion.m_InvalidatedPages
                  << ",\"motion_deferred\":" << motion.m_DeferredPages << ",\"old_shadow_during_defer\":" << deferred.Average(-.55, .33)[0]
                  << ",\"new_shadow_during_defer\":" << deferred.Average(-.55, .70)[0] << "}\n";
        Check(motion.m_InvalidatedPages >= 2 && motion.m_RenderedPages == 1 && motion.m_DeferredPages == 1 &&
            motion.m_CoarseFallbackResolution == 512 && deferred.Average(-.55, .33)[0] > 225 &&
            deferred.Average(-.55, .70)[0] < 35 && updated.m_Stats.m_VirtualShadow.m_DeferredPages == 0 &&
            updated.Average(-.55, .33)[0] > 225 && updated.Average(-.55, .70)[0] < 35 &&
            idle.m_Stats.m_VirtualShadow.m_RenderedPages == 0 && idle.m_Stats.m_VirtualShadow.m_ReusedPages == first.m_NearRequestedPages,
            "a budget-delayed invalidation preserved a stale shadow or failed to publish its replacement");
    }

    void CheckStaticGIChunkPublication(ProofRenderer& renderer)
    {
        Scene::World world;
        Plane(world, "Right receiver", {.55, 0, .85}, .42, {1, 1, 1, 1});
        Plane(world, "Left receiver", {-.55, 0, .85}, .42, {1, 1, 1, 1});
        Plane(world, "Right offscreen bounce", {1.55, 0, .15}, .5, {1, .02f, .02f, 1}, {0, 0, 1});
        Plane(world, "Left offscreen bounce", {-1.55, 0, .15}, .5, {.02f, 1, .02f, 1}, {0, 0, 1});
        Sun(world, {0, 0, 1}, 12);
        SceneLightingOptions options;
        options.m_bEnableDiffuseGI = true;
        options.m_DiffuseGIProbeSpacing = .25f;
        options.m_DiffuseGIProbesPerFrame = 4096;
        const auto capture = [&](const char* name) {
            return renderer.Render(world, options, LightingDebugView::DiffuseGI, name);
        };
        const auto addWall = [&]() {
            auto& wall = Plane(world, "New static region wall", {1.015, 0, .65}, .65, {0, 0, 0, 1}, {-1, 0, 0});
            wall.SetLoadedStaticMeshHandle({13, 1});
            return wall.GetOwner()->GetHandle();
        };
        const auto settle = [&](const char* name) {
            auto result = capture("");
            for (std::uint32_t frame = 0; frame < 13 && (result.m_Stats.m_DiffuseGI.m_TransitioningGIProbes ||
                result.m_Stats.m_DiffuseGI.m_SecondaryTransitioningProbes); ++frame)
                result = capture("");
            Check(result.m_Stats.m_DiffuseGI.m_TransitioningGIProbes == 0 &&
                result.m_Stats.m_DiffuseGI.m_SecondaryTransitioningProbes == 0 && result.m_Stats.m_DiffuseGI.m_SecondaryDeferredProbes == 0,
                "static chunk probe publication did not settle within the original full-budget window");
            return capture(name);
        };
        renderer.Build(world);
        const auto open = settle("gi-static-chunks-open");
        const auto openRed = open.Average(.8, 0)[0];
        const auto openGreen = open.Average(-.8, 0)[1];
        const auto actor = addWall();
        const auto pending = capture("gi-static-chunks-pending");
        const auto& pendingStats = pending.m_Stats.m_DiffuseGI;
        Check(openRed > 20 && openGreen > 20 && pendingStats.m_StaticChunksReady == 4 &&
            pendingStats.m_StaticChunksPending == 1 && pendingStats.m_StaticChunksReused == 4 &&
            pendingStats.m_ProbeHistoriesMigrated > 0 &&
            pending.Average(.8, 0)[0] + 12 < openRed && pending.Average(-.8, 0)[1] + 8 >= openGreen,
            "pending static geometry leaked old local light or invalidated unrelated visible GI");

        Check(world.DestroyActor(actor), "could not unload the unready GI wall");
        world.EndFrame();
        const auto canceled = settle("gi-static-chunks-canceled");
        Check(canceled.m_Stats.m_DiffuseGI.m_StaticChunksPending == 0 &&
            canceled.m_Bgra == open.m_Bgra,
            "unloaded pending geometry still blocked the active scene");

        (void)addWall();
        auto settled = capture("gi-static-chunks-reentered");
        for (unsigned i = 0; i < 24 && settled.m_Stats.m_DiffuseGI.m_StaticChunksPending; ++i)
            settled = capture("");
        Check(settled.m_Stats.m_DiffuseGI.m_StaticChunksPending == 0 &&
            settled.m_Stats.m_DiffuseGI.m_StaticChunksReady == 5 &&
            settled.m_Stats.m_DiffuseGI.m_TracedTriangles == 4616,
            "re-entered static geometry did not finish at its full source triangle count");
        const auto stable = settle("gi-static-chunks-settled");
        Check(stable.m_Stats.m_DiffuseGI.m_StaticGeometryUploadBytes == 0,
            "stationary static GI re-uploaded ready geometry");
        renderer.Build(world);
        options.m_DiffuseGIProbesPerFrame = 0;
        const auto reference = capture("gi-static-chunks-cold-reference");
        const auto error = [&](double x, std::size_t channel) {
            return std::abs(static_cast<int>(stable.Average(x, 0)[channel]) -
                static_cast<int>(reference.Average(x, 0)[channel]));
        };
        std::cout << "StaticGIChunkProof {\"pending\":" << pendingStats.m_StaticChunksPending
                  << ",\"ready_during_load\":" << pendingStats.m_StaticChunksReady
                  << ",\"old_red\":" << openRed << ",\"pending_red\":" << pending.Average(.8, 0)[0]
                  << ",\"known_green\":" << pending.Average(-.8, 0)[1]
                  << ",\"settled_red_error\":" << error(.8, 0) << ",\"settled_green_error\":" << error(-.8, 1) << "}\n";
        Check(stable.m_Bgra == reference.m_Bgra && stable.Average(.8, 0)[0] + 12 < openRed,
            "incremental static GI diverged from the same scene built cold");
    }

    void CheckDaylightSky(ProofRenderer& renderer)
    {
        Scene::World world;
        Plane(world, "Opaque foreground", {3, 0, 0}, .37, {0, 0, 0, 1}, {-1, 0, 0});
        Sun(world, {1, 0, 1}, 2);
        world.ResolveActor(world.SpawnActor("Outdoor sky"))->AddComponent<Scene::SkyLightComponent>();
        renderer.Build(world);

        const auto view = [](double yaw) {
            RenderCamera camera;
            camera.m_ViewMatrix = Matrix4x4::LookAtLH(Vector3::Zero(), {std::cos(yaw), std::sin(yaw), 0}, {0, 0, 1});
            camera.m_ProjectionMatrix = Matrix4x4::PerspectiveFovLH(65, 1, .15, 500);
            camera.m_ViewProjectionMatrix = camera.m_ViewMatrix * camera.m_ProjectionMatrix;
            return camera;
        };
        const auto firstView = view(0);
        const auto turnedView = view(.52);
        SceneLightingOptions options;
        options.m_Daylight = DaylightSettings{
            .m_ToSun = Vector3(.966, .238, .12).Normalized(),
            .m_SunColor = {1, .8f, .62f, 1},
            .m_SkyColor = {.28f, .45f, .82f, 1},
            .m_GroundColor = {.10f, .064f, .038f, 1},
            .m_SunIntensity = 8,
            .m_SkyIntensity = 1,
        };
        const auto sunPosition = options.m_Daylight->m_ToSun * 50;
        const auto firstSun = firstView.m_ViewProjectionMatrix.TransformPoint(sunPosition);
        const auto turnedSun = turnedView.m_ViewProjectionMatrix.TransformPoint(sunPosition);
        const auto day = renderer.Render(world, options, LightingDebugView::Lit, "sky-day", 0, &firstView);
        const auto turned = renderer.Render(world, options, LightingDebugView::Lit, "sky-camera-rotated", 0, &turnedView);
        options.m_ExposureEV = -2;
        const auto exposed = renderer.Render(world, options, LightingDebugView::Lit, "sky-exposure-minus-two", 0, &firstView);
        options.m_ExposureEV = 0;
        options.m_Daylight->m_SunIntensity = 0;
        options.m_Daylight->m_SkyColor = {.025f, .045f, .12f, 1};
        options.m_Daylight->m_SkyIntensity = .13f;
        const auto night = renderer.Render(world, options, LightingDebugView::Lit, "sky-night", 0, &firstView);
        options.m_Daylight.reset();
        const auto legacy = renderer.Render(world, options, LightingDebugView::Lit, "sky-no-preset", 0, &firstView);

        const auto daySun = day.PeakRed(firstSun.X(), firstSun.Y());
        const auto turnedPeak = turned.PeakRed(turnedSun.X(), turnedSun.Y());
        const auto turnedOld = turned.PeakRed(firstSun.X(), firstSun.Y());
        const auto zenith = day.Average(0, .72)[2];
        const auto ground = day.Average(0, -.72)[2];
        const auto silhouette = day.Average(0, 0)[2];
        const auto dimmer = exposed.Average(0, .72)[2];
        const auto nightZenith = night.Average(0, .72)[2];
        std::cout << "DaylightSkyProof {\"day_sun\":" << daySun << ",\"turned_sun\":" << turnedPeak
                  << ",\"old_sun_after_turn\":" << turnedOld << ",\"zenith\":" << zenith
                  << ",\"ground\":" << ground << ",\"foreground\":" << silhouette
                  << ",\"exposure_minus_two\":" << dimmer << ",\"night_zenith\":" << nightZenith << "}\n";
        Check(daySun > 231 && turnedPeak > 231 && turnedPeak > turnedOld + 35 && firstSun.X() * turnedSun.X() < 0,
            "daylight sky sun failed to follow perspective camera rotation");
        Check(zenith > ground + 25 && zenith > silhouette + 50 && zenith > dimmer + 35 && zenith > nightZenith + 70 &&
            legacy.Average(0, .72)[2] == 0 && day.m_Stats.m_SkyDrawCount == 1 && night.m_Stats.m_SkyDrawCount == 1 &&
            legacy.m_Stats.m_SkyDrawCount == 0 && day.m_Stats.m_DrawCount == 1,
            "sky gradient, exposure, night time, foreground isolation or legacy compatibility failed");
    }

    void CheckPhotographedEnvironment(ProofRenderer& renderer)
    {
        Scene::World world;
        auto& mirror = Plane(world, "Environment test surface", {3, 0, 0}, .45, {1, 1, 1, 1}, {-1, 0, 0});
        mirror.SetLoadedMaterialHandle({14, 1});
        world.ResolveActor(world.SpawnActor("Photographed ambient light"))->AddComponent<Scene::SkyLightComponent>();
        renderer.Build(world);

        using HalfRgba = std::array<std::uint16_t, 4>;
        constexpr HalfRgba Red{0x4400, 0, 0, 0x3c00};
        constexpr HalfRgba Blue{0, 0, 0x4400, 0x3c00};
        constexpr HalfRgba Green{0, 0x4400, 0, 0x3c00};
        constexpr HalfRgba Purple{0x3c00, 0, 0x3c00, 0x3c00};
        std::vector<TextureMip> mips;
        for (std::uint32_t level = 0; level < 3; ++level)
        {
            const auto width = 32u >> level;
            const auto height = 16u >> level;
            auto& mip = mips.emplace_back(TextureMip{width, height, width * 8, {}});
            mip.m_Pixels.reserve(width * height * 8);
            for (std::uint32_t y = 0; y < height; ++y)
                for (std::uint32_t x = 0; x < width; ++x)
                {
                    const auto& texel = level == 2 ? Purple : level == 1 ? Green :
                        x >= width / 4 && x < 3 * width / 4 ? Red : Blue;
                    for (const auto component : texel)
                    {
                        mip.m_Pixels.push_back(static_cast<std::uint8_t>(component));
                        mip.m_Pixels.push_back(static_cast<std::uint8_t>(component >> 8));
                    }
                }
        }
        auto decoded = LoadAntTexture(SaveAntTexture(TextureAsset(TexturePixelFormat::R16G16B16A16Float,
            std::move(mips))), "Photographed ambient proof");
        Check(decoded.HasValue(), "could not decode HDR environment source");

        RenderCamera camera;
        camera.m_ViewMatrix = Matrix4x4::LookAtLH(Vector3::Zero(), {1, 0, 0}, {0, 0, 1});
        camera.m_ProjectionMatrix = Matrix4x4::PerspectiveFovLH(65, 1, .15, 500);
        camera.m_ViewProjectionMatrix = camera.m_ViewMatrix * camera.m_ProjectionMatrix;
        SceneLightingOptions settings;
        settings.m_bEnableDirect = false;
        settings.m_Environment = MakeShared<TextureAsset>(std::move(decoded.GetValue()));
        settings.m_Daylight = DaylightSettings{.m_SkyColor = {.25f, .35f, .7f, 1}, .m_SunIntensity = 0};
        const auto capture = [&](const char* name) {
            return renderer.Render(world, settings, LightingDebugView::Lit, name, 0, &camera);
        };
        const auto first = capture("sky-env-photograph");
        const auto skyRed = first.Average(0, .72);
        const auto metalBlue = first.Average(0, 0);
        settings.m_Daylight->m_EnvironmentYawDegrees = 180;
        const auto rotated = capture("sky-env-yaw180");
        const auto skyBlue = rotated.Average(0, .72);
        const auto metalRed = rotated.Average(0, 0);
        settings.m_Daylight->m_EnvironmentTint = {.5f, 1, .5f, 1};
        settings.m_Daylight->m_EnvironmentIntensity = .5f;
        const auto dimmed = capture("sky-env-tinted");
        const auto dimmedSky = dimmed.Average(0, .72);
        const auto dimmedMetal = dimmed.Average(0, 0);
        settings.m_Daylight->m_EnvironmentTint = {1, 1, 1, 1};
        settings.m_Daylight->m_EnvironmentIntensity = 1;
        mirror.SetLoadedMaterialHandle({5, 1});
        const auto glassRed = capture("sky-env-glass-red-reflection").Average(0, 0);
        settings.m_Daylight->m_EnvironmentYawDegrees = 0;
        const auto glassBlue = capture("sky-env-glass-blue-reflection").Average(0, 0);
        mirror.SetLoadedMaterialHandle({15, 1});
        const auto rough = capture("sky-env-rough-ggx-level").Average(0, 0);
        mirror.SetLoadedMaterialHandle({16, 1});
        const auto diffuse = capture("sky-env-diffuse-level").Average(0, 0);
        settings.m_Environment.Reset();
        const auto fallback = capture("sky-env-analytic-fallback");

        std::cout << "PhotographedEnvironmentProof {\"skyRed\":" << skyRed[0] << ",\"skyBlue\":" << skyBlue[2]
            << ",\"metalBlue\":" << metalBlue[2] << ",\"metalRed\":" << metalRed[0]
            << ",\"dimmedSkyBlue\":" << dimmedSky[2] << ",\"dimmedMetalRed\":" << dimmedMetal[0]
            << ",\"glassRed\":" << glassRed[0] << ",\"glassBlue\":" << glassBlue[2]
            << ",\"roughGreen\":" << rough[1] << ",\"diffuseRed\":" << diffuse[0]
            << ",\"diffuseGreen\":" << diffuse[1] << "}\n";
        Check(first.m_Stats.m_bPhotographedSky && rotated.m_Stats.m_bPhotographedSky &&
            skyRed[0] > 220 && skyRed[0] > skyRed[2] + 110 && metalBlue[2] > metalBlue[0] + 100 &&
            skyBlue[2] > skyBlue[0] + 110 && metalRed[0] > metalRed[2] + 100,
            "visible HDR environment and reflected world direction did not rotate together");
        Check(skyBlue[2] > dimmedSky[2] + 26 && metalRed[0] > dimmedMetal[0] + 26,
            "visible HDR environment and reflection did not share tint and intensity");
        Check(glassRed[0] > skyBlue[0] + 65 && glassBlue[2] > skyRed[2] + 65,
            "thin glass did not reflect the HDR world direction opposite the visible background");
        Check(rough[1] > rough[0] + 120 && rough[1] > rough[2] + 120 &&
            diffuse[0] > diffuse[1] + 35 && diffuse[2] > diffuse[1] + 35,
            "the HDR rough GGX and diffuse terminal mips were not selected independently");
        Check(!fallback.m_Stats.m_bPhotographedSky && fallback.m_Stats.m_SkyDrawCount == 1,
            "removing an HDR map did not restore the authored analytic sky");
    }

    void CheckHdrDiffuseSkyVisibility(ProofRenderer& renderer)
    {
        Scene::World world;
        for (const auto x : {-.60, -.14, .66})
            Plane(world, "Matte grey card", {x, 0, .32}, .13, {1, 1, 1, 1}).SetLoadedMaterialHandle({17, 1});
        const LinearColor wallColor{.2f, .2f, .2f, 1};
        Plane(world, "Interior front wall behind camera plane", {-.60, 0, -.04}, .30, wallColor, {0, 0, 1});
        Plane(world, "Interior back wall", {-.60, 0, .47}, .30, wallColor);
        Plane(world, "Interior left wall", {-.83, 0, .21}, .30, wallColor, {1, 0, 0});
        Plane(world, "Interior divider", {-.37, 0, .21}, .30, wallColor, {-1, 0, 0});
        Plane(world, "Interior ceiling", {-.60, .29, .21}, .30, wallColor, {0, -1, 0});
        Plane(world, "Interior floor", {-.60, -.29, .21}, .30, wallColor, {0, 1, 0});
        renderer.Build(world);

        constexpr std::uint32_t width = 16, height = 8;
        TextureMip hdrMip{width, height, width * 8, {}};
        for (auto i = 0u; i < width * height * 4; ++i)
        {
            hdrMip.m_Pixels.push_back(0x00);
            hdrMip.m_Pixels.push_back(0x3c); // Linear half 1.0 in RGBA.
        }
        SceneLightingOptions options;
        options.m_Environment = MakeShared<TextureAsset>(TexturePixelFormat::R16G16B16A16Float,
            std::vector<TextureMip>{std::move(hdrMip)}, "Uniform HDR grey-card environment");
        options.m_bEnableDirect = false;
        options.m_bEnableDiffuseGI = true;
        options.m_DiffuseGIProbeSpacing = .35f;
        options.m_DiffuseGIProbesPerFrame = 0;
        options.m_bEnableDiffuseGISkyVisibility = false;
        const auto render = [&](const char* name) {
            return renderer.Render(world, options, LightingDebugView::Lit, name);
        };
        const auto redAt = [](const Capture& capture, double x) { return static_cast<int>(capture.Average(x, 0)[0]); };
        const auto off = render("gi-hdr-sky-visibility-off");
        options.m_bEnableDiffuseGISkyVisibility = true;
        const auto reference = render("gi-hdr-sky-visibility-converged");
        const int indoorOff = redAt(off, -.60), indoor = redAt(reference, -.60);
        const int neighbourOff = redAt(off, -.14), neighbour = redAt(reference, -.14);
        const int outdoorOff = redAt(off, .66), outdoor = redAt(reference, .66);
        Check(indoor <= 14 && neighbour >= 130 && std::abs(outdoorOff - outdoor) <= 3,
            "sealed sky test leaked energy indoors or dimmed the adjacent exposed wall");
        Check(indoorOff >= 100 && std::abs(indoorOff - outdoorOff) <= 1 && std::abs(indoorOff - neighbourOff) <= 1 &&
            indoorOff - indoor >= 25 && neighbour >= indoor + 15 && std::abs(outdoorOff - outdoor) <= 6,
            "HDR diffuse sky visibility did not separate the enclosed, adjacent and outdoor grey cards");

        renderer.Build(world);
        options.m_DiffuseGIProbesPerFrame = 16;
        const auto cold = render("gi-hdr-sky-visibility-cold");
        const auto early = render("gi-hdr-sky-visibility-cold-next");
        auto settled = early;
        int maximumStep = std::abs(redAt(early, -.60) - redAt(cold, -.60));
        int outdoorStep = std::abs(redAt(early, .66) - redAt(cold, .66));
        std::uint32_t completeFrames = 0;
        for (std::uint32_t frame = 0; frame < 80 && completeFrames < 13; ++frame)
        {
            auto sample = render("");
            maximumStep = std::max(maximumStep, std::abs(redAt(sample, -.60) - redAt(settled, -.60)));
            outdoorStep = std::max(outdoorStep, std::abs(redAt(sample, .66) - redAt(settled, .66)));
            completeFrames = sample.m_Stats.m_DiffuseGI.m_DeferredProbes == 0 ? completeFrames + 1 : 0;
            settled = std::move(sample);
        }
        const auto final = render("gi-hdr-sky-visibility-budgeted");
        Check(maximumStep <= 20 && outdoorStep <= 3, "sky publication introduced a visible luminance step");
        Check(completeFrames == 13 && std::abs(redAt(cold, -.60) - indoorOff) <= 1 &&
            std::abs(redAt(final, -.60) - indoor) <= 2 && std::abs(redAt(final, -.14) - neighbour) <= 2 &&
            std::abs(redAt(final, .66) - outdoor) <= 2 && maximumStep <= .67 * (indoorOff - indoor) + 2 && outdoorStep <= 6,
            "HDR sky visibility flashed during cold publication or failed to converge within its probe budget");
        std::cout << "HDRDiffuseSkyVisibilityProof {\"indoor_off\":" << indoorOff << ",\"indoor_on\":" << indoor
                  << ",\"adjacent_on\":" << neighbour << ",\"outdoor_off\":" << outdoorOff << ",\"outdoor_on\":" << outdoor
                  << ",\"cold_indoor\":" << redAt(cold, -.60) << ",\"settled_indoor\":" << redAt(final, -.60)
                  << ",\"max_indoor_step\":" << maximumStep << ",\"max_outdoor_step\":" << outdoorStep << "}\n";
    }

    void CheckMotionVectors(ProofRenderer& renderer)
    {
        Scene::World world;
        Plane(world, "Background", {0,0,3.0}, 4, {.02f,.65f,.02f,1});
        auto& rigid = Plane(world, "Sliding panel", {-.625,.25,1}, .105, {.85f,.015f,.01f,1});
        auto& skin = Plane(world, "Joint-driven patch", {.5625,-.25,1}, 1, {.1f,.12f,.9f,1});
        skin.SetLoadedStaticMeshHandle({12,1});
        const auto pose = [&](double dx) {
            skin.SetSkinPose({{Matrix4x4::Translation({dx,0,0})},
                Bounds::FromBox(Box({dx-.2,-.2,0},{dx+.2,.2,0}))});
        };
        pose(0);
        Plane(world, "Occluding post", {.328125,-.175,.7}, .045, {.7f,.65f,.1f,1});
        Plane(world, "Wind leaf", {.37,.38,1}, .18, {1,1,1,1}).SetLoadedMaterialHandle({55,1});
        Sun(world, {0,0,-1}, 3.1f);
        renderer.Build(world);
        SceneLightingOptions options;
        options.m_bTemporalAA = true;
        options.m_FoliageWind = .10f;
        RenderCamera camera;
        camera.m_ProjectionMatrix = Matrix4x4::PerspectiveFovLH(90.,1.,.03,10.);
        camera.m_ViewProjectionMatrix = camera.m_ProjectionMatrix;
        D3D12::D3D12TextureReadback vectors;
        const auto sample = [&](int x, int y, int c) {
            std::uint16_t bits = 0;
            std::memcpy(&bits, vectors.m_Pixels.data() + y*vectors.m_RowPitchInBytes + x*8 + c*2, sizeof(bits));
            return Float16::FromBits(bits).ToFloat();
        };
        const auto draw = [&](std::uint64_t frame, const char* label) {
            return renderer.Render(world, options, LightingDebugView::Lit, label, 0, &camera, frame,
                double(frame)*.22, &vectors);
        };
        const auto first = draw(1,"motion-initial");
        Check(!first.m_Stats.m_bTemporalHistoryValid && sample(24,48,3) == 0,
            "first view claimed motion against unsubmitted history");
        rigid.SetRelativeTransform(Transform({-.3125,.25,1},Quaternion::Identity(),Vector3(.105,.105,1)));
        pose(-.25);
        const auto second = draw(2,"motion-moved");
        float gust = 0;
        for (int y=30; y<44; ++y)
            for (int x=78; x<96; ++x)
                gust=std::max(gust,std::abs(sample(x,y,0))+std::abs(sample(x,y,1)));
        const auto exposed = second.Average(-.625,.25);
        std::cout << "MOTION_PROOF rigid=" << sample(44,48,0) << " skin=" << sample(84,80,0)
                  << " wind=" << gust << " revealed=" << exposed[0] << ',' << exposed[1] << '\n';
        Check(second.m_Stats.m_bTemporalHistoryValid && second.m_Stats.m_MotionRigid &&
            second.m_Stats.m_MotionSkinned && second.m_Stats.m_MotionWind && gust > .05f,
            "motion submissions or wind history missing");
        Check(std::abs(sample(44,48,0)+20) < .08f && std::abs(sample(84,80,0)-16) < .08f &&
              std::abs(sample(84,80,1)) < .08f && std::abs(sample(84,80,2)-1) < .005f,
            "rigid or skinned motion did not reproduce the submitted pose in unjittered pixels");
        Check(sample(94,80,3)==0 && sample(24,48,3)==0 && exposed[1]>exposed[0]+50,
            "occluder or newly exposed background retained foreground motion");
        const auto held=draw(3,"motion-held");
        Check(held.m_Stats.m_MotionRigid==0 && std::abs(sample(84,80,0)) < .05f &&
            std::abs(sample(84,80,1)) < .05f,"stationary skin moved with camera jitter");
        const auto cut=draw(17,"motion-cut");
        Check(!cut.m_Stats.m_bTemporalHistoryValid && sample(84,80,3)==0,
            "motion history survived a frame discontinuity");
    }

    void CheckInstancedSurfaces(ProofRenderer& renderer)
    {
        Scene::World world;
        Scene::ActorHandle selected;
        for (int i = 0; i < 132; ++i)
        {
            const Vector3 center(-.88 + (i%12)*.16, -.85 + (i/12)*.17, .52);
            auto& panel = Plane(world, "Painted board", center, .062, {1,1,1,1});
            panel.SetLoadedMaterialHandle({LightBenchMaterialBase + (i == 30 ? 0u : 2u),1});
            if (i == 81) selected = panel.GetOwner()->GetHandle();
            panel.SetRelativeTransform(Transform(center,
                Quaternion::FromAxisAngleDegrees(Vector3::UnitY(), i%2 ? 20 : -7), {.062,.071,1.0}));
        }
        Sun(world, {0,0,-1}, 3.14159265f);
        renderer.Build(world);
        renderer.Select(selected);
        SceneLightingOptions options;
        options.m_bMeshInstancing = false;
        const auto separate = renderer.Render(world, options, LightingDebugView::Lit, "boards-separate");
        options.m_bMeshInstancing = true;
        const auto batched = renderer.Render(world, options, LightingDebugView::Lit, "boards-instanced");
        Check(separate.m_Stats.m_DrawCount == 132 && batched.m_Stats.m_DrawCount == 5 &&
              batched.m_Stats.m_InstancedSurfaceObjects == 130 && batched.m_Stats.m_InstancedSurfaceDraws == 3,
              "rigid instances did not split on selected actor, material and constant buffer capacity");
        Check(separate.m_Stats.m_SurfaceTriangles == batched.m_Stats.m_SurfaceTriangles &&
              batched.m_Stats.m_SurfaceTriangles == 264, "instance triangle accounting changed");
        Check(separate.m_Bgra == batched.m_Bgra, "instanced transforms or selected material changed rendered pixels");
        const auto highlight = renderer.Render(world, options, LightingDebugView::Selection, "boards-highlight");
        renderer.Select({});
        const auto clear = renderer.Render(world, options, LightingDebugView::Selection, "boards-unselected");
        Check(clear.m_Stats.m_DrawCount == 4 && clear.m_Bgra != highlight.m_Bgra,
              "clearing selection did not change the highlight or rejoin the instance group");
        std::cout << "InstancedSurfaceProof {\"objects\":132,\"triangles\":264,\"separate\":"
                  << separate.m_Stats.m_DrawCount << ",\"selected\":" << batched.m_Stats.m_DrawCount
                  << ",\"unselected\":" << clear.m_Stats.m_DrawCount << ",\"differentPixels\":0}\n";
    }

    void CheckLightBench(ProofRenderer& renderer)
    {
        Scene::World world;
        for (std::uint32_t i = 0; i != 3; ++i)
        {
            const double x = (double(i)-1)*.63;
            Plane(world, "Diffuse card", {x,.66,.84},.22,{1,1,1,1}).SetLoadedMaterialHandle({LightBenchMaterialBase+i,1});
            auto& sphere = Plane(world, "Roughness sphere", {x,.02,.60}, .24, {1,1,1,1});
            sphere.SetLoadedStaticMeshHandle(LightBenchSphere);
            sphere.SetLoadedMaterialHandle({LightBenchMaterialBase+3+i,1});
            sphere.SetRelativeTransform(Transform({x,.02,.60}, Quaternion::Identity(), Vector3(.24,.24,.24)));
        }
        Plane(world, "Matte bench", {0,0,.95}, .99,{.15f,.15f,.15f,1});
        Plane(world, "Baffle", {-.48,-.60,.48}, .135,{.3f,.3f,.3f,1});
        auto& sun = Sun(world, {0,0,-1}, 3.14159265f);
        auto& lamp = world.ResolveActor(world.SpawnActor("Diffuser"))->AddComponent<Scene::PointLightComponent>();
        lamp.SetRelativeTransform(Transform({-.69,-.60,.15}, Quaternion::Identity(), Vector3(1,1,1)));
        Scene::LocalLightSettings config;
        config.m_Intensity = 3;
        config.m_Range = 2.25f;
        config.m_Enabled = false;
        Check(lamp.SetLightingSettings(config), "cannot disable bench emitter");
        renderer.Build(world);
        SceneLightingOptions options;
        const auto sunlight = renderer.Render(world, options, LightingDebugView::Lit, "bench-sun");
        const auto dark = sunlight.Average(-.63,.66)[0], mid = sunlight.Average(0,.66)[0],
            bright = sunlight.Average(.63,.66)[0];
        Check(mid > dark + 30 && bright > mid + 30, "reflectance cards lost their tonal separation");
        sun.SetLightEnabled(false);
        config.m_Enabled = true;
        config.m_SourceRadius = -.1f;
        Check(!lamp.SetLightingSettings(config), "negative emitter radius accepted");
        config.m_SourceRadius = .501f;
        Check(!lamp.SetLightingSettings(config), "out-of-budget emitter radius accepted");
        config.m_SourceRadius = .001f;
        options.m_LocalShadowResolution = 256;
        Check(lamp.SetLightingSettings(config), "cannot set compact emitter");
        const auto small = renderer.Render(world, options, LightingDebugView::Lit, "bench-point");
        config.m_SourceRadius = .16f;
        Check(lamp.SetLightingSettings(config), "cannot set broad emitter");
        const auto large = renderer.Render(world, options, LightingDebugView::Lit, "bench-disk");
        const auto held = renderer.Render(world, options, LightingDebugView::Lit, "bench-held");
        unsigned penumbra = 0, lobe = 0;
        for (unsigned y = 0; y < Extent; ++y)
            for (unsigned x = 0; x < Extent; ++x)
            {
                const auto offset = y * large.m_RowPitch + x * 4;
                const int delta = std::abs(int(large.m_Bgra[offset])-int(small.m_Bgra[offset]));
                if (y > 90 && x>38 && delta >= 3) ++penumbra;
                if (y>46 && y<77 && delta >= 3) ++lobe;
            }
        std::cout << "LIGHT_BENCH cards=" << dark << ',' << mid << ',' << bright << " penumbraPixels=" << penumbra
            << " metalPixels=" << lobe << " cachedFaces=" << held.m_Stats.m_LocalShadowCached << '\n';
        Check(penumbra >= 12 && lobe >= 4, "changing source size did not affect both visibility and reflectance");
        Check(held.m_Bgra == large.m_Bgra && held.m_Stats.m_LocalShadowCached == 6,
            "fixed light bench must retain the exact shadow and color under cache reuse");

        // Image reprojection cannot survive a large turn, the exposure meter can.
        options.m_bPhotographicCamera = true;
        options.m_bTemporalAA = true;
        options.m_CameraExposureRangeEV = 1.0f;
        const auto meter = [&](std::uint64_t number, Vector3 eye, double yaw) {
            RenderCamera view;
            view.m_WorldTransform.SetLocation(eye);
            view.m_ViewMatrix = Matrix4x4::LookAtLH(eye, eye + Vector3{yaw,0,1}, {0,1,0});
            view.m_ProjectionMatrix = Matrix4x4::PerspectiveFovLH(60., 1., .03, 30.);
            view.m_ViewProjectionMatrix = view.m_ViewMatrix * view.m_ProjectionMatrix;
            return renderer.Render(world, options, LightingDebugView::Lit, "", 0, &view, number,
                double(number)/60.0).m_Stats;
        };
        const auto start = meter(40, {}, 0);
        const auto turn = meter(41, {}, .8);
        const auto hold = meter(42, {}, .8);
        const auto jump = meter(43, {0,0,-4}, .8);
        Check(start.m_bPhotographicCamera && !start.m_bMeterHistoryValid &&
            !turn.m_bTemporalHistoryValid && turn.m_bMeterHistoryValid &&
            std::abs(turn.m_MeterSeconds - 1.f/60) < 1e-6f &&
            hold.m_bTemporalHistoryValid && hold.m_bMeterHistoryValid && !jump.m_bMeterHistoryValid,
            "meter clock or rapid-turn exposure history was coupled to image reprojection");
    }

    void CheckEmitterResponse(ProofRenderer& renderer)
    {
        Scene::World world;
        auto& front = Plane(world, "Emitter normal", {0,.25,1}, .20, {1,1,1,1});
        auto& side = Plane(world, "Emitter grazing", {0,-.25,1}, .20, {1,1,1,1}, {.916515,0,-.4});
        Sun(world, {0,0,-1}, .01f);
        renderer.Build(world);
        SceneLightingOptions options;
        options.m_bPhotographicCamera = true;
        RenderCamera camera;
        camera.m_ProjectionMatrix = Matrix4x4::PerspectiveFovLH(90., 1., .03, 10.);
        camera.m_ViewProjectionMatrix = camera.m_ProjectionMatrix;
        const auto expose = [&](AssetHandle material, const char* name) {
            front.SetLoadedMaterialHandle(material);
            side.SetLoadedMaterialHandle(material);
            return renderer.Render(world, options, LightingDebugView::Lit, name, 0, &camera);
        };
        const auto matte = expose(MatteEmitterMaterial, "matte-emission");
        const auto diffuser = expose(DiffuserMaterial, "diffuser-emission");
        const auto restored = expose(MatteEmitterMaterial, "restored-emission");
        const auto bright = diffuser.Average(0,.25)[0], rim = diffuser.Average(0,-.25)[0];
        const auto normal = matte.Average(0,.25)[0], tilted = matte.Average(0,-.25)[0];
        std::cout << "EmitterResponseProof {\"front\":" << bright << ",\"edge\":" << rim
                  << ",\"matteFront\":" << normal << ",\"matteEdge\":" << tilted << "}\n";
        Check(diffuser.m_Stats.m_bPhotographicCamera && bright > normal && normal > rim + 10 &&
              std::abs(int(normal) - int(tilted)) <= 3 && restored.m_Bgra == matte.m_Bgra,
              "diffuser angle, matte control or camera reset failed");
    }

    void CheckStationaryDepth(ProofRenderer& renderer)
    {
        Scene::World world;
        auto& counter = Plane(world, "Static counter", {0,0,.8}, .95, {.72f,.71f,.65f,1});
        auto& display = Plane(world, "Sliding display", {-.28,0,.46}, .11, {.27f,.15f,.03f,1});
        display.PrepareForMotion();
        SceneLightingOptions options;
        options.m_LocalLights.push_back({.m_Position = {-.56,0,.12}, .m_Intensity = 7, .m_Range = 2});
        options.m_LocalShadowResolution = 128;
        renderer.Build(world);
        const auto initial = renderer.Render(world, options, LightingDebugView::Lit, "cube-stationary");
        auto pose = display.GetRelativeTransform();
        pose.SetLocation({-.28,.2,.46});
        display.SetRelativeTransform(pose);
        const auto moved = renderer.Render(world, options, LightingDebugView::Lit, "cube-rigid");
        const auto held = renderer.Render(world, options, LightingDebugView::Lit, "cube-held");
        // Build a fresh scene with no motion history. Its full depth draw
        // must agree with the restored face, including the vacated pixels.
        Scene::World reference;
        Plane(reference, "Counter", {0,0,.8}, .95, {.72f,.71f,.65f,1});
        Plane(reference, "Display", {-.28,.2,.46}, .11, {.27f,.15f,.03f,1});
        auto stationary = counter.GetRelativeTransform();
        stationary.SetLocation({0,0,.77});
        counter.SetRelativeTransform(stationary);
        const auto changed = renderer.Render(world, options, LightingDebugView::Lit, "cube-new-base");
        renderer.Build(reference);
        const auto full = renderer.Render(reference, options, LightingDebugView::Lit, "cube-reference");
        Check(initial.m_Stats.m_LocalStaticFills && moved.m_Stats.m_LocalStaticRestores &&
            !moved.m_Stats.m_LocalStaticFills && !held.m_Stats.m_LocalShadowFaces &&
            initial.Average(0,0)[0] + 25 < moved.Average(0,0)[0] && held.m_Bgra == moved.m_Bgra &&
            moved.m_Bgra == full.m_Bgra && changed.m_Bgra != moved.m_Bgra,
            "local shadow restore did not match a complete full-resolution draw");
        std::cout << "LocalShadowRestoreProof {\"fills\":" << initial.m_Stats.m_LocalStaticFills
                  << ",\"restores\":" << moved.m_Stats.m_LocalStaticRestores << ",\"matched\":true}\n";
    }

    void CheckShadowCoverage(ProofRenderer& renderer)
    {
        Scene::World world;
        Plane(world, "Receiver", {0, 0, .8}, .95, {.72f, .71f, .65f, 1});
        auto& caster = Plane(world, "Test panel", {-.28, 0, .46}, .11, {.27f, .15f, .03f, 1});
        caster.SetLoadedMaterialHandle(ShadowSurface);
        renderer.UpdateShadowSurface({.2f, .2f, .2f, 1}, {});
        renderer.Build(world);
        SceneLightingOptions options;
        options.m_LocalLights.push_back({.m_Position = {-.56, 0, .12}, .m_Intensity = 7, .m_Range = 2});
        options.m_LocalShadowResolution = 128;
        const auto solid = renderer.Render(world, options, LightingDebugView::Lit, "solid-initial");
        renderer.UpdateShadowSurface({.5f, .2f, .1f, 1}, {.m_Emissive = {.2f, .3f, .4f, 1}});
        const auto tinted = renderer.Render(world, options, LightingDebugView::Lit, "solid-repainted");
        Check(solid.m_Bgra != tinted.m_Bgra && tinted.m_Stats.m_LocalShadowCached == 6 &&
            tinted.m_Stats.m_LocalShadowFaces == 0 && solid.Average(0,0) == tinted.Average(0,0),
            "changing an opaque shader should update its color without redrawing cubemap depth");

        // Replacing the shader behind the exact same handle can still change coverage.
        const MaterialSurfaceParameters cut{.m_bAlphaMasked = true, .m_AlphaCutoff = .5f};
        renderer.UpdateShadowSurface({.5f, .2f, .1f, 0}, cut);
        const auto hole = renderer.Render(world, options, LightingDebugView::Lit, "solid-cutout");
        renderer.UpdateShadowSurface({.5f, .2f, .1f, 1}, cut);
        const auto filled = renderer.Render(world, options, LightingDebugView::Lit, "solid-filled");
        Check(hole.m_Stats.m_LocalShadowFaces && filled.m_Stats.m_LocalShadowFaces &&
            hole.Average(0,0)[0] > filled.Average(0,0)[0] + 25 && filled.Average(0,0) == solid.Average(0,0),
            "cutout changes must invalidate the visible blocker");

        renderer.UpdateShadowSurface({.2f, .3f, .5f, 1}, {.m_bDoubleSided = true, .m_bThinGlass = true});
        const auto glass = renderer.Render(world, options, LightingDebugView::Lit, "solid-glass");
        Check(glass.m_Stats.m_LocalShadowFaces && glass.Average(0,0) == hole.Average(0,0),
            "switching to glass left an obsolete cached shadow");
    }

    void CheckPracticalLighting(ProofRenderer& renderer)
    {
        Scene::World world;
        Plane(world, "Counter", {0, 0, .8}, .95, {.72f, .71f, .65f, 1});
        auto& caster = Plane(world, "Counter display", {-.28, 0, .46}, .11, {.27f, .15f, .03f, 1});
        renderer.Build(world);
        SceneLightingOptions options;
        options.m_LocalLights.push_back({.m_Position = {-.56, 0, .12}, .m_Intensity = 7, .m_Range = 2});
        const auto noShadow = renderer.Render(world, options, LightingDebugView::Lit, "counter-unshadowed");
        options.m_LocalShadowResolution = 128;
        const auto lit = renderer.Render(world, options, LightingDebugView::Lit, "counter-shadow");
        const auto reused = renderer.Render(world, options, LightingDebugView::Lit, "counter-reuse");
        Check(lit.m_Stats.m_LocalShadowFaces == 6 && reused.m_Stats.m_LocalShadowCached == 6 &&
            reused.m_Stats.m_LocalShadowFaces == 0 && lit.Average(0, 0)[0] + 25 < noShadow.Average(0, 0)[0] &&
            lit.Average(.38, .31)[0] > 20 && lit.Average(0, 0) == reused.Average(0, 0),
            "local light blocker, unaffected surface or cached cubemap mismatch");

        // Insert camera-irrelevant lights before the only one casting a shadow.
        // Moving that light between logical words must not evict its physical cube.
        const auto lamp = options.m_LocalLights.front();
        const LocalLight remote{.m_Position = {30, 0, .1}, .m_Range = .15f};
        options.m_LocalLights.assign(64, remote);
        options.m_LocalLights.push_back(lamp);
        const auto at65 = renderer.Render(world, options, LightingDebugView::Lit, "counter-shadow-65");
        Check(at65.m_Stats.m_LocalLights.m_DirectSubmitted == 65 && at65.m_Stats.m_LocalShadowLights == 1 &&
            at65.Average(0, 0) == lit.Average(0, 0), "logical light 65 lost the foreground blocker");
        options.m_LocalLights.assign(127, remote);
        options.m_LocalLights.push_back(lamp);
        const auto at128 = renderer.Render(world, options, LightingDebugView::Lit, "counter-shadow-128");
        Check(at128.m_Stats.m_LocalLights.m_DirectSubmitted == 128 && at128.m_Stats.m_LocalShadowFaces == 0 &&
            at128.m_Stats.m_LocalShadowCached == 6 && at128.Average(0, 0) == lit.Average(0, 0),
            "last logical light did not retain the same shadow cube");
        options.m_LocalLights.assign(1, lamp);

        // Changing a cone must neither evict its cube nor expose stale
        // depths in a face that did not receive light during an edit.
        auto cone = lamp;
        cone.m_bSpot = true;
        cone.m_Direction = {0, 0, 1};
        cone.m_InnerConeCosine = .99f;
        cone.m_OuterConeCosine = .96f;
        options.m_LocalLights.front() = cone;
        const auto axial = renderer.Render(world, options, LightingDebugView::Lit, "counter-axial");
        Check(axial.m_Stats.m_LocalShadowCached == 1 && axial.m_Stats.m_LocalShadowFaces == 0,
            "a narrow axial cone should reuse only its forward cube face");
        cone.m_SourceLength = .72f;
        options.m_LocalLights.front() = cone;
        const auto strip = renderer.Render(world, options, LightingDebugView::Lit, "counter-strip");
        Check(strip.m_Stats.m_LocalShadowCached == 5 && strip.m_Stats.m_LocalShadowFaces == 0,
            "strip endpoints require side faces even for a narrow cone");
        cone.m_SourceLength = 0;
        cone.m_Direction = {1, 0, 1};
        options.m_LocalLights.front() = cone;
        const auto seam = renderer.Render(world, options, LightingDebugView::Lit, "counter-cone-seam");
        Check(seam.m_Stats.m_LocalShadowCached == 2 && seam.m_Stats.m_LocalShadowFaces == 0,
            "a cone crossing the cube seam lost a neighbouring face");
        cone.m_Direction = {0, 0, -1};
        options.m_LocalLights.front() = cone;
        caster.SetActive(false);
        const auto away = renderer.Render(world, options, LightingDebugView::Lit, "counter-away");
        Check(away.m_Stats.m_LocalShadowCached == 1 && away.m_Stats.m_LocalShadowFaces == 0,
            "an edit behind the cone should not redraw the active depth face");
        options.m_LocalLights.front() = lamp;
        const auto removed = renderer.Render(world, options, LightingDebugView::Lit, "counter-removed");
        Check(removed.m_Stats.m_LocalShadowFaces > 0 && removed.Average(0, 0)[0] > lit.Average(0, 0)[0] + 25,
            "local shadow face survived removal of its caster");

        RenderCamera camera;
        camera.m_ProjectionMatrix = Matrix4x4::PerspectiveFovLH(62., 1., .03, 20.);
        camera.m_ViewProjectionMatrix = camera.m_ProjectionMatrix;
        options.m_bTemporalAA = options.m_bScreenReflections = true;
        const auto frame = [&](std::uint64_t number) {
            return renderer.Render(world, options, LightingDebugView::Lit, "", 0, &camera, number);
        };
        const auto first = frame(100);
        const auto next = frame(101);
        const auto cut = frame(111);
        Check(first.m_Stats.m_bTemporalAA && !first.m_Stats.m_bTemporalHistoryValid &&
            next.m_Stats.m_bScreenReflections && next.m_Stats.m_bTemporalHistoryValid &&
            !cut.m_Stats.m_bTemporalHistoryValid && first.Average(0, 0)[0] > 20 &&
            next.Average(0, 0)[0] > 20, "temporal warmup, color or frame discontinuity failed");

        options.m_bEnableDiffuseGI = true;
        options.m_ScreenDiffuseStrength = .7f;
        options.m_bPhotographicCamera = true;
        options.m_CameraFocusMeters = .8f;
        options.m_CameraExposureRangeEV = 1;
        options.m_LocalShadowSourceRadius = .08f;
        options.m_FoliageWind = .036f;
        options.m_SkinDiffusionMillimeters = 4.1f;
        const auto cold = frame(112);
        const auto warm = frame(113);
        const auto discontinuity = frame(125);
        options.m_ScreenDiffuseStrength = 0;
        const auto reset = frame(126);
        Check(!cold.m_Stats.m_bTemporalHistoryValid && cold.m_Stats.m_ScreenDiffuseStrength == 0 &&
            warm.m_Stats.m_bPhotographicCamera && warm.m_Stats.m_bSkinDiffusion && warm.m_Stats.m_bTemporalHistoryValid &&
            warm.m_Stats.m_CameraFocusMeters == .8f && warm.m_Stats.m_CameraExposureRangeEV == 1 &&
            warm.m_Stats.m_FoliageWind == .036f && warm.m_Stats.m_LocalShadowSourceRadius == .08f && warm.m_Stats.m_ScreenDiffuseStrength == .7f &&
            warm.Average(0, 0)[0] > 20 && !discontinuity.m_Stats.m_bTemporalHistoryValid &&
            discontinuity.m_Stats.m_ScreenDiffuseStrength == 0 && !reset.m_Stats.m_bTemporalHistoryValid,
            "screen diffuse, camera metering or history invalidation failed");

        // Position a dark foreground edge exactly on the centre of a pixel.
        // Subpixel jitter alternates its coverage between two depth layers.
        Scene::World silhouettes;
        Plane(silhouettes, "Pale wall", {0,0,1}, 1.1, {.78f,.78f,.78f,1});
        const double edge = .5 / (Extent * camera.m_ProjectionMatrix.At(0,0));
        auto& foreground = Plane(silhouettes, "Dark trim", {edge-.55,0,.5}, .55, {.038f,.038f,.038f,1});
        renderer.Build(silhouettes);
        SceneLightingOptions still;
        still.m_bTemporalAA = true;
        still.m_bPhotographicCamera = true;
        // Keep the source off the mirror direction. A head-on GGX highlight
        // would make both surfaces nearly white regardless of their albedos.
        still.m_LocalLights.push_back({.m_Position = {.75,.27,0}, .m_Intensity = 3.5f, .m_Range = 4});
        auto show = [&](unsigned n) {
            return renderer.Render(silhouettes, still, LightingDebugView::Lit, "", 0, &camera, n);
        };
        const auto red = [](const Capture& c, unsigned column) {
            return static_cast<int>(c.m_Bgra[(Extent/2) * c.m_RowPitch + column*4 + 2]);
        };
        int last = 0, peak = 0;
        constexpr unsigned column = Extent/2;
        for (unsigned n = 1; n <= 80; ++n)
        {
            const auto image = show(n);
            const auto value = red(image, column);
            if (n == 65)
                std::cout << "Coverage red samples " << red(image,column-4) << " " << red(image,column-1) << " " <<
                    value << " " << red(image,column+1) << " " << red(image,column+4)
                    << " History " << image.m_Stats.m_bTemporalHistoryValid << " AA " << image.m_Stats.m_bTemporalAA << '\n';
            if (n > 64)
            {
                peak = std::max(peak, std::abs(value-last));
                Check(image.m_Stats.m_bTemporalHistoryValid && red(image,column-4) + 6 < value &&
                    value + 6 < red(image,column+4), "stationary silhouette lost subpixel coverage");
            }
            last = value;
        }
        foreground.SetActive(false);
        const auto revealed = show(81);
        const auto ghost = std::abs(red(revealed,column) - red(revealed,column+3));
        std::cout << "TemporalEdgeProof peak=" << peak << " uncovered=" << ghost << '\n';
        Check(peak <= 8 && ghost <= 3, "TAA edge shimmer or stale foreground on reveal");
    }

    void CheckLocalLights(ProofRenderer& renderer)
    {
        Scene::World world;
        constexpr double worldX = 100000000.0;
        auto& card = Plane(world, "Local-light receiver", {worldX, 0, .70}, .92, {.5f, .5f, .5f, 1});
        card.SetLoadedMaterialHandle({17, 1});
        auto& point = world.ResolveActor(world.SpawnActor("Offscreen red point"))->AddComponent<Scene::PointLightComponent>();
        point.SetRelativeTransform(Transform({worldX - 1.20, 0, .20}, Quaternion::Identity(), Vector3(1, 1, 1)));
        auto pointSettings = point.GetLightingSettings();
        pointSettings.m_Color = {1, 0, 0, 1};
        pointSettings.m_Intensity = 6;
        pointSettings.m_Range = 1.45f;
        Check(point.SetLightingSettings(pointSettings), "could not configure offscreen proof point light");

        auto& spot = world.ResolveActor(world.SpawnActor("Offscreen green spot"))->AddComponent<Scene::SpotLightComponent>();
        spot.SetRelativeTransform(Transform({worldX + 1.20, 0, .20},
            Quaternion::FindBetween(Vector3::ForwardVector(), Vector3(-.60, 0, .50).Normalized()), Vector3(1, 1, 1)));
        auto spotSettings = pointSettings;
        spotSettings.m_Color = {0, 1, 0, 1};
        spotSettings.m_InnerConeAngle = 6;
        spotSettings.m_OuterConeAngle = 14;
        Check(spot.SetLightingSettings(spotSettings), "could not configure offscreen proof spot light");

        SceneLightingOptions options;
        for (int index = -3; index <= 3; ++index)
            options.m_LocalLights.push_back({.m_Position = {worldX + index * .008, 0, .025}, .m_Range = .15f});
        renderer.Build(world);
        constexpr double cameraJitter = .002;
        const auto draw = [&](double offset, const char* name) {
            return renderer.Render(world, options, LightingDebugView::Lit, name, worldX + offset);
        };
        const auto left = draw(-cameraJitter, "local-lights-jitter-left");
        const auto right = draw(cameraJitter, "local-lights-jitter-right");
        const auto red = left.Average(-.60 + cameraJitter, 0)[0];
        const auto green = left.Average(.60 + cameraJitter, 0)[1];
        const auto movedRed = right.Average(-.60 - cameraJitter, 0)[0];
        const auto movedGreen = right.Average(.60 - cameraJitter, 0)[1];
        const auto outsideConeGreen = right.Average(.60, .33)[1];
        const auto outOfRangeRed = right.Average(.60, 0)[0];
        Check(red > 35 && green > 35 && std::abs(static_cast<int>(red) - static_cast<int>(movedRed)) <= 3 &&
            std::abs(static_cast<int>(green) - static_cast<int>(movedGreen)) <= 3,
            "offscreen point or spot light disappeared across the old camera selection boundary");
        Check(outsideConeGreen <= 3 && outOfRangeRed <= 3, "local light escaped its cone or range");
        const auto& first = left.m_Stats.m_LocalLights;
        const auto& moved = right.m_Stats.m_LocalLights;
        Check(first.m_ActiveAuthored == 2 && first.m_ActiveOptions == 7 && first.m_DirectSubmitted == 9 &&
            first.m_DirectBufferUploadBytes > 9 * sizeof(PackedLocalLight) && moved.m_DirectSubmitted == 9 &&
            first.m_DirectMembershipDigest != 0 && first.m_DirectMembershipDigest == moved.m_DirectMembershipDigest &&
            moved.m_DirectBufferUploadBytes == 0, "camera motion changed or re-uploaded the direct light set");

        const auto samePixels = [](const Capture& optimized, const Capture& reference) {
            for (std::size_t row = 0; row < Extent; ++row)
            {
                const auto* start = optimized.m_Bgra.data() + row * optimized.m_RowPitch;
                if (!std::equal(start, start + Extent * 4, reference.m_Bgra.data() + row * reference.m_RowPitch))
                    return false;
            }
            return true;
        };
        options.m_bEnableLocalLightGrid = false;
        const auto rightReference = draw(cameraJitter, "local-lights-jitter-reference");
        Check(samePixels(right, rightReference), "the local light grid changed direct lighting at a range or cell boundary");
        options.m_bEnableLocalLightGrid = true;

        const auto initialOptions = options.m_LocalLights.size();
        while (options.m_LocalLights.size() < 29)
            options.m_LocalLights.push_back({.m_Position = {worldX + 18, 18, .20}, .m_Range = .1f});
        options.m_LocalLights.push_back({.m_Position = {worldX, 0, .20}, .m_Color = {0, 0, 1, 1},
            .m_Intensity = 6, .m_Range = 1});
        const auto fullMask = draw(0, "local-lights-full-grid-mask");
        Check(fullMask.m_Stats.m_LocalLights.m_DirectBufferUploadBytes > 32 * sizeof(PackedLocalLight) &&
            fullMask.Average(0, 0)[2] > 35, "the highest local light grid bit lost an active contributor");
        options.m_LocalLights.push_back({.m_Position = {worldX, .47, .15}, .m_Color = {1, .2f, 0, 1},
            .m_Intensity = 5, .m_Range = .89f});
        const auto crossed = draw(0, "local-lights-grid-second-word");
        constexpr auto gridWordBytes = (32u * 32u + 32u) * sizeof(std::uint32_t);
        Check(crossed.m_Stats.m_LocalLights.m_DirectBufferUploadBytes == 33 * sizeof(PackedLocalLight) + 2 * gridWordBytes &&
            !samePixels(crossed, fullMask), "light 33 was not included in the extended grid");
        while (options.m_LocalLights.size() < 61)
            options.m_LocalLights.push_back({.m_Position = {worldX + 18, 18, .20}, .m_Range = .1f});
        options.m_LocalLights.push_back({.m_Position = {worldX, -.42, .15}, .m_Color = {0, 1, 1, 1},
            .m_Intensity = 4, .m_Range = .84f});
        const auto high = draw(0, "local-lights-grid-high-bit");
        options.m_bEnableLocalLightGrid = false;
        const auto brute = draw(0, "local-lights-grid-reference-64");
        Check(high.m_Stats.m_LocalLights.m_DirectBufferUploadBytes == 64 * sizeof(PackedLocalLight) + 2 * gridWordBytes &&
            samePixels(high, brute) && !samePixels(high, crossed), "extended grid differs from full light evaluation");
        options.m_bEnableLocalLightGrid = true;
        const auto addDistant = [&] {
            options.m_LocalLights.push_back({.m_Position = {worldX + 18, 18, .20}, .m_Range = .1f});
        };
        // Only the third plane covers this small range. Its first bit must
        // still work for cells with no low-word candidates.
        options.m_LocalLights.push_back({.m_Position = {worldX - .7, -.7, .28}, .m_Color = {1, .07f, .21f, 1},
            .m_Intensity = 1, .m_Range = .55f});
        const auto third = draw(0, "local-lights-grid-65");
        options.m_bEnableLocalLightGrid = false;
        const auto thirdReference = draw(0, "local-lights-grid-reference-65");
        Check(third.m_Stats.m_LocalLights.m_DirectBufferUploadBytes == 65 * sizeof(PackedLocalLight) + 3 * gridWordBytes &&
            samePixels(third, thirdReference) && !samePixels(third, high), "grid lost light 65");
        options.m_bEnableLocalLightGrid = true;
        while (options.m_LocalLights.size() < 94) addDistant();
        options.m_LocalLights.push_back({.m_Position = {worldX + .46, -.53, .12}, .m_Color = {0, .38f, .78f, 1},
            .m_Intensity = 2, .m_Range = .63f});
        while (options.m_LocalLights.size() < 125) addDistant();
        const auto firstOfFourth = draw(0, "local-lights-grid-127");
        Check(!samePixels(third, firstOfFourth), "grid lost light 97");
        options.m_LocalLights.push_back({.m_Position = {worldX + .39, .51, .17}, .m_Color = {1, .35f, 0, 1},
            .m_Intensity = 3, .m_Range = .78f});
        const auto last = draw(0, "local-lights-grid-128");
        options.m_bEnableLocalLightGrid = false;
        const auto lastReference = draw(0, "local-lights-grid-reference-128");
        Check(last.m_Stats.m_LocalLights.m_DirectBufferUploadBytes == 128 * sizeof(PackedLocalLight) + 4 * gridWordBytes &&
            !samePixels(firstOfFourth, last) && samePixels(lastReference, last), "grid lost the last high bit");
        options.m_bEnableLocalLightGrid = true;
        // Stack otherwise coincident lights well above and below the receiver.
        // The last real emitter lies within one millimetre of its range edge.
        const auto savedOptions = options.m_LocalLights;
        for (std::size_t n = 0; n + 1 < options.m_LocalLights.size(); ++n)
            options.m_LocalLights[n] = {.m_Position = {worldX, 0, n % 2 ? 16. : -16.}, .m_Range = .25f};
        options.m_LocalLights.back() = {.m_Position = {worldX, .20, .20}, .m_Color = {0, .2f, 1, 1},
            .m_Intensity = 5, .m_Range = .501f};
        // Keep a separate XY island so the broad-phase remains beneficial.
        for (std::size_t n = 1; n < 32; ++n) options.m_LocalLights[n].m_Position = {worldX - 21, 18, 0};
        const auto separated = draw(0, "local-lights-height-slices");
        options.m_bEnableLocalLightGrid = false;
        const auto layeredReference = draw(0, "local-lights-height-reference");
        Check(separated.m_Stats.m_LocalLights.m_DirectBufferUploadBytes == 128 * sizeof(PackedLocalLight) + 4 * gridWordBytes &&
            samePixels(separated, layeredReference), "vertical light masks changed a range-boundary pixel");
        options.m_LocalLights = savedOptions;
        options.m_bEnableLocalLightGrid = true;
        addDistant();
        const auto overflow = draw(0, "local-lights-grid-overflow");
        Check(overflow.m_Stats.m_LocalLights.m_DirectSubmitted == 129 &&
            overflow.m_Stats.m_LocalLights.m_DirectBufferUploadBytes == 129 * sizeof(PackedLocalLight) &&
            samePixels(last, overflow), "grid overflow changed the direct lighting result");
        options.m_LocalLights.resize(initialOptions);

        spotSettings.m_Enabled = false;
        Check(spot.SetLightingSettings(spotSettings), "could not disable authored proof spot light");
        const auto spotDisabled = draw(0, "local-lights-spot-disabled");
        Check(spotDisabled.m_Stats.m_LocalLights.m_DirectSubmitted == 8 &&
            spotDisabled.m_Stats.m_LocalLights.m_DirectMembershipDigest != moved.m_DirectMembershipDigest &&
            spotDisabled.Average(.60, 0)[1] <= 3 && spotDisabled.Average(-.60, 0)[0] > 35,
            "disabling the authored spotlight did not remove only its direct contribution");
        options.m_bEnableDirect = false;
        const auto allDisabled = draw(0, "local-lights-direct-disabled");
        Check(allDisabled.m_Stats.m_LocalLights.m_ActiveAuthored == 1 &&
            allDisabled.m_Stats.m_LocalLights.m_DirectSubmitted == 0 && allDisabled.Average(-.60, 0)[0] <= 3,
            "disabling direct lighting left a local light contribution");

        // Rotate a line around its unchanged aim. Both the small uniform path and
        // the light buffer must move the bright ends from the X to the Y axis.
        options.m_bEnableDirect = true;
        options.m_LocalLights.clear();
        pointSettings.m_Enabled = false;
        spotSettings.m_Enabled = true;
        spotSettings.m_SourceLength = 1.4f;
        spotSettings.m_SourceRadius = .041f;
        spotSettings.m_Intensity = .48f;
        spotSettings.m_InnerConeAngle = 36;
        spotSettings.m_OuterConeAngle = 61;
        Check(point.SetLightingSettings(pointSettings) && spot.SetLightingSettings(spotSettings),
            "could not configure a linear fixture");
        const auto aim = Quaternion::FindBetween(Vector3::ForwardVector(), Vector3::UpVector());
        const auto turn = Quaternion::FindBetween(Vector3::ForwardVector(), Vector3::RightVector());
        spot.SetRelativeTransform(Transform({worldX, 0, .39}, aim, Vector3(1, 1, 1)));
        const auto alongX = draw(0, "strip-facing-x");
        spot.SetRelativeTransform(Transform({worldX, 0, .39}, turn * aim, Vector3(1, 1, 1)));
        const auto alongY = draw(0, "strip-facing-y");
        Check(alongX.Average(.54, 0)[1] > alongY.Average(.54, 0)[1] + 10 &&
            alongY.Average(0, .54)[1] > alongX.Average(0, .54)[1] + 10,
            "strip samples did not follow the authored fixture roll");
        for (int i = 0; i < 9; ++i) addDistant();
        const auto bufferedStrip = draw(0, "strip-facing-y-buffered");
        Check(samePixels(alongY, bufferedStrip), "strip roll differs between inline and buffered lighting");

        GIProbeLocalLight traceLight{};
        constexpr float angle = -1.23761f;
        traceLight.m_Radiance.m_ConeAndType[3] = angle;
        for (std::uint32_t slot = 0; slot < 128; ++slot)
        {
            traceLight.m_ContributionSlot = slot;
            const auto record = traceLight.PackForTrace(Vector3::Zero());
            const auto word = std::bit_cast<std::uint32_t>(record.m_ConeAndType[3]);
            Check((word & 127u) == slot && std::abs(std::bit_cast<float>(word & ~127u) - angle) < .000031f,
                "GI lost the light roll or the contributor slot");
        }
        std::cout << "LocalLightContinuityProof {\"authored\":2,\"submitted\":" << moved.m_DirectSubmitted
                  << ",\"membership\":\"" << moved.m_DirectMembershipDigest << "\",\"red_before\":" << red
                  << ",\"red_after\":" << movedRed << ",\"green_before\":" << green
                  << ",\"green_after\":" << movedGreen << ",\"outside_cone_green\":" << outsideConeGreen
                  << ",\"out_of_range_red\":" << outOfRangeRed << "}\n";
    }

    void CheckPortraitResponse(ProofRenderer& renderer)
    {
        // The pixel shader is shared with rigid geometry. Using an unskinned
        // plane here catches profile code hidden behind vertex-only defines.
        Scene::World world;
        auto& face = Plane(world, "Tissue receiver", {0, 0, .75}, .8, {1, 1, 1, 1});
        Sun(world, {0, 0, -1}, 2);
        renderer.Build(world);
        const SceneLightingOptions options;
        const auto sample = [&](std::uint32_t profile, const char* name) {
            face.SetLoadedMaterialHandle({PortraitProofMaterialBase + profile, 1});
            return renderer.Render(world, options, LightingDebugView::Lit, name);
        };
        const auto off = sample(0, "portrait-default");
        const auto middle = sample(1, "portrait-half").Average(0, 0);
        const auto full = sample(2, "portrait-full").Average(0, 0);
        const auto restored = sample(0, "portrait-restored");
        const auto base = off.Average(0, 0);
        std::cout << "PortraitResponse {\"defaultRed\":" << base[0] << ",\"halfRed\":" << middle[0]
                  << ",\"fullRed\":" << full[0] << ",\"defaultBlue\":" << base[2]
                  << ",\"halfBlue\":" << middle[2] << ",\"fullBlue\":" << full[2] << "}\n";
        Check(off.m_Bgra == restored.m_Bgra && base[2] > middle[2] && middle[2] > full[2] &&
            base[2] > full[2] + 3 &&
            std::abs(2.0 * middle[0] - base[0] - full[0]) <= 2.0 &&
            std::abs(2.0 * middle[2] - base[2] - full[2]) <= 2.0,
            "portrait profile is absent from the shared pixel shader or leaked to a later draw");
    }

    void CheckCornealOrientation(ProofRenderer& renderer)
    {
        // The same convex lens must put a moving emitter on the illuminated
        // side of the pupil. A mistaken bitangent sign mirrors this glint.
        Scene::World world;
        auto& chart = Plane(world, "Cornea", {0, 0, .75}, .8, {1, 1, 1, 1});
        chart.SetLoadedStaticMeshHandle(CornealChartMesh);
        chart.SetLoadedMaterialHandle(CornealChartMaterial);
        auto& sun = Sun(world, {0, .47, -.88}, 2);
        renderer.Build(world);
        const SceneLightingOptions options;
        const auto top = renderer.Render(world, options, LightingDebugView::Lit, "eye-source-above");
        sun.SetRelativeTransform(Transform(Vector3::Zero(), Quaternion::FindBetween(Vector3::ForwardVector(),
            Vector3{0, -.47, -.88}.Normalized()), {1, 1, 1}));
        const auto bottom = renderer.Render(world, options, LightingDebugView::Lit, "eye-source-below");
        const unsigned above[] = {top.PeakRed(0, .11), top.PeakRed(0, -.11)};
        const unsigned below[] = {bottom.PeakRed(0, .11), bottom.PeakRed(0, -.11)};
        std::cout << "CornealOrientation {\"above\":[" << above[0] << "," << above[1]
                  << "],\"below\":[" << below[0] << "," << below[1] << "]}\n";
        Check(above[0] > above[1] + 40 && below[1] > below[0] + 40,
            "corneal highlight must follow the vertical light direction in a top-down UV chart");
    }

    void CheckMaterialClearcoat(ProofRenderer& renderer)
    {
        Scene::World world;
        auto& surface = Plane(world, "Painted receiver", {0, 0, .75}, .8, {1, 1, 1, 1});
        auto& sun = Sun(world, {0, 0, -1}, 2);
        sun.SetLightColor({0, 0, 1, 1});
        renderer.Build(world);
        SceneLightingOptions options;
        const auto capture = [&](std::uint32_t finish, const char* name, const RenderCamera* camera = nullptr) {
            surface.SetLoadedMaterialHandle({ClearcoatProofMaterialBase + finish, 1});
            return renderer.Render(world, options, LightingDebugView::Lit, name, 0, camera);
        };
        const auto off = capture(0, "clearcoat-sun-off");
        const auto offWithRoughness = capture(1, "clearcoat-sun-zero-weight");
        const auto smooth = capture(2, "clearcoat-sun-smooth").Average(0, 0);
        const auto broad = capture(3, "clearcoat-sun-rough").Average(0, 0);

        sun.SetLightEnabled(false);
        options.m_LocalLights.push_back({.m_Position = {0, 0, .15}, .m_Color = {0, 0, 1, 1}, .m_Intensity = 1, .m_Range = 2});
        const auto localBase = capture(0, "clearcoat-point-off").Average(0, 0);
        const auto localCoat = capture(2, "clearcoat-point-on").Average(0, 0);
        options.m_LocalLights.clear();

        auto& sky = world.ResolveActor(world.SpawnActor("Blue reflection hemisphere"))->AddComponent<Scene::SkyLightComponent>();
        auto environment = sky.GetLightingSettings();
        environment.m_SkyColor = {0, 0, 0, 1};
        environment.m_GroundColor = {0, 0, 1, 1};
        environment.m_Intensity = 4;
        Check(sky.SetLightingSettings(environment), "could not configure clearcoat environment");
        const auto envBase = capture(0, "clearcoat-environment-off").Average(0, 0);
        const auto envSmooth = capture(2, "clearcoat-environment-smooth").Average(0, 0);
        const auto envBroad = capture(3, "clearcoat-environment-rough").Average(0, 0);

        environment.m_Intensity = 0;
        Check(sky.SetLightingSettings(environment), "could not isolate the clearcoat substrate");
        sun.SetLightEnabled(true);
        sun.SetLightColor({0, 1, 0, 1});
        sun.SetIntensity(4);
        const auto toLight = Vector3{.9, 0, -.44}.Normalized();
        sun.SetRelativeTransform(Transform(Vector3::Zero(), Quaternion::FindBetween(Vector3::ForwardVector(), toLight), {1, 1, 1}));
        RenderCamera grazing;
        const Vector3 eye{2, 0, .2};
        grazing.m_WorldTransform.SetLocation(eye);
        grazing.m_ViewMatrix = Matrix4x4::LookAtLH(eye, {0, 0, .75}, {0, 1, 0});
        grazing.m_ProjectionMatrix = Matrix4x4::PerspectiveFovLH(55, 1, .15, 20);
        grazing.m_ViewProjectionMatrix = grazing.m_ViewMatrix * grazing.m_ProjectionMatrix;
        const auto substrate = capture(4, "clearcoat-grazing-off", &grazing).Average(0, 0);
        const auto protectedSubstrate = capture(5, "clearcoat-grazing-on", &grazing).Average(0, 0);
        const auto base = off.Average(0, 0);
        std::cout << "MaterialClearcoatProof {\"directOffBlue\":" << base[2] << ",\"directSmoothBlue\":" << smooth[2]
                  << ",\"directRoughBlue\":" << broad[2] << ",\"pointOffBlue\":" << localBase[2]
                  << ",\"pointOnBlue\":" << localCoat[2] << ",\"environmentOffBlue\":" << envBase[2]
                  << ",\"environmentSmoothBlue\":" << envSmooth[2] << ",\"environmentRoughBlue\":" << envBroad[2]
                  << ",\"grazingOffGreen\":" << substrate[1] << ",\"grazingOnGreen\":" << protectedSubstrate[1]
                  << ",\"emissionRed\":" << base[0] << "}\n";
        Check(off.m_Bgra == offWithRoughness.m_Bgra && base[2] < 2 && base[0] > 30 &&
            smooth[2] > broad[2] + 25 && broad[2] > base[2] + 8 && smooth[0] == base[0] && broad[0] == base[0],
            "clearcoat weight zero, directional lobe roughness or emission failed");
        Check(localCoat[2] > localBase[2] + 30 && localCoat[0] == localBase[0] && localBase[2] < 2 &&
            envSmooth[2] > envBroad[2] + 5 && envBroad[2] > envBase[2] + 15 && envSmooth[0] == envBase[0] &&
            envBroad[0] == envBase[0], "clearcoat local or environmental reflection failed");
        Check(substrate[1] > protectedSubstrate[1] + 6 && substrate[0] == protectedSubstrate[0] && substrate[0] > 30,
            "clearcoat Fresnel failed to attenuate the grazing substrate while preserving emission");
    }

    void CheckMaterialSpecular(ProofRenderer& renderer)
    {
        Scene::World world;
        auto& face = Plane(world, "Specular test face", {0, 0, .68}, .8, {0, 0, 0, 1});
        auto& sun = Sun(world, {0, 0, -1}, 2);
        renderer.Build(world);
        const SceneLightingOptions options;
        const auto measure = [&](unsigned handle, const char* name) {
            face.SetLoadedMaterialHandle({handle, 1});
            return renderer.Render(world, options, LightingDebugView::Lit, name).Average(0, 0);
        };
        const auto directDefault = measure(7, "specular-direct-default");
        const auto directReduced = measure(8, "specular-direct-reduced");
        const auto metalDefault = measure(10, "specular-metal-default");
        const auto metalCustom = measure(11, "specular-metal-custom");
        sun.SetLightEnabled(false);
        auto& sky = world.ResolveActor(world.SpawnActor("White reflection environment"))->AddComponent<Scene::SkyLightComponent>();
        auto environment = sky.GetLightingSettings();
        environment.m_SkyColor = {1, 1, 1, 1};
        environment.m_GroundColor = environment.m_SkyColor;
        environment.m_Intensity = 2;
        Check(sky.SetLightingSettings(environment), "could not configure specular proof environment");
        const auto envDefault = measure(7, "specular-env-default");
        const auto envReduced = measure(8, "specular-env-reduced");
        const auto envColored = measure(9, "specular-env-colored");
        std::cout << "MaterialSpecularProof {\"default_direct\":" << directDefault[0]
                  << ",\"reduced_direct\":" << directReduced[0] << ",\"default_env\":" << envDefault[0]
                  << ",\"reduced_env\":" << envReduced[0] << ",\"tinted_r\":" << envColored[0]
                  << ",\"tinted_g\":" << envColored[1] << "}\n";
        Check(directDefault[0] > directReduced[0] + 15 && envDefault[0] > envReduced[0] + 15 &&
            envColored[0] > envColored[1] + 25 && metalDefault == metalCustom,
            "material specular factor/color did not affect only dielectric direct and environment reflection");
    }
}

int main(int argc, char** argv)
{
    try
    {
        if (argc != 2 && argc != 3)
            return 2;
        const std::string_view filter = argc == 3 ? argv[2] : "";
        if (argc == 3 && filter != "--instances" && filter != "--sun-soft-shadow" && filter != "--screen-occlusion" && filter != "--light-bench" && filter != "--motion" && filter != "--material-clearcoat")
            return 2;
        ProofRenderer renderer{std::filesystem::path(argv[1])};
        if (filter == "--instances")
        {
            CheckInstancedSurfaces(renderer);
            return 0;
        }
        if (filter == "--motion")
        {
            CheckMotionVectors(renderer);
            return 0;
        }
        if (filter == "--light-bench")
        {
            CheckLightBench(renderer);
            CheckHdrDiffuseSkyVisibility(renderer);
            return 0;
        }
        if (filter == "--screen-occlusion")
        {
            CheckScreenOcclusion(renderer);
            return 0;
        }
        if (filter == "--sun-soft-shadow")
        {
            CheckSunSoftShadows(renderer);
            return 0;
        }
        if (filter == "--material-clearcoat")
        {
            CheckMaterialClearcoat(renderer);
            return 0;
        }
        CheckInstancedSurfaces(renderer);
        CheckPortraitResponse(renderer);
        CheckCornealOrientation(renderer);
        CheckAnnouncedMotion(renderer);
        CheckPreviewTraceReuse(renderer);
        CheckDiffuseGI(renderer);
        CheckDiffuseGISecondBounce(renderer);
        CheckSkyDrivenDiffuseGI(renderer);
        CheckReceiverClipping();
        CheckTwoSidedLeaf(renderer);
        CheckSecondaryProbeScheduling();
        CheckStaticGIChunkPublication(renderer);
        renderer.CheckRayScheduling();
        CheckPosedRangeVisibility(renderer);
        CheckMovingSkinGeometry(renderer);
        CheckPendingPoseIsolation(renderer);
        CheckGIHistorySchedule();
        CheckGILocalLightHistorySchedule();
        CheckGICrowdedLocalLights();
        CheckGILocalLightViewContinuity(renderer);
        CheckGIPoseHistoryContinuity(renderer);
        CheckBudgetedDiffuseGI(renderer);
        CheckVirtualShadows(renderer);
        CheckVirtualShadowBudget(renderer);
        CheckWideVirtualShadows(renderer);
        CheckVirtualShadowCameraJitter(renderer);
        CheckNearVirtualShadowMotion(renderer);
        CheckSunSoftShadows(renderer);
        CheckScreenOcclusion(renderer);
        CheckThinGlass(renderer);
        CheckDaylightSky(renderer);
        CheckPhotographedEnvironment(renderer);
        CheckHdrDiffuseSkyVisibility(renderer);
        CheckLocalLights(renderer);
        CheckLightBench(renderer);
        CheckMotionVectors(renderer);
        CheckPracticalLighting(renderer);
        CheckShadowCoverage(renderer);
        CheckStationaryDepth(renderer);
        CheckEmitterResponse(renderer);
        CheckMaterialSpecular(renderer);
        CheckMaterialClearcoat(renderer);
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
