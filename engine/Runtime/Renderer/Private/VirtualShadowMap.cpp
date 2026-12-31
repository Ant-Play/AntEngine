#include "VirtualShadowMap.h"
#include "MaterialRenderResource.h"
#include "VirtualSceneRendering.h"
#include "ShaderArtifact.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <compare>
#include <limits>
#include <iterator>
#include <map>
#include <stdexcept>
#include <utility>

namespace Ant::Render
{
    using namespace Ant::Math;
    using namespace Ant::RHI;

    namespace
    {
        constexpr std::uint32_t InteriorPixels = 128;
        constexpr std::uint32_t BorderPixels = 2;
        constexpr std::uint32_t TilePixels = InteriorPixels + 2 * BorderPixels;
        constexpr std::uint32_t TransitionFrames = 4;
        constexpr std::uint32_t PageSlotBits = 8; // Two 4-bit coordinates, up to a 16 by 16 atlas.
        constexpr std::uint32_t FullPageWeight = 255;
        constexpr std::uint32_t FullNeighbourhood = 1u << 16;
        constexpr std::uint32_t LocalWindowBit = 1u << 16;
        constexpr double DepthStep = 16.0;
        constexpr std::int64_t MaxTableAxis = 32;
        constexpr std::uint32_t Missing = std::numeric_limits<std::uint32_t>::max();
        constexpr std::uint32_t Unrequested = Missing - 1;
        constexpr std::uint64_t HashSeed = 14695981039346656037ull;

        struct PageKey
        {
            std::int64_t m_X = 0;
            std::int64_t m_Y = 0;
            friend auto operator<=>(const PageKey&, const PageKey&) = default;
        };

        struct PageRect
        {
            PageKey m_Min, m_Max;

            [[nodiscard]] std::int64_t Width() const noexcept { return m_Max.m_X - m_Min.m_X + 1; }
            [[nodiscard]] std::int64_t Height() const noexcept { return m_Max.m_Y - m_Min.m_Y + 1; }
        };

        struct ShadowSignatures
        {
            std::uint64_t m_Content = HashSeed;
            std::uint64_t m_Residency = HashSeed;
            friend bool operator==(const ShadowSignatures&, const ShadowSignatures&) = default;
        };

        struct ResidentPage
        {
            PageKey m_Key;
            ShadowSignatures m_Signatures;
            std::uint64_t m_LastUse = 0;
            std::uint64_t m_RefreshSince = 0;
            std::uint32_t m_FineWeightStep = 0;
            bool m_bMapped = false;
            bool m_bValid = false;
        };

        struct Caster
        {
            RenderPrimitiveId m_Id;
            double m_MinX, m_MaxX, m_MinY, m_MaxY;
            ShadowSignatures m_Signatures;
        };

        void Hash(std::uint64_t& result, std::uint64_t value)
        {
            result = (result ^ value) * 1099511628211ull;
        }

        void Hash(ShadowSignatures& result, const ShadowSignatures& value)
        {
            Hash(result.m_Content, value.m_Content);
            Hash(result.m_Residency, value.m_Residency);
        }

        ShadowSignatures CasterSignatures(const RenderPrimitive& caster, const VirtualSceneFrame* virtualResources)
        {
            ShadowSignatures result;
            auto& content = result.m_Content;
            Hash(content, caster.m_Id.m_Index);
            Hash(content, caster.m_Id.m_Generation);
            Hash(content, caster.m_Id.m_Epoch);
            Hash(content, caster.m_TransformRevision);
            Hash(content, caster.m_SkinPoseRevision);
            Hash(content, caster.m_StaticMeshRevision);
            Hash(content, caster.m_MaterialRevision);
            Hash(content, reinterpret_cast<std::uintptr_t>(caster.m_Resource.Get()));
            // AddShadowPackets draws solid sections without a material, skips
            // glass, and samples opacity on cutouts. A newly resident albedo,
            // normal or ORM on a solid section cannot change its depth.
            const bool coverageOnly = UseShadowCoverageKeys();
            const auto shadowMaterial = [coverageOnly](const auto& material) -> std::uintptr_t {
                if (coverageOnly && material)
                {
                    const auto& binding = material->GetBinding();
                    if (binding.m_bThinGlass) return 1;
                    if (binding.m_AlphaCutoff < 0) return 0;
                }
                return reinterpret_cast<std::uintptr_t>(material.Get());
            };
            Hash(content, shadowMaterial(caster.m_MaterialResource));
            const auto hashVirtual = [&](const auto& source) {
                if (source)
                {
                    Hash(content, reinterpret_cast<std::uintptr_t>(source.Get()));
                    Hash(result.m_Residency, virtualResources ? virtualResources->GetShadowResidencyRevision(*source) : 0);
                }
            };
            const auto hashMask = [&](const auto& material, const VirtualTextureSources& textures) {
                if (material && material->GetBinding().m_AlphaCutoff >= 0 &&
                    material->GetBinding().m_BaseColor.m_View)
                    hashVirtual(textures.front());
            };
            hashVirtual(caster.GetVirtualGeometry());
            if (caster.m_SectionMaterials.empty())
                hashMask(caster.m_MaterialResource, caster.GetVirtualTextures());
            for (std::size_t i = 0; i < caster.m_SectionMaterials.size(); ++i)
            {
                const auto& section = caster.m_SectionMaterials[i];
                Hash(content, shadowMaterial(section));
                hashMask(section, caster.GetSectionVirtualTextures(i));
            }
            return result;
        }

        std::optional<std::int64_t> PageIndex(double coord, double size)
        {
            const double index = std::floor(coord / size);
            if (!std::isfinite(index) || std::abs(index) > 1e14)
                return std::nullopt;
            return static_cast<std::int64_t>(index);
        }

        std::uint32_t SaturateCount(std::uint64_t count)
        {
            return static_cast<std::uint32_t>(std::min<std::uint64_t>(count, Missing));
        }

        std::optional<PageRect> ProjectPageRect(Vector3 min, Vector3 max, double pad, double pageSize)
        {
            const auto x0 = PageIndex(min.X() - pad, pageSize);
            const auto y0 = PageIndex(min.Y() - pad, pageSize);
            const auto x1 = PageIndex(max.X() + pad, pageSize);
            const auto y1 = PageIndex(max.Y() + pad, pageSize);
            if (!x0 || !y0 || !x1 || !y1)
                return std::nullopt;
            return PageRect{{*x0, *y0}, {*x1, *y1}};
        }

        std::pair<std::int64_t, std::int64_t> WindowAxis(std::int64_t min, std::int64_t max, std::int64_t focus)
        {
            if (max - min + 1 <= MaxTableAxis)
                return {min, max};
            // Move the table in small world-page groups. Individual pages use
            // absolute light-space addresses and keep their atlas residency.
            constexpr double step = 4;
            const auto aligned = static_cast<std::int64_t>(std::floor((focus - MaxTableAxis / 2) / step) * step);
            const auto first = std::clamp(aligned, min, max - MaxTableAxis + 1);
            return {first, first + MaxTableAxis - 1};
        }
    }

