#include "EditorPlayerPanel.h"

#if defined(_WIN32)
#include "Actor.h"
#include "CameraComponent.h"
#include "EditorContext.h"
#include "EditorSceneDialogs.h"
#include "EditorUI.h"

#include <algorithm>
#include <utility>

namespace Ant::Editor
{
    using namespace UI;

    void EditorPlayerPanel::Draw(EditorContext& context,EditorSceneDialogs& dialogs)
    {
        constexpr auto title="Player and Camera";
        if(std::exchange(dialogs.m_ShowPlayer,false))
        {
            const auto status=m_Setup.Load(context);
            m_Error=status?std::string{}:status.GetError();
            ImGui::OpenPopup(title);
        }
        if(!ImGui::IsPopupOpen(title)) return;
        const auto* screen=ImGui::GetMainViewport();
        ImGui::SetNextWindowSize({std::min(538.f,screen->Size.x-32),
            std::min(m_Setup.HasGameplay()?492.f:216.f,screen->Size.y-32)});
        ImGui::SetNextWindowPos(screen->GetCenter(),ImGuiCond_Appearing,{.5f,.5f});
        if(!ImGui::BeginPopupModal(title,nullptr,ImGuiWindowFlags_NoResize)) return;
        auto& doc=context.GetDocument();
        const auto file=doc.GetPath().filename().u8string();
        const auto& world=context.GetWorld();
        const bool editable=m_Setup.CanWrite() && !context.IsPlaying();
        ImGui::BeginChild("##body",{0,-46.f});
        ImGui::TextDisabled("%s",file.empty()?"Untitled":reinterpret_cast<const char*>(file.c_str()));
        if(m_Setup.HasGameplay())
        {
            ImGui::SeparatorText(m_Setup.HasLevel()?"Current level":"Set up this level");
            ImGui::BeginDisabled(!editable);
            const auto label=[&](const char* name){
                ImGui::AlignTextToFramePadding();
                ImGui::TextDisabled("%s",name);
                ImGui::SameLine(164);
                ImGui::SetNextItemWidth(-1);
            };
            const auto choose=[&](const char* caption,Scene::SceneObjectId& target,bool lens){
                label(caption);
                ImGui::PushID(caption);
                const auto* active=world.GetSceneObjectRegistry().ResolveActor(target).m_Actor;
                const auto name=active?active->GetDebugLabel():target.IsValid()?"Missing actor":"Select an actor...";
                const auto valid=[&](const Scene::Actor& actor) {
                    return !actor.IsPendingKill() && actor.GetRootComponent() &&
                           (!lens || actor.GetComponent<Scene::CameraComponent>());
                };
                ImGui::SetNextItemWidth(std::max(60.f,ImGui::GetContentRegionAvail().x-34));
                if(ImGui::BeginCombo("##actor",name.c_str(),ImGuiComboFlags_HeightLarge))
                {
                    if(ImGui::IsWindowAppearing()) m_Filter.fill(0);
                    Search("search",m_Filter.data(),m_Filter.size(),"Search the Outliner",
                           ImGui::GetContentRegionAvail().x,ImGui::IsWindowAppearing());
                    const ImGuiTextFilter filter(m_Filter.data());
                    world.ForEachActor([&](const Scene::Actor& actor){
                        if(!valid(actor) || !filter.PassFilter(actor.GetDebugLabel().c_str())) return;
                        const auto id=actor.GetSceneObjectId();
                        const auto text=id.ToString();
                        ImGui::PushID(text.c_str());
                        if(ImGui::Selectable(actor.GetDebugLabel().c_str(),target==id)) target=id;
                        ImGui::SetItemTooltip("%s",text.c_str());
                        ImGui::PopID();
                    });
                    ImGui::EndCombo();
                }
                if(active) ImGui::SetItemTooltip("%s",target.ToString().c_str());
                ImGui::SameLine(0,3);
                const auto* selected=world.ResolveActor(context.GetSelection().GetSelectedActor());
                ImGui::BeginDisabled(!selected || !valid(*selected));
                if(Tool("use",Glyph::Arrow,nullptr,"Use the selected actor",Fill::Raised,29,25) && selected)
                    target=selected->GetSceneObjectId();
                ImGui::EndDisabled();
                ImGui::PopID();
            };
            choose("Player actor",m_Setup.m_Player,false);
            choose("Camera actor",m_Setup.m_Camera,true);
            const auto scalar=[&](const char* name,double& value,double low,double high,const char* format){
                label(name);
                ImGui::PushID(name);
                ImGui::DragScalar("##number",ImGuiDataType_Double,&value,.025f,&low,&high,format,
                                  ImGuiSliderFlags_AlwaysClamp|ImGuiSliderFlags_NoRoundToFormat);
                ImGui::PopID();
            };
            ImGui::SeparatorText("Movement");
            scalar("Walk speed",m_Setup.m_Walk,.1,30.,"%.2f m/s");
            scalar("Sprint speed",m_Setup.m_Sprint,.1,50.,"%.2f m/s");
            scalar("Jump speed",m_Setup.m_Jump,0.,20.,"%.2f m/s");
            ImGui::SeparatorText("Camera");
            scalar("Follow distance",m_Setup.m_Arm,0.,25.,"%.2f m");
            scalar("Shoulder offset",m_Setup.m_Shoulder,-2.,2.,"%.2f m");
            ImGui::EndDisabled();
            if(editable && m_Setup.NeedsHudEntry())
                ImGui::TextWrapped("Saving adds controls and a HUD entry in Game/presentation.json for this level. Existing levels stay unchanged.");
            else if(editable) ImGui::TextWrapped("Use zero distance for first person. Saving updates this level's controls and leaves the project default unchanged.");
            else ImGui::TextWrapped("Read-only. Editing requires gameplay version 2 inside the project.");
        }
        else if(m_Error.empty()) ImGui::TextWrapped("This project has no gameplay profile. You can simulate physics with Alt+S. First Person and Third Person projects include player controls.");
        const auto status=m_Setup.Validate(context);
        if(!m_Error.empty() || (!status && editable))
        {
            ImGui::PushStyleColor(ImGuiCol_Text,Amber);
            ImGui::TextWrapped("%s",m_Error.empty()?status.GetError().c_str():m_Error.c_str());
            ImGui::PopStyleColor();
        }
        ImGui::EndChild();
        ImGui::Separator();
        if(editable)
        {
            ImGui::BeginDisabled(!status);
            if(Tool("save",Glyph::Save,m_Setup.NeedsHudEntry()?"Save controls and HUD":"Save controls",
                    "Save player and camera settings",Fill::Primary,205,30))
            {
                if(auto result=m_Setup.Save(context);!result) m_Error=result.GetError();
                else
                {
                    dialogs.m_Notification="Saved player and camera settings";
                    ImGui::CloseCurrentPopup();
                }
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
        }
        if(ImGui::Button(editable?"Cancel":"Close",{94,30}) ||
           (ImGui::IsKeyPressed(ImGuiKey_Escape,false) && !ImGui::GetIO().WantTextInput)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}
#endif
