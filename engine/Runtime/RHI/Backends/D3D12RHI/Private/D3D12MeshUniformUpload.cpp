#include "D3D12MeshUniformUpload.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <sstream>
#include <stdexcept>

namespace Ant::D3D12
{
    namespace
    {
        D3D12_HEAP_PROPERTIES MakeUploadHeapProperties() noexcept
        {
            D3D12_HEAP_PROPERTIES heapProperties{};
            heapProperties.Type = D3D12_HEAP_TYPE_UPLOAD;
            heapProperties.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
            heapProperties.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;
            heapProperties.CreationNodeMask = 1;
            heapProperties.VisibleNodeMask = 1;
            return heapProperties;
        }

        D3D12_RESOURCE_DESC MakeUploadBufferDesc(std::uint64_t sizeInBytes) noexcept
        {
            D3D12_RESOURCE_DESC resourceDesc{};
            resourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            resourceDesc.Alignment = 0;
            resourceDesc.Width = sizeInBytes;
            resourceDesc.Height = 1;
            resourceDesc.DepthOrArraySize = 1;
            resourceDesc.MipLevels = 1;
            resourceDesc.Format = DXGI_FORMAT_UNKNOWN;
            resourceDesc.SampleDesc.Count = 1;
            resourceDesc.SampleDesc.Quality = 0;
            resourceDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            resourceDesc.Flags = D3D12_RESOURCE_FLAG_NONE;
            return resourceDesc;
        }

        void CopyFloat4x4(float (&destination)[16], const float (&source)[16]) noexcept
        {
            std::memcpy(destination, source, sizeof(destination));
        }

        void CopyFloat4(float (&destination)[4], const float (&source)[4]) noexcept
        {
            std::memcpy(destination, source, sizeof(destination));
        }

        std::uint64_t HashConstantBytes(std::span<const std::byte> bytes) noexcept
        {
            // Word-wise hashing keeps repeated palettes inexpensive. Full byte equality is
            // checked on every cache hit, including collisions and reused source addresses.
            std::uint64_t hash = 0x9e3779b97f4a7c15ull ^ bytes.size();
            // Mesh constants can be several hundred bytes per draw. Four
            // independent lanes avoid a multiply dependency for every word.
            // The bucket key is private to this frame, with a byte-for-byte
            // comparison on hits, including collisions and partial tails.
            if (bytes.size() >= 32)
            {
                auto a = hash, b = ~hash, c = std::rotl(hash, 23), d = std::rotl(hash, 47);
                constexpr std::uint64_t multiplier = 0x9e3779b185ebca87ull;
                do
                {
                    std::uint64_t words[4];
                    std::memcpy(words, bytes.data(), sizeof(words));
                    a = std::rotl(a ^ words[0], 21) * multiplier;
                    b = std::rotl(b ^ words[1], 21) * multiplier;
                    c = std::rotl(c ^ words[2], 21) * multiplier;
                    d = std::rotl(d ^ words[3], 21) * multiplier;
                    bytes = bytes.subspan(sizeof(words));
                } while (bytes.size() >= 32);
                hash = a ^ std::rotl(b, 17) ^ std::rotl(c, 35) ^ std::rotl(d, 52);
                hash ^= hash >> 32;
            }
            while (bytes.size() >= sizeof(std::uint64_t))
            {
                std::uint64_t word;
                std::memcpy(&word, bytes.data(), sizeof(word));
                hash = std::rotl(hash ^ word, 21) * 0x9e3779b185ebca87ull;
                bytes = bytes.subspan(sizeof(word));
            }
            for (const auto byte : bytes)
                hash = std::rotl(hash ^ std::to_integer<std::uint64_t>(byte), 21) * 0x9e3779b185ebca87ull;
            return hash;
        }
    }

    struct D3D12FrameUploadArena::UploadPage final
    {
        UploadPage(ID3D12Device* device, std::uint64_t capacityInBytes)
            : m_CapacityInBytes(capacityInBytes)
        {
            if (device == nullptr)
            {
                throw std::runtime_error("D3D12 frame upload requires a valid device");
            }

            if (capacityInBytes == 0)
            {
                throw std::runtime_error("D3D12 frame upload page requires a non-zero size");
            }

            const D3D12_HEAP_PROPERTIES heapProperties = MakeUploadHeapProperties();
            const D3D12_RESOURCE_DESC resourceDesc = MakeUploadBufferDesc(capacityInBytes);
            ThrowIfFailed(
                device->CreateCommittedResource(
                    &heapProperties,
                    D3D12_HEAP_FLAG_NONE,
                    &resourceDesc,
                    D3D12_RESOURCE_STATE_GENERIC_READ,
                    nullptr,
                    IID_PPV_ARGS(&m_Buffer)),
                "Create D3D12 frame upload buffer");

            D3D12_RANGE readRange{0, 0};
            ThrowIfFailed(
                m_Buffer->Map(0, &readRange, reinterpret_cast<void**>(&m_MappedData)),
                "Map D3D12 frame upload buffer");
        }