    class VirtualShadowAtlas final
    {
      public:
        Ant::UniquePtr<IRHITexture> m_Texture;
        std::vector<ResidentPage> m_Slots;
        Ant::WeakPtr<VirtualShadowPlan> m_Pending;
        // The page table shares the atlas lifetime. Pending views get a separate
        // atlas, and a submitted update is ordered before all subsequent reads.
        Ant::UniquePtr<IRHIBuffer> m_PageTable;
        std::vector<std::uint32_t> m_CommittedTable;
        std::uint64_t m_Use = 0;
        std::uint64_t m_FrameNumber = 0;
        ShadowSignatures m_CasterSignatures;
        Vector3 m_Direction;
        Vector2 m_CoarseExtent;
        double m_PageSize = 0, m_Near = 0, m_Far = 0;
        double m_BiasReferenceDepth = 0;
        std::uint32_t m_Columns = 0;
    };

    class VirtualShadowPlan final
    {
      public:
        Ant::SharedPtr<VirtualShadowAtlas> m_Atlas;
        std::vector<ResidentPage> m_Slots;
        bool m_bUploadTable = false;
        std::vector<std::uint32_t> m_Table;
        std::uint64_t m_Use = 0;
        std::uint64_t m_FrameNumber = 0;
        ShadowSignatures m_CasterSignatures;
        Vector2 m_CoarseExtent;
    };

    IRHITexture& VirtualShadowFrame::GetAtlas() const noexcept
    {
        return *m_Plan->m_Atlas->m_Texture;
    }

    IRHIBuffer& VirtualShadowFrame::GetPageTable() const noexcept
    {
        return *m_Plan->m_Atlas->m_PageTable;
    }

    std::span<const std::uint32_t> VirtualShadowFrame::GetPageTableUpdate() const noexcept
    {
        if (!m_Plan->m_bUploadTable) return {};
        return m_Plan->m_Table;
    }

    Vector2 VirtualShadowFrame::FitCoarseExtent(Vector2 requested) noexcept
    {
        const auto fit = [](double size, double previous) {
            constexpr double shrinkThreshold = 0.875;
            // Keeping the texel size fixed lets an integer center snap preserve
            // the rasterization grid while a moving frustum clips the receivers.
            if (size > previous || size < previous * shrinkThreshold)
                return std::exp2(std::ceil(std::log2(size) * 16.0) / 16.0);
            return previous;
        };
        auto& extent = m_Plan->m_CoarseExtent;
        extent = {fit(requested.X(), extent.X()), fit(requested.Y(), extent.Y())};
        return extent;
    }

    Vector2 VirtualShadowFrame::GetWorldDepthRange() const noexcept
    {
        return {m_Plan->m_Atlas->m_Near, m_Plan->m_Atlas->m_Far};
    }

    double VirtualShadowFrame::GetBiasReferenceDepth() const noexcept
    {
        return m_Plan->m_Atlas->m_BiasReferenceDepth;
    }

    void VirtualShadowFrame::Commit() noexcept
    {
        auto& plan = *m_Plan;
        auto& atlas = *plan.m_Atlas;
        atlas.m_Slots.swap(plan.m_Slots);
        atlas.m_Use = plan.m_Use;
        atlas.m_FrameNumber = plan.m_FrameNumber;
        atlas.m_CasterSignatures = plan.m_CasterSignatures;
        atlas.m_CoarseExtent = plan.m_CoarseExtent;
        if (plan.m_bUploadTable)
        {
            atlas.m_CommittedTable.swap(plan.m_Table);
            plan.m_bUploadTable = false;
        }
        atlas.m_Pending.Reset();
    }

