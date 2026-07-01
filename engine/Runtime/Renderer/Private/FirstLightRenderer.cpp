#include "FirstLightRenderer.h"

#include "Misc/Assert.h"
#include "Logging/Log.h"
#include "SceneRenderer.h"
#include "StaticMeshAsset.h"
#include "StaticMeshRenderResource.h"

#if defined(_WIN32)
#include "D3D12RHI.h"
#include <imgui.h>
#endif

#include <exception>
#include <cstdint>
#include <utility>
#include <vector>

ANT_DEFINE_LOG_CATEGORY_STATIC(LogFirstLightRenderer, Log, VeryVerbose);

namespace Ant::Render
{
    namespace
    {
        Ant::Asset::StaticMeshAsset MakeDemoMeshAsset()
        {
            return Ant::Asset::StaticMeshAsset(
                std::vector<Ant::Asset::StaticMeshVertex>{
                    Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(-0.25, -0.82, 0.0) },
                    Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(0.25, -0.82, 0.0) },
                    Ant::Asset::StaticMeshVertex{ Ant::Math::Vector3(0.0, -0.38, 0.0) },
                },
                std::vector<std::uint32_t>{ 2u, 1u, 0u });
        }
    }

    FirstLightRenderer::FirstLightRenderer() = default;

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
                if (desc.m_World == nullptr)
                {
                    m_DemoMeshResource = std::make_unique<Ant::Render::StaticMeshRenderResource>();
                    if (!m_DemoMeshResource->Init(*m_Device, MakeDemoMeshAsset(), "FirstLightDemoMesh"))
                    {
                        ANT_LOG(LogFirstLightRenderer, Error, "Failed to create first-light demo mesh resource");
                        Shutdown();
                        return false;
                    }
                }

                if (desc.m_World != nullptr)
                {
                    m_SceneRenderer = std::make_unique<Ant::Render::SceneRenderer>();
                    if (!m_SceneRenderer->Build(*m_Device, *desc.m_World))
                    {
                        ANT_LOG(LogFirstLightRenderer, Error, "Failed to build scene renderer resources");
                        Shutdown();
                        return false;
                    }

                    ANT_LOG(
                        LogFirstLightRenderer,
                        Display,
                        "Scene renderer built {} static mesh draws",
                        m_SceneRenderer->GetStaticMeshDrawCount());
                }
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

        if (m_SceneRenderer != nullptr && m_Desc.m_World != nullptr)
        {
            try
            {
                if (!m_SceneRenderer->SyncWorld(*m_Device, *m_Desc.m_World))
                {
                    ANT_LOG(LogFirstLightRenderer, Error, "Failed to synchronize scene renderer resources");
                    return;
                }
            }
            catch (const std::exception& exception)
            {
                ANT_LOG(LogFirstLightRenderer, Error, "Scene renderer sync failed: {}", exception.what());
                return;
            }
        }

        m_CommandList->Begin();
        Ant::RHI::SwapChainRenderPassDesc renderPassDesc;
        renderPassDesc.m_ColorClear = m_Desc.m_ClearColor;
        renderPassDesc.m_DepthAttachment.m_bEnabled = true;
        m_CommandList->BeginSwapChainRenderPass(*m_SwapChain, renderPassDesc);
#if defined(_WIN32)
        if (m_Desc.m_bDrawLegacyFirstLightTriangle)
        {
            if (Ant::D3D12::IFirstLightD3D12Device* firstLightDevice =
                    Ant::D3D12::GetFirstLightD3D12Device(*m_Device))
            {
                firstLightDevice->DrawFirstLightTriangle(*m_CommandList, *m_SwapChain);
            }
        }

        if (m_SceneRenderer != nullptr)
        {
            m_SceneRenderer->Draw(*m_CommandList);
        }
        else
        {
            ANT_CHECK(m_DemoMeshResource != nullptr);
            ANT_CHECK(m_DemoMeshResource->IsValid());
            Ant::Render::RenderMesh mesh = m_DemoMeshResource->GetRenderMesh();
            Ant::Render::RenderCamera camera;
            m_CommandList->SetMeshTransformConstants(mesh.ToMeshTransformConstants(camera));
            m_CommandList->DrawMesh(mesh.ToDrawMeshDesc());
        }

        if (imguiBridge != nullptr)
        {
            imguiBridge->RenderImGui(*m_CommandList);
        }
#endif
        m_CommandList->EndSwapChainRenderPass(*m_SwapChain);
        m_CommandList->End();

        Ant::RHI::IRHICommandQueue& graphicsQueue = m_Device->GetGraphicsQueue();
        const std::uint64_t submittedFenceValue = graphicsQueue.Execute(*m_CommandList);
        (void)submittedFenceValue;
        m_SwapChain->Present(m_Desc.m_bEnableVSync);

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
        if (m_SceneRenderer != nullptr)
        {
            m_SceneRenderer->Reset();
        }
        m_SceneRenderer.reset();
        if (m_DemoMeshResource != nullptr)
        {
            m_DemoMeshResource->Reset();
        }
        m_DemoMeshResource.reset();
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
