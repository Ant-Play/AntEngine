#pragma once

#include "InputEvent.h"

#include <array>
#include <cstdint>
#include <string_view>
#include <string>
#include <optional>

namespace Ant::Game
{
    inline constexpr double GameplayLookDegreesPerCount = 0.12;

    struct GameplayActions final
    {
        int m_MoveForward = 0;
        int m_MoveRight = 0;
        int m_LookX = 0;
        int m_LookY = 0;
        bool m_bInteract = false;
        bool m_bJump = false;
        bool m_bSprint = false;
    };

    enum class GameplayControl
    {
        None,
        Pause,
        SingleStep,
        VolumeUp,
        VolumeDown
    };

    enum class GameplayInputFeedback : std::uint8_t { None, Movement, Look };

    struct GameplayInputResponse final
    {
        bool m_bHandled = false;
        GameplayControl m_Control = GameplayControl::None;
        GameplayInputFeedback m_Feedback = GameplayInputFeedback::None;
    };

    enum class GameplayBinding : std::uint8_t
    {
        None, Forward, Backward, Left, Right, LookLeft, LookRight, Interact, Pause,
        SingleStep, VolumeUp, VolumeDown, Jump, Sprint, Count
    };

    class GameplayInputBindings final
    {
      public:
        GameplayInputBindings();
        [[nodiscard]] static std::optional<std::string> NameOf(std::uint32_t code);
        [[nodiscard]] static bool ValidDeviceInput(std::string_view token);
        [[nodiscard]] std::string Describe(GameplayBinding binding) const;
        void Clear(GameplayBinding binding) noexcept;
        [[nodiscard]] bool Bind(GameplayBinding binding, std::string_view input) noexcept;

      private:
        friend class GameplayInputRouter;
        std::array<GameplayBinding, 256> m_Keys{};
        std::array<GameplayBinding, 3> m_Mouse{};
    };

    class GameplayInputRouter final
    {
      public:
        [[nodiscard]] GameplayInputResponse Handle(const Ant::Application::InputEvent& event);
        [[nodiscard]] GameplayActions Sample();
        void SetBindings(const GameplayInputBindings& bindings);
        void SetUiCaptured(bool captured);
        void SetPaused(bool paused);

      private:
        void Release() noexcept;
        [[nodiscard]] GameplayInputResponse HandleButton(GameplayBinding binding, bool& held,
            bool pressed, bool repeat);

        GameplayInputBindings m_Bindings;
        std::array<bool, 256> m_HeldKeys{};
        std::array<unsigned int, static_cast<std::size_t>(GameplayBinding::Count)> m_HeldActions{};
        int m_LookX = 0;
        int m_LookY = 0;
        bool m_bInteract = false;
        bool m_bJump = false;
        bool m_bFocused = true;
        bool m_bUiCaptured = false;
        bool m_bPaused = false;
    };
} // namespace Ant::Game
