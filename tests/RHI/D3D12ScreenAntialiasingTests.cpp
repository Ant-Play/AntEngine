#include "D3D12RHI.h"

#include <catch_amalgamated.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <span>
#include <utility>
#include <vector>

namespace
{
    using namespace Ant::RHI;
    using Ant::D3D12::D3D12TextureReadback;

    using HalfPixel = std::array<std::uint16_t, 4>;
    constexpr HalfPixel Black{0, 0, 0, 0x3c00};
    constexpr HalfPixel White{0x3c00, 0x3c00, 0x3c00, 0x3c00};
    constexpr std::uint32_t Width = 64, Height = 48, OffsetX = 3, OffsetY = 4;
    constexpr std::array<std::uint8_t, 4> BorderRgba{32, 64, 128, 255};
    // Clear at the centers of the UNORM codes so the fixture has no half-code ties.
    constexpr ClearColor BorderColor{BorderRgba[0] / 255.0f, BorderRgba[1] / 255.0f,
        BorderRgba[2] / 255.0f, BorderRgba[3] / 255.0f};

    D3D12TextureReadback DrawScene(IRHIDevice& device, std::span<const HalfPixel> pixels,
        std::uint32_t width, std::uint32_t height, bool bAntialias, float mode = 2.0f)
    {
        const TextureSubresourceData level{pixels.data(), pixels.size_bytes(),
            width * static_cast<std::uint32_t>(sizeof(HalfPixel))};
        const TextureInitialData initial{.m_Subresources = std::span(&level, 1)};
        auto source = device.CreateTexture({.m_Width = width, .m_Height = height,
            .m_Format = Format::R16G16B16A16Float, .m_Usage = TextureUsage::ShaderResource,
            .m_DebugName = "Antialiasing fixture input"}, &initial);
        auto target = device.CreateTexture({.m_Width = width + 2 * OffsetX, .m_Height = height + 2 * OffsetY,
            .m_Format = Format::R8G8B8A8Unorm, .m_Usage = TextureUsage::RenderTarget,
            .m_ClearColor = BorderColor,
            .m_DebugName = "Antialiasing fixture output"});
        auto commands = device.CreateCommandList();
        ViewportDesc viewport(static_cast<float>(width), static_cast<float>(height));
        viewport.m_X = static_cast<float>(OffsetX);
        viewport.m_Y = static_cast<float>(OffsetY);
        commands->Begin();
        commands->BeginTextureRenderPass({.m_ColorTarget = target.get(), .m_ColorClear = BorderColor,
            .m_Viewport = viewport, .m_ColorLoad = AttachmentLoadOp::Clear});
        commands->DrawTonemap(*source->GetDefaultShaderResourceView(),
            {0, mode + (bAntialias ? TonemapSpatialAntialiasing : 0.0f), viewport.m_X, viewport.m_Y});
        commands->EndTextureRenderPass();
        commands->End();
        device.GetGraphicsQueue().Execute(*commands);
        auto output = Ant::D3D12::ReadbackTexturePixels(*target);
        REQUIRE(output.m_Width == target->GetDesc().m_Width);
        REQUIRE(output.m_Height == target->GetDesc().m_Height);
        REQUIRE(output.m_Pixels.size() >= static_cast<std::size_t>(output.m_RowPitchInBytes) * output.m_Height);
        return output;
    }

    std::array<std::uint8_t, 4> Pixel(const D3D12TextureReadback& image, std::uint32_t x, std::uint32_t y)
    {
        const auto offset = static_cast<std::size_t>(y) * image.m_RowPitchInBytes + 4 * x;
        return {image.m_Pixels[offset], image.m_Pixels[offset + 1], image.m_Pixels[offset + 2], image.m_Pixels[offset + 3]};
    }

