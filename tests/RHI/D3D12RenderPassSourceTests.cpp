#include "MeshShaderLayout.h"
#include "ShaderArtifact.h"

#include <catch_amalgamated.hpp>

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

namespace
{
    std::string ReadD3D12PrivateSource(const std::string& fileName)
    {
        const std::filesystem::path filePath =
            std::filesystem::path(ANT_D3D12_RHI_PRIVATE_DIR) / fileName;
        std::ifstream input(filePath);
        if (!input)
        {
            throw std::runtime_error("Failed to open " + filePath.string());
        }

        return std::string(
            std::istreambuf_iterator<char>(input),
            std::istreambuf_iterator<char>());
    }

}

TEST_CASE("D3D12 swap-chain render pass owns lazy depth attachments", "[RHI][D3D12][Depth]")
{
    const std::string swapChainHeader = ReadD3D12PrivateSource("D3D12SwapChain.h");
    const std::string swapChainSource = ReadD3D12PrivateSource("D3D12SwapChain.cpp");

    CHECK(swapChainHeader.find("D3D12DepthBuffer") != std::string::npos);
    CHECK(swapChainHeader.find("GetOrCreateDepthBuffer") != std::string::npos);
    CHECK(swapChainSource.find("m_DepthBuffer.Resize(m_Width, m_Height)") != std::string::npos);
    CHECK(swapChainSource.find("m_CommandQueue)") != std::string::npos);
}

TEST_CASE("D3D12 swap chain rejects direct zero-extent resize", "[RHI][D3D12][Resize]")
{
    const std::string swapChainSource = ReadD3D12PrivateSource("D3D12SwapChain.cpp");

    CHECK(swapChainSource.find("resize dimensions must be non-zero") != std::string::npos);
    CHECK(swapChainSource.find("std::max(width, 1u)") == std::string::npos);
    CHECK(swapChainSource.find("std::max(height, 1u)") == std::string::npos);
}

TEST_CASE("D3D12 command list binds and clears DSV when depth is enabled", "[RHI][D3D12][Depth]")
{
    const std::string commandQueueSource = ReadD3D12PrivateSource("D3D12CommandQueue.cpp");

    CHECK(commandQueueSource.find("GetOrCreateDepthBuffer") != std::string::npos);
    CHECK(commandQueueSource.find("OMSetRenderTargets(1, &rtv, FALSE, &dsv)") != std::string::npos);
    CHECK(commandQueueSource.find("ClearDepthStencilView") != std::string::npos);
}

TEST_CASE("D3D12 mesh draws honor the swap-chain render pass viewport", "[RHI][D3D12][Viewport]")
{
    const std::string commandQueueHeader = ReadD3D12PrivateSource("D3D12CommandQueue.h");
    const std::string commandQueueSource = ReadD3D12PrivateSource("D3D12CommandQueue.cpp");
    const std::string pipelineSource = ReadD3D12PrivateSource("D3D12Pipeline.cpp");

    CHECK(commandQueueHeader.find("m_CurrentRenderViewport") != std::string::npos);
    CHECK(commandQueueSource.find("ResolveSwapChainRenderViewport") != std::string::npos);
    CHECK(commandQueueSource.find("m_CurrentRenderViewport") != std::string::npos);
    CHECK(commandQueueSource.find("desc.m_Viewport") != std::string::npos);
    CHECK(pipelineSource.find("viewport.TopLeftX = viewportDesc.m_X") != std::string::npos);
    CHECK(pipelineSource.find("viewport.TopLeftY = viewportDesc.m_Y") != std::string::npos);
    CHECK(pipelineSource.find("scissorRect.left = static_cast<LONG>(viewportDesc.m_X)") !=
        std::string::npos);
}

TEST_CASE("D3D12 viewport render passes clear stale editor pixels before drawing scene", "[RHI][D3D12][Viewport]")
{
    const std::string commandQueueSource = ReadD3D12PrivateSource("D3D12CommandQueue.cpp");

    CHECK(commandQueueSource.find("MakeD3D12RectFromViewport") != std::string::npos);
    CHECK(commandQueueSource.find("HasRequestedViewport(desc.m_Viewport)") != std::string::npos);
    CHECK(commandQueueSource.find("ClearRenderTargetView(rtv, color.data(), 0, nullptr)") !=
        std::string::npos);
    CHECK(commandQueueSource.find("ClearRenderTargetView(rtv, color.data(), 1, &clearRect)") ==
        std::string::npos);
    const std::size_t depthClear = commandQueueSource.find("m_CommandList->ClearDepthStencilView(");
    REQUIRE(depthClear != std::string::npos);
    CHECK(commandQueueSource.find("1,\n                    &clearRect", depthClear) !=
        std::string::npos);
}

