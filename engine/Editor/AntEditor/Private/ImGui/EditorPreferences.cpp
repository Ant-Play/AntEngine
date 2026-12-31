#include "EditorWorkbench.h"
#if defined(_WIN32)
#include "EditorSceneDialogs.h"
#include "EditorUI.h"
#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

namespace Ant::Editor
{
    namespace
    {
        using namespace UI;

        const char* ScaleLabel(int percent)
        {
            switch(percent)
            {
            case 85:return "85%";
            case 90:return "90%";
            case 100:return "100%";
            case 110:return "110%";
            case 125:return "125%";
            case 150:return "150%";
            case 175:return "175%";
            case 200:return "200%";
            default:return "Follow Windows";
            }
        }

        void Section(const char* title)
        {
            ImGui::PushFont(Strong(),18);
            ImGui::TextUnformatted(title);
            ImGui::PopFont();
        }

        bool Swatch(const EditorAppearance& style,int which,float width)
        {
            constexpr ImU32 surface[]={IM_COL32(34,37,43,255),IM_COL32(23,34,49,255),IM_COL32(19,22,26,255)};
            constexpr ImU32 strip[]={IM_COL32(16,18,22,255),IM_COL32(9,16,26,255),IM_COL32(5,6,9,255)};
            constexpr ImU32 field[]={IM_COL32(48,53,61,255),IM_COL32(38,57,78,255),IM_COL32(46,52,60,255)};
            auto& d=*ImGui::GetWindowDrawList();
            const auto p=ImGui::GetCursorScreenPos();
            const auto at=[&](float x,float y){return ImVec2{p.x+x,p.y+y};};
            ImGui::PushID(which);
            const bool pressed=ImGui::InvisibleButton("theme",{width,113});
            const bool selected=which==style.theme;
            const float pane=std::floor(width*.64f);
            d.AddRectFilled(p,at(width,113),surface[which],6);
            d.AddRectFilled(at(5,6),at(width-5,80),strip[which],4);
            d.AddRectFilled(at(8,10),at(pane,18),field[which],2);
            d.AddRectFilled(at(10,12),at(27,15),Accent,1);
            d.AddRectFilled(at(8,21),at(pane,77),field[which],2);
            for(int i=0;i<4;++i)
                d.AddLine(at(9,74-i*5.f),at(pane-1,74-i*5.f),IM_COL32(255,255,255,20));
            Icon(d,Glyph::Cube,at(pane*.52f+4,48),25,Caption);
            d.AddRectFilled(at(pane+3,10),at(width-8,77),surface[which],2);
            for(int i=0;i<7;++i)
            {
                const float y=15+8.5f*i;
                d.AddRectFilled(at(pane+6,y),at(width-(i%2?12:18),y+4),
                    i==2?Accent:i==0 || i==5?Caption:IM_COL32(123,139,160,150),1);
            }
            d.AddRect(p,at(width,113),selected?Accent:ImGui::IsItemHovered()?Muted:Border,6,0,selected?2.f:1.f);
            Text(d,at(11,88),16,selected?PrimaryText:Caption,EditorAppearance::Themes[which].data(),true,width-34);
            if(selected) Icon(d,Glyph::Check,at(width-17,96),17,Accent);
            ImGui::PopID();
            return pressed;
        }

        bool AppearancePage(EditorContext& context)
        {
            auto& style=context.m_Appearance;
            const auto initial=style;
            const float width=ImGui::GetContentRegionAvail().x;
            Section("Color theme");
            for(int i=0;i<3;++i)
            {
                if(i) ImGui::SameLine(0,10);
                if(Swatch(style,i,std::floor((width-20)/3))) style.theme=i;
            }
            ImGui::Spacing();
            Section("Accent");
            for(int i=0;i<int(EditorAppearance::Accents.size());++i)
            {
                if(i) ImGui::SameLine(0,6);
                const auto p=ImGui::GetCursorScreenPos();
                const auto w=std::floor((width-24)/5);
                auto& d=*ImGui::GetWindowDrawList();
                ImGui::PushID(i);
                if(ImGui::InvisibleButton("accent",{w,34})) style.accent=i;
                const auto colors=AccentColors(i);
                const bool selected=style.accent==i;
                const ImVec2 bottom{p.x+w,p.y+34};
                d.AddRectFilled(p,bottom,selected?colors.well:ImGui::IsItemHovered()?Hover:Field,5);
                if(selected) d.AddRect(p,bottom,colors.edge,5);
                d.AddCircleFilled({p.x+16,p.y+17},7,colors.edge,20);
                Text(d,{p.x+30,p.y+9},15,selected?colors.text:Caption,EditorAppearance::Accents[i].data(),true,w-33);
                ImGui::PopID();
            }
            ImGui::Spacing();
            ImGui::Separator();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted("Interface scale");
            ImGui::SameLine(153);
            ImGui::SetNextItemWidth(155);
            if(ImGui::BeginCombo("##ui-scale",ScaleLabel(style.scale)))
            {
                for(auto value:EditorAppearance::Scales)
                    if(ImGui::Selectable(ScaleLabel(value),value==style.scale)) style.scale=value;
                ImGui::EndCombo();
            }
            ImGui::SameLine();
            ImGui::TextDisabled("Actual %.0f%%",ImGui::GetIO().DisplayFramebufferScale.x*100.f);
            ImGui::TextDisabled("Small windows cap the scale to keep controls in reach.");
            ImGui::Spacing();
            ImGui::Checkbox("Toolbar labels",&style.showLabels);
            ImGui::SameLine(203);
            ImGui::Checkbox("Status bar tips",&style.showHints);
            ImGui::Checkbox("Show editor frame rate",&style.showFrameRate);
            ImGui::SameLine(203);
            ImGui::Checkbox("Workspace tool strip",&style.showRail);
            ImGui::SetItemTooltip("Shown next to the level on wider layouts");
            return initial!=style;
        }

