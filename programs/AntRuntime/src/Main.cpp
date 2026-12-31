#include "EngineLoop.h"
#include "AssetImporter.h"
#include "FirstLightRenderer.h"
#include "SceneRenderer.h"
#include "GameInstance.h"
#include "GameplayClock.h"
#include "IO/NativeIoPath.h"
#include "Logging/Log.h"
#include "Misc/Guid.h"
#include "NullRHI.h"
#include "RuntimeFramePacer.h"
#include "RuntimeFrameTrace.h"
#include "RuntimePresentTelemetry.h"
#include "RuntimeRegionRoute.h"
#include "RuntimeWalkRoute.h"
#include "RuntimePackage.h"
#if defined(_WIN32)
#include "RuntimePresentation.h"
#include "RuntimeHud.h"
#include "RuntimePhysicsPanel.h"
#endif
#include "Serialization/Json.h"
#include "ShaderArtifact.h"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <numbers>
#include <fstream>
#include <future>
#include <iostream>
#include <set>
#include <stdexcept>
#include <thread>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include "D3D12RHI.h"
#include "../../Common/BgraPpmCapture.h"
#ifdef GetObject
#undef GetObject
#endif
#endif

namespace
{
    using namespace Ant::Game;
    using Ant::Json::Value;
    using Ant::RHI::RHIBackendType;
    ANT_DEFINE_LOG_CATEGORY_STATIC(LogPlayer, Log, VeryVerbose);

    constexpr std::uint32_t DefaultVSyncFrameLatency = 0;

    struct DeviceSample
    {
        std::uint64_t m_Frame = 0;
        Ant::Application::InputEvent m_Event;
    };

