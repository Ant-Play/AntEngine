#include "GameplayActions.h"

#include <algorithm>
#include <charconv>
#include <utility>

namespace Ant::Game
{
    namespace
    {
        using Ant::Application::InputEventType;
        using Binding = GameplayBinding;

        std::uint32_t KeyCode(std::string_view name) noexcept
        {
            if (name.size() == 1)
            {
                const char value = name.front();
                if ((value >= 'A' && value <= 'Z') || (value >= '0' && value <= '9'))
                    return static_cast<std::uint32_t>(value);
                if (value >= 'a' && value <= 'z')
                    return static_cast<std::uint32_t>(value - 'a' + 'A');
            }
            if (name.starts_with('F') && name.size() > 1)
            {
                std::uint32_t number = 0;
                const auto end = name.data() + name.size();
                const auto parsed = std::from_chars(name.data() + 1, end, number);
                if (parsed.ec == std::errc{} && parsed.ptr == end && number >= 1 && number <= 24)
                    return 0x70 + number - 1;
            }
            // Application supplies Win32 virtual-key values at this device boundary.
            constexpr std::pair<std::string_view, std::uint32_t> keys[]{
                {"Escape", 0x1b}, {"Shift", 0x10}, {"Tab", 0x09}, {"Space", 0x20}, {"Enter", 0x0d},
                {"Left", 0x25}, {"Up", 0x26}, {"Right", 0x27}, {"Down", 0x28},
                {"NumAdd", 0x6b}, {"NumSubtract", 0x6d}, {"Plus", 0xbb}, {"Minus", 0xbd},
            };
            for (const auto& [key, code] : keys)
            {
                if (key == name)
                    return code;
            }
            return 0;
        }

        GameplayControl AsControl(Binding binding) noexcept
        {
            switch (binding)
            {
            case Binding::Pause: return GameplayControl::Pause;
            case Binding::SingleStep: return GameplayControl::SingleStep;
            case Binding::VolumeUp: return GameplayControl::VolumeUp;
            case Binding::VolumeDown: return GameplayControl::VolumeDown;
            default: return GameplayControl::None;
            }
        }

        constexpr std::size_t Index(Binding binding) noexcept
        {
            return static_cast<std::size_t>(binding);
        }
    }

    std::optional<std::string> GameplayInputBindings::NameOf(std::uint32_t code)
    {
        if ((code>='A' && code<='Z') || (code>='0' && code<='9'))
            return std::string(1,static_cast<char>(code));
        if (code>=0x70 && code<0x70+24) return "F"+std::to_string(code-0x70+1);
        for (const auto* key : {"Escape","Shift","Tab","Space","Enter","Left","Up","Right","Down","NumAdd","NumSubtract","Plus","Minus"})
            if (KeyCode(key)==code) return key;
        return {};
    }

    bool GameplayInputBindings::ValidDeviceInput(std::string_view token)
    {
        return KeyCode(token)!=0 || token=="MouseLeft" || token=="MouseRight" || token=="MouseMiddle";
    }

    std::string GameplayInputBindings::Describe(GameplayBinding binding) const
    {
        std::string result;
        const auto append=[&](const std::string& key) {
            if (!result.empty()) result+=" / ";
            result+=key;
        };
        for (std::uint32_t code=0; code<m_Keys.size(); ++code)
            if (m_Keys[code]==binding)
                if (const auto name=NameOf(code)) append(*name);
        constexpr const char* buttons[]{"MouseLeft","MouseRight","MouseMiddle"};
        for (unsigned i=0;i<m_Mouse.size();++i)
            if (m_Mouse[i]==binding) append(buttons[i]);
        return result;
    }

    GameplayInputBindings::GameplayInputBindings()
    {
        constexpr std::pair<Binding, std::string_view> defaults[]{
            {Binding::Forward, "W"}, {Binding::Forward, "Up"},
            {Binding::Backward, "S"}, {Binding::Backward, "Down"},
            {Binding::Left, "A"}, {Binding::Right, "D"},
            {Binding::LookLeft, "Left"}, {Binding::LookRight, "Right"},
            {Binding::Interact, "E"}, {Binding::Interact, "MouseLeft"},
            {Binding::Pause, "Escape"}, {Binding::SingleStep, "F10"},
            {Binding::VolumeUp, "NumAdd"}, {Binding::VolumeUp, "Plus"},
            {Binding::VolumeDown, "NumSubtract"}, {Binding::VolumeDown, "Minus"},
        };
        for (const auto& [binding, input] : defaults)
            (void)Bind(binding, input);
    }

    void GameplayInputBindings::Clear(GameplayBinding binding) noexcept
    {
        std::ranges::replace(m_Keys, binding, Binding::None);
        std::ranges::replace(m_Mouse, binding, Binding::None);
    }

