#include "D3D12Device.h"

#include "D3D12Buffer.h"
#include "D3D12Pipeline.h"
#include "D3D12SwapChain.h"

#include <imgui.h>
#include <imgui_impl_dx12.h>
#include <imgui_impl_win32.h>

#include <Windows.h>

#include <stdexcept>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace Ant::D3D12
{
    D3D12Device::D3D12Device(const Ant::RHI::DeviceDesc& desc)
    {
        EnableDebugLayer(desc);
        CreateFactory();
        CreateDevice();
        m_GraphicsQueue = std::make_shared<D3D12CommandQueue>(m_Device.Get());
        CreateImGuiSrvDescriptorHeap();
    }

    D3D12Device::~D3D12Device()
    {
        if (m_GraphicsQueue)
        {
            m_GraphicsQueue->WaitForIdle();
        }
        ShutdownImGui();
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
            m_GraphicsQueue,
            desc);
    }

    std::unique_ptr<Ant::RHI::IRHICommandList> D3D12Device::CreateCommandList()
    {
        return std::make_unique<D3D12CommandList>(m_Device.Get(), m_GraphicsQueue);
    }

    std::unique_ptr<Ant::RHI::IRHIBuffer> D3D12Device::CreateBuffer(
        const Ant::RHI::BufferDesc& desc,
        const Ant::RHI::BufferInitialData* initialData)
    {
        return std::make_unique<D3D12Buffer>(
            m_Device.Get(),
            m_GraphicsQueue,
            desc,
            initialData);
    }

    Ant::RHI::IRHICommandQueue& D3D12Device::GetGraphicsQueue()
    {
        return *m_GraphicsQueue;
    }

    ID3D12Device* D3D12Device::GetNativeDevice() const noexcept
    {
        return m_Device.Get();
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

    bool D3D12Device::InitializeImGui(
        void* nativeWindowHandle,
        Ant::RHI::IRHISwapChain& swapChain)
    {
        if (m_bImGuiInitialized)
        {
            return true;
        }

        if (nativeWindowHandle == nullptr)
        {
            throw std::runtime_error("D3D12 ImGui bridge requires a native window handle");
        }

        D3D12SwapChain* d3d12SwapChain = dynamic_cast<D3D12SwapChain*>(&swapChain);
        if (d3d12SwapChain == nullptr)
        {
            throw std::runtime_error("D3D12 ImGui bridge received a non-D3D12 swap chain");
        }

        IMGUI_CHECKVERSION();
        ImGuiContext* context = ImGui::CreateContext();
        m_ImGuiContext = context;
        ImGui::SetCurrentContext(context);

        ImGuiIO& io = ImGui::GetIO();
        io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
        io.IniFilename = nullptr;
        ImGui::StyleColorsDark();

        if (!ImGui_ImplWin32_Init(nativeWindowHandle))
        {
            ImGui::DestroyContext(context);
            m_ImGuiContext = nullptr;
            return false;
        }

        ImGui_ImplDX12_InitInfo initInfo;
        initInfo.Device = m_Device.Get();
        initInfo.CommandQueue = m_GraphicsQueue->GetNativeQueue();
        initInfo.NumFramesInFlight = static_cast<int>(d3d12SwapChain->GetBackBufferCount());
        initInfo.RTVFormat = d3d12SwapChain->GetFormat();
        initInfo.DSVFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;
        initInfo.UserData = this;
        initInfo.SrvDescriptorHeap = m_ImGuiSrvDescriptorHeap.Get();
        initInfo.SrvDescriptorAllocFn = [](ImGui_ImplDX12_InitInfo* info,
                                           D3D12_CPU_DESCRIPTOR_HANDLE* outCpuDescriptor,
                                           D3D12_GPU_DESCRIPTOR_HANDLE* outGpuDescriptor)
        {
            static_cast<D3D12Device*>(info->UserData)->AllocateImGuiSrvDescriptor(
                outCpuDescriptor,
                outGpuDescriptor);
        };
        initInfo.SrvDescriptorFreeFn = [](ImGui_ImplDX12_InitInfo* info,
                                          D3D12_CPU_DESCRIPTOR_HANDLE cpuDescriptor,
                                          D3D12_GPU_DESCRIPTOR_HANDLE gpuDescriptor)
        {
            static_cast<D3D12Device*>(info->UserData)->FreeImGuiSrvDescriptor(
                cpuDescriptor,
                gpuDescriptor);
        };

        if (!ImGui_ImplDX12_Init(&initInfo))
        {
            ImGui_ImplWin32_Shutdown();
            ImGui::DestroyContext(context);
            m_ImGuiContext = nullptr;
            return false;
        }

        m_bImGuiInitialized = true;
        return true;
    }

    void D3D12Device::BeginImGuiFrame()
    {
        if (!m_bImGuiInitialized)
        {
            return;
        }

        ImGui::SetCurrentContext(static_cast<ImGuiContext*>(m_ImGuiContext));
        ImGui_ImplDX12_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
    }

    void D3D12Device::RenderImGui(Ant::RHI::IRHICommandList& commandList)
    {
        if (!m_bImGuiInitialized)
        {
            return;
        }

        D3D12CommandList* d3d12CommandList = dynamic_cast<D3D12CommandList*>(&commandList);
        if (d3d12CommandList == nullptr)
        {
            throw std::runtime_error("D3D12 ImGui bridge received a non-D3D12 command list");
        }

        ImGui::SetCurrentContext(static_cast<ImGuiContext*>(m_ImGuiContext));
        ImGui::Render();

        ID3D12DescriptorHeap* descriptorHeaps[] = {m_ImGuiSrvDescriptorHeap.Get()};
        ID3D12GraphicsCommandList* nativeCommandList = d3d12CommandList->GetNativeCommandList();
        nativeCommandList->SetDescriptorHeaps(1, descriptorHeaps);
        ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(), nativeCommandList);
    }

    bool D3D12Device::ProcessImGuiWindowMessage(
        void* nativeWindowHandle,
        std::uint32_t message,
        std::uintptr_t wParam,
        std::intptr_t lParam,
        std::intptr_t& outResult)
    {
        outResult = 0;
        if (!m_bImGuiInitialized || m_ImGuiContext == nullptr || nativeWindowHandle == nullptr)
        {
            return false;
        }

        ImGui::SetCurrentContext(static_cast<ImGuiContext*>(m_ImGuiContext));
        const LRESULT result = ImGui_ImplWin32_WndProcHandler(
            static_cast<HWND>(nativeWindowHandle),
            static_cast<UINT>(message),
            static_cast<WPARAM>(wParam),
            static_cast<LPARAM>(lParam));
        outResult = static_cast<std::intptr_t>(result);
        return result != 0;
    }

    void D3D12Device::ShutdownImGui()
    {
        if (m_ImGuiContext == nullptr)
        {
            return;
        }

        ImGui::SetCurrentContext(static_cast<ImGuiContext*>(m_ImGuiContext));
        if (m_bImGuiInitialized)
        {
            ImGui_ImplDX12_Shutdown();
            ImGui_ImplWin32_Shutdown();
        }

        ImGui::DestroyContext(static_cast<ImGuiContext*>(m_ImGuiContext));
        m_ImGuiContext = nullptr;
        m_ImGuiSrvDescriptorUsed.fill(false);
        m_bImGuiInitialized = false;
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

    void D3D12Device::CreateImGuiSrvDescriptorHeap()
    {
        D3D12_DESCRIPTOR_HEAP_DESC heapDesc{};
        heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        heapDesc.NumDescriptors = ImGuiSrvDescriptorCount;
        heapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        ThrowIfFailed(
            m_Device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&m_ImGuiSrvDescriptorHeap)),
            "Create ImGui SRV descriptor heap");

        m_ImGuiSrvDescriptorSize =
            m_Device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    }

    void D3D12Device::AllocateImGuiSrvDescriptor(
        D3D12_CPU_DESCRIPTOR_HANDLE* outCpuDescriptor,
        D3D12_GPU_DESCRIPTOR_HANDLE* outGpuDescriptor)
    {
        for (std::uint32_t index = 0; index < ImGuiSrvDescriptorCount; ++index)
        {
            if (m_ImGuiSrvDescriptorUsed[index])
            {
                continue;
            }

            m_ImGuiSrvDescriptorUsed[index] = true;
            *outCpuDescriptor = m_ImGuiSrvDescriptorHeap->GetCPUDescriptorHandleForHeapStart();
            outCpuDescriptor->ptr += static_cast<SIZE_T>(index) * m_ImGuiSrvDescriptorSize;
            *outGpuDescriptor = m_ImGuiSrvDescriptorHeap->GetGPUDescriptorHandleForHeapStart();
            outGpuDescriptor->ptr += static_cast<UINT64>(index) * m_ImGuiSrvDescriptorSize;
            return;
        }

        throw std::runtime_error("D3D12 ImGui SRV descriptor heap exhausted");
    }

    void D3D12Device::FreeImGuiSrvDescriptor(
        D3D12_CPU_DESCRIPTOR_HANDLE cpuDescriptor,
        D3D12_GPU_DESCRIPTOR_HANDLE gpuDescriptor)
    {
        const D3D12_CPU_DESCRIPTOR_HANDLE firstCpuDescriptor =
            m_ImGuiSrvDescriptorHeap->GetCPUDescriptorHandleForHeapStart();
        const D3D12_GPU_DESCRIPTOR_HANDLE firstGpuDescriptor =
            m_ImGuiSrvDescriptorHeap->GetGPUDescriptorHandleForHeapStart();
        if (cpuDescriptor.ptr < firstCpuDescriptor.ptr || gpuDescriptor.ptr < firstGpuDescriptor.ptr)
        {
            throw std::runtime_error("D3D12 ImGui bridge attempted to free an invalid SRV descriptor");
        }

        const SIZE_T cpuOffset = cpuDescriptor.ptr - firstCpuDescriptor.ptr;
        const UINT64 gpuOffset = gpuDescriptor.ptr - firstGpuDescriptor.ptr;
        if ((cpuOffset % m_ImGuiSrvDescriptorSize) != 0 ||
            (gpuOffset % m_ImGuiSrvDescriptorSize) != 0)
        {
            throw std::runtime_error("D3D12 ImGui bridge attempted to free an unaligned SRV descriptor");
        }

        const std::uint32_t cpuIndex = static_cast<std::uint32_t>(cpuOffset / m_ImGuiSrvDescriptorSize);
        const std::uint32_t gpuIndex = static_cast<std::uint32_t>(gpuOffset / m_ImGuiSrvDescriptorSize);
        if (cpuIndex >= ImGuiSrvDescriptorCount ||
            gpuIndex >= ImGuiSrvDescriptorCount ||
            cpuIndex != gpuIndex ||
            !m_ImGuiSrvDescriptorUsed[cpuIndex])
        {
            throw std::runtime_error("D3D12 ImGui bridge attempted to free an unused SRV descriptor");
        }

        m_ImGuiSrvDescriptorUsed[cpuIndex] = false;
    }
}
