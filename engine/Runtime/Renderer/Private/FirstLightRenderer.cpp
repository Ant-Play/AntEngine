#include "FirstLightRenderer.h"

#include "Misc/Assert.h"
#include "Logging/Log.h"
#include "DebugUISystem.h"
#include "SceneRenderer.h"
#include "StaticMeshAsset.h"
#include "StaticMeshRenderResource.h"

#if defined(_WIN32)
#include "D3D12RHI.h"
#endif

#include <algorithm>
#include <cmath>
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

        std::uint32_t ToViewportTextureDimension(float value) noexcept
        {
            return std::max(1u, static_cast<std::uint32_t>(std::lround(std::max(value, 1.0f))));
        }

        Ant::RHI::ClearColor EditorViewportClearColor() noexcept
        {
            return Ant::RHI::ClearColor(0.015f, 0.015f, 0.015f, 1.0f);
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

        if (!window.IsValid() ||
            window.GetNativeHandle() == nullptr ||
            window.GetRenderNativeHandle() == nullptr)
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
            swapChainDesc.m_NativeWindowHandle = window.GetRenderNativeHandle();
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
        if (m_Desc.m_DebugUI != nullptr &&
            !m_Desc.m_DebugUI->Initialize(window, *m_Device, *m_SwapChain))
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
        bool bDebugUIFrameActive = false;
        if (m_Desc.m_DebugUI != nullptr)
        {
            m_Desc.m_DebugUI->BeginFrame();
            bDebugUIFrameActive = true;
        }
#endif

        bool bUseEditorViewportTexture = false;
        bool bCanDrawSceneThisFrame = true;
        bool bSubmitFrame = true;
        std::uint32_t viewportWidth = 0;
        std::uint32_t viewportHeight = 0;
#if defined(_WIN32)
        Ant::DebugUI::DebugUIViewportRect debugUIRenderViewport;
        Ant::DebugUI::DebugUIFrameContext debugUIFrameContext;
        if (m_Desc.m_DebugUI != nullptr)
        {
            debugUIFrameContext.m_FrameIndex = m_RenderFrame.GetFrameIndex();
            debugUIFrameContext.m_BackBufferIndex = m_RenderFrame.GetBackBufferIndex();
            debugUIFrameContext.m_AdapterName = m_AdapterName;
            debugUIFrameContext.m_RenderViewport = &debugUIRenderViewport;
            PopulateEditorViewportImage(debugUIFrameContext);
            if (m_SceneRenderer != nullptr)
            {
                debugUIFrameContext.m_SceneStats = &m_SceneRenderer->GetLastRenderStats();
            }

            m_Desc.m_DebugUI->DrawPanels(debugUIFrameContext);
        }

        bUseEditorViewportTexture =
            m_Desc.m_DebugUI != nullptr && debugUIRenderViewport.m_bValid;
        if (bUseEditorViewportTexture)
        {
            viewportWidth = ToViewportTextureDimension(debugUIRenderViewport.m_Width);
            viewportHeight = ToViewportTextureDimension(debugUIRenderViewport.m_Height);
        }
#endif

        if (m_SceneRenderer != nullptr && m_Desc.m_World != nullptr)
        {
            m_SceneRenderer->SetViewportSize(viewportWidth, viewportHeight);
            try
            {
                if (!m_SceneRenderer->SyncWorld(*m_Device, *m_Desc.m_World))
                {
                    ANT_LOG(LogFirstLightRenderer, Error, "Failed to synchronize scene renderer resources");
                    bCanDrawSceneThisFrame = false;
                }
            }
            catch (const std::exception& exception)
            {
                ANT_LOG(LogFirstLightRenderer, Error, "Scene renderer sync failed: {}", exception.what());
                bCanDrawSceneThisFrame = false;
            }

            if (!bCanDrawSceneThisFrame)
            {
#if defined(_WIN32)
                bSubmitFrame = bDebugUIFrameActive;
#else
                bSubmitFrame = false;
#endif
            }
        }

#if defined(_WIN32)
        if (bSubmitFrame && bUseEditorViewportTexture && bCanDrawSceneThisFrame)
        {
            if (!EnsureEditorViewportTexture(viewportWidth, viewportHeight))
            {
                bCanDrawSceneThisFrame = false;
            }
        }
#endif
        if (bSubmitFrame)
        {
            m_CommandList->Begin();
#if defined(_WIN32)
            if (bUseEditorViewportTexture && bCanDrawSceneThisFrame)
            {
                RenderSceneToEditorViewport(viewportWidth, viewportHeight);
            }
#endif
            Ant::RHI::SwapChainRenderPassDesc renderPassDesc;
            renderPassDesc.m_ColorClear = m_Desc.m_ClearColor;
            renderPassDesc.m_DepthAttachment.m_bEnabled = true;
#if defined(_WIN32)
            if (bUseEditorViewportTexture)
            {
                renderPassDesc.m_DepthAttachment.m_bEnabled = false;
            }
#endif
            m_CommandList->BeginSwapChainRenderPass(*m_SwapChain, renderPassDesc);
#if defined(_WIN32)
            if (bCanDrawSceneThisFrame &&
                (m_Desc.m_DebugUI == nullptr || !bUseEditorViewportTexture))
#endif
            {
                m_bSceneDrawnThisFrame = false;
                DrawSceneContentForCurrentPass();
            }
#if defined(_WIN32)
            if (m_Desc.m_DebugUI != nullptr)
            {
                m_Desc.m_DebugUI->Render(*m_CommandList);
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
    }

    void FirstLightRenderer::PopulateEditorViewportImage(
        Ant::DebugUI::DebugUIFrameContext& context) const
    {
        if (m_EditorViewportTexture == nullptr)
        {
            return;
        }

        const Ant::RHI::TextureDesc& textureDesc = m_EditorViewportTexture->GetDesc();
        context.m_RenderViewportImage.m_TextureId =
            m_EditorViewportTexture->GetShaderResourceView().m_Value;
        context.m_RenderViewportImage.m_Width =
            static_cast<float>(textureDesc.m_Width);
        context.m_RenderViewportImage.m_Height =
            static_cast<float>(textureDesc.m_Height);
    }

    bool FirstLightRenderer::EnsureEditorViewportTexture(
        std::uint32_t width,
        std::uint32_t height)
    {
        ANT_CHECK(m_Device != nullptr);

        width = std::max(width, 1u);
        height = std::max(height, 1u);
        if (m_EditorViewportTexture != nullptr &&
            m_EditorViewportTextureWidth == width &&
            m_EditorViewportTextureHeight == height)
        {
            return true;
        }

        if (m_EditorViewportTexture != nullptr)
        {
            m_Device->GetGraphicsQueue().WaitForIdle();
            ResetEditorViewportTexture();
        }

        Ant::RHI::TextureDesc textureDesc;
        textureDesc.m_Width = width;
        textureDesc.m_Height = height;
        textureDesc.m_Format = Ant::RHI::Format::B8G8R8A8Unorm;
        textureDesc.m_Usage =
            Ant::RHI::TextureUsage::RenderTarget | Ant::RHI::TextureUsage::ShaderResource;
        textureDesc.m_ClearColor = EditorViewportClearColor();
        textureDesc.m_DebugName = "AntEditorViewportColor";

        try
        {
            m_EditorViewportTexture = m_Device->CreateTexture(textureDesc);
        }
        catch (const std::exception& exception)
        {
            ANT_LOG(LogFirstLightRenderer, Error, "Failed to create editor viewport texture: {}", exception.what());
            ResetEditorViewportTexture();
            return false;
        }

        m_EditorViewportTextureWidth = width;
        m_EditorViewportTextureHeight = height;
        return true;
    }

    void FirstLightRenderer::ResetEditorViewportTexture()
    {
        m_EditorViewportTexture.reset();
        m_EditorViewportTextureWidth = 0;
        m_EditorViewportTextureHeight = 0;
    }

    void FirstLightRenderer::RenderSceneToEditorViewport(
        std::uint32_t width,
        std::uint32_t height)
    {
        ANT_CHECK(m_CommandList != nullptr);
        ANT_CHECK(m_EditorViewportTexture != nullptr);

        Ant::RHI::TextureRenderPassDesc texturePassDesc;
        texturePassDesc.m_ColorTarget = m_EditorViewportTexture.get();
        texturePassDesc.m_ColorClear = EditorViewportClearColor();
        texturePassDesc.m_DepthAttachment.m_bEnabled = true;
        texturePassDesc.m_Viewport = Ant::RHI::ViewportDesc(
            static_cast<float>(width),
            static_cast<float>(height));

        m_CommandList->BeginTextureRenderPass(texturePassDesc);
        m_bSceneDrawnThisFrame = false;
        m_bRenderingEditorViewportTexture = true;
        DrawSceneContentForCurrentPass();
        m_bRenderingEditorViewportTexture = false;
        m_CommandList->EndTextureRenderPass();
    }

    void FirstLightRenderer::DrawSceneContentForCurrentPass()
    {
        if (m_bSceneDrawnThisFrame)
        {
            return;
        }

#if defined(_WIN32)
        if (m_Desc.m_bDrawLegacyFirstLightTriangle && !m_bRenderingEditorViewportTexture)
        {
            if (Ant::D3D12::IFirstLightD3D12Device* firstLightDevice =
                    Ant::D3D12::GetFirstLightD3D12Device(*m_Device))
            {
                firstLightDevice->DrawFirstLightTriangle(*m_CommandList, *m_SwapChain);
            }
        }
#endif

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

        m_bSceneDrawnThisFrame = true;
    }

    void FirstLightRenderer::Resize(std::uint32_t width, std::uint32_t height)
    {
        if (!m_bInitialized || m_SwapChain == nullptr)
        {
            return;
        }

        m_SwapChain->Resize(width, height);
    }

    bool FirstLightRenderer::HandleRawWindowMessage(
        void* nativeWindowHandle,
        std::uint32_t message,
        std::uintptr_t wParam,
        std::intptr_t lParam,
        std::intptr_t& outResult)
    {
        outResult = 0;
        if (m_Desc.m_DebugUI == nullptr)
        {
            return false;
        }

        return m_Desc.m_DebugUI->HandleRawWindowMessage(
            nativeWindowHandle,
            message,
            wParam,
            lParam,
            outResult);
    }

    void FirstLightRenderer::Shutdown()
    {
        if (m_Device != nullptr)
        {
            m_Device->GetGraphicsQueue().WaitForIdle();
        }

        ResetEditorViewportTexture();
        if (m_Desc.m_DebugUI != nullptr)
        {
            m_Desc.m_DebugUI->Shutdown();
        }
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
