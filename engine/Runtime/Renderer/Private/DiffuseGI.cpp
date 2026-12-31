#include "DiffuseGI.h"
#include "DiffuseGIProbeSchedule.h"

#include "MaterialRenderResource.h"
#include "MaterialAsset.h"
#include "RenderAssetResolver.h"
#include "Math/Float16.h"
#include "MeshShaderLayout.h"
#include "RHIProgrammable.h"
#include "ShaderArtifact.h"
#include "SkinGITrace.h"
#include "StaticMeshAsset.h"
#include "TextureAsset.h"
#include "VirtualAsset.h"

#include <algorithm>
#include <atomic>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <future>
#include <functional>
#include <limits>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <system_error>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#endif

namespace Ant::Render
{
    using namespace Ant::Math;
    using namespace Ant::RHI;

    class DiffuseGIRefitWorkers final
    {
    public:
        DiffuseGIRefitWorkers()
        {
            const auto threads = std::thread::hardware_concurrency();
            // The calling render thread participates. Leave headroom for the
            // game, command recording and driver, also on SMT machines.
            const auto participants = std::min(8u, std::max(std::min(threads, 4u), threads / 2));
            const auto helpers = participants > 0 ? participants - 1 : 0u;
            m_Threads.reserve(helpers);
            for (unsigned i = 0; i < helpers; ++i)
            {
                try { m_Threads.emplace_back([this](std::stop_token stop) { Worker(stop); }); }
                catch (const std::system_error&) { break; }
            }
        }

        // Replacing a large skinned region releases millions of CPU-side elements.
        // No RHI resource, frame pointer or borrowed primitive crosses this boundary.
        // Allow only one outstanding job, with synchronous disposal as backpressure.
        template<class Layout>
        void Retire(Layout&& layout)
        {
            if (m_Retiring.valid() && m_Retiring.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
                return;
            try
            {
                m_Retiring = std::async(std::launch::async, [value = std::move(layout)]() mutable {
                    auto owner = std::move(value); // destruction here, even if future retains callable
                });
            }
            catch (const std::system_error&) {} // The local closure owns the disposal on failure.
        }

        template<class Function>
        void Run(std::size_t count, Function& work)
        {
            if (m_Threads.empty() || count <= 1)
            {
                for (std::size_t i = 0; i < count; ++i) work(i);
                return;
            }
            std::unique_lock lock(m_Mutex);
            m_Work = [](void* context, std::size_t chunk) noexcept { (*static_cast<Function*>(context))(chunk); };
            m_Context = &work;
            m_Count = count;
            m_Next = 0;
            m_Finished = 0;
            m_Start.notify_all();
            DrainBatch(lock);
            // Retire the borrowed callback once its work is complete, even if a helper never woke up.
            m_Finish.wait(lock, [this] { return m_Finished == m_Count; });
        }

    private:
        void DrainBatch(std::unique_lock<std::mutex>& lock) noexcept
        {
            while (m_Next < m_Count)
            {
                // Keep adjacent subtrees on one core when possible. Shrink
                // each reservation to one at the tail to avoid stragglers.
                const auto first = m_Next;
                const auto count = std::clamp<std::size_t>((m_Count - first) / ((m_Threads.size() + 1) * 4), 1, 8);
                m_Next += count;
                const auto work = m_Work;
                auto* context = m_Context;
                lock.unlock();
                for (auto i = first; i < first + count; ++i)
                    work(context, i);
                lock.lock();
                m_Finished += count;
                if (m_Finished == m_Count) m_Finish.notify_one();
            }
        }

        void Worker(std::stop_token stop)
        {
            std::unique_lock lock(m_Mutex);
            while (m_Start.wait(lock, stop, [this] { return m_Next < m_Count; })) DrainBatch(lock);
        }

        std::mutex m_Mutex;
        std::condition_variable_any m_Start;
        std::condition_variable m_Finish;
        std::size_t m_Count = 0, m_Next = 0, m_Finished = 0;
        void (*m_Work)(void*, std::size_t) noexcept = nullptr;
        void* m_Context = nullptr;
        std::future<void> m_Retiring;
        std::vector<std::jthread> m_Threads;
    };

    namespace
    {
        constexpr std::uint64_t HashSeed = 14695981039346656037ull;
        constexpr std::uint32_t MaxLeafTriangles = 4;
        constexpr std::uint32_t NoAlphaMask = std::numeric_limits<std::uint32_t>::max();

        struct alignas(16) TraceTriangle
        {
            float m_A[3];
            std::uint32_t m_DoubleSided;
            float m_Edge1[3];
            float m_AlbedoR;
            float m_Edge2[3];
            float m_AlbedoG;
            float m_Normal[3];
            float m_AlbedoB;
            float m_Emissive[3];
            std::uint32_t m_AlphaMask = NoAlphaMask;
        };
        static_assert(sizeof(TraceTriangle) == 80);

        struct alignas(16) TraceNode
        {
            float m_Min[3];
            std::uint32_t m_FirstTriangle = 0;
            float m_Max[3];
            std::uint32_t m_CountAndEscape = 0;
        };
        static_assert(sizeof(TraceNode) == 32);

        struct alignas(16) TraceAlphaMask
        {
            float m_UvAndEdgeU[4];
            float m_EdgeV[2];
            float m_BaseAlpha, m_Cutoff;
            std::uint32_t m_Offset, m_Width, m_Height, m_Reserved = 0;
        };
        static_assert(sizeof(TraceAlphaMask) == 48);

        struct TraceOpacityData
        {
            std::vector<TraceAlphaMask> m_Masks;
            std::vector<std::uint8_t> m_Texels;
            std::unordered_map<const MaterialTraceAlpha*, std::uint32_t> m_TextureOffsets;

            std::uint32_t Add(const MaterialTraceAlpha& texture, Vector2 a, Vector2 b, Vector2 c,
                              float baseAlpha, float cutoff)
            {
                if (m_Texels.size() + texture.GetTexels().size() > std::numeric_limits<std::uint32_t>::max() ||
                    m_Masks.size() >= std::numeric_limits<std::uint32_t>::max() / sizeof(TraceAlphaMask))
                    throw std::runtime_error("diffuse GI alpha textures exceed the trace buffer address range");
                auto [found, added] = m_TextureOffsets.try_emplace(&texture, static_cast<std::uint32_t>(m_Texels.size()));
                if (added)
                    m_Texels.insert(m_Texels.end(), texture.GetTexels().begin(), texture.GetTexels().end());
                const auto index = static_cast<std::uint32_t>(m_Masks.size());
                m_Masks.push_back({{static_cast<float>(a.X()), static_cast<float>(a.Y()),
                    static_cast<float>(b.X() - a.X()), static_cast<float>(b.Y() - a.Y())},
                    {static_cast<float>(c.X() - a.X()), static_cast<float>(c.Y() - a.Y())},
                    baseAlpha, cutoff, found->second, texture.m_Width, texture.m_Height});
                return index;
            }

            std::vector<std::uint8_t> Pack()
            {
                const auto texelOffset = m_Masks.size() * sizeof(TraceAlphaMask);
                const auto total = texelOffset + m_Texels.size();
                if (total > std::numeric_limits<std::uint32_t>::max() - 3)
                    throw std::runtime_error("diffuse GI alpha textures exceed the trace buffer address range");
                // Raw SRVs require four-byte alignment and remain valid with no masked geometry.
                const auto padded = std::max<std::size_t>(4, (total + 3) & ~std::size_t{3});
                std::vector<std::uint8_t> packed(padded);
                if (m_Masks.empty())
                    return packed;
                for (auto& mask : m_Masks)
                    mask.m_Offset += static_cast<std::uint32_t>(texelOffset);
                std::memcpy(packed.data(), m_Masks.data(), texelOffset);
                std::memcpy(packed.data() + texelOffset, m_Texels.data(), m_Texels.size());
                return packed;
            }
        };

        struct TraceBounds
        {
            static constexpr double Infinity = std::numeric_limits<double>::infinity();
            Vector3 m_Min{Infinity, Infinity, Infinity};
            Vector3 m_Max{-Infinity, -Infinity, -Infinity};

            void Include(Vector3 p) noexcept
            {
                m_Min = {std::min(m_Min.X(), p.X()), std::min(m_Min.Y(), p.Y()), std::min(m_Min.Z(), p.Z())};
                m_Max = {std::max(m_Max.X(), p.X()), std::max(m_Max.Y(), p.Y()), std::max(m_Max.Z(), p.Z())};
            }

            void Include(const TraceBounds& b) noexcept
            {
                Include(b.m_Min);
                Include(b.m_Max);
            }
        };

        struct BuildTriangle
        {
            TraceTriangle m_Trace;
            TraceBounds m_Bounds;
            Vector3 m_Centroid;
        };

        struct TraceSurface
        {
            MaterialBinding m_Binding;
            LinearColor m_Color;
            const MaterialTraceAlpha* m_Alpha = nullptr;
            const MaterialRenderResource* m_Source = nullptr;
        };

        std::optional<TraceSurface> ReadTraceSurface(const RenderPrimitive& primitive, const MaterialRenderResource* material)
        {
            const auto binding = material ? material->GetBinding() : MaterialBinding{};
            const auto color = material ? material->GetDiffuseTraceColor() : primitive.m_MaterialBaseColor;
            if (binding.m_bThinGlass || (binding.m_AlphaCutoff >= 0 && color.A() < binding.m_AlphaCutoff))
                return {};
            const auto* alpha = material ? &material->GetTraceAlpha() : nullptr;
            return TraceSurface{binding, color, alpha && !alpha->GetTexels().empty() ? alpha : nullptr, material};
        }

        void WriteTraceSurfaceData(TraceTriangle& target, const TraceSurface& surface)
        {
            const auto& binding = surface.m_Binding;
            const auto& color = surface.m_Color;
            target.m_DoubleSided = binding.m_bDoubleSided ? 1u : 0u;
            target.m_AlbedoR = std::clamp(color.R(), 0.0f, 1.0f);
            target.m_AlbedoG = std::clamp(color.G(), 0.0f, 1.0f);
            target.m_AlbedoB = std::clamp(color.B(), 0.0f, 1.0f);
            std::copy(std::begin(binding.m_Emissive), std::end(binding.m_Emissive), target.m_Emissive);
        }

        void WriteTraceSurface(TraceTriangle& target, const TraceSurface& surface, TraceOpacityData& opacity,
            Vector2 a, Vector2 b, Vector2 c)
        {
            WriteTraceSurfaceData(target, surface);
            if (surface.m_Source)
            {
                const auto center = (a + b + c) / 3.0;
                const double extent = std::max({std::abs(b.X() - a.X()), std::abs(b.Y() - a.Y()),
                    std::abs(c.X() - a.X()), std::abs(c.Y() - a.Y()), std::abs(c.X() - b.X()), std::abs(c.Y() - b.Y())});
                const auto patch = surface.m_Source->TracePatch(center.X(), center.Y(), extent);
                target.m_AlbedoR = std::clamp(patch.R(), 0.f, 1.f);
                target.m_AlbedoG = std::clamp(patch.G(), 0.f, 1.f);
                target.m_AlbedoB = std::clamp(patch.B(), 0.f, 1.f);
            }
            if (surface.m_Alpha)
                target.m_AlphaMask = opacity.Add(*surface.m_Alpha, a, b, c, surface.m_Color.A(), surface.m_Binding.m_AlphaCutoff);
        }

        void Hash(std::uint64_t& result, std::uint64_t value) noexcept
        {
            result = (result ^ value) * 1099511628211ull;
        }

        void WriteVector(float (&output)[3], Vector3 value) noexcept
        {
            output[0] = static_cast<float>(value.X());
            output[1] = static_cast<float>(value.Y());
            output[2] = static_cast<float>(value.Z());
        }

        Vector3 GetSkinnedPosition(const RenderPrimitive& primitive, std::size_t index) noexcept
        {
            const auto position = primitive.m_StaticMesh->GetVertices()[index].m_Position;
            if (!primitive.m_SkinPalette)
                return position;
            const auto& skin = primitive.m_StaticMesh->GetSkinVertices()[index];
            Vector3 posed;
            for (std::size_t i = 0; i < skin.m_Joints.size(); ++i)
            {
                if (skin.m_Weights[i] == 0)
                    continue;
                const float* m = primitive.m_SkinPalette->m_Matrices[skin.m_Joints[i]];
                const auto column = [&](std::size_t c) {
                    return position.X() * m[c] + position.Y() * m[4 + c] + position.Z() * m[8 + c] + m[12 + c];
                };
                posed = posed + Vector3(column(0), column(1), column(2)) * skin.m_Weights[i];
            }
            return posed;
        }

