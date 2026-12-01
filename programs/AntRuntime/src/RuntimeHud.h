#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string_view>

namespace Ant::Application
{
    class IWindow;
}

namespace Ant::Game
{
    class RuntimeHud final
    {
      public:
        RuntimeHud();
        ~RuntimeHud();
        RuntimeHud(const RuntimeHud&) = delete;
        RuntimeHud& operator=(const RuntimeHud&) = delete;

        void Initialize(Ant::Application::IWindow* window);
        void Draw(std::string_view zone, std::string_view objective, std::string_view prompt,
                  std::string_view notice, bool paused, float volume);
        void Shutdown() noexcept;
        [[nodiscard]] std::uint64_t DrawCount() const noexcept;
        [[nodiscard]] bool WriteCapture(const std::filesystem::path& path) const;

      private:
        struct State;
        std::unique_ptr<State> m_State;
        std::uint64_t m_FinalDrawCount = 0;
    };
} // namespace Ant::Game
