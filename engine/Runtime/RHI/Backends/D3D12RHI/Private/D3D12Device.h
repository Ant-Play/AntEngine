#pragma once

#include "D3D12CommandQueue.h"
#include "D3D12Helpers.h"

#include "D3D12RHI.h"
#include "RHIDevice.h"

#include <array>
#include <memory>
#include <string>
#include <vector>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

namespace Ant::D3D12
{
    class D3D12Device final
        : public Ant::RHI::IRHIDevice
        , public IImGuiD3D12Bridge
    {
    public:
        explicit D3D12Device(const Ant::RHI::DeviceDesc& desc);
        ~D3D12Device() override;

        std::string GetAdapterName() const override;
        std::unique_ptr<Ant::RHI::IRHISwapChain> CreateSwapChain(
            const Ant::RHI::SwapChainDesc& desc) override;
        std::unique_ptr<Ant::RHI::IRHICommandList> CreateCommandList() override;
        std::unique_ptr<Ant::RHI::IRHIBuffer> CreateBuffer(
            const Ant::RHI::BufferDesc& desc,
            const Ant::RHI::BufferInitialData* initialData = nullptr) override;
        std::unique_ptr<Ant::RHI::IRHITexture> CreateTexture(
            const Ant::RHI::TextureDesc& desc) override;
        Ant::RHI::IRHICommandQueue& GetGraphicsQueue() override;
        ID3D12Device* GetNativeDevice() const noexcept;
        void AllocateShaderResourceDescriptor(
            D3D12_CPU_DESCRIPTOR_HANDLE* outCpuDescriptor,
            D3D12_GPU_DESCRIPTOR_HANDLE* outGpuDescriptor);
        void FreeShaderResourceDescriptor(
            D3D12_CPU_DESCRIPTOR_HANDLE cpuDescriptor,
            D3D12_GPU_DESCRIPTOR_HANDLE gpuDescriptor);
        void DeferredFreeShaderResourceDescriptor(
            D3D12_CPU_DESCRIPTOR_HANDLE cpuDescriptor,
            D3D12_GPU_DESCRIPTOR_HANDLE gpuDescriptor,
            std::uint64_t fenceValue);
        [[nodiscard]] bool InitializeImGui(
            void* nativeWindowHandle,
            Ant::RHI::IRHISwapChain& swapChain) override;
        void BeginImGuiFrame() override;
        void EndImGuiFrame() override;
        void RenderImGui(Ant::RHI::IRHICommandList& commandList) override;
        [[nodiscard]] bool ProcessImGuiWindowMessage(
            void* nativeWindowHandle,
            std::uint32_t message,
            std::uintptr_t wParam,
            std::intptr_t lParam,
            std::intptr_t& outResult) override;
        void ShutdownImGui() override;

    private:
        static constexpr std::uint32_t ImGuiSrvDescriptorCount = 32;

        void EnableDebugLayer(const Ant::RHI::DeviceDesc& desc);
        void CreateFactory();
        void CreateDevice();
        void CreateImGuiSrvDescriptorHeap();
        void RetireShaderResourceDescriptors();
        void FreeShaderResourceDescriptorImmediate(
            D3D12_CPU_DESCRIPTOR_HANDLE cpuDescriptor,
            D3D12_GPU_DESCRIPTOR_HANDLE gpuDescriptor);

        struct PendingShaderResourceDescriptor
        {
            D3D12_CPU_DESCRIPTOR_HANDLE m_CpuDescriptor{};
            D3D12_GPU_DESCRIPTOR_HANDLE m_GpuDescriptor{};
            std::uint64_t m_FenceValue = 0;
        };

        ComPtr<IDXGIFactory4> m_Factory;
        ComPtr<IDXGIAdapter1> m_Adapter;
        ComPtr<ID3D12Device> m_Device;
        std::shared_ptr<D3D12CommandQueue> m_GraphicsQueue;
        ComPtr<ID3D12DescriptorHeap> m_ImGuiSrvDescriptorHeap;
        std::array<bool, ImGuiSrvDescriptorCount> m_ImGuiSrvDescriptorUsed{};
        std::vector<PendingShaderResourceDescriptor> m_PendingShaderResourceDescriptors;
        std::uint32_t m_ImGuiSrvDescriptorSize = 0;
        std::string m_AdapterName = "Unknown D3D12 Adapter";
        void* m_ImGuiContext = nullptr;
        HWND m_ImGuiWindowHandle = nullptr;
        bool m_bDebugLayerEnabled = false;
        bool m_bImGuiInitialized = false;
        bool m_bImGuiFrameActive = false;
    };
}
