#include <catch_amalgamated.hpp>

#include <fstream>
#include <stdexcept>
#include <string>

namespace
{
    std::string ReadFirstLightRendererHeader()
    {
        std::ifstream input(std::string(ANT_RENDERER_PUBLIC_DIR) + "/FirstLightRenderer.h");
        if (!input)
        {
            throw std::runtime_error("Failed to open FirstLightRenderer.h");
        }

        return std::string(
            std::istreambuf_iterator<char>(input),
            std::istreambuf_iterator<char>());
    }

    std::string ReadFirstLightRendererSource()
    {
        std::ifstream input(std::string(ANT_RENDERER_PRIVATE_DIR) + "/FirstLightRenderer.cpp");
        if (!input)
        {
            throw std::runtime_error("Failed to open FirstLightRenderer.cpp");
        }

        return std::string(
            std::istreambuf_iterator<char>(input),
            std::istreambuf_iterator<char>());
    }

    std::string ReadRendererCMake()
    {
        std::ifstream input(ANT_RENDERER_CMAKE_FILE);
        if (!input)
        {
            throw std::runtime_error("Failed to open Renderer CMakeLists.txt");
        }

        return std::string(
            std::istreambuf_iterator<char>(input),
            std::istreambuf_iterator<char>());
    }

    std::string ReadD3D12RHIHeader()
    {
        std::ifstream input(std::string(ANT_D3D12_RHI_PUBLIC_DIR) + "/D3D12RHI.h");
        if (!input)
        {
            throw std::runtime_error("Failed to open D3D12RHI.h");
        }

        return std::string(
            std::istreambuf_iterator<char>(input),
            std::istreambuf_iterator<char>());
    }

    std::string ReadSandboxMainSource()
    {
        std::ifstream input(std::string(ANT_SANDBOX_SOURCE_DIR) + "/Main.cpp");
        if (!input)
        {
            throw std::runtime_error("Failed to open Sandbox Main.cpp");
        }

        return std::string(
            std::istreambuf_iterator<char>(input),
            std::istreambuf_iterator<char>());
    }

    std::string ReadAntEditorListenerHeader()
    {
        std::ifstream input(std::string(ANT_EDITOR_SOURCE_DIR) + "/AntEditorListener.h");
        if (!input)
        {
            throw std::runtime_error("Failed to open AntEditorListener.h");
        }

        return std::string(
            std::istreambuf_iterator<char>(input),
            std::istreambuf_iterator<char>());
    }

    std::string ReadEditorViewportPanelSource()
    {
        std::ifstream input(std::string(ANT_EDITOR_IMGUI_PRIVATE_DIR) + "/EditorViewportPanel.cpp");
        if (!input)
        {
            throw std::runtime_error("Failed to open EditorViewportPanel.cpp");
        }

        return std::string(
            std::istreambuf_iterator<char>(input),
            std::istreambuf_iterator<char>());
    }

    std::string ReadEditorDockspacePanelSource()
    {
        std::ifstream input(std::string(ANT_EDITOR_IMGUI_PRIVATE_DIR) + "/EditorDockspacePanel.cpp");
        if (!input)
        {
            throw std::runtime_error("Failed to open EditorDockspacePanel.cpp");
        }

        return std::string(
            std::istreambuf_iterator<char>(input),
            std::istreambuf_iterator<char>());
    }

    std::string ReadEditorPanelPrivateSource(const std::string& fileName)
    {
        std::ifstream input(std::string(ANT_EDITOR_IMGUI_PRIVATE_DIR) + "/" + fileName);
        if (!input)
        {
            throw std::runtime_error("Failed to open " + fileName);
        }

        return std::string(
            std::istreambuf_iterator<char>(input),
            std::istreambuf_iterator<char>());
    }

    std::string ReadEditorImGuiTraceHeader()
    {
        std::ifstream input(std::string(ANT_EDITOR_IMGUI_PRIVATE_DIR) + "/EditorImGuiTrace.h");
        if (!input)
        {
            throw std::runtime_error("Failed to open EditorImGuiTrace.h");
        }

        return std::string(
            std::istreambuf_iterator<char>(input),
            std::istreambuf_iterator<char>());
    }

