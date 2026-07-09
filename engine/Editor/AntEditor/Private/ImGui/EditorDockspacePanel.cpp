#include "EditorImGuiPanels.h"

#include "DebugUIPanel.h"
#include "EditorContext.h"
#include "EditorImGuiTrace.h"

#include <array>
#include <cstdio>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>

#if defined(_WIN32)
#include <imgui.h>
#include <imgui_internal.h>
#endif

namespace Ant::Editor
{
    namespace
    {
#if defined(_WIN32)
        constexpr const char* EditorDockspaceIdName = "AntEditorDockSpaceV2";

        void BuildDefaultEditorDockspaceLayout(
            ImGuiID dockspaceId,
            const ImVec2& dockspacePos,
            const ImVec2& dockspaceSize)
        {
            if (dockspaceSize.x <= 0.0f || dockspaceSize.y <= 0.0f)
            {
                return;
            }

            ImGui::DockBuilderRemoveNode(dockspaceId);
            ImGui::DockBuilderAddNode(dockspaceId, ImGuiDockNodeFlags_DockSpace);
            ImGui::DockBuilderSetNodePos(dockspaceId, dockspacePos);
            ImGui::DockBuilderSetNodeSize(dockspaceId, dockspaceSize);

            ImGuiID mainDockId = dockspaceId;
            ImGuiID bottomDockId = 0;
            ImGui::DockBuilderSplitNode(
                mainDockId,
                ImGuiDir_Down,
                0.26f,
                &bottomDockId,
                &mainDockId);

            ImGuiID leftDockId = 0;
            ImGui::DockBuilderSplitNode(
                mainDockId,
                ImGuiDir_Left,
                0.20f,
                &leftDockId,
                &mainDockId);

            ImGuiID rightDockId = 0;
            ImGui::DockBuilderSplitNode(
                mainDockId,
                ImGuiDir_Right,
                0.18f,
                &rightDockId,
                &mainDockId);

            ImGui::DockBuilderDockWindow("Viewport", mainDockId);
            ImGui::DockBuilderDockWindow("Asset Browser", leftDockId);
            ImGui::DockBuilderDockWindow("Inspector", leftDockId);
            ImGui::DockBuilderDockWindow("Scene Hierarchy", rightDockId);
            ImGui::DockBuilderDockWindow("Log Console", bottomDockId);
            ImGui::DockBuilderDockWindow("Diagnostics Reports", bottomDockId);
            ImGui::DockBuilderDockWindow("Log Categories", bottomDockId);
            ImGui::DockBuilderDockWindow("Ensures", bottomDockId);
            ImGui::DockBuilderFinish(dockspaceId);
        }

        float GetPositiveSizeRef(const ImGuiDockNode& node, int axis)
        {
            const float sizeRef = node.SizeRef[axis];
            if (sizeRef > 0.0f)
            {
                return sizeRef;
            }

            const float size = node.Size[axis];
            return size > 0.0f ? size : 1.0f;
        }

        void NormalizeSplitSizeRefs(ImGuiDockNode& node, const ImVec2& nodeSize)
        {
            if (node.IsLeafNode())
            {
                return;
            }

            ImGuiDockNode* child0 = node.ChildNodes[0];
            ImGuiDockNode* child1 = node.ChildNodes[1];
            if (child0 == nullptr || child1 == nullptr)
            {
                return;
            }

            const int axis = static_cast<int>(node.SplitAxis);
            const int crossAxis = axis == ImGuiAxis_X ? ImGuiAxis_Y : ImGuiAxis_X;
            const float separatorSize = ImGui::GetStyle().DockingSeparatorSize;
            const float availableSize = ImMax(nodeSize[axis] - separatorSize, 2.0f);
            const float child0Ref = GetPositiveSizeRef(*child0, axis);
            const float child1Ref = GetPositiveSizeRef(*child1, axis);
            const float totalRef = child0Ref + child1Ref;
            const float child0Ratio = totalRef > 0.0f ? child0Ref / totalRef : 0.5f;

            ImVec2 child0Size = nodeSize;
            ImVec2 child1Size = nodeSize;
            child0Size[axis] = ImClamp(ImTrunc(availableSize * child0Ratio + 0.5f), 1.0f, availableSize - 1.0f);
            child1Size[axis] = availableSize - child0Size[axis];
            child0Size[crossAxis] = nodeSize[crossAxis];
            child1Size[crossAxis] = nodeSize[crossAxis];

            child0->SizeRef[axis] = child0Size[axis];
            child1->SizeRef[axis] = child1Size[axis];
            child0->SizeRef[crossAxis] = child0Size[crossAxis];
            child1->SizeRef[crossAxis] = child1Size[crossAxis];

            NormalizeSplitSizeRefs(*child0, child0Size);
            NormalizeSplitSizeRefs(*child1, child1Size);
        }

