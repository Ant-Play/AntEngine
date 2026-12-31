#include "D3D12Device.h"
#include "D3D12ImGuiDisplay.h"
#include "D3D12ProgrammablePipeline.h"
#include "D3D12ProgramCache.h"
#include "D3D12PipelineLibrary.h"

#include "D3D12Buffer.h"
#include "D3D12SwapChain.h"
#include "D3D12Texture.h"

#include <imgui.h>
#include <imgui_internal.h>
#include <imgui_impl_dx12.h>
#include <imgui_impl_win32.h>

#include <Windows.h>
#include <dxcore.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace Ant::D3D12
{
    namespace
    {
        constexpr const char* DebugUITraceEnvironmentVariable = "ANT_DEBUGUI_TRACE";
        constexpr const char* DebugUITraceFileName = "AntEditorDebugUITrace.log";

        bool IsDebugUITraceEnabled()
        {
            static const bool bEnabled = []
            {
                char value[32] = {};
                const DWORD length = GetEnvironmentVariableA(
                    DebugUITraceEnvironmentVariable,
                    value,
                    static_cast<DWORD>(sizeof(value)));
                return length > 0 && !(value[0] == '0' && value[1] == '\0');
            }();
            return bEnabled;
        }

        void AppendDebugUITraceLine(const std::string& line)
        {
            if (!IsDebugUITraceEnabled())
            {
                return;
            }

            static bool bWroteHeader = false;
            std::ofstream trace(DebugUITraceFileName, std::ios::app);
            if (trace && !bWroteHeader)
            {
                trace << "=== AntEditor DebugUI trace enabled by "
                      << DebugUITraceEnvironmentVariable << " ===\n";
                bWroteHeader = true;
            }
            if (trace)
            {
                trace << line << '\n';
            }

            std::string debugLine = line;
            debugLine.push_back('\n');
            OutputDebugStringA(debugLine.c_str());
        }

        const char* GetWindowDebugName(const ImGuiWindow* window) noexcept
        {
            return window != nullptr ? window->Name : "null";
        }

        int CountDrawCommands(const ImDrawData* drawData)
        {
            if (drawData == nullptr)
            {
                return 0;
            }

            int commandCount = 0;
            for (int listIndex = 0; listIndex < drawData->CmdListsCount; ++listIndex)
            {
                commandCount += drawData->CmdLists[listIndex]->CmdBuffer.Size;
            }
            return commandCount;
        }

        int CountLargeClipDrawCommands(const ImDrawData* drawData)
        {
            if (drawData == nullptr)
            {
                return 0;
            }

            int largeClipCommandCount = 0;
            const ImVec2 displayMax(
                drawData->DisplayPos.x + drawData->DisplaySize.x,
                drawData->DisplayPos.y + drawData->DisplaySize.y);
            for (int listIndex = 0; listIndex < drawData->CmdListsCount; ++listIndex)
            {
                const ImDrawList* drawList = drawData->CmdLists[listIndex];
                for (const ImDrawCmd& command : drawList->CmdBuffer)
                {
                    if (command.ElemCount == 0)
                    {
                        continue;
                    }

                    const ImVec4& clip = command.ClipRect;
                    if (clip.x <= drawData->DisplayPos.x + 0.5f &&
                        clip.y <= drawData->DisplayPos.y + 0.5f &&
                        clip.z >= displayMax.x - 0.5f &&
                        clip.w >= displayMax.y - 0.5f)
                    {
                        ++largeClipCommandCount;
                    }
                }
            }
            return largeClipCommandCount;
        }

        void TraceDrawData(std::ostringstream& stream, const ImDrawData* drawData)
        {
            if (drawData == nullptr)
            {
                stream << " DrawData=null";
                return;
            }

            stream << " DrawLists=" << drawData->CmdListsCount
                   << " DrawCmds=" << CountDrawCommands(drawData)
                   << " LargeClipCmds=" << CountLargeClipDrawCommands(drawData)
                   << " TotalVtx=" << drawData->TotalVtxCount
                   << " TotalIdx=" << drawData->TotalIdxCount
                   << " DisplayPos=(" << drawData->DisplayPos.x << ',' << drawData->DisplayPos.y << ')'
                   << " DisplaySize=(" << drawData->DisplaySize.x << ',' << drawData->DisplaySize.y << ')';
        }

        void TraceDrawDataGeometry(std::ostringstream& stream, const ImDrawData* drawData)
        {
            if (drawData == nullptr || drawData->CmdListsCount <= 0)
            {
                stream << " VertexBounds=(empty)"
                       << " ClipBounds=(empty)"
                       << " FirstCmdClip=(empty)";
                return;
            }

            ImVec2 vertexMin(
                std::numeric_limits<float>::max(),
                std::numeric_limits<float>::max());
            ImVec2 vertexMax(
                std::numeric_limits<float>::lowest(),
                std::numeric_limits<float>::lowest());
            ImVec4 clipBounds(
                std::numeric_limits<float>::max(),
                std::numeric_limits<float>::max(),
                std::numeric_limits<float>::lowest(),
                std::numeric_limits<float>::lowest());
            ImVec4 firstCommandClip{};
            bool bHasVertex = false;
            bool bHasClip = false;

            for (int listIndex = 0; listIndex < drawData->CmdListsCount; ++listIndex)
            {
                const ImDrawList* drawList = drawData->CmdLists[listIndex];
                for (const ImDrawVert& vertex : drawList->VtxBuffer)
                {
                    vertexMin.x = std::min(vertexMin.x, vertex.pos.x);
                    vertexMin.y = std::min(vertexMin.y, vertex.pos.y);
                    vertexMax.x = std::max(vertexMax.x, vertex.pos.x);
                    vertexMax.y = std::max(vertexMax.y, vertex.pos.y);
                    bHasVertex = true;
                }

                for (const ImDrawCmd& command : drawList->CmdBuffer)
                {
                    if (command.ElemCount == 0)
                    {
                        continue;
                    }

                    const ImVec4& clip = command.ClipRect;
                    clipBounds.x = std::min(clipBounds.x, clip.x);
                    clipBounds.y = std::min(clipBounds.y, clip.y);
                    clipBounds.z = std::max(clipBounds.z, clip.z);
                    clipBounds.w = std::max(clipBounds.w, clip.w);
                    if (!bHasClip)
                    {
                        firstCommandClip = clip;
                    }
                    bHasClip = true;
                }
            }

            if (bHasVertex)
            {
                stream << " VertexBounds=("
                       << vertexMin.x << ',' << vertexMin.y << ")-("
                       << vertexMax.x << ',' << vertexMax.y << ')';
            }
            else
            {
                stream << " VertexBounds=(empty)";
            }

            if (bHasClip)
            {
                stream << " ClipBounds=("
                       << clipBounds.x << ',' << clipBounds.y << ','
                       << clipBounds.z << ',' << clipBounds.w << ')'
                       << " FirstCmdClip=("
                       << firstCommandClip.x << ',' << firstCommandClip.y << ','
                       << firstCommandClip.z << ',' << firstCommandClip.w << ')';
            }
            else
            {
                stream << " ClipBounds=(empty)"
                       << " FirstCmdClip=(empty)";
            }
        }

        void TraceMainViewportState(std::ostringstream& stream)
        {
            const ImGuiViewport* viewport = ImGui::GetMainViewport();
            if (viewport == nullptr)
            {
                stream << " MainViewport=null";
                return;
            }

            stream << " MainViewport"
                   << " Pos=(" << viewport->Pos.x << ',' << viewport->Pos.y << ')'
                   << " Size=(" << viewport->Size.x << ',' << viewport->Size.y << ')'
                   << " WorkPos=(" << viewport->WorkPos.x << ',' << viewport->WorkPos.y << ')'
                   << " WorkSize=(" << viewport->WorkSize.x << ',' << viewport->WorkSize.y << ')';
        }

        void TraceNativeWindowGeometry(HWND hwnd, std::ostringstream& stream)
        {
            if (hwnd == nullptr)
            {
                stream << " NativeHWND=null"
                       << " ClientRect=(null)"
                       << " WindowRect=(null)"
                       << " ClientOrigin=(null)";
                return;
            }

            stream << " NativeHWND=0x" << std::hex
                   << reinterpret_cast<std::uintptr_t>(hwnd)
                   << std::dec;

            RECT clientRect{};
            if (GetClientRect(hwnd, &clientRect))
            {
                stream << " ClientRect=("
                       << clientRect.left << ','
                       << clientRect.top << ','
                       << clientRect.right << ','
                       << clientRect.bottom << ')'
                       << " ClientSize=("
                       << clientRect.right - clientRect.left << 'x'
                       << clientRect.bottom - clientRect.top << ')';
            }
            else
            {
                stream << " ClientRect=(unavailable)";
            }

            RECT windowRect{};
            if (GetWindowRect(hwnd, &windowRect))
            {
                stream << " WindowRect=("
                       << windowRect.left << ','
                       << windowRect.top << ','
                       << windowRect.right << ','
                       << windowRect.bottom << ')';
            }
            else
            {
                stream << " WindowRect=(unavailable)";
            }

            POINT clientOrigin{0, 0};
            if (ClientToScreen(hwnd, &clientOrigin))
            {
                stream << " ClientOrigin=("
                       << clientOrigin.x << ','
                       << clientOrigin.y << ')';
            }
            else
            {
                stream << " ClientOrigin=(unavailable)";
            }
        }

        void TraceWindowState(const char* windowName, std::ostringstream& stream)
        {
            const ImGuiWindow* window = ImGui::FindWindowByName(windowName);
            if (window == nullptr)
            {
                stream << " Window[" << windowName << "]=missing";
                return;
            }

            const ImGuiDockNode* dockNode = window->DockNode;
            stream << " Window[" << windowName << "]"
                   << " Pos=(" << window->Pos.x << ',' << window->Pos.y << ')'
                   << " Size=(" << window->Size.x << ',' << window->Size.y << ')'
                   << " Active=" << window->Active
                   << " Hidden=" << window->Hidden
                   << " Appearing=" << window->Appearing
                   << " DockId=0x" << std::hex << window->DockId
                   << " DockNode=0x" << (dockNode != nullptr ? dockNode->ID : 0u)
                   << std::dec
                   << " DockActive=" << window->DockIsActive
                   << " DockNodeVisible=" << window->DockNodeIsVisible
                   << " DockTabVisible=" << window->DockTabIsVisible
                   << " WindowDrawCmds="
                   << (window->DrawList != nullptr ? window->DrawList->CmdBuffer.Size : 0);
        }

        void TraceImGuiFrame(HWND hwnd)
        {
            if (!IsDebugUITraceEnabled())
            {
                return;
            }

            ImGuiContext* context = ImGui::GetCurrentContext();
            if (context == nullptr)
            {
                return;
            }

            ImGuiContext& g = *context;
            const ImDrawData* drawData = ImGui::GetDrawData();
            struct TraceState
            {
                ImGuiID m_HoveredId = 0;
                ImGuiID m_ActiveId = 0;
                const ImGuiWindow* m_HoveredWindow = nullptr;
                const ImGuiWindow* m_NavWindow = nullptr;
                int m_DrawCommandCount = 0;
                int m_TotalVtxCount = 0;
                int m_TotalIdxCount = 0;
                int m_LargeClipCommandCount = 0;
                ImVec2 m_DisplaySize{};
                ImVec2 m_DisplayFramebufferScale{};
                ImVec2 m_MainViewportPos{};
                ImVec2 m_MainViewportSize{};
                ImVec2 m_MainViewportWorkPos{};
                ImVec2 m_MainViewportWorkSize{};
            };

            const ImGuiViewport* viewport = ImGui::GetMainViewport();
            const TraceState state{
                .m_HoveredId = g.HoveredIdPreviousFrame,
                .m_ActiveId = g.ActiveId,
                .m_HoveredWindow = g.HoveredWindow,
                .m_NavWindow = g.NavWindow,
                .m_DrawCommandCount = CountDrawCommands(drawData),
                .m_TotalVtxCount = drawData != nullptr ? drawData->TotalVtxCount : 0,
                .m_TotalIdxCount = drawData != nullptr ? drawData->TotalIdxCount : 0,
                .m_LargeClipCommandCount = CountLargeClipDrawCommands(drawData),
                .m_DisplaySize = g.IO.DisplaySize,
                .m_DisplayFramebufferScale = g.IO.DisplayFramebufferScale,
                .m_MainViewportPos = viewport != nullptr ? viewport->Pos : ImVec2{},
                .m_MainViewportSize = viewport != nullptr ? viewport->Size : ImVec2{},
                .m_MainViewportWorkPos = viewport != nullptr ? viewport->WorkPos : ImVec2{},
                .m_MainViewportWorkSize = viewport != nullptr ? viewport->WorkSize : ImVec2{},
            };

            static TraceState previousState{};
            static bool bHasPreviousState = false;
            const bool bStateChanged =
                !bHasPreviousState ||
                state.m_HoveredId != previousState.m_HoveredId ||
                state.m_ActiveId != previousState.m_ActiveId ||
                state.m_HoveredWindow != previousState.m_HoveredWindow ||
                state.m_NavWindow != previousState.m_NavWindow ||
                state.m_DrawCommandCount != previousState.m_DrawCommandCount ||
                state.m_TotalVtxCount != previousState.m_TotalVtxCount ||
                state.m_TotalIdxCount != previousState.m_TotalIdxCount ||
                state.m_LargeClipCommandCount != previousState.m_LargeClipCommandCount ||
                state.m_DisplaySize.x != previousState.m_DisplaySize.x ||
                state.m_DisplaySize.y != previousState.m_DisplaySize.y ||
                state.m_DisplayFramebufferScale.x != previousState.m_DisplayFramebufferScale.x ||
                state.m_DisplayFramebufferScale.y != previousState.m_DisplayFramebufferScale.y ||
                state.m_MainViewportPos.x != previousState.m_MainViewportPos.x ||
                state.m_MainViewportPos.y != previousState.m_MainViewportPos.y ||
                state.m_MainViewportSize.x != previousState.m_MainViewportSize.x ||
                state.m_MainViewportSize.y != previousState.m_MainViewportSize.y ||
                state.m_MainViewportWorkPos.x != previousState.m_MainViewportWorkPos.x ||
                state.m_MainViewportWorkPos.y != previousState.m_MainViewportWorkPos.y ||
                state.m_MainViewportWorkSize.x != previousState.m_MainViewportWorkSize.x ||
                state.m_MainViewportWorkSize.y != previousState.m_MainViewportWorkSize.y;
            if (!bStateChanged)
            {
                return;
            }

            std::ostringstream stream;
            stream << "[DebugUI][ImGui]"
                   << " Frame=" << g.FrameCount
                   << " Mouse=(" << g.IO.MousePos.x << ',' << g.IO.MousePos.y << ')'
                   << " IO.DisplaySize=(" << g.IO.DisplaySize.x << ',' << g.IO.DisplaySize.y << ')'
                   << " IO.DisplayFramebufferScale=("
                   << g.IO.DisplayFramebufferScale.x << ','
                   << g.IO.DisplayFramebufferScale.y << ')'
                   << " MouseDown0=" << g.IO.MouseDown[0]
                   << " WantCaptureMouse=" << g.IO.WantCaptureMouse
                   << " HoveredWindow=" << GetWindowDebugName(g.HoveredWindow)
                   << " HoveredWindowUnderMovingWindow="
                   << GetWindowDebugName(g.HoveredWindowUnderMovingWindow)
                   << " ActiveId=0x" << std::hex << g.ActiveId
                   << " ActiveIdPreviousFrame=0x" << g.ActiveIdPreviousFrame
                   << " HoveredIdPreviousFrame=0x" << g.HoveredIdPreviousFrame
                   << std::dec
                   << " NavWindow=" << GetWindowDebugName(g.NavWindow);
            TraceDrawData(stream, drawData);
            TraceDrawDataGeometry(stream, drawData);
            TraceMainViewportState(stream);
            TraceNativeWindowGeometry(hwnd, stream);
            TraceWindowState("Viewport", stream);
            TraceWindowState("Log Console", stream);
            TraceWindowState("Scene Hierarchy", stream);
            TraceWindowState("Asset Browser", stream);
            TraceWindowState("Inspector", stream);
            AppendDebugUITraceLine(stream.str());
            previousState = state;
            bHasPreviousState = true;
        }

        void ConfigureImGuiStyle()
        {
            ImGui::StyleColorsDark();

            ImVec4* colors = ImGui::GetStyle().Colors;
            // Keep editor container backgrounds opaque over scene rendering while
            // preserving ImGui's default, softer hover/active item transitions.
            colors[ImGuiCol_WindowBg].w = 1.0f;
            colors[ImGuiCol_ChildBg] = colors[ImGuiCol_WindowBg];
            colors[ImGuiCol_PopupBg].w = 1.0f;
            colors[ImGuiCol_TitleBg].w = 1.0f;
            colors[ImGuiCol_TitleBgActive].w = 1.0f;
            colors[ImGuiCol_TitleBgCollapsed].w = 1.0f;
        }

        bool ShouldTraceNativeMessage(UINT message) noexcept
        {
            switch (message)
            {
            case WM_ENTERSIZEMOVE:
            case WM_EXITSIZEMOVE:
            case WM_SIZE:
            case WM_SIZING:
            case WM_MOVE:
            case WM_MOVING:
            case WM_WINDOWPOSCHANGING:
            case WM_WINDOWPOSCHANGED:
            case WM_NCCALCSIZE:
            case WM_PAINT:
            case WM_DISPLAYCHANGE:
            case WM_DPICHANGED:
                return true;
            default:
                return false;
            }
        }

        const char* NativeMessageName(UINT message) noexcept
        {
            switch (message)
            {
            case WM_ENTERSIZEMOVE:
                return "WM_ENTERSIZEMOVE";
            case WM_EXITSIZEMOVE:
                return "WM_EXITSIZEMOVE";
            case WM_SIZE:
                return "WM_SIZE";
            case WM_SIZING:
                return "WM_SIZING";
            case WM_MOVE:
                return "WM_MOVE";
            case WM_MOVING:
                return "WM_MOVING";
            case WM_WINDOWPOSCHANGING:
                return "WM_WINDOWPOSCHANGING";
            case WM_WINDOWPOSCHANGED:
                return "WM_WINDOWPOSCHANGED";
            case WM_NCCALCSIZE:
                return "WM_NCCALCSIZE";
            case WM_PAINT:
                return "WM_PAINT";
            case WM_DISPLAYCHANGE:
                return "WM_DISPLAYCHANGE";
            case WM_DPICHANGED:
                return "WM_DPICHANGED";
            default:
                return "Other";
            }
        }

        void TraceImGuiNativeMessage(HWND hwnd, UINT message, LRESULT result)
        {
            if (!IsDebugUITraceEnabled() || !ShouldTraceNativeMessage(message))
            {
                return;
            }

            std::ostringstream stream;
            stream << "[DebugUI][ImGuiMessage]"
                   << " Message=" << NativeMessageName(message)
                   << " MessageId=0x" << std::hex << message
                   << " Result=0x" << result
                   << std::dec;
            TraceNativeWindowGeometry(hwnd, stream);
            AppendDebugUITraceLine(stream.str());
        }
    }

    D3D12Device::D3D12Device(const Ant::RHI::DeviceDesc& desc)
        : m_bValidationRequired(desc.m_bRequireValidation)
    {
        EnableDebugLayer(desc);
        CreateFactory();
        CreateDevice();
        ConfigureValidation(desc);
        if (!desc.m_PipelineLibraryDirectory.empty())
        {
            DXGI_ADAPTER_DESC1 adapter{};
            if (m_Adapter && SUCCEEDED(m_Adapter->GetDesc1(&adapter)))
                m_Library = D3D12PipelineLibrary::Open(*m_Device.Get(), adapter, GetDriverVersion(),
                                                       desc.m_PipelineLibraryDirectory);
        }
        if (desc.m_bReuseProgramPipelines) m_Programs=Ant::MakeUnique<D3D12ProgramCache>();
        m_GraphicsQueue = std::make_shared<D3D12CommandQueue>(m_Device.Get());
        CreateShaderResourceDescriptorAllocators();
    }

    D3D12Device::~D3D12Device() noexcept
    {
        if (m_GraphicsQueue)
        {
            RunCleanupNoThrow([this]() { m_GraphicsQueue->WaitForIdle(); });
        }
        RunCleanupNoThrow([this]() { ShutdownImGui(); });
    }

    std::string D3D12Device::GetAdapterName() const
    {
        return m_AdapterName;
    }

    RHI::ProgramPipelineStats D3D12Device::GetProgramPipelineStats() const
    {
        return m_Programs ? m_Programs->Stats() : RHI::ProgramPipelineStats{};
    }

    std::string D3D12Device::GetDriverVersion() const
    {
        struct Module
        {
            HMODULE m_Handle = LoadLibraryExW(L"dxcore.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
            ~Module()
            {
                if (m_Handle)
                    FreeLibrary(m_Handle);
            }
        } module;
        if (!module.m_Handle)
            return {};
        using CreateDxCoreFactory = HRESULT(WINAPI*)(REFIID, void**);
        const auto create = reinterpret_cast<CreateDxCoreFactory>(
            GetProcAddress(module.m_Handle, "DXCoreCreateAdapterFactory"));
        ComPtr<IDXCoreAdapterFactory> factory;
        if (!create || FAILED(create(IID_PPV_ARGS(&factory))))
            return {};
        ComPtr<IDXCoreAdapter> adapter;
        if (FAILED(factory->GetAdapterByLuid(m_Device->GetAdapterLuid(), IID_PPV_ARGS(&adapter))))
            return {};
        std::uint64_t version = 0;
        if (FAILED(adapter->GetProperty(DXCoreAdapterProperty::DriverVersion, &version)))
            return {};
        return std::to_string((version >> 48) & 0xffff) + "." +
            std::to_string((version >> 32) & 0xffff) + "." +
            std::to_string((version >> 16) & 0xffff) + "." + std::to_string(version & 0xffff);
    }

    bool D3D12Device::SupportsShaderModel6() const noexcept
    {
        return Ant::D3D12::SupportsShaderModel6(m_Device.Get());
    }

    Ant::RHI::VideoMemoryUsage D3D12Device::QueryVideoMemoryUsage() const noexcept
    {
        ComPtr<IDXGIAdapter3> adapter;
        if (!m_Adapter || FAILED(m_Adapter.As(&adapter)))
            return {};
        DXGI_QUERY_VIDEO_MEMORY_INFO local{}, nonLocal{};
        if (FAILED(adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &local)))
            return {};
        (void)adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &nonLocal);
        return {local.CurrentUsage, local.Budget, nonLocal.CurrentUsage, true};
    }

    Ant::UniquePtr<Ant::RHI::IRHISwapChain> D3D12Device::CreateSwapChain(
        const Ant::RHI::SwapChainDesc& desc)
    {
        return Ant::MakeUnique<D3D12SwapChain>(
            m_Factory.Get(),
            m_Device.Get(),
            m_GraphicsQueue,
            desc);
    }

    Ant::UniquePtr<Ant::RHI::IRHICommandList> D3D12Device::CreateCommandList()
    {
        return Ant::MakeUnique<D3D12CommandList>(
            m_Device.Get(), m_GraphicsQueue, m_Library);
    }

    Ant::UniquePtr<Ant::RHI::IRHIBuffer> D3D12Device::CreateBuffer(
        const Ant::RHI::BufferDesc& desc,
        const Ant::RHI::BufferInitialData* initialData)
    {
        return Ant::MakeUnique<D3D12Buffer>(
            m_Device.Get(),
            m_GraphicsQueue,
            desc,
            initialData);
    }

    bool D3D12Device::UploadStreamedBufferRange(RHI::IRHIBuffer& buffer, std::uint64_t offset,
                                               std::span<const std::byte> bytes, bool wait)
    {
        auto* native = dynamic_cast<D3D12Buffer*>(&buffer);
        if (!native || native->GetOwnerQueue() != m_GraphicsQueue.get())
            throw std::invalid_argument("Streamed buffer upload requires a buffer from this D3D12 device");
        return native->UploadStreamedRange(offset, bytes, wait);
    }

    Ant::UniquePtr<RHI::IRHIPipeline> D3D12Device::CreateComputePipeline(const RHI::ComputePipelineDesc& desc)
    {
        if (m_Programs) return m_Programs->Acquire(*m_Device.Get(),desc,m_Library.get());
        return Ant::MakeUnique<D3D12ProgrammablePipeline>(*m_Device.Get(), desc, m_Library.get());
    }

    Ant::UniquePtr<RHI::IRHIPipeline> D3D12Device::CreateGraphicsPipeline(const RHI::GraphicsPipelineDesc& desc)
    {
        if (m_Programs) return m_Programs->Acquire(*m_Device.Get(),desc,m_Library.get());
        return Ant::MakeUnique<D3D12ProgrammablePipeline>(*m_Device.Get(), desc, m_Library.get());
    }

    std::uint64_t D3D12Device::GetAllocationBytes(const RHI::TextureDesc& desc) const noexcept
    {
        const auto native = DescribeTexture(desc);
        return m_Device->GetResourceAllocationInfo(0, 1, &native).SizeInBytes;
    }

    std::uint64_t D3D12Device::GetAllocationBytes(const RHI::BufferDesc& desc) const noexcept
    {
        const auto native = DescribeBuffer(desc);
        return m_Device->GetResourceAllocationInfo(0, 1, &native).SizeInBytes;
    }

    Ant::UniquePtr<Ant::RHI::IRHITexture> D3D12Device::CreateTexture(
        const Ant::RHI::TextureDesc& desc,
        const Ant::RHI::TextureInitialData* initialData)
    {
        return Ant::MakeUnique<D3D12Texture>(
            m_Device.Get(),
            m_GraphicsQueue,
            *this,
            desc,
            initialData);
    }

    Ant::UniquePtr<RHI::IRHIStreamedTextureUpload> D3D12Device::BeginStreamedTextureUpload(
        const RHI::TextureDesc& desc, const RHI::TextureInitialData& initialData)
    {
        return BeginD3D12StreamedTextureUpload(m_Device.Get(), m_GraphicsQueue, *this, desc, initialData);
    }

    Ant::UniquePtr<Ant::RHI::IRHISampler> D3D12Device::CreateSampler(
        const Ant::RHI::SamplerDesc& desc)
    {
        return Ant::MakeUnique<D3D12Sampler>(desc);
    }

    Ant::RHI::IRHICommandQueue& D3D12Device::GetGraphicsQueue()
    {
        return *m_GraphicsQueue;
    }

    bool D3D12Device::IsValidationAvailable() const noexcept
    {
        return m_bDebugLayerEnabled && m_InfoQueue != nullptr;
    }

    Ant::Status D3D12Device::CheckValidationErrors()
    {
        if (m_InfoQueue == nullptr)
        {
            return m_bValidationRequired
                ? Ant::Status::Failure("D3D12 validation unavailable: InfoQueue is missing")
                : Ant::Status::Success();
        }

        const UINT64 messageCount =
            m_InfoQueue->GetNumStoredMessagesAllowedByRetrievalFilter();
        std::string firstError;
        for (UINT64 messageIndex = 0; messageIndex < messageCount; ++messageIndex)
        {
            SIZE_T messageSize = 0;
            HRESULT result = m_InfoQueue->GetMessage(messageIndex, nullptr, &messageSize);
            if (FAILED(result) || messageSize < sizeof(D3D12_MESSAGE))
            {
                m_InfoQueue->ClearStoredMessages();
                return Ant::Status::Failure(
                    "D3D12 validation InfoQueue message retrieval failed");
            }

            std::vector<std::byte> messageStorage(messageSize);
            auto* message = reinterpret_cast<D3D12_MESSAGE*>(messageStorage.data());
            result = m_InfoQueue->GetMessage(messageIndex, message, &messageSize);
            if (FAILED(result))
            {
                m_InfoQueue->ClearStoredMessages();
                return Ant::Status::Failure(
                    "D3D12 validation InfoQueue message retrieval failed");
            }

            if (message->Severity != D3D12_MESSAGE_SEVERITY_ERROR &&
                message->Severity != D3D12_MESSAGE_SEVERITY_CORRUPTION)
            {
                continue;
            }

            const char* severity =
                message->Severity == D3D12_MESSAGE_SEVERITY_CORRUPTION
                    ? "corruption"
                    : "error";
            firstError =
                "D3D12 validation " + std::string(severity) +
                " id=" + std::to_string(static_cast<unsigned int>(message->ID)) +
                ": " +
                (message->pDescription != nullptr ? message->pDescription : "no description");
            break;
        }
        m_InfoQueue->ClearStoredMessages();

        return firstError.empty()
            ? Ant::Status::Success()
            : Ant::Status::Failure(std::move(firstError));
    }

    ID3D12Device* D3D12Device::GetNativeDevice() const noexcept
    {
        return m_Device.Get();
    }

    bool D3D12Device::InitializeImGui(
        void* nativeWindowHandle,
        Ant::RHI::IRHISwapChain& swapChain,
        std::string_view debugUIIniFilename)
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
        m_ImGuiIniFilename = std::string(debugUIIniFilename);
        if (m_ImGuiIniFilename.empty())
        {
            m_ImGuiIniFilename = "DebugUI.ini";
        }
        io.IniFilename = m_ImGuiIniFilename.c_str();
        ConfigureImGuiStyle();

        m_ImGuiWindowHandle = static_cast<HWND>(nativeWindowHandle);

        if (!ImGui_ImplWin32_Init(nativeWindowHandle))
        {
            ImGui::DestroyContext(context);
            m_ImGuiContext = nullptr;
            m_ImGuiWindowHandle = nullptr;
            return false;
        }

        ImGui_ImplDX12_InitInfo initInfo;
        initInfo.Device = m_Device.Get();
        initInfo.CommandQueue = m_GraphicsQueue->GetNativeQueue();
        initInfo.NumFramesInFlight = static_cast<int>(
            std::max<std::size_t>(
                d3d12SwapChain->GetBackBufferCount(),
                D3D12CommandList::FrameResourceCount));
        initInfo.RTVFormat = d3d12SwapChain->GetFormat();
        initInfo.DSVFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;
        initInfo.UserData = this;
        initInfo.SrvDescriptorHeap = m_ImGuiSrvAllocator.GetHeap();
        initInfo.SrvDescriptorAllocFn = [](ImGui_ImplDX12_InitInfo* info,
                                           D3D12_CPU_DESCRIPTOR_HANDLE* outCpuDescriptor,
                                           D3D12_GPU_DESCRIPTOR_HANDLE* outGpuDescriptor)
        {
            static_cast<D3D12Device*>(info->UserData)->AllocateImGuiShaderResourceDescriptor(
                outCpuDescriptor,
                outGpuDescriptor);
        };
        initInfo.SrvDescriptorFreeFn = [](ImGui_ImplDX12_InitInfo* info,
                                          D3D12_CPU_DESCRIPTOR_HANDLE cpuDescriptor,
                                          D3D12_GPU_DESCRIPTOR_HANDLE gpuDescriptor)
        {
            static_cast<D3D12Device*>(info->UserData)->FreeImGuiShaderResourceDescriptor(
                cpuDescriptor,
                gpuDescriptor);
        };

        if (!ImGui_ImplDX12_Init(&initInfo))
        {
            ImGui_ImplWin32_Shutdown();
            ImGui::DestroyContext(context);
            m_ImGuiContext = nullptr;
            m_ImGuiWindowHandle = nullptr;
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
        {
            ImGuiDisplay::NativePointer native;
            ImGui_ImplWin32_NewFrame();
        }
        ImGuiDisplay::NewFrame();
        m_bImGuiFrameActive = true;
    }

    void D3D12Device::EndImGuiFrame()
    {
        if (!m_bImGuiInitialized || !m_bImGuiFrameActive)
        {
            return;
        }

        ImGui::SetCurrentContext(static_cast<ImGuiContext*>(m_ImGuiContext));
        ImGui::EndFrame();
        FreeImGuiImageDescriptors(std::move(m_PendingImGuiImageDescriptors), 0);
        m_PendingImGuiImageDescriptors.clear();
        m_PendingImGuiImageResources.clear();
        m_bImGuiFrameActive = false;
    }

    bool D3D12Device::DrawImGuiImage(
        const Ant::RHI::IRHIShaderResourceView& view,
        float width,
        float height)
    {
        if (!m_bImGuiInitialized || width <= 0.0f || height <= 0.0f)
        {
            return false;
        }

        const auto* d3d12View = dynamic_cast<const D3D12ShaderResourceView*>(&view);
        if (d3d12View == nullptr)
        {
            return false;
        }
        const auto* d3d12Texture = dynamic_cast<const D3D12Texture*>(&d3d12View->GetTexture());
        if (d3d12Texture == nullptr || d3d12Texture->GetResource() == nullptr)
        {
            return false;
        }
        const D3D12Texture& texture = *d3d12Texture;

        RetireImGuiShaderResourceDescriptors();
        const D3D12ShaderVisibleDescriptor imageDescriptor =
            m_ImGuiSrvAllocator.Allocate();

        d3d12View->WriteDescriptor(m_Device.Get(), imageDescriptor.m_Cpu);

        m_PendingImGuiImageDescriptors.push_back(imageDescriptor);
        m_PendingImGuiImageResources.push_back(texture.GetResourceRef());
        ImGui::Image(
            static_cast<ImTextureID>(imageDescriptor.m_Gpu.ptr),
            ImVec2(width, height));
        return true;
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
        m_bImGuiFrameActive = false;
        TraceImGuiFrame(m_ImGuiWindowHandle);

        ID3D12DescriptorHeap* descriptorHeaps[] = {m_ImGuiSrvAllocator.GetHeap()};
        ID3D12GraphicsCommandList* nativeCommandList = d3d12CommandList->GetNativeCommandList();
        nativeCommandList->SetDescriptorHeaps(1, descriptorHeaps);
        ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(), nativeCommandList);

        if (!m_PendingImGuiImageDescriptors.empty())
        {
            std::vector<D3D12ShaderVisibleDescriptor> imageDescriptors =
                std::move(m_PendingImGuiImageDescriptors);
            std::vector<ComPtr<ID3D12Resource>> imageResources =
                std::move(m_PendingImGuiImageResources);
            m_PendingImGuiImageDescriptors.clear();
            m_PendingImGuiImageResources.clear();
            d3d12CommandList->AddSubmitCallback(
                [this,
                 imageDescriptors = std::move(imageDescriptors),
                 imageResources = std::move(imageResources)](
                    std::uint64_t fenceValue) mutable
                {
                    FreeImGuiImageDescriptors(std::move(imageDescriptors), fenceValue);
                    DeferImGuiImageResources(std::move(imageResources), fenceValue);
                });
        }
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
        ImGuiDisplay::NativePointer native;
        const LRESULT result = ImGui_ImplWin32_WndProcHandler(
            static_cast<HWND>(nativeWindowHandle),
            static_cast<UINT>(message),
            static_cast<WPARAM>(wParam),
            static_cast<LPARAM>(lParam));
        TraceImGuiNativeMessage(
            static_cast<HWND>(nativeWindowHandle),
            static_cast<UINT>(message),
            result);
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
        if (m_bImGuiFrameActive)
        {
            EndImGuiFrame();
            ImGui::SetCurrentContext(static_cast<ImGuiContext*>(m_ImGuiContext));
        }
        ImGuiIO& io = ImGui::GetIO();
        if (m_bImGuiInitialized && io.IniFilename != nullptr)
        {
            ImGui::SaveIniSettingsToDisk(io.IniFilename);
        }

        if (io.BackendRendererUserData != nullptr)
        {
            ImGui_ImplDX12_Shutdown();
        }
        if (io.BackendPlatformUserData != nullptr)
        {
            ImGui_ImplWin32_Shutdown();
        }

        ImGui::DestroyContext(static_cast<ImGuiContext*>(m_ImGuiContext));
        m_ImGuiContext = nullptr;
        m_ImGuiWindowHandle = nullptr;
        m_ImGuiIniFilename.clear();
        FreeImGuiImageDescriptors(std::move(m_PendingImGuiImageDescriptors), 0);
        m_PendingImGuiImageDescriptors.clear();
        m_PendingImGuiImageResources.clear();
        for (const auto& descriptorEntry : m_ImGuiAllocatedDescriptors)
        {
            try
            {
                m_ImGuiSrvAllocator.Free(descriptorEntry.second);
            }
            catch (...)
            {
            }
        }
        m_ImGuiAllocatedDescriptors.clear();
        m_bImGuiInitialized = false;
    }

    void D3D12Device::EnableDebugLayer(const Ant::RHI::DeviceDesc& desc)
    {
        if (desc.m_bRequireValidation && !desc.m_bEnableDebugLayer)
        {
            throw std::invalid_argument(
                "D3D12 validation is required but the debug layer was disabled");
        }
        if (!desc.m_bEnableDebugLayer)
        {
            return;
        }

        ComPtr<ID3D12Debug> debugController;
        if (FAILED(D3D12GetDebugInterface(IID_PPV_ARGS(&debugController))))
        {
            if (desc.m_bRequireValidation)
            {
                throw std::runtime_error(
                    "D3D12 validation unavailable: debug layer could not be created");
            }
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

    void D3D12Device::ConfigureValidation(const Ant::RHI::DeviceDesc& desc)
    {
        if (!m_bDebugLayerEnabled)
        {
            if (desc.m_bRequireValidation)
            {
                throw std::runtime_error(
                    "D3D12 validation unavailable: debug layer was not enabled");
            }
            return;
        }

        if (FAILED(m_Device.As(&m_InfoQueue)) || m_InfoQueue == nullptr)
        {
            if (desc.m_bRequireValidation)
            {
                throw std::runtime_error(
                    "D3D12 validation unavailable: InfoQueue could not be acquired");
            }
            return;
        }

        m_InfoQueue->ClearStoredMessages();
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

    void D3D12Device::CreateShaderResourceDescriptorAllocators()
    {
        m_RendererSrvAllocator->Initialize(
            m_Device.Get(),
            RendererSrvDescriptorCount,
            "Create renderer CPU SRV descriptor heap", false);
        m_ImGuiSrvAllocator.Initialize(
            m_Device.Get(),
            ImGuiSrvDescriptorCount,
            "Create ImGui SRV descriptor heap");
    }

    D3D12ShaderVisibleDescriptor D3D12Device::AllocateShaderResourceDescriptor()
    {
        return m_RendererSrvAllocator->Allocate();
    }

    void D3D12Device::FreeShaderResourceDescriptor(D3D12ShaderVisibleDescriptor descriptor)
    {
        m_RendererSrvAllocator->Free(descriptor);
    }

    void D3D12Device::AllocateImGuiShaderResourceDescriptor(
        D3D12_CPU_DESCRIPTOR_HANDLE* outCpuDescriptor,
        D3D12_GPU_DESCRIPTOR_HANDLE* outGpuDescriptor)
    {
        if (outCpuDescriptor == nullptr || outGpuDescriptor == nullptr)
        {
            throw std::runtime_error("D3D12 ImGui descriptor allocation requires output handles");
        }

        const D3D12ShaderVisibleDescriptor descriptor = m_ImGuiSrvAllocator.Allocate();
        *outCpuDescriptor = descriptor.m_Cpu;
        *outGpuDescriptor = descriptor.m_Gpu;
        m_ImGuiAllocatedDescriptors[descriptor.m_Gpu.ptr] = descriptor;
    }

    void D3D12Device::FreeImGuiShaderResourceDescriptor(
        D3D12_CPU_DESCRIPTOR_HANDLE cpuDescriptor,
        D3D12_GPU_DESCRIPTOR_HANDLE gpuDescriptor)
    {
        const auto descriptorIt = m_ImGuiAllocatedDescriptors.find(gpuDescriptor.ptr);
        if (descriptorIt == m_ImGuiAllocatedDescriptors.end() ||
            descriptorIt->second.m_Cpu.ptr != cpuDescriptor.ptr)
        {
            throw std::runtime_error("D3D12 ImGui bridge attempted to free an invalid SRV descriptor");
        }

        m_ImGuiSrvAllocator.Free(descriptorIt->second);
        m_ImGuiAllocatedDescriptors.erase(descriptorIt);
    }

    void D3D12Device::FreeImGuiImageDescriptors(
        std::vector<D3D12ShaderVisibleDescriptor> descriptors,
        std::uint64_t fenceValue) noexcept
    {
        for (const D3D12ShaderVisibleDescriptor& descriptor : descriptors)
        {
            try
            {
                m_ImGuiSrvAllocator.DeferredFree(descriptor, fenceValue);
            }
            catch (...)
            {
            }
        }
        RetireImGuiShaderResourceDescriptors();
    }

    void D3D12Device::DeferImGuiImageResources(
        std::vector<ComPtr<ID3D12Resource>> resources,
        std::uint64_t fenceValue) noexcept
    {
        if (m_GraphicsQueue == nullptr || fenceValue == 0)
        {
            return;
        }

        for (ComPtr<ID3D12Resource>& resource : resources)
        {
            if (resource == nullptr)
            {
                continue;
            }

            ComPtr<IUnknown> object;
            if (SUCCEEDED(resource.As(&object)))
            {
                m_GraphicsQueue->DeferredDelete(std::move(object), fenceValue);
            }
        }
    }

    void D3D12Device::RetireImGuiShaderResourceDescriptors()
    {
        if (m_GraphicsQueue == nullptr)
        {
            return;
        }

        m_ImGuiSrvAllocator.Retire(m_GraphicsQueue->GetCompletedFenceValue());
    }
}