    std::string ExtractFunctionBody(
        const std::string& source,
        const std::string& beginMarker,
        const std::string& endMarker)
    {
        const std::size_t begin = source.find(beginMarker);
        REQUIRE(begin != std::string::npos);

        const std::size_t end = source.find(endMarker, begin);
        REQUIRE(end != std::string::npos);
        return source.substr(begin, end - begin);
    }
}

TEST_CASE("FirstLightRenderer does not wait for idle during normal RenderFrame", "[Renderer][Lifetime]")
{
    const std::string source = ReadFirstLightRendererSource();

    const std::string renderFrameBody = ExtractFunctionBody(
        source,
        "void FirstLightRenderer::RenderFrame()",
        "bool FirstLightRenderer::EnsureEditorViewportTexture");
    const std::string shutdownBody = ExtractFunctionBody(
        source,
        "void FirstLightRenderer::Shutdown()",
        "const std::string& FirstLightRenderer::GetAdapterName()");

    CHECK(renderFrameBody.find("WaitForIdle()") == std::string::npos);
    CHECK(shutdownBody.find("WaitForIdle()") != std::string::npos);
}

TEST_CASE("FirstLightRenderer releases editor viewport texture before DebugUI shutdown", "[Renderer][Lifetime]")
{
    const std::string source = ReadFirstLightRendererSource();
    const std::string shutdownBody = ExtractFunctionBody(
        source,
        "void FirstLightRenderer::Shutdown()",
        "const std::string& FirstLightRenderer::GetAdapterName()");

    const std::size_t resetTexture = shutdownBody.find("ResetEditorViewportTexture()");
    const std::size_t shutdownDebugUI = shutdownBody.find("m_Desc.m_DebugUI->Shutdown()");

    REQUIRE(resetTexture != std::string::npos);
    REQUIRE(shutdownDebugUI != std::string::npos);
    CHECK(resetTexture < shutdownDebugUI);
}

TEST_CASE("FirstLightRenderer enables depth in the normal swap-chain render pass", "[Renderer][Depth]")
{
    const std::string source = ReadFirstLightRendererSource();
    const std::string renderFrameBody = ExtractFunctionBody(
        source,
        "void FirstLightRenderer::RenderFrame()",
        "bool FirstLightRenderer::HandleRawWindowMessage");

    CHECK(renderFrameBody.find("RenderGraphRasterPassDesc swapChainPassDesc") != std::string::npos);
    CHECK(renderFrameBody.find("swapChainPassDesc.m_DepthAttachment.m_bEnabled = true") !=
        std::string::npos);
    CHECK(renderFrameBody.find("swapChainPassDesc.m_SwapChainTarget = swapChainTarget") !=
        std::string::npos);
}

TEST_CASE("FirstLightRenderer delegates debug UI lifecycle instead of owning ImGui overlay code", "[Renderer][DebugUI]")
{
    const std::string header = ReadFirstLightRendererHeader();
    const std::string source = ReadFirstLightRendererSource();

    CHECK(header.find("ImGui") == std::string::npos);
    CHECK(source.find("#include <imgui.h>") == std::string::npos);
    CHECK(source.find("DrawImGuiOverlay") == std::string::npos);
    CHECK(source.find("DebugUISystem") != std::string::npos);
    CHECK(source.find("DebugUIFrameContext") != std::string::npos);
}

TEST_CASE("FirstLightRenderer builds frame passes through RenderGraph", "[Renderer][RenderGraph]")
{
    const std::string header = ReadFirstLightRendererHeader();
    const std::string source = ReadFirstLightRendererSource();
    const std::string renderFrameBody = ExtractFunctionBody(
        source,
        "void FirstLightRenderer::RenderFrame()",
        "void FirstLightRenderer::PopulateEditorViewportImage");

    CHECK(source.find("#include \"RenderGraphBuilder.h\"") != std::string::npos);
    CHECK(header.find("RHIBackendType m_Backend") != std::string::npos);
    CHECK(renderFrameBody.find("Ant::Render::RenderGraphBuilder graph") != std::string::npos);
    CHECK(renderFrameBody.find("graph.ImportSwapChain") != std::string::npos);
    CHECK(renderFrameBody.find("graph.Execute(*m_CommandList)") != std::string::npos);
    CHECK(renderFrameBody.find("m_CommandList->BeginTextureRenderPass") == std::string::npos);
    CHECK(renderFrameBody.find("m_CommandList->BeginSwapChainRenderPass") == std::string::npos);
}

