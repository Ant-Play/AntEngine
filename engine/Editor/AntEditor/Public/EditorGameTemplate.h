#pragma once

#include <array>
#include <optional>
#include <string_view>

namespace Ant::Editor
{
    enum class GameTemplate { Blank, FirstPerson, ThirdPerson };
    enum class FirstWorkspace { Level, Building, FourViews, Lighting };

    struct GameTemplateInfo
    {
        GameTemplate m_Value;
        std::string_view m_Key;
        const char* m_Title;
        const char* m_Description;
    };

    inline constexpr std::array GameTemplates{
        GameTemplateInfo{GameTemplate::Blank, "blank", "Blank",
            "Start with a camera, sunlight and an HDR sky. Place your own objects in an empty level."},
        GameTemplateInfo{GameTemplate::FirstPerson, "first-person", "First Person",
            "Explore the mountain training facility at eye level. Run up the ramps and jump across obstacles."},
        GameTemplateInfo{GameTemplate::ThirdPerson, "third-person", "Third Person",
            "Pilot the Kestrel suit. Follow the marked lane, vault two barriers and cross the scanner."},
    };

    constexpr std::optional<GameTemplate> FindGameTemplate(std::string_view key)
    {
        for (const auto& entry : GameTemplates)
            if (entry.m_Key == key) return entry.m_Value;
        return std::nullopt;
    }
}
