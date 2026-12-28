#include "D3D12Texture.h"

#include "D3D12CommandQueue.h"
#include "D3D12Device.h"
#include "D3D12UploadPages.h"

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

        constexpr D3D12_RESOURCE_STATES ShaderReadState =
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;

        void FinishInitialCopy(ID3D12GraphicsCommandList& commands, ID3D12Resource* texture,
            D3D12_RESOURCE_STATES finalState)
        {
            D3D12_RESOURCE_BARRIER barrier{};
            barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            barrier.Transition.pResource = texture;
            barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
            barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
            barrier.Transition.StateAfter = finalState;
            commands.ResourceBarrier(1, &barrier);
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
        std::shared_ptr<D3D12ShaderVisibleDescriptorAllocator> owner,
        D3D12ShaderVisibleDescriptor descriptor)
        : m_Owner(std::move(owner))
        , m_Descriptor(descriptor)
    {
    }

    D3D12ShaderVisibleDescriptorLease::~D3D12ShaderVisibleDescriptorLease()
    {
        if (m_Owner == nullptr)
        {
            return;
        }

        RunCleanupNoThrow([this]() { m_Owner->Free(m_Descriptor); });
    }

    D3D12ShaderVisibleDescriptor D3D12ShaderVisibleDescriptorLease::GetDescriptor() const noexcept
    {
        return m_Descriptor;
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

    D3D12Texture::D3D12Texture(
        ID3D12Device* device,
        std::shared_ptr<D3D12CommandQueue> ownerQueue,
        D3D12Device& descriptorOwner,
        const Ant::RHI::TextureDesc& desc,
        const Ant::RHI::TextureInitialData* initialData,
        D3D12TransientPlacement placement,
        bool deferredInitialUpload)
        : m_Device(device)
        , m_OwnerQueue(std::move(ownerQueue))
        , m_DescriptorOwner(&descriptorOwner)
        , m_Placement(std::move(placement))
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
        if ((initialData || deferredInitialUpload) && m_Placement.m_Heap)
            throw std::invalid_argument("Placed D3D12 textures cannot have initial upload data");
        CreateResource(initialData != nullptr || deferredInitialUpload, deferredInitialUpload);
        if (initialData != nullptr)
        {
            UploadInitialData(*initialData);
        }
        for (std::uint32_t mip = 1; mip < m_Desc.m_MipLevels; ++mip)
            m_AdditionalMipStates.push_back(std::make_shared<D3D12ResourceAccessState>(*m_State));

        if (Ant::RHI::HasTextureUsage(m_Desc.m_Usage, Ant::RHI::TextureUsage::RenderTarget))
        {
            CreateRenderTargetView();
        }
        if (Ant::RHI::HasTextureUsage(m_Desc.m_Usage, Ant::RHI::TextureUsage::DepthStencil))
        {
            CreateDepthStencilView();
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
        if (!m_Placement.m_Heap && m_Resource != nullptr && m_OwnerQueue != nullptr)
        {
            m_OwnerQueue->DeferredDeleteResource(std::move(m_Resource));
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
        for (const auto& state : m_AdditionalMipStates)
            if (state->m_Access != m_State->m_Access)
                return RHI::ResourceAccess::Unknown;
        return m_State->m_Access;
    }

    void D3D12Texture::SetCurrentAccess(Ant::RHI::ResourceAccess access) noexcept
    {
        m_State->m_Access = access;
        for (const auto& state : m_AdditionalMipStates)
            state->m_Access = access;
    }

    Ant::RHI::ResourceAccess D3D12Texture::GetMipAccess(std::uint32_t mip) const noexcept
    {
        const auto state = GetMipAccessState(mip);
        return state ? state->m_Access : RHI::ResourceAccess::Unknown;
    }

    std::shared_ptr<D3D12ResourceAccessState> D3D12Texture::GetMipAccessState(std::uint32_t mip) const noexcept
    {
        if (mip == 0) return m_State;
        return mip < m_Desc.m_MipLevels ? m_AdditionalMipStates[mip - 1] : nullptr;
    }

    std::shared_ptr<D3D12ResourceAccessState> D3D12Texture::GetAccessState() const noexcept
    {
        return m_State;
    }

    const D3D12CommandQueue* D3D12Texture::GetOwnerQueue() const noexcept
    {
        return m_OwnerQueue.get();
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

    D3D12_CPU_DESCRIPTOR_HANDLE D3D12Texture::GetDepthStencilView() const
    {
        if (m_DsvHeap == nullptr)
        {
            throw std::runtime_error("D3D12 texture has no depth-stencil view");
        }
        return m_DsvHeap->GetCPUDescriptorHandleForHeapStart();
    }

    ID3D12DescriptorHeap* D3D12Texture::GetAttachmentDescriptorHeap() const noexcept
    {
        return m_DsvHeap != nullptr ? m_DsvHeap.Get() : m_RtvHeap.Get();
    }

    Ant::RHI::UploadDependency D3D12Texture::GetUploadDependency() const noexcept
    {
        return {m_OwnerQueue.get(), m_UploadFence};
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
        return m_State->m_Native;
    }

    void D3D12Texture::SetCurrentState(D3D12_RESOURCE_STATES state) noexcept
    {
        m_State->m_Native = state;
        for (const auto& mipState : m_AdditionalMipStates)
            mipState->m_Native = state;
    }

    D3D12TextureReadback D3D12Texture::ReadbackPixels(std::uint32_t mip)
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

        const auto state = GetMipAccessState(mip);
        if (!state)
            throw std::invalid_argument("D3D12 texture readback mip is out of bounds");
        return ReadbackColorResource(m_Device.Get(), m_OwnerQueue->GetNativeQueue(), m_Resource.Get(), state->m_Native, mip);
    }

    D3D12TextureReadback ReadbackColorResource(ID3D12Device* device, ID3D12CommandQueue* queue,
        ID3D12Resource* sourceResource, D3D12_RESOURCE_STATES originalState, std::uint32_t mip)
    {
        const D3D12_RESOURCE_DESC textureDesc = sourceResource->GetDesc();
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout{};
        UINT rowCount = 0;
        UINT64 rowSizeInBytes = 0;
        UINT64 readbackSizeInBytes = 0;
        device->GetCopyableFootprints(
            &textureDesc,
            mip,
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
            device->CreateCommittedResource(
                &readbackHeapProperties,
                D3D12_HEAP_FLAG_NONE,
                &readbackDesc,
                D3D12_RESOURCE_STATE_COPY_DEST,
                nullptr,
                IID_PPV_ARGS(&readbackResource)),
            "Create D3D12 texture readback resource");

        ComPtr<ID3D12CommandAllocator> commandAllocator;
        ThrowIfFailed(
            device->CreateCommandAllocator(
                D3D12_COMMAND_LIST_TYPE_DIRECT,
                IID_PPV_ARGS(&commandAllocator)),
            "Create D3D12 texture readback command allocator");

        ComPtr<ID3D12GraphicsCommandList> commandList;
        ThrowIfFailed(
            device->CreateCommandList(
                0,
                D3D12_COMMAND_LIST_TYPE_DIRECT,
                commandAllocator.Get(),
                nullptr,
                IID_PPV_ARGS(&commandList)),
            "Create D3D12 texture readback command list");

        if (originalState != D3D12_RESOURCE_STATE_COPY_SOURCE)
        {
            D3D12_RESOURCE_BARRIER barrier{};
            barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
            barrier.Transition.pResource = sourceResource;
            barrier.Transition.Subresource = mip;
            barrier.Transition.StateBefore = originalState;
            barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
            commandList->ResourceBarrier(1, &barrier);
        }

        D3D12_TEXTURE_COPY_LOCATION destination{};
        destination.pResource = readbackResource.Get();
        destination.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        destination.PlacedFootprint = layout;

        D3D12_TEXTURE_COPY_LOCATION source{};
        source.pResource = sourceResource;
        source.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        source.SubresourceIndex = mip;

        commandList->CopyTextureRegion(&destination, 0, 0, 0, &source, nullptr);

        if (originalState != D3D12_RESOURCE_STATE_COPY_SOURCE)
        {
            D3D12_RESOURCE_BARRIER barrier{};
            barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
            barrier.Transition.pResource = sourceResource;
            barrier.Transition.Subresource = mip;
            barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE;
            barrier.Transition.StateAfter = originalState;
            commandList->ResourceBarrier(1, &barrier);
        }

        ThrowIfFailed(commandList->Close(), "Close D3D12 texture readback command list");

        ID3D12CommandList* commandLists[] = {commandList.Get()};
        queue->ExecuteCommandLists(1, commandLists);
        WaitForTextureReadback(device, queue);

        D3D12TextureReadback readback;
        readback.m_Width = layout.Footprint.Width;
        readback.m_Height = layout.Footprint.Height;
        readback.m_RowPitchInBytes = layout.Footprint.RowPitch;
        readback.m_Pixels.resize(static_cast<std::size_t>(readback.m_RowPitchInBytes) * rowCount);
        std::uint8_t* mappedData = nullptr;
        const D3D12_RANGE readRange{static_cast<SIZE_T>(layout.Offset), static_cast<SIZE_T>(readbackSizeInBytes)};
        ThrowIfFailed(readbackResource->Map(0, &readRange, reinterpret_cast<void**>(&mappedData)),
            "Map D3D12 color readback resource");
        // The final footprint row can end before its padding. Copy only meaningful bytes from each row.
        for (UINT row = 0; row < rowCount; ++row)
        {
            const auto offset = static_cast<std::size_t>(row) * readback.m_RowPitchInBytes;
            std::memcpy(readback.m_Pixels.data() + offset, mappedData + layout.Offset + offset,
                static_cast<std::size_t>(rowSizeInBytes));
        }
        const D3D12_RANGE writtenRange{0, 0};
        readbackResource->Unmap(0, &writtenRange);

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
        if (!Ant::RHI::IsTextureMipCountValid(m_Desc))
            throw std::runtime_error("D3D12 texture mip count does not match its dimensions or usage");

        const bool bDepth = Ant::RHI::GetFormatInfo(m_Desc.m_Format).m_bIsDepthStencil;
        if (bDepth != Ant::RHI::HasTextureUsage(m_Desc.m_Usage, Ant::RHI::TextureUsage::DepthStencil))
        {
            throw std::runtime_error("D3D12 depth-stencil usage requires a depth format");
        }

        if (Ant::RHI::HasTextureUsage(m_Desc.m_Usage, Ant::RHI::TextureUsage::RenderTarget) &&
            !IsColorFormat(m_Desc.m_Format))
        {
            throw std::runtime_error("D3D12 render target texture requires a color format");
        }
        if (RHI::HasTextureUsage(m_Desc.m_Usage, RHI::TextureUsage::UnorderedAccess))
        {
            D3D12_FEATURE_DATA_FORMAT_SUPPORT support{m_Format};
            if (bDepth || m_Desc.m_Format == RHI::Format::R8G8B8A8Srgb ||
                FAILED(m_Device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &support, sizeof(support))) ||
                !(support.Support2 & D3D12_FORMAT_SUPPORT2_UAV_TYPED_STORE))
                throw std::runtime_error("D3D12 texture format does not support UAV stores");
        }
    }

    void D3D12Texture::ValidateInitialData(
        const Ant::RHI::TextureInitialData* initialData) const
    {
        if (initialData && !Ant::RHI::IsTextureInitialDataValid(m_Desc, *initialData))
            throw std::runtime_error("D3D12 texture initial data does not cover its mip subresources");
    }

    D3D12_RESOURCE_DESC DescribeTexture(const RHI::TextureDesc& desc) noexcept
    {
        D3D12_RESOURCE_DESC native{};
        native.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        native.Width = desc.m_Width;
        native.Height = desc.m_Height;
        native.DepthOrArraySize = 1;
        native.MipLevels = static_cast<UINT16>(desc.m_MipLevels);
        native.Format = ToDxgiFormat(desc.m_Format);
        native.SampleDesc.Count = 1;
        const bool depth = RHI::GetFormatInfo(desc.m_Format).m_bIsDepthStencil;
        const bool sampled = RHI::HasTextureUsage(desc.m_Usage, RHI::TextureUsage::ShaderResource);
        if (depth)
        {
            native.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
            if (sampled)
                native.Format = native.Format == DXGI_FORMAT_D32_FLOAT ? DXGI_FORMAT_R32_TYPELESS : DXGI_FORMAT_R24G8_TYPELESS;
            else
                native.Flags |= D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE;
        }
        if (RHI::HasTextureUsage(desc.m_Usage, RHI::TextureUsage::RenderTarget))
            native.Flags |= D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        if (RHI::HasTextureUsage(desc.m_Usage, RHI::TextureUsage::UnorderedAccess))
            native.Flags |= D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        return native;
    }

    void D3D12Texture::CreateResource(bool bNeedsInitialUpload, bool deferredInitialUpload)
    {
        D3D12_HEAP_PROPERTIES heapProperties{};
        heapProperties.Type = D3D12_HEAP_TYPE_DEFAULT;
        heapProperties.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
        heapProperties.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;
        heapProperties.CreationNodeMask = 1;
        heapProperties.VisibleNodeMask = 1;

        const auto resourceDesc = DescribeTexture(m_Desc);
        const bool bDepth = Ant::RHI::GetFormatInfo(m_Desc.m_Format).m_bIsDepthStencil;

        D3D12_CLEAR_VALUE clearValue{};
        D3D12_CLEAR_VALUE* clearValuePtr = nullptr;
        if (bDepth)
        {
            clearValue.Format = m_Format;
            clearValue.DepthStencil.Depth = 1.0f;
            clearValuePtr = &clearValue;
        }
        else if ((resourceDesc.Flags & D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET) != 0)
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

        m_State->m_Native = bNeedsInitialUpload
            ? D3D12_RESOURCE_STATE_COPY_DEST
            : Ant::RHI::HasTextureUsage(
                  m_Desc.m_Usage,
                  Ant::RHI::TextureUsage::ShaderResource)
                ? ShaderReadState
                : D3D12_RESOURCE_STATE_COMMON;
        m_State->m_Access = bNeedsInitialUpload
            ? Ant::RHI::ResourceAccess::CopyDest
            : Ant::RHI::HasTextureUsage(
                  m_Desc.m_Usage,
                  Ant::RHI::TextureUsage::ShaderResource)
                ? Ant::RHI::ResourceAccess::ShaderResource
                : Ant::RHI::ResourceAccess::Unknown;

        if (m_Placement.m_Heap)
        {
            m_State->m_Native = D3D12_RESOURCE_STATE_COMMON;
            m_State->m_Access = RHI::ResourceAccess::Unknown;
            ThrowIfFailed(m_Device->CreatePlacedResource(m_Placement.m_Heap.Get(), m_Placement.m_Offset,
                &resourceDesc, m_State->m_Native, clearValuePtr, IID_PPV_ARGS(&m_Resource)), "Create placed D3D12 texture");
        }
        else
        {
            const auto allocate = [&](D3D12_HEAP_FLAGS flags) {
                return m_Device->CreateCommittedResource(&heapProperties, flags, &resourceDesc,
                    m_State->m_Native, clearValuePtr, IID_PPV_ARGS(&m_Resource));
            };
            // Streamed textures overwrite every texel before the resource can be used.
            auto result = allocate(deferredInitialUpload ? D3D12_HEAP_FLAG_CREATE_NOT_ZEROED : D3D12_HEAP_FLAG_NONE);
            if (deferredInitialUpload && result == E_INVALIDARG)
                result = allocate(D3D12_HEAP_FLAG_NONE);
            ThrowIfFailed(result, "Create D3D12 texture resource");
            // Large committed render targets and depth atlases are reused
            // immediately on the next submission. Hint only these resources.
            // A placed texture inherits its heap priority. Never prioritize
            // streamed content or require a reservation for the entire device.
            if (clearValuePtr && !bNeedsInitialUpload &&
                std::uint64_t(m_Desc.m_Width) * m_Desc.m_Height >= (1u << 20))
            {
                Microsoft::WRL::ComPtr<ID3D12Device1> residency;
                if (SUCCEEDED(m_Device->QueryInterface(IID_PPV_ARGS(&residency))))
                {
                    ID3D12Pageable* resource = m_Resource.Get();
                    const D3D12_RESIDENCY_PRIORITY priority = D3D12_RESIDENCY_PRIORITY_HIGH;
                    (void)residency->SetResidencyPriority(1, &resource, &priority);
                }
            }
        }
        SetD3D12DebugName(*m_Resource.Get(), m_Desc.m_DebugName);
    }

    void D3D12Texture::UploadInitialData(
        const Ant::RHI::TextureInitialData& initialData)
    {
        if (m_OwnerQueue == nullptr)
        {
            throw std::runtime_error("D3D12 texture initial upload requires an owner queue");
        }

        const D3D12_RESOURCE_DESC textureDesc = m_Resource->GetDesc();
        const auto mipCount = m_Desc.m_MipLevels;
        std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> layouts(mipCount);
        std::vector<UINT> rowCounts(mipCount);
        std::vector<UINT64> rowSizes(mipCount);
        UINT64 uploadSizeInBytes = 0;
        m_Device->GetCopyableFootprints(
            &textureDesc,
            0,
            mipCount,
            0,
            layouts.data(),
            rowCounts.data(),
            rowSizes.data(),
            &uploadSizeInBytes);

        const bool bShaderResource = Ant::RHI::HasTextureUsage(
            m_Desc.m_Usage, Ant::RHI::TextureUsage::ShaderResource);
        const auto finalState = bShaderResource ? ShaderReadState : D3D12_RESOURCE_STATE_COMMON;
        // A legal 2D HDR atlas can exceed even the largest upload page. Split
        // large images into row strips backed by the same bounded page pool.
        // All submissions share the owning queue. Only the final one transitions
        // the texture out of COPY_DEST and publishes a dependency to consumers.
        constexpr auto pageBytes = D3D12UploadPages::DefaultPageBytes;
        if (uploadSizeInBytes > 4 * pageBytes)
        {
            std::uint64_t tail = 0;
            for (UINT mip = 0; mip < mipCount; ++mip)
            {
                const auto input = initialData.GetMip(mip);
                const auto& footprint = layouts[mip].Footprint;
                const auto pitch = footprint.RowPitch;
                const auto bytes = rowSizes[mip];
                const auto total = rowCounts[mip];
                if (!pitch || pitch > pageBytes || !bytes || bytes > pitch || !total ||
                    total != footprint.Height || footprint.Depth != 1)
                    throw std::invalid_argument("Unsupported D3D12 initial texture row layout");
                const auto rowsPerPage = static_cast<UINT>(pageBytes / pitch);
                for (UINT y = 0; y < total;)
                {
                    const auto rows = std::min(rowsPerPage, total - y);
                    const auto size = static_cast<std::uint64_t>(rows - 1) * pitch + bytes;
                    const auto* first = static_cast<const std::uint8_t*>(input.m_Data) +
                        static_cast<std::uint64_t>(y) * input.m_RowPitchInBytes;
                    tail = m_OwnerQueue->SubmitUpload(*m_Resource.Get(), size, D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT,
                        [&](ID3D12GraphicsCommandList& commands, ID3D12Resource& page,
                            std::uint64_t offset, std::uint8_t* mapped)
                        {
                            if (pitch == bytes && input.m_RowPitchInBytes == pitch)
                                std::memcpy(mapped, first, static_cast<std::size_t>(size));
                            else
                                for (UINT row = 0; row < rows; ++row)
                                    std::memcpy(mapped + static_cast<std::size_t>(row) * pitch,
                                        first + static_cast<std::size_t>(row) * input.m_RowPitchInBytes,
                                        static_cast<std::size_t>(bytes));
                            D3D12_TEXTURE_COPY_LOCATION src{&page, D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
                            src.PlacedFootprint = {offset, footprint};
                            src.PlacedFootprint.Footprint.Height = rows;
                            D3D12_TEXTURE_COPY_LOCATION dst{m_Resource.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
                            dst.SubresourceIndex = mip;
                            commands.CopyTextureRegion(&dst, 0, y, 0, &src, nullptr);
                            if (mip + 1 == mipCount && y + rows == total)
                                FinishInitialCopy(commands, m_Resource.Get(), finalState);
                        });
                    y += rows;
                }
            }
            MarkInitialUploadSubmitted(tail);
            return;
        }
        const auto fence = m_OwnerQueue->SubmitUpload(
            *m_Resource.Get(), uploadSizeInBytes, D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT,
            [&, this](ID3D12GraphicsCommandList& commands, ID3D12Resource& page,
                      std::uint64_t offset, std::uint8_t* mapped)
            {
                for (UINT mip = 0; mip < mipCount; ++mip)
                {
                    const auto input = initialData.GetMip(mip);
                    const auto* sourceRows = static_cast<const std::uint8_t*>(input.m_Data);
                    const auto& layout = layouts[mip];
                    for (UINT row = 0; row < rowCounts[mip]; ++row)
                    {
                        std::memcpy(
                            mapped + layout.Offset + (static_cast<std::uint64_t>(row) * layout.Footprint.RowPitch),
                            sourceRows + (static_cast<std::uint64_t>(row) * input.m_RowPitchInBytes),
                            static_cast<std::size_t>(rowSizes[mip]));
                    }
                    D3D12_TEXTURE_COPY_LOCATION destination{};
                    destination.pResource = m_Resource.Get();
                    destination.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
                    destination.SubresourceIndex = mip;
                    D3D12_TEXTURE_COPY_LOCATION source{};
                    source.pResource = &page;
                    source.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
                    source.PlacedFootprint = layout;
                    source.PlacedFootprint.Offset += offset;
                    commands.CopyTextureRegion(&destination, 0, 0, 0, &source, nullptr);
                }

                FinishInitialCopy(commands, m_Resource.Get(), finalState);
            });
        MarkInitialUploadSubmitted(fence);
    }

    void D3D12Texture::MarkInitialUploadSubmitted(std::uint64_t fence) noexcept
    {
        m_UploadFence = fence;
        const auto sampled = RHI::HasTextureUsage(m_Desc.m_Usage, RHI::TextureUsage::ShaderResource);
        SetCurrentState(sampled ? ShaderReadState : D3D12_RESOURCE_STATE_COMMON);
        SetCurrentAccess(sampled ? RHI::ResourceAccess::ShaderResource : RHI::ResourceAccess::Unknown);
    }

    class D3D12StreamedTextureUpload final : public RHI::IRHIStreamedTextureUpload
    {
    public:
        D3D12StreamedTextureUpload(Ant::UniquePtr<D3D12Texture> texture, const RHI::TextureInitialData& data)
            : m_Texture(std::move(texture))
            , m_Desc(m_Texture->GetDesc())
        {
            m_Inputs.reserve(m_Desc.m_MipLevels);
            for (std::uint32_t mip = 0; mip < m_Desc.m_MipLevels; ++mip)
                m_Inputs.push_back(data.GetMip(mip));
        }

        RHI::StreamedTextureUploadStep Advance(std::uint64_t stagingByteLimit) override
        {
            if (m_Cursor.m_Mip == m_Desc.m_MipLevels)
                return {};

            constexpr std::uint64_t MaxCopyBytes = 1024 * 1024;
            const auto limit = std::min(stagingByteLimit, MaxCopyBytes);
            const auto bytesPerPixel = RHI::GetFormatInfo(m_Desc.m_Format).m_BytesPerPixel;
            std::array<Copy, 16> copies;
            std::size_t count = 0;
            auto cursor = m_Cursor;
            RHI::StreamedTextureUploadStep step;
            while (cursor.m_Mip < m_Desc.m_MipLevels && count < copies.size())
            {
                const auto offset = Align(step.m_StagingBytes, D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT);
                if (offset >= limit || limit - offset < bytesPerPixel)
                    break;
                const auto available = limit - offset;
                const auto mipWidth = std::max(1u, m_Desc.m_Width >> cursor.m_Mip);
                const auto mipHeight = std::max(1u, m_Desc.m_Height >> cursor.m_Mip);
                const auto remainingWidth = mipWidth - cursor.m_X;
                auto width = remainingWidth;
                if (static_cast<std::uint64_t>(width) * bytesPerPixel > available)
                {
                    if (count)
                        break;
                    width = static_cast<std::uint32_t>(available / bytesPerPixel);
                }

                const auto rowBytes = width * bytesPerPixel;
                const auto rowPitch = static_cast<std::uint32_t>(Align(rowBytes, D3D12_TEXTURE_DATA_PITCH_ALIGNMENT));
                const auto maxRows = static_cast<std::uint32_t>(1 + (available - rowBytes) / rowPitch);
                const auto height = cursor.m_X == 0 && width == mipWidth
                    ? std::min(mipHeight - cursor.m_Y, maxRows) : 1u;
                // The final row of a D3D12 footprint carries only its meaningful bytes.
                step.m_StagingBytes = offset + static_cast<std::uint64_t>(height - 1) * rowPitch + rowBytes;
                step.m_PayloadBytes += static_cast<std::uint64_t>(height) * rowBytes;
                copies[count++] = {cursor, {offset, {m_Texture->GetFormat(), width, height, 1, rowPitch}}, rowBytes};

                cursor.m_X += width;
                if (cursor.m_X == mipWidth)
                {
                    cursor.m_X = 0;
                    cursor.m_Y += height;
                    if (cursor.m_Y == mipHeight)
                    {
                        cursor.m_Y = 0;
                        ++cursor.m_Mip;
                    }
                }
            }
            if (!count)
                return {};

            const bool complete = cursor.m_Mip == m_Desc.m_MipLevels;
            auto* resource = m_Texture->GetResource();
            const auto fence = m_Texture->m_OwnerQueue->TrySubmitUpload(
                *resource, step.m_StagingBytes, D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT,
                [&](ID3D12GraphicsCommandList& commands, ID3D12Resource& page, std::uint64_t offset, std::uint8_t* mapped) {
                    for (const auto& copy : std::span(copies).first(count))
                    {
                        const auto& input = m_Inputs[copy.m_Position.m_Mip];
                        const auto* src = static_cast<const std::uint8_t*>(input.m_Data) +
                            static_cast<std::uint64_t>(copy.m_Position.m_Y) * input.m_RowPitchInBytes +
                            copy.m_Position.m_X * bytesPerPixel;
                        auto* dest = mapped + copy.m_Footprint.Offset;
                        const auto& footprint = copy.m_Footprint.Footprint;
                        if (input.m_RowPitchInBytes == copy.m_RowBytes && footprint.RowPitch == copy.m_RowBytes)
                            std::memcpy(dest, src, static_cast<std::size_t>(copy.m_RowBytes) * footprint.Height);
                        else
                            for (std::uint32_t row = 0; row < footprint.Height; ++row)
                                std::memcpy(dest + static_cast<std::uint64_t>(row) * footprint.RowPitch,
                                    src + static_cast<std::uint64_t>(row) * input.m_RowPitchInBytes, copy.m_RowBytes);

                        D3D12_TEXTURE_COPY_LOCATION source{&page, D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
                        source.PlacedFootprint = copy.m_Footprint;
                        source.PlacedFootprint.Offset += offset;
                        D3D12_TEXTURE_COPY_LOCATION destination{resource, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
                        destination.SubresourceIndex = copy.m_Position.m_Mip;
                        commands.CopyTextureRegion(&destination, copy.m_Position.m_X, copy.m_Position.m_Y, 0, &source, nullptr);
                    }
                    if (complete)
                        FinishInitialCopy(commands, resource, ShaderReadState);
                });
            if (!fence)
                return {};

            m_Cursor = cursor;
            if (complete)
                m_Texture->MarkInitialUploadSubmitted(fence);
            return step;
        }

        Ant::UniquePtr<RHI::IRHITexture> TakeTexture() override
        {
            if (m_Cursor.m_Mip == m_Desc.m_MipLevels)
                return std::move(m_Texture);
            return {};
        }

    private:
        struct Position
        {
            std::uint32_t m_Mip = 0;
            std::uint32_t m_X = 0;
            std::uint32_t m_Y = 0;
        };

        struct Copy
        {
            Position m_Position;
            D3D12_PLACED_SUBRESOURCE_FOOTPRINT m_Footprint;
            std::uint32_t m_RowBytes;
        };

        static std::uint64_t Align(std::uint64_t bytes, std::uint64_t alignment) noexcept
        {
            return (bytes + alignment - 1) & ~(alignment - 1);
        }

        Ant::UniquePtr<D3D12Texture> m_Texture;
        const RHI::TextureDesc m_Desc;
        Position m_Cursor;
        std::vector<RHI::TextureSubresourceData> m_Inputs;
    };

    Ant::UniquePtr<RHI::IRHIStreamedTextureUpload> BeginD3D12StreamedTextureUpload(
        ID3D12Device* device, std::shared_ptr<D3D12CommandQueue> ownerQueue, D3D12Device& descriptorOwner,
        const RHI::TextureDesc& desc, const RHI::TextureInitialData& initialData)
    {
        if (desc.m_Usage != RHI::TextureUsage::ShaderResource || !desc.m_Width || !desc.m_Height ||
            !RHI::IsTextureInitialDataValid(desc, initialData))
            throw std::invalid_argument("D3D12 streamed uploads require a sampled texture and valid initial mips");
        auto texture = Ant::MakeUnique<D3D12Texture>(device, std::move(ownerQueue), descriptorOwner, desc,
            nullptr, D3D12TransientPlacement{}, true);
        return Ant::MakeUnique<D3D12StreamedTextureUpload>(std::move(texture), initialData);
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

    void D3D12Texture::CreateDepthStencilView()
    {
        D3D12_DESCRIPTOR_HEAP_DESC heapDesc{};
        heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
        heapDesc.NumDescriptors = 1;
        ThrowIfFailed(
            m_Device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&m_DsvHeap)),
            "Create D3D12 texture DSV descriptor heap");

        D3D12_DEPTH_STENCIL_VIEW_DESC dsvDesc{};
        dsvDesc.Format = m_Format;
        dsvDesc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
        m_Device->CreateDepthStencilView(
            m_Resource.Get(), &dsvDesc, m_DsvHeap->GetCPUDescriptorHandleForHeapStart());
    }

    void D3D12Texture::CreateShaderResourceView()
    {
        if (m_DescriptorOwner == nullptr)
        {
            throw std::runtime_error("D3D12 texture requires a descriptor owner for SRV creation");
        }

        const D3D12ShaderVisibleDescriptor descriptor =
            m_DescriptorOwner->AllocateShaderResourceDescriptor();
        std::shared_ptr<D3D12ShaderVisibleDescriptorLease> lease;
        try
        {
            lease = std::make_shared<D3D12ShaderVisibleDescriptorLease>(
                m_DescriptorOwner->GetRendererDescriptorAllocator(), descriptor);
        }
        catch (...)
        {
            m_DescriptorOwner->FreeShaderResourceDescriptor(descriptor);
            throw;
        }

        D3D12_SHADER_RESOURCE_VIEW_DESC srvDesc{};
        srvDesc.Format = m_Format;
        if (m_Format == DXGI_FORMAT_D32_FLOAT)
        {
            srvDesc.Format = DXGI_FORMAT_R32_FLOAT;
        }
        else if (m_Format == DXGI_FORMAT_D24_UNORM_S8_UINT)
        {
            srvDesc.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
        }
        srvDesc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srvDesc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srvDesc.Texture2D.MostDetailedMip = 0;
        srvDesc.Texture2D.MipLevels = m_Desc.m_MipLevels;
        srvDesc.Texture2D.PlaneSlice = 0;
        srvDesc.Texture2D.ResourceMinLODClamp = 0.0f;
        m_Device->CreateShaderResourceView(m_Resource.Get(), &srvDesc, descriptor.m_Cpu);

        m_DefaultShaderResourceView = std::make_unique<D3D12ShaderResourceView>(
            *this,
            std::move(lease),
            srvDesc,
            m_Desc.m_DebugName.empty() ? "D3D12Texture.SRV" : m_Desc.m_DebugName + ".SRV");
    }

    void D3D12Texture::FreeShaderResourceView() noexcept
    {
        m_DefaultShaderResourceView.reset();
    }
}
