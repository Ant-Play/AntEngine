#include "Actor.h"
#include "DirectionalLightComponent.h"
#include "MaterialAsset.h"
#include "Memory/Memory.h"
#include "NullRHI.h"
#include "RHIBackend.h"
#include "RenderAssetResolver.h"
#include "SceneRenderer.h"
#include "StaticMeshAsset.h"
#include "StaticMeshComponent.h"
#include "TextureAsset.h"
#include "World.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <new>
#include <stdexcept>
#if defined(_WIN32)
#include <malloc.h>
#endif

namespace
{
    thread_local bool measureAllocations = false;
    thread_local std::uint64_t newCalls = 0;

    void* Allocate(std::size_t size, std::size_t alignment = 0)
    {
        if (measureAllocations)
            ++newCalls;
        size = std::max<std::size_t>(size, 1);
        void* pointer;
        if (!alignment)
            pointer = std::malloc(size);
#if defined(_WIN32)
        else
            pointer = _aligned_malloc(size, alignment);
#else
        else
            pointer =
                std::aligned_alloc(alignment, ((size + alignment - 1) / alignment) * alignment);
#endif
        if (!pointer)
            throw std::bad_alloc();
        return pointer;
    }
    void FreeAligned(void* pointer) noexcept
    {
#if defined(_WIN32)
        _aligned_free(pointer);
#else
        std::free(pointer);
#endif
    }
} // namespace
void* operator new(std::size_t n)
{
    return Allocate(n);
}
void* operator new[](std::size_t n)
{
    return Allocate(n);
}
void* operator new(std::size_t n, std::align_val_t a)
{
    return Allocate(n, static_cast<std::size_t>(a));
}
void* operator new[](std::size_t n, std::align_val_t a)
{
    return Allocate(n, static_cast<std::size_t>(a));
}
void operator delete(void* p) noexcept
{
    std::free(p);
}
void operator delete[](void* p) noexcept
{
    std::free(p);
}
void operator delete(void* p, std::size_t) noexcept
{
    std::free(p);
}
void operator delete[](void* p, std::size_t) noexcept
{
    std::free(p);
}
void operator delete(void* p, std::align_val_t) noexcept
{
    FreeAligned(p);
}
void operator delete[](void* p, std::align_val_t) noexcept
{
    FreeAligned(p);
}
void operator delete(void* p, std::size_t, std::align_val_t) noexcept
{
    FreeAligned(p);
}
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept
{
    FreeAligned(p);
}

namespace
{
    using namespace Ant;
    using namespace Ant::Asset;
    using namespace Ant::Math;
    using namespace Ant::Render;
    constexpr unsigned PrimitiveCount = ANT_SCALE_PRIMITIVES, LightCount = ANT_SCALE_LIGHTS,
                       DirtyCount = ANT_SCALE_DIRTY_PER_FRAME, Warmup = ANT_SCALE_WARMUP_FRAMES,
                       Samples = ANT_SCALE_MEASURED_FRAMES;
    constexpr std::uint32_t Seed = ANT_SCALE_SEED;
    constexpr std::array<double, 2> Centers = {-32.0, 29.0};
    constexpr double HalfWidth = 39.75, HalfHeight = 35.75;
    using Clock = std::chrono::steady_clock;
    using Series = std::array<double, Samples>;
    double Us(Clock::time_point a, Clock::time_point b)
    {
        return std::chrono::duration<double, std::micro>(b - a).count();
    }
    double Quantile(Series values, double q)
    {
        std::sort(values.begin(), values.end());
        return values[static_cast<std::size_t>(std::ceil(q * Samples)) - 1];
    }

    class Assets final : public IRenderAssetResolver
    {
      public:
        SharedPtr<StaticMeshAsset> mesh = MakeShared<StaticMeshAsset>(
            std::vector<StaticMeshVertex>{
                {Vector3(-0.2, -0.2, 0)}, {Vector3(0.2, -0.2, 0)}, {Vector3(0, 0.2, 0)}},
            std::vector<std::uint32_t>{0, 1, 2});
        SharedPtr<StaticMeshAsset> ResolveStaticMesh(AssetHandle h) const noexcept override
        {
            return h == AssetHandle(0, 1) ? mesh : nullptr;
        }
        SharedPtr<MaterialAsset> ResolveMaterial(AssetHandle) const noexcept override
        {
            return {};
        }
        SharedPtr<TextureAsset> ResolveTexture(AssetHandle) const noexcept override
        {
            return {};
        }
        std::uint64_t GetMutationRevision() const noexcept override
        {
            return 1;
        }
    };