        void NormalizeEditorDockspaceSizeRefs(ImGuiDockNode& dockspaceNode, const ImVec2& dockspaceSize)
        {
            if (dockspaceSize.x <= 0.0f || dockspaceSize.y <= 0.0f)
            {
                return;
            }

            dockspaceNode.Size = dockspaceSize;
            dockspaceNode.SizeRef = dockspaceSize;
            NormalizeSplitSizeRefs(dockspaceNode, dockspaceSize);
        }

        void TraceOptionalWindow(
            std::ostringstream& stream,
            const char* label,
            const ImGuiWindow* window)
        {
            if (window == nullptr)
            {
                stream << ' ' << label << "=null";
                return;
            }

            stream << ' ' << label
                   << " Pos=(" << window->Pos.x << ',' << window->Pos.y << ')'
                   << " Size=(" << window->Size.x << ',' << window->Size.y << ')';
        }

        void TraceOptionalDockNode(std::ostringstream& stream, const ImGuiDockNode* dockNode)
        {
            if (dockNode == nullptr)
            {
                stream << " DockNode=null";
                return;
            }

            stream << " DockNodeId=0x" << std::hex << dockNode->ID << std::dec
                   << " DockNodePos=(" << dockNode->Pos.x << ',' << dockNode->Pos.y << ')'
                   << " DockNodeSize=(" << dockNode->Size.x << ',' << dockNode->Size.y << ')'
                   << " DockNodeHost="
                   << (dockNode->HostWindow != nullptr ? dockNode->HostWindow->Name : "null")
                   << " DockNodeState=" << static_cast<int>(dockNode->State)
                   << " DockNodeLastFrameAlive=" << dockNode->LastFrameAlive
                   << " DockNodeLastFrameActive=" << dockNode->LastFrameActive;
        }

        void TraceDockspaceGeometry(
            const ImGuiViewport& viewport,
            const ImVec2& dockspacePos,
            const ImVec2& dockspaceSize,
            std::string_view dockspaceWindowName,
            ImGuiID dockspaceId)
        {
            if (!Ant::Editor::ImGuiTrace::IsEnabled())
            {
                return;
            }

            const ImGuiWindow* menuBarWindow = ImGui::FindWindowByName("##MainMenuBar");
            const ImGuiWindow* hostWindow = ImGui::FindWindowByName(dockspaceWindowName.data());
            const ImGuiDockNode* dockNode = ImGui::DockBuilderGetNode(dockspaceId);

            std::ostringstream stream;
            stream << "[DebugUI][Dockspace]"
                   << " Frame=" << ImGui::GetFrameCount()
                   << " ViewportPos=(" << viewport.Pos.x << ',' << viewport.Pos.y << ')'
                   << " ViewportSize=(" << viewport.Size.x << ',' << viewport.Size.y << ')'
                   << " ViewportWorkPos=(" << viewport.WorkPos.x << ',' << viewport.WorkPos.y << ')'
                   << " ViewportWorkSize=(" << viewport.WorkSize.x << ',' << viewport.WorkSize.y << ')'
                   << " RequestedPos=(" << dockspacePos.x << ',' << dockspacePos.y << ')'
                   << " RequestedSize=(" << dockspaceSize.x << ',' << dockspaceSize.y << ')'
                   << " FrameHeight=" << ImGui::GetFrameHeight();
            TraceOptionalWindow(stream, "MenuBarWindow", menuBarWindow);
            TraceOptionalWindow(stream, "HostWindow", hostWindow);
            if (hostWindow != nullptr)
            {
                stream << " HostWindowPos=(" << hostWindow->Pos.x << ',' << hostWindow->Pos.y << ')'
                       << " HostWindowSize=(" << hostWindow->Size.x << ',' << hostWindow->Size.y << ')';
            }
            TraceOptionalDockNode(stream, dockNode);

            static std::string previousLine;
            std::string line = stream.str();
            if (line != previousLine)
            {
                Ant::Editor::ImGuiTrace::AppendLine(line);
                previousLine = std::move(line);
            }
        }
#endif

