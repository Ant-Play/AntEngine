#include "EditorImGuiPanels.h"

#include "DebugUIPanel.h"
#include "EditorContext.h"
#include "EditorUI.h"
#include "EditorViewportComparison.h"
#include "EditorQuickFind.h"
#include "EditorReferenceViewer.h"
#include "EditorPlayerPanel.h"
#include "EditorSimulationReview.h"
#include "EditorSequencePanel.h"
#include "EditorWorkbench.h"
#include "EditorPlacement.h"
#include "EditorThumbnails.h"
#include "EditorAssetViewer.h"
#include "EditorProjectBrowser.h"
#include "EditorImGuiTrace.h"
#include "EditorSceneDialogs.h"
#include "Actor.h"
#include "StaticMeshAsset.h"
#include "StaticMeshComponent.h"
#include "Serialization/Json.h"
#include <fstream>
#include <functional>
#ifdef GetObject
#undef GetObject
#endif

#include <array>
#include <algorithm>
#include <cstdio>
#include <cstring>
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
        constexpr const char* EditorDockspaceIdName = "AntEditorDockSpaceV3";

        void BuildDefaultEditorDockspaceLayout(
            ImGuiID dockspaceId,
            const ImVec2& dockspacePos,
            const ImVec2& dockspaceSize,
            const EditorSceneDialogs::Preset& saved)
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
            ImGuiID rightDockId=0, detailsDockId=0, bottomDockId=0;
            const auto width=saved.side?std::clamp(saved.side*.001f,.11f,.61f):std::clamp(346.f/dockspaceSize.x,.23f,.39f);
            const auto sideWidth=std::clamp(width,std::min(.39f,260.f/dockspaceSize.x),
                std::max(.39f,1.f-400.f/dockspaceSize.x));
            const auto content=saved.content?saved.content*.001f:std::clamp(221.f/dockspaceSize.y,.27f,.33f);
            ImGui::DockBuilderSplitNode(mainDockId,saved.sidebarLeft?ImGuiDir_Left:ImGuiDir_Right,
                sideWidth,&rightDockId,&mainDockId);
            ImGui::DockBuilderSplitNode(rightDockId,ImGuiDir_Down,std::clamp(saved.inspector*.001f,.22f,.77f),&detailsDockId,&rightDockId);
            ImGui::DockBuilderSplitNode(mainDockId,ImGuiDir_Down,std::clamp(content,.14f,.62f),&bottomDockId,&mainDockId);
            ImGui::DockBuilderDockWindow("Viewport", mainDockId);
            if(auto* viewport=ImGui::DockBuilderGetNode(mainDockId))
                viewport->LocalFlags |= ImGuiDockNodeFlags_AutoHideTabBar;
            ImGui::DockBuilderDockWindow("Asset Browser", bottomDockId);
            ImGui::DockBuilderDockWindow("Inspector", detailsDockId);
            ImGui::DockBuilderDockWindow("Scene Hierarchy", rightDockId);
            for(auto id:{rightDockId,detailsDockId})
                if(auto* panel=ImGui::DockBuilderGetNode(id))
                    panel->LocalFlags |= ImGuiDockNodeFlags_AutoHideTabBar;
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
            EditorDockspacePanel(EditorContext& context, EditorSceneDialogs& dialogs)
                : m_Context(context)
                , m_Dialogs(dialogs)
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
                m_Dialogs.SyncProjectTools();
                if(auto& failure=m_Context.AssetViewer().m_Error;!failure.empty())
                    m_Dialogs.Report(Ant::Status::Failure(std::exchange(failure,{})));
                // Asset selectors and the details view also use thumbnails
                // while the drawer itself is closed.
                if(auto* previews=m_Context.GetProjectBrowser().Thumbnails())
                {
                    const auto& assets=m_Context.GetAssetBrowserModel();
                    if(m_ThumbnailRevision!=assets.Revision() || m_Thumbnails!=previews)
                    {
                        m_ThumbnailRevision=assets.Revision();
                        m_Thumbnails=previews;
                        previews->SetSources(assets.GetEntries());
                    }
                    previews->Flush();
                }
                if(!m_Context.m_CaptureNotice.empty())
                    m_Dialogs.m_Notification=std::exchange(m_Context.m_CaptureNotice,{});
                if(!m_Context.m_CaptureError.empty())
                    m_Dialogs.Report(Ant::Status::Failure(std::exchange(m_Context.m_CaptureError,{})));
                if(m_Saves!=m_Dialogs.m_SaveCount)
                {
                    m_Saves=m_Dialogs.m_SaveCount;
                    m_Context.m_PreviewAfterSave=m_Context.GetDocument().GetSceneId();
                    m_Dialogs.m_Notification="Scene saved";
                }
                if(!m_Dialogs.m_Notification.empty())
                {
                    m_Notification=std::exchange(m_Dialogs.m_Notification,{});
                    m_SaveTime=ImGui::GetTime();
                }
                ImGuiViewport* viewport = ImGui::GetMainViewport();

                ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{9,8});
                ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,{8,5});
                if (ImGui::BeginMainMenuBar())
                {
                    using namespace UI;
                    const float width=ImGui::GetWindowWidth();
                    const auto p=ImGui::GetCursorScreenPos();
                    Icon(*ImGui::GetWindowDrawList(),Glyph::Mark,{p.x+16,p.y+16},25,Accent);
                    ImGui::Dummy({30,24});
                    if (width>820)
                    {
                        ImGui::PushFont(Strong(),19.f);
                        ImGui::TextUnformatted("AntEditor");
                        ImGui::PopFont();
                        ImGui::Dummy({9,1});
                    }
                    DrawMenus();
                    if (ImGui::BeginMenu("Window"))
                    {
                        const bool openShelf=PlacePanelWidth(m_Dialogs,width)>65;
                        if(ImGui::MenuItem("Place Actors",nullptr,openShelf))
                            m_Dialogs.SetPlace(!openShelf);
                        if(ImGui::MenuItem("Four views",m_Dialogs.m_Bindings.Label(EditorAction::FourViews),m_Dialogs.m_QuadView,!m_Context.IsPlaying() && !m_Context.GetDocument().IsTransactionActive()))
                        {
                            m_Dialogs.m_FullViewport=false;
                            m_Dialogs.m_QuadView=!m_Dialogs.m_QuadView;
                        }
                        if(ImGui::MenuItem("Sequence",m_Dialogs.m_Bindings.Label(EditorAction::Sequence),m_Context.Timeline().IsOpen(),!m_Context.IsPlaying()))
                            m_SequencePanel.Toggle(m_Context,m_Dialogs);
                        if(ImGui::MenuItem("Lighting Mixer",m_Dialogs.m_Bindings.Label(EditorAction::Lighting),m_Dialogs.m_LightingPanel))
                            m_Dialogs.ToggleLighting();
                        if (ImGui::MenuItem("Dock Content Browser",nullptr,m_Dialogs.m_PinContent))
                            m_Dialogs.PinContent(!m_Dialogs.m_PinContent);
                        if(ImGui::BeginMenu("Workspace"))
                        {
                            DrawLayoutPicker();
                            ImGui::EndMenu();
                        }
                        ImGui::Separator();
                        for (const char* name : {"Viewport","Scene Hierarchy","Inspector","Asset Browser","Log Console"})
                            if (ImGui::MenuItem(name))
                            {
                                m_Dialogs.m_FullViewport=false;
                                if(std::string_view(name)=="Log Console") m_Dialogs.ToggleUtility(name);
                                else if(std::string_view(name)=="Asset Browser") m_Dialogs.PinContent(true);
                                else
                                {
                                    if(std::string_view(name)!="Viewport") m_Dialogs.m_LightingPanel=false;
                                    ImGui::SetWindowFocus(name);
                                }
                            }
                        ImGui::Separator();
                        ImGui::MenuItem("Performance",m_Dialogs.m_Bindings.Label(EditorAction::Performance),&m_Context.m_Performance.m_Open);
                    if (ImGui::MenuItem("Frame diagnostics")) m_bFrameInspector=true;
                        if (ImGui::MenuItem("Motion preview")) m_bPosePreview=true;
                        if (ImGui::MenuItem("Foliage brush")) m_bFoliage=true;
                        if (ImGui::MenuItem("Reset Layout"))
                        {
                            m_Dialogs.SetLayout(EditorLayout::Level);
                            m_bRequestLayoutReset = true;
                        }
                        ImGui::EndMenu();
                    }
                    DrawLevelTabs(m_Context,m_Dialogs,width,m_RequestNewLevel);
                    ImGui::EndMainMenuBar();
                }
                ImGui::PopStyleVar(2);
                DrawStatusStrip(m_Context,m_Dialogs,viewport);
                if(ImGui::GetTime()-m_SaveTime<2.25)
                {
                    auto& notify=*ImGui::GetForegroundDrawList();
                    const auto c=viewport->GetWorkCenter();
                    const float y=viewport->WorkPos.y+viewport->WorkSize.y-80;
                    const auto textWidth=UI::Strong()->CalcTextSizeA(18,FLT_MAX,0,m_Notification.c_str()).x;
                    const auto half=std::min(textWidth*.5f+35,viewport->WorkSize.x*.48f);
                    notify.AddRectFilled({c.x-half,y},{c.x+half,y+38},IM_COL32(16,22,29,244),7);
                    UI::Icon(notify,UI::Glyph::Check,{c.x-half+20,y+19},20,UI::Lime);
                    UI::Text(notify,{c.x-half+39,y+9},18,UI::Ink,m_Notification.c_str(),true,half*2-46);
                }
                const float sequenceHeight=m_SequencePanel.Height(m_Context,m_Dialogs,*viewport);
                const float shelf=PlacePanelWidth(m_Dialogs,viewport->WorkSize.x);
                const bool withStrip=m_Context.m_Appearance.showRail && !m_Dialogs.m_FullViewport &&
                    viewport->WorkSize.x>=1100 && viewport->WorkSize.y-sequenceHeight>=510;
                const float rail=withStrip?48.f:0;
                const float left=rail+(shelf>0?shelf+4:0);
                const ImVec2 dockspacePos(viewport->WorkPos.x+left, viewport->WorkPos.y+EditorSceneDialogs::ToolbarHeight);
                const ImVec2 dockspaceSize(std::max(1.f,viewport->WorkSize.x-left),
                    std::max(1.f,viewport->WorkSize.y-EditorSceneDialogs::ToolbarHeight-EditorSceneDialogs::StatusHeight-sequenceHeight));
                ImGui::SetNextWindowPos(viewport->WorkPos);
                ImGui::SetNextWindowSize({viewport->WorkSize.x,viewport->WorkSize.y-EditorSceneDialogs::StatusHeight-sequenceHeight});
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
                auto& chrome=*ImGui::GetWindowDrawList();
                chrome.AddRectFilled(viewport->WorkPos,{viewport->WorkPos.x+viewport->WorkSize.x,dockspacePos.y-3},UI::Header);
                chrome.AddLine({viewport->WorkPos.x,dockspacePos.y-2},{viewport->WorkPos.x+viewport->WorkSize.x,dockspacePos.y-2},UI::DividerInk,3);
                DrawToolbar(withStrip);
                if(withStrip) DrawWorkspaceStrip({viewport->WorkPos.x,dockspacePos.y},dockspaceSize.y);
                if(shelf>0)
                {
                    ImGui::SetCursorScreenPos({viewport->WorkPos.x+rail,dockspacePos.y});
                    DrawPlacePanel(m_Context,m_Dialogs,shelf,dockspaceSize.y);
                }
                ImGui::SetCursorScreenPos(dockspacePos);
                if (m_FocusContent)
                {
                    if (m_Dialogs.m_PinContent && !m_Dialogs.m_ContentDrawer)
                        m_Dialogs.m_FocusPanel="Asset Browser";
                    m_FocusContent = false;
                }
                if (!m_Dialogs.m_FocusPanel.empty())
                {
                    const auto* name=m_Dialogs.m_FocusPanel.c_str();
                    if (auto* panel=ImGui::FindWindowByName(name); panel && panel->WasActive)
                    {
                        ImGui::SetWindowFocus(name);
                        m_Dialogs.m_FocusPanel.clear();
                    }
                }
                const ImGuiID dockspaceId = ImGui::GetID(EditorDockspaceIdName);
                m_Dialogs.m_DockId=dockspaceId;
                if (m_Dialogs.m_RebuildLayout || m_bRequestLayoutReset || ImGui::DockBuilderGetNode(dockspaceId) == nullptr)
                {
                    auto layout=m_Dialogs.m_RebuildLayout.value_or(EditorSceneDialogs::Preset{});
                    m_Dialogs.m_RebuildLayout.reset();
                    m_Dialogs.m_SidebarLeft=layout.sidebarLeft;
                    BuildDefaultEditorDockspaceLayout(dockspaceId, dockspacePos, dockspaceSize, layout);
                    m_bRequestLayoutReset = false;
                    m_FocusContent = true;
                }
                if (ImGuiDockNode* dockspaceNode = ImGui::DockBuilderGetNode(dockspaceId))
                {
                    NormalizeEditorDockspaceSizeRefs(*dockspaceNode, dockspaceSize);
                }
                ImGui::DockSpace(dockspaceId, ImVec2(0.0f, 0.0f));
                DrawNewLevel();
                DrawDocumentPrompt();
                if (m_bFrameInspector)
                {
                    ImGui::SetNextWindowSize({720,540},ImGuiCond_FirstUseEver);
                    if (ImGui::Begin("Frame diagnostics",&m_bFrameInspector))
                    {
                        ImGui::InputText("Report",m_ReportPath.data(),m_ReportPath.size());
                        ImGui::SameLine();
                        if (ImGui::Button("Read frame")) LoadFrameReport();
                        for (const auto& line:m_DiagnosticLines)
                            ImGui::TextWrapped("%s",line.c_str());
                        for (const auto& object:m_FrameObjects)
                            if (ImGui::Button(object.m_Label.c_str()))
                            {
                                const auto logical=Ant::Asset::AssetPath::Parse(object.m_Scene);
                                if (!logical) { m_Dialogs.Report(Ant::Status::Failure(logical.GetError())); continue; }
                                const auto file=m_Context.GetProjectContext().ResolveAssetPath(logical.GetValue());
                                if (!file.IsValid()) { m_Dialogs.Report(Ant::Status::Failure(file.GetErrorMessage())); continue; }
                                auto& doc=m_Context.GetDocument();
                                auto status=doc.OpenTab(file.m_Path);
                                if (status) status=doc.SelectActor(object.m_Id);
                                m_Dialogs.Report(status);
                            }
                    }
                    ImGui::End();
                }
                if (m_bFoliage)
                {
                    if (ImGui::Begin("Foliage brush",&m_bFoliage))
                    {
                        auto& doc=m_Context.GetDocument();
                        ImGui::TextWrapped("Choose a mesh for the silhouette and optional detail layers. Coordinates and ranges are in local scene metres.");
                        for (int i=0; i<3; ++i)
                        {
                            ImGui::PushID(i);
                            ImGui::InputText(i==0?"Silhouette":i==1?"Middle":"Near",m_Plants[i].data(),m_Plants[i].size());
                            ImGui::DragFloat("Cutoff",&m_Cutoffs[i],.25f,0,10000,"%.2f m");
                            ImGui::PopID();
                        }
                        ImGui::InputInt("Species",&m_Species);
                        ImGui::InputInt("Seed",&m_Seed);
                        ImGui::InputFloat3("Center",m_Center.data());
                        if (ImGui::Button("Use selected origin"))
                            if (const auto* actor=m_Context.GetWorld().ResolveActor(m_Context.GetSelection().GetSelectedActor()))
                            {
                                const auto v=actor->GetActorLocation();
                                m_Center={float(v.X()),float(v.Y()),float(v.Z())};
                            }
                        ImGui::Checkbox("Project onto collision",&m_ProjectGround);
                        ImGui::DragFloat("Scale",&m_PlantScale,.02f,.01f,100);
                        ImGui::DragFloat("Yaw",&m_PlantYaw,1,-360,360);
                        ImGui::DragFloat("Radius",&m_Radius,.05f,0,200);
                        ImGui::InputInt("Count",&m_Count);
                        ImGui::DragFloat("Spacing",&m_Spacing,.05f,0,50);
                        ImGui::InputFloat3("Exclude X Y radius",m_Exclude.data());
                        ImGui::BeginDisabled(m_Context.IsPlaying() || doc.IsTransactionActive() || m_Plants[0].front()==0);
                        const auto apply=[&](bool single) {
                            EditorSceneDocument::Brush brush;
                            brush.m_Count=single?1:std::clamp(m_Count,1,512);
                            brush.m_Seed=static_cast<std::uint32_t>(std::max(0,m_Seed));
                            brush.m_Species=static_cast<std::uint32_t>(std::max(1,m_Species));
                            brush.m_Radius=single?0:m_Radius;
                            brush.m_Spacing=m_Spacing;
                            brush.m_Center={m_Center[0],m_Center[1],m_Center[2]};
                            brush.m_Scale=m_PlantScale;
                            brush.m_Yaw=m_PlantYaw;
                            brush.m_bProject=m_ProjectGround;
                            if (m_Exclude[2]>0) brush.m_Exclude.push_back({m_Exclude[0],m_Exclude[1],m_Exclude[2]});
                            for (int i=0; i<3 && m_Plants[i].front(); ++i)
                                brush.m_Layers.push_back({m_Plants[i].data(),m_Cutoffs[i]});
                            std::vector<EditorSceneDocument::Placement> placed;
                            m_Dialogs.Report(doc.PaintFoliage(brush,placed));
                            m_LastPlaced=placed.size();
                        };
                        if (ImGui::Button("Place one")) apply(true);
                        ImGui::SameLine();
                        if (ImGui::Button("Paint area")) apply(false);
                        ImGui::EndDisabled();
                        ImGui::Text("Last stroke: %zu plants",m_LastPlaced);
                    }
                    ImGui::End();
                }
                if (m_bPosePreview)
                {
                    if (ImGui::Begin("Motion preview",&m_bPosePreview))
                    {
                        auto& doc=m_Context.GetDocument();
                        const auto& world=m_Context.GetWorld();
                        const auto* actor=world.ResolveActor(m_Context.GetSelection().GetSelectedActor());
                        bool found=false;
                        if (actor && !m_Context.IsPlaying()) actor->ForEachComponent([&](const Ant::Scene::ActorComponent& entry) {
                            const auto* component=dynamic_cast<const Ant::Scene::StaticMeshComponent*>(&entry);
                            if (!component) return;
                            const auto asset=m_Context.GetAssetManager().ResolveStaticMesh(component->GetLoadedStaticMeshHandle());
                            if (!asset || !asset->GetSkeleton()) return;
                            found=true;
                            const auto& rig=*asset->GetSkeleton();
                            const auto id=entry.GetSceneObjectId();
                            ImGui::PushID(id.ToString().c_str());
                            ImGui::Text("%s  /  %zu joints",actor->GetDebugLabel().c_str(),rig.m_Joints.size());
                            if (m_PreviewId!=id) {m_PreviewId=id;m_PreviewClip=0;m_PreviewTime=0;}
                            for (std::size_t i=0; i<rig.m_Clips.size(); ++i)
                            {
                                const auto& clip=rig.m_Clips[i];
                                const bool picked=ImGui::Selectable(clip.m_Name.c_str(),m_PreviewClip==i);
                                if (picked) {m_PreviewClip=i;m_PreviewTime=0;}
                                if (m_PreviewClip==i)
                                {
                                    const bool scrubbed=UI::ValueSlider("Seconds",&m_PreviewTime,0.f,
                                        float(clip.m_Duration),"%.3f");
                                    if (picked || scrubbed)
                                    {
                                        const auto result=doc.PreviewPose(id,clip.m_Name,m_PreviewTime);
                                        if (!result) m_Dialogs.Report(Ant::Status::Failure(result.GetError()));
                                    }
                                }
                            }
                            if (ImGui::Button("Reset pose")) (void)doc.PreviewPose(id,{},0);
                            ImGui::PopID();
                        });
                        if (!found) ImGui::TextUnformatted("Select a skinned actor in the edit world.");
                    }
                    ImGui::End();
                }

                if (m_bReferences)
                {
                    ImGui::SetNextWindowSize({630,370},ImGuiCond_FirstUseEver);
                    auto& doc=m_Context.GetDocument();
                    if (ImGui::Begin("Scene references",&m_bReferences))
                    {
                        if (doc.GetSceneId()!=m_ReferenceScene)
                        {
                            m_ReferenceScene=doc.GetSceneId();
                            m_References.clear();
                        }
                        ImGui::BeginDisabled(m_Context.IsPlaying() || doc.IsTransactionActive());
                        ImGui::InputText("Asset path or ID",m_Find.data(),m_Find.size());
                        if (ImGui::Button("Find references"))
                        {
                            auto found=doc.FindReferences(m_Find.data());
                            if (found) m_References=std::move(found.GetValue());
                            else m_Dialogs.Report(Ant::Status::Failure(found.GetError()));
                        }
                        ImGui::SameLine();
                        if (ImGui::Button("Find missing"))
                        {
                            auto found=doc.FindReferences("missing");
                            if (found) m_References=std::move(found.GetValue());
                            else m_Dialogs.Report(Ant::Status::Failure(found.GetError()));
                        }
                        ImGui::InputText("Replace with",m_Replace.data(),m_Replace.size());
                        ImGui::BeginDisabled(m_Find.front()==0 || m_Replace.front()==0);
                        if (ImGui::Button("Replace all in this scene"))
                        {
                            std::vector<EditorSceneDocument::Reference> affected;
                            auto status=doc.ReplaceReferences(m_Find.data(),m_Replace.data(),affected);
                            if (status) m_References.clear();
                            m_Dialogs.Report(status);
                        }
                        ImGui::EndDisabled();
                        if (ImGui::TreeNode("Repair missing path before opening"))
                        {
                            ImGui::InputText("Scene file",m_RepairPath.data(),m_RepairPath.size());
                            ImGui::TextWrapped("Use the two paths above. Inspect the repaired scene before saving.");
                            if (ImGui::Button("Open repaired copy in memory"))
                            {
                                std::string original;
                                const auto path=std::filesystem::path(reinterpret_cast<const char8_t*>(m_RepairPath.data()));
                                m_Dialogs.Report(doc.OpenRepaired(path,m_Find.data(),m_Replace.data(),original));
                            }
                            ImGui::TreePop();
                        }
                        ImGui::Separator();
                        for (std::size_t i=0;i<m_References.size();++i)
                        {
                            const auto& ref=m_References[i];
                            ImGui::PushID(static_cast<int>(i));
                            const auto label=ref.m_Label+" / "+ref.m_Field+"   "+(ref.m_Asset?ref.m_Path:ref.m_Id);
                            if (ImGui::Selectable(label.c_str()))
                            {
                                m_Dialogs.Report(doc.SelectActor(ref.m_Actor));
                                if (ref.m_Asset) std::snprintf(m_Find.data(),m_Find.size(),"%s",ref.m_Path.c_str());
                            }
                            ImGui::PopID();
                        }
                        ImGui::EndDisabled();
                    }
                    ImGui::End();
                }
                if(!ImGui::GetIO().WantTextInput && !ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup) &&
                   ImGui::Shortcut(ImGuiMod_Ctrl|ImGuiKey_Comma,ImGuiInputFlags_RouteGlobal))
                    m_Dialogs.m_ShowPreferences=true;
                DrawPreferences(m_Context,m_Dialogs);
                DrawProjectSettings(m_Context,m_Dialogs);
                DrawPackagePanel(m_Context,m_Dialogs);
                if(!ImGui::GetIO().WantTextInput && !ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup) &&
                    m_Dialogs.m_Bindings.Pressed(EditorAction::Performance))
                    m_Context.m_Performance.m_Open=!m_Context.m_Performance.m_Open;
                if(m_Context.m_Performance.m_Open) DrawPerformancePanel(m_Context);
                m_PlayerPanel.Draw(m_Context,m_Dialogs);
                m_PhysicsReview.Draw(m_Context,m_Dialogs);
                m_ReferenceViewer.Draw(m_Context,m_Dialogs);
                DrawPrefabPrompt();
                DrawPrefabDiff();
                auto& browser=m_Context.GetProjectBrowser();
                browser.DrawPicker(std::exchange(m_ProjectPicker,std::nullopt));
                if (auto request=browser.TakeRequest())
                {
                    if (request->m_bCreate) m_Dialogs.CreateProject(request->m_File,request->m_Template,request->m_Workspace);
                    else m_Dialogs.OpenProject(request->m_File);
                }
                TraceDockspaceGeometry(
                    *viewport,
                    dockspacePos,
                    dockspaceSize,
                    dockspaceWindowName.data(),
                    dockspaceId);
                ImGui::End();
                m_SequencePanel.Draw(m_Context,m_Dialogs,*viewport,sequenceHeight);
