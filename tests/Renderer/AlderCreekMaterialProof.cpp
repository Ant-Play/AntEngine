#include "Actor.h"
#include "AssetManager.h"
#include "D3D12RHI.h"
#include "DirectionalLightComponent.h"
#include "MaterialAsset.h"
#include "RenderAssetResolver.h"
#include "SceneRenderer.h"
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

namespace
{
    using namespace Ant;
    using namespace Ant::Asset;
    using namespace Ant::Math;
    using namespace Ant::Render;
    using namespace Ant::RHI;
    using D3D12::D3D12TextureReadback;
    constexpr std::uint32_t Size = 384;
    constexpr double ShadowQuadHalfSpan = .17;
    constexpr double ShadowQuadUvSpan = 2 * ShadowQuadHalfSpan;

    void Check(bool value, const char* error)
    {
        if (!value)
            throw std::runtime_error(error);
    }

    class MaterialAssets final : public IRenderAssetResolver
    {
      public:
        MaterialAssets(const AssetManager& source, const MaterialAsset& wire) : m_Source(source)
        {
            m_Plane = Quad({0, 0, -1});
            m_Marker = Quad({0, 1, 0});
            // Printworks' authored wire has one UV repeat per metre. Use a patch
            // of that scale for the shadow test, separate from the mip stress view.
            m_WireShadowSample = Quad({0, 0, -1}, ShadowQuadUvSpan);
            auto surface = wire.GetSurfaceParameters();
            m_Cutout = MakeMaterial(wire, surface);
            surface.m_bDoubleSided = false;
            m_OneSide = MakeMaterial(wire, surface);
            surface.m_bDoubleSided = true;
            surface.m_bAlphaMasked = false;
            m_Opaque = MakeMaterial(wire, surface);
        }

        SharedPtr<StaticMeshAsset> ResolveStaticMesh(AssetHandle handle) const noexcept override
        {
            if (handle == AssetHandle(0, 1)) return m_Plane;
            if (handle == AssetHandle(1, 1)) return m_Marker;
            if (handle == AssetHandle(5, 1)) return m_WireShadowSample;
            return {};
        }
        SharedPtr<MaterialAsset> ResolveMaterial(AssetHandle handle) const noexcept override
        {
            if (handle == AssetHandle(2, 1)) return m_Cutout;
            if (handle == AssetHandle(3, 1)) return m_OneSide;
            if (handle == AssetHandle(4, 1)) return m_Opaque;
            return {};
        }
        SharedPtr<TextureAsset> ResolveTexture(AssetHandle handle) const noexcept override
        {
            return m_Source.ResolveTexture(handle);
        }
        std::uint64_t GetMutationRevision() const noexcept override { return 1; }

      private:
        static SharedPtr<StaticMeshAsset> Quad(Vector3 normal, double uvSpan = 1)
        {
            // V runs down the quad and the imported normal map encodes +Y up.
            const Vector4 tangent{1, 0, 0, -1};
            return MakeShared<StaticMeshAsset>(
                std::vector<StaticMeshVertex>{{{-1, -1, 0}, {0, uvSpan}, normal, tangent},
                    {{-1, 1, 0}, {0, 0}, normal, tangent}, {{1, 1, 0}, {uvSpan, 0}, normal, tangent},
                    {{1, -1, 0}, {uvSpan, uvSpan}, normal, tangent}},
                std::vector<std::uint32_t>{0, 1, 2, 0, 2, 3});
        }

        static SharedPtr<MaterialAsset> MakeMaterial(const MaterialAsset& wire, MaterialSurfaceParameters surface)
        {
            auto material = MakeShared<MaterialAsset>(wire.GetBaseColor(), wire.GetAlbedoTextureReference(),
                AssetHandle{}, wire.GetDebugName(), surface, wire.GetTextureReference(MaterialTextureSlot::Normal),
                wire.GetTextureReference(MaterialTextureSlot::Orm));
            for (const auto slot : MaterialTextureSlots)
                material->SetLoadedTextureHandle(slot, wire.GetLoadedTextureHandle(slot));
            return material;
        }

        const AssetManager& m_Source;
        SharedPtr<StaticMeshAsset> m_Plane, m_Marker, m_WireShadowSample;
        SharedPtr<MaterialAsset> m_Cutout, m_OneSide, m_Opaque;
    };

