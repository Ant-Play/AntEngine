#include "D3D12Buffer.h"
#include "D3D12Device.h"
#include "D3D12Texture.h"

#include <limits>
#include <stdexcept>

namespace Ant::D3D12
{
    namespace
    {
        using RHI::TransientHeapClass;

        D3D12_HEAP_FLAGS ToHeapFlags(TransientHeapClass category)
        {
            switch (category)
            {
            case TransientHeapClass::Mixed: return D3D12_HEAP_FLAG_ALLOW_ALL_BUFFERS_AND_TEXTURES;
            case TransientHeapClass::Buffer: return D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS;
            case TransientHeapClass::Texture: return D3D12_HEAP_FLAG_ALLOW_ONLY_NON_RT_DS_TEXTURES;
            case TransientHeapClass::RenderTargetOrDepth: return D3D12_HEAP_FLAG_ALLOW_ONLY_RT_DS_TEXTURES;
            default: throw std::invalid_argument("Invalid D3D12 transient heap class");
            }
        }

        class D3D12TransientHeap final : public RHI::IRHITransientHeap
        {
        public:
            D3D12TransientHeap(ID3D12Device& device, std::uint64_t bytes, std::uint64_t alignment, TransientHeapClass category)
                : m_Device(device), m_Size(bytes), m_Alignment(alignment), m_Class(category)
            {
                D3D12_HEAP_DESC desc{};
                desc.SizeInBytes = bytes;
                desc.Alignment = alignment;
                desc.Properties.Type = D3D12_HEAP_TYPE_DEFAULT;
                desc.Properties.CreationNodeMask = 1;
                desc.Properties.VisibleNodeMask = 1;
                desc.Flags = ToHeapFlags(category);
                ThrowIfFailed(device.CreateHeap(&desc, IID_PPV_ARGS(&m_Heap)), "Create D3D12 transient heap");
                SetD3D12DebugName(*m_Heap.Get(), "RenderGraph.TransientHeap");
            }

            std::uint64_t GetSize() const noexcept override { return m_Size; }
            std::uint64_t GetAlignment() const noexcept override { return m_Alignment; }
            TransientHeapClass GetClass() const noexcept override { return m_Class; }
            ID3D12Heap* GetHeap() const noexcept { return m_Heap.Get(); }
            bool IsOwnedBy(const ID3D12Device& device) const noexcept { return &device == &m_Device; }

        private:
            ID3D12Device& m_Device;
            std::uint64_t m_Size;
            std::uint64_t m_Alignment;
            TransientHeapClass m_Class;
            ComPtr<ID3D12Heap> m_Heap;
        };

        D3D12TransientPlacement GetPlacement(ID3D12Device& device, const RHI::IRHITransientHeap& heap,
            std::uint64_t offset, RHI::TransientAllocationInfo info)
        {
            const auto* native = dynamic_cast<const D3D12TransientHeap*>(&heap);
            if (!native || !native->IsOwnedBy(device) || !info.m_Bytes || !info.m_Alignment ||
                (heap.GetClass() != TransientHeapClass::Mixed && heap.GetClass() != info.m_Class) ||
                offset % info.m_Alignment || offset > heap.GetSize() || info.m_Bytes > heap.GetSize() - offset)
                throw std::invalid_argument("D3D12 placed resource has an incompatible heap, alignment, or extent");
            return {ComPtr<ID3D12Heap>(native->GetHeap()), offset, info.m_Bytes};
        }

        struct NativePlacement
        {
            ID3D12Resource* m_Resource = nullptr;
            const D3D12TransientPlacement* m_Placement = nullptr;
            const D3D12CommandQueue* m_Owner = nullptr;
        };

        NativePlacement DescribePlacement(RHI::IRHIResource& resource)
        {
            if (const auto* buffer = dynamic_cast<const D3D12Buffer*>(&resource))
                return {buffer->GetNativeResource(), &buffer->GetPlacement(), buffer->GetOwnerQueue()};
            if (const auto* texture = dynamic_cast<const D3D12Texture*>(&resource))
                return {texture->GetResource(), &texture->GetPlacement(), texture->GetOwnerQueue()};
            return {};
        }
    }

