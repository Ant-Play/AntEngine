#include "EngineLoop.h"
#include "FirstLightRenderer.h"
#include "GameInstance.h"
#include "IO/NativeIoPath.h"
#include "NullRHI.h"
#include "RuntimeFrameTrace.h"
#include "RuntimePackage.h"
#if defined(_WIN32)
#include "RuntimePresentation.h"
#endif
#include "Serialization/Json.h"
#include "ShaderArtifact.h"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <fstream>
#include <iostream>
#include <set>
#include <stdexcept>
#include <thread>

#if defined(_WIN32)
#include "D3D12RHI.h"
#endif

namespace
{
    using namespace Ant::Game;
    using Ant::Json::Value;
    using Ant::RHI::RHIBackendType;

    struct Options final
    {
        RHIBackendType m_RHI =
#if defined(_WIN32)
            RHIBackendType::D3D12;
#else
            RHIBackendType::Null;
#endif
        std::uint32_t m_Frames = 0;
        std::uint32_t m_RenderHz = 0;
        std::uint32_t m_Width = 1280;
        std::uint32_t m_Height = 720;
        GameplayOptions m_Gameplay;
        std::filesystem::path m_HudCapture;
        std::filesystem::path m_FrameCapture;
        std::filesystem::path m_Timings;
        bool m_bValidateOnly = false;
        bool m_bCaptureFrameReport = false;
        bool m_bRequireRHIValidation = false;
        bool m_bPaceRendering = false;
    };

