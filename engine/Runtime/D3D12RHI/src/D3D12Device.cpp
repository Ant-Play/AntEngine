#include "D3D12Device.h"

#include "D3D12Pipeline.h"
#include "D3D12SwapChain.h"

#include <stdexcept>

namespace Ant::D3D12
{
    D3D12Device::D3D12Device(const Ant::RHI::DeviceDesc& desc)
    {
        EnableDebugLayer(desc);
        CreateFactory();
        CreateDevice();
        m_GraphicsQueue = std::make_unique<D3D12CommandQueue>(m_Device.Get());
    }

    D3D12Device::~D3D12Device()
    {
        if (m_GraphicsQueue)
        {
            m_GraphicsQueue->WaitForIdle();
        }
    }

    std::string D3D12Device::GetAdapterName() const
    {
        return m_AdapterName;
    }

    std::unique_ptr<Ant::RHI::IRHISwapChain> D3D12Device::CreateSwapChain(
        const Ant::RHI::SwapChainDesc& desc)
    {
        return std::make_unique<D3D12SwapChain>(
            m_Factory.Get(),
            m_Device.Get(),
            m_GraphicsQueue->GetNativeQueue(),
            desc);
    }

    std::unique_ptr<Ant::RHI::IRHICommandList> D3D12Device::CreateCommandList()
    {
        return std::make_unique<D3D12CommandList>(m_Device.Get());
    }

    Ant::RHI::IRHICommandQueue& D3D12Device::GetGraphicsQueue()
    {
        return *m_GraphicsQueue;
    }

    void D3D12Device::DrawFirstLightTriangle(
        Ant::RHI::IRHICommandList& commandList,
        Ant::RHI::IRHISwapChain& swapChain)
    {
        D3D12CommandList* d3d12CommandList = dynamic_cast<D3D12CommandList*>(&commandList);
        if (d3d12CommandList == nullptr)
        {
            throw std::runtime_error("D3D12 first-light draw received a non-D3D12 command list");
        }

        D3D12SwapChain* d3d12SwapChain = dynamic_cast<D3D12SwapChain*>(&swapChain);
        if (d3d12SwapChain == nullptr)
        {
            throw std::runtime_error("D3D12 first-light draw received a non-D3D12 swap chain");
        }

        const DXGI_FORMAT swapChainFormat = d3d12SwapChain->GetFormat();
        if (m_FirstLightPipeline == nullptr || m_FirstLightPipelineFormat != swapChainFormat)
        {
            m_FirstLightPipeline = std::make_unique<D3D12Pipeline>(m_Device.Get(), swapChainFormat);
            m_FirstLightPipelineFormat = swapChainFormat;
        }

        m_FirstLightPipeline->DrawTriangle(
            d3d12CommandList->GetNativeCommandList(),
            *d3d12SwapChain);
    }

    void D3D12Device::EnableDebugLayer(const Ant::RHI::DeviceDesc& desc)
    {
        if (!desc.m_bEnableDebugLayer)
        {
            return;
        }

        ComPtr<ID3D12Debug> debugController;
        if (FAILED(D3D12GetDebugInterface(IID_PPV_ARGS(&debugController))))
        {
            return;
        }

        debugController->EnableDebugLayer();
        m_bDebugLayerEnabled = true;

        if (desc.m_bEnableGpuValidation)
        {
            ComPtr<ID3D12Debug1> debugController1;
            if (SUCCEEDED(debugController.As(&debugController1)))
            {
                debugController1->SetEnableGPUBasedValidation(TRUE);
            }
        }
    }

    void D3D12Device::CreateFactory()
    {
        const UINT factoryFlags = m_bDebugLayerEnabled ? DXGI_CREATE_FACTORY_DEBUG : 0u;
        ThrowIfFailed(CreateDXGIFactory2(factoryFlags, IID_PPV_ARGS(&m_Factory)), "CreateDXGIFactory2");
    }

    void D3D12Device::CreateDevice()
    {
        for (UINT adapterIndex = 0;; ++adapterIndex)
        {
            ComPtr<IDXGIAdapter1> adapter;
            const HRESULT enumResult = m_Factory->EnumAdapters1(adapterIndex, &adapter);
            if (enumResult == DXGI_ERROR_NOT_FOUND)
            {
                break;
            }
            ThrowIfFailed(enumResult, "EnumAdapters1");

            DXGI_ADAPTER_DESC1 adapterDesc{};
            ThrowIfFailed(adapter->GetDesc1(&adapterDesc), "Get adapter description");
            if ((adapterDesc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0)
            {
                continue;
            }

            if (SUCCEEDED(D3D12CreateDevice(
                    adapter.Get(),
                    D3D_FEATURE_LEVEL_11_0,
                    IID_PPV_ARGS(&m_Device))))
            {
                m_Adapter = adapter;
                m_AdapterName = AdapterNameFromDescription(adapterDesc);
                return;
            }
        }

        ComPtr<IDXGIAdapter> warpAdapter;
        ThrowIfFailed(m_Factory->EnumWarpAdapter(IID_PPV_ARGS(&warpAdapter)), "Enum WARP adapter");
        ThrowIfFailed(
            D3D12CreateDevice(
                warpAdapter.Get(),
                D3D_FEATURE_LEVEL_11_0,
                IID_PPV_ARGS(&m_Device)),
            "Create WARP D3D12 device");
        ThrowIfFailed(warpAdapter.As(&m_Adapter), "Query WARP IDXGIAdapter1");

        DXGI_ADAPTER_DESC1 adapterDesc{};
        ThrowIfFailed(m_Adapter->GetDesc1(&adapterDesc), "Get WARP adapter description");
        m_AdapterName = AdapterNameFromDescription(adapterDesc);
    }
}