        ~UploadPage()
        {
            if (m_Buffer != nullptr)
            {
                m_Buffer->Unmap(0, nullptr);
            }
        }

        bool HasSpaceFor(std::uint64_t sizeInBytes, std::uint64_t alignment) const noexcept
        {
            const auto offset = (m_OffsetInBytes + alignment - 1) & ~(alignment - 1);
            return offset <= m_CapacityInBytes && sizeInBytes <= (m_CapacityInBytes - offset);
        }

        D3D12FrameUploadArena::Allocation Reserve(
            std::uint64_t reservation,
            std::uint64_t alignment)
        {
            if (!HasSpaceFor(reservation, alignment))
            {
                throw std::runtime_error("D3D12 frame upload page overflow");
            }

            const auto offset = (m_OffsetInBytes + alignment - 1) & ~(alignment - 1);
            m_OffsetInBytes = offset + reservation;
            return {m_Buffer.Get(), offset};
        }

        ComPtr<ID3D12Resource> m_Buffer;
        std::uint8_t* m_MappedData = nullptr;
        std::uint64_t m_CapacityInBytes = 0;
        std::uint64_t m_OffsetInBytes = 0;
    };

    D3D12MeshPrimitiveUniformConstants MakeD3D12MeshPrimitiveUniformConstants(
        const Ant::RHI::MeshPrimitiveUniformData& uniformData)
    {
        D3D12MeshPrimitiveUniformConstants constants;
        CopyFloat4x4(constants.m_LocalToWorld, uniformData.m_LocalToWorld);
        CopyFloat4x4(constants.m_NormalToWorld, uniformData.m_NormalToWorld);
        CopyFloat4x4(constants.m_PreviousLocalToWorld, uniformData.m_PreviousLocalToWorld);
        CopyFloat4(constants.m_BoundsOrigin, uniformData.m_BoundsOrigin);
        CopyFloat4(constants.m_BoundsExtent, uniformData.m_BoundsExtent);
        constants.m_BoundsRadiusAndPadding[0] = uniformData.m_BoundsRadius;
        CopyFloat4(constants.m_MaterialBaseColor, uniformData.m_MaterialBaseColor);
        constants.m_PrimitiveIds[0] = uniformData.m_PrimitiveIndex;
        constants.m_PrimitiveIds[1] = uniformData.m_PrimitiveGeneration;
        constants.m_PrimitiveIds[2] = uniformData.m_Flags;
        CopyFloat4(constants.m_MaterialParameters, uniformData.m_MaterialParameters);
        CopyFloat4(constants.m_MaterialEmissive, uniformData.m_MaterialEmissive);
        CopyFloat4(constants.m_MaterialSpecular, uniformData.m_MaterialSpecular);
        CopyFloat4(constants.m_MaterialClearcoat, uniformData.m_MaterialClearcoat);
        return constants;
    }

    D3D12MeshViewUniformConstants MakeD3D12MeshViewUniformConstants(
        const Ant::RHI::MeshViewUniformData& uniformData)
    {
        return uniformData;
    }

    D3D12ForwardLightUniformConstants MakeD3D12ForwardLightUniformConstants(
        const Ant::RHI::MeshForwardLightUniformData& uniformData)
    {
        return uniformData;
    }

    D3D12FrameUploadArena::D3D12FrameUploadArena(std::uint64_t pageBytes, std::uint64_t limitBytes, std::string_view name)
        : m_PageBytes(pageBytes), m_Name(name), m_Usage{.m_LimitBytes = limitBytes}
    {
        if (!std::has_single_bit(pageBytes) || limitBytes == 0 || limitBytes % pageBytes != 0)
            throw std::invalid_argument("D3D12 frame upload arena requires aligned page and budget sizes");
    }

    D3D12FrameUploadArena::~D3D12FrameUploadArena() = default;

    void D3D12FrameUploadArena::ReservePages(ID3D12Device* device, std::size_t count)
    {
        if (!device || count > m_Usage.m_LimitBytes / m_PageBytes)
            throw std::invalid_argument("Invalid D3D12 upload reservation");
        while (m_Pages.size() < count)
            m_Pages.push_back(std::make_unique<UploadPage>(device, m_PageBytes));
    }

