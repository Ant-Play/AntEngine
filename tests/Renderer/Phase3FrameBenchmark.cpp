#include "Actor.h"
#include "Application.h"
#include "CameraComponent.h"
#include "D3D12RHI.h"
#include "DirectionalLightComponent.h"
#include "FirstLightRenderer.h"
#include "MaterialAsset.h"
#include "RenderAssetResolver.h"
#include "SceneRenderer.h"
#include "Serialization/Json.h"
#include "ShaderArtifact.h"
#include "SkyLightComponent.h"
#include "StaticMeshAsset.h"
#include "StaticMeshComponent.h"
#include "TextureAsset.h"
#include "World.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>

namespace
{
    using namespace Ant;
    using namespace Ant::Asset;
    using namespace Ant::Math;
    using namespace Ant::Render;
    using Ant::Json::Value;
    using Clock = std::chrono::steady_clock;

    constexpr unsigned Width = 1920, Height = 1080;
    constexpr unsigned PropCount = 1000, Warmup = 120, Measured = 600;
    constexpr double CpuBudgetMs = 8.0, GpuBudgetMs = 12.0;

    void Require(bool condition, const char* error)
    {
        if (!condition)
            throw std::runtime_error(error);
    }

    SharedPtr<StaticMeshAsset> MakeCrate()
    {
        std::vector<StaticMeshVertex> vertices;
        std::vector<std::uint32_t> indices;
        const std::array normals{Vector3(1, 0, 0),  Vector3(-1, 0, 0), Vector3(0, 1, 0),
                                 Vector3(0, -1, 0), Vector3(0, 0, 1),  Vector3(0, 0, -1)};
        for (const auto& normal : normals)
        {
            const auto up = std::abs(normal.Z()) > 0.5 ? Vector3(0, 1, 0) : Vector3(0, 0, 1);
            const auto right = up.Cross(normal);
            const auto first = static_cast<std::uint32_t>(vertices.size());
            vertices.push_back({(normal - right - up) * 0.5, {0, 1}, normal});
            vertices.push_back({(normal - right + up) * 0.5, {0, 0}, normal});
            vertices.push_back({(normal + right + up) * 0.5, {1, 0}, normal});
            vertices.push_back({(normal + right - up) * 0.5, {1, 1}, normal});
            for (const auto local : {0u, 1u, 2u, 0u, 2u, 3u})
                indices.push_back(first + local);
        }
        return MakeShared<StaticMeshAsset>(
            std::move(vertices), std::move(indices),
            std::vector<StaticMeshSection>{
                {0, 18, AssetReference("asset://Game/Materials/Slate.antmat")},
                {18, 18, AssetReference("asset://Game/Materials/Copper.antmat")}});
    }

    class BenchAssets final : public IRenderAssetResolver
    {
      public:
        BenchAssets() : m_Mesh(MakeCrate())
        {
            std::vector<TextureMip> mips;
            for (std::uint32_t size = 64; size; size /= 2)
            {
                auto& image = mips.emplace_back(TextureMip{
                    size, size, size * 4, std::vector<std::uint8_t>(size * size * 4, 255)});
                for (std::uint32_t y = 0; y < size; ++y)
                    for (std::uint32_t x = 0; x < size; ++x)
                    {
                        const auto intensity = ((x ^ y) & (size / 4)) ? 196 : 128;
                        const auto offset = (x + y * size) * 4;
                        std::fill_n(image.m_Pixels.data() + offset, 3,
                                    static_cast<std::uint8_t>(intensity));
                    }
            }
            m_Texture = MakeShared<TextureAsset>(TexturePixelFormat::R8G8B8A8Srgb, std::move(mips),
                                                 "CratePattern");
            m_Materials[0] = MakeShared<MaterialAsset>(
                LinearColor(.17f, .41f, .54f, 1),
                AssetReference("asset://Game/Textures/CratePattern.anttex"), AssetHandle{0, 1},
                "Slate");
            m_Materials[1] = MakeShared<MaterialAsset>(
                LinearColor(.92f, .42f, .22f, 1),
                AssetReference("asset://Game/Textures/CratePattern.anttex"), AssetHandle{0, 1},
                "Copper", MaterialSurfaceParameters{.m_Metallic = .9f, .m_Roughness = .35f});
        }
        SharedPtr<StaticMeshAsset> ResolveStaticMesh(AssetHandle handle) const noexcept override
        {
            return handle == AssetHandle(0, 1) ? m_Mesh : nullptr;
        }
        SharedPtr<MaterialAsset> ResolveMaterial(AssetHandle handle) const noexcept override
        {
            for (std::uint32_t i = 0; i != m_Materials.size(); ++i)
                if (handle == AssetHandle(i, 1))
                    return m_Materials[i];
            return {};
        }
        SharedPtr<TextureAsset> ResolveTexture(AssetHandle handle) const noexcept override
        {
            return handle == AssetHandle(0, 1) ? m_Texture : nullptr;
        }
        AssetHandle ResolveMeshSectionMaterial(AssetHandle mesh,
                                               std::size_t section) const noexcept override
        {
            return mesh == AssetHandle(0, 1) && section < m_Materials.size()
                       ? AssetHandle(static_cast<std::uint32_t>(section), 1)
                       : AssetHandle{};
        }
        std::uint64_t GetMutationRevision() const noexcept override
        {
            return 1;
        }

