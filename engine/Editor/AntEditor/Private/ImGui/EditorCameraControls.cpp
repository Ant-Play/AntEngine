#include "EditorCameraControls.h"
#if defined(_WIN32)
#include "EditorSceneDialogs.h"
#include "EditorUI.h"
#include "EditorImGuiTrace.h"
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>

namespace Ant::Editor
{
    namespace
    {
        using namespace UI;
        using Pilot=EditorCameraPilot;
        using ActionType=EditorSceneDialogs::PilotAction;

        void Lens(EditorCameraPilot& p)
        {
            constexpr double min=5,max=145;
            ImGui::SetNextItemWidth(-1);
            const float speed=.25f;
            if(ImGui::DragScalar("##lens-angle",ImGuiDataType_Double,&p.fov,speed,&min,&max,
                "Vertical FOV    %.1f deg",ImGuiSliderFlags_AlwaysClamp))
                p.fov=std::clamp(p.fov,min,max);
            ImGui::SetItemTooltip("Drag to zoom or Ctrl+click to type a vertical field of view");
            const double width=ImGui::GetContentRegionAvail().x;
            const auto option=float(std::floor((width-12)/3));
            constexpr const char* names[]={"Wide","Normal","Tight"};
            constexpr double angles[]={72.,40.,22.};
            for(int i=0;i<3;++i)
            {
                if(i) ImGui::SameLine(0,6);
                const auto selected=std::abs(angles[i]-p.fov)<.001;
                ImGui::PushStyleColor(ImGuiCol_Button,selected?Selection:Layer);
                if(ImGui::Button(names[i],{option,26}))
                    p.fov=angles[i];
                ImGui::PopStyleColor();
                ImGuiTrace::TraceLastItem("Camera","Lens",names[i]);
                ImGui::SetItemTooltip("Vertical FOV %.0f degrees",angles[i]);
            }
        }

        void Format(EditorCameraPilot& p)
        {
            ImGui::SetNextItemWidth(-1);
            if(ImGui::BeginCombo("##aspect",Pilot::Formats[p.format].name))
            {
                for(unsigned i=0;i<Pilot::Formats.size();++i)
                    if(ImGui::Selectable(Pilot::Formats[i].name,p.format==i)) p.format=i;
                ImGui::EndCombo();
            }
        }

        void GuideMenu(Pilot& p)
        {
            ImGui::SetNextItemWidth(-1);
            if(ImGui::BeginCombo("##guide",Pilot::Guides[static_cast<unsigned>(p.guide)]))
            {
                for(unsigned i=0;i<Pilot::Guides.size();++i)
                    if(ImGui::Selectable(Pilot::Guides[i],p.guide==Pilot::Guide(i))) p.guide=Pilot::Guide(i);
                ImGui::EndCombo();
            }
            ImGui::Checkbox("Safe areas",&p.safe);
            ImGui::SetItemTooltip("Action safe 90%%     Title safe 80%%");
            if(ImGui::GetContentRegionAvail().x>235) ImGui::SameLine(136);
            ImGui::Checkbox("Center mark",&p.centre);
        }
    }