    double Coverage(const D3D12TextureReadback& image, std::uint32_t x, std::uint32_t y)
    {
        const double srgb = Pixel(image, x + OffsetX, y + OffsetY)[0] / 255.0;
        return srgb <= .04045 ? srgb / 12.92 : std::pow((srgb + .055) / 1.055, 2.4);
    }

    double EdgeHeight(double x, double slope, double phase)
    {
        return Height * .5 + slope * (x - Width * .5) + phase;
    }

    double ExactCoverage(std::uint32_t x, std::uint32_t y, double slope, double phase)
    {
        // Analytic area underneath the edge in a unit pixel rectangle.
        const auto primitive = [](double height)
        {
            const double aboveBottom = std::max(0.0, height);
            const double aboveTop = std::max(0.0, height - 1.0);
            return .5 * (aboveBottom * aboveBottom - aboveTop * aboveTop);
        };
        const double left = EdgeHeight(x, slope, phase) - y;
        return std::clamp((primitive(left + slope) - primitive(left)) / slope, 0.0, 1.0);
    }

    double Squared(double error) noexcept { return error * error; }
}

TEST_CASE("Filmic tone mapping preserves neutral order and lowers the toe with or without AA", "[RHI][D3D12][Tonemap]")
{
    auto device = Ant::D3D12::CreateD3D12Device({.m_bEnableDebugLayer = true, .m_bRequireValidation = true});
    constexpr std::array<std::uint16_t, 8> steps{0, 0x2800, 0x3000, 0x3400, 0x3800, 0x3c00, 0x4000, 0x4800};
    std::vector<HalfPixel> pixels(Width * Height);
    for (std::size_t i = 0; i < pixels.size(); ++i)
    {
        const auto value = steps[(i % Width) / 8];
        pixels[i] = {value, value, value, 0x3c00};
    }
    for (const bool antialias : {false, true})
    {
        const auto standard = DrawScene(*device, pixels, Width, Height, antialias, 0);
        const auto film = DrawScene(*device, pixels, Width, Height, antialias, TonemapFilmic);
        int previous = -1;
        for (std::uint32_t i = 0; i < steps.size(); ++i)
        {
            const auto shade = Pixel(film, OffsetX + 8 * i + 4, OffsetY + 12);
            CHECK(shade[0] == shade[1]);
            CHECK(shade[1] == shade[2]);
            CHECK(shade[0] > previous);
            previous = shade[0];
        }
        CHECK(Coverage(film, 12, 12) < Coverage(standard, 12, 12));
        CHECK(Coverage(film, 52, 12) > Coverage(standard, 52, 12));
    }
    CHECK(device->CheckValidationErrors().HasValue());
}

TEST_CASE("D3D12 spatial antialiasing reduces diagonal coverage and subpixel motion error",
    "[RHI][D3D12][ScreenAntialiasing]")
{
    auto device = Ant::D3D12::CreateD3D12Device({.m_bEnableDebugLayer = true, .m_bRequireValidation = true});
    for (const double slope : {.43, -.63})
    {
        double spatialOff = 0, spatialOn = 0, motionOff = 0, motionOn = 0;
        std::vector<HalfPixel> pixels(Width * Height);
        D3D12TextureReadback previousOff, previousOn;
        double previousPhase = 0;
        for (const double phase : {.05, .29, .55, .81, 1.05})
        {
            for (std::uint32_t y = 0; y < Height; ++y)
                for (std::uint32_t x = 0; x < Width; ++x)
                    pixels[y * Width + x] = y + .5 < EdgeHeight(x + .5, slope, phase) ? White : Black;
            auto off = DrawScene(*device, pixels, Width, Height, false);
            auto on = DrawScene(*device, pixels, Width, Height, true);
            for (std::uint32_t y = 2; y + 2 < Height; ++y)
                for (std::uint32_t x = 2; x + 2 < Width; ++x)
                {
                    const double truth = ExactCoverage(x, y, slope, phase);
                    const double raw = Coverage(off, x, y);
                    const double filtered = Coverage(on, x, y);
                    spatialOff += Squared(raw - truth);
                    spatialOn += Squared(filtered - truth);
                    if (!previousOff.m_Pixels.empty())
                    {
                        const double physicalChange = truth - ExactCoverage(x, y, slope, previousPhase);
                        motionOff += Squared(raw - Coverage(previousOff, x, y) - physicalChange);
                        motionOn += Squared(filtered - Coverage(previousOn, x, y) - physicalChange);
                    }
                }
            previousOff = std::move(off);
            previousOn = std::move(on);
            previousPhase = phase;
        }
        CAPTURE(slope, spatialOff, spatialOn, motionOff, motionOn);
        CHECK(spatialOn < spatialOff * .55);
        CHECK(motionOn < motionOff * .65);
        std::cout << "AntScreenAntialiasing slope=" << slope << " spatialOff=" << spatialOff
            << " spatialOn=" << spatialOn << " motionOff=" << motionOff << " motionOn=" << motionOn << '\n';
    }
    CHECK(device->CheckValidationErrors().HasValue());
}

