#pragma once

#include "D3D12CommandQueue.h"
#include "D3D12Helpers.h"
#include "D3D12ShaderVisibleDescriptorAllocator.h"

#include "D3D12RHI.h"
#include "RHIDevice.h"

#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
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
    class D3D12ProgramCache;
    class D3D12PipelineLibrary;

    class D3D12Device final
        : public Ant::RHI::IRHIDevice
        , public IImGuiD3D12Bridge
    {
    public:
        explicit D3D12Device(const Ant::RHI::DeviceDesc& desc);
        ~D3D12Device() noexcept override;

        std::string GetAdapterName() const override;
        std::string GetDriverVersion() const override;
        RHI::ProgramPipelineStats GetProgramPipelineStats() const override;
        bool SupportsSurfaceLighting() const noexcept override { return true; }
        bool SupportsHdrPostProcess() const noexcept override { return true; }
        bool SupportsVirtualRendering() const noexcept override { return true; }
        bool SupportsSceneLightingCaches() const noexcept override { return true; }
        bool SupportsShaderModel6() const noexcept override;
        Ant::RHI::VideoMemoryUsage QueryVideoMemoryUsage() const noexcept override;
        Ant::UniquePtr<Ant::RHI::IRHISwapChain> CreateSwapChain(
            const Ant::RHI::SwapChainDesc& desc) override;
        Ant::UniquePtr<Ant::RHI::IRHICommandList> CreateCommandList() override;
        Ant::UniquePtr<Ant::RHI::IRHIPipeline> CreateComputePipeline(const RHI::ComputePipelineDesc&) override;
        Ant::UniquePtr<Ant::RHI::IRHIPipeline> CreateGraphicsPipeline(const RHI::GraphicsPipelineDesc&) override;
        Ant::UniquePtr<Ant::RHI::IRHIBuffer> CreateBuffer(
            const Ant::RHI::BufferDesc& desc,
            const Ant::RHI::BufferInitialData* initialData = nullptr) override;
        bool SupportsStreamedBufferUploads() const noexcept override { return true; }
        bool UploadStreamedBufferRange(RHI::IRHIBuffer& buffer, std::uint64_t offset,
                                       std::span<const std::byte> bytes, bool wait) override;
        Ant::UniquePtr<Ant::RHI::IRHITexture> CreateTexture(
            const Ant::RHI::TextureDesc& desc,
            const Ant::RHI::TextureInitialData* initialData = nullptr) override;
        Ant::UniquePtr<RHI::IRHIStreamedTextureUpload> BeginStreamedTextureUpload(
            const RHI::TextureDesc& desc, const RHI::TextureInitialData& initialData) override;
        Ant::UniquePtr<Ant::RHI::IRHISampler> CreateSampler(
            const Ant::RHI::SamplerDesc& desc) override;
        std::uint64_t GetAllocationBytes(const RHI::TextureDesc& desc) const noexcept override;
        std::uint64_t GetAllocationBytes(const RHI::BufferDesc& desc) const noexcept override;
        std::uint32_t GetTransientHeapTier() const noexcept override;
        RHI::TransientAllocationInfo GetTransientAllocationInfo(const RHI::TextureDesc&) const noexcept override;
        RHI::TransientAllocationInfo GetTransientAllocationInfo(const RHI::BufferDesc&) const noexcept override;
        Ant::UniquePtr<RHI::IRHITransientHeap> CreateTransientHeap(
            std::uint64_t bytes, std::uint64_t alignment, RHI::TransientHeapClass heapClass) override;
        Ant::UniquePtr<RHI::IRHITexture> CreatePlacedTexture(
            const RHI::TextureDesc&, RHI::IRHITransientHeap&, std::uint64_t offset) override;
        Ant::UniquePtr<RHI::IRHIBuffer> CreatePlacedBuffer(
            const RHI::BufferDesc&, RHI::IRHITransientHeap&, std::uint64_t offset) override;
        Ant::RHI::IRHICommandQueue& GetGraphicsQueue() override;
        [[nodiscard]] bool IsValidationAvailable() const noexcept override;
        [[nodiscard]] Ant::Status CheckValidationErrors() override;
        ID3D12Device* GetNativeDevice() const noexcept;
        D3D12ShaderVisibleDescriptor AllocateShaderResourceDescriptor();
        std::shared_ptr<D3D12ShaderVisibleDescriptorAllocator> GetRendererDescriptorAllocator() const noexcept
        {
            return m_RendererSrvAllocator;
        }
        void FreeShaderResourceDescriptor(D3D12ShaderVisibleDescriptor descriptor);
        [[nodiscard]] bool InitializeImGui(
            void* nativeWindowHandle,
            Ant::RHI::IRHISwapChain& swapChain,
            std::string_view debugUIIniFilename) override;
        void BeginImGuiFrame() override;
        void EndImGuiFrame() override;
        [[nodiscard]] bool DrawImGuiImage(
            const Ant::RHI::IRHIShaderResourceView& view,
            float width,
            float height) override;
        void RenderImGui(Ant::RHI::IRHICommandList& commandList) override;
        [[nodiscard]] bool ProcessImGuiWindowMessage(
            void* nativeWindowHandle,
            std::uint32_t message,
            std::uintptr_t wParam,
            std::intptr_t lParam,
            std::intptr_t& outResult) override;
        void ShutdownImGui() override;

    private:
        static constexpr std::uint32_t RendererSrvDescriptorCount = 4096;
        static constexpr std::uint32_t ImGuiSrvDescriptorCount = 64;

        void EnableDebugLayer(const Ant::RHI::DeviceDesc& desc);
        void ConfigureValidation(const Ant::RHI::DeviceDesc& desc);
        void CreateFactory();
        void CreateDevice();
        void CreateShaderResourceDescriptorAllocators();
        void AllocateImGuiShaderResourceDescriptor(
            D3D12_CPU_DESCRIPTOR_HANDLE* outCpuDescriptor,
            D3D12_GPU_DESCRIPTOR_HANDLE* outGpuDescriptor);
        void FreeImGuiShaderResourceDescriptor(
            D3D12_CPU_DESCRIPTOR_HANDLE cpuDescriptor,
            D3D12_GPU_DESCRIPTOR_HANDLE gpuDescriptor);
        void FreeImGuiImageDescriptors(
            std::vector<D3D12ShaderVisibleDescriptor> descriptors,
            std::uint64_t fenceValue) noexcept;
        void DeferImGuiImageResources(
            std::vector<ComPtr<ID3D12Resource>> resources,
            std::uint64_t fenceValue) noexcept;
        void RetireImGuiShaderResourceDescriptors();

        ComPtr<IDXGIFactory4> m_Factory;
        ComPtr<IDXGIAdapter1> m_Adapter;
        ComPtr<ID3D12Device> m_Device;
        std::shared_ptr<D3D12PipelineLibrary> m_Library;
        Ant::UniquePtr<D3D12ProgramCache> m_Programs;
        ComPtr<ID3D12InfoQueue> m_InfoQueue;
        std::shared_ptr<D3D12CommandQueue> m_GraphicsQueue;
        std::shared_ptr<D3D12ShaderVisibleDescriptorAllocator> m_RendererSrvAllocator =
            std::make_shared<D3D12ShaderVisibleDescriptorAllocator>();
        D3D12ShaderVisibleDescriptorAllocator m_ImGuiSrvAllocator;
        std::unordered_map<std::uint64_t, D3D12ShaderVisibleDescriptor> m_ImGuiAllocatedDescriptors;
        std::vector<D3D12ShaderVisibleDescriptor> m_PendingImGuiImageDescriptors;
        std::vector<ComPtr<ID3D12Resource>> m_PendingImGuiImageResources;
        std::string m_AdapterName = "Unknown D3D12 Adapter";
        void* m_ImGuiContext = nullptr;
        HWND m_ImGuiWindowHandle = nullptr;
        std::string m_ImGuiIniFilename;
        bool m_bDebugLayerEnabled = false;
        bool m_bValidationRequired = false;
        bool m_bImGuiInitialized = false;
        bool m_bImGuiFrameActive = false;
    };
}