TEST_CASE("SceneRenderer exposes a graph base-pass adapter", "[Renderer][RenderGraph]")
{
    std::ifstream headerInput(std::string(ANT_RENDERER_PUBLIC_DIR) + "/SceneRenderer.h");
    std::ifstream sourceInput(std::string(ANT_RENDERER_PRIVATE_DIR) + "/SceneRenderer.cpp");
    REQUIRE(headerInput);
    REQUIRE(sourceInput);

    const std::string header = std::string(
        std::istreambuf_iterator<char>(headerInput),
        std::istreambuf_iterator<char>());
    const std::string source = std::string(
        std::istreambuf_iterator<char>(sourceInput),
        std::istreambuf_iterator<char>());

    CHECK(header.find("SceneBasePassGraphDesc") != std::string::npos);
    CHECK(header.find("void AddBasePass(") != std::string::npos);
    CHECK(source.find("RenderGraphRasterPassDesc") != std::string::npos);
    CHECK(source.find("graph.AddRasterPass") != std::string::npos);
}

TEST_CASE("Renderer uses backend-neutral RHI device creation", "[Renderer][RHI]")
{
    const std::string header = ReadFirstLightRendererHeader();
    const std::string source = ReadFirstLightRendererSource();
    const std::string cmake = ReadRendererCMake();
    const std::string d3d12Header = ReadD3D12RHIHeader();

    CHECK(source.find("#include \"RHIBackend.h\"") != std::string::npos);
    CHECK(source.find("#include \"D3D12RHI.h\"") == std::string::npos);
    CHECK(source.find("Ant::RHI::CreateDevice(deviceDesc)") != std::string::npos);
    CHECK(source.find("CreateD3D12Device") == std::string::npos);
    CHECK(source.find("GetFirstLightD3D12Device") == std::string::npos);
    CHECK(header.find("m_bDrawLegacyFirstLightTriangle") == std::string::npos);
    CHECK(cmake.find("Ant::D3D12RHI") == std::string::npos);
    CHECK(cmake.find("Ant::NullRHI") == std::string::npos);
    CHECK(d3d12Header.find("IFirstLightD3D12Device") == std::string::npos);
    CHECK(d3d12Header.find("DrawFirstLightTriangle") == std::string::npos);
    CHECK(d3d12Header.find("GetFirstLightD3D12Device") == std::string::npos);
    CHECK(d3d12Header.find("DrawImGuiImage") != std::string::npos);
    CHECK(d3d12Header.find("IRHIShaderResourceView") != std::string::npos);
}

TEST_CASE("FirstLightRenderer resizes the swap chain when the window changes size", "[Renderer][Resize]")
{
    const std::string header = ReadFirstLightRendererHeader();
    const std::string source = ReadFirstLightRendererSource();

    CHECK(header.find("void Resize(std::uint32_t width, std::uint32_t height)") != std::string::npos);

    const std::string resizeBody = ExtractFunctionBody(
        source,
        "void FirstLightRenderer::Resize(std::uint32_t width, std::uint32_t height)",
        "bool FirstLightRenderer::HandleRawWindowMessage");

    CHECK(resizeBody.find("m_SwapChain->Resize(width, height)") != std::string::npos);
}

TEST_CASE("FirstLightRenderer binds the swap chain to the window render surface", "[Renderer][Resize]")
{
    const std::string source = ReadFirstLightRendererSource();
    const std::string initBody = ExtractFunctionBody(
        source,
        "bool FirstLightRenderer::Init(",
        "void FirstLightRenderer::RenderFrame()");

    CHECK(initBody.find("window.GetRenderNativeHandle()") != std::string::npos);
    CHECK(initBody.find("swapChainDesc.m_NativeWindowHandle = window.GetRenderNativeHandle()") !=
        std::string::npos);
    CHECK(initBody.find(
              "m_Desc.m_DebugUI->Initialize(\n                window,\n                *m_Device,\n                *m_SwapChain,\n                m_Desc.m_DebugUIIniFilename)") !=
        std::string::npos);
}

