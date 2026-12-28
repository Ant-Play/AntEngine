#pragma once

#include "ForwardLightUniformData.h"
#include "RenderGraphTransientPool.h"
#include "VirtualRendering.h"

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace Ant::Render
{
    enum class ScreenAntialiasing { Off, Spatial };

    [[nodiscard]] constexpr std::optional<ScreenAntialiasing> ParseScreenAntialiasing(std::string_view value) noexcept
    {
        if (value == "off") return ScreenAntialiasing::Off;
        if (value == "spatial") return ScreenAntialiasing::Spatial;
        return std::nullopt;
    }

    struct ProjectRenderSettings
    {
        SceneLightingOptions m_Lighting;
        VirtualRenderingOptions m_Virtual{.m_bEnableVirtualTexture = false, .m_bEnableVirtualGeometry = false};
        RenderGraphTransientMode m_TransientMode = RenderGraphTransientMode::Committed;
        std::map<std::string, DaylightSettings, std::less<>> m_Presets;
        std::string m_ActivePreset;
        ScreenAntialiasing m_ScreenAntialiasing = ScreenAntialiasing::Spatial;
        void SelectPreset(std::string_view name);
        void NextPreset();
    };

    inline constexpr std::string_view ProjectRenderConfig = "Config/Rendering.json";
    inline constexpr std::string_view PackagedRenderConfig = "Game/rendering.json";

    [[nodiscard]] ProjectRenderSettings ParseProjectRenderSettings(std::string_view bytes, std::string_view source,
                                                                   ProjectRenderSettings base = {});
    [[nodiscard]] ProjectRenderSettings ReadProjectRenderSettings(const std::filesystem::path& projectRoot);
}