    int Run()
    {
        Assets assets;
        NullRHI::RegisterNullBackend();
        auto device = RHI::CreateDevice({.m_Backend = RHI::RHIBackendType::Null});
        if (!device)
            throw std::runtime_error("NullRHI unavailable");
        Scene::World world;
        std::vector<Scene::StaticMeshComponent*> meshes;
        std::vector<Scene::ActorHandle> handles;
        std::vector<Vector3> positions;
        std::uint32_t rng = Seed;
        auto random = [&]() {
            rng = rng * 1664525u + 1013904223u;
            return rng >> 8;
        };
        for (unsigned i = 0; i < PrimitiveCount; ++i)
        {
            const auto h = world.SpawnActor("Primitive");
            auto& mesh = world.ResolveActor(h)->AddComponent<Scene::StaticMeshComponent>();
            mesh.SetLoadedStaticMeshHandle({0, 1});
            const double x = static_cast<int>(random() % 199) - 99;
            const double y = static_cast<int>(random() % 99) - 49;
            positions.emplace_back(x, y, 10 + random() % 31);
            mesh.SetRelativeLocation(positions.back());
            handles.push_back(h);
            meshes.push_back(&mesh);
        }
        for (unsigned i = 0; i < LightCount; ++i)
            world.ResolveActor(world.SpawnActor("Light"))
                ->AddComponent<Scene::DirectionalLightComponent>();
        SceneRenderer renderer;
        renderer.SetAssetManager(&assets);
        if (!renderer.Build(*device, world) || renderer.GetLastSyncStats().m_MeshUploads != 1 ||
            renderer.GetLastSyncStats().m_LightCount != LightCount)
            throw std::runtime_error("initial proxy extraction failed");
        const auto footprint = renderer.GetLastSyncStats().m_ProxyPayloadBytes;
        VisiblePrimitiveList visible[2];
        Matrix4x4 views[2];
        for (unsigned i = 0; i < 2; ++i)
            views[i] = Matrix4x4::Translation(Vector3(-Centers[i], 0, 0)) *
                       Matrix4x4::OrthographicLH(2 * HalfWidth, 2 * HalfHeight, 1, 100);
        Series idle{}, dirty{}, cull{}, resolve{};
        std::uint64_t visibleHash = 0, antAllocations = 0;
        std::uint64_t dirtyNew = 0, dirtyEngine = 0;
        for (unsigned frame = 0; frame < Warmup + Samples; ++frame)
        {
            for (unsigned k = 0; k < DirtyCount; ++k)
            {
                const auto index = (frame * 103u + k * 97u) % PrimitiveCount;
                positions[index] = positions[index] + Vector3(0.125, 0, 0);
                meshes[index]->SetRelativeLocation(positions[index]);
            }
            const bool measured = frame >= Warmup;
            const auto beforeDirtyAnt = Memory::GetStats().m_AllocationCount;
            const auto beforeDirtyNew = newCalls;
            measureAllocations = measured;
            auto t0 = Clock::now();
            if (!renderer.SyncWorld(*device, world))
                throw std::runtime_error("dirty sync failed");
            auto t1 = Clock::now();
            measureAllocations = false;
            if (measured)
            {
                dirtyNew += newCalls - beforeDirtyNew;
                dirtyEngine += Memory::GetStats().m_AllocationCount - beforeDirtyAnt;
            }
            const auto& changes = renderer.GetLastSyncStats();
            if (changes.m_FullScan || changes.m_ActorsVisited != DirtyCount ||
                changes.m_PrimitivesUpdated != DirtyCount || changes.m_MeshUploads ||
                changes.m_MaterialUploads)
                throw std::runtime_error(
                    "dirty sync touched unrelated proxies or rebuilt resources");
            const auto previousAlloc = Memory::GetStats().m_AllocationCount;
            measureAllocations = measured;
            const auto t2 = Clock::now();
            const bool ok = renderer.SyncWorld(*device, world);
            const auto t3 = Clock::now();
            for (unsigned i = 0; i < 2; ++i)
                renderer.QueryVisibility(views[i], visible[i]);
            const auto t4 = Clock::now();
            std::uint64_t hash = 1469598103934665603ull;
            for (const auto& view : visible)
                for (const auto id : view.m_Ids)
                {
                    const auto* proxy = renderer.ResolveProxy(id);
                    if (!proxy)
                        throw std::runtime_error("stale proxy in visible list");
                    hash = (hash ^ proxy->m_Key.m_Actor.m_Index) * 1099511628211ull;
                }
            const auto t5 = Clock::now();
            measureAllocations = false;
            if (measured)
                antAllocations += Memory::GetStats().m_AllocationCount - previousAlloc;
            if (!ok || renderer.GetLastSyncStats().m_FullScan ||
                renderer.GetLastSyncStats().m_ActorsVisited != 0)
                throw std::runtime_error("unchanged world was traversed");
            // Independent axis-aligned box oracle, including ordering, for both views.
            for (unsigned v = 0; v < 2; ++v)
            {
                std::size_t output = 0;
                for (unsigned i = 0; i < PrimitiveCount; ++i)
                {
                    const auto& p = positions[i];
                    if (std::abs(p.X() - Centers[v]) > HalfWidth + 0.2 ||
                        std::abs(p.Y()) > HalfHeight + 0.2)
                        continue;
                    if (output == visible[v].m_Ids.size() ||
                        renderer.ResolveProxy(visible[v].m_Ids[output++])->m_Key.m_Actor !=
                            handles[i])
                        throw std::runtime_error(
                            "ordered visible set disagrees with independent bounds oracle");
                }
                if (output != visible[v].m_Ids.size() ||
                    output + visible[v].m_Culled != PrimitiveCount)
                    throw std::runtime_error("unexpected visible or culled count");
            }
            if (measured)
            {
                const auto i = frame - Warmup;
                idle[i] = Us(t2, t3);
                dirty[i] = Us(t0, t1);
                cull[i] = Us(t3, t4);
                resolve[i] = Us(t4, t5);
            }
            visibleHash = hash;
        }
        auto metric = [](const char* name, const Series& series) {
            std::cout << ",\"" << name << "\":{\"p50_us\":" << Quantile(series, .5)
                      << ",\"p95_us\":" << Quantile(series, .95) << "}";
        };
        std::cout << "{\"seed\":" << Seed << ",\"primitives\":" << PrimitiveCount
                  << ",\"lights\":" << LightCount
                  << ",\"views\":2,\"dirty_per_frame\":" << DirtyCount << ",\"warmup\":" << Warmup
                  << ",\"samples\":" << Samples << ",\"new_calls\":" << (newCalls - dirtyNew)
                  << ",\"dirty_new_calls\":" << dirtyNew << ",\"dirty_engine_allocations\":" << dirtyEngine
                  << ",\"engine_allocations\":" << antAllocations
                  << ",\"proxy_payload_bytes\":" << footprint << ",\"visible_hash\":\""
                  << visibleHash << "\"";
        metric("idle_sync", idle);
        metric("dirty_sync", dirty);
        metric("two_view_cull", cull);
        metric("visible_resolve", resolve);
        std::cout << "}\n";
        if (newCalls || antAllocations || dirtyEngine || visibleHash != ANT_SCALE_VISIBLE_HASH ||
            footprint > ANT_SCALE_PROXY_PAYLOAD_BYTES ||
            Quantile(idle, .95) > ANT_P95_IDLE_SYNC || Quantile(dirty, .95) > ANT_P95_DIRTY_SYNC ||
            Quantile(cull, .95) > ANT_P95_TWO_VIEW_CULL ||
            Quantile(resolve, .95) > ANT_P95_VISIBLE_RESOLVE)
            throw std::runtime_error("reference CPU budget exceeded");
        return 0;
    }
} // namespace
int main()
{
    try
    {
        return Run();
    }
    catch (const std::exception& e)
    {
        measureAllocations = false;
        std::cerr << e.what() << '\n';
        return 1;
    }
}