TEST_CASE("Interactive programs forward resize events to FirstLightRenderer", "[Renderer][Resize]")
{
    const std::string sandboxSource = ReadSandboxMainSource();
    const std::string editorListenerHeader = ReadAntEditorListenerHeader();

    CHECK(sandboxSource.find("void OnWindowResize(") != std::string::npos);
    CHECK(sandboxSource.find("m_Renderer->Resize(width, height)") != std::string::npos);

    CHECK(editorListenerHeader.find("void OnWindowResize(") != std::string::npos);
    CHECK(editorListenerHeader.find("m_Renderer->Resize(width, height)") != std::string::npos);
}

TEST_CASE("AntEditor defers drawing until the normal tick after resize notifications", "[Editor][Resize]")
{
    const std::string editorListenerHeader = ReadAntEditorListenerHeader();
    const std::string resizeBody = ExtractFunctionBody(
        editorListenerHeader,
        "void OnWindowResize(",
        "[[nodiscard]] bool DidRenderInitializationFail");

    const std::size_t resizeCall = resizeBody.find("m_Renderer->Resize(width, height)");

    REQUIRE(resizeCall != std::string::npos);
    CHECK(resizeBody.find("m_Renderer->RenderFrame()") == std::string::npos);
    CHECK(resizeBody.find("width > 0 && height > 0") == std::string::npos);
}

TEST_CASE("AntEditor uses a neutral viewport clear color", "[Editor][DebugUI][Viewport]")
{
    const std::string editorListenerHeader = ReadAntEditorListenerHeader();

    CHECK(editorListenerHeader.find(
        "rendererDesc.m_ClearColor = Ant::RHI::ClearColor(0.01f, 0.01f, 0.01f, 1.0f)") !=
        std::string::npos);
}

TEST_CASE("FirstLightRenderer renders the editor scene into an offscreen viewport texture", "[Renderer][DebugUI][Viewport]")
{
    const std::string source = ReadFirstLightRendererSource();
    const std::string header = ReadFirstLightRendererHeader();
    const std::string renderFrameBody = ExtractFunctionBody(
        source,
        "void FirstLightRenderer::RenderFrame()",
        "bool FirstLightRenderer::EnsureEditorViewportTexture");

    const std::size_t drawPanels = renderFrameBody.find("m_Desc.m_DebugUI->DrawPanels(debugUIFrameContext)");
    const std::size_t ensureTexture =
        renderFrameBody.find("EnsureEditorViewportTexture(viewportWidth, viewportHeight)");
    const std::size_t beginCommands = renderFrameBody.find("m_CommandList->Begin()");
    const std::size_t importTexture = renderFrameBody.find("graph.ImportTexture");
    const std::size_t sceneBasePass = renderFrameBody.find("m_SceneRenderer->AddBasePass(graph, scenePassDesc)");
    const std::size_t swapChainPass = renderFrameBody.find("graph.AddRasterPass(");
    const std::size_t executeGraph = renderFrameBody.find("graph.Execute(*m_CommandList)");

    REQUIRE(drawPanels != std::string::npos);
    REQUIRE(ensureTexture != std::string::npos);
    REQUIRE(beginCommands != std::string::npos);
    REQUIRE(importTexture != std::string::npos);
    REQUIRE(sceneBasePass != std::string::npos);
    REQUIRE(swapChainPass != std::string::npos);
    REQUIRE(executeGraph != std::string::npos);
    CHECK(drawPanels < executeGraph);
    CHECK(drawPanels < ensureTexture);
    CHECK(ensureTexture < beginCommands);
    CHECK(beginCommands < importTexture);
    CHECK(importTexture < sceneBasePass);
    CHECK(sceneBasePass < executeGraph);
    CHECK(header.find("Ant::UniquePtr<Ant::RHI::IRHITexture> m_EditorViewportTexture") !=
        std::string::npos);
    CHECK(source.find("m_Device->CreateTexture(textureDesc)") != std::string::npos);
    CHECK(source.find("RenderGraphTextureImportDesc") != std::string::npos);
    CHECK(renderFrameBody.find("debugUIFrameContext.m_RenderViewport = &debugUIRenderViewport") !=
        std::string::npos);
    CHECK(renderFrameBody.find("PopulateEditorViewportImage(debugUIFrameContext)") !=
        std::string::npos);
    CHECK(source.find("context.m_RenderViewportImage.m_TextureView =") != std::string::npos);
    CHECK(source.find("GetDefaultShaderResourceView()") != std::string::npos);
    CHECK(source.find("context.m_RenderViewportImage.m_TextureId") == std::string::npos);
    CHECK(renderFrameBody.find("renderPassDesc.m_Viewport") == std::string::npos);
}