    bool GameplayInputBindings::Bind(GameplayBinding binding, std::string_view input) noexcept
    {
        auto set = [binding](Binding& destination)
        {
            if (destination != Binding::None && destination != binding)
                return false;
            destination = binding;
            return true;
        };
        if (binding == Binding::None || binding >= Binding::Count)
            return false;
        constexpr std::string_view buttons[]{"MouseLeft", "MouseRight", "MouseMiddle"};
        for (std::size_t button = 0; button < m_Mouse.size(); ++button)
        {
            // Mouse buttons are edge-triggered in this profile. Held movement uses keyboard input.
            if (input == buttons[button])
                return binding == Binding::Interact && set(m_Mouse[button]);
        }
        const auto key = KeyCode(input);
        return key != 0 && set(m_Keys[key]);
    }

    GameplayInputResponse GameplayInputRouter::HandleButton(GameplayBinding binding, bool& held,
        bool pressed, bool repeat)
    {
        if (binding == Binding::None)
            return {};
        if (const auto control = AsControl(binding); control != GameplayControl::None)
            return pressed && !repeat ? GameplayInputResponse{true, control} : GameplayInputResponse{};
        if (m_bUiCaptured || m_bPaused)
            return {};
        if (binding == Binding::Interact || binding == Binding::Jump)
        {
            if (pressed && !repeat && !held)
                (binding == Binding::Jump ? m_bJump : m_bInteract) = true;
            if (!repeat)
                held = pressed;
            return {true};
        }
        if (!repeat && pressed != held)
        {
            held = pressed;
            if (pressed)
            {
                ++m_HeldActions[Index(binding)];
                const auto feedback = binding == Binding::LookLeft || binding == Binding::LookRight ?
                    GameplayInputFeedback::Look : GameplayInputFeedback::Movement;
                return {true, GameplayControl::None, feedback};
            }
            else
                --m_HeldActions[Index(binding)];
        }
        return {true};
    }

    GameplayInputResponse GameplayInputRouter::Handle(const Ant::Application::InputEvent& event)
    {
        if (event.m_Type == InputEventType::FocusLost || event.m_Type == InputEventType::FocusGained)
        {
            m_bFocused = event.m_Type == InputEventType::FocusGained;
            Release();
            return {};
        }
        if (!m_bFocused)
            return {};
        if (event.m_Type == InputEventType::KeyDown || event.m_Type == InputEventType::KeyUp)
        {
            const auto key = event.m_Key.m_KeyCode;
            return key < m_HeldKeys.size() ? HandleButton(m_Bindings.m_Keys[key], m_HeldKeys[key],
                event.m_Type == InputEventType::KeyDown, event.m_Key.m_bIsRepeat) : GameplayInputResponse{};
        }
        if (m_bUiCaptured || m_bPaused)
            return {};
        if (event.m_Type == InputEventType::MouseDelta)
        {
            m_LookX = static_cast<int>(std::clamp<std::int64_t>(
                static_cast<std::int64_t>(m_LookX) + event.m_Mouse.m_X, -32768, 32767));
            m_LookY = static_cast<int>(std::clamp<std::int64_t>(
                static_cast<std::int64_t>(m_LookY) + event.m_Mouse.m_Y, -32768, 32767));
            return {true, GameplayControl::None, event.m_Mouse.m_X || event.m_Mouse.m_Y ?
                GameplayInputFeedback::Look : GameplayInputFeedback::None};
        }
        if (event.m_Type == InputEventType::MouseButtonDown)
        {
            const auto button = event.m_Mouse.m_Button;
            if (button < m_Bindings.m_Mouse.size() && m_Bindings.m_Mouse[button] == Binding::Interact)
            {
                m_bInteract = true;
                return {true};
            }
        }
        return {};
    }

    GameplayActions GameplayInputRouter::Sample()
    {
        const auto held = [&](Binding binding) { return static_cast<int>(m_HeldActions[Index(binding)] != 0); };
        return {
            held(Binding::Forward) - held(Binding::Backward),
            held(Binding::Right) - held(Binding::Left),
            std::clamp(std::exchange(m_LookX, 0) + (held(Binding::LookRight) - held(Binding::LookLeft)) * 20,
                       -32768, 32767),
            std::exchange(m_LookY, 0), std::exchange(m_bInteract, false),
            std::exchange(m_bJump, false), held(Binding::Sprint) != 0,
        };
    }

    void GameplayInputRouter::SetBindings(const GameplayInputBindings& bindings)
    {
        m_Bindings = bindings;
        Release();
    }

    void GameplayInputRouter::SetUiCaptured(bool captured)
    {
        if (std::exchange(m_bUiCaptured, captured) != captured)
            Release();
    }

    void GameplayInputRouter::SetPaused(bool paused)
    {
        if (std::exchange(m_bPaused, paused) != paused)
            Release();
    }

    void GameplayInputRouter::Release() noexcept
    {
        m_HeldKeys.fill(false);
        m_HeldActions.fill(0);
        m_LookX = m_LookY = 0;
        m_bInteract = false;
        m_bJump = false;
    }
} // namespace Ant::Game
