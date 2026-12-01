#include "RuntimeFrameTrace.h"

#include "IO/NativeIoPath.h"
#include "SceneRenderer.h"
#include "Serialization/Json.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <map>
#include <stdexcept>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#include <Psapi.h>
#endif

namespace Ant::Game
{
    namespace
    {
        using Ant::Json::Value;
        using Ant::Asset::AssetId;
        using Clock = RuntimeFrameTrace::Clock;
        constexpr std::uint64_t WarmupFrames = 120;
        constexpr std::uint64_t TraceFrames = 600;
        constexpr double CpuBudget = 8.0;
        constexpr double GpuBudget = 12.0;
        constexpr double PresentBudget = 1000.0 / 60;

        double Milliseconds(Clock::time_point from, Clock::time_point to)
        {
            return std::chrono::duration<double, std::milli>(to - from).count();
        }

        std::string PathText(const std::filesystem::path& path)
        {
            const auto bytes = path.generic_u8string();
            return std::string(bytes.begin(), bytes.end());
        }

        struct Distribution
        {
            static constexpr double BinWidth = 0.05;
            static constexpr std::size_t LastBin = 2000;
            std::array<std::uint64_t, LastBin + 1> m_Bins{};
            std::uint64_t m_Count = 0;
            double m_Peak = 0;

            void Add(double value)
            {
                if (!std::isfinite(value) || value < 0)
                    return;
                const auto index = static_cast<std::size_t>(
                    std::min(value / BinWidth, static_cast<double>(LastBin)));
                ++m_Bins[index];
                ++m_Count;
                m_Peak = std::max(m_Peak, value);
            }

            Value Quantile(double percentile) const
            {
                if (m_Count == 0)
                    return Value::Null();
                const auto target = static_cast<std::uint64_t>(std::ceil(percentile * static_cast<double>(m_Count)));
                std::uint64_t seen = 0;
                for (std::size_t bin = 0; bin < LastBin; ++bin)
                {
                    seen += m_Bins[bin];
                    if (seen >= target)
                        return Value::FromDouble(std::min(m_Peak, static_cast<double>(bin + 1) * BinWidth));
                }
                return Value::FromDouble(m_Peak);
            }

            Value Describe() const
            {
                return Value::FromObject({
                    {"samples", Value::FromUInt64(m_Count)},
                    {"p50Ms", Quantile(0.50)}, {"p95Ms", Quantile(0.95)},
                    {"maxMs", m_Count ? Value::FromDouble(m_Peak) : Value::Null()},
                });
            }
        };

        enum Metric : std::size_t
        {
            Game, Streaming, Presentation, CpuCritical, RenderToSubmit, Surface, Sync, Cull, Packet,
            GraphCompile, Record, Submit, PresentApi, FenceWait, VideoMemoryQuery, PresentInterval,
            GpuFrame, Rotation, InputRotation, MetricCount
        };
        constexpr std::array<std::string_view, MetricCount> MetricNames{
            "game", "streamPump", "presentation", "cpuCriticalToSubmit", "renderToSubmit",
            "prepareSurface", "sceneSync", "cull", "drawPacket", "graphCompile",
            "commandRecording", "submit", "presentApi", "fenceWait", "videoMemoryQuery",
            "presentInterval", "gpuFrame", "simulationRotationToPresent", "lookInputToPresent"
        };
        constexpr std::array<std::string_view, static_cast<std::size_t>(Ant::Render::RenderTimingStage::Count)> RenderPhaseNames{
            "PrepareSurface", "SyncWorld", "AcquireCommands", "ExecuteRenderGraph", "QueryVideoMemory",
            "SubmitGraphics", "Present"
        };

        struct VideoPeak
        {
            std::uint64_t m_Total = 0, m_Local = 0, m_NonLocal = 0, m_BudgetAtLocalPeak = 0,
                          m_MinBudget = 0;
            double m_UsageToBudget = 0;

