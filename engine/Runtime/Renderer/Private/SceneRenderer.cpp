#include "SceneRenderer.h"
#include "SceneDrawSubmission.h"
#include "VirtualSceneRendering.h"
#include "DiffuseGI.h"
#include "VirtualShadowMap.h"
#include "TemporalLighting.h"

#include "Actor.h"
#include "BasePassProcessor.h"
#include "CameraComponent.h"
#include "DirectionalLightComponent.h"
#include "LightingSettings.h"
#include "Logging/Log.h"
#include "MaterialAsset.h"
#include "MaterialRenderResource.h"
#include "MeshBatch.h"
#include "PrimitiveUniformData.h"
#include "RenderAssetResolver.h"
#include "SkyLightComponent.h"
#include "SpotLightComponent.h"
#include "StaticMeshAsset.h"
#include "StaticMeshComponent.h"
#include "FoliageComponent.h"
#include "StaticMeshRenderResource.h"
#include "TextureAsset.h"
#include "World.h"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <map>
#include <optional>
#include <span>
#include <stdexcept>
#include <tuple>
#include <unordered_map>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#endif

ANT_DEFINE_LOG_CATEGORY_STATIC(LogSceneRenderer, Log, VeryVerbose);

namespace Ant::Render
{
    namespace
    {
        using namespace Ant::Math;
        using Ant::Scene::ActorHandle;

        bool ActorOrder(ActorHandle a, ActorHandle b) noexcept
        {
            return std::tie(a.m_Index,a.m_Generation) < std::tie(b.m_Index,b.m_Generation);
        }

        constexpr std::uint64_t MeshUploadChunkBytes = 256 * 1024;

        bool NeedsCameraDepthPipelines(const Ant::RHI::IRHIDevice& device, Ant::RHI::Format depthFormat,
            const SceneLightingOptions& lighting, bool shadows)
        {
            const bool ambientOcclusion = lighting.m_bEnableAmbientOcclusion && lighting.m_AmbientOcclusionRadius > 0.0f &&
                lighting.m_AmbientOcclusionStrength > 0.0f;
            const bool contactShadow = shadows && lighting.m_SunContactShadowLength > 0.0f;
            return (ambientOcclusion || contactShadow || (lighting.m_bEnableDiffuseGI && lighting.m_ScreenDiffuseStrength > 0) ||
                lighting.m_bTemporalAA || lighting.m_bScreenReflections || lighting.m_bPhotographicCamera) && depthFormat != Ant::RHI::Format::Unknown &&
                device.SupportsSceneLightingCaches() && device.SupportsHdrPostProcess();
        }

        struct CameraProxy
        {
            RenderCamera m_Camera;
            double m_Fov = 60, m_Aspect = 1, m_Near = 0.1, m_Far = 1000;
            std::uint64_t m_Seen = 0;
        };
        struct LightProxy
        {
            ForwardLightUniformData m_Light;
            Ant::Scene::DirectionalShadowSettings m_Shadow;
            std::uint64_t m_Seen = 0;
        };
        struct SkyProxy
        {
            Ant::Scene::HemisphereLightSettings m_Light;
            Ant::Asset::AssetHandle m_Environment;
            std::uint64_t m_Seen = 0;
        };
        struct LocalLightProxy
        {
            LocalLight m_Light;
            std::uint64_t m_Seen = 0;
        };

        // Interleave the 32-light words of each XY tile, followed in large
        // scenes by one mask per height slice. Intersecting these masks avoids
        // storing a full 3D array and preserves original accumulation order.
        struct LocalLightGrid
        {
            static constexpr int MaxDimension = 32;
            static constexpr std::size_t WordCount = 4;
            std::array<float, 3> m_Origin{}, m_InverseCellSize{};
            std::array<std::uint32_t, (MaxDimension * MaxDimension + MaxDimension) * WordCount> m_Masks{};
            int m_Dimension = 16;
            bool m_bHeightSlices = false;
            std::size_t m_Bytes = 0;
        };

        // Local +X aims the spot. Local +Z follows the long side of its luminaire.
        // Match the packed float normal and the reference frame in LocalLights.ash.
        float SourceRoll(const Transform& spot, Vector3 direction) noexcept
        {
            direction = direction.Normalized();
            const auto basis = std::abs(static_cast<float>(direction.X())) < .95f
                ? Vector3::ForwardVector() : Vector3::RightVector();
            const auto u = (basis - direction * basis.Dot(direction)).Normalized();
            const auto v = direction.Cross(u);
            const auto longAxis = spot.GetRotation().RotateVector(Vector3::UpVector());
            // A symmetric strip is unchanged by a half turn.
            const auto sign = longAxis.Dot(u) < 0 ? -1.0 : 1.0;
            return static_cast<float>(std::atan2(sign * longAxis.Dot(v), sign * longAxis.Dot(u)));
        }

        bool UseSurfaceLighting() noexcept
        {
            static const bool enabled = [] {
#if defined(_WIN32)
                char value[2]{};
                return GetEnvironmentVariableA("ANT_RENDER_FORWARD_ONLY", value, 2) != 1 || value[0] != '1';
#else
                const auto* value = std::getenv("ANT_RENDER_FORWARD_ONLY");
                return !value || std::strcmp(value, "1") != 0;
#endif
            }();
            return enabled;
        }

        bool UseRasterRanges() noexcept
        {
            static const bool enabled = [] {
#if defined(_WIN32)
                char value[2]{};
                return GetEnvironmentVariableA("ANT_RENDER_WHOLE_MESHES", value, 2) != 1 || value[0] != '1';
#else
                const auto* value = std::getenv("ANT_RENDER_WHOLE_MESHES");
                return !value || std::strcmp(value, "1") != 0;
#endif
            }();
            return enabled;
        }

        bool UseWindShadowRanges() noexcept
        {
            static const bool enabled = [] {
#if defined(_WIN32)
                char value[2]{};
                return GetEnvironmentVariableA("ANT_RENDER_WHOLE_WIND_SHADOWS", value, 2) != 1 || value[0] != '1';
#else
                const auto* value = std::getenv("ANT_RENDER_WHOLE_WIND_SHADOWS");
                return !value || std::strcmp(value, "1") != 0;
#endif
            }();
            return enabled;
        }

        bool LocalLightGridEnabled() noexcept
        {
            static const bool enabled = [] {
#if defined(_WIN32)
                char value[2]{};
                return GetEnvironmentVariableA("ANT_RENDER_DISABLE_LOCAL_LIGHT_GRID", value, 2) != 1 || value[0] != '1';
#else
                const auto* value = std::getenv("ANT_RENDER_DISABLE_LOCAL_LIGHT_GRID");
                return !value || std::strcmp(value, "1") != 0;
#endif
            }();
            return enabled;
        }

        // Support of a spot's range-limited cone in a unit direction. A cell
        // only needs one separating plane to prove that every sample is dark.
        // Work in the packed light's coordinates, independent of the camera.
        struct SpotSupport
        {
            std::array<double, 3> m_Axis{};
            double m_Cos = -1, m_Sin = 0, m_Extent = 0, m_Range = 0;

            explicit SpotSupport(const PackedLocalLight& light)
            {
                const auto& cone = light.m_DirectionAndOuterCosine;
                const auto& type = light.m_ConeAndType;
                m_Range = light.m_PositionAndRange[3];
                if (!(type[1] >= 1.f && cone[3] > 0.f && cone[3] <= 1.f)) return;
                const double len = std::sqrt(double(cone[0])*cone[0] + double(cone[1])*cone[1] + double(cone[2])*cone[2]);
                if (!(len > .999 && len < 1.001)) return;
                for (std::size_t i = 0; i != 3; ++i) m_Axis[i] = cone[i] / len;
                // Widen for the shader's normalized float direction and near
                // apex. Strip nodes lie at 0 and +/- sqrt(3/5) of half length.
                m_Cos = std::clamp(cone[3] / len - 1.e-5, 0., 1.);
                m_Sin = std::sqrt(1. - m_Cos*m_Cos);
                m_Extent = .388 * (type[1] - 1.) + 1.e-5 * (1. + m_Range);
            }

            double Reach(double cosine) const noexcept
            {
                if (cosine >= m_Cos) return m_Range;
                const auto sine = std::sqrt(std::max(0., 1. - cosine*cosine));
                const double projection = std::max(0., cosine*m_Cos + sine*m_Sin);
                // The shader limits distance at the centre, not at each
                // sample. A displaced ray can therefore be longer by extent.
                return std::min(m_Range, m_Extent + (m_Range + m_Extent) * projection);
            }
        };

        std::optional<LocalLightGrid> BuildLocalLightGrid(std::span<const PackedLocalLight> lights)
        {
            constexpr auto maskWidth = std::numeric_limits<std::uint32_t>::digits;
            constexpr auto capacity = LocalLightGrid::WordCount * maskWidth;
            if (lights.size() < 5 || lights.size() > capacity || !LocalLightGridEnabled())
                return {};

            struct Bounds
            {
                std::array<double, 3> m_Min, m_Max;
            };
            constexpr auto infinity = std::numeric_limits<double>::infinity();
            Bounds extent{{infinity, infinity, infinity}, {-infinity, -infinity, -infinity}};
            std::array<Bounds, capacity> bounds{};
            for (std::size_t index = 0; index < lights.size(); ++index)
            {
                const auto& position = lights[index].m_PositionAndRange;
                const double radius = position[3];
                if (!std::isnormal(position[3]))
                    return {};
                for (std::size_t axis = 0; axis < 3; ++axis)
                {
                    const double center = position[axis];
                    if (!std::isfinite(center))
                        return {};
                    // The shader computes attenuation in float using these same packed centers.
                    // Widen the projection of each range sphere to cover rounding at its boundary.
                    const double pad = 16 * std::numeric_limits<float>::epsilon() *
                        std::max({1.0, std::abs(center), radius});
                    auto& box = bounds[index];
                    box.m_Min[axis] = center - radius - pad;
                    box.m_Max[axis] = center + radius + pad;
                    extent.m_Min[axis] = std::min(extent.m_Min[axis], box.m_Min[axis]);
                    extent.m_Max[axis] = std::max(extent.m_Max[axis], box.m_Max[axis]);
                }
            }

            LocalLightGrid grid;
            static const bool compactOnly = [] {
#if defined(_WIN32)
                char value[2]{};
                return GetEnvironmentVariableA("ANT_RENDER_PLANAR_LIGHT_GRID", value, 2) == 1 && value[0] == '1';
#else
                const auto* value = std::getenv("ANT_RENDER_PLANAR_LIGHT_GRID");
                return value && value[0] == '1' && !value[1];
#endif
            }();
            if (!compactOnly && lights.size() > maskWidth)
            {
                grid.m_Dimension = LocalLightGrid::MaxDimension;
                grid.m_bHeightSlices = true;
            }
            const int dimension = grid.m_Dimension;
            const auto words = (lights.size() + maskWidth - 1) / maskWidth;
            const auto tiles = dimension * dimension;
            grid.m_Bytes = sizeof(std::uint32_t) * words * (tiles + (grid.m_bHeightSlices ? dimension : 0));
            for (std::size_t axis = 0; axis < 3; ++axis)
            {
                const double width = extent.m_Max[axis] - extent.m_Min[axis];
                if (width > std::numeric_limits<float>::max() / 2.0 ||
                    std::max(std::abs(extent.m_Min[axis]), std::abs(extent.m_Max[axis])) >
                        std::numeric_limits<float>::max() / 2.0)
                    return {};
                grid.m_Origin[axis] = static_cast<float>(extent.m_Min[axis]);
                grid.m_InverseCellSize[axis] = static_cast<float>(dimension / width);
                if (!std::isnormal(grid.m_InverseCellSize[axis]))
                    return {};
            }

            // Allow the same small tolerance for CPU rectangle coverage and shader boundary tests.
            constexpr double cellPad = 1.0 / 1024.0;
            const auto toCell = [&](double position, std::size_t axis, double pad) {
                const double coordinate = (position - grid.m_Origin[axis]) * grid.m_InverseCellSize[axis] + pad;
                return static_cast<int>(std::clamp(coordinate, 0.0, dimension - 1.0));
            };
            std::size_t entries = 0;
            for (std::size_t index = 0; index < lights.size(); ++index)
            {
                const auto& box = bounds[index];
                const SpotSupport support(lights[index]);
                const auto mark = [&](int tile) {
                    grid.m_Masks[tile * words + index / maskWidth] |= std::uint32_t{1} << (index % maskWidth);
                };
                if (grid.m_bHeightSlices)
                {
                    const double trimLow = support.m_Range - support.Reach(-support.m_Axis[2]);
                    const double trimHigh = support.m_Range - support.Reach(support.m_Axis[2]);
                    const int firstZ = toCell(box.m_Min[2] + trimLow, 2, -cellPad);
                    const int lastZ = toCell(box.m_Max[2] - trimHigh, 2, cellPad);
                    for (int z = firstZ; z <= lastZ; ++z) mark(tiles + z);
                }
                const int firstX = toCell(box.m_Min[0], 0, -cellPad);
                const int firstY = toCell(box.m_Min[1], 1, -cellPad);
                const int lastX = toCell(box.m_Max[0], 0, cellPad);
                const int lastY = toCell(box.m_Max[1], 1, cellPad);
                // Intersect the influence disk with the tile instead of accepting
                // every corner of its AABB. Include both CPU and shader rounding
                // margins, even for very anisotropic grids or a rebased camera.
                const auto& source = lights[index].m_PositionAndRange;
                const auto gap = [&](int cell, std::size_t axis) {
                    const double local = (static_cast<double>(source[axis]) - grid.m_Origin[axis]) *
                        grid.m_InverseCellSize[axis];
                    const double outside = std::max(0.0, std::abs(local - (cell + .5)) - (.5 + cellPad));
                    return std::copysign(outside / grid.m_InverseCellSize[axis], (cell + .5) - local);
                };
                const double radius = std::max(box.m_Max[0] - source[0], box.m_Max[1] - source[1]);
                for (int y = firstY; y <= lastY; ++y)
                {
                    const double dy = gap(y, 1);
                    for (int x = firstX; x <= lastX; ++x)
                    {
                        const double dx = gap(x, 0);
                        const auto squared = dx * dx + dy * dy;
                        if (squared > radius * radius) continue;
                        if (support.m_Cos >= 0 && squared > 0)
                        {
                            // The closest XY point defines the separating
                            // direction for the entire vertical tile column.
                            const auto distance = std::sqrt(squared);
                            const auto cosine = (dx * support.m_Axis[0] + dy * support.m_Axis[1]) / distance;
                            if (distance > support.Reach(cosine) + (radius - support.m_Range)) continue;
                        }
                        mark(y * dimension + x);
                        ++entries;
                    }
                }
            }
            // The grid is useful when at least half of the range tests are removed on average.
            if (entries * 2 >= lights.size() * tiles)
                return {};
            return grid;
        }

