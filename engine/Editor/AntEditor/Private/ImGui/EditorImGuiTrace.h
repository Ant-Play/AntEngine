#pragma once

#include <string>
#include <string_view>

#if defined(_WIN32)
#include <Windows.h>
#include <imgui.h>

#include <fstream>
#include <sstream>
#endif

namespace Ant::Editor::ImGuiTrace
{
#if defined(_WIN32)
    inline constexpr const char* TraceEnvironmentVariable = "ANT_DEBUGUI_TRACE";
    inline constexpr const char* TraceFileName = "AntEditorDebugUITrace.log";

    inline bool IsEnabled()
    {
        static const bool bEnabled = []
        {
            char value[32] = {};
            const DWORD length = GetEnvironmentVariableA(
                TraceEnvironmentVariable,
                value,
                static_cast<DWORD>(sizeof(value)));
            return length > 0 && !(value[0] == '0' && value[1] == '\0');
        }();
        return bEnabled;
    }

    inline void AppendLine(const std::string& line)
    {
        if (!IsEnabled())
        {
            return;
        }

        static bool bWroteHeader = false;
        std::ofstream trace(TraceFileName, std::ios::app);
        if (trace && !bWroteHeader)
        {
            trace << "=== AntEditor panel item trace enabled by "
                  << TraceEnvironmentVariable << " ===\n";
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

    // Optional in-process observer for deterministic offscreen input tests.
    // The target is scoped to the calling UI thread and never writes a log.
    struct Observer
    {
        void* instance=nullptr;
        void (*item)(void*,std::string_view,std::string_view,std::string_view)=nullptr;
    };
    inline thread_local Observer current;

    inline void TraceLastItem(
        const char* panelName,
        const char* itemName,
        std::string_view label = {})
    {
        if(current.item) current.item(current.instance,panelName,itemName,label);
        if (!IsEnabled())
        {
            return;
        }

        const ImVec2 rectMin = ImGui::GetItemRectMin();
        const ImVec2 rectMax = ImGui::GetItemRectMax();
        const ImGuiIO& io = ImGui::GetIO();

        std::ostringstream stream;
        stream << "[DebugUI][Item]"
               << " Frame=" << ImGui::GetFrameCount()
               << " Panel=\"" << panelName << '"'
               << " Item=\"" << itemName << '"'
               << " Label=\"" << label << '"'
               << " Hovered=" << ImGui::IsItemHovered()
               << " Active=" << ImGui::IsItemActive()
               << " Focused=" << ImGui::IsItemFocused()
               << " Edited=" << ImGui::IsItemEdited()
               << " Activated=" << ImGui::IsItemActivated()
               << " Deactivated=" << ImGui::IsItemDeactivated()
               << " Rect=(" << rectMin.x << ',' << rectMin.y
               << ")-(" << rectMax.x << ',' << rectMax.y << ')'
               << " Mouse=(" << io.MousePos.x << ',' << io.MousePos.y << ')'
               << " MouseDown0=" << io.MouseDown[0]
               << " WantCaptureMouse=" << io.WantCaptureMouse;
        AppendLine(stream.str());
    }
#else
    inline void TraceLastItem(
        const char*,
        const char*,
        std::string_view = {})
    {
    }
#endif
}