#endif
            }

        private:
#if defined(_WIN32)
            EditorSimulationReview m_PhysicsReview;
            EditorSequencePanel m_SequencePanel;

            void StartPlay(bool simulate=false)
            {
                m_Dialogs.m_ContentDrawer=false;
                const auto status = simulate ? m_Context.Play(true) : m_Context.RequestViewportPlay();
                m_Dialogs.Report(status);
                if (status) ImGui::SetWindowFocus(m_Dialogs.ViewportName());
            }

            std::array<char,97> m_NewWorkspace{};
            std::string m_WorkspaceError;
            EditorSceneDialogs::Preset CaptureDock() const
            {
                auto saved=m_Dialogs.CapturePreset();
                auto* root=ImGui::DockBuilderGetNode(m_Dialogs.m_DockId);
                const auto* details=ImGui::FindWindowByName("Inspector");
                if(root && details && details->DockNode && root->Size.x>1 && root->Size.y>1)
                {
                    const auto* side=details->DockNode;
                    const auto ratio=[](float value,int low,int high){
                        return std::clamp(int(std::lround(value*1000)),low,high);
                    };
                    saved.side=ratio(side->Size.x/root->Size.x,110,610);
                    saved.inspector=ratio(side->Size.y/root->Size.y,165,850);
                    saved.sidebarLeft=side->Pos.x<root->Pos.x+root->Size.x*.33f;
                    const auto* content=ImGui::FindWindowByName("Asset Browser");
                    if(content && content->DockNode && m_Dialogs.m_PinContent)
                        saved.content=ratio(content->Size.y/root->Size.y,125,680);
                }
                return saved;
            }
            void DrawSavedWorkspaces()
            {
                using namespace UI;
                const bool editable=!m_Context.IsPlaying() && !m_Context.GetDocument().IsTransactionActive() &&
                    !m_Dialogs.IsBusy() && !m_Context.Timeline().Output();
                ImGui::BeginDisabled(!editable);
                auto& dialogs=m_Dialogs;
                ImGui::SeparatorText("Panel arrangement");
                if(ImGui::MenuItem("Outliner and Details on left",nullptr,dialogs.m_SidebarLeft))
                {
                    auto p=CaptureDock();
                    dialogs.m_SidebarLeft=p.sidebarLeft=!dialogs.m_SidebarLeft;
                    dialogs.m_RebuildLayout=std::move(p);
                }
                if(ImGui::MenuItem("Four views",m_Dialogs.m_Bindings.Label(EditorAction::FourViews),dialogs.m_QuadView))
                {
                    m_Context.Timeline().Close();
                    dialogs.m_FullViewport=false;
                    dialogs.m_QuadView=!dialogs.m_QuadView;
                }
                ImGui::SeparatorText("Saved workspaces");
                const auto present=[&](Status status){
                    if(!status) m_WorkspaceError=status.GetError();
                    else if(!dialogs.m_PreferenceProblem.empty()) m_WorkspaceError=dialogs.m_PreferenceProblem;
                    else
                    {
                        m_NewWorkspace.fill(0);m_WorkspaceError.clear();
                        ImGui::CloseCurrentPopup();
                    }
                };
                std::string update,remove;
                for(const auto& [name,p]:dialogs.m_Presets)
                {
                    ImGui::PushID(name.c_str());
                    const auto start=ImGui::GetCursorScreenPos();
                    if(ImGui::Selectable("##saved",false,0,{229,29}))
                        present(dialogs.RestorePreset(name));
                    const bool startup=dialogs.m_StartupPreset==name;
                    auto& d=*ImGui::GetWindowDrawList();
                    Icon(d,p.four?Glyph::Split:Glyph::Panel,{start.x+12,start.y+15},18,Blue);
                    Text(d,{start.x+30,start.y+6},16,Ink,name.c_str(),true,173);
                    if(startup) Icon(d,Glyph::Star,{start.x+216,start.y+15},14,Amber);
                    ImGui::SetItemTooltip("Open %s    %zu resource tabs",name.c_str(),p.tabs.size());
                    ImGui::SameLine();
                    if(Tool("manage",Glyph::More,nullptr,"Manage workspace",Fill::Quiet,27,26)) ImGui::OpenPopup("Options");
                    if(ImGui::BeginPopup("Options"))
                    {
                        if(ImGui::MenuItem("Use when opening project",nullptr,startup))
                        {
                            dialogs.m_StartupPreset=startup?"":name;
                            dialogs.SaveProjectTools();
                        }
                        if(ImGui::MenuItem("Replace with current layout")) update=name;
                        if(ImGui::MenuItem("Remove workspace")) remove=name;
                        ImGui::EndPopup();
                    }
                    ImGui::PopID();
                }
                if(!update.empty()) present(dialogs.StorePreset(update,CaptureDock(),true));
                if(!remove.empty()) present(dialogs.DeletePreset(remove));
                ImGui::SetNextItemWidth(181);
                const auto enter=ImGui::InputTextWithHint("##name","Workspace name",m_NewWorkspace.data(),
                    m_NewWorkspace.size(),ImGuiInputTextFlags_EnterReturnsTrue);
                ImGui::SameLine();
                ImGui::BeginDisabled(!m_NewWorkspace[0]);
                const bool save=Action("saveworkspace",Glyph::Save,"Save","Remember the layout, view controls and asset tabs",
                    Blue,Fill::Raised,77,false,25);
                ImGui::EndDisabled();
                if((save || enter) && m_NewWorkspace[0]) present(dialogs.StorePreset(m_NewWorkspace.data(),CaptureDock()));
                if(!m_WorkspaceError.empty())
                {
                    ImGui::PushTextWrapPos(268);
                    ImGui::TextColored({1,.6f,.46f,1},"%s",m_WorkspaceError.c_str());
                    ImGui::PopTextWrapPos();
                }
                ImGui::EndDisabled();
            }

            void DrawLayoutPicker()
            {
                using namespace UI;
                constexpr EditorLayout modes[] = {EditorLayout::Level,EditorLayout::Placement,
                                                  EditorLayout::Content,EditorLayout::Build};
                constexpr const char* names[]={"Level","Placement","Content","Build"};
                constexpr const char* descriptions[]={"Viewport and details","Place actors on the left",
                    "Content browser below","Placement and content"};
                for (int index=0;index<4;++index)
                {
                    const auto layout=modes[index];
                    const auto p=ImGui::GetCursorScreenPos();
                    const bool selected=m_Dialogs.Layout()==layout;
                    ImGui::PushID(index);
                    if (ImGui::Selectable("##workspace",selected,0,{262,50}))
                    {
                        m_Dialogs.SetLayout(layout);
                        ImGui::CloseCurrentPopup();
                    }
                    auto& d=*ImGui::GetWindowDrawList();
                    const auto tile=[&](float x,float y,float u,float v,ImU32 color) {
                        d.AddRectFilled({p.x+x,p.y+y},{p.x+u,p.y+v},color,1);
                    };
                    tile(4,6,66,44,Canvas);
                    tile(50,8,64,21,Muted);
                    tile(50,23,64,42,Muted);
                    const bool left=layout==EditorLayout::Build || layout==EditorLayout::Placement;
                    const bool bottom=layout==EditorLayout::Build || layout==EditorLayout::Content;
                    if(left) tile(6,8,16,42,Muted);
                    if(bottom) tile(left?18.f:6.f,33,48,42,Muted);
                    tile(left?18.f:6.f,8,48,bottom?31.f:42.f,Blue);
                    Text(d,{p.x+78,p.y+4},18,Ink,names[index],true);
                    Text(d,{p.x+78,p.y+26},15,selected?Ink:Muted,descriptions[index]);
                    if(selected) Icon(d,Glyph::Check,{p.x+244,p.y+16},16,Ink);
                    ImGui::PopID();
                }
                DrawSavedWorkspaces();
            }

            void DrawHistory()
            {
                using namespace UI;
                auto& document=m_Context.GetDocument();
                if (std::exchange(m_RequestHistory,false)) ImGui::OpenPopup("Edit history");
                if (!ImGui::IsPopupOpen("Edit history")) return;
                const float maxHeight=ImGui::GetMainViewport()->WorkSize.y-84;
                ImGui::SetNextWindowSize({387,std::min(418.f,maxHeight)});
                if (!ImGui::BeginPopup("Edit history")) return;
                const auto rows=document.History();
                const auto current=std::ranges::find(rows,true,&EditorSceneDocument::HistoryEntry::m_bCurrent);
                if (current==rows.end()) { ImGui::EndPopup();return; }
                const auto at=std::size_t(current-rows.begin());
                if (ImGui::IsWindowAppearing() || m_HistoryScene!=document.GetSceneId())
                {
                    m_HistoryTarget=current->m_Version;
                    m_HistoryScene=document.GetSceneId();
                }
                ImGui::PushFont(Strong(),19);
                ImGui::TextUnformatted("Edit history");
                ImGui::PopFont();
                ImGui::SameLine(242);
                ImGui::TextDisabled("%.1f KiB",document.GetHistoryBytes()/1024.);
                ImGui::Separator();
                const bool first=ImGui::IsWindowAppearing();
                ImGui::BeginChild("Edits",{0,-46});
                for (std::size_t k=rows.size();k-->0;)
                {
                    const auto& item=rows[k];
                    ImGui::PushID(static_cast<int>(k));
                    const auto p=ImGui::GetCursorScreenPos();
                    const bool chosen=m_HistoryTarget==item.m_Version;
                    if (ImGui::Selectable("##pick",chosen,ImGuiSelectableFlags_DontClosePopups,{0,27}))
                        m_HistoryTarget=item.m_Version;
                    const float width=ImGui::GetItemRectSize().x;
                    auto& d=*ImGui::GetWindowDrawList();
                    const auto tint=chosen?Ink:k>at?Muted:Ink;
                    if(first && item.m_bCurrent) ImGui::SetScrollHereY(.45f);
                    Icon(d,item.m_bCurrent?Glyph::Arrow:item.m_bWritesAsset?Glyph::File:Glyph::Clock,
                        {p.x+13,p.y+13},15,item.m_bCurrent?Blue:tint);
                    Text(d,{p.x+29,p.y+4},17,tint,item.m_Label.c_str(),item.m_bCurrent,width-112);
                    if(item.m_bSaved) Text(d,{p.x+width-62,p.y+5},15,Lime,"Saved",true);
                    else if(item.m_bWritesAsset) Text(d,{p.x+width-62,p.y+5},15,Amber,"Asset",true);
                    ImGui::SetItemTooltip("Step %zu   /   %zu bytes",k,item.m_Bytes);
                    ImGui::PopID();
                }
                ImGui::EndChild();
                ImGui::Separator();
                const auto it=std::ranges::find(rows,m_HistoryTarget,&EditorSceneDocument::HistoryEntry::m_Version);
                const auto desired=std::size_t(it-rows.begin());
                const bool valid=it!=rows.end() && desired!=at;
                const auto count=valid ? (at>desired?at-desired:desired-at) : 0;
                ImGui::TextDisabled("%zu steps   /   %zu undone",rows.size()-1,rows.size()-1-at);
                ImGui::SameLine(198);
                ImGui::BeginDisabled(!valid);
                const auto label=valid ? std::string(at>desired?"Undo ":"Redo ")+std::to_string(count) : "Restore here";
                if(Tool("restore",Glyph::History,label.c_str(),"Return to the selected step",Fill::Primary,151,29))
                {
                    const auto status=document.RestoreHistory(m_HistoryScene,m_HistoryTarget);
                    if(status) m_Dialogs.m_Notification="Restored "+it->m_Label;
                    m_Dialogs.Report(status);
                    ImGui::CloseCurrentPopup();
                }
                ImGui::EndDisabled();
                ImGui::EndPopup();
            }

            void DrawModes()
            {
                using namespace UI;
                const bool placement=m_Dialogs.m_ShowPlace;
                auto& timeline=m_Context.Timeline();
                const bool quad=m_Dialogs.m_QuadView;
                const bool light=m_Dialogs.m_LightingPanel;
                const int active=m_Dialogs.m_Painting?5:timeline.IsOpen()?4:quad?2:light?3:placement?1:0;
                const char* names[]={"Select","Place Actors","Four views","Lighting","Sequence","Paint"};
                constexpr Glyph icons[]={Glyph::Mode,Glyph::AddActor,Glyph::Split,Glyph::Sun,Glyph::Sequence,Glyph::Brush};
                constexpr ImU32 colors[]={Blue,Lime,Sea,Amber,Violet,Violet};
                const bool narrow=ImGui::GetWindowWidth()<1030 || !m_Context.m_Appearance.showLabels;
                if(Action("modes",icons[active],narrow?nullptr:names[active],"Editing mode",colors[active],
                    active?Fill::Active:Fill::Raised,narrow?48.f:143.f,true)) ImGui::OpenPopup("Editor modes");
                if(!ImGui::BeginPopup("Editor modes")) return;
                ImGui::SeparatorText("Editing mode");
                const char* notes[]={"Navigate and edit the level","Build from meshes, shapes and lights",
                    "Position in three work planes","Balance the rig and scene lights","Animate actors and camera cuts","Sample and apply mesh materials"};
                const char* keys[]={"","",m_Dialogs.m_Bindings.Label(EditorAction::FourViews),m_Dialogs.m_Bindings.Label(EditorAction::Lighting),m_Dialogs.m_Bindings.Label(EditorAction::Sequence),""};
                for(int i=0;i<6;++i)
                {
                    ImGui::PushID(i);
                    const auto p=ImGui::GetCursorScreenPos();
                    const bool chosen=ImGui::Selectable("##mode",active==i,0,{316,47});
                    auto& d=*ImGui::GetWindowDrawList();
                    Icon(d,icons[i],{p.x+20,p.y+23},20,colors[i]);
                    Text(d,{p.x+41,p.y+3},17,Ink,names[i],true);
                    Text(d,{p.x+41,p.y+24},15,active==i?Ink:Muted,notes[i]);
                    if(*keys[i]) Text(d,{p.x+228,p.y+5},14,Caption,keys[i]);
                    if(active==i) Icon(d,Glyph::Check,{p.x+304,p.y+13},14,Ink);
                    ImGui::PopID();
                    if(chosen)
                    {
                        m_Dialogs.m_FullViewport=m_Dialogs.m_ContentDrawer=false;
                        m_Dialogs.m_Painting=false;
                        if(i==5) m_Dialogs.Paint(m_Dialogs.m_PaintMaterial);
                        m_Dialogs.m_QuadView=i==2;
                        m_Dialogs.m_LightingPanel=i==3;
                        if(placement!=(i==1)) m_Dialogs.SetPlace(i==1);
                        if(timeline.IsOpen()!=(i==4)) m_SequencePanel.Toggle(m_Context,m_Dialogs);
                        if(i!=4) m_Dialogs.m_FocusPanel=i==3?"Inspector":"Viewport";
                    }
                }
                ImGui::Separator();
                if(ImGui::MenuItem("Foliage brush")) m_bFoliage=true;
                if(ImGui::MenuItem("Motion preview")) m_bPosePreview=true;
                ImGui::EndPopup();
            }

            void DrawPlayOptions()
            {
                const bool enabled=m_Dialogs.CanRequestScenePlay();
                ImGui::SeparatorText("Viewport");
                if(ImGui::MenuItem("Play level",m_Dialogs.m_Bindings.Label(EditorAction::Play))) StartPlay();
                if(ImGui::MenuItem("Simulate physics",m_Dialogs.m_Bindings.Label(EditorAction::Simulate))) StartPlay(true);
                ImGui::SeparatorText("Standalone");
                if(ImGui::MenuItem("Play saved scene",nullptr,false,enabled && !m_Context.GetDocument().GetPath().empty()))
                    (void)m_Dialogs.RequestScenePlay(EditorScenePlayAction::PlaySaved);
                if(ImGui::MenuItem("Save and play",nullptr,false,enabled))
                    (void)m_Dialogs.RequestScenePlay(EditorScenePlayAction::SaveAndPlay);
                ImGui::Separator();
                if(ImGui::MenuItem("Package project...")) m_Dialogs.m_PackagePanel=true;
                ImGui::Separator();
                if(ImGui::MenuItem("Player and camera")) m_Dialogs.m_ShowPlayer=true;
                if(ImGui::MenuItem("Project settings")) m_Dialogs.m_ShowProjectSettings=true;
            }

            void DrawWorkspaceStrip(ImVec2 origin,float height)
            {
                using namespace UI;
                constexpr float width=48.f;
                ImGui::SetCursorScreenPos(origin);
                ImGui::PushStyleColor(ImGuiCol_ChildBg,Strip);
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{0,0});
                const auto flags=ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoScrollWithMouse;
                const bool visible=ImGui::BeginChild("##WorkspaceTools",{width,height},0,flags);
                ImGui::PopStyleVar();ImGui::PopStyleColor();
                if(visible)
                {
                    auto& d=*ImGui::GetWindowDrawList();
                    float y=8.f;
                    auto separator=[&]{
                        const float line=origin.y+y+5;
                        d.AddLine({origin.x+10,line},{origin.x+38,line},Border);
                        y+=15;
                    };
                    const auto& bindings=m_Dialogs.m_Bindings;
                    auto button=[&](Glyph icon,const char* name,const char* description,bool active,ImU32 tint,
                                    const char* key=nullptr){
                        ImGui::SetCursorPos({6,y});
                        const bool click=ImGui::InvisibleButton(name,{36,36});
                        const bool hover=ImGui::IsItemHovered();
                        const auto p=ImGui::GetItemRectMin();
                        const auto q=ImGui::GetItemRectMax();
                        if(active || hover)
                            d.AddRectFilled(p,q,ImGui::GetColorU32(active?Deep:ImGui::IsItemActive()?Hover:Layer),7);
                        if(active)
                            d.AddRectFilled({origin.x,p.y+6},{origin.x+3,q.y-6},Accent,1.f);
                        const auto colour=active?PrimaryText:hover?Ink:tint;
                        Icon(d,icon,{p.x+18,p.y+18},20,ImGui::GetColorU32(colour));
                        if(ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort|ImGuiHoveredFlags_AllowWhenDisabled))
                        {
                            ImGui::BeginTooltip();
                            ImGui::PushFont(Strong(),17);
                            ImGui::TextUnformatted(name);
                            ImGui::PopFont();
                            if(key){ImGui::SameLine(0,18); ImGui::TextDisabled("%s",key);}
                            ImGui::TextDisabled("%s",description);
                            ImGui::EndTooltip();
                        }
                        y+=41;
                        return click;
                    };
                    d.AddLine({origin.x+width-1,origin.y},{origin.x+width-1,origin.y+height},DividerInk);
                    ImGui::BeginDisabled(m_Context.GetDocument().IsTransactionActive() || m_Dialogs.IsBusy());
                    if(button(Glyph::AddActor,"Place Actors","Drag a shape or light into the level.",
                              m_Dialogs.m_ShowPlace,Caption)) m_Dialogs.SetPlace(!m_Dialogs.m_ShowPlace);
                    if(button(Glyph::Brush,"Material paint","Brush mesh materials or sample a surface.",
                              m_Dialogs.m_Painting,Caption))
                    {
                        if(m_Dialogs.m_Painting) m_Dialogs.m_Painting=false;
                        else m_Dialogs.Paint(m_Dialogs.m_PaintMaterial);
                    }
                    if(button(Glyph::Sun,"Lighting","Adjust lights and preview a lighting preset.",
                              m_Dialogs.m_LightingPanel,Amber,bindings.Label(EditorAction::Lighting)))
                        m_Dialogs.ToggleLighting();
                    if(button(Glyph::Timeline,"Sequence","Animate objects and cameras in this level.",
                              m_Context.Timeline().IsOpen(),Violet,bindings.Label(EditorAction::Sequence)))
                        m_SequencePanel.Toggle(m_Context,m_Dialogs);
                    separator();
                    if(button(Glyph::Split,"Four views","Edit in top, front and side projections.",
                              m_Dialogs.m_QuadView,Caption,bindings.Label(EditorAction::FourViews)))
                    {
                        if(m_Context.Timeline().IsOpen()) m_SequencePanel.Toggle(m_Context,m_Dialogs);
                        m_Dialogs.m_QuadView=!m_Dialogs.m_QuadView;
                    }
                    if(button(Glyph::Compare,"Compare view","Pin a snapshot and drag the split to compare changes.",
                              m_Context.m_Comparison.visible,Caption,"F8"))
                        m_Context.m_Comparison.Toggle();
                    if(button(Glyph::SelectBox,"Frame selection","Move the editor camera to the selected objects.",
                              false,Caption,"F"))
                        m_Dialogs.m_FocusActor=true;
                    ImGui::EndDisabled();
                    y=height-87.f;
                    if(button(Glyph::Pulse,"Performance","Inspect CPU time, GPU time and memory use.",
                              m_Context.m_Performance.m_Open,Caption,bindings.Label(EditorAction::Performance)))
                        m_Context.m_Performance.m_Open=!m_Context.m_Performance.m_Open;
                    if(button(Glyph::Preferences,"Editor Preferences","Appearance, camera controls and shortcuts.",
                              ImGui::IsPopupOpen("Editor Preferences"),Caption,"Ctrl+,"))
                        m_Dialogs.m_ShowPreferences=true;
                }
                ImGui::EndChild();
            }

            void DrawToolbar(bool withStrip)
            {
                using namespace Ant::Math;
                auto& doc=m_Context.GetDocument();
                const bool playing=m_Context.IsPlaying();
                const bool ready=doc.IsOpen() && !m_Dialogs.IsBusy() && !doc.IsTransactionActive();
                const bool available=ready && !ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup);
                const bool shortcut=available && !ImGui::GetIO().WantTextInput;
                const bool workspaceShortcut=available && (!ImGui::GetIO().WantTextInput || m_Dialogs.m_ContentDrawer);
                using namespace UI;
                const float width=ImGui::GetWindowWidth();
                const bool compact=width<1230.f || !m_Context.m_Appearance.showLabels;
                ImGui::SetCursorPos({12,8});
                ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,ImVec2(4,4));
                ImGui::BeginDisabled(!ready || playing);
                if (Action("save",Glyph::Save,nullptr,"Save level   Ctrl+S",
                    doc.IsDirty()?Amber:Ink,Fill::Quiet,34)) m_Dialogs.Save();
                ImGui::SameLine();
                ImGui::BeginDisabled(!doc.CanUndo());
                if (Tool("undo",Glyph::Undo,nullptr,"Undo   Ctrl+Z",Fill::Quiet,0,30)) m_Dialogs.Report(doc.Undo());
                ImGui::EndDisabled();
                ImGui::SameLine();
                ImGui::BeginDisabled(!doc.CanRedo());
                if (Tool("redo",Glyph::Redo,nullptr,"Redo   Ctrl+Y",Fill::Quiet,0,30)) m_Dialogs.Report(doc.Redo());
                ImGui::EndDisabled();
                ImGui::SameLine();
                if (Tool("history",Glyph::History,nullptr,"Edit history",Fill::Quiet,29,30))
                    m_RequestHistory=true;
                DrawHistory();
                ImGui::SameLine(); Divider(); ImGui::SameLine();
                DrawModes();
                ImGui::SameLine();
                if(Action("add",Glyph::AddActor,compact?nullptr:"Add","Add to the current level",Lime,Fill::Quiet,
                    compact?45.f:87.f,true)) ImGui::OpenPopup("Place actor");
                if(ImGui::BeginPopup("Place actor"))
                {
                    if(ImGui::MenuItem("Place Actors panel",nullptr,m_Dialogs.m_ShowPlace)) m_Dialogs.SetPlace(!m_Dialogs.m_ShowPlace);
                    std::string_view group;
                    for(const auto& tool:PlacementTools())
                    {
                        if(tool.category!=group){group=tool.category;ImGui::SeparatorText(tool.category);}
                        if(ImGui::MenuItem(tool.name)) m_Dialogs.m_PlaceRequest=tool.name;
                    }
                    ImGui::EndPopup();
                }
                ImGui::SameLine();
                if (Action("assets",Glyph::FolderOpen,compact?nullptr:"Content",m_Dialogs.m_Bindings.Hint(EditorAction::Drawer,"Content drawer").c_str(),Blue,m_Dialogs.m_ContentDrawer?Fill::Active:Fill::Quiet) ||
                    (workspaceShortcut && !playing && m_Dialogs.m_Bindings.Pressed(EditorAction::Drawer)))
                    FocusContent();
                if(width>=780.f && !withStrip)
                {
                    ImGui::SameLine();
                    if(Action("mix",Glyph::Sun,!compact && width>=1370.f?"Lighting":nullptr,m_Dialogs.m_Bindings.Hint(EditorAction::Lighting,"Lighting mixer").c_str(),
                        Amber,m_Dialogs.m_LightingPanel?Fill::Active:Fill::Quiet)) m_Dialogs.ToggleLighting();
                }
                if(width>=780.f && !withStrip)
                {
                    ImGui::SameLine();
                    if(Action("sequence",Glyph::Sequence,!compact && width>=1550.f?"Sequence":nullptr,m_Dialogs.m_Bindings.Hint(EditorAction::Sequence,"Level sequence").c_str(),
                        Violet,m_Context.Timeline().IsOpen()?Fill::Active:Fill::Quiet))
                        m_SequencePanel.Toggle(m_Context,m_Dialogs);
                }
                if(shortcut && !playing && m_Dialogs.m_Bindings.Pressed(EditorAction::Sequence))
                    m_SequencePanel.Toggle(m_Context,m_Dialogs);
                if(shortcut && !playing && m_Dialogs.m_Bindings.Pressed(EditorAction::Lighting))
                    m_Dialogs.ToggleLighting();
                ImGui::EndDisabled();
                ImGui::SameLine();
                const bool preparing = m_Context.PreparingViewportPlay();
                const bool showSimLabel=width>=1100 && m_Context.m_Appearance.showLabels;
                const float runWidth=preparing?(compact?149.f:208.f):
                    playing?(m_Context.IsSimulating()?240.f:206.f):(showSimLabel?229.f:155.f);
                const float centre=std::max(ImGui::GetCursorPosX()+8.f,std::floor((width-runWidth)*.5f));
                ImGui::SetCursorPosX(centre);
                ImGui::BeginDisabled(!ready);
                const bool paused=m_Context.IsPlayPaused();
                const auto playPos=ImGui::GetCursorScreenPos();
                auto& chrome=*ImGui::GetWindowDrawList();
                chrome.AddRectFilled({playPos.x-4,playPos.y-3},{playPos.x+runWidth+4,playPos.y+33},Canvas,7);
                chrome.AddRect({playPos.x-4,playPos.y-3},{playPos.x+runWidth+4,playPos.y+33},Hairline,7);
                if (preparing)
                {
                    if (Action("cancel-play",Glyph::Stop,compact?"Cancel Play":"Preparing C#   /   Cancel",
                               "Cancel viewport launch   Esc",Amber,Fill::Raised,runWidth) ||
                        (shortcut && ImGui::IsKeyPressed(ImGuiKey_Escape,false)))
                        m_Context.StopPlay();
                }
                else if (Action("play",playing&&!paused?Glyph::Pause:Glyph::Play,playing?(paused?"Resume":"Pause"):"Play",
                    m_Dialogs.m_Bindings.Hint(EditorAction::Play,"Play or pause in viewport").c_str(),
                    Lime,Fill::Run,playing?94.f:86.f) ||
                    (shortcut && m_Dialogs.m_Bindings.Pressed(EditorAction::Play)))
                {
                    if(!playing) StartPlay();
                    else
                    {
                        m_Context.PausePlay(!paused);
                        if(paused) ImGui::SetWindowFocus(m_Dialogs.ViewportName());
                    }
                }
                if(!preparing) ImGui::SameLine();
                if(!preparing && !playing)
                {
                    if(Action("playmenu",Glyph::Chevron,nullptr,"Play options",Caption,Fill::Quiet,23))
                        ImGui::OpenPopup("Play options");
                    if(ImGui::BeginPopup("Play options"))
                    {
                        DrawPlayOptions();
                        ImGui::EndPopup();
                    }
                    ImGui::SameLine();
                    if(Action("simulate",Glyph::Bolt,showSimLabel?"Simulate":nullptr,
                        m_Dialogs.m_Bindings.Hint(EditorAction::Simulate,"Simulate physics").c_str(),
                        Amber,Fill::Quiet,showSimLabel?111.f:36.f) ||
                        (shortcut && m_Dialogs.m_Bindings.Pressed(EditorAction::Simulate))) StartPlay(true);
                }
                else if(playing)
                {
                    if(m_Context.IsSimulating())
                    {
                        if(Tool("keep",Glyph::Check,nullptr,"Review simulated transforms   K",Fill::Raised,30,30) ||
                           (shortcut && ImGui::Shortcut(ImGuiKey_K,ImGuiInputFlags_RouteGlobal))) m_PhysicsReview.Request();
                        ImGui::SameLine();
                    }
                    ImGui::BeginDisabled(!paused);
                    if(Tool("step",Glyph::Step,nullptr,"Single step   F10",Fill::Quiet,30,30) ||
                       (paused && shortcut && ImGui::IsKeyPressed(ImGuiKey_F10,false))) m_Context.StepPlay();
                    ImGui::EndDisabled();
                    ImGui::SameLine();
                    if(Action("stop",Glyph::Stop,"Stop","Stop   Esc",Red,Fill::Danger,74) ||
                       (shortcut && ImGui::IsKeyPressed(ImGuiKey_Escape,false))) m_Context.StopPlay();
                }
                ImGui::EndDisabled();
                ImGui::SameLine();
                const float availableWidth=width-ImGui::GetCursorPosX();
                const bool showText=width>=975.f && availableWidth>=276.f;
                const float searchWidth=width>=1390.f?248.f:175.f;
                const float searchLeft=width-(showText?searchWidth+97:118);
                if(availableWidth>searchWidth+240.f)
                {
                    ImGui::SetCursorPosX(searchLeft-121);
                    ImGui::BeginDisabled(!ready || playing);
                    if(Action("package",Glyph::Package,"Package","Package project for Windows",Caption,Fill::Quiet,108))
                        m_Dialogs.m_PackagePanel=true;
                    ImGui::EndDisabled();
                    ImGui::SameLine();
                }
                ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(),searchLeft));
                if(showText)
                {
                    const auto p=ImGui::GetCursorScreenPos();
                    const bool activate=ImGui::InvisibleButton("Quick Find",{searchWidth,30});
                    auto& d=*ImGui::GetWindowDrawList();
                    d.AddRectFilled(p,{p.x+searchWidth,p.y+30},Field,5);
                    d.AddRect(p,{p.x+searchWidth,p.y+30},ImGui::IsItemHovered()?Accent:Border,5);
                    Icon(d,Glyph::Search,{p.x+16,p.y+15},16,Caption);
                    Text(d,{p.x+32,p.y+6},16,Muted,width>=1390?"Find anything":"Quick find");
                    const auto hotkey=m_Dialogs.m_Bindings.Label(EditorAction::Commands);
                    const float keyWidth=ImGui::CalcTextSize(hotkey).x+13;
                    if(searchWidth>keyWidth+103) Keycap(d,{p.x+searchWidth-keyWidth-7,p.y+5},hotkey,keyWidth);
                    if(activate) m_QuickFind.Request(EditorQuickFind::Scope::All);
                }
                if ((!showText && Action("commands",Glyph::Search,nullptr,m_Dialogs.m_Bindings.Hint(EditorAction::Commands,"Find commands, actors or assets").c_str(),Caption)) ||
                    (shortcut && m_Dialogs.m_Bindings.Pressed(EditorAction::Commands)))
                    m_QuickFind.Request(EditorQuickFind::Scope::All);
                if (shortcut && !playing && m_Dialogs.m_Bindings.Pressed(EditorAction::Assets))
                    m_QuickFind.Request(EditorQuickFind::Scope::Assets);
                if (shortcut && !playing && m_Dialogs.m_Bindings.Pressed(EditorAction::Actors))
                    m_QuickFind.Request(EditorQuickFind::Scope::Actors);
                ImGui::SameLine();
                ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(),width-82.f));
                if(Action("layout",Glyph::Panel,nullptr,"Workspace layout",Blue,Fill::Quiet,30))
                    ImGui::OpenPopup("Select workspace");
                if(ImGui::BeginPopup("Select workspace"))
                {
                    DrawLayoutPicker();
                    ImGui::EndPopup();
                }
                ImGui::SameLine();
                ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(),width-43.f));
                if(Tool("focus",m_Dialogs.m_FullViewport ? Glyph::Minimize : Glyph::Maximize,nullptr,
                        m_Dialogs.m_Bindings.Hint(EditorAction::Immersive,"Toggle immersive viewport").c_str(),m_Dialogs.m_FullViewport?Fill::Active:Fill::Quiet,0,30) ||
                    (workspaceShortcut && m_Dialogs.m_Bindings.Pressed(EditorAction::Immersive)))
                    m_Dialogs.ToggleImmersive();
                ImGui::PopStyleVar();
                DrawCommands(ready && !playing);
            }

            void FocusContent()
            {
                m_Dialogs.m_ContentDrawer=!m_Dialogs.m_ContentDrawer;
                m_Dialogs.m_FocusAssetSearch=m_Dialogs.m_ContentDrawer;
                if(!m_Dialogs.m_ContentDrawer) ImGui::SetWindowFocus(m_Dialogs.ViewportName());
            }

            void DrawCommands(bool editable)
            {
                using namespace UI;
                using Intent=EditorSceneDialogs::Intent;
                if(!m_Dialogs.m_QuickQuery.empty())
                    m_QuickFind.Request(EditorQuickFind::Scope::All,std::exchange(m_Dialogs.m_QuickQuery,{}));
                if(!m_QuickFind.Visible()) return;
                auto& doc=m_Context.GetDocument();
                using Entry=EditorQuickFind::Command;
                const bool selection=editable && m_Context.CanEditSelection() && doc.GetSelectedActorId().IsValid();
                std::vector<Entry> actions{
                    {Glyph::UserSettings,"Editor preferences","Ctrl+,",true,[&]{m_Dialogs.m_ShowPreferences=true;}},
                    {Glyph::Cube,"Toggle Place Actors","",true,[&]{m_Dialogs.SetPlace(!m_Dialogs.m_ShowPlace);}},
                    {Glyph::Sequence,"Toggle level sequence",m_Dialogs.m_Bindings.Label(EditorAction::Sequence),editable,[&]{m_SequencePanel.Toggle(m_Context,m_Dialogs);}},
                    {Glyph::Sun,"Toggle Lighting Mixer",m_Dialogs.m_Bindings.Label(EditorAction::Lighting),editable,[&]{m_Dialogs.ToggleLighting();}},
                    {Glyph::Bulb,"Mix scene lights","",editable,[&]{
                        if(!m_Dialogs.m_LightingPanel) m_Dialogs.ToggleLighting();
                        m_Dialogs.m_ShowLights=true;}},
                    {Glyph::FolderOpen,"Find assets",m_Dialogs.m_Bindings.Label(EditorAction::Drawer),editable,[&]{ FocusContent(); }},
                    {Glyph::Layers,"Search scene hierarchy","",editable,[&]{
                        m_Dialogs.m_FullViewport=false; m_Dialogs.m_FocusActorSearch=true;
                        ImGui::SetWindowFocus("Scene Hierarchy"); }},
                    {Glyph::Focus,"Frame selection","F",selection,[&]{ m_Dialogs.m_FocusActor=true; }},
                    {Glyph::Maximize,"Toggle immersive viewport",m_Dialogs.m_Bindings.Label(EditorAction::Immersive),true,[&]{ m_Dialogs.ToggleImmersive(); }},
                    {Glyph::Rename,"Rename selected actor","F2",selection,[&]{
                        m_Dialogs.m_FullViewport=false; m_Dialogs.m_RenameSelected=true; ImGui::SetWindowFocus("Inspector"); }},
                    {Glyph::Copy,"Duplicate selected actors","Ctrl+D",selection,[&]{m_Dialogs.Report(doc.DuplicateActors(doc.GetSelectedActorIds()));}},
                    {Glyph::Add,"Add empty actor","",editable,[&]{m_Dialogs.Report(doc.CreateActor("Actor"));}},
                    {Glyph::Save,"Save scene","Ctrl+S",editable,[&]{m_Dialogs.Save();}},
                    {Glyph::Project,"Package project for Windows","",editable,[&]{m_Dialogs.m_PackagePanel=true;}},
                    {Glyph::Layers,"Save all levels","Ctrl+Alt+S",editable,[&]{m_Dialogs.SaveAll();}},
                    {Glyph::Folder,"Move selection to folder","Ctrl+G",selection,[&]{m_Dialogs.m_RequestFolder=true;m_Dialogs.m_FullViewport=false;}},
                    {Glyph::Import,"Drop selection to floor","End",selection,[&]{m_Dialogs.Report(SnapSelectionToFloor(m_Context));}},
                    {Glyph::SelectBox,m_Context.SceneView().Isolated()?"Restore visibility":"Isolate selection","Shift+H",
                        editable && (selection || m_Context.SceneView().Isolated()),[&]{m_Dialogs.Report(m_Context.ToggleIsolation());}},
                    {Glyph::Eye,"Reveal all actors","Ctrl+H",editable,[&]{m_Context.SceneView().RevealAll();}},
                    {Glyph::Camera,"Save viewport screenshot","F9",editable,[&]{m_Context.m_CaptureRequest=ViewportCapture::Screenshot;}},
                    {Glyph::Layers,"View saved level dependencies","",editable && !doc.GetPath().empty(),[&]{
                        const auto entry=m_Context.GetProjectContext().MakeAssetPath(doc.GetPath());
                        if(entry.IsValid()) m_Dialogs.m_ReferenceRequest=entry.m_Path.ToString();
                    }},
                    {Glyph::Person,"Configure player and camera","",editable,[&]{m_Dialogs.m_ShowPlayer=true;}},
                    {Glyph::Settings,"Project settings and startup level","",editable,[&]{m_Dialogs.m_ShowProjectSettings=true;}},
                    {Glyph::Scene,"Use view as project cover","Ctrl+F9",editable,[&]{m_Context.m_CaptureRequest=ViewportCapture::ProjectCover;}},
                    {Glyph::History,"Edit history","",editable,[&]{m_RequestHistory=true;}},
                    {Glyph::File,"Save scene as","Ctrl+Shift+S",editable,[&]{m_Dialogs.Save(true);}},
                    {Glyph::Scene,"New scene","Ctrl+N",editable,[&]{m_RequestNewLevel=true;}},
                    {Glyph::Folder,"Open scene","Ctrl+O",editable,[&]{m_Dialogs.Request(Intent::Open);}},
                    {Glyph::Bolt,"Simulate physics",m_Dialogs.m_Bindings.Label(EditorAction::Simulate),editable,[&]{StartPlay(true);}},
                    {Glyph::Play,"Play in viewport",m_Dialogs.m_Bindings.Label(EditorAction::Play),editable,[&]{StartPlay();}},
                    {Glyph::Stop,"Stop play","Esc",m_Context.IsPlaying() || m_Context.PreparingViewportPlay(),[&]{m_Context.StopPlay();}},
                    {Glyph::Panel,"Restore default layout","",true,[&]{m_Dialogs.SetLayout(EditorLayout::Level);m_bRequestLayoutReset=true;}},
                    {Glyph::Settings,"Frame diagnostics","",true,[&]{m_bFrameInspector=true;}},
                    {Glyph::Clock,"Motion preview","",editable,[&]{m_bPosePreview=true;}},
                    {Glyph::Cube,"Foliage brush","",editable,[&]{m_bFoliage=true;}},
                    {Glyph::Search,"Find references","",editable,[&]{m_bReferences=true;}},
                    {Glyph::File,"Log console","",true,[&]{m_Dialogs.ToggleUtility("Log Console");}}
                };
                for(const auto& tool:PlacementTools())
                {
                    actions.push_back({Glyph::Cube,std::string("Place ")+tool.name,"",editable,
                        [&,name=tool.name]{m_Dialogs.m_PlaceRequest=name;}});
                }
                m_QuickFind.Draw(m_Context,m_Dialogs,actions,editable);
            }

            void DrawMenus()
            {
                using Intent = EditorSceneDialogs::Intent;
                EditorSceneDocument& doc = m_Context.GetDocument();
                const bool playing = m_Context.IsPlaying();
                const bool idle = !m_Dialogs.IsBusy() && !playing && !doc.IsTransactionActive();
                const bool canShortcut = idle && !m_SequencePanel.OwnsKeyboard(m_Context) && !ImGui::GetIO().WantTextInput && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup);
                const auto shortcut = [canShortcut](ImGuiKeyChord keys)
                {
                    return canShortcut && ImGui::Shortcut(keys, ImGuiInputFlags_RouteGlobal);
                };
                const auto* activePanel=ImGui::GetCurrentContext()->NavWindow;
                const auto* content=ImGui::FindWindowByName("Asset Browser");
                const bool inAssets=m_Dialogs.m_ContentDrawer || (activePanel && content &&
                    m_Dialogs.m_PinContent && activePanel->RootWindow==content->RootWindow);
                const bool sceneKeys=!inAssets && !m_Dialogs.m_Pilot;
                const auto actorShortcut=[&](ImGuiKeyChord chord){return sceneKeys && shortcut(chord);};
                if (actorShortcut(ImGuiKey_F) && doc.GetSelectedActorId().IsValid() &&
                    !ImGui::IsMouseDown(ImGuiMouseButton_Right)) m_Dialogs.m_FocusActor=true;
                if (actorShortcut(ImGuiMod_Ctrl | ImGuiKey_H)) m_Context.SceneView().RevealAll();
                if(actorShortcut(ImGuiMod_Shift|ImGuiKey_H) && (doc.GetSelectedActorId().IsValid() || m_Context.SceneView().Isolated()))
                    m_Dialogs.Report(m_Context.ToggleIsolation());
                if (actorShortcut(ImGuiKey_H))
                    for (auto id:doc.GetSelectedActorIds()) m_Context.SceneView().m_Hidden.insert(id);
                if (actorShortcut(ImGuiMod_Ctrl | ImGuiKey_G) && m_Context.CanEditSelection())
                {
                    m_Dialogs.m_RequestFolder=true;
                    m_Dialogs.m_FullViewport=false;
                    ImGui::SetWindowFocus("Scene Hierarchy");
                }
                if (actorShortcut(ImGuiKey_F2) && m_Context.CanEditSelection() && doc.GetSelectedActorIds().size()==1)
                {
                    m_Dialogs.m_FullViewport=false;
                    m_Dialogs.m_RenameSelected=true;
                    ImGui::SetWindowFocus("Inspector");
                }
                if (actorShortcut(ImGuiMod_Ctrl | ImGuiKey_B))
                {
                    const auto* actor=m_Context.GetWorld().GetSceneObjectRegistry().ResolveActor(doc.GetSelectedActorId()).m_Actor;
                    const auto* mesh=actor ? actor->GetComponent<Ant::Scene::StaticMeshComponent>() : nullptr;
                    if(mesh && mesh->GetStaticMeshReference().IsValid())
                        m_Dialogs.RevealAsset(mesh->GetStaticMeshReference().GetAssetPath().ToString());
                }
                if(!ImGui::IsAnyItemActive() && sceneKeys && doc.IsOpen())
                {
                    if(shortcut(ImGuiMod_Ctrl|ImGuiKey_A)) m_Dialogs.Report(SelectEditableActors(m_Context,SelectionRule::All));
                    if(shortcut(ImGuiMod_Ctrl|ImGuiMod_Shift|ImGuiKey_A)) m_Context.GetSelection().Clear();
                    if(shortcut(ImGuiMod_Ctrl|ImGuiKey_I)) m_Dialogs.Report(SelectEditableActors(m_Context,SelectionRule::Invert));
                    if(doc.GetSelectedActorId().IsValid())
                    {
                        if(shortcut(ImGuiMod_Ctrl|ImGuiKey_C)) m_Dialogs.CopyActors();
                        if(shortcut(ImGuiMod_Ctrl|ImGuiKey_X)) m_Dialogs.CopyActors(true);
                    }
                    if(doc.ClipboardCount() && shortcut(ImGuiMod_Ctrl|ImGuiKey_V))
                        m_Dialogs.Report(doc.PasteActors());
                }
                if (shortcut(ImGuiMod_Ctrl | ImGuiKey_N)) m_RequestNewLevel=true;
                if (shortcut(ImGuiKey_F9)) m_Context.m_CaptureRequest=ViewportCapture::Screenshot;
                if (shortcut(ImGuiMod_Ctrl|ImGuiKey_F9)) m_Context.m_CaptureRequest=ViewportCapture::ProjectCover;
                if (shortcut(ImGuiMod_Ctrl | ImGuiKey_O)) m_Dialogs.Request(Intent::Open);
                if (shortcut(ImGuiMod_Ctrl | ImGuiKey_S)) m_Dialogs.Save();
                if (shortcut(ImGuiMod_Ctrl | ImGuiMod_Alt | ImGuiKey_S)) m_Dialogs.SaveAll();
                if (shortcut(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_S)) m_Dialogs.Save(true);
                if (doc.CanUndo() && actorShortcut(ImGuiMod_Ctrl | ImGuiKey_Z)) m_Dialogs.Report(doc.Undo());
                if (doc.CanRedo() && actorShortcut(ImGuiMod_Ctrl | ImGuiKey_Y)) m_Dialogs.Report(doc.Redo());

                if (m_Context.CanEditSelection() && doc.GetSelectedActorId().IsValid())
                {
                    if (actorShortcut(ImGuiMod_Ctrl | ImGuiKey_D))
                        m_Dialogs.Report(doc.DuplicateActors(doc.GetSelectedActorIds()));
                    if (actorShortcut(ImGuiKey_End)) m_Dialogs.Report(SnapSelectionToFloor(m_Context));
                    if (actorShortcut(ImGuiKey_Delete)) m_Dialogs.Report(doc.DeleteActors(doc.GetSelectedActorIds()));
                }
                if (ImGui::BeginMenu("File", idle))
                {
                    const auto phase=m_Dialogs.GetScenePlayStatus().m_Phase;
                    const bool canSwitch=!doc.IsTransactionActive() && phase!=EditorScenePlayPhase::Queued &&
                        phase!=EditorScenePlayPhase::Running && phase!=EditorScenePlayPhase::Cooking;
                    if (ImGui::MenuItem("New Project...",nullptr,false,canSwitch)) m_ProjectPicker=true;
                    if (ImGui::MenuItem("Open Project...",nullptr,false,canSwitch)) m_ProjectPicker=false;
                    if (ImGui::MenuItem("Project Settings...",nullptr,false,canSwitch && doc.IsOpen() && !playing))
                        m_Dialogs.m_ShowProjectSettings=true;
                    ImGui::Separator();
                    if (ImGui::MenuItem("New Level...", "Ctrl+N")) m_RequestNewLevel=true;
                    if (ImGui::MenuItem("Open Level...", "Ctrl+O")) m_Dialogs.Request(Intent::Open);
                    if (ImGui::MenuItem("Reopen", nullptr, false, !doc.GetPath().empty()))
                        m_Dialogs.Request(Intent::Reopen);
                    ImGui::Separator();
                    if (ImGui::MenuItem("Save", "Ctrl+S")) m_Dialogs.Save();
                    if (ImGui::MenuItem("Save As...", "Ctrl+Shift+S")) m_Dialogs.Save(true);
                    if (ImGui::MenuItem("Save All Levels","Ctrl+Alt+S")) m_Dialogs.SaveAll();
                    if (ImGui::MenuItem("Package Project...",nullptr,false,doc.IsOpen() && !playing)) m_Dialogs.m_PackagePanel=true;
                    ImGui::Separator();
                    if(ImGui::BeginMenu("Compare viewport",!playing))
                    {
                        ComparisonMenu(m_Context);
                        ImGui::EndMenu();
                    }
                    if (ImGui::MenuItem("Save viewport screenshot","F9")) m_Context.m_CaptureRequest=ViewportCapture::Screenshot;
                    if (ImGui::MenuItem("Use view as project cover","Ctrl+F9")) m_Context.m_CaptureRequest=ViewportCapture::ProjectCover;
                    ImGui::Separator();
                    if (ImGui::MenuItem("Write Recovery Snapshot")) m_Dialogs.Report(doc.WriteRecovery());
                    if (ImGui::MenuItem("Recover Scene")) m_Dialogs.Request(Intent::Recover);
                    ImGui::EndMenu();
                }
                if (ImGui::BeginMenu("Scenes",idle && !playing && !doc.IsTransactionActive()))
                {
                    const auto tabs=doc.Tabs();
                    for (const auto& tab:tabs)
                    {
                        const auto utf8=tab.m_Path.filename().u8string();
                        auto label=utf8.empty()?std::string("Untitled"):std::string(reinterpret_cast<const char*>(utf8.c_str()));
                        label+=(tab.m_bDirty?" *##":"##")+tab.m_Scene.ToString();
                        if (ImGui::MenuItem(label.c_str(),nullptr,tab.m_bActive) && !tab.m_bActive)
                            m_Dialogs.Report(doc.SwitchTab(tab.m_Scene));
                    }
                    if (ImGui::MenuItem("Close scene",nullptr,false,tabs.size()>1 && !doc.IsDirty()))
                        m_Dialogs.Report(doc.CloseTab(doc.GetSceneId()));
                    ImGui::Separator();
                    if (ImGui::BeginMenu("Open in new tab"))
                    {
                        for (const auto& entry : m_Context.GetAssetBrowserModel().GetEntries())
                            if (entry.m_Type==Ant::Asset::AssetType::Scene && ImGui::MenuItem(entry.m_AssetPathText.c_str()))
                                m_Dialogs.Report(doc.OpenTab(entry.m_Data.m_SourceFile));
                        ImGui::EndMenu();
                    }
                    ImGui::EndMenu();
                }
                if (ImGui::BeginMenu("Edit", idle))
                {
                    const bool selected=doc.GetSelectedActorId().IsValid();
                    if(ImGui::BeginMenu("Select",doc.IsOpen()))
                    {
                        if(ImGui::MenuItem("All editable actors","Ctrl+A"))
                            m_Dialogs.Report(SelectEditableActors(m_Context,SelectionRule::All));
                        if(ImGui::MenuItem("Clear selection","Ctrl+Shift+A")) m_Context.GetSelection().Clear();
                        if(ImGui::MenuItem("Invert selection","Ctrl+I"))
                            m_Dialogs.Report(SelectEditableActors(m_Context,SelectionRule::Invert));
                        ImGui::Separator();
                        if(ImGui::MenuItem("Actors using the same mesh",nullptr,false,selected))
                            m_Dialogs.Report(SelectEditableActors(m_Context,SelectionRule::SameMesh));
                        if(ImGui::MenuItem("Actors with the same material override",nullptr,false,selected))
                            m_Dialogs.Report(SelectEditableActors(m_Context,SelectionRule::SameMaterial));
                        ImGui::EndMenu();
                    }
                    if(ImGui::BeginMenu("Arrange",m_Context.GetSelection().Count()>=2 && m_Context.CanEditSelection()))
                    {
                        DrawArrangeMenu(m_Context,m_Dialogs);
                        ImGui::EndMenu();
                    }
                    if(ImGui::MenuItem("Cut actors","Ctrl+X",false,selected && m_Context.CanEditSelection()))
                        m_Dialogs.CopyActors(true);
                    if(ImGui::MenuItem("Copy actors","Ctrl+C",false,selected)) m_Dialogs.CopyActors();
                    if(ImGui::MenuItem("Paste actors in place","Ctrl+V",false,doc.ClipboardCount() && doc.IsOpen()))
                        m_Dialogs.Report(doc.PasteActors());
                    ImGui::Separator();
                    if (ImGui::MenuItem("Find and replace references...",nullptr,false,doc.IsOpen() && !playing)) m_bReferences=true;
                    if (ImGui::MenuItem("View saved level dependencies...",nullptr,false,!doc.GetPath().empty() && !playing))
                    {
                        const auto entry=m_Context.GetProjectContext().MakeAssetPath(doc.GetPath());
                        if(entry.IsValid()) m_Dialogs.m_ReferenceRequest=entry.m_Path.ToString();
                    }
                    if (ImGui::MenuItem("Find actors...",m_Dialogs.m_Bindings.Label(EditorAction::Actors),false,doc.IsOpen()))
                        m_QuickFind.Request(EditorQuickFind::Scope::Actors);
                    if (ImGui::MenuItem("Find assets...",m_Dialogs.m_Bindings.Label(EditorAction::Assets),false,doc.IsOpen()))
                        m_QuickFind.Request(EditorQuickFind::Scope::Assets);
                    if (ImGui::MenuItem("Edit history...",nullptr,false,doc.IsOpen())) m_RequestHistory=true;
                    if(ImGui::MenuItem("Editor Preferences...","Ctrl+,")) m_Dialogs.m_ShowPreferences=true;
                    ImGui::Separator();
                    if (ImGui::MenuItem("Undo", "Ctrl+Z", false, doc.CanUndo())) m_Dialogs.Report(doc.Undo());
                    if (ImGui::MenuItem("Redo", "Ctrl+Y", false, doc.CanRedo())) m_Dialogs.Report(doc.Redo());
                    ImGui::EndMenu();
                }
                if (ImGui::BeginMenu("Play", !m_Dialogs.IsBusy()))
                {
                    if(m_Context.PreparingViewportPlay() && ImGui::MenuItem("Cancel viewport launch","Esc")) m_Context.StopPlay();
                    ImGui::BeginDisabled(m_Context.PreparingViewportPlay());
                    if(!playing && ImGui::MenuItem("Player and Camera...",nullptr,false,doc.IsOpen() && !doc.IsTransactionActive()))
                        m_Dialogs.m_ShowPlayer=true;
                    if(!playing && ImGui::MenuItem("Simulate physics",m_Dialogs.m_Bindings.Label(EditorAction::Simulate),false,doc.IsOpen() && !doc.IsTransactionActive())) StartPlay(true);
                    if (!playing && ImGui::MenuItem("Play in Viewport", nullptr, false, doc.IsOpen() && !doc.IsTransactionActive()))
                        StartPlay();
                    ImGui::EndDisabled();
                    if (playing)
                    {
                        const bool paused = m_Context.IsPlayPaused();
                        if (ImGui::MenuItem(paused ? "Resume" : "Pause")) m_Context.PausePlay(!paused);
                        if (ImGui::MenuItem("Step", nullptr, false, paused)) m_Context.StepPlay();
                        if(m_Context.IsSimulating() && ImGui::MenuItem("Keep simulation changes...","K")) m_PhysicsReview.Request();
                        if (ImGui::MenuItem("Stop")) m_Context.StopPlay();
                    }
                    ImGui::Separator();
                    const bool canPlay = !playing && m_Dialogs.CanRequestScenePlay();
                    if (ImGui::MenuItem("Play Saved Scene", nullptr, false, canPlay && !doc.GetPath().empty()))
                        (void)m_Dialogs.RequestScenePlay(EditorScenePlayAction::PlaySaved);
                    if (ImGui::MenuItem("Save and Play", nullptr, false, canPlay))
                        (void)m_Dialogs.RequestScenePlay(EditorScenePlayAction::SaveAndPlay);
                    const auto& status = m_Dialogs.GetScenePlayStatus();
                    if (status.m_Phase == EditorScenePlayPhase::Queued || status.m_Phase == EditorScenePlayPhase::Cooking ||
                        status.m_Phase == EditorScenePlayPhase::Running)
                        if (ImGui::MenuItem("Cancel Staged Play")) m_Dialogs.CancelScenePlay();
                    if (!status.m_Message.empty())
                    {
                        ImGui::Separator();
                        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 440.0f);
                        ImGui::TextUnformatted(status.m_Message.c_str());
                        ImGui::PopTextWrapPos();
                    }
                    ImGui::EndMenu();
                }
                const auto actor = doc.GetSelectedActorId();
                if (ImGui::BeginMenu("Prefab", idle && actor.IsValid()))
                {
                    if (ImGui::MenuItem("Create from Selection..."))
                    {
                        m_PrefabActor = actor;
                        m_PathBuffer.fill('\0');
                    }
                    if (ImGui::MenuItem("Preview Instance Refresh...", nullptr, false, doc.GetPrefabInstance(actor).has_value()))
                    {
                        auto diff = doc.PreviewPrefabRefresh(actor);
                        if (diff)
                        {
                            m_DiffActor = actor;
                            m_PrefabDiff = std::move(diff.GetValue());
                        }
                        else m_Dialogs.Report(Ant::Status::Failure(diff.GetError()));
                    }
                    ImGui::EndMenu();
                }
            }

            void DrawPrefabDiff()
            {
                constexpr const char* title = "Prefab Instance Refresh";
                if (m_PrefabDiff && !ImGui::IsPopupOpen(title)) ImGui::OpenPopup(title);
                if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
                if (m_PrefabDiff)
                {
                    ImGui::Text("Instance revision %llu   Template revision %llu",
                        static_cast<unsigned long long>(m_PrefabDiff->m_InstanceRevision),
                        static_cast<unsigned long long>(m_PrefabDiff->m_TemplateRevision));
                    if (m_PrefabDiff->m_Items.empty()) ImGui::TextUnformatted("No authored differences");
                    else
                    {
                        if (ImGui::BeginChild("Differences", ImVec2(500.0f, 200.0f), ImGuiChildFlags_Borders))
                            for (const auto& item : m_PrefabDiff->m_Items)
                            {
                                ImGui::Text("%s  %s", item.m_Kind.c_str(), item.m_Field.c_str());
                                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", item.m_TemplateObject.ToString().c_str());
                            }
                        ImGui::EndChild();
                    }
                    if (!m_PrefabDiff->m_BlockingError.empty())
                        ImGui::TextWrapped("%s", m_PrefabDiff->m_BlockingError.c_str());
                    ImGui::BeginDisabled(!m_PrefabDiff->m_BlockingError.empty());
                    if (ImGui::Button("Refresh"))
                    {
                        m_Dialogs.Report(m_Context.GetDocument().RefreshPrefab(m_DiffActor, m_PrefabDiff->m_TemplateFingerprint));
                        m_PrefabDiff.reset();
                    }
                    ImGui::EndDisabled();
                    ImGui::SameLine();
                }
                if (ImGui::Button("Close") || ImGui::IsKeyPressed(ImGuiKey_Escape)) m_PrefabDiff.reset();
                if (!m_PrefabDiff) ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }

            void DrawPrefabPrompt()
            {
                constexpr const char* title = "Create prefab";
                if (m_PrefabActor.IsValid() && !ImGui::IsPopupOpen(title))
                    ImGui::OpenPopup(title);
                if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
                    return;
                ImGui::TextDisabled("Enter a .antprefab path inside a project content root.");
                ImGui::SetNextItemWidth(480.0f);
                const bool enter = ImGui::InputText("##prefab-path", m_PathBuffer.data(),
                    m_PathBuffer.size(), ImGuiInputTextFlags_EnterReturnsTrue);
                ImGui::BeginDisabled(m_PathBuffer.front() == '\0');
                if ((ImGui::Button("Create") || enter) && m_PathBuffer.front() != '\0')
                {
                    const std::filesystem::path path(std::u8string(
                        reinterpret_cast<const char8_t*>(m_PathBuffer.data())));
                    m_Dialogs.Report(m_Context.GetDocument().CreatePrefab(path, m_PrefabActor));
                    m_PrefabActor = {};
                }
                ImGui::EndDisabled();
                ImGui::SameLine();
                if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape))
                    m_PrefabActor = {};
                if (!m_PrefabActor.IsValid())
                    ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }

            void DrawNewLevel()
            {
                using namespace UI;
                using Level=EditorSceneDocument::LevelTemplate;
                if(std::exchange(m_RequestNewLevel,false)) ImGui::OpenPopup("New Level");
                if(!ImGui::BeginPopupModal("New Level",nullptr,ImGuiWindowFlags_AlwaysAutoResize)) return;
                ImGui::PushFont(Strong(),22);
                ImGui::TextUnformatted("Choose a starting point");
                ImGui::PopFont();
                const bool block=std::ranges::any_of(m_Context.GetAssetBrowserModel().GetEntries(),[](const auto& item){
                    return item.m_AssetPathText=="asset://Game/Starter/Block.antmesh";
                });
                const char* names[]={"Basic","Daylight","Empty"};
                const char* summaries[]={"Lit floor with collision","Camera, sun and sky","No actors"};
                const Level types[]={Level::Basic,Level::Daylight,Level::Empty};
                if(ImGui::IsWindowAppearing()) m_LevelChoice=block?0:1;
                bool accept=false;
                for(int k=0;k<3;++k)
                {
                    if(k) ImGui::SameLine(0,10);
                    ImGui::BeginDisabled(k==0 && !block);
                    const auto p=ImGui::GetCursorScreenPos();
                    auto& d=*ImGui::GetWindowDrawList();
                    if(ImGui::InvisibleButton(names[k],{182,142},ImGuiButtonFlags_EnableNav)) m_LevelChoice=k;
                    if(ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)){accept=true;m_LevelChoice=k;}
                    d.AddRectFilled(p,{p.x+182,p.y+142},m_LevelChoice==k?Selection:ImGui::IsItemHovered()?Hover:Layer,6);
                    if(m_LevelChoice==k) d.AddRect(p,{p.x+182,p.y+142},Blue,6.f,0,2.f);
                    if(k==0)
                    {
                        ModelIcon(d,"Floor",{p.x+91,p.y+57},71);
                        Icon(d,Glyph::Sun,{p.x+111,p.y+26},21,Amber);
                        ModelIcon(d,"Cube",{p.x+89,p.y+37},31);
                    }
                    else Icon(d,k==1?Glyph::Sun:Glyph::Grid,{p.x+91,p.y+43},44,k==1?Amber:Muted);
                    Text(d,{p.x+15,p.y+89},19,Ink,names[k],true);
                    Text(d,{p.x+15,p.y+115},15,m_LevelChoice==k?Ink:Muted,summaries[k]);
                    ImGui::EndDisabled();
                    if(!k && !block) ImGui::SetItemTooltip("This project has no starter block mesh.");
                }
                ImGui::Dummy({1,5});
                if(Tool("cancel",Glyph::Close,"Cancel",nullptr,Fill::Quiet) || ImGui::IsKeyPressed(ImGuiKey_Escape))
                    ImGui::CloseCurrentPopup();
                ImGui::SameLine(455);
                if(Tool("create",Glyph::Plus,"Create",nullptr,Fill::Primary,124,32) || accept || ImGui::IsKeyPressed(ImGuiKey_Enter))
                {
                    ImGui::CloseCurrentPopup();
                    m_Dialogs.NewLevel(types[m_LevelChoice]);
                }
                ImGui::EndPopup();
            }

            void DrawDocumentPrompt()
            {
                using Prompt = EditorSceneDialogs::Prompt;
                const Prompt prompt = m_Dialogs.GetPrompt();
                if (prompt == Prompt::None)
                {
                    m_LastPrompt = Prompt::None;
                    return;
                }
                constexpr const char* title = "Scene document";
                if (!ImGui::IsPopupOpen(title)) ImGui::OpenPopup(title);
                if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
                if (prompt == Prompt::Changes)
                {
                    ImGui::TextUnformatted("Save changes to this scene?");
                    if (ImGui::Button("Save")) m_Dialogs.Save();
                    ImGui::SameLine();
                    if (ImGui::Button("Discard")) m_Dialogs.Discard();
                    ImGui::SameLine();
                }
                else if (prompt == Prompt::OfferRecovery)
                {
                    ImGui::TextUnformatted("A recovery snapshot is available for this project.");
                    if (ImGui::Button("Recover as untitled scene")) m_Dialogs.Discard();
                    ImGui::SameLine();
                }
                else if (prompt == Prompt::Error)
                {
                    ImGui::TextWrapped("%s", m_Dialogs.GetError().c_str());
                }
                else
                {
                    const bool save = prompt == Prompt::SavePath;
                    const bool fresh=prompt!=m_LastPrompt;
                    if(fresh) { m_PathBuffer.fill(0); m_LevelFilter.fill(0); }
                    ImGui::TextUnformatted(save?"Save level as":"Open a project level");
                    if(!save)
                    {
                        UI::Search("levels",m_LevelFilter.data(),m_LevelFilter.size(),"Search project levels",502.f,fresh);
                        const ImGuiTextFilter filter(m_LevelFilter.data());
                        ImGui::BeginChild("Project levels",{502,185});
                        std::optional<std::filesystem::path> chosen;
                        for(const auto& item:m_Context.GetAssetBrowserModel().GetEntries())
                        {
                            if(item.m_Type!=Ant::Asset::AssetType::Scene || !filter.PassFilter(item.m_AssetPathText.c_str())) continue;
                            ImGui::PushID(item.m_AssetPathText.c_str());
                            const auto p=ImGui::GetCursorScreenPos();
                            const auto name=item.m_Path.u8string();
                            if(ImGui::Selectable("##scene",reinterpret_cast<const char*>(name.c_str())==
                                std::string_view(m_PathBuffer.data()),ImGuiSelectableFlags_AllowDoubleClick|ImGuiSelectableFlags_DontClosePopups,{0,43}))
                            {
                                if(name.size()<m_PathBuffer.size()) std::memcpy(m_PathBuffer.data(),name.c_str(),name.size()+1);
                                if(ImGui::IsMouseDoubleClicked(0)) chosen=item.m_Path;
                            }
                            auto& draw=*ImGui::GetWindowDrawList();
                            UI::Icon(draw,UI::Glyph::Scene,{p.x+18,p.y+21},23,UI::Amber);
                            UI::Text(draw,{p.x+41,p.y+1},18,UI::Ink,item.m_DisplayName.c_str(),true,434);
                            UI::Text(draw,{p.x+41,p.y+23},15,UI::Muted,item.m_AssetPathText.c_str(),false,434);
                            ImGui::PopID();
                        }
                        ImGui::EndChild();
                        if(chosen) m_Dialogs.Open(*chosen);
                    }
                    else ImGui::TextDisabled("Enter a name for Content/Scenes, or a path inside a content root.");
                    if(save && fresh) ImGui::SetKeyboardFocusHere();
                    ImGui::SetNextItemWidth(502.f);
                    const bool enter=ImGui::InputTextWithHint("##scene-path",save?"NewLevel":"Choose a level or enter its path",
                        m_PathBuffer.data(),m_PathBuffer.size(),ImGuiInputTextFlags_EnterReturnsTrue);
                    ImGui::BeginDisabled(m_PathBuffer.front() == '\0');
                    if ((ImGui::Button(save ? "Save As" : "Open") || enter) && m_PathBuffer.front() != '\0')
                    {
                        const std::filesystem::path path(std::u8string(
                            reinterpret_cast<const char8_t*>(m_PathBuffer.data())));
                        if(save)
                        {
                            auto file=path;
                            if(!file.has_parent_path()) file=std::filesystem::path("Content/Scenes")/file;
                            if(file.extension().empty()) file+=".antscene";
                            m_Dialogs.SaveAs(file);
                        }
                        else m_Dialogs.Open(path);
                    }
                    ImGui::EndDisabled();
                    ImGui::SameLine();
                }
                if (ImGui::Button(prompt == Prompt::Error ? "OK" : "Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape))
                    m_Dialogs.Cancel();
                if (!m_Dialogs.IsBusy()) ImGui::CloseCurrentPopup();
                m_LastPrompt = prompt;
                ImGui::EndPopup();
            }

            bool m_RequestNewLevel=false;
            int m_LevelChoice=0;
            std::array<char,256> m_LevelFilter{};
            EditorSceneDialogs::Prompt m_LastPrompt = EditorSceneDialogs::Prompt::None;
            Ant::Scene::SceneObjectId m_PrefabActor;
            std::array<char, 4096> m_PathBuffer{};
#endif
            EditorContext& m_Context;
            EditorSceneDialogs& m_Dialogs;
            std::optional<bool> m_ProjectPicker;
            Ant::Scene::SceneObjectId m_DiffActor;
            std::optional<EditorPrefabDiff> m_PrefabDiff;
            std::string m_Notification;
            double m_SaveTime=-10;
            std::size_t m_Saves=0;
            bool m_RequestHistory=false;
            Ant::Guid m_HistoryScene;
            std::uint64_t m_HistoryTarget=0;
#if defined(_WIN32)
            EditorQuickFind m_QuickFind;
            EditorReferenceViewer m_ReferenceViewer;
            EditorPlayerPanel m_PlayerPanel;
            std::uint64_t m_ThumbnailRevision=0;
            EditorThumbnails* m_Thumbnails=nullptr;
#endif
            bool m_FocusContent = false;
            struct FrameObject
            {
                std::string m_Label, m_Scene;
                Ant::Scene::SceneObjectId m_Id;
            };

            void LoadFrameReport()
            {
                m_DiagnosticLines.clear();
                m_FrameObjects.clear();
                try
                {
                    const auto path=std::filesystem::path(reinterpret_cast<const char8_t*>(m_ReportPath.data()));
                    if (std::filesystem::file_size(path)>8*1024*1024)
                        throw std::runtime_error("frame report exceeds 8 MiB");
                    std::ifstream file(path,std::ios::binary);
                    const std::string bytes((std::istreambuf_iterator<char>(file)),{});
                    const auto parsed=Ant::Json::Parse(bytes,path.string());
                    using Kind=Ant::Json::ValueType;
                    if (!parsed || parsed.GetValue().GetType()!=Kind::Object) throw std::runtime_error("invalid frame report");
                    const auto& doc=parsed.GetValue().GetObject();
                    const auto text=[](const auto& value) {
                        if (value.GetType()!=Kind::String) throw std::runtime_error("expected frame report text");
                        return value.GetString();
                    };
                    const auto version=doc.at("version").ReadInt();
                    if (!version || version.GetValue()!=1 || text(doc.at("format"))!="AntFrame" ||
                        doc.at("lines").GetType()!=Kind::Array || doc.at("objects").GetType()!=Kind::Array)
                        throw std::runtime_error("expected an AntFrame v1 report from InspectFrame.py");
                    for (const auto& line:doc.at("lines").GetArray()) m_DiagnosticLines.push_back(text(line));
                    for (const auto& object:doc.at("objects").GetArray())
                    {
                        if (object.GetType()!=Kind::Object) throw std::runtime_error("invalid frame subject");
                        const auto& fields=object.GetObject();
                        const auto actor=text(fields.at("actor"));
                        const auto id=Ant::Scene::SceneObjectId::Parse(actor);
                        if (!id) throw std::runtime_error("invalid actor ID");
                        m_FrameObjects.push_back({"Locate "+text(fields.at("label"))+"##"+actor,
                                                  text(fields.at("scene")),id.GetValue()});
                    }
                }
                catch (const std::exception& error)
                {
                    m_DiagnosticLines={error.what()};
                    m_FrameObjects.clear();
                }
            }

            bool m_bFrameInspector=false, m_bPosePreview=false, m_bFoliage=false, m_ProjectGround=true;
            std::array<std::array<char,512>,3> m_Plants{};
            std::array<float,3> m_Center{},m_Exclude{},m_Cutoffs{0,34,12};
            float m_PlantScale=1,m_PlantYaw=0,m_Radius=2,m_Spacing=.35f;
            int m_Count=10,m_Seed=1,m_Species=1;
            std::size_t m_LastPlaced=0;
            std::array<char,1024> m_ReportPath{}, m_RepairPath{};
            std::vector<std::string> m_DiagnosticLines;
            std::vector<FrameObject> m_FrameObjects;
            Ant::Scene::SceneObjectId m_PreviewId;
            std::size_t m_PreviewClip=0;
            float m_PreviewTime=0;
            bool m_bReferences=false;
            Ant::Guid m_ReferenceScene;
            std::array<char,1024> m_Find{},m_Replace{};
            std::vector<EditorSceneDocument::Reference> m_References;
            bool m_bRequestLayoutReset = false;
        };
    }

    Ant::UniquePtr<Ant::DebugUI::IDebugUIPanel> CreateEditorDockspacePanel(EditorContext& context, EditorSceneDialogs& dialogs)
    {
        return Ant::MakeUnique<EditorDockspacePanel>(context, dialogs);
    }
}
