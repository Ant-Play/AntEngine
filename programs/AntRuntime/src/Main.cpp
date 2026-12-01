#include "EngineLoop.h"
#include "FirstLightRenderer.h"
#include "GameInstance.h"
#include "IO/NativeIoPath.h"
#include "NullRHI.h"
#include "RuntimePackage.h"
#include "Serialization/Json.h"
#include "ShaderArtifact.h"

#include <charconv>
#include <iostream>
#include <set>
#include <stdexcept>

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
        bool m_bValidateOnly = false;
        bool m_bCaptureFrameReport = false;
        bool m_bRequireRHIValidation = false;
    };

    Options ParseOptions(int argc, char** argv)
    {
        Options options;
        std::set<std::string_view> seen;
        for (int index = 1; index < argc; ++index)
        {
            const std::string_view argument(argv[index]);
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
        return options;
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

    class RuntimeListener final : public Ant::Application::IEngineLoopListener
    {
    public:
        RuntimeListener(GameInstance& game, const Options& options)
            : m_Game(game), m_Options(options)
        {
        }

        Ant::Status OnInit(Ant::Application::EngineLoop& loop) override
        {
            Ant::Render::FirstLightRendererDesc renderer;
            renderer.m_Backend = m_Options.m_RHI;
            renderer.m_World = &m_Game.GetWorld();
            renderer.m_bCaptureFrameReport = m_Options.m_bCaptureFrameReport;
            renderer.m_AssetManager = &m_Game.GetAssets();
            renderer.m_bEnableVSync = m_Options.m_Frames == 0;
            renderer.m_bEnableDebugLayer = m_Options.m_bRequireRHIValidation;
            renderer.m_bRequireRHIValidation = m_Options.m_bRequireRHIValidation;
            if (!m_Renderer.Init(*loop.GetMainWindow(), renderer))
            {
                return Remember(Ant::Status::Failure("could not initialize staged world renderer"));
            }
            return Remember(m_Game.BeginPlay());
        }

        Ant::Status Tick(Ant::Application::EngineLoop&, double deltaSeconds) override
        {
            auto status = m_Game.Tick(deltaSeconds);
            if (!status)
            {
                return Remember(std::move(status));
            }
            return Remember(m_Frames.Tick(m_Renderer));
        }

        void OnExit(Ant::Application::EngineLoop&) override
        {
            (void)Remember(m_Game.EndPlay());
            if (m_Options.m_bCaptureFrameReport && !m_Renderer.GetLastFrameReport().empty())
                std::cout << "AntRenderFrameReport " << m_Renderer.GetLastFrameReport() << '\n';
            (void)Remember(m_Renderer.Shutdown());
        }

        void OnWindowResize(Ant::Application::EngineLoop&, Ant::Application::IWindow&,
            std::uint32_t width, std::uint32_t height) override
        {
            m_Renderer.Resize(width, height);
        }

        [[nodiscard]] const std::string& GetError() const noexcept { return m_Error; }
        [[nodiscard]] const Ant::Render::RenderSmokeSummary& GetFrameSummary() const noexcept
        {
            return m_Frames.GetSummary();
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
        Ant::Render::FirstLightRenderer m_Renderer;
        Ant::Render::RenderSmokeTracker m_Frames;
        std::string m_Error;
    };

    void WriteResult(const Value& result, std::ostream& stream = std::cout)
    {
        stream << "AntRuntimeResult " << Ant::Json::Write(result, false) << '\n';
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
        bool success, const std::string& error)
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
            { "actors", Value::FromUInt64(game.GetWorld().GetActorCount()) },
            { "frames", Value::FromUInt64(frames.m_Frames) },
            { "presented", Value::FromUInt64(frames.m_Presented) },
            { "draws", Value::FromUInt64(frames.m_Draws) },
            { "passes", Value::FromUInt64(frames.m_Passes) },
            { "shaderArtifact", Value::FromBool(manifest.m_ShaderArtifact.has_value()) },
            { "assets", Value::FromObject(std::move(assets)) },
            { "scripts", Value::FromArray(DescribeScripts(game)) },
        };
        if (!success)
        {
            output.emplace("error", Value::FromString(error));
        }
        return Value::FromObject(std::move(output));
    }

    int Run(const Options& options)
    {
        const auto executable = GetExecutablePath();
        const auto root = executable.parent_path();
        const auto manifest = ReadRuntimePackage(root);
        if (!std::filesystem::equivalent(Ant::Core::ToNativeIoPath(executable),
            Ant::Core::ToNativeIoPath(root / manifest.m_Executable.m_Path)))
        {
            throw std::runtime_error("running executable does not match the stage manifest");
        }
        ValidateShader(root, manifest);
        GameInstance game(root, manifest);

        const bool nullRHI = options.m_RHI == RHIBackendType::Null;
        if (options.m_bValidateOnly)
        {
            WriteResult(DescribeResult(manifest, game, {}, true, nullRHI, true, {}));
            return 0;
        }

#if defined(_WIN32)
        Ant::D3D12::RegisterD3D12Backend();
#endif
        Ant::NullRHI::RegisterNullBackend();
        RuntimeListener listener(game, options);
        Ant::Application::EngineLoopDesc loopDesc;
        loopDesc.m_MainWindowDesc.m_Title = "AntRuntime";
        loopDesc.m_MainWindowDesc.m_Width = 1280;
        loopDesc.m_MainWindowDesc.m_Height = 720;
        loopDesc.m_Listener = &listener;
        loopDesc.m_MaxFrames = options.m_Frames;
        Ant::Application::EngineLoop loop;
        const int result = loop.Run(loopDesc);
        const auto& frames = listener.GetFrameSummary();
        const bool success = result == 0 && listener.GetError().empty() &&
            (options.m_Frames == 0 || frames.m_Frames == options.m_Frames);
        std::string error = listener.GetError();
        if (!success && error.empty())
        {
            error = "runtime loop exited unexpectedly with code " + std::to_string(result);
        }
        WriteResult(DescribeResult(manifest, game, frames, false, nullRHI, success, error));
        return success ? 0 : (result == 0 ? 1 : result);
    }
}

int main(int argc, char** argv)
{
    try
    {
        return Run(ParseOptions(argc, argv));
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
