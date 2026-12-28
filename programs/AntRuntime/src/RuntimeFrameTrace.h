#pragma once

#include "AssetId.h"
#include "FirstLightRenderer.h"
#include "InputEvent.h"
#include "GameplaySession.h"
#include "PackageAssetStream.h"
#include "RuntimeFramePacer.h"
#include "Templates/UniquePtr.h"

#include <filesystem>
#include <optional>
#include <span>

namespace Ant::Render { struct SceneRenderStats; struct SceneSyncStats; }

namespace Ant::Game
{
    class GameInstance;
    enum class GameplayInputFeedback : std::uint8_t;
    struct GameplaySnapshot;

    struct RuntimeTraceMode
    {
        std::uint32_t m_Width = 0;
        std::uint32_t m_Height = 0;
        std::uint32_t m_SyntheticHz = 0;
        bool m_bVSync = false;
        std::uint32_t m_PresentHz = 0;
        bool m_bReplay = false;
        bool m_bValidation = false;
        bool m_bFrameReadback = false;
        bool m_bGI = false, m_bVT = false, m_bVSM = false, m_bVG = false;
        float m_ProbeSpacing = 0;
        std::uint32_t m_ProbesPerFrame = 0;
        std::uint32_t m_ShadowPages = 0;
        std::uint32_t m_ShadowUpdatesPerFrame = 0;
        Ant::Render::VirtualRenderingOptions m_Virtual;
        bool m_bFrameReport = false;
        std::uint32_t m_RequestedWindowFrameLatency = 0;
    };

    class RuntimeFrameTrace final
    {
    public:
        using Clock = std::chrono::steady_clock;
        struct WindowFrameWait
        {
            Clock::time_point m_FrameStart, m_WaitEnd;
            Clock::duration m_NativeWait{};
            Ant::RHI::FrameOpportunity m_Result = Ant::RHI::FrameOpportunity::Unavailable;
            std::uint32_t m_MessageWakeups = 0;
        };

        struct Frame
        {
            Clock::time_point m_Start;
            Clock::time_point m_AfterStreaming;
            Clock::time_point m_AfterGame;
            Clock::time_point m_AfterPresentation;
            Ant::Asset::AssetId m_Scene;
            double m_Yaw = 0;
            double m_Pitch = 0;
            bool m_bHasView = false;
            Ant::Math::Vector3 m_Position;
            std::uint64_t m_GameplayStep = 0, m_LiveMovementSteps = 0, m_LiveLookSteps = 0;
            GameplayActions m_Controls;
            std::uint64_t m_FirstStep=0;
            std::vector<GameplayEvent> m_GameplayEvents;
            std::size_t m_DiscardedEvents=0;
            bool m_bRouteView = false;
            std::string m_Subject;
            bool m_bSubjectResolved = false;
            bool m_bScenePending = false;
            std::optional<FramePacingSample> m_Pacing;
            WindowFrameWait m_WindowWait;
        };

        explicit RuntimeFrameTrace(Clock::time_point start);
        ~RuntimeFrameTrace();

        void Configure(const std::filesystem::path& packageRoot, const RuntimeManifest& manifest,
            const RuntimeTraceMode& mode);
        void NoteDevice(std::string_view rhi, std::string adapter, std::string driver,
            std::uint32_t activeWindowFrameLatency);
        void LightingPreset(std::string_view name);
        void Phase(std::string_view name, Clock::time_point start);
        void Resize(std::uint32_t width, std::uint32_t height);
        void Input(const Ant::Application::InputEvent& event, bool handled, bool paused);
        void LiveInput(const Ant::Application::InputEvent& event, GameplayInputFeedback feedback,
            Clock::time_point dispatched, Ant::Asset::AssetId scene, const GameplaySnapshot& view);
        void Published(Ant::Asset::AssetId scene, Clock::time_point frameStart,
            const PackageStreamStats& stats);
        void RegionStreaming(std::span<const PackageStreamEvent> events,
            std::span<const Ant::Asset::AssetId> active);
        void SampleStreamingHealth(const GameInstance& game, bool preEndPlay = false);
        void Present(const Frame& frame, const Ant::Render::RenderFrameResult& render,
            const Ant::Render::SceneRenderStats* stats, const Ant::Render::VirtualRenderingStats& virtualStats,
            const Ant::Render::SceneSyncStats* syncStats);
        void CompleteGpu(std::span<const Ant::RHI::GpuFrameTiming> frames);
        void CaptureProcessPeak() noexcept;
        [[nodiscard]] Ant::Status Write(const std::filesystem::path& output, bool success,
            std::string_view error, std::uint64_t appliedResizes, std::uint64_t suspendedFrames) const;

    private:
        struct State;
        Ant::UniquePtr<State> m_State;
    };
}
