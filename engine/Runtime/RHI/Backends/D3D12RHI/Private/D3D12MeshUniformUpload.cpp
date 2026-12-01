#include "D3D12MeshUniformUpload.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace Ant::D3D12
{
    namespace
    {
        constexpr std::uint64_t DefaultUploadPageSizeInBytes = 64u * 1024u;
        constexpr std::size_t MaxUniformUploadPages = 256;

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
    }

    struct D3D12TransientUniformAllocator::UploadPage final
    {
        UploadPage(ID3D12Device* device, std::uint64_t capacityInBytes)
            : m_CapacityInBytes(capacityInBytes)
        {
            if (device == nullptr)
            {
                throw std::runtime_error("D3D12 transient uniform upload requires a valid device");
            }

            if (capacityInBytes == 0)
            {
                throw std::runtime_error("D3D12 transient uniform upload page requires a non-zero size");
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
                "Create D3D12 transient uniform upload buffer");

            D3D12_RANGE readRange{0, 0};
            ThrowIfFailed(
                m_Buffer->Map(0, &readRange, reinterpret_cast<void**>(&m_MappedData)),
                "Map D3D12 transient uniform upload buffer");
        }

        ~UploadPage()
        {
            if (m_Buffer != nullptr)
            {
                m_Buffer->Unmap(0, nullptr);
            }
        }

        bool HasSpaceFor(std::uint64_t sizeInBytes) const noexcept
        {
            return m_OffsetInBytes <= m_CapacityInBytes &&
                sizeInBytes <= (m_CapacityInBytes - m_OffsetInBytes);
        }

        D3D12_GPU_VIRTUAL_ADDRESS Upload(
            const void* data,
            std::uint64_t sizeInBytes,
            std::uint64_t alignedSizeInBytes)
        {
            if (!HasSpaceFor(alignedSizeInBytes))
            {
                throw std::runtime_error("D3D12 transient uniform upload page overflow");
            }

            std::memcpy(
                m_MappedData + m_OffsetInBytes,
                data,
                static_cast<std::size_t>(sizeInBytes));
            const D3D12_GPU_VIRTUAL_ADDRESS gpuAddress =
                m_Buffer->GetGPUVirtualAddress() + m_OffsetInBytes;
            m_OffsetInBytes += alignedSizeInBytes;
            return gpuAddress;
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

    D3D12TransientUniformAllocator::D3D12TransientUniformAllocator() = default;

    D3D12TransientUniformAllocator::~D3D12TransientUniformAllocator() = default;

    void D3D12TransientUniformAllocator::Reset() noexcept
    {
        m_CurrentPage = 0;
        for (std::unique_ptr<UploadPage>& page : m_Pages)
        {
            page->m_OffsetInBytes = 0;
        }
    }

    D3D12_GPU_VIRTUAL_ADDRESS D3D12TransientUniformAllocator::Upload(
        ID3D12Device* device,
        const void* data,
        std::uint64_t sizeInBytes)
    {
        if (sizeInBytes == 0)
        {
            return 0;
        }

        if (data == nullptr)
        {
            throw std::runtime_error("D3D12 transient uniform upload received a null data pointer");
        }

        if (sizeInBytes > DefaultUploadPageSizeInBytes)
        {
            throw std::invalid_argument("D3D12 constant buffer upload exceeds 64 KiB");
        }
        const std::uint64_t alignedSizeInBytes = AlignConstantBufferSize(sizeInBytes);
        if (m_Pages.empty())
        {
            m_Pages.push_back(std::make_unique<UploadPage>(
                device,
                std::max(DefaultUploadPageSizeInBytes, alignedSizeInBytes)));
            m_CurrentPage = 0;
        }

        while (m_CurrentPage < m_Pages.size() &&
            !m_Pages[m_CurrentPage]->HasSpaceFor(alignedSizeInBytes))
        {
            ++m_CurrentPage;
        }

        if (m_CurrentPage == m_Pages.size())
        {
            if (m_Pages.size() >= MaxUniformUploadPages)
            {
                throw std::overflow_error("D3D12 frame constant buffer upload pages exhausted");
            }
            m_Pages.push_back(std::make_unique<UploadPage>(
                device,
                std::max(DefaultUploadPageSizeInBytes, alignedSizeInBytes)));
        }

        return m_Pages[m_CurrentPage]->Upload(data, sizeInBytes, alignedSizeInBytes);
    }

    D3D12MeshUniformGpuBindings UploadMeshUniformData(
        ID3D12Device* device,
        D3D12TransientUniformAllocator& allocator,
        const Ant::RHI::MeshUniformData& uniformData,
        const Ant::RHI::MaterialBinding* material)
    {
        D3D12MeshPrimitiveUniformConstants primitiveConstants =
            MakeD3D12MeshPrimitiveUniformConstants(uniformData.m_Primitive);
        if (material != nullptr)
        {
            primitiveConstants.m_PrimitiveIds[3] = static_cast<std::uint32_t>(material->m_Flags);
            primitiveConstants.m_MaterialParameters[0] = material->m_Metallic;
            primitiveConstants.m_MaterialParameters[1] = material->m_Roughness;
            primitiveConstants.m_MaterialParameters[2] = material->m_NormalScale;
            if (material->m_BaseColor.m_View &&
                material->m_BaseColor.m_View->GetTexture().GetDesc().m_Format == Ant::RHI::Format::R8G8B8A8Srgb)
                primitiveConstants.m_MaterialParameters[3] = 1.0f;
            std::copy_n(material->m_Emissive, 3, primitiveConstants.m_MaterialEmissive);
        }
        const D3D12MeshViewUniformConstants viewConstants =
            MakeD3D12MeshViewUniformConstants(uniformData.m_View);
        const D3D12ForwardLightUniformConstants lightConstants =
            MakeD3D12ForwardLightUniformConstants(uniformData.m_ForwardLight);

        D3D12MeshUniformGpuBindings bindings;
        bindings.m_PrimitiveConstantBuffer = allocator.Upload(
            device,
            &primitiveConstants,
            sizeof(primitiveConstants));
        bindings.m_ViewConstantBuffer = allocator.Upload(
            device,
            &viewConstants,
            sizeof(viewConstants));
        bindings.m_ForwardLightConstantBuffer = allocator.Upload(
            device,
            &lightConstants,
            sizeof(lightConstants));
        return bindings;
    }
}
