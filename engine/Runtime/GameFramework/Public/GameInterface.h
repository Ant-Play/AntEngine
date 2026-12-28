#pragma once

#include "GameplayActions.h"

#include <array>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace Ant::Game
{
    enum class InputContext { Game, Menu, EditorPlay };
    struct ActionSource
    {
        std::string m_Name;
        InputContext m_Context = InputContext::Game;
        std::string m_Input;
        int m_Priority = 0;
        double m_Scale = 1;
        bool m_bAxis = false;
    };

    struct MenuItem
    {
        std::string m_Label;
        std::string m_Action;
        std::string m_Value;
        int m_Percent = -1;
        bool operator==(const MenuItem&) const = default;
    };

    struct MenuSection
    {
        std::string m_Title;
        std::vector<MenuItem> m_Items;
        bool operator==(const MenuSection&) const = default;
    };

    struct GameMenu
    {
        std::string m_Title;
        std::string m_Description;
        std::vector<MenuSection> m_Sections;
        std::size_t m_Section = 0, m_Selected = 0;
        bool m_bListening = false;
        std::string m_Message;
        bool operator==(const GameMenu&) const = default;
    };

    struct UserControls
    {
        std::array<double,3> m_Gains{1.,1.,1.};
        std::map<std::string,std::string,std::less<>> m_Keys;
    };

    // Resolve device events before the fixed-step sampler. The active context wins first,
    // then the project priority. Per-source accounting preserves two-key axes on key-up.
    class ProjectActions
    {
      public:
        void SetSources(std::vector<ActionSource> sources);
        void SetContext(InputContext context);
        bool Handle(const Ant::Application::InputEvent& event);
        [[nodiscard]] std::map<std::string,double> Sample();
        [[nodiscard]] InputContext Context() const noexcept { return m_Context; }
      private:
        std::vector<ActionSource> m_Sources;
        std::map<std::string,double> m_Pulses;
        std::map<std::size_t,double> m_Active;
        InputContext m_Context = InputContext::Game;
        bool m_bFocused = true;
    };

    [[nodiscard]] std::optional<GameplayBinding> RebindableAction(std::string_view name) noexcept;
    [[nodiscard]] std::optional<std::string> InputToken(const Ant::Application::InputEvent& event);
    [[nodiscard]] bool ApplyOverrides(const GameplayInputBindings& defaults, const UserControls& settings,
                                      GameplayInputBindings& output);
}
