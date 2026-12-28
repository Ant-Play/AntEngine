#include "ForwardLightUniformData.h"
#include "MeshShaderLayout.h"
#include "RenderGraphBuilder.h"
#include "ShaderArtifact.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <iostream>
#include <span>
#include <stdexcept>
#include <vector>

namespace Ant::Tests
{
    using namespace Ant::Render;
    using namespace Ant::RHI;

    namespace
    {
        // Independent fixture inputs in the shader BVH format.
        struct alignas(16) Node
        {
            float m_Min[3];
            std::uint32_t m_First;
            float m_Max[3];
            std::uint32_t m_CountAndEscape;
        };

        struct alignas(16) Triangle
        {
            float m_Position[3];
            std::uint32_t m_DoubleSided;
            float m_EdgeA[3];
            float m_Red;
            float m_EdgeB[3];
            float m_Green;
            float m_Normal[3];
            float m_Blue;
            float m_Emission[3];
            std::uint32_t m_Mask = 0xffffffffu;
        };

        struct alignas(16) StaticDirectoryNode
        {
            float m_Min[3];
            std::uint32_t m_Root;
            float m_Max[3];
            std::uint32_t m_Escape;
            std::uint32_t m_TriangleStart, m_OpacityStart, m_NodeCount, m_Padding;
        };

        struct alignas(16) Mask
        {
            float m_UvAndEdge[4];
            float m_LastEdgeAndCutoff[4];
            std::uint32_t m_Texels[4];
        };

        struct RayResult
        {
            std::array<std::uint32_t, 4> m_Base;
            std::array<std::array<std::uint32_t, 4>, DiffuseGILocalGroups> m_Local;

            float Radiance(std::size_t channel) const
            {
                float value = std::bit_cast<float>(m_Base[channel]);
                for (const auto& group : m_Local)
                    value += std::bit_cast<float>(group[channel]);
                return value;
            }
        };
        static_assert(sizeof(Node) == 32 && sizeof(Triangle) == 80 && sizeof(Mask) == 48);
        static_assert(sizeof(RayResult) == DiffuseGIRayResultBytes);
        constexpr std::uint32_t BackFaceBit = 0x80000000u;
        constexpr std::uint32_t SkyMissBit = 1u;
        constexpr std::uint32_t RayDistanceMask = ~(BackFaceBit | SkyMissBit);
        static_assert(sizeof(StaticDirectoryNode) == 48);
    }