TEST_CASE("FirstLightRenderer publishes viewport images before panel measurement and recreates after", "[Renderer][DebugUI][Viewport]")
{
    const std::string source = ReadFirstLightRendererSource();
    const std::string header = ReadFirstLightRendererHeader();
    const std::string renderFrameBody = ExtractFunctionBody(
        source,
        "void FirstLightRenderer::RenderFrame()",
        "bool FirstLightRenderer::EnsureEditorViewportTexture");

    CHECK(header.find("PopulateEditorViewportImage(Ant::DebugUI::DebugUIFrameContext& context) const") !=
        std::string::npos);

    const std::size_t populateImage =
        renderFrameBody.find("PopulateEditorViewportImage(debugUIFrameContext)");
    const std::size_t drawPanels =
        renderFrameBody.find("m_Desc.m_DebugUI->DrawPanels(debugUIFrameContext)");
    const std::size_t ensureTexture =
        renderFrameBody.find("EnsureEditorViewportTexture(viewportWidth, viewportHeight)");
    const std::size_t beginCommands = renderFrameBody.find("m_CommandList->Begin()");

    REQUIRE(populateImage != std::string::npos);
    REQUIRE(drawPanels != std::string::npos);
    REQUIRE(ensureTexture != std::string::npos);
    REQUIRE(beginCommands != std::string::npos);
    CHECK(populateImage < drawPanels);
    CHECK(drawPanels < ensureTexture);
    CHECK(ensureTexture < beginCommands);
}

TEST_CASE("FirstLightRenderer closes an active DebugUI frame before leaving RenderFrame", "[Renderer][DebugUI][Lifetime]")
{
    const std::string source = ReadFirstLightRendererSource();
    const std::string renderFrameBody = ExtractFunctionBody(
        source,
        "void FirstLightRenderer::RenderFrame()",
        "bool FirstLightRenderer::EnsureEditorViewportTexture");

    const std::size_t beginDebugUIFrame =
        renderFrameBody.find("m_Desc.m_DebugUI->BeginFrame()");
    const std::size_t renderDebugUI =
        renderFrameBody.find("m_Desc.m_DebugUI->Render(*m_CommandList)");

    REQUIRE(beginDebugUIFrame != std::string::npos);
    REQUIRE(renderDebugUI != std::string::npos);
    REQUIRE(beginDebugUIFrame < renderDebugUI);

    const std::string activeDebugUIFrameBody =
        renderFrameBody.substr(beginDebugUIFrame, renderDebugUI - beginDebugUIFrame);
    CHECK(activeDebugUIFrameBody.find("return;") == std::string::npos);
    CHECK(renderFrameBody.find("DebugUIFrameScopeGuard") != std::string::npos);
    CHECK(renderFrameBody.find("EndFrame()") != std::string::npos);
}

TEST_CASE("FirstLightRenderer does not spam a display log every frame", "[Renderer][Logging]")
{
    const std::string source = ReadFirstLightRendererSource();

    CHECK(source.find("Rendered first-light frame") == std::string::npos);
}