    void D3D12FrameUploadArena::Reset() noexcept
    {
        m_CurrentPage = 0;
        m_Usage = {.m_ContextPeakUsedBytes = m_Usage.m_ContextPeakUsedBytes, .m_LimitBytes = m_Usage.m_LimitBytes};
        for (std::unique_ptr<UploadPage>& page : m_Pages)
        {
            page->m_OffsetInBytes = 0;
        }
    }

    RHI::RecordingUploadArenaUsage D3D12FrameUploadArena::GetUsage() const noexcept
    {
        auto result = m_Usage;
        result.m_ReservedBytes = m_Pages.size() * m_PageBytes;
        return result;
    }

    RHI::RecordingUploadKindUsage& D3D12FrameUploadArena::CountRequest(RHI::RecordingUploadKind kind, std::size_t bytes) noexcept
    {
        auto& stats = m_Usage.m_Kinds[static_cast<std::size_t>(kind)];
        ++stats.m_Requests;
        stats.m_RequestedBytes += bytes;
        return stats;
    }

    void D3D12FrameUploadArena::ThrowExhausted(RHI::RecordingUploadKind kind, std::uint64_t bytes,
        std::uint64_t reservation, std::uint64_t alignment) const
    {
        const auto usage = GetUsage();
        std::ostringstream message;
        message << "D3D12 frame " << m_Name << " upload budget exhausted"
                << " requestType=" << RHI::GetRecordingUploadKindName(kind) << " requestBytes=" << bytes
                << " reservationBytes=" << reservation << " alignment=" << alignment
                << " usedBytes=" << usage.m_UsedBytes << " copiedBytes=" << usage.m_CopiedBytes
                << " reservedBytes=" << usage.m_ReservedBytes << " limitBytes=" << usage.m_LimitBytes;
        for (std::size_t i = 0; i < usage.m_Kinds.size(); ++i)
        {
            const auto& stats = usage.m_Kinds[i];
            if (stats.m_Requests)
                message << ' ' << RHI::GetRecordingUploadKindName(static_cast<RHI::RecordingUploadKind>(i))
                        << "={requests:" << stats.m_Requests << ", allocations:" << stats.m_Allocations
                        << ", reuses:" << stats.m_Reuses << ", requestedBytes:" << stats.m_RequestedBytes
                        << ", copiedBytes:" << stats.m_CopiedBytes << '}';
        }
        throw std::overflow_error(message.str());
    }

    std::size_t D3D12FrameUploadArena::TransferCapacity(std::uint64_t alignment, std::size_t unit) const
    {
        if (!std::has_single_bit(alignment) || alignment > m_PageBytes || !unit || unit > m_PageBytes)
            throw std::invalid_argument("D3D12 transfer unit must fit an aligned upload page");
        if (m_CurrentPage < m_Pages.size())
        {
            const auto offset = (m_Pages[m_CurrentPage]->m_OffsetInBytes + alignment - 1) & ~(alignment - 1);
            const auto units = (m_PageBytes - offset) / unit;
            if (units) return static_cast<std::size_t>(units);
        }
        return GetPageBytes() / unit;
    }

    D3D12FrameUploadArena::Allocation D3D12FrameUploadArena::UploadRegion(ID3D12Device* device,
        RHI::RecordingUploadKind kind, std::span<const std::byte> data, std::uint64_t alignment)
    {
        (void)CountRequest(kind, data.size());
        return UploadRecorded(device, kind, data, data.size(), alignment);
    }

    D3D12FrameUploadArena::Allocation D3D12FrameUploadArena::UploadRecorded(ID3D12Device* device,
        RHI::RecordingUploadKind kind, std::span<const std::byte> data, std::uint64_t reservation, std::uint64_t alignment)
    {
        const auto dest = ReserveRecorded(device, kind, data.size(), reservation, alignment);
        std::memcpy(m_Pages[m_CurrentPage]->m_MappedData + dest.m_Offset, data.data(), data.size());
        return dest;
    }