    Ant::SharedPtr<VirtualShadowFrame> VirtualShadowMap::Prepare(
        IRHIDevice& device, const RenderScene& scene, const Matrix4x4& lightView,
        Vector3 renderOrigin, Vector3 receiverMin, Vector3 receiverMax,
        std::span<const VirtualShadowReceiver> nearReceivers, Vector3 viewForward, bool hasDistantReceivers,
        std::uint32_t resolution, std::uint32_t requestedCapacity, const VirtualSceneFrame* virtualResources,
        std::uint32_t shadowUpdatesAvailable, std::uint64_t frameNumber, bool smoothTransitions,
        ForwardLightUniformData& light,
        VirtualShadowStats& stats, float windTravel, double worldTimeSeconds)
    {
        const std::uint32_t capacity = std::clamp(requestedCapacity, 1u, 256u);
        const double pageSize = 16.0 * InteriorPixels / resolution;
        const auto lightOrigin = lightView.TransformVector(renderOrigin);
        const double pad = static_cast<double>(light.m_ShadowNormalBias) +
                           pageSize * BorderPixels / InteriorPixels;
        stats.m_PhysicalCapacity = capacity;
        stats.m_UpdateBudget = std::min(capacity, shadowUpdatesAvailable);
        const auto full = ProjectPageRect(receiverMin + lightOrigin, receiverMax + lightOrigin, pad, pageSize);
        if (!full)
        {
            stats.m_OutsideWindowFallbackPages = stats.m_FallbackPages = Missing;
            return {};
        }
        const auto fullWidth = static_cast<std::uint64_t>(full->Width());
        const auto fullHeight = static_cast<std::uint64_t>(full->Height());
        stats.m_RequestedPages = fullWidth > Missing || fullHeight > Missing ? Missing :
            SaturateCount(fullWidth * fullHeight);
        if (nearReceivers.empty())
        {
            stats.m_OutsideWindowFallbackPages = stats.m_FallbackPages = stats.m_RequestedPages;
            return {};
        }

        const bool localWindow = hasDistantReceivers || full->Width() > MaxTableAxis || full->Height() > MaxTableAxis;
        struct ProjectedReceiver { PageRect m_Pages; double m_ViewDepth; };
        std::vector<ProjectedReceiver> projected;
        projected.reserve(nearReceivers.size());
        PageRect near{full->m_Max, full->m_Min};
        double nearMinDepth = std::numeric_limits<double>::infinity();
        double nearMaxDepth = -nearMinDepth;
        for (const auto& receiver : nearReceivers)
        {
            const auto pages = ProjectPageRect(receiver.m_Min + lightOrigin, receiver.m_Max + lightOrigin, pad, pageSize);
            if (!pages)
                continue;
            near.m_Min.m_X = std::min(near.m_Min.m_X, pages->m_Min.m_X);
            near.m_Min.m_Y = std::min(near.m_Min.m_Y, pages->m_Min.m_Y);
            near.m_Max.m_X = std::max(near.m_Max.m_X, pages->m_Max.m_X);
            near.m_Max.m_Y = std::max(near.m_Max.m_Y, pages->m_Max.m_Y);
            nearMinDepth = std::min(nearMinDepth, receiver.m_Min.Z());
            nearMaxDepth = std::max(nearMaxDepth, receiver.m_Max.Z());
            projected.push_back({*pages, receiver.m_ClosestViewDepth});
        }
        // Bias the window forward by a fraction of its physical footprint, so
        // the fine pages still cover receivers near the camera at high resolution.
        const double focusDepth = localWindow ? std::min(VirtualShadowNearViewDistance / 4.0,
            0.25 * pageSize * std::sqrt(capacity)) : 0.0;
        const auto focus = lightOrigin + lightView.TransformVector(viewForward * focusDepth);
        const auto focusX = PageIndex(focus.X(), pageSize), focusY = PageIndex(focus.Y(), pageSize);
        if (projected.empty() || !focusX || !focusY)
        {
            stats.m_OutsideWindowFallbackPages = stats.m_FallbackPages = stats.m_RequestedPages;
            return {};
        }
        const auto [firstX, lastX] = WindowAxis(near.m_Min.m_X, near.m_Max.m_X, *focusX);
        const auto [firstY, lastY] = WindowAxis(near.m_Min.m_Y, near.m_Max.m_Y, *focusY);
        const auto width = lastX - firstX + 1;
        const auto height = lastY - firstY + 1;
        const auto inTable = [&](PageKey page) {
            return page.m_X >= firstX && page.m_X <= lastX && page.m_Y >= firstY && page.m_Y <= lastY;
        };
        const auto tableIndex = [&](PageKey page) {
            return static_cast<std::size_t>((page.m_Y - firstY) * width + page.m_X - firstX);
        };
        const auto absent = std::numeric_limits<double>::infinity();
        std::vector<double> pagePriorities(static_cast<std::size_t>(width * height), absent);
        for (const auto& receiver : projected)
        {
            for (auto y = std::max(firstY, receiver.m_Pages.m_Min.m_Y); y <= std::min(lastY, receiver.m_Pages.m_Max.m_Y); ++y)
                for (auto x = std::max(firstX, receiver.m_Pages.m_Min.m_X); x <= std::min(lastX, receiver.m_Pages.m_Max.m_X); ++x)
                {
                    const PageKey key{x, y};
                    const double lx = (static_cast<double>(x) + 0.5) * pageSize - focus.X();
                    const double ly = (static_cast<double>(y) + 0.5) * pageSize - focus.Y();
                    const auto index = tableIndex(key);
                    const double priority = lx * lx + ly * ly + 0.025 * std::max(0.0, receiver.m_ViewDepth);
                    pagePriorities[index] = std::min(pagePriorities[index], priority);
                }
        }
        std::vector<PageKey> requests;
        requests.reserve(pagePriorities.size());
        for (auto y = firstY; y <= lastY; ++y)
            for (auto x = firstX; x <= lastX; ++x)
                if (pagePriorities[tableIndex({x, y})] < absent)
                    requests.push_back({x, y});
        if (requests.empty())
        {
            stats.m_OutsideWindowFallbackPages = stats.m_FallbackPages = stats.m_RequestedPages;
            return {};
        }
        stats.m_NearRequestedPages = static_cast<std::uint32_t>(requests.size());
        if (localWindow)
        {
            // Conservative area estimate. Far receivers can share light-space
            // XY with the pages, so a depth cutoff always keeps a coarse map.
            stats.m_OutsideWindowFallbackPages = std::max(1u,
                stats.m_RequestedPages - std::min(stats.m_RequestedPages, stats.m_NearRequestedPages));
        }
        const auto admittedCount = std::min(stats.m_NearRequestedPages, capacity);
        stats.m_PoolFallbackPages = stats.m_NearRequestedPages - admittedCount;
        const auto recordFallback = [&] {
            stats.m_FallbackPages = SaturateCount(static_cast<std::uint64_t>(stats.m_OutsideWindowFallbackPages) +
                stats.m_PoolFallbackPages + stats.m_DeferredPages);
        };

        double minDepth = receiverMin.Z() + lightOrigin.Z();
        double maxDepth = receiverMax.Z() + lightOrigin.Z();
        std::vector<Caster> casters;
        ShadowSignatures casterSignatures;
        casters.reserve(scene.GetPrimitiveCount());
        scene.ForEachPrimitive([&](const RenderPrimitive& primitive) {
            if (!HasShadowCastingSurface(primitive))
                return;
            const auto box = primitive.m_WorldBounds.ToBox();
            const auto leaf = [](const auto& material) {
                return material && material->GetBinding().m_AlphaCutoff >= 0 &&
                    material->GetBinding().m_DiffuseWrap > 0;
            };
            const bool wind = windTravel > 0 && std::isfinite(worldTimeSeconds) && !primitive.m_SkinPalette &&
                (leaf(primitive.m_MaterialResource) || std::ranges::any_of(primitive.m_SectionMaterials, leaf));
            const auto padWind = wind ? Vector3(windTravel,windTravel,windTravel) : Vector3::Zero();
            const auto lo = box.Min() - renderOrigin - padWind;
            const auto hi = box.Max() - renderOrigin + padWind;
            constexpr double inf = std::numeric_limits<double>::infinity();
            Caster caster{primitive.m_Id, inf, -inf, inf, -inf, CasterSignatures(primitive, virtualResources)};
            if (wind)
            {
                // A leaf sways within its padded footprint. Schedule it like a
                // residency refresh, retaining valid depth until its replacement.
                // Do not withdraw the entire canopy on a wind phase change.
                Hash(caster.m_Signatures.m_Residency, std::bit_cast<std::uint32_t>(windTravel));
                Hash(caster.m_Signatures.m_Residency,
                    std::bit_cast<std::uint64_t>(std::floor(worldTimeSeconds * 8.0)));
                ++stats.m_WindCasters;
            }
            Hash(casterSignatures, caster.m_Signatures);
            for (std::uint32_t corner = 0; corner < 8; ++corner)
            {
                const auto p = lightView.TransformVector(Vector3{
                    corner & 1 ? hi.X() : lo.X(), corner & 2 ? hi.Y() : lo.Y(),
                    corner & 4 ? hi.Z() : lo.Z()}) + lightOrigin;
                caster.m_MinX = std::min(caster.m_MinX, p.X());
                caster.m_MaxX = std::max(caster.m_MaxX, p.X());
                caster.m_MinY = std::min(caster.m_MinY, p.Y());
                caster.m_MaxY = std::max(caster.m_MaxY, p.Y());
                minDepth = std::min(minDepth, p.Z());
                maxDepth = std::max(maxDepth, p.Z());
            }
            casters.push_back(caster);
        });

        const double nearDepth = std::floor((minDepth - pad) / DepthStep) * DepthStep;
        const double farDepth = std::ceil((maxDepth + pad) / DepthStep) * DepthStep;
        const double receiverSpan = nearMaxDepth - nearMinDepth + 2.0 * std::max(0.05f, light.m_ShadowNormalBias);
        const auto direction = light.m_Direction.Normalized();
        const bool sameLayout = m_Atlas && m_Atlas->m_Slots.size() == capacity &&
            m_Atlas->m_PageSize == pageSize && m_Atlas->m_Direction.X() == direction.X() &&
            m_Atlas->m_Direction.Y() == direction.Y() && m_Atlas->m_Direction.Z() == direction.Z();
        const bool fitDepth = sameLayout && m_Atlas->m_Near <= nearDepth && m_Atlas->m_Far >= farDepth;
        const bool otherViewPending = m_Atlas && m_Atlas->m_Pending.Lock();
        Ant::SharedPtr<VirtualShadowAtlas> atlasForView = m_Atlas;
        if (!sameLayout || !fitDepth || otherViewPending)
        {
            if (stats.m_UpdateBudget == 0)
            {
                stats.m_UpdateCandidates = stats.m_DeferredPages = admittedCount;
                recordFallback();
                return {};
            }
            auto atlas = Ant::MakeShared<VirtualShadowAtlas>();
            atlas->m_PageSize = pageSize;
            atlas->m_Direction = direction;
            // Keep the covered depth interval on each side when the same light
            // needs to grow it. Alternating views must not trade near for far.
            atlas->m_Near = sameLayout ? std::min(m_Atlas->m_Near, nearDepth) : nearDepth;
            atlas->m_Far = sameLayout ? std::max(m_Atlas->m_Far, farDepth) : farDepth;
            atlas->m_BiasReferenceDepth = sameLayout ? m_Atlas->m_BiasReferenceDepth : receiverSpan;
            if (sameLayout)
                atlas->m_CoarseExtent = m_Atlas->m_CoarseExtent;
            atlas->m_Columns = static_cast<std::uint32_t>(std::ceil(std::sqrt(capacity)));
            const auto rows = (capacity + atlas->m_Columns - 1) / atlas->m_Columns;
            atlas->m_Texture = device.CreateTexture({
                .m_Width = TilePixels * atlas->m_Columns,
                .m_Height = TilePixels * rows,
                .m_Format = Format::D32Float,
                .m_Usage = TextureUsage::DepthStencil | TextureUsage::ShaderResource,
                .m_DebugName = "VirtualShadow.DepthAtlas",
            });
            if (!atlas->m_Texture)
                throw std::runtime_error("could not allocate the virtual shadow depth atlas");
            // A full 32x32 window is only 4 KiB. Allocating a committed resource
            // and submitting an independent copy for each scrolling window was
            // much more expensive than uploading its live prefix in the graph.
            atlas->m_PageTable = device.CreateBuffer({
                MaxTableAxis * MaxTableAxis * sizeof(std::uint32_t), BufferUsage::Storage, "VirtualShadow.PageTable"});
            if (!atlas->m_PageTable)
                throw std::runtime_error("could not allocate the virtual shadow page table");
            ++stats.m_PageTableAllocations;
            atlas->m_Slots.resize(capacity);
            if (m_Atlas && !fitDepth && !otherViewPending)
                stats.m_InvalidatedPages = static_cast<std::uint32_t>(std::count_if(
                    m_Atlas->m_Slots.begin(), m_Atlas->m_Slots.end(),
                    [](const ResidentPage& slot) { return slot.m_bValid; }));
            // A second view prepared before the primary view submits cannot read
            // its pending atlas. Its temporary layout also must not evict that atlas.
            atlasForView = std::move(atlas);
            if (!otherViewPending)
                m_Atlas = atlasForView;
        }

        auto frame = Ant::MakeShared<VirtualShadowFrame>();
        frame->m_Plan = Ant::MakeShared<VirtualShadowPlan>();
        auto& plan = *frame->m_Plan;
        auto& atlas = *atlasForView;
        plan.m_Atlas = std::move(atlasForView);
        frame->m_bClearAtlas = atlas.m_Use == 0;
        plan.m_Slots = atlas.m_Slots;
        plan.m_Use = atlas.m_Use + 1;
        plan.m_FrameNumber = frameNumber;
        const std::uint32_t advance = frameNumber == 0 || atlas.m_FrameNumber != frameNumber ? 1u : 0u;
        plan.m_CasterSignatures = casterSignatures;
        plan.m_CoarseExtent = atlas.m_CoarseExtent;
        plan.m_Table.assign(static_cast<std::size_t>(width * height), Unrequested);
        for (const auto page : requests)
            plan.m_Table[tableIndex(page)] = Missing;
        atlas.m_Pending = frame->m_Plan;

        const double guard = pageSize * BorderPixels / InteriorPixels;
        // Preserve caster order (and thus the signature) within every row.
        // A row index avoids rescanning the entire scene for every resident tile
        // when even one animated caster moves. Old slots outside the local window
        // must still be validated against the full set.
        std::array<std::vector<const Caster*>, MaxTableAxis> rows;
        if (atlas.m_CasterSignatures != casterSignatures || stats.m_UpdateBudget)
        {
            for (auto row = firstY; row <= lastY; ++row)
            {
                const double y = static_cast<double>(row) * pageSize;
                auto& bin = rows[static_cast<std::size_t>(row - firstY)];
                for (const auto& caster : casters)
                    if (caster.m_MaxY >= y - guard && caster.m_MinY <= y + pageSize + guard)
                        bin.push_back(&caster);
            }
        }
        const auto castersFor = [&](PageKey page, std::vector<RenderPrimitiveId>* ids) {
            const double x = static_cast<double>(page.m_X) * pageSize;
            const double y = static_cast<double>(page.m_Y) * pageSize;
            ShadowSignatures hash;
            const auto append = [&](const Caster& caster) {
                if (caster.m_MaxX < x - guard || caster.m_MinX > x + pageSize + guard) return;
                Hash(hash, caster.m_Signatures);
                if (ids)
                    ids->push_back(caster.m_Id);
            };
            if (page.m_Y >= firstY && page.m_Y <= lastY)
                for (const auto* caster : rows[static_cast<std::size_t>(page.m_Y - firstY)])
                    append(*caster);
            else
                for (const auto& caster : casters)
                    if (caster.m_MaxY >= y - guard && caster.m_MinY <= y + pageSize + guard)
                        append(caster);
            return hash;
        };

        std::map<PageKey, std::uint32_t> oldPages;
        std::map<PageKey, std::uint32_t> invalidatedVisiblePages;
        for (std::uint32_t slot = 0; slot < plan.m_Slots.size(); ++slot)
        {
            auto& resident = plan.m_Slots[slot];
            if (!resident.m_bValid)
                continue;
            if (atlas.m_CasterSignatures != casterSignatures)
            {
                const auto current = castersFor(resident.m_Key, nullptr);
                if (resident.m_Signatures.m_Content != current.m_Content)
                {
                    // Check all cached pages so a moved or removed caster
                    // invalidates both its old and its current coverage.
                    if (smoothTransitions && resident.m_bMapped)
                        invalidatedVisiblePages.emplace(resident.m_Key, resident.m_FineWeightStep);
                    resident.m_bMapped = false;
                    resident.m_bValid = false;
                    ++stats.m_InvalidatedPages;
                    continue;
                }
                // A streamed LOD is another valid representation of the same
                // caster. Keep its current depth until a budgeted refresh can
                // rasterize it in place. Remember its queue age across views.
                if (resident.m_Signatures.m_Residency == current.m_Residency)
                    resident.m_RefreshSince = 0;
                else if (!resident.m_RefreshSince)
                    resident.m_RefreshSince = plan.m_Use;
            }
            oldPages.emplace(resident.m_Key, slot);
        }

        // At the admission boundary keep visible, verified pages when the focus
        // moves by a small fraction of a page. Genuinely nearer requests still win.
        if (smoothTransitions && requests.size() > admittedCount)
        {
            const double hysteresis = 0.125 * pageSize;
            for (const auto& [page, slot] : oldPages)
                if (plan.m_Slots[slot].m_bMapped && inTable(page))
                {
                    auto& priority = pagePriorities[tableIndex(page)];
                    const auto distance = std::max(0.0, std::sqrt(priority) - hysteresis);
                    priority = distance * distance;
                }
        }
        std::stable_sort(requests.begin(), requests.end(), [&](PageKey a, PageKey b) {
            return pagePriorities[tableIndex(a)] < pagePriorities[tableIndex(b)];
        });
        requests.resize(admittedCount);
        const auto mapPage = [&](std::uint32_t slot, ResidentPage& resident) {
            if (!smoothTransitions)
                resident.m_FineWeightStep = TransitionFrames;
            const auto weight = resident.m_FineWeightStep * FullPageWeight / TransitionFrames;
            if (weight < FullPageWeight)
                ++stats.m_TransitioningPages;
            // Use the same addressing as the raster tile viewport. Computing
            // this once per page avoids a non-constant div/mod on each disk tap.
            const auto coordinates = (slot % atlas.m_Columns) | ((slot / atlas.m_Columns) << 4);
            plan.m_Table[tableIndex(resident.m_Key)] = coordinates | (weight << PageSlotBits);
            resident.m_LastUse = plan.m_Use;
            resident.m_bMapped = true;
        };

        std::vector<std::uint32_t> refreshSlots;
        for (const auto page : requests)
        {
            if (const auto found = oldPages.find(page); found != oldPages.end())
            {
                auto& resident = plan.m_Slots[found->second];
                resident.m_FineWeightStep = resident.m_bMapped ?
                    std::min(resident.m_FineWeightStep + advance, TransitionFrames) : 0u;
                mapPage(found->second, resident);
                ++stats.m_ReusedPages;
                if (resident.m_RefreshSince)
                    refreshSlots.push_back(found->second);
            }
        }
        for (const auto& [page, slot] : oldPages)
        {
            auto& resident = plan.m_Slots[slot];
            if (!resident.m_bMapped || resident.m_LastUse == plan.m_Use)
                continue;
            // An admission change must not abruptly discard a verified shadow.
            // Hold its physical slot until its contribution reaches zero. Pages
            // whose caster content changed were withdrawn before this path.
            if (smoothTransitions && inTable(page) && resident.m_FineWeightStep > advance)
            {
                resident.m_FineWeightStep -= advance;
                mapPage(slot, resident);
                ++stats.m_ReusedPages;
            }
            else
                resident.m_bMapped = false;
        }
        const double depth = atlas.m_Far - atlas.m_Near;
        const auto drawPage = [&](PageKey page, std::uint32_t physical) {
            auto& tile = frame->m_Tiles.emplace_back();
            const auto pageCenter = Vector3{(static_cast<double>(page.m_X) + 0.5) * pageSize,
                (static_cast<double>(page.m_Y) + 0.5) * pageSize, atlas.m_Near} - lightOrigin;
            tile.m_RenderToClip = lightView * Matrix4x4::Translation(-pageCenter) *
                Matrix4x4::OrthographicLH(pageSize + 2 * guard, pageSize + 2 * guard, 0, depth);
            tile.m_Viewport = ViewportDesc(static_cast<float>(TilePixels), static_cast<float>(TilePixels));
            tile.m_Viewport.m_X = static_cast<float>((physical % atlas.m_Columns) * TilePixels);
            tile.m_Viewport.m_Y = static_cast<float>((physical / atlas.m_Columns) * TilePixels);
            return castersFor(page, &tile.m_Casters);
        };
        if (!invalidatedVisiblePages.empty() && stats.m_UpdateBudget > 1)
        {
            // Preserve admission and distance ordering for new pages. Rebuild
            // previously visible caster coverage first, but never starve entry
            // into a new street when several actors animate every frame.
            const auto priorityLimit = stats.m_UpdateBudget - std::max(1u,stats.m_UpdateBudget / 4);
            auto write = requests.begin();
            for (auto it = requests.begin(); it != requests.end() &&
                static_cast<std::size_t>(write - requests.begin()) < priorityLimit; ++it)
            {
                const auto old = invalidatedVisiblePages.find(*it);
                if (old == invalidatedVisiblePages.end() || !old->second) continue;
                std::rotate(write, it, std::next(it));
                ++write;
            }
        }
        for (const auto page : requests)
        {
            auto& mapping = plan.m_Table[tableIndex(page)];
            if (mapping != Missing)
                continue;
            ++stats.m_UpdateCandidates;
            if (frame->m_Tiles.size() >= stats.m_UpdateBudget)
            {
                // Only verified resident and newly cleared pages are visible to
                // the shader. Deferred invalidated slots keep a missing mapping.
                ++stats.m_DeferredPages;
                continue;
            }
            const auto slot = std::min_element(plan.m_Slots.begin(), plan.m_Slots.end(),
                [](const ResidentPage& a, const ResidentPage& b) {
                    return std::tie(a.m_bValid, a.m_LastUse) < std::tie(b.m_bValid, b.m_LastUse);
                });
            if (slot->m_bValid && slot->m_LastUse == plan.m_Use)
            {
                ++stats.m_DeferredPages;
                continue;
            }
            if (slot->m_bValid)
                ++stats.m_EvictedPages;
            const auto physical = static_cast<std::uint32_t>(slot - plan.m_Slots.begin());
            // A dirty page updated in the same frame has uninterrupted fine
            // coverage. Preserve its blend timing, never its previous depth.
            const auto previous = invalidatedVisiblePages.find(page);
            if (previous != invalidatedVisiblePages.end()) ++stats.m_RestoredVisiblePages;
            const auto step = previous != invalidatedVisiblePages.end() ?
                std::min(previous->second + advance, TransitionFrames) : 0u;
            *slot = {.m_Key = page, .m_Signatures = drawPage(page, physical), .m_FineWeightStep = step, .m_bValid = true};
            mapPage(physical, *slot);
        }

        std::stable_sort(refreshSlots.begin(), refreshSlots.end(), [&](std::uint32_t a, std::uint32_t b) {
            return plan.m_Slots[a].m_RefreshSince < plan.m_Slots[b].m_RefreshSince;
        });
        for (const auto slot : refreshSlots)
        {
            ++stats.m_UpdateCandidates;
            if (frame->m_Tiles.size() >= stats.m_UpdateBudget)
            {
                ++stats.m_DeferredResidencyPages;
                continue;
            }
            auto& resident = plan.m_Slots[slot];
            resident.m_Signatures = drawPage(resident.m_Key, slot);
            resident.m_RefreshSince = 0;
            ++stats.m_ResidencyRefreshPages;
            --stats.m_ReusedPages;
        }

        // A fractional edge blend of nine fully weighted pages is always one.
        // Classify after invalidation, admission and fades. Keep the borders,
        // missing pages and transitioning tiles on the full lookup path.
        for (std::int64_t row = 1; row + 1 < height; ++row)
            for (std::int64_t column = 1; column + 1 < width; ++column)
            {
                const auto cell = row * width + column;
                auto& entry = plan.m_Table[static_cast<std::size_t>(cell)];
                const auto fullWeight = [](std::uint32_t value) {
                    return value < Unrequested && ((value >> PageSlotBits) & 255u) == FullPageWeight;
                };
                if (!fullWeight(entry)) continue;
                bool complete = true;
                for (int y = -1; y <= 1 && complete; ++y)
                    for (int x = -1; x <= 1; ++x)
                        complete &= fullWeight(plan.m_Table[static_cast<std::size_t>(cell + y * width + x)]);
                if (complete) entry |= FullNeighbourhood;
            }
        if (plan.m_Table != atlas.m_CommittedTable)
        {
            plan.m_bUploadTable = true;
            stats.m_PageTableUploadBytes = plan.m_Table.size() * sizeof(std::uint32_t);
        }

        const Vector3 minimum{static_cast<double>(firstX) * pageSize,
            static_cast<double>(firstY) * pageSize, atlas.m_Near};
        light.m_WorldToVirtualShadow = lightView * Matrix4x4::Translation(lightOrigin - minimum) *
            Matrix4x4::Scale({1.0 / pageSize, 1.0 / pageSize, 1.0 / depth});
        light.m_VirtualShadowInfo = {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height),
            atlas.m_Columns, TilePixels | (localWindow ? LocalWindowBit : 0u)};
        const auto fineBiasScale = static_cast<float>((smoothTransitions ? atlas.m_BiasReferenceDepth : receiverSpan) / depth);
        light.m_VirtualShadowBias = {light.m_ShadowConstantBias * fineBiasScale, light.m_ShadowSlopeBias * fineBiasScale,
            hasDistantReceivers ? static_cast<float>(VirtualShadowNearViewDistance) : 0.0f,
            smoothTransitions ? 4.0f : 0.0f};
        stats.m_ScheduledPages = static_cast<std::uint32_t>(frame->m_Tiles.size());
        recordFallback();
        stats.m_ResidentPages = static_cast<std::uint32_t>(std::count_if(plan.m_Slots.begin(), plan.m_Slots.end(),
            [](const ResidentPage& slot) { return slot.m_bValid; }));
        stats.m_AtlasBytes = static_cast<std::uint64_t>(atlas.m_Texture->GetDesc().m_Width) *
            atlas.m_Texture->GetDesc().m_Height * sizeof(float);
        return frame;
    }
}

