#include "EditorImGuiPanels.h"

#if defined(_WIN32)
#include "EditorSceneDialogs.h"
#include "EditorImGuiTrace.h"
#include "EditorUI.h"
#include <imgui_internal.h>
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace Ant::Editor
{
    namespace
    {
        using namespace UI;
        constexpr const char* Names[]={"Directional","Sky","Point","Spot"};
        constexpr const char* Roles[]={"Directional light","Sky light","Point light","Spot light"};
        constexpr Glyph Marks[]={Glyph::Sun,Glyph::Sky,Glyph::Bulb,Glyph::LightCone};

        ImU32 Chip(Math::LinearColor c)
        {
            const float scale=1/std::max({1.f,c.R(),c.G(),c.B()});
            return ImGui::ColorConvertFloat4ToU32({
                std::sqrt(std::max(0.f,c.R()*scale)),std::sqrt(std::max(0.f,c.G()*scale)),
                std::sqrt(std::max(0.f,c.B()*scale)),1});
        }

        bool Toggle(const char* label,const char* tip,bool active,ImU32 color)
        {
            const auto p=ImGui::GetCursorScreenPos();
            const bool clicked=ImGui::InvisibleButton(label,{24,24});
            auto& d=*ImGui::GetWindowDrawList();
            d.AddRectFilled(p,{p.x+24,p.y+24},active?color:ImGui::IsItemHovered()?Hover:Field,4);
            Text(d,{p.x+7,p.y+4},15,active?Canvas:Caption,label,true);
            ImGui::SetItemTooltip("%s",tip);
            return clicked;
        }

        void Select(EditorSceneDialogs& state,std::size_t i)
        {
            state.m_ActiveLight=state.m_Lights.Rows()[i].m_Component;
            state.m_LightStatus.clear();
        }

        std::size_t Current(EditorContext& context,EditorSceneDialogs& state)
        {
            const auto rows=state.m_Lights.Rows();
            for(std::size_t i=0;i<rows.size();++i)
                if(rows[i].m_Component==state.m_ActiveLight) return i;
            for(std::size_t i=0;i<rows.size();++i)
                if(rows[i].m_Actor==context.GetDocument().GetSelectedActorId()) return i;
            return 0;
        }

        void DrawRow(EditorContext& ctx,EditorSceneDialogs& state,std::size_t i)
        {
            auto& mix=state.m_Lights;
            const auto& row=mix.Rows()[i];
            auto draft=row.m_Draft;
            const bool locked=!ctx.SceneView().Editable(row.m_Actor);
            const bool active=state.m_ActiveLight==row.m_Component;
            const bool solo=mix.Solo()==i;
            const auto kind=unsigned(row.m_Type);
            const bool muted=mix.Solo()?!solo:row.m_Muted;
            const float width=ImGui::GetContentRegionAvail().x;
            const bool slim=width<196;
            const float head=std::max(52.f,width-(slim?57.f:124.f));
            const auto p=ImGui::GetCursorScreenPos();
            auto& d=*ImGui::GetWindowDrawList();
            ImGui::PushID(int(i));
            if(ImGui::InvisibleButton("##name",{head,34})) Select(state,i);
            ImGuiTrace::TraceLastItem("Lights","Select",row.m_Name);
            if(active || ImGui::IsItemHovered())
                d.AddRectFilled(p,{p.x+width,p.y+34},active?Deep:Layer,4);
            if(active || row.Changed())
                d.AddRectFilled({p.x,p.y+4},{p.x+2,p.y+30},row.Changed()?Amber:Accent,1);
            Icon(d,Marks[kind],{p.x+16,p.y+17},17,row.m_Enabled?Chip(draft.m_Color):Muted);
            Text(d,{p.x+31,p.y+9},15,!row.m_Enabled || muted?Muted:Ink,row.m_Name.c_str(),active,head-34);
            ImGui::SetItemTooltip("%s\n%s%s",row.m_Name.c_str(),Names[kind],
                !row.m_Enabled?"  ·  Disabled":locked?"  ·  Locked or hidden":row.Changed()?"  ·  Preview":"");
            ImGui::BeginDisabled(!row.m_Enabled);
            if(!slim)
            {
                ImGui::SetCursorScreenPos({p.x+width-119,p.y+5});
                ImGui::SetNextItemWidth(61);
                ImGui::BeginDisabled(locked);
                const auto step=std::max(.002f,row.m_Source.m_Intensity/140.f);
                if(ImGui::DragFloat("##intensity",&draft.m_Intensity,step,0,1000000,
                    draft.m_Intensity<100?"%.2f":"%.4g",ImGuiSliderFlags_AlwaysClamp))
                {
                    if(mix.Adjust(i,draft)) Select(state,i);
                }
                ImGuiTrace::TraceLastItem("Lights","Intensity",row.m_Name);
                ImGui::SetItemTooltip("Light intensity   ·   Ctrl+click to type");
                ImGui::EndDisabled();
            }
            ImGui::SetCursorScreenPos({p.x+width-53,p.y+5});
            if(Toggle("M","Mute this light for preview",row.m_Muted,Red)) mix.ToggleMute(i);
            ImGuiTrace::TraceLastItem("Lights","Mute",row.m_Name);
            ImGui::SetCursorScreenPos({p.x+width-25,p.y+5});
            if(Toggle("S","Solo this light. Click again to restore the mix.",solo,Amber)) mix.ToggleSolo(i);
            ImGuiTrace::TraceLastItem("Lights","Solo",row.m_Name);
            ImGui::EndDisabled();
            ImGui::PopID();
            ImGui::SetCursorScreenPos({p.x,p.y+35-ImGui::GetStyle().ItemSpacing.y});
            ImGui::Dummy({width,0});
        }

        bool CanPreview(const EditorContext& context)
        {
            return !context.IsPlaying() && !context.IsInspectingAsset() && !context.Timeline().Viewing();
        }
    }

    void DrawSceneLights(EditorContext& context,EditorSceneDialogs& state)
    {
        using namespace UI;
        if(!CanPreview(context))
        {
            ImGui::TextWrapped("Return to the level to preview its lights.");
            return;
        }
        auto& mix=state.m_Lights;
        mix.Refresh(context);
        const auto rows=mix.Rows();
        if(rows.empty())
        {
            ImGui::TextDisabled("No lights in this level");
            return;
        }
        const auto current=Current(context,state);
        if(rows[current].m_Component!=state.m_ActiveLight) Select(state,current);
        const float width=ImGui::GetContentRegionAvail().x;
        auto& filter=state.m_LightFilter;
        Search("Light filter",filter.data(),filter.size(),"Search name or type",std::max(98.f,width-68));
        ImGui::SameLine();
        Tool("bypass",Glyph::Compare,nullptr,"Hold to see the unmodified level lighting",Fill::Raised,26,25);
        state.m_BypassLights=ImGui::IsItemActive();
        ImGui::SameLine();
        if(Tool("resetLights",Glyph::Undo,nullptr,"Reset drafts, mute and solo",Fill::Raised,26,25))
        {
            mix.Reset();
            state.m_LightStatus.clear();
        }
        const bool headers=ImGui::GetContentRegionAvail().y>=170;
        if(headers)
        {
            const auto p=ImGui::GetCursorScreenPos();
            auto& d=*ImGui::GetWindowDrawList();
            d.AddRectFilled(p,{p.x+width,p.y+22},Layer,3);
            Text(d,{p.x+8,p.y+3},14,Caption,("Light   "+std::to_string(rows.size())).c_str(),true);
            if(width>=196) Text(d,{p.x+width-113,p.y+3},14,Caption,"Intensity");
            Text(d,{p.x+width-47,p.y+3},14,Caption,"M     S");
            ImGui::Dummy({width,22});
        }
        const float height=ImGui::GetContentRegionAvail().y;
        if(ImGui::BeginChild("##light rows",{0,std::max(45.f,height-(headers?29:0))}))
        {
            std::size_t shown=0;
            for(std::size_t i=0;i<rows.size();++i)
            {
                const auto& row=rows[i];
                if(filter[0] && !ImStristr(row.m_Name.c_str(),nullptr,filter.data(),nullptr)
                    && !ImStristr(Names[unsigned(row.m_Type)],nullptr,filter.data(),nullptr)) continue;
                DrawRow(context,state,i);
                ++shown;
            }
            if(!shown) ImGui::TextDisabled("No matching lights");
        }
        ImGui::EndChild();
        if(headers)
        {
            const auto p=ImGui::GetCursorScreenPos();
            auto& d=*ImGui::GetWindowDrawList();
            d.AddLine(p,{p.x+width,p.y},Border);
            if(auto solo=mix.Solo())
                Text(d,{p.x+5,p.y+5},14,Amber,("Solo    "+rows[*solo].m_Name).c_str(),true,width-10);
            else
            {
                const auto muted=std::ranges::count_if(rows,&EditorLightRow::m_Muted);
                Text(d,{p.x+5,p.y+5},14,Muted,muted?(std::to_string(muted)+" muted").c_str():"M   Mute       S   Solo");
            }
            ImGui::Dummy({width,22});
        }
    }

    void DrawSceneLightDetails(EditorContext& context,EditorSceneDialogs& state)
    {
        using namespace UI;
        auto& mix=state.m_Lights;
        mix.Refresh(context);
        const auto rows=mix.Rows();
        PaneHeading(Glyph::Bulb,"Light details","Scene rig");
        if(!CanPreview(context) || rows.empty()) return;
        const auto i=Current(context,state);
        const auto& row=rows[i];
        auto values=row.m_Draft;
        const auto kind=unsigned(row.m_Type);
        const auto p=ImGui::GetCursorScreenPos();
        auto& d=*ImGui::GetWindowDrawList();
        const float width=ImGui::GetContentRegionAvail().x;
        const bool locked=!context.SceneView().Editable(row.m_Actor);
        const bool compact=ImGui::GetWindowHeight()<302;
        const float banner=compact?30.f:52.f;
        d.AddRectFilled(p,{p.x+width,p.y+banner},Strip,5);
        const auto color=Chip(values.m_Color);
        const ImVec2 mark{p.x+(compact?15.f:25.f),p.y+banner*.5f};
        d.AddCircleFilled(mark,compact?11.f:17.f,color,32);
        const float luminance=.21f*values.m_Color.R()+.72f*values.m_Color.G()+.07f*values.m_Color.B();
        Icon(d,Marks[kind],mark,compact?14.f:19.f,luminance>.2f?Canvas:Ink);
        const auto* role=!row.m_Enabled?"Disabled":locked?"Locked or hidden":Roles[kind];
        Text(d,{p.x+(compact?35:53),p.y+6},17,locked?Muted:Ink,row.m_Name.c_str(),true,width-(compact?73:92));
        if(!compact) Text(d,{p.x+53,p.y+28},14,Caption,role);
        ImGui::Dummy({width,banner});
        ImGui::SetItemTooltip("%s    %s",row.m_Name.c_str(),role);
        ImGui::SetCursorScreenPos({p.x+width-35,p.y+std::floor((banner-27)*.5f)});
        if(Tool("revertOne",Glyph::Undo,nullptr,"Restore this light",Fill::Raised,27,27))
        {
            (void)mix.Adjust(i,row.m_Source);
            values=row.m_Source;
            state.m_LightStatus.clear();
        }
        ImGui::SetCursorScreenPos({p.x,p.y+banner+(compact?4:7)});
        ImGui::BeginDisabled(!row.m_Enabled || locked);
        const float label=std::clamp(width*.32f,68.f,112.f);
        const float left=ImGui::GetCursorPosX();
        const auto field=[&](const char* name)
        {
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("%s",name);
            ImGui::SameLine(left+label);
            ImGui::SetNextItemWidth(-1);
        };
        field("Intensity");
        bool changed=ImGui::DragFloat("##power",&values.m_Intensity,
            std::max(.002f,row.m_Source.m_Intensity/140.f),0,1000000,"%.3f",ImGuiSliderFlags_AlwaysClamp);
        if(row.Local())
        {
            field("Range");
            changed|=ImGui::DragFloat("##range",&values.m_Range,.035f,
                std::max(.001f,row.m_MinRange),1000000,"%.2f m",ImGuiSliderFlags_AlwaysClamp);
        }
        field(row.m_Type==EditorLightType::Sky?"Sky color":"Color");
        float rgb[]={values.m_Color.R(),values.m_Color.G(),values.m_Color.B()};
        if(ImGui::ColorEdit3("##rgb",rgb,ImGuiColorEditFlags_Float|ImGuiColorEditFlags_HDR))
        {
            values.m_Color={std::clamp(rgb[0],0.f,64.f),std::clamp(rgb[1],0.f,64.f),
                std::clamp(rgb[2],0.f,64.f),values.m_Color.A()};
            changed=true;
        }
        constexpr Math::LinearColor palette[]={{1,.29f,.09f},{1,.53f,.18f},{1,.75f,.51f},{1,.89f,.74f},
            {1,1,1},{.76f,.87f,1},{.49f,.71f,1},{.18f,.44f,1}};
        const float swatch=std::floor((width-7*3.f)/8);
        for(int c=0;c<8;++c)
        {
            if(c) ImGui::SameLine(0,3);
            ImGui::PushID(c);
            const auto a=ImGui::GetCursorScreenPos();
            const auto tint=palette[c];
            if(ImGui::InvisibleButton("##swatch",{swatch,23}))
            {
                values.m_Color={tint.R(),tint.G(),tint.B(),values.m_Color.A()};
                changed=true;
            }
            d.AddRectFilled(a,{a.x+swatch,a.y+23},Chip(tint),3);
            if(ImGui::IsItemHovered() || tint.IsNearlyEqual(values.m_Color))
                d.AddRect({a.x+2,a.y+2},{a.x+swatch-2,a.y+21},Canvas,2);
            ImGui::SetItemTooltip("Linear RGB    %.2f   %.2f   %.2f",tint.R(),tint.G(),tint.B());
            ImGui::PopID();
        }
        ImGui::EndDisabled();
        if(changed && mix.Adjust(i,values)) state.m_LightStatus.clear();
        if(!compact && values.m_Intensity!=row.m_Source.m_Intensity)
            ImGui::TextDisabled("Intensity    %.3g   >   %.3g",row.m_Source.m_Intensity,values.m_Intensity);
        const auto count=mix.Changed();
        const auto title=count?std::to_string(count)+(count==1?" light changed":" lights changed"):"Preview";
        if(!compact) ImGui::SeparatorText(title.c_str());
        const float button=std::max(66.f,std::floor((width-ImGui::GetStyle().ItemSpacing.x)*.5f));
        ImGui::BeginDisabled(!count || context.GetDocument().IsTransactionActive());
        const bool apply=Action("apply",Glyph::Check,width>290?"Apply to level":"Apply",
            "Write all adjusted colors, intensities and ranges as one level edit",Ink,Fill::Primary,button);
        ImGuiTrace::TraceLastItem("Lights","Mix","Apply");
        ImGui::EndDisabled();
        ImGui::SameLine();
        if(Tool("reset",Glyph::Undo,"Reset","Discard drafts and clear solo and mute",Fill::Raised,button,30))
        {
            mix.Reset();
            state.m_LightStatus.clear();
        }
        if(apply)
        {
            const auto result=mix.Apply(context);
            state.m_LightError=!result;
            state.m_LightStatus=result?"Light mix applied.  Ctrl+Z to undo.":result.GetError();
        }
        if(compact && state.m_LightStatus.empty() && !count) return;
        ImGui::PushStyleColor(ImGuiCol_Text,state.m_LightStatus.empty()?Muted:state.m_LightError?Red:Lime);
        ImGui::TextWrapped("%s",state.m_LightStatus.empty()?"Mute and solo only affect this preview.":state.m_LightStatus.c_str());
        ImGui::PopStyleColor();
        if(count && !apply)
        {
            ImGui::SeparatorText("Changes");
            for(const auto& item:mix.Rows())
                if(item.Changed())
                {
                    ImGui::BulletText("%s",item.m_Name.c_str());
                    ImGui::SameLine();
                    ImGui::TextDisabled("%s%s%s",
                        !item.m_Draft.m_Color.IsNearlyEqual(item.m_Source.m_Color,0)?"Color   ":"",
                        item.m_Draft.m_Intensity!=item.m_Source.m_Intensity?"Intensity   ":"",
                        item.m_Draft.m_Range!=item.m_Source.m_Range?"Range":"");
                }
        }
    }
}
#endif
