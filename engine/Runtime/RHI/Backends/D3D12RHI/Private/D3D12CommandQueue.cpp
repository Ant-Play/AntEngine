#include "D3D12CommandQueue.h"

#include "D3D12Buffer.h"
#include "D3D12Pipeline.h"
#include "D3D12SwapChain.h"

#include <array>
#include <limits>
#include <stdexcept>
#include <utility>

namespace Ant::D3D12
{
    namespace
    {
        constexpr std::uint32_t Position3fStrideInBytes = sizeof(float) * 3u;

        D3D12_RESOURCE_BARRIER MakeTransitionBarrier(
            ID3D12Resource* resource,
            D3D12_RESOURCE_STATES before,
            D3D12_RESOURCE_STATES after)
        {
            D3D12_RESOURCE_BARRIER barrier{};
            barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            barrier.Flags = D3D12_RESOURCE_BARRIER_FLAG_NONE;
            barrier.Transition.pResource = resource;
            barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
            barrier.Transition.StateBefore = before;
            barrier.Transition.StateAfter = after;
            return barrier;
        }

        D3D12SwapChain& CastSwapChain(Ant::RHI::IRHISwapChain& swapChain)
        {
            D3D12SwapChain* d3d12SwapChain = dynamic_cast<D3D12SwapChain*>(&swapChain);
            if (d3d12SwapChain == nullptr)
            {
                throw std::runtime_error("D3D12 command list received a non-D3D12 swap chain");
            }
            return *d3d12SwapChain;
        }
    }

    void D3D12CommandListSubmissionState::ValidateCanBegin() const
    {
        if (m_Phase != Phase::Idle)
        {
            throw std::runtime_error("D3D12 command list Begin requires an idle submitted state");
        }
    }

    void D3D12CommandListSubmissionState::MarkRecording()
    {
        ValidateCanBegin();
        m_Phase = Phase::Recording;
    }

    void D3D12CommandListSubmissionState::ValidateRecording() const
    {
        if (m_Phase != Phase::Recording)
        {
            throw std::runtime_error("D3D12 command list End requires an active recording");
        }
    }

    void D3D12CommandListSubmissionState::MarkReadyForSubmit()
    {
        ValidateRecording();
        m_Phase = Phase::ReadyForSubmit;
    }

    void D3D12CommandListSubmissionState::ValidateReadyForSubmit() const
    {
        if (m_Phase != Phase::ReadyForSubmit)
        {
            throw std::runtime_error("D3D12 command list Execute requires a closed unsubmitted recording");
        }
    }

    void D3D12CommandListSubmissionState::MarkSubmitted()
    {
        ValidateReadyForSubmit();
        m_Phase = Phase::Idle;
    }

    D3D12CommandList::D3D12CommandList(
        ID3D12Device* device,
        std::shared_ptr<D3D12CommandQueue> commandQueue)
        : m_Device(device)
        , m_CommandQueue(std::move(commandQueue))
        , m_FrameResources(device, FrameResourceCount)
    {
        ThrowIfFailed(
            device->CreateCommandList(
                0,
                D3D12_COMMAND_LIST_TYPE_DIRECT,
                m_FrameResources.GetInitialFrameContext().GetCommandAllocator(),
                nullptr,
                IID_PPV_ARGS(&m_CommandList)),
            "Create direct command list");

        ThrowIfFailed(m_CommandList->Close(), "Close initial command list");
    }

    D3D12CommandList::~D3D12CommandList()
    {
        if (m_CommandQueue != nullptr)
        {
            m_CommandQueue->WaitForFenceValue(m_FrameResources.GetLastSubmittedFenceValue());
        }
    }