            void Add(const Ant::RHI::VideoMemoryUsage& value)
            {
                if (!value.m_bAvailable)
                    return;
                if (++m_Total == 1 || value.m_LocalBytes > m_Local)
                {
                    m_Local = value.m_LocalBytes;
                    m_BudgetAtLocalPeak = value.m_LocalBudgetBytes;
                }
                m_NonLocal = std::max(m_NonLocal, value.m_NonLocalBytes);
                if (value.m_LocalBudgetBytes != 0)
                {
                    m_MinBudget = m_MinBudget == 0 ? value.m_LocalBudgetBytes :
                        std::min(m_MinBudget, value.m_LocalBudgetBytes);
                    m_UsageToBudget = std::max(m_UsageToBudget,
                        static_cast<double>(value.m_LocalBytes) / static_cast<double>(value.m_LocalBudgetBytes));
                }
            }

            Value Describe() const
            {
                return Value::FromObject({
                    {"samples", Value::FromUInt64(m_Total)},
                    {"peakLocalBytes", Value::FromUInt64(m_Local)},
                    {"peakNonLocalBytes", Value::FromUInt64(m_NonLocal)},
                    {"localBudgetAtPeakBytes", Value::FromUInt64(m_BudgetAtLocalPeak)},
                    {"minimumLocalBudgetBytes", Value::FromUInt64(m_MinBudget)},
                    {"peakLocalUsageToBudget", Value::FromDouble(m_UsageToBudget)}
                });
            }
        };

        struct Region
        {
            std::array<Distribution, MetricCount> m_Metrics;
            std::map<std::string, Distribution, std::less<>> m_Passes;
            VideoPeak m_VideoMemory;
            std::uint64_t m_Presented = 0, m_Samples = 0, m_Fences = 0, m_Draws = 0,
                          m_Visible = 0, m_Triangles = 0, m_CpuLong = 0, m_GpuLong = 0,
                          m_Above60 = 0, m_Above30 = 0, m_Above50Ms = 0, m_Above100Ms = 0;

            Value Describe() const
            {
                Value::Object metrics, passes;
                for (std::size_t index = 0; index < MetricNames.size(); ++index)
                    metrics.emplace(MetricNames[index], m_Metrics[index].Describe());
                for (const auto& [name, values] : m_Passes)
                    passes.emplace(name, values.Describe());
                return Value::FromObject({
                    {"presentedFrames", Value::FromUInt64(m_Presented)},
                    {"sampledFrames", Value::FromUInt64(m_Samples)},
                    {"submittedFrames", Value::FromUInt64(m_Fences)},
                    {"peakDraws", Value::FromUInt64(m_Draws)},
                    {"peakVisiblePrimitives", Value::FromUInt64(m_Visible)},
                    {"peakSurfaceTriangles", Value::FromUInt64(m_Triangles)},
                    {"metrics", Value::FromObject(std::move(metrics))},
                    {"gpuPasses", Value::FromObject(std::move(passes))},
                    {"dxgiMemory", m_VideoMemory.Describe()},
                    {"budgetMisses", Value::FromObject({
                        {"cpu", Value::FromUInt64(m_CpuLong)}, {"gpu", Value::FromUInt64(m_GpuLong)},
                        {"presentIntervalOver16_67Ms", Value::FromUInt64(m_Above60)},
                        {"presentIntervalOver33_33Ms", Value::FromUInt64(m_Above30)},
                        {"presentIntervalOver50Ms", Value::FromUInt64(m_Above50Ms)},
                        {"presentIntervalOver100Ms", Value::FromUInt64(m_Above100Ms)},
                    })},
                });
            }
        };

        struct Slice
        {
            std::string m_Name;
            double m_StartUs, m_DurationUs;
            std::uint64_t m_Frame = 0, m_Fence = 0;
            AssetId m_Scene;
        };

        struct GraphicsLink
        {
            std::uint64_t m_Frame = 0, m_Fence = 0;
            AssetId m_Scene;
        };

        struct LongFrame
        {
            double m_PresentInterval = 0, m_CpuToSubmit = 0;
            std::uint64_t m_Frame = 0, m_Fence = 0;
            AssetId m_Scene;
        };