    Options ParseOptions(std::span<const std::string> arguments)
    {
        Options options;
        std::set<std::string_view> seen;
        for (const std::string_view argument : arguments)
        {
            const auto key = argument.substr(0, argument.find('='));
            if (!seen.insert(key).second)
            {
                throw std::runtime_error("duplicate runtime option " + std::string(key));
            }
            if (argument == "--validate-only")
            {
                options.m_bValidateOnly = true;
            }
            else if (argument == "--frame-report")
            {
                options.m_bCaptureFrameReport = true;
            }
            else if (argument == "--rhi=null")
            {
                options.m_RHI = RHIBackendType::Null;
            }
#if defined(_WIN32)
            else if (argument == "--rhi=d3d12")
            {
                options.m_RHI = RHIBackendType::D3D12;
            }
#endif
            else if (argument == "--rhi-validation=required")
            {
                options.m_bRequireRHIValidation = true;
            }
            else if (argument == "--resume")
            {
                options.m_Gameplay.m_bResume = true;
            }
            else if (argument == "--pace-render")
            {
                options.m_bPaceRendering = true;
            }
            else if (argument.starts_with("--save=") || argument.starts_with("--record=") ||
                argument.starts_with("--replay=") || argument.starts_with("--hud-capture=") ||
                argument.starts_with("--frame-capture=") || argument.starts_with("--timings="))
            {
                const auto value = argument.substr(key.size() + 1);
                if (value.empty())
                    throw std::runtime_error(std::string(key) + " needs a file path");
                std::filesystem::path path{std::u8string(value.begin(), value.end())};
                if (key == "--save")
                    options.m_Gameplay.m_SaveFile = std::move(path);
                else if (key == "--record")
                    options.m_Gameplay.m_RecordFile = std::move(path);
                else if (key == "--replay")
                    options.m_Gameplay.m_ReplayFile = std::move(path);
                else if (key == "--hud-capture")
                    options.m_HudCapture = std::move(path);
                else if (key == "--frame-capture")
                    options.m_FrameCapture = std::move(path);
                else
                    options.m_Timings = std::move(path);
            }
            else if (argument.starts_with("--resolution="))
            {
                const auto value = argument.substr(key.size() + 1);
                const auto separator = value.find('x');
                const auto parseDimension = [](std::string_view text, std::uint32_t& result)
                {
                    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), result);
                    return parsed.ec == std::errc{} && parsed.ptr == text.data() + text.size() &&
                        result > 0 && result <= 16384;
                };
                if (separator == std::string_view::npos ||
                    !parseDimension(value.substr(0, separator), options.m_Width) ||
                    !parseDimension(value.substr(separator + 1), options.m_Height))
                    throw std::runtime_error("--resolution needs WIDTHxHEIGHT with each dimension from 1 to 16384");
            }
            else if (argument.starts_with("--render-hz="))
            {
                const auto value = argument.substr(key.size() + 1);
                const auto end = value.data() + value.size();
                const auto parsed = std::from_chars(value.data(), end, options.m_RenderHz);
                if (parsed.ec != std::errc{} || parsed.ptr != end ||
                    options.m_RenderHz == 0 || options.m_RenderHz > 1000)
                    throw std::runtime_error("--render-hz needs an integer from 1 to 1000");
            }
            else if (argument.starts_with("--frames="))
            {
                const auto text = argument.substr(std::string_view("--frames=").size());
                const auto end = text.data() + text.size();
                const auto parsed = std::from_chars(text.data(), end, options.m_Frames);
                if (parsed.ec != std::errc{} || parsed.ptr != end || options.m_Frames == 0)
                {
                    throw std::runtime_error("--frames needs a positive integer");
                }
            }
            else
            {
                throw std::runtime_error("unknown runtime option " + std::string(argument));
            }
        }
        if (options.m_bRequireRHIValidation && options.m_RHI != RHIBackendType::D3D12)
        {
            throw std::runtime_error("RHI validation requires D3D12");
        }
        if (!options.m_Gameplay.m_RecordFile.empty() && !options.m_Gameplay.m_ReplayFile.empty())
            throw std::runtime_error("--record and --replay are mutually exclusive");
        if (options.m_bPaceRendering && options.m_RenderHz == 0)
            throw std::runtime_error("--pace-render requires --render-hz");
        if (options.m_bValidateOnly && !options.m_HudCapture.empty())
            throw std::runtime_error("--hud-capture requires a running game");
        if (!options.m_FrameCapture.empty() && (options.m_bValidateOnly || options.m_RHI != RHIBackendType::D3D12))
            throw std::runtime_error("--frame-capture requires a rendered D3D12 frame");
        if (options.m_bValidateOnly && !options.m_Timings.empty())
            throw std::runtime_error("--timings requires a running game");
        return options;
    }

    bool UseVSync(const Options& options)
    {
        return options.m_Frames == 0 && options.m_RenderHz == 0 && options.m_Gameplay.m_ReplayFile.empty();
    }

    RuntimeFrameTrace::Clock::time_point TraceNow(const RuntimeFrameTrace* trace)
    {
        return trace ? RuntimeFrameTrace::Clock::now() : RuntimeFrameTrace::Clock::time_point{};
    }

    void ValidateShader(const std::filesystem::path& root, const RuntimeManifest& manifest)
    {
        const auto& file = manifest.m_ShaderArtifact;
#if defined(_WIN32)
        if (!file)
        {
            throw std::runtime_error("missing staged shader artifact");
        }
#endif
        if (file)
        {
            if (file->m_Path != Ant::Render::BuiltinShaderArtifactRelativePath ||
                file->m_Version != static_cast<int>(Ant::Render::BuiltinShaderArtifactVersion))
            {
                throw std::runtime_error("invalid staged shader path or version");
            }
            (void)ReadPackageFile(root, *file);
            Ant::Render::ValidateBuiltinShaderArtifact(ResolveRuntimeFile(root, file->m_Path));
        }
    }

    bool ValidateGameplayFiles(const std::filesystem::path& root, const RuntimeManifest& manifest)
    {
        const auto find = [&](std::string_view path)
        {
            return std::ranges::find(manifest.m_Files, path, &RuntimeFile::m_Path);
        };
        const auto config = find(GameplayConfigPath);
        if (config == manifest.m_Files.end())
            return false;
        if (config->m_Version != 1)
            throw std::runtime_error("incompatible gameplay config package version");
        (void)ReadPackageFile(root, *config);
        const auto modules = ReadGameplayModuleFiles(root);
        for (const auto* path : { &modules.m_Assembly, &modules.m_RuntimeConfig, &modules.m_Dependencies })
        {
            const auto file = find(*path);
            if (file == manifest.m_Files.end() || file->m_Version != 1)
                throw std::runtime_error("missing or incompatible gameplay package file " + *path);
            (void)ReadPackageFile(root, *file);
        }
        return true;
    }

    class RuntimeListener final : public Ant::Application::IEngineLoopListener
    {
    public:
        RuntimeListener(GameInstance& game, const Options& options, const std::filesystem::path& root,
            const RuntimeManifest& manifest, RuntimeFrameTrace* trace)
            : m_Game(game), m_Options(options), m_Root(root), m_Manifest(manifest), m_Trace(trace)
        {
        }

        Ant::Status OnInit(Ant::Application::EngineLoop& loop) override
        {
            Ant::Render::FirstLightRendererDesc renderer;
            renderer.m_Backend = m_Options.m_RHI;
            renderer.m_World = &m_Game.GetWorld();
            renderer.m_bCaptureFrameReport = m_Options.m_bCaptureFrameReport;
            renderer.m_bCaptureFrameTiming = m_Trace != nullptr;
#if defined(_WIN32)
            if (!m_Options.m_FrameCapture.empty())
            {
                renderer.m_BeforePresent = [this](std::uint64_t frame, Ant::RHI::IRHISwapChain& swapChain)
                {
                    if (frame != std::max(1u, m_Options.m_Frames)) return;
                    const auto image = Ant::D3D12::ReadbackBackBufferPixels(swapChain);
                    std::ofstream file(Ant::Core::ToNativeIoPath(m_Options.m_FrameCapture), std::ios::binary);
                    file << "P6\n" << image.m_Width << ' ' << image.m_Height << "\n255\n";
                    std::vector<char> row(static_cast<std::size_t>(image.m_Width) * 3);
                    for (std::uint32_t y = 0; y < image.m_Height; ++y)
                    {
                        const auto* pixels = image.m_Pixels.data() + static_cast<std::size_t>(y) * image.m_RowPitchInBytes;
                        for (std::uint32_t x = 0; x < image.m_Width; ++x)
                        {
                            row[x*3] = static_cast<char>(pixels[x*4+2]);
                            row[x*3+1] = static_cast<char>(pixels[x*4+1]);
                            row[x*3+2] = static_cast<char>(pixels[x*4]);
                        }
                        file.write(row.data(),static_cast<std::streamsize>(row.size()));
                    }
                    file.close();
                    if (!file) throw std::runtime_error("could not write requested D3D12 frame capture");
                    m_bFrameCaptured = true;
                };
            }
#endif
            renderer.m_AssetManager = &m_Game.GetAssets();
            renderer.m_bEnableVSync = UseVSync(m_Options);
            renderer.m_bEnableDebugLayer = m_Options.m_bRequireRHIValidation;
            renderer.m_bRequireRHIValidation = m_Options.m_bRequireRHIValidation;
            auto started = TraceNow(m_Trace);
            const bool initialized = m_Renderer.Init(*loop.GetMainWindow(), renderer);
            if (m_Trace)
            {
                m_Trace->Phase("InitializeRenderer", started);
                if (initialized)
                    m_Trace->NoteDevice(m_Options.m_RHI == RHIBackendType::Null ? "null" : "d3d12",
                        m_Renderer.GetAdapterName(), m_Renderer.GetDriverVersion());
            }
            if (!initialized)
            {
                return Remember(Ant::Status::Failure("could not initialize staged world renderer"));
            }
#if defined(_WIN32)
            if (m_Game.GetGameplay())
            {
                started = TraceNow(m_Trace);
                if (auto status = m_Presentation.Initialize(m_Root, m_Manifest, loop.GetMainWindow()); !status)
                    return Remember(std::move(status));
                if (m_Trace)
                    m_Trace->Phase("InitializePresentation", started);
                m_bPresentationReady = true;
            }
#endif
            started = TraceNow(m_Trace);
            auto status = m_Game.BeginPlay();
            if (m_Trace)
                m_Trace->Phase("BeginPlay", started);
            return Remember(std::move(status));
        }

        Ant::Status Tick(Ant::Application::EngineLoop& loop, double deltaSeconds) override
        {
            RuntimeFrameTrace::Frame timing;
            timing.m_Start = TraceNow(m_Trace);
            const auto sceneBefore = m_Trace ? m_Game.GetActiveScene() : Ant::Asset::AssetId{};
            if (auto status = m_Game.PumpStreaming(); !status)
                return Remember(std::move(status));
            if (m_Trace)
            {
                timing.m_AfterStreaming = TraceNow(m_Trace);
                timing.m_Scene = m_Game.GetActiveScene();
                if (sceneBefore != timing.m_Scene)
                    m_Trace->Published(timing.m_Scene, timing.m_Start, m_Game.GetStreamStats());
            }
            if (m_Options.m_RenderHz != 0)
                deltaSeconds = 1.0 / m_Options.m_RenderHz;
            auto status = m_Game.Tick(deltaSeconds);
            if (!status)
            {
                return Remember(std::move(status));
            }
            timing.m_AfterGame = TraceNow(m_Trace);
            if (auto* gameplay = m_Game.GetGameplay())
            {
#if defined(_WIN32)
                if (auto presented = m_Presentation.Tick(*gameplay); !presented)
                    return Remember(std::move(presented));
#endif
                if (m_Trace || m_Options.m_Frames == 0)
                {
                    const auto snapshot = gameplay->GetSnapshot();
                    if (m_Trace)
                    {
                        timing.m_bHasView = true;
                        timing.m_Yaw = snapshot.m_Yaw;
                        timing.m_Pitch = snapshot.m_Pitch;
                    }
                    if (m_Options.m_Frames == 0 && snapshot.m_bReplayFinished)
                        loop.RequestExit();
                }
            }
            if (m_Trace)
            {
                timing.m_AfterPresentation = TraceNow(m_Trace);
                timing.m_bScenePending = m_Game.HasPendingScene();
                Ant::Render::RenderFrameResult frame;
                status = Remember(m_Frames.Tick(m_Renderer, &frame));
                m_Trace->Present(timing, frame, m_Renderer.GetLastSceneRenderStats());
                m_Trace->CompleteGpu(frame.m_Timing.m_GPU);
            }
            else
            {
                status = Remember(m_Frames.Tick(m_Renderer));
            }
            if (status && m_Options.m_bPaceRendering)
            {
                const auto interval = std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                    std::chrono::duration<double>(1.0 / m_Options.m_RenderHz));
                const auto now = std::chrono::steady_clock::now();
                if (m_NextRenderDeadline < now - interval)
                    m_NextRenderDeadline = now;
                m_NextRenderDeadline += interval;
                std::this_thread::sleep_until(m_NextRenderDeadline);
            }
            return status;
        }

        void OnExit(Ant::Application::EngineLoop&) override
        {
            if (m_Trace)
            {
                m_AppliedResizes = m_Renderer.GetAppliedResizeCount();
                m_SuspendedFrames = m_Renderer.GetSuspendedFrameCount();
                try
                {
                    const auto tail = m_Renderer.FlushGpuTimings();
                    m_Trace->CompleteGpu(tail);
                }
                catch (const std::exception& exception)
                {
                    (void)Remember(Ant::Status::Failure(exception.what()));
                }
            }
#if defined(_WIN32)
            if (!m_Options.m_FrameCapture.empty() && !m_bFrameCaptured)
                (void)Remember(Ant::Status::Failure("requested D3D12 frame was not captured"));
            if (m_bPresentationReady && !m_Options.m_HudCapture.empty())
                (void)Remember(m_Presentation.WriteCapture(m_Options.m_HudCapture));
#endif
            (void)Remember(m_Game.EndPlay());
#if defined(_WIN32)
            m_Presentation.Shutdown();
#endif
            if (m_Options.m_bCaptureFrameReport && !m_Renderer.GetLastFrameReport().empty())
                std::cout << "AntRenderFrameReport " << m_Renderer.GetLastFrameReport() << '\n';
            (void)Remember(m_Renderer.Shutdown());
        }

        void OnWindowResize(Ant::Application::EngineLoop&, Ant::Application::IWindow&,
            std::uint32_t width, std::uint32_t height) override
        {
            if (m_Trace)
                m_Trace->Resize(width, height);
            m_Renderer.Resize(width, height);
        }

        bool OnInput(Ant::Application::EngineLoop&, Ant::Application::IWindow&,
            const Ant::Application::InputEvent& event) override
        {
            auto* gameplay = m_Game.GetGameplay();
            const bool handled = gameplay && gameplay->HandleInput(event);
            if (m_Trace && gameplay)
                m_Trace->Input(event, handled, gameplay->IsPaused());
            return handled;
        }

        [[nodiscard]] const std::string& GetError() const noexcept { return m_Error; }
        [[nodiscard]] std::uint64_t GetAppliedResizes() const noexcept { return m_AppliedResizes; }
        [[nodiscard]] std::uint64_t GetSuspendedFrames() const noexcept { return m_SuspendedFrames; }
        [[nodiscard]] const Ant::Render::RenderSmokeSummary& GetFrameSummary() const noexcept
        {
            return m_Frames.GetSummary();
        }

        [[nodiscard]] Value GetPresentationReport() const
        {
#if defined(_WIN32)
            if (m_Game.GetGameplay())
                return m_Presentation.Describe();
#endif
            return Value::Null();
        }

    private:
        Ant::Status Remember(Ant::Status status)
        {
            if (!status && m_Error.empty())
            {
                m_Error = status.GetError();
            }
            return status;
        }

        GameInstance& m_Game;
        const Options& m_Options;
        const std::filesystem::path& m_Root;
        const RuntimeManifest& m_Manifest;
        RuntimeFrameTrace* m_Trace;
        std::uint64_t m_AppliedResizes = 0;
        std::uint64_t m_SuspendedFrames = 0;
