#include "FirstLightRenderer.h"

#include "Misc/Assert.h"
#include "Logging/Log.h"

#if defined(_WIN32)
#include "D3D12RHI.h"
#include <imgui.h>
#endif

#include <exception>
#include <cstdint>
#include <iterator>
#include <utility>

ANT_DEFINE_LOG_CATEGORY_STATIC(LogFirstLightRenderer, Log, VeryVerbose);

namespace Ant::Render
{
    namespace
    {
        struct DemoMeshVertex
        {
            float m_Position[3];
        };

        constexpr DemoMeshVertex DemoMeshVertices[] = {
            DemoMeshVertex{{-0.25f, -0.82f, 0.0f}},
            DemoMeshVertex{{0.25f, -0.82f, 0.0f}},
            DemoMeshVertex{{0.0f, -0.38f, 0.0f}},
        };

        constexpr std::uint32_t DemoMeshIndices[] = {2u, 1u, 0u};
    }

    FirstLightRenderer::~FirstLightRenderer()
    {
        Shutdown();
    }

    bool FirstLightRenderer::Init(
        Ant::Application::IWindow& window,
        const FirstLightRendererDesc& desc)
    {
        Shutdown();

        if (!window.IsValid() || window.GetNativeHandle() == nullptr)
        {
            ANT_LOG(LogFirstLightRenderer, Error, "Cannot initialize renderer without a valid native window");
            return false;
        }

        m_Desc = desc;

        Ant::RHI::DeviceDesc deviceDesc;
        deviceDesc.m_bEnableDebugLayer = desc.m_bEnableDebugLayer;

        bool bDeviceCreated = TryCreateDevice(deviceDesc);
        if (!bDeviceCreated && desc.m_bEnableDebugLayer)
        {
            ANT_LOG(
                LogFirstLightRenderer,
                Warning,
                "Retrying D3D12 device creation without debug layer");
            deviceDesc.m_bEnableDebugLayer = false;
            bDeviceCreated = TryCreateDevice(deviceDesc);
        }

        if (!bDeviceCreated || m_Device == nullptr)
        {
            return false;
        }

        {
            Ant::RHI::SwapChainDesc swapChainDesc;
            swapChainDesc.m_NativeWindowHandle = window.GetNativeHandle();
            swapChainDesc.m_Width = window.GetWidth();
            swapChainDesc.m_Height = window.GetHeight();
            swapChainDesc.m_Format = Ant::RHI::Format::B8G8R8A8Unorm;
            swapChainDesc.m_bEnableVSync = desc.m_bEnableVSync;

            try
            {
                m_SwapChain = m_Device->CreateSwapChain(swapChainDesc);
                m_CommandList = m_Device->CreateCommandList();
                const Ant::RHI::BufferInitialData vertexInitialData{
                    .m_Data = DemoMeshVertices,
                    .m_SizeInBytes = sizeof(DemoMeshVertices),
                };
                m_DemoVertexBuffer = m_Device->CreateBuffer(
                    Ant::RHI::BufferDesc{
                        .m_SizeInBytes = sizeof(DemoMeshVertices),
                        .m_Usage = Ant::RHI::BufferUsage::Vertex,
                        .m_DebugName = "FirstLightDemoMeshVertices",
                    },
                    &vertexInitialData);

                const Ant::RHI::BufferInitialData indexInitialData{
                    .m_Data = DemoMeshIndices,
                    .m_SizeInBytes = sizeof(DemoMeshIndices),
                };
                m_DemoIndexBuffer = m_Device->CreateBuffer(
                    Ant::RHI::BufferDesc{
                        .m_SizeInBytes = sizeof(DemoMeshIndices),
                        .m_Usage = Ant::RHI::BufferUsage::Index,
                        .m_DebugName = "FirstLightDemoMeshIndices",
                    },
                    &indexInitialData);

                m_DemoMesh = Ant::Render::RenderMesh{
                    .m_VertexBuffer = m_DemoVertexBuffer.get(),
                    .m_IndexBuffer = m_DemoIndexBuffer.get(),
                    .m_VertexStrideInBytes = sizeof(DemoMeshVertex),
                    .m_VertexCount = static_cast<std::uint32_t>(std::size(DemoMeshVertices)),
                    .m_IndexFormat = Ant::RHI::IndexFormat::Uint32,
                    .m_IndexCount = static_cast<std::uint32_t>(std::size(DemoMeshIndices)),
                };
            }
            catch (const std::exception& exception)
            {
                ANT_LOG(LogFirstLightRenderer, Error, "Failed to initialize swap chain: {}", exception.what());
                Shutdown();
                return false;
            }
        }

        m_AdapterName = m_Device->GetAdapterName();
        if (!InitImGui(window.GetNativeHandle()))
        {
            Shutdown();
            return false;
        }

        m_bInitialized = true;

        ANT_LOG(LogFirstLightRenderer, Display, "D3D12 adapter: {}", m_AdapterName);
        return true;
    }