    Vector3 ViewSpace(std::uint32_t x, std::uint32_t y)
    {
        return {2.0 * (x + .5) / Size - 1, 1 - 2.0 * (y + .5) / Size, 0};
    }

    const std::uint8_t* Pixel(const D3D12TextureReadback& image, std::uint32_t x, std::uint32_t y)
    {
        return image.m_Pixels.data() + static_cast<std::size_t>(y) * image.m_RowPitchInBytes + x * 4;
    }

    bool ExposesReceiver(const std::uint8_t* bgra)
    {
        return bgra[1] >= 245 && bgra[0] > 110 && bgra[0] < 145 && bgra[2] > 110 && bgra[2] < 145;
    }

    double Coverage(const D3D12TextureReadback& image, double halfExtent)
    {
        std::size_t tested = 0, covered = 0;
        for (std::uint32_t y = 0; y < Size; ++y)
            for (std::uint32_t x = 0; x < Size; ++x)
            {
                const auto p = ViewSpace(x, y);
                if (std::abs(p.X()) >= halfExtent || std::abs(p.Y()) >= halfExtent)
                    continue;
                ++tested;
                covered += !ExposesReceiver(Pixel(image, x, y));
            }
        return static_cast<double>(covered) / static_cast<double>(tested);
    }

    double ShadowMean(const D3D12TextureReadback& image)
    {
        std::size_t tested = 0;
        double value = 0;
        for (std::uint32_t y = 0; y < Size; ++y)
            for (std::uint32_t x = 0; x < Size; ++x)
            {
                const auto p = ViewSpace(x, y);
                if (std::abs(p.X() + .55) >= .13 || std::abs(p.Y()) >= .13)
                    continue;
                value += Pixel(image, x, y)[2] / 255.0;
                ++tested;
            }
        return value / static_cast<double>(tested);
    }

    float SampleMip(const TextureMip& mip, double u, double v, std::size_t channel)
    {
        const double px = (u - std::floor(u)) * mip.m_Width - .5;
        const double py = (v - std::floor(v)) * mip.m_Height - .5;
        const auto ix = static_cast<int>(std::floor(px)), iy = static_cast<int>(std::floor(py));
        const auto texel = [&](int x, int y) {
            const auto width = static_cast<int>(mip.m_Width), height = static_cast<int>(mip.m_Height);
            const auto xWrap = static_cast<std::uint32_t>((x + width) % width);
            const auto yWrap = static_cast<std::uint32_t>((y + height) % height);
            return mip.m_Pixels[static_cast<std::size_t>(yWrap) * mip.m_RowPitchInBytes + xWrap * 4 + channel] / 255.f;
        };
        const auto fx = static_cast<float>(px - ix), fy = static_cast<float>(py - iy);
        return std::lerp(std::lerp(texel(ix, iy), texel(ix + 1, iy), fx),
                         std::lerp(texel(ix, iy + 1), texel(ix + 1, iy + 1), fx), fy);
    }

    std::array<double, 2> TangentDirection(const D3D12TextureReadback& capture, const TextureAsset& normal)
    {
        const double lod = std::log2(static_cast<double>(normal.GetWidth()) / (Size * .86));
        const auto level = static_cast<std::size_t>(std::floor(lod));
        const auto& mips = normal.GetMips();
        Check(level + 1 < mips.size(), "wire normal texture lost the relevant native mip range");
        std::size_t tested = 0, agreed = 0;
        for (std::uint32_t y = 0; y < Size; ++y)
            for (std::uint32_t x = 0; x < Size; ++x)
            {
                const auto p = ViewSpace(x, y);
                const auto* pixel = Pixel(capture, x, y);
                if (std::abs(p.X()) > .77 || std::abs(p.Y()) > .77 || ExposesReceiver(pixel))
                    continue;
                const auto u = (p.X() / .86 + 1) * .5, v = (1 - p.Y() / .86) * .5;
                for (std::size_t axis = 0; axis < 2; ++axis)
                {
                    const auto source = std::lerp(SampleMip(mips[level], u, v, axis),
                        SampleMip(mips[level + 1], u, v, axis), static_cast<float>(lod - std::floor(lod)));
                    const auto expected = source - .5f;
                    if (std::abs(expected) < .014f)
                        continue;
                    const auto actual = pixel[2 - axis] / 255.0f - .5f;
                    ++tested;
                    agreed += actual * expected > 0;
                }
            }
        return {static_cast<double>(tested), static_cast<double>(agreed) / static_cast<double>(std::max<std::size_t>(1, tested))};
    }