        // Diffuse rays use a whole-patch proxy only for opaque, continuous sheets
        // with a world-space height excursion below eight millimetres. Raster
        // visibility and VSM still select independent views of the real mesh.
        bool CanTraceRelief(const RenderPrimitive& primitive)
        {
            const auto& asset = *primitive.m_StaticMesh;
            if (!asset.GetReliefCorners() || primitive.m_SkinPalette || primitive.m_SectionMaterials.size() != 1)
                return false;
            const auto material = ReadTraceSurface(primitive, primitive.m_SectionMaterials.front().Get());
            if (!material || material->m_Alpha || material->m_Binding.m_AlphaCutoff >= 0) return false;
            const auto height = 2.0 * asset.GetLocalBounds().BoxExtent().Z();
            return primitive.m_LocalToWorld.TransformVector(Vector3(0, 0, height)).Length() <= .008;
        }

        void AppendTriangles(const RenderPrimitive& primitive, Vector3 origin,
                             std::vector<BuildTriangle>& output, TraceOpacityData& opacity,
                             std::stop_token stop)
        {
            const auto& asset = *primitive.m_StaticMesh;
            const auto& vertices = asset.GetVertices();
            const bool relief = CanTraceRelief(primitive);
            const std::array<std::uint32_t, 6> quad{0,1,2,0,2,3};
            const std::span<const std::uint32_t> indices = relief ? std::span<const std::uint32_t>(quad) :
                std::span<const std::uint32_t>(asset.GetIndices());
            const auto index = [&](std::size_t i) { return relief ? (*asset.GetReliefCorners())[i] : i; };
            const auto toTraceWorld = primitive.m_LocalToWorld * Matrix4x4::Translation(-origin);
            std::vector<Vector3> positions;
            const auto vertexCount = relief ? std::size_t(4) : vertices.size();
            positions.reserve(vertexCount);
            for (std::size_t vertex = 0; vertex < vertexCount; ++vertex)
            {
                if ((vertex % 1024) == 0 && stop.stop_requested()) return;
                positions.push_back(toTraceWorld.TransformPoint(GetSkinnedPosition(primitive, index(vertex))));
            }

            const auto add = [&](std::size_t first, std::size_t count, const MaterialRenderResource* material) {
                const auto surface = ReadTraceSurface(primitive, material);
                if (!surface) return;
                for (std::size_t i = first; i + 2 < first + count; i += 3)
                {
                    if ((i - first) % 3072 == 0 && stop.stop_requested()) return;
                    const auto ia = indices[i], ib = indices[i + 1], ic = indices[i + 2];
                    const auto a = positions[ia], b = positions[ib], c = positions[ic];
                    const auto ab = b - a, ac = c - a;
                    auto normal = ab.Cross(ac).Normalized();
                    if (normal.IsNearlyZero())
                        continue;
                    const auto vertexNormal = primitive.m_NormalToWorld.TransformVector(
                        vertices[index(ia)].m_Normal + vertices[index(ib)].m_Normal + vertices[index(ic)].m_Normal);
                    if (normal.Dot(vertexNormal) < 0)
                        normal = -normal;
                    auto& triangle = output.emplace_back();
                    WriteVector(triangle.m_Trace.m_A, a);
                    WriteVector(triangle.m_Trace.m_Edge1, ab);
                    WriteVector(triangle.m_Trace.m_Edge2, ac);
                    WriteVector(triangle.m_Trace.m_Normal, normal);
                    WriteTraceSurface(triangle.m_Trace, *surface, opacity,
                        vertices[index(ia)].m_UV, vertices[index(ib)].m_UV, vertices[index(ic)].m_UV);
                    triangle.m_Bounds.Include(a);
                    triangle.m_Bounds.Include(b);
                    triangle.m_Bounds.Include(c);
                    triangle.m_Centroid = (a + b + c) / 3.0;
                }
            };
            if (asset.GetSections().empty())
                add(0, indices.size(), primitive.m_MaterialResource.Get());
            else
                for (std::size_t i = 0; i < asset.GetSections().size(); ++i)
                {
                    const auto& section = asset.GetSections()[i];
                    add(section.m_FirstIndex, relief ? quad.size() : section.m_IndexCount, primitive.m_SectionMaterials[i].Get());
                }
        }

        void SetTraceBounds(TraceNode& node, const TraceBounds& bounds)
        {
            WriteVector(node.m_Min, bounds.m_Min);
            WriteVector(node.m_Max, bounds.m_Max);
            for (std::size_t axis = 0; axis < 3; ++axis)
            {
                node.m_Min[axis] = std::nextafter(node.m_Min[axis] - 1e-5f, -std::numeric_limits<float>::infinity());
                node.m_Max[axis] = std::nextafter(node.m_Max[axis] + 1e-5f, std::numeric_limits<float>::infinity());
            }
        }

        // Build the static trace tree against surface area, so a long facade
        // or a wheel spanning a median does not force traversal of both halves.
        // Skinned trees use their fixed, refittable topology below.
        std::size_t SplitTraceSurface(std::span<BuildTriangle> triangles, const TraceBounds& centers)
        {
            constexpr std::size_t BinCount = 12;
            if (triangles.size() < 24) return 0;
            struct Bin
            {
                TraceBounds m_Box;
                std::size_t m_Count = 0;
                void Add(const Bin& other)
                {
                    if (other.m_Count) m_Box.Include(other.m_Box);
                    m_Count += other.m_Count;
                }
                double Cost() const
                {
                    if (!m_Count) return 0;
                    const auto d = m_Box.m_Max - m_Box.m_Min;
                    return (d.X()*d.Y() + d.Y()*d.Z() + d.Z()*d.X()) * static_cast<double>(m_Count);
                }
            };
            const auto coord = [](const Vector3& p, int axis) {
                return axis == 0 ? p.X() : (axis == 1 ? p.Y() : p.Z());
            };
            const auto bin = [&](const BuildTriangle& tri, int axis, double scale) {
                const auto u = (coord(tri.m_Centroid,axis) - coord(centers.m_Min,axis)) * scale;
                return static_cast<std::size_t>(std::clamp(u, 0., double(BinCount-1)));
            };
            double best = TraceBounds::Infinity, chosenScale = 0;
            int chosen = -1;
            std::size_t boundary = 0;
            for (int axis = 0; axis < 3; ++axis)
            {
                const auto span = coord(centers.m_Max,axis) - coord(centers.m_Min,axis);
                if (span <= 1e-9) continue;
                const auto scale = double(BinCount)/span;
                std::array<Bin,BinCount> bins{};
                for (const auto& tri : triangles)
                {
                    auto& slot = bins[bin(tri,axis,scale)];
                    slot.m_Box.Include(tri.m_Bounds);
                    ++slot.m_Count;
                }
                auto suffix = bins;
                for (std::size_t i = BinCount-1; i; --i) suffix[i-1].Add(suffix[i]);
                Bin prefix;
                for (std::size_t i = 1; i < BinCount; ++i)
                {
                    prefix.Add(bins[i-1]);
                    if (std::min(prefix.m_Count, suffix[i].m_Count) < triangles.size()/8) continue;
                    const double cost = prefix.Cost() + suffix[i].Cost();
                    if (cost < best)
                    {
                        best = cost;
                        chosen = axis;
                        chosenScale = scale;
                        boundary = i;
                    }
                }
            }
            if (chosen < 0) return 0;
            return std::partition(triangles.begin(),triangles.end(),[&](const auto& t) {
                return bin(t,chosen,chosenScale) < boundary;
            }) - triangles.begin();
        }

        template <bool PackBounds = true, class Triangle>
        void BuildNodes(std::span<Triangle> triangles, std::uint32_t first, std::vector<TraceNode>& nodes,
            std::stop_token stop = {})
        {
            if (stop.stop_requested()) return;
            [[maybe_unused]] TraceBounds bounds;
            TraceBounds centroid;
            for (const auto& triangle : triangles)
            {
                if constexpr (PackBounds)
                    bounds.Include(triangle.m_Bounds);
                centroid.Include(triangle.m_Centroid);
            }
            const auto index = nodes.size();
            auto& node = nodes.emplace_back();
            if constexpr (PackBounds)
            {
                // Inflate the float bounds to cover the rounding of packed vertices.
                SetTraceBounds(node, bounds);
            }
            if (triangles.size() <= MaxLeafTriangles)
            {
                node.m_FirstTriangle = first;
                node.m_CountAndEscape = static_cast<std::uint32_t>(triangles.size()) << 28;
            }
            else
            {
                const auto extent = centroid.m_Max - centroid.m_Min;
                const std::size_t axis = extent.X() >= extent.Y() ? (extent.X() >= extent.Z() ? 0u : 2u)
                                                                  : (extent.Y() >= extent.Z() ? 1u : 2u);
                std::size_t half = 0;
                if constexpr (PackBounds && std::is_same_v<Triangle, BuildTriangle>)
                    half = SplitTraceSurface(triangles, centroid);
                if (half == 0 || half == triangles.size())
                {
                    half = triangles.size() / 2;
                    std::nth_element(triangles.begin(), triangles.begin() + half, triangles.end(),
                        [axis](const Triangle& a, const Triangle& b) {
                            const std::array av{a.m_Centroid.X(), a.m_Centroid.Y(), a.m_Centroid.Z()};
                            const std::array bv{b.m_Centroid.X(), b.m_Centroid.Y(), b.m_Centroid.Z()};
                            return av[axis] < bv[axis];
                        });
                }
                BuildNodes<PackBounds>(triangles.first(half), first, nodes, stop);
                BuildNodes<PackBounds>(triangles.subspan(half), first + static_cast<std::uint32_t>(half), nodes, stop);
            }
            // Preorder escape links make traversal stackless on GPU.
            nodes[index].m_CountAndEscape |= static_cast<std::uint32_t>(nodes.size());
        }

    }

#include "DiffuseGIPreview.inl"

    namespace
    {
#include "DiffuseGIDynamicTrace.inl"

        template <class T>
        Ant::UniquePtr<IRHIBuffer> Upload(IRHIDevice& device, const std::vector<T>& data, const char* label)
        {
            const BufferInitialData initial{data.data(), data.size() * sizeof(T)};
            auto buffer = device.CreateBuffer({initial.m_SizeInBytes, BufferUsage::Storage, label}, &initial);
            if (!buffer)
                throw std::runtime_error(std::string("could not allocate ") + label);
            return buffer;
        }

        struct GridAxis
        {
            double m_Origin;
            std::uint32_t m_Count;
        };

        GridAxis Grid(double lo, double hi, double view, double spacing, std::uint32_t capacity)
        {
            // Grid centers stay fixed in world space within each quantized view region.
            const double minimum = std::floor(lo / spacing - 0.5) - 1.0;
            const double maximum = std::ceil(hi / spacing - 0.5) + 1.0;
            const double count = static_cast<double>(capacity);
            if (maximum - minimum + 1.0 <= count)
                return {(minimum + 0.5) * spacing, static_cast<std::uint32_t>(maximum - minimum + 1.0)};
            const double start = std::clamp(std::floor(view / spacing - 0.5) - std::floor(count / 2),
                                            minimum, maximum + 1.0 - count);
            return {(start + 0.5) * spacing, capacity};
        }

        GridAxis RetainSmallGrid(GridAxis desired, GridAxis previous, double spacing, std::uint32_t capacity)
        {
            // The grid already has a margin around the contributors. Keep sizes stable
            // when a moving object's extent crosses a single quantized boundary.
            if (desired.m_Count >= capacity || previous.m_Count >= capacity)
                return desired;
            const double wantedEnd = desired.m_Origin + spacing * (desired.m_Count - 1);
            const double previousEnd = previous.m_Origin + spacing * (previous.m_Count - 1);
            return std::abs(desired.m_Origin - previous.m_Origin) <= spacing &&
                std::abs(wantedEnd - previousEnd) <= spacing ? previous : desired;
        }