    void D3D12CommandList::Begin()
    {
        if (m_CommandQueue == nullptr)
        {
            throw std::runtime_error("D3D12 command list requires a command queue for frame resource retirement");
        }

        m_SubmissionState.ValidateCanBegin();

        if (m_CurrentFrameContext != nullptr)
        {
            throw std::runtime_error("D3D12 command list Begin called before previous submission");
        }

        std::uint64_t completedFenceValue = m_CommandQueue->GetCompletedFenceValue();
        const std::uint64_t fenceToWait =
            m_FrameResources.GetFenceToWaitBeforeAcquire(completedFenceValue);
        if (fenceToWait != 0)
        {
            m_CommandQueue->WaitForFenceValue(fenceToWait);
            completedFenceValue = m_CommandQueue->GetCompletedFenceValue();
        }
        m_CommandQueue->RetireCompletedResources();

        m_CurrentFrameContext = &m_FrameResources.Acquire(completedFenceValue);
        ThrowIfFailed(
            m_CommandList->Reset(m_CurrentFrameContext->GetCommandAllocator(), nullptr),
            "Reset command list");
        m_bOpen = true;
        m_bRenderPassActive = false;
        m_CurrentRenderTargetFormat = DXGI_FORMAT_UNKNOWN;
        m_CurrentDepthStencilFormat = DXGI_FORMAT_UNKNOWN;
        m_CurrentRenderTargetWidth = 0;
        m_CurrentRenderTargetHeight = 0;
        m_bCurrentDepthEnabled = false;
        m_MeshTransformState.Reset();
        m_ReferencedResources.clear();
        m_SubmissionState.MarkRecording();
    }

    void D3D12CommandList::BeginSwapChainRenderPass(
        Ant::RHI::IRHISwapChain& swapChain,
        const Ant::RHI::ClearColor& clearColor)
    {
        Ant::RHI::SwapChainRenderPassDesc desc;
        desc.m_ColorClear = clearColor;
        BeginSwapChainRenderPass(swapChain, desc);
    }

    void D3D12CommandList::BeginSwapChainRenderPass(
        Ant::RHI::IRHISwapChain& swapChain,
        const Ant::RHI::SwapChainRenderPassDesc& desc)
    {
        if (!m_bOpen)
        {
            throw std::runtime_error("BeginSwapChainRenderPass called before command list Begin");
        }

        D3D12SwapChain& d3d12SwapChain = CastSwapChain(swapChain);
        m_CurrentRenderTargetFormat = d3d12SwapChain.GetFormat();
        m_CurrentDepthStencilFormat = DXGI_FORMAT_UNKNOWN;
        m_bCurrentDepthEnabled = desc.m_DepthAttachment.m_bEnabled;
        m_CurrentRenderTargetWidth = d3d12SwapChain.GetWidth();
        m_CurrentRenderTargetHeight = d3d12SwapChain.GetHeight();
        m_bRenderPassActive = true;

        ID3D12Resource* backBuffer = d3d12SwapChain.GetCurrentBackBuffer();
        D3D12_RESOURCE_BARRIER barrier = MakeTransitionBarrier(
            backBuffer,
            D3D12_RESOURCE_STATE_PRESENT,
            D3D12_RESOURCE_STATE_RENDER_TARGET);
        m_CommandList->ResourceBarrier(1, &barrier);

        const D3D12_CPU_DESCRIPTOR_HANDLE rtv = d3d12SwapChain.GetCurrentRenderTargetView();
        if (desc.m_DepthAttachment.m_bEnabled)
        {
            D3D12DepthBuffer& depthBuffer =
                d3d12SwapChain.GetOrCreateDepthBuffer(desc.m_DepthAttachment);
            m_CurrentDepthStencilFormat = depthBuffer.GetFormat();
            const D3D12_CPU_DESCRIPTOR_HANDLE dsv = depthBuffer.GetDepthStencilView();
            m_CommandList->OMSetRenderTargets(1, &rtv, FALSE, &dsv);
            m_CommandList->ClearDepthStencilView(
                dsv,
                D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL,
                desc.m_DepthAttachment.m_Clear.m_Depth,
                desc.m_DepthAttachment.m_Clear.m_Stencil,
                0,
                nullptr);
        }
        else
        {
            m_CommandList->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
        }

        const std::array<float, 4> color = {
            desc.m_ColorClear.m_R,
            desc.m_ColorClear.m_G,
            desc.m_ColorClear.m_B,
            desc.m_ColorClear.m_A,
        };
        m_CommandList->ClearRenderTargetView(rtv, color.data(), 0, nullptr);
    }