        template <class Table>
        void RemoveObsolete(Table& table, ActorHandle actor, std::uint64_t serial)
        {
            auto it = actor.IsValid()
                          ? table.lower_bound({actor, Ant::Scene::ComponentHandle(0, 0)})
                          : table.begin();
            while (it != table.end() && (!actor.IsValid() || it->first.m_Actor == actor))
            {
                if (it->second.m_Seen != serial)
                    it = table.erase(it);
                else
                    ++it;
            }
        }

        // Texture identity is part of the key: an asset can change its loaded binding in place.
        using MaterialKey = std::tuple<std::uintptr_t, std::uintptr_t, std::uintptr_t,
                                       std::uintptr_t, std::array<std::uint32_t, 4>>;
        MaterialKey MakeMaterialKey(const Ant::Asset::MaterialAsset* m,
                                    const Ant::Asset::TextureAsset* albedo,
                                    const Ant::Asset::TextureAsset* normal,
                                    const Ant::Asset::TextureAsset* orm,
                                    const LinearColor& fallback)
        {
            return {reinterpret_cast<std::uintptr_t>(m), reinterpret_cast<std::uintptr_t>(albedo),
                    reinterpret_cast<std::uintptr_t>(normal), reinterpret_cast<std::uintptr_t>(orm),
                    m ? std::array<std::uint32_t, 4>{}
                      : std::array<std::uint32_t, 4>{std::bit_cast<std::uint32_t>(fallback.R()),
                                                     std::bit_cast<std::uint32_t>(fallback.G()),
                                                     std::bit_cast<std::uint32_t>(fallback.B()),
                                                     std::bit_cast<std::uint32_t>(fallback.A())}};
        }

        using SampledTextureKey = std::tuple<std::string, Ant::Asset::TexturePixelFormat,
            std::uint32_t, std::uint32_t, std::size_t>;

        std::uint64_t TexturePayloadBytes(const Ant::Asset::TextureAsset& texture) noexcept
        {
            std::uint64_t bytes = 0;
            for (const auto& mip : texture.GetMips())
                bytes += mip.m_Pixels.size();
            return bytes;
        }

        struct StreamedUploadBudget
        {
            static constexpr std::uint64_t MaxBytes = 24 * 1024 * 1024;
            static constexpr std::uint32_t MaxOperations = 16;
            static constexpr double MaxMilliseconds = 2.0;

            [[nodiscard]] std::uint64_t BytesRemaining() const noexcept { return MaxBytes - m_Bytes; }
            [[nodiscard]] bool BeginOperation() const noexcept
            {
                return BytesRemaining() > 0 && m_Operations < MaxOperations && m_Milliseconds < MaxMilliseconds;
            }

            void Record(std::uint64_t bytes, double milliseconds) noexcept
            {
                m_Bytes += bytes;
                m_Milliseconds += milliseconds;
                ++m_Operations;
            }

            std::uint64_t m_Bytes = 0;
            std::uint32_t m_Operations = 0;
            double m_Milliseconds = 0;
        };
    } // namespace

    bool UseShadowCoverageKeys() noexcept
    {
        static const bool enabled = [] {
#if defined(_WIN32)
            char value[2]{};
            return GetEnvironmentVariableA("ANT_RENDER_SHADOW_COVERAGE_KEYS", value, 2) != 1 || value[0] != '0';
#else
            const auto* value = std::getenv("ANT_RENDER_SHADOW_COVERAGE_KEYS");
            return !value || std::strcmp(value, "0") != 0;
#endif
        }();
        return enabled;
    }

    class SceneRenderer::State
    {
      public:
        Ant::Scene::WorldChangeCursor m_Cursor;
        std::uint64_t m_AssetRevision = 0, m_BindingEpoch = 0;
        Ant::RHI::IRHIDevice* m_Device = nullptr;
        std::map<RenderPrimitiveKey, CameraProxy> m_Cameras;
        std::map<RenderPrimitiveKey, LightProxy> m_Lights;
        std::map<RenderPrimitiveKey, SkyProxy> m_Skies;
        std::map<RenderPrimitiveKey, LocalLightProxy> m_LocalLights;
        SceneLightingOptions m_LightingOptions;
        Ant::SharedPtr<const SceneLightPreview> m_LightPreview;
        VirtualRenderingOptions m_VirtualRenderingOptions;
        Ant::UniquePtr<VirtualSceneRendering> m_VirtualRendering;
        using TableHint = std::pair<Ant::WeakPtr<const Asset::VirtualAssetIndex>, bool>;
        std::map<const Asset::VirtualAssetIndex*, TableHint> m_TableHints;

        void Hint(const Ant::SharedPtr<const Asset::VirtualAssetIndex>& index,
            const Ant::SharedPtr<Asset::TextureAsset>& tail)
        {
            if (index && tail && m_TableHints.size() < 512)
                m_TableHints.insert_or_assign(index.Get(), TableHint{index,
                    tail->GetFormat() == Asset::TexturePixelFormat::R8G8B8A8Srgb});
        }
        Ant::SharedPtr<const ScreenOcclusionPipeline> m_ScreenOcclusion;
        DiffuseGI m_DiffuseGI;
        VirtualShadowMap m_VirtualShadowMap;
        LocalShadowCache m_LocalShadowCache;
        Ant::SharedPtr<StationaryDepth> m_StationaryDepth;
        Ant::SharedPtr<SceneSurfaceCache> m_SurfaceCache;
        RadianceCache m_RadianceCache;
        std::uint64_t m_VirtualShadowBudgetFrame = 0;
        std::uint32_t m_VirtualShadowScheduledUpdates = 0;
        Ant::SharedPtr<DaylightSky> m_DaylightSky;
        Ant::SharedPtr<DaylightSky> m_PhotographedSky;
        Ant::SharedPtr<const Ant::Asset::TextureAsset> m_EnvironmentSource;
        Ant::SharedPtr<const SceneEnvironmentTexture> m_EnvironmentTexture;
        std::vector<LocalLight> m_WorldLocalLights;
        std::vector<PackedLocalLight> m_PackedLocalLights, m_PackedLocalLightScratch;
        Vector3 m_LocalLightBufferOrigin = Vector3::Zero();
        Ant::SharedPtr<const SceneLocalLightBuffer> m_LocalLightBuffer;
        struct MeshCacheEntry
        {
            Ant::WeakPtr<const Ant::Asset::StaticMeshAsset> m_Source;
            Ant::WeakPtr<StaticMeshRenderResource> m_Resource;

            Ant::SharedPtr<StaticMeshRenderResource> Resolve(const Ant::Asset::StaticMeshAsset& source) const noexcept
            {
                return m_Source.Lock().Get() == &source ? m_Resource.Lock() : nullptr;
            }
        };
        struct MeshWarmupLease
        {
            Ant::SharedPtr<StaticMeshRenderResource> m_Resource;
            std::uint64_t m_Frame = 0;
            std::uint64_t m_PendingBytes = 0;
            bool m_bAwaitingWorldSync = false;
        };
        struct MaterialCacheEntry
        {
            Ant::WeakPtr<const Ant::Asset::MaterialAsset> m_Source;
            Ant::WeakPtr<const Ant::Asset::TextureAsset> m_Albedo, m_Normal, m_Orm;
            Ant::WeakPtr<MaterialRenderResource> m_Resource;
        };
        struct TextureCacheEntry
        {
            Ant::WeakPtr<const Ant::Asset::TextureAsset> m_Source;
            Ant::WeakPtr<SampledTextureRenderResource> m_Resource;

            Ant::SharedPtr<SampledTextureRenderResource> Resolve(
                const Ant::Asset::TextureAsset& source, bool& sameSource) const noexcept
            {
                sameSource = m_Source.Lock().Get() == &source;
                return sameSource || !source.GetVerifiedNativePayloadSha256().empty() ? m_Resource.Lock() : nullptr;
            }

            Ant::SharedPtr<SampledTextureRenderResource> Upload(Ant::RHI::IRHIDevice& device,
                const Ant::SharedPtr<const Ant::Asset::TextureAsset>& source, std::string name)
            {
                return Store(source, UploadSampledTexture(device, *source, std::move(name)));
            }

            Ant::SharedPtr<SampledTextureRenderResource> Store(
                const Ant::SharedPtr<const Ant::Asset::TextureAsset>& source,
                Ant::UniquePtr<Ant::RHI::IRHITexture> uploaded)
            {
                if (!uploaded || !uploaded->GetDefaultShaderResourceView())
                    return {};
                auto gpu = Ant::MakeShared<SampledTextureRenderResource>(std::move(uploaded));
                m_Source = source;
                m_Resource = gpu;
                return gpu;
            }
        };
        std::unordered_map<const Ant::Asset::StaticMeshAsset*, MeshCacheEntry> m_MeshCache;
        std::unordered_map<const Ant::Asset::StaticMeshAsset*, MeshWarmupLease> m_WarmedMeshes;
        std::uint64_t m_MeshWarmupFrame = 0;
        StreamedMeshWarmupStats m_MeshWarmup;
        std::map<MaterialKey, MaterialCacheEntry> m_MaterialCache;
        std::map<const Ant::Asset::TextureAsset*, TextureCacheEntry> m_TextureCache;
        std::map<SampledTextureKey, TextureCacheEntry> m_VerifiedTextureCache;
        struct TextureLease
        {
            Ant::SharedPtr<SampledTextureRenderResource> m_Resource;
            std::uint64_t m_LastRequestedFrame = 0;
            bool m_bPublished = false;
        };
        std::map<const Ant::Asset::TextureAsset*, TextureLease> m_WarmedTextures;
        StreamedTextureWarmupStats m_TextureWarmup;
        struct PendingTextureUpload
        {
            Ant::SharedPtr<const Ant::Asset::TextureAsset> m_Source;
            Ant::UniquePtr<Ant::RHI::IRHIStreamedTextureUpload> m_Upload;
            std::uint64_t m_LastRequestedFrame = 0;
        };
        std::map<const TextureCacheEntry*, PendingTextureUpload> m_PendingTextures;
        std::uint64_t m_TextureWarmupFrame = 0;
        StreamedUploadBudget m_StreamedUploadBudget;
        bool m_bPrimedGeometry = false;

        TextureCacheEntry& TextureEntry(const Ant::Asset::TextureAsset& source)
        {
            const auto hash = source.GetVerifiedNativePayloadSha256();
            if (hash.empty())
                return m_TextureCache[&source];
            return m_VerifiedTextureCache[{std::string(hash), source.GetFormat(), source.GetWidth(),
                source.GetHeight(), source.GetMips().size()}];
        }
        const TextureCacheEntry* ResidentTexture(const Ant::Asset::TextureAsset& source) const
        {
            const auto hash = source.GetVerifiedNativePayloadSha256();
            if (hash.empty())
            {
                const auto found = m_TextureCache.find(&source);
                return found == m_TextureCache.end() ? nullptr : &found->second;
            }
            const auto found = m_VerifiedTextureCache.find({std::string(hash), source.GetFormat(), source.GetWidth(),
                source.GetHeight(), source.GetMips().size()});
            return found == m_VerifiedTextureCache.end() ? nullptr : &found->second;
        }

        std::vector<ActorHandle> m_Dirty;
        // Entries exist only for resolvers supporting precise publication.
        // Component generations protect against reused indices after edits.
        bool m_TrackVirtualAssets = false;
        bool m_CheckedPlayGeometry = false;
        bool m_GeometryChanged = false;
        std::uint64_t m_ShadowAssetRevision = 0;
        std::map<RenderPrimitiveKey, std::vector<Asset::AssetHandle>> m_VirtualBindings;
        VisiblePrimitiveList m_Visible;
        Ant::SharedPtr<SceneDrawSubmission> m_LastSubmission;
        Ant::SharedPtr<StaticMeshRenderResource> m_ShadowPreviewMesh;
        Ant::Scene::DirectionalShadowSettings m_Shadow;
        Ant::Math::Vector3 m_PreviousOrigin = Ant::Math::Vector3::Zero();
        RenderPrimitiveKey m_ActiveCamera;
        Ant::Scene::ActorHandle m_Selected;
        std::vector<Ant::Scene::ActorHandle> m_AlsoSelected;
        bool m_bOutline=false;
        Ant::SharedPtr<const MotionPipelines> m_OutlinePipelines;
        Ant::SharedPtr<const EditorGridPipeline> m_EditorGrid;
        LightingDebugView m_DebugView = LightingDebugView::Lit;
    };

    SceneRenderer::SceneRenderer() : m_State(Ant::MakeUnique<State>()) {}
    SceneRenderer::~SceneRenderer() = default;

    bool SceneRenderer::Build(Ant::RHI::IRHIDevice& device, const Ant::Scene::World& world)
    {
        Reset();
        return SyncWorld(device, world);
    }

    void SceneRenderer::EnablePreviewCache(Ant::SharedPtr<DiffuseGIPreviewCache>& cache)
    {
        m_State->m_DiffuseGI.EnablePreviewCache(cache);
    }