namespace Ant::Render
{
    struct LocalShadowState
    {
        Ant::UniquePtr<IRHITexture> m_Atlas, m_Stationary;
        Ant::UniquePtr<IRHIPipeline> m_Restore;
        std::array<std::uint64_t, 6 * LocalShadowFrame::AtlasCapacity> m_StaticSignatures{};
        bool m_bTriedStatic = false;

        bool EnsureStationary(IRHIDevice& device)
        {
            if (m_bTriedStatic) return m_Stationary && m_Restore;
            m_bTriedStatic = true;
            const auto& desc = m_Atlas->GetDesc();
            const auto height = (desc.m_Height * 4) / 5;
            const auto bytes = 4ull * desc.m_Width * height;
            const auto memory = device.QueryVideoMemoryUsage();
            if (!memory.m_bAvailable || bytes > 128ull * 1024 * 1024 ||
                memory.m_LocalBytes + bytes + (1ull << 30) > memory.m_LocalBudgetBytes) return false;
            auto depth = device.CreateTexture({.m_Width = desc.m_Width, .m_Height = height,
                .m_Format = Format::D32Float, .m_Usage = TextureUsage::DepthStencil | TextureUsage::ShaderResource,
                .m_DebugName = "LocalShadow.Stationary"});
            if (!depth) return false;
            const auto vs = LoadBuiltinShaderBytecode(BuiltinShader::TonemapVertex);
            const auto ps = LoadBuiltinShaderBytecode(BuiltinShader::LocalShadowRestorePixel);
            m_Restore = device.CreateGraphicsPipeline({
                .m_VertexShader = {std::as_bytes(std::span(vs))}, .m_PixelShader = {std::as_bytes(std::span(ps))},
                .m_DepthFormat = Format::D32Float, .m_bDepthWrite = true, .m_CullMode = CullMode::None,
                .m_DebugName = "LocalShadow.RestoreDepth"});
            if (!m_Restore) return false;
            m_Stationary = std::move(depth);
            return true;
        }
        std::array<std::uint64_t, 12 * LocalShadowFrame::AtlasCapacity> m_Signatures{};
        std::array<std::uint64_t, LocalShadowFrame::AtlasCapacity> m_Sources{};
        Ant::WeakPtr<LocalShadowFrame> m_Pending;
        bool m_bInitialized = false;
    };

