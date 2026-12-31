#pragma once
#include "Misc/Result.h"
#include <array>
#include <string>
#include <string_view>

namespace Ant::Editor
{
    enum class EditorAction : unsigned
    {
        Commands, Actors, Assets, Drawer, FourViews, Immersive, Lighting, Sequence, Performance,
        Play, Simulate, Pilot, Count
    };

    class EditorBindings
    {
    public:
        struct Command { const char* id; const char* label; const char* shortcut; };
        static constexpr std::size_t Count=static_cast<std::size_t>(EditorAction::Count);
        static constexpr std::array<Command,Count> Commands{{
            {"QuickFind","Find anything","Ctrl+K"},
            {"FindActors","Find actors","Ctrl+Shift+F"},
            {"FindAssets","Find assets","Ctrl+P"},
            {"Drawer","Content drawer","Ctrl+Space"},
            {"FourViews","Four views","Shift+V"},
            {"Immersive","Immersive viewport","F11"},
            {"Lighting","Lighting mixer","Ctrl+Shift+L"},
            {"Sequence","Sequence","Ctrl+Shift+T"},
            {"Performance","Performance","Ctrl+Shift+F1"},
            {"Play","Play or pause","F5"},
            {"Simulate","Simulate physics","Alt+S"},
            {"Pilot","Pilot selected camera","Ctrl+Shift+P"}
        }};

        EditorBindings();
        [[nodiscard]] const char* Label(EditorAction action) const noexcept;
        [[nodiscard]] std::string Hint(EditorAction action,std::string_view text) const;
        [[nodiscard]] Status Rebind(EditorAction action,std::string_view chord);
        [[nodiscard]] Status Restore(std::array<std::string,Count> shortcuts);
        [[nodiscard]] bool Customized(EditorAction action) const noexcept;
        [[nodiscard]] bool Pressed(EditorAction action) const;
        [[nodiscard]] static std::string Capture();
        [[nodiscard]] static bool Allowed(std::string_view chord) noexcept;
    private:
        std::array<std::string,Count> m_Letters;
    };
}