        Value Stream(const PackageStreamStats& stats)
        {
            return Value::FromObject({
                {"payloadReads", Value::FromUInt64(stats.m_PayloadReads)},
                {"payloadBytes", Value::FromUInt64(stats.m_PayloadBytes)},
                {"readVerifyUs", Value::FromUInt64(stats.m_ReadAndVerifyMicroseconds)},
                {"decodeUs", Value::FromUInt64(stats.m_DecodeMicroseconds)},
                {"blockingWaitUs", Value::FromUInt64(stats.m_BlockingWaitMicroseconds)},
                {"coalesced", Value::FromUInt64(stats.m_Coalesced)},
                {"canceled", Value::FromUInt64(stats.m_Canceled)},
                {"residentAssets", Value::FromUInt64(stats.m_ResidentAssets)},
            });
        }

        void WriteFile(const std::filesystem::path& path, const Value& value)
        {
            if (!path.parent_path().empty())
                std::filesystem::create_directories(Ant::Core::ToNativeIoPath(path.parent_path()));
            std::ofstream file(Ant::Core::ToNativeIoPath(path), std::ios::binary);
            if (!file)
                throw std::runtime_error("could not open timings output " + PathText(path));
            file << Ant::Json::Write(value, false) << '\n';
            file.close();
            if (!file)
                throw std::runtime_error("could not write timings output " + PathText(path));
        }

        Value Trace(std::span<const Slice> slices, std::string_view lane, std::string_view clock)
        {
            Value::Array events;
            events.reserve(slices.size() + 2);
            events.push_back(Value::FromObject({
                {"name", Value::FromString("thread_name")}, {"ph", Value::FromString("M")},
                {"pid", Value::FromInt64(1)}, {"tid", Value::FromInt64(1)},
                {"args", Value::FromObject({{"name", Value::FromString(std::string(lane))}})},
            }));
            if (clock == "cpu-steady-clock")
            {
                events.push_back(Value::FromObject({
                    {"name", Value::FromString("thread_name")}, {"ph", Value::FromString("M")},
                    {"pid", Value::FromInt64(1)}, {"tid", Value::FromInt64(2)},
                    {"args", Value::FromObject({{"name", Value::FromString("Input to Present")}})},
                }));
            }
            std::vector<const Slice*> ordered;
            ordered.reserve(slices.size());
            for (const auto& slice : slices)
                ordered.push_back(&slice);
            std::ranges::sort(ordered, [](const Slice* left, const Slice* right)
            {
                if (left->m_StartUs != right->m_StartUs)
                    return left->m_StartUs < right->m_StartUs;
                return left->m_DurationUs > right->m_DurationUs;
            });
            for (const auto* slice : ordered)
            {
                events.push_back(Value::FromObject({
                    {"name", Value::FromString(slice->m_Name)}, {"ph", Value::FromString("X")},
                    {"cat", Value::FromString(std::string(clock))},
                    {"pid", Value::FromInt64(1)},
                    {"tid", Value::FromInt64(slice->m_Name == "LookInputToPresent" ? 2 : 1)},
                    {"ts", Value::FromDouble(slice->m_StartUs)}, {"dur", Value::FromDouble(slice->m_DurationUs)},
                    {"args", Value::FromObject({
                        {"frame", Value::FromUInt64(slice->m_Frame)},
                        {"fence", Value::FromUInt64(slice->m_Fence)},
                        {"scene", Value::FromString(slice->m_Scene.IsPersistent() ? slice->m_Scene.ToString() : "")},
                    })},
                }));
            }
            return Value::FromObject({
                {"traceEvents", Value::FromArray(std::move(events))},
                {"displayTimeUnit", Value::FromString("ms")},
                {"metadata", Value::FromObject({{"clockDomain", Value::FromString(std::string(clock))}})},
            });
        }
    }

    struct RuntimeFrameTrace::State
    {
        explicit State(Clock::time_point start) : m_Start(start) {}

        void CpuSlice(std::string_view name, Clock::time_point start, Clock::time_point end,
            std::uint64_t frame = 0, std::uint64_t fence = 0, AssetId scene = {})
        {
            if (m_CPU.size() < TraceFrames * 20 && start != Clock::time_point{} && end >= start)
                m_CPU.push_back({std::string(name), Milliseconds(m_Start, start) * 1000,
                    Milliseconds(start, end) * 1000, frame, fence, scene});
        }

