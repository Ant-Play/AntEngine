#include "D3D12Texture.h"

#include "D3D12CommandQueue.h"
#include "D3D12Device.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <stdexcept>
#include <utility>

namespace Ant::D3D12
{
    namespace
    {
        D3D12_RESOURCE_DESC MakeBufferResourceDesc(std::uint64_t sizeInBytes)
        {
            D3D12_RESOURCE_DESC desc{};
            desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            desc.Alignment = 0;
            desc.Width = sizeInBytes;
            desc.Height = 1;
            desc.DepthOrArraySize = 1;
            desc.MipLevels = 1;
            desc.Format = DXGI_FORMAT_UNKNOWN;
            desc.SampleDesc.Count = 1;
            desc.SampleDesc.Quality = 0;
            desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            desc.Flags = D3D12_RESOURCE_FLAG_NONE;
            return desc;
        }

        D3D12_HEAP_PROPERTIES MakeHeapProperties(D3D12_HEAP_TYPE type) noexcept
        {
            D3D12_HEAP_PROPERTIES heapProperties{};
            heapProperties.Type = type;
            heapProperties.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
            heapProperties.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;
            heapProperties.CreationNodeMask = 1;
            heapProperties.VisibleNodeMask = 1;
            return heapProperties;
        }

        bool IsColorFormat(Ant::RHI::Format format) noexcept
        {
            const Ant::RHI::FormatInfo info = Ant::RHI::GetFormatInfo(format);
            return info.m_BytesPerPixel > 0 && !info.m_bIsDepthStencil;
        }

        void WaitForTextureReadback(
            ID3D12Device* device,
            ID3D12CommandQueue* nativeQueue)
        {
            ComPtr<ID3D12Fence> fence;
            ThrowIfFailed(
                device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)),
                "Create D3D12 texture readback fence");
            ThrowIfFailed(nativeQueue->Signal(fence.Get(), 1), "Signal D3D12 texture readback fence");
            if (fence->GetCompletedValue() >= 1)
            {
                return;
            }

