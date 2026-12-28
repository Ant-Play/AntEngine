#include "EditorImGuiPanels.h"

#include "DebugUIPanel.h"
#include "EditorContext.h"
#include "EditorImGuiTrace.h"
#include "EditorSceneDialogs.h"
#include "Actor.h"
#include "StaticMeshAsset.h"
#include "StaticMeshComponent.h"
#include "Serialization/Json.h"
#include <fstream>
#ifdef GetObject
#undef GetObject
#endif

#include <array>
#include <algorithm>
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
                ImGuiViewport* viewport = ImGui::GetMainViewport();

                if (ImGui::BeginMainMenuBar())
                {
                    DrawMenus();
                    if (ImGui::BeginMenu("Window"))
                    {
                        if (ImGui::MenuItem("Frame diagnostics")) m_bFrameInspector=true;
                        if (ImGui::MenuItem("Motion preview")) m_bPosePreview=true;
                        if (ImGui::MenuItem("Foliage brush")) m_bFoliage=true;
                        if (ImGui::MenuItem("Reset Layout"))
                        {
                            m_bRequestLayoutReset = true;
                        }
                        ImGui::EndMenu();
                    }
                    const auto name = m_Context.GetDocument().GetPath().filename().u8string();
                    ImGui::TextDisabled("%s%s",
                        name.empty() ? "Untitled" : reinterpret_cast<const char*>(name.c_str()),
                        m_Context.GetDocument().IsDirty() ? " *" : "");
                    if (m_Context.GetDocument().HasPendingGameplayUpgrade())
                        ImGui::TextDisabled("Gameplay components imported (save to keep)");
                    const auto& play = m_Dialogs.GetScenePlayStatus();
                    if (play.m_Phase != EditorScenePlayPhase::Idle)
                    {
                        ImGui::TextUnformatted(play.m_Phase == EditorScenePlayPhase::Failed ? "Play failed" :
                            play.m_Phase == EditorScenePlayPhase::Completed ? "Play finished" :
                            play.m_Phase == EditorScenePlayPhase::Canceled ? "Play canceled" :
                            play.m_Phase == EditorScenePlayPhase::Running ? "Playing" : "Cooking");
                        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", play.m_Message.c_str());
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
                                    const bool scrubbed=ImGui::SliderFloat("Seconds",&m_PreviewTime,0.f,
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
                DrawPrefabPrompt();
                DrawPrefabDiff();
                DrawProjectPrompt();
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
#if defined(_WIN32)
            void DrawMenus()
            {
                using Intent = EditorSceneDialogs::Intent;
                EditorSceneDocument& doc = m_Context.GetDocument();
                const bool playing = m_Context.IsPlaying();
                const bool idle = !m_Dialogs.IsBusy() && !playing;
                const bool canShortcut = idle && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup);
                const auto shortcut = [canShortcut](ImGuiKeyChord keys)
                {
                    return canShortcut && ImGui::Shortcut(keys, ImGuiInputFlags_RouteGlobal);
                };
                if (shortcut(ImGuiMod_Ctrl | ImGuiKey_N)) m_Dialogs.Request(Intent::New);
                if (shortcut(ImGuiMod_Ctrl | ImGuiKey_O)) m_Dialogs.Request(Intent::Open);
                if (shortcut(ImGuiMod_Ctrl | ImGuiKey_S)) m_Dialogs.Save();
                if (shortcut(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_S)) m_Dialogs.Save(true);
                if (doc.CanUndo() && shortcut(ImGuiMod_Ctrl | ImGuiKey_Z)) m_Dialogs.Report(doc.Undo());
                if (doc.CanRedo() && shortcut(ImGuiMod_Ctrl | ImGuiKey_Y)) m_Dialogs.Report(doc.Redo());

                if (ImGui::BeginMenu("File", idle))
                {
                    if (ImGui::MenuItem("New Project..."))
                    {
                        m_ProjectPath.fill('\0');
                        m_NewProject = true;
                    }
                    ImGui::Separator();
                    if (ImGui::MenuItem("New", "Ctrl+N")) m_Dialogs.Request(Intent::New);
                    if (ImGui::MenuItem("Open...", "Ctrl+O")) m_Dialogs.Request(Intent::Open);
                    if (ImGui::MenuItem("Reopen", nullptr, false, !doc.GetPath().empty()))
                        m_Dialogs.Request(Intent::Reopen);
                    ImGui::Separator();
                    if (ImGui::MenuItem("Save", "Ctrl+S")) m_Dialogs.Save();
                    if (ImGui::MenuItem("Save As...", "Ctrl+Shift+S")) m_Dialogs.Save(true);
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
                    if (ImGui::MenuItem("References...",nullptr,false,doc.IsOpen() && !playing)) m_bReferences=true;
                    if (ImGui::MenuItem("Undo", "Ctrl+Z", false, doc.CanUndo())) m_Dialogs.Report(doc.Undo());
                    if (ImGui::MenuItem("Redo", "Ctrl+Y", false, doc.CanRedo())) m_Dialogs.Report(doc.Redo());
                    ImGui::EndMenu();
                }
                if (ImGui::BeginMenu("Play", !m_Dialogs.IsBusy()))
                {
                    if (!playing && ImGui::MenuItem("Play in Viewport", nullptr, false, doc.IsOpen() && !doc.IsTransactionActive()))
                        m_Dialogs.Report(m_Context.Play());
                    if (playing)
                    {
                        const bool paused = m_Context.IsPlayPaused();
                        if (ImGui::MenuItem(paused ? "Resume" : "Pause")) m_Context.PausePlay(!paused);
                        if (ImGui::MenuItem("Step", nullptr, false, paused)) m_Context.StepPlay();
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

            void DrawProjectPrompt()
            {
                constexpr const char* title = "New Project";
                if (m_NewProject && !ImGui::IsPopupOpen(title)) ImGui::OpenPopup(title);
                if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
                ImGui::TextUnformatted("Choose a .antproject file in an empty directory.");
                ImGui::SetNextItemWidth(480.0f);
                const bool enter = ImGui::InputText("Project file", m_ProjectPath.data(),
                    m_ProjectPath.size(), ImGuiInputTextFlags_EnterReturnsTrue);
                ImGui::BeginDisabled(m_ProjectPath.front() == '\0');
                if ((ImGui::Button("Create") || enter) && m_ProjectPath.front() != '\0')
                {
                    m_Dialogs.CreateProject(std::filesystem::path(std::u8string(
                        reinterpret_cast<const char8_t*>(m_ProjectPath.data()))));
                    m_NewProject = false;
                }
                ImGui::EndDisabled();
                ImGui::SameLine();
                if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) m_NewProject = false;
                if (!m_NewProject) ImGui::CloseCurrentPopup();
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
                    if (prompt != m_LastPrompt)
                    {
                        m_PathBuffer.fill('\0');
                        ImGui::SetKeyboardFocusHere();
                    }
                    ImGui::TextUnformatted(save ? "Save scene as" : "Open scene");
                    ImGui::TextDisabled("Enter a .antscene path, relative to the project or absolute.");
                    ImGui::SetNextItemWidth(480.0f);
                    const bool enter = ImGui::InputText("##scene-path", m_PathBuffer.data(),
                        m_PathBuffer.size(), ImGuiInputTextFlags_EnterReturnsTrue);
                    ImGui::BeginDisabled(m_PathBuffer.front() == '\0');
                    if ((ImGui::Button(save ? "Save As" : "Open") || enter) && m_PathBuffer.front() != '\0')
                    {
                        const std::filesystem::path path(std::u8string(
                            reinterpret_cast<const char8_t*>(m_PathBuffer.data())));
                        if (save) m_Dialogs.SaveAs(path);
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

            EditorSceneDialogs::Prompt m_LastPrompt = EditorSceneDialogs::Prompt::None;
            Ant::Scene::SceneObjectId m_PrefabActor;
            std::array<char, 4096> m_PathBuffer{};
#endif
            EditorContext& m_Context;
            EditorSceneDialogs& m_Dialogs;
            bool m_NewProject = false;
            Ant::Scene::SceneObjectId m_DiffActor;
            std::optional<EditorPrefabDiff> m_PrefabDiff;
            std::array<char, 1024> m_ProjectPath{};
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