        Clock::time_point m_Start, m_FirstPresent, m_LastPresent, m_PendingSince, m_LookSince;
        RuntimeTraceMode m_Mode;
        std::filesystem::path m_Root;
        std::string m_Rhi, m_Adapter, m_Driver;
        std::map<AssetId, std::string> m_ScenePaths;
        std::map<AssetId, Region> m_Regions;
        AssetId m_PreviousViewScene;
        double m_PreviousYaw = 0, m_PreviousPitch = 0;
        bool m_bPreviousView = false;
        Region m_All;
        std::array<LongFrame, 16> m_Longest{};
        std::array<GraphicsLink, 64> m_Links{};
        std::optional<std::uint64_t> m_GpuOrigin;
        std::uint64_t m_Frequency = 0, m_GpuMatched = 0, m_GpuUnmatched = 0, m_GpuEvicted = 0,
                      m_GpuTruncated = 0, m_ResizeRequests = 0, m_PeakWorkingSet = 0, m_PeakCommit = 0;
        std::uint64_t m_MetadataBytes = 0, m_IndexOpenUs = 0;
        std::uint32_t m_ActualWidth = 0, m_ActualHeight = 0;
        std::vector<Slice> m_CPU, m_GPU;
        Value::Array m_Publications;
    };

    RuntimeFrameTrace::RuntimeFrameTrace(Clock::time_point start) : m_State(Ant::MakeUnique<State>(start)) {}
    RuntimeFrameTrace::~RuntimeFrameTrace() = default;

    void RuntimeFrameTrace::Configure(const std::filesystem::path& packageRoot, const RuntimeManifest& manifest,
        const RuntimeTraceMode& mode)
    {
        m_State->m_Mode = mode;
        m_State->m_Root = packageRoot;
        m_State->m_MetadataBytes = manifest.m_MetadataBytes;
        m_State->m_IndexOpenUs = manifest.m_IndexOpenMicroseconds;
        for (const auto& asset : manifest.m_Assets)
        {
            if (asset.m_Type == Ant::Asset::AssetType::Scene)
                m_State->m_ScenePaths.emplace(asset.m_Id, asset.m_LogicalPath.ToString());
        }
    }

    void RuntimeFrameTrace::NoteDevice(std::string_view rhi, std::string adapter, std::string driver)
    {
        m_State->m_Rhi = rhi;
        m_State->m_Adapter = std::move(adapter);
        m_State->m_Driver = std::move(driver);
    }

    void RuntimeFrameTrace::Phase(std::string_view name, Clock::time_point start)
    {
        m_State->CpuSlice(name, start, Clock::now());
    }

    void RuntimeFrameTrace::Resize(std::uint32_t width, std::uint32_t height)
    {
        auto& state = *m_State;
        ++state.m_ResizeRequests;
        if (state.m_All.m_Presented < TraceFrames && state.m_ResizeRequests <= TraceFrames)
        {
            const auto at = Clock::now();
            state.CpuSlice("ResizeRequested " + std::to_string(width) + "x" + std::to_string(height), at, at,
                state.m_All.m_Presented + 1);
        }
    }

    void RuntimeFrameTrace::Input(const Ant::Application::InputEvent& event, bool handled, bool paused)
    {
        using Ant::Application::InputEventType;
        auto& state = *m_State;
        if (paused || event.m_Type == InputEventType::FocusLost || event.m_Type == InputEventType::FocusGained)
        {
            state.m_LookSince = {};
            return;
        }
        const bool mouse = event.m_Type == InputEventType::MouseDelta &&
            (event.m_Mouse.m_X != 0 || event.m_Mouse.m_Y != 0);
        if (handled && mouse && state.m_LookSince == Clock::time_point{})
            state.m_LookSince = Clock::now();
    }