        std::uint64_t DirectionalLightingStamp(const MeshForwardLightUniformData& light)
        {
            const auto hashVector = [](std::uint64_t& hash, const float (&values)[4]) {
                for (const auto value : values)
                    Hash(hash, std::bit_cast<std::uint32_t>(value == 0 ? 0.0f : value));
            };
            std::uint64_t signature = HashSeed;
            const bool sun = light.m_DirectionAndEnabled[3] > 0 && light.m_ColorAndIntensity[3] > 0;
            Hash(signature, sun);
            // Emission is part of the primary radiance term even without a sun or secondary rays.
            Hash(signature, std::bit_cast<std::uint32_t>(light.m_LocalLightBufferOrigin[3]));
            if (sun)
            {
                hashVector(signature, light.m_DirectionAndEnabled);
                hashVector(signature, light.m_ColorAndIntensity);
            }
            return signature;
        }

        std::uint64_t PackSkyLighting(const ForwardLightUniformData& light, const Asset::TextureAsset* texture,
            const DaylightSettings* daylight, DiffuseGIUpdateConstants& constants)
        {
            if (!(light.m_AmbientIntensity > 0))
                return HashSeed;
            const auto top = light.m_SkyColor;
            const LinearColor horizon{(top.R() + light.m_GroundColor.R()) * .5f,
                (top.G() + light.m_GroundColor.G()) * .5f, (top.B() + light.m_GroundColor.B()) * .5f, 1};
            const auto write = [](float (&target)[4], const LinearColor& color, float intensity) {
                target[0] = std::clamp(color.R() * intensity, 0.f, 65504.f);
                target[1] = std::clamp(color.G() * intensity, 0.f, 65504.f);
                target[2] = std::clamp(color.B() * intensity, 0.f, 65504.f);
            };
            write(constants.m_SkyHorizon, horizon, light.m_AmbientIntensity);
            write(constants.m_SkyZenith, top, light.m_AmbientIntensity);
            if (texture && texture->GetFormat() == Asset::TexturePixelFormat::R16G16B16A16Float && !texture->GetMips().empty())
            {
                // Integrate azimuthal bands from a coarse radiance mip. The final
                // authored mip contains irradiance, which is already convolved.
                const auto& mips = texture->GetMips();
                std::size_t mipIndex = mips.size() > 1 ? mips.size() - 2 : 0;
                while (mipIndex > 0 && mips[mipIndex].m_Height < 8)
                    --mipIndex;
                const auto& mip = mips[mipIndex];
                const auto stepX = std::max(1u, mip.m_Width / 16);
                const auto panels = std::max(1u, static_cast<unsigned>(light.m_ReflectionExtentAndCount[3]));
                const auto skyHeight = std::max(1u, mip.m_Height / panels);
                const auto stepY = std::max(1u, skyHeight / 8);
                std::array<float, 3> band[2]{};
                float weights[2]{};
                for (auto y = stepY / 2; y < (skyHeight + 1) / 2; y += stepY)
                {
                    const float angle = (static_cast<float>(y) + .5f) * 3.14159265f / skyHeight;
                    const float towardZenith = std::max(0.f, std::cos(angle));
                    const float solidAngle = std::sin(angle);
                    const float weight[]{solidAngle * (1.f - towardZenith), solidAngle * towardZenith};
                    for (auto x = stepX / 2; x < mip.m_Width; x += stepX)
                    {
                        const auto* pixel = mip.m_Pixels.data() + static_cast<std::size_t>(y) * mip.m_RowPitchInBytes + x * 8;
                        for (std::size_t channel = 0; channel < 3; ++channel)
                        {
                            std::uint16_t bits;
                            std::memcpy(&bits, pixel + channel * 2, sizeof(bits));
                            const auto value = Float16::FromBits(bits).ToFloat();
                            const float radiance = std::isfinite(value) ? std::max(0.f, value) : 0.f;
                            band[0][channel] += radiance * weight[0];
                            band[1][channel] += radiance * weight[1];
                        }
                        weights[0] += weight[0];
                        weights[1] += weight[1];
                    }
                }
                if (weights[0] > 0 && weights[1] > 0)
                {
                    const auto tint = daylight ? daylight->m_EnvironmentTint : LinearColor(1, 1, 1, 1);
                    const float intensity = light.m_AmbientIntensity * (daylight ? daylight->m_EnvironmentIntensity : 1.f);
                    for (auto i : {0u, 1u})
                        write(i ? constants.m_SkyZenith : constants.m_SkyHorizon,
                            {band[i][0] * tint.R() / weights[i], band[i][1] * tint.G() / weights[i],
                                band[i][2] * tint.B() / weights[i], 1}, intensity);
                }
            }
            std::uint64_t signature = HashSeed;
            for (std::size_t i = 0; i < 3; ++i)
            {
                Hash(signature, std::bit_cast<std::uint32_t>(constants.m_SkyZenith[i]));
                Hash(signature, std::bit_cast<std::uint32_t>(constants.m_SkyHorizon[i]));
                if (constants.m_SkyZenith[i] > 0 || constants.m_SkyHorizon[i] > 0)
                    constants.m_SkyZenith[3] = 1;
            }
            return constants.m_SkyZenith[3] > 0 ? signature : HashSeed;
        }
    }

#include "DiffuseGIStaticTrace.inl"

    class DiffuseGIWarmup final : public MovingWarmup {};

    void DiffuseGI::BeginWarmup()
    {
        if (!m_Warmup) return;
        auto& cache = *m_Warmup;
        ++cache.m_Frame;
        std::erase_if(cache.m_Batches, [&](const auto& item) {
            return item.second.m_LastUsed + 1 < cache.m_Frame &&
                std::ranges::none_of(item.second.m_Tasks, MovingWarmup::Pending);
        });
    }

    void DiffuseGI::PrepareSkinnedMeshes(std::uint64_t ticket, const Asset::ScenePipelineInputs& inputs,
        const Asset::IRenderAssetResolver& assets, float cell, bool virtualTextures)
    {
        using namespace Ant::Asset;
        if (!m_Warmup) m_Warmup = Ant::MakeShared<DiffuseGIWarmup>();
        auto& cache = *m_Warmup;
        const auto [it, added] = cache.m_Batches.try_emplace(ticket);
        auto& batch = it->second;
        batch.m_LastUsed = cache.m_Frame;
        if (!added) return;

        // Speculation is bounded and optional. The usual publication path always
        // handles new, changed or unsupported material combinations synchronously.
        std::size_t jobs = 0;
        std::uint64_t triangles = 0;
        for (const auto& [id, pending] : cache.m_Batches)
            for (const auto& task : pending.m_Tasks)
            {
                ++jobs;
                triangles += task.m_Source->GetIndexCount() / 3;
            }
        for (const auto& input : inputs.m_Meshes)
        {
            if (jobs >= 4) return;
            const auto mesh = assets.ResolveStaticMesh(input.m_Mesh);
            if (!mesh || mesh->GetSkinVertices().empty()) continue;
            const auto count = mesh->GetIndexCount() / 3;
            if (count < BatchedRefitMinTriangles || triangles + count > 3000000) continue;
            const auto& sections = mesh->GetSections();
            std::vector<MovingSurface> surfaces;
            const auto size = std::max<std::size_t>(1, sections.size());
            for (std::size_t i = 0; i < size; ++i)
            {
                const auto handle = input.m_bMaterialOverride || sections.empty() || !sections[i].m_Material.IsValid()
                    ? input.m_Material : assets.ResolveMeshSectionMaterial(input.m_Mesh, i);
                const auto material = assets.ResolveMaterial(handle);
                if (!material) break;
                const auto texture = [&](MaterialTextureSlot slot) {
                    const auto id = material->GetLoadedTextureHandle(slot);
                    return virtualTextures && assets.ResolveVirtualAsset(id) ? assets.ResolveVirtualTextureFallback(id)
                        : assets.ResolveTexture(id);
                };
                const auto albedo = texture(MaterialTextureSlot::Albedo);
                const auto orm = texture(MaterialTextureSlot::Orm);
                const auto& source = material->GetSurfaceParameters();
                MaterialBinding binding;
                binding.m_AlphaCutoff = source.m_bAlphaMasked ? source.m_AlphaCutoff : -1.0f;
                binding.m_bThinGlass = source.m_bThinGlass;
                binding.m_bDoubleSided = source.m_bDoubleSided;
                binding.m_Emissive[0] = source.m_Emissive.R();
                binding.m_Emissive[1] = source.m_Emissive.G();
                binding.m_Emissive[2] = source.m_Emissive.B();
                Ant::SharedPtr<const MaterialTraceAlpha> alpha;
                if (binding.m_AlphaCutoff > 0 && albedo && albedo->GetBytesPerPixel() == 4)
                    alpha = albedo->GetOrExtractTraceAlpha().m_Alpha;
                surfaces.push_back(MovingSurfaceData(binding,
                    EstimateDiffuseTraceColor(*material, {albedo.Get(), nullptr, orm.Get()}), std::move(alpha)));
            }
            if (surfaces.size() != size) continue;
            try
            {
                auto task = std::async(std::launch::async, [mesh, cell, surfaces] {
                    PreparedMovingEntry prepared;
                    auto entry = Ant::MakeShared<MovingEntry>();
                    entry->m_Prototype = ResolveMeshGIPrototype(*mesh, MovingPolicies(surfaces), cell, prepared.m_bUsedPrepared);
                    DiffuseGIStats stats;
                    if (!entry->m_Prototype->m_Faces.empty())
                        PackMovingEntry(*entry, surfaces, stats);
                    prepared.m_Entry = std::move(entry);
                    prepared.m_BorrowedOpacity = stats.m_MovingBorrowedOpacityBytes;
                    return prepared;
                });
                batch.m_Tasks.push_back({mesh, cell, std::move(surfaces), std::move(task)});
                ++jobs;
                triangles += count;
            }
            catch (const std::system_error&) { return; }
        }
    }

    struct DiffuseGIMovingBuffer final
    {
        Ant::UniquePtr<IRHIBuffer> m_Buffer;
    };

    class DiffuseGIGeometry final
    {
      public:
        std::uint64_t m_Signature = 0;
        std::uint64_t m_Bytes = 0;
        std::uint64_t m_VirtualProxyTriangles = 0, m_VirtualReferenceTriangles = 0;
        float m_VirtualProxyMaxLocalError = 0;
        std::uint32_t m_TriangleCount = 0, m_NodeCount = 0;
        std::array<Ant::SharedPtr<DiffuseGIMovingBuffer>, 4> m_MovingBuffers;
        std::vector<MovingDirectoryNode> m_MovingDirectory;
        DiffuseGIStaticCache::View m_Static;
        std::optional<MovingLayout> m_Moving;
    };

    class DiffuseGIMovingUpload final
    {
      public:
        struct Range
        {
            std::uint64_t m_Offset;
            std::vector<std::byte> m_Data;
            Ant::SharedPtr<const MovingEntry> m_Pose;

            [[nodiscard]] std::span<const std::byte> Bytes(std::size_t slot) const noexcept
            {
                return m_Pose ? m_Pose->PoseBytes()[slot] : std::span<const std::byte>(m_Data);
            }
        };
        struct CopyRange
        {
            std::uint64_t m_SourceOffset, m_TargetOffset, m_Bytes;
        };
        struct BufferCopies
        {
            Ant::SharedPtr<DiffuseGIMovingBuffer> m_Previous, m_Staging;
            std::vector<CopyRange> m_Migrations, m_Fresh;
        };
        std::array<std::vector<Range>, 4> m_Ranges;
        std::array<BufferCopies, 3> m_Copies;
        bool m_bSubmitted = false;
    };

