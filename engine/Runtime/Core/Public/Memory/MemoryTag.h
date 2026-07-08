#pragma once

#include <cstdint>
#include <string_view>

namespace Ant::Memory
{
    enum class Tag : std::uint16_t
    {
        Unknown,
        Core,
        Logging,
        Asset,
        Scene,
        RHI,
        Renderer,
        Editor,
        Script,
        Test,
    };

    [[nodiscard]] constexpr std::string_view ToString(Tag tag) noexcept
    {
        switch (tag)
        {
        case Tag::Unknown:
            return "Unknown";
        case Tag::Core:
            return "Core";
        case Tag::Logging:
            return "Logging";
        case Tag::Asset:
            return "Asset";
        case Tag::Scene:
            return "Scene";
        case Tag::RHI:
            return "RHI";
        case Tag::Renderer:
            return "Renderer";
        case Tag::Editor:
            return "Editor";
        case Tag::Script:
            return "Script";
        case Tag::Test:
            return "Test";
        }

        return "Unknown";
    }
}
