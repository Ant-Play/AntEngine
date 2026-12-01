#include "SandboxNormalProof.h"

#include "ForwardLightUniformData.h"
#include "Logging/Log.h"
#include "NormalTransform.h"
#include "PrimitiveUniformData.h"

#include "Math/Matrix.h"
#include "Math/Vector.h"
#include "Templates/UniquePtr.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <numbers>
#include <string>
#include <system_error>

#if defined(_WIN32)
#include "D3D12RHI.h"
#endif

ANT_DEFINE_LOG_CATEGORY_STATIC(LogSandboxNormalProof, Log, VeryVerbose);

namespace Ant::Sandbox
{
    namespace
    {
        constexpr std::uint32_t ProofWidth = 64;
        constexpr std::uint32_t ProofHeight = 64;
        constexpr float PixelTolerance = 0.02f;

#if defined(_WIN32)
        struct ProofVertex
        {
            float m_Position[3];
            float m_UV[2];
            float m_Normal[3];
        };

        struct PixelSample
        {
            std::uint32_t m_X = 0;
            std::uint32_t m_Y = 0;
        };

        bool WritePpm(
            const std::filesystem::path& path,
            const Ant::D3D12::D3D12TextureReadback& readback)
        {
            std::ofstream output(path, std::ios::binary | std::ios::trunc);
            if (!output)
            {
                return false;
            }

            output << "P6\n" << ProofWidth << ' ' << ProofHeight << "\n255\n";
            for (std::uint32_t y = 0; y < ProofHeight; ++y)
            {
                for (std::uint32_t x = 0; x < ProofWidth; ++x)
                {
                    const std::size_t offset =
                        (static_cast<std::size_t>(y) * readback.m_RowPitchInBytes) +
                        (static_cast<std::size_t>(x) * 4u);
                    const char rgb[3] = {
                        static_cast<char>(readback.m_Pixels[offset + 2u]),
                        static_cast<char>(readback.m_Pixels[offset + 1u]),
                        static_cast<char>(readback.m_Pixels[offset + 0u]),
                    };
                    output.write(rgb, sizeof(rgb));
                }
            }
            output.flush();
            if (!output.good())
            {
                return false;
            }
            output.close();
            return !output.fail();
        }

