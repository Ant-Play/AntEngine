#pragma once

#include "D3D12CommandQueue.h"
#include "D3D12Helpers.h"

#include <Ant/D3D12RHI/D3D12RHI.h>
#include <Ant/RHI/RHIDevice.h>

#include <memory>
#include <string>

namespace Ant::D3D12
{
    class D3D12Pipeline;

    class D3D12Device final
        : public Ant::RHI::IRHIDevice
        , public IFirstLightD3D12Device
    {
    public:
        explicit D3D12Device(const Ant::RHI::DeviceDesc& desc);
        ~D3D12Device() override;

        std::string GetAdapterName() const override;
        std::unique_ptr<Ant::RHI::IRHISwapChain> CreateSwapChain(
            const Ant::RHI::SwapChainDesc& desc) override;
        std::unique_ptr<Ant::RHI::IRHICommandList> CreateCommandList() override;
        Ant::RHI::IRHICommandQueue& GetGraphicsQueue() override;
        void DrawFirstLightTriangle(
            Ant::RHI::IRHICommandList& commandList,
            Ant::RHI::IRHISwapChain& swapChain) override;

    private:
        void EnableDebugLayer(const Ant::RHI::DeviceDesc& desc);
        void CreateFactory();
        void CreateDevice();

        ComPtr<IDXGIFactory4> m_Factory;
        ComPtr<IDXGIAdapter1> m_Adapter;
        ComPtr<ID3D12Device> m_Device;
        std::unique_ptr<D3D12CommandQueue> m_GraphicsQueue;
        std::unique_ptr<D3D12Pipeline> m_FirstLightPipeline;
        DXGI_FORMAT m_FirstLightPipelineFormat = DXGI_FORMAT_UNKNOWN;
        std::string m_AdapterName = "Unknown D3D12 Adapter";
        bool m_bDebugLayerEnabled = false;
    };
}