    IRHITexture& LocalShadowFrame::GetAtlas() const noexcept { return *m_State->m_Atlas; }
    IRHITexture& LocalShadowFrame::GetStationaryAtlas() const noexcept { return *m_State->m_Stationary; }
    const IRHIPipeline& LocalShadowFrame::GetRestorePipeline() const noexcept { return *m_State->m_Restore; }
    void LocalShadowFrame::Commit() noexcept
    {
        m_State->m_StaticSignatures = m_StaticSignatures;
        m_State->m_Signatures = m_Signatures;
        m_State->m_Sources = m_Sources;
        m_State->m_bInitialized = true;
        m_State->m_Pending.Reset();
    }

    namespace
    {
        // Reject a cube face only if its entire receiver volume lies
        // outside one of the camera planes. Off-screen lights
        // still shade the view, and all off-screen blockers remain eligible.
        struct ReceiverFrustum
        {
            struct PlaneSupport
            {
                Vector3 m_Normal;
                double m_Distance = 0, m_Length = 0;
                double m_Reach[6]{};
            };
            PlaneSupport m_Planes[6];

            // Support of the unit ball clipped to a cube face. The dominant
            // signed component x must be at least |y| and |z|. Project onto
            // the unconstrained direction, the edge x=y, or the corner x=y=z.
            static double Reach(double a, double b, double c)
            {
                b = std::abs(b);
                c = std::abs(c);
                if (c > b) std::swap(b,c);
                if (a >= b) return std::sqrt(a*a + b*b + c*c);
                const double edge = (a+b)*.5;
                if (edge >= c) return std::sqrt(2*edge*edge + c*c);
                return std::max(0., (a+b+c) / std::sqrt(3.));
            }

