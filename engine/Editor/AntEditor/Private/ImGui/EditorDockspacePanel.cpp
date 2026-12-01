#include "EditorImGuiPanels.h"

#include "DebugUIPanel.h"
#include "EditorContext.h"
#include "EditorImGuiTrace.h"
#include "EditorSceneDialogs.h"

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
                if (ImGui::BeginMenu("Edit", idle))
                {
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
            bool m_bRequestLayoutReset = false;
        };
    }

    Ant::UniquePtr<Ant::DebugUI::IDebugUIPanel> CreateEditorDockspacePanel(EditorContext& context, EditorSceneDialogs& dialogs)
    {
        return Ant::MakeUnique<EditorDockspacePanel>(context, dialogs);
    }
}