      private:
        SharedPtr<StaticMeshAsset> m_Mesh;
        SharedPtr<TextureAsset> m_Texture;
        std::array<SharedPtr<MaterialAsset>, 2> m_Materials;
    };

    struct Record
    {
        Ant::Render::RenderFrameTiming m_Timing;
        Ant::RHI::GpuFrameTiming m_Gpu;
        double m_Game = 0;
        double m_Total = 0;
        double m_Critical = 0;
        double m_PresentInterval = 0;
        std::size_t m_Visible = 0;
        std::size_t m_SurfaceDraws = 0;
        std::size_t m_ShadowDraws = 0;
        std::uint64_t m_SurfaceTriangles = 0;
        std::uint64_t m_ShadowTriangles = 0;
        unsigned m_Draws = 0;
        unsigned m_Passes = 0;
    };

    double Milliseconds(Clock::time_point start)
    {
        return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    }

    int Run(const std::filesystem::path& report, bool diagnostics, bool vsync)
    {
        D3D12::RegisterD3D12Backend();
        auto application = Ant::Application::CreateApplication();
        Require(static_cast<bool>(application), "window platform is unavailable");
        auto window = application->MakeWindow({.m_Title = "AntEngine frame benchmark",
                                               .m_Width = Width,
                                               .m_Height = Height,
                                               .m_bResizable = false,
                                               .m_bDecorated = false,
                                               .m_bAcceptsInput = false,
                                               .m_bShowImmediately = true});
        Require(window && window->GetWidth() == Width && window->GetHeight() == Height,
                "benchmark requires an exact 1920 by 1080 client extent");
        BenchAssets assets;
        Scene::World world;
        for (unsigned i = 0; i < PropCount; ++i)
        {
            auto& mesh = world.ResolveActor(world.SpawnActor("Prop"))
                             ->AddComponent<Scene::StaticMeshComponent>();
            mesh.SetLoadedStaticMeshHandle({0, 1});
            mesh.SetRelativeTransform(
                {{9.0 + (i / 40) * 1.20, (static_cast<int>(i % 40) - 20) * 1.25, 0},
                 Quaternion::Identity(),
                 {1, 1, 1}});
        }
        auto& camera =
            world.ResolveActor(world.SpawnActor("Camera"))->AddComponent<Scene::CameraComponent>();
        camera.SetPerspective(64, static_cast<double>(Width) / Height, .15, 90);
        auto& sun = world.ResolveActor(world.SpawnActor("Sun"))
                        ->AddComponent<Scene::DirectionalLightComponent>();
        sun.SetRelativeTransform(
            {{}, Quaternion::FindBetween(Vector3::ForwardVector(), Vector3(-1, .2, 1)), {1, 1, 1}});
        sun.SetIntensity(4);
        auto shadow = sun.GetLightingSettings();
        shadow.m_CastShadows = true;
        shadow.m_Resolution = 1024;
        Require(sun.SetLightingSettings(shadow), "cannot configure benchmark shadow");
        world.ResolveActor(world.SpawnActor("Sky"))->AddComponent<Scene::SkyLightComponent>();
        world.BeginPlay();
        FirstLightRenderer renderer;
        Require(renderer.Init(*window, {.m_bEnableDebugLayer = diagnostics,
                                        .m_bRequireRHIValidation = diagnostics,
                                        .m_bEnableVSync = vsync,
                                        .m_bCaptureFrameReport = diagnostics,
                                        .m_Backend = RHI::RHIBackendType::D3D12,
                                        .m_World = &world,
                                        .m_AssetManager = &assets,
                                        .m_bCaptureFrameTiming = true}),
                "D3D12 benchmark renderer failed to initialize");

        std::vector<Record> records(Measured);
        std::uint64_t localPeak = 0, nonLocalPeak = 0, localBudget = 0;
        bool memoryAvailable = false;
        auto sampleMemory = [&](const RHI::VideoMemoryUsage& memory) {
            if (!memory.m_bAvailable)
                return;
            memoryAvailable = true;
            localPeak = std::max(localPeak, memory.m_LocalBytes);
            nonLocalPeak = std::max(nonLocalPeak, memory.m_NonLocalBytes);
            localBudget = memory.m_LocalBudgetBytes;
        };
        auto gather = [&](std::vector<RHI::GpuFrameTiming>& completed) {
            for (auto& gpu : completed)
            {
                if (gpu.m_FrameNumber <= Warmup || gpu.m_FrameNumber > Warmup + Measured)
                    continue;
                auto& destination = records.at(gpu.m_FrameNumber - Warmup - 1).m_Gpu;
                Require(!gpu.m_bTruncated && !destination.m_FenceValue,
                        "incomplete or duplicate GPU timing");
                destination = std::move(gpu);
            }
        };
        auto previousPresent = Clock::now();
        unsigned longFrames = 0;
        for (unsigned frame = 0; frame < Warmup + Measured; ++frame)
        {
            application->PumpMessages(1.0f / 60.0f);
            Require(!application->ShouldQuit(), "benchmark window closed early");
            const auto start = Clock::now();
            const unsigned routeFrame = frame < Warmup ? frame : frame - Warmup;
            const double angle = static_cast<double>(routeFrame) / Measured * 6.283185307179586;
            const Vector3 position(-2 + std::sin(angle) * 2, std::cos(angle) * 8, 6);
            // PerspectiveFovLH looks along camera-local +Z. World +X is the gameplay heading.
            const auto direction = (Vector3(25, 0, 0) - position).Normalized();
            const auto look = Quaternion::FindBetween(Vector3::UpVector(), direction);
            camera.SetRelativeTransform({position, look, {1, 1, 1}});
            world.Tick(1.0 / 60.0);
            const double game = Milliseconds(start);
            auto rendered = renderer.RenderFrame();
            const auto present = Clock::now();
            const auto interval =
                std::chrono::duration<double, std::milli>(present - previousPresent).count();
            previousPresent = present;
            if (!rendered.m_Status)
                throw std::runtime_error(rendered.m_Status.GetError());
            Require(rendered.m_bPresented && rendered.m_FrameNumber == frame + 1,
                    "missing or invalid benchmark present");
            gather(rendered.m_Timing.m_GPU);
            rendered.m_Timing.m_GPU.clear();
            if (frame < Warmup)
                continue;
            auto& record = records[frame - Warmup];
            record.m_Total = std::chrono::duration<double, std::milli>(present - start).count();
            record.m_PresentInterval = interval;
            longFrames += interval > 1000.0 / 60.0 ? 1u : 0u;
            record.m_Game = game;
            record.m_Timing = std::move(rendered.m_Timing);
            // Start at the game update and end when queue Execute returns.
            // Subtract the frame-ring fence wait and the DXGI sampling call.
            record.m_Critical = game + record.m_Timing.m_RenderToSubmitMilliseconds -
                                record.m_Timing.m_WaitMilliseconds -
                                record.m_Timing.m_VideoMemoryQueryMilliseconds;
            const auto* stats = renderer.GetLastSceneRenderStats();
            Require(stats != nullptr, "scene stats are unavailable");
            if (stats->m_PrimitiveCount != PropCount || stats->m_VisiblePrimitiveCount == 0 ||
                stats->m_DrawCount != stats->m_VisiblePrimitiveCount * 2 ||
                stats->m_SurfaceTriangles != stats->m_VisiblePrimitiveCount * 12 ||
                stats->m_ShadowTriangles != stats->m_ShadowDrawCount * 12 ||
                !stats->m_ShadowDrawCount || stats->m_PostProcessDrawCount != 1)
            {
                throw std::runtime_error("unexpected submission counts at frame " + std::to_string(frame) +
                    ": visible=" + std::to_string(stats->m_VisiblePrimitiveCount) +
                    " surface=" + std::to_string(stats->m_DrawCount) +
                    " shadow=" + std::to_string(stats->m_ShadowDrawCount) +
                    " triangles=" + std::to_string(stats->m_SurfaceTriangles) +
                    " shadowTriangles=" + std::to_string(stats->m_ShadowTriangles) +
                    " composite=" + std::to_string(stats->m_PostProcessDrawCount));
            }
            record.m_Visible = stats->m_VisiblePrimitiveCount;
            record.m_SurfaceDraws = stats->m_DrawCount;
            record.m_ShadowDraws = stats->m_ShadowDrawCount;
            record.m_SurfaceTriangles = stats->m_SurfaceTriangles;
            record.m_ShadowTriangles = stats->m_ShadowTriangles;
            record.m_Draws = rendered.m_SubmittedDraws;
            record.m_Passes = rendered.m_ExecutedPasses;
            sampleMemory(record.m_Timing.m_RecordedVideoMemory);
            sampleMemory(renderer.QueryVideoMemoryUsage());
        }
        // Leave the last measured submissions live at the resize boundary.
        const auto appliedBefore = renderer.GetAppliedResizeCount();
        renderer.Resize(0, 0);
        const auto suspended = renderer.RenderFrame();
        Require(suspended.m_Status && !suspended.m_bPresented &&
                    suspended.m_FrameNumber == Warmup + Measured,
                "zero-sized extent recorded or presented an extra frame");
        for (unsigned divisor : {2u, 1u})
        {
            renderer.Resize(Width / divisor, Height / divisor);
            auto resized = renderer.RenderFrame();
            if (!resized.m_Status)
                throw std::runtime_error(resized.m_Status.GetError());
            Require(resized.m_bPresented && resized.m_ExecutedPasses == records.back().m_Passes &&
                        resized.m_Timing.m_SubmittedFenceValue >
                            records.back().m_Timing.m_SubmittedFenceValue,
                    "render graph or submission became invalid across swapchain resize");
            gather(resized.m_Timing.m_GPU);
        }
        Require(renderer.GetAppliedResizeCount() == appliedBefore + 2,
                "both non-zero extents must resize the swapchain");
        auto tail = renderer.FlushGpuTimings();
        gather(tail);
        Require(memoryAvailable && localBudget > 0,
                "DXGI local video memory samples are unavailable");
        const bool deviceSm6 = renderer.SupportsShaderModel6();
        const bool artifactSm6 = HasBuiltinSm6Shader(BuiltinShader::BasePassVertex);
        const auto adapter = renderer.GetAdapterName();
        const auto driver = renderer.GetDriverVersion();
        auto end = renderer.Shutdown();
        if (!end)
            throw std::runtime_error(end.GetError());
        world.EndPlay();
        if (!report.parent_path().empty())
            std::filesystem::create_directories(report.parent_path());
        std::ofstream output(report);
        Require(static_cast<bool>(output), "cannot create benchmark report");
        Value::Array frames;
        std::vector<double> cpuTimes, gpuTimes;
        std::uint64_t previousFence = 0;
        for (const auto& record : records)
        {
            Require(record.m_Gpu.m_FenceValue > previousFence &&
                        record.m_Gpu.m_FenceValue == record.m_Timing.m_SubmittedFenceValue &&
                        record.m_Gpu.m_Ranges.size() == record.m_Passes + 1 &&
                        record.m_Gpu.m_Ranges.front().m_Name == "Frame" &&
                        record.m_Gpu.m_Ranges.front().m_Milliseconds > 0,
                    "GPU query stream does not match the CPU frame submission and passes");
            previousFence = record.m_Gpu.m_FenceValue;
            Value::Array ranges;
            const auto frameDuration = record.m_Gpu.m_Ranges.front().m_Milliseconds;
            for (const auto& range : record.m_Gpu.m_Ranges)
            {
                Require(range.m_OffsetMilliseconds >= 0 && range.m_Milliseconds >= 0 &&
                            range.m_OffsetMilliseconds + range.m_Milliseconds <=
                                frameDuration + 1e-6,
                        "GPU pass timestamp lies outside its submitted frame");
                ranges.push_back(
                    Value::FromObject({{"name", Value::FromString(range.m_Name)},
                                       {"startMs", Value::FromDouble(range.m_OffsetMilliseconds)},
                                       {"ms", Value::FromDouble(range.m_Milliseconds)}}));
            }
            const auto& cpu = record.m_Timing;
            cpuTimes.push_back(record.m_Critical);
            gpuTimes.push_back(frameDuration);
            frames.push_back(Value::FromObject({
                {"frame", Value::FromUInt64(record.m_Gpu.m_FrameNumber)},
                {"fence", Value::FromUInt64(record.m_Gpu.m_FenceValue)},
                {"visible", Value::FromUInt64(record.m_Visible)},
                {"surfaceDraws", Value::FromUInt64(record.m_SurfaceDraws)},
                {"shadowDraws", Value::FromUInt64(record.m_ShadowDraws)},
                {"draws", Value::FromUInt64(record.m_Draws)},
                {"surfaceTriangles", Value::FromUInt64(record.m_SurfaceTriangles)},
                {"shadowTriangles", Value::FromUInt64(record.m_ShadowTriangles)},
                {"cpu",
                 Value::FromObject(
                     {{"gameMs", Value::FromDouble(record.m_Game)},
                      {"syncMs", Value::FromDouble(cpu.m_SyncMilliseconds)},
                      {"cullMs", Value::FromDouble(cpu.m_CullMilliseconds)},
                      {"packetsMs", Value::FromDouble(cpu.m_PacketMilliseconds)},
                      {"compileMs", Value::FromDouble(cpu.m_GraphCompileMilliseconds)},
                      {"recordMs", Value::FromDouble(cpu.m_RecordMilliseconds)},
                      {"submitMs", Value::FromDouble(cpu.m_SubmitMilliseconds)},
                      {"presentMs", Value::FromDouble(cpu.m_PresentMilliseconds)},
                      {"waitMs", Value::FromDouble(cpu.m_WaitMilliseconds)},
                      {"criticalMs", Value::FromDouble(record.m_Critical)},
                      {"cpuPresentReturnIntervalMs", Value::FromDouble(record.m_PresentInterval)},
                      {"totalMs", Value::FromDouble(record.m_Total)}})},
                {"gpu", Value::FromArray(std::move(ranges))},
            }));
        }
        const auto p95 = [](std::vector<double>& values) {
            std::sort(values.begin(), values.end());
            return values.at(values.size() * 95 / 100 - 1);
        };
        const auto cpuP95 = p95(cpuTimes), gpuP95 = p95(gpuTimes);
        output << Ant::Json::Write(
            Value::FromObject({
                {"width", Value::FromUInt64(Width)},
                {"height", Value::FromUInt64(Height)},
                {"props", Value::FromUInt64(PropCount)},
                {"warmup", Value::FromUInt64(Warmup)},
                {"diagnostics", Value::FromBool(diagnostics)},
                {"adapter", Value::FromString(adapter)},
                {"driverVersion", Value::FromString(driver)},
                {"vsync", Value::FromBool(vsync)},
                {"holdsOver60HzBudget", Value::FromUInt64(longFrames)},
                {"resizeFenceCheck", Value::FromBool(true)},
                {"sm6Device", Value::FromBool(deviceSm6)},
                {"sm6Artifact", Value::FromBool(artifactSm6)},
                {"videoMemoryAvailable", Value::FromBool(memoryAvailable)},
                {"videoMemorySampling",
                 Value::FromString("DXGI process CurrentUsage before submit and after present, "
                                   "maximum observed bytes")},
                {"localPeakBytes", Value::FromUInt64(localPeak)},
                {"nonLocalPeakBytes", Value::FromUInt64(nonLocalPeak)},
                {"localBudgetBytes", Value::FromUInt64(localBudget)},
                {"cpuCriticalPath",
                 Value::FromString("Game update start to graphics queue Execute return, excluding "
                                   "recording fence wait and DXGI memory sampling")},
                {"cpuP95Ms", Value::FromDouble(cpuP95)},
                {"gpuP95Ms", Value::FromDouble(gpuP95)},
                {"cpuBudgetMs", Value::FromDouble(CpuBudgetMs)},
                {"gpuBudgetMs", Value::FromDouble(GpuBudgetMs)},
                {"budgetMet", Value::FromBool(cpuP95 <= CpuBudgetMs && gpuP95 <= GpuBudgetMs)},
                {"frames", Value::FromArray(std::move(frames))},
            }),
            true);
        Require(static_cast<bool>(output), "could not publish benchmark report");
        return 0;
    }
} // namespace

int wmain(int argc, wchar_t** argv)
{
    try
    {
        bool diagnostics = false, vsync = false;
        for (int i = 2; i < argc; ++i)
        {
            const std::wstring_view option(argv[i]);
            if (option == L"--diagnostics" && !diagnostics)
                diagnostics = true;
            else if (option == L"--vsync" && !vsync)
                vsync = true;
            else
                return 2;
        }
        if (argc < 2)
        {
            std::cerr << "usage: AntPhase3FrameBenchmark <report.json> [--diagnostics] [--vsync]\n";
            return 2;
        }
        return Run(argv[1], diagnostics, vsync);
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