    D3D12FrameUploadArena::Allocation D3D12FrameUploadArena::UploadTextureRows(ID3D12Device* device,
        std::span<const std::byte> data, std::uint32_t rowBytes, std::uint32_t sourcePitch, std::uint32_t targetPitch)
    {
        if (!rowBytes || sourcePitch < rowBytes || targetPitch < rowBytes || data.empty() ||
            data.size() % sourcePitch || targetPitch % D3D12_TEXTURE_DATA_PITCH_ALIGNMENT)
            throw std::invalid_argument("D3D12 texture upload requires complete, aligned rows");
        const auto rows = data.size() / sourcePitch;
        if (rows > m_PageBytes / targetPitch)
            throw std::invalid_argument("D3D12 texture upload rows exceed the current page");
        const auto bytes = rows * rowBytes;
        constexpr auto kind = RHI::RecordingUploadKind::TextureTransfer;
        (void)CountRequest(kind, bytes);
        const auto dest = ReserveRecorded(device, kind, bytes, rows * targetPitch, D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT);
        auto* target = m_Pages[m_CurrentPage]->m_MappedData + dest.m_Offset;
        // Padding between rows is outside the copy footprint. Do not allocate a
        // temporary image or copy those bytes through a second CPU buffer.
        if (sourcePitch == rowBytes && targetPitch == rowBytes)
            std::memcpy(target, data.data(), bytes);
        else
            for (std::size_t y = 0; y < rows; ++y)
                std::memcpy(target + y * targetPitch, data.data() + y * sourcePitch, rowBytes);
        return dest;
    }

    D3D12FrameUploadArena::Allocation D3D12FrameUploadArena::ReserveRecorded(ID3D12Device* device,
        RHI::RecordingUploadKind kind, std::uint64_t bytes, std::uint64_t reservation, std::uint64_t alignment)
    {
        if (!bytes || reservation < bytes || reservation > m_PageBytes ||
            !std::has_single_bit(alignment) || alignment > m_PageBytes)
            throw std::invalid_argument("D3D12 frame upload request has an invalid size or alignment");
        while (m_CurrentPage < m_Pages.size() &&
            !m_Pages[m_CurrentPage]->HasSpaceFor(reservation, alignment))
        {
            ++m_CurrentPage;
        }

        if (m_CurrentPage == m_Pages.size())
        {
            if (m_Pages.size() >= m_Usage.m_LimitBytes / m_PageBytes)
                ThrowExhausted(kind, bytes, reservation, alignment);
            ReservePages(device, m_CurrentPage + 1);
        }

        const auto allocation = m_Pages[m_CurrentPage]->Reserve(reservation, alignment);
        auto& stats = m_Usage.m_Kinds[static_cast<std::size_t>(kind)];
        ++stats.m_Allocations;
        stats.m_CopiedBytes += bytes;
        m_Usage.m_CopiedBytes += bytes;
        m_Usage.m_UsedBytes = m_CurrentPage * m_PageBytes + m_Pages[m_CurrentPage]->m_OffsetInBytes;
        m_Usage.m_ContextPeakUsedBytes = std::max(m_Usage.m_ContextPeakUsedBytes, m_Usage.m_UsedBytes);
        return allocation;
    }

    void D3D12TransientUniformAllocator::Reset() noexcept
    {
        m_Last.fill(0);
        m_Heads.fill(0);
        m_Cache.clear();
        m_ConstantBytes.clear();
        m_Arena.Reset();
    }

    D3D12_GPU_VIRTUAL_ADDRESS D3D12TransientUniformAllocator::Upload(ID3D12Device* device, const void* data,
        std::uint64_t sizeInBytes, RHI::RecordingUploadKind kind)
    {
        if (sizeInBytes == 0) return 0;
        if (!data || sizeInBytes > 64ull * 1024)
            throw std::invalid_argument("D3D12 constant buffer upload requires data and at most 64 KiB");
        const auto bytes = std::span(static_cast<const std::byte*>(data), static_cast<std::size_t>(sizeInBytes));
        auto& stats = m_Arena.CountRequest(kind, bytes.size());
        auto& last = m_Last[static_cast<std::size_t>(kind)];
        const auto matches = [&](std::uint32_t index) {
            const auto& cached = m_Cache[index-1];
            return cached.m_Kind == kind && cached.m_Size == bytes.size() &&
                std::memcmp(m_ConstantBytes.data() + cached.m_Offset, bytes.data(), bytes.size()) == 0;
        };
        if (last && matches(last))
        {
            ++stats.m_Reuses;
            return m_Cache[last-1].m_Address;
        }
        const auto key = HashConstantBytes(bytes);
        auto& head = m_Heads[key % m_Heads.size()];
        for (auto i = head; i; i = m_Cache[i-1].m_Next)
        {
            if (m_Cache[i-1].m_Key != key || !matches(i)) continue;
            last = i;
            ++stats.m_Reuses;
            return m_Cache[i-1].m_Address;
        }
        const auto allocation = m_Arena.UploadRecorded(device, kind, bytes, AlignConstantBufferSize(sizeInBytes),
            D3D12ConstantBufferAlignment);
        const auto address = allocation.m_Buffer->GetGPUVirtualAddress() + allocation.m_Offset;
        // Both storage offsets and record counts are bounded by the 16 MiB arena.
        const auto start = static_cast<std::uint32_t>(m_ConstantBytes.size());
        m_ConstantBytes.insert(m_ConstantBytes.end(), bytes.begin(), bytes.end());
        m_Cache.push_back({kind, start, static_cast<std::uint32_t>(bytes.size()), head, key, address});
        head = last = static_cast<std::uint32_t>(m_Cache.size());
        return address;
    }