            HANDLE eventHandle = CreateEvent(nullptr, FALSE, FALSE, nullptr);
            if (eventHandle == nullptr)
            {
                throw std::runtime_error("Create D3D12 texture readback fence event failed");
            }
            ThrowIfFailed(
                fence->SetEventOnCompletion(1, eventHandle),
                "Set D3D12 texture readback fence completion event");
            WaitForSingleObject(eventHandle, INFINITE);
            CloseHandle(eventHandle);
        }
    }

    D3D12Sampler::D3D12Sampler(Ant::RHI::SamplerDesc desc)
        : m_Desc(std::move(desc))
    {
    }

    const Ant::RHI::SamplerDesc& D3D12Sampler::GetDesc() const noexcept
    {
        return m_Desc;
    }

    D3D12ShaderVisibleDescriptorLease::D3D12ShaderVisibleDescriptorLease(
        D3D12Device& owner,
        D3D12ShaderVisibleDescriptor descriptor)
        : m_Owner(&owner)
        , m_Descriptor(descriptor)
    {
    }

    D3D12ShaderVisibleDescriptorLease::~D3D12ShaderVisibleDescriptorLease()
    {
        if (m_Owner == nullptr)
        {
            return;
        }

        try
        {
            if (m_LastUseFenceValue != 0)
            {
                m_Owner->DeferredFreeShaderResourceDescriptor(
                    m_Descriptor,
                    m_LastUseFenceValue);
            }
            else
            {
                m_Owner->FreeShaderResourceDescriptor(m_Descriptor);
            }
        }
        catch (...)
        {
        }
    }

    D3D12ShaderVisibleDescriptor D3D12ShaderVisibleDescriptorLease::GetDescriptor() const noexcept
    {
        return m_Descriptor;
    }

    void D3D12ShaderVisibleDescriptorLease::MarkUsedByFence(std::uint64_t fenceValue) noexcept
    {
        m_LastUseFenceValue = std::max(m_LastUseFenceValue, fenceValue);
    }

    D3D12ShaderResourceView::D3D12ShaderResourceView(
        const D3D12Texture& texture,
        std::shared_ptr<D3D12ShaderVisibleDescriptorLease> descriptor,
        D3D12_SHADER_RESOURCE_VIEW_DESC nativeDesc,
        std::string debugName)
        : m_Texture(texture)
        , m_Descriptor(std::move(descriptor))
        , m_NativeDesc(nativeDesc)
        , m_DebugName(std::move(debugName))
    {
        if (m_Descriptor == nullptr)
        {
            throw std::runtime_error("D3D12 shader resource view requires a descriptor lease");
        }
    }

    const Ant::RHI::IRHITexture& D3D12ShaderResourceView::GetTexture() const noexcept
    {
        return m_Texture;
    }

    std::string_view D3D12ShaderResourceView::GetDebugName() const noexcept
    {
        return m_DebugName;
    }

    D3D12_GPU_DESCRIPTOR_HANDLE D3D12ShaderResourceView::GetGpuDescriptor() const noexcept
    {
        return m_Descriptor->GetDescriptor().m_Gpu;
    }

    D3D12_CPU_DESCRIPTOR_HANDLE D3D12ShaderResourceView::GetCpuDescriptor() const noexcept
    {
        return m_Descriptor->GetDescriptor().m_Cpu;
    }

    void D3D12ShaderResourceView::WriteDescriptor(
        ID3D12Device* device,
        D3D12_CPU_DESCRIPTOR_HANDLE destination) const
    {
        if (device == nullptr || destination.ptr == 0)
        {
            throw std::invalid_argument(
                "D3D12 shader resource view descriptor write requires a destination");
        }

        device->CreateShaderResourceView(
            m_Texture.GetResource(),
            &m_NativeDesc,
            destination);
    }

    D3D12ShaderVisibleDescriptor D3D12ShaderResourceView::GetDescriptor() const noexcept
    {
        return m_Descriptor->GetDescriptor();
    }

    std::shared_ptr<D3D12ShaderVisibleDescriptorLease> D3D12ShaderResourceView::GetDescriptorLease() const noexcept
    {
        return m_Descriptor;
    }

    D3D12Texture::D3D12Texture(
        ID3D12Device* device,
        std::shared_ptr<D3D12CommandQueue> ownerQueue,
        D3D12Device& descriptorOwner,
        const Ant::RHI::TextureDesc& desc,
        const Ant::RHI::TextureInitialData* initialData)
        : m_Device(device)
        , m_OwnerQueue(std::move(ownerQueue))
        , m_DescriptorOwner(&descriptorOwner)
        , m_Desc(desc)
        , m_Format(ToDxgiFormat(desc.m_Format))
    {
        if (m_Device == nullptr)
        {
            throw std::runtime_error("D3D12 texture requires a valid device");
        }

        m_Desc.m_Width = std::max(m_Desc.m_Width, 1u);
        m_Desc.m_Height = std::max(m_Desc.m_Height, 1u);
        ValidateDesc();
        ValidateInitialData(initialData);
        CreateResource(initialData != nullptr);
        if (initialData != nullptr)
        {
            UploadInitialData(*initialData);
        }

        if (Ant::RHI::HasTextureUsage(m_Desc.m_Usage, Ant::RHI::TextureUsage::RenderTarget))
        {
            CreateRenderTargetView();
        }

        if (Ant::RHI::HasTextureUsage(m_Desc.m_Usage, Ant::RHI::TextureUsage::ShaderResource))
        {
            CreateShaderResourceView();
        }
    }

    D3D12Texture::~D3D12Texture()
    {
        FreeShaderResourceView();
        m_DepthBuffer.Reset();
        if (m_RtvHeap != nullptr && m_OwnerQueue != nullptr)
        {
            ComPtr<IUnknown> object;
            object.Attach(m_RtvHeap.Detach());
            m_OwnerQueue->DeferredDelete(std::move(object));
        }
        if (m_Resource != nullptr && m_OwnerQueue != nullptr)
        {
            ComPtr<IUnknown> object;
            object.Attach(m_Resource.Detach());
            m_OwnerQueue->DeferredDelete(std::move(object));
        }
    }

    const Ant::RHI::TextureDesc& D3D12Texture::GetDesc() const noexcept
    {
        return m_Desc;
    }

    const Ant::RHI::IRHIShaderResourceView* D3D12Texture::GetDefaultShaderResourceView() const noexcept
    {
        return m_DefaultShaderResourceView.get();
    }

    Ant::RHI::ResourceAccess D3D12Texture::GetCurrentAccess() const noexcept
    {
        return m_CurrentAccess;
    }

    void D3D12Texture::SetCurrentAccess(Ant::RHI::ResourceAccess access) noexcept
    {
        m_CurrentAccess = access;
    }

    ID3D12Resource* D3D12Texture::GetResource() const noexcept
    {
        return m_Resource.Get();
    }

    ComPtr<ID3D12Resource> D3D12Texture::GetResourceRef() const
    {
        return m_Resource;
    }

    D3D12_CPU_DESCRIPTOR_HANDLE D3D12Texture::GetRenderTargetView() const
    {
        if (!m_bHasRenderTargetView || m_RtvHeap == nullptr)
        {
            throw std::runtime_error("D3D12 texture does not have a render target view");
        }

        return m_RtvHeap->GetCPUDescriptorHandleForHeapStart();
    }

    D3D12DepthBuffer& D3D12Texture::GetOrCreateDepthBuffer(
        const Ant::RHI::DepthAttachmentDesc& desc)
    {
        const DXGI_FORMAT depthFormat = ToDxgiFormat(desc.m_Format);
        if (!m_DepthBuffer.IsValid() || m_DepthBuffer.GetFormat() != depthFormat)
        {
            m_DepthBuffer.Init(
                m_Device.Get(),
                m_Desc.m_Width,
                m_Desc.m_Height,
                desc.m_Format,
                m_Desc.m_DebugName.empty() ? "TextureDepth" : m_Desc.m_DebugName + "Depth",
                m_OwnerQueue);
        }
        else
        {
            m_DepthBuffer.Resize(m_Desc.m_Width, m_Desc.m_Height);
        }

        return m_DepthBuffer;
    }

    DXGI_FORMAT D3D12Texture::GetFormat() const noexcept
    {
        return m_Format;
    }

    std::uint32_t D3D12Texture::GetWidth() const noexcept
    {
        return m_Desc.m_Width;
    }

    std::uint32_t D3D12Texture::GetHeight() const noexcept
    {
        return m_Desc.m_Height;
    }

    bool D3D12Texture::HasShaderResourceView() const noexcept
    {
        return m_DefaultShaderResourceView != nullptr;
    }

    D3D12_RESOURCE_STATES D3D12Texture::GetCurrentState() const noexcept
    {
        return m_CurrentState;
    }

    void D3D12Texture::SetCurrentState(D3D12_RESOURCE_STATES state) noexcept
    {
        m_CurrentState = state;
    }

    D3D12TextureReadback D3D12Texture::ReadbackPixels()
    {
        if (m_Resource == nullptr)
        {
            throw std::runtime_error("D3D12 texture readback requires a texture resource");
        }
        if (m_OwnerQueue == nullptr)
        {
            throw std::runtime_error("D3D12 texture readback requires an owner queue");
        }
        if (!IsColorFormat(m_Desc.m_Format))
        {
            throw std::runtime_error("D3D12 texture readback requires a color texture");
        }

        const D3D12_RESOURCE_DESC textureDesc = m_Resource->GetDesc();
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout{};
        UINT rowCount = 0;
        UINT64 rowSizeInBytes = 0;
        UINT64 readbackSizeInBytes = 0;
        m_Device->GetCopyableFootprints(
            &textureDesc,
            0,
            1,
            0,
            &layout,
            &rowCount,
            &rowSizeInBytes,
            &readbackSizeInBytes);
        if (rowCount == 0 || rowSizeInBytes == 0 || readbackSizeInBytes == 0)
        {
            throw std::runtime_error("D3D12 texture readback produced an empty footprint");
        }

        const D3D12_HEAP_PROPERTIES readbackHeapProperties =
            MakeHeapProperties(D3D12_HEAP_TYPE_READBACK);
        const D3D12_RESOURCE_DESC readbackDesc =
            MakeBufferResourceDesc(readbackSizeInBytes);

        ComPtr<ID3D12Resource> readbackResource;
        ThrowIfFailed(
            m_Device->CreateCommittedResource(
                &readbackHeapProperties,
                D3D12_HEAP_FLAG_NONE,
                &readbackDesc,
                D3D12_RESOURCE_STATE_COPY_DEST,
                nullptr,
                IID_PPV_ARGS(&readbackResource)),
            "Create D3D12 texture readback resource");

        ComPtr<ID3D12CommandAllocator> commandAllocator;
        ThrowIfFailed(
            m_Device->CreateCommandAllocator(
                D3D12_COMMAND_LIST_TYPE_DIRECT,
                IID_PPV_ARGS(&commandAllocator)),
            "Create D3D12 texture readback command allocator");

        ComPtr<ID3D12GraphicsCommandList> commandList;
        ThrowIfFailed(
            m_Device->CreateCommandList(
                0,
                D3D12_COMMAND_LIST_TYPE_DIRECT,
                commandAllocator.Get(),
                nullptr,
                IID_PPV_ARGS(&commandList)),
            "Create D3D12 texture readback command list");

        const D3D12_RESOURCE_STATES originalState = m_CurrentState;
        const Ant::RHI::ResourceAccess originalAccess = m_CurrentAccess;
        if (originalState != D3D12_RESOURCE_STATE_COPY_SOURCE)
        {
            D3D12_RESOURCE_BARRIER barrier{};
            barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
            barrier.Transition.pResource = m_Resource.Get();
            barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
            barrier.Transition.StateBefore = originalState;
            barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
            commandList->ResourceBarrier(1, &barrier);
        }

        D3D12_TEXTURE_COPY_LOCATION destination{};
        destination.pResource = readbackResource.Get();
        destination.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        destination.PlacedFootprint = layout;

        D3D12_TEXTURE_COPY_LOCATION source{};
        source.pResource = m_Resource.Get();
        source.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        source.SubresourceIndex = 0;

        commandList->CopyTextureRegion(&destination, 0, 0, 0, &source, nullptr);

        if (originalState != D3D12_RESOURCE_STATE_COPY_SOURCE)
        {
            D3D12_RESOURCE_BARRIER barrier{};
            barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
            barrier.Transition.pResource = m_Resource.Get();
            barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
            barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE;
            barrier.Transition.StateAfter = originalState;
            commandList->ResourceBarrier(1, &barrier);
        }

        ThrowIfFailed(commandList->Close(), "Close D3D12 texture readback command list");

        ID3D12CommandList* commandLists[] = {commandList.Get()};
        ID3D12CommandQueue* nativeQueue = m_OwnerQueue->GetNativeQueue();
        nativeQueue->ExecuteCommandLists(1, commandLists);
        WaitForTextureReadback(m_Device.Get(), nativeQueue);

        std::uint8_t* mappedData = nullptr;
        const D3D12_RANGE readRange{layout.Offset, layout.Offset + readbackSizeInBytes};
        ThrowIfFailed(
            readbackResource->Map(0, &readRange, reinterpret_cast<void**>(&mappedData)),
            "Map D3D12 texture readback resource");

        D3D12TextureReadback readback;
        readback.m_RowPitchInBytes = layout.Footprint.RowPitch;
        const std::size_t copySize =
            static_cast<std::size_t>(layout.Footprint.RowPitch) * rowCount;
        readback.m_Pixels.resize(copySize);
        std::memcpy(
            readback.m_Pixels.data(),
            mappedData + layout.Offset,
            copySize);

        const D3D12_RANGE writtenRange{0, 0};
        readbackResource->Unmap(0, &writtenRange);

        m_CurrentState = originalState;
        m_CurrentAccess = originalAccess;
        return readback;
    }

    void D3D12Texture::ValidateDesc() const
    {
        if (m_Format == DXGI_FORMAT_UNKNOWN)
        {
            throw std::runtime_error("D3D12 texture requires a supported format");
        }

        if (m_Desc.m_Usage == Ant::RHI::TextureUsage::None)
        {
            throw std::runtime_error("D3D12 texture requires at least one usage flag");
        }

        if (Ant::RHI::HasTextureUsage(m_Desc.m_Usage, Ant::RHI::TextureUsage::DepthStencil))
        {
            throw std::runtime_error("D3D12 texture depth-stencil resources are not exposed yet");
        }

        if (Ant::RHI::HasTextureUsage(m_Desc.m_Usage, Ant::RHI::TextureUsage::RenderTarget) &&
            !IsColorFormat(m_Desc.m_Format))
        {
            throw std::runtime_error("D3D12 render target texture requires a color format");
        }
    }

    void D3D12Texture::ValidateInitialData(
        const Ant::RHI::TextureInitialData* initialData) const
    {
        if (initialData == nullptr)
        {
            return;
        }
        if (initialData->m_Data == nullptr || initialData->m_SizeInBytes == 0)
        {
            throw std::runtime_error("D3D12 texture initial data requires pixel bytes");
        }

        const Ant::RHI::FormatInfo formatInfo = Ant::RHI::GetFormatInfo(m_Desc.m_Format);
        if (formatInfo.m_BytesPerPixel == 0)
        {
            throw std::runtime_error("D3D12 texture initial data requires a sized color format");
        }

        const std::uint64_t minimumRowPitch =
            static_cast<std::uint64_t>(m_Desc.m_Width) * formatInfo.m_BytesPerPixel;
        if (initialData->m_RowPitchInBytes < minimumRowPitch)
        {
            throw std::runtime_error("D3D12 texture initial row pitch is too small");
        }

        const std::uint64_t requiredBytes =
            static_cast<std::uint64_t>(initialData->m_RowPitchInBytes) * m_Desc.m_Height;
        if (initialData->m_SizeInBytes < requiredBytes)
        {
            throw std::runtime_error("D3D12 texture initial data is smaller than row pitch times height");
        }
    }

    void D3D12Texture::CreateResource(bool bNeedsInitialUpload)
    {
        D3D12_HEAP_PROPERTIES heapProperties{};
        heapProperties.Type = D3D12_HEAP_TYPE_DEFAULT;
        heapProperties.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
        heapProperties.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;
        heapProperties.CreationNodeMask = 1;
        heapProperties.VisibleNodeMask = 1;

        D3D12_RESOURCE_DESC resourceDesc{};
        resourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        resourceDesc.Alignment = 0;
        resourceDesc.Width = m_Desc.m_Width;
        resourceDesc.Height = m_Desc.m_Height;
        resourceDesc.DepthOrArraySize = 1;
        resourceDesc.MipLevels = 1;
        resourceDesc.Format = m_Format;
        resourceDesc.SampleDesc.Count = 1;
        resourceDesc.SampleDesc.Quality = 0;
        resourceDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
        resourceDesc.Flags = Ant::RHI::HasTextureUsage(
            m_Desc.m_Usage,
            Ant::RHI::TextureUsage::RenderTarget)
            ? D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET
            : D3D12_RESOURCE_FLAG_NONE;

        D3D12_CLEAR_VALUE clearValue{};
        D3D12_CLEAR_VALUE* clearValuePtr = nullptr;
        if ((resourceDesc.Flags & D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET) != 0)
        {
            clearValue.Format = m_Format;
            const std::array<float, 4> color = {
                m_Desc.m_ClearColor.m_R,
                m_Desc.m_ClearColor.m_G,
                m_Desc.m_ClearColor.m_B,
                m_Desc.m_ClearColor.m_A,
            };
            std::copy(color.begin(), color.end(), clearValue.Color);
            clearValuePtr = &clearValue;
        }

        m_CurrentState = bNeedsInitialUpload
            ? D3D12_RESOURCE_STATE_COPY_DEST
            : Ant::RHI::HasTextureUsage(
                  m_Desc.m_Usage,
                  Ant::RHI::TextureUsage::ShaderResource)
                ? D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE
                : D3D12_RESOURCE_STATE_COMMON;
        m_CurrentAccess = bNeedsInitialUpload
            ? Ant::RHI::ResourceAccess::CopyDest
            : Ant::RHI::HasTextureUsage(
                  m_Desc.m_Usage,
                  Ant::RHI::TextureUsage::ShaderResource)
                ? Ant::RHI::ResourceAccess::ShaderResource
                : Ant::RHI::ResourceAccess::Unknown;

        ThrowIfFailed(
            m_Device->CreateCommittedResource(
                &heapProperties,
                D3D12_HEAP_FLAG_NONE,
                &resourceDesc,
                m_CurrentState,
                clearValuePtr,
                IID_PPV_ARGS(&m_Resource)),
            "Create D3D12 texture resource");
    }

    void D3D12Texture::UploadInitialData(
        const Ant::RHI::TextureInitialData& initialData)
    {
        if (m_OwnerQueue == nullptr)
        {
            throw std::runtime_error("D3D12 texture initial upload requires an owner queue");
        }

        const D3D12_RESOURCE_DESC textureDesc = m_Resource->GetDesc();
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout{};
        UINT rowCount = 0;
        UINT64 rowSizeInBytes = 0;
        UINT64 uploadSizeInBytes = 0;
        m_Device->GetCopyableFootprints(
            &textureDesc,
            0,
            1,
            0,
            &layout,
            &rowCount,
            &rowSizeInBytes,
            &uploadSizeInBytes);

        D3D12_HEAP_PROPERTIES uploadHeapProperties{};
        uploadHeapProperties.Type = D3D12_HEAP_TYPE_UPLOAD;
        uploadHeapProperties.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
        uploadHeapProperties.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;
        uploadHeapProperties.CreationNodeMask = 1;
        uploadHeapProperties.VisibleNodeMask = 1;

        D3D12_RESOURCE_DESC uploadDesc{};
        uploadDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        uploadDesc.Alignment = 0;
        uploadDesc.Width = uploadSizeInBytes;
        uploadDesc.Height = 1;
        uploadDesc.DepthOrArraySize = 1;
        uploadDesc.MipLevels = 1;
        uploadDesc.Format = DXGI_FORMAT_UNKNOWN;
        uploadDesc.SampleDesc.Count = 1;
        uploadDesc.SampleDesc.Quality = 0;
        uploadDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        uploadDesc.Flags = D3D12_RESOURCE_FLAG_NONE;

        ComPtr<ID3D12Resource> uploadResource;
        ThrowIfFailed(
            m_Device->CreateCommittedResource(
                &uploadHeapProperties,
                D3D12_HEAP_FLAG_NONE,
                &uploadDesc,
                D3D12_RESOURCE_STATE_GENERIC_READ,
                nullptr,
                IID_PPV_ARGS(&uploadResource)),
            "Create D3D12 texture upload resource");

        std::uint8_t* mappedData = nullptr;
        D3D12_RANGE readRange{0, 0};
        ThrowIfFailed(
            uploadResource->Map(0, &readRange, reinterpret_cast<void**>(&mappedData)),
            "Map D3D12 texture upload resource");

        const auto* sourceRows = static_cast<const std::uint8_t*>(initialData.m_Data);
        for (UINT row = 0; row < rowCount; ++row)
        {
            std::memcpy(
                mappedData + layout.Offset + (static_cast<std::uint64_t>(row) * layout.Footprint.RowPitch),
                sourceRows + (static_cast<std::uint64_t>(row) * initialData.m_RowPitchInBytes),
                static_cast<std::size_t>(rowSizeInBytes));
        }
        uploadResource->Unmap(0, nullptr);

        ComPtr<ID3D12CommandAllocator> commandAllocator;
        ThrowIfFailed(
            m_Device->CreateCommandAllocator(
                D3D12_COMMAND_LIST_TYPE_DIRECT,
                IID_PPV_ARGS(&commandAllocator)),
            "Create D3D12 texture upload command allocator");

        ComPtr<ID3D12GraphicsCommandList> commandList;
        ThrowIfFailed(
            m_Device->CreateCommandList(
                0,
                D3D12_COMMAND_LIST_TYPE_DIRECT,
                commandAllocator.Get(),
                nullptr,
                IID_PPV_ARGS(&commandList)),
            "Create D3D12 texture upload command list");

        D3D12_TEXTURE_COPY_LOCATION destination{};
        destination.pResource = m_Resource.Get();
        destination.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        destination.SubresourceIndex = 0;

        D3D12_TEXTURE_COPY_LOCATION source{};
        source.pResource = uploadResource.Get();
        source.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        source.PlacedFootprint = layout;

        commandList->CopyTextureRegion(&destination, 0, 0, 0, &source, nullptr);

        const D3D12_RESOURCE_STATES finalState = Ant::RHI::HasTextureUsage(
            m_Desc.m_Usage,
            Ant::RHI::TextureUsage::ShaderResource)
            ? D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE
            : D3D12_RESOURCE_STATE_COMMON;
        if (finalState != D3D12_RESOURCE_STATE_COPY_DEST)
        {
            D3D12_RESOURCE_BARRIER barrier{};
            barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
            barrier.Transition.pResource = m_Resource.Get();
            barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
            barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
            barrier.Transition.StateAfter = finalState;
            commandList->ResourceBarrier(1, &barrier);
        }

        ThrowIfFailed(commandList->Close(), "Close D3D12 texture upload command list");

        ID3D12CommandList* commandLists[] = {commandList.Get()};
        ID3D12CommandQueue* nativeQueue = m_OwnerQueue->GetNativeQueue();
        nativeQueue->ExecuteCommandLists(1, commandLists);

        ComPtr<ID3D12Fence> fence;
        ThrowIfFailed(
            m_Device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)),
            "Create D3D12 texture upload fence");
        ThrowIfFailed(nativeQueue->Signal(fence.Get(), 1), "Signal D3D12 texture upload fence");
        if (fence->GetCompletedValue() < 1)
        {
            HANDLE eventHandle = CreateEvent(nullptr, FALSE, FALSE, nullptr);
            if (eventHandle == nullptr)
            {
                throw std::runtime_error("Create D3D12 texture upload fence event failed");
            }
            ThrowIfFailed(
                fence->SetEventOnCompletion(1, eventHandle),
                "Set D3D12 texture upload fence completion event");
            WaitForSingleObject(eventHandle, INFINITE);
            CloseHandle(eventHandle);
        }

        m_CurrentState = finalState;
        m_CurrentAccess = Ant::RHI::HasTextureUsage(
            m_Desc.m_Usage,
            Ant::RHI::TextureUsage::ShaderResource)
            ? Ant::RHI::ResourceAccess::ShaderResource
            : Ant::RHI::ResourceAccess::Unknown;
    }

    void D3D12Texture::CreateRenderTargetView()
    {
        D3D12_DESCRIPTOR_HEAP_DESC heapDesc{};
        heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        heapDesc.NumDescriptors = 1;
        heapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
        ThrowIfFailed(
            m_Device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&m_RtvHeap)),
            "Create D3D12 texture RTV descriptor heap");

        m_RtvDescriptorSize =
            m_Device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);

        D3D12_RENDER_TARGET_VIEW_DESC rtvDesc{};
        rtvDesc.Format = m_Format;
        rtvDesc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
        rtvDesc.Texture2D.MipSlice = 0;
        rtvDesc.Texture2D.PlaneSlice = 0;
        m_Device->CreateRenderTargetView(
            m_Resource.Get(),
            &rtvDesc,
            m_RtvHeap->GetCPUDescriptorHandleForHeapStart());
        m_bHasRenderTargetView = true;
    }

    void D3D12Texture::CreateShaderResourceView()
    {
        if (m_DescriptorOwner == nullptr)
        {
            throw std::runtime_error("D3D12 texture requires a descriptor owner for SRV creation");
        }

        const D3D12ShaderVisibleDescriptor descriptor =
            m_DescriptorOwner->AllocateShaderResourceDescriptor();

        D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
        srvDesc.Format = m_Format;
        srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srvDesc.Texture2D.MostDetailedMip = 0;
        srvDesc.Texture2D.MipLevels = 1;
        srvDesc.Texture2D.PlaneSlice = 0;
        srvDesc.Texture2D.ResourceMinLODClamp = 0.0f;
        m_Device->CreateShaderResourceView(m_Resource.Get(), &srvDesc, descriptor.m_Cpu);

        m_DefaultShaderResourceView = std::make_unique<D3D12ShaderResourceView>(
            *this,
            std::make_shared<D3D12ShaderVisibleDescriptorLease>(*m_DescriptorOwner, descriptor),
            srvDesc,
            m_Desc.m_DebugName.empty() ? "D3D12Texture.SRV" : m_Desc.m_DebugName + ".SRV");
    }

    void D3D12Texture::FreeShaderResourceView() noexcept
    {
        m_DefaultShaderResourceView.reset();
    }
}
