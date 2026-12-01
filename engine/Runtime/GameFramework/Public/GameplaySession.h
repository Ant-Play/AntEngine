#pragma once

#include "GameplayQueries.h"
#include "Misc/Result.h"
#include "Templates/UniquePtr.h"

#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Ant::Application
{
    struct InputEvent;
}

namespace Ant::Game
{
    inline constexpr std::string_view GameplayConfigPath = "Game/gameplay.json";
    struct GameplayModuleFiles final
    {
        std::string m_Assembly;
        std::string m_RuntimeConfig;
        std::string m_Dependencies;
    };

    [[nodiscard]] GameplayModuleFiles ReadGameplayModuleFiles(
        const std::filesystem::path& packageRoot);
    void ValidateGameplayConfiguration(const std::filesystem::path& packageRoot);

    struct GameplayOptions final
    {
        struct TransientModule final
        {
            std::filesystem::path m_Assembly;
            std::filesystem::path m_RuntimeConfig;
        };

        std::filesystem::path m_SaveFile;
        std::filesystem::path m_RecordFile;
        std::filesystem::path m_ReplayFile;
        bool m_bResume = false;
        bool m_bTransient = false;
        std::optional<TransientModule> m_TransientModule;
    };

    struct GameplayEvent final
    {
        std::string m_Name;
        std::string m_Subject;
        std::string m_Value;
        std::uint64_t m_Step = 0;
        std::optional<Ant::Math::Vector3> m_Position;
    };

    struct GameplaySnapshot final
    {
        std::uint64_t m_Steps = 0;
        std::string m_Scene;
        Ant::Math::Vector3 m_Position;
        double m_Yaw = 0;
        double m_Pitch = 0;
        std::size_t m_ManagedComponents = 0;
        bool m_bRestored = false;
        bool m_bReplayFinished = false;
    };

    class GameplaySession final
    {
      public:
        using SceneRequest = std::function<Ant::Status(std::string_view)>;
        using PrefetchCancellation = std::function<void()>;

        GameplaySession(Ant::Scene::World& world, const std::filesystem::path& packageRoot,
                        const GameplayOptions& options, SceneRequest sceneRequest,
                        SceneRequest prefetchRequest = {},
                        PrefetchCancellation cancelPrefetch = {});
        ~GameplaySession();
        GameplaySession(const GameplaySession&) = delete;
        GameplaySession& operator=(const GameplaySession&) = delete;

        [[nodiscard]] Ant::Status ActivateScene(std::string_view sceneId);
        void DeactivateScene();
        [[nodiscard]] Ant::Status RequestResumeScene();
        [[nodiscard]] Ant::Status Tick(double renderDelta);
        [[nodiscard]] Ant::Status Finish();
        [[nodiscard]] Ant::Status CheckScripts() const;

        [[nodiscard]] bool HandleInput(const Ant::Application::InputEvent& event);
        void SetUiInputCapture(bool captured);
        void SetPaused(bool paused);
        void RequestSingleStep();
        void SetVolume(double value);

        [[nodiscard]] bool IsPaused() const noexcept;
        [[nodiscard]] double GetVolume() const noexcept;
        [[nodiscard]] std::string_view GetPrompt() const noexcept;
        // Events produced since the last outer tick, including any scene publication before this
        // tick.
        [[nodiscard]] std::span<const GameplayEvent> GetEvents() const noexcept;
        [[nodiscard]] std::span<const GameplayEvent> GetEventHistory() const noexcept;
        [[nodiscard]] std::uint64_t GetDiscardedEventCount() const noexcept;
        [[nodiscard]] const GameplayQueries& GetQueries() const noexcept;
        [[nodiscard]] GameplaySnapshot GetSnapshot() const;
        [[nodiscard]] const std::filesystem::path& GetManagedHostPath() const noexcept;
        [[nodiscard]] const std::filesystem::path& GetManagedDotnetRoot() const noexcept;
        [[nodiscard]] std::string_view GetManagedRuntime() const noexcept;

      private:
        struct State;
        Ant::UniquePtr<State> m_State;
    };
} // namespace Ant::Game