    void D3D12CommandList::EndSwapChainRenderPass(Ant::RHI::IRHISwapChain& swapChain)
    {
        if (!m_bOpen)
        {
            throw std::runtime_error("EndSwapChainRenderPass called before command list Begin");
        }

        if (!m_bRenderPassActive)
        {
            throw std::runtime_error("EndSwapChainRenderPass called without an active render pass");
        }

        D3D12SwapChain& d3d12SwapChain = CastSwapChain(swapChain);
        D3D12_RESOURCE_BARRIER barrier = MakeTransitionBarrier(
            d3d12SwapChain.GetCurrentBackBuffer(),
            D3D12_RESOURCE_STATE_RENDER_TARGET,
            D3D12_RESOURCE_STATE_PRESENT);
        m_CommandList->ResourceBarrier(1, &barrier);
        m_bRenderPassActive = false;
    }

    void D3D12CommandList::SetMeshTransformConstants(const Ant::RHI::MeshTransformConstants& constants)
    {
        if (!m_bOpen)
        {
            throw std::runtime_error("SetMeshTransformConstants called before command list Begin");
        }
        m_MeshTransformState.Set(constants);
    }

    void D3D12CommandList::SetMeshUniformData(const Ant::RHI::MeshUniformData& uniformData)
    {
        if (!m_bOpen)
        {
            throw std::runtime_error("SetMeshUniformData called before command list Begin");
        }
        m_MeshTransformState.Set(uniformData);
    }