TEST_CASE("D3D12 spatial antialiasing bounds highlight energy and leaves straight edges and viewport exterior intact",
    "[RHI][D3D12][ScreenAntialiasing]")
{
    auto device = Ant::D3D12::CreateD3D12Device({.m_bEnableDebugLayer = true, .m_bRequireValidation = true});
    std::vector<HalfPixel> pixels(Width * Height, Black);
    for (std::uint32_t y = 0; y < Height; ++y)
        std::fill_n(pixels.begin() + y * Width + Width / 2, Width / 2, White);
    constexpr std::uint32_t HighlightX = 11, HighlightY = 12;
    pixels[HighlightY * Width + HighlightX] = White;
    const auto off = DrawScene(*device, pixels, Width, Height, false);
    const auto on = DrawScene(*device, pixels, Width, Height, true);
    std::size_t retainedPixels = 0;
    std::size_t correctExterior = 0;
    for (std::uint32_t y = 0; y < on.m_Height; ++y)
        for (std::uint32_t x = 0; x < on.m_Width; ++x)
        {
            const auto ax = static_cast<int>(x) - static_cast<int>(OffsetX + HighlightX);
            const auto ay = static_cast<int>(y) - static_cast<int>(OffsetY + HighlightY);
            const auto before = Pixel(off, x, y);
            const auto after = Pixel(on, x, y);
            if (std::abs(ax) > 1 || std::abs(ay) > 1)
                retainedPixels += before == after;
            if (x < OffsetX || x >= OffsetX + Width || y < OffsetY || y >= OffsetY + Height)
                correctExterior += before == BorderRgba && after == BorderRgba;
        }
    CHECK(retainedPixels == static_cast<std::size_t>(on.m_Width) * on.m_Height - 9);
    const auto corner = Pixel(on, 0, 0);
    CAPTURE(static_cast<unsigned>(corner[0]), static_cast<unsigned>(corner[1]),
        static_cast<unsigned>(corner[2]), static_cast<unsigned>(corner[3]));
    CHECK(correctExterior == static_cast<std::size_t>(on.m_Width) * on.m_Height - Width * Height);
    CHECK(Coverage(on, HighlightX, HighlightY) == Catch::Approx(.64).margin(.01));
    double receivedEnergy = 0;
    for (std::uint32_t y = HighlightY - 1; y <= HighlightY + 1; ++y)
        for (std::uint32_t x = HighlightX - 1; x <= HighlightX + 1; ++x)
            receivedEnergy += Coverage(on, x, y);
    CHECK(receivedEnergy == Catch::Approx(1.0).margin(.03));
    const auto onePixel = DrawScene(*device, std::span(&White, 1), 1, 1, true);
    CHECK((Pixel(onePixel, OffsetX, OffsetY) == std::array<std::uint8_t, 4>{255, 255, 255, 255}));
    CHECK(device->CheckValidationErrors().HasValue());
}