TEST_CASE("D3D12 ImGui is initialized for the depth-enabled swap-chain pass", "[RHI][D3D12][Depth]")
{
    const std::string deviceSource = ReadD3D12PrivateSource("D3D12Device.cpp");

    CHECK(deviceSource.find("initInfo.DSVFormat = DXGI_FORMAT_D24_UNORM_S8_UINT") != std::string::npos);
}

TEST_CASE("D3D12 ImGui upload buffers cover command-list frames in flight", "[RHI][D3D12][DebugUI]")
{
    const std::string commandQueueHeader = ReadD3D12PrivateSource("D3D12CommandQueue.h");
    const std::string deviceSource = ReadD3D12PrivateSource("D3D12Device.cpp");

    CHECK(commandQueueHeader.find("static constexpr std::size_t FrameResourceCount = 3") !=
        std::string::npos);
    CHECK(deviceSource.find("D3D12CommandList::FrameResourceCount") != std::string::npos);
    CHECK(deviceSource.find("std::max<std::size_t>") != std::string::npos);
    CHECK(deviceSource.find("initInfo.NumFramesInFlight") != std::string::npos);
}

TEST_CASE("D3D12 ImGui image descriptors are unique per image and retired by submit fence", "[RHI][D3D12][DebugUI]")
{
    const std::string deviceHeader = ReadD3D12PrivateSource("D3D12Device.h");
    const std::string deviceSource = ReadD3D12PrivateSource("D3D12Device.cpp");

    CHECK(deviceHeader.find("m_PendingImGuiImageDescriptors") != std::string::npos);
    CHECK(deviceHeader.find("m_ImGuiImageDescriptor") == std::string::npos);
    CHECK(deviceHeader.find("m_bHasImGuiImageDescriptor") == std::string::npos);
    CHECK(deviceSource.find("const D3D12ShaderVisibleDescriptor imageDescriptor =") !=
        std::string::npos);
    CHECK(deviceSource.find("m_PendingImGuiImageDescriptors.push_back(imageDescriptor)") !=
        std::string::npos);
    CHECK(deviceHeader.find("m_PendingImGuiImageResources") != std::string::npos);
    CHECK(deviceSource.find("m_PendingImGuiImageResources.push_back(texture.GetResourceRef())") !=
        std::string::npos);
    CHECK(deviceSource.find("AddSubmitCallback") != std::string::npos);
    CHECK(deviceSource.find("FreeImGuiImageDescriptors(std::move(imageDescriptors), fenceValue)") !=
        std::string::npos);
    CHECK(deviceSource.find("DeferImGuiImageResources(std::move(imageResources), fenceValue)") !=
        std::string::npos);
}

TEST_CASE("D3D12 ImGui keeps docking layout persistence enabled", "[RHI][D3D12][DebugUI]")
{
    const std::string deviceHeader = ReadD3D12PrivateSource("D3D12Device.h");
    const std::string deviceSource = ReadD3D12PrivateSource("D3D12Device.cpp");

    CHECK(deviceHeader.find("std::string m_ImGuiIniFilename") != std::string::npos);
    CHECK(deviceHeader.find("std::string_view debugUIIniFilename") != std::string::npos);
    CHECK(deviceSource.find("std::string_view debugUIIniFilename") != std::string::npos);
    CHECK(deviceSource.find("m_ImGuiIniFilename = std::string(debugUIIniFilename)") !=
        std::string::npos);
    CHECK(deviceSource.find("io.IniFilename = m_ImGuiIniFilename.c_str()") !=
        std::string::npos);
    CHECK(deviceSource.find("io.IniFilename = nullptr") == std::string::npos);
    CHECK(deviceSource.find("AntEngineDebugUI.ini") == std::string::npos);
    CHECK(deviceSource.find("SaveIniSettingsToDisk") != std::string::npos);
}