    std::vector<DeviceSample> ReadDeviceRoute(const std::filesystem::path& path, std::uint64_t frames)
    {
        using Ant::Application::InputEventType;
        const auto source = Ant::Asset::ReadAssetSourceFile(Ant::Core::ToNativeIoPath(path));
        if (!source || source.GetValue().size()>1024*1024)
            throw std::runtime_error("missing or oversized device route");
        const auto doc=Ant::Json::Parse(source.GetValue(),path.string());
        if (!doc || doc.GetValue().GetType()!=Ant::Json::ValueType::Array)
            throw std::runtime_error("device route must be an array");
        std::vector<DeviceSample> samples;
        for (const auto& row : doc.GetValue().GetArray())
        {
            if (row.GetType()!=Ant::Json::ValueType::Object) throw std::runtime_error("expected input sample object");
            const auto& fields=row.GetObject();
            const auto number=[&](const char* name,int low,int high) {
                const auto n=fields.at(name).ReadInt();
                if (!n || n.GetValue()<low || n.GetValue()>high) throw std::runtime_error("invalid input sample field");
                return n.GetValue();
            };
            const auto frame=static_cast<std::uint64_t>(number("frame",1,10000000));
            if ((!samples.empty() && frame<samples.back().m_Frame) || frame>frames)
                throw std::runtime_error("device samples require ascending frame numbers within the run");
            if (fields.at("type").GetType()!=Ant::Json::ValueType::String)
                throw std::runtime_error("expected input sample type");
            const auto& type=fields.at("type").GetString();
            auto& sample=samples.emplace_back();
            sample.m_Frame=frame;
            auto& event=sample.m_Event;
            if (type=="down" || type=="up")
            {
                event.m_Type=type=="down"?InputEventType::KeyDown:InputEventType::KeyUp;
                event.m_Key.m_KeyCode=static_cast<std::uint32_t>(number("key",1,255));
            }
            else if (type=="mouse")
            {
                event.m_Type=InputEventType::MouseDelta;
                event.m_Mouse.m_X=number("x",-32768,32767);
                event.m_Mouse.m_Y=number("y",-32768,32767);
            }
            else if (type=="wheel")
            {
                event.m_Type=InputEventType::MouseWheel;
                event.m_Mouse.m_WheelDelta=number("delta",-32768,32767);
            }
            else if (type=="blur") event.m_Type=InputEventType::FocusLost;
            else if (type=="focus") event.m_Type=InputEventType::FocusGained;
            else throw std::runtime_error("unsupported device input sample");
        }
        return samples;
    }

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
        std::uint32_t m_PresentHz = 0;
        std::uint32_t m_MaxWindowFrameLatency = DefaultVSyncFrameLatency;
        std::uint32_t m_Width = 1280;
        std::uint32_t m_Height = 720;
        std::uint32_t m_HudDpi = 0;
        GameplayOptions m_Gameplay;
        std::filesystem::path m_HudCapture;
        std::filesystem::path m_FrameCapture;
        std::set<std::uint32_t> m_CaptureFrames;
        std::filesystem::path m_Timings;
        std::filesystem::path m_FrameTimes;
        std::filesystem::path m_LogFile;
        std::filesystem::path m_WalkSource, m_WalkReport;
        Ant::Render::ProjectRenderSettings m_RenderSettings;
        std::optional<bool> m_DiffuseGI, m_VirtualTextures, m_VirtualShadowMaps, m_VirtualGeometry;
        std::optional<bool> m_GISecondBounce;
        std::optional<bool> m_GIDynamicReference;
        bool m_bDisableDiffuseGISkyVisibility = false;
        std::optional<Ant::Render::ScreenAntialiasing> m_ScreenAntialiasing;
        Ant::Render::LightingDebugView m_View = Ant::Render::LightingDebugView::Lit;
        std::string m_Preset;
        std::optional<Ant::Render::LevelSequence> m_Sequence;
        std::optional<int> m_SequenceFrame;
        bool m_bPlaySequence=false,m_bLoopSequence=false;
        std::filesystem::path m_RenderOverrides;
        std::filesystem::path m_DeviceSource;
        std::vector<DeviceSample> m_DeviceSamples;
        std::filesystem::path m_RegionRouteSource;
        std::vector<RegionRouteKey> m_RegionRoute;
        std::vector<WalkWaypoint> m_WalkRoute;
        bool m_bWaitRegions = false;
        bool m_bValidateOnly = false;
        bool m_bCaptureFrameReport = false;
        bool m_bRequireRHIValidation = false;
        bool m_bPhotoMode = false;
        bool m_bPhysicsDebug = false;
        bool m_bAnimationDebug = false;
        struct Resize
        {
            std::uint64_t m_AfterFrame = 0;
            std::uint32_t m_Width = 0, m_Height = 0;
        };
        std::vector<Resize> m_Resizes;
        bool m_bRenderHidden = false;
        bool m_bUncapped = false;
    };

    Options ParseOptions(std::span<const std::string> arguments)
    {
        Options options;
        const auto parseSize = [](std::string_view value, std::uint32_t& width, std::uint32_t& height) {
            const auto separator = value.find('x');
            const auto parseDimension = [](std::string_view text, std::uint32_t& result)
            {
                const auto parsed = std::from_chars(text.data(), text.data() + text.size(), result);
                return parsed.ec == std::errc{} && parsed.ptr == text.data() + text.size() &&
                    result > 0 && result <= 16384;
            };
            return separator != std::string_view::npos && parseDimension(value.substr(0,separator),width) &&
                   parseDimension(value.substr(separator+1),height);
        };
        bool bLegacyPacing = false;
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
            else if(argument=="--play-sequence" || argument=="--loop-sequence")
            {
                if(options.m_bPlaySequence) throw std::runtime_error("choose a single playback mode");
                options.m_bPlaySequence=true;
                options.m_bLoopSequence=argument=="--loop-sequence";
            }
            else if(argument.starts_with("--sequence-frame="))
            {
                const auto field=argument.substr(key.size()+1);
                int frame=0;
                const auto read=std::from_chars(field.data(),field.data()+field.size(),frame);
                if(read.ec!=std::errc{} || read.ptr!=field.data()+field.size() || frame<0)
                    throw std::runtime_error("invalid sequence frame");
                options.m_SequenceFrame=frame;
            }
            else if (argument == "--frame-report")
            {
                options.m_bCaptureFrameReport = true;
            }
            else if (argument == "--photo-mode")
            {
                options.m_bPhotoMode = true;
            }
            else if (argument == "--render-hidden")
                options.m_bRenderHidden = true;
#if defined(_WIN32)
            else if (argument == "--animation-debug")
                options.m_bAnimationDebug = true;
            else if (argument == "--physics-debug")
                options.m_bPhysicsDebug = true;
            else if (argument.starts_with("--resize-at="))
            {
                auto list = argument.substr(key.size()+1);
                for (;;)
                {
                    const auto comma = list.find(',');
                    const auto token = list.substr(0,comma);
                    const auto separator = token.find(':');
                    Options::Resize resize;
                    const auto frame = token.substr(0,separator);
                    const auto parsed = std::from_chars(frame.data(),frame.data()+frame.size(),resize.m_AfterFrame);
                    if (parsed.ec != std::errc{} || parsed.ptr != frame.data()+frame.size() ||
                        !resize.m_AfterFrame || options.m_Resizes.size() >= 64 ||
                        (!options.m_Resizes.empty() && resize.m_AfterFrame <= options.m_Resizes.back().m_AfterFrame) ||
                        separator == std::string_view::npos ||
                        !parseSize(token.substr(separator+1),resize.m_Width,resize.m_Height))
                        throw std::runtime_error("--resize-at requires ordered FRAME:WIDTHxHEIGHT entries");
                    options.m_Resizes.push_back(resize);
                    if (comma == std::string_view::npos) break;
                    list.remove_prefix(comma+1);
                }
            }
#endif
            else if (key == "--aa")
            {
                if (argument.size() > key.size())
                    options.m_ScreenAntialiasing = Ant::Render::ParseScreenAntialiasing(argument.substr(key.size() + 1));
                if (!options.m_ScreenAntialiasing)
                    throw std::runtime_error("--aa needs off or spatial");
            }
            else if (key == "--gi" || key == "--vt" || key == "--vsm" || key == "--vg")
            {
                const auto value = argument.substr(key.size());
                if (value != "=on" && value != "=off")
                    throw std::runtime_error(std::string(key) + " needs on or off");
                auto& setting = key == "--gi" ? options.m_DiffuseGI : key == "--vt" ? options.m_VirtualTextures :
                    key == "--vsm" ? options.m_VirtualShadowMaps : options.m_VirtualGeometry;
                setting = value == "=on";
            }
            else if (argument.starts_with("--ui-dpi="))
            {
                const auto text = argument.substr(key.size()+1);
                const auto parsed = std::from_chars(text.data(), text.data()+text.size(), options.m_HudDpi);
                if (parsed.ec != std::errc{} || parsed.ptr != text.data()+text.size() ||
                    options.m_HudDpi < 72 || options.m_HudDpi > 480)
                    throw std::runtime_error("--ui-dpi needs an integer between 72 and 480");
            }
            else if (argument.starts_with("--device-route="))
            {
                const auto path=argument.substr(key.size()+1);
                if (path.empty()) throw std::runtime_error("--device-route requires an input path");
                options.m_DeviceSource=std::filesystem::path(std::u8string(
                    reinterpret_cast<const char8_t*>(path.data()),path.size()));
            }
            else if (key == "--render-overrides")
            {
                if (argument.size() <= key.size() + 1) throw std::runtime_error("--render-overrides needs a JSON file");
                const auto value = argument.substr(key.size() + 1);
                options.m_RenderOverrides = std::filesystem::path(std::u8string(value.begin(), value.end()));
            }
            else if (argument == "--no-diffuse-gi-sky-visibility")
            {
                options.m_bDisableDiffuseGISkyVisibility = true;
            }
            else if (key == "--gi-second-bounce")
            {
                const auto value = argument.substr(key.size());
                if (value != "=on" && value != "=off")
                    throw std::runtime_error("--gi-second-bounce needs on or off");
                options.m_GISecondBounce = value == "=on";
            }
            else if (key == "--gi-dynamic")
            {
                const auto value = argument.substr(key.size());
                if (value != "=reference" && value != "=proxy")
                    throw std::runtime_error("--gi-dynamic needs reference or proxy");
                options.m_GIDynamicReference = value == "=reference";
            }
            else if (key == "--lighting-preset")
            {
                if (argument.size() <= key.size() + 1) throw std::runtime_error("--lighting-preset needs a preset name");
                options.m_Preset = argument.substr(key.size() + 1);
            }
            else if (key == "--lighting-view")
            {
                const auto view = argument.substr(key.size());
                if (view == "=gi") options.m_View = Ant::Render::LightingDebugView::DiffuseGI;
                else if (view == "=normals") options.m_View = Ant::Render::LightingDebugView::Normals;
                else if (view == "=shadow") options.m_View = Ant::Render::LightingDebugView::ShadowFactor;
                else if (view == "=ao") options.m_View = Ant::Render::LightingDebugView::AmbientOcclusion;
                else if (view == "=contact") options.m_View = Ant::Render::LightingDebugView::ContactShadows;
                else if (view == "=foliage") options.m_View = Ant::Render::LightingDebugView::FoliageCoverage;
                else if (view == "=foliage-overdraw") options.m_View = Ant::Render::LightingDebugView::FoliageOverdraw;
                else if (view != "=lit") throw std::runtime_error("--lighting-view needs lit, gi, normals, shadow, ao, contact, foliage or foliage-overdraw");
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
                bLegacyPacing = true;
            }
            else if (argument == "--uncapped")
            {
                options.m_bUncapped = true;
            }
            else if (key == "--present-hz")
            {
                const auto value = argument.substr(key.size());
                constexpr std::uint32_t MinPresentHz = 15;
                constexpr std::uint32_t MaxPresentHz = 360;
                constexpr auto error = "--present-hz needs an integer from 15 to 360";
                if (value.size() < 2) throw std::runtime_error(error);
                const auto end = value.data() + value.size();
                const auto parsed = std::from_chars(value.data() + 1, end, options.m_PresentHz);
                if (parsed.ec != std::errc{} || parsed.ptr != end ||
                    options.m_PresentHz < MinPresentHz || options.m_PresentHz > MaxPresentHz)
                    throw std::runtime_error(error);
            }
            else if (key == "--vsync-frame-latency")
            {
                const auto value = argument.substr(key.size());
                if (value == "=legacy") options.m_MaxWindowFrameLatency = 0;
                else if (value == "=1") options.m_MaxWindowFrameLatency = 1;
                else if (value == "=2") options.m_MaxWindowFrameLatency = 2;
                else throw std::runtime_error("--vsync-frame-latency needs legacy, 1, or 2");
            }
            else if (argument == "--wait-regions")
            {
                options.m_bWaitRegions = true;
            }
            else if (argument.starts_with("--region-route="))
            {
                const auto value = argument.substr(key.size() + 1);
                options.m_RegionRouteSource = std::filesystem::path{std::u8string(value.begin(), value.end())};
                options.m_RegionRoute = ReadRegionRoute(options.m_RegionRouteSource);
            }
            else if (argument.starts_with("--log=") || argument.starts_with("--save=") || argument.starts_with("--record=") ||
                argument.starts_with("--replay=") || argument.starts_with("--hud-capture=") ||
                argument.starts_with("--frame-capture=") || argument.starts_with("--timings=") ||
                argument.starts_with("--frame-times=") ||
                argument.starts_with("--walk-route=") || argument.starts_with("--walk-report="))
            {
                const auto value = argument.substr(key.size() + 1);
                if (value.empty())
                    throw std::runtime_error(std::string(key) + " needs a file path");
                std::filesystem::path path{std::u8string(value.begin(), value.end())};
                if (key == "--log")
                    options.m_LogFile = std::move(path);
                else if (key == "--save")
                    options.m_Gameplay.m_SaveFile = std::move(path);
                else if (key == "--record")
                    options.m_Gameplay.m_RecordFile = std::move(path);
                else if (key == "--replay")
                    options.m_Gameplay.m_ReplayFile = std::move(path);
                else if (key == "--hud-capture")
                    options.m_HudCapture = std::move(path);
                else if (key == "--frame-capture")
                    options.m_FrameCapture = std::move(path);
                else if (key == "--walk-route")
                    options.m_WalkSource = std::move(path);
                else if (key == "--walk-report")
                    options.m_WalkReport = std::move(path);
                else if (key == "--frame-times")
                    options.m_FrameTimes = std::move(path);
                else
                    options.m_Timings = std::move(path);
            }
            else if (key == "--capture-frames")
            {
                auto list = argument.substr(std::min(argument.size(), key.size() + 1));
                for (;;)
                {
                    auto comma = list.find(',');
                    auto item = list.substr(0, comma);
                    std::uint32_t frame{};
                    const auto parsed = std::from_chars(item.data(), item.data() + item.size(), frame);
                    if (parsed.ec != std::errc{} || parsed.ptr != item.data() + item.size() || !frame ||
                        options.m_CaptureFrames.size() >= 256 || !options.m_CaptureFrames.insert(frame).second)
                        throw std::runtime_error("--capture-frames needs up to 256 distinct positive frame numbers");
                    if (comma == std::string_view::npos) break;
                    list.remove_prefix(comma + 1);
                }
            }
            else if (argument.starts_with("--resolution="))
            {
                const auto value = argument.substr(key.size() + 1);
                if (!parseSize(value, options.m_Width, options.m_Height))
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
        if (!options.m_DeviceSource.empty())
        {
            if (!options.m_bRenderHidden || !options.m_Frames || options.m_bValidateOnly ||
                !options.m_WalkSource.empty() || !options.m_Gameplay.m_ReplayFile.empty())
                throw std::runtime_error("--device-route needs a bounded hidden run without replay or walk controls");
            options.m_DeviceSamples=ReadDeviceRoute(options.m_DeviceSource,options.m_Frames);
        }
        if (options.m_HudDpi && (!options.m_bRenderHidden || options.m_bValidateOnly ||
            options.m_RHI != RHIBackendType::D3D12))
            throw std::runtime_error("--ui-dpi requires a bounded hidden D3D12 run");
        if((options.m_bPlaySequence || options.m_SequenceFrame) &&
           (options.m_bValidateOnly || (options.m_SequenceFrame && options.m_bPlaySequence) ||
            !options.m_RegionRouteSource.empty() || !options.m_WalkSource.empty()))
            throw std::runtime_error("choose one sequence mode in a running scene without a route camera");
        if (options.m_bRenderHidden && options.m_Frames == 0)
            throw std::runtime_error("--render-hidden requires a finite frame count");
        if (!options.m_Resizes.empty() && (!options.m_bRenderHidden || options.m_RHI != RHIBackendType::D3D12 ||
            options.m_bValidateOnly || options.m_Resizes.back().m_AfterFrame >= options.m_Frames))
            throw std::runtime_error("--resize-at requires a bounded hidden D3D12 run covering every requested resize");
        if (options.m_bRequireRHIValidation && options.m_RHI != RHIBackendType::D3D12)
        {
            throw std::runtime_error("RHI validation requires D3D12");
        }
        if (!options.m_Gameplay.m_RecordFile.empty() && !options.m_Gameplay.m_ReplayFile.empty())
            throw std::runtime_error("--record and --replay are mutually exclusive");
        if (options.m_bUncapped)
        {
            if (options.m_bValidateOnly)
                throw std::runtime_error("--uncapped requires a running game");
            if (options.m_PresentHz != 0 || options.m_RenderHz != 0 || bLegacyPacing || !options.m_WalkSource.empty() ||
                !options.m_Gameplay.m_ReplayFile.empty() || seen.contains("--vsync-frame-latency"))
                throw std::runtime_error("--uncapped uses real simulation time and conflicts with --present-hz, --render-hz, "
                    "--pace-render, --walk-route, --replay, and --vsync-frame-latency");
        }
        if (options.m_PresentHz != 0)
        {
            if (options.m_RenderHz != 0 || bLegacyPacing || !options.m_WalkSource.empty())
                throw std::runtime_error("--present-hz uses real simulation time and conflicts with --render-hz, --pace-render, and --walk-route");
            if (options.m_MaxWindowFrameLatency != 0 && seen.contains("--vsync-frame-latency"))
                throw std::runtime_error("--present-hz conflicts with waitable VSync frame latency 1 or 2");
        }
        if (!options.m_WalkSource.empty())
        {
            if (options.m_bValidateOnly || !options.m_RegionRoute.empty() || !options.m_Gameplay.m_ReplayFile.empty())
                throw std::runtime_error("--walk-route requires a running game without --region-route or --replay");
            if (options.m_RenderHz != 0 && options.m_RenderHz != GameplayClock::SimulationsPerSecond)
                throw std::runtime_error("--walk-route runs one gameplay step per frame and requires --render-hz=60");
            options.m_RenderHz = GameplayClock::SimulationsPerSecond;
            options.m_WalkRoute = ReadWalkRoute(options.m_WalkSource);
            if (options.m_WalkReport.empty())
            {
                options.m_WalkReport = options.m_WalkSource;
                options.m_WalkReport += ".report.json";
            }
            const auto report = std::filesystem::weakly_canonical(Ant::Core::ToNativeIoPath(options.m_WalkReport));
            for (const auto& path : {options.m_WalkSource, options.m_Gameplay.m_SaveFile, options.m_Gameplay.m_RecordFile,
                                     options.m_Timings, options.m_FrameCapture, options.m_HudCapture})
                if (!path.empty() && report == std::filesystem::weakly_canonical(Ant::Core::ToNativeIoPath(path)))
                    throw std::runtime_error("walk route output must have its own file path");
        }
        else if (!options.m_WalkReport.empty())
            throw std::runtime_error("--walk-report requires --walk-route");
        if (bLegacyPacing)
        {
            if (options.m_RenderHz == 0)
                throw std::runtime_error("--pace-render requires --render-hz");
            options.m_PresentHz = options.m_RenderHz;
        }
        if (options.m_bValidateOnly && !options.m_HudCapture.empty())
            throw std::runtime_error("--hud-capture requires a running game");
        if (!options.m_FrameCapture.empty() && (options.m_bValidateOnly || options.m_RHI != RHIBackendType::D3D12))
            throw std::runtime_error("--frame-capture requires a rendered D3D12 frame");
        if (!options.m_CaptureFrames.empty() && (options.m_FrameCapture.empty() ||
            options.m_Frames < *options.m_CaptureFrames.rbegin()))
            throw std::runtime_error("--capture-frames requires --frame-capture and a sufficient --frames limit");
        if (options.m_bValidateOnly && !options.m_Timings.empty())
            throw std::runtime_error("--timings requires a running game");
        if (!options.m_FrameTimes.empty() && (options.m_bValidateOnly || options.m_RHI != RHIBackendType::D3D12))
            throw std::runtime_error("--frame-times requires a running D3D12 game");
        if (options.m_bValidateOnly && (options.m_bWaitRegions || !options.m_RegionRoute.empty()))
            throw std::runtime_error("region routes and waits require a running game");
        return options;
    }

    bool UseVSync(const Options& options)
    {
        return !options.m_bUncapped && options.m_Frames == 0 && options.m_RenderHz == 0 && options.m_PresentHz == 0 &&
            options.m_Gameplay.m_ReplayFile.empty();
    }

    std::filesystem::path FrameCapturePath(const Options& options, std::uint64_t frame)
    {
        auto path = options.m_FrameCapture;
        if (frame != std::max(1u, options.m_Frames))
        {
            auto filename = path.stem();
            filename += "-";
            filename += std::to_string(frame);
            filename += path.extension();
            path.replace_filename(filename);
        }
        return path;
    }

    void ValidateFrameTimesPath(const Options& options)
    {
        if (options.m_FrameTimes.empty())
            return;
        namespace fs = std::filesystem;
#if defined(_WIN32)
        if (options.m_FrameTimes.relative_path().native().find(L':') != std::wstring::npos ||
            options.m_FrameTimes.native().starts_with(LR"(\\.\)"))
            throw std::runtime_error("--frame-times needs a regular file path");
#endif
        const auto csv = Ant::Core::ToNativeIoPath(fs::weakly_canonical(fs::absolute(options.m_FrameTimes)));
        const auto check = [&](const fs::path& other) {
            if (other.empty()) return;
            const auto path = Ant::Core::ToNativeIoPath(fs::weakly_canonical(fs::absolute(other)));
#if defined(_WIN32)
            const bool same = CompareStringOrdinal(csv.c_str(), -1, path.c_str(), -1, TRUE) == CSTR_EQUAL;
#else
            const bool same = csv == path;
#endif
            std::error_code error;
            if (same || fs::equivalent(csv, path, error))
                throw std::runtime_error("--frame-times must have a separate file path from other runtime inputs and outputs");
        };
        for (const auto* path : {&options.m_LogFile, &options.m_Timings, &options.m_FrameCapture, &options.m_HudCapture,
                &options.m_Gameplay.m_SaveFile, &options.m_Gameplay.m_RecordFile, &options.m_Gameplay.m_ReplayFile,
                &options.m_WalkSource, &options.m_WalkReport, &options.m_RegionRouteSource, &options.m_RenderOverrides, &options.m_DeviceSource})
            check(*path);
        for (const auto frame : options.m_CaptureFrames)
            check(FrameCapturePath(options, frame));
    }

    RuntimeFrameTrace::Clock::time_point TraceNow(const RuntimeFrameTrace* trace)
    {
        return trace ? RuntimeFrameTrace::Clock::now() : RuntimeFrameTrace::Clock::time_point{};
    }

    void ValidateShader(const std::filesystem::path& root, const RuntimeManifest& manifest)
    {
        for (const auto& shader : manifest.m_Files)
        {
            if (!IsProjectShaderPackageFile(shader.m_Path)) continue;
            if (shader.m_Version != 1) throw std::runtime_error("incompatible staged project shader " + shader.m_Path);
            (void)ReadPackageFile(root, shader);
        }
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
        RuntimeListener(GameInstance& game, Options& options, const std::filesystem::path& root,
            const RuntimeManifest& manifest, RuntimeFrameTrace* trace)
            : m_Game(game), m_Options(options), m_Root(root), m_Manifest(manifest), m_Trace(trace)
        {
            if (!options.m_WalkRoute.empty()) m_Walk.emplace(game, options.m_WalkRoute, options.m_bWaitRegions);
            if (options.m_PresentHz != 0) m_Pacer.emplace(options.m_PresentHz);
            if (options.m_RHI == RHIBackendType::D3D12 && (!options.m_LogFile.empty() || !options.m_FrameTimes.empty()))
                m_PresentTelemetry.emplace(!options.m_LogFile.empty(), options.m_FrameTimes);
        }

        Ant::Status OnInit(Ant::Application::EngineLoop& loop) override
        {
            if (m_Options.m_RHI == RHIBackendType::D3D12 && !m_Options.m_bWaitRegions)
            {
                std::optional<Ant::Math::Vector3> location;
                if (!m_Options.m_RegionRoute.empty())
                    location = SampleRegionRoute(m_Options.m_RegionRoute, 1).m_Position;
                if (auto prefetch = m_Game.PrefetchRegions(location); !prefetch)
                    return Remember(std::move(prefetch));
            }
            Ant::Render::FirstLightRendererDesc renderer;
            renderer.m_Backend = m_Options.m_RHI;
            renderer.m_RenderSettings = m_Options.m_RenderSettings;
            renderer.m_World = &m_Game.GetWorld();
#if defined(_WIN32)
            if (m_Options.m_bPhysicsDebug || m_Options.m_bAnimationDebug)
            {
                if (m_Options.m_RHI != RHIBackendType::D3D12)
                    return Remember(Ant::Status::Failure("debug overlays require D3D12"));
                m_PhysicsPanel.emplace(m_Game,m_Options.m_bAnimationDebug);
                renderer.m_DebugUI = &m_PhysicsPanel->m_Ui;
            }
#endif
            renderer.m_ProjectShaderRoot = m_Root;
            renderer.m_bCaptureFrameReport = m_Options.m_bCaptureFrameReport;
            renderer.m_bDrawProjectOverlays = !m_Options.m_bPhotoMode;
            renderer.m_bCaptureFrameTiming = m_Trace != nullptr;
            renderer.m_bCaptureGpuDurations = m_Options.m_RHI == RHIBackendType::D3D12 && !m_Options.m_LogFile.empty();
            if (m_Pacer || !m_Options.m_FrameCapture.empty() || !m_Options.m_Gameplay.m_SaveFile.empty())
            {
                renderer.m_BeforePresent = [this]([[maybe_unused]] std::uint64_t frame,
                    [[maybe_unused]] Ant::RHI::IRHISwapChain& swapChain)
                {
#if defined(_WIN32)
                    if (!m_Options.m_FrameCapture.empty()) CaptureFrame(frame, swapChain);
                    if (m_bPresentationReady && m_Presentation.TakePhotoRequest() && !m_Options.m_Gameplay.m_SaveFile.empty() &&
                        m_Options.m_RHI == RHIBackendType::D3D12) CapturePhoto(swapChain);
#endif
                    if (m_Pacer) m_LastPacing = m_Pacer->Align();
                };
            }
            renderer.m_AssetManager = &m_Game.GetAssets();
            renderer.m_bEnableVSync = UseVSync(m_Options);
            renderer.m_bAllowWindowedTearing = m_Options.m_bUncapped;
            if (renderer.m_bEnableVSync && m_Options.m_RHI == RHIBackendType::D3D12)
                renderer.m_MaxWindowFrameLatency = m_Options.m_MaxWindowFrameLatency;
            renderer.m_bEnableDebugLayer = m_Options.m_bRequireRHIValidation;
            renderer.m_bRequireRHIValidation = m_Options.m_bRequireRHIValidation;
            auto started = TraceNow(m_Trace);
            const bool initialized = m_Renderer.Init(*loop.GetMainWindow(), renderer);
            if (m_Trace)
            {
                m_Trace->Phase("InitializeRenderer", started);
                if (initialized)
                    m_Trace->NoteDevice(m_Options.m_RHI == RHIBackendType::Null ? "null" : "d3d12",
                        m_Renderer.GetAdapterName(), m_Renderer.GetDriverVersion(),
                        m_Renderer.GetActiveWindowFrameLatency());
            }
            if (!initialized)
            {
                return Remember(Ant::Status::Failure(m_Renderer.GetInitializationError()));
            }
            m_Tearing = m_Renderer.GetPresentTearingStatus();
            m_ActiveWindowFrameLatency = m_Renderer.GetActiveWindowFrameLatency();
            ANT_LOG(LogPlayer, Display, "Region PSO async precache enabled={}",
                !m_Options.m_bWaitRegions && m_Renderer.SupportsAsyncRegionPipelinePrecache());
            if (!m_Options.m_LogFile.empty())
                ANT_LOG(LogPlayer, Display, "Present mode uncapped={} vsync={} presentHz={} windowFrameLatency={} "
                    "tearingRequested={} tearingSupported={} tearingActive={}", m_Options.m_bUncapped,
                    renderer.m_bEnableVSync, m_Options.m_PresentHz, m_ActiveWindowFrameLatency,
                    m_Options.m_bUncapped, m_Tearing.m_bSupported, m_Tearing.m_bActive);
            m_Renderer.SetScenePreview(m_Options.m_View, {});
#if defined(_WIN32)
            if (m_Game.GetGameplay())
            {
                started = TraceNow(m_Trace);
                if (auto status = m_Presentation.Initialize(m_Root, m_Manifest, loop.GetMainWindow(),
                    m_Options.m_HudDpi,!m_Options.m_DeviceSource.empty()); !status)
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

        void OnBeforeTick(Ant::Application::EngineLoop& loop) override
        {
            while (m_NextDeviceSample<m_Options.m_DeviceSamples.size() &&
                   m_Options.m_DeviceSamples[m_NextDeviceSample].m_Frame<=m_Frames.GetSummary().m_Presented+1)
                OnInput(loop,*loop.GetMainWindow(),m_Options.m_DeviceSamples[m_NextDeviceSample++].m_Event);
#if defined(_WIN32)
            if (m_NextResize < m_Options.m_Resizes.size() &&
                m_Frames.GetSummary().m_Presented >= m_Options.m_Resizes[m_NextResize].m_AfterFrame)
            {
                const auto& resize = m_Options.m_Resizes[m_NextResize++];
                const auto window = static_cast<HWND>(loop.GetMainWindow()->GetNativeHandle());
                RECT client{}, frame{};
                if (!window || IsWindowVisible(window) || !GetWindowRect(window,&frame) ||
                    !GetClientRect(window,&client) || !SetWindowPos(window,nullptr,0,0,
                        static_cast<int>(resize.m_Width) + (frame.right-frame.left) - client.right,
                        static_cast<int>(resize.m_Height) + (frame.bottom-frame.top) - client.bottom,
                        SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER))
                {
                    (void)Remember(Ant::Status::Failure("hidden resize could not change the player client area"));
                    loop.RequestExit();
                    return;
                }
            }
#endif
            using Clock = RuntimeFrameTrace::Clock;
            using Ant::RHI::FrameOpportunity;
            using namespace std::chrono;
            m_WindowWait = {};
            m_WindowWait.m_FrameStart = TraceNow(m_Trace);
            if (m_Renderer.GetActiveWindowFrameLatency() == 0)
                return;

            // A stalled or occluded surface falls through to normal Present, and window
            // messages can change its dimensions or exit the loop while waiting.
            constexpr auto MaxWait = milliseconds(100);
            const auto deadline = Clock::now() + MaxWait;
            for (;;)
            {
                const auto start = Clock::now();
                const auto remaining = std::max(milliseconds::zero(), ceil<milliseconds>(deadline - start));
                m_WindowWait.m_Result = m_Renderer.WaitForFrameOpportunity(static_cast<std::uint32_t>(remaining.count()));
                if (m_Trace && m_WindowWait.m_Result != FrameOpportunity::Unavailable &&
                    m_WindowWait.m_Result != FrameOpportunity::SurfaceUnavailable)
                    m_WindowWait.m_NativeWait += Clock::now() - start;
                if (m_WindowWait.m_Result != FrameOpportunity::WindowMessages)
                    break;
                ++m_WindowWait.m_MessageWakeups;
                loop.PumpPendingMessages();
                if (loop.IsExitRequested())
                    break;
                if (Clock::now() >= deadline)
                {
                    m_WindowWait.m_Result = FrameOpportunity::TimedOut;
                    break;
                }
            }
            m_WindowWait.m_WaitEnd = TraceNow(m_Trace);
        }

        Ant::Status Tick(Ant::Application::EngineLoop& loop, double deltaSeconds) override
        {
            RuntimeFrameTrace::Frame timing;
            timing.m_Start = TraceNow(m_Trace);
            timing.m_WindowWait = m_WindowWait;
            const auto sceneBefore = m_Trace ? m_Game.GetActiveScene() : Ant::Asset::AssetId{};
            if (auto status = m_Game.PumpStreaming(); !status)
                return Remember(std::move(status));
            std::optional<RegionRouteKey> regionView;
            if (!m_Options.m_RegionRoute.empty())
            {
                regionView = SampleRegionRoute(m_Options.m_RegionRoute, ++m_RegionRouteFrame);
                m_Game.SetRegionCamera(regionView->m_Position, regionView->m_Rotation, regionView->m_FieldOfView);
            }
            RegionTexturePreparation prepareTextures;
            RegionMeshPreparation prepareMeshes;
            RegionRenderPublication renderPublished;
            RegionPipelinePreparation preparePipelines;
            // Ready leases can share the initial scene upload. Never wait for them.
            // Incomplete leases continue through the normal bounded warmup after first present.
            if (m_Options.m_RHI == RHIBackendType::D3D12 && !m_Options.m_bWaitRegions &&
                m_Frames.GetSummary().m_Frames != 0)
            {
                m_Renderer.BeginStreamedTextureWarmup();
                prepareTextures = [this](auto textures) { return m_Renderer.WarmStreamedTextures(textures); };
                prepareMeshes = [this](auto meshes) { return m_Renderer.WarmStreamedMeshes(meshes); };
                renderPublished = [this](auto textures, auto meshes) noexcept {
                    m_Renderer.MarkStreamedMeshesPublished(meshes);
                    m_Renderer.MarkStreamedTexturesPublished(textures);
                };
                if (m_Renderer.SupportsAsyncRegionPipelinePrecache())
                    preparePipelines = [this](auto ticket, const auto& inputs) {
                        return m_Renderer.WarmStreamedPipelines(ticket, inputs);
                    };
            }
            auto regions = m_Game.PumpRegions(m_Options.m_bWaitRegions, prepareTextures, prepareMeshes,
                renderPublished, preparePipelines);
            if (prepareMeshes)
                m_Renderer.EndStreamedMeshWarmup();
            if (!regions)
                return Remember(std::move(regions));
            if (m_Trace)
            {
                timing.m_AfterStreaming = TraceNow(m_Trace);
                timing.m_Scene = m_Game.GetActiveScene();
                if (sceneBefore != timing.m_Scene)
                    m_Trace->Published(timing.m_Scene, timing.m_Start, m_Game.GetStreamStats());
                m_Trace->RegionStreaming(m_Game.DrainStreamEvents(), m_Game.GetActiveRegions());
            }
            if (m_Options.m_RenderHz != 0)
                deltaSeconds = 1.0 / m_Options.m_RenderHz;
            if (m_Walk)
                if (auto status = m_Walk->BeforeFrame(); !status) return Remember(std::move(status));
            if (m_Trace && m_Game.GetGameplay())
                timing.m_FirstStep=m_Game.GetGameplay()->GetSnapshot(false).m_Steps+1;
            auto status = m_Game.Tick(deltaSeconds);
            if (!status)
            {
                return Remember(std::move(status));
            }
            if (m_Walk)
                if (auto walked = m_Walk->AfterFrame(); !walked) return Remember(std::move(walked));
            if (regionView && (m_Game.GetGameplay() || regionView->m_Subject))
            {
                FocusRouteSubject(m_Game, *regionView);
                if (regionView->m_Subject && m_Options.m_bWaitRegions && !regionView->m_bSubjectResolved)
                    return Remember(Ant::Status::Failure("inspected actor is missing after region publication: " +
                        regionView->m_Subject->m_Actor.ToString()));
                m_Game.SetRegionCamera(regionView->m_Position, regionView->m_Rotation, regionView->m_FieldOfView);
            }
            timing.m_AfterGame = TraceNow(m_Trace);
            if (auto* gameplay = m_Game.GetGameplay())
            {
#if defined(_WIN32)
                if (auto presented = m_Presentation.Tick(*gameplay); !presented)
                    return Remember(std::move(presented));
                if (!m_Options.m_bPhotoMode)
                {
                    const auto image=m_Presentation.Surface();
                    m_Renderer.UpdateOverlay(image.m_Width,image.m_Height,image.m_Revision,image.m_Pixels);
                }
#endif
                if (m_Trace || m_Options.m_Frames == 0)
                {
                    const auto snapshot = gameplay->GetSnapshot(false);
                    if (m_Trace)
                    {
                        timing.m_bHasView = true;
                        timing.m_Yaw = snapshot.m_Yaw;
                        timing.m_Pitch = snapshot.m_Pitch;
                        timing.m_Position = snapshot.m_Position;
                        timing.m_GameplayStep = snapshot.m_Steps;
                        if (timing.m_FirstStep<=snapshot.m_Steps)
                            timing.m_Controls=gameplay->GetLastActions();
                        const auto events=gameplay->GetEvents();
                        const auto retained=events.first(std::min<std::size_t>(events.size(),24));
                        timing.m_GameplayEvents.assign(retained.begin(),retained.end());
                        timing.m_DiscardedEvents=events.size()-retained.size();
                        timing.m_LiveMovementSteps = snapshot.m_LiveMovementSteps;
                        timing.m_LiveLookSteps = snapshot.m_LiveLookSteps;
                    }
                    if (m_Options.m_Frames == 0 && snapshot.m_bReplayFinished)
                    {
                        if (!m_Options.m_LogFile.empty()) ANT_LOG(LogPlayer, Display, "Replay complete, requesting exit");
                        loop.RequestExit();
                    }
                }
            }
            if (m_Trace)
            {
                if (regionView)
                {
                    timing.m_Position = regionView->m_Position;
                    timing.m_bRouteView = true;
                    if (regionView->m_Subject)
                    {
                        timing.m_Subject = regionView->m_Subject->m_Actor.ToString();
                        timing.m_bSubjectResolved = regionView->m_bSubjectResolved;
                    }
                    if (regionView->m_Rotation)
                    {
                        const auto axis = regionView->m_Rotation->RotateVector(Ant::Math::Vector3::UpVector());
                        timing.m_Yaw = std::atan2(axis.Y(), axis.X()) * 180.0 / std::numbers::pi;
                        timing.m_Pitch = std::atan2(axis.Z(), std::hypot(axis.X(), axis.Y())) * 180.0 / std::numbers::pi;
                        timing.m_bHasView = true;
                    }
                }
                timing.m_AfterPresentation = TraceNow(m_Trace);
                timing.m_bScenePending = m_Game.HasPendingScene();
            }
            m_LastPacing.reset();
            Ant::Render::RenderFrameResult frame;
            if(m_Options.m_Sequence && m_Game.GetActiveScene()==m_Manifest.m_StartupScene)
            {
                const auto& clip=*m_Options.m_Sequence;
                const double position=m_Options.m_SequenceFrame?double(*m_Options.m_SequenceFrame):
                    clip.PlaybackFrame(m_SequenceSeconds,m_Options.m_bLoopSequence);
                if(auto applied=m_Renderer.SetSequenceFrame(clip,position);!applied) return Remember(std::move(applied));
                m_SequenceSeconds+=deltaSeconds;
            }
            else if(m_Options.m_Sequence)
            {
                m_SequenceSeconds=0;
                m_Renderer.ClearSequenceFrame();
            }
            m_EnvironmentTime += deltaSeconds;
            m_Renderer.SetWorldTimeSeconds(m_EnvironmentTime);
            status = Remember(m_Frames.Tick(m_Renderer, m_Trace || m_PresentTelemetry ? &frame : nullptr));
            if (m_PresentTelemetry)
            {
                if (!frame.m_PresentReturn)
                    m_PresentTelemetry->ResetContinuity();
                else if (status)
                {
                    status = Remember(m_PresentTelemetry->Present(frame.m_FrameNumber, *frame.m_PresentReturn));
                    LogPresentCadence();
                }
            }
            if (status && !m_Options.m_LogFile.empty())
            {
                LogStall(frame);
                if (const auto* stats = m_Renderer.GetLastSceneRenderStats())
                {
                    const auto& local = stats->m_LocalLights;
                    if (m_LoggedLightSet != local.m_DirectMembershipDigest)
                    {
                        m_LoggedLightSet = local.m_DirectMembershipDigest;
                        const auto& gi = stats->m_DiffuseGI;
                        ANT_LOG(LogPlayer, Display, "Local lights changed presented={} regions={} authored={} extra={} direct={} gi={} "
                            "membership={} giAdded={} giRemoved={} probeHistoriesDiscarded={}",
                            m_Frames.GetSummary().m_Presented, m_Game.GetActiveRegions().size(), local.m_ActiveAuthored,
                            local.m_ActiveOptions, local.m_DirectSubmitted, gi.m_LocalLightCount,
                            local.m_DirectMembershipDigest, gi.m_AddedLocalLights, gi.m_RemovedLocalLights,
                            gi.m_ProbeHistoriesDiscarded);
                    }
                }
                const auto now = RuntimeFrameTrace::Clock::now();
                if (now >= m_NextLogSample)
                {
                    m_NextLogSample = now + std::chrono::seconds(5);
                    if (const auto* gameplay = m_Game.GetGameplay())
                    {
                        const auto sample = gameplay->GetSnapshot(false);
                        ANT_LOG(LogPlayer, Display, "Presented={} fixedStep={} scene={} regions={} feet=({},{},{}) yawDeg={} pitchDeg={}",
                            m_Frames.GetSummary().m_Presented, sample.m_Steps, m_Game.GetActiveScene().ToString(),
                            m_Game.GetActiveRegions().size(), sample.m_Position.X(), sample.m_Position.Y(), sample.m_Position.Z(),
                            sample.m_Yaw, sample.m_Pitch);
                    }
                }
            }
            if (status && m_Pacer && !m_LastPacing)
                m_LastPacing = m_Pacer->Align(); // A suspended surface has no Present callback.
            if (m_Trace)
            {
                timing.m_Pacing = m_LastPacing;
                m_Trace->Present(timing, frame, m_Renderer.GetLastSceneRenderStats(),
                    m_Renderer.GetVirtualRenderingStats(), m_Renderer.GetLastSceneSyncStats());
                if (frame.m_bPresented) m_Trace->SampleStreamingHealth(m_Game);
                m_Trace->CompleteGpu(frame.m_Timing.m_GPU);
            }
            if (m_Walk && m_Walk->IsComplete()) loop.RequestExit();
            return status;
        }

        void OnExit(Ant::Application::EngineLoop&) override
        {
            if (m_PresentTelemetry)
            {
                LogPresentCadence(true);
                (void)Remember(m_PresentTelemetry->CloseCsv());
            }
            if (m_Trace)
            {
                m_AppliedResizes = m_Renderer.GetAppliedResizeCount();
                m_SuspendedFrames = m_Renderer.GetSuspendedFrameCount();
                try
                {
                    m_Trace->SampleStreamingHealth(m_Game, true);
                    const auto tail = m_Renderer.FlushGpuTimings();
                    m_Trace->CompleteGpu(tail);
                }
                catch (const std::exception& exception)
                {
                    (void)Remember(Ant::Status::Failure(exception.what()));
                }
            }
#if defined(_WIN32)
            if (!m_Options.m_FrameCapture.empty() && (!m_bFrameCaptured || m_ScheduledCaptures != m_Options.m_CaptureFrames.size()))
                (void)Remember(Ant::Status::Failure("requested D3D12 frame was not captured"));
            if (m_bPresentationReady && !m_Options.m_HudCapture.empty())
                (void)Remember(m_Presentation.WriteCapture(m_Options.m_HudCapture));
#endif
            (void)Remember(m_Game.EndPlay());
#if defined(_WIN32)
            FinishPhoto();
            m_Presentation.Shutdown();
#endif
            if (m_Options.m_bCaptureFrameReport && !m_Renderer.GetLastFrameReport().empty())
                std::cout << "AntRenderFrameReport " << m_Renderer.GetLastFrameReport() << '\n';
            (void)Remember(m_Renderer.Shutdown());
        }

        void OnWindowResize(Ant::Application::EngineLoop&, Ant::Application::IWindow&,
            std::uint32_t width, std::uint32_t height) override
        {
            if (!m_Options.m_LogFile.empty())
                ANT_LOG(LogPlayer, Display, "Window size={}x{} presented={}", width, height, m_Frames.GetSummary().m_Presented);
            if (m_Trace)
                m_Trace->Resize(width, height);
            m_LastLoggedReturn.reset();
            if (m_PresentTelemetry && (width == 0 || height == 0))
                m_PresentTelemetry->ResetContinuity();
            m_Renderer.Resize(width, height);
        }

        bool OnInput(Ant::Application::EngineLoop&, Ant::Application::IWindow&,
            const Ant::Application::InputEvent& event) override
        {
            if (!m_Options.m_LogFile.empty() && event.m_Type == Ant::Application::InputEventType::KeyDown &&
                !event.m_Key.m_bIsRepeat && (event.m_Key.m_KeyCode == 'W' || event.m_Key.m_KeyCode == 'A' ||
                event.m_Key.m_KeyCode == 'S' || event.m_Key.m_KeyCode == 'D' || event.m_Key.m_KeyCode == 'E' ||
                event.m_Key.m_KeyCode == 0x75))
            {
                ANT_LOG(LogPlayer, Display, "Gameplay input key={} presented={}", event.m_Key.m_KeyCode,
                    m_Frames.GetSummary().m_Presented);
            }
            auto& rendering = m_Options.m_RenderSettings;
            if (event.m_Type == Ant::Application::InputEventType::KeyDown && event.m_Key.m_KeyCode == 0x75 &&
                !event.m_Key.m_bIsRepeat && !rendering.m_Presets.empty())
            {
                rendering.NextPreset();
                m_Renderer.SetSceneLighting(rendering.m_Lighting);
                if (!m_Options.m_LogFile.empty())
                    ANT_LOG(LogPlayer, Display, "Lighting preset={} exposureEV={} presented={}", rendering.m_ActivePreset,
                        rendering.m_Lighting.m_ExposureEV, m_Frames.GetSummary().m_Presented);
                if (m_Trace) m_Trace->LightingPreset(rendering.m_ActivePreset);
                return true;
            }
            auto* gameplay = m_Game.GetGameplay();
            const auto dispatched = TraceNow(m_Trace);
            GameplayInputFeedback feedback = GameplayInputFeedback::None;
            const bool handled = gameplay && !m_Walk && gameplay->HandleInput(event, m_Trace ? &feedback : nullptr);
            if (m_Trace && gameplay)
            {
                m_Trace->Input(event, handled, gameplay->IsPaused());
                if (feedback != GameplayInputFeedback::None && m_Options.m_RegionRoute.empty())
                    m_Trace->LiveInput(event, feedback, dispatched, m_Game.GetActiveScene(), gameplay->GetSnapshot(false));
            }
            return handled;
        }

        [[nodiscard]] const std::string& GetError() const noexcept { return m_Error; }

        Ant::Application::CloseDecision OnCloseRequested(Ant::Application::EngineLoop&, Ant::Application::IWindow&,
            Ant::Application::CloseRequestId, Ant::Application::CloseReason reason) override
        {
            using Ant::Application::CloseReason;
            const char* name = reason == CloseReason::WindowClose ? "window-close" :
                reason == CloseReason::MaxFrames ? "frame-limit" :
                reason == CloseReason::FatalShutdown ? "fatal-shutdown" : "engine-close";
            if (!m_Options.m_LogFile.empty())
                ANT_LOG(LogPlayer, Display, "Close request reason={} presented={}", name, m_Frames.GetSummary().m_Presented);
            return Ant::Application::CloseDecision::Allow;
        }
        [[nodiscard]] std::uint64_t GetAppliedResizes() const noexcept { return m_AppliedResizes; }
        [[nodiscard]] std::uint64_t GetSuspendedFrames() const noexcept { return m_SuspendedFrames; }
        [[nodiscard]] bool IsWalkComplete() const noexcept { return !m_Walk || m_Walk->IsComplete(); }
        [[nodiscard]] Value DescribeWalk(std::string_view error) const { return m_Walk ? m_Walk->Describe(error) : Value::Null(); }
        [[nodiscard]] const Ant::Render::RenderSmokeSummary& GetFrameSummary() const noexcept
        {
            return m_Frames.GetSummary();
        }

        [[nodiscard]] Value DescribePresentMode() const
        {
            return Value::FromObject({
                {"uncapped", Value::FromBool(m_Options.m_bUncapped)}, {"vsync", Value::FromBool(UseVSync(m_Options))},
                {"presentHz", Value::FromUInt64(m_Options.m_PresentHz)},
                {"windowFrameLatency", Value::FromUInt64(m_ActiveWindowFrameLatency)},
                {"tearingRequested", Value::FromBool(m_Options.m_bUncapped)},
                {"tearingSupported", Value::FromBool(m_Tearing.m_bSupported)},
                {"tearingActive", Value::FromBool(m_Tearing.m_bActive)},
            });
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
        void LogStall(const Ant::Render::RenderFrameResult& frame)
        {
            const auto previous = m_LastLoggedReturn;
            m_LastLoggedReturn = frame.m_PresentReturn;
            if (!previous || !frame.m_PresentReturn || m_Options.m_RHI != RHIBackendType::D3D12 ||
                !m_Options.m_FrameCapture.empty()) return;
            const auto now = *frame.m_PresentReturn;
            const double interval = std::chrono::duration<double, std::milli>(now - *previous).count();
            // A deliberately slow target, suspension or a capture is not a
            // scheduling stall. Debounce logging so a slow sink cannot cascade.
            const double expected = m_Options.m_PresentHz ? 1000.0 / m_Options.m_PresentHz : 0.0;
            if (interval < std::max(50.0, expected * 1.8) || now < m_NextStallLog) return;
            m_NextStallLog = now + std::chrono::seconds(1);
            const auto& timing = frame.m_Timing;
            const auto& queue = timing.m_RecordingResources;
            const auto memory = m_Renderer.QueryVideoMemoryUsage();
            const auto target = queue.m_AcquireWaitFence;
            double gpuMs = 0, passMs = 0;
            std::string_view passName = "none";
            std::uint64_t gpuFrame = 0;
            for (const auto& gpu : timing.m_GPU)
            {
                // A fence can also signal non-frame work. Never substitute
                // a different frame just because its timestamps are ready.
                if (!target || gpu.m_FenceValue != target) continue;
                gpuFrame = gpu.m_FrameNumber;
                for (const auto& sample : gpu.m_Ranges)
                {
                    if (sample.m_Name == "Frame") gpuMs = sample.m_Milliseconds;
                    else if (sample.m_Milliseconds > passMs)
                    {
                        passName = sample.m_Name;
                        passMs = sample.m_Milliseconds;
                    }
                }
                break;
            }
            ANT_LOG(LogPlayer, Display, "Frame stall frame={} intervalMs={:.3f} recordMs={:.3f} submitMs={:.3f} "
                "presentMs={:.3f} waitMs={:.3f} waitFence={} completedBefore={} gpuFrame={} gpuMs={:.3f} "
                "pass={} passMs={:.3f} localBytes={} budgetBytes={} nonLocalBytes={} uploads={} regions={}",
                frame.m_FrameNumber, interval, timing.m_RecordMilliseconds, timing.m_SubmitMilliseconds,
                timing.m_PresentMilliseconds, timing.m_WaitMilliseconds, target, queue.m_CompletedBeforeAcquire,
                gpuFrame, gpuMs, passName, passMs, memory.m_LocalBytes, memory.m_LocalBudgetBytes,
                memory.m_NonLocalBytes, queue.m_UploadBytes, m_Game.GetActiveRegions().size());
        }

        void LogPresentCadence(bool final = false)
        {
            if (const auto sample = m_PresentTelemetry->TakeCadence(final))
                ANT_LOG(LogPlayer, Display, "Present cadence frames={} fps={:.2f} p50Ms={:.3f} p95Ms={:.3f} "
                    "p99Ms={:.3f} maxMs={:.3f} over33ms={}", sample->m_Frames, sample->m_Fps,
                    sample->m_P50Milliseconds, sample->m_P95Milliseconds, sample->m_P99Milliseconds,
                    sample->m_MaxMilliseconds, sample->m_Over33Milliseconds);
        }
#if defined(_WIN32)
        void FinishPhoto()
        {
            if (!m_Photo.valid()) return;
            try { m_Photo.get(); }
            catch (const std::exception& ex)
            {
                ANT_LOG(LogPlayer, Warning, "Photo write failed: {}", ex.what());
            }
        }

        void CapturePhoto(Ant::RHI::IRHISwapChain& swapChain)
        {
            // Read only this game's rendered colour buffer. Scripts cannot
            // specify a path and the asynchronous writer owns the pixel copy.
            try
            {
                FinishPhoto();
                const auto directory = m_Options.m_Gameplay.m_SaveFile.parent_path() / "Photos";
                const auto name = "Alder-" + Ant::Guid::NewGuid().ToString() + ".bmp";
                auto shot = Ant::D3D12::ReadbackBackBufferPixels(swapChain);
                m_Photo = std::async(std::launch::async, [shot = std::move(shot), directory, name]() {
                    const auto width = shot.m_Width, height = shot.m_Height;
                    const auto bytes = 4ull * width * height;
                    if (!width || !height || width > shot.m_RowPitchInBytes / 4 ||
                        shot.m_RowPitchInBytes > shot.m_Pixels.size() / height || bytes > UINT32_MAX - 54u)
                        throw std::runtime_error("invalid player photo dimensions");
                    std::filesystem::create_directories(Ant::Core::ToNativeIoPath(directory));
                    const auto path = Ant::Core::ToNativeIoPath(directory / name);
                    BITMAPFILEHEADER header{};
                    BITMAPINFOHEADER info{};
                    header.bfType = 0x4d42;
                    header.bfOffBits = sizeof(header) + sizeof(info);
                    header.bfSize = header.bfOffBits + static_cast<DWORD>(bytes);
                    info.biSize = sizeof(info);
                    info.biWidth = static_cast<LONG>(width);
                    info.biHeight = -static_cast<LONG>(height);
                    info.biBitCount = 32;
                    info.biPlanes = 1;
                    info.biCompression = BI_RGB;
                    info.biSizeImage = static_cast<DWORD>(bytes);
                    const HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                        FILE_ATTRIBUTE_NORMAL, nullptr);
                    if (file == INVALID_HANDLE_VALUE) throw std::runtime_error("cannot create a new album file");
                    const auto write = [file](const void* data, DWORD size) {
                        DWORD sent = 0;
                        return WriteFile(file, data, size, &sent, nullptr) && sent == size;
                    };
                    bool ok = write(&header, sizeof(header)) && write(&info, sizeof(info));
                    for (std::uint32_t row = 0; ok && row < height; ++row)
                        ok = write(shot.m_Pixels.data() + static_cast<std::size_t>(row) * shot.m_RowPitchInBytes, 4u * width);
                    if (!CloseHandle(file) || !ok) throw std::runtime_error("incomplete album image");
                    ANT_LOG(LogPlayer, Display, "Photo saved {} {}x{}", name, width, height);
                });
            }
            catch (const std::exception& ex)
            {
                ANT_LOG(LogPlayer, Warning, "Player photo unavailable: {}", ex.what());
            }
        }

        void CaptureFrame(std::uint64_t frame, Ant::RHI::IRHISwapChain& swapChain)
        {
            const bool last = frame == std::max(1u, m_Options.m_Frames);
            const bool requested = frame <= UINT32_MAX && m_Options.m_CaptureFrames.contains(static_cast<std::uint32_t>(frame));
            if (!last && !requested) return;
            const auto path = FrameCapturePath(m_Options, frame);
            const auto image = Ant::D3D12::ReadbackBackBufferPixels(swapChain);
            (void)Ant::Program::WriteBgra8Ppm(path, image);
            if (last) m_bFrameCaptured = true;
            if (requested) ++m_ScheduledCaptures;
        }
#endif

        Ant::Status Remember(Ant::Status status)
        {
            if (!status && m_Error.empty())
            {
                m_Error = status.GetError();
                if (!m_Options.m_LogFile.empty())
                    ANT_LOG(LogPlayer, Error, "Runtime failure presented={} error={}", m_Frames.GetSummary().m_Presented, m_Error);
            }
            return status;
        }

        GameInstance& m_Game;
        Options& m_Options;
        const std::filesystem::path& m_Root;
        const RuntimeManifest& m_Manifest;
        RuntimeFrameTrace* m_Trace;
        std::optional<RuntimeWalkRoute> m_Walk;
        std::optional<RuntimeFramePacer> m_Pacer;
        std::optional<RuntimePresentTelemetry> m_PresentTelemetry;
        std::optional<RuntimeFrameTrace::Clock::time_point> m_LastLoggedReturn;
        RuntimeFrameTrace::Clock::time_point m_NextStallLog{};
        std::optional<FramePacingSample> m_LastPacing;
        RuntimeFrameTrace::Clock::time_point m_NextLogSample{};
        std::optional<std::uint64_t> m_LoggedLightSet;
        RuntimeFrameTrace::WindowFrameWait m_WindowWait;
        std::uint64_t m_AppliedResizes = 0;
        std::size_t m_NextResize = 0, m_NextDeviceSample = 0;
        std::uint32_t m_RegionRouteFrame = 0;
        std::uint64_t m_SuspendedFrames = 0;
        std::uint32_t m_ActiveWindowFrameLatency = 0;
        Ant::RHI::PresentTearingStatus m_Tearing;
#if defined(_WIN32)
        RuntimePresentation m_Presentation;
        std::optional<RuntimePhysicsPanel> m_PhysicsPanel;
        std::future<void> m_Photo;
        bool m_bFrameCaptured = false;
        std::size_t m_ScheduledCaptures = 0;
        bool m_bPresentationReady = false;
#endif
        Ant::Render::FirstLightRenderer m_Renderer;
        double m_EnvironmentTime = 0;
        double m_SequenceSeconds = 0;
        Ant::Render::RenderSmokeTracker m_Frames;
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
        const auto xyz = [](const auto& v) {
            return Value::FromArray({Value::FromDouble(v.X()), Value::FromDouble(v.Y()), Value::FromDouble(v.Z())});
        };
        Value::Array bodies;
        for (const auto& body : gameplay.GetPhysicsBodies())
        {
            const auto& q = body.m_Rotation;
            bodies.push_back(Value::FromObject({
                {"id", Value::FromString(body.m_Id.ToString())}, {"position", xyz(body.m_Position)},
                {"velocity", xyz(body.m_LinearVelocity)}, {"rotation", Value::FromArray({
                    Value::FromDouble(q.X()), Value::FromDouble(q.Y()), Value::FromDouble(q.Z()), Value::FromDouble(q.W())})},
                {"sleeping", Value::FromBool(body.m_bSleeping)}, {"kinematic", Value::FromBool(body.m_bKinematic)},
                {"resident", Value::FromBool(body.m_bResident)}
            }));
        }
        const auto animation=gameplay.GetAnimationSummary();
        const auto spatial = gameplay.GetQueries().GetStatistics();
        const auto step = gameplay.GetLastStepObservation();
        const auto hostPath = gameplay.GetManagedHostPath().generic_u8string();
        const auto dotnetRoot = gameplay.GetManagedDotnetRoot().generic_u8string();
        return Value::FromObject({
            { "fixedSteps", Value::FromUInt64(snapshot.m_Steps) },
            { "animation", Value::FromObject({
                {"activeSkins",Value::FromUInt64(animation.m_Active)}, {"joints",Value::FromUInt64(animation.m_Joints)},
                {"samples",Value::FromUInt64(animation.m_PoseSamples)}, {"skipped",Value::FromUInt64(animation.m_Skipped)},
                {"totalSampleMs",Value::FromDouble(animation.m_SampleMilliseconds)},
                {"feetAdjusted",Value::FromUInt64(animation.m_Contacts)}, {"maxCorrectionMeters",Value::FromDouble(animation.m_MaxCorrection)},
                {"markers",Value::FromUInt64(animation.m_Markers)}, {"resumed",Value::FromUInt64(animation.m_Resumed)}
            }) },
            { "physics", Value::FromObject({
                {"bodies", Value::FromArray(std::move(bodies))},
                {"velocity", xyz(step.m_Velocity)}, {"supportDelta", xyz(step.m_SupportDelta)},
                {"grounded", Value::FromBool(step.m_bGrounded)},
                {"indexBuilds", Value::FromUInt64(spatial.m_IndexBuilds)},
                {"indexedQueries", Value::FromUInt64(spatial.m_IndexedQueries)},
                {"shapesTested", Value::FromUInt64(spatial.m_VisitedShapes)}
            }) },
            { "discardedEvents", Value::FromUInt64(gameplay.GetDiscardedEventCount()) },
            { "scene", Value::FromString(snapshot.m_Scene) },
            { "position", Value::FromArray({ Value::FromDouble(p.X()), Value::FromDouble(p.Y()), Value::FromDouble(p.Z()) }) },
            { "cameraPosition", xyz(snapshot.m_CameraPosition) },
            { "heading", Value::FromDouble(snapshot.m_Heading) },
            { "grounded", Value::FromBool(snapshot.m_bGrounded) },
            { "yaw", Value::FromDouble(snapshot.m_Yaw) },
            { "pitch", Value::FromDouble(snapshot.m_Pitch) },
            { "volume", Value::FromDouble(gameplay.GetVolume()) },
            { "controls",Value::FromObject({
                {"forward",Value::FromString(gameplay.GetBindingName(GameplayBinding::Forward))},
                {"interact",Value::FromString(gameplay.GetBindingName(GameplayBinding::Interact))},
                {"menuSection",Value::FromUInt64(gameplay.GetMenu().m_Section)},
                {"menuFocus",Value::FromUInt64(gameplay.GetMenu().m_Selected)},
                {"paused",Value::FromBool(gameplay.IsPaused())}
            }) },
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
        bool success, const std::string& error, Value presentation = Value::Null(), Value presentMode = Value::Null())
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
            { "pendingAssetReleases", Value::FromUInt64(streaming.m_RetiringAssets) },
            { "readyJobs", Value::FromUInt64(streaming.m_ResidentAssets) },
            { "leasedJobs", Value::FromUInt64(streaming.m_LeasedJobs) },
            { "queuedJobs", Value::FromUInt64(streaming.m_QueuedJobs) },
            { "inFlightJobs", Value::FromUInt64(streaming.m_InFlightJobs) },
            { "canceledInFlightJobs", Value::FromUInt64(streaming.m_CanceledInFlightJobs) },
            { "failedJobs", Value::FromUInt64(streaming.m_FailedJobs) },
            { "activeTickets", Value::FromUInt64(streaming.m_ActiveTickets) },
            { "payloadBytes", Value::FromUInt64(streaming.m_PayloadBytes) },
            { "payloadReads", Value::FromUInt64(streaming.m_PayloadReads) },
            { "coalesced", Value::FromUInt64(streaming.m_Coalesced) },
            { "canceled", Value::FromUInt64(streaming.m_Canceled) },
            { "decodeMicroseconds", Value::FromUInt64(streaming.m_DecodeMicroseconds) },
            { "skinGIPreparedMeshes", Value::FromUInt64(streaming.m_SkinGIPreparedMeshes) },
            { "skinGIPrepareMicroseconds", Value::FromUInt64(streaming.m_SkinGIPrepareMicroseconds) },
            { "droppedEvents", Value::FromUInt64(streaming.m_DroppedEvents) },
        }));
        const auto& regionStats = game.GetRegionStats();
        Value::Array activeRegions;
        for (const auto id : game.GetActiveRegions()) activeRegions.push_back(Value::FromString(id.ToString()));
        output.emplace("additiveRegions", Value::FromObject({
            { "active", Value::FromArray(std::move(activeRegions)) },
            { "activations", Value::FromUInt64(regionStats.m_Activations) },
            { "unloads", Value::FromUInt64(regionStats.m_Unloads) },
            { "cancellations", Value::FromUInt64(regionStats.m_Cancellations) },
            { "failures", Value::FromUInt64(regionStats.m_Failures) },
            { "peakActive", Value::FromUInt64(regionStats.m_PeakActive) },
            { "lastError", Value::FromString(regionStats.m_LastError) },
        }));
        if (const auto* gameplay = game.GetGameplay())
            output.emplace("gameplay", DescribeGameplay(*gameplay));
        if (!presentation.IsNull())
            output.emplace("presentation", std::move(presentation));
        if (!success)
        {
            output.emplace("error", Value::FromString(error));
        }
        if (!validateOnly)
            output.emplace("presentMode", std::move(presentMode));
        return Value::FromObject(std::move(output));
    }

    int Run(Options options, RuntimeFrameTrace* trace)
    {
        auto started = TraceNow(trace);
        const auto executable = GetExecutablePath();
        const auto root = executable.parent_path();
        const auto manifest = ReadRuntimePackage(root);
        if(options.m_SequenceFrame || options.m_bPlaySequence)
        {
            const auto id=manifest.m_StartupScene.m_Guid;
            const auto entry=std::ranges::find(manifest.m_Files,Ant::Render::SequenceFile(id,true),&RuntimeFile::m_Path);
            if(entry==manifest.m_Files.end() || entry->m_Version!=1)
                throw std::runtime_error("No supported sequence for this startup level");
            options.m_Sequence=Ant::Render::LevelSequence::Parse(ReadPackageFile(root,*entry),id);
            if(options.m_SequenceFrame && *options.m_SequenceFrame>options.m_Sequence->m_LastFrame)
                throw std::runtime_error("Requested frame exceeds the end of the sequence");
        }
        if (!options.m_LogFile.empty())
            ANT_LOG(LogPlayer, Display, "Package executableSHA256={} startupScene={} resolution={}x{} backend={}",
                manifest.m_Executable.m_Sha256, manifest.m_StartupScene.ToString(), options.m_Width, options.m_Height,
                options.m_RHI == RHIBackendType::D3D12 ? "D3D12" : "Null");
        const auto config = std::ranges::find(manifest.m_Files, Ant::Render::PackagedRenderConfig, &RuntimeFile::m_Path);
        if (config != manifest.m_Files.end())
        {
            if (config->m_Version != 1) throw std::runtime_error("unsupported packaged rendering config version");
            options.m_RenderSettings = Ant::Render::ParseProjectRenderSettings(ReadPackageFile(root, *config), config->m_Path);
        }
        if (!options.m_RenderOverrides.empty())
        {
            auto bytes = Ant::Asset::ReadAssetSourceFile(Ant::Core::ToNativeIoPath(options.m_RenderOverrides));
            if (!bytes) throw std::runtime_error(bytes.GetError());
            options.m_RenderSettings = Ant::Render::ParseProjectRenderSettings(bytes.GetValue(),
                options.m_RenderOverrides.string(), std::move(options.m_RenderSettings));
        }
        if (options.m_ScreenAntialiasing)
            options.m_RenderSettings.m_ScreenAntialiasing = *options.m_ScreenAntialiasing;
        auto& lighting = options.m_RenderSettings.m_Lighting;
        auto& streaming = options.m_RenderSettings.m_Virtual;
        if (!options.m_Preset.empty()) options.m_RenderSettings.SelectPreset(options.m_Preset);
        if (trace && !options.m_RenderSettings.m_ActivePreset.empty()) trace->LightingPreset(options.m_RenderSettings.m_ActivePreset);
        if (!options.m_LogFile.empty() && !options.m_RenderSettings.m_ActivePreset.empty())
            ANT_LOG(LogPlayer, Display, "Lighting preset={} exposureEV={} presented=0",
                options.m_RenderSettings.m_ActivePreset, lighting.m_ExposureEV);
        if (options.m_DiffuseGI) lighting.m_bEnableDiffuseGI = *options.m_DiffuseGI;
        if (options.m_GISecondBounce) lighting.m_bEnableDiffuseGISecondBounce = *options.m_GISecondBounce;
        if (options.m_bDisableDiffuseGISkyVisibility) lighting.m_bEnableDiffuseGISkyVisibility = false;
        if (options.m_GIDynamicReference)
        {
            lighting.m_DiffuseGISkinProxyCell = *options.m_GIDynamicReference ? 0.0f : 0.025f;
            lighting.m_DiffuseGISkinUpdateInterval = *options.m_GIDynamicReference ? 1 : 3;
        }
        if (options.m_VirtualShadowMaps) lighting.m_bEnableVirtualShadowMaps = *options.m_VirtualShadowMaps;
        if (options.m_VirtualTextures) streaming.m_bEnableVirtualTexture = *options.m_VirtualTextures;
        if (options.m_VirtualGeometry) streaming.m_bEnableVirtualGeometry = *options.m_VirtualGeometry;
        if (trace)
        {
            trace->Phase("ReadRuntimePackage", started);
            trace->Configure(root, manifest, {options.m_Width, options.m_Height, options.m_RenderHz,
                UseVSync(options), options.m_PresentHz, !options.m_Gameplay.m_ReplayFile.empty(),
                options.m_bRequireRHIValidation, !options.m_FrameCapture.empty(),
                lighting.m_bEnableDiffuseGI, streaming.m_bEnableVirtualTexture,
                lighting.m_bEnableVirtualShadowMaps, streaming.m_bEnableVirtualGeometry,
                lighting.m_DiffuseGIProbeSpacing, lighting.m_DiffuseGIProbesPerFrame,
                lighting.m_VirtualShadowPhysicalPages, lighting.m_VirtualShadowUpdatesPerFrame, streaming,
                options.m_bCaptureFrameReport, options.m_MaxWindowFrameLatency});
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
        const auto skinGICell = !options.m_bValidateOnly && lighting.m_bEnableDiffuseGI && options.m_RHI != RHIBackendType::Null
            ? std::optional{lighting.m_DiffuseGISkinProxyCell} : std::nullopt;
        // Keep CPU headroom for gameplay, GPU submission and the GI refit pool.
        // Large texture/mesh decodes have very different costs even within one lease.
        const unsigned assetWorkers = options.m_RHI == RHIBackendType::D3D12 && !options.m_bValidateOnly ?
            std::clamp(std::thread::hardware_concurrency() / 2u, 2u, 8u) : 2u;
        GameInstance game(root, manifest, options.m_bValidateOnly, assetWorkers, skinGICell);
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
            !options.m_HudCapture.empty() || !options.m_WalkRoute.empty()))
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
        loopDesc.m_MainWindowDesc.m_bShowImmediately = !options.m_bRenderHidden;
        loopDesc.m_MainWindowDesc.m_bEnableRawMouse = !options.m_bRenderHidden && hasGameplay &&
            options.m_Gameplay.m_ReplayFile.empty() && options.m_WalkRoute.empty();
        loopDesc.m_Listener = &listener;
        loopDesc.m_MaxFrames = options.m_Frames;
        Ant::Application::EngineLoop loop;
        const int result = loop.Run(loopDesc);
        const auto& frames = listener.GetFrameSummary();
        const auto* gameplay = game.GetGameplay();
        const bool replayFinished = options.m_Gameplay.m_ReplayFile.empty() ||
            (gameplay && gameplay->GetSnapshot().m_bReplayFinished);
        bool success = result == 0 && listener.GetError().empty() && replayFinished && listener.IsWalkComplete() &&
            (options.m_Frames == 0 || !options.m_WalkRoute.empty() || frames.m_Frames == options.m_Frames);
        std::string error = listener.GetError();
        if (!success && error.empty())
        {
            if (!listener.IsWalkComplete()) error = "runtime exited before reaching every walk waypoint";
            else error = replayFinished ? "runtime loop exited unexpectedly with code " + std::to_string(result) :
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
        if (!options.m_WalkRoute.empty())
        {
            try
            {
                const auto& report = options.m_WalkReport;
                if (!report.parent_path().empty())
                    std::filesystem::create_directories(Ant::Core::ToNativeIoPath(report.parent_path()));
                std::ofstream output(Ant::Core::ToNativeIoPath(report), std::ios::binary | std::ios::trunc);
                output << Ant::Json::Write(listener.DescribeWalk(error), false) << '\n';
                output.close();
                if (!output) throw std::runtime_error("could not write walk report " + report.string());
            }
            catch (const std::exception& exception)
            {
                success = false;
                if (error.empty()) error = exception.what();
            }
        }
        if (!options.m_LogFile.empty())
            ANT_LOG(LogPlayer, Display, "EndPlay success={} loopExitCode={} frames={} presented={} error={}",
                success, result, frames.m_Frames, frames.m_Presented, error);
        WriteResult(DescribeResult(manifest, game, frames, false, nullRHI, success, error,
            listener.GetPresentationReport(), listener.DescribePresentMode()));
        return success ? 0 : (result == 0 ? 1 : result);
    }
}

