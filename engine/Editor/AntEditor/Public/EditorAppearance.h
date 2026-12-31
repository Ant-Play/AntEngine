#pragma once

#include <algorithm>
#include <array>
#include <string_view>

namespace Ant::Editor
{
    struct EditorNavigation
    {
        int sensitivity=100;
        bool invertLook=false,invertWheel=false,smoothFocus=true;
        unsigned frameLimit=0;
        [[nodiscard]] constexpr bool Valid() const
        {
            return sensitivity>=20 && sensitivity<=300 && (!frameLimit || (frameLimit>=15 && frameLimit<=240));
        }
        friend bool operator==(const EditorNavigation&,const EditorNavigation&)=default;
    };

    // Stored with the editor workspace, never in game data.
    struct EditorAppearance
    {
        static constexpr std::array<std::string_view,3> Themes{"Graphite","Midnight","Contrast"};
        static constexpr std::array<std::string_view,5> Accents{"Blue","Teal","Violet","Orange","Rose"};
        static constexpr std::array Scales{0,85,90,100,110,125,150,175,200};
        int theme=0,accent=0,scale=100;
        bool showLabels=true,showHints=true,showFrameRate=false,showRail=true;

        [[nodiscard]] static constexpr bool SupportsScale(int percent)
        {
            return std::ranges::find(Scales,percent)!=Scales.end();
        }
        [[nodiscard]] constexpr bool Valid() const
        {
            return theme>=0 && std::size_t(theme)<Themes.size() && accent>=0 &&
                std::size_t(accent)<Accents.size() && SupportsScale(scale);
        }
        friend bool operator==(const EditorAppearance&,const EditorAppearance&)=default;
    };
}