    void DiffuseGIFrame::AddMovingGeometryUploadPass(RenderGraphBuilder& graph,
        const std::array<RenderGraphBufferHandle, 4>& moving) const
    {
        if (!m_MovingUpdate || m_MovingUpdate->m_bSubmitted) return;
        for (std::size_t i = 0; i < m_MovingUpdate->m_Copies.size(); ++i)
        {
            const auto copy = [&](const Ant::SharedPtr<DiffuseGIMovingBuffer>& source, const auto& ranges, const char* name) {
                if (ranges.empty()) return;
                auto& buffer = *source->m_Buffer;
                const auto handle = graph.ImportBuffer({std::string(buffer.GetDebugName()), &buffer, buffer.GetCurrentAccess(),
                    ResourceAccess::ShaderResource, buffer.GetUploadDependency()});
                for (const auto& range : ranges)
                    graph.AddBufferCopyPass({name, handle, moving[i], range.m_SourceOffset, range.m_TargetOffset, range.m_Bytes});
            };
            const auto& copies = m_MovingUpdate->m_Copies[i];
            copy(copies.m_Previous, copies.m_Migrations, "DiffuseGI.MigrateMovingGeometry");
            copy(copies.m_Staging, copies.m_Fresh, "DiffuseGI.PublishMovingGeometry");
        }
        RenderGraphComputePassDesc pass;
        pass.m_Name = "DiffuseGI.UploadMovingGeometry";
        for (std::size_t i = 0; i < m_MovingUpdate->m_Ranges.size(); ++i)
            if (!m_MovingUpdate->m_Ranges[i].empty()) pass.m_BufferUses.push_back({moving[i], ResourceAccess::CopyDest});
        if (pass.m_BufferUses.empty()) return;
        graph.AddComputePass(std::move(pass), [update = m_MovingUpdate, moving](RenderGraphComputeEncoder& encoder) {
            for (std::size_t i = 0; i < update->m_Ranges.size(); ++i)
                for (const auto& range : update->m_Ranges[i])
                    encoder.UploadBufferRange(moving[i], range.m_Offset, range.Bytes(i));
        });
    }

    void DiffuseGIFrame::CommitMovingGeometry() noexcept
    {
        if (m_MovingUpdate) m_MovingUpdate->m_bSubmitted = true;
    }

    namespace
    {
        void CountMovingRanges(const DiffuseGIMovingUpload& update, DiffuseGIStats& stats)
        {
            for (std::size_t i = 0; i < update.m_Ranges.size(); ++i)
            {
                const auto& ranges = update.m_Ranges[i];
                stats.m_DynamicUploadRanges += static_cast<std::uint32_t>(ranges.size());
                for (const auto& range : ranges) stats.m_MovingGeometryUploadBytes += range.Bytes(i).size();
            }
        }

        Ant::SharedPtr<DiffuseGIMovingBuffer> CreateMovingBuffer(IRHIDevice& device, std::uint64_t bytes,
            const char* label, const BufferInitialData* initial = nullptr)
        {
            auto result = Ant::MakeShared<DiffuseGIMovingBuffer>();
            result->m_Buffer = device.CreateBuffer({bytes, BufferUsage::Storage, label}, initial);
            if (!result->m_Buffer) throw std::runtime_error(std::string("could not allocate ") + label);
            return result;
        }

        void AppendMovingCopy(std::vector<DiffuseGIMovingUpload::CopyRange>& copies,
            std::uint64_t source, std::uint64_t target, std::uint64_t bytes)
        {
            if (!copies.empty())
            {
                auto& last = copies.back();
                if (last.m_SourceOffset + last.m_Bytes == source && last.m_TargetOffset + last.m_Bytes == target)
                {
                    last.m_Bytes += bytes;
                    return;
                }
            }
            copies.push_back({source, target, bytes});
        }

        // A topology change creates a new compact view of the primitive ranges. Retained
        // ranges either stay in place or migrate on the GPU. Stage only changed bytes.
        void PublishMovingLayout(IRHIDevice& device, DiffuseGIGeometry& geometry,
            const DiffuseGIGeometry* previous, DiffuseGIMovingUpload& update, DiffuseGIStats& stats)
        {
            const auto& layout = *geometry.m_Moving;
            const auto* old = previous ? &*previous->m_Moving : nullptr;
            constexpr std::array labels{"DiffuseGI.MovingTraceNodes", "DiffuseGI.MovingTraceTriangles", "DiffuseGI.MovingTraceOpacity"};
            for (std::size_t slot = 0; slot < labels.size(); ++slot)
            {
                auto& target = geometry.m_MovingBuffers[slot];
                auto& copies = update.m_Copies[slot];
                const auto size = std::max<std::uint64_t>(4, layout.m_Bytes[slot]);
                const auto preserved = [&](std::size_t i) {
                    return old && layout.m_PreviousEntries[i] != MovingLayout::NoPreviousEntry &&
                        (slot == 2 || !layout.m_Entries[i]->m_bPendingUpload);
                };
                bool reuse = old && previous->m_MovingBuffers[slot]->m_Buffer->GetDesc().m_SizeInBytes >= size;
                for (std::size_t i = 0; i < layout.m_Entries.size(); ++i)
                {
                    if (reuse && preserved(i) && layout.m_Entries[i]->PackedSize(slot) > 0)
                        reuse = layout.m_Offsets[i][slot] == old->m_Offsets[layout.m_PreviousEntries[i]][slot];
                }

                constexpr std::array<std::byte, 4> empty{};
                std::vector<std::span<const std::byte>> staging;
                staging.reserve(layout.m_Entries.size());
                std::uint64_t stagedBytes = 0;
                for (std::size_t i = 0; i < layout.m_Entries.size(); ++i)
                {
                    const auto& entry = *layout.m_Entries[i];
                    const auto bytes = entry.PackedSize(slot);
                    if (bytes == 0) continue;
                    const auto offset = layout.m_Offsets[i][slot];
                    if (preserved(i))
                    {
                        stats.m_DynamicReusedMovingBytes += bytes;
                        if (!reuse)
                        {
                            const auto oldOffset = old->m_Offsets[layout.m_PreviousEntries[i]][slot];
                            AppendMovingCopy(copies.m_Migrations, oldOffset, offset, bytes);
                            stats.m_DynamicMovingGpuCopyBytes += bytes;
                        }
                    }
                    else
                    {
                        AppendMovingCopy(copies.m_Fresh, stagedBytes, offset, bytes);
                        entry.AppendUploadParts(slot, staging);
                        stagedBytes += bytes;
                    }
                }

                if (reuse)
                    target = previous->m_MovingBuffers[slot];
                else
                {
                    ++stats.m_DynamicMovingBufferAllocations;
                    if (copies.m_Migrations.empty())
                    {
                        // Bootstrap, or none of the former ranges qualified. Staging is
                        // already the complete compact buffer, so publish it directly.
                        if (staging.empty()) staging.push_back(empty);
                        const BufferInitialData initial{.m_SizeInBytes = size, .m_Parts = staging};
                        target = CreateMovingBuffer(device, size, labels[slot], &initial);
                        stats.m_MovingGeometryUploadBytes += size;
                        copies.m_Fresh.clear();
                    }
                    else
                    {
                        target = CreateMovingBuffer(device, size, labels[slot]);
                        copies.m_Previous = previous->m_MovingBuffers[slot];
                    }
                }
                if (!copies.m_Fresh.empty())
                {
                    const BufferInitialData initial{.m_SizeInBytes = stagedBytes, .m_Parts = staging};
                    copies.m_Staging = CreateMovingBuffer(device, stagedBytes, "DiffuseGI.MovingStaging", &initial);
                    stats.m_MovingGeometryUploadBytes += stagedBytes;
                }
                stats.m_MovingAvoidedStagingCopyBytes += stagedBytes;
                geometry.m_Bytes += size;
            }
        }

        void PublishMovingDirectory(IRHIDevice& device, DiffuseGIGeometry& geometry,
            const DiffuseGIGeometry* previous, DiffuseGIMovingUpload& update, DiffuseGIStats& stats)
        {
            auto directory = BuildMovingDirectory(*geometry.m_Moving);
            const MovingDirectoryNode empty{};
            const auto data = std::as_bytes(directory.empty() ? std::span(&empty, 1) :
                std::span<const MovingDirectoryNode>(directory));
            auto& target = geometry.m_MovingBuffers[3];
            if (previous && previous->m_MovingBuffers[3]->m_Buffer->GetDesc().m_SizeInBytes >= data.size())
            {
                const auto& old = previous->m_MovingDirectory;
                const auto oldBytes = std::as_bytes(old.empty() ? std::span(&empty, 1) : std::span(old));
                target = previous->m_MovingBuffers[3];
                if (!std::ranges::equal(data, oldBytes))
                    update.m_Ranges[3].push_back({0, {data.begin(), data.end()}});
            }
            else
            {
                const BufferInitialData initial{data.data(), data.size()};
                target = CreateMovingBuffer(device, data.size(), "DiffuseGI.MovingDirectory", &initial);
                stats.m_MovingGeometryUploadBytes += data.size();
            }
            geometry.m_MovingDirectory = std::move(directory);
        }

        void PendingMovingRanges(IRHIDevice& device, const MovingLayout& layout, DiffuseGIMovingUpload& update,
            DiffuseGIStats& stats)
        {
            // Preserve all urgent pose changes. Overflow uses the same explicit upload
            // dependency and GPU range copies as a topology migration, leaving the
            // frame upload arena available for concurrent virtual and static pages.
            // One large refit fits in the frame's fence-retired transfer pages.
            // Keep at least 20 MiB free for simultaneous VT, VG and static GI updates.
            std::uint64_t remaining = 12 * 1024 * 1024;
            std::array<std::uint64_t, 2> overflow{};
            std::array<std::vector<std::span<const std::byte>>, 2> staging;
            for (std::size_t i = 0; i < layout.m_Entries.size(); ++i)
            {
                const auto& entry = *layout.m_Entries[i];
                if (!entry.m_bPendingUpload) continue;
                const auto bytes = entry.PoseBytes();
                for (std::size_t slot = 0; slot < 2; ++slot)
                {
                    auto& ranges = update.m_Ranges[slot];
                    const auto offset = layout.m_Offsets[i][slot];
                    const auto count = bytes[slot].size();
                    if (count > remaining)
                    {
                        AppendMovingCopy(update.m_Copies[slot].m_Fresh, overflow[slot], offset, count);
                        staging[slot].push_back(bytes[slot]);
                        overflow[slot] += count;
                        continue;
                    }
                    remaining -= count;
                    // Keep the exact CPU pose until recording copies it once into
                    // frame memory. Never retain an unowned span into a view.
                    ranges.push_back({offset, {}, layout.m_Entries[i]});
                    stats.m_MovingAvoidedStagingCopyBytes += count;
                }
            }
            for (std::size_t slot = 0; slot < overflow.size(); ++slot)
            {
                if (!overflow[slot]) continue;
                const BufferInitialData initial{.m_SizeInBytes = overflow[slot], .m_Parts = staging[slot]};
                update.m_Copies[slot].m_Staging = CreateMovingBuffer(device, overflow[slot], "DiffuseGI.PoseBurst", &initial);
                stats.m_MovingGeometryUploadBytes += overflow[slot];
                stats.m_MovingAvoidedStagingCopyBytes += overflow[slot];
                stats.m_DynamicUploadRanges += static_cast<std::uint32_t>(update.m_Copies[slot].m_Fresh.size());
            }
        }

        Ant::SharedPtr<DiffuseGIMovingUpload> FinalizeMovingUpload(Ant::SharedPtr<DiffuseGIMovingUpload> update, DiffuseGIStats& stats)
        {
            CountMovingRanges(*update, stats);
            if (std::ranges::all_of(update->m_Ranges, [](const auto& ranges) { return ranges.empty(); }) &&
                std::ranges::all_of(update->m_Copies, [](const auto& copies) { return copies.m_Fresh.empty() && copies.m_Migrations.empty(); }))
                return {};
            return update;
        }

        void DescribeMovingLayout(const MovingLayout& layout, std::span<const RenderPrimitive* const> primitives,
            std::uint64_t frame, DiffuseGIStats& stats)
        {
            stats.m_DynamicSharedPrototypeCount = static_cast<std::uint32_t>(layout.m_Prototypes.size());
            double sourceArea = 0, retainedArea = 0;
            for (std::size_t i = 0; i < layout.m_Entries.size(); ++i)
            {
                const auto& entry = *layout.m_Entries[i];
                const auto& primitive = *primitives[i];
                stats.m_DynamicReferenceTriangles += entry.m_Prototype->m_ReferenceTriangles;
                sourceArea += entry.m_Prototype->m_SourceArea;
                retainedArea += entry.m_Prototype->m_RetainedArea;
                if (entry.m_Nodes.empty() || !primitive.m_SkinPalette) continue;
                stats.m_DynamicMaxProxyPoseError = std::max(stats.m_DynamicMaxProxyPoseError, PosedError(entry, primitive));
                if (entry.m_Pose != primitive.m_SkinPoseRevision || entry.m_Transform != primitive.m_TransformRevision)
                    stats.m_DynamicMaxPoseAge = std::max(stats.m_DynamicMaxPoseAge, static_cast<std::uint32_t>(frame - entry.m_PoseFrame));
            }
            stats.m_DynamicOpaqueAreaRatio = sourceArea > 0 ? retainedArea / sourceArea : 1.0;
        }
    }