#if defined(_WIN32)
        RuntimePresentation m_Presentation;
        bool m_bFrameCaptured = false;
        bool m_bPresentationReady = false;
#endif
        Ant::Render::FirstLightRenderer m_Renderer;
        Ant::Render::RenderSmokeTracker m_Frames;
        std::chrono::steady_clock::time_point m_NextRenderDeadline;
        std::string m_Error;
    };

    void WriteResult(const Value& result, std::ostream& stream = std::cout)
    {
        stream << "AntRuntimeResult " << Ant::Json::Write(result, false) << '\n';
    }

    Value DescribeGameplay(const GameplaySession& gameplay)
    {
        const auto snapshot = gameplay.GetSnapshot();
        const auto p = snapshot.m_Position;
        Value::Array events;
        for (const auto& event : gameplay.GetEventHistory())
        {
            Value::Object payload{
                { "name", Value::FromString(event.m_Name) },
                { "subject", Value::FromString(event.m_Subject) },
                { "value", Value::FromString(event.m_Value) },
                { "step", Value::FromUInt64(event.m_Step) },
            };
            if (event.m_Position)
            {
                const auto position = *event.m_Position;
                payload.emplace("position", Value::FromArray({ Value::FromDouble(position.X()),
                    Value::FromDouble(position.Y()), Value::FromDouble(position.Z()) }));
            }
            events.push_back(Value::FromObject(std::move(payload)));
        }
        const auto hostPath = gameplay.GetManagedHostPath().generic_u8string();
        const auto dotnetRoot = gameplay.GetManagedDotnetRoot().generic_u8string();
        return Value::FromObject({
            { "fixedSteps", Value::FromUInt64(snapshot.m_Steps) },
            { "discardedEvents", Value::FromUInt64(gameplay.GetDiscardedEventCount()) },
            { "scene", Value::FromString(snapshot.m_Scene) },
            { "position", Value::FromArray({ Value::FromDouble(p.X()), Value::FromDouble(p.Y()), Value::FromDouble(p.Z()) }) },
            { "yaw", Value::FromDouble(snapshot.m_Yaw) },
            { "pitch", Value::FromDouble(snapshot.m_Pitch) },
            { "volume", Value::FromDouble(gameplay.GetVolume()) },
            { "liveManagedComponents", Value::FromUInt64(snapshot.m_ManagedComponents) },
            { "restored", Value::FromBool(snapshot.m_bRestored) },
            { "replayFinished", Value::FromBool(snapshot.m_bReplayFinished) },
            { "hostfxr", Value::FromString(std::string(hostPath.begin(), hostPath.end())) },
            { "dotnetRoot", Value::FromString(std::string(dotnetRoot.begin(), dotnetRoot.end())) },
            { "managedRuntime", Value::FromString(std::string(gameplay.GetManagedRuntime())) },
            { "events", Value::FromArray(std::move(events)) },
        });
    }

    Value CountScriptEvents(const std::array<std::uint64_t, 3>& counts)
    {
        return Value::FromObject({
            { "BeginPlay", Value::FromUInt64(counts[0]) },
            { "Tick", Value::FromUInt64(counts[1]) },
            { "EndPlay", Value::FromUInt64(counts[2]) },
        });
    }

    Value::Array DescribeScripts(const GameInstance& game)
    {
        Value::Array scripts;
        for (const auto& script : game.GetScriptSummaries())
        {
            scripts.push_back(Value::FromObject({
                { "component", Value::FromString(script.m_ComponentId) },
                { "script", Value::FromString(script.m_AssetPath) },
                { "events", CountScriptEvents(script.m_Execution.m_Events) },
                { "translations", CountScriptEvents(script.m_Execution.m_Translations) },
                { "rotations", CountScriptEvents(script.m_Execution.m_Rotations) },
                { "position", Value::FromArray({
                    Value::FromDouble(script.m_RootPosition.X()),
                    Value::FromDouble(script.m_RootPosition.Y()),
                    Value::FromDouble(script.m_RootPosition.Z()),
                }) },
                { "rotation", Value::FromArray({
                    Value::FromDouble(script.m_RootRotation.X()),
                    Value::FromDouble(script.m_RootRotation.Y()),
                    Value::FromDouble(script.m_RootRotation.Z()),
                    Value::FromDouble(script.m_RootRotation.W()),
                }) },
            }));
        }
        return scripts;
    }

    Value DescribeResult(
        const RuntimeManifest& manifest, const GameInstance& game,
        const Ant::Render::RenderSmokeSummary& frames, bool validateOnly, bool nullRHI,
        bool success, const std::string& error, Value presentation = Value::Null())
    {
        std::map<std::string, std::uint64_t> counts;
        for (const auto& asset : manifest.m_Assets)
        {
            ++counts[Ant::Asset::AssetTypeToString(asset.m_Type)];
        }
        Value::Object assets;
        for (const auto& [type, count] : counts)
        {
            assets.emplace(type, Value::FromUInt64(count));
        }
        Value::Object output{
            { "success", Value::FromBool(success) },
            { "validatedOnly", Value::FromBool(validateOnly) },
            { "rhi", Value::FromString(nullRHI ? "null" : "d3d12") },
            { "startupScene", Value::FromString(manifest.m_StartupScene.ToString()) },
            { "activeScene", Value::FromString(game.GetActiveScene().ToString()) },
            { "actors", Value::FromUInt64(game.GetWorld().GetActorCount()) },
            { "frames", Value::FromUInt64(frames.m_Frames) },
            { "presented", Value::FromUInt64(frames.m_Presented) },
            { "draws", Value::FromUInt64(frames.m_Draws) },
            { "passes", Value::FromUInt64(frames.m_Passes) },
            { "shaderArtifact", Value::FromBool(manifest.m_ShaderArtifact.has_value()) },
            { "assets", Value::FromObject(std::move(assets)) },
            { "scripts", Value::FromArray(DescribeScripts(game)) },
        };
        const auto& streaming = game.GetStreamStats();
        output.emplace("streaming", Value::FromObject({
            { "metadataBytes", Value::FromUInt64(manifest.m_MetadataBytes) },
            { "indexOpenMicroseconds", Value::FromUInt64(manifest.m_IndexOpenMicroseconds) },
            { "readVerifyMicroseconds", Value::FromUInt64(streaming.m_ReadAndVerifyMicroseconds) },
            { "blockingWaitMicroseconds", Value::FromUInt64(streaming.m_BlockingWaitMicroseconds) },
            { "residentAssets", Value::FromUInt64(streaming.m_ResidentAssets) },
            { "payloadBytes", Value::FromUInt64(streaming.m_PayloadBytes) },
            { "payloadReads", Value::FromUInt64(streaming.m_PayloadReads) },
            { "coalesced", Value::FromUInt64(streaming.m_Coalesced) },
            { "canceled", Value::FromUInt64(streaming.m_Canceled) },
            { "decodeMicroseconds", Value::FromUInt64(streaming.m_DecodeMicroseconds) },
        }));
        if (const auto* gameplay = game.GetGameplay())
            output.emplace("gameplay", DescribeGameplay(*gameplay));
        if (!presentation.IsNull())
            output.emplace("presentation", std::move(presentation));
        if (!success)
        {
            output.emplace("error", Value::FromString(error));
        }
        return Value::FromObject(std::move(output));
    }

    int Run(const Options& options, RuntimeFrameTrace* trace)
    {
        auto started = TraceNow(trace);
        const auto executable = GetExecutablePath();
        const auto root = executable.parent_path();
        const auto manifest = ReadRuntimePackage(root);
        if (trace)
        {
            trace->Phase("ReadRuntimePackage", started);
            trace->Configure(root, manifest, {options.m_Width, options.m_Height, options.m_RenderHz,
                UseVSync(options), options.m_bPaceRendering, !options.m_Gameplay.m_ReplayFile.empty(),
                options.m_bRequireRHIValidation, !options.m_FrameCapture.empty()});
        }
        started = TraceNow(trace);
        if (!std::filesystem::equivalent(Ant::Core::ToNativeIoPath(executable),
            Ant::Core::ToNativeIoPath(root / manifest.m_Executable.m_Path)))
        {
            throw std::runtime_error("running executable does not match the stage manifest");
        }
        ValidateShader(root, manifest);
        const bool hasGameplay = ValidateGameplayFiles(root, manifest);
        if (trace)
            trace->Phase("ValidateStartupFiles", started);
        started = TraceNow(trace);
        GameInstance game(root, manifest, options.m_bValidateOnly);
        if (trace)
        {
            trace->Published(game.GetActiveScene(), started, game.GetStreamStats());
            trace->Phase("LoadStartupScene", started);
        }
        if (hasGameplay && !options.m_bValidateOnly)
        {
            started = TraceNow(trace);
            VerifyPrivateManagedRuntime(root, manifest);
            if (trace)
                trace->Phase("VerifyPrivateManagedRuntime", started);
            started = TraceNow(trace);
            if (auto status = game.EnableGameplay(root, options.m_Gameplay); !status)
                throw std::runtime_error(status.GetError());
            if (trace)
                trace->Phase("InitializeManagedGameplay", started);
        }
        else if (!hasGameplay && (options.m_Gameplay.m_bResume || !options.m_Gameplay.m_RecordFile.empty() ||
            !options.m_Gameplay.m_ReplayFile.empty() || !options.m_Gameplay.m_SaveFile.empty() ||
            !options.m_HudCapture.empty()))
        {
            throw std::runtime_error("the package declares no gameplay configuration");
        }

        const bool nullRHI = options.m_RHI == RHIBackendType::Null;
        if (options.m_bValidateOnly)
        {
            if (hasGameplay)
                ValidateGameplayConfiguration(root);
            WriteResult(DescribeResult(manifest, game, {}, true, nullRHI, true, {}));
            return 0;
        }

#if defined(_WIN32)
        Ant::D3D12::RegisterD3D12Backend();
#endif
        Ant::NullRHI::RegisterNullBackend();
        RuntimeListener listener(game, options, root, manifest, trace);
        Ant::Application::EngineLoopDesc loopDesc;
        loopDesc.m_MainWindowDesc.m_Title = "AntRuntime";
        loopDesc.m_MainWindowDesc.m_Width = options.m_Width;
        loopDesc.m_MainWindowDesc.m_Height = options.m_Height;
        loopDesc.m_MainWindowDesc.m_bEnableRawMouse = hasGameplay && options.m_Gameplay.m_ReplayFile.empty();
        loopDesc.m_Listener = &listener;
        loopDesc.m_MaxFrames = options.m_Frames;
        Ant::Application::EngineLoop loop;
        const int result = loop.Run(loopDesc);
        const auto& frames = listener.GetFrameSummary();
        const auto* gameplay = game.GetGameplay();
        const bool replayFinished = options.m_Gameplay.m_ReplayFile.empty() ||
            (gameplay && gameplay->GetSnapshot().m_bReplayFinished);
        bool success = result == 0 && listener.GetError().empty() && replayFinished &&
            (options.m_Frames == 0 || frames.m_Frames == options.m_Frames);
        std::string error = listener.GetError();
        if (!success && error.empty())
        {
            error = replayFinished ? "runtime loop exited unexpectedly with code " + std::to_string(result) :
                "runtime exited before all recorded simulation steps played";
        }
        if (trace)
        {
            trace->CaptureProcessPeak();
            const auto written = trace->Write(options.m_Timings, success, error,
                listener.GetAppliedResizes(), listener.GetSuspendedFrames());
            if (!written)
            {
                success = false;
                if (error.empty())
                    error = written.GetError();
            }
        }
        WriteResult(DescribeResult(manifest, game, frames, false, nullRHI, success, error, listener.GetPresentationReport()));
        return success ? 0 : (result == 0 ? 1 : result);
    }
}

