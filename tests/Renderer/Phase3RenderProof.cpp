#include "Actor.h"
#include "D3D12RHI.h"
#include "DirectionalLightComponent.h"
#include "MaterialAsset.h"
#include "RenderAssetResolver.h"
#include "SceneRenderer.h"
#include "SkyLightComponent.h"
#include "SpotLightComponent.h"
#include "StaticMeshAsset.h"
#include "StaticMeshComponent.h"
#include "TextureAsset.h"
#include "World.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace
{
    using namespace Ant;
    using namespace Ant::Asset;
    using namespace Ant::Math;
    using namespace Ant::Render;
    using namespace Ant::RHI;

    constexpr unsigned Size = 256;
    constexpr double Pi = 3.141592653589793;
    using Pixel = std::array<unsigned, 3>;
    using Color = std::array<std::uint8_t, 4>;
    constexpr Color Red{255, 9, 6, 255}, Blue{8, 25, 255, 255};

    void Check(bool condition, const char* message)
    {
        if (!condition)
            throw std::runtime_error(message);
    }

    void AppendQuad(std::vector<StaticMeshVertex>& vertices, std::vector<std::uint32_t>& indices,
                    double center, double radius, double uv)
    {
        const Vector3 normal(0, 0, -1);
        const Vector4 tangent(1, 0, 0, 1);
        const auto first = static_cast<std::uint32_t>(vertices.size());
        vertices.insert(vertices.end(),
                        {{{center - radius, -radius, 0}, {0, uv}, normal, tangent},
                         {{center - radius, radius, 0}, {0, 0}, normal, tangent},
                         {{center + radius, radius, 0}, {uv, 0}, normal, tangent},
                         {{center + radius, -radius, 0}, {uv, uv}, normal, tangent}});
        for (auto index : {0u, 1u, 2u, 0u, 2u, 3u, 2u, 1u, 0u, 3u, 2u, 0u})
            indices.push_back(first + index);
    }

    SharedPtr<StaticMeshAsset> Quad(double uv)
    {
        std::vector<StaticMeshVertex> vertices;
        std::vector<std::uint32_t> indices;
        AppendQuad(vertices, indices, 0, 1, uv);
        return MakeShared<StaticMeshAsset>(std::move(vertices), std::move(indices));
    }

    SharedPtr<StaticMeshAsset> SectionCards()
    {
        std::vector<StaticMeshVertex> vertices;
        std::vector<std::uint32_t> indices;
        AppendQuad(vertices, indices, -.45, .33, 1);
        AppendQuad(vertices, indices, .45, .33, 1);
        return MakeShared<StaticMeshAsset>(
            std::move(vertices), std::move(indices),
            std::vector<StaticMeshSection>{
                {0, 12, AssetReference("asset://Game/Materials/Red.antmat")},
                {12, 12, AssetReference("asset://Game/Materials/Green.antmat")}});
    }

    SharedPtr<StaticMeshAsset> Sphere()
    {
        constexpr unsigned Rings = 24, Segments = 40;
        std::vector<StaticMeshVertex> vertices;
        std::vector<std::uint32_t> indices;
        for (unsigned row = 0; row <= Rings; ++row)
        {
            for (unsigned column = 0; column <= Segments; ++column)
            {
                const double v = static_cast<double>(row) / Rings;
                const double u = static_cast<double>(column) / Segments;
                const Vector3 normal(std::sin(v * Pi) * std::cos(u * 2 * Pi),
                                     std::sin(v * Pi) * std::sin(u * 2 * Pi), std::cos(v * Pi));
                vertices.push_back({normal, {u, v}, normal});
                if (row == Rings || column == Segments)
                    continue;
                const auto a = row * (Segments + 1) + column, b = a + Segments + 1;
                indices.insert(indices.end(),
                               {a, b, b + 1, a, b + 1, a + 1, b + 1, b, a, a + 1, b + 1, a});
            }
        }
        return MakeShared<StaticMeshAsset>(std::move(vertices), std::move(indices));
    }

    SharedPtr<StaticMeshAsset> Skin()
    {
        std::vector<StaticMeshVertex> vertices;
        std::vector<std::uint32_t> indices;
        AppendQuad(vertices, indices, 0, .2, 1);
        MeshSkeleton skeleton;
        skeleton.m_Joints.push_back({"Root", -1, Transform::Identity(), Matrix4x4::Identity()});
        constexpr std::pair<const char*, double> clips[] = {
            {"Left", -.52}, {"Right", .52}, {"Outside", 2.0}};
        for (const auto& [name, position] : clips)
            skeleton.m_Clips.push_back({name,
                                        1,
                                        {{0,
                                          MeshAnimationPath::Translation,
                                          MeshAnimationInterpolation::Linear,
                                          {{0, {position, 0, 0, 0}}, {1, {position, 0, 0, 0}}}}}});
        return MakeShared<StaticMeshAsset>(
            std::move(vertices), std::move(indices), std::vector<StaticMeshSection>{},
            std::vector<MeshSkinVertex>(4, MeshSkinVertex{{0, 0, 0, 0}, {1, 0, 0, 0}}),
            std::move(skeleton));
    }

    TextureMip SolidMip(std::uint32_t width, std::uint32_t height, Color color)
    {
        TextureMip image{width, height, width * 4, std::vector<std::uint8_t>(width * height * 4)};
        for (std::size_t offset = 0; offset < image.m_Pixels.size(); offset += 4)
            std::copy(color.begin(), color.end(), image.m_Pixels.begin() + offset);
        return image;
    }

    SharedPtr<TextureAsset> ColorMips(bool latLong)
    {
        std::vector<TextureMip> images;
        for (unsigned size = 128; size; size /= 2)
            images.push_back(
                SolidMip(size, latLong ? std::max(1u, size / 2) : size, size >= 32 ? Red : Blue));
        return MakeShared<TextureAsset>(
            latLong ? TexturePixelFormat::R8G8B8A8Unorm : TexturePixelFormat::R8G8B8A8Srgb,
            std::move(images), latLong ? "Environment mip proof" : "Surface mip proof");
    }

    class ProofAssets final : public IRenderAssetResolver
    {
      public:
        enum Mesh : unsigned
        {
            Card,
            RepeatedCard,
            MetalSphere,
            MaterialCards,
            SkinnedCard
        };
        enum Mat : unsigned
        {
            Grey,
            EmissiveRed,
            EmissiveGreen,
            Mirror,
            Rough,
            Tiled,
            FlatNormal,
            TiltedNormal
        };

        ProofAssets()
        {
            m_Meshes = {Quad(1), Quad(256), Sphere(), SectionCards(), Skin()};
            m_Textures[0] = ColorMips(false);
            m_Textures[1] = MakeShared<TextureAsset>(
                TexturePixelFormat::R8G8B8A8Unorm,
                std::vector<TextureMip>{SolidMip(1, 1, {128, 128, 255, 255})});
            m_Textures[2] = MakeShared<TextureAsset>(
                TexturePixelFormat::R8G8B8A8Unorm,
                std::vector<TextureMip>{SolidMip(1, 1, {245, 128, 171, 255})});
            m_Materials[Grey] = Material({.18f, .18f, .18f, 1});
            m_Materials[EmissiveRed] = Material({0, 0, 0, 1}, {.m_Emissive = {2, 0, 0, 1}});
            m_Materials[EmissiveGreen] = Material({0, 0, 0, 1}, {.m_Emissive = {0, 2, 0, 1}});
            m_Materials[Mirror] =
                Material({.85f, .85f, .85f, 1}, {.m_Metallic = 1, .m_Roughness = .08f});
            m_Materials[Rough] =
                Material({.85f, .85f, .85f, 1}, {.m_Metallic = 1, .m_Roughness = .93f});
            m_Materials[Tiled] = MakeShared<MaterialAsset>(LinearColor(1, 1, 1, 1),
                                                           AssetReference{}, AssetHandle{0, 1});
            m_Materials[FlatNormal] = Material({.45f, .45f, .45f, 1}, {.m_Roughness = .18f});
            m_Materials[TiltedNormal] = Material({.45f, .45f, .45f, 1}, {.m_Roughness = .82f});
            m_Materials[FlatNormal]->SetLoadedTextureHandle(MaterialTextureSlot::Normal, {1, 1});
            m_Materials[TiltedNormal]->SetLoadedTextureHandle(MaterialTextureSlot::Normal, {2, 1});
        }

        SharedPtr<StaticMeshAsset> ResolveStaticMesh(AssetHandle handle) const noexcept override
        {
            return Resolve(m_Meshes, handle);
        }
        SharedPtr<MaterialAsset> ResolveMaterial(AssetHandle handle) const noexcept override
        {
            return Resolve(m_Materials, handle);
        }
        SharedPtr<TextureAsset> ResolveTexture(AssetHandle handle) const noexcept override
        {
            return Resolve(m_Textures, handle);
        }
        AssetHandle ResolveMeshSectionMaterial(AssetHandle handle,
                                               std::size_t section) const noexcept override
        {
            return handle == AssetHandle(MaterialCards, 1) && section < 2
                       ? AssetHandle(section == 0 ? EmissiveRed : EmissiveGreen, 1)
                       : AssetHandle{};
        }
        std::uint64_t GetMutationRevision() const noexcept override
        {
            return 1;
        }

      private:
        static SharedPtr<MaterialAsset> Material(LinearColor color,
                                                 MaterialSurfaceParameters parameters = {})
        {
            return MakeShared<MaterialAsset>(color, AssetReference{}, AssetHandle{}, "",
                                             parameters);
        }
        template <class T, std::size_t N>
        static SharedPtr<T> Resolve(const std::array<SharedPtr<T>, N>& assets,
                                    AssetHandle handle) noexcept
        {
            for (std::uint32_t i = 0; i < N; ++i)
                if (handle == AssetHandle(i, 1))
                    return assets[i];
            return {};
        }
        std::array<SharedPtr<StaticMeshAsset>, 5> m_Meshes;
        std::array<SharedPtr<MaterialAsset>, 8> m_Materials;
        std::array<SharedPtr<TextureAsset>, 3> m_Textures;
    };

    Pixel ReadAt(const D3D12::D3D12TextureReadback& image, double x, double y)
    {
        const auto column = static_cast<unsigned>((x + 1) * .5 * Size);
        const auto row = static_cast<unsigned>((1 - y) * .5 * Size);
        const auto* p = image.m_Pixels.data() + row * image.m_RowPitchInBytes + column * 4;
        return {p[2], p[1], p[0]};
    }

    int Run(const std::filesystem::path& directory)
    {
        std::filesystem::create_directories(directory);
        ProofAssets assets;
        Scene::World world;
        std::vector<Scene::StaticMeshComponent*> meshes;
        auto place = [&](ProofAssets::Mesh asset, int material, Vector3 location,
                         double scale) -> Scene::StaticMeshComponent& {
            auto& mesh = world.ResolveActor(world.SpawnActor("Fixture"))
                             ->AddComponent<Scene::StaticMeshComponent>();
            mesh.SetLoadedStaticMeshHandle({asset, 1});
            if (material >= 0)
                mesh.SetLoadedMaterialHandle({static_cast<std::uint32_t>(material), 1});
            mesh.SetRelativeTransform({location, Quaternion::Identity(), {scale, scale, scale}});
            meshes.push_back(&mesh);
            return mesh;
        };
        auto clearMeshes = [&] {
            for (auto* mesh : meshes)
                mesh->SetActive(false);
            meshes.clear();
        };
        auto& sun = world.ResolveActor(world.SpawnActor("Sun"))
                        ->AddComponent<Scene::DirectionalLightComponent>();
        sun.SetRelativeTransform(
            {Vector3::Zero(),
             Quaternion::FindBetween(Vector3::ForwardVector(), Vector3(0, 0, -1)),
             {1, 1, 1}});
        sun.SetIntensity(2);
        auto device = D3D12::CreateD3D12Device({.m_Backend = RHIBackendType::D3D12,
                                                .m_bEnableDebugLayer = true,
                                                .m_bRequireValidation = true});
        auto target = device->CreateTexture(
            {.m_Width = Size,
             .m_Height = Size,
             .m_Format = Format::B8G8R8A8Unorm,
             .m_Usage = TextureUsage::RenderTarget | TextureUsage::ShaderResource,
             .m_DebugName = "Phase3Proof"});
        auto commands = device->CreateCommandList();
        SceneRenderer renderer;
        renderer.SetAssetManager(&assets);
        Check(device->IsValidationAvailable() && renderer.Build(*device, world),
              "initial validated D3D12 setup failed");
        SceneLightingOptions options;
        const RenderCamera camera;
        auto capture = [&](std::string_view name, LightingDebugView view = LightingDebugView::Lit) {
            renderer.SetLightingOptions(options);
            renderer.SetLightingDebugView(view);
            Check(renderer.SyncWorld(*device, world), "fixture renderer synchronization failed");
            RenderGraphBuilder graph("Phase3Proof");
            const auto color =
                graph.ImportTexture({"Output", target.Get(), target->GetCurrentAccess(),
                                     ResourceAccess::ShaderResource});
            SceneBasePassGraphDesc base;
            base.m_ColorTarget = color;
            base.m_DepthAttachment.m_bEnabled = true;
            base.m_Viewport = ViewportDesc(Size, Size);
            base.m_ViewOverride = &camera;
            renderer.AddBasePass(graph, base);
            commands->Begin();
            graph.Execute(*device, *commands);
            commands->End();
            device->GetGraphicsQueue().Execute(*commands);
            device->GetGraphicsQueue().WaitForIdle();
            const auto validation = device->CheckValidationErrors();
            if (!validation)
                throw std::runtime_error(validation.GetError());
            Check(renderer.GetLastRenderStats().m_PostProcessDrawCount == 1,
                  "tonemap pass did not draw");
            const auto image = D3D12::ReadbackTexturePixels(*target);
            Check(image.m_RowPitchInBytes >= Size * 4 &&
                      image.m_Pixels.size() >= Size * image.m_RowPitchInBytes,
                  "color readback was incomplete");
            const auto stem = std::string(name);
            std::ofstream ppm(directory / (stem + ".ppm"), std::ios::binary);
            ppm << "P6\n" << Size << ' ' << Size << "\n255\n";
            for (unsigned y = 0; y < Size; ++y)
                for (unsigned x = 0; x < Size; ++x)
                {
                    const auto* p = image.m_Pixels.data() + y * image.m_RowPitchInBytes + x * 4;
                    const char rgb[]{static_cast<char>(p[2]), static_cast<char>(p[1]),
                                     static_cast<char>(p[0])};
                    ppm.write(rgb, sizeof(rgb));
                }
            Check(static_cast<bool>(ppm), "could not publish fixture image");
            std::ofstream(directory / (stem + ".graph.json")) << graph.DumpJson();
            return image;
        };

        place(ProofAssets::Card, ProofAssets::Grey, {0, 0, .55}, .68);
        options.m_bEnableEnvironment = false;
        const auto grey = ReadAt(capture("grey-card"), 0, 0);
        options.m_ExposureEV = 1;
        const auto exposed = ReadAt(capture("grey-card-plus-one-ev"), 0, 0);
        options.m_bEnableDirect = false;
        const auto unlit = ReadAt(capture("grey-card-direct-off"), 0, 0);
        Check(grey[0] > 80 && grey[0] < 180 && grey[0] == grey[1] && grey[1] == grey[2] &&
                  exposed[0] > grey[0] + 18 && unlit[0] < 3,
              "grey card, direct toggle or exposure response is incorrect");

        clearMeshes();
        options.m_ExposureEV = 0;
        options.m_bEnableEnvironment = true;
        options.m_Environment = ColorMips(true);
        place(ProofAssets::MetalSphere, ProofAssets::Mirror, {-.46, 0, .56}, .34);
        place(ProofAssets::MetalSphere, ProofAssets::Rough, {.46, 0, .56}, .34);
        const auto spheres = capture("metal-spheres");
        const auto mirror = ReadAt(spheres, -.46, 0), rough = ReadAt(spheres, .46, 0);
        options.m_bEnableEnvironment = false;
        const auto emptyReflection = ReadAt(capture("metal-spheres-environment-off"), -.46, 0);
        Check(mirror[0] > mirror[2] + 50 && rough[2] > rough[0] + 50 && emptyReflection[0] < 3,
              "metallic sphere roughness or independent environment toggle is incorrect");
        options.m_Environment.Reset();
        Check(ReadAt(capture("metal-spheres-environment-released"), -.46, 0) == emptyReflection,
              "releasing the environment texture changed the environment-off pixel");

        clearMeshes();
        place(ProofAssets::Card, ProofAssets::FlatNormal, {-.46, 0, .45}, .39);
        place(ProofAssets::Card, ProofAssets::TiltedNormal, {.46, 0, .45}, .39);
        const auto normals = capture("normal-roughness-steps", LightingDebugView::Normals);
        const auto flat = ReadAt(normals, -.46, 0), tilted = ReadAt(normals, .46, 0);
        Check(tilted[0] > flat[0] + 70 && tilted[2] > flat[2] + 15,
              "authored tangent-space normal did not affect the normal preview");
        options.m_bEnableDirect = true;
        const auto surfaceSteps = capture("normal-roughness-steps-lit");
        Check(ReadAt(surfaceSteps, -.46, 0)[0] > ReadAt(surfaceSteps, .46, 0)[0] + 20,
              "normal and roughness changes did not reach the lit shader");

        clearMeshes();
        place(ProofAssets::Card, ProofAssets::Tiled, {-.46, 0, .38}, .40);
        place(ProofAssets::RepeatedCard, ProofAssets::Tiled, {.46, 0, .72}, .40);
        const auto tiled = capture("near-and-distant-repeated-texture");
        const auto near = ReadAt(tiled, -.46, 0), far = ReadAt(tiled, .46, 0);
        Check(near[0] > near[2] + 50 && far[2] > far[0] + 50,
              "distant surface did not sample its uploaded mip");

        clearMeshes();
        sun.SetIntensity(0);
        place(ProofAssets::Card, ProofAssets::Grey, {0, 0, .56}, .9);
        auto& point = world.ResolveActor(world.SpawnActor("Point"))
                          ->AddComponent<Scene::PointLightComponent>();
        point.SetRelativeTransform({{-.48, 0, .37}, Quaternion::Identity(), {1, 1, 1}});
        Check(
            point.SetLightingSettings({.m_Color = {1, 0, 0, 1}, .m_Intensity = 3, .m_Range = .33f}),
            "point rejected");
        auto& spot =
            world.ResolveActor(world.SpawnActor("Spot"))->AddComponent<Scene::SpotLightComponent>();
        spot.SetRelativeTransform(
            {{.48, 0, .31},
             Quaternion::FindBetween(Vector3::ForwardVector(), Vector3(0, 0, 1)),
             {1, 1, 1}});
        Check(spot.SetLightingSettings({.m_Color = {0, 0, 1, 1},
                                        .m_Intensity = 5,
                                        .m_Range = .8f,
                                        .m_InnerConeAngle = 14,
                                        .m_OuterConeAngle = 25}),
              "spot rejected");
        const auto transition = capture("interior-exterior-transition");
        const auto pointPixel = ReadAt(transition, -.48, 0), spotPixel = ReadAt(transition, .48, 0);
        Check(pointPixel[0] > 100 && spotPixel[2] > 100 && ReadAt(transition, 0, 0)[0] < 3 &&
                  ReadAt(transition, .75, 0)[2] < 3,
              "point range or spot cone is not bounded on the receiver");

        clearMeshes();
        options.m_bEnableDirect = false;
        auto& materialCards = place(ProofAssets::MaterialCards, -1, {0, 0, .5}, 1);
        const auto sections = capture("mesh-material-sections");
        const auto left = ReadAt(sections, -.45, 0), right = ReadAt(sections, .45, 0);
        Check(renderer.GetLastRenderStats().m_DrawCount == 2 && left[0] > 180 && left[1] < 3 &&
                  right[1] > 180 && right[0] < 3,
              "mesh sections did not draw their own materials");
        materialCards.SetLoadedMaterialHandle({ProofAssets::EmissiveGreen, 1});
        const auto overridden = capture("mesh-material-override");
        const auto leftOverride = ReadAt(overridden, -.45, 0);
        Check(leftOverride[1] > 180 && leftOverride[0] < 3 &&
                  renderer.GetLastSyncStats().m_MeshUploads == 0,
              "material override reused a stale section or replaced geometry");
        materialCards.SetLoadedMaterialHandle({});
        const auto restored = capture("mesh-material-override-cleared");
        Check(ReadAt(restored, -.45, 0) == left && ReadAt(restored, .45, 0) == right,
              "clearing a material override did not restore the section materials");

        clearMeshes();
        auto& skinned = place(ProofAssets::SkinnedCard, ProofAssets::EmissiveGreen, {0, 0, .5}, 1);
        const auto mesh = assets.ResolveStaticMesh({ProofAssets::SkinnedCard, 1});
        auto pose = [&](std::size_t a, std::size_t b, double blend) {
            auto evaluated = mesh->EvaluateSkinPose(a, .5, b, .5, blend);
            Check(evaluated.has_value(), "CPU pose evaluation failed");
            const auto center = (mesh->EvaluateSkinnedPosition(0, *evaluated) +
                                 mesh->EvaluateSkinnedPosition(2, *evaluated)) *
                                .5;
            skinned.SetSkinPose(std::move(*evaluated));
            return center;
        };
        const auto leftCpu = pose(0, 1, 0);
        const auto leftGpu = capture("skin-left");
        const auto blendCpu = pose(0, 1, .85);
        const auto blendGpu = capture("skin-blend");
        pose(2, 2, 1);
        capture("skin-culled");
        const auto culled = renderer.GetLastRenderStats().m_VisiblePrimitiveCount;
        const auto rightCpu = pose(0, 1, 1);
        const auto rightGpu = capture("skin-reentry");
        Check(culled == 0 && renderer.GetLastRenderStats().m_VisiblePrimitiveCount == 1 &&
                  ReadAt(leftGpu, leftCpu.X(), leftCpu.Y())[1] > 180 &&
                  ReadAt(blendGpu, blendCpu.X(), blendCpu.Y())[1] > 180 &&
                  ReadAt(blendGpu, leftCpu.X(), leftCpu.Y())[1] < 3 &&
                  ReadAt(rightGpu, rightCpu.X(), rightCpu.Y())[1] > 180,
              "GPU skin raster position or animated bounds disagree with CPU pose");

        std::ofstream receipt(directory / "measurements.json");
        receipt << "{\"grey\":" << grey[0] << ",\"oneEv\":" << exposed[0]
                << ",\"directOff\":" << unlit[0] << ",\"mirrorRed\":" << mirror[0]
                << ",\"roughBlue\":" << rough[2] << ",\"normalFlat\":" << flat[0]
                << ",\"normalTilted\":" << tilted[0] << ",\"nearMipRed\":" << near[0]
                << ",\"farMipBlue\":" << far[2] << ",\"pointRed\":" << pointPixel[0]
                << ",\"spotBlue\":" << spotPixel[2] << ",\"skinBlendedCenterX\":" << blendCpu.X()
                << "}\n";
        Check(static_cast<bool>(receipt), "could not publish pixel measurements");
        return 0;
    }
} // namespace

int wmain(int argc, wchar_t** argv)
{
    try
    {
        return argc == 2 ? Run(argv[1]) : 2;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
