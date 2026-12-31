#pragma once

#include "GameInterface.h"
#include <cstdint>
#include <span>
#include <filesystem>
#include <memory>
#include <string_view>

namespace Ant::Application
{
    class IWindow;
}

namespace Ant::Game
{
    struct HudSurface
    {
        std::uint32_t m_Width=0, m_Height=0;
        std::uint64_t m_Revision=0;
        std::span<const std::byte> m_Pixels;
    };

    class RuntimeHud final
    {
      public:
        RuntimeHud();
        ~RuntimeHud();
        RuntimeHud(const RuntimeHud&) = delete;
        RuntimeHud& operator=(const RuntimeHud&) = delete;

        void Initialize(Ant::Application::IWindow* window, bool composite=false, std::uint32_t dpi=0,
                        bool showReticle=true);
        [[nodiscard]] HudSurface Surface() const noexcept;
        [[nodiscard]] std::uint64_t UpdatedRows() const noexcept;
        void Draw(std::string_view zone, std::string_view objective, std::string_view prompt,
                  std::string_view notice, bool paused, float volume, const GameMenu& menu);
        void Shutdown() noexcept;
        [[nodiscard]] std::uint64_t DrawCount() const noexcept;
        [[nodiscard]] bool WriteCapture(const std::filesystem::path& path) const;

      private:
        struct State;
        std::unique_ptr<State> m_State;
        std::uint64_t m_FinalDrawCount = 0;
    };
} // namespace Ant::Game