namespace
{
    template<class Character>
    int RunMain(int argc, Character** argv)
    {
        try
        {
            std::vector<std::string> arguments;
            for (int index = 1; index < argc; ++index)
            {
#if defined(_WIN32)
                const auto wide = std::wstring_view(argv[index]);
                const auto utf8 = std::filesystem::path(wide).u8string();
                arguments.emplace_back(utf8.begin(), utf8.end());
#else
                arguments.emplace_back(argv[index]);
#endif
            }
            const auto options = ParseOptions(arguments);
            if (options.m_Timings.empty())
                return Run(options, nullptr);
            RuntimeFrameTrace trace(RuntimeFrameTrace::Clock::now());
            try
            {
                return Run(options, &trace);
            }
            catch (const std::exception& error)
            {
                trace.CaptureProcessPeak();
                (void)trace.Write(options.m_Timings, false, error.what(), 0, 0);
                throw;
            }
        }
        catch (const std::exception& error)
        {
            WriteResult(Value::FromObject({
                { "success", Value::FromBool(false) },
                { "error", Value::FromString(error.what()) },
            }), std::cerr);
            return 1;
        }
    }
}

#if defined(_WIN32)
int wmain(int argc, wchar_t** argv) { return RunMain(argc, argv); }
#else
int main(int argc, char** argv) { return RunMain(argc, argv); }
#endif