        class EditorDockspacePanel final : public Ant::DebugUI::IDebugUIPanel
        {
        public:
            explicit EditorDockspacePanel(EditorContext& context)
                : m_Context(context)
            {
            }

            std::string_view GetName() const noexcept override
            {
                return "Dockspace";
            }

            void Draw(const Ant::DebugUI::DebugUIFrameContext& context) override
            {
                (void)context;
#if defined(_WIN32)
                ImGuiViewport* viewport = ImGui::GetMainViewport();

                if (ImGui::BeginMainMenuBar())
                {
                    ImGui::TextUnformatted("AntEditor");
                    if (ImGui::BeginMenu("Window"))
                    {
                        if (ImGui::MenuItem("Reset Layout"))
                        {
                            m_bRequestLayoutReset = true;
                        }
                        ImGui::EndMenu();
                    }
                    ImGui::EndMainMenuBar();
                }

                const ImVec2 dockspacePos = viewport->WorkPos;
                const ImVec2 dockspaceSize = viewport->WorkSize;
                ImGui::SetNextWindowPos(dockspacePos);
                ImGui::SetNextWindowSize(dockspaceSize);
                ImGui::SetNextWindowViewport(viewport->ID);

                constexpr ImGuiWindowFlags dockspaceFlags =
                    ImGuiWindowFlags_NoTitleBar |
                    ImGuiWindowFlags_NoCollapse |
                    ImGuiWindowFlags_NoResize |
                    ImGuiWindowFlags_NoMove |
                    ImGuiWindowFlags_NoDocking |
                    ImGuiWindowFlags_NoBringToFrontOnFocus |
                    ImGuiWindowFlags_NoNavFocus |
                    ImGuiWindowFlags_NoSavedSettings;

                std::array<char, 32> dockspaceWindowName{};
                std::snprintf(
                    dockspaceWindowName.data(),
                    dockspaceWindowName.size(),
                    "WindowOverViewport_%08X",
                    viewport->ID);

                ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
                ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
                const bool bDockspaceOpen = ImGui::Begin(
                    dockspaceWindowName.data(),
                    nullptr,
                    dockspaceFlags);
                ImGui::PopStyleVar(3);

                (void)bDockspaceOpen;
                const ImGuiID dockspaceId = ImGui::GetID(EditorDockspaceIdName);
                if (m_bRequestLayoutReset || ImGui::DockBuilderGetNode(dockspaceId) == nullptr)
                {
                    BuildDefaultEditorDockspaceLayout(dockspaceId, dockspacePos, dockspaceSize);
                    m_bRequestLayoutReset = false;
                }
                if (ImGuiDockNode* dockspaceNode = ImGui::DockBuilderGetNode(dockspaceId))
                {
                    NormalizeEditorDockspaceSizeRefs(*dockspaceNode, dockspaceSize);
                }
                ImGui::DockSpace(dockspaceId, ImVec2(0.0f, 0.0f));
                TraceDockspaceGeometry(
                    *viewport,
                    dockspacePos,
                    dockspaceSize,
                    dockspaceWindowName.data(),
                    dockspaceId);
                ImGui::End();
#endif
            }

        private:
            EditorContext& m_Context;
            bool m_bRequestLayoutReset = false;
        };
    }

    Ant::UniquePtr<Ant::DebugUI::IDebugUIPanel> CreateEditorDockspacePanel(EditorContext& context)
    {
        return Ant::MakeUnique<EditorDockspacePanel>(context);
    }
}