TEST_CASE("D3D12 ImGui style keeps editor backgrounds opaque without flattening hover states", "[RHI][D3D12][DebugUI]")
{
    const std::string deviceSource = ReadD3D12PrivateSource("D3D12Device.cpp");

    CHECK(deviceSource.find("ConfigureImGuiStyle()") != std::string::npos);
    CHECK(deviceSource.find("ImGui::StyleColorsDark()") != std::string::npos);
    CHECK(deviceSource.find("colors[ImGuiCol_WindowBg].w = 1.0f") != std::string::npos);
    CHECK(deviceSource.find("colors[ImGuiCol_ChildBg] = colors[ImGuiCol_WindowBg]") != std::string::npos);
    CHECK(deviceSource.find("colors[ImGuiCol_PopupBg].w = 1.0f") != std::string::npos);
    CHECK(deviceSource.find("colors[ImGuiCol_TitleBg].w = 1.0f") != std::string::npos);
    CHECK(deviceSource.find("colors[ImGuiCol_TitleBgActive].w = 1.0f") != std::string::npos);
    CHECK(deviceSource.find("colors[ImGuiCol_TitleBgCollapsed].w = 1.0f") != std::string::npos);

    CHECK(deviceSource.find("colors[ImGuiCol_FrameBg].w = 1.0f") == std::string::npos);
    CHECK(deviceSource.find("colors[ImGuiCol_FrameBgHovered].w = 1.0f") == std::string::npos);
    CHECK(deviceSource.find("colors[ImGuiCol_FrameBgActive].w = 1.0f") == std::string::npos);
    CHECK(deviceSource.find("colors[ImGuiCol_ButtonHovered].w = 1.0f") == std::string::npos);
    CHECK(deviceSource.find("colors[ImGuiCol_Header].w = 1.0f") == std::string::npos);
    CHECK(deviceSource.find("colors[ImGuiCol_HeaderHovered].w = 1.0f") == std::string::npos);
    CHECK(deviceSource.find("colors[ImGuiCol_SeparatorHovered].w = 1.0f") == std::string::npos);
    CHECK(deviceSource.find("colors[ImGuiCol_ResizeGripHovered].w = 1.0f") == std::string::npos);
    CHECK(deviceSource.find("colors[ImGuiCol_Tab].w = 1.0f") == std::string::npos);
    CHECK(deviceSource.find("colors[ImGuiCol_TabHovered].w = 1.0f") == std::string::npos);
}

TEST_CASE("D3D12 debug UI trace can capture transient ImGui and render pass state", "[RHI][D3D12][DebugUI]")
{
    const std::string deviceSource = ReadD3D12PrivateSource("D3D12Device.cpp");
    const std::string commandQueueSource = ReadD3D12PrivateSource("D3D12CommandQueue.cpp");
    const std::string deviceHeader = ReadD3D12PrivateSource("D3D12Device.h");

    CHECK(deviceSource.find("ANT_DEBUGUI_TRACE") != std::string::npos);
    CHECK(deviceSource.find("AntEditorDebugUITrace.log") != std::string::npos);
    CHECK(deviceSource.find("TraceImGuiFrame") != std::string::npos);
    CHECK(deviceSource.find("HoveredWindow") != std::string::npos);
    CHECK(deviceSource.find("ActiveId") != std::string::npos);
    CHECK(deviceSource.find("TraceWindowState(\"Log Console\"") != std::string::npos);
    CHECK(deviceSource.find("TraceDrawData") != std::string::npos);
    CHECK(deviceSource.find("TraceDrawDataGeometry") != std::string::npos);
    CHECK(deviceSource.find("VertexBounds=(") != std::string::npos);
    CHECK(deviceSource.find("ClipBounds=(") != std::string::npos);
    CHECK(deviceSource.find("FirstCmdClip=(") != std::string::npos);
    CHECK(deviceSource.find("IO.DisplaySize=(") != std::string::npos);
    CHECK(deviceSource.find("IO.DisplayFramebufferScale=(") != std::string::npos);
    CHECK(deviceSource.find("TraceMainViewportState") != std::string::npos);
    CHECK(deviceSource.find("TraceNativeWindowGeometry") != std::string::npos);
    CHECK(deviceSource.find("ClientOrigin=(") != std::string::npos);
    CHECK(deviceSource.find("TraceImGuiFrame(m_ImGuiWindowHandle)") != std::string::npos);
    CHECK(deviceSource.find("OutputDebugStringA") != std::string::npos);
    CHECK(deviceHeader.find("HWND m_ImGuiWindowHandle") != std::string::npos);

    CHECK(commandQueueSource.find("ANT_DEBUGUI_TRACE") != std::string::npos);
    CHECK(commandQueueSource.find("TraceSwapChainRenderPass") != std::string::npos);
    CHECK(commandQueueSource.find("ColorClearMode") != std::string::npos);
    CHECK(commandQueueSource.find("DepthClearMode") != std::string::npos);
    CHECK(commandQueueSource.find("FullClear") != std::string::npos);
    CHECK(commandQueueSource.find("ViewportClear") != std::string::npos);
    CHECK(commandQueueSource.find("OutputDebugStringA") != std::string::npos);
}