TEST_CASE("FirstLightRenderer no longer defers scene drawing to a DebugUI callback", "[Renderer][DebugUI][Viewport]")
{
    const std::string header = ReadFirstLightRendererHeader();
    const std::string source = ReadFirstLightRendererSource();

    CHECK(header.find("DrawViewportSceneForDebugUI") == std::string::npos);
    CHECK(source.find("void FirstLightRenderer::DrawViewportSceneForDebugUI(void* userData)") ==
        std::string::npos);
    CHECK(source.find("m_RenderViewportDrawCallback") == std::string::npos);
    CHECK(source.find("m_RenderViewportDrawUserData") == std::string::npos);

    const std::string renderFrameBody = ExtractFunctionBody(
        source,
        "void FirstLightRenderer::RenderFrame()",
        "bool FirstLightRenderer::EnsureEditorViewportTexture");
    const std::size_t renderDebugUI = renderFrameBody.find("m_Desc.m_DebugUI->Render(*m_CommandList)");
    const std::size_t graphExecute = renderFrameBody.find("graph.Execute(*m_CommandList)");
    REQUIRE(renderDebugUI != std::string::npos);
    REQUIRE(graphExecute != std::string::npos);
}

TEST_CASE("Editor viewport panel presents a texture image without scene callbacks", "[Editor][DebugUI][Viewport]")
{
    const std::string source = ReadEditorViewportPanelSource();

    CHECK(source.find("context.m_RenderViewport") != std::string::npos);
    CHECK(source.find("ImGui::GetCursorScreenPos()") != std::string::npos);
    CHECK(source.find("ImGui::GetContentRegionAvail()") != std::string::npos);
    CHECK(source.find("ImGuiWindowFlags_NoBackground") == std::string::npos);
    CHECK(source.find("#include <imgui_internal.h>") == std::string::npos);
    CHECK(source.find("DockNodeFlagsOverrideSet") == std::string::npos);
    CHECK(source.find("ImGuiDockNodeFlags_PassthruCentralNode") == std::string::npos);
    CHECK(source.find("dockNode->LastBgColor") == std::string::npos);
    CHECK(source.find("ImGui::Image") == std::string::npos);
    CHECK(source.find("ImTextureID") == std::string::npos);
    CHECK(source.find("m_ImageRenderer->DrawImage") != std::string::npos);
    CHECK(source.find("IsViewportImageReady") != std::string::npos);
    CHECK(source.find("ImGui::GetWindowDrawList()->AddCallback") == std::string::npos);
    CHECK(source.find("DrawViewportSceneCallback") == std::string::npos);
    CHECK(source.find("ImDrawCallback_ResetRenderState") == std::string::npos);
    CHECK(source.find("context.m_RenderViewportDrawCallback") == std::string::npos);
    CHECK(source.find("InvisibleButton(\"SceneViewportCanvas\"") != std::string::npos);
}

TEST_CASE("Editor dockspace follows ImGui main viewport work area", "[Editor][DebugUI][Viewport]")
{
    const std::string source = ReadEditorDockspacePanelSource();

    CHECK(source.find("ImGui::DockSpaceOverViewport()") == std::string::npos);
    CHECK(source.find("const float menuBarHeight = ImGui::GetFrameHeight()") ==
        std::string::npos);
    CHECK(source.find("ImGui::BeginMainMenuBar()") != std::string::npos);
    CHECK(source.find("ImGui::EndMainMenuBar()") != std::string::npos);
    CHECK(source.find("const ImVec2 dockspacePos") != std::string::npos);
    CHECK(source.find("const ImVec2 dockspaceSize") != std::string::npos);
    CHECK(source.find("viewport->WorkPos") != std::string::npos);
    CHECK(source.find("viewport->WorkSize") != std::string::npos);
    CHECK(source.find("ImGuiWindowFlags_NoSavedSettings") != std::string::npos);
    CHECK(source.find("ImGui::DockSpace(dockspaceId, ImVec2(0.0f, 0.0f))") !=
        std::string::npos);
    CHECK(source.find("ImGuiWindowFlags_MenuBar") == std::string::npos);
    CHECK(source.find("ImGui::BeginMenuBar()") == std::string::npos);
    CHECK(source.find("ImGui::GetContentRegionAvail()") == std::string::npos);
    CHECK(source.find("viewport->Pos") == std::string::npos);
    CHECK(source.find("viewport->Size") == std::string::npos);
    CHECK(source.find("ImGuiDockNodeFlags_PassthruCentralNode") == std::string::npos);
    CHECK(source.find("ImGui::PushStyleColor(ImGuiCol_WindowBg") == std::string::npos);
}