    void SceneRenderer::PreparePlayGeometry(Ant::SharedPtr<DiffuseGIPreviewCache>& cache)
    {
        // Only prime small levels which can fit in the bounded cache. One
        // check per world, never a full traversal on the normal frame path.
        if (m_State->m_CheckedPlayGeometry) return;
        m_State->m_CheckedPlayGeometry = true;
        const auto count = m_RenderScene.GetPrimitiveCount();
        if (!count || count > 192) return;
        std::uint64_t triangles = 0;
        m_RenderScene.ForEachPrimitive([&](const RenderPrimitive& p) {
            if (p.m_StaticMesh) triangles += p.m_StaticMesh->GetIndexCount()/3;
        });
        if (triangles <= 240'000) m_State->m_DiffuseGI.EnablePreviewCache(cache, true);
    }

    void SceneRenderer::SetAssetManager(const Ant::Asset::IRenderAssetResolver* manager) noexcept
    {
        if (m_AssetManager != manager)
        {
            m_AssetManager = manager;
            m_State->m_Cursor = {};
            m_State->m_WarmedMeshes.clear();
            m_State->m_WarmedTextures.clear();
            m_State->m_PendingTextures.clear();
        }
    }

    void SceneRenderer::BeginStreamedTextureWarmup(Ant::RHI::IRHIDevice& device, const Ant::Scene::World& world)
    {
        auto& state = *m_State;
        if (state.m_Device != &device || (state.m_Cursor.m_World &&
            state.m_Cursor.m_World != world.GetChangeJournal().GetCursor().m_World))
            Reset();
        state.m_Device = &device;
        ++state.m_MeshWarmupFrame;
        state.m_bPrimedGeometry = false;
        state.m_DiffuseGI.BeginWarmup();
        state.m_MeshWarmup = {};
        state.m_TextureWarmup = {};
        state.m_StreamedUploadBudget = {};
        // If rendering was suspended, also retire requests skipped on the previous tick.
        std::erase_if(state.m_WarmedTextures, [&](const auto& entry) {
            return !entry.second.m_bPublished && entry.second.m_LastRequestedFrame < state.m_TextureWarmupFrame;
        });
        std::erase_if(state.m_PendingTextures, [&](const auto& entry) {
            return entry.second.m_LastRequestedFrame < state.m_TextureWarmupFrame;
        });
        ++state.m_TextureWarmupFrame;
    }

    bool SceneRenderer::WarmStreamedTextures(Ant::RHI::IRHIDevice& device,
        std::span<const Ant::SharedPtr<const Ant::Asset::TextureAsset>> textures, bool allowUploads)
    {
        auto& state = *m_State;
        if (state.m_Device != &device)
            throw std::logic_error("streamed texture warmup requires the current render device");
        auto& stats = state.m_TextureWarmup;
        auto& budget = state.m_StreamedUploadBudget;
        const auto record = [&](std::uint64_t bytes, std::chrono::steady_clock::time_point start) {
            const auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            budget.Record(bytes, ms);
            stats.m_StagingBytes += bytes;
            stats.m_Milliseconds += ms;
        };
        bool complete = true;
        for (const auto& source : textures)
        {
            if (!source)
                throw std::invalid_argument("missing decoded material texture for warmup");
            auto& cached = state.TextureEntry(*source);
            bool sameSource = false;
            auto resource = cached.Resolve(*source, sameSource);
            auto pending = state.m_PendingTextures.find(&cached);
            if (resource)
            {
                if (pending != state.m_PendingTextures.end())
                    state.m_PendingTextures.erase(pending);
            }
            else
            {
                if (pending == state.m_PendingTextures.end() && allowUploads && budget.BeginOperation())
                {
                    const auto start = std::chrono::steady_clock::now();
                    auto upload = BeginStreamedSampledTextureUpload(device, *source, "StreamedMaterialTexture");
                    record(0, start);
                    if (upload)
                    {
                        pending = state.m_PendingTextures.try_emplace(&cached,
                            State::PendingTextureUpload{source, std::move(upload), state.m_TextureWarmupFrame}).first;
                    }
                    else
                    {
                        const auto bytes = TexturePayloadBytes(*source);
                        if (bytes > StreamedUploadBudget::MaxBytes)
                            throw std::runtime_error("render device lacks progressive upload for " + source->GetDebugName());
                        if (budget.BeginOperation() && bytes <= budget.BytesRemaining())
                        {
                            const auto syncStart = std::chrono::steady_clock::now();
                            resource = cached.Upload(device, source, "StreamedMaterialTexture");
                            record(bytes, syncStart);
                            stats.m_Bytes += bytes;
                            ++stats.m_Submissions;
                            if (!resource)
                                throw std::runtime_error("could not prepare streamed material texture " + source->GetDebugName());
                        }
                    }
                }

                if (pending != state.m_PendingTextures.end())
                {
                    auto& job = pending->second;
                    job.m_LastRequestedFrame = state.m_TextureWarmupFrame;
                    while (allowUploads && budget.BeginOperation())
                    {
                        const auto start = std::chrono::steady_clock::now();
                        const auto step = job.m_Upload->Advance(budget.BytesRemaining());
                        if (step.m_StagingBytes > budget.BytesRemaining())
                            throw std::logic_error("streamed texture upload exceeded the staging budget");
                        auto texture = job.m_Upload->TakeTexture();
                        if (texture)
                        {
                            resource = cached.Store(job.m_Source, std::move(texture));
                            state.m_PendingTextures.erase(pending);
                            if (!resource)
                                throw std::runtime_error("could not prepare streamed material texture " + source->GetDebugName());
                        }
                        record(step.m_StagingBytes, start);
                        stats.m_Bytes += step.m_PayloadBytes;
                        stats.m_Submissions += step.m_StagingBytes > 0;
                        if (resource || !step.m_StagingBytes)
                            break;
                    }
                }
                if (!resource)
                {
                    complete = false;
                    continue;
                }
                ++stats.m_Uploads;
            }
            // Keep textures available for later frames of this request and the SyncWorld
            // that binds them. Proxies take over ownership once the region is published.
            auto& lease = state.m_WarmedTextures[source.Get()];
            lease.m_Resource = std::move(resource);
            lease.m_LastRequestedFrame = state.m_TextureWarmupFrame;
        }
        return complete;
    }

    void SceneRenderer::MarkStreamedTexturesPublished(
        std::span<const Ant::SharedPtr<const Ant::Asset::TextureAsset>> textures) noexcept
    {
        for (const auto& source : textures)
        {
            const auto found = m_State->m_WarmedTextures.find(source.Get());
            if (found != m_State->m_WarmedTextures.end())
                found->second.m_bPublished = true;
        }
    }

    bool SceneRenderer::WarmStreamedMeshes(Ant::RHI::IRHIDevice& device,
        std::span<const Ant::SharedPtr<const Ant::Asset::StaticMeshAsset>> meshes, bool allowUploads)
    {
        if (!device.SupportsStreamedBufferUploads())
            return true;
        auto& state = *m_State;
        if (state.m_Device != &device)
            throw std::logic_error("Streamed mesh warmup requires the current render device");

        auto& stats = state.m_MeshWarmup;
        auto& budget = state.m_StreamedUploadBudget;
        bool complete = true;
        for (const auto& source : meshes)
        {
            if (!source)
                throw std::invalid_argument("Missing decoded mesh for warmup");
            auto& cached = state.m_MeshCache[source.Get()];
            auto resource = cached.Resolve(*source);
            if (!resource)
            {
                resource = Ant::MakeShared<StaticMeshRenderResource>();
                resource->SetDebugName("StreamedMesh");
                cached = {source, resource};
            }

            while (!resource->IsValid() && allowUploads && !stats.m_bBackpressured && budget.BeginOperation())
            {
                const auto start = std::chrono::steady_clock::now();
                const auto bytes = resource->UploadNext(device, *source,
                    std::min(MeshUploadChunkBytes, budget.BytesRemaining()), false);
                const auto ms =
                    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
                budget.Record(bytes, ms);
                stats.m_Milliseconds += ms;
                if (!bytes)
                {
                    stats.m_bBackpressured = true;
                    break;
                }
                ++stats.m_Chunks;
                stats.m_Bytes += bytes;
                if (resource->IsValid())
                    ++stats.m_CompletedMeshes;
            }

            const auto pending = resource->GetPendingUploadBytes(*source);
            complete &= resource->IsValid();
            // The cache is weak. Pending requests retain partial and complete buffers until
            // the next visit, and the first SyncWorld after publication adopts the same buffers.
            auto& lease = state.m_WarmedMeshes[source.Get()];
            if (lease.m_Resource != resource)
                lease.m_bAwaitingWorldSync = false;
            lease.m_Resource = std::move(resource);
            lease.m_Frame = state.m_MeshWarmupFrame;
            lease.m_PendingBytes = pending;
        }
        return complete;
    }

    void SceneRenderer::MarkStreamedMeshesPublished(
        std::span<const Ant::SharedPtr<const Ant::Asset::StaticMeshAsset>> meshes) noexcept
    {
        auto& leases = m_State->m_WarmedMeshes;
        for (const auto& mesh : meshes)
            if (auto it = leases.find(mesh.Get()); it != leases.end())
                it->second.m_bAwaitingWorldSync = true;
    }

    void SceneRenderer::EndStreamedMeshWarmup() noexcept
    {
        auto& state = *m_State;
        auto& stats = state.m_MeshWarmup;
        stats.m_PendingMeshes = 0;
        stats.m_PendingBytes = 0;
        std::erase_if(state.m_WarmedMeshes, [&](const auto& item) {
            const auto& lease = item.second;
            if (lease.m_Frame != state.m_MeshWarmupFrame)
                return !lease.m_bAwaitingWorldSync;
            if (lease.m_PendingBytes)
            {
                ++stats.m_PendingMeshes;
                stats.m_PendingBytes += lease.m_PendingBytes;
            }
            return false;
        });
    }

    bool SceneRenderer::UpdateMeshProxy(Ant::RHI::IRHIDevice& device,
                                        const Ant::Scene::Actor& actor,
                                        const Ant::Scene::StaticMeshComponent& mesh,
                                        std::uint64_t serial,
                                        const Transform* rootPreview, bool refreshPreview, const State* resident)
    {
        auto& state = *m_State;
        const RenderPrimitiveKey key{actor.GetHandle(), mesh.GetHandle()};
        if (!m_AssetManager || !mesh.GetLoadedStaticMeshHandle().IsValid())
            return true;
        const bool virtualRendering = device.SupportsVirtualRendering();
        const auto& options = state.m_VirtualRenderingOptions;
        const bool virtualMeshes = virtualRendering && options.m_bEnableVirtualGeometry && options.m_GeometryPoolPages;
        const bool virtualTexturesEnabled = virtualRendering && options.m_bEnableVirtualTexture && options.m_TexturePoolPages;
        const auto meshHandle = mesh.GetLoadedStaticMeshHandle();
        const auto virtualGeometry = virtualMeshes ? m_AssetManager->ResolveVirtualAsset(meshHandle) : nullptr;
        auto meshAsset = virtualGeometry ? m_AssetManager->ResolveVirtualMeshFallback(meshHandle) :
            m_AssetManager->ResolveStaticMesh(meshHandle);
        if (!meshAsset)
            return true;
        auto& proxy = m_RenderScene.AddPrimitive(key);
        auto* bindings = state.m_TrackVirtualAssets ? &state.m_VirtualBindings[key] : nullptr;
        if (bindings)
        {
            bindings->clear();
            if (virtualMeshes)
                bindings->push_back(meshHandle);
        }

        const bool fresh = !proxy.m_Resource;
        const bool geometry = fresh || proxy.m_StaticMesh != meshAsset || proxy.GetVirtualGeometry() != virtualGeometry;
        state.m_GeometryChanged |= geometry;
        auto virtualData = m_RenderScene.TakeVirtualData(proxy);
        const auto ensureVirtual = [&]() -> RenderPrimitiveVirtualData& {
            if (!virtualData)
                virtualData = Ant::MakeUnique<RenderPrimitiveVirtualData>();
            return *virtualData;
        };
        bool updated = geometry;
        if (const auto* plant=dynamic_cast<const Ant::Scene::FoliageComponent*>(&mesh))
        {
            const auto& attributes=plant->GetFoliage();
            updated |= proxy.m_FoliageSpecies!=attributes.m_Species || proxy.m_FoliageLayer!=attributes.m_Layer ||
                       proxy.m_FoliageDistance!=attributes.m_CullDistance || proxy.m_FoliageSeed!=attributes.m_Seed;
            proxy.m_FoliageSpecies=static_cast<std::uint32_t>(attributes.m_Species);
            proxy.m_FoliageSeed=static_cast<std::uint32_t>(attributes.m_Seed);
            proxy.m_FoliageLayer=static_cast<std::uint32_t>(attributes.m_Layer);
            proxy.m_FoliageDistance=attributes.m_CullDistance;
        }
        else if (proxy.m_FoliageSpecies)
        {
            proxy.m_FoliageSpecies=proxy.m_FoliageSeed=proxy.m_FoliageLayer=0;
            proxy.m_FoliageDistance=0;
            updated=true;
        }
        if (proxy.m_bMotionExpected != mesh.IsMotionExpected())
        {
            proxy.m_bMotionExpected = mesh.IsMotionExpected();
            updated = true;
        }
        if (geometry)
        {
            auto& cached = state.m_MeshCache[meshAsset.Get()];
            auto gpu = cached.Resolve(*meshAsset);
            if (!gpu && resident)
            {
                const auto found = resident->m_MeshCache.find(meshAsset.Get());
                if (found != resident->m_MeshCache.end())
                {
                    auto ready = found->second.Resolve(*meshAsset);
                    if (ready && ready->IsValid())
                    {
                        gpu = std::move(ready);
                        cached = found->second;
                        ++m_LastSyncStats.m_ResidentMeshesReused;
                    }
                }
            }
            if (!gpu || !gpu->IsValid())
            {
                const auto begin = std::chrono::steady_clock::now();
                if (gpu)
                {
                    // Synchronous callers may reference a mesh also being warmed by a pending region.
                    // Complete the pending buffers in place so both owners keep one allocation.
                    while (!gpu->IsValid())
                    {
                        const auto bytes = gpu->UploadNext(device, *meshAsset, MeshUploadChunkBytes, true);
                        if (!bytes)
                            return false;
                        m_LastSyncStats.m_MeshUploadBytes += bytes;
                    }
                }
                else
                {
                    gpu = Ant::MakeShared<StaticMeshRenderResource>();
                    if (!gpu->Init(device, *meshAsset, actor.GetDebugLabel() + ".Mesh"))
                        return false;
                    cached.m_Source = meshAsset;
                    cached.m_Resource = gpu;
                    const auto& draw = gpu->GetRenderMesh();
                    m_LastSyncStats.m_MeshUploadBytes += draw.m_VertexBuffer->GetDesc().m_SizeInBytes +
                        draw.m_IndexBuffer->GetDesc().m_SizeInBytes;
                }
                ++m_LastSyncStats.m_MeshUploads;
                m_LastSyncStats.m_MeshUploadMilliseconds +=
                    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
            }
            proxy.SetStaticMesh(meshAsset);
            proxy.m_Resource = std::move(gpu);
            if (virtualGeometry)
            {
                auto& data = ensureVirtual();
                data.m_Geometry = virtualGeometry;
                data.m_LocalBounds = proxy.m_Resource->GetLocalBounds();
                if (!virtualGeometry->m_GeometryClusters.empty())
                {
                    const auto point = [](const std::array<float, 3>& values) {
                        return Vector3(values[0], values[1], values[2]);
                    };
                    const auto& first = virtualGeometry->m_GeometryClusters.front();
                    Box bounds(point(first.m_Min), point(first.m_Max));
                    for (const auto& cluster : virtualGeometry->m_GeometryClusters)
                    {
                        bounds.Include(point(cluster.m_Min));
                        bounds.Include(point(cluster.m_Max));
                    }
                    data.m_LocalBounds = Bounds::FromBox(bounds);
                }
            }
            else if (virtualData)
                virtualData->m_Geometry.Reset();
        }
        proxy.m_StaticMeshRevision = mesh.GetStaticMeshRevision();

        const auto material = mesh.GetLoadedMaterialHandle().IsValid()
                                  ? m_AssetManager->ResolveMaterial(mesh.GetLoadedMaterialHandle())
                                  : nullptr;
        const auto texture =
            [&](const Ant::Asset::MaterialAsset* source, Ant::Asset::MaterialTextureSlot slot,
                const VirtualTextureSources& virtualSources)
                -> Ant::SharedPtr<Ant::Asset::TextureAsset> {
            if (!source)
                return {};
            const auto handle = source->GetLoadedTextureHandle(slot);
            if (!handle.IsValid())
                return nullptr;
            const auto& index = virtualSources[static_cast<std::size_t>(slot)];
            if (!index) return m_AssetManager->ResolveTexture(handle);
            auto tail = m_AssetManager->ResolveVirtualTextureFallback(handle);
            state.Hint(index, tail);
            return tail;
        };
        const auto sampleTexture =
            [&](const Ant::SharedPtr<Ant::Asset::TextureAsset>& source, std::string name)
                -> Ant::SharedPtr<SampledTextureRenderResource> {
            if (!source)
                return {};
            auto& cached = state.TextureEntry(*source);
            bool sameSource = false;
            auto resource = cached.Resolve(*source, sameSource);
            if (!resource && resident)
            {
                if (const auto* match = resident->ResidentTexture(*source))
                {
                    resource = match->Resolve(*source, sameSource);
                    if (resource)
                    {
                        cached = *match;
                        ++m_LastSyncStats.m_ResidentTexturesReused;
                    }
                }
            }
            const auto bytes = TexturePayloadBytes(*source);
            if (resource)
            {
                ++m_LastSyncStats.m_TextureReuses;
                m_LastSyncStats.m_TextureReusedBytes += bytes;
                if (!sameSource)
                    ++m_LastSyncStats.m_TextureContentReuses;
                return resource;
            }
            const auto begin = std::chrono::steady_clock::now();
            resource = cached.Upload(device, source, std::move(name));
            m_LastSyncStats.m_TextureUploadMilliseconds +=
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
            if (!resource)
                return {};
            ++m_LastSyncStats.m_TextureUploads;
            m_LastSyncStats.m_TextureUploadBytes += bytes;
            return resource;
        };
        const auto uploadMaterial = [&](const auto& material, const auto& albedo,
                                        const auto& normal, const auto& orm, const auto& color)
            -> Ant::SharedPtr<MaterialRenderResource> {
            auto& cached = state.m_MaterialCache[MakeMaterialKey(material.Get(), albedo.Get(),
                                                                 normal.Get(), orm.Get(), color)];
            const bool matches = cached.m_Source.Lock().Get() == material.Get() &&
                                 cached.m_Albedo.Lock().Get() == albedo.Get() &&
                                 cached.m_Normal.Lock().Get() == normal.Get() &&
                                 cached.m_Orm.Lock().Get() == orm.Get();
            auto gpu = matches ? cached.m_Resource.Lock() : nullptr;
            if (!gpu)
            {
                gpu = Ant::MakeShared<MaterialRenderResource>();
                const auto name = actor.GetDebugLabel() + ".Material";
                const MaterialSampledTextures textures{
                    albedo ? sampleTexture(albedo, name + ".Albedo") : nullptr,
                    normal ? sampleTexture(normal, name + ".Normal") : nullptr,
                    orm ? sampleTexture(orm, name + ".ORM") : nullptr,
                };
                if ((albedo && !textures[0]) || (normal && !textures[1]) || (orm && !textures[2]))
                    return {};
                const bool ok =
                    material ? gpu->Init(device, *material,
                                         MaterialTextureSet{albedo.Get(), normal.Get(), orm.Get()},
                                         textures, mesh.GetMaterialRevision(), name)
                             : gpu->InitFallback(device, color, mesh.GetMaterialRevision(), name);
                if (!ok)
                {
                    return {};
                }
                cached.m_Source = material;
                cached.m_Albedo = albedo;
                cached.m_Normal = normal;
                cached.m_Orm = orm;
                cached.m_Resource = gpu;
                const auto& alpha = gpu->GetTraceAlphaInitStats();
                m_LastSyncStats.m_MaterialTraceAlphaExtractedBytes += alpha.m_ExtractedBytes;
                m_LastSyncStats.m_MaterialTraceAlphaPreparedReuses += alpha.m_bReusedBackgroundPreparation;
                m_LastSyncStats.m_MaterialTraceAlphaExtractionMilliseconds += alpha.m_ExtractionMilliseconds;
                ++m_LastSyncStats.m_MaterialUploads;
            }
            return gpu;
        };
        using Ant::Asset::MaterialTextureSlot;
        const auto virtualTextures = [this, virtualTexturesEnabled, bindings](const Ant::Asset::MaterialAsset* source) {
            VirtualTextureSources textures;
            if (source && virtualTexturesEnabled)
                for (const auto slot : Ant::Asset::MaterialTextureSlots)
                    if (const auto handle = source->GetLoadedTextureHandle(slot); handle.IsValid())
                    {
                        if (bindings)
                            bindings->push_back(handle);
                        textures[static_cast<std::size_t>(slot)] = m_AssetManager->ResolveVirtualAsset(handle);
                    }
            return textures;
        };
        const auto hasVirtualTexture = [](const VirtualTextureSources& textures) {
            return std::ranges::any_of(textures, [](const auto& source) { return static_cast<bool>(source); });
        };
        const auto defaultTextures = virtualTextures(material.Get());
        const bool defaultVirtual = hasVirtualTexture(defaultTextures);
        if (virtualData || defaultVirtual)
        {
            auto& stored = ensureVirtual().m_Textures;
            updated |= stored != defaultTextures;
            stored = defaultTextures;
        }
        const auto albedo = texture(material.Get(), MaterialTextureSlot::Albedo, defaultTextures);
        const auto normal = texture(material.Get(), MaterialTextureSlot::Normal, defaultTextures);
        const auto orm = texture(material.Get(), MaterialTextureSlot::Orm, defaultTextures);
        const auto fallbackColor = mesh.GetMaterialReference().IsValid()
            ? LinearColor(1, 0, 1, 1) : mesh.GetMaterialBaseColor();
        if (!proxy.m_MaterialResource || proxy.m_Material != material ||
            proxy.m_AlbedoTexture != albedo || proxy.m_NormalTexture != normal ||
            proxy.m_OrmTexture != orm || proxy.m_MaterialRevision != mesh.GetMaterialRevision())
        {
            auto gpu = uploadMaterial(material, albedo, normal, orm, fallbackColor);
            if (!gpu)
                return false;
            proxy.SetMaterial(material);
            proxy.m_AlbedoTexture = albedo;
            proxy.m_NormalTexture = normal;
            proxy.m_OrmTexture = orm;
            proxy.m_MaterialResource = std::move(gpu);
            proxy.m_MaterialBaseColor = proxy.m_MaterialResource->GetBaseColor();
            proxy.m_MaterialRevision = mesh.GetMaterialRevision();
            updated = true;
        }
        const auto& sections = meshAsset->GetSections();
        proxy.m_SectionMaterials.resize(sections.size());
        std::size_t virtualSections = 0;
        for (std::size_t i = 0; i < sections.size(); ++i)
        {
            if (mesh.GetMaterialReference().IsValid() || material || !sections[i].m_Material.IsValid())
            {
                proxy.m_SectionMaterials[i] = proxy.m_MaterialResource;
                continue;
            }
            const auto handle = m_AssetManager->ResolveMeshSectionMaterial(mesh.GetLoadedStaticMeshHandle(), i);
            const auto source = handle.IsValid() ? m_AssetManager->ResolveMaterial(handle) : nullptr;
            const auto sectionTextures = virtualTextures(source.Get());
            if (hasVirtualTexture(sectionTextures))
            {
                auto& stored = ensureVirtual().m_SectionTextures;
                const RenderPrimitiveVirtualData::SectionTextures entry{i, sectionTextures};
                if (virtualSections == stored.size())
                {
                    stored.push_back(entry);
                    updated = true;
                }
                else if (stored[virtualSections] != entry)
                {
                    stored[virtualSections] = entry;
                    updated = true;
                }
                ++virtualSections;
            }
            auto resource = uploadMaterial(source,
                texture(source.Get(), MaterialTextureSlot::Albedo, sectionTextures),
                texture(source.Get(), MaterialTextureSlot::Normal, sectionTextures),
                texture(source.Get(), MaterialTextureSlot::Orm, sectionTextures), LinearColor(1, 0, 1, 1));
            if (!resource)
                return false;
            updated |= proxy.m_SectionMaterials[i] != resource;
            proxy.m_SectionMaterials[i] = std::move(resource);
        }
        if (virtualData)
        {
            auto& stored = virtualData->m_SectionTextures;
            updated |= stored.size() != virtualSections;
            if (virtualSections)
                stored.resize(virtualSections);
            else if (stored.capacity())
                std::vector<RenderPrimitiveVirtualData::SectionTextures>{}.swap(stored);
            if (!virtualGeometry && !defaultVirtual && !virtualSections)
                virtualData.Reset();
        }
        m_RenderScene.SetVirtualData(proxy, std::move(virtualData));


        const auto* skeleton = meshAsset->GetSkeleton();
        const bool poseChanged = geometry || proxy.m_SkinPoseRevision != mesh.GetSkinPoseRevision();
        if (poseChanged)
        {
            Ant::SharedPtr<Ant::RHI::MeshSkinPalette> palette;
            const auto* pose = mesh.GetSkinPose();
            std::optional<Ant::Asset::MeshSkinPose> bindPose;
            if (skeleton && !pose)
            {
                bindPose = meshAsset->EvaluateSkinPose(Ant::Asset::BindPoseClip, 0, Ant::Asset::BindPoseClip, 0, 0);
                if (bindPose)
                    pose = &*bindPose;
            }
            if (skeleton && (!pose || pose->m_Matrices.size() != skeleton->m_Joints.size()))
                return false;
            if (skeleton)
            {
                static_assert(Ant::Asset::MaxMeshJoints == Ant::RHI::MaxSkinJoints);
                palette = Ant::MakeShared<Ant::RHI::MeshSkinPalette>();
                for (std::size_t joint = 0; joint < pose->m_Matrices.size(); ++joint)
                {
                    const auto& transform = pose->m_Matrices[joint];
                    const auto jointNormal = BuildNormalToWorld(transform).m_NormalToWorld;
                    for (int row = 0; row < 4; ++row)
                        for (int column = 0; column < 4; ++column)
                        {
                            palette->m_Matrices[joint][row * 4 + column] =
                                static_cast<float>(transform.At(row, column));
                            palette->m_NormalMatrices[joint][row * 4 + column] =
                                static_cast<float>(jointNormal.At(row, column));
                        }
                }
                proxy.m_PosedLocalBounds = pose->m_Bounds;
            }
            proxy.m_SkinPalette = palette;
            proxy.m_SkinPoseRevision = mesh.GetSkinPoseRevision();
            updated = true;
        }
        if (geometry || poseChanged || refreshPreview || proxy.m_TransformRevision != mesh.GetTransformRevision())
        {
            const auto matrix = PreviewPose(mesh, actor.GetRootComponent(), rootPreview).ToMatrixWithScale();
            if (fresh)
            {
                proxy.m_LocalToWorld = proxy.m_PreviousLocalToWorld = matrix;
            }
            else if (proxy.SetLocalToWorld(matrix))
                proxy.m_LastMovedSerial = serial;
            const auto normalTransform = BuildNormalToWorld(matrix);
            proxy.m_NormalToWorld = normalTransform.m_NormalToWorld;
            if (normalTransform.m_bUsedSingularFallback &&
                (fresh || proxy.m_TransformRevision != mesh.GetTransformRevision()))
            {
                ANT_LOG(LogSceneRenderer, Warning,
                        "Singular normal transform fallback actor={} revision={}",
                        actor.GetDebugLabel(), mesh.GetTransformRevision());
            }
            const auto& localBounds = virtualGeometry ? proxy.GetVirtualData()->m_LocalBounds :
                proxy.m_SkinPalette ? proxy.m_PosedLocalBounds : proxy.m_Resource->GetLocalBounds();
            proxy.m_WorldBounds = TransformRenderBounds(localBounds, matrix);
            proxy.m_TransformRevision = mesh.GetTransformRevision();
            updated = true;
        }
        if (updated)
            ++m_LastSyncStats.m_PrimitivesUpdated;
        m_RenderScene.MarkSeen(proxy, serial);
        return true;
    }

    bool SceneRenderer::SyncWorld(Ant::RHI::IRHIDevice& device, const Ant::Scene::World& world,
                                  const SceneRenderer* residentLevel)
    try
    {
        auto& state = *m_State;
        const auto* resident = residentLevel && residentLevel != this && residentLevel->m_State->m_Device == &device
            ? residentLevel->m_State.Get() : nullptr;
        const auto& changes = world.GetChangeJournal();
        const auto next = changes.GetCursor();
        const auto assetRevision = m_AssetManager ? m_AssetManager->GetMutationRevision() : 0;
        const auto bindingEpoch = Ant::Asset::MaterialAsset::GetBindingEpoch();
        if (state.m_Device != &device ||
            (state.m_Cursor.m_World && state.m_Cursor.m_World != next.m_World))
            Reset();
        state.m_Device = &device;
        m_LastSyncStats = {};
        m_LastSyncStats.m_MeshWarmup = state.m_MeshWarmup;
        m_LastSyncStats.m_TextureWarmup = state.m_TextureWarmup;
        const auto serial = m_RenderScene.BeginSync();
        state.m_Dirty.clear();
        state.m_GeometryChanged = false;
        const auto* publication = m_AssetManager ? m_AssetManager->LastVirtualPublication() : nullptr;
        const bool incremental = publication && state.m_TrackVirtualAssets && state.m_AssetRevision &&
            state.m_AssetRevision != assetRevision && publication->m_From == state.m_AssetRevision &&
            publication->m_To == assetRevision && !publication->m_Changed.empty();
        bool full = state.m_TrackVirtualAssets != (publication != nullptr) ||
                    (state.m_AssetRevision != assetRevision && !incremental) ||
                    state.m_BindingEpoch != bindingEpoch ||
                    !changes.VisitSince(state.m_Cursor,
                                        [&](ActorHandle actor) { state.m_Dirty.push_back(actor); });
        std::ranges::sort(m_PendingViewActors, ActorOrder);
        if (!full)
            state.m_Dirty.insert(state.m_Dirty.end(), m_PendingViewActors.begin(), m_PendingViewActors.end());
        state.m_TrackVirtualAssets = publication != nullptr;
        bool success = true;
        const auto previewFor = [&](ActorHandle handle) -> const Transform* {
            const auto hint = std::ranges::lower_bound(
                m_PreviewTransforms, handle, ActorOrder, &SceneTransformPreview::m_Actor);
            return hint != m_PreviewTransforms.end() && hint->m_Actor == handle ? &hint->m_Transform : nullptr;
        };

        auto updateActor = [&](const Ant::Scene::Actor& actor) {
            ++m_LastSyncStats.m_ActorsVisited;
            const auto handle=actor.GetHandle();
            if (actor.IsPendingKill() || std::ranges::binary_search(m_EditorHidden,handle,ActorOrder)) return;
            const auto* preview = previewFor(handle);
            const auto componentPose=[&](const Ant::Scene::SceneComponent& scene) {
                return PreviewPose(scene,actor.GetRootComponent(),preview);
            };
            const bool refresh=std::ranges::binary_search(m_PendingViewActors,handle,ActorOrder);
            actor.ForEachComponent([&](const Ant::Scene::ActorComponent& component) {
                if (!success || !component.IsActive())
                    return;
                const RenderPrimitiveKey key{actor.GetHandle(), component.GetHandle()};
                if (const auto* c = dynamic_cast<const Ant::Scene::CameraComponent*>(&component))
                {
                    auto& cp = state.m_Cameras[key];
                    cp.m_Seen = serial;
                    cp.m_Camera.m_WorldTransform = componentPose(*c);
                    cp.m_Camera.m_ViewMatrix = cp.m_Camera.m_WorldTransform.ToInverseMatrixWithScale();
                    cp.m_Fov = c->GetFieldOfViewYDegrees();
                    cp.m_Aspect = c->GetAspectRatio();
                    cp.m_Near = c->GetNearClipPlane();
                    cp.m_Far = c->GetFarClipPlane();
                    return;
                }
                if (const auto* light =
                        dynamic_cast<const Ant::Scene::DirectionalLightComponent*>(&component))
                {
                    if (!light->IsLightEnabled())
                        return;
                    auto& lp = state.m_Lights[key];
                    lp.m_Seen = serial;
                    lp.m_Light.m_bEnabled = true;
                    lp.m_Light.m_Color = light->GetLightColor();
                    const auto direction = componentPose(*light).TransformVector(Vector3::ForwardVector()).Normalized();
                    lp.m_Light.m_Direction = direction.IsNearlyZero() ? Vector3::ForwardVector() : direction;
                    lp.m_Light.m_Intensity = light->GetIntensity();
                    lp.m_Shadow = light->GetLightingSettings();
                    return;
                }
                if (const auto* sky =
                        dynamic_cast<const Ant::Scene::SkyLightComponent*>(&component))
                {
                    state.m_Skies[key] = {sky->GetLightingSettings(), sky->GetLoadedEnvironmentHandle(), serial};
                    return;
                }
                if (const auto* local = dynamic_cast<const Ant::Scene::PointLightComponent*>(&component))
                {
                    const auto& settings = local->GetLightingSettings();
                    if (!settings.m_Enabled)
                        return;
                    const auto* spot = dynamic_cast<const Ant::Scene::SpotLightComponent*>(local);
                    const float radians = 3.14159265f / 180.0f;
                    const auto pose=componentPose(*local);
                    const auto direction=spot ? pose.GetRotation().RotateVector(Vector3::ForwardVector()) : Vector3::ForwardVector();
                    auto& light = state.m_LocalLights[key];
                    light.m_Seen = serial;
                    light.m_Light = {
                        .m_Position = pose.GetLocation(),
                        .m_Direction = direction,
                        .m_Color = settings.m_Color,
                        .m_Intensity = settings.m_Intensity,
                        .m_Range = settings.m_Range,
                        .m_InnerConeCosine = std::cos(std::min(settings.m_InnerConeAngle, settings.m_OuterConeAngle) * radians),
                        .m_OuterConeCosine = std::cos(settings.m_OuterConeAngle * radians),
                        .m_bSpot = spot != nullptr,
                        .m_SourceRadius = settings.m_SourceRadius,
                        .m_SourceLength = spot ? settings.m_SourceLength : 0.0f,
                        .m_SourceRollRadians = spot && settings.m_SourceLength > 0 ? SourceRoll(pose,direction) : 0.0f,
                    };
                    return;
                }
                if (const auto* mesh =
                        dynamic_cast<const Ant::Scene::StaticMeshComponent*>(&component))
                    success = UpdateMeshProxy(device, actor, *mesh, serial, preview, refresh, resident);
            });
        };
        auto clean = [&](ActorHandle actor) {
            m_LastSyncStats.m_PrimitivesRemoved +=
                actor.IsValid() ? m_RenderScene.RemoveUnseenForActor(actor, serial)
                                : m_RenderScene.RemoveUnseen(serial);
            RemoveObsolete(state.m_Cameras, actor, serial);
            RemoveObsolete(state.m_Lights, actor, serial);
            RemoveObsolete(state.m_Skies, actor, serial);
            RemoveObsolete(state.m_LocalLights, actor, serial);
        };
        if (!full)
            std::ranges::sort(state.m_Dirty, ActorOrder);
        if (!full && incremental)
        {
            // Only replacement payloads changed. World edits, hidden actors and
            // preview transforms still use the complete actor reconciliation below.
            // Do not remove unseen siblings on a partial component update.
            ActorHandle visited;
            for (const auto& [key, handles] : state.m_VirtualBindings)
            {
                if (!std::ranges::any_of(handles, [&](Asset::AssetHandle h) {
                        return std::ranges::find(publication->m_Changed, h) != publication->m_Changed.end();
                    }) || std::ranges::binary_search(state.m_Dirty, key.m_Actor, ActorOrder))
                    continue;
                const auto* actor = world.ResolveActor(key.m_Actor);
                const auto* mesh = actor ?
                    dynamic_cast<const Scene::StaticMeshComponent*>(actor->ResolveComponent(key.m_Component)) : nullptr;
                if (!mesh || !mesh->IsActive() || actor->IsPendingKill() ||
                    !mesh->GetLoadedStaticMeshHandle().IsValid() ||
                    std::ranges::binary_search(m_EditorHidden, key.m_Actor, ActorOrder))
                {
                    full = true;
                    break;
                }
                if (visited != key.m_Actor)
                {
                    visited = key.m_Actor;
                    ++m_LastSyncStats.m_ActorsVisited;
                }
                if (!UpdateMeshProxy(device, *actor, *mesh, serial, previewFor(key.m_Actor), false, resident))
                {
                    Reset();
                    return false;
                }
            }
        }
        m_LastSyncStats.m_FullScan = full;
        if (full)
        {
            state.m_VirtualBindings.clear();
            world.ForEachActor(updateActor);
            if (success)
                clean({});
        }
        else if (!state.m_Dirty.empty())
        {
            const auto end = std::unique(state.m_Dirty.begin(), state.m_Dirty.end());
            for (auto it = state.m_Dirty.begin(); it != end && success; ++it)
            {
                if (const auto* actor = world.ResolveActor(*it))
                    updateActor(*actor);
                if (success)
                    clean(*it);
            }
        }
        if (!success)
        {
            Reset();
            return false;
        }
        if (m_LastSyncStats.m_PrimitivesRemoved && !state.m_VirtualBindings.empty())
            std::erase_if(state.m_VirtualBindings, [&](const auto& pair) {
                return !m_RenderScene.FindPrimitive(pair.first);
            });
        std::erase_if(state.m_WarmedMeshes, [&](const auto& item) {
            return item.second.m_Frame != state.m_MeshWarmupFrame;
        });
        for (auto& item : state.m_WarmedMeshes)
            item.second.m_bAwaitingWorldSync = false;
        std::erase_if(state.m_WarmedTextures, [&](const auto& entry) {
            return entry.second.m_LastRequestedFrame != state.m_TextureWarmupFrame;
        });
        for (auto& entry : state.m_WarmedTextures)
            entry.second.m_bPublished = false;
        std::erase_if(state.m_PendingTextures, [&](const auto& entry) {
            return entry.second.m_LastRequestedFrame != state.m_TextureWarmupFrame;
        });
        if (state.m_MeshCache.size() + state.m_MaterialCache.size() >
            2 * m_RenderScene.GetPrimitiveCount() + 64)
        {
            std::erase_if(state.m_MeshCache,
                          [](const auto& entry) { return !entry.second.m_Resource.Lock(); });
            std::erase_if(state.m_MaterialCache,
                          [](const auto& entry) { return !entry.second.m_Resource.Lock(); });
        }
        if ((m_LastSyncStats.m_MaterialUploads || m_LastSyncStats.m_PrimitivesRemoved ||
                m_LastSyncStats.m_TextureWarmup.m_Uploads) &&
            state.m_TextureCache.size() + state.m_VerifiedTextureCache.size() > 64)
        {
            const auto expires = [&](const auto& entry) {
                return !entry.second.m_Resource.Lock() && !state.m_PendingTextures.contains(&entry.second);
            };
            std::erase_if(state.m_TextureCache, expires);
            std::erase_if(state.m_VerifiedTextureCache, expires);
        }
        m_PendingViewActors.clear();
        state.m_Cursor = next;
        // A texture-only publication may replace surface resources without
        // changing any depth packet. The stationary key still checks every
        // masked binding and its virtual residency. Never carry the revision
        // through a general rebind, geometry replacement or missed publication.
        if (full || state.m_GeometryChanged || !UseShadowCoverageKeys())
            state.m_ShadowAssetRevision = assetRevision;
        state.m_AssetRevision = assetRevision;
        state.m_BindingEpoch = bindingEpoch;
        const auto previousView = m_Camera.m_ViewProjectionMatrix;
        state.m_PreviousOrigin = m_Camera.m_WorldTransform.GetLocation();
        const auto nextCamera =
            state.m_Cameras.empty() ? RenderPrimitiveKey{} : state.m_Cameras.begin()->first;
        const bool hadCamera = m_bHasCamera && nextCamera == state.m_ActiveCamera;
        state.m_ActiveCamera = nextCamera;
        m_bHasCamera = !state.m_Cameras.empty();
        if (m_bHasCamera)
        {
            const auto& cp = state.m_Cameras.begin()->second;
            m_Camera = cp.m_Camera;
            const double aspect = m_ViewportWidth && m_ViewportHeight
                                      ? static_cast<double>(m_ViewportWidth) / m_ViewportHeight
                                      : cp.m_Aspect;
            m_Camera.m_ProjectionMatrix =
                Matrix4x4::PerspectiveFovLH(cp.m_Fov, aspect, cp.m_Near, cp.m_Far);
            m_Camera.m_ViewProjectionMatrix = m_Camera.m_ViewMatrix * m_Camera.m_ProjectionMatrix;
            m_Camera.m_ViewportWidth = static_cast<float>(m_ViewportWidth);
            m_Camera.m_ViewportHeight = static_cast<float>(m_ViewportHeight);
        }
        else
            m_Camera = RenderCamera{};
        m_Camera.m_PreviousViewProjectionMatrix =
            hadCamera ? previousView : m_Camera.m_ViewProjectionMatrix;
        if (!hadCamera)
            state.m_PreviousOrigin = m_Camera.m_WorldTransform.GetLocation();
        m_ForwardLightUniformData = state.m_Lights.empty() ? ForwardLightUniformData::Disabled()
                                                           : state.m_Lights.begin()->second.m_Light;
        state.m_Shadow = state.m_Lights.empty() ? Ant::Scene::DirectionalShadowSettings{}
                                                : state.m_Lights.begin()->second.m_Shadow;
        if (!state.m_Skies.empty())
        {
            const auto& sky = state.m_Skies.begin()->second.m_Light;
            m_ForwardLightUniformData.m_SkyColor = sky.m_SkyColor;
            m_ForwardLightUniformData.m_GroundColor = sky.m_GroundColor;
            m_ForwardLightUniformData.m_AmbientIntensity = sky.m_Intensity;
        }
        m_ForwardLightUniformData.m_DebugView = state.m_DebugView;
        m_LastSyncStats.m_LightCount = state.m_Lights.size() + state.m_Skies.size() + state.m_LocalLights.size();
        m_LastSyncStats.m_ProxyPayloadBytes =
            m_RenderScene.GetPrimitiveCount() * sizeof(RenderPrimitive) +
            m_RenderScene.GetVirtualPayloadBytes() +
            state.m_Lights.size() * sizeof(LightProxy) + state.m_Skies.size() * sizeof(SkyProxy) +
            state.m_Cameras.size() * sizeof(CameraProxy) + state.m_LocalLights.size() * sizeof(LocalLightProxy);
        if (state.m_VirtualRendering && !m_RenderScene.GetVirtualPayloadBytes())
            state.m_VirtualRendering.Reset();
        return true;
    }

    catch (...)
    {
        Reset();
        throw;
    }

    void SceneRenderer::Reset() noexcept
    {
        m_RenderScene.Reset();
        m_State->m_Cursor = {};
        m_State->m_Device = nullptr;
        m_State->m_Cameras.clear();
        m_State->m_Lights.clear();
        m_State->m_Skies.clear();
        m_State->m_LocalLights.clear();
        m_State->m_LightPreview.Reset();
        m_State->m_WorldLocalLights.clear();
        m_State->m_PackedLocalLights.clear();
        m_State->m_PackedLocalLightScratch.clear();
        m_State->m_LocalLightBuffer.Reset();
        m_State->m_EnvironmentSource.Reset();
        m_State->m_EnvironmentTexture.Reset();
        m_State->m_ShadowAssetRevision = 0;
        m_State->m_TrackVirtualAssets = false;
        m_State->m_CheckedPlayGeometry = false;
        m_State->m_VirtualBindings.clear();
        m_State->m_MeshCache.clear();
        m_State->m_WarmedMeshes.clear();
        m_State->m_MeshWarmup = {};
        m_State->m_MaterialCache.clear();
        m_State->m_TextureCache.clear();
        m_State->m_VerifiedTextureCache.clear();
        m_State->m_PendingTextures.clear();
        m_State->m_WarmedTextures.clear();
        m_State->m_TextureWarmup = {};
        m_State->m_TextureWarmupFrame = 0;
        m_State->m_StreamedUploadBudget = {};
        m_State->m_Visible.m_Ids.clear();
        m_State->m_LastSubmission.Reset();
        m_State->m_VirtualRendering.Reset();
        m_State->m_ScreenOcclusion.Reset();
        m_State->m_OutlinePipelines.Reset();
        m_State->m_EditorGrid.Reset();
        m_State->m_ShadowPreviewMesh.Reset();
        m_State->m_TableHints.clear();
        m_State->m_DiffuseGI = {};
        m_State->m_VirtualShadowMap = {};
        m_State->m_LocalShadowCache = {};
        m_State->m_StationaryDepth.Reset();
        m_State->m_SurfaceCache.Reset();
        m_State->m_RadianceCache = {};
        m_State->m_VirtualShadowBudgetFrame = 0;
        m_State->m_VirtualShadowScheduledUpdates = 0;
        m_State->m_DaylightSky.Reset();
        m_State->m_PhotographedSky.Reset();
        m_LastSyncStats = {};
        m_LastRenderStats = {};
        m_Camera = {};
        m_bHasCamera = false;
        m_ForwardLightUniformData = ForwardLightUniformData::Disabled();
    }
    void SceneRenderer::SetViewportSize(std::uint32_t width, std::uint32_t height) noexcept
    {
        m_ViewportWidth = width;
        m_ViewportHeight = height;
    }
    void SceneRenderer::SetLightingDebugView(LightingDebugView view) noexcept
    {
        m_State->m_DebugView = view;
        m_ForwardLightUniformData.m_DebugView = view;
    }
    namespace
    {
        struct PipelineLayout
        {
            bool supportsHdr,hdr,shadows,virtualTextures,cameraDepth;
        };

        PipelineLayout CurrentLayout(const auto& state,Ant::RHI::Format depthFormat)
        {
            const auto& light=state.m_LightingOptions;
            const auto& config=state.m_VirtualRenderingOptions;
            const bool supportsHdr=state.m_Device->SupportsHdrPostProcess();
            const bool hdr=supportsHdr && (!state.m_Lights.empty() || !state.m_Skies.empty() ||
                !state.m_LocalLights.empty() || !light.m_LocalLights.empty() || light.m_Environment ||
                (std::isfinite(light.m_ExposureEV) && light.m_ExposureEV!=0) ||
                (light.m_bEnableDiffuseGI && state.m_Device->SupportsSceneLightingCaches()));
            const bool shadows=light.m_bEnableDirect && state.m_Shadow.m_CastShadows;
            const bool textures=state.m_Device->SupportsVirtualRendering() &&
                config.m_bEnableVirtualTexture && config.m_TexturePoolPages!=0;
            return {supportsHdr,hdr,shadows,textures,
                NeedsCameraDepthPipelines(*state.m_Device,depthFormat,light,shadows)};
        }
    }

    std::vector<Ant::RHI::MeshPipelinePrecacheDesc> SceneRenderer::PendingTexturePipelines(
        Ant::RHI::Format outputFormat,Ant::RHI::Format depthFormat) const
    {
        const auto& state=*m_State;
        if(!state.m_Device || !m_AssetManager) return {};
        const auto layout=CurrentLayout(state,depthFormat);
        if(!layout.virtualTextures) return {};

        // The virtual preview builder has a bounded queue. Looking only at
        // published page tables misses both outstanding and unqueued textures.
        // Resolve intent from the live material, without requesting a page.
        SceneDrawSubmission::FutureTextureSlots future;
        for(const auto& entry:state.m_MaterialCache)
        {
            auto resource=entry.second.m_Resource.Lock();
            const auto source=entry.second.m_Source.Lock();
            if(!resource || !source) continue;
            for(auto slot:Ant::Asset::MaterialTextureSlots)
            {
                const auto texture=source->GetLoadedTextureHandle(slot);
                if(texture.IsValid() && m_AssetManager->MayPublishVirtualTexture(texture))
                    future[resource.Get()][static_cast<std::size_t>(slot)]=true;
            }
        }
        if(future.empty()) return {};
        ScenePipelineVariants variants;
        SceneDrawSubmission::CollectPipelineVariants(variants,m_RenderScene,layout.shadows,
            true,layout.cameraDepth,&future);
        const bool canHdr=layout.supportsHdr && (layout.hdr || variants.HasThinGlass());
        auto descriptors=variants.Describe(outputFormat,depthFormat,layout.hdr,canHdr);
        std::erase_if(descriptors,[](const auto& item){return !item.m_bVirtualTexture;});
        // Prioritize the camera-depth pass and matching HDR attachments first.
        if(layout.cameraDepth && canHdr)
            std::stable_partition(descriptors.begin(),descriptors.end(),
                [](const auto& item){return item.m_DepthFormat==Ant::RHI::Format::D32Float;});
        return descriptors;
    }

    std::size_t SceneRenderer::PrecachePipelines(Ant::RHI::IRHICommandList& commands,
        Ant::RHI::Format outputFormat, Ant::RHI::Format depthFormat,bool batch,
        std::future<std::size_t>* pending)
    {
        const auto& state = *m_State;
        if (!state.m_Device || !commands.SupportsMeshPipelinePrecache())
            return 0;
        const auto layout=CurrentLayout(state,depthFormat);
        return SceneDrawSubmission::PrecachePipelines(commands,m_RenderScene,outputFormat,depthFormat,
            layout.hdr,layout.supportsHdr,layout.shadows,layout.virtualTextures,layout.cameraDepth,batch,pending);
    }

    bool SceneRenderer::WarmStreamedPipelines(Ant::RHI::IRHICommandList& commands, std::uint64_t ticket,
        const Ant::Asset::ScenePipelineInputs& inputs, Ant::RHI::Format outputFormat, Ant::RHI::Format depthFormat)
    {
        using namespace Ant::Asset;
        auto& state = *m_State;
        if (!state.m_Device || !m_AssetManager)
            return true;

        const auto& lighting = state.m_LightingOptions;
        const auto& config = state.m_VirtualRenderingOptions;
        const bool supportsHdr = state.m_Device->SupportsHdrPostProcess();
        const bool hdr = supportsHdr && (inputs.m_bHasLights || !state.m_Lights.empty() || !state.m_Skies.empty() ||
            !state.m_LocalLights.empty() || !lighting.m_LocalLights.empty() || lighting.m_Environment ||
            (std::isfinite(lighting.m_ExposureEV) && lighting.m_ExposureEV != 0) ||
            (lighting.m_bEnableDiffuseGI && state.m_Device->SupportsSceneLightingCaches()));
        const bool shadows = lighting.m_bEnableDirect &&
            (state.m_Shadow.m_CastShadows || inputs.m_bCastsDirectionalShadows);
        const bool virtualRendering = state.m_Device->SupportsVirtualRendering();
        const bool virtualTextures = virtualRendering && config.m_bEnableVirtualTexture && config.m_TexturePoolPages != 0;
        const bool virtualMeshes = virtualRendering && config.m_bEnableVirtualGeometry && config.m_GeometryPoolPages != 0;
        const bool cameraDepth = NeedsCameraDepthPipelines(*state.m_Device, depthFormat, lighting, shadows);

        if (lighting.m_bEnableDiffuseGI && state.m_Device->SupportsSceneLightingCaches())
            state.m_DiffuseGI.PrepareSkinnedMeshes(ticket, inputs, *m_AssetManager,
                lighting.m_DiffuseGISkinProxyCell, virtualTextures);

        const auto materialFeatures = [&](AssetHandle handle) {
            MaterialPipelineFeatures result;
            const auto material = m_AssetManager->ResolveMaterial(handle);
            if (!material)
                return result;
            const auto& surface = material->GetSurfaceParameters();
            result.m_bDoubleSided = surface.m_bDoubleSided;
            result.m_bThinGlass = surface.m_bThinGlass;
            result.m_bExtendedSurface = Ant::RHI::RequiresExtendedSurface(surface);
            result.m_bAlphaMasked = surface.m_bAlphaMasked && !(surface.m_AlphaCutoff < 0.0f);
            for (const auto slot : MaterialTextureSlots)
            {
                const auto texture = material->GetLoadedTextureHandle(slot);
                const auto index = virtualTextures ? m_AssetManager->ResolveVirtualAsset(texture) : nullptr;
                const bool virtualTexture = index != nullptr;
                const auto sampled = virtualTexture ? m_AssetManager->ResolveVirtualTextureFallback(texture)
                    : m_AssetManager->ResolveTexture(texture);
                if (virtualTexture) state.Hint(index, sampled);
                const bool bound = static_cast<bool>(sampled);
                result.m_bTextured |= bound;
                result.m_bVirtualTexture |= bound && virtualTexture;
                if (slot == MaterialTextureSlot::Albedo)
                {
                    result.m_bAlbedo = bound;
                    result.m_bVirtualAlbedo = bound && virtualTexture;
                }
            }
            return result;
        };

        ScenePipelineVariants variants;
        // An added light or visible thin-glass mesh can change the output of existing primitives too.
        SceneDrawSubmission::CollectPipelineVariants(variants, m_RenderScene, shadows, virtualTextures, cameraDepth);
        const auto addPipelines = [&](MaterialPipelineFeatures material, bool skinned) {
            variants.AddSurface(material, skinned);
            if (shadows) variants.AddDepth(material, skinned, false);
            if (cameraDepth) variants.AddDepth(material, skinned, true);
        };
        for (const auto& input : inputs.m_Meshes)
        {
            const auto virtualGeometry = virtualMeshes ? m_AssetManager->ResolveVirtualAsset(input.m_Mesh) : nullptr;
            const auto mesh = virtualGeometry ? m_AssetManager->ResolveVirtualMeshFallback(input.m_Mesh)
                : m_AssetManager->ResolveStaticMesh(input.m_Mesh);
            if (!mesh)
                throw std::runtime_error("Streamed scene render mesh is unavailable for pipeline preparation");
            // Share the streamed mesh budget. A miss never holds up region
            // publication: normal first-use initialization remains available.
            auto& budget = state.m_StreamedUploadBudget;
            if (virtualGeometry && state.m_VirtualRendering && !state.m_bPrimedGeometry && budget.BeginOperation())
            {
                const auto start = std::chrono::steady_clock::now();
                const auto bytes = state.m_VirtualRendering->PrimeGeometry(virtualGeometry, budget.BytesRemaining());
                if (bytes)
                {
                    state.m_bPrimedGeometry = true;
                    budget.Record(bytes, std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - start).count());
                }
            }
            const bool skinned = mesh->GetSkeleton() != nullptr;
            const auto fallback = materialFeatures(input.m_Material);
            const auto& sections = mesh->GetSections();
            if (sections.empty())
            {
                addPipelines(fallback, skinned);
                continue;
            }
            for (std::size_t i = 0; i < sections.size(); ++i)
            {
                const auto features = input.m_bMaterialOverride || !sections[i].m_Material.IsValid() ? fallback
                    : materialFeatures(m_AssetManager->ResolveMeshSectionMaterial(input.m_Mesh, i));
                addPipelines(features, skinned);
            }
        }

        const bool canRenderHdr = supportsHdr && (hdr || variants.HasThinGlass());
        const auto descriptors = variants.Describe(outputFormat, depthFormat, hdr, canRenderHdr);
        return commands.PrecacheMeshPipelinesAsync(ticket, descriptors,
            canRenderHdr ? outputFormat : Ant::RHI::Format::Unknown);
    }

