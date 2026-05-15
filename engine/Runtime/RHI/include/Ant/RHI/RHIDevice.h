#pragma once

#include <Ant/RHI/RHIFrame.h>
#include <Ant/RHI/RHISwapChain.h>

#include <memory>
#include <string>

namespace Ant::RHI
{
    struct DeviceDesc
    {
        bool m_bEnableDebugLayer = true;
        bool m_bEnableGpuValidation = false;
    };

    class IRHICommandList
    {
    public:
        virtual ~IRHICommandList() = default;
        virtual void Begin() = 0;
        virtual void BeginSwapChainRenderPass(
            IRHISwapChain& swapChain,
            const ClearColor& clearColor) = 0;
        virtual void EndSwapChainRenderPass(IRHISwapChain& swapChain) = 0;
        virtual void End() = 0;
    };

    class IRHICommandQueue
    {
    public:
        virtual ~IRHICommandQueue() = default;
        virtual void Execute(IRHICommandList& commandList) = 0;
        virtual void WaitForIdle() = 0;
    };

    class IRHIDevice
    {
    public:
        virtual ~IRHIDevice() = default;
        virtual std::string GetAdapterName() const = 0;
        virtual std::unique_ptr<IRHISwapChain> CreateSwapChain(const SwapChainDesc& desc) = 0;
        virtual std::unique_ptr<IRHICommandList> CreateCommandList() = 0;
        virtual IRHICommandQueue& GetGraphicsQueue() = 0;
    };
}