    class DiffuseGIPipeline final
    {
      public:
        Ant::UniquePtr<IRHIPipeline> m_Trace;
        Ant::UniquePtr<IRHIPipeline> m_Reduce;
        Ant::UniquePtr<IRHIPipeline> m_InvalidateLocal;
        Ant::UniquePtr<IRHIPipeline> m_PrepareShading;
    };

    class DiffuseGIProbeStorage final
    {
      public:
        Ant::UniquePtr<IRHIBuffer> m_Probes;
        Ant::UniquePtr<IRHIBuffer> m_Shading;
        Ant::UniquePtr<IRHIBuffer> m_UpdateIndices;
    };

    struct DiffuseGILocalLightBuffer
    {
        Ant::UniquePtr<IRHIBuffer> m_Buffer;
        Vector3 m_TraceOrigin;
    };

    class DiffuseGIProbeData final
    {
      public:
        std::array<Ant::SharedPtr<DiffuseGIGeometry>, 2> m_Geometry;
        Ant::SharedPtr<DiffuseGIPipeline> m_Pipeline;
        Ant::SharedPtr<DiffuseGIProbeStorage> m_Storage;
        Ant::SharedPtr<DiffuseGIProbeStorage> m_HistoryCopySource;
        Ant::SharedPtr<DiffuseGILocalLightBuffer> m_LocalLights;
        GIProbeSchedule m_Schedule;
        std::vector<std::uint32_t> m_UpdateWords;
        DiffuseGIUpdateConstants m_Constants{};
        DiffuseGIInvalidateLocalConstants m_LocalInvalidationConstants{};
        std::uint64_t m_ProbeRecordsBytes = 0;
        std::uint64_t m_RayScratchBytes = 0;
        DiffuseGITraceDispatch m_TraceDispatch{};
        bool m_bUploadStatus = false;
        bool m_bSubmitted = false;
    };

    class DiffuseGIProbeWork final
    {
      public:
        IRHIDevice* m_Device = nullptr;
        Ant::SharedPtr<DiffuseGIProbeData> m_Previous;
        Vector3 m_TraceOrigin;
        DiffuseGIStats m_Stats{};
        // Destroy first: an abandoned view joins before releasing the
        // previous history or the statistics written by the worker.
        std::future<GIProbeSchedule> m_Result;
    };

    IRHIBuffer& DiffuseGIFrame::GetProbeBuffer() const noexcept
    {
        return *m_Data->m_Storage->m_Shading;
    }

    RenderGraphBufferHandle DiffuseGIFrame::AddPass(RenderGraphBuilder& graph) const
    {
        const auto import = [&](IRHIBuffer& buffer) {
            return graph.ImportBuffer({std::string(buffer.GetDebugName()), &buffer, buffer.GetCurrentAccess(),
                ResourceAccess::ShaderResource, buffer.GetUploadDependency()});
        };
        const auto probes = import(*m_Data->m_Storage->m_Probes);
        const auto shading = import(*m_Data->m_Storage->m_Shading);
        const auto prepareShading = [&] {
            graph.AddComputePass({.m_Name = "DiffuseGI.PrepareShading", .m_BufferUses = {
                    {probes, ResourceAccess::ShaderResource}, {shading, ResourceAccess::UnorderedAccess}}},
                [data = m_Data, probes, shading](RenderGraphComputeEncoder& encoder) {
                    const std::array bindings{
                        RenderGraphShaderBinding{.m_Name = "DiffuseGIUpdate", .m_Constants = std::as_bytes(std::span(&data->m_Constants, 1))},
                        RenderGraphShaderBinding{.m_Name = "ProbeHistory", .m_Buffer = probes},
                        RenderGraphShaderBinding{.m_Name = "ShadingCache", .m_Buffer = shading}};
                    const auto count = static_cast<std::uint32_t>(data->m_Schedule.m_PixelStatus.size());
                    encoder.DispatchProgrammable(*data->m_Pipeline->m_PrepareShading, bindings, (count + 63) / 64);
                });
            return shading;
        };
        const auto& schedule = m_Data->m_Schedule;
        if (m_Data->m_HistoryCopySource)
        {
            const auto source = import(*m_Data->m_HistoryCopySource->m_Probes);
            for (const auto& copy : schedule.m_HistoryCopies)
                graph.AddBufferCopyPass({"DiffuseGI.MigrateProbeHistory", source, probes,
                    static_cast<std::uint64_t>(copy.m_Source) * DiffuseGIProbeBytes,
                    static_cast<std::uint64_t>(copy.m_Destination) * DiffuseGIProbeBytes,
                    static_cast<std::uint64_t>(copy.m_Count) * DiffuseGIProbeBytes});
        }
        const auto movingBuffers = [&] {
            const auto& geometry = *m_Data->m_Geometry[1];
            return std::array{import(*geometry.m_MovingBuffers[0]->m_Buffer),
                import(*geometry.m_MovingBuffers[1]->m_Buffer), import(*geometry.m_MovingBuffers[2]->m_Buffer),
                import(*geometry.m_MovingBuffers[3]->m_Buffer)};
        };
        std::array<RenderGraphBufferHandle, 3> stable;
        if (m_StaticUpdate || !schedule.m_Updates.empty())
        {
            const auto& buffers = m_Data->m_Geometry[0]->m_Static.m_Buffers;
            stable = {import(*buffers[0]->m_Buffer), import(*buffers[1]->m_Buffer), import(*buffers[2]->m_Buffer)};
        }
        if (m_StaticUpdate && !m_StaticUpdate->m_bSubmitted)
        {
            const auto& update = *m_StaticUpdate;
            for (std::size_t slot = 0; slot < 3; ++slot)
                if (const auto& copy = update.m_CopySource[slot])
                    graph.AddBufferCopyPass({"DiffuseGI.CopyStaticArena", import(*copy->m_Buffer), stable[slot],
                        0, 0, copy->m_Buffer->GetDesc().m_SizeInBytes});
            RenderGraphComputePassDesc upload;
            upload.m_Name = "DiffuseGI.UploadStaticChunks";
            std::array<bool, 3> writes{};
            for (const auto& write : update.m_Writes) writes[write.m_Slot] = true;
            for (std::size_t slot = 0; slot < 3; ++slot)
                if (writes[slot]) upload.m_BufferUses.push_back({stable[slot], ResourceAccess::CopyDest});
            graph.AddComputePass(std::move(upload), [update = m_StaticUpdate, stable](RenderGraphComputeEncoder& encoder) {
                for (const auto& write : update->m_Writes)
                {
                    const auto offset = write.m_Chunk->m_Allocation->m_Offsets[write.m_Slot] + write.m_Start;
                    const auto bytes = std::span(write.m_Payload->m_Data[write.m_Slot]).subspan(
                        static_cast<std::size_t>(write.m_Start), static_cast<std::size_t>(write.m_Size));
                    encoder.UploadBufferRange(stable[write.m_Slot], offset, bytes);
                }
            });
        }
        std::array<RenderGraphBufferHandle, 4> moving;
        if (m_MovingUpdate || !schedule.m_Updates.empty())
            moving = movingBuffers();
        AddMovingGeometryUploadPass(graph, moving);
        if (schedule.m_Updates.empty() && schedule.m_LocalInvalidations.empty() && !m_Data->m_bUploadStatus)
            return shading;
        RenderGraphBufferHandle updates;
        RenderGraphBufferHandle invalidations;
        const auto updateBytes = m_Data->m_UpdateWords.size() * sizeof(std::uint32_t);
        const auto invalidationBytes = schedule.m_LocalInvalidations.size() * sizeof(std::uint32_t);
        if (updateBytes != 0)
            updates = import(*m_Data->m_Storage->m_UpdateIndices);
        RenderGraphComputePassDesc upload;
        upload.m_Name = "DiffuseGI.UploadProbeSchedule";
        if (updates.IsValid())
            upload.m_BufferUses.push_back({updates, ResourceAccess::CopyDest, {0, updateBytes}});
        if (invalidationBytes != 0)
        {
            // The set of probe records changes on every light removal. Recycle
            // the allocation by size class but expose only the initialized prefix.
            const auto capacity = std::bit_ceil(invalidationBytes);
            invalidations = graph.CreateBuffer({capacity, BufferUsage::Storage, "DiffuseGI.LocalInvalidations"});
            upload.m_BufferUses.push_back({invalidations, ResourceAccess::CopyDest, {0, invalidationBytes}});
        }
        if (m_Data->m_bUploadStatus)
            upload.m_BufferUses.push_back({probes, ResourceAccess::CopyDest,
                {m_Data->m_ProbeRecordsBytes, schedule.m_PixelStatus.size() * sizeof(std::uint32_t)}});
        graph.AddComputePass(std::move(upload), [data = m_Data, probes, updates, invalidations](RenderGraphComputeEncoder& encoder) {
            if (updates.IsValid())
                encoder.UploadBufferRange(updates, 0, std::as_bytes(std::span(data->m_UpdateWords)));
            if (data->m_bUploadStatus)
                encoder.UploadBufferRange(probes, data->m_ProbeRecordsBytes,
                    std::as_bytes(std::span(data->m_Schedule.m_PixelStatus)));
            if (invalidations.IsValid())
                encoder.UploadBufferRange(invalidations, 0, std::as_bytes(std::span(data->m_Schedule.m_LocalInvalidations)));
        });
        if (invalidations.IsValid())
            graph.AddComputePass({.m_Name = "DiffuseGI.RemoveLocalContributions", .m_BufferUses = {
                    {invalidations, ResourceAccess::ShaderResource, {0, invalidationBytes}},
                    {probes, ResourceAccess::UnorderedAccess, {0, m_Data->m_ProbeRecordsBytes}},
                }}, [data = m_Data, probes, invalidations, invalidationBytes](RenderGraphComputeEncoder& encoder) {
                const auto& constants = data->m_LocalInvalidationConstants;
                const std::array bindings{
                    RenderGraphShaderBinding{.m_Name = "DiffuseGIInvalidateLocal", .m_Constants = std::as_bytes(std::span(&constants, 1))},
                    RenderGraphShaderBinding{.m_Name = "LocalInvalidations", .m_Buffer = invalidations,
                        .m_BufferRange = {0, invalidationBytes}},
                    RenderGraphShaderBinding{.m_Name = "ProbeOutput", .m_Buffer = probes, .m_BufferRange = {0, data->m_ProbeRecordsBytes}},
                };
                encoder.DispatchProgrammable(*data->m_Pipeline->m_InvalidateLocal, bindings,
                    (constants.m_ProbeLayout[0] + DiffuseGITraceGroupSize - 1) / DiffuseGITraceGroupSize);
            });
        if (!updates.IsValid())
            return prepareShading();
        const auto directory = import(*m_Data->m_Geometry[0]->m_Static.m_Top->m_Buffer);
        const auto localLights = import(*m_Data->m_LocalLights->m_Buffer);
        const auto rays = graph.CreateBuffer({m_Data->m_RayScratchBytes, BufferUsage::Storage, "DiffuseGI.RayScratch"});
        RenderGraphComputePassDesc pass;
        pass.m_Name = "DiffuseGI.TraceProbes";
        for (const auto layer : {std::span<const RenderGraphBufferHandle>(stable), std::span<const RenderGraphBufferHandle>(moving)})
            for (const auto handle : layer)
                pass.m_BufferUses.push_back({handle, ResourceAccess::ShaderResource});
        pass.m_BufferUses.push_back({directory, ResourceAccess::ShaderResource});
        pass.m_BufferUses.push_back({localLights, ResourceAccess::ShaderResource});
        pass.m_BufferUses.push_back({updates, ResourceAccess::ShaderResource, {0, updateBytes}});
        pass.m_BufferUses.push_back({rays, ResourceAccess::UnorderedAccess});
        graph.AddComputePass(std::move(pass), [data = m_Data, stable, moving, directory, localLights, rays, updates, updateBytes](RenderGraphComputeEncoder& encoder) {
            const auto traceConstants = data->m_TraceDispatch.ForTrace(data->m_Constants);
            const std::array bindings{
                RenderGraphShaderBinding{.m_Name = "DiffuseGIUpdate", .m_Constants = std::as_bytes(std::span(&traceConstants, 1))},
                RenderGraphShaderBinding{.m_Name = "TraceNodes", .m_Buffer = stable[0]},
                RenderGraphShaderBinding{.m_Name = "TraceTriangles", .m_Buffer = stable[1]},
                RenderGraphShaderBinding{.m_Name = "TraceOpacity", .m_Buffer = stable[2]},
                RenderGraphShaderBinding{.m_Name = "StaticTraceDirectory", .m_Buffer = directory},
                RenderGraphShaderBinding{.m_Name = "MovingTraceNodes", .m_Buffer = moving[0]},
                RenderGraphShaderBinding{.m_Name = "MovingTraceTriangles", .m_Buffer = moving[1]},
                RenderGraphShaderBinding{.m_Name = "MovingTraceOpacity", .m_Buffer = moving[2]},
                RenderGraphShaderBinding{.m_Name = "MovingTraceDirectory", .m_Buffer = moving[3]},
                RenderGraphShaderBinding{.m_Name = "ProbeUpdates", .m_Buffer = updates, .m_BufferRange = {0, updateBytes}},
                RenderGraphShaderBinding{.m_Name = "GILocalLights", .m_Buffer = localLights},
                RenderGraphShaderBinding{.m_Name = "RayOutput", .m_Buffer = rays},
            };
            encoder.DispatchProgrammable(*data->m_Pipeline->m_Trace, bindings, data->m_TraceDispatch.m_Groups);
        });
        graph.AddComputePass({.m_Name = "DiffuseGI.ReduceProbes", .m_BufferUses = {
                {updates, ResourceAccess::ShaderResource, {0, updateBytes}},
                {rays, ResourceAccess::ShaderResource},
                {probes, ResourceAccess::UnorderedAccess, {0, m_Data->m_ProbeRecordsBytes}},
            }}, [data = m_Data, rays, updates, probes, updateBytes](RenderGraphComputeEncoder& encoder) {
            const std::array bindings{
                RenderGraphShaderBinding{.m_Name = "DiffuseGIUpdate", .m_Constants = std::as_bytes(std::span(&data->m_Constants, 1))},
                RenderGraphShaderBinding{.m_Name = "ProbeUpdates", .m_Buffer = updates, .m_BufferRange = {0, updateBytes}},
                RenderGraphShaderBinding{.m_Name = "RayInput", .m_Buffer = rays},
                RenderGraphShaderBinding{.m_Name = "ProbeOutput", .m_Buffer = probes, .m_BufferRange = {0, data->m_ProbeRecordsBytes}},
            };
            encoder.DispatchProgrammable(*data->m_Pipeline->m_Reduce, bindings, data->m_Constants.m_TraceBatch[0]);
        });
        return prepareShading();
    }