        bool CameraPage(EditorContext& context)
        {
            auto& opts=context.m_Navigation;
            const auto before=opts;
            Section("Camera navigation");
            ImGui::TextDisabled("Applies to the level viewport. Game input stays independent.");
            ImGui::Spacing();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted("Look sensitivity");
            ImGui::SameLine(152);
            ImGui::SetNextItemWidth(-1);
            UI::ValueSlider("##look",&opts.sensitivity,20,300,"%d%%",ImGuiSliderFlags_AlwaysClamp);
            ImGui::Checkbox("Invert vertical look",&opts.invertLook);
            ImGui::Checkbox("Reverse scroll wheel zoom",&opts.invertWheel);
            ImGui::Checkbox("Smoothly frame selection",&opts.smoothFocus);
            ImGui::Spacing();
            ImGui::Separator();
            ImGui::Spacing();
            Section("Frame pacing");
            ImGui::TextDisabled("Limit the editor while working on this project.");
            ImGui::Spacing();
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted("Frame limit");
            ImGui::SameLine(152);
            ImGui::SetNextItemWidth(-1);
            const auto selected=opts.frameLimit?std::to_string(opts.frameLimit)+" fps":std::string("VSync");
            if(ImGui::BeginCombo("##limit",selected.c_str()))
            {
                for(unsigned value:{0u,30u,60u,90u,120u,144u,165u,240u})
                {
                    const auto label=value?std::to_string(value)+" fps":std::string("VSync");
                    if(ImGui::Selectable(label.c_str(),value==opts.frameLimit))
                        context.m_Performance.m_FrameLimit=opts.frameLimit=value;
                }
                ImGui::EndCombo();
            }
            ImGui::Spacing();
            ImGui::TextWrapped("Use the Performance panel to inspect CPU and GPU times. Its frame limit applies until you reopen the project.");
            return before!=opts;
        }