    void RuntimeFrameTrace::Published(AssetId scene, Clock::time_point frameStart, const PackageStreamStats& stats)
    {
        auto& state = *m_State;
        const auto at = Clock::now();
        if (state.m_Publications.size() < TraceFrames)
        {
            state.m_Publications.push_back(Value::FromObject({
                {"scene", Value::FromString(scene.ToString())},
                {"wallMs", Value::FromDouble(Milliseconds(state.m_Start, at))},
                {"requestObservedToPublishMs", state.m_PendingSince == Clock::time_point{} ? Value::Null() :
                    Value::FromDouble(Milliseconds(state.m_PendingSince, at))},
                {"streamTotals", Stream(stats)},
            }));
        }
        if (state.m_All.m_Presented < TraceFrames)
            state.CpuSlice("PublishScene", frameStart, at, state.m_All.m_Presented + 1, 0, scene);
        state.m_PendingSince = {};
    }

    void RuntimeFrameTrace::Present(const Frame& frame, const Ant::Render::RenderFrameResult& render,
        const Ant::Render::SceneRenderStats* stats)
    {
        auto& state = *m_State;
        if (frame.m_bScenePending && state.m_PendingSince == Clock::time_point{})
            state.m_PendingSince = frame.m_AfterGame;
        const auto& t = render.m_Timing;
        if (!t.m_CPUTimeline)
            return;
        const auto& timeline = *t.m_CPUTimeline;
        const auto number = render.m_FrameNumber;
        const auto fence = t.m_SubmittedFenceValue;
        const auto present = timeline.m_PresentReturn;
        if (!render.m_bPresented)
            return;
        if (state.m_FirstPresent == Clock::time_point{})
            state.m_FirstPresent = present;
        state.m_ActualWidth = timeline.m_RenderWidth;
        state.m_ActualHeight = timeline.m_RenderHeight;
        auto& region = state.m_Regions[frame.m_Scene];

        if (fence && state.m_Rhi == "d3d12")
        {
            auto& link = state.m_Links[number % state.m_Links.size()];
            if (link.m_Frame != 0)
                ++state.m_GpuEvicted;
            link = {number, fence, frame.m_Scene};
        }

        const double critical = Milliseconds(frame.m_Start, timeline.m_RenderStart) + t.m_RenderToSubmitMilliseconds;
        const double interval = state.m_LastPresent == Clock::time_point{} ? -1 :
            Milliseconds(state.m_LastPresent, present);
        if (interval > 2 * PresentBudget)
        {
            auto shortest = std::ranges::min_element(state.m_Longest, {}, &LongFrame::m_PresentInterval);
            if (interval > shortest->m_PresentInterval)
                *shortest = {interval, critical, number, fence, frame.m_Scene};
        }
        const bool sameView = frame.m_bHasView && state.m_bPreviousView && state.m_PreviousViewScene == frame.m_Scene;
        const bool rotated = sameView &&
            (frame.m_Yaw != state.m_PreviousYaw || frame.m_Pitch != state.m_PreviousPitch);
        const double rotation = rotated ? Milliseconds(frame.m_AfterStreaming, present) : -1;
        const double input = rotated && state.m_LookSince != Clock::time_point{} ?
            Milliseconds(state.m_LookSince, present) : -1;

        for (auto* target : {&state.m_All, &region})
        {
            ++target->m_Presented;
            target->m_Fences += fence != 0;
            target->m_VideoMemory.Add(t.m_RecordedVideoMemory);
            target->m_Draws = std::max<std::uint64_t>(target->m_Draws, render.m_SubmittedDraws);
            if (stats)
            {
                target->m_Visible = std::max<std::uint64_t>(target->m_Visible, stats->m_VisiblePrimitiveCount);
                target->m_Triangles = std::max(target->m_Triangles, stats->m_SurfaceTriangles);
            }
            if (number <= WarmupFrames)
                continue;
            ++target->m_Samples;
            auto& values = target->m_Metrics;
            values[Game].Add(Milliseconds(frame.m_AfterStreaming, frame.m_AfterGame));
            values[Streaming].Add(Milliseconds(frame.m_Start, frame.m_AfterStreaming));
            values[Presentation].Add(Milliseconds(frame.m_AfterGame, frame.m_AfterPresentation));
            values[CpuCritical].Add(critical);
            values[RenderToSubmit].Add(t.m_RenderToSubmitMilliseconds);
            values[Surface].Add(timeline.m_Phases[0].m_Milliseconds);
            values[Sync].Add(t.m_SyncMilliseconds);
            values[Cull].Add(t.m_CullMilliseconds);
            values[Packet].Add(t.m_PacketMilliseconds);
            values[GraphCompile].Add(t.m_GraphCompileMilliseconds);
            values[Record].Add(t.m_RecordMilliseconds);
            values[Submit].Add(t.m_SubmitMilliseconds);
            values[PresentApi].Add(t.m_PresentMilliseconds);
            values[FenceWait].Add(t.m_WaitMilliseconds);
            values[VideoMemoryQuery].Add(t.m_VideoMemoryQueryMilliseconds);
            values[PresentInterval].Add(interval);
            values[Rotation].Add(rotation);
            values[InputRotation].Add(input);
            target->m_CpuLong += critical > CpuBudget;
            target->m_Above60 += interval > PresentBudget;
            target->m_Above30 += interval > 2 * PresentBudget;
            target->m_Above50Ms += interval > 50;
            target->m_Above100Ms += interval > 100;
        }

        if (number <= TraceFrames)
        {
            state.CpuSlice("RuntimeFrame", frame.m_Start, Clock::now(), number, fence, frame.m_Scene);
            state.CpuSlice("StreamPump", frame.m_Start, frame.m_AfterStreaming, number, fence, frame.m_Scene);
            state.CpuSlice("GameTick", frame.m_AfterStreaming, frame.m_AfterGame, number, fence, frame.m_Scene);
            state.CpuSlice("Presentation", frame.m_AfterGame, frame.m_AfterPresentation, number, fence, frame.m_Scene);
            if (input >= 0)
                state.CpuSlice("LookInputToPresent", state.m_LookSince, present, number, fence, frame.m_Scene);
            const auto renderUs = Milliseconds(state.m_Start, timeline.m_RenderStart) * 1000;
            for (std::size_t index = 0; index < RenderPhaseNames.size(); ++index)
            {
                const auto& phase = timeline.m_Phases[index];
                if (phase.m_Milliseconds >= 0 && state.m_CPU.size() < TraceFrames * 20)
                    state.m_CPU.push_back({std::string(RenderPhaseNames[index]), renderUs + phase.m_OffsetMilliseconds * 1000,
                        phase.m_Milliseconds * 1000, number, fence, frame.m_Scene});
            }
        }
        if (rotated || (state.m_bPreviousView && !sameView))
            state.m_LookSince = {};
        state.m_PreviousViewScene = frame.m_Scene;
        state.m_bPreviousView = frame.m_bHasView;
        state.m_PreviousYaw = frame.m_Yaw;
        state.m_PreviousPitch = frame.m_Pitch;
        state.m_LastPresent = present;
    }

