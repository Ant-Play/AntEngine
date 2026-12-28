#include "RenderGraphBuilder.h"

#include <array>
#include <bit>
#include <stdexcept>

namespace Ant::Render
{
    namespace
    {
        constexpr std::uint64_t MinHeapAlignment = 64ull * 1024;

        std::uint64_t Align(std::uint64_t value, std::uint64_t alignment)
        {
            if (!std::has_single_bit(alignment) || value > std::numeric_limits<std::uint64_t>::max() - (alignment - 1))
                throw std::overflow_error("RenderGraph placed resource alignment or size is invalid");
            return (value + alignment - 1) & ~(alignment - 1);
        }

        struct Slot
        {
            std::uint64_t m_Offset;
            std::uint64_t m_Capacity;
            std::size_t m_LastUse;
            std::size_t m_Resource;
        };

        struct HeapPlan
        {
            std::uint64_t m_Bytes = 0;
            std::uint64_t m_Alignment = MinHeapAlignment;
            std::vector<Slot> m_Slots;
        };
    }

    std::vector<RenderGraphBuilder::PlacedResource> RenderGraphBuilder::AllocatePlacements(RHI::IRHIDevice& device,
        RHI::IRHICommandList& commands, const Compiled& compiled)
    {
        using namespace RHI;
        const auto tier = device.GetTransientHeapTier();
        if (tier == 0 || !commands.SupportsSubmissionFenceNotifications()) return {};
        const bool alias = m_TransientPool->GetMode() == RenderGraphTransientMode::Aliased;
        constexpr std::size_t ClassCount = static_cast<std::size_t>(TransientHeapClass::Count);
        std::array<HeapPlan, ClassCount> heaps;
        std::vector<RenderGraphPlacement> placements;
        std::vector<std::size_t> ordered;
        for (std::size_t index = 0; index < m_Resources.size(); ++index)
            if (m_Resources[index].m_bTransient && compiled.m_FirstUse[index] != NoPass)
                ordered.push_back(index);
        std::ranges::stable_sort(ordered, {}, [&](std::size_t index) { return compiled.m_FirstUse[index]; });

        for (const auto index : ordered)
        {
            const auto& resource = m_Resources[index];
            const auto first = compiled.m_FirstUse[index];
            const auto last = compiled.m_LastUse[index];
            const auto& opening = m_Passes[compiled.m_Order[first]];
            TransientAllocationInfo info;
            if (resource.m_Kind == RenderGraphResourceKind::Texture)
            {
                info = device.GetTransientAllocationInfo(resource.m_TextureDesc);
                if (info.m_Class == TransientHeapClass::RenderTargetOrDepth)
                {
                    // Legacy D3D12 activation requires a full clear to initialize attachment metadata.
                    if (resource.m_TextureDesc.m_MipLevels != 1 || opening.m_Kind != PassKind::Raster) continue;
                    const auto attachment = std::ranges::find(opening.m_Uses, index, &ResourceUse::m_Resource);
                    const bool clearColor = attachment->m_Access == ResourceAccess::RenderTarget &&
                        opening.m_Raster.m_ColorLoad == AttachmentLoadOp::Clear;
                    const bool clearDepth = attachment->m_Access == ResourceAccess::DepthWrite &&
                        opening.m_Raster.m_DepthLoad == AttachmentLoadOp::Clear;
                    if (!clearColor && !clearDepth) continue;
                }
            }
            else if (resource.m_Kind == RenderGraphResourceKind::Buffer)
                info = device.GetTransientAllocationInfo(resource.m_BufferDesc);
            if (!info.m_Bytes || !std::has_single_bit(info.m_Alignment)) continue;

            const auto category = tier >= 2 ? TransientHeapClass::Mixed : info.m_Class;
            auto& heap = heaps[static_cast<std::size_t>(category)];
            heap.m_Alignment = std::max(heap.m_Alignment, info.m_Alignment);
            Slot* best = nullptr;
            if (alias)
                for (auto& slot : heap.m_Slots)
                    if (slot.m_LastUse < first && slot.m_Capacity >= info.m_Bytes && slot.m_Offset % info.m_Alignment == 0 &&
                        (!best || slot.m_Capacity < best->m_Capacity))
                        best = &slot;
            RenderGraphPlacement placement{.m_Resource = index, .m_FirstUse = first, .m_LastUse = last,
                .m_Bytes = info.m_Bytes, .m_Alignment = info.m_Alignment, .m_HeapClass = category};
            if (best)
            {
                placement.m_Offset = best->m_Offset;
                placement.m_AliasBefore = best->m_Resource;
                best->m_LastUse = last;
                best->m_Resource = index;
            }
            else
            {
                placement.m_Offset = Align(heap.m_Bytes, info.m_Alignment);
                if (info.m_Bytes > std::numeric_limits<std::uint64_t>::max() - placement.m_Offset)
                    throw std::overflow_error("RenderGraph transient heap capacity overflow");
                heap.m_Bytes = placement.m_Offset + info.m_Bytes;
                heap.m_Slots.push_back({placement.m_Offset, info.m_Bytes, last, index});
            }
            placements.push_back(placement);
        }
        if (placements.empty()) return {};

        std::array<IRHITransientHeap*, ClassCount> leases{};
        for (std::size_t index = 0; index < heaps.size(); ++index)
        {
            const auto& heap = heaps[index];
            if (heap.m_Bytes)
                leases[index] = m_TransientPool->AcquireHeap(device, commands, Align(heap.m_Bytes, heap.m_Alignment),
                    heap.m_Alignment, static_cast<TransientHeapClass>(index));
        }
        std::vector<PlacedResource> resources(m_Resources.size());
        for (const auto& placement : placements)
        {
            const auto& source = m_Resources[placement.m_Resource];
            auto& result = resources[placement.m_Resource];
            result.m_Heap = leases[static_cast<std::size_t>(placement.m_HeapClass)];
            result.m_AliasBefore = placement.m_AliasBefore;
            if (!result.m_Heap) throw std::runtime_error("RenderGraph placed resource is missing its heap lease");
            if (source.m_Kind == RenderGraphResourceKind::Texture)
                result.m_Resource = device.CreatePlacedTexture(source.m_TextureDesc, *result.m_Heap, placement.m_Offset);
            else
                result.m_Resource = device.CreatePlacedBuffer(source.m_BufferDesc, *result.m_Heap, placement.m_Offset);
            if (!result.m_Resource) throw std::runtime_error("RenderGraph could not create placed resource " + source.m_Name);
        }
        m_Placements = std::move(placements);
        return resources;
    }
}