        void BindingPage(EditorSceneDialogs& dialogs)
        {
            auto& map=dialogs.m_Bindings;
            auto& edit=dialogs.m_BindingEdit;
            auto& issue=dialogs.m_BindingIssue;
            const bool waiting=edit!=EditorAction::Count;
            Section("Keyboard shortcuts");
            auto& filter=dialogs.m_KeyboardSearch;
            if(waiting)
            {
                const auto& action=EditorBindings::Commands[static_cast<std::size_t>(edit)];
                ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(PrimaryText),"Press a shortcut for %s    /    Esc to cancel",action.label);
                if(ImGui::IsKeyPressed(ImGuiKey_Escape,false))
                {
                    edit=EditorAction::Count;
                    issue.clear();
                }
                else if(const auto key=EditorBindings::Capture();!key.empty())
                {
                    if(const auto status=map.Rebind(edit,key);status)
                    {
                        dialogs.SaveProjectTools();
                        edit=EditorAction::Count;
                        issue.clear();
                    }
                    else issue=status.GetError();
                }
            }
            else Search("##filter",filter.data(),filter.size(),"Find a command or shortcut",ImGui::GetContentRegionAvail().x);
            if(!issue.empty()) ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(Amber),"%s",issue.c_str());
            ImGui::BeginChild("Binding list",{},ImGuiChildFlags_Borders);
            for(std::size_t i=0;i<EditorBindings::Count;++i)
            {
                const auto action=static_cast<EditorAction>(i);
                const auto& item=EditorBindings::Commands[i];
                if(filter[0] && !ImStristr(item.label,nullptr,filter.data(),nullptr) && !ImStristr(map.Label(action),nullptr,filter.data(),nullptr))
                    continue;
                ImGui::PushID(int(i));
                const auto w=ImGui::GetContentRegionAvail().x;
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(item.label);
                ImGui::SameLine(w-202);
                if(ImGui::Button(edit==action?"Listening...":map.Label(action),{164,27}))
                {
                    edit=edit==action?EditorAction::Count:action;
                    issue.clear();
                }
                ImGui::SameLine();
                ImGui::BeginDisabled(!map.Customized(action));
                if(Action("restore",Glyph::Refresh,nullptr,item.shortcut,Caption,Fill::Quiet,26,false,27))
                {
                    edit=EditorAction::Count;
                    if(auto status=map.Rebind(action,item.shortcut);status)
                    {
                        issue.clear();
                        dialogs.SaveProjectTools();
                    }
                    else issue=status.GetError();
                }
                ImGui::EndDisabled();
                ImGui::PopID();
            }
            ImGui::EndChild();
        }
    }

    void DrawPreferences(EditorContext& context,EditorSceneDialogs& dialogs)
    {
        constexpr const char* title="Editor Preferences";
        if(std::exchange(dialogs.m_ShowPreferences,false))
        {
            dialogs.m_BindingEdit=EditorAction::Count;
            dialogs.m_BindingIssue.clear();
            ImGui::OpenPopup(title);
        }
        if(!ImGui::IsPopupOpen(title)) return;
        auto* vp=ImGui::GetMainViewport();
        const auto centre=vp->GetCenter();
        const float width=std::min(762.f,vp->Size.x-26),height=std::min(532.f,vp->Size.y-20);
        ImGui::SetNextWindowPos(centre,ImGuiCond_Always,{.5f,.5f});
        ImGui::SetNextWindowSize({width,height});
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{0,0});
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,9);
        ImGui::PushStyleColor(ImGuiCol_PopupBg,Surface);
        const bool opened=ImGui::BeginPopupModal(title,nullptr,ImGuiWindowFlags_NoTitleBar|
            ImGuiWindowFlags_NoDocking|ImGuiWindowFlags_NoResize|ImGuiWindowFlags_NoMove|
            ImGuiWindowFlags_NoScrollbar);
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(2);
        if(!opened) return;
        auto& page=dialogs.m_PreferencePage;
        bool saved=false;
        const auto p=ImGui::GetWindowPos();
        const auto at=[&](float x,float y){return ImVec2{p.x+x,p.y+y};};
        auto& draw=*ImGui::GetWindowDrawList();
        draw.AddRectFilled(p,at(width,53),Strip,8,ImDrawFlags_RoundCornersTop);
        Icon(draw,Glyph::UserSettings,at(27,26),22,PrimaryText);
        Text(draw,at(49,14),21,Ink,"Editor Preferences",true);
        Text(draw,at(width-254,18),15,Muted,context.GetProjectContext().GetProjectName().c_str(),false,190);
        ImGui::SetCursorPos({width-40,12});
        const bool waiting=dialogs.m_BindingEdit!=EditorAction::Count;
        bool close=Tool("close",Glyph::Close,nullptr,"Close",Fill::Quiet,28,28) ||
            (!waiting && ImGui::IsKeyPressed(ImGuiKey_Escape,false) && !ImGui::GetIO().WantTextInput);
        constexpr float column=197;
        draw.AddRectFilled(at(0,53),at(column,height-58),Canvas);
        constexpr const char* tabs[]={"Appearance","Viewport","Shortcuts"};
        constexpr Glyph symbols[]={Glyph::Layers,Glyph::Camera,Glyph::Console};
        for(int i=0;i<3;++i)
        {
            ImGui::SetCursorPos({12,71.f+i*44});
            if(Action(tabs[i],symbols[i],tabs[i],nullptr,page==i?PrimaryText:Caption,
                page==i?Fill::Active:Fill::Quiet,column-24,false,36))
            {
                page=i;
                dialogs.m_BindingEdit=EditorAction::Count;
                dialogs.m_BindingIssue.clear();
            }
        }
        ImGui::SetCursorPos({column+19,65});
        ImGui::PushID(page);
        ImGui::BeginChild("Page",{width-column-38,height-135},0,ImGuiWindowFlags_NoBackground);
        if(page==0) saved=AppearancePage(context);
        if(page==1) saved=CameraPage(context);
        if(page==2) BindingPage(dialogs);
        const bool finishedEdit=ImGui::IsAnyItemActive()==false && ImGui::IsMouseReleased(ImGuiMouseButton_Left);
        ImGui::EndChild();
        ImGui::PopID();
        draw.AddLine(at(0,height-58),at(width,height-58),Border);
        ImGui::SetCursorPos({14,height-44});
        if(Action("defaults",Glyph::Refresh,"Page defaults","Reset this page",Caption,Fill::Raised,148,false,31))
        {
            if(page==0) context.m_Appearance={};
            if(page==1){context.m_Navigation={};context.m_Performance.m_FrameLimit=0;}
            if(page==2){dialogs.m_Bindings={};dialogs.m_BindingIssue.clear();dialogs.m_BindingEdit=EditorAction::Count;}
            saved=true;
        }
        const auto& error=dialogs.m_PreferenceProblem;
        Text(draw,at(column+19,height-36),15,error.empty()?Muted:Amber,
            error.empty()?(dialogs.SavingPreferences()?"Saving preferences...":"Saved with this project"):error.c_str(),false,width-column-165);
        ImGui::SetCursorPos({width-117,height-44});
        if(Action("done",Glyph::Check,"Done",nullptr,Ink,Fill::Primary,101,false,31)) close=true;
        if(close) dialogs.SaveProjectTools();
        else if((saved && !ImGui::IsAnyItemActive()) || finishedEdit) dialogs.QueueProjectTools();
        if(close) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}
#endif