    void RuntimeFrameTrace::CompleteGpu(std::span<const Ant::RHI::GpuFrameTiming> frames)
    {
        auto& state = *m_State;
        for (const auto& frame : frames)
        {
            auto& link = state.m_Links[frame.m_FrameNumber % state.m_Links.size()];
            if (link.m_Frame == 0 || link.m_Frame != frame.m_FrameNumber || link.m_Fence != frame.m_FenceValue)
            {
                ++state.m_GpuUnmatched;
                continue;
            }
            ++state.m_GpuMatched;
            state.m_GpuTruncated += frame.m_bTruncated;
            auto& region = state.m_Regions.at(link.m_Scene);
            if (frame.m_TimestampFrequency != 0 && !state.m_GpuOrigin)
            {
                state.m_GpuOrigin = frame.m_FirstTimestamp;
                state.m_Frequency = frame.m_TimestampFrequency;
            }
            const bool queueTrace = frame.m_FrameNumber <= TraceFrames && state.m_GpuOrigin &&
                frame.m_TimestampFrequency == state.m_Frequency && frame.m_FirstTimestamp >= *state.m_GpuOrigin;
            const double originUs = queueTrace ? static_cast<double>(frame.m_FirstTimestamp - *state.m_GpuOrigin) *
                (1000000.0 / static_cast<double>(state.m_Frequency)) : 0;
            for (const auto& range : frame.m_Ranges)
            {
                if (frame.m_FrameNumber > WarmupFrames)
                {
                    for (auto* target : {&state.m_All, &region})
                    {
                        if (range.m_Name == "Frame")
                        {
                            target->m_Metrics[GpuFrame].Add(range.m_Milliseconds);
                            target->m_GpuLong += range.m_Milliseconds > GpuBudget;
                        }
                        else if (const auto found = target->m_Passes.find(range.m_Name); found != target->m_Passes.end())
                            found->second.Add(range.m_Milliseconds);
                        else if (target->m_Passes.size() < 32)
                            target->m_Passes[range.m_Name].Add(range.m_Milliseconds);
                    }
                }
                if (queueTrace && state.m_GPU.size() < TraceFrames * 128)
                    state.m_GPU.push_back({range.m_Name, originUs + range.m_OffsetMilliseconds * 1000,
                        range.m_Milliseconds * 1000, frame.m_FrameNumber, frame.m_FenceValue, link.m_Scene});
            }
            link = {};
        }
    }