TEST_CASE("D3D12 offline pixel shader reflection matches the material base color binding",
    "[RHI][D3D12][Material][ShaderArtifact]")
{
    using namespace Ant::Render;

    // Validation compares the serialized compiler reflection with each C++ layout.
    REQUIRE_NOTHROW(ValidateBuiltinShaderArtifact(ANT_SHADER_ARTIFACT_FILE));
    const std::string materialBaseColor = "buffer.MeshPrimitiveUniformData.MaterialBaseColor=" +
        std::to_string(offsetof(MeshPrimitiveShaderConstants, m_MaterialBaseColor)) + "," +
        std::to_string(sizeof(MeshPrimitiveShaderConstants::m_MaterialBaseColor)) + ",float4\n";

    std::size_t pixelVariants = 0;
    for (const auto& shader : DescribeBuiltinShaders())
    {
        if (shader.m_Shader != BuiltinShader::BasePassPixel && shader.m_Shader != BuiltinShader::TexturedBasePassPixel)
        {
            continue;
        }
        CAPTURE(shader.m_DefineValue);
        const std::string layout = shader.GetLayout();
        CHECK(layout.find("resource.MeshPrimitiveUniformData=b0,1,cbuffer\n") != std::string::npos);
        CHECK(layout.find(materialBaseColor) != std::string::npos);
        ++pixelVariants;
    }
    CHECK(pixelVariants == 2);
}

TEST_CASE("D3D12 command list caches mesh pipelines by pipeline key", "[RHI][D3D12][Pipeline]")
{
    const std::string commandQueueHeader = ReadD3D12PrivateSource("D3D12CommandQueue.h");
    const std::string commandQueueSource = ReadD3D12PrivateSource("D3D12CommandQueue.cpp");

    CHECK(commandQueueHeader.find("m_ScenePipelines") != std::string::npos);
    CHECK(commandQueueSource.find("GetMeshPipeline(pipelineKey,") != std::string::npos);
    CHECK(commandQueueSource.find("m_ScenePipelines->Get(key, context)") != std::string::npos);
    CHECK(commandQueueSource.find("m_ScenePipelines->Get(*key, {\"precache\", 0})") != std::string::npos);
    CHECK(commandQueueSource.find("m_ScenePipelines->Warm(request, keys)") != std::string::npos);
    CHECK(commandQueueSource.find("const auto found = m_Entries.find(key)") != std::string::npos);
    CHECK(commandQueueSource.find("return {&entry->m_Pipeline, false};") != std::string::npos);
}

TEST_CASE("D3D12 swap-chain resize synchronizes the GPU before releasing attachments", "[RHI][D3D12][Lifetime][Resize]")
{
    const std::string swapChainHeader = ReadD3D12PrivateSource("D3D12SwapChain.h");
    const std::string swapChainSource = ReadD3D12PrivateSource("D3D12SwapChain.cpp");
    const std::string deviceSource = ReadD3D12PrivateSource("D3D12Device.cpp");

    CHECK(swapChainHeader.find("std::shared_ptr<D3D12CommandQueue> m_CommandQueue") != std::string::npos);
    CHECK(swapChainSource.find("m_CommandQueue->WaitForIdle()") != std::string::npos);
    CHECK(deviceSource.find("m_GraphicsQueue,") != std::string::npos);
}

TEST_CASE("D3D12 swap-chain resize caches the actual back-buffer dimensions", "[RHI][D3D12][Resize]")
{
    const std::string swapChainHeader = ReadD3D12PrivateSource("D3D12SwapChain.h");
    const std::string swapChainSource = ReadD3D12PrivateSource("D3D12SwapChain.cpp");

    CHECK(swapChainHeader.find("SyncDimensionsFromBackBuffer") != std::string::npos);
    CHECK(swapChainSource.find("SyncDimensionsFromBackBuffer()") != std::string::npos);
    CHECK(swapChainSource.find("D3D12_RESOURCE_DESC backBufferDesc") != std::string::npos);
    CHECK(swapChainSource.find("backBufferDesc.Width") != std::string::npos);
    CHECK(swapChainSource.find("backBufferDesc.Height") != std::string::npos);
}

TEST_CASE("D3D12 HWND swap-chain presents without DXGI stretch scaling", "[RHI][D3D12][Resize]")
{
    const std::string swapChainSource = ReadD3D12PrivateSource("D3D12SwapChain.cpp");

    CHECK(swapChainSource.find("swapChainDesc.Scaling = DXGI_SCALING_NONE") != std::string::npos);
    CHECK(swapChainSource.find("DXGI_SCALING_STRETCH") == std::string::npos);
}
