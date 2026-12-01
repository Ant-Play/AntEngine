#include "Actor.h"
#include "D3D12RHI.h"
#include "DirectionalLightComponent.h"
#include "MaterialAsset.h"
#include "RenderAssetResolver.h"
#include "SceneRenderer.h"
#include "SkyLightComponent.h"
#include "StaticMeshAsset.h"
#include "StaticMeshComponent.h"
#include "TextureAsset.h"
#include "World.h"

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace
{
    using namespace Ant;
    using namespace Ant::Asset;
    using namespace Ant::Math;
    using namespace Ant::Render;
    using namespace Ant::RHI;
    constexpr unsigned Size = 128;
    class ProofAssets final : public IRenderAssetResolver
    {
      public:
        ProofAssets()
        {
            const Vector3 normal(0, 0, -1);
            m_Plane = MakeShared<StaticMeshAsset>(
                std::vector<StaticMeshVertex>{{{-1, -1, 0}, {0, 1}, normal},
                                              {{-1, 1, 0}, {0, 0}, normal},
                                              {{1, 1, 0}, {1, 0}, normal},
                                              {{1, -1, 0}, {1, 1}, normal}},
                std::vector<std::uint32_t>{0, 1, 2, 0, 2, 3, 2, 1, 0, 3, 2, 0});
        }
        SharedPtr<StaticMeshAsset> ResolveStaticMesh(AssetHandle h) const noexcept override
        {
            return h == AssetHandle(0, 1) ? m_Plane : nullptr;
        }
        SharedPtr<MaterialAsset> ResolveMaterial(AssetHandle) const noexcept override
        {
            return {};
        }
        SharedPtr<TextureAsset> ResolveTexture(AssetHandle) const noexcept override
        {
            return {};
        }
        std::uint64_t GetMutationRevision() const noexcept override
        {
            return 1;
        }

      private:
        SharedPtr<StaticMeshAsset> m_Plane;
    };
    void Check(bool condition, const char* message)
    {
        if (!condition)
            throw std::runtime_error(message);
    }
    int Run(const std::filesystem::path& receipts)
    {
        std::filesystem::create_directories(receipts);
        ProofAssets assets;
        Scene::World world;
        auto plane = [&](const char* label, Vector3 position, double scale) -> Scene::StaticMeshComponent& {
            auto& mesh = world.ResolveActor(world.SpawnActor(label))
                             ->AddComponent<Scene::StaticMeshComponent>();
            mesh.SetLoadedStaticMeshHandle({0, 1});
            mesh.SetMaterialBaseColor({0.8f, 0.8f, 0.8f, 1});
            mesh.SetRelativeTransform(
                Transform(position, Quaternion::Identity(), Vector3(scale, scale, 1)));
            return mesh;
        };
        plane("Receiver", {0, 0, 0.75}, 0.90);
        plane("Occluder", {-0.32, 0, 0.35}, 0.105);
        auto& sun = world.ResolveActor(world.SpawnActor("Sun"))
                        ->AddComponent<Scene::DirectionalLightComponent>();
        sun.SetRelativeTransform(Transform(
            Vector3::Zero(),
            Quaternion::FindBetween(Vector3::ForwardVector(), Vector3(-1, 0, -1).Normalized()),
            Vector3(1, 1, 1)));
        sun.SetIntensity(2);
        auto& sky = world.ResolveActor(world.SpawnActor("Environment"))
                        ->AddComponent<Scene::SkyLightComponent>();
        auto ambient = sky.GetLightingSettings();
        ambient.m_Intensity = 0;
        sky.SetLightingSettings(ambient);
        auto device = D3D12::CreateD3D12Device({.m_Backend = RHIBackendType::D3D12,
                                                .m_bEnableDebugLayer = true,
                                                .m_bRequireValidation = true});
        Check(device && device->IsValidationAvailable(), "D3D12 validation is required");
        auto target = device->CreateTexture(
            {.m_Width = Size,
             .m_Height = Size,
             .m_Format = Format::B8G8R8A8Unorm,
             .m_Usage = TextureUsage::RenderTarget | TextureUsage::ShaderResource,
             .m_DebugName = "GalleryProof"});
        Check(static_cast<bool>(target), "offscreen texture creation failed");
        SceneRenderer renderer;
        renderer.SetAssetManager(&assets);
        Check(renderer.Build(*device, world), "renderer build failed");
        RenderCamera proofView;
        auto capture = [&](LightingDebugView mode, const std::string& name) {
            renderer.SetLightingDebugView(mode);
            Check(renderer.SyncWorld(*device, world), "scene sync failed");
            RenderGraphBuilder graph("LightingProof");
            auto imported = graph.ImportTexture(
                {name, target.Get(), target->GetCurrentAccess(), ResourceAccess::ShaderResource});
            SceneBasePassGraphDesc base;
            base.m_ColorTarget = imported;
            base.m_DepthAttachment.m_bEnabled = true;
            base.m_Viewport = ViewportDesc(Size, Size);
            base.m_ViewOverride = &proofView;
            renderer.AddBasePass(graph, base);
            auto commands = device->CreateCommandList();
            std::ofstream(receipts / (name + "-graph.json")) << graph.DumpJson();
            commands->Begin();
            graph.Execute(*device, *commands);
            commands->End();
            device->GetGraphicsQueue().Execute(*commands);
            device->GetGraphicsQueue().WaitForIdle();
            auto image = D3D12::ReadbackTexturePixels(*target);
            Check(image.m_RowPitchInBytes >= Size * 4 &&
                      image.m_Pixels.size() >= Size * image.m_RowPitchInBytes,
                  "readback is incomplete");
            const auto validation = device->CheckValidationErrors();
            if (!validation)
                throw std::runtime_error(validation.GetError());
            std::ofstream ppm(receipts / (name + ".ppm"), std::ios::binary);
            ppm << "P6\n" << Size << " " << Size << "\n255\n";
            for (unsigned y = 0; y < Size; ++y)
                for (unsigned x = 0; x < Size; ++x)
                {
                    const auto* pixel = &image.m_Pixels[y * image.m_RowPitchInBytes + 4 * x];
                    const char rgb[]{static_cast<char>(pixel[2]), static_cast<char>(pixel[1]),
                                     static_cast<char>(pixel[0])};
                    ppm.write(rgb, 3);
                }
            if (!ppm)
                throw std::runtime_error("cannot write lighting capture");
            return image;
        };
        auto red = [](const auto& image, double x, double y) {
            const unsigned column = static_cast<unsigned>((x + 1) * .5 * Size),
                           row = static_cast<unsigned>((1 - y) * .5 * Size);
            return static_cast<unsigned>(
                image.m_Pixels[row * image.m_RowPitchInBytes + column * 4 + 2]);
        };
        auto without = capture(LightingDebugView::Lit, "direct");
        auto settings = sun.GetLightingSettings();
        settings.m_CastShadows = true;
        Check(sun.SetLightingSettings(settings), "failed to enable shadows");
        auto with = capture(LightingDebugView::Lit, "shadow");
        const auto shadowCount = renderer.GetLastRenderStats().m_ShadowDrawCount;
        auto factor = capture(LightingDebugView::ShadowFactor, "factor");
        auto depth = capture(LightingDebugView::ShadowMap, "depth");
        std::array<bool, 256> levels{};
        for (unsigned y = 0; y < Size; ++y)
            for (unsigned x = 0; x < Size; ++x)
                levels[depth.m_Pixels[y * depth.m_RowPitchInBytes + x * 4]] = true;
        const auto depthLevels = std::count(levels.begin() + 1, levels.end() - 1, true);
        Check(renderer.GetLastRenderStats().m_DrawCount == 1 && depthLevels >= 8,
              "shadow-map preview did not display the populated depth range across the viewport");
        ambient.m_Intensity = 0.55f;
        ambient.m_GroundColor = {.55f, .32f, .15f, 1};
        sky.SetLightingSettings(ambient);
        auto hemispheric = capture(LightingDebugView::Lit, "ambient");
        // For a (-1,0,-1) vector to the light the occluder's shadow on z=.75
        // is at x=-.32+(.75-.35)=.08. The sample at x=.55 is unobstructed.
        auto lit = red(without, .08, 0), shaded = red(with, .08, 0),
             filled = red(hemispheric, .08, 0);
        auto litFactor = red(factor, .55, .22), darkFactor = red(factor, .08, 0);
        std::cout << "DirectionalLightingProof {\"direct\":" << lit << ",\"shadow\":" << shaded
                  << ",\"ambient\":" << filled << ",\"factor_lit\":" << litFactor
                  << ",\"factor_occluded\":" << darkFactor << ",\"shadow_draws\":" << shadowCount
                  << ",\"preview_depth_levels\":" << depthLevels << "}\n";
        Check(lit > shaded + 15 && filled > shaded + 10 && litFactor > 235 && darkFactor < 22 &&
                  shadowCount == 2,
              "shadow and ambient pixels disagree with the independent receiver/occluder geometry");

        auto& far = plane("Misses the receivers", {17, 0, .35}, .105);
        auto nearMiss = capture(LightingDebugView::ShadowFactor, "off-camera-x17");
        auto transform = far.GetRelativeTransform();
        transform.SetLocation({1700, 0, .35});
        far.SetRelativeTransform(transform);
        auto farMiss = capture(LightingDebugView::ShadowFactor, "off-camera-x1700");
        Check(renderer.GetLastRenderStats().m_VisiblePrimitiveCount == 2 &&
              renderer.GetLastRenderStats().m_ShadowDrawCount == 2, "unrelated far caster was submitted");
        for (unsigned y = 0; y < Size; ++y)
        {
            const auto* nearRow = nearMiss.m_Pixels.data() + y * nearMiss.m_RowPitchInBytes;
            const auto* farRow = farMiss.m_Pixels.data() + y * farMiss.m_RowPitchInBytes;
            Check(std::equal(nearRow, nearRow + Size * 4, farRow), "far caster changed a receiver pixel");
        }
        // It overlaps the test shadow in light-space XY but is behind every receiver.
        plane("Behind the receivers", {1.70, 0, 3.00}, .08);
        const auto downstream = capture(LightingDebugView::ShadowFactor, "off-camera-downstream");
        Check(renderer.GetLastRenderStats().m_VisiblePrimitiveCount == 2 &&
              renderer.GetLastRenderStats().m_ShadowDrawCount == 2 &&
              red(downstream, -.55, 0) > 232, "downstream caster affected the receiver");
        for (unsigned y = 0; y < Size; ++y)
        {
            const auto* reference = farMiss.m_Pixels.data() + y * farMiss.m_RowPitchInBytes;
            const auto* row = downstream.m_Pixels.data() + y * downstream.m_RowPitchInBytes;
            Check(std::equal(reference, reference + Size * 4, row), "downstream caster changed a receiver pixel");
        }
        plane("Casts into the camera", {-1.18, 0, .12}, .08);
        const auto offCameraShadow = capture(LightingDebugView::ShadowFactor, "off-camera-caster");
        Check(renderer.GetLastRenderStats().m_VisiblePrimitiveCount == 2 &&
              renderer.GetLastRenderStats().m_ShadowDrawCount == 3 &&
              red(farMiss, -.55, 0) > 232 && red(offCameraShadow, -.55, 0) < 25,
              "conservative caster selection lost the off-camera shadow");
        return 0;
    }
} // namespace
int main(int argc, char** argv)
{
    try
    {
        if (argc != 2)
            return 2;
        return Run(std::filesystem::path(argv[1]));
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