    void DiffuseGIFrame::Commit() noexcept
    {
        CommitMovingGeometry();
        if (m_StaticUpdate) m_StaticUpdate->m_bSubmitted = true;
        m_Data->m_bSubmitted = true;
    }

    class DiffuseGIViewWork final
    {
      public:
        Vector3 m_Origin;
        float m_Cell = 0;
        std::uint32_t m_Interval = 0;
        std::uint64_t m_Frame = 0;
        std::uint64_t m_DynamicSignature = HashSeed;
        std::array<std::uint64_t, 2> m_Signatures{HashSeed, HashSeed};
        std::vector<std::pair<std::size_t, std::uint64_t>> m_MovingSources;
        std::array<std::vector<const RenderPrimitive*>, 2> m_Layers;
        std::vector<std::size_t> m_StaticSources;
        std::vector<GIProbeSource> m_Sources;
        TraceBounds m_Bounds;
        bool m_bPendingView = false;
        double m_GatherMs = 0;
        // Declared last: destruction also joins on exceptions in shadow preparation.
        std::future<DiffuseGIStats> m_Refit;
    };

    namespace
    {
        void RefitView(MovingLayout& layout, const DiffuseGIViewWork& view, Vector3 traceOrigin,
                       Ant::SharedPtr<DiffuseGIRefitWorkers>& workers, DiffuseGIStats& stats)
        {
            const auto& movingPrimitives = view.m_Layers[1];
            const auto movingFrame = view.m_Frame;
            const auto skinInterval = view.m_Interval;
            ScheduleSkinSlots(layout, movingPrimitives, skinInterval);
            for (std::size_t i = 0; i < layout.m_Entries.size(); ++i)
            {
                auto& entry = *layout.m_Entries[i];
                const auto& primitive = *movingPrimitives[i];
                if (entry.m_Nodes.empty()) continue;
                const bool changed = entry.m_Transform != primitive.m_TransformRevision || entry.m_Pose != primitive.m_SkinPoseRevision;
                if (!changed) continue;
                const bool largeMove = (primitive.m_LocalToWorld.TransformPoint(Vector3::Zero()) -
                    entry.m_UsedTransform.TransformPoint(Vector3::Zero())).LengthSquared() > 0.25 * 0.25;
                const bool sampleSlot = movingFrame % skinInterval == layout.m_SkinSlots[i];
                if (primitive.m_SkinPalette && !largeMove && !sampleSlot && movingFrame - entry.m_PoseFrame < skinInterval) continue;
                if (TranslateMovingEntry(entry, primitive, traceOrigin, movingFrame))
                {
                    ++stats.m_DynamicTranslatedPrimitives;
                    stats.m_DynamicTranslatedTriangles += entry.m_Faces.size();
                    continue;
                }
                stats.m_DynamicBatchedRefits += RefitMovingEntry(entry, primitive, traceOrigin, movingFrame, workers, stats);
                entry.m_bPendingUpload = true;
                ++stats.m_DynamicRefitPrimitives;
            }
        }
    }

    Ant::SharedPtr<DiffuseGIViewWork> DiffuseGI::BeginView(const RenderScene& scene,
        Vector3 renderOrigin, float skinCellOption, std::uint32_t skinIntervalOption)
    {
        if (scene.GetPrimitiveCount() == 0) return {};
        const auto begin = std::chrono::steady_clock::now();
        auto work = Ant::MakeShared<DiffuseGIViewWork>();
        work->m_Origin = renderOrigin;
        work->m_Cell = Asset::EffectiveSkinGICell(skinCellOption);
        work->m_Interval = std::clamp(skinIntervalOption, 1u, 16u);
        work->m_Frame = ++m_MovingFrame;
        auto& signatures = work->m_Signatures;
        auto& movingSignature = work->m_DynamicSignature;
        Hash(movingSignature, std::bit_cast<std::uint32_t>(work->m_Cell));
        auto& movingSources = work->m_MovingSources;
        auto& staticSources = work->m_StaticSources;
        auto& sceneLayers = work->m_Layers;
        auto& probeSources = work->m_Sources;
        auto& bounds = work->m_Bounds;
        probeSources.reserve(scene.GetPrimitiveCount());
        scene.ForEachPrimitive([&](const RenderPrimitive& primitive) {
            // Known moving assemblies join the dynamic BVH at scene activation.
            // Unannounced motion still migrates automatically on the first change.
            const std::size_t layer = primitive.m_bMotionExpected || primitive.m_LastMovedSerial != 0 ||
                                      primitive.m_SkinPalette ? 1 : 0;
            sceneLayers[layer].push_back(&primitive);
            auto& signature = signatures[layer];
            std::uint64_t sourceSignature = HashSeed;
            const auto appendSignature = [&](std::uint64_t value) {
                Hash(signature, value);
                Hash(sourceSignature, value);
            };
            appendSignature(primitive.m_Id.m_Index);
            appendSignature(primitive.m_Id.m_Generation);
            appendSignature(primitive.m_Id.m_Epoch);
            appendSignature(primitive.m_StaticMeshRevision);
            appendSignature(primitive.m_MaterialRevision);
            appendSignature(static_cast<bool>(primitive.m_SkinPalette));
            appendSignature(reinterpret_cast<std::uintptr_t>(primitive.m_StaticMesh.Get()));
            appendSignature(reinterpret_cast<std::uintptr_t>(primitive.m_MaterialResource.Get()));
            for (const auto& section : primitive.m_SectionMaterials)
                appendSignature(reinterpret_cast<std::uintptr_t>(section.Get()));
            for (const float color : {primitive.m_MaterialBaseColor.R(), primitive.m_MaterialBaseColor.G(),
                                     primitive.m_MaterialBaseColor.B(), primitive.m_MaterialBaseColor.A()})
                appendSignature(std::bit_cast<std::uint32_t>(color));
            if (layer == 1)
            {
                Hash(movingSignature, sourceSignature);
                movingSources.emplace_back(probeSources.size(), sourceSignature);
            }
            else
                staticSources.push_back(probeSources.size());
            appendSignature(primitive.m_TransformRevision);
            appendSignature(primitive.m_SkinPoseRevision);
            const auto box = primitive.m_WorldBounds.ToBox();
            probeSources.push_back({.m_Id = primitive.m_Id, .m_Bounds = box, .m_Signature = sourceSignature,
                .m_bMoving = layer == 1});
            bounds.Include(box.Min());
            bounds.Include(box.Max());
        });

        if (!m_Geometry[0] || (renderOrigin - m_TraceOrigin).LengthSquared() > 4096.0 * 4096.0)
        {
            auto center = (bounds.m_Min + bounds.m_Max) * 0.5;
            if ((center - renderOrigin).LengthSquared() > 4096.0 * 4096.0)
                center = renderOrigin;
            m_TraceOrigin = {std::floor(center.X()), std::floor(center.Y()), std::floor(center.Z())};
            m_Geometry = {};
            m_PendingMovingUpdate.Reset();
            m_StaticCache.Reset();
        }
        // If a frame aborted between refit and publication its dirty CPU layout
        // must not masquerade as the last GPU contents.
        if (m_bUnpublishedRefit)
        {
            m_Geometry[1].Reset();
            m_PendingMovingUpdate.Reset();
            m_bUnpublishedRefit = false;
        }
        // A previously prepared, unsubmitted view may still own an update for this buffer.
        // Give a new view separate storage so command-list recording order cannot put it back in time.
        work->m_bPendingView = (m_Data && !m_Data->m_bSubmitted && m_Data->m_Geometry[1] == m_Geometry[1]) ||
            (m_PendingMovingUpdate && !m_PendingMovingUpdate->m_bSubmitted);
        if (m_PendingMovingUpdate && m_PendingMovingUpdate->m_bSubmitted)
        {
            for (const auto& entry : m_Geometry[1]->m_Moving->m_Entries) entry->m_bPendingUpload = false;
            m_PendingMovingUpdate.Reset();
        }
        work->m_GatherMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
        static const bool overlap = !RefitFlag("ANT_GI_DISABLE_VIEW_OVERLAP");
        if (overlap && !work->m_bPendingView && m_Geometry[1] && m_Geometry[1]->m_Signature == movingSignature &&
            m_RefitWorkers && m_Geometry[1]->m_TriangleCount >= BatchedRefitMinTriangles &&
            std::ranges::any_of(sceneLayers[1], [](const RenderPrimitive* p) { return p->m_SkinPalette != nullptr; }))
        {
            // Only immutable primitive inputs and an exclusive CPU layout cross
            // this boundary. RHI calls and graph mutations stay on the render thread.
            auto job = [this, view = work.Get()] {
                DiffuseGIStats refit{};
                RefitView(*m_Geometry[1]->m_Moving, *view, m_TraceOrigin, m_RefitWorkers, refit);
                return refit;
            };
            try
            {
                work->m_Refit = std::async(std::launch::async, job);
                m_bUnpublishedRefit = true;
            }
            catch (const std::system_error&) {} // Join point runs the same refit synchronously.
        }
        return work;
    }