    void FirstLightRenderer::RenderFrame()
    {
        ANT_CHECK(m_bInitialized);
        ANT_CHECK(m_Device != nullptr);
        ANT_CHECK(m_SwapChain != nullptr);
        ANT_CHECK(m_CommandList != nullptr);

#if defined(_WIN32)
        Ant::D3D12::IImGuiD3D12Bridge* imguiBridge = nullptr;
        if (m_bImGuiInitialized)
        {
            imguiBridge = Ant::D3D12::GetImGuiD3D12Bridge(*m_Device);
            if (imguiBridge != nullptr)
            {
                imguiBridge->BeginImGuiFrame();
                DrawImGuiOverlay();
            }
        }
#endif

        m_CommandList->Begin();
        m_CommandList->BeginSwapChainRenderPass(*m_SwapChain, m_Desc.m_ClearColor);
#if defined(_WIN32)
        if (m_Desc.m_bDrawLegacyFirstLightTriangle)
        {
            if (Ant::D3D12::IFirstLightD3D12Device* firstLightDevice =
                    Ant::D3D12::GetFirstLightD3D12Device(*m_Device))
            {
                firstLightDevice->DrawFirstLightTriangle(*m_CommandList, *m_SwapChain);
            }
        }

        ANT_CHECK(m_DemoMesh.IsValid());
        m_CommandList->DrawMesh(m_DemoMesh.ToDrawMeshDesc());

        if (imguiBridge != nullptr)
        {
            imguiBridge->RenderImGui(*m_CommandList);
        }
#endif
        m_CommandList->EndSwapChainRenderPass(*m_SwapChain);
        m_CommandList->End();

        Ant::RHI::IRHICommandQueue& graphicsQueue = m_Device->GetGraphicsQueue();
        graphicsQueue.Execute(*m_CommandList);
        m_SwapChain->Present(m_Desc.m_bEnableVSync);
        graphicsQueue.WaitForIdle();

        m_RenderFrame.Advance(m_SwapChain->GetCurrentBackBufferIndex());
        ANT_LOG(LogFirstLightRenderer, Display, "Rendered first-light frame");
    }

    bool FirstLightRenderer::HandleRawWindowMessage(
        void* nativeWindowHandle,
        std::uint32_t message,
        std::uintptr_t wParam,
        std::intptr_t lParam,
        std::intptr_t& outResult)
    {
        outResult = 0;
#if defined(_WIN32)
        if (!m_bImGuiInitialized || m_Device == nullptr)
        {
            return false;
        }

        Ant::D3D12::IImGuiD3D12Bridge* imguiBridge =
            Ant::D3D12::GetImGuiD3D12Bridge(*m_Device);
        return imguiBridge != nullptr &&
            imguiBridge->ProcessImGuiWindowMessage(
                nativeWindowHandle,
                message,
                wParam,
                lParam,
                outResult);
#else
        (void)nativeWindowHandle;
        (void)message;
        (void)wParam;
        (void)lParam;
        (void)outResult;
        return false;
#endif
    }

