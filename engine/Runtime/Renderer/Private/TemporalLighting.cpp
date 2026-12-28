#include "TemporalLighting.h"
#include "SceneDrawSubmission.h"
#include "MotionVectors.h"
#include "ShaderArtifact.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace Ant::Render
{
    using namespace Ant::RHI;
    using namespace Ant::Math;

    struct RadianceState
    {
        Ant::UniquePtr<IRHIPipeline> m_Pipeline;
        Ant::UniquePtr<IRHIPipeline> m_Meter, m_Scatter, m_Film;
        Ant::UniquePtr<IRHIBuffer> m_Reading;
        std::chrono::steady_clock::time_point m_LastSample;
        double m_LastWorldSeconds = 0;
        bool m_bCamera = false;
        Ant::UniquePtr<IRHISampler> m_Sampler;
        Ant::UniquePtr<IRHITexture> m_Colors[2];
        Ant::WeakPtr<RadianceFrame> m_Pending;
        Ant::SharedPtr<const MotionHistory> m_Objects;
        Ant::SharedPtr<const MotionPipelines> m_MotionPipelines;
        Matrix4x4 m_LastProjection, m_LastViewProjection;
        Vector3 m_Origin, m_Sun;
        float m_Intensity = 0, m_Exposure = 0, m_Indirect = -1;
        std::array<float, 4> m_Environment{};
        std::uint64_t m_LastFrame = 0;
        std::uint32_t m_Current = 0, m_Age = 0;
        bool m_bTemporal = false, m_bReflect = false;
    };

    Ant::SharedPtr<RadianceFrame> RadianceCache::Prepare(IRHIDevice& device, const RenderCamera& camera,
        const ForwardLightUniformData& light, const SceneBasePassGraphDesc& desc,
        bool temporal, bool reflections, float exposure, const SceneLightingOptions& settings)
    {
        const auto width = static_cast<std::uint32_t>(desc.m_Viewport.m_Width);
        const auto height = static_cast<std::uint32_t>(desc.m_Viewport.m_Height);
        if (!width || !height || (!temporal && !reflections && !settings.m_bPhotographicCamera &&
            !(settings.m_bEnableDiffuseGI && settings.m_ScreenDiffuseStrength>0)) ||
            std::abs(camera.m_ProjectionMatrix.At(2, 3) - 1.0) > 1.e-6 ||
            std::abs(camera.m_ProjectionMatrix.At(3, 3)) > 1.e-6) return {};
        // Two views prepared before a submit must not alias the write side.
        if (!m_State || m_State->m_Pending.Lock() ||
            m_State->m_Colors[0]->GetDesc().m_Width != width || m_State->m_Colors[0]->GetDesc().m_Height != height)
        {
            auto state = Ant::MakeShared<RadianceState>();
            const auto vertex = LoadBuiltinShaderBytecode(BuiltinShader::DaylightSkyVertex);
            const auto pixel = LoadBuiltinShaderBytecode(BuiltinShader::TemporalResolvePixel);
            state->m_Pipeline = device.CreateGraphicsPipeline({
                .m_VertexShader = {std::as_bytes(std::span(vertex))},
                .m_PixelShader = {std::as_bytes(std::span(pixel))},
                .m_ColorFormat = Format::R16G16B16A16Float,
                .m_bDepthWrite = false, .m_CullMode = CullMode::None,
                .m_DebugName = "Temporal.Resolve"});
            state->m_Sampler = device.CreateSampler({.m_Filter = SamplerFilter::Linear,
                .m_AddressU = SamplerAddressMode::Clamp, .m_AddressV = SamplerAddressMode::Clamp,
                .m_DebugName = "Temporal.Clamp"});
            for (auto& image : state->m_Colors)
                image = device.CreateTexture({.m_Width = width, .m_Height = height,
                    .m_Format = Format::R16G16B16A16Float, .m_Usage = TextureUsage::RenderTarget | TextureUsage::ShaderResource,
                    .m_DebugName = "Temporal.Radiance"});
            if (!state->m_Pipeline || !state->m_Sampler || !state->m_Colors[0] || !state->m_Colors[1])
                throw std::runtime_error("cannot build HDR history");
            m_State = std::move(state);
        }
        auto frame = Ant::MakeShared<RadianceFrame>();
        auto& state = *m_State;
        frame->m_bCamera = settings.m_bPhotographicCamera;
        frame->m_SampleTime = std::chrono::steady_clock::now();
        frame->m_WorldSeconds = desc.m_WorldTimeSeconds;
        if (frame->m_bCamera && !state.m_Reading)
        {
            const auto meter = LoadBuiltinShaderBytecode(BuiltinShader::CameraMeterCompute);
            state.m_Meter = device.CreateComputePipeline({{std::as_bytes(std::span(meter))}, "Camera.Meter"});
            const auto vertex = LoadBuiltinShaderBytecode(BuiltinShader::DaylightSkyVertex);
            const auto shader = [&](BuiltinShader id, const char* name) {
                const auto pixel = LoadBuiltinShaderBytecode(id);
                return device.CreateGraphicsPipeline({
                    .m_VertexShader = {std::as_bytes(std::span(vertex))},
                    .m_PixelShader = {std::as_bytes(std::span(pixel))},
                    .m_ColorFormat = Format::R16G16B16A16Float,
                    .m_bDepthWrite = false, .m_CullMode = CullMode::None,
                    .m_DebugName = name});
            };
            state.m_Scatter = shader(BuiltinShader::CameraScatterPixel,"Camera.Scatter");
            state.m_Film = shader(BuiltinShader::CameraFilmPixel,"Camera.Film");
            if (!state.m_Meter || !state.m_Scatter || !state.m_Film)
                throw std::runtime_error("photographic camera pipeline creation failed");
            state.m_Reading = device.CreateBuffer({16, BufferUsage::Storage,"Camera.Exposure"});
            if (!state.m_Reading) throw std::runtime_error("camera meter allocation failed");
        }
        frame->m_State = m_State;
        frame->m_Frame = desc.m_FrameNumber;
        frame->m_Write = state.m_Current ^ 1u;
        frame->m_Origin = camera.m_WorldTransform.GetLocation();
        frame->m_Projection = camera.m_ProjectionMatrix;
        frame->m_ViewProjection = Matrix4x4::Translation(frame->m_Origin) * camera.m_ViewProjectionMatrix;
        frame->m_Sun = light.m_Direction;
        frame->m_Intensity = light.m_Intensity;
        frame->m_Exposure = exposure;
        frame->m_Indirect = settings.m_bEnableDiffuseGI ? settings.m_ScreenDiffuseStrength : -1.f;
        frame->m_Environment = light.m_bHasHdrEnvironment ? light.m_HdrEnvironmentTintAndIntensity :
            std::array<float,4>{light.m_SkyColor.R(), light.m_SkyColor.G(), light.m_SkyColor.B(), light.m_AmbientIntensity};
        frame->m_bTemporal = temporal;
        frame->m_bReflect = reflections;
        const auto delta = frame->m_Origin - state.m_Origin;
        const auto forward = [](const Matrix4x4& vp) {
            return Vector3{vp.At(0, 3), vp.At(1, 3), vp.At(2, 3)};
        };
        frame->m_bValid = state.m_Age && frame->m_Frame == state.m_LastFrame + 1 &&
            frame->m_Projection.IsNearlyEqual(state.m_LastProjection, .00001) &&
            delta.LengthSquared() < 2.25 && forward(frame->m_ViewProjection).Dot(forward(state.m_LastViewProjection)) > .96 &&
            (frame->m_Sun - state.m_Sun).LengthSquared() < .0001 && state.m_Exposure == exposure &&
            state.m_Indirect == frame->m_Indirect && state.m_Environment == frame->m_Environment &&
            state.m_Intensity == frame->m_Intensity && state.m_bTemporal == temporal && state.m_bReflect == reflections;
        frame->m_Age = frame->m_bValid ? state.m_Age + 1 : 1u;
        if (temporal)
        {
            if (!state.m_MotionPipelines) state.m_MotionPipelines = Ant::MakeShared<MotionPipelines>(device);
            frame->m_MotionPipelines = state.m_MotionPipelines;
            frame->m_Objects = Ant::MakeShared<MotionHistory>();
            if (frame->m_bValid) frame->m_PreviousObjects = state.m_Objects;
        }
        if (frame->m_bCamera)
        {
            auto& lens = frame->m_Camera;
            // A rapid turn can invalidate image reprojection without changing the
            // eye's state of adaptation. Preserve metering across that boundary.
            // Teleports, discontinuous frames and authored preset changes still cut.
            const bool valid = state.m_bCamera && frame->m_Frame == state.m_LastFrame + 1 &&
                state.m_Age && delta.LengthSquared() < 6.25 && state.m_Exposure == exposure &&
                state.m_Environment == frame->m_Environment && state.m_Intensity == frame->m_Intensity &&
                frame->m_WorldSeconds >= state.m_LastWorldSeconds;
            const auto dt = frame->m_WorldSeconds > state.m_LastWorldSeconds && state.m_LastWorldSeconds > 0
                ? static_cast<float>(frame->m_WorldSeconds - state.m_LastWorldSeconds)
                : std::chrono::duration<float>(frame->m_SampleTime-state.m_LastSample).count();
            lens.m_Meter[0] = exposure;
            lens.m_Meter[1] = std::clamp(settings.m_CameraExposureRangeEV,0.f,4.f);
            lens.m_Meter[2] = valid ? std::clamp(dt,.001f,.1f) : 0.f;
            lens.m_Meter[3] = valid ? 1.f : 0.f;
            lens.m_Lens[0] = std::clamp(settings.m_CameraBloom,0.f,.5f);
            lens.m_Lens[1] = std::clamp(settings.m_CameraVignette,0.f,.7f);
            lens.m_Lens[2] = std::max(0.f,settings.m_CameraFocusMeters);
            lens.m_Lens[3] = std::clamp(settings.m_CameraFNumber,.8f,64.f);
            lens.m_Gate[0] = 1.f/width;
            lens.m_Gate[1] = 1.f/height;
            lens.m_Gate[3] = .024f;
            lens.m_Gate[2] = .5f*lens.m_Gate[3]*std::abs(static_cast<float>(frame->m_Projection.At(1,1)));
        }
        // History is stored on the unjittered grid. Translate from the current
        // camera origin before projecting into the preceding submitted frame.
        frame->m_Previous = frame->m_bValid ? Matrix4x4::Translation(delta) * state.m_LastViewProjection :
                                              frame->m_ViewProjection;
        const auto transform = frame->m_ViewProjection.Inverse() * frame->m_Previous;
        auto& data = frame->m_Data;
        for (int row = 0; row < 4; ++row)
            for (int col = 0; col < 4; ++col)
                data.m_ClipToPrevious[4*row + col] = static_cast<float>(transform.At(row, col));
        data.m_DepthTransform[0] = static_cast<float>(frame->m_Projection.At(3, 2));
        data.m_DepthTransform[1] = static_cast<float>(frame->m_Projection.At(2, 2));
        data.m_PixelStepAndJitter[0] = 1.f / width;
        data.m_PixelStepAndJitter[1] = 1.f / height;
        if (temporal)
        {
            constexpr float samples[8][2] = {{1,-3},{-1,3},{5,1},{-3,-5},{-5,5},{-7,-1},{3,7},{7,-7}};
            const auto& offset = samples[(frame->m_Age - 1) % 8];
            data.m_PixelStepAndJitter[2] = offset[0] / 16.f;
            data.m_PixelStepAndJitter[3] = offset[1] / 16.f;
        }
        data.m_Controls[0] = frame->m_bValid && temporal ? 1.0f : 0.0f;
        data.m_Controls[1] = 1.f / std::min(40u, frame->m_Age);
        data.m_Controls[2] = temporal ? 1.0f : 0.0f;
        // Convert the material diffusion radius from millimetres to pixels at unit depth.
        data.m_Controls[3] = std::clamp(settings.m_SkinDiffusionMillimeters, 0.f, 12.f) *
            .0005f * height * static_cast<float>(std::abs(frame->m_Projection.At(1, 1)));
        state.m_Pending = frame;
        return frame;
    }

    IRHITexture* RadianceFrame::Previous() const noexcept
    {
        return m_bValid ? m_State->m_Colors[m_Write ^ 1u].Get() : nullptr;
    }

    void RadianceFrame::Commit() noexcept
    {
        auto& state = *m_State;
        state.m_Current = m_Write;
        state.m_Objects = m_Objects;
        state.m_bCamera = m_bCamera;
        state.m_LastSample = m_SampleTime;
        state.m_LastWorldSeconds = m_WorldSeconds;
        state.m_LastFrame = m_Frame;
        state.m_LastProjection = m_Projection;
        state.m_LastViewProjection = m_ViewProjection;
        state.m_Origin = m_Origin;
        state.m_Sun = m_Sun;
        state.m_Exposure = m_Exposure;
        state.m_Intensity = m_Intensity;
        state.m_Environment = m_Environment;
        state.m_Indirect = m_Indirect;
        state.m_Age = m_Age;
        state.m_bTemporal = m_bTemporal;
        state.m_bReflect = m_bReflect;
        state.m_Pending.Reset();
    }

    void SceneDrawSubmission::SetRadiance(Ant::SharedPtr<RadianceFrame> frame)
    {
        m_Radiance = std::move(frame);
        if (!m_Radiance) return;
        const auto& c = m_Radiance->m_Data;
        m_View.m_TemporalJitterX = c.m_PixelStepAndJitter[2];
        m_View.m_TemporalJitterY = c.m_PixelStepAndJitter[3];
        auto shift = Matrix4x4::Identity();
        shift.Set(3, 0, 2.0 * m_View.m_TemporalJitterX * c.m_PixelStepAndJitter[0]);
        shift.Set(3, 1, -2.0 * m_View.m_TemporalJitterY * c.m_PixelStepAndJitter[1]);
        m_View.m_ProjectionMatrix = m_View.m_ProjectionMatrix * shift;
        m_View.m_ViewProjectionMatrix = m_View.m_ViewProjectionMatrix * shift;
        m_View.m_PreviousViewProjectionMatrix = m_Radiance->m_Previous;
        m_Light.m_bScreenReflections = m_Radiance->m_bReflect && m_Radiance->m_bValid;
        m_Light.m_bResolveSkinDiffusion = c.m_Controls[3] > 0;
        m_Stats.m_bSkinDiffusion = m_Light.m_bResolveSkinDiffusion;
        m_Stats.m_bTemporalAA = m_Radiance->m_bTemporal;
        m_Stats.m_bPhotographicCamera = m_Radiance->m_bCamera;
        m_Stats.m_bMeterHistoryValid = m_Radiance->m_Camera.m_Meter[3] > 0;
        m_Stats.m_MeterSeconds = m_Radiance->m_Camera.m_Meter[2];
        m_Stats.m_CameraFocusMeters = m_Radiance->m_Camera.m_Lens[2];
        m_Stats.m_CameraExposureRangeEV = m_Radiance->m_Camera.m_Meter[1];
        m_Stats.m_bTemporalHistoryValid = m_Radiance->m_bValid;
        m_Stats.m_bScreenReflections = m_Light.m_bScreenReflections;
    }

    RenderGraphTextureHandle RadianceFrame::SnapshotOpaque(RenderGraphBuilder& graph,
        const Ant::SharedPtr<RadianceFrame>& frame, RenderGraphTextureHandle hdr, RenderGraphTextureHandle depth)
    {
        const auto& view = frame->m_State->m_Colors[frame->m_Write]->GetDesc();
        const auto result = graph.CreateTexture({
            .m_Width = view.m_Width, .m_Height = view.m_Height,
            .m_Format = Format::R16G16B16A16Float,
            .m_Usage = TextureUsage::RenderTarget | TextureUsage::ShaderResource,
            .m_DebugName = "Optics.OpaqueRadiance"});
        RenderGraphRasterPassDesc pass;
        pass.m_Name = "Optics.CaptureOpaque";
        pass.m_ColorTarget = result;
        pass.m_ReadTextures = {hdr, depth};
        pass.m_Viewport = ViewportDesc(static_cast<float>(view.m_Width), static_cast<float>(view.m_Height));
        // Resolve already has a history-free path producing linear RGB and view-space Z.
        // Never commit this transient image as history, even when the view is cut.
        graph.AddRasterPass(std::move(pass), [frame,hdr,depth](RenderGraphRasterEncoder& encoder) {
            auto constants = frame->m_Data;
            constants.m_Controls[2] = constants.m_Controls[3] = 0.0f;
            const std::array bindings{
                RenderGraphShaderBinding{.m_Name = "TemporalView", .m_Constants = std::as_bytes(std::span(&constants, 1))},
                RenderGraphShaderBinding{.m_Name = "CurrentColor", .m_Texture = hdr},
                RenderGraphShaderBinding{.m_Name = "CurrentDepth", .m_Texture = depth},
                RenderGraphShaderBinding{.m_Name = "PreviousColor", .m_Texture = hdr},
                RenderGraphShaderBinding{.m_Name = "ObjectMotion", .m_Texture = hdr},
                RenderGraphShaderBinding{.m_Name = "HistorySampler", .m_Sampler = frame->m_State->m_Sampler.Get()}};
            encoder.DrawProgrammable({.m_Pipeline = frame->m_State->m_Pipeline.Get(), .m_Bindings = bindings, .m_VertexCount = 3});
        });
        return result;
    }

    RenderGraphTextureHandle RadianceFrame::Resolve(RenderGraphBuilder& graph, const Ant::SharedPtr<RadianceFrame>& frame,
        RenderGraphTextureHandle hdr, RenderGraphTextureHandle depth, RenderGraphTextureHandle history,
        RenderGraphTextureHandle motion)
    {
        auto& target = *frame->m_State->m_Colors[frame->m_Write];
        const auto destination = graph.ImportTexture({std::string(target.GetDebugName()), &target,
            target.GetCurrentAccess(), ResourceAccess::ShaderResource, target.GetUploadDependency()});
        RenderGraphRasterPassDesc pass;
        pass.m_Name = "Temporal.Resolve";
        pass.m_ColorTarget = destination;
        pass.m_ReadTextures = {hdr,depth};
        frame->m_Data.m_DepthTransform[2] = motion.IsValid() ? 1.0f : 0.0f;
        if (motion.IsValid()) pass.m_ReadTextures.push_back(motion);
        else motion = hdr;
        if (history.IsValid()) pass.m_ReadTextures.push_back(history);
        else history = hdr;
        pass.m_Viewport = ViewportDesc(static_cast<float>(target.GetDesc().m_Width), static_cast<float>(target.GetDesc().m_Height));
        graph.AddRasterPass(std::move(pass), [frame,hdr,depth,history,motion](RenderGraphRasterEncoder& encoder) {
            auto& state = *frame->m_State;
            const std::array bindings{
                RenderGraphShaderBinding{.m_Name = "TemporalView", .m_Constants = std::as_bytes(std::span(&frame->m_Data, 1))},
                RenderGraphShaderBinding{.m_Name = "CurrentColor", .m_Texture = hdr},
                RenderGraphShaderBinding{.m_Name = "CurrentDepth", .m_Texture = depth},
                RenderGraphShaderBinding{.m_Name = "PreviousColor", .m_Texture = history},
                RenderGraphShaderBinding{.m_Name = "ObjectMotion", .m_Texture = motion},
                RenderGraphShaderBinding{.m_Name = "HistorySampler", .m_Sampler = state.m_Sampler.Get()}};
            encoder.DrawProgrammable({.m_Pipeline = state.m_Pipeline.Get(), .m_Bindings = bindings, .m_VertexCount = 3});
            encoder.OnSuccessfulSubmit([frame] { frame->Commit(); });
        });
        if (!frame->m_bCamera) return destination;
        auto& sensor = *frame->m_State->m_Reading;
        const auto reading = graph.ImportBuffer({std::string(sensor.GetDebugName()), &sensor,
            sensor.GetCurrentAccess(), ResourceAccess::ShaderResource, sensor.GetUploadDependency()});
        graph.AddComputePass({
            .m_Name = "Camera.Meter",
            .m_TextureUses = {{destination,ResourceAccess::ShaderResource}},
            .m_BufferUses = {{reading,ResourceAccess::UnorderedAccess}}},
            [frame,destination,reading](RenderGraphComputeEncoder& encoder) {
                const std::array inputs{
                    RenderGraphShaderBinding{.m_Name="CameraSettings", .m_Constants=std::as_bytes(std::span(&frame->m_Camera,1))},
                    RenderGraphShaderBinding{.m_Name="LensScene", .m_Texture=destination},
                    RenderGraphShaderBinding{.m_Name="LightMeter", .m_Buffer=reading}};
                encoder.DispatchProgrammable(*frame->m_State->m_Meter,inputs,1,1,1);
            });
        const auto& size = target.GetDesc();
        auto cameraPass = [&](const char* name, unsigned width, unsigned height, RenderGraphTextureHandle diffusion) {
            const auto result = graph.CreateTexture({.m_Width=width,.m_Height=height,
                .m_Format=Format::R16G16B16A16Float,
                .m_Usage=TextureUsage::RenderTarget | TextureUsage::ShaderResource,
                .m_DebugName=name});
            RenderGraphRasterPassDesc lens;
            lens.m_Name = name;
            lens.m_ColorTarget = result;
            lens.m_Viewport = ViewportDesc(static_cast<float>(width),static_cast<float>(height));
            lens.m_ReadTextures.push_back(destination);
            if (diffusion.IsValid()) lens.m_ReadTextures.push_back(diffusion);
            lens.m_BufferUses.push_back({reading,ResourceAccess::ShaderResource});
            graph.AddRasterPass(std::move(lens), [frame,reading,destination,diffusion](RenderGraphRasterEncoder& encoder) {
                auto& state = *frame->m_State;
                const std::array inputs{
                    RenderGraphShaderBinding{.m_Name="CameraSettings", .m_Constants=std::as_bytes(std::span(&frame->m_Camera,1))},
                    RenderGraphShaderBinding{.m_Name="LensScene", .m_Texture=destination},
                    RenderGraphShaderBinding{.m_Name="MeterReading", .m_Buffer=reading},
                    RenderGraphShaderBinding{.m_Name="LensFilter", .m_Sampler=state.m_Sampler.Get()},
                    RenderGraphShaderBinding{.m_Name="Diffusion", .m_Texture=diffusion}};
                const bool applyFilm = diffusion.IsValid();
                encoder.DrawProgrammable({.m_Pipeline=applyFilm ? state.m_Film.Get() : state.m_Scatter.Get(),
                    .m_Bindings=std::span(inputs).first(applyFilm ? 5u : 4u),.m_VertexCount=3});
            });
            return result;
        };
        const auto glow = cameraPass("Camera.Scatter",(size.m_Width+3u)/4u,(size.m_Height+3u)/4u,{});
        return cameraPass("Camera.Film",size.m_Width,size.m_Height,glow);
    }
}

