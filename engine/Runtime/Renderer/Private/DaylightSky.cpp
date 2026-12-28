#include "DaylightSky.h"

#include "ShaderArtifact.h"

#include <array>
#include <span>
#include <stdexcept>

namespace Ant::Render
{
    using namespace Ant::RHI;

    DaylightSky::DaylightSky(IRHIDevice& device, bool bPhotographed)
    {
        const auto vertex = LoadBuiltinShaderBytecode(BuiltinShader::DaylightSkyVertex);
        const auto pixel = LoadBuiltinShaderBytecode(bPhotographed ? BuiltinShader::DaylightSkyPhotographedPixel :
            BuiltinShader::DaylightSkyPixel);
        m_Pipeline = device.CreateGraphicsPipeline({
            .m_VertexShader = {std::as_bytes(std::span(vertex))},
            .m_PixelShader = {std::as_bytes(std::span(pixel))},
            .m_ColorFormat = Format::R16G16B16A16Float,
            .m_bDepthWrite = false,
            .m_CullMode = CullMode::None,
            .m_DebugName = bPhotographed ? "PhotographedDaylightSky" : "DaylightSky",
        });
        if (!m_Pipeline)
            throw std::runtime_error("could not create the daylight sky pipeline");
        if (bPhotographed)
        {
            m_Sampler = device.CreateSampler({.m_Filter = SamplerFilter::Linear, .m_AddressU = SamplerAddressMode::Wrap,
                .m_AddressV = SamplerAddressMode::Clamp, .m_DebugName = "DaylightSky.Sampler"});
            if (!m_Sampler) throw std::runtime_error("could not create the photographed daylight sky sampler");
        }
    }

    void DaylightSky::Draw(RenderGraphRasterEncoder& encoder, const DaylightSkyShaderConstants& constants,
        RenderGraphTextureHandle environment) const
    {
        const std::array bindings{
            RenderGraphShaderBinding{.m_Name = "DaylightSky", .m_Constants = std::as_bytes(std::span(&constants, 1))},
            RenderGraphShaderBinding{.m_Name = "SkyEnvironment", .m_Texture = environment},
            RenderGraphShaderBinding{.m_Name = "SkyEnvironmentSampler", .m_Sampler = m_Sampler.Get()},
        };
        if (environment.IsValid() != static_cast<bool>(m_Sampler))
            throw std::invalid_argument("photographed daylight sky requires an environment texture and sampler");
        const auto active = std::span(bindings).first(environment.IsValid() ? bindings.size() : 1);
        encoder.DrawProgrammable({.m_Pipeline = m_Pipeline.Get(), .m_Bindings = active, .m_VertexCount = 3});
    }

    DaylightSkyShaderConstants BuildDaylightSkyConstants(
        const Ant::Math::Matrix4x4& relativeViewProjection, const DaylightSettings& settings) noexcept
    {
        const auto inverse = relativeViewProjection.Inverse();
        const auto sun = settings.m_ToSun.Normalized();
        DaylightSkyShaderConstants constants{};
        for (int row = 0; row < 4; ++row)
            for (int column = 0; column < 4; ++column)
                constants.m_ClipToWorld[row * 4 + column] = static_cast<float>(inverse.At(row, column));
        constants.m_ToSunAndIntensity = {static_cast<float>(sun.X()), static_cast<float>(sun.Y()),
            static_cast<float>(sun.Z()), sun.IsNearlyZero() ? 0.f : settings.m_SunIntensity};
        constants.m_SunColor = {settings.m_SunColor.R(), settings.m_SunColor.G(), settings.m_SunColor.B(), 0};
        constants.m_ZenithAndIntensity = {settings.m_SkyColor.R(), settings.m_SkyColor.G(), settings.m_SkyColor.B(),
            settings.m_SkyIntensity};
        constants.m_Ground = {settings.m_GroundColor.R(), settings.m_GroundColor.G(), settings.m_GroundColor.B(), 0};
        return constants;
    }
}