            explicit ReceiverFrustum(const Matrix4x4& view)
            {
                for (int i=0; i<6; ++i)
                {
                    auto& plane = m_Planes[i];
                    const auto component = [&](int row) {
                        return view.At(row,3) + (i%2 ? 1. : -1.) * view.At(row,i/2);
                    };
                    const double n[]{component(0), component(1), component(2)};
                    plane.m_Normal = {n[0],n[1],n[2]};
                    plane.m_Length = plane.m_Normal.Length();
                    plane.m_Distance = component(3) + .15 * plane.m_Length;
                    for (int f=0; f<6; ++f)
                    {
                        const int axis = f / 2;
                        plane.m_Reach[f] = Reach(f%2 ? -n[axis] : n[axis], n[(axis+1)%3], n[(axis+2)%3]);
                    }
                }
            }

            // LocalVisibility selects a face from the *centre* vector before
            // applying the PCF offsets in that face's guarded tile. A point
            // spot therefore needs only cones intersecting the unit face.
            // For a strip, retain all faces that can reach the forward half
            // space, including a tolerance for the rotated sampling basis.
            static std::uint32_t EmissionMask(const LocalLight& light, double nearPlane)
            {
                if (!light.m_bSpot || light.m_OuterConeCosine < 0 || nearPlane <= 0) return 63u;
                const auto dir = light.m_Direction.Normalized();
                if (!(dir.LengthSquared() > .999)) return 63u;
                const double n[]{dir.X(),dir.Y(),dir.Z()};
                const auto margin = 1.e-5 * (1. + light.m_Range + light.m_SourceLength);
                std::uint32_t mask = 63u;
                for (int f = 0; f < 6; ++f)
                {
                    const int i = f / 2;
                    const double a = f % 2 ? -n[i] : n[i];
                    const double b = n[(i+1)%3], c = n[(i+2)%3];
                    const bool behind = nearPlane * (a + std::abs(b) + std::abs(c)) < -margin;
                    const bool outside = light.m_SourceLength == 0 && Reach(a,b,c) + 1.e-5 < light.m_OuterConeCosine;
                    if (behind || outside) mask &= ~(1u << f);
                }
                return mask;
            }