TEST_CASE("Editor dockspace owns a recoverable default layout", "[Editor][DebugUI][Docking]")
{
    const std::string source = ReadEditorDockspacePanelSource();

    CHECK(source.find("BuildDefaultEditorDockspaceLayout(") != std::string::npos);
    CHECK(source.find("m_bRequestLayoutReset") != std::string::npos);
    CHECK(source.find("Reset Layout") != std::string::npos);
    CHECK(source.find("ImGui::MenuItem(\"Reset Layout\")") != std::string::npos);
    CHECK(source.find("m_bRequestLayoutReset = true") != std::string::npos);
    CHECK(source.find("m_bRequestLayoutReset || ImGui::DockBuilderGetNode(dockspaceId) == nullptr") !=
        std::string::npos);
    CHECK(source.find("ImGui::DockBuilderRemoveNode(dockspaceId)") != std::string::npos);
    CHECK(source.find("ImGui::DockBuilderAddNode(") != std::string::npos);
    CHECK(source.find("ImGui::DockBuilderSetNodePos(dockspaceId, dockspacePos)") !=
        std::string::npos);
    CHECK(source.find("ImGui::DockBuilderSetNodeSize(dockspaceId, dockspaceSize)") !=
        std::string::npos);
    CHECK(source.find("ImGui::DockBuilderSplitNode(") != std::string::npos);
    CHECK(source.find("ImGui::DockBuilderDockWindow(\"Viewport\"") != std::string::npos);
    CHECK(source.find("ImGui::DockBuilderDockWindow(\"Log Console\"") != std::string::npos);
    CHECK(source.find("ImGui::DockBuilderDockWindow(\"Scene Hierarchy\"") !=
        std::string::npos);
    CHECK(source.find("ImGui::DockBuilderDockWindow(\"Inspector\"") != std::string::npos);
    CHECK(source.find("ImGui::DockBuilderDockWindow(\"Asset Browser\"") != std::string::npos);
    CHECK(source.find("ImGui::DockBuilderDockWindow(\"Diagnostics Reports\"") !=
        std::string::npos);
    CHECK(source.find("ImGui::DockBuilderFinish(dockspaceId)") != std::string::npos);
    CHECK(source.find("m_bRequestLayoutReset = false") != std::string::npos);
}

TEST_CASE("Editor dockspace rescales split size refs before docking", "[Editor][DebugUI][Docking]")
{
    const std::string source = ReadEditorDockspacePanelSource();

    CHECK(source.find("NormalizeEditorDockspaceSizeRefs(") != std::string::npos);
    CHECK(source.find("NormalizeSplitSizeRefs(") != std::string::npos);
    CHECK(source.find("ImGui::GetStyle().DockingSeparatorSize") != std::string::npos);
    CHECK(source.find("node.SplitAxis") != std::string::npos);
    CHECK(source.find("node.ChildNodes[0]") != std::string::npos);
    CHECK(source.find("node.ChildNodes[1]") != std::string::npos);
    CHECK(source.find("child0->SizeRef[axis]") != std::string::npos);
    CHECK(source.find("child1->SizeRef[axis]") != std::string::npos);
    CHECK(source.find("child0Size[axis]") != std::string::npos);
    CHECK(source.find("child1Size[axis]") != std::string::npos);
    CHECK(source.find("NormalizeEditorDockspaceSizeRefs(*dockspaceNode, dockspaceSize)") !=
        std::string::npos);
    CHECK(source.find("NormalizeEditorDockspaceSizeRefs(*dockspaceNode, dockspaceSize)") <
        source.find("ImGui::DockSpace(dockspaceId, ImVec2(0.0f, 0.0f))"));
}