    void DrawCameraDetails(EditorSceneDialogs& dialogs)
    {
        auto& p=*dialogs.m_Pilot;
        if(ImGui::Begin("Inspector"))
        {
            PaneHeading(Glyph::CameraFrame,"Camera pilot",p.Changed()?"Preview":"Live");
            const auto a=ImGui::GetCursorScreenPos();
            auto& draw=*ImGui::GetWindowDrawList();
            const float w=ImGui::GetContentRegionAvail().x;
            draw.AddRectFilled(a,{a.x+38,a.y+38},Deep,6);
            Icon(draw,Glyph::Camera,{a.x+19,a.y+19},24,PrimaryText);
            Text(draw,{a.x+48,a.y},19,Ink,p.Name().c_str(),true,std::max(6.f,w-60));
            char value[96];
            std::snprintf(value,sizeof(value),"Travel    %.2f m       Frame    %.2f : 1",p.Travel(),p.Aspect());
            Text(draw,{a.x+48,a.y+20},15,Muted,value,false,w-49);
            ImGui::Dummy({w,40});
            ImGui::BeginChild("##camera-settings");
            ImGui::SeparatorText("Lens");
            Lens(p);
            ImGui::SeparatorText("Camera aspect");
            Format(p);
            const auto horizontal=360./std::numbers::pi*std::atan(std::tan(p.fov*std::numbers::pi/360.)*p.Aspect());
            ImGui::TextDisabled("Horizontal FOV    %.1f deg",horizontal);
            ImGui::SeparatorText("Composition");
            GuideMenu(p);
            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();
            ImGui::TextWrapped("Right-drag to look around. Hold the right button and use WASD to fly. Scroll to move closer.");
            ImGui::Spacing();
            ImGui::TextWrapped("Apply writes the pose, angle and aspect to this camera. Guides stay in the editor.");
            ImGui::EndChild();
        }
        ImGui::End();
    }

