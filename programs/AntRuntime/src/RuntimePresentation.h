#pragma once
#include "Misc/Result.h"
#include "Serialization/Json.h"
#include "Templates/UniquePtr.h"
#include <filesystem>

namespace Ant::Application
{
    class IWindow;
}
namespace Ant::Game
{
    struct RuntimeManifest;
    class GameplaySession;

    class RuntimePresentation final
    {
      public:
        RuntimePresentation();
        ~RuntimePresentation();
        Ant::Status Initialize(const std::filesystem::path& root, const RuntimeManifest& manifest,
                               Ant::Application::IWindow* window);
        Ant::Status Tick(const GameplaySession& game);
        Ant::Status WriteCapture(const std::filesystem::path& path) const;
        [[nodiscard]] Ant::Json::Value Describe() const;
        void Shutdown() noexcept;

      private:
        struct Impl;
        Ant::UniquePtr<Impl> m_Impl;
    };
} // namespace Ant::Game