    void FirstLightRenderer::Shutdown()
    {
        if (m_Device != nullptr)
        {
            m_Device->GetGraphicsQueue().WaitForIdle();
        }

        ShutdownImGui();
        m_DemoMesh = {};
        m_DemoIndexBuffer.reset();
        m_DemoVertexBuffer.reset();
        m_CommandList.reset();
        m_SwapChain.reset();
        m_Device.reset();
        m_AdapterName.clear();
        m_bInitialized = false;
    }

    const std::string& FirstLightRenderer::GetAdapterName() const noexcept
    {
        return m_AdapterName;
    }

    bool FirstLightRenderer::InitImGui(void* nativeWindowHandle)
    {
#if defined(_WIN32)
        if (m_Device == nullptr || m_SwapChain == nullptr)
        {
            return false;
        }

        Ant::D3D12::IImGuiD3D12Bridge* imguiBridge =
            Ant::D3D12::GetImGuiD3D12Bridge(*m_Device);
        if (imguiBridge == nullptr)
        {
            ANT_LOG(LogFirstLightRenderer, Error, "D3D12 backend does not provide an ImGui bridge");
            return false;
        }

        try
        {
            if (!imguiBridge->InitializeImGui(nativeWindowHandle, *m_SwapChain))
            {
                ANT_LOG(LogFirstLightRenderer, Error, "Failed to initialize ImGui overlay");
                return false;
            }
        }
        catch (const std::exception& exception)
        {
            ANT_LOG(LogFirstLightRenderer, Error, "Failed to initialize ImGui overlay: {}", exception.what());
            return false;
        }

        m_bImGuiInitialized = true;
        ANT_LOG(LogFirstLightRenderer, Display, "ImGui overlay initialized");
        return true;
#else
        (void)nativeWindowHandle;
        return false;
#endif
    }

    void FirstLightRenderer::DrawImGuiOverlay()
    {
#if defined(_WIN32)
        ImGui::SetNextWindowPos(ImVec2(16.0f, 16.0f), ImGuiCond_Always);
        ImGui::SetNextWindowBgAlpha(0.78f);

        constexpr ImGuiWindowFlags overlayFlags =
            ImGuiWindowFlags_NoDecoration |
            ImGuiWindowFlags_AlwaysAutoResize |
            ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoFocusOnAppearing |
            ImGuiWindowFlags_NoNav;

        if (ImGui::Begin("AntEngine First Light", nullptr, overlayFlags))
        {
            ImGui::TextUnformatted("AntEngine First Light");
            ImGui::Separator();
            ImGui::Text("Frame: %llu", static_cast<unsigned long long>(m_RenderFrame.GetFrameIndex()));
            ImGui::Text("Back buffer: %u", m_RenderFrame.GetBackBufferIndex());
            ImGui::Text("Adapter: %s", m_AdapterName.c_str());
        }
        ImGui::End();
#endif
    }

    void FirstLightRenderer::ShutdownImGui()
    {
#if defined(_WIN32)
        if (!m_bImGuiInitialized || m_Device == nullptr)
        {
            return;
        }

        if (Ant::D3D12::IImGuiD3D12Bridge* imguiBridge =
                Ant::D3D12::GetImGuiD3D12Bridge(*m_Device))
        {
            imguiBridge->ShutdownImGui();
        }

        m_bImGuiInitialized = false;
#endif
    }

    bool FirstLightRenderer::TryCreateDevice(const Ant::RHI::DeviceDesc& deviceDesc)
    {
#if defined(_WIN32)
        try
        {
            m_Device = Ant::D3D12::CreateD3D12Device(deviceDesc);
            return true;
        }
        catch (const std::exception& exception)
        {
            ANT_LOG(LogFirstLightRenderer, Error, "Failed to create D3D12 device: {}", exception.what());
            m_Device.reset();
            return false;
        }
#else
        (void)deviceDesc;
        ANT_LOG(LogFirstLightRenderer, Error, "FirstLightRenderer currently requires Windows D3D12");
        return false;
#endif
    }
}
