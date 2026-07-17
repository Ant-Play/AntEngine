#pragma once

#include "RHIFrame.h"
#include "RHIResource.h"
#include "RHISwapChain.h"
#include "Misc/Result.h"
#include "Templates/UniquePtr.h"

#include <string>

namespace Ant::RHI
{
    enum class RHIBackendType
    {
        Default,
        D3D12,
        Null,
    };

    struct DeviceDesc
    {
        RHIBackendType m_Backend = RHIBackendType::Default;
        bool m_bEnableDebugLayer = true;
        bool m_bEnableGpuValidation = false;
        bool m_bRequireValidation = false;
    };

    class IRHICommandList
    {
    public:
        virtual ~IRHICommandList() = default;
        virtual void Begin() = 0;
        virtual void Transition(const ResourceTransitionDesc& desc) = 0;
        virtual void BeginSwapChainRenderPass(
            IRHISwapChain& swapChain,
            const SwapChainRenderPassDesc& desc) = 0;
        virtual void BeginSwapChainRenderPass(
            IRHISwapChain& swapChain,
            const ClearColor& clearColor)
        {
            SwapChainRenderPassDesc desc;
            desc.m_ColorClear = clearColor;
            BeginSwapChainRenderPass(swapChain, desc);
        }
        virtual void EndSwapChainRenderPass(IRHISwapChain& swapChain) = 0;
        virtual void BeginTextureRenderPass(const TextureRenderPassDesc& desc) = 0;
        virtual void EndTextureRenderPass() = 0;
        virtual void SetMeshTransformConstants(const MeshTransformConstants& constants) = 0;
        virtual void SetMeshUniformData(const MeshUniformData& uniformData) = 0;
        virtual void SetMaterialBinding(const MaterialBinding& binding) = 0;
        virtual void DrawMesh(const DrawMeshDesc& desc) = 0;
        virtual void End() = 0;
    };

    class IRHICommandQueue
    {
    public:
        virtual ~IRHICommandQueue() = default;
        virtual std::uint64_t Execute(IRHICommandList& commandList) = 0;
        virtual std::uint64_t GetCompletedFenceValue() const = 0;
        virtual void WaitForIdle() = 0;
    };

    class IRHIDevice
    {
    public:
        virtual ~IRHIDevice() = default;
        virtual std::string GetAdapterName() const = 0;
        virtual Ant::UniquePtr<IRHISwapChain> CreateSwapChain(const SwapChainDesc& desc) = 0;
        virtual Ant::UniquePtr<IRHICommandList> CreateCommandList() = 0;
        virtual Ant::UniquePtr<IRHIBuffer> CreateBuffer(
            const BufferDesc& desc,
            const BufferInitialData* initialData = nullptr) = 0;
        virtual Ant::UniquePtr<IRHITexture> CreateTexture(
            const TextureDesc& desc,
            const TextureInitialData* initialData = nullptr) = 0;
        virtual Ant::UniquePtr<IRHISampler> CreateSampler(const SamplerDesc& desc) = 0;
        virtual IRHICommandQueue& GetGraphicsQueue() = 0;
        [[nodiscard]] virtual bool IsValidationAvailable() const noexcept { return false; }
        [[nodiscard]] virtual Ant::Status CheckValidationErrors()
        {
            return Ant::Status::Success();
        }
    };
}