    void DrawCameraBar(EditorSceneDialogs& dialogs,ImVec2 origin,ImVec2 area,ImVec2 pixels)
    {
        auto& p=*dialogs.m_Pilot;
        if(area.x<145 || area.y<52) return;
        const bool wide=area.x>639;
        const bool labels=area.x>438;
        const bool tiny=area.x<327;
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{5,5});
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding,7);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,{3,3});
        ImGui::PushStyleColor(ImGuiCol_ChildBg,IM_COL32(15,19,27,244));
        ImGui::PushStyleColor(ImGuiCol_Border,Hairline);
        const float tools=wide?392.f:labels?328.f:tiny?110.f:174.f;
        const float name=std::min(231.f,area.x-tools-37);
        const auto bar=[&](const char* id,float x,float w){
            ImGui::SetCursorPos({origin.x+x,origin.y+10});
            ImGui::BeginChild(id,{w,40},ImGuiChildFlags_Borders|ImGuiChildFlags_AlwaysUseWindowPadding,
                ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoScrollWithMouse);
        };
        if(name>82)
        {
            bar("##pilot",10,name);
            const auto a=ImGui::GetCursorScreenPos();
            auto& draw=*ImGui::GetWindowDrawList();
            draw.AddCircleFilled({a.x+12,a.y+14},4,p.Changed()?Amber:Lime,14);
            Text(draw,{a.x+25,a.y+5},16,Ink,"Pilot",true);
            if(name>108)
            {
                draw.AddLine({a.x+69,a.y+6},{a.x+69,a.y+23},Border);
                Text(draw,{a.x+81,a.y+5},16,Caption,p.Name().c_str(),false,name-100);
            }
            ImGui::EndChild();
        }
        bar("##camera-tools",area.x-tools-10,tools);
        if(!tiny)
        {
            char fov[36];
            std::snprintf(fov,sizeof(fov),"%.1f deg",p.fov);
            if(Action("lens",Glyph::Lens,wide?fov:nullptr,"Lens and camera aspect",Caption,Fill::Quiet,wide?94.f:30.f,false,28))
                ImGui::OpenPopup("Lens");
            ImGui::SetNextWindowSizeConstraints({260,0},{320,280});
            if(ImGui::BeginPopup("Lens"))
            {
                ImGui::SeparatorText("Lens");
                Lens(p);
                ImGui::SeparatorText("Camera aspect");
                Format(p);
                ImGui::EndPopup();
            }
            ImGui::SameLine();
            if(Action("safe",Glyph::CameraFrame,labels?"Guides":nullptr,"Composition guides",
                p.safe||p.guide!=Pilot::Guide::None?PrimaryText:Caption,Fill::Quiet,labels?87.f:30.f,false,28))
                ImGui::OpenPopup("Composition");
            ImGui::SetNextWindowSizeConstraints({260,0},{320,240});
            if(ImGui::BeginPopup("Composition"))
            {
                ImGui::SeparatorText("Composition");
                GuideMenu(p);
                ImGui::EndPopup();
            }
            ImGui::SameLine();
        }
        if(Action("rewind",Glyph::Refresh,nullptr,"Reset to the original camera",Caption,Fill::Quiet,30,false,28))
            dialogs.m_PilotAction=ActionType::Reset;
        ImGui::SameLine();
        if(Action("discard",Glyph::Close,labels?"Cancel":nullptr,"Discard changes    Esc",Caption,Fill::Quiet,
            labels?78.f:30.f,false,28))
            dialogs.m_PilotAction=ActionType::Cancel;
        ImGui::SameLine();
        if(Action("apply",Glyph::Check,labels?"Apply":nullptr,"Apply camera and return to the editor    Enter",
            Ink,Fill::Primary,labels?78.f:30.f,false,28))
            dialogs.m_PilotAction=ActionType::Apply;
        ImGuiTrace::TraceLastItem("Camera","Pilot","Apply");
        ImGui::EndChild();
        ImGui::PopStyleColor(2);
        ImGui::PopStyleVar(3);
        if(area.y>180.f)
        {
            auto& draw=*ImGui::GetWindowDrawList();
            const auto base=ImGui::GetWindowPos();
            const ImVec2 a{base.x+origin.x,base.y+origin.y+area.y-22};
            char dimensions[80];
            std::snprintf(dimensions,sizeof(dimensions),"%.0f x %.0f     /     %.2f : 1",pixels.x,pixels.y,p.Aspect());
            Text(draw,{a.x+13,a.y},15,Muted,dimensions);
            if(area.x>580)
                Text(draw,{a.x+area.x-278,a.y},15,Muted,"RMB + WASD    Fly       MMB    Pan       Esc    Exit");
        }
    }

    void DrawCameraGuides(const EditorCameraPilot& p,ImVec2 origin,ImVec2 size)
    {
        if(size.x<20 || size.y<20) return;
        auto& draw=*ImGui::GetWindowDrawList();
        const auto at=[&](float x,float y){return ImVec2{origin.x+x*size.x,origin.y+y*size.y};};
        const auto line=[&](ImVec2 a,ImVec2 b,int alpha){
            draw.AddLine({a.x+1,a.y+1},{b.x+1,b.y+1},IM_COL32(0,0,0,alpha/2));
            draw.AddLine(a,b,IM_COL32(240,247,255,alpha));
        };
        draw.PushClipRect(origin,at(1,1),true);
        if(p.safe)
        {
            for(const float inset:{.05f,.1f})
            {
                const auto a=at(inset,inset),b=at(1-inset,1-inset);
                draw.AddRect({a.x+1,a.y+1},{b.x+1,b.y+1},IM_COL32(2,5,12,52));
                draw.AddRect(a,b,IM_COL32(226,244,255,inset<.08f?121:82));
            }
        }
        using Guide=Pilot::Guide;
        if(p.guide==Guide::Thirds || p.guide==Guide::Golden || p.guide==Guide::Grid)
        {
            const int sections=p.guide==Guide::Grid?6:3;
            for(int i=1;i<sections;++i)
            {
                const auto t=p.guide==Guide::Golden?(i==1?.381966f:.618034f):float(i)/sections;
                line(at(t,0),at(t,1),109);
                line(at(0,t),at(1,t),109);
            }
        }
        if(p.guide==Guide::Diagonal)
        {
            line(at(0,0),at(1,1),100);
            line(at(1,0),at(0,1),100);
        }
        const auto centre=at(.5f,.5f);
        if(p.guide==Guide::Crosshair)
        {
            line(at(.5f,0),at(.5f,1),124);
            line(at(0,.5f),at(1,.5f),124);
        }
        if(p.centre || p.guide==Guide::Crosshair)
        {
            draw.AddCircle(centre,8,IM_COL32(255,255,255,203),20);
            draw.AddCircleFilled(centre,1.6f,IM_COL32(255,255,255,204),8);
        }
        draw.PopClipRect();
    }
}
#endif