    D3D12MeshUniformGpuBindings UploadMeshUniformData(
        ID3D12Device* device,
        D3D12TransientUniformAllocator& allocator,
        const Ant::RHI::MeshUniformData& uniformData,
        const Ant::RHI::MaterialBinding* material,
        bool uploadForwardLighting)
    {
        D3D12MeshPrimitiveUniformConstants primitiveConstants =
            MakeD3D12MeshPrimitiveUniformConstants(uniformData.m_Primitive);
        primitiveConstants.m_MaterialEmissive[3] = material ? material->m_AlphaCutoff : -1.0f;
        if (material != nullptr)
        {
            primitiveConstants.m_PrimitiveIds[3] = static_cast<std::uint32_t>(material->m_Flags);
            if (material->m_bThinGlass)
                primitiveConstants.m_PrimitiveIds[3] |= Ant::RHI::ThinGlassPrimitiveFlag;
            for (std::size_t slot = 0; slot < material->m_VirtualTextures.size(); ++slot)
                if (material->m_VirtualTextures[slot].m_Atlas)
                    primitiveConstants.m_PrimitiveIds[3] |= Ant::RHI::VirtualMaterialFlag(slot);
            primitiveConstants.m_MaterialParameters[0] = material->m_Metallic;
            primitiveConstants.m_MaterialParameters[1] = material->m_Roughness;
            primitiveConstants.m_MaterialParameters[2] = material->m_NormalScale;
            if (material->m_BaseColor.m_View &&
                material->m_BaseColor.m_View->GetTexture().GetDesc().m_Format == Ant::RHI::Format::R8G8B8A8Srgb)
                primitiveConstants.m_MaterialParameters[3] = 1.0f;
            std::copy_n(material->m_Emissive, 3, primitiveConstants.m_MaterialEmissive);
            std::copy_n(material->m_SpecularColor, 3, primitiveConstants.m_MaterialSpecular);
            primitiveConstants.m_MaterialSpecular[3] = material->m_SpecularFactor;
            primitiveConstants.m_MaterialClearcoat[0] = material->m_ClearcoatFactor;
            primitiveConstants.m_MaterialClearcoat[1] = material->m_ClearcoatRoughness;
            primitiveConstants.m_MaterialClearcoat[2] = material->m_DiffuseWrap;
            primitiveConstants.m_MaterialClearcoat[3] = material->m_FabricSheen;
            // Preserve the existing primitive ABI. x is still the bounding radius.
            primitiveConstants.m_BoundsRadiusAndPadding[1] = material->m_FiberAnisotropy;
            primitiveConstants.m_BoundsRadiusAndPadding[2] = material->m_IrisDepth;
            primitiveConstants.m_BoundsRadiusAndPadding[3] = material->m_PortraitResponse;
            primitiveConstants.m_MaterialTransmission[0] = material->m_GlassThickness;
            primitiveConstants.m_MaterialTransmission[1] = material->m_GlassIor;
            primitiveConstants.m_MaterialTransmission[2] = material->m_SurfaceRipple;
            primitiveConstants.m_MaterialTransmission[3] = material->m_VaporDensity;
        }
        D3D12MeshUniformGpuBindings bindings;
        bindings.m_PrimitiveConstantBuffer = allocator.Upload(
            device, &primitiveConstants, sizeof(primitiveConstants), RHI::RecordingUploadKind::Primitive);
        bindings.m_ViewConstantBuffer = allocator.Upload(
            device, &uniformData.m_View, sizeof(uniformData.m_View), RHI::RecordingUploadKind::View);
        if (uploadForwardLighting)
            bindings.m_ForwardLightConstantBuffer = allocator.Upload(
                device, &uniformData.m_ForwardLight, sizeof(uniformData.m_ForwardLight), RHI::RecordingUploadKind::ForwardLight);
        return bindings;
    }
}
