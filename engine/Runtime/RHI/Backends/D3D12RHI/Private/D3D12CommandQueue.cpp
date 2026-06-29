#include "D3D12CommandQueue.h"

#include "D3D12Buffer.h"
#include "D3D12Pipeline.h"
#include "D3D12SwapChain.h"

#include <array>
#include <limits>
#include <stdexcept>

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

    D3D12CommandList::D3D12CommandList(ID3D12Device* device)
        : m_Device(device)
    {
        ThrowIfFailed(
            device->CreateCommandAllocator(
                D3D12_COMMAND_LIST_TYPE_DIRECT,
                IID_PPV_ARGS(&m_CommandAllocator)),
            "Create direct command allocator");

        ThrowIfFailed(
            device->CreateCommandList(
                0,
                D3D12_COMMAND_LIST_TYPE_DIRECT,
                m_CommandAllocator.Get(),
                nullptr,
                IID_PPV_ARGS(&m_CommandList)),
            "Create direct command list");

        ThrowIfFailed(m_CommandList->Close(), "Close initial command list");
    }

    D3D12CommandList::~D3D12CommandList() = default;

    void D3D12CommandList::Begin()
    {
        ThrowIfFailed(m_CommandAllocator->Reset(), "Reset command allocator");
        ThrowIfFailed(m_CommandList->Reset(m_CommandAllocator.Get(), nullptr), "Reset command list");
        m_bOpen = true;
        m_bRenderPassActive = false;
        m_CurrentRenderTargetFormat = DXGI_FORMAT_UNKNOWN;
        m_CurrentRenderTargetWidth = 0;
        m_CurrentRenderTargetHeight = 0;
        m_MeshTransformState.Reset();
    }

    void D3D12CommandList::BeginSwapChainRenderPass(
        Ant::RHI::IRHISwapChain& swapChain,
        const Ant::RHI::ClearColor& clearColor)
    {
        if (!m_bOpen)
        {
            throw std::runtime_error("BeginSwapChainRenderPass called before command list Begin");
        }

        D3D12SwapChain& d3d12SwapChain = CastSwapChain(swapChain);
        m_CurrentRenderTargetFormat = d3d12SwapChain.GetFormat();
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
        m_CommandList->OMSetRenderTargets(1, &rtv, FALSE, nullptr);

        const std::array<float, 4> color = {
            clearColor.m_R,
            clearColor.m_G,
            clearColor.m_B,
            clearColor.m_A,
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

        if (m_MeshPipeline == nullptr || m_MeshPipelineFormat != m_CurrentRenderTargetFormat)
        {
            m_MeshPipeline = std::make_unique<D3D12MeshPipeline>(m_Device, m_CurrentRenderTargetFormat);
            m_MeshPipelineFormat = m_CurrentRenderTargetFormat;
        }

        const Ant::RHI::MeshTransformConstants& constants = m_MeshTransformState.GetForDraw();
        m_MeshPipeline->DrawMesh(
            m_CommandList.Get(),
            m_CurrentRenderTargetWidth,
            m_CurrentRenderTargetHeight,
            desc,
            constants,
            *vertexBuffer,
            *indexBuffer);
    }

    void D3D12CommandList::End()
    {
        if (!m_bOpen)
        {
            throw std::runtime_error("Command list End called before Begin");
        }

        if (m_bRenderPassActive)
        {
            throw std::runtime_error("Command list End called with an active render pass");
        }

        ThrowIfFailed(m_CommandList->Close(), "Close command list");
        m_bOpen = false;
    }

    ID3D12GraphicsCommandList* D3D12CommandList::GetNativeCommandList() const noexcept
    {
        return m_CommandList.Get();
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

    void D3D12CommandQueue::Execute(Ant::RHI::IRHICommandList& commandList)
    {
        D3D12CommandList* d3d12CommandList = dynamic_cast<D3D12CommandList*>(&commandList);
        if (d3d12CommandList == nullptr)
        {
            throw std::runtime_error("D3D12 queue received a non-D3D12 command list");
        }

        ID3D12CommandList* nativeCommandLists[] = {d3d12CommandList->GetNativeCommandList()};
        m_CommandQueue->ExecuteCommandLists(1, nativeCommandLists);
        m_Fence.Signal(m_CommandQueue.Get());
    }

    void D3D12CommandQueue::WaitForIdle()
    {
        const std::uint64_t value = m_Fence.GetLastSignaledValue();
        if (value > 0)
        {
            m_Fence.WaitForValue(value);
        }
    }

    ID3D12CommandQueue* D3D12CommandQueue::GetNativeQueue() const noexcept
    {
        return m_CommandQueue.Get();
    }
}
