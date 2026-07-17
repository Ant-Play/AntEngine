#include "FirstLightRenderer.h"

#include "Misc/Assert.h"
#include "Logging/Log.h"
#include "DebugUISystem.h"
#include "RHIBackend.h"
#include "RenderGraphBuilder.h"
#include "SceneRenderer.h"
#include "StaticMeshAsset.h"
#include "StaticMeshRenderResource.h"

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

    void FirstLightRenderSurfaceState::RequestResize(
        std::uint32_t width,
        std::uint32_t height) noexcept
    {
        m_PendingWidth = width;
        m_PendingHeight = height;
        m_bHasPendingResize = true;
        m_bSuspended = width == 0 || height == 0;
    }

    bool FirstLightRenderSurfaceState::PrepareFrame(Ant::RHI::IRHISwapChain& swapChain)
    {
        if (m_bSuspended)
        {
            ++m_SuspendedFrameCount;
            return false;
        }

        if (m_bHasPendingResize)
        {
            swapChain.Resize(m_PendingWidth, m_PendingHeight);
            m_bHasPendingResize = false;
            ++m_AppliedResizeCount;
        }
        return true;
    }

    bool FirstLightRenderSurfaceState::IsSuspended() const noexcept
    {
        return m_bSuspended;
    }

    std::uint64_t FirstLightRenderSurfaceState::GetSuspendedFrameCount() const noexcept
    {
        return m_SuspendedFrameCount;
    }

    std::uint64_t FirstLightRenderSurfaceState::GetAppliedResizeCount() const noexcept
    {
        return m_AppliedResizeCount;
    }

    void FirstLightRenderSurfaceState::Reset() noexcept
    {
        m_PendingWidth = 0;
        m_PendingHeight = 0;
        m_bHasPendingResize = false;
        m_bSuspended = false;
        m_SuspendedFrameCount = 0;
        m_AppliedResizeCount = 0;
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
        deviceDesc.m_Backend = desc.m_Backend;
        deviceDesc.m_bEnableDebugLayer = desc.m_bEnableDebugLayer;

        bool bDeviceCreated = TryCreateDevice(deviceDesc);
        if (!bDeviceCreated && desc.m_bEnableDebugLayer)
        {
            ANT_LOG(
                LogFirstLightRenderer,
                Warning,
                "Retrying RHI device creation without debug layer");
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
            swapChainDesc.m_Width = std::max(window.GetWidth(), 1u);
            swapChainDesc.m_Height = std::max(window.GetHeight(), 1u);
            swapChainDesc.m_Format = Ant::RHI::Format::B8G8R8A8Unorm;
            swapChainDesc.m_bEnableVSync = desc.m_bEnableVSync;

            try
            {
                m_SwapChain = m_Device->CreateSwapChain(swapChainDesc);
                m_CommandList = m_Device->CreateCommandList();
                if (desc.m_World == nullptr)
                {
                    m_DemoMeshResource = Ant::MakeUnique<Ant::Render::StaticMeshRenderResource>();
                    if (!m_DemoMeshResource->Init(*m_Device, MakeDemoMeshAsset(), "FirstLightDemoMesh"))
                    {
                        ANT_LOG(LogFirstLightRenderer, Error, "Failed to create first-light demo mesh resource");
                        Shutdown();
                        return false;
                    }
                }

                if (desc.m_World != nullptr)
                {
                    m_SceneRenderer = Ant::MakeUnique<Ant::Render::SceneRenderer>();
                    m_SceneRenderer->SetAssetManager(desc.m_AssetManager);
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
            !m_Desc.m_DebugUI->Initialize(
                window,
                *m_Device,
                *m_SwapChain,
                m_Desc.m_DebugUIIniFilename))
        {
            Shutdown();
            return false;
        }

        m_bInitialized = true;
        if (window.GetWidth() == 0 || window.GetHeight() == 0)
        {
            m_RenderSurface.RequestResize(window.GetWidth(), window.GetHeight());
        }

        ANT_LOG(LogFirstLightRenderer, Display, "RHI adapter: {}", m_AdapterName);
        return true;
    }

    void FirstLightRenderer::RenderFrame()
    {
        ANT_CHECK(m_bInitialized);
        ANT_CHECK(m_Device != nullptr);
        ANT_CHECK(m_SwapChain != nullptr);
        ANT_CHECK(m_CommandList != nullptr);

        if (!m_RenderSurface.PrepareFrame(*m_SwapChain))
        {
            return;
        }

#if defined(_WIN32)
        bool bDebugUIFrameActive = false;
        struct DebugUIFrameScopeGuard
        {
            Ant::DebugUI::DebugUISystem* m_System = nullptr;
            bool* m_bActive = nullptr;

            ~DebugUIFrameScopeGuard()
            {
                if (m_System == nullptr || m_bActive == nullptr || !*m_bActive)
                {
                    return;
                }

                try
                {
                    m_System->EndFrame();
                }
                catch (...)
                {
                }
                *m_bActive = false;
            }

            void Dismiss() noexcept
            {
                if (m_bActive != nullptr)
                {
                    *m_bActive = false;
                }
            }
        };
        DebugUIFrameScopeGuard debugUIFrameGuard{
            .m_System = m_Desc.m_DebugUI,
            .m_bActive = &bDebugUIFrameActive,
        };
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
            Ant::Render::RenderGraphBuilder graph("FirstLightFrame");
            const Ant::Render::RenderGraphSwapChainHandle swapChainTarget =
                graph.ImportSwapChain(Ant::Render::RenderGraphSwapChainImportDesc{
                    .m_Name = "SwapChainBackBuffer",
                    .m_SwapChain = m_SwapChain.get(),
                });

#if defined(_WIN32)
            Ant::Render::RenderGraphTextureHandle editorViewportTarget;
            if (bUseEditorViewportTexture &&
                bCanDrawSceneThisFrame &&
                m_EditorViewportTexture != nullptr)
            {
                editorViewportTarget =
                    graph.ImportTexture(Ant::Render::RenderGraphTextureImportDesc{
                        .m_Name = "EditorViewportColor",
                        .m_Texture = m_EditorViewportTexture.get(),
                        .m_InitialAccess = m_EditorViewportTexture->GetCurrentAccess(),
                        .m_FinalAccess = Ant::RHI::ResourceAccess::ShaderResource,
                    });

                if (m_SceneRenderer != nullptr)
                {
                    SceneBasePassGraphDesc scenePassDesc;
                    scenePassDesc.m_ColorTarget = editorViewportTarget;
                    scenePassDesc.m_ClearColor = EditorViewportClearColor();
                    scenePassDesc.m_DepthAttachment.m_bEnabled = true;
                    scenePassDesc.m_Viewport = Ant::RHI::ViewportDesc(
                        static_cast<float>(viewportWidth),
                        static_cast<float>(viewportHeight));
                    scenePassDesc.m_DebugName = "EditorSceneBasePass";
                    m_SceneRenderer->AddBasePass(graph, scenePassDesc);
                }
                else
                {
                    Ant::Render::RenderGraphRasterPassDesc scenePassDesc;
                    scenePassDesc.m_Name = "EditorDemoBasePass";
                    scenePassDesc.m_ColorTarget = editorViewportTarget;
                    scenePassDesc.m_ColorClear = EditorViewportClearColor();
                    scenePassDesc.m_DepthAttachment.m_bEnabled = true;
                    scenePassDesc.m_Viewport = Ant::RHI::ViewportDesc(
                        static_cast<float>(viewportWidth),
                        static_cast<float>(viewportHeight));
                    graph.AddRasterPass(
                        std::move(scenePassDesc),
                        [this](Ant::RHI::IRHICommandList&)
                        {
                            m_bSceneDrawnThisFrame = false;
                            DrawSceneContentForCurrentPass();
                        });
                }
            }
#endif

            Ant::Render::RenderGraphRasterPassDesc swapChainPassDesc;
            swapChainPassDesc.m_Name = "SwapChainFramePass";
            swapChainPassDesc.m_SwapChainTarget = swapChainTarget;
            swapChainPassDesc.m_ColorClear = m_Desc.m_ClearColor;
            swapChainPassDesc.m_DepthAttachment.m_bEnabled = true;
#if defined(_WIN32)
            if (bUseEditorViewportTexture)
            {
                swapChainPassDesc.m_DepthAttachment.m_bEnabled = false;
                if (editorViewportTarget.IsValid())
                {
                    swapChainPassDesc.m_ReadTextures.push_back(editorViewportTarget);
                }
            }
#endif
            graph.AddRasterPass(
                std::move(swapChainPassDesc),
                [this, bCanDrawSceneThisFrame
#if defined(_WIN32)
                 , bUseEditorViewportTexture
                 , &debugUIFrameGuard
#endif
                ](Ant::RHI::IRHICommandList&)
                {
#if defined(_WIN32)
                    if (bCanDrawSceneThisFrame &&
                        (m_Desc.m_DebugUI == nullptr || !bUseEditorViewportTexture))
#else
                    if (bCanDrawSceneThisFrame)
#endif
                    {
                        m_bSceneDrawnThisFrame = false;
                        DrawSceneContentForCurrentPass();
                    }
#if defined(_WIN32)
                    if (m_Desc.m_DebugUI != nullptr)
                    {
                        m_Desc.m_DebugUI->Render(*m_CommandList);
                        debugUIFrameGuard.Dismiss();
                    }
#endif
                });
            graph.Execute(*m_CommandList);
            m_CommandList->End();

            Ant::RHI::IRHICommandQueue& graphicsQueue = m_Device->GetGraphicsQueue();
            const std::uint64_t submittedFenceValue = graphicsQueue.Execute(*m_CommandList);
            (void)submittedFenceValue;
            m_SwapChain->Present(m_Desc.m_bEnableVSync);

            m_RenderFrame.Advance(m_SwapChain->GetCurrentBackBufferIndex());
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
        context.m_RenderViewportImage.m_TextureView =
            m_EditorViewportTexture->GetDefaultShaderResourceView();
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

    void FirstLightRenderer::DrawSceneContentForCurrentPass()
    {
        if (m_bSceneDrawnThisFrame)
        {
            return;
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

        m_bSceneDrawnThisFrame = true;
    }

    void FirstLightRenderer::Resize(std::uint32_t width, std::uint32_t height)
    {
        if (!m_bInitialized || m_SwapChain == nullptr)
        {
            return;
        }

        m_RenderSurface.RequestResize(width, height);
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
        m_RenderFrame = {};
        m_RenderSurface.Reset();
        m_bInitialized = false;
    }

    const std::string& FirstLightRenderer::GetAdapterName() const noexcept
    {
        return m_AdapterName;
    }

    std::uint64_t FirstLightRenderer::GetCompletedFrameCount() const noexcept
    {
        return m_RenderFrame.GetFrameIndex();
    }

    std::uint64_t FirstLightRenderer::GetSuspendedFrameCount() const noexcept
    {
        return m_RenderSurface.GetSuspendedFrameCount();
    }

    std::uint64_t FirstLightRenderer::GetAppliedResizeCount() const noexcept
    {
        return m_RenderSurface.GetAppliedResizeCount();
    }

    bool FirstLightRenderer::TryCreateDevice(const Ant::RHI::DeviceDesc& deviceDesc)
    {
        try
        {
            m_Device = Ant::RHI::CreateDevice(deviceDesc);
            return true;
        }
        catch (const std::exception& exception)
        {
            ANT_LOG(LogFirstLightRenderer, Error, "Failed to create RHI device: {}", exception.what());
            m_Device.reset();
            return false;
        }
    }
}
