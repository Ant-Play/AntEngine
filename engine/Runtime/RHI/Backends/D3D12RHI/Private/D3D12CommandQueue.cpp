#include "D3D12CommandQueue.h"

#include "D3D12SwapChain.h"

#include <array>
#include <stdexcept>

namespace Ant::D3D12
{
    namespace
    {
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

    void D3D12CommandList::Begin()
    {
        ThrowIfFailed(m_CommandAllocator->Reset(), "Reset command allocator");
        ThrowIfFailed(m_CommandList->Reset(m_CommandAllocator.Get(), nullptr), "Reset command list");
        m_bOpen = true;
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

        D3D12SwapChain& d3d12SwapChain = CastSwapChain(swapChain);
        D3D12_RESOURCE_BARRIER barrier = MakeTransitionBarrier(
            d3d12SwapChain.GetCurrentBackBuffer(),
            D3D12_RESOURCE_STATE_RENDER_TARGET,
            D3D12_RESOURCE_STATE_PRESENT);
        m_CommandList->ResourceBarrier(1, &barrier);
    }

    void D3D12CommandList::DrawMesh(const Ant::RHI::DrawMeshDesc&)
    {
        if (!m_bOpen)
        {
            throw std::runtime_error("DrawMesh called before command list Begin");
        }

        // The generic command is declared in Task 4 so higher layers can pass mesh packets through RHI.
        // Task 5 is responsible for the D3D12 mesh pipeline and will replace this guard with real draw calls.
        throw std::runtime_error("D3D12 DrawMesh pipeline is not implemented yet");
    }

    void D3D12CommandList::End()
    {
        if (!m_bOpen)
        {
            throw std::runtime_error("Command list End called before Begin");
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