    void D3D12CommandList::DrawMesh(const Ant::RHI::DrawMeshDesc& desc)
    {
        if (!m_bOpen)
        {
            throw std::runtime_error("DrawMesh called before command list Begin");
        }

        if (!m_bRenderPassActive)
        {
            throw std::runtime_error("DrawMesh called outside an active swap-chain render pass");
        }

        if (desc.m_IndexFormat != Ant::RHI::IndexFormat::Uint32)
        {
            throw std::runtime_error("D3D12 DrawMesh currently supports only uint32 index buffers");
        }

        if (desc.m_VertexBuffer == nullptr ||
            desc.m_IndexBuffer == nullptr ||
            desc.m_VertexStrideInBytes == 0 ||
            desc.m_VertexStrideInBytes < Position3fStrideInBytes ||
            desc.m_VertexCount == 0 ||
            desc.m_IndexCount == 0 ||
            (desc.m_IndexCount % 3) != 0)
        {
            throw std::runtime_error("D3D12 DrawMesh received an invalid mesh draw description");
        }

        if (desc.m_BaseVertex != 0)
        {
            throw std::runtime_error("D3D12 DrawMesh currently requires BaseVertex 0");
        }

        auto* vertexBuffer = dynamic_cast<D3D12Buffer*>(desc.m_VertexBuffer);
        auto* indexBuffer = dynamic_cast<D3D12Buffer*>(desc.m_IndexBuffer);
        if (vertexBuffer == nullptr || indexBuffer == nullptr)
        {
            throw std::runtime_error("D3D12 DrawMesh received non-D3D12 buffers");
        }

        if (vertexBuffer->GetDesc().m_Usage != Ant::RHI::BufferUsage::Vertex ||
            indexBuffer->GetDesc().m_Usage != Ant::RHI::BufferUsage::Index)
        {
            throw std::runtime_error("D3D12 DrawMesh received buffers with incorrect usages");
        }

        if (desc.m_VertexCount >
            (std::numeric_limits<std::uint64_t>::max() / desc.m_VertexStrideInBytes))
        {
            throw std::runtime_error("D3D12 DrawMesh received vertex data that overflows size validation");
        }

        const std::uint64_t vertexBytes =
            static_cast<std::uint64_t>(desc.m_VertexStrideInBytes) * desc.m_VertexCount;
        const std::uint64_t startIndexBytes =
            static_cast<std::uint64_t>(desc.m_StartIndex) * sizeof(std::uint32_t);
        const std::uint64_t indexBytes =
            static_cast<std::uint64_t>(desc.m_IndexCount) * sizeof(std::uint32_t);
        const std::uint64_t indexEndBytes = startIndexBytes + indexBytes;
        if (vertexBytes > vertexBuffer->GetDesc().m_SizeInBytes ||
            startIndexBytes > indexEndBytes ||
            indexEndBytes > indexBuffer->GetDesc().m_SizeInBytes ||
            vertexBuffer->GetDesc().m_SizeInBytes > std::numeric_limits<UINT>::max() ||
            indexBuffer->GetDesc().m_SizeInBytes > std::numeric_limits<UINT>::max())
        {
            throw std::runtime_error("D3D12 DrawMesh received buffer sizes that cannot contain the draw");
        }

        TrackDrawResource(*vertexBuffer);
        TrackDrawResource(*indexBuffer);

        const Ant::RHI::MeshUniformData& uniformData = m_MeshTransformState.GetForDraw();
        if (m_CurrentFrameContext == nullptr)
        {
            throw std::runtime_error("D3D12 DrawMesh called without an active frame context");
        }

        const D3D12MeshUniformGpuBindings uniformBindings =
            UploadMeshUniformData(
                m_Device,
                m_CurrentFrameContext->GetTransientUniformAllocator(),
                uniformData);
        const D3D12MeshPipelineKey pipelineKey{
            .m_RenderTargetFormat = m_CurrentRenderTargetFormat,
            .m_DepthStencilFormat = m_CurrentDepthStencilFormat,
            .m_bDepthEnabled = m_bCurrentDepthEnabled,
            .m_bDepthWriteEnabled = m_bCurrentDepthEnabled,
            .m_DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL,
        };
        auto pipelineIt = m_MeshPipelineCache.find(pipelineKey);
        if (pipelineIt == m_MeshPipelineCache.end())
        {
            pipelineIt = m_MeshPipelineCache.emplace(
                pipelineKey,
                std::make_unique<D3D12MeshPipeline>(m_Device, pipelineKey)).first;
        }

        pipelineIt->second->DrawMesh(
            m_CommandList.Get(),
            m_CurrentRenderTargetWidth,
            m_CurrentRenderTargetHeight,
            desc,
            uniformBindings,
            *vertexBuffer,
            *indexBuffer);
    }

    void D3D12CommandList::End()
    {
        if (!m_bOpen)
        {
            throw std::runtime_error("Command list End called before Begin");
        }

        m_SubmissionState.ValidateRecording();

        if (m_bRenderPassActive)
        {
            throw std::runtime_error("Command list End called with an active render pass");
        }

        ThrowIfFailed(m_CommandList->Close(), "Close command list");
        m_bOpen = false;
        m_SubmissionState.MarkReadyForSubmit();
    }

    ID3D12GraphicsCommandList* D3D12CommandList::GetNativeCommandList() const noexcept
    {
        return m_CommandList.Get();
    }

    void D3D12CommandList::ValidateReadyForSubmit() const
    {
        m_SubmissionState.ValidateReadyForSubmit();
        if (m_CurrentFrameContext == nullptr)
        {
            throw std::runtime_error("D3D12 command list submitted without an active frame context");
        }
    }

    void D3D12CommandList::MarkSubmitted(std::uint64_t fenceValue)
    {
        ValidateReadyForSubmit();

        m_FrameResources.MarkSubmitted(*m_CurrentFrameContext, fenceValue);
        m_CurrentFrameContext = nullptr;
        DeferReferencedResources(fenceValue);
        m_SubmissionState.MarkSubmitted();
    }

    void D3D12CommandList::TrackDrawResource(const D3D12Buffer& buffer)
    {
        ComPtr<ID3D12Resource> resource = buffer.GetNativeResourceRef();
        if (resource == nullptr)
        {
            throw std::runtime_error("D3D12 DrawMesh attempted to reference a null buffer resource");
        }
        m_ReferencedResources.push_back(std::move(resource));
    }

