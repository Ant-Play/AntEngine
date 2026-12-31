#include "RuntimeFrameTrace.h"

#include "GameInstance.h"
#include "GameplaySession.h"
#include "IO/NativeIoPath.h"
#include "SceneRenderer.h"
#include "Serialization/Json.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <fstream>
#include <iostream>
#include <map>
#include <optional>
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
        constexpr std::size_t CadenceLimit = 16'384;
        constexpr std::size_t StreamEventLimit = 32768;
        constexpr auto StreamingHealthInterval = std::chrono::seconds(2);
        constexpr std::size_t StreamingHealthLimit = 4096;
        constexpr double CpuBudget = 8.0;
        constexpr double GpuBudget = 12.0;
        constexpr double PresentBudget = 1000.0 / 60;

        Value DescribeVirtualPagePool(const Ant::Render::VirtualPagePoolStats& pool)
        {
            return Value::FromObject({
                {"pendingReads", Value::FromUInt64(pool.m_PendingReads)},
                {"readyPages", Value::FromUInt64(pool.m_ReadyPages)},
                {"residentPages", Value::FromUInt64(pool.m_ResidentPages)},
                {"readRequests", Value::FromUInt64(pool.m_ReadRequests)},
                {"reclaimedReadyPages", Value::FromUInt64(pool.m_ReclaimedReadyPages)},
                {"uploadedBytes", Value::FromUInt64(pool.m_UploadedBytes)},
            });
        }

        Value DescribeLevelCounts(std::span<const std::uint64_t> counts)
        {
            Value::Array result;
            for (const auto count : counts)
                result.push_back(Value::FromUInt64(count));
            return Value::FromArray(std::move(result));
        }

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
            static constexpr std::size_t FastBins = 2000;
            static constexpr std::size_t MediumBins = 900;
            static constexpr std::size_t LastBin = FastBins + MediumBins + 1000;
            std::array<std::uint64_t, LastBin + 1> m_Bins{};
            std::uint64_t m_Count = 0;
            double m_Peak = 0;
            double m_TotalMilliseconds = 0;

            void Add(double value)
            {
                if (!std::isfinite(value) || value < 0)
                    return;
                const double bucket = value < 100 ? value / BinWidth :
                    value < 1000 ? FastBins + value - 100 : FastBins + MediumBins + (value - 1000) / 10;
                const auto index = static_cast<std::size_t>(std::min(bucket, static_cast<double>(LastBin)));
                ++m_Bins[index];
                ++m_Count;
                m_TotalMilliseconds += value;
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
                    {
                        const double upper = bin < FastBins ? static_cast<double>(bin + 1) * BinWidth :
                            bin < FastBins + MediumBins ? 100.0 + (bin + 1 - FastBins) :
                            1000.0 + 10.0 * (bin + 1 - FastBins - MediumBins);
                        return Value::FromDouble(std::min(m_Peak, upper));
                    }
                }
                return Value::FromDouble(m_Peak);
            }

            Value Describe() const
            {
                return Value::FromObject({
                    {"samples", Value::FromUInt64(m_Count)},
                    {"meanMs", m_Count ? Value::FromDouble(m_TotalMilliseconds / static_cast<double>(m_Count)) : Value::Null()},
                    {"p50Ms", Quantile(0.50)}, {"p95Ms", Quantile(0.95)}, {"p99Ms", Quantile(0.99)},
                    {"maxMs", m_Count ? Value::FromDouble(m_Peak) : Value::Null()},
                });
            }
        };

        struct PacingStats
        {
            std::array<std::uint64_t, static_cast<std::size_t>(FramePacingWait::Count)> m_WaitModes{};
            std::uint64_t m_Rendered = 0, m_Suspended = 0, m_ReadyMisses = 0, m_SkippedDeadlines = 0;
            Distribution m_WaitDuration, m_ReadyLateness, m_WakeOvershoot;

            void Add(const FramePacingSample& sample, bool presented)
            {
                m_Rendered += presented;
                m_Suspended += !presented;
                ++m_WaitModes[static_cast<std::size_t>(sample.m_Wait)];
                m_SkippedDeadlines += sample.m_SkippedDeadlines;
                if (sample.m_Ready > sample.m_Deadline)
                {
                    ++m_ReadyMisses;
                    m_ReadyLateness.Add(Milliseconds(sample.m_Deadline, sample.m_Ready));
                }
                if (sample.m_Wait != FramePacingWait::None)
                {
                    m_WaitDuration.Add(Milliseconds(sample.m_Ready, sample.m_Resume));
                    m_WakeOvershoot.Add(Milliseconds(sample.m_Deadline, sample.m_Resume));
                }
            }

            Value Describe() const
            {
                return Value::FromObject({
                    {"renderedFrames", Value::FromUInt64(m_Rendered)},
                    {"suspendedTicks", Value::FromUInt64(m_Suspended)},
                    {"readyDeadlineMisses", Value::FromUInt64(m_ReadyMisses)},
                    {"skippedDeadlines", Value::FromUInt64(m_SkippedDeadlines)},
                    {"waitDuration", m_WaitDuration.Describe()},
                    {"readyLateness", m_ReadyLateness.Describe()},
                    {"wakeOvershoot", m_WakeOvershoot.Describe()},
                    {"waitMethods", Value::FromObject({
                        {"none", Value::FromUInt64(m_WaitModes[static_cast<std::size_t>(FramePacingWait::None)])},
                        {"windowsHighResolution", Value::FromUInt64(m_WaitModes[static_cast<std::size_t>(FramePacingWait::WindowsHighResolution)])},
                        {"windows", Value::FromUInt64(m_WaitModes[static_cast<std::size_t>(FramePacingWait::Windows)])},
                        {"portable", Value::FromUInt64(m_WaitModes[static_cast<std::size_t>(FramePacingWait::Portable)])},
                    })},
                });
            }
        };

        enum Metric : std::size_t
        {
            Game, Streaming, Presentation, CpuCritical, RenderToSubmit, Surface, Sync, Cull, Packet,
            GraphCompile, Record, Submit, PresentApi, FenceWait, VideoMemoryQuery, PresentInterval,
            GpuFrame, Rotation, InputRotation, WindowFrameWaitMetric, FrameStartToPresent, MetricCount
        };
        constexpr std::array<std::string_view, MetricCount> MetricNames{
            "game", "streamPump", "presentation", "cpuCriticalToSubmit", "renderToSubmit",
            "prepareSurface", "sceneSync", "cull", "drawPacket", "graphCompile",
            "commandRecording", "submit", "presentApi", "fenceWait", "videoMemoryQuery",
            "presentInterval", "gpuFrame", "simulationRotationToPresent", "lookInputToPresent",
            "windowFrameWait", "frameStartToPresent"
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

        struct UploadPeak
        {
            std::uint64_t m_PeakUsed = 0, m_PeakUsedFrame = 0, m_PeakCopied = 0, m_PeakReserved = 0, m_Limit = 0;
            std::uint64_t m_TotalCopied = 0, m_Requests = 0, m_Reuses = 0;

            void Add(const Ant::RHI::RecordingUploadArenaUsage& usage, std::uint64_t frame) noexcept
            {
                if (usage.m_UsedBytes > m_PeakUsed)
                {
                    m_PeakUsed = usage.m_UsedBytes;
                    m_PeakUsedFrame = frame;
                }
                m_PeakCopied = std::max(m_PeakCopied, usage.m_CopiedBytes);
                m_PeakReserved = std::max(m_PeakReserved, usage.m_ReservedBytes);
                m_Limit = usage.m_LimitBytes;
                m_TotalCopied += usage.m_CopiedBytes;
                for (const auto& kind : usage.m_Kinds)
                {
                    m_Requests += kind.m_Requests;
                    m_Reuses += kind.m_Reuses;
                }
            }

            Value Describe() const
            {
                return Value::FromObject({
                    {"peakUsedBytes", Value::FromUInt64(m_PeakUsed)},
                    {"peakUsedFrame", Value::FromUInt64(m_PeakUsedFrame)},
                    {"peakCopiedBytes", Value::FromUInt64(m_PeakCopied)},
                    {"peakReservedBytes", Value::FromUInt64(m_PeakReserved)},
                    {"limitBytes", Value::FromUInt64(m_Limit)},
                    {"totalCopiedBytes", Value::FromUInt64(m_TotalCopied)},
                    {"totalRequests", Value::FromUInt64(m_Requests)},
                    {"totalReuses", Value::FromUInt64(m_Reuses)},
                });
            }
        };

        struct Region
        {
            std::array<Distribution, MetricCount> m_Metrics;
            std::map<std::string, Distribution, std::less<>> m_Passes;
            VideoPeak m_VideoMemory;
            UploadPeak m_ConstantUploads, m_TransferUploads;
            std::uint64_t m_AcceptedPresents = 0;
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
                    {"acceptedPresents", Value::FromUInt64(m_AcceptedPresents)},
                    {"sampledFrames", Value::FromUInt64(m_Samples)},
                    {"submittedFrames", Value::FromUInt64(m_Fences)},
                    {"peakDraws", Value::FromUInt64(m_Draws)},
                    {"peakVisiblePrimitives", Value::FromUInt64(m_Visible)},
                    {"peakSurfaceTriangles", Value::FromUInt64(m_Triangles)},
                    {"metrics", Value::FromObject(std::move(metrics))},
                    {"gpuPasses", Value::FromObject(std::move(passes))},
                    {"dxgiMemory", m_VideoMemory.Describe()},
                    {"constantUploads", m_ConstantUploads.Describe()},
                    {"transferUploads", m_TransferUploads.Describe()},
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
            std::size_t m_FirstRegionChange = 0, m_RegionChangeCount = 0;
            bool m_bTrackedLongFrame = false;
        };

        Value DescribeGI(const Ant::Render::DiffuseGIStats& gi)
        {
            return Value::FromObject({
                {"tracedTriangles", Value::FromUInt64(gi.m_TracedTriangles)},
                {"movingTracedTriangles", Value::FromUInt64(gi.m_MovingTracedTriangles)},
                {"virtualProxyTriangles", Value::FromUInt64(gi.m_VirtualProxyTriangles)},
                {"virtualReferenceTriangles", Value::FromUInt64(gi.m_VirtualReferenceTriangles)},
                {"virtualProxyMaxLocalError", Value::FromDouble(gi.m_VirtualProxyMaxLocalError)},
                {"bvhNodes", Value::FromUInt64(gi.m_BvhNodes)},
                {"probeCount", Value::FromUInt64(gi.m_ProbeCount)},
                {"updatedProbes", Value::FromUInt64(gi.m_UpdatedProbes)},
                {"probeBudget", Value::FromUInt64(gi.m_ProbeBudget)},
                {"deferredProbes", Value::FromUInt64(gi.m_DeferredProbes)},
                {"historyReusedProbes", Value::FromUInt64(gi.m_HistoryReusedProbes)},
                {"staleHistoryProbes", Value::FromUInt64(gi.m_StaleHistoryProbes)},
                {"uninitializedProbes", Value::FromUInt64(gi.m_UninitializedProbes)},
                {"invalidatedProbes", Value::FromUInt64(gi.m_InvalidatedProbes)},
                {"localLightCount", Value::FromUInt64(gi.m_LocalLightCount)},
                {"addedLocalLights", Value::FromUInt64(gi.m_AddedLocalLights)},
                {"removedLocalLights", Value::FromUInt64(gi.m_RemovedLocalLights)},
                {"localLightInvalidatedProbes", Value::FromUInt64(gi.m_LocalLightInvalidatedProbes)},
                {"directionalLightInvalidatedProbes", Value::FromUInt64(gi.m_DirectionalLightInvalidatedProbes)},
                {"localLightUploadBytes", Value::FromUInt64(gi.m_LocalLightUploadBytes)},
                {"continuousPoseChanges", Value::FromUInt64(gi.m_ContinuousPoseChanges)},
                {"discontinuousPoseChanges", Value::FromUInt64(gi.m_DiscontinuousPoseChanges)},
                {"probeHistoriesDiscarded", Value::FromUInt64(gi.m_ProbeHistoriesDiscarded)},
                {"coldProbePublications", Value::FromUInt64(gi.m_ColdProbePublications)},
                {"transitioningGIProbes", Value::FromUInt64(gi.m_TransitioningGIProbes)},
                {"probeHistoriesMigrated", Value::FromUInt64(gi.m_ProbeHistoriesMigrated)},
                {"remoteStaticProbeRefreshes", Value::FromUInt64(gi.m_RemoteStaticProbeRefreshes)},
                {"scrolledProbes", Value::FromUInt64(gi.m_ScrolledProbes)},
                {"oldestDeferredFrames", Value::FromUInt64(gi.m_OldestDeferredFrames)},
                {"probeScheduleUploadBytes", Value::FromUInt64(gi.m_ProbeScheduleUploadBytes)},
                {"probeConvergence", Value::FromDouble(gi.m_ProbeConvergence)},
                {"probeScheduleMilliseconds", Value::FromDouble(gi.m_ProbeScheduleMilliseconds)},
                {"primaryRays", Value::FromUInt64(gi.m_PrimaryRays)},
                {"secondaryRayBudget", Value::FromUInt64(gi.m_SecondaryRayBudget)},
                {"secondaryInvalidatedProbes", Value::FromUInt64(gi.m_SecondaryInvalidatedProbes)},
                {"secondaryPublishedProbes", Value::FromUInt64(gi.m_SecondaryPublishedProbes)},
                {"secondaryDeferredProbes", Value::FromUInt64(gi.m_SecondaryDeferredProbes)},
                {"secondaryOnlyDeferredProbes", Value::FromUInt64(gi.m_SecondaryOnlyDeferredProbes)},
                {"secondaryOnlyUpdatedProbes", Value::FromUInt64(gi.m_SecondaryOnlyUpdatedProbes)},
                {"secondaryStaleProbes", Value::FromUInt64(gi.m_SecondaryStaleProbes)},
                {"secondaryExpiredProbes", Value::FromUInt64(gi.m_SecondaryExpiredProbes)},
                {"secondaryTransitioningProbes", Value::FromUInt64(gi.m_SecondaryTransitioningProbes)},
                {"rayDispatchGroups", Value::FromUInt64(gi.m_RayDispatchGroups)},
                {"rayScratchBytes", Value::FromUInt64(gi.m_RayScratchBytes)},
                {"geometryUploadBytes", Value::FromUInt64(gi.m_GeometryUploadBytes)},
                {"geometryBytes", Value::FromUInt64(gi.m_GeometryBytes)},
                {"staticGeometryUploadBytes", Value::FromUInt64(gi.m_StaticGeometryUploadBytes)},
                {"staticChunksReady", Value::FromUInt64(gi.m_StaticChunksReady)},
                {"staticChunksPending", Value::FromUInt64(gi.m_StaticChunksPending)},
                {"staticChunksBuilt", Value::FromUInt64(gi.m_StaticChunksBuilt)},
                {"staticChunksReused", Value::FromUInt64(gi.m_StaticChunksReused)},
                {"staticBuildMilliseconds", Value::FromDouble(gi.m_StaticBuildMilliseconds)},
                {"staticArenaBytes", Value::FromUInt64(gi.m_StaticArenaBytes)},
                {"staticGpuMigrationBytes", Value::FromUInt64(gi.m_StaticGpuMigrationBytes)},
                {"movingGeometryUploadBytes", Value::FromUInt64(gi.m_MovingGeometryUploadBytes)},
                {"probeBufferBytes", Value::FromUInt64(gi.m_ProbeBufferBytes)},
                {"buildMilliseconds", Value::FromDouble(gi.m_BuildMilliseconds)},
                {"movingBuildMilliseconds", Value::FromDouble(gi.m_MovingBuildMilliseconds)},
                {"movingPrototypeMilliseconds", Value::FromDouble(gi.m_MovingPrototypeMilliseconds)},
                {"movingEntryPackMilliseconds", Value::FromDouble(gi.m_MovingEntryPackMilliseconds)},
                {"movingPoseMilliseconds", Value::FromDouble(gi.m_MovingPoseMilliseconds)},
                {"movingPublicationMilliseconds", Value::FromDouble(gi.m_MovingPublicationMilliseconds)},
                {"dynamicTopologyBuilds", Value::FromUInt64(gi.m_DynamicTopologyBuilds)},
                {"dynamicRefitPrimitives", Value::FromUInt64(gi.m_DynamicRefitPrimitives)},
                {"dynamicBatchedRefits", Value::FromUInt64(gi.m_DynamicBatchedRefits)},
                {"dynamicTranslatedPrimitives", Value::FromUInt64(gi.m_DynamicTranslatedPrimitives)},
                {"dynamicTranslatedTriangles", Value::FromUInt64(gi.m_DynamicTranslatedTriangles)},
                {"dynamicPrototypeBuilds", Value::FromUInt64(gi.m_DynamicPrototypeBuilds)},
                {"dynamicWarmedEntries", Value::FromUInt64(gi.m_DynamicWarmedEntries)},
                {"dynamicPreparedPrototypes", Value::FromUInt64(gi.m_DynamicPreparedPrototypes)},
                {"dynamicInitialRefits", Value::FromUInt64(gi.m_DynamicInitialRefits)},
                {"dynamicMovingBufferAllocations", Value::FromUInt64(gi.m_DynamicMovingBufferAllocations)},
                {"dynamicMovingArenaBytes", Value::FromUInt64(gi.m_DynamicMovingArenaBytes)},
                {"dynamicReusedMovingBytes", Value::FromUInt64(gi.m_DynamicReusedMovingBytes)},
                {"dynamicMovingGpuCopyBytes", Value::FromUInt64(gi.m_DynamicMovingGpuCopyBytes)},
                {"movingAvoidedStagingCopyBytes", Value::FromUInt64(gi.m_MovingAvoidedStagingCopyBytes)},
                {"movingBorrowedOpacityBytes", Value::FromUInt64(gi.m_MovingBorrowedOpacityBytes)},
                {"dynamicEntryBuilds", Value::FromUInt64(gi.m_DynamicEntryBuilds)},
                {"dynamicRetainedEntries", Value::FromUInt64(gi.m_DynamicRetainedEntries)},
                {"dynamicRetainedTriangles", Value::FromUInt64(gi.m_DynamicRetainedTriangles)},
                {"dynamicUploadRanges", Value::FromUInt64(gi.m_DynamicUploadRanges)},
                {"dynamicSharedPrototypes", Value::FromUInt64(gi.m_DynamicSharedPrototypeCount)},
                {"dynamicReferenceTriangles", Value::FromUInt64(gi.m_DynamicReferenceTriangles)},
                {"dynamicMaxPoseAge", Value::FromUInt64(gi.m_DynamicMaxPoseAge)},
                {"dynamicMaxProxyPoseErrorMeters", Value::FromDouble(gi.m_DynamicMaxProxyPoseError)},
                {"dynamicOpaqueBindAreaRatio", Value::FromDouble(gi.m_DynamicOpaqueAreaRatio)},
                {"dynamicSkinCellMeters", Value::FromDouble(gi.m_DynamicSkinCell)},
                {"dynamicSkinInterval", Value::FromUInt64(gi.m_DynamicSkinInterval)},
            });
        }

        struct TextureWarmupTrace
        {
            Ant::Render::StreamedTextureWarmupStats m_Total;
            Ant::Render::StreamedTextureWarmupStats m_PeakPerFrame;
            Value::Array m_Frames;
            std::uint64_t m_DroppedFrames = 0;

            void Add(std::uint64_t frame, const Ant::Render::StreamedTextureWarmupStats& stats)
            {
                if (!stats.m_Uploads)
                    return;
                m_Total.m_Uploads += stats.m_Uploads;
                m_Total.m_Bytes += stats.m_Bytes;
                m_Total.m_Milliseconds += stats.m_Milliseconds;
                m_PeakPerFrame.m_Uploads = std::max(m_PeakPerFrame.m_Uploads, stats.m_Uploads);
                m_PeakPerFrame.m_Bytes = std::max(m_PeakPerFrame.m_Bytes, stats.m_Bytes);
                m_PeakPerFrame.m_Milliseconds = std::max(m_PeakPerFrame.m_Milliseconds, stats.m_Milliseconds);
                if (m_Frames.size() == TraceFrames)
                {
                    ++m_DroppedFrames;
                    return;
                }
                m_Frames.push_back(Value::FromObject({
                    {"frame", Value::FromUInt64(frame)}, {"items", Value::FromUInt64(stats.m_Uploads)},
                    {"bytes", Value::FromUInt64(stats.m_Bytes)}, {"milliseconds", Value::FromDouble(stats.m_Milliseconds)},
                }));
            }

            Value Describe() const
            {
                const auto counts = [](const Ant::Render::StreamedTextureWarmupStats& stats) {
                    return Value::FromObject({
                        {"items", Value::FromUInt64(stats.m_Uploads)}, {"bytes", Value::FromUInt64(stats.m_Bytes)},
                        {"milliseconds", Value::FromDouble(stats.m_Milliseconds)},
                    });
                };
                return Value::FromObject({
                    {"total", counts(m_Total)}, {"peakPerFrame", counts(m_PeakPerFrame)},
                    {"frames", Value::FromArray(m_Frames)}, {"droppedFrames", Value::FromUInt64(m_DroppedFrames)},
                });
            }
        };

        // Keep attribution independent of the 600-frame Chrome trace. The
        // allocator can wait on a submission older than the CPU interval.
        // Completion callbacks may arrive on either side of that interval.
        struct GpuSample
        {
            std::uint64_t m_Frame = 0, m_Fence = 0;
            double m_Ms = 0;
            bool m_Truncated = false;
            std::array<Ant::RHI::GpuTimingRange, 4> m_Passes{};

            void Record(const Ant::RHI::GpuFrameTiming& frame)
            {
                m_Frame = frame.m_FrameNumber;
                m_Fence = frame.m_FenceValue;
                m_Ms = 0;
                m_Truncated = frame.m_bTruncated;
                // Select before copying strings. Reuse the ring's string storage.
                std::array<const Ant::RHI::GpuTimingRange*, 4> top{};
                for (const auto& range : frame.m_Ranges)
                {
                    if (range.m_Name == "Frame")
                    {
                        m_Ms = range.m_Milliseconds;
                        continue;
                    }
                    const auto* candidate = &range;
                    for (auto& entry : top)
                    {
                        if (!entry || candidate->m_Milliseconds > entry->m_Milliseconds)
                            std::swap(entry, candidate);
                        if (!candidate) break;
                    }
                }
                for (std::size_t i = 0; i < top.size(); ++i)
                    if (top[i]) m_Passes[i] = *top[i];
                    else m_Passes[i].m_Name.clear();
            }

            Value Describe() const
            {
                if (!m_Frame) return Value::Null();
                Value::Array passes;
                for (const auto& pass : m_Passes)
                    if (!pass.m_Name.empty())
                        passes.push_back(Value::FromObject({
                            {"name", Value::FromString(pass.m_Name)},
                            {"ms", Value::FromDouble(pass.m_Milliseconds)},
                            {"offsetMs", Value::FromDouble(pass.m_OffsetMilliseconds)}}));
                return Value::FromObject({
                    {"frame", Value::FromUInt64(m_Frame)}, {"fence", Value::FromUInt64(m_Fence)},
                    {"gpuMs", Value::FromDouble(m_Ms)}, {"truncated", Value::FromBool(m_Truncated)},
                    {"passes", Value::FromArray(std::move(passes))}});
            }
        };

        struct SlowInterval
        {
            double m_Ms = 0, m_FenceWaitMs = 0, m_CpuMs = 0, m_RecordMs = 0, m_PacketMs = 0;
            double m_ReturnWallMs = 0;
            std::uint64_t m_Frame = 0, m_Fence = 0, m_Completed = 0, m_Awaited = 0;
            std::array<double, RenderPhaseNames.size()> m_Phases{};
            GpuSample m_Submitted, m_Target, m_SlowestPending;

            void Match(const GpuSample& gpu)
            {
                if (!m_Frame || !gpu.m_Frame || !gpu.m_Fence) return;
                if (gpu.m_Frame == m_Frame && gpu.m_Fence == m_Fence)
                    m_Submitted = gpu;
                if (gpu.m_Fence == m_Awaited)
                    m_Target = gpu;
                if (gpu.m_Fence > m_Completed && gpu.m_Fence <= m_Awaited &&
                    gpu.m_Ms > m_SlowestPending.m_Ms)
                    m_SlowestPending = gpu;
            }

            Value Describe() const
            {
                Value::Array phases;
                for (std::size_t i = 0; i < m_Phases.size(); ++i)
                    if (m_Phases[i] >= 0)
                        phases.push_back(Value::FromObject({
                            {"name", Value::FromString(std::string(RenderPhaseNames[i]))},
                            {"ms", Value::FromDouble(m_Phases[i])}}));
                return Value::FromObject({
                    {"frame", Value::FromUInt64(m_Frame)}, {"fence", Value::FromUInt64(m_Fence)},
                    {"returnWallMs", Value::FromDouble(m_ReturnWallMs)},
                    {"intervalMs", Value::FromDouble(m_Ms)}, {"cpuToSubmitMs", Value::FromDouble(m_CpuMs)},
                    {"drawPacketMs", Value::FromDouble(m_PacketMs)}, {"recordMs", Value::FromDouble(m_RecordMs)},
                    {"phases", Value::FromArray(std::move(phases))}, {"fenceWaitMs", Value::FromDouble(m_FenceWaitMs)},
                    {"completedBeforeAcquire", Value::FromUInt64(m_Completed)},
                    {"waitFence", Value::FromUInt64(m_Awaited)}, {"waitTarget", m_Target.Describe()},
                    {"slowestPending", m_SlowestPending.Describe()}, {"submitted", m_Submitted.Describe()}});
            }
        };

        struct FrameExtremes
        {
            std::array<SlowInterval, 16> m_Intervals{};
            std::array<GpuSample, 16> m_SlowestGpu{};
            std::array<GpuSample, 64> m_Recent{};

            void Present(const Ant::Render::RenderFrameResult& render, double interval, double cpu, Clock::time_point start)
            {
                if (render.m_FrameNumber <= WarmupFrames) return;
                auto& slot = *std::ranges::min_element(m_Intervals, {}, &SlowInterval::m_Ms);
                if (interval <= slot.m_Ms) return;
                const auto& timing = render.m_Timing;
                const auto& usage = timing.m_RecordingResources;
                // Keep the same steady-clock origin as the prefix trace,
                // including when the slow return falls beyond its frame cap.
                slot = {.m_Ms = interval, .m_FenceWaitMs = timing.m_WaitMilliseconds, .m_CpuMs = cpu,
                    .m_RecordMs = timing.m_RecordMilliseconds, .m_PacketMs = timing.m_PacketMilliseconds,
                    .m_ReturnWallMs = Milliseconds(start, timing.m_CPUTimeline->m_PresentReturn),
                    .m_Frame = render.m_FrameNumber, .m_Fence = timing.m_SubmittedFenceValue,
                    .m_Completed = usage.m_CompletedBeforeAcquire, .m_Awaited = usage.m_AcquireWaitFence};
                for (std::size_t i = 0; i < slot.m_Phases.size(); ++i)
                    slot.m_Phases[i] = timing.m_CPUTimeline->m_Phases[i].m_Milliseconds;
                if (slot.m_Awaited)
                    for (const auto& gpu : m_Recent) slot.Match(gpu);
            }

            void Complete(const Ant::RHI::GpuFrameTiming& frame)
            {
                auto& gpu = m_Recent[frame.m_FrameNumber % m_Recent.size()];
                gpu.Record(frame);
                for (auto& slot : m_Intervals) slot.Match(gpu);
                if (gpu.m_Frame <= WarmupFrames) return;
                auto& slow = *std::ranges::min_element(m_SlowestGpu, {}, &GpuSample::m_Ms);
                if (gpu.m_Ms > slow.m_Ms) slow = gpu;
            }

            Value Describe() const
            {
                const auto ordered = [](auto data) {
                    std::ranges::sort(data, [](const auto& a, const auto& b) { return a.m_Ms > b.m_Ms; });
                    Value::Array samples;
                    for (const auto& item : data)
                        if (item.m_Frame) samples.push_back(item.Describe());
                    return Value::FromArray(std::move(samples));
                };
                return Value::FromObject({{"intervals", ordered(m_Intervals)}, {"gpu", ordered(m_SlowestGpu)}});
            }
        };

        struct CapturedFrame
        {
            double m_PresentInterval = 0, m_CpuToSubmit = 0;
            std::uint64_t m_Frame = 0, m_Fence = 0;
            AssetId m_Scene;
            double m_Stream = 0, m_Game = 0, m_Sync = 0, m_Packet = 0, m_Record = 0;
            double m_FenceWait = 0, m_PresentApi = 0;
            std::optional<double> m_Gpu;
            std::optional<Ant::Render::DiffuseGIStats> m_GI;
            std::optional<Ant::Render::SceneSyncStats> m_SyncStats;
            std::uint64_t m_ConstantBytes = 0, m_TransferBytes = 0;
            std::uint64_t m_TexturePageBytes = 0, m_GeometryPageBytes = 0;

            Value Describe() const
            {
                return Value::FromObject({
                    {"frame", Value::FromUInt64(m_Frame)}, {"fence", Value::FromUInt64(m_Fence)},
                    {"scene", Value::FromString(m_Scene.ToString())},
                    {"presentIntervalMs", m_PresentInterval >= 0 ? Value::FromDouble(m_PresentInterval) : Value::Null()},
                    {"cpuToSubmitMs", Value::FromDouble(m_CpuToSubmit)},
                    {"streamPumpMs", Value::FromDouble(m_Stream)}, {"gameTickMs", Value::FromDouble(m_Game)},
                    {"sceneSyncMs", Value::FromDouble(m_Sync)}, {"drawPacketMs", Value::FromDouble(m_Packet)},
                    {"recordMs", Value::FromDouble(m_Record)}, {"fenceWaitMs", Value::FromDouble(m_FenceWait)},
                    {"presentApiMs", Value::FromDouble(m_PresentApi)}, {"gpuMs", m_Gpu ? Value::FromDouble(*m_Gpu) : Value::Null()},
                    {"constantBytes", Value::FromUInt64(m_ConstantBytes)}, {"transferBytes", Value::FromUInt64(m_TransferBytes)},
                    {"texturePageBytes", Value::FromUInt64(m_TexturePageBytes)}, {"geometryPageBytes", Value::FromUInt64(m_GeometryPageBytes)},
                    {"gi", m_GI ? DescribeGI(*m_GI) : Value::Null()},
                    {"sceneResources", m_SyncStats ? Value::FromObject({
                        {"textureUploads", Value::FromUInt64(m_SyncStats->m_TextureUploads)},
                        {"textureUploadBytes", Value::FromUInt64(m_SyncStats->m_TextureUploadBytes)},
                        {"textureUploadMs", Value::FromDouble(m_SyncStats->m_TextureUploadMilliseconds)},
                        {"textureWarmupUploads", Value::FromUInt64(m_SyncStats->m_TextureWarmup.m_Uploads)},
                        {"textureWarmupBytes", Value::FromUInt64(m_SyncStats->m_TextureWarmup.m_Bytes)},
                        {"textureWarmupStagingBytes", Value::FromUInt64(m_SyncStats->m_TextureWarmup.m_StagingBytes)},
                        {"textureWarmupSubmissions", Value::FromUInt64(m_SyncStats->m_TextureWarmup.m_Submissions)},
                        {"textureWarmupMs", Value::FromDouble(m_SyncStats->m_TextureWarmup.m_Milliseconds)},
                        {"materialTraceAlphaExtractedBytes", Value::FromUInt64(m_SyncStats->m_MaterialTraceAlphaExtractedBytes)},
                        {"materialTraceAlphaPreparedReuses", Value::FromUInt64(m_SyncStats->m_MaterialTraceAlphaPreparedReuses)},
                        {"materialTraceAlphaExtractionMs", Value::FromDouble(m_SyncStats->m_MaterialTraceAlphaExtractionMilliseconds)},
                        {"textureReuses", Value::FromUInt64(m_SyncStats->m_TextureReuses)},
                        {"textureReusedBytes", Value::FromUInt64(m_SyncStats->m_TextureReusedBytes)},
                        {"textureContentReuses", Value::FromUInt64(m_SyncStats->m_TextureContentReuses)},
                        {"meshUploadBytes", Value::FromUInt64(m_SyncStats->m_MeshUploadBytes)},
                        {"meshUploadMs", Value::FromDouble(m_SyncStats->m_MeshUploadMilliseconds)},
                        {"meshWarmupCompletedMeshes", Value::FromUInt64(m_SyncStats->m_MeshWarmup.m_CompletedMeshes)},
                        {"meshWarmupChunks", Value::FromUInt64(m_SyncStats->m_MeshWarmup.m_Chunks)},
                        {"meshWarmupBytes", Value::FromUInt64(m_SyncStats->m_MeshWarmup.m_Bytes)},
                        {"meshWarmupPendingMeshes", Value::FromUInt64(m_SyncStats->m_MeshWarmup.m_PendingMeshes)},
                        {"meshWarmupPendingBytes", Value::FromUInt64(m_SyncStats->m_MeshWarmup.m_PendingBytes)},
                        {"meshWarmupMs", Value::FromDouble(m_SyncStats->m_MeshWarmup.m_Milliseconds)},
                        {"meshWarmupBackpressured", Value::FromBool(m_SyncStats->m_MeshWarmup.m_bBackpressured)},
                    }) : Value::Null()},
                });
            }
        };

        struct RegionChange
        {
            std::uint64_t m_ObservedFrame;
            std::vector<AssetId> m_Active;
            CapturedFrame m_Presented;
        };

        struct ControlDispatch
        {
            Clock::time_point m_At;
            AssetId m_Scene;
            Ant::Math::Vector3 m_Feet;
            double m_Yaw = 0, m_Pitch = 0;
            std::uint64_t m_FeedbackSteps = 0, m_GameplayStep = 0;
            std::uint32_t m_Key = 0;
        };

        struct ControlPresent
        {
            ControlDispatch m_Dispatch;
            Clock::time_point m_Shown;
            Ant::Math::Vector3 m_Feet;
            double m_Yaw = 0, m_Pitch = 0;
            std::uint64_t m_Frame = 0, m_GameplayStep = 0;
            bool m_bMovement = false;
        };

        struct WindowChange
        {
            Clock::time_point m_Request, m_Shown;
            std::uint32_t m_Width = 0, m_Height = 0;
            std::uint64_t m_Frame = 0;
        };

        Value Feet(const Ant::Math::Vector3& position)
        {
            return Value::FromArray({Value::FromDouble(position.X()), Value::FromDouble(position.Y()),
                                    Value::FromDouble(position.Z())});
        }

        Value DescribeControl(Clock::time_point epoch, const ControlPresent& control)
        {
            const auto& input = control.m_Dispatch;
            return Value::FromObject({
                {"kind", Value::FromString(control.m_bMovement ? "movement" : "look")},
                {"keyCode", Value::FromUInt64(input.m_Key)}, {"scene", Value::FromString(input.m_Scene.ToString())},
                {"dispatchWallMs", Value::FromDouble(Milliseconds(epoch, input.m_At))},
                {"presentWallMs", Value::FromDouble(Milliseconds(epoch, control.m_Shown))},
                {"inputToPresentMs", Value::FromDouble(Milliseconds(input.m_At, control.m_Shown))},
                {"presentFrame", Value::FromUInt64(control.m_Frame)},
                {"stepAtDispatch", Value::FromUInt64(input.m_GameplayStep)},
                {"stepAtPresent", Value::FromUInt64(control.m_GameplayStep)},
                {"feetAtDispatch", Feet(input.m_Feet)}, {"feetAtPresent", Feet(control.m_Feet)},
                {"yawAtDispatch", Value::FromDouble(input.m_Yaw)}, {"yawAtPresent", Value::FromDouble(control.m_Yaw)},
                {"pitchAtDispatch", Value::FromDouble(input.m_Pitch)}, {"pitchAtPresent", Value::FromDouble(control.m_Pitch)},
            });
        }

        Value DescribeTail(const Distribution& distribution)
        {
            return Value::FromObject({{"samples", Value::FromUInt64(distribution.m_Count)},
                {"p95Ms", distribution.Quantile(0.95)}, {"p99Ms", distribution.Quantile(0.99)},
                {"maxMs", distribution.m_Count ? Value::FromDouble(distribution.m_Peak) : Value::Null()}});
        }

        Value Stream(const PackageStreamStats& stats)
        {
            return Value::FromObject({
                {"payloadReads", Value::FromUInt64(stats.m_PayloadReads)},
                {"payloadBytes", Value::FromUInt64(stats.m_PayloadBytes)},
                {"readVerifyUs", Value::FromUInt64(stats.m_ReadAndVerifyMicroseconds)},
                {"decodeUs", Value::FromUInt64(stats.m_DecodeMicroseconds)},
                {"skinGIPreparedMeshes", Value::FromUInt64(stats.m_SkinGIPreparedMeshes)},
                {"skinGIPrepareUs", Value::FromUInt64(stats.m_SkinGIPrepareMicroseconds)},
                {"traceAlphaPreparedTextures", Value::FromUInt64(stats.m_TraceAlphaPreparedTextures)},
                {"traceAlphaPrepareBytes", Value::FromUInt64(stats.m_TraceAlphaPrepareBytes)},
                {"traceAlphaPrepareUs", Value::FromUInt64(stats.m_TraceAlphaPrepareMicroseconds)},
                {"blockingWaitUs", Value::FromUInt64(stats.m_BlockingWaitMicroseconds)},
                {"coalesced", Value::FromUInt64(stats.m_Coalesced)},
                {"canceled", Value::FromUInt64(stats.m_Canceled)},
                {"residentAssets", Value::FromUInt64(stats.m_ResidentAssets)},
                {"readyJobs", Value::FromUInt64(stats.m_ResidentAssets)},
                {"leasedJobs", Value::FromUInt64(stats.m_LeasedJobs)},
                {"queuedJobs", Value::FromUInt64(stats.m_QueuedJobs)},
                {"inFlightJobs", Value::FromUInt64(stats.m_InFlightJobs)},
                {"canceledInFlightJobs", Value::FromUInt64(stats.m_CanceledInFlightJobs)},
                {"failedJobs", Value::FromUInt64(stats.m_FailedJobs)},
                {"activeTickets", Value::FromUInt64(stats.m_ActiveTickets)},
            });
        }

        struct CollectedStreamEvent final
        {
            PackageStreamEvent m_Event;
            std::uint64_t m_Frame;
        };

        Value DescribeStreamEvent(const CollectedStreamEvent& sample)
        {
            constexpr std::array stages{"request", "dependsOn", "read", "decode", "release", "publish", "fail"};
            const auto& event = sample.m_Event;
            return Value::FromObject({
                {"ticket", Value::FromUInt64(event.m_Request)},
                {"work", Value::FromUInt64(event.m_Work)},
                {"asset", Value::FromString(event.m_Asset.ToString())},
                {"stage", Value::FromString(stages.at(static_cast<std::size_t>(event.m_Stage)))},
                {"timeUs", Value::FromUInt64(event.m_Microseconds)},
                {"durationUs", Value::FromUInt64(event.m_DurationMicroseconds)},
                {"thread", Value::FromUInt64(event.m_Thread)},
                {"priority", Value::FromUInt64(static_cast<std::uint64_t>(event.m_Priority))},
                {"frameCollected", Value::FromUInt64(sample.m_Frame)},
            });
        }

        void WriteFile(const std::filesystem::path& path, const Value& value,
                       std::optional<std::span<const CollectedStreamEvent>> streamEvents = std::nullopt)
        {
            if (!path.parent_path().empty())
                std::filesystem::create_directories(Ant::Core::ToNativeIoPath(path.parent_path()));
            std::ofstream file(Ant::Core::ToNativeIoPath(path), std::ios::binary);
            if (!file)
                throw std::runtime_error("could not open timings output " + PathText(path));
            const auto encoded = Ant::Json::Write(value, false);
            if (streamEvents)
            {
                if (encoded.size() < 2 || encoded.back() != '}')
                    throw std::runtime_error("could not encode timings object " + PathText(path));
                // Append the array as individual records to keep the exit-time trace heap bounded too.
                file.write(encoded.data(), static_cast<std::streamsize>(encoded.size() - 1));
                if (encoded.size() > 2) file.put(',');
                file << "\"assetStreamEvents\":[";
                bool first = true;
                for (const auto& event : *streamEvents)
                {
                    if (!first) file.put(',');
                    first = false;
                    file << Ant::Json::Write(DescribeStreamEvent(event), false);
                }
                file << "]}\n";
            }
            else
                file << encoded << '\n';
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
        static constexpr std::size_t FeatureLimit = 3600;
        explicit State(Clock::time_point start) : m_Start(start)
        {
            // json values own nested objects. A geometric reallocation copies
            // every historical feature tree and creates artificial long frames.
            m_RenderFeatures.reserve(FeatureLimit);
            m_TextureWarmup.m_Frames.reserve(TraceFrames);
            m_CPU.reserve(TraceFrames * 104);
            m_GPU.reserve(TraceFrames * 40);
            m_Returns.reserve(CadenceLimit);
#if defined(_WIN32)
            LARGE_INTEGER counter{}, frequency{};
            if (QueryPerformanceFrequency(&frequency))
            {
                const auto before = Clock::now();
                const bool sampled = QueryPerformanceCounter(&counter) != 0;
                const auto after = Clock::now();
                if (sampled && frequency.QuadPart > 0)
                {
                    m_QpcTicks = static_cast<std::uint64_t>(counter.QuadPart);
                    m_QpcFrequency = static_cast<std::uint64_t>(frequency.QuadPart);
                    m_QpcAnchor = before + (after - before) / 2;
                }
            }
#endif
        }

        void CpuSlice(std::string_view name, Clock::time_point start, Clock::time_point end,
            std::uint64_t frame = 0, std::uint64_t fence = 0, AssetId scene = {})
        {
            if (m_CPU.size() < TraceFrames * 104 && start != Clock::time_point{} && end >= start)
                m_CPU.push_back({std::string(name), Milliseconds(m_Start, start) * 1000,
                    Milliseconds(start, end) * 1000, frame, fence, scene});
        }

        Clock::time_point m_Start, m_FirstPresent, m_LastPresent, m_PendingSince, m_LookSince;
        RuntimeTraceMode m_Mode;
        PacingStats m_Pacing;
        std::uint32_t m_ConfiguredWindowFrameLatency = 0;
        std::uint64_t m_WindowMessageWakeups = 0;
        std::array<std::uint64_t, static_cast<std::size_t>(Ant::RHI::FrameOpportunity::Count)> m_WindowWaitResults{};
        std::filesystem::path m_Root;
        std::string m_ExecutableHash,m_ShaderHash,m_ManifestHash;
        std::string m_Rhi, m_Adapter, m_Driver;
        std::map<AssetId, std::string> m_ScenePaths;
        std::map<AssetId, Region> m_Regions;
        AssetId m_PreviousViewScene;
        double m_PreviousYaw = 0, m_PreviousPitch = 0;
        bool m_bPreviousView = false;
        Region m_All;
        TextureWarmupTrace m_TextureWarmup;
        std::array<CapturedFrame, 16> m_Longest{};
        FrameExtremes m_Extremes;
        // Two scalars per real return. Keep a longer clock series than
        // the full event trace without building JSON on the hot path.
        std::vector<std::pair<std::uint64_t, double>> m_Returns;
        std::uint64_t m_OmittedReturns = 0;
        std::array<GraphicsLink, 64> m_Links{};
        std::optional<std::uint64_t> m_GpuOrigin;
        std::uint64_t m_Frequency = 0, m_GpuMatched = 0, m_GpuUnmatched = 0, m_GpuEvicted = 0,
                      m_GpuTruncated = 0, m_ResizeRequests = 0, m_PeakWorkingSet = 0, m_PeakCommit = 0;
        std::uint64_t m_MetadataBytes = 0, m_IndexOpenUs = 0;
        std::uint32_t m_ActualWidth = 0, m_ActualHeight = 0;
        std::vector<Slice> m_CPU, m_GPU;
        Value::Array m_Publications;
        std::vector<CollectedStreamEvent> m_StreamEvents;
        std::vector<RegionChange> m_RegionChanges;
        std::size_t m_NextUnpresentedChange = 0;
        std::uint64_t m_DroppedRegionChanges = 0;
        Value::Array m_RenderFeatures;
        Value::Array m_LightingPresets;
        std::vector<AssetId> m_PreviousActiveRegions;
        std::uint64_t m_DroppedStreamEvents = 0;
        Clock::time_point m_LastStreamingHealth;
        std::optional<Value> m_FirstStreamingHealth;
        std::deque<Value> m_NewestStreamingHealth;
        std::uint64_t m_DroppedStreamingHealth = 0, m_LastPresentedFrame = 0;
        std::array<std::optional<ControlDispatch>, 2> m_PendingControls;
        std::vector<ControlPresent> m_Controls;
        std::vector<WindowChange> m_WindowChanges;
        Clock::time_point m_QpcAnchor;
        std::uint64_t m_QpcTicks = 0, m_QpcFrequency = 0;
    };

    RuntimeFrameTrace::RuntimeFrameTrace(Clock::time_point start) : m_State(Ant::MakeUnique<State>(start)) {}
    RuntimeFrameTrace::~RuntimeFrameTrace() = default;

    void RuntimeFrameTrace::Configure(const std::filesystem::path& packageRoot, const RuntimeManifest& manifest,
        const RuntimeTraceMode& mode)
    {
        m_State->m_Mode = mode;
        m_State->m_Root = packageRoot;
        m_State->m_ExecutableHash=manifest.m_Executable.m_Sha256;
        m_State->m_ManifestHash=manifest.m_VerifiedManifestHash;
        if (manifest.m_ShaderArtifact) m_State->m_ShaderHash=manifest.m_ShaderArtifact->m_Sha256;
        m_State->m_MetadataBytes = manifest.m_MetadataBytes;
        m_State->m_IndexOpenUs = manifest.m_IndexOpenMicroseconds;
        for (const auto& asset : manifest.m_Assets)
        {
            if (asset.m_Type == Ant::Asset::AssetType::Scene)
                m_State->m_ScenePaths.emplace(asset.m_Id, asset.m_LogicalPath.ToString());
        }
    }

    void RuntimeFrameTrace::NoteDevice(std::string_view rhi, std::string adapter, std::string driver,
        std::uint32_t activeWindowFrameLatency)
    {
        m_State->m_Rhi = rhi;
        m_State->m_Adapter = std::move(adapter);
        m_State->m_Driver = std::move(driver);
        m_State->m_ConfiguredWindowFrameLatency = activeWindowFrameLatency;
    }

    void RuntimeFrameTrace::LightingPreset(std::string_view name)
    {
        if (m_State->m_LightingPresets.size() < TraceFrames)
            m_State->m_LightingPresets.push_back(Value::FromObject({
                {"frame", Value::FromUInt64(m_State->m_All.m_Presented + 1)}, {"preset", Value::FromString(std::string(name))},
            }));
    }

    void RuntimeFrameTrace::Phase(std::string_view name, Clock::time_point start)
    {
        m_State->CpuSlice(name, start, Clock::now());
    }

    void RuntimeFrameTrace::Resize(std::uint32_t width, std::uint32_t height)
    {
        auto& state = *m_State;
        ++state.m_ResizeRequests;
        const auto at = Clock::now();
        if (state.m_WindowChanges.size() < TraceFrames)
            state.m_WindowChanges.push_back({.m_Request = at, .m_Width = width, .m_Height = height});
        if (state.m_All.m_Presented < TraceFrames && state.m_ResizeRequests <= TraceFrames)
        {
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
            state.m_PendingControls = {};
            return;
        }
        if (event.m_Type == InputEventType::KeyUp)
            for (auto& pending : state.m_PendingControls)
                if (pending && pending->m_Key == event.m_Key.m_KeyCode) pending.reset();
        const bool mouse = event.m_Type == InputEventType::MouseDelta &&
            (event.m_Mouse.m_X != 0 || event.m_Mouse.m_Y != 0);
        if (handled && mouse && state.m_LookSince == Clock::time_point{})
            state.m_LookSince = Clock::now();
    }

    void RuntimeFrameTrace::LiveInput(const Ant::Application::InputEvent& event, GameplayInputFeedback feedback,
        Clock::time_point dispatched, AssetId scene, const GameplaySnapshot& view)
    {
        if (feedback == GameplayInputFeedback::None) return;
        auto& state = *m_State;
        const bool movement = feedback == GameplayInputFeedback::Movement;
        auto& pending = state.m_PendingControls[movement ? 0 : 1];
        const auto count = movement ? view.m_LiveMovementSteps : view.m_LiveLookSteps;
        if (pending && pending->m_Scene == scene && pending->m_FeedbackSteps == count)
            return;
        const auto key = event.m_Type == Ant::Application::InputEventType::KeyDown ? event.m_Key.m_KeyCode : 0u;
        pending = ControlDispatch{dispatched, scene, view.m_Position, view.m_Yaw, view.m_Pitch, count, view.m_Steps, key};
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

    void RuntimeFrameTrace::RegionStreaming(std::span<const PackageStreamEvent> events,
        std::span<const AssetId> active)
    {
        auto& state = *m_State;
        if (!std::ranges::equal(state.m_PreviousActiveRegions, active))
        {
            state.m_PreviousActiveRegions.assign(active.begin(), active.end());
            if (state.m_RegionChanges.size() < TraceFrames)
                state.m_RegionChanges.push_back({state.m_All.m_Presented + 1, state.m_PreviousActiveRegions, {}});
            else
                ++state.m_DroppedRegionChanges;
        }
        const auto accepted = std::min(events.size(), StreamEventLimit - state.m_StreamEvents.size());
        for (const auto& event : events.first(accepted))
            state.m_StreamEvents.push_back({event, state.m_All.m_Presented + 1});
        state.m_DroppedStreamEvents += events.size() - accepted;
    }

    void RuntimeFrameTrace::SampleStreamingHealth(const GameInstance& game, bool preEndPlay)
    {
        auto& state = *m_State;
        const auto started = Clock::now();
        if (!preEndPlay && state.m_LastStreamingHealth != Clock::time_point{} &&
            started - state.m_LastStreamingHealth < StreamingHealthInterval)
            return;
        const auto stream = game.GetStreamStats();
        const auto sampled = Clock::now();
        const auto* gameplay = game.GetGameplay();
        const auto liveManaged = gameplay ? Value::FromUInt64(gameplay->GetLiveManagedComponentCount()) : Value::Null();
        Value::Array regions;
        for (const auto id : game.GetActiveRegions()) regions.push_back(Value::FromString(id.ToString()));
        const auto pendingRegions = game.GetPendingRegionCount();
        const auto pendingScene = game.HasPendingScene();
        const auto actors = game.GetWorld().GetActorCount();
        auto observation = Value::FromObject({
            {"wallMs", Value::FromDouble(Milliseconds(state.m_Start, sampled))},
            {"sampleReadUs", Value::FromDouble(Milliseconds(started, Clock::now()) * 1000.0)},
            {"presentFrame", Value::FromUInt64(state.m_LastPresentedFrame)},
            {"phase", Value::FromString(preEndPlay ? "preEndPlay" : "presented")},
            {"scene", Value::FromString(game.GetActiveScene().ToString())},
            {"activeRegions", Value::FromArray(std::move(regions))},
            {"pendingRegions", Value::FromUInt64(pendingRegions)},
            {"pendingScene", Value::FromBool(pendingScene)},
            {"worldActors", Value::FromUInt64(actors)},
            {"liveManagedComponents", liveManaged},
            {"stream", Stream(stream)},
        });
        state.m_LastStreamingHealth = started;
        if (!state.m_FirstStreamingHealth)
            state.m_FirstStreamingHealth.emplace(std::move(observation));
        else
        {
            if (state.m_NewestStreamingHealth.size() == StreamingHealthLimit - 1)
            {
                state.m_NewestStreamingHealth.pop_front();
                ++state.m_DroppedStreamingHealth;
            }
            state.m_NewestStreamingHealth.push_back(std::move(observation));
        }
    }

    void RuntimeFrameTrace::Present(const Frame& frame, const Ant::Render::RenderFrameResult& render,
        const Ant::Render::SceneRenderStats* stats, const Ant::Render::VirtualRenderingStats& virtualStats,
        const Ant::Render::SceneSyncStats* syncStats)
    {
        auto& state = *m_State;
        if (render.m_bPresented) state.m_LastPresentedFrame = render.m_FrameNumber;
        if (frame.m_Pacing) state.m_Pacing.Add(*frame.m_Pacing, render.m_bPresented);
        const auto& wait = frame.m_WindowWait;
        ++state.m_WindowWaitResults[static_cast<std::size_t>(wait.m_Result)];
        state.m_WindowMessageWakeups += wait.m_MessageWakeups;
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
        if (!state.m_WindowChanges.empty())
        {
            auto& last = state.m_WindowChanges.back();
            if (!last.m_Frame && last.m_Width == state.m_ActualWidth && last.m_Height == state.m_ActualHeight)
            {
                last.m_Frame = number;
                last.m_Shown = present;
            }
        }
        if (frame.m_bHasView && !frame.m_bRouteView && !state.m_Mode.m_bReplay)
        {
            for (std::size_t index = 0; index < state.m_PendingControls.size(); ++index)
            {
                auto& pending = state.m_PendingControls[index];
                if (!pending) continue;
                if (pending->m_Scene != frame.m_Scene)
                {
                    pending.reset();
                    continue;
                }
                const bool movement = index == 0;
                if ((movement ? frame.m_LiveMovementSteps : frame.m_LiveLookSteps) <= pending->m_FeedbackSteps)
                    continue;
                const auto shift = frame.m_Position - pending->m_Feet;
                const bool changed = movement ? std::hypot(shift.X(), shift.Y()) > 1e-5 :
                    frame.m_Yaw != pending->m_Yaw || frame.m_Pitch != pending->m_Pitch;
                if (!changed || present < pending->m_At) continue;
                if (state.m_Controls.size() < 256)
                {
                    state.m_Controls.push_back({*pending, present, frame.m_Position, frame.m_Yaw, frame.m_Pitch,
                                               number, frame.m_GameplayStep, movement});
                    std::cout << "AntLiveControl " << Ant::Json::Write(DescribeControl(state.m_Start, state.m_Controls.back()), false)
                              << '\n' << std::flush;
                }
                state.CpuSlice(movement ? "LiveMovementInputToPresent" : "LiveLookInputToPresent", pending->m_At,
                               present, number, fence, frame.m_Scene);
                pending.reset();
            }
        }
        auto& region = state.m_Regions[frame.m_Scene];
        if (syncStats) state.m_TextureWarmup.Add(number, syncStats->m_TextureWarmup);

        const double critical = Milliseconds(frame.m_Start, timeline.m_RenderStart) + t.m_RenderToSubmitMilliseconds;
        const double interval = state.m_LastPresent == Clock::time_point{} ? -1 :
            Milliseconds(state.m_LastPresent, present);
        state.m_Extremes.Present(render, interval, critical, state.m_Start);
        if (state.m_Returns.size() < CadenceLimit)
            state.m_Returns.emplace_back(number, Milliseconds(state.m_Start, present));
        else
            ++state.m_OmittedReturns;
        const auto firstChange = state.m_NextUnpresentedChange;
        const auto changeCount = state.m_RegionChanges.size() - firstChange;
        CapturedFrame* retainedLongFrame = nullptr;
        if (interval > 2 * PresentBudget)
        {
            auto shortest = std::ranges::min_element(state.m_Longest, {}, &CapturedFrame::m_PresentInterval);
            if (interval > shortest->m_PresentInterval)
                retainedLongFrame = &*shortest;
        }
        if (changeCount || retainedLongFrame)
        {
            CapturedFrame observed{.m_PresentInterval = interval, .m_CpuToSubmit = critical, .m_Frame = number,
                .m_Fence = fence, .m_Scene = frame.m_Scene,
                .m_Stream = Milliseconds(frame.m_Start, frame.m_AfterStreaming),
                .m_Game = Milliseconds(frame.m_AfterStreaming, frame.m_AfterGame),
                .m_Sync = t.m_SyncMilliseconds, .m_Packet = t.m_PacketMilliseconds,
                .m_Record = t.m_RecordMilliseconds, .m_FenceWait = t.m_WaitMilliseconds,
                .m_PresentApi = t.m_PresentMilliseconds,
                .m_ConstantBytes = t.m_RecordingResources.m_ConstantUploads.m_CopiedBytes,
                .m_TransferBytes = t.m_RecordingResources.m_TransferUploads.m_CopiedBytes,
                .m_TexturePageBytes = virtualStats.m_TextureUploadedBytes,
                .m_GeometryPageBytes = virtualStats.m_GeometryUploadedBytes};
            if (stats && state.m_Mode.m_bGI) observed.m_GI = stats->m_DiffuseGI;
            if (syncStats) observed.m_SyncStats = *syncStats;
            for (std::size_t i = firstChange; i < state.m_RegionChanges.size(); ++i)
                state.m_RegionChanges[i].m_Presented = observed;
            state.m_NextUnpresentedChange = state.m_RegionChanges.size();
            if (retainedLongFrame) *retainedLongFrame = observed;
        }
        if (fence && state.m_Rhi == "d3d12")
        {
            auto& link = state.m_Links[number % state.m_Links.size()];
            if (link.m_Frame != 0)
                ++state.m_GpuEvicted;
            link = {number, fence, frame.m_Scene, firstChange, changeCount, retainedLongFrame != nullptr};
        }
        const bool sameView = frame.m_bHasView && state.m_bPreviousView && state.m_PreviousViewScene == frame.m_Scene;
        const bool rotated = sameView &&
            (frame.m_Yaw != state.m_PreviousYaw || frame.m_Pitch != state.m_PreviousPitch);
        const double rotation = rotated ? Milliseconds(frame.m_AfterStreaming, present) : -1;
        const double input = rotated && !frame.m_bRouteView && state.m_LookSince != Clock::time_point{} ?
            Milliseconds(state.m_LookSince, present) : -1;

        for (auto* target : {&state.m_All, &region})
        {
            ++target->m_Presented;
            target->m_AcceptedPresents += render.m_PresentReturn.has_value();
            target->m_Fences += fence != 0;
            target->m_VideoMemory.Add(t.m_RecordedVideoMemory);
            target->m_ConstantUploads.Add(t.m_RecordingResources.m_ConstantUploads, number);
            target->m_TransferUploads.Add(t.m_RecordingResources.m_TransferUploads, number);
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
            values[WindowFrameWaitMetric].Add(std::chrono::duration<double, std::milli>(wait.m_NativeWait).count());
            values[FrameStartToPresent].Add(Milliseconds(wait.m_FrameStart, present));
            values[Rotation].Add(rotation);
            values[InputRotation].Add(input);
            target->m_CpuLong += critical > CpuBudget;
            target->m_Above60 += interval > PresentBudget;
            target->m_Above30 += interval > 2 * PresentBudget;
            target->m_Above50Ms += interval > 50;
            target->m_Above100Ms += interval > 100;
        }

        if (number <= TraceFrames || (number % 15 == 0 && state.m_RenderFeatures.size() < State::FeatureLimit))
        {
            if (stats && (stats->m_ScreenOcclusionWidth != 0 || state.m_Mode.m_bGI || state.m_Mode.m_bVT || state.m_Mode.m_bVSM || state.m_Mode.m_bVG ||
                stats->m_LocalLights.m_ActiveAuthored != 0 || stats->m_LocalLights.m_ActiveOptions != 0))
            {
                const auto& gi = stats->m_DiffuseGI;
                const auto& shadow = stats->m_VirtualShadow;
                const auto& localLights = stats->m_LocalLights;
                Value::Array events;
                for (const auto& event:frame.m_GameplayEvents)
                    events.push_back(Value::FromObject({{"step",Value::FromUInt64(event.m_Step)},
                        {"event",Value::FromString(event.m_Name)},{"subject",Value::FromString(event.m_Subject)}}));
                const auto& action=frame.m_Controls;
                state.m_RenderFeatures.push_back(Value::FromObject({
                    {"frame", Value::FromUInt64(number)},
                    {"scene", Value::FromString(frame.m_Scene.ToString())},
                    {"submittedFence", Value::FromUInt64(fence)},
                    {"acquireWaitFence", Value::FromUInt64(t.m_RecordingResources.m_AcquireWaitFence)},
                    {"fenceWaitMs", Value::FromDouble(t.m_WaitMilliseconds)},
                    {"presentMs", Value::FromDouble(t.m_PresentMilliseconds)},
                    {"firstStep", Value::FromUInt64(frame.m_FirstStep<=frame.m_GameplayStep ? frame.m_FirstStep : 0)},
                    {"lastStep", Value::FromUInt64(frame.m_GameplayStep)},
                    {"lastAction", Value::FromObject({{"forward",Value::FromInt64(action.m_MoveForward)},
                        {"right",Value::FromInt64(action.m_MoveRight)},{"lookX",Value::FromInt64(action.m_LookX)},
                        {"lookY",Value::FromInt64(action.m_LookY)},{"interact",Value::FromBool(action.m_bInteract)},
                        {"jump",Value::FromBool(action.m_bJump)},{"sprint",Value::FromBool(action.m_bSprint)}})},
                    {"events",Value::FromArray(std::move(events))},
                    {"omittedEvents",Value::FromUInt64(frame.m_DiscardedEvents)},
                    {"visiblePrimitives", Value::FromUInt64(stats->m_VisiblePrimitiveCount)},
                    {"foliage",Value::FromObject({
                        {"resident",Value::FromUInt64(stats->m_FoliageResident)},
                        {"distanceCulled",Value::FromUInt64(stats->m_FoliageDistanceCulled)},
                        {"silhouette",Value::FromUInt64(stats->m_FoliageVisible[0])},
                        {"middle",Value::FromUInt64(stats->m_FoliageVisible[1])},
                        {"near",Value::FromUInt64(stats->m_FoliageVisible[2])}
                    })},
                    {"transientPool", Value::FromObject({
                        {"reservedBytes", Value::FromUInt64(t.m_TransientResources.m_ReservedBytes)},
                        {"budgetBytes", Value::FromUInt64(t.m_TransientResources.m_BudgetBytes)},
                        {"waits", Value::FromUInt64(t.m_TransientResources.m_BudgetWaits)},
                        {"orderedReuses", Value::FromUInt64(t.m_TransientResources.m_OrderedReuses)},
                        {"allocations", Value::FromUInt64(t.m_TransientResources.m_Allocations)},
                        {"evictions", Value::FromUInt64(t.m_TransientResources.m_Evictions)},
                    })},
                    {"nonVirtualSurfaceTriangles", Value::FromUInt64(stats->m_SurfaceTriangles)},
                    {"rasterRanges", Value::FromObject({
                        {"buildTriangles", Value::FromUInt64(stats->m_RasterRangeBuildTriangles)},
                        {"cameraRejectedTriangles", Value::FromUInt64(stats->m_CameraRejectedTriangles)},
                        {"shadowRejectedTriangles", Value::FromUInt64(stats->m_ShadowRejectedTriangles)},
                    })},
                    {"surfaceDrawCalls", Value::FromUInt64(stats->m_DrawCount)},
                {"instancedSurfaceDraws", Value::FromUInt64(stats->m_InstancedSurfaceDraws)},
                {"instancedSurfaceObjects", Value::FromUInt64(stats->m_InstancedSurfaceObjects)},
                    {"positionSource", Value::FromString(frame.m_bRouteView ? "route camera" : frame.m_bHasView ? "player feet" : "unavailable")},
                    {"resourceReleases", Value::FromObject({
                        {"dispatched", Value::FromUInt64(t.m_ResourceReleases.m_Dispatched)},
                        {"completed", Value::FromUInt64(t.m_ResourceReleases.m_Completed)},
                        {"inline", Value::FromUInt64(t.m_ResourceReleases.m_Inline)},
                        {"peakBatch", Value::FromUInt64(t.m_ResourceReleases.m_PeakBatch)},
                        {"workerMs", Value::FromDouble(t.m_ResourceReleases.m_WorkerMilliseconds)}
                    })},
                    {"dxgiLocalBytes", t.m_RecordedVideoMemory.m_bAvailable ?
                        Value::FromUInt64(t.m_RecordedVideoMemory.m_LocalBytes) : Value::Null()},
                    {"position", Value::FromArray({Value::FromDouble(frame.m_Position.X()), Value::FromDouble(frame.m_Position.Y()),
                        Value::FromDouble(frame.m_Position.Z())})},
                    {"yaw", Value::FromDouble(frame.m_Yaw)}, {"pitch", Value::FromDouble(frame.m_Pitch)},
                    {"activeRegions", Value::FromUInt64(state.m_PreviousActiveRegions.size())},
                    {"subject", Value::FromString(frame.m_Subject)}, {"subjectResolved", Value::FromBool(frame.m_bSubjectResolved)},
                    {"temporal", Value::FromObject({
                        {"enabled", Value::FromBool(stats->m_bTemporalAA)},
                        {"validHistory", Value::FromBool(stats->m_bTemporalHistoryValid)},
                        {"photographicCamera", Value::FromBool(stats->m_bPhotographicCamera)},
                        {"meterHistoryValid", Value::FromBool(stats->m_bMeterHistoryValid)},
                        {"meterDeltaSeconds", Value::FromDouble(stats->m_MeterSeconds)},
                        {"motionRigidSections", Value::FromUInt64(stats->m_MotionRigid)},
                        {"motionSkinnedSections", Value::FromUInt64(stats->m_MotionSkinned)},
                        {"motionWindSections", Value::FromUInt64(stats->m_MotionWind)},
                        {"motionReactiveSections", Value::FromUInt64(stats->m_MotionReactive)},
                        {"motionDiscontinuities", Value::FromUInt64(stats->m_MotionDiscontinuities)},
                        {"motionDraws", Value::FromUInt64(stats->m_MotionDraws)},
                        {"motionBytes", Value::FromUInt64(stats->m_MotionBytes)},
                        {"exposureRangeEV", Value::FromDouble(stats->m_CameraExposureRangeEV)},
                        {"focusMeters", Value::FromDouble(stats->m_CameraFocusMeters)},
                        {"localSourceRadius", Value::FromDouble(stats->m_LocalShadowSourceRadius)},
                        {"foliageWindMeters", Value::FromDouble(stats->m_FoliageWind)},
                        {"skinDiffusion", Value::FromBool(stats->m_bSkinDiffusion)},
                        {"screenReflections", Value::FromBool(stats->m_bScreenReflections)}})},
                    {"localShadows", Value::FromObject({
                        {"lights", Value::FromUInt64(stats->m_LocalShadowLights)},
                        {"renderedFaces", Value::FromUInt64(stats->m_LocalShadowFaces)},
                        {"reusedFaces", Value::FromUInt64(stats->m_LocalShadowCached)},
                        {"stationaryFills", Value::FromUInt64(stats->m_LocalStaticFills)},
                        {"stationaryRestores", Value::FromUInt64(stats->m_LocalStaticRestores)},
                        {"windCasters", Value::FromUInt64(stats->m_LocalShadowWindCasters)},
                        {"windFaces", Value::FromUInt64(stats->m_LocalShadowWindFaces)},
                        {"windRangeBuildTriangles", Value::FromUInt64(stats->m_WindRangeBuildTriangles)},
                        {"windInputTriangles", Value::FromUInt64(stats->m_LocalWindInputTriangles)},
                        {"windRejectedTriangles", Value::FromUInt64(stats->m_LocalWindRejectedTriangles)},
                        {"bytes", Value::FromUInt64(stats->m_LocalShadowBytes)}})},
                    {"screenOcclusion", Value::FromObject({
                        {"width", Value::FromUInt64(stats->m_ScreenOcclusionWidth)},
                        {"height", Value::FromUInt64(stats->m_ScreenOcclusionHeight)},
                        {"ambientRadiusMeters", Value::FromDouble(stats->m_ScreenAORadius)},
                        {"screenDiffuseStrength", Value::FromDouble(stats->m_ScreenDiffuseStrength)},
                        {"contactLengthMeters", Value::FromDouble(stats->m_SunContactLength)}})},
                    {"localLights", Value::FromObject({
                        {"activeAuthored", Value::FromUInt64(localLights.m_ActiveAuthored)},
                        {"activeOptions", Value::FromUInt64(localLights.m_ActiveOptions)},
                        {"directSubmitted", Value::FromUInt64(localLights.m_DirectSubmitted)},
                        {"directMembershipDigest", Value::FromString(std::to_string(localLights.m_DirectMembershipDigest))},
                        {"directBufferUploadBytes", Value::FromUInt64(localLights.m_DirectBufferUploadBytes)},
                    })},
                    {"gi", DescribeGI(gi)},
                    {"vsm", Value::FromObject({
                        {"requestedPages", Value::FromUInt64(shadow.m_RequestedPages)},
                        {"nearRequestedPages", Value::FromUInt64(shadow.m_NearRequestedPages)},
                        {"outsideWindowFallbackPages", Value::FromUInt64(shadow.m_OutsideWindowFallbackPages)},
                        {"poolFallbackPages", Value::FromUInt64(shadow.m_PoolFallbackPages)},
                        {"updateBudget", Value::FromUInt64(shadow.m_UpdateBudget)},
                        {"updateCandidates", Value::FromUInt64(shadow.m_UpdateCandidates)},
                        {"scheduledPages", Value::FromUInt64(shadow.m_ScheduledPages)},
                        {"deferredPages", Value::FromUInt64(shadow.m_DeferredPages)},
                        {"renderedPages", Value::FromUInt64(shadow.m_RenderedPages)},
                        {"reusedPages", Value::FromUInt64(shadow.m_ReusedPages)},
                        {"invalidatedPages", Value::FromUInt64(shadow.m_InvalidatedPages)},
                        {"restoredVisiblePages", Value::FromUInt64(shadow.m_RestoredVisiblePages)},
                        {"windCasters", Value::FromUInt64(shadow.m_WindCasters)},
                        {"residencyRefreshPages", Value::FromUInt64(shadow.m_ResidencyRefreshPages)},
                        {"deferredResidencyPages", Value::FromUInt64(shadow.m_DeferredResidencyPages)},
                        {"evictedPages", Value::FromUInt64(shadow.m_EvictedPages)},
                        {"fallbackPages", Value::FromUInt64(shadow.m_FallbackPages)},
                        {"transitioningPages", Value::FromUInt64(shadow.m_TransitioningPages)},
                        {"physicalCapacity", Value::FromUInt64(shadow.m_PhysicalCapacity)},
                        {"residentPages", Value::FromUInt64(shadow.m_ResidentPages)},
                        {"atlasBytes", Value::FromUInt64(shadow.m_AtlasBytes)},
                        {"coarseResolution", Value::FromUInt64(shadow.m_CoarseFallbackResolution)},
                        {"coarseBytes", Value::FromUInt64(shadow.m_CoarseFallbackBytes)},
                        {"pageTableUploadBytes", Value::FromUInt64(shadow.m_PageTableUploadBytes)},
                        {"pageTableAllocations", Value::FromUInt64(shadow.m_PageTableAllocations)},
                    })},
                    {"virtualResources", Value::FromObject({
                        {"pagePools", Value::FromObject({
                            {"linear", DescribeVirtualPagePool(virtualStats.m_PagePools[0])},
                            {"srgb", DescribeVirtualPagePool(virtualStats.m_PagePools[1])},
                            {"geometry", DescribeVirtualPagePool(virtualStats.m_PagePools[2])},
                        })},
                        {"textureResidentPages", Value::FromUInt64(virtualStats.m_TextureResidentPages)},
                        {"texturePeakResidentBytes", Value::FromUInt64(virtualStats.m_TexturePeakResidentBytes)},
                        {"texturePoolBytes", Value::FromUInt64(virtualStats.m_TexturePoolBytes)},
                        {"textureTablesCreated", Value::FromUInt64(virtualStats.m_TextureTablesCreated)},
                        {"textureTablesPrimed", Value::FromUInt64(virtualStats.m_TextureTablesPrimed)},
                        {"textureTableWarmHits", Value::FromUInt64(virtualStats.m_TextureTableWarmHits)},
                        {"geometryTablesCreated", Value::FromUInt64(virtualStats.m_GeometryTablesCreated)},
                        {"geometryTablesPrimed", Value::FromUInt64(virtualStats.m_GeometryTablesPrimed)},
                        {"geometryTableWarmHits", Value::FromUInt64(virtualStats.m_GeometryTableWarmHits)},
                        {"geometryPrimeUploadBytes", Value::FromUInt64(virtualStats.m_GeometryPrimeUploadBytes)},
                        {"textureAncestorTableBytes", Value::FromUInt64(virtualStats.m_TextureAncestorTableBytes)},
                        {"textureFeedbackPages", Value::FromUInt64(virtualStats.m_TextureFeedbackPages)},
                        {"textureFeedbackPagesByMip", DescribeLevelCounts(virtualStats.m_TextureFeedbackPagesByMip)},
                        {"textureMissingPagesByMip", DescribeLevelCounts(virtualStats.m_TextureMissingPagesByMip)},
                        {"textureMissingPages", Value::FromUInt64(virtualStats.m_TextureMissingPages)},
                        {"shadowTextureFeedbackPages", Value::FromUInt64(virtualStats.m_ShadowTextureFeedbackPages)},
                        {"shadowTextureResidentFeedbackPages", Value::FromUInt64(virtualStats.m_ShadowTextureResidentFeedbackPages)},
                        {"textureEvictions", Value::FromUInt64(virtualStats.m_TextureEvictions)},
                        {"textureUploadedBytes", Value::FromUInt64(virtualStats.m_TextureUploadedBytes)},
                        {"geometryResidentPages", Value::FromUInt64(virtualStats.m_GeometryResidentPages)},
                        {"geometryPeakResidentBytes", Value::FromUInt64(virtualStats.m_GeometryPeakResidentBytes)},
                        {"geometryPoolBytes", Value::FromUInt64(virtualStats.m_GeometryPoolBytes)},
                        {"geometryGroupIndexBytes", Value::FromUInt64(virtualStats.m_GeometryGroupIndexBytes)},
                        {"geometryInputClusters", Value::FromUInt64(virtualStats.m_GeometryInputClusters)},
                        {"geometryCandidateClusters", Value::FromUInt64(virtualStats.m_GeometryCandidateClusters)},
                        {"geometrySelectedGroups", Value::FromUInt64(virtualStats.m_GeometrySelectedGroups)},
                        {"geometryGroupTriangles", Value::FromUInt64(virtualStats.m_GeometryGroupTriangles)},
                        {"geometryGroupCoveredClusters", Value::FromUInt64(virtualStats.m_GeometryGroupCoveredClusters)},
                        {"geometryGroupLodTriangles", DescribeLevelCounts(virtualStats.m_GeometryGroupLodTriangles)},
                        {"geometryFeedbackBytes", Value::FromUInt64(virtualStats.m_GeometryFeedbackBytes)},
                        {"geometryWantedPages", Value::FromUInt64(virtualStats.m_GeometryWantedPages)},
                        {"geometryAdmittedPages", Value::FromUInt64(virtualStats.m_GeometryAdmittedPages)},
                        {"geometrySelectedClusters", Value::FromUInt64(virtualStats.m_GeometrySelectedClusters)},
                        {"geometryHiddenClusters", Value::FromUInt64(virtualStats.m_GeometryHiddenClusters)},
                        {"geometryHiddenTriangles", Value::FromUInt64(virtualStats.m_GeometryHiddenTriangles)},
                        {"geometryErrorHistogram", DescribeLevelCounts(virtualStats.m_GeometryErrorHistogram)},
                        {"geometryFallbackClusters", Value::FromUInt64(virtualStats.m_GeometryFallbackClusters)},
                        {"geometrySelectedTriangles", Value::FromUInt64(virtualStats.m_GeometrySelectedTriangles)},
                        {"geometryWantedLodTriangles", DescribeLevelCounts(virtualStats.m_GeometryWantedLodTriangles)},
                        {"geometrySelectedLodTriangles", DescribeLevelCounts(virtualStats.m_GeometrySelectedLodTriangles)},
                        {"shadowGeometryInputClusters", Value::FromUInt64(virtualStats.m_ShadowGeometryInputClusters)},
                        {"shadowGeometryCandidateClusters", Value::FromUInt64(virtualStats.m_ShadowGeometryCandidateClusters)},
                        {"shadowGeometrySelectedGroups", Value::FromUInt64(virtualStats.m_ShadowGeometrySelectedGroups)},
                        {"shadowGeometryGroupTriangles", Value::FromUInt64(virtualStats.m_ShadowGeometryGroupTriangles)},
                        {"shadowGeometryGroupCoveredClusters", Value::FromUInt64(virtualStats.m_ShadowGeometryGroupCoveredClusters)},
                        {"shadowGeometryGroupLodTriangles", DescribeLevelCounts(virtualStats.m_ShadowGeometryGroupLodTriangles)},
                        {"shadowGeometrySelectedClusters", Value::FromUInt64(virtualStats.m_ShadowGeometrySelectedClusters)},
                        {"shadowGeometryDetailedClusters", Value::FromUInt64(virtualStats.m_ShadowGeometryDetailedClusters)},
                        {"shadowGeometryFallbackClusters", Value::FromUInt64(virtualStats.m_ShadowGeometryFallbackClusters)},
                        {"shadowGeometrySelectedTriangles", Value::FromUInt64(virtualStats.m_ShadowGeometrySelectedTriangles)},
                        {"shadowGeometrySelectedLodTriangles", DescribeLevelCounts(virtualStats.m_ShadowGeometrySelectedLodTriangles)},
                        {"geometryEvictions", Value::FromUInt64(virtualStats.m_GeometryEvictions)},
                        {"geometryUploadedBytes", Value::FromUInt64(virtualStats.m_GeometryUploadedBytes)},
                        {"streamReadBytes", Value::FromUInt64(virtualStats.m_StreamReadBytes)},
                        {"streamFailedPages", Value::FromUInt64(virtualStats.m_StreamFailedPages)},
                        {"currentView", Value::FromUInt64(virtualStats.m_CurrentView)},
                        {"feedbackFrame", Value::FromUInt64(virtualStats.m_FeedbackFrame)},
                        {"feedbackBlocks", Value::FromUInt64(virtualStats.m_FeedbackBlocks)},
                        {"feedbackTextures", Value::FromUInt64(virtualStats.m_FeedbackTextures)},
                        {"feedbackHostBytes", Value::FromUInt64(virtualStats.m_FeedbackHostBytes)},
                        {"feedbackReadMilliseconds", Value::FromDouble(virtualStats.m_FeedbackReadMilliseconds)},
                        {"feedbackProcessMilliseconds", Value::FromDouble(virtualStats.m_FeedbackProcessMilliseconds)},
                        {"feedbackSkippedViews", Value::FromUInt64(virtualStats.m_FeedbackSkippedViews)},
                        {"deferredTransfers", Value::FromUInt64(virtualStats.m_DeferredTransfers)},
                    })},
                }));
            }
        }
        if (number <= TraceFrames)
        {
            // RuntimeFrame is wall time. Pacing is separately attributed after CPU work through Submit.
            state.CpuSlice("RuntimeFrame", frame.m_Start, Clock::now(), number, fence, frame.m_Scene);
            state.CpuSlice("WindowFrameOpportunity", wait.m_FrameStart, wait.m_WaitEnd, number, fence, frame.m_Scene);
            if (frame.m_Pacing && frame.m_Pacing->m_Wait != FramePacingWait::None)
                state.CpuSlice("PacingWait", frame.m_Pacing->m_Ready, frame.m_Pacing->m_Resume, number, fence, frame.m_Scene);
            state.CpuSlice("StreamPump", frame.m_Start, frame.m_AfterStreaming, number, fence, frame.m_Scene);
            state.CpuSlice("GameTick", frame.m_AfterStreaming, frame.m_AfterGame, number, fence, frame.m_Scene);
            state.CpuSlice("Presentation", frame.m_AfterGame, frame.m_AfterPresentation, number, fence, frame.m_Scene);
            if (input >= 0)
                state.CpuSlice("LookInputToPresent", state.m_LookSince, present, number, fence, frame.m_Scene);
            for (const auto& event : timeline.m_Events)
                state.CpuSlice(event.m_Name, event.m_Begin, event.m_End, number, fence, frame.m_Scene);
            const auto renderUs = Milliseconds(state.m_Start, timeline.m_RenderStart) * 1000;
            for (std::size_t index = 0; index < RenderPhaseNames.size(); ++index)
            {
                const auto& phase = timeline.m_Phases[index];
                if (phase.m_Milliseconds >= 0 && state.m_CPU.size() < TraceFrames * 104)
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
            state.m_Extremes.Complete(frame);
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
                if (range.m_Name == "Frame")
                {
                    for (std::size_t i = 0; i < link.m_RegionChangeCount; ++i)
                        state.m_RegionChanges[link.m_FirstRegionChange + i].m_Presented.m_Gpu = range.m_Milliseconds;
                    if (link.m_bTrackedLongFrame)
                    {
                        // A slower return can replace this entry before its GPU timestamps arrive.
                        const auto retained = std::ranges::find(state.m_Longest, link.m_Frame, &CapturedFrame::m_Frame);
                        if (retained != state.m_Longest.end() && retained->m_Fence == link.m_Fence)
                            retained->m_Gpu = range.m_Milliseconds;
                    }
                }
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
                        else if (target->m_Passes.size() < 64)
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
        Value::Array returnFrames, returnTimes;
        returnFrames.reserve(s.m_Returns.size());
        returnTimes.reserve(s.m_Returns.size());
        for (const auto& [number, time] : s.m_Returns)
        {
            returnFrames.push_back(Value::FromUInt64(number));
            returnTimes.push_back(Value::FromDouble(time));
        }
        Value::Array longFrames;
        auto longest = s.m_Longest;
        std::ranges::sort(longest, std::greater{}, &CapturedFrame::m_PresentInterval);
        for (const auto& frame : longest)
        {
            if (frame.m_Frame == 0)
                break;
            longFrames.push_back(frame.Describe());
        }
        Value::Array regionChanges;
        regionChanges.reserve(s.m_RegionChanges.size());
        for (const auto& change : s.m_RegionChanges)
        {
            Value::Array active;
            for (const auto id : change.m_Active) active.push_back(Value::FromString(id.ToString()));
            regionChanges.push_back(Value::FromObject({
                {"frame", Value::FromUInt64(change.m_ObservedFrame)}, {"active", Value::FromArray(std::move(active))},
                {"presented", change.m_Presented.m_Frame ? change.m_Presented.Describe() : Value::Null()},
            }));
        }
        Value::Array controlSamples, windowChanges;
        for (const auto& sample : s.m_Controls) controlSamples.push_back(DescribeControl(s.m_Start, sample));
        const auto firstControl = std::ranges::min_element(s.m_Controls, [](const auto& left, const auto& right) {
            return left.m_Shown == right.m_Shown ? left.m_Dispatch.m_At < right.m_Dispatch.m_At : left.m_Shown < right.m_Shown;
        });
        for (const auto& change : s.m_WindowChanges)
            windowChanges.push_back(Value::FromObject({
                {"width", Value::FromUInt64(change.m_Width)}, {"height", Value::FromUInt64(change.m_Height)},
                {"requestWallMs", Value::FromDouble(Milliseconds(s.m_Start, change.m_Request))},
                {"presentFrame", change.m_Frame ? Value::FromUInt64(change.m_Frame) : Value::Null()},
                {"requestToPresentMs", change.m_Frame ? Value::FromDouble(Milliseconds(change.m_Request, change.m_Shown)) : Value::Null()},
            }));
        Value::Array streamingHealth;
        if (s.m_FirstStreamingHealth)
        {
            streamingHealth.reserve(s.m_NewestStreamingHealth.size() + 1);
            streamingHealth.push_back(*s.m_FirstStreamingHealth);
            streamingHealth.insert(streamingHealth.end(), s.m_NewestStreamingHealth.begin(), s.m_NewestStreamingHealth.end());
        }
        WriteFile(output, Value::FromObject({
            {"version", Value::FromInt64(1)}, {"success", Value::FromBool(success)},
            {"error", Value::FromString(std::string(error))},
            {"packageRoot", Value::FromString(PathText(s.m_Root))},
            {"manifest", Value::FromString(PathText(s.m_Root / RuntimeManifestFile))},
            {"manifestSha256",Value::FromString(s.m_ManifestHash)},
            {"executableSha256",Value::FromString(s.m_ExecutableHash)},
            {"shaderSha256",Value::FromString(s.m_ShaderHash)},
            {"sourcePaths", Value::FromArray({
                Value::FromString("programs/AntRuntime/src/Main.cpp"),
                Value::FromString("programs/AntRuntime/src/RuntimeFramePacer.cpp"),
                Value::FromString("engine/Runtime/Renderer/Private/FirstLightRenderer.cpp"),
                Value::FromString("engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12CommandQueue.cpp"),
                Value::FromString("engine/Runtime/RHI/Backends/D3D12RHI/Private/D3D12SwapChain.cpp"),
            })},
            {"rhi", Value::FromString(s.m_Rhi)}, {"adapter", Value::FromString(s.m_Adapter)},
            {"driver", Value::FromString(s.m_Driver)},
            {"mode", Value::FromObject({
                {"requestedWidth", Value::FromUInt64(s.m_Mode.m_Width)},
                {"requestedHeight", Value::FromUInt64(s.m_Mode.m_Height)},
                {"lastRenderWidth", Value::FromUInt64(s.m_ActualWidth)},
                {"lastRenderHeight", Value::FromUInt64(s.m_ActualHeight)},
                {"syntheticDeltaHz", Value::FromUInt64(s.m_Mode.m_SyntheticHz)},
                {"presentHz", Value::FromUInt64(s.m_Mode.m_PresentHz)},
                {"vsync", Value::FromBool(s.m_Mode.m_bVSync)}, {"paced", Value::FromBool(s.m_Mode.m_PresentHz != 0)},
                {"vsyncFrameLatencyRequested", Value::FromUInt64(s.m_Mode.m_RequestedWindowFrameLatency)},
                {"vsyncFrameLatencyConfigured", Value::FromUInt64(s.m_ConfiguredWindowFrameLatency)},
                {"replay", Value::FromBool(s.m_Mode.m_bReplay)}, {"validation", Value::FromBool(s.m_Mode.m_bValidation)},
                {"frameReadback", Value::FromBool(s.m_Mode.m_bFrameReadback)},
                {"frameReport", Value::FromBool(s.m_Mode.m_bFrameReport)},
                {"warmupFrames", Value::FromUInt64(WarmupFrames)},
                {"traceFrameLimit", Value::FromUInt64(TraceFrames)},
                {"histogramResolutionMs", Value::FromDouble(Distribution::BinWidth)},
                {"histogramAbove100MsResolutionMs", Value::FromDouble(1)},
                {"histogramAbove1000MsResolutionMs", Value::FromDouble(10)},
                {"histogramQuantile", Value::FromString("upper bound, overflow uses measured maximum")},
            })},
            {"framePacing", s.m_Mode.m_PresentHz != 0 ? s.m_Pacing.Describe() : Value::Null()},
            {"windowFrameWait", Value::FromObject({
                {"ready", Value::FromUInt64(s.m_WindowWaitResults[static_cast<std::size_t>(Ant::RHI::FrameOpportunity::Ready)])},
                {"surfaceUnavailable", Value::FromUInt64(s.m_WindowWaitResults[static_cast<std::size_t>(Ant::RHI::FrameOpportunity::SurfaceUnavailable)])},
                {"timedOut", Value::FromUInt64(s.m_WindowWaitResults[static_cast<std::size_t>(Ant::RHI::FrameOpportunity::TimedOut)])},
                {"failed", Value::FromUInt64(s.m_WindowWaitResults[static_cast<std::size_t>(Ant::RHI::FrameOpportunity::Failed)])},
                {"unavailable", Value::FromUInt64(s.m_WindowWaitResults[static_cast<std::size_t>(Ant::RHI::FrameOpportunity::Unavailable)])},
                {"messageWakeups", Value::FromUInt64(s.m_WindowMessageWakeups)},
            })},
            {"budgetsMs", Value::FromObject({
                {"cpuToSubmit", Value::FromDouble(CpuBudget)}, {"gpuFrame", Value::FromDouble(GpuBudget)},
                {"present60Hz", Value::FromDouble(PresentBudget)},
            })},
            {"firstPresentedWallMs", s.m_FirstPresent == Clock::time_point{} ? Value::Null() :
                Value::FromDouble(Milliseconds(s.m_Start, s.m_FirstPresent))},
            {"livePlayerControl", Value::FromObject({
                {"first", firstControl == s.m_Controls.end() ? Value::Null() : DescribeControl(s.m_Start, *firstControl)},
                {"samples", Value::FromArray(std::move(controlSamples))},
                {"clock", s.m_QpcFrequency ? Value::FromObject({
                    {"qpcFrequency", Value::FromUInt64(s.m_QpcFrequency)}, {"qpcTicks", Value::FromUInt64(s.m_QpcTicks)},
                    {"traceWallMs", Value::FromDouble(Milliseconds(s.m_Start, s.m_QpcAnchor))},
                }) : Value::Null()},
                {"frameTiming", Value::FromObject({
                    {"presentInterval", DescribeTail(s.m_All.m_Metrics[PresentInterval])},
                    {"frameStartToPresent", DescribeTail(s.m_All.m_Metrics[FrameStartToPresent])},
                    {"windowFrameWait", DescribeTail(s.m_All.m_Metrics[WindowFrameWaitMetric])},
                    {"cpuCriticalToSubmit", DescribeTail(s.m_All.m_Metrics[CpuCritical])},
                    {"gpuFrame", DescribeTail(s.m_All.m_Metrics[GpuFrame])},
                })},
            })},
            {"metadataBytes", Value::FromUInt64(s.m_MetadataBytes)},
            {"indexOpenUs", Value::FromUInt64(s.m_IndexOpenUs)},
            {"overall", s.m_All.Describe()}, {"regions", Value::FromArray(std::move(scenes))},
            {"streamedTextureWarmup", s.m_TextureWarmup.Describe()},
            {"longestPresentIntervals", Value::FromArray(std::move(longFrames))},
            {"frameExtremes", s.m_Extremes.Describe()},
            {"submissionClock", Value::FromObject({
                {"frames", Value::FromArray(std::move(returnFrames))},
                {"returnWallMs", Value::FromArray(std::move(returnTimes))},
                {"omitted", Value::FromUInt64(s.m_OmittedReturns)}})},
            {"scenePublications", Value::FromArray(s.m_Publications)},
            {"additiveRegionChanges", Value::FromArray(std::move(regionChanges))},
            {"droppedAdditiveRegionChanges", Value::FromUInt64(s.m_DroppedRegionChanges)},
            {"renderFeatures", Value::FromObject({
                {"probeSpacing", Value::FromDouble(s.m_Mode.m_ProbeSpacing)},
                {"probesPerFrame", Value::FromUInt64(s.m_Mode.m_ProbesPerFrame)},
                {"shadowPageBudget", Value::FromUInt64(s.m_Mode.m_ShadowPages)},
                {"shadowUpdatesPerFrame", Value::FromUInt64(s.m_Mode.m_ShadowUpdatesPerFrame)},
                {"texturePageBudget", Value::FromUInt64(s.m_Mode.m_Virtual.m_TexturePoolPages)},
                {"geometryPageBudget", Value::FromUInt64(s.m_Mode.m_Virtual.m_GeometryPoolPages)},
                {"uploadBytesPerFrame", Value::FromUInt64(s.m_Mode.m_Virtual.m_UploadBytesPerFrame)},
                {"pendingPageLimit", Value::FromUInt64(s.m_Mode.m_Virtual.m_PendingPageLimit)},
                {"principalTextureAxis", Value::FromBool(s.m_Mode.m_Virtual.m_bPrincipalTextureAxis)},
                {"geometryOcclusion", Value::FromBool(s.m_Mode.m_Virtual.m_bGeometryOcclusion)},
                {"geometryPixelError", Value::FromDouble(s.m_Mode.m_Virtual.m_GeometryPixelError)},
                {"lightingPresets", Value::FromArray(s.m_LightingPresets)},
                {"gi", Value::FromBool(s.m_Mode.m_bGI)}, {"vt", Value::FromBool(s.m_Mode.m_bVT)},
                {"vsm", Value::FromBool(s.m_Mode.m_bVSM)}, {"vg", Value::FromBool(s.m_Mode.m_bVG)},
                {"frames", Value::FromArray(s.m_RenderFeatures)},
            })},
            {"assetStreamEventStorageBytes", Value::FromUInt64(s.m_StreamEvents.capacity() * sizeof(CollectedStreamEvent))},
            {"droppedAssetStreamEvents", Value::FromUInt64(s.m_DroppedStreamEvents)},
            {"streamingHealth", Value::FromObject({
                {"samplePeriodMs", Value::FromUInt64(std::chrono::duration_cast<std::chrono::milliseconds>(StreamingHealthInterval).count())},
                {"droppedSamples", Value::FromUInt64(s.m_DroppedStreamingHealth)},
                {"samples", Value::FromArray(std::move(streamingHealth))},
            })},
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
                {"changes", Value::FromArray(std::move(windowChanges))},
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
        }), std::span(s.m_StreamEvents));
        return Ant::Status::Success();
    }
    catch (const std::exception& exception)
    {
        return Ant::Status::Failure(exception.what());
    }
}