    void RuntimeFrameTrace::CaptureProcessPeak() noexcept
    {
#if defined(_WIN32)
        PROCESS_MEMORY_COUNTERS counters{.cb = sizeof(PROCESS_MEMORY_COUNTERS)};
        if (K32GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)))
        {
            m_State->m_PeakWorkingSet = counters.PeakWorkingSetSize;
            m_State->m_PeakCommit = counters.PeakPagefileUsage;
        }
#endif
    }

    Ant::Status RuntimeFrameTrace::Write(const std::filesystem::path& output, bool success,
        std::string_view error, std::uint64_t appliedResizes, std::uint64_t suspendedFrames) const
    try
    {
        const auto& s = *m_State;
        auto cpuPath = output, gpuPath = output;
        cpuPath += ".cpu.trace.json";
        gpuPath += ".gpu.trace.json";
        WriteFile(cpuPath, Trace(s.m_CPU, "AntRuntime game and render thread", "cpu-steady-clock"));
        if (!s.m_GPU.empty())
            WriteFile(gpuPath, Trace(s.m_GPU, "D3D12 graphics queue", "d3d12-graphics-timestamp"));

        Value::Array scenes;
        for (const auto& [id, region] : s.m_Regions)
        {
            const auto path = s.m_ScenePaths.find(id);
            scenes.push_back(Value::FromObject({
                {"scene", Value::FromString(id.ToString())},
                {"assetPath", Value::FromString(path == s.m_ScenePaths.end() ? "" : path->second)},
                {"timing", region.Describe()},
            }));
        }
        Value::Array longFrames;
        auto longest = s.m_Longest;
        std::ranges::sort(longest, std::greater{}, &LongFrame::m_PresentInterval);
        for (const auto& frame : longest)
        {
            if (frame.m_Frame == 0)
                break;
            longFrames.push_back(Value::FromObject({
                {"frame", Value::FromUInt64(frame.m_Frame)}, {"fence", Value::FromUInt64(frame.m_Fence)},
                {"scene", Value::FromString(frame.m_Scene.ToString())},
                {"presentIntervalMs", Value::FromDouble(frame.m_PresentInterval)},
                {"cpuToSubmitMs", Value::FromDouble(frame.m_CpuToSubmit)},
            }));
        }
        WriteFile(output, Value::FromObject({
            {"version", Value::FromInt64(1)}, {"success", Value::FromBool(success)},
            {"error", Value::FromString(std::string(error))},
            {"packageRoot", Value::FromString(PathText(s.m_Root))},
            {"manifest", Value::FromString(PathText(s.m_Root / RuntimeManifestFile))},
            {"sourcePaths", Value::FromArray({
                Value::FromString("programs/AntRuntime/src/Main.cpp"),
                Value::FromString("engine/Runtime/Renderer/Private/FirstLightRenderer.cpp"),
                Value::FromString("engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12CommandQueue.cpp"),
            })},
            {"rhi", Value::FromString(s.m_Rhi)}, {"adapter", Value::FromString(s.m_Adapter)},
            {"driver", Value::FromString(s.m_Driver)},
            {"mode", Value::FromObject({
                {"requestedWidth", Value::FromUInt64(s.m_Mode.m_Width)},
                {"requestedHeight", Value::FromUInt64(s.m_Mode.m_Height)},
                {"lastRenderWidth", Value::FromUInt64(s.m_ActualWidth)},
                {"lastRenderHeight", Value::FromUInt64(s.m_ActualHeight)},
                {"syntheticDeltaHz", Value::FromUInt64(s.m_Mode.m_SyntheticHz)},
                {"vsync", Value::FromBool(s.m_Mode.m_bVSync)}, {"paced", Value::FromBool(s.m_Mode.m_bPaced)},
                {"replay", Value::FromBool(s.m_Mode.m_bReplay)}, {"validation", Value::FromBool(s.m_Mode.m_bValidation)},
                {"frameReadback", Value::FromBool(s.m_Mode.m_bFrameReadback)},
                {"warmupFrames", Value::FromUInt64(WarmupFrames)},
                {"traceFrameLimit", Value::FromUInt64(TraceFrames)},
                {"histogramResolutionMs", Value::FromDouble(Distribution::BinWidth)},
                {"histogramQuantile", Value::FromString("upper bound, overflow uses measured maximum")},
            })},
            {"budgetsMs", Value::FromObject({
                {"cpuToSubmit", Value::FromDouble(CpuBudget)}, {"gpuFrame", Value::FromDouble(GpuBudget)},
                {"present60Hz", Value::FromDouble(PresentBudget)},
            })},
            {"firstPresentedWallMs", s.m_FirstPresent == Clock::time_point{} ? Value::Null() :
                Value::FromDouble(Milliseconds(s.m_Start, s.m_FirstPresent))},
            {"metadataBytes", Value::FromUInt64(s.m_MetadataBytes)},
            {"indexOpenUs", Value::FromUInt64(s.m_IndexOpenUs)},
            {"overall", s.m_All.Describe()}, {"regions", Value::FromArray(std::move(scenes))},
            {"longestPresentIntervals", Value::FromArray(std::move(longFrames))},
            {"scenePublications", Value::FromArray(s.m_Publications)},
            {"gpuCorrelation", Value::FromObject({
                {"matched", Value::FromUInt64(s.m_GpuMatched)}, {"unmatched", Value::FromUInt64(s.m_GpuUnmatched)},
                {"evicted", Value::FromUInt64(s.m_GpuEvicted)}, {"truncated", Value::FromUInt64(s.m_GpuTruncated)},
                {"awaitingCompletion", Value::FromUInt64(static_cast<std::uint64_t>(std::ranges::count_if(
                    s.m_Links, [](const GraphicsLink& link) { return link.m_Frame != 0; })))},
                {"queueTimestampFrequency", Value::FromUInt64(s.m_Frequency)},
            })},
            {"resize", Value::FromObject({
                {"requested", Value::FromUInt64(s.m_ResizeRequests)}, {"applied", Value::FromUInt64(appliedResizes)},
                {"suspendedFrames", Value::FromUInt64(suspendedFrames)},
            })},
            {"processMemory", Value::FromObject({
                {"peakWorkingSetBytes", Value::FromUInt64(s.m_PeakWorkingSet)},
                {"peakCommitBytes", Value::FromUInt64(s.m_PeakCommit)},
            })},
            {"perfetto", Value::FromObject({
                {"cpu", Value::FromString(PathText(cpuPath))},
                {"gpu", s.m_GPU.empty() ? Value::Null() : Value::FromString(PathText(gpuPath))},
                {"clockAlignment", Value::FromString("separate clock domains; correlate scene, frame and fence")},
            })},
        }));
        return Ant::Status::Success();
    }
    catch (const std::exception& exception)
    {
        return Ant::Status::Failure(exception.what());
    }
}