namespace
{
    template<class Character>
    int RunMain(int argc, Character** argv)
    {
        bool logStarted = false;
        try
        {
            const auto started = RuntimeFrameTrace::Clock::now();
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
            auto options = ParseOptions(arguments);
            if (options.m_LogFile.empty() && !options.m_bValidateOnly && !options.m_Frames &&
                options.m_Timings.empty() && options.m_WalkSource.empty() && options.m_Gameplay.m_ReplayFile.empty())
            {
                const auto data = options.m_Gameplay.m_SaveFile.empty() ?
                    GetExecutablePath().parent_path().parent_path() / "AntRuntimeUserData" :
                    std::filesystem::absolute(options.m_Gameplay.m_SaveFile).parent_path();
                options.m_LogFile = data / "Logs" / ("Player-" + Ant::Guid::NewGuid().ToString() + ".log");
            }
            ValidateFrameTimesPath(options);
            if (!options.m_LogFile.empty())
            {
                try
                {
                    const auto file = Ant::Core::ToNativeIoPath(std::filesystem::absolute(options.m_LogFile));
                    std::filesystem::create_directories(file.parent_path());
                    Ant::Core::Logger::Get().AddSink(Ant::Core::MakeFileLogSink(file, true),
                        Ant::Core::LogBacklogReplay::Replay);
                    logStarted = true;
                    ANT_LOG(LogPlayer, Display, "Runtime session started");
                }
                catch (const std::exception& error)
                {
                    std::cerr << "Cannot open player log: " << error.what() << '\n';
                    options.m_LogFile.clear();
                }
            }
            if (options.m_Timings.empty())
                return Run(options, nullptr);
            RuntimeFrameTrace trace(started);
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
            if (logStarted) ANT_LOG(LogPlayer, Error, "Unhandled runtime error: {}", error.what());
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
