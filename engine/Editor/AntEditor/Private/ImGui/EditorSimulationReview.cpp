#include "EditorSimulationReview.h"

#if defined(_WIN32)
#include "EditorSceneDialogs.h"
#include "EditorUI.h"

#include <algorithm>
#include <utility>
#include <imgui.h>

namespace Ant::Editor
{
    void EditorSimulationReview::Draw(EditorContext& context,EditorSceneDialogs& dialogs)
    {
        using namespace UI;
        constexpr auto title="Keep simulation changes";
        if(std::exchange(m_ReviewPhysics,false) && context.IsSimulating())
        {
            m_ResumeSimulation=!context.IsPlayPaused();
            context.PausePlay(true);
            auto review=context.ReviewSimulation();
            if(!review)
            {
                if(m_ResumeSimulation) context.PausePlay(false);
                dialogs.Report(Ant::Status::Failure(review.GetError()));
                return;
            }
            m_Frame=std::move(review.GetValue());
            m_KeepError.clear();
            m_Keep.clear();
            const auto ids=context.GetDocument().GetSelectedActorIds();
            const std::unordered_set<Ant::Scene::SceneObjectId> selection(ids.begin(),ids.end());
            for(const auto& body:m_Frame.m_Bodies)
                if(selection.contains(body.m_Id)) m_Keep.insert(body.m_Id);
            ImGui::OpenPopup(title);
        }
        if(!ImGui::IsPopupOpen(title)) return;
        const auto* vp=ImGui::GetMainViewport();
        ImGui::SetNextWindowSize({std::min(625.f,vp->Size.x-20),std::min(425.f,vp->Size.y-20)});
        ImGui::SetNextWindowPos(vp->GetCenter(),ImGuiCond_Appearing,{.5f,.5f});
        if(!ImGui::BeginPopupModal(title,nullptr,ImGuiWindowFlags_NoResize)) return;
        const bool valid=context.IsSimulating() && context.IsPlayPaused();
        ImGui::TextDisabled("Paused at %.2f s   /   %zu of %zu selected",double(m_Frame.m_Step)/60.,
                            m_Keep.size(),m_Frame.m_Bodies.size());
        ImGui::TextWrapped("Stop simulation and copy checked transforms to the level as one undoable edit. Velocities and other runtime state are discarded.");
        if(Tool("all",Glyph::Check,"Select all","Check all changed dynamic bodies",Fill::Raised,112))
            for(const auto& body:m_Frame.m_Bodies) m_Keep.insert(body.m_Id);
        ImGui::SameLine();
        if(Tool("none",Glyph::Close,"Clear","Uncheck all",Fill::Quiet,83)) m_Keep.clear();
        const float remaining=std::max(65.f,ImGui::GetContentRegionAvail().y-85.f);
        if(ImGui::BeginTable("##bodies",3,ImGuiTableFlags_RowBg|ImGuiTableFlags_ScrollY|
                             ImGuiTableFlags_BordersInnerV,{0,remaining}))
        {
            ImGui::TableSetupScrollFreeze(0,1);
            ImGui::TableSetupColumn("Dynamic body");
            ImGui::TableSetupColumn("Original position");
            ImGui::TableSetupColumn("Simulated position");
            ImGui::TableHeadersRow();
            ImGuiListClipper clip;
            clip.Begin(int(m_Frame.m_Bodies.size()));
            while(clip.Step()) for(int i=clip.DisplayStart;i<clip.DisplayEnd;++i)
            {
                const auto& body=m_Frame.m_Bodies[i];
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::PushID(i);
                bool checked=m_Keep.contains(body.m_Id);
                if(ImGui::Checkbox("##keep",&checked))
                {
                    if(checked) m_Keep.insert(body.m_Id);
                    else m_Keep.erase(body.m_Id);
                }
                ImGui::SameLine();
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(body.m_Label.c_str());
                ImGui::SetItemTooltip("%s",body.m_Label.c_str());
                for(const auto* pose:{&body.m_Original,&body.m_Simulated})
                {
                    ImGui::TableNextColumn();
                    ImGui::AlignTextToFramePadding();
                    const auto pos=pose->GetLocation();
                    ImGui::Text("%.2f,  %.2f,  %.2f",pos.X(),pos.Y(),pos.Z());
                    const auto rot=pose->GetRotation();
                    ImGui::SetItemTooltip("Rotation (xyzw)    %.3f, %.3f, %.3f, %.3f",rot.X(),rot.Y(),rot.Z(),rot.W());
                }
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        if(!m_KeepError.empty()) ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(Red),"%s",m_KeepError.c_str());
        else if(m_Frame.m_Bodies.empty()) ImGui::TextDisabled("No changed dynamic bodies. Try advancing the simulation.");
        else ImGui::TextDisabled("Locked and hidden actors are excluded.");
        ImGui::Separator();
        ImGui::BeginDisabled(!valid || m_Keep.empty());
        if(Tool("apply",Glyph::Check,"Keep and stop","Copy transforms and stop simulation",Fill::Primary,145,30))
        {
            const std::vector<Ant::Scene::SceneObjectId> actors(m_Keep.begin(),m_Keep.end());
            if(auto result=context.KeepSimulation(m_Frame,actors);!result) m_KeepError=result.GetError();
            else
            {
                dialogs.m_Notification="Kept "+std::to_string(actors.size())+" simulated transforms";
                ImGui::CloseCurrentPopup();
            }
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if(ImGui::Button("Cancel",{94,30}) || ImGui::IsKeyPressed(ImGuiKey_Escape,false) || !valid)
        {
            if(m_ResumeSimulation && valid) context.PausePlay(false);
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}
#endif