    Ant::SharedPtr<DiffuseGIFrame> DiffuseGI::Prepare(
        IRHIDevice& device, DiffuseGIViewWork& work, float spacingOption, std::uint32_t probeBudget, bool secondBounce,
        std::span<const LocalLight> localLights, const Asset::TextureAsset* environment,
        const DaylightSettings* daylight, ForwardLightUniformData& light, DiffuseGIStats& stats)
    {
        const auto begin = std::chrono::steady_clock::now();
        const auto& signatures = work.m_Signatures;
        const auto& sceneLayers = work.m_Layers;
        const auto& staticSources = work.m_StaticSources;
        auto& probeSources = work.m_Sources;
        const auto& bounds = work.m_Bounds;
        const auto& movingSources = work.m_MovingSources;
        const auto renderOrigin = work.m_Origin;
        const auto movingFrame = work.m_Frame;
        const auto movingSignature = work.m_DynamicSignature;
        const auto priorViewUnsubmitted = work.m_bPendingView;
        const float skinCell = work.m_Cell;
        stats.m_DynamicSkinCell = skinCell;
        stats.m_DynamicSkinInterval = work.m_Interval;
        if (!m_StaticCache)
            m_StaticCache = Ant::MakeShared<DiffuseGIStaticCache>();
        auto staticGeometry = Ant::MakeShared<DiffuseGIGeometry>();
        staticGeometry->m_Signature = signatures[0];
        staticGeometry->m_Static = m_StaticCache->Prepare(device, sceneLayers[0], m_TraceOrigin, probeBudget == 0, stats, m_PreviewCache.Get());
        auto staticUpdate = std::move(staticGeometry->m_Static.m_Update);
        const auto& staticView = staticGeometry->m_Static;
        staticGeometry->m_NodeCount = staticView.m_Nodes;
        staticGeometry->m_TriangleCount = staticView.m_Triangles;
        staticGeometry->m_Bytes = staticView.m_ActiveBytes;
        for (std::size_t i = 0; i < sceneLayers[0].size(); ++i)
        {
            const auto& primitive = *sceneLayers[0][i];
            probeSources[staticSources[i]].m_bPending = !staticView.m_Ready[i];
            if (!primitive.GetVirtualGeometry() || staticView.m_InstanceTriangles[i] == 0)
                continue;
            staticGeometry->m_VirtualProxyTriangles += staticView.m_InstanceTriangles[i];
            const auto& vg = *primitive.GetVirtualGeometry();
            if (vg.m_DetailTriangles)
            {
                staticGeometry->m_VirtualReferenceTriangles += vg.m_DetailTriangles;
                const float bound = CanTraceRelief(primitive) ? static_cast<float>(
                    2.0 * primitive.m_StaticMesh->GetLocalBounds().BoxExtent().Z()) + vg.m_MaxResidentError : vg.m_MaxResidentError;
                staticGeometry->m_VirtualProxyMaxLocalError = std::max(staticGeometry->m_VirtualProxyMaxLocalError, bound);
                continue;
            }
            for (const auto& cluster : primitive.GetVirtualGeometry()->m_GeometryClusters)
            {
                if (cluster.m_Lods.empty())
                    continue;
                staticGeometry->m_VirtualReferenceTriangles += cluster.m_Lods.back().m_IndexCount / 3;
                staticGeometry->m_VirtualProxyMaxLocalError =
                    std::max(staticGeometry->m_VirtualProxyMaxLocalError, cluster.m_Lods.front().m_Error);
            }
        }
        m_Geometry[0] = std::move(staticGeometry);
        const auto movingBegin = std::chrono::steady_clock::now();
        const auto& movingPrimitives = sceneLayers[1];
        const auto refitMoving = [&](MovingLayout& layout) {
            if (work.m_Refit.valid())
            {
                const auto refit = work.m_Refit.get();
                stats.m_DynamicBatchedRefits += refit.m_DynamicBatchedRefits;
                stats.m_DynamicRefitPrimitives += refit.m_DynamicRefitPrimitives;
                stats.m_DynamicTranslatedPrimitives += refit.m_DynamicTranslatedPrimitives;
                stats.m_DynamicTranslatedTriangles += refit.m_DynamicTranslatedTriangles;
                stats.m_MovingPoseMilliseconds += refit.m_MovingPoseMilliseconds;
            }
            else RefitView(layout, work, m_TraceOrigin, m_RefitWorkers, stats);
        };
        if (!m_Geometry[1] || m_Geometry[1]->m_Signature != movingSignature || priorViewUnsubmitted)
        {
            auto geometry = Ant::MakeShared<DiffuseGIGeometry>();
            geometry->m_Signature = movingSignature;
            const auto* previous = m_Geometry[1] ? &*m_Geometry[1]->m_Moving : nullptr;
            geometry->m_Moving = BuildMovingLayout(movingPrimitives, m_TraceOrigin, skinCell, movingFrame,
                m_RefitWorkers, movingSources, previous, m_Warmup.Get(), stats, m_PreviewCache.Get());
            auto& layout = *geometry->m_Moving;
            if (priorViewUnsubmitted)
            {
                // The first graph may not have recorded its CPU uploads yet.
                // Detach retained poses before advancing even one more frame.
                for (auto& entry : layout.m_Entries)
                    if (entry->m_bPendingUpload)
                        entry = Ant::MakeShared<MovingEntry>(*entry);
            }
            refitMoving(layout);
            geometry->m_TriangleCount = layout.m_TriangleCount;
            geometry->m_NodeCount = layout.m_NodeCount;
            for (std::size_t i = 0; i < layout.m_Entries.size(); ++i)
            {
                const auto& entry = *layout.m_Entries[i];
                const auto& primitive = *movingPrimitives[i];
                if (entry.m_Nodes.empty() || !primitive.GetVirtualGeometry()) continue;
                geometry->m_VirtualProxyTriangles += entry.m_Prototype->m_Faces.size();
                for (const auto& cluster : primitive.GetVirtualGeometry()->m_GeometryClusters)
                {
                    if (cluster.m_Lods.empty()) continue;
                    geometry->m_VirtualReferenceTriangles += cluster.m_Lods.back().m_IndexCount / 3;
                    geometry->m_VirtualProxyMaxLocalError = std::max(geometry->m_VirtualProxyMaxLocalError,
                                                                   cluster.m_Lods.front().m_Error);
                }
            }
            const auto publishBegin = std::chrono::steady_clock::now();
            auto update = Ant::MakeShared<DiffuseGIMovingUpload>();
            const auto* committed = priorViewUnsubmitted ? nullptr : m_Geometry[1].Get();
            PublishMovingLayout(device, *geometry, committed, *update, stats);
            PublishMovingDirectory(device, *geometry, committed, *update, stats);
            m_PendingMovingUpdate = FinalizeMovingUpload(std::move(update), stats);
            if (!m_PendingMovingUpdate)
                for (const auto& entry : layout.m_Entries) entry->m_bPendingUpload = false;
            stats.m_MovingPublicationMilliseconds = std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - publishBegin).count();
            ++stats.m_DynamicTopologyBuilds;
            if (m_Geometry[1])
            {
                auto& retired = m_Geometry[1]->m_Moving;
                if (m_RefitWorkers && retired && retired->m_TriangleCount >= BatchedRefitMinTriangles)
                    m_RefitWorkers->Retire(std::move(*retired));
                retired.reset();
            }
            m_Geometry[1] = std::move(geometry);
        }
        else
        {
            auto& layout = *m_Geometry[1]->m_Moving;
            refitMoving(layout);
            if (stats.m_DynamicRefitPrimitives || stats.m_DynamicTranslatedPrimitives)
            {
                const auto publishBegin = std::chrono::steady_clock::now();
                auto update = Ant::MakeShared<DiffuseGIMovingUpload>();
                PendingMovingRanges(device, layout, *update, stats);
                PublishMovingDirectory(device, *m_Geometry[1], m_Geometry[1].Get(), *update, stats);
                m_PendingMovingUpdate = FinalizeMovingUpload(std::move(update), stats);
                stats.m_MovingPublicationMilliseconds = std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - publishBegin).count();
            }
        }
        m_bUnpublishedRefit = false;
        const auto& movingLayout = *m_Geometry[1]->m_Moving;
        for (std::size_t i = 0; i < movingLayout.m_Entries.size(); ++i)
        {
            const auto& entry = *movingLayout.m_Entries[i];
            auto [row, signature] = movingSources[i];
            auto& source = probeSources[row];
            Hash(signature, std::bit_cast<std::uint32_t>(skinCell));
            source.m_SurfaceSignature = signature;
            source.m_TransformRevision = entry.m_Transform;
            source.m_bSkinned = static_cast<bool>(movingPrimitives[i]->m_SkinPalette);
            source.m_InstanceOrigin = entry.m_UsedTransform.TransformPoint(Vector3::Zero());
            source.m_PoseMotion = std::sqrt(entry.m_PoseMotionSquared);
            Hash(signature, entry.m_Transform);
            Hash(signature, entry.m_Pose);
            source.m_Signature = signature;
            if (!entry.m_Nodes.empty())
            {
                const auto box = MovingBounds(entry);
                source.m_Bounds = Box(box.m_Min + m_TraceOrigin, box.m_Max + m_TraceOrigin);
            }
        }
        DescribeMovingLayout(movingLayout, movingPrimitives, movingFrame, stats);
        if (stats.m_MovingGeometryUploadBytes || stats.m_DynamicTopologyBuilds)
            stats.m_MovingBuildMilliseconds = std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - movingBegin).count();
        stats.m_GeometryUploadBytes = stats.m_StaticGeometryUploadBytes + stats.m_MovingGeometryUploadBytes;
        if (stats.m_GeometryUploadBytes > 0)
            stats.m_BuildMilliseconds = work.m_GatherMs + std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - begin).count();
        if (m_PreviewCache) stats.m_PreviewCacheBytes = m_PreviewCache->Size();
        stats.m_BvhNodes = m_Geometry[0]->m_NodeCount + m_Geometry[1]->m_NodeCount +
            static_cast<std::uint32_t>(m_Geometry[1]->m_MovingDirectory.size());
        stats.m_TracedTriangles = m_Geometry[0]->m_TriangleCount + m_Geometry[1]->m_TriangleCount;
        stats.m_MovingTracedTriangles = m_Geometry[1]->m_TriangleCount;
        stats.m_GeometryBytes = m_Geometry[0]->m_Bytes + m_Geometry[1]->m_Bytes;
        for (const auto& buffer : m_Geometry[1]->m_MovingBuffers)
            stats.m_DynamicMovingArenaBytes += buffer->m_Buffer->GetDesc().m_SizeInBytes;
        stats.m_VirtualProxyTriangles = m_Geometry[0]->m_VirtualProxyTriangles + m_Geometry[1]->m_VirtualProxyTriangles;
        stats.m_VirtualReferenceTriangles = m_Geometry[0]->m_VirtualReferenceTriangles + m_Geometry[1]->m_VirtualReferenceTriangles;
        stats.m_VirtualProxyMaxLocalError = std::max(m_Geometry[0]->m_VirtualProxyMaxLocalError,
            m_Geometry[1]->m_VirtualProxyMaxLocalError);
        if (!stats.m_TracedTriangles && !stats.m_StaticChunksPending && !staticUpdate)
            return {};

        const double spacing = std::isfinite(spacingOption) ? std::clamp(spacingOption, 0.25f, 8.0f) : 2.0;
        const auto previous = m_Data && m_Data->m_bSubmitted ? m_Data : nullptr;
        auto x = Grid(bounds.m_Min.X(), bounds.m_Max.X(), renderOrigin.X(), spacing, 17);
        auto y = Grid(bounds.m_Min.Y(), bounds.m_Max.Y(), renderOrigin.Y(), spacing, 17);
        auto z = Grid(bounds.m_Min.Z(), bounds.m_Max.Z(), renderOrigin.Z(), spacing, 13);
        if (previous && probeBudget != 0 && previous->m_Schedule.m_History.m_Grid.m_Spacing == spacing)
        {
            const auto& old = previous->m_Schedule.m_History.m_Grid;
            x = RetainSmallGrid(x, {old.m_Origin.X(), old.m_Size[0]}, spacing, 17);
            y = RetainSmallGrid(y, {old.m_Origin.Y(), old.m_Size[1]}, spacing, 17);
            z = RetainSmallGrid(z, {old.m_Origin.Z(), old.m_Size[2]}, spacing, 13);
        }
        const Vector3 probeWorldOrigin{x.m_Origin, y.m_Origin, z.m_Origin};
        const auto relative = probeWorldOrigin - m_TraceOrigin;
        const auto gpuLight = light.ToRHI();
        DiffuseGIUpdateConstants constants{};
        const auto skyStamp = secondBounce ? PackSkyLighting(light, environment, daylight, constants) : 0;
        constants.m_ProbeOriginSpacing[0] = static_cast<float>(relative.X());
        constants.m_ProbeOriginSpacing[1] = static_cast<float>(relative.Y());
        constants.m_ProbeOriginSpacing[2] = static_cast<float>(relative.Z());
        constants.m_ProbeOriginSpacing[3] = static_cast<float>(spacing);
        constants.m_ProbeGridAndNodes[0] = x.m_Count;
        constants.m_ProbeGridAndNodes[1] = y.m_Count;
        constants.m_ProbeGridAndNodes[2] = z.m_Count;
        constants.m_ProbeGridAndNodes[3] = m_Geometry[0]->m_Static.m_TopCount;
        constants.m_TraceDistanceAndBias[0] = static_cast<float>(
            std::clamp((bounds.m_Max - bounds.m_Min).Length() + spacing * 3.0, 16.0, 256.0));
        constants.m_TraceDistanceAndBias[1] = static_cast<float>(std::max(0.002, spacing * 0.006));
        constants.m_TraceDistanceAndBias[2] = secondBounce ? static_cast<float>(spacing * DiffuseGISecondaryRangeInCells) : 0.0f;
        constants.m_TraceDistanceAndBias[3] = gpuLight.m_LocalLightBufferOrigin[3];
        std::copy_n(gpuLight.m_DirectionAndEnabled, 4, constants.m_SunDirection);
        std::copy_n(gpuLight.m_ColorAndIntensity, 4, constants.m_SunRadiance);
        constants.m_TraceCounts[1] = DiffuseGIPrimaryRays;
        constants.m_TraceCounts[2] = DiffuseGIProbeBytes;
        constants.m_TraceCounts[3] = static_cast<std::uint32_t>(m_Geometry[1]->m_MovingDirectory.size());

        auto frame = Ant::MakeShared<DiffuseGIFrame>();
        frame->m_MovingUpdate = m_PendingMovingUpdate;
        if (!m_Pipeline)
        {
            const auto traceCode = LoadBuiltinShaderBytecode(BuiltinShader::DiffuseGIUpdate);
            const auto reduceCode = LoadBuiltinShaderBytecode(BuiltinShader::DiffuseGIReduce);
            const auto invalidateCode = LoadBuiltinShaderBytecode(BuiltinShader::DiffuseGIInvalidateLocal);
            const auto prepareCode = LoadBuiltinShaderBytecode(BuiltinShader::DiffuseGIPrepareShading);
            auto pipeline = Ant::MakeShared<DiffuseGIPipeline>();
            pipeline->m_Trace = device.CreateComputePipeline({{std::as_bytes(std::span(traceCode))}, "DiffuseGI.TraceProbes"});
            pipeline->m_Reduce = device.CreateComputePipeline({{std::as_bytes(std::span(reduceCode))}, "DiffuseGI.ReduceProbes"});
            pipeline->m_InvalidateLocal = device.CreateComputePipeline({{std::as_bytes(std::span(invalidateCode))}, "DiffuseGI.RemoveLocalContributions"});
            pipeline->m_PrepareShading = device.CreateComputePipeline({{std::as_bytes(std::span(prepareCode))}, "DiffuseGI.PrepareShading"});
            if (!pipeline->m_Trace || !pipeline->m_Reduce || !pipeline->m_InvalidateLocal || !pipeline->m_PrepareShading)
                throw std::runtime_error("could not create the diffuse GI probe pipelines");
            m_Pipeline = std::move(pipeline);
        }

        const GIProbeGrid grid{probeWorldOrigin, {x.m_Count, y.m_Count, z.m_Count}, spacing};
        // A separate backing cache is required when a second view is being built
        // before the first frame has submitted. Ordinary sequential views reuse it.
        const bool sameStorage = previous && grid.CanReuseStorage(previous->m_Schedule.m_History.m_Grid);
        auto data = Ant::MakeShared<DiffuseGIProbeData>();
        data->m_Geometry = m_Geometry;
        data->m_Pipeline = m_Pipeline;
        data->m_Constants = constants;
        stats.m_ProbeCount = grid.Count();
        data->m_ProbeRecordsBytes = static_cast<std::uint64_t>(stats.m_ProbeCount) * DiffuseGIProbeBytes;
        const auto statusBytes = static_cast<std::uint64_t>(stats.m_ProbeCount) * sizeof(std::uint32_t);
        // RGB+sky, 4x4 moments with a one-texel octahedral gutter, confidence.
        // Only the transient shading copy carries the folded border.
        constexpr std::uint32_t shadingStride = 6 * 16 + 6 * 6 * 4 + 16;
        const auto historyBytes = data->m_ProbeRecordsBytes + statusBytes;
        const auto shadingBytes = static_cast<std::uint64_t>(stats.m_ProbeCount) * shadingStride;
        stats.m_ProbeBufferBytes = historyBytes + shadingBytes;
        auto& storage = data->m_Storage;
        if (sameStorage)
            storage = previous->m_Storage;
        else
        {
            storage = Ant::MakeShared<DiffuseGIProbeStorage>();
            storage->m_Shading = device.CreateBuffer({shadingBytes, BufferUsage::Storage, "DiffuseGI.Shading"});
            storage->m_Probes = device.CreateBuffer({historyBytes, BufferUsage::Storage, "DiffuseGI.ProbeCache"});
            storage->m_UpdateIndices = device.CreateBuffer({
                statusBytes + sizeof(DiffuseGIRayOrder), BufferUsage::Storage, "DiffuseGI.ProbeUpdates"});
            if (!storage->m_Probes || !storage->m_UpdateIndices || !storage->m_Shading)
                throw std::runtime_error("could not allocate the diffuse GI probe cache");
        }
        const auto sunDirection = light.m_bEnabled && light.m_Intensity > 0 ? light.m_Direction.Normalized() : Vector3::Zero();
        const auto probeRenderOrigin = probeWorldOrigin - renderOrigin;
        light.m_DiffuseGIOriginAndSpacing = {static_cast<float>(probeRenderOrigin.X()),
            static_cast<float>(probeRenderOrigin.Y()), static_cast<float>(probeRenderOrigin.Z()), static_cast<float>(spacing)};
        light.m_DiffuseGIGrid = {x.m_Count, y.m_Count, z.m_Count, shadingStride};
        light.m_bUseUnlitFallback = false;
        frame->m_Data = data;
        frame->m_StaticUpdate = std::move(staticUpdate);
        // Probe selection consumes the final refitted bounds. It neither
        // reads shadow residency nor records commands. Own the inputs until
        // the render thread has finished preparing local shadows and VG.
        auto& pending = frame->m_ProbeWork;
        pending = Ant::MakeShared<DiffuseGIProbeWork>();
        pending->m_Device = &device;
        pending->m_Previous = previous;
        pending->m_TraceOrigin = m_TraceOrigin;
        pending->m_Stats = stats;
        auto schedule = [job = pending.Get(), grid, sources = std::move(probeSources),
                         stamp = DirectionalLightingStamp(gpuLight), sunDirection, renderOrigin,
                         number = ++m_ProbeFrame, probeBudget, exposeSky = light.m_bDiffuseGISkyVisibility,
                         lights = std::vector<LocalLight>(localLights.begin(), localLights.end()),
                         distance = constants.m_TraceDistanceAndBias[0], secondBounce, skyStamp,
                         sky = constants.m_SkyZenith[3] > 0]() mutable {
            const auto start = std::chrono::steady_clock::now();
            const auto* history = job->m_Previous ? &job->m_Previous->m_Schedule.m_History : nullptr;
            auto result = ScheduleGIProbes(history, grid, std::move(sources), stamp, sunDirection, renderOrigin,
                number, probeBudget, job->m_Stats, exposeSky, lights, distance, secondBounce, skyStamp, sky);
            job->m_Stats.m_ProbeScheduleMilliseconds =
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            return result;
        };
        static const bool overlap = !RefitFlag("ANT_GI_DISABLE_PROBE_OVERLAP");
        const bool concurrent = overlap && previous && probeBudget && stats.m_ProbeCount >= 1024;
        // Allow a deferred launch when worker creation is unavailable. For
        // small or initial views, run inline and avoid an extra worker.
        if (concurrent)
            pending->m_Result = std::async(std::launch::async | std::launch::deferred, std::move(schedule));
        else
        {
            data->m_Schedule = schedule();
            frame->FinishProbeSchedule(light, stats);
        }
        m_Data = std::move(data);
        return frame;
    }

    void DiffuseGIFrame::FinishProbeSchedule(ForwardLightUniformData& light, DiffuseGIStats& stats)
    {
        auto job = std::move(m_ProbeWork);
        if (!job) return;
        auto& data = m_Data;
        if (job->m_Result.valid())
            data->m_Schedule = job->m_Result.get();
        stats = job->m_Stats;
        auto& device = *job->m_Device;
        const auto& previous = job->m_Previous;
        const auto traceOrigin = job->m_TraceOrigin;
        const auto statusBytes = static_cast<std::uint64_t>(stats.m_ProbeCount) * sizeof(std::uint32_t);
        const bool sameStorage = previous && previous->m_Storage.Get() == data->m_Storage.Get();
        if (!data->m_Schedule.m_HistoryCopies.empty())
            data->m_HistoryCopySource = previous->m_Storage;
        data->m_bUploadStatus = !sameStorage ||
            previous->m_Schedule.m_PixelStatus != data->m_Schedule.m_PixelStatus;
        data->m_Constants.m_TraceCounts[0] = stats.m_LocalLightCount;
        auto& invalidation = data->m_LocalInvalidationConstants;
        invalidation.m_ProbeLayout[0] = static_cast<std::uint32_t>(data->m_Schedule.m_LocalInvalidations.size());
        invalidation.m_ProbeLayout[1] = DiffuseGIProbeBytes;
        std::ranges::copy(data->m_Schedule.m_RemovedLights, invalidation.m_RemovedLights);
        if (previous && previous->m_LocalLights && !stats.m_AddedLocalLights && !stats.m_RemovedLocalLights &&
            traceOrigin.Equals(previous->m_LocalLights->m_TraceOrigin, 0.0))
            data->m_LocalLights = previous->m_LocalLights;
        if (!data->m_Schedule.m_Updates.empty())
        {
            if (!data->m_LocalLights)
            {
                const auto& worldLights = data->m_Schedule.m_History.m_LocalLights;
                if (worldLights.size() > std::numeric_limits<std::uint32_t>::max() / sizeof(PackedLocalLight))
                    throw std::runtime_error("diffuse GI local lights exceed the shader buffer address range");
                // Raw SRVs need storage even when the shader's light count is zero.
                std::vector<PackedLocalLight> packed(std::max<std::size_t>(1, worldLights.size()));
                std::ranges::transform(worldLights, packed.begin(), [&](const auto& local) {
                    return local.PackForTrace(traceOrigin);
                });
                stats.m_LocalLightUploadBytes = packed.size() * sizeof(PackedLocalLight);
                data->m_LocalLights = Ant::MakeShared<DiffuseGILocalLightBuffer>(
                    Upload(device, packed, "DiffuseGI.LocalLights"), traceOrigin);
            }
            data->m_UpdateWords = data->m_Schedule.m_Updates;
            data->m_UpdateWords.insert(data->m_UpdateWords.end(), DiffuseGIRayOrder.begin(), DiffuseGIRayOrder.end());
        }
        stats.m_ProbeScheduleUploadBytes = data->m_UpdateWords.size() * sizeof(std::uint32_t) +
            (data->m_bUploadStatus ? statusBytes : 0) + data->m_Schedule.m_LocalInvalidations.size() * sizeof(std::uint32_t);
        const auto scheduledProbes = static_cast<std::uint32_t>(data->m_Schedule.m_Updates.size());
        const auto raySlots = static_cast<std::uint64_t>(scheduledProbes) * DiffuseGIPrimaryRays;
        stats.m_RayScratchBytes = data->m_RayScratchBytes = raySlots * DiffuseGIRayResultBytes +
            stats.m_SecondaryRayBudget * DiffuseGISecondaryRayResultBytes;
        data->m_TraceDispatch = DiffuseGITraceDispatch::Plan(scheduledProbes, DiffuseGIPrimaryRays);
        stats.m_RayDispatchGroups = data->m_TraceDispatch.m_Groups;
        const auto& offset = data->m_Schedule.m_History.m_Grid.m_PhysicalOffset;
        data->m_Constants.m_TraceBatch[0] = scheduledProbes;
        std::copy(offset.begin(), offset.end(), data->m_Constants.m_TraceBatch + 1);
        light.m_DiffuseGIGridOffset = {offset[0], offset[1], offset[2], 0};
    }
}