    void CheckDiffuseGIRayScheduling(IRHIDevice& device)
    {
        const std::array stableNode{Node{{-3, -3, -2}, 0, {3, 3, 2}, (4u << 28) | 1u}};
        const std::array directory{StaticDirectoryNode{{-3, -3, -2}, 1, {3, 3, 2}, 1, 0, 0, 1, 0}};
        const std::array stableTriangles{
            Triangle{{-3, -3, -2}, 0, {6, 0, 0}, .72f, {6, 6, 0}, .17f, {0, 0, 1}, .31f, {.08f, 0, 0}},
            Triangle{{-3, -3, -2}, 0, {6, 6, 0}, .72f, {0, 6, 0}, .17f, {0, 0, 1}, .31f, {.08f, 0, 0}},
            Triangle{{-3, -3, 2}, 0, {6, 0, 0}, .15f, {6, 6, 0}, .42f, {0, 0, 1}, .64f, {0, .15f, 0}},
            Triangle{{-3, -3, 2}, 0, {6, 6, 0}, .15f, {0, 6, 0}, .42f, {0, 0, 1}, .64f, {0, .15f, 0}},
        };
        const std::array emptyOpacity{0u};
        // The relocated block keeps its local triangle and alpha indices, with nonzero buffer bases.
        // Translate the entire masked child by (+4, -2, +3). The independent
        // CPU ray results below still expect the original world-space geometry.
        struct MovingRoot { StaticDirectoryNode m_Header; float m_Translation[4]; };
        static_assert(sizeof(MovingRoot) == 64);
        const std::array movingDirectory{MovingRoot{
            StaticDirectoryNode{{-1.5f, -1.5f, 1}, 2, {1.5f, 1.5f, 1}, 1, 1, 16, 1, 0}, {4, -2, 3, 0}}};
        const std::array movingNode{Node{}, Node{{-5.5f, .5f, -2}, 0, {-2.5f, 3.5f, -2}, (2u << 28) | 1u}};
        // The first float3 is deliberately unused. Two normals precede four
        // shared corners. Both mask indices skip the two immutable face records.
        using Float3 = std::array<float, 3>;
        const std::array movingVectors{
            Float3{}, Float3{0, 0, -1}, Float3{0, 0, -1},
            Float3{-5.5f, .5f, -2}, Float3{-2.5f, .5f, -2},
            Float3{-2.5f, 3.5f, -2}, Float3{-5.5f, 3.5f, -2},
        };
        struct Face
        {
            std::uint32_t m_Indices[3], m_DoubleSided;
            float m_Albedo[3];
            std::uint32_t m_Mask;
            float m_Emission[3];
            std::uint32_t m_Padding;
        };
        struct OpacityFixture
        {
            std::array<std::uint32_t, 4> m_UnusedPrefix;
            std::array<Face, 2> m_Faces;
            std::array<Mask, 2> m_Masks;
            std::uint32_t m_Pixels;
        };
        static_assert(sizeof(Face) == 48 && offsetof(OpacityFixture, m_Pixels) == 16 + 192);
        const std::array movingOpacity{OpacityFixture{{}, {
            Face{{2, 3, 4}, 1, {.2f, .8f, .1f}, 2, {0, .12f, 0}, 0},
            Face{{2, 4, 5}, 1, {.2f, .8f, .1f}, 3, {0, .12f, 0}, 0},
        }, {
            Mask{{0, 0, 1, 0}, {1, 1, 1, .5f}, {192, 2, 1, 0}},
            Mask{{0, 0, 1, 1}, {0, 1, 1, .5f}, {192, 2, 1, 0}},
        }, 0x0000ff00u}};
        std::array<PackedLocalLight, 65> localLights;
        for (auto& light : localLights)
            light = PackLocalLight({.m_Position = {100, 0, 0}, .m_Range = 5});
        // Split the blue source across a full batch, both sides of its high bit
        // and a single-entry tail. All four groups must survive ray scheduling.
        constexpr std::array sourceIndices{8u, 31u, 32u, 64u};
        for (std::uint32_t group = 0; group < sourceIndices.size(); ++group)
        {
            auto& light = localLights[sourceIndices[group]];
            light = PackLocalLight({.m_Position = {1.1, 0, .65}, .m_Color = {0, 0, 1, 1},
                .m_Intensity = 2.5f, .m_Range = 5});
            // Each row contributes to bit "group" of its own four-way group.
            light.m_ConeAndType[3] = std::bit_cast<float>(group * 4u + group);
        }

        // Width changes only affect dispatch. Keep the reference and the
        // reduction passes at 32 lanes, and exercise both sides of each step.
        constexpr auto lanes = [](std::uint32_t n) {
            return DiffuseGITraceDispatch::Plan(n, DiffuseGIPrimaryRays).m_ActiveLanes;
        };
        static_assert(DiffuseGITraceDispatch::Plan(0, DiffuseGIPrimaryRays).m_Groups == 0);
        static_assert(lanes(64) == 4 && lanes(65) == 8 && lanes(128) == 8 && lanes(129) == 16);
        static_assert(lanes(256) == 16 && lanes(257) == 32 && lanes(4096) == 32);
        static_assert(DiffuseGITraceDispatch::Plan(3, 7).m_Groups == 6);
        constexpr std::array probes{5u, 1u, 3u, 4u, 0u, 2u, 11u, 7u, 9u, 8u, 6u, 10u, 17u};
        std::vector<std::uint32_t> schedule(probes.begin(), probes.end());
        schedule.insert(schedule.end(), DiffuseGIRayOrder.begin(), DiffuseGIRayOrder.end());
        constexpr auto sampleCount = probes.size() * DiffuseGIPrimaryRays;
        constexpr auto resultBytes = sampleCount * sizeof(RayResult);
        using SecondaryResult = std::array<float, 3>;
        static_assert(sizeof(SecondaryResult) == DiffuseGISecondaryRayResultBytes);
        constexpr auto secondaryCount = probes.size() * DiffuseGISecondaryRays;
        constexpr auto totalResultBytes = resultBytes + secondaryCount * sizeof(SecondaryResult);
        constexpr std::size_t gridProbes = 27;
        constexpr auto probeBytes = gridProbes * DiffuseGIProbeBytes;
        const std::vector<std::uint32_t> unwritten(totalResultBytes / 4u, 0x7fc00000u);
        const std::vector<std::uint32_t> unwrittenProbes(probeBytes / 4u, 0x7fc00000u);

        DiffuseGIUpdateConstants constants{};
        constants.m_ProbeOriginSpacing[0] = -.75f;
        constants.m_ProbeOriginSpacing[1] = -.75f;
        constants.m_ProbeOriginSpacing[2] = -.5f;
        constants.m_ProbeOriginSpacing[3] = .75f;
        constants.m_ProbeGridAndNodes[0] = 3;
        constants.m_ProbeGridAndNodes[1] = 3;
        constants.m_ProbeGridAndNodes[2] = 3;
        constants.m_ProbeGridAndNodes[3] = 1;
        constants.m_TraceDistanceAndBias[0] = 8;
        constants.m_TraceDistanceAndBias[1] = .003f;
        // The fixture's planes are separated by up to four units.
        constants.m_TraceDistanceAndBias[2] = 5;
        constants.m_SunDirection[2] = constants.m_SunDirection[3] = 1;
        constants.m_SunRadiance[0] = constants.m_SunRadiance[1] = 1;
        constants.m_SunRadiance[3] = 3;
        constants.m_TraceCounts[0] = static_cast<std::uint32_t>(localLights.size());
        constants.m_TraceCounts[1] = DiffuseGIPrimaryRays;
        constants.m_TraceCounts[2] = DiffuseGIProbeBytes;
        constants.m_TraceCounts[3] = 1;
        constants.m_TraceBatch[0] = static_cast<std::uint32_t>(probes.size());
        constants.m_TraceBatch[1] = 1;
        constants.m_TraceBatch[2] = 2;
        constants.m_TraceBatch[3] = 1;

        const auto make = [&](const auto& values, const char* name) {
            const auto bytes = std::as_bytes(std::span(values));
            const BufferInitialData data{bytes.data(), bytes.size()};
            return device.CreateBuffer({bytes.size(), BufferUsage::Storage, name}, &data);
        };
        const std::array geometry{
            make(stableNode, "GI proof stable nodes"), make(stableTriangles, "GI proof stable triangles"),
            make(emptyOpacity, "GI proof stable opacity"), make(movingNode, "GI proof moving nodes"),
            make(movingVectors, "GI proof moving vectors"), make(movingOpacity, "GI proof moving faces and opacity"),
            make(schedule, "GI proof schedule"),
            make(directory, "GI proof static directory"),
            make(localLights, "GI proof local lights"),
            make(movingDirectory, "GI proof moving directory"),
        };
        const std::array scratch{
            make(unwritten, "GI flattened ray results"),
            make(unwritten, "GI reference ray results"),
            make(unwritten, "GI eight-light control ray results"),
            make(unwritten, "GI one-bounce control ray results"),
            make(unwritten, "GI eight-lane ray results"),
            make(unwritten, "GI sixteen-lane ray results"),
            make(unwritten, "GI full-width ray results"),
        };
        const auto cache = make(unwrittenProbes, "GI proof reduced probes");
        const auto reducedOffset = scratch.size() * totalResultBytes;
        const auto host = device.CreateBuffer({reducedOffset + probeBytes, BufferUsage::HostRead, "GI ray proof host"});
        const auto createPipeline = [&](BuiltinShader shader) {
            const auto code = LoadBuiltinShaderBytecode(shader);
            return device.CreateComputePipeline({{std::as_bytes(std::span(code))}, "GI ray scheduling proof"});
        };
        const std::array pipelines{
            createPipeline(BuiltinShader::DiffuseGIUpdate),
            createPipeline(BuiltinShader::DiffuseGIRayReference),
        };
        const auto reducer = createPipeline(BuiltinShader::DiffuseGIReduce);
        auto commands = device.CreateCommandList();
        commands->Begin();
        for (const auto& buffer : geometry)
            commands->Transition({buffer.Get(), buffer->GetCurrentAccess(), ResourceAccess::ShaderResource});
        for (std::size_t path = 0; path < scratch.size(); ++path)
        {
            auto& result = *scratch[path];
            const bool referenceKernel = path == 1;
            auto plan = DiffuseGITraceDispatch::Plan(constants.m_TraceBatch[0], constants.m_TraceCounts[1]);
            if (path >= 4)
            {
                plan.m_ActiveLanes = 8u << (path - 4u);
                plan.m_Groups = static_cast<std::uint32_t>((sampleCount + plan.m_ActiveLanes - 1u) / plan.m_ActiveLanes);
            }
            auto traceConstants = referenceKernel ? constants : plan.ForTrace(constants);
            if (path == 2)
                traceConstants.m_TraceCounts[0] = sourceIndices.front();
            if (path == 3)
                traceConstants.m_TraceDistanceAndBias[2] = 0;
            commands->Transition({&result, result.GetCurrentAccess(), ResourceAccess::UnorderedAccess});
            const std::array bindings{
                ShaderBinding{.m_Name = "DiffuseGIUpdate", .m_Constants = std::as_bytes(std::span(&traceConstants, 1))},
                ShaderBinding{.m_Name = "TraceNodes", .m_Buffer = geometry[0].Get()},
                ShaderBinding{.m_Name = "TraceTriangles", .m_Buffer = geometry[1].Get()},
                ShaderBinding{.m_Name = "TraceOpacity", .m_Buffer = geometry[2].Get()},
                ShaderBinding{.m_Name = "MovingTraceNodes", .m_Buffer = geometry[3].Get()},
                ShaderBinding{.m_Name = "MovingTraceTriangles", .m_Buffer = geometry[4].Get()},
                ShaderBinding{.m_Name = "MovingTraceOpacity", .m_Buffer = geometry[5].Get()},
                ShaderBinding{.m_Name = "ProbeUpdates", .m_Buffer = geometry[6].Get()},
                ShaderBinding{.m_Name = "StaticTraceDirectory", .m_Buffer = geometry[7].Get()},
                ShaderBinding{.m_Name = "GILocalLights", .m_Buffer = geometry[8].Get()},
                ShaderBinding{.m_Name = "MovingTraceDirectory", .m_Buffer = geometry[9].Get()},
                ShaderBinding{.m_Name = "RayOutput", .m_Buffer = &result},
            };
            const auto groups = referenceKernel ? probes.size() : plan.m_Groups;
            commands->Dispatch({pipelines[referenceKernel ? 1 : 0].Get(), bindings, static_cast<std::uint32_t>(groups), 1, 1});
            commands->Transition({&result, ResourceAccess::UnorderedAccess, ResourceAccess::CopySource});
            commands->CopyBuffer(result, 0, *host, path * totalResultBytes, totalResultBytes);
        }
        commands->Transition({scratch[0].Get(), ResourceAccess::CopySource, ResourceAccess::ShaderResource});
        commands->Transition({cache.Get(), cache->GetCurrentAccess(), ResourceAccess::UnorderedAccess});
        const std::array reductionBindings{
            ShaderBinding{.m_Name = "DiffuseGIUpdate", .m_Constants = std::as_bytes(std::span(&constants, 1))},
            ShaderBinding{.m_Name = "ProbeUpdates", .m_Buffer = geometry[6].Get()},
            ShaderBinding{.m_Name = "RayInput", .m_Buffer = scratch[0].Get()},
            ShaderBinding{.m_Name = "ProbeOutput", .m_Buffer = cache.Get()},
        };
        commands->Dispatch({reducer.Get(), reductionBindings, static_cast<std::uint32_t>(probes.size()), 1, 1});
        commands->Transition({cache.Get(), ResourceAccess::UnorderedAccess, ResourceAccess::CopySource});
        commands->CopyBuffer(*cache, 0, *host, reducedOffset, probeBytes);
        commands->End();
        const auto fence = device.GetGraphicsQueue().Execute(*commands);
        device.GetGraphicsQueue().WaitForIdle();
        if (const auto status = device.CheckValidationErrors(); !status)
            throw std::runtime_error(status.GetError());

        std::vector<RayResult> flattened(sampleCount), reference(sampleCount), control(sampleCount), oneBounce(sampleCount);
        std::vector<SecondaryResult> secondary(secondaryCount), referenceSecondary(secondaryCount), controlSecondary(secondaryCount);
        std::vector<std::uint32_t> reduced(probeBytes / 4u);
        if (!host->ReadBytes(fence, 0, std::as_writable_bytes(std::span(flattened))) ||
            !host->ReadBytes(fence, totalResultBytes, std::as_writable_bytes(std::span(reference))) ||
            !host->ReadBytes(fence, 2 * totalResultBytes, std::as_writable_bytes(std::span(control))) ||
            !host->ReadBytes(fence, 3 * totalResultBytes, std::as_writable_bytes(std::span(oneBounce))) ||
            !host->ReadBytes(fence, resultBytes, std::as_writable_bytes(std::span(secondary))) ||
            !host->ReadBytes(fence, totalResultBytes + resultBytes, std::as_writable_bytes(std::span(referenceSecondary))) ||
            !host->ReadBytes(fence, 2 * totalResultBytes + resultBytes, std::as_writable_bytes(std::span(controlSecondary))) ||
            !host->ReadBytes(fence, reducedOffset, std::as_writable_bytes(std::span(reduced))))
            throw std::runtime_error("GI scheduling proof could not read its submitted rays");
        // Compare the entire primary and secondary buffers, including the
        // high contributor bits and the distance flags, before any reduction.
        std::vector<std::byte> narrow(totalResultBytes), other(totalResultBytes);
        if (!host->ReadBytes(fence, 0, narrow))
            throw std::runtime_error("GI narrow-group readback failed");
        for (std::size_t path = 4; path < scratch.size(); ++path)
            if (!host->ReadBytes(fence, path * totalResultBytes, other) || narrow != other)
                throw std::runtime_error("GI ray dispatch width changed a sample");
        float maxError = 0;
        std::size_t lit = 0, litByNinth = 0, backFaces = 0, nearHits = 0;
        for (std::size_t ray = 0; ray < sampleCount; ++ray)
        {
            const auto& a = flattened[ray];
            const auto& b = reference[ray];
            if (a.m_Base != oneBounce[ray].m_Base || a.m_Local != oneBounce[ray].m_Local)
                throw std::runtime_error("secondary tracing changed a primary ray result");
            if ((a.m_Base[3] & ~RayDistanceMask) != (b.m_Base[3] & ~RayDistanceMask))
                throw std::runtime_error("flattened GI ray facing differs from the reference");
            backFaces += (b.m_Base[3] & BackFaceBit) != 0;
            lit += b.Radiance(0) + b.Radiance(1) + b.Radiance(2) > 0;
            const auto& off = control[ray];
            const float controlBlue = off.Radiance(2);
            if (controlBlue != 0 || a.Radiance(0) != off.Radiance(0) || a.Radiance(1) != off.Radiance(1) || a.m_Base != off.m_Base)
                throw std::runtime_error("local light filtering changed unrelated radiance or ray geometry");
            const bool ninthContribution = a.Radiance(2) - controlBlue > 0.001f;
            for (std::uint32_t group = 0; group < sourceIndices.size(); ++group)
            {
                const auto contributors = a.m_Local[group][3];
                if (contributors != b.m_Local[group][3] || off.m_Local[group][3] != 0 ||
                    (ninthContribution && contributors != (1u << group)))
                    throw std::runtime_error("GI ray lost a contributor at a light batch boundary");
            }
            litByNinth += ninthContribution;
            nearHits += std::bit_cast<float>(b.m_Base[3] & RayDistanceMask) < 2.24f;
            for (std::size_t field = 0; field < a.m_Base.size(); ++field)
            {
                const float actual = field == 3 ? std::bit_cast<float>(a.m_Base[3] & RayDistanceMask) : a.Radiance(field);
                const float expected = field == 3 ? std::bit_cast<float>(b.m_Base[3] & RayDistanceMask) : b.Radiance(field);
                if (!std::isfinite(actual) || !std::isfinite(expected) ||
                    std::abs(actual - expected) > 1e-5f * std::max(1.0f, std::abs(expected)))
                    throw std::runtime_error("flattened GI ray radiance or hit distance differs from reference");
                maxError = std::max(maxError, std::abs(actual - expected));
            }
        }
        if (lit == 0 || backFaces == 0 || nearHits == 0 || nearHits == sampleCount)
            throw std::runtime_error("GI ray scheduling fixture did not cover hits, misses, lighting and backfaces");
        if (litByNinth == 0)
            throw std::runtime_error("the ninth local light did not contribute to any diffuse GI ray");
        float maxSecondary = 0;
        std::size_t secondaryLitByNinth = 0;
        constexpr std::array bounds{.57f, .72f, 27.0f};
        for (std::size_t ray = 0; ray < secondary.size(); ++ray)
        {
            const auto& withoutLocalLight = controlSecondary[ray];
            if (secondary[ray][0] != withoutLocalLight[0] || secondary[ray][1] != withoutLocalLight[1] || withoutLocalLight[2] != 0)
                throw std::runtime_error("disabling the blue light changed unrelated secondary ray energy");
            secondaryLitByNinth += secondary[ray][2] > .001f;
            for (std::size_t channel = 0; channel < bounds.size(); ++channel)
            {
                const auto actual = secondary[ray][channel];
                const auto expected = referenceSecondary[ray][channel];
                // Per-channel source maxima from this fixture's lights and materials,
                // multiplied by its largest possible diffuse albedo at the relay.
                if (!std::isfinite(actual) || !std::isfinite(expected) || actual < 0 || actual > bounds[channel] ||
                    std::abs(actual - expected) > 1e-5f * std::max(1.0f, std::abs(expected)))
                    throw std::runtime_error("secondary GI ray energy exceeded its source bound or differed from the reference");
                maxSecondary = std::max(maxSecondary, actual);
            }
        }
        if (secondaryLitByNinth == 0)
            throw std::runtime_error("the blue source did not travel a secondary path through the ray fixture");

        std::array<bool, gridProbes> written{};
        float maxReductionError = 0;
        for (std::size_t probe = 0; probe < probes.size(); ++probe)
        {
            // The CPU reference integrates the same physical ray samples in original order.
            std::array<std::array<float, 3>, 6> lobes{};
            std::array<std::array<float, 3>, 6> secondaryLobes{};
            std::array<float, 6> secondaryCosineSums{};
            std::array<float, 6> skyLobes{}, cosineSums{};
            std::array<std::array<float, 3>, 16> moments{};
            unsigned facing = 0;
            for (std::size_t ray = 0; ray < DiffuseGIPrimaryRays; ++ray)
            {
                const auto& values = reference[ray * probes.size() + probe];
                const float z = 1 - (static_cast<float>(ray) + .5f) * 2 / DiffuseGIPrimaryRays;
                const float radius = std::sqrt(std::max(0.0f, 1 - z * z));
                const float angle = static_cast<float>(ray) * 2.39996323f;
                const std::array direction{std::cos(angle) * radius, std::sin(angle) * radius, z};
                const auto distance = std::bit_cast<float>(values.m_Base[3] & RayDistanceMask);
                // A sky miss has full support. A hit is opaque to ambient light
                // up to four cells, and fades over the next two cells.
                const auto t = std::clamp((distance / constants.m_ProbeOriginSpacing[3] - 4.0f) / 2.0f, 0.0f, 1.0f);
                const auto skyReached = (values.m_Base[3] & SkyMissBit) ? 1.0f : t * t * (3.0f - 2.0f * t);
                const auto stratum = ray / 4;
                const bool hasSecondary = ray % 4 == ((stratum ^ (stratum >> 2) ^ (stratum >> 4)) % 4);
                for (std::size_t lobe = 0; lobe < lobes.size(); ++lobe)
                {
                    const float weight = std::max(0.0f, (lobe % 2 ? -1 : 1) * direction[lobe / 2]);
                    for (std::size_t channel = 0; channel < 3; ++channel)
                        lobes[lobe][channel] += weight * values.Radiance(channel);
                    if (hasSecondary)
                    {
                        const auto& bounce = referenceSecondary[stratum * probes.size() + probe];
                        for (std::size_t channel = 0; channel < bounce.size(); ++channel)
                            secondaryLobes[lobe][channel] += weight * bounce[channel];
                        secondaryCosineSums[lobe] += weight;
                    }
                    skyLobes[lobe] += weight * skyReached;
                    cosineSums[lobe] += weight;
                }
                const auto norm = std::abs(direction[0]) + std::abs(direction[1]) + std::abs(direction[2]);
                auto u = direction[0] / norm;
                auto v = direction[1] / norm;
                if (z < 0)
                {
                    const auto first = u;
                    u = (1 - std::abs(v)) * (first < 0 ? -1 : 1);
                    v = (1 - std::abs(first)) * (v < 0 ? -1 : 1);
                }
                const auto index = [](float value) { return std::min(static_cast<unsigned>(std::clamp(value * .5f + .5f, 0.0f, 1.0f) * 4), 3u); };
                auto& moment = moments[index(u) + index(v) * 4u];
                moment[0] += distance;
                moment[1] += distance * distance;
                moment[2] += 1;
                facing += (values.m_Base[3] & BackFaceBit) != 0;
            }
            const auto logical = probes[probe];
            const auto physical = ((logical / 9 + 1) % 3) * 9 + (((logical / 3) % 3 + 2) % 3) * 3 + (logical % 3 + 1) % 3;
            written[physical] = true;
            const auto base = physical * (DiffuseGIProbeBytes / 4u);
            const auto checkWord = [&](std::size_t word, float expected) {
                const float value = std::bit_cast<float>(reduced[base + word]);
                if (!std::isfinite(value) || std::abs(value - expected) > 1e-4f * std::max(1.0f, std::abs(expected)))
                    throw std::runtime_error("GI probe reduction differs from the CPU integration of reference rays at probe " +
                        std::to_string(probe) + ", word " + std::to_string(word) + ", actual " + std::to_string(value) +
                        ", expected " + std::to_string(expected));
                maxReductionError = std::max(maxReductionError, std::abs(value - expected));
            };
            for (std::size_t lobe = 0; lobe < lobes.size(); ++lobe)
            {
                for (std::size_t channel = 0; channel < 3; ++channel)
                {
                    checkWord(4 * lobe + channel, lobes[lobe][channel] * (4.0f / DiffuseGIPrimaryRays));
                    checkWord(DiffuseGIPrimaryProbeBytes / 4u + 3 * lobe + channel,
                        secondaryLobes[lobe][channel] / secondaryCosineSums[lobe]);
                }
                checkWord(4 * lobe + 3, facing * 3u > DiffuseGIPrimaryRays * 2u ? 0.0f : 1.0f);
                checkWord(4 * (6 + lobe / 2) + 2 + lobe % 2, skyLobes[lobe] / cosineSums[lobe]);
            }
            for (std::size_t bin = 0; bin < moments.size(); ++bin)
            {
                const auto& moment = moments[bin];
                checkWord(4 * (6 + bin), moment[2] ? moment[0] / moment[2] : 2.25f);
                checkWord(4 * (6 + bin) + 1, moment[2] ? moment[1] / moment[2] : 2.25f * 2.25f);
            }
        }
        for (std::size_t slot = 0; slot < written.size(); ++slot)
            if (!written[slot] && !std::all_of(reduced.begin() + slot * (DiffuseGIProbeBytes / 4u),
                    reduced.begin() + (slot + 1) * (DiffuseGIProbeBytes / 4u), [](std::uint32_t word) { return word == 0x7fc00000u; }))
                throw std::runtime_error("GI reduction changed an unscheduled history slot");
        std::cout << "DiffuseGIRayScheduleProof {\"rayResults\":" << sampleCount << ",\"lit\":" << lit
                  << ",\"litByNinthLocalLight\":" << litByNinth
                  << ",\"secondaryRayResults\":" << secondaryCount << ",\"maxSecondaryRadiance\":" << maxSecondary
                  << ",\"secondaryLitByNinthLocalLight\":" << secondaryLitByNinth
                  << ",\"backFaces\":" << backFaces << ",\"nearHits\":" << nearHits
                  << ",\"maxAbsoluteError\":" << maxError
                  << ",\"maxReductionError\":" << maxReductionError << "}\n";
    }
}