TEST_CASE("Editor and Sandbox use separate DebugUI ini files", "[Renderer][DebugUI]")
{
    const std::string rendererHeader = ReadFirstLightRendererHeader();
    const std::string rendererSource = ReadFirstLightRendererSource();
    const std::string editorListener = ReadAntEditorListenerHeader();
    const std::string sandboxMain = ReadSandboxMainSource();

    CHECK(rendererHeader.find("m_DebugUIIniFilename") != std::string::npos);
    CHECK(rendererSource.find("m_Desc.m_DebugUIIniFilename") != std::string::npos);
    CHECK(rendererSource.find("m_Desc.m_DebugUI->Initialize(") != std::string::npos);
    CHECK(editorListener.find("rendererDesc.m_DebugUIIniFilename = \"AntEditorDebugUI.ini\"") !=
        std::string::npos);
    CHECK(sandboxMain.find("rendererDesc.m_DebugUIIniFilename = \"AntSandboxDebugUI.ini\"") !=
        std::string::npos);
    CHECK(rendererHeader.find("AntEngineDebugUI.ini") == std::string::npos);
}

TEST_CASE("Editor dockspace can trace its viewport and host window geometry", "[Editor][DebugUI][Trace]")
{
    const std::string source = ReadEditorDockspacePanelSource();

    CHECK(source.find("TraceDockspaceGeometry(") != std::string::npos);
    CHECK(source.find("[DebugUI][Dockspace]") != std::string::npos);
    CHECK(source.find("ViewportPos=(") != std::string::npos);
    CHECK(source.find("ViewportWorkPos=(") != std::string::npos);
    CHECK(source.find("ViewportWorkSize=(") != std::string::npos);
    CHECK(source.find("MenuBarWindow") != std::string::npos);
    CHECK(source.find("HostWindowPos=(") != std::string::npos);
    CHECK(source.find("DockNodePos=(") != std::string::npos);
}

TEST_CASE("Editor text-heavy panels expose item-level debug UI trace points", "[Editor][DebugUI][Trace]")
{
    const std::string traceHeader = ReadEditorImGuiTraceHeader();
    const std::string hierarchySource = ReadEditorPanelPrivateSource("SceneHierarchyPanel.cpp");
    const std::string logConsoleSource = ReadEditorPanelPrivateSource("LogConsolePanel.cpp");
    const std::string inspectorSource = ReadEditorPanelPrivateSource("InspectorPanel.cpp");
    const std::string assetBrowserSource = ReadEditorPanelPrivateSource("AssetBrowserPanel.cpp");

    CHECK(traceHeader.find("ANT_DEBUGUI_TRACE") != std::string::npos);
    CHECK(traceHeader.find("OutputDebugStringA") != std::string::npos);

    CHECK(hierarchySource.find("#include \"EditorImGuiTrace.h\"") != std::string::npos);
    CHECK(hierarchySource.find("TraceLastItem(") != std::string::npos);
    CHECK(hierarchySource.find("\"Scene Hierarchy\"") != std::string::npos);
    CHECK(hierarchySource.find("\"ActorSelectable\"") != std::string::npos);
    CHECK(hierarchySource.find("\"ComponentText\"") != std::string::npos);

    CHECK(logConsoleSource.find("#include \"EditorImGuiTrace.h\"") != std::string::npos);
    CHECK(logConsoleSource.find("TraceLastItem(\"Log Console\", \"SearchInput\"") !=
        std::string::npos);
    CHECK(logConsoleSource.find("BeginPopup(\"LogCategoryFilter\"") !=
        std::string::npos);

    CHECK(inspectorSource.find("#include \"EditorImGuiTrace.h\"") != std::string::npos);
    CHECK(inspectorSource.find("TraceLastItem(\"Inspector\", \"LabelInput\"") !=
        std::string::npos);

    CHECK(assetBrowserSource.find("#include \"EditorImGuiTrace.h\"") != std::string::npos);
    CHECK(assetBrowserSource.find("TraceLastItem(") != std::string::npos);
    CHECK(assetBrowserSource.find("\"Asset Browser\"") != std::string::npos);
    CHECK(assetBrowserSource.find("\"AssetText\"") != std::string::npos);
}