    void SavePpm(const D3D12TextureReadback& image, const std::filesystem::path& path)
    {
        std::ofstream output(path, std::ios::binary);
        output << "P6\n" << Size << ' ' << Size << "\n255\n";
        for (std::uint32_t y = 0; y < Size; ++y)
            for (std::uint32_t x = 0; x < Size; ++x)
            {
                const auto* bgra = Pixel(image, x, y);
                const char rgb[]{static_cast<char>(bgra[2]), static_cast<char>(bgra[1]), static_cast<char>(bgra[0])};
                output.write(rgb, 3);
            }
        Check(static_cast<bool>(output), "could not write the Printworks GPU readback");
    }
}

void VerifyAlderCreekMaterial(const Ant::Asset::AssetManager& source, const Ant::Asset::MaterialAsset& material,
                             const std::filesystem::path& receipts)
{
    const auto normal = source.ResolveTexture(material.GetLoadedTextureHandle(MaterialTextureSlot::Normal));
    const auto albedo = source.ResolveTexture(material.GetLoadedAlbedoTextureHandle());
    Check(normal && albedo && albedo->GetMips().size() >= 8, "Printworks albedo or normal mips missing");
    MaterialAssets assets(source, material);
    Scene::World world;
    auto& gate = world.ResolveActor(world.SpawnActor("Printworks wire"))->AddComponent<Scene::StaticMeshComponent>();
    gate.SetLoadedStaticMeshHandle({0, 1});
    auto& receiver = world.ResolveActor(world.SpawnActor("Depth receiver"))->AddComponent<Scene::StaticMeshComponent>();
    receiver.SetLoadedStaticMeshHandle({1, 1});
    receiver.SetRelativeTransform(Transform({0, 0, .75}, Quaternion::Identity(), {2, 2, 1}));
    auto& sun = world.ResolveActor(world.SpawnActor("Directional source"))->AddComponent<Scene::DirectionalLightComponent>();
    sun.SetRelativeTransform(Transform({}, Quaternion::FindBetween(Vector3::ForwardVector(), Vector3(-1, 0, -1).Normalized()), {1, 1, 1}));
    sun.SetIntensity(2);
    auto device = D3D12::CreateD3D12Device({.m_Backend = RHIBackendType::D3D12,
        .m_bEnableDebugLayer = true, .m_bRequireValidation = true});
    Check(device && device->IsValidationAvailable(), "D3D12 Printworks proof requires validation");
    auto target = device->CreateTexture({.m_Width = Size, .m_Height = Size, .m_Format = Format::B8G8R8A8Unorm,
        .m_Usage = TextureUsage::RenderTarget | TextureUsage::ShaderResource, .m_DebugName = "Printworks.MaterialReadback"});
    SceneRenderer renderer;
    renderer.SetAssetManager(&assets);
    Check(renderer.Build(*device, world), "Printworks material proof could not build the render scene");
    const auto render = [&](const char* name, LightingDebugView mode, bool virtualShadow = false) {
        SceneLightingOptions options;
        options.m_bEnableVirtualShadowMaps = virtualShadow;
        options.m_VirtualShadowUpdatesPerFrame = 0;
        renderer.SetLightingOptions(options);
        renderer.SetLightingDebugView(mode);
        Check(renderer.SyncWorld(*device, world), "Printworks material proof scene sync failed");
        RenderGraphBuilder graph(name);
        RenderCamera camera;
        SceneBasePassGraphDesc pass;
        pass.m_ColorTarget = graph.ImportTexture({name, target.Get(), target->GetCurrentAccess(), ResourceAccess::ShaderResource});
        pass.m_DepthAttachment.m_bEnabled = true;
        pass.m_Viewport = ViewportDesc(Size, Size);
        pass.m_ViewOverride = &camera;
        renderer.AddBasePass(graph, pass);
        auto commands = device->CreateCommandList();
        commands->Begin();
        graph.Execute(*device, *commands);
        commands->End();
        device->GetGraphicsQueue().Execute(*commands);
        device->GetGraphicsQueue().WaitForIdle();
        const auto validation = device->CheckValidationErrors();
        if (!validation)
            throw std::runtime_error(validation.GetError());
        auto image = D3D12::ReadbackTexturePixels(*target);
        Check(image.m_RowPitchInBytes >= Size * 4 && image.m_Pixels.size() >= Size * image.m_RowPitchInBytes,
            "Printworks material readback incomplete");
        SavePpm(image, receipts / (std::string(name) + ".ppm"));
        return image;
    };

    gate.SetLoadedMaterialHandle({2, 1});
    gate.SetRelativeTransform(Transform({0, 0, .25}, Quaternion::Identity(), {.86, .86, 1}));
    const auto front = render("wire-front", LightingDebugView::Normals);
    const auto frontCoverage = Coverage(front, .77);
    const auto orientation = TangentDirection(front, *normal);
    gate.SetRelativeTransform(Transform({0, 0, .25}, Quaternion::FindBetween({0, 0, -1}, {0, 0, 1}), {.86, .86, 1}));
    const auto back = Coverage(render("wire-back", LightingDebugView::Normals), .77);
    gate.SetLoadedMaterialHandle({3, 1});
    const auto culled = Coverage(render("wire-back-single-sided-control", LightingDebugView::Normals), .77);
    gate.SetLoadedMaterialHandle({2, 1});
    gate.SetRelativeTransform(Transform({0, 0, .25}, Quaternion::Identity(), {.13, .13, 1}));
    const auto minified = Coverage(render("wire-minified", LightingDebugView::Normals), .11);
    gate.SetLoadedMaterialHandle({4, 1});
    const auto opaque = Coverage(render("wire-minified-opaque-control", LightingDebugView::Normals), .11);

    auto settings = sun.GetLightingSettings();
    settings.m_CastShadows = true;
    settings.m_Resolution = 2048;
    Check(sun.SetLightingSettings(settings), "could not configure Printworks source shadow");
    gate.SetLoadedStaticMeshHandle({5, 1});
    gate.SetRelativeTransform(Transform({-1.2, 0, .10}, Quaternion::Identity(), {ShadowQuadHalfSpan, ShadowQuadHalfSpan, 1}));
    const auto opaqueShadow = ShadowMean(render("wire-shadow-opaque-control", LightingDebugView::ShadowFactor));
    gate.SetLoadedMaterialHandle({2, 1});
    const auto legacyShadow = ShadowMean(render("wire-shadow-mask", LightingDebugView::ShadowFactor));
    const auto virtualShadow = ShadowMean(render("wire-shadow-vsm-mask", LightingDebugView::ShadowFactor, true));
    Check(renderer.GetLastRenderStats().m_VirtualShadow.m_RenderedPages > 0, "Printworks wire did not execute shadow atlas pages");

    std::ofstream report(receipts / "printworks-material.json");
    report << "{\"frontCoverage\":" << frontCoverage << ",\"backCoverage\":" << back
           << ",\"singleSidedBackCoverage\":" << culled << ",\"minifiedCoverage\":" << minified
           << ",\"opaqueCoverage\":" << opaque << ",\"tangentSamples\":" << orientation[0]
           << ",\"tangentSignAgreement\":" << orientation[1] << ",\"opaqueShadowMean\":" << opaqueShadow
           << ",\"maskShadowMean\":" << legacyShadow << ",\"virtualMaskShadowMean\":" << virtualShadow
           << ",\"shadowQuadUvRepeatsPerMetre\":" << ShadowQuadUvSpan / (2 * ShadowQuadHalfSpan) << "}\n";
    Check(static_cast<bool>(report), "could not write the Printworks material receipt");
    Check(frontCoverage > .08 && frontCoverage < .45 && std::abs(frontCoverage - back) < .04 &&
        culled < .01 && opaque > .99, "front/back cutout and depth write controls failed");
    Check(minified > .045 && minified < .5 && std::abs(minified - frontCoverage) < .14, "minified cutout coverage failed");
    Check(orientation[0] > 50 && orientation[1] > .78, "wire tangent-space normal signs disagree with imported mip samples");
    Check(opaqueShadow < .18 && legacyShadow > .5 && legacyShadow < .98 && std::abs(virtualShadow - legacyShadow) < .13,
        "Printworks mask depth coverage did not reach legacy/VSM shadow projection");
}