    void SceneRenderer::SetLightingOptions(const SceneLightingOptions& options)
    {
        m_State->m_LightingOptions = options;
    }
    void SceneRenderer::SetVirtualRenderingOptions(const VirtualRenderingOptions& options)
    {
        auto valid = options;
        valid.m_TexturePoolPages = std::min(options.m_TexturePoolPages, 16'384u);
        valid.m_GeometryPoolPages = std::min(options.m_GeometryPoolPages, 32'768u);
        valid.m_UploadBytesPerFrame = std::min<std::uint64_t>(options.m_UploadBytesPerFrame, 8 * 1024 * 1024);
        valid.m_PendingPageLimit = std::clamp(options.m_PendingPageLimit, 24u, 1024u);
        valid.m_GeometryPixelError = std::isfinite(options.m_GeometryPixelError)
            ? std::max(0.0f, options.m_GeometryPixelError) : 2.0f;
        if (m_State->m_VirtualRenderingOptions != valid)
        {
            m_State->m_VirtualRenderingOptions = valid;
            m_State->m_VirtualRendering.Reset();
            m_State->m_Cursor = {};
        }
    }

    const VirtualRenderingStats& SceneRenderer::GetVirtualRenderingStats() const noexcept
    {
        static const VirtualRenderingStats empty;
        return m_State->m_VirtualRendering ? m_State->m_VirtualRendering->Stats() : empty;
    }
    void SceneRenderer::SetEditorHiddenActors(std::span<const ActorHandle> actors)
    {
        if (std::ranges::equal(actors,m_EditorHidden)) return;
        std::vector<ActorHandle> next(actors.begin(),actors.end());
        std::ranges::sort(next,ActorOrder);
        next.erase(std::unique(next.begin(),next.end()),next.end());
        std::ranges::set_symmetric_difference(m_EditorHidden,next,std::back_inserter(m_PendingViewActors),ActorOrder);
        m_EditorHidden.swap(next);
    }

    void SceneRenderer::SetLightPreview(Ant::SharedPtr<const SceneLightPreview> preview)
    {
        m_State->m_LightPreview=std::move(preview);
    }

    void SceneRenderer::SetTransformPreview(std::span<const SceneTransformPreview> transforms)
    {
        if (transforms.empty() && m_PreviewTransforms.empty()) return;
        std::vector<SceneTransformPreview> next(transforms.begin(),transforms.end());
        std::ranges::sort(next,ActorOrder,&SceneTransformPreview::m_Actor);
        // Only actors entering, leaving or changing the preview need to be
        // republished. World change journals remain authored-data-only.
        auto current=m_PreviewTransforms.begin();
        for (const auto& item:next)
        {
            while (current!=m_PreviewTransforms.end() && ActorOrder(current->m_Actor,item.m_Actor))
                m_PendingViewActors.push_back((current++)->m_Actor);
            const bool matched=current!=m_PreviewTransforms.end() && item.m_Actor==current->m_Actor;
            if (!matched || !item.m_Transform.IsNearlyEqual(current->m_Transform,0.0))
                m_PendingViewActors.push_back(item.m_Actor);
            if (matched) ++current;
        }
        while (current!=m_PreviewTransforms.end())
            m_PendingViewActors.push_back((current++)->m_Actor);
        m_PreviewTransforms.swap(next);
    }

    void SceneRenderer::SetSelectedActor(ActorHandle actor, std::span<const ActorHandle> others,
                                         bool outline)
    {
        m_State->m_Selected = actor;
        m_State->m_bOutline = outline && actor.IsValid();
        auto& additional=m_State->m_AlsoSelected;
        if (!actor.IsValid() || others.empty()) additional.clear();
        else if (!std::ranges::equal(additional,others))
        {
            additional.assign(others.begin(),others.end());
            std::ranges::sort(additional,ActorOrder);
        }
    }
    void SceneRenderer::QueryVisibility(const Matrix4x4& vp, VisiblePrimitiveList& list) const
    {
        CullRenderScene(m_RenderScene, vp, true, list);
    }

    bool SceneRenderer::HasCamera() const noexcept
    {
        return m_bHasCamera;
    }
    const RenderCamera* SceneRenderer::GetCamera() const noexcept
    {
        return m_bHasCamera ? &m_Camera : nullptr;
    }
    std::size_t SceneRenderer::GetStaticMeshDrawCount() const noexcept
    {
        return m_RenderScene.GetPrimitiveCount();
    }
    const SceneRenderStats& SceneRenderer::GetLastRenderStats() const noexcept
    {
        return m_State->m_LastSubmission ? m_State->m_LastSubmission->m_Stats : m_LastRenderStats;
    }

    Ant::SharedPtr<SceneDrawSubmission> SceneRenderer::PrepareView(
        const SceneBasePassGraphDesc* desc, bool withShadow, const VirtualSceneFrame* virtualResources,
        std::uint32_t shadowUpdatesAvailable, const RenderGraphBuilder* trace) const
    {
        auto& state = *m_State;
        auto& last = state.m_LastSubmission;
        // Graph callbacks retain their own immutable packet data. Reuse its
        // storage only after every older graph has released it.
        if (!last || !last.IsUnique())
            last = Ant::MakeShared<SceneDrawSubmission>();
        const bool overrideView = desc && desc->m_ViewOverride;
        auto camera = overrideView ? *desc->m_ViewOverride : m_Camera;
        if (desc && desc->m_Viewport.m_Width > 0 && desc->m_Viewport.m_Height > 0)
        {
            camera.m_ViewportWidth = desc->m_Viewport.m_Width;
            camera.m_ViewportHeight = desc->m_Viewport.m_Height;
        }
        const auto previousOrigin =
            overrideView
                ? desc->m_PreviousViewOrigin.value_or(camera.m_WorldTransform.GetLocation())
                : m_State->m_PreviousOrigin;
        auto light = m_ForwardLightUniformData;
        const auto& options = state.m_LightingOptions;
        if (options.m_Daylight)
        {
            const auto& daylight = *options.m_Daylight;
            if (!std::isfinite(daylight.m_EmissiveScale) || daylight.m_EmissiveScale < 0 ||
                daylight.m_EmissiveScale > 128)
                throw std::runtime_error("EmissiveScale must be finite and within [0, 128]");
            light.m_EmissiveScale = daylight.m_EmissiveScale;
            if (!daylight.m_bUseSceneLights && !state.m_Lights.empty())
            {
                light.m_Direction = daylight.m_ToSun;
                light.m_Color = daylight.m_SunColor;
                light.m_Intensity = daylight.m_SunIntensity;
            }
            if (!daylight.m_bUseSceneLights && !state.m_Skies.empty())
            {
                light.m_SkyColor = daylight.m_SkyColor;
                light.m_GroundColor = daylight.m_GroundColor;
                light.m_AmbientIntensity = daylight.m_SkyIntensity;
            }
        }
        // Resolve the same primary sun and sky as the scene synchronizer.
        // A mixer preview uses authored lights, even under a daylight preset.
        const auto* mix=state.m_LightPreview.Get();
        if(mix && !state.m_Lights.empty())
            if(const auto* row=mix->Find(state.m_Lights.begin()->first))
            {
                light.m_Direction=m_ForwardLightUniformData.m_Direction;
                light.m_Color=row->m_Color;
                light.m_Intensity=row->m_Intensity;
            }
        if(mix && !state.m_Skies.empty())
            if(const auto* row=mix->Find(state.m_Skies.begin()->first))
            {
                light.m_SkyColor=row->m_Color;
                light.m_GroundColor=m_ForwardLightUniformData.m_GroundColor;
                light.m_AmbientIntensity=row->m_Intensity;
            }
        auto environment = options.m_Environment;
        if (!environment && !state.m_Skies.empty() && m_AssetManager)
        {
            const auto handle = state.m_Skies.begin()->second.m_Environment;
            if (handle.IsValid())
                environment = m_AssetManager->ResolveTexture(handle);
        }
        if (state.m_EnvironmentSource != environment)
        {
            Ant::SharedPtr<const SceneEnvironmentTexture> uploaded;
            if (environment && state.m_Device)
            {
                auto texture = UploadSampledTexture(*state.m_Device, *environment, "SceneEnvironment");
                if (!texture)
                    throw std::runtime_error("could not upload the scene environment texture");
                uploaded = Ant::MakeShared<SceneEnvironmentTexture>(std::move(texture));
            }
            state.m_EnvironmentSource = environment;
            state.m_EnvironmentTexture = std::move(uploaded);
        }
        const bool hasEnvironment = options.m_bEnableEnvironment && state.m_EnvironmentTexture;
        const bool photographedSky = hasEnvironment && environment &&
            environment->GetFormat() == Ant::Asset::TexturePixelFormat::R16G16B16A16Float;
        if (photographedSky && options.m_ReflectionBox[3] > 0)
        {
            const auto& box = options.m_ReflectionBox;
            const auto width = environment->GetWidth(), height = environment->GetHeight();
            const auto layer = options.m_Daylight ? options.m_Daylight->m_ReflectionLayer : 0u;
            if (!width || width % 2 || height % (width/2) || height / (width/2) <= layer ||
                box[4] <= 0 || box[5] <= 0)
                throw std::runtime_error("ReflectionBox requires stacked 2:1 HDR panels and a valid ReflectionLayer");
            const auto center = Vector3(box[0], box[1], box[2]) - camera.m_WorldTransform.GetLocation();
            light.m_ReflectionCenterAndLayer = {static_cast<float>(center.X()), static_cast<float>(center.Y()),
                static_cast<float>(center.Z()), static_cast<float>(layer)};
            light.m_ReflectionExtentAndCount = {box[3], box[4], box[5], static_cast<float>(height / (width/2))};
            const auto rows = height / (width / 2);
            const auto interiorPanels = options.m_InteriorReflectionBoxes[2][3] > 0 ? 2u :
                (options.m_InteriorReflectionBoxes[0][3] > 0 ? 1u : 0u);
            const auto [nx, ny] = options.m_ReflectionGridSize;
            if ((nx || ny) && layer)
            {
                // The first three panels are sky and full-size exterior captures.
                // Each new half-height row has the two time-of-day columns.
                if (!nx || !ny || nx > 64 || ny > 64 || nx * ny > 64 || layer > 2 || width % 4 ||
                    rows < 3 + (nx * ny + 1) / 2 + interiorPanels)
                    throw std::runtime_error("ReflectionGrid does not fit the two-preset reflection atlas");
                light.m_ReflectionGrid = {nx, ny, 6u, layer - 1};
            }
            for (std::size_t i = 0; i < options.m_InteriorReflectionBoxes.size(); ++i)
            {
                const auto& interior = options.m_InteriorReflectionBoxes[i];
                if (interior[3] <= 0 || !layer) continue;
                if (rows < 3 + interiorPanels || layer > 2 || width % 4 || interior[4] <= 0 || interior[5] <= 0)
                    throw std::runtime_error("InteriorReflectionBoxes requires two preset columns in a separate atlas panel");
                const auto p = Vector3(interior[0], interior[1], interior[2]) - camera.m_WorldTransform.GetLocation();
                light.m_InteriorCenters[i] = {static_cast<float>(p.X()), static_cast<float>(p.Y()),
                    static_cast<float>(p.Z()), static_cast<float>(layer - 1)};
                light.m_InteriorExtents[i] = {interior[3], interior[4], interior[5],
                    static_cast<float>((rows - interiorPanels) * 2 + i)};
            }
        }
        light.m_bDiffuseGISkyVisibility = photographedSky && options.m_bEnableDiffuseGI &&
            options.m_bEnableDiffuseGISkyVisibility;
        if (hasEnvironment && state.m_Skies.empty())
            light.m_AmbientIntensity = 1.0f;
        light.m_bUseUnlitFallback = state.m_Lights.empty() && state.m_Skies.empty() &&
            state.m_LocalLights.empty() && options.m_LocalLights.empty() && !environment;
        if (!options.m_bEnableEnvironment)
            light.m_AmbientIntensity = 0;
        auto& localLights = state.m_WorldLocalLights;
        localLights.clear();
        SceneLocalLightStats localLightStats;
        std::uint64_t membershipDigest = 14695981039346656037ull;
        const auto hashIdentity = [&](std::uint64_t value) {
            membershipDigest = (membershipDigest ^ value) * 1099511628211ull;
        };
        const auto appendLight = [&](LocalLight local) {
            if (options.m_Daylight)
                local.m_Intensity *= options.m_Daylight->m_LocalLightScale;
            if (!(std::isfinite(local.m_Range) && local.m_Range > 0 &&
                std::isfinite(local.m_Intensity) && local.m_Intensity > 0 &&
                std::isfinite(local.m_SourceLength) && local.m_SourceLength >= 0 && local.m_SourceLength <= 2*local.m_Range &&
                std::isfinite(local.m_SourceRollRadians) &&
                std::isfinite(local.m_SourceRadius) && local.m_SourceRadius >= 0 && local.m_SourceRadius <= .5f &&
                std::isfinite(local.m_Position.LengthSquared()) &&
                std::isfinite(local.m_Color.R()) && local.m_Color.R() >= 0 &&
                std::isfinite(local.m_Color.G()) && local.m_Color.G() >= 0 &&
                std::isfinite(local.m_Color.B()) && local.m_Color.B() >= 0 &&
                (!local.m_bSpot || (std::isfinite(local.m_Direction.LengthSquared()) &&
                    !local.m_Direction.IsNearlyZero() && std::isfinite(local.m_InnerConeCosine) &&
                    std::isfinite(local.m_OuterConeCosine)))))
                return false;
            localLights.push_back(local);
            return true;
        };
        // World components already have a stable key order. Explicit view lights keep their input order.
        for (const auto& [key, proxy] : state.m_LocalLights)
        {
            auto value=proxy.m_Light;
            if(mix)
                if(const auto* row=mix->Find(key))
                {
                    value.m_Color=row->m_Color;
                    value.m_Intensity=row->m_Intensity;
                    value.m_Range=row->m_Range;
                }
            if (!appendLight(value))
                continue;
            ++localLightStats.m_ActiveAuthored;
            hashIdentity(1);
            hashIdentity(key.m_Actor.m_Index);
            hashIdentity(key.m_Actor.m_Generation);
            hashIdentity(key.m_Component.m_Index);
            hashIdentity(key.m_Component.m_Generation);
        }
        for (std::size_t index = 0; index < options.m_LocalLights.size(); ++index)
        {
            if (!appendLight(options.m_LocalLights[index]))
                continue;
            ++localLightStats.m_ActiveOptions;
            hashIdentity(2);
            hashIdentity(index);
        }
        if (localLights.empty())
        {
            state.m_LocalLightBuffer.Reset();
            state.m_PackedLocalLights.clear();
        }
        if (!options.m_bEnableDirect)
        {
            light.m_bEnabled = false;
            localLights.clear();
        }
        Ant::SharedPtr<const SceneLocalLightBuffer> localLightBuffer;
        if (state.m_Device && !localLights.empty())
        {
            constexpr std::uint64_t maxLightRecords = (std::uint64_t{1} << 32) / sizeof(PackedLocalLight);
            if (localLights.size() > maxLightRecords)
                throw std::length_error("scene local lights exceed the raw buffer address range");
            const auto viewOrigin = camera.m_WorldTransform.GetLocation();
            auto origin = state.m_LocalLightBufferOrigin;
            // Rebase only after substantial travel, keeping nearby positions precise through normal camera motion.
            constexpr double rebaseDistance = 64.0;
            const bool rebase = !state.m_LocalLightBuffer ||
                (viewOrigin - origin).LengthSquared() > rebaseDistance * rebaseDistance;
            if (rebase)
                origin = viewOrigin;
            auto& packed = state.m_PackedLocalLightScratch;
            packed.clear();
            packed.reserve(localLights.size());
            for (const auto& local : localLights)
                packed.push_back(PackLocalLight(local, origin));
            const auto bytes = packed.size() * sizeof(PackedLocalLight);
            if (rebase || packed.size() != state.m_PackedLocalLights.size() ||
                std::memcmp(packed.data(), state.m_PackedLocalLights.data(), bytes) != 0)
            {
                Ant::RHI::BufferInitialData initial{packed.data(), bytes};
                auto payload = Ant::MakeShared<SceneLocalLightBuffer>();
                std::vector<std::byte> gridBuffer;
                if (const auto grid = BuildLocalLightGrid(packed))
                {
                    gridBuffer.resize(bytes + grid->m_Bytes);
                    std::memcpy(gridBuffer.data(), packed.data(), bytes);
                    std::memcpy(gridBuffer.data() + bytes, grid->m_Masks.data(), grid->m_Bytes);
                    initial = {gridBuffer.data(), gridBuffer.size()};
                    payload->m_bHasGrid = true;
                    payload->m_GridOriginAndInverseCellSize = {grid->m_Origin[0], grid->m_Origin[1],
                        grid->m_InverseCellSize[0], grid->m_InverseCellSize[1]};
                    payload->m_GridDepthAndDimensions = {grid->m_Origin[2], grid->m_InverseCellSize[2],
                        static_cast<float>(grid->m_Dimension), grid->m_bHeightSlices ? 1.f : 0.f};
                }
                payload->m_Buffer = state.m_Device->CreateBuffer(
                    {initial.m_SizeInBytes, Ant::RHI::BufferUsage::Storage, "Scene.LocalLights"}, &initial);
                if (!payload->m_Buffer)
                    throw std::runtime_error("could not upload scene local lights");
                state.m_LocalLightBuffer = std::move(payload);
                state.m_LocalLightBufferOrigin = origin;
                state.m_PackedLocalLights.swap(packed);
                localLightStats.m_DirectBufferUploadBytes = initial.m_SizeInBytes;
            }
            localLightBuffer = state.m_LocalLightBuffer;
            light.m_BufferedLocalLightCount = static_cast<std::uint32_t>(localLights.size());
            light.m_bHasLocalLightGrid = options.m_bEnableLocalLightGrid && localLightBuffer->m_bHasGrid;
            light.m_LocalLightGridOriginAndInverseCellSize = localLightBuffer->m_GridOriginAndInverseCellSize;
            light.m_LocalLightGridDepthAndDimensions = localLightBuffer->m_GridDepthAndDimensions;
            light.m_LocalLightBufferOrigin = origin - viewOrigin;
            localLightStats.m_DirectSubmitted = localLights.size();
            localLightStats.m_DirectMembershipDigest = membershipDigest;
        }
        auto* lightingDevice = withShadow && state.m_Device && state.m_Device->SupportsSceneLightingCaches()
            ? state.m_Device : nullptr;
        last->Prepare(m_RenderScene, camera, overrideView || m_bHasCamera, previousOrigin,
                      state.m_Selected, state.m_AlsoSelected, light, localLights,
                      withShadow ? state.m_Shadow : Ant::Scene::DirectionalShadowSettings{},
                      state.m_Visible, lightingDevice, &state.m_DiffuseGI, &state.m_VirtualShadowMap,
                      state.m_LocalShadowCache, UseWindShadowRanges(), options,
                      virtualResources, shadowUpdatesAvailable, desc ? desc->m_FrameNumber : 0,
                      desc ? desc->m_WorldTimeSeconds : 0,
                      hasEnvironment ? environment.Get() : nullptr, trace);
        last->SetLocalLightBuffer(std::move(localLightBuffer), localLightStats);
        const float exposure = std::isfinite(options.m_ExposureEV)
            ? std::clamp(options.m_ExposureEV, -16.0f, 16.0f) : 0.0f;
        // Legacy unlit material values already represent the display color.
        const bool occlusionView = state.m_DebugView == LightingDebugView::AmbientOcclusion ||
            state.m_DebugView == LightingDebugView::ContactShadows;
        const float bounce = options.m_bEnableDiffuseGI && state.m_DebugView == LightingDebugView::Lit &&
            std::isfinite(options.m_ScreenDiffuseStrength) ? std::clamp(options.m_ScreenDiffuseStrength, 0.f, 1.f) : 0.f;
        if (lightingDevice && overrideView && state.m_bOutline && desc->m_ColorTarget.IsValid() &&
            desc->m_DepthAttachment.m_bEnabled && state.m_DebugView==LightingDebugView::Lit)
            last->EnableSelectionOutline(*lightingDevice,state.m_OutlinePipelines);
        if(lightingDevice && overrideView && desc->m_GridPixelScale>0 && desc->m_ColorTarget.IsValid() &&
           desc->m_DepthAttachment.m_bEnabled && state.m_DebugView==LightingDebugView::Lit)
        {
            if(!state.m_EditorGrid) state.m_EditorGrid=Ant::MakeShared<EditorGridPipeline>(*lightingDevice);
            last->EnableEditorGrid(state.m_EditorGrid);
        }
        const bool requiresHdr = options.m_bPhotographicCamera || occlusionView || !light.m_bUseUnlitFallback || exposure != 0 || last->HasThinGlass() ||
            (lightingDevice && options.m_bEnableDiffuseGI);
        const bool measureFoliage = state.m_DebugView==LightingDebugView::FoliageCoverage ||
                                    state.m_DebugView==LightingDebugView::FoliageOverdraw;
        const bool hdr = !measureFoliage && requiresHdr && desc && desc->m_Viewport.m_Width >= 1 &&
            desc->m_Viewport.m_Height >= 1 && state.m_Device && state.m_Device->SupportsHdrPostProcess();
        if (hdr && lightingDevice && desc->m_DepthAttachment.m_bEnabled &&
            state.m_DebugView != LightingDebugView::ShadowMap && state.m_DebugView != LightingDebugView::Normals &&
            state.m_DebugView != LightingDebugView::Selection)
        {
            const float radius = options.m_bEnableAmbientOcclusion && std::isfinite(options.m_AmbientOcclusionRadius) &&
                std::isfinite(options.m_AmbientOcclusionStrength) && options.m_AmbientOcclusionStrength > 0.0f
                ? std::clamp(options.m_AmbientOcclusionRadius, 0.0f, 4.0f) : 0.0f;
            const float contact = light.m_bEnabled && state.m_Shadow.m_CastShadows && options.m_bEnableDirect &&
                std::isfinite(options.m_SunContactShadowLength)
                ? std::clamp(options.m_SunContactShadowLength, 0.0f, 1.0f) : 0.0f;
            if (radius > 0 || contact > 0 || bounce > 0)
            {
                if (!state.m_ScreenOcclusion)
                    state.m_ScreenOcclusion = Ant::MakeShared<ScreenOcclusionPipeline>(*lightingDevice);
                last->SetScreenOcclusion(state.m_ScreenOcclusion, radius,
                    std::clamp(options.m_AmbientOcclusionStrength, 0.0f, 3.0f), contact, bounce);
            }
        }
        last->SetOutput(hasEnvironment ? state.m_EnvironmentTexture : nullptr, hdr, exposure,
            options.m_Daylight ? &*options.m_Daylight : nullptr);
        if (lightingDevice && hdr && state.m_DebugView == LightingDebugView::Lit && desc->m_DepthAttachment.m_bEnabled &&
            (options.m_bPhotographicCamera || bounce > 0 || options.m_bScreenReflections || (options.m_bTemporalAA && desc->m_bSpatialAntialiasing)))
            last->SetRadiance(state.m_RadianceCache.Prepare(*lightingDevice, camera, light, *desc,
                options.m_bTemporalAA && desc->m_bSpatialAntialiasing, options.m_bScreenReflections, exposure, options));
        const bool analyticSky = options.m_Daylight && options.m_bEnableEnvironment && !state.m_Skies.empty();
        if (lightingDevice && hdr && (photographedSky || analyticSky) && state.m_DebugView == LightingDebugView::Lit)
        {
            auto& sky = photographedSky ? state.m_PhotographedSky : state.m_DaylightSky;
            if (!sky)
                sky = Ant::MakeShared<DaylightSky>(*lightingDevice, photographedSky);
            auto skySettings = options.m_Daylight.value_or(DaylightSettings{});
            if (skySettings.m_bUseSceneLights)
            {
                skySettings.m_ToSun = light.m_Direction;
                skySettings.m_SunColor = light.m_Color;
                skySettings.m_SunIntensity = state.m_Lights.empty() ? 0.f : light.m_Intensity;
                skySettings.m_SkyColor = light.m_SkyColor;
                skySettings.m_GroundColor = light.m_GroundColor;
                skySettings.m_SkyIntensity = light.m_AmbientIntensity;
            }
            last->SetDaylightSky(sky, skySettings);
        }
        if (withShadow && m_State->m_DebugView == LightingDebugView::ShadowMap)
        {
            if (!m_State->m_ShadowPreviewMesh)
            {
                const Ant::Math::Vector3 normal(0, 0, -1);
                Ant::Asset::StaticMeshAsset triangle({{{-1, -1, .5}, {0, 1}, normal},
                                                      {{-1, 3, .5}, {0, -1}, normal},
                                                      {{3, -1, .5}, {2, 1}, normal}},
                                                     {0, 1, 2});
                auto uploaded = Ant::MakeShared<StaticMeshRenderResource>();
                if (!m_State->m_Device ||
                    !uploaded->Init(*m_State->m_Device, triangle, "ShadowPreviewTriangle"))
                    throw std::runtime_error("could not upload the shadow preview triangle");
                m_State->m_ShadowPreviewMesh = std::move(uploaded);
            }
            last->DisplayShadowMap(m_State->m_ShadowPreviewMesh);
        }
        return last;
    }

    void SceneRenderer::Draw(Ant::RHI::IRHIGraphicsEncoder& encoder) const
    {
        auto packets = PrepareView(nullptr, false);
        packets->DrawDirect(encoder);
    }

    void SceneRenderer::AddBasePass(RenderGraphBuilder& graph,
                                    const SceneBasePassGraphDesc& desc) const
    {
        auto& state = *m_State;
        auto prepareVirtual = graph.Trace("Prepare.VirtualFeedback");
        const auto& options = state.m_VirtualRenderingOptions;
        std::shared_ptr<VirtualSceneFrame> virtualView;
        if (state.m_Device && state.m_Device->SupportsVirtualRendering() &&
            (options.m_bEnableVirtualTexture || options.m_bEnableVirtualGeometry) &&
            m_RenderScene.GetVirtualPayloadBytes() != 0)
        {
            if (!state.m_VirtualRendering)
                state.m_VirtualRendering = Ant::MakeUnique<VirtualSceneRendering>(*state.m_Device, options);
            virtualView = state.m_VirtualRendering->BeginParallelView();
        }
        if (desc.m_FrameNumber == 0 || desc.m_FrameNumber != state.m_VirtualShadowBudgetFrame)
        {
            state.m_VirtualShadowBudgetFrame = desc.m_FrameNumber;
            state.m_VirtualShadowScheduledUpdates = 0;
        }
        const auto configuredLimit = state.m_LightingOptions.m_VirtualShadowUpdatesPerFrame;
        const auto updateLimit = configuredLimit == 0 ? 256u : std::min(configuredLimit, 256u);
        const auto shadowUpdatesAvailable = configuredLimit == 0 ? updateLimit :
            updateLimit - std::min(updateLimit, state.m_VirtualShadowScheduledUpdates);
        prepareVirtual.End();
        auto prepareView = graph.Trace("Prepare.View");
        auto packets = PrepareView(&desc, true, virtualView.get(),
            shadowUpdatesAvailable, &graph);
        if (configuredLimit != 0)
            state.m_VirtualShadowScheduledUpdates += packets->m_Stats.m_VirtualShadow.m_ScheduledPages;
        prepareView.End();
        if (UseRasterRanges() && state.m_DebugView != LightingDebugView::ShadowMap)
        {
            auto ranges = graph.Trace("Prepare.RasterRanges");
            packets->TrimRasterRanges(m_RenderScene, state.m_Visible);
        }
        if (virtualView)
        {
            auto select = graph.Trace("Prepare.VirtualDraws");
            virtualView->ResolveFeedback();
            packets->SetVirtualRendering(std::move(virtualView), UseRasterRanges());
            // Spend a small amount of idle upload capacity on already-resolved
            // materials before a turn. Weak hints cannot pin a cancelled lease.
            const auto start = std::chrono::steady_clock::now();
            unsigned created = 0;
            auto& hints = state.m_TableHints;
            while (!hints.empty() && created < 3)
            {
                auto hint = hints.extract(hints.begin());
                const auto& [index, srgb] = hint.mapped();
                if (state.m_VirtualRendering->PrimeTexture(index.Lock(), srgb))
                {
                    ++created;
                    if (std::chrono::steady_clock::now() - start >= std::chrono::microseconds(320)) break;
                }
            }
        }
        if (state.m_Device && state.m_Device->SupportsSurfaceLighting() && desc.m_DepthAttachment.m_bEnabled &&
            UseSurfaceLighting())
            packets->PrepareSurfaceLighting(*state.m_Device, state.m_SurfaceCache, desc.m_Viewport);
        if(desc.m_ReuseStationaryDepth && state.m_Device && state.m_DebugView==LightingDebugView::Lit)
            packets->PrepareStationaryDepth(*state.m_Device,state.m_StationaryDepth,
                {state.m_Cursor.m_World,state.m_Cursor.m_Epoch,state.m_Cursor.m_Sequence,
                 state.m_ShadowAssetRevision,state.m_BindingEpoch},desc.m_FrameNumber);
        auto passes = graph.Trace("Prepare.DeclarePasses");
        packets->AddPasses(graph, desc, packets);
    }
} // namespace Ant::Render