            std::uint32_t Mask(Vector3 position, double range) const
            {
                std::uint32_t mask = 63u;
                for (const auto& plane : m_Planes)
                {
                    const double outside = -(plane.m_Normal.Dot(position) + plane.m_Distance);
                    if (outside <= 0) continue;
                    if (outside > range * plane.m_Length) return 0;
                    for (int f=0; f<6; ++f)
                        if (outside > range * plane.m_Reach[f]) mask &= ~(1u << f);
                }
                // Even if the sphere test was conservative, preserve the old
                // candidate set and its priority under oversubscription.
                return mask | 64u;
            }
        };

        struct CubeCaster
        {
            Vector3 m_Center, m_Extent;
            RenderPrimitiveId m_Id;
            std::uint64_t m_Signature;
            bool m_bSkinned, m_bWind, m_bStatic, m_bRigidMotion;
        };

        double Component(const Vector3& v, int axis)
        {
            return axis == 0 ? v.X() : axis == 1 ? v.Y() : v.Z();
        }
    }

    Ant::SharedPtr<LocalShadowFrame> LocalShadowCache::Prepare(IRHIDevice& device, const RenderScene& scene,
        std::span<const LocalLight> lights, Vector3 origin, const Matrix4x4& renderToClip,
        std::uint32_t requested, SceneRenderStats& stats, float windTravel, double time)
    {
        if (lights.empty() || !requested) return {};
        const auto resolution = std::clamp(requested, 64u, 512u) & ~1u;
        // A two-texel guard for PCF at cube boundaries. Four lamps per row.
        const auto tile = resolution + 4u;
        constexpr std::uint32_t columns = 24;
        const auto count = static_cast<std::uint32_t>(std::min(lights.size(), LocalShadowFrame::LightCapacity));
        const auto rows = count <= 8 ? 2u : count <= 32 ? 8u : 16u;
        const auto width = columns * tile;
        // Skinned casters live in a separate lower-resolution strip. Their pose
        // revisions never invalidate a static room, even if the same lamp sees both.
        const auto height = tile * rows + (tile / 2) * (rows / 2);
        if (!m_State || m_State->m_Pending.Lock() || m_State->m_Atlas->GetDesc().m_Width != width ||
            m_State->m_Atlas->GetDesc().m_Height < height)
        {
            auto state = Ant::MakeShared<LocalShadowState>();
            state->m_Atlas = device.CreateTexture({.m_Width = width, .m_Height = height,
                .m_Format = Format::D32Float, .m_Usage = TextureUsage::DepthStencil | TextureUsage::ShaderResource,
                .m_DebugName = "LocalShadow.CubeAtlas"});
            if (!state->m_Atlas) throw std::runtime_error("local shadow depth allocation failed");
            m_State = std::move(state);
        }
        auto frame = Ant::MakeShared<LocalShadowFrame>();
        frame->m_State = m_State;
        frame->m_bClear = !m_State->m_bInitialized;
        frame->m_Signatures = m_State->m_Signatures;
        frame->m_StaticSignatures = m_State->m_StaticSignatures;
        frame->m_Sources = m_State->m_Sources;
        frame->m_bWind = windTravel > 0 && std::isfinite(time);
        stats.m_LocalShadowBytes = 4ull * width * m_State->m_Atlas->GetDesc().m_Height;
        std::vector<CubeCaster> casters;
        casters.reserve(scene.GetPrimitiveCount());
        scene.ForEachPrimitive([&](const RenderPrimitive& p) {
            if (!HasShadowCastingSurface(p)) return;
            const bool skin = static_cast<bool>(p.m_SkinPalette);
            bool wind = false, stationary = !skin;
            if (frame->m_bWind && !skin)
            {
                stationary = false;
                const auto classify = [&](const auto& material) {
                    if (material && material->GetBinding().m_bThinGlass) return;
                    if (material && material->GetBinding().m_AlphaCutoff >= 0 &&
                        material->GetBinding().m_DiffuseWrap > 0) wind = true;
                    else stationary = true;
                };
                if (p.m_SectionMaterials.empty()) classify(p.m_MaterialResource);
                else for (const auto& material : p.m_SectionMaterials) classify(material);
            }
            if (wind) ++stats.m_LocalShadowWindCasters;
            const auto padding = wind ? Vector3(windTravel, windTravel, windTravel) : Vector3::Zero();
            casters.push_back({p.m_WorldBounds.Origin(), p.m_WorldBounds.BoxExtent() + padding, p.m_Id,
                CasterSignatures(p, nullptr).m_Content, skin, wind, stationary,
                stationary && (p.m_bMotionExpected || p.m_LastMovedSerial != 0)});
        });

        constexpr std::array<Vector3, 6> axes{Vector3{1,0,0}, Vector3{-1,0,0}, Vector3{0,1,0},
            Vector3{0,-1,0}, Vector3{0,0,1}, Vector3{0,0,-1}};
        const double guard = static_cast<double>(tile) / resolution;
        // Authoring order is not a visibility or priority order. Retain cube
        // slots by light position and range across view changes and regional
        // insertion. A colour or cone edit alone does not change a depth map.
        struct Candidate
        {
            std::uint32_t m_Index;
            std::uint64_t m_Source;
            double m_Distance;
            std::uint32_t m_ReceiverMask;
            std::uint32_t m_Slot = UINT32_MAX;
        };
        const ReceiverFrustum receivers(renderToClip);
        std::array<Candidate, LocalShadowFrame::LightCapacity> storage{};
        std::size_t used = 0;
        for (std::uint32_t i = 0; i < count; ++i)
        {
            const auto& light = lights[i];
            const auto position = light.m_Position - origin;
            const double range = light.m_Range;
            const auto receiverMask = receivers.Mask(position, range);
            if (!receiverMask) continue;
            std::uint64_t source = HashSeed;
            for (int axis = 0; axis < 3; ++axis)
                Hash(source, std::bit_cast<std::uint64_t>(Component(light.m_Position, axis)));
            Hash(source, std::bit_cast<std::uint64_t>(range));
            storage[used++] = {i, source, position.LengthSquared() / (range * range), receiverMask};
        }
        const auto capacity = static_cast<std::size_t>(rows * 4u);
        auto candidates = std::span(storage).first(used);
        if (used > capacity)
        {
            // Hysteresis only when oversubscribed. Direct and indirect lighting
            // are always evaluated for every source, including unallocated ones.
            for (auto& item : candidates)
                if (std::ranges::find(frame->m_Sources, item.m_Source) != frame->m_Sources.end())
                    item.m_Distance *= .84;
            std::stable_sort(candidates.begin(), candidates.end(), [](const auto& a, const auto& b) {
                return a.m_Distance < b.m_Distance;
            });
            candidates = candidates.first(capacity);
        }
        std::array<bool, LocalShadowFrame::AtlasCapacity> occupied{};
        for (auto& item : candidates)
            for (std::uint32_t j = 0; j < capacity; ++j)
                if (!occupied[j] && frame->m_Sources[j] == item.m_Source)
                {
                    item.m_Slot = j;
                    occupied[j] = true;
                    break;
                }
        std::array<std::vector<RenderPrimitiveId>, 12> faceLists;
        std::array<std::vector<RenderPrimitiveId>, 6> rigidLists;
        for (auto& item : candidates)
        {
            if (item.m_Slot == UINT32_MAX)
            {
                const auto first = std::find(occupied.begin(), occupied.begin() + capacity, false);
                item.m_Slot = static_cast<std::uint32_t>(first - occupied.begin());
                *first = true;
                frame->m_Sources[item.m_Slot] = item.m_Source;
            }
            const auto i = item.m_Index;
            const auto source = item.m_Source;
            frame->m_Slots[i] = static_cast<std::uint8_t>(item.m_Slot + 1);
            const auto& light = lights[i];
            const auto position = light.m_Position - origin;
            const double range = light.m_Range;
            ++stats.m_LocalShadowLights;
            const auto nearPlane = std::min(.12, .055 * range);
            const auto emission = ReceiverFrustum::EmissionMask(light, nearPlane);
            auto projection = Matrix4x4::PerspectiveFovLH(90.0, 1.0, nearPlane, range);
            projection.Set(0, 0, 1.0 / guard);
            projection.Set(1, 1, 1.0 / guard);
            // Every PCF and blocker tap stays on the centre ray's guarded
            // face. Hidden faces retain their prior signature until re-entry.
            const auto receiverFaces = emission & item.m_ReceiverMask;
            std::array<std::uint64_t, 12> signatures;
            signatures.fill(source);
            std::array<std::uint64_t, 6> stationarySignatures;
            stationarySignatures.fill(source);
            for (auto& list : rigidLists) list.clear();
            std::array<bool, 6> windy{};
            // Stagger updates by the stable light position, never the camera
            // or the visible-light index. All faces of a lamp share one phase.
            const auto windTick = frame->m_bWind ?
                std::bit_cast<std::uint64_t>(std::floor(time * 8.0 + (source & 255u) / 256.0)) : 0ull;
            for (auto& list : faceLists) list.clear();
            for (const auto& caster : casters)
            {
                const auto delta = caster.m_Center - light.m_Position;
                double lo[3], hi[3], separation[3], distance2 = 0;
                for (int a = 0; a < 3; ++a)
                {
                    lo[a] = Component(delta, a) - Component(caster.m_Extent, a);
                    hi[a] = Component(delta, a) + Component(caster.m_Extent, a);
                    separation[a] = std::max(0., std::max(lo[a], -hi[a]));
                    distance2 += separation[a] * separation[a];
                }
                if (distance2 > range * range) continue;
                for (int f = 0; f < 6; ++f)
                {
                    if (!(receiverFaces & (1u << f))) continue;
                    const auto a = f / 2;
                    const double farthest = (f & 1) ? -lo[a] : hi[a];
                    if (farthest < nearPlane || std::max(separation[(a + 1) % 3], separation[(a + 2) % 3]) > guard * farthest)
                        continue;
                    if (caster.m_bStatic)
                    {
                        // A mixed trunk/leaf mesh contributes different
                        // stationary sections when wind switches on or off.
                        Hash(signatures[f], caster.m_Signature);
                        Hash(signatures[f], static_cast<std::uint64_t>(caster.m_bWind));
                        if (caster.m_bRigidMotion) rigidLists[f].push_back(caster.m_Id);
                        else
                        {
                            Hash(stationarySignatures[f], caster.m_Signature);
                            Hash(stationarySignatures[f], static_cast<std::uint64_t>(caster.m_bWind));
                            faceLists[f].push_back(caster.m_Id);
                        }
                    }
                    if (caster.m_bSkinned || caster.m_bWind)
                    {
                        Hash(signatures[f + 6], caster.m_Signature);
                        faceLists[f + 6].push_back(caster.m_Id);
                        windy[f] |= caster.m_bWind;
                    }
                }
            }
            for (std::uint32_t f = 0; f < faceLists.size(); ++f)
            {
                const auto face = f % 6;
                const auto index = item.m_Slot * 6 + face;
                const bool moving = f >= 6;
                // Leave the committed signature alone. On re-entry a dirty
                // face will be rasterized before its bit is exposed to shading.
                if (!(receiverFaces & (1u << face))) continue;
                const auto slot = moving ? index + LocalShadowFrame::AtlasCapacity * 6 : index;
                if (moving && !faceLists[f].empty())
                    frame->m_MovingFaces[i] |= static_cast<std::uint8_t>(1u << face);
                if (moving && faceLists[f].empty() && !frame->m_Signatures[slot]) continue;
                if (moving && windy[face])
                {
                    Hash(signatures[f], windTick);
                    Hash(signatures[f], std::bit_cast<std::uint32_t>(windTravel));
                }
                const auto signature = moving && faceLists[f].empty() ? 0ull : signatures[f];
                if (!frame->m_bClear && frame->m_Signatures[slot] == signature)
                {
                    ++stats.m_LocalShadowCached;
                    continue;
                }
                frame->m_Signatures[slot] = signature;
                const auto up = face >= 4 ? Vector3{0,1,0} : Vector3{0,0,1};
                auto& update = frame->m_Tiles.emplace_back();
                update.m_RenderToClip = Matrix4x4::LookAtLH(position, position + axes[face], up) * projection;
                const auto stride = moving ? tile/2 : tile;
                const auto pitch = moving ? columns * 2 : columns;
                const auto offset = moving ? m_State->m_Atlas->GetDesc().m_Height * 4 / 5 : 0u;
                update.m_Viewport = ViewportDesc(static_cast<float>(stride), static_cast<float>(stride));
                update.m_Viewport.m_X = static_cast<float>(index % pitch * stride);
                update.m_Viewport.m_Y = static_cast<float>(offset + index / pitch * stride);
                update.m_Casters = faceLists[f];
                update.m_bMovingLayer = moving;
                if (!moving && !rigidLists[face].empty())
                {
                    // Only moving rigid casters share the full-resolution
                    // stationary layer. Wind and skin retain their own depth.
                    const auto stable = stationarySignatures[face];
                    if (!update.m_Casters.empty() && stable != 0 && m_State->EnsureStationary(device))
                    {
                        update.m_bRestoreStatic = true;
                        frame->m_bRestoreStatic = true;
                        auto stationary = std::move(update.m_Casters);
                        update.m_Casters = rigidLists[face];
                        if (frame->m_StaticSignatures[index] != stable)
                        {
                            frame->m_StaticSignatures[index] = stable;
                            frame->m_bStaticFill = true;
                            VirtualShadowTile fill{update.m_Viewport, update.m_RenderToClip, std::move(stationary)};
                            fill.m_bStaticFill = true;
                            frame->m_Tiles.push_back(std::move(fill));
                        }
                    }
                    else
                        update.m_Casters.insert(update.m_Casters.end(), rigidLists[face].begin(), rigidLists[face].end());
                }
                if (moving && windy[face]) ++stats.m_LocalShadowWindFaces;
            }
        }
        if (m_State->m_Stationary)
            stats.m_LocalShadowBytes += 4ull * width * m_State->m_Stationary->GetDesc().m_Height;
        m_State->m_Pending = frame;
        return frame;
    }
}

