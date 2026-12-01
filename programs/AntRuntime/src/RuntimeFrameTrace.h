#pragma once

#include "AssetId.h"
#include "FirstLightRenderer.h"
#include "InputEvent.h"
#include "PackageAssetStream.h"
#include "Templates/UniquePtr.h"

#include <filesystem>
#include <span>

namespace Ant::Render { struct SceneRenderStats; }

namespace Ant::Game
{
    struct RuntimeTraceMode
    {
        std::uint32_t m_Width = 0;
        std::uint32_t m_Height = 0;
        std::uint32_t m_SyntheticHz = 0;
        bool m_bVSync = false;
        bool m_bPaced = false;
        bool m_bReplay = false;
        bool m_bValidation = false;
        bool m_bFrameReadback = false;
    };

    class RuntimeFrameTrace final
    {
    public:
        using Clock = std::chrono::steady_clock;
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
            bool m_bScenePending = false;
        };

        explicit RuntimeFrameTrace(Clock::time_point start);
        ~RuntimeFrameTrace();

        void Configure(const std::filesystem::path& packageRoot, const RuntimeManifest& manifest,
            const RuntimeTraceMode& mode);
        void NoteDevice(std::string_view rhi, std::string adapter, std::string driver);
        void Phase(std::string_view name, Clock::time_point start);
        void Resize(std::uint32_t width, std::uint32_t height);
        void Input(const Ant::Application::InputEvent& event, bool handled, bool paused);
        void Published(Ant::Asset::AssetId scene, Clock::time_point frameStart,
            const PackageStreamStats& stats);
        void Present(const Frame& frame, const Ant::Render::RenderFrameResult& render,
            const Ant::Render::SceneRenderStats* stats);
        void CompleteGpu(std::span<const Ant::RHI::GpuFrameTiming> frames);
        void CaptureProcessPeak() noexcept;
        [[nodiscard]] Ant::Status Write(const std::filesystem::path& output, bool success,
            std::string_view error, std::uint64_t appliedResizes, std::uint64_t suspendedFrames) const;

    private:
        struct State;
        Ant::UniquePtr<State> m_State;
    };
}