        Ant::Status RunD3D12NormalProof(const std::filesystem::path& capturePath)
        {
            if (capturePath.empty())
            {
                return Ant::Status::Failure("normal proof requires a non-empty capture path");
            }

            const std::filesystem::path metricsPath =
                capturePath.parent_path() / "nonuniform-normal-metrics.txt";
            std::error_code directoryError;
            if (!capturePath.parent_path().empty())
            {
                std::filesystem::create_directories(capturePath.parent_path(), directoryError);
            }
            if (directoryError)
            {
                return Ant::Status::Failure(
                    "failed to create normal proof output directory: " + directoryError.message());
            }

            Ant::RHI::DeviceDesc deviceDesc;
            deviceDesc.m_Backend = Ant::RHI::RHIBackendType::D3D12;
            deviceDesc.m_bEnableDebugLayer = false;
            deviceDesc.m_bEnableGpuValidation = false;
            Ant::UniquePtr<Ant::RHI::IRHIDevice> device =
                Ant::D3D12::CreateD3D12Device(deviceDesc);

            Ant::UniquePtr<Ant::RHI::IRHITexture> renderTarget = device->CreateTexture(
                Ant::RHI::TextureDesc{
                    .m_Width = ProofWidth,
                    .m_Height = ProofHeight,
                    .m_Format = Ant::RHI::Format::B8G8R8A8Unorm,
                    .m_Usage = Ant::RHI::TextureUsage::RenderTarget |
                        Ant::RHI::TextureUsage::ShaderResource,
                    .m_ClearColor = Ant::RHI::ClearColor(0.0f, 0.0f, 0.0f, 1.0f),
                    .m_DebugName = "NormalProof.Target",
                });

            const Ant::Math::Vector3 localNormal =
                Ant::Math::Vector3(1.0, 1.0, 1.0).Normalized();
            const std::array<ProofVertex, 4> vertices = {
                ProofVertex{{-0.375f, -0.75f, 0.0f}, {0.0f, 1.0f}, {
                    static_cast<float>(localNormal.X()),
                    static_cast<float>(localNormal.Y()),
                    static_cast<float>(localNormal.Z())}},
                ProofVertex{{-0.375f, 0.75f, 0.0f}, {0.0f, 0.0f}, {
                    static_cast<float>(localNormal.X()),
                    static_cast<float>(localNormal.Y()),
                    static_cast<float>(localNormal.Z())}},
                ProofVertex{{0.375f, -0.75f, 0.0f}, {1.0f, 1.0f}, {
                    static_cast<float>(localNormal.X()),
                    static_cast<float>(localNormal.Y()),
                    static_cast<float>(localNormal.Z())}},
                ProofVertex{{0.375f, 0.75f, 0.0f}, {1.0f, 0.0f}, {
                    static_cast<float>(localNormal.X()),
                    static_cast<float>(localNormal.Y()),
                    static_cast<float>(localNormal.Z())}},
            };
            constexpr std::array<std::uint32_t, 6> indices = {0u, 1u, 2u, 2u, 1u, 3u};
            const Ant::RHI::BufferInitialData vertexInitialData{
                .m_Data = vertices.data(),
                .m_SizeInBytes = sizeof(vertices),
            };
            const Ant::RHI::BufferInitialData indexInitialData{
                .m_Data = indices.data(),
                .m_SizeInBytes = sizeof(indices),
            };
            Ant::UniquePtr<Ant::RHI::IRHIBuffer> vertexBuffer = device->CreateBuffer(
                Ant::RHI::BufferDesc{
                    .m_SizeInBytes = sizeof(vertices),
                    .m_Usage = Ant::RHI::BufferUsage::Vertex,
                    .m_DebugName = "NormalProof.Vertices",
                },
                &vertexInitialData);
            Ant::UniquePtr<Ant::RHI::IRHIBuffer> indexBuffer = device->CreateBuffer(
                Ant::RHI::BufferDesc{
                    .m_SizeInBytes = sizeof(indices),
                    .m_Usage = Ant::RHI::BufferUsage::Index,
                    .m_DebugName = "NormalProof.Indices",
                },
                &indexInitialData);

            constexpr std::array scale{2.0, 1.0, 0.5};
            constexpr double yawDegrees = 25.0;
            const Ant::Math::Matrix4x4 localToWorld =
                Ant::Math::Matrix4x4::Scale(Ant::Math::Vector3(scale[0], scale[1], scale[2])) *
                Ant::Math::Matrix4x4::RotationYawPitchRollDegrees(yawDegrees, 0.0, 0.0);
            const Ant::Render::NormalToWorldResult normalResult =
                Ant::Render::BuildNormalToWorld(localToWorld);
            if (normalResult.m_bUsedSingularFallback || normalResult.m_NormalToWorld.ContainsNaN())
            {
                return Ant::Status::Failure("normal proof produced an invalid normal matrix");
            }

            Ant::Render::PrimitiveUniformData primitiveUniform;
            primitiveUniform.m_LocalToWorld = localToWorld;
            primitiveUniform.m_NormalToWorld = normalResult.m_NormalToWorld;
            primitiveUniform.m_PreviousLocalToWorld = localToWorld;
            Ant::RHI::MeshUniformData uniformData;
            uniformData.m_Primitive = primitiveUniform.ToRHI();
            Ant::Render::ForwardLightUniformData lighting;
            lighting.m_DebugView = Ant::Render::LightingDebugView::Normals;
            uniformData.m_ForwardLight = lighting.ToRHI();

            // Apply reciprocal scale and yaw directly to (1, 1, 1).
            // The reference shares no matrix operations with BuildNormalToWorld.
            const double inverseX = 1.0 / scale[0];
            const double inverseY = 1.0 / scale[1];
            const double inverseZ = 1.0 / scale[2];
            const double inverseLength = 1.0 / std::sqrt(
                inverseX * inverseX + inverseY * inverseY + inverseZ * inverseZ);
            const double yawRadians = yawDegrees * std::numbers::pi / 180.0;
            const double cosine = std::cos(yawRadians);
            const double sine = std::sin(yawRadians);
            const std::array expectedWorldNormal{
                (inverseX * cosine - inverseY * sine) * inverseLength,
                (inverseX * sine + inverseY * cosine) * inverseLength,
                inverseZ * inverseLength,
            };

            Ant::UniquePtr<Ant::RHI::IRHICommandList> commandList = device->CreateCommandList();
            commandList->Begin();
            commandList->BeginTextureRenderPass(Ant::RHI::TextureRenderPassDesc{
                .m_ColorTarget = renderTarget.get(),
                .m_ColorClear = Ant::RHI::ClearColor(0.0f, 0.0f, 0.0f, 1.0f),
                .m_Viewport = Ant::RHI::ViewportDesc(
                    static_cast<float>(ProofWidth),
                    static_cast<float>(ProofHeight)),
            });
            commandList->SetMeshUniformData(uniformData);
            commandList->SetMaterialBinding(Ant::RHI::MaterialBinding{});
            commandList->DrawMesh(Ant::RHI::DrawMeshDesc{
                .m_VertexBuffer = vertexBuffer.get(),
                .m_IndexBuffer = indexBuffer.get(),
                .m_VertexStrideInBytes = sizeof(ProofVertex),
                .m_VertexCount = static_cast<std::uint32_t>(vertices.size()),
                .m_IndexFormat = Ant::RHI::IndexFormat::Uint32,
                .m_IndexCount = static_cast<std::uint32_t>(indices.size()),
            });
            commandList->EndTextureRenderPass();
            commandList->End();
            device->GetGraphicsQueue().Execute(*commandList);
            device->GetGraphicsQueue().WaitForIdle();

            const Ant::D3D12::D3D12TextureReadback readback =
                Ant::D3D12::ReadbackTexturePixels(*renderTarget);
            const std::size_t minimumReadbackSize =
                static_cast<std::size_t>(readback.m_RowPitchInBytes) * ProofHeight;
            if (readback.m_RowPitchInBytes < ProofWidth * 4u ||
                readback.m_Pixels.size() < minimumReadbackSize)
            {
                return Ant::Status::Failure("normal proof readback was smaller than the render target");
            }
            if (!WritePpm(capturePath, readback))
            {
                return Ant::Status::Failure("failed to write normal proof PPM");
            }

            constexpr std::array<PixelSample, 4> Samples = {
                PixelSample{24u, 24u},
                PixelSample{40u, 24u},
                PixelSample{24u, 40u},
                PixelSample{40u, 40u},
            };
            std::ofstream metrics(metricsPath, std::ios::trunc);
            if (!metrics)
            {
                return Ant::Status::Failure("failed to write normal proof metrics");
            }
            metrics << std::fixed << std::setprecision(6);
            metrics << "encoding=world-normal-rgb-snorm\n";
            metrics << "scale=(" << scale[0] << ',' << scale[1] << ',' << scale[2] << ")\n";
            metrics << "yaw_degrees=" << yawDegrees << '\n';
            metrics << "expected_world_normal=(" << expectedWorldNormal[0] << ','
                    << expectedWorldNormal[1] << ',' << expectedWorldNormal[2] << ")\n";
            metrics << "tolerance=" << PixelTolerance << '\n';

            bool bAllSamplesPassed = true;
            for (const PixelSample sample : Samples)
            {
                const std::size_t offset =
                    (static_cast<std::size_t>(sample.m_Y) * readback.m_RowPitchInBytes) +
                    (static_cast<std::size_t>(sample.m_X) * 4u);
                const std::array actualWorldNormal{
                    static_cast<double>(readback.m_Pixels[offset + 2u]) * (2.0 / 255.0) - 1.0,
                    static_cast<double>(readback.m_Pixels[offset + 1u]) * (2.0 / 255.0) - 1.0,
                    static_cast<double>(readback.m_Pixels[offset + 0u]) * (2.0 / 255.0) - 1.0,
                };
                const std::array error{
                    std::abs(actualWorldNormal[0] - expectedWorldNormal[0]),
                    std::abs(actualWorldNormal[1] - expectedWorldNormal[1]),
                    std::abs(actualWorldNormal[2] - expectedWorldNormal[2]),
                };
                const bool bSamplePassed =
                    error[0] <= PixelTolerance && error[1] <= PixelTolerance && error[2] <= PixelTolerance;
                bAllSamplesPassed = bAllSamplesPassed && bSamplePassed;
                metrics << "sample x=" << sample.m_X
                        << " y=" << sample.m_Y
                        << " actual_world_normal=(" << actualWorldNormal[0] << ','
                        << actualWorldNormal[1] << ',' << actualWorldNormal[2] << ')'
                        << " absolute_error=(" << error[0] << ',' << error[1] << ',' << error[2] << ')'
                        << " pass=" << (bSamplePassed ? "true" : "false") << '\n';
            }
            metrics << "success=" << (bAllSamplesPassed ? "true" : "false") << '\n';
            metrics.flush();
            if (!metrics.good())
            {
                return Ant::Status::Failure("failed while writing normal proof metrics");
            }
            metrics.close();
            if (metrics.fail())
            {
                return Ant::Status::Failure("failed while closing normal proof metrics");
            }

            if (bAllSamplesPassed)
            {
                ANT_LOG(
                    LogSandboxNormalProof,
                    Display,
                    "NormalProofResult program=AntSandbox success=true samples={} tolerance={} capture={} metrics={}",
                    Samples.size(),
                    PixelTolerance,
                    capturePath.generic_string(),
                    metricsPath.generic_string());
            }
            else
            {
                ANT_LOG(
                    LogSandboxNormalProof,
                    Error,
                    "NormalProofResult program=AntSandbox success=false samples={} tolerance={} capture={} metrics={}",
                    Samples.size(),
                    PixelTolerance,
                    capturePath.generic_string(),
                    metricsPath.generic_string());
            }
            return bAllSamplesPassed
                ? Ant::Status::Success()
                : Ant::Status::Failure("normal proof pixel tolerance exceeded");
        }
#endif
    }

    Ant::Status RunNormalProof(
        Ant::RHI::RHIBackendType backend,
        const std::filesystem::path& capturePath)
    {
        if (backend != Ant::RHI::RHIBackendType::D3D12)
        {
            ANT_LOG(
                LogSandboxNormalProof,
                Error,
                "NormalProofResult program=AntSandbox success=false reason=d3d12-required");
            return Ant::Status::Failure("normal proof requires --rhi=d3d12");
        }

#if defined(_WIN32)
        try
        {
            return RunD3D12NormalProof(capturePath);
        }
        catch (const std::exception& exception)
        {
            ANT_LOG(
                LogSandboxNormalProof,
                Error,
                "NormalProofResult program=AntSandbox success=false reason={}",
                exception.what());
            return Ant::Status::Failure(exception.what());
        }
#else
        (void)capturePath;
        ANT_LOG(
            LogSandboxNormalProof,
            Error,
            "NormalProofResult program=AntSandbox success=false reason=platform-unavailable");
        return Ant::Status::Failure("D3D12 normal proof is unavailable on this platform");
#endif
    }
}
