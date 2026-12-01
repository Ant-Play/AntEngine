#include "D3D12RHI.h"
#include "GameInstance.h"
#include "RuntimePackage.h"
#include "SceneRenderer.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace
{
    using namespace Ant;
    constexpr std::uint32_t Width = 640, Height = 360;

    int Capture(const std::filesystem::path& stage, const std::filesystem::path& output)
    {
        const auto manifest = Game::ReadRuntimePackage(stage);
        Game::GameInstance game(stage, manifest);
        auto begin = game.BeginPlay();
        if (!begin)
            throw std::runtime_error(begin.GetError());
        auto tick = game.Tick(1.0 / 60.0);
        if (!tick)
            throw std::runtime_error(tick.GetError());
        auto device = D3D12::CreateD3D12Device({.m_Backend = RHI::RHIBackendType::D3D12,
                                                .m_bEnableDebugLayer = true,
                                                .m_bRequireValidation = true});
        auto target = device->CreateTexture(
            {.m_Width = Width,
             .m_Height = Height,
             .m_Format = RHI::Format::B8G8R8A8Unorm,
             .m_Usage = RHI::TextureUsage::RenderTarget | RHI::TextureUsage::ShaderResource,
             .m_DebugName = "GalleryPreview"});
        if (!target || !device->IsValidationAvailable())
            throw std::runtime_error("a validated render target is required");
        Render::SceneRenderer renderer;
        renderer.SetAssetManager(&game.GetAssets());
        renderer.SetViewportSize(Width, Height);
        if (!renderer.Build(*device, game.GetWorld()))
            throw std::runtime_error("staged scene setup failed");
        Render::RenderGraphBuilder graph("CookedGallery");
        Render::SceneBasePassGraphDesc base;
        base.m_ColorTarget =
            graph.ImportTexture({"Preview", target.Get(), target->GetCurrentAccess(),
                                 RHI::ResourceAccess::ShaderResource});
        base.m_ClearColor = {0.025f, 0.035f, 0.05f, 1};
        base.m_DepthAttachment.m_bEnabled = true;
        base.m_Viewport = RHI::ViewportDesc(Width, Height);
        renderer.AddBasePass(graph, base);
        auto commands = device->CreateCommandList();
        commands->Begin();
        graph.Execute(*device, *commands);
        commands->End();
        device->GetGraphicsQueue().Execute(*commands);
        device->GetGraphicsQueue().WaitForIdle();
        const auto pixels = D3D12::ReadbackTexturePixels(*target);
        const auto valid = device->CheckValidationErrors();
        if (!valid)
            throw std::runtime_error(valid.GetError());
        if (pixels.m_RowPitchInBytes < Width * 4 ||
            pixels.m_Pixels.size() < Height * pixels.m_RowPitchInBytes)
            throw std::runtime_error("incomplete gallery capture");
        std::ofstream ppm(output, std::ios::binary);
        ppm << "P6\n" << Width << " " << Height << "\n255\n";
        std::size_t ceramic = 0, copper = 0;
        for (std::uint32_t y = 0; y < Height; ++y)
            for (std::uint32_t x = 0; x < Width; ++x)
            {
                const auto* p = pixels.m_Pixels.data() + y * pixels.m_RowPitchInBytes + x * 4;
                const auto r = p[2], g = p[1], b = p[0];
                const char rgb[]{static_cast<char>(r), static_cast<char>(g), static_cast<char>(b)};
                ppm.write(rgb, 3);
                if (x < Width / 2 && g > r + 15 && b > r + 15)
                    ++ceramic;
                if (x > Width / 2 && r > g + 12 && g > b + 8)
                    ++copper;
            }
        ppm.close();
        if (!ppm)
            throw std::runtime_error("gallery image write failed");
        const auto ended = game.EndPlay();
        if (!ended)
            throw std::runtime_error(ended.GetError());
        std::cout << "GalleryReadback {\"width\":" << Width << ",\"height\":" << Height
                  << ",\"tealLeftPixels\":" << ceramic << ",\"copperRightPixels\":" << copper
                  << ",\"visible\":" << renderer.GetLastRenderStats().m_VisiblePrimitiveCount
                  << ",\"shadowCasters\":" << renderer.GetLastRenderStats().m_ShadowDrawCount
                  << "}\n";
        return ceramic > 100 && copper > 100 &&
                       renderer.GetLastRenderStats().m_VisiblePrimitiveCount == 3 &&
                       renderer.GetLastRenderStats().m_ShadowDrawCount >= 2 &&
                       renderer.GetLastRenderStats().m_ShadowDrawCount <= 4 &&
                       renderer.GetLastRenderStats().m_PostProcessDrawCount == 1
                   ? 0
                   : 1;
    }
} // namespace
int main(int argc, char** argv)
{
    try
    {
        return argc == 3
                   ? Capture(std::filesystem::absolute(argv[1]), std::filesystem::path(argv[2]))
                   : 2;
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