    void D3D12CommandList::DeferReferencedResources(std::uint64_t fenceValue)
    {
        if (m_CommandQueue == nullptr)
        {
            m_ReferencedResources.clear();
            return;
        }

        for (ComPtr<ID3D12Resource>& resource : m_ReferencedResources)
        {
            if (resource == nullptr)
            {
                continue;
            }

            ComPtr<IUnknown> object;
            ThrowIfFailed(resource.As(&object), "Keep D3D12 draw resource alive until submit fence");
            m_CommandQueue->DeferredDelete(std::move(object), fenceValue);
        }
        m_ReferencedResources.clear();
    }

    D3D12CommandQueue::D3D12CommandQueue(ID3D12Device* device)
        : m_Fence(device)
    {
        D3D12_COMMAND_QUEUE_DESC queueDesc{};
        queueDesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        queueDesc.Priority = D3D12_COMMAND_QUEUE_PRIORITY_NORMAL;
        queueDesc.Flags = D3D12_COMMAND_QUEUE_FLAG_NONE;
        queueDesc.NodeMask = 0;

        ThrowIfFailed(
            device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&m_CommandQueue)),
            "Create direct command queue");
    }

    D3D12CommandQueue::~D3D12CommandQueue()
    {
        WaitForIdle();
    }

    std::uint64_t D3D12CommandQueue::Execute(Ant::RHI::IRHICommandList& commandList)
    {
        D3D12CommandList* d3d12CommandList = dynamic_cast<D3D12CommandList*>(&commandList);
        if (d3d12CommandList == nullptr)
        {
            throw std::runtime_error("D3D12 queue received a non-D3D12 command list");
        }

        d3d12CommandList->ValidateReadyForSubmit();
        ID3D12CommandList* nativeCommandLists[] = {d3d12CommandList->GetNativeCommandList()};
        m_CommandQueue->ExecuteCommandLists(1, nativeCommandLists);
        const std::uint64_t fenceValue = m_Fence.Signal(m_CommandQueue.Get());
        d3d12CommandList->MarkSubmitted(fenceValue);
        RetireCompletedResources();
        return fenceValue;
    }

    std::uint64_t D3D12CommandQueue::GetCompletedFenceValue() const
    {
        return m_Fence.GetCompletedValue();
    }

    void D3D12CommandQueue::WaitForIdle()
    {
        const std::uint64_t value = m_Fence.GetLastSignaledValue();
        if (value > 0)
        {
            m_Fence.WaitForValue(value);
        }
        RetireCompletedResources();
    }

    void D3D12CommandQueue::WaitForFenceValue(std::uint64_t fenceValue)
    {
        if (fenceValue > 0)
        {
            m_Fence.WaitForValue(fenceValue);
        }
        RetireCompletedResources();
    }

    std::uint64_t D3D12CommandQueue::GetLastSubmittedFenceValue() const noexcept
    {
        return m_Fence.GetLastSignaledValue();
    }

    void D3D12CommandQueue::DeferredDelete(ComPtr<IUnknown> object)
    {
        DeferredDelete(std::move(object), m_Fence.GetLastSignaledValue());
    }

    void D3D12CommandQueue::DeferredDelete(ComPtr<IUnknown> object, std::uint64_t fenceValue)
    {
        m_DeferredDeletionQueue.Enqueue(std::move(object), fenceValue);
        RetireCompletedResources();
    }

    void D3D12CommandQueue::RetireCompletedResources()
    {
        m_DeferredDeletionQueue.Retire(m_Fence.GetCompletedValue());
    }

    std::size_t D3D12CommandQueue::GetPendingDeletionCount() const noexcept
    {
        return m_DeferredDeletionQueue.GetPendingObjectCount();
    }

    ID3D12CommandQueue* D3D12CommandQueue::GetNativeQueue() const noexcept
    {
        return m_CommandQueue.Get();
    }
}