    std::uint32_t D3D12Device::GetTransientHeapTier() const noexcept
    {
        D3D12_FEATURE_DATA_D3D12_OPTIONS options{};
        if (FAILED(m_Device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &options, sizeof(options))))
            return 0;
        return options.ResourceHeapTier == D3D12_RESOURCE_HEAP_TIER_2 ? 2 : 1;
    }

    RHI::TransientAllocationInfo D3D12Device::GetTransientAllocationInfo(const RHI::TextureDesc& desc) const noexcept
    {
        const auto native = DescribeTexture(desc);
        const auto info = m_Device->GetResourceAllocationInfo(0, 1, &native);
        const auto category = (native.Flags & (D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET | D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL))
            ? TransientHeapClass::RenderTargetOrDepth : TransientHeapClass::Texture;
        if (info.SizeInBytes == std::numeric_limits<std::uint64_t>::max()) return {};
        return {info.SizeInBytes, info.Alignment, category};
    }

    RHI::TransientAllocationInfo D3D12Device::GetTransientAllocationInfo(const RHI::BufferDesc& desc) const noexcept
    {
        using RHI::BufferUsage;
        if (desc.m_Usage == BufferUsage::Uniform || desc.m_Usage == BufferUsage::Unknown || desc.m_Usage == BufferUsage::HostRead)
            return {};
        const auto native = DescribeBuffer(desc);
        const auto info = m_Device->GetResourceAllocationInfo(0, 1, &native);
        if (info.SizeInBytes == std::numeric_limits<std::uint64_t>::max()) return {};
        return {info.SizeInBytes, info.Alignment, TransientHeapClass::Buffer};
    }

    Ant::UniquePtr<RHI::IRHITransientHeap> D3D12Device::CreateTransientHeap(
        std::uint64_t bytes, std::uint64_t alignment, TransientHeapClass category)
    {
        const auto tier = GetTransientHeapTier();
        if (!tier || (tier < 2 && category == TransientHeapClass::Mixed) || !bytes ||
            (alignment != D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT && alignment != D3D12_DEFAULT_MSAA_RESOURCE_PLACEMENT_ALIGNMENT) ||
            bytes % alignment)
            throw std::invalid_argument("D3D12 transient heap size, alignment, or heap tier is incompatible");
        return Ant::MakeUnique<D3D12TransientHeap>(*m_Device.Get(), bytes, alignment, category);
    }

    Ant::UniquePtr<RHI::IRHITexture> D3D12Device::CreatePlacedTexture(
        const RHI::TextureDesc& desc, RHI::IRHITransientHeap& heap, std::uint64_t offset)
    {
        return Ant::MakeUnique<D3D12Texture>(m_Device.Get(), m_GraphicsQueue, *this, desc, nullptr,
            GetPlacement(*m_Device.Get(), heap, offset, GetTransientAllocationInfo(desc)));
    }

    Ant::UniquePtr<RHI::IRHIBuffer> D3D12Device::CreatePlacedBuffer(
        const RHI::BufferDesc& desc, RHI::IRHITransientHeap& heap, std::uint64_t offset)
    {
        return Ant::MakeUnique<D3D12Buffer>(m_Device.Get(), m_GraphicsQueue, desc, nullptr,
            GetPlacement(*m_Device.Get(), heap, offset, GetTransientAllocationInfo(desc)));
    }

    void D3D12CommandList::ActivateTransientResource(const RHI::IRHITransientHeap& heap, RHI::IRHIResource* before,
        RHI::IRHIResource& after)
    {
        if (!m_bOpen || m_bRenderPassActive || before == &after)
            throw std::logic_error("D3D12 transient activation requires distinct resources outside a raster pass");
        const auto* native = dynamic_cast<const D3D12TransientHeap*>(&heap);
        if (!native || !native->IsOwnedBy(*m_Device))
            throw std::invalid_argument("D3D12 transient activation heap is owned by another device");
        const auto current = DescribePlacement(after);
        const auto valid = [&](const NativePlacement& placement)
        {
            return placement.m_Resource && placement.m_Owner == m_CommandQueue.get() &&
                placement.m_Placement->m_Heap.Get() == native->GetHeap();
        };
        if (!valid(current))
            throw std::invalid_argument("D3D12 transient activation requires a placement on the requested heap");
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_ALIASING;
        barrier.Aliasing.pResourceAfter = current.m_Resource;
        if (before)
        {
            const auto previous = DescribePlacement(*before);
            if (!valid(previous) || current.m_Placement->m_Offset >= previous.m_Placement->m_Offset + previous.m_Placement->m_Size ||
                previous.m_Placement->m_Offset >= current.m_Placement->m_Offset + current.m_Placement->m_Size)
                throw std::invalid_argument("D3D12 aliasing barrier requires overlapping placements on the same heap");
            barrier.Aliasing.pResourceBefore = previous.m_Resource;
            m_ReferencedResources.emplace_back(previous.m_Resource);
        }
        m_ReferencedPipelineObjects.emplace_back(native->GetHeap());
        m_ReferencedResources.emplace_back(current.m_Resource);
        m_CommandList->ResourceBarrier(1, &barrier);
    }
}
