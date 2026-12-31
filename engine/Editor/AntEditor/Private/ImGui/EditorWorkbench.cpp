#include "EditorWorkbench.h"
#if defined(_WIN32)
#include "EditorUI.h"
#include "EditorPlacement.h"
#include "EditorImGuiTrace.h"
#include "EditorSceneDialogs.h"
#include "EditorContext.h"
#include "EditorAssetViewer.h"
#include <algorithm>
#include <cmath>
#include <string>
#include <cstring>
#include <imgui_internal.h>

namespace Ant::Editor
{
    using namespace UI;

    void UI::ModelIcon(ImDrawList& d,std::string_view name,ImVec2 origin,float scale)
    {
        const float s=scale/40.f;
        auto v=[&](float x,float y){return ImVec2(origin.x+s*x,origin.y+s*y);};
        const auto top=IM_COL32(231,237,245,255),front=IM_COL32(166,181,199,255),side=IM_COL32(97,118,145,255);
        auto block=[&](float x,float y,float w,float depth,float h,float pitch=0.f) {
            auto a=v(x-w,y),b=v(x-w+depth,y-depth*.48f),c=v(x+w,y-(depth-w)*.96f),e=v(x+w-depth,y+(2*w-depth)*.48f);
            auto raised=[&](ImVec2 p){return ImVec2(p.x,p.y-h*s-(p.x-origin.x)*pitch);};
            d.AddQuadFilled(a,raised(a),raised(e),e,front);
            d.AddQuadFilled(e,raised(e),raised(c),c,side);
            d.AddQuadFilled(raised(a),raised(b),raised(c),raised(e),top);
        };
        if(name=="Cube" || name=="Physics Cube")
        {
            block(0,8,17,15,18);
            if(name=="Physics Cube") Icon(d,Glyph::Bolt,v(1,1),scale*.66f,UI::Deep);
        }
        else if(name=="Floor") block(0,3,19,16,5);
        else if(name=="Wall") block(0,7,15,4,25);
        else if(name=="Ramp") block(0,2,18,14,4,.59f);
        else if(name=="Stairs")
        {
            for(int i=0;i<5;++i) block(10-i*5.f,1+i*2.4f,8,12,18-i*3.4f);
        }
        else if(name=="Arch")
        {
            block(11,2,5,6,21); block(-10,10,5,6,21); block(0,-12,16,26,6);
        }
        else if(name=="Cylinder")
        {
            d.AddEllipseFilled(v(0,11),ImVec2(13*s,5*s),side);
            d.AddRectFilledMultiColor(v(-13,-11),v(13,11),front,side,side,front);
            d.AddEllipseFilled(v(0,-11),{13*s,5*s},top,0,24);
        }
        else if(name=="Sphere")
        {
            for(int i=18;i>0;--i)
            {
                float f=(18-i)/18.f;
                d.AddCircleFilled(v(-5*f,-7*f),i*s,IM_COL32(int(88+143*f),int(109+129*f),int(132+112*f),255),32);
            }
        }
        else
        {
            const auto shape=name=="Sun"?Glyph::Sun:name=="Point Light"?Glyph::Bulb:
                name=="Spot Light"?Glyph::LightCone:name=="Sky Light"?Glyph::Sky:
                name=="Camera"?Glyph::Camera:Glyph::Pivot;
            Icon(d,shape,origin,scale*.84f,shape==Glyph::Camera||shape==Glyph::Sky?Blue:
                shape==Glyph::Pivot?Muted:Amber);
        }
    }

    float PlacePanelWidth(const EditorSceneDialogs& dialogs,float width)
    {
        if(dialogs.m_FullViewport) return 0;
        if(!dialogs.m_ShowPlace) return 0;
        return std::clamp(width*.154f,186.f,266.f);
    }

    void DrawPlacePanel(EditorContext& context,EditorSceneDialogs& dialogs,float width,float height)
    {
        if(width<1) return;
        ImGui::PushStyleColor(ImGuiCol_ChildBg,Surface);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{9,9});
        if (ImGui::BeginChild("Place Actors",{width,height},ImGuiChildFlags_AlwaysUseWindowPadding,
            ImGuiWindowFlags_NoScrollWithMouse|ImGuiWindowFlags_NoScrollbar))
        {
            {
                auto& draw=*ImGui::GetWindowDrawList();
                const float space=ImGui::GetContentRegionAvail().x;
                auto p=ImGui::GetCursorScreenPos();
                Icon(draw,Glyph::Add,{p.x+10,p.y+12},18,Blue);
                Text(draw,{p.x+27,p.y+1},18,Ink,"Place Actors",true);
                ImGui::Dummy({space-59,24});
                ImGui::SameLine();
                if(Tool("grid",dialogs.m_PlaceGrid?Glyph::List:Glyph::Grid,nullptr,"Switch placement layout",Fill::Quiet,23,24))
                {
                    dialogs.m_PlaceGrid=!dialogs.m_PlaceGrid;
                    dialogs.SaveProjectTools();
                }
                ImGui::SameLine();
                if(Tool("close",Glyph::Close,nullptr,"Collapse placement tools",Fill::Quiet,23,24)) dialogs.SetPlace(false);
                ImGui::Dummy({1,1});
                Search("find",dialogs.m_PlaceFilter.data(),dialogs.m_PlaceFilter.size(),"Search actors",space);
                constexpr Glyph icons[]={Glyph::Dots,Glyph::Cube,Glyph::Bulb,Glyph::Camera,Glyph::Star,Glyph::Clock,Glyph::Bolt};
                constexpr const char* names[]={"All","Shapes","Lights","Scene","Favorites","Recent","Physics"};
                ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,{2,5});
                for(int k=0;k<7;++k)
                {
                    if(k) ImGui::SameLine();
                    ImGui::PushID(k);
                    if(Tool("category",icons[k],nullptr,names[k],dialogs.m_PlaceCategory==k?Fill::Active:Fill::Quiet,
                        std::floor((space-12)/7.f),28))
                        dialogs.m_PlaceCategory=k;
                    ImGui::PopID();
                }
                ImGui::PopStyleVar();
                ImGui::Separator();
                ImGui::BeginDisabled(context.IsPlaying() || dialogs.IsBusy() || context.Timeline().Viewing() ||
                    context.GetDocument().IsTransactionActive());
                const bool repeat=dialogs.m_RepeatPlacement;
                const float half=std::floor((space-ImGui::GetStyle().ItemSpacing.x)*.5f);
                if(Action("once",Glyph::AddActor,"Single","Click to place at centre or drag into the viewport",
                    repeat?Caption:Ink,repeat?Fill::Quiet:Fill::Active,half,false,28)) dialogs.StopPlacement();
                ImGui::SameLine();
                if(Action("stamp",Glyph::Copy,"Repeat","Pick a tool, then click in the viewport repeatedly. Esc to finish",
                    repeat?Ink:Caption,repeat?Fill::Active:Fill::Quiet,half,false,28)) dialogs.m_RepeatPlacement=true;
                ImGuiTrace::TraceLastItem("Placement","Mode","Repeat");
                ImGui::BeginChild("Library",{0,-64});
                const ImGuiTextFilter filter(dialogs.m_PlaceFilter.data());
                const int category=dialogs.m_PlaceCategory;
                const auto& favorites=dialogs.m_PlaceFavorites;
                const auto& recent=dialogs.m_RecentTools;
                std::vector<const PlacementTool*> tools;
                for(auto& tool:PlacementTools())
                {
                    if(!filter.PassFilter(tool.name)) continue;
                    if(((category>=1 && category<=3) || category==6) && std::string_view(tool.category)!=names[category]) continue;
                    if(category==4 && !favorites.contains(tool.name)) continue;
                    if(category==5 && std::ranges::find(recent,tool.name)==recent.end()) continue;
                    tools.push_back(&tool);
                }
                if(category==5) std::sort(tools.begin(),tools.end(),[&](auto* a,auto* b){
                    return std::ranges::find(recent,a->name)<std::ranges::find(recent,b->name);
                });
                if(tools.empty()) ImGui::TextWrapped("%s",category==4?"Right-click a tool to add it here.":
                    category==5?"Placed items will appear here.":"No matching actors.");
                std::string_view section;
                int column=0;
                const bool tiles=dialogs.m_PlaceGrid;
                const float w=tiles?std::floor((ImGui::GetContentRegionAvail().x-6)/2):ImGui::GetContentRegionAvail().x;
                for(auto* tool:tools)
                {
                    const std::string_view next=category>=4?names[category]:tool->category;
                    if(section!=next)
                    {
                        section=next;
                        column=0;
                        auto& list=*ImGui::GetWindowDrawList();
                        const auto start=ImGui::GetCursorScreenPos();
                        Text(list,{start.x+3,start.y+5},15,Muted,section.data(),true);
                        const auto line=start.x+ImGui::CalcTextSize(section.data()).x+14;
                        list.AddLine({line,start.y+13},{start.x+ImGui::GetContentRegionAvail().x-3,start.y+13},Border);
                        ImGui::Dummy({1,22});
                    }
                    if(tiles && column++%2) ImGui::SameLine();
                    const float h=tiles?std::clamp(w*.88f,70.f,90.f):std::clamp(height/22,33.f,41.f);
                    ImGui::PushID(tool->name);
                    const auto a=ImGui::GetCursorScreenPos();
                    const bool favorite=favorites.contains(tool->name);
                    const bool click=ImGui::InvisibleButton("##place",{w,h},ImGuiButtonFlags_EnableNav);
                    ImGuiTrace::TraceLastItem("Placement","Tool",tool->name);
                    const bool over=ImGui::IsItemHovered();
                    const bool dragging=ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left);
                    if(click && !ImGui::IsMouseDragPastThreshold(ImGuiMouseButton_Left))
                    {
                        if(dialogs.m_StampTool==tool->name) dialogs.StopPlacement();
                        else if(repeat || ImGui::GetIO().KeyShift) dialogs.ArmPlacement(tool->name);
                        else dialogs.m_PlaceRequest=tool->name;
                    }
                    if(ImGui::IsItemClicked(ImGuiMouseButton_Right))
                    {
                        if(favorite) dialogs.m_PlaceFavorites.erase(tool->name);
                        else dialogs.m_PlaceFavorites.insert(tool->name);
                        dialogs.SaveProjectTools();
                    }
                    if(ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceNoPreviewTooltip))
                    {
                        ImGui::SetDragDropPayload("ANT_PLACE",tool->name,std::strlen(tool->name)+1);
                        ImGui::EndDragDropSource();
                    }
                    auto& grid=*ImGui::GetWindowDrawList();
                    const bool armed=dialogs.m_StampTool==tool->name;
                    if(over || dragging || tiles || armed)
                        grid.AddRectFilled(a,{a.x+w,a.y+h},dragging?Selection:armed?Deep:over?Hover:Layer,5);
                    if(armed) grid.AddRect(a,{a.x+w,a.y+h},Accent,5,0,1.5f);
                    const auto middle=ImVec2(a.x+(tiles?w*.5f:21.f),a.y+h*(tiles?.40f:.5f));
                    if(!tiles)
                    {
                        grid.AddRectFilled({a.x+4,a.y+1},{a.x+38,a.y+h-1},IM_COL32(26,27,31,255),4);
                        Text(grid,{a.x+51,a.y+h*.5f-9},17,Ink,tool->name,false,w-76);
                    }
                    else
                    {
                        const auto size=std::min(16.f,(w-4)/std::max(1.f,ImGui::CalcTextSize(tool->name).x)*ImGui::GetFontSize());
                        const auto labelWidth=ImGui::GetFont()->CalcTextSizeA(size,FLT_MAX,0,tool->name).x;
                        Text(grid,{a.x+(w-labelWidth)*.5f,a.y+h-22},size,Ink,tool->name);
                    }
                    ModelIcon(grid,tool->name,middle,tiles?h*.54f:27.f);
                    if(over || favorite) Icon(grid,Glyph::Star,{a.x+w-12,a.y+(tiles?11.f:h*.5f)},14,favorite?Amber:Muted);
                    else if(!tiles)
                        for(int q=0;q<6;++q) grid.AddCircleFilled({a.x+w-15+5*(q%2),a.y+h*.5f+5*(q/2-1)},1.f,IM_COL32(108,113,121,160));
                    if(over && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
                        ImGui::SetTooltip("%s\nDrag to position or click to use the current mode.\nShift+click to repeat. Right-click to toggle favorite.",tool->name);
                    ImGui::PopID();
                }
                ImGui::EndChild();
                ImGui::Separator();
                ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{3,2});
                if(ImGui::Checkbox("Align to surface",&dialogs.m_AlignSurface)) dialogs.SaveProjectTools();
                if(ImGui::Checkbox("Show bounds",&dialogs.m_ShowBounds)) dialogs.SaveProjectTools();
                ImGui::PopStyleVar();
                ImGui::EndDisabled();
            }
        }
        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor();
    }


    void DrawAssetTabs(EditorAssetViewer& viewer,float first,float last,float height,bool enabled)
    {
        const auto tabs=viewer.Tabs();
        if(tabs.empty() || last-first<36) return;
        const float available=last-first;
        const bool overflow=available<119.f*float(tabs.size());
        const auto capacity=std::min<int>(int(tabs.size()),std::max(0,int((available-(overflow?33:0))/119)));
        const float w=capacity?std::min(185.f,std::floor((available-(overflow?33:0))/capacity)):0;
        const auto path=viewer.Active()?std::string_view(viewer.Entry().m_AssetPathText):std::string_view{};
        const auto current=std::ranges::find(tabs,path,&EditorAssetViewer::Tab::path);
        const auto active=current!=tabs.end()?int(current-tabs.begin()):0;
        const auto start=std::max(0,active+1-capacity);
        auto& d=*ImGui::GetWindowDrawList();
        std::string close,move,before;
        ImGui::PushID("asset documents");
        ImGui::BeginDisabled(!enabled);
        for(int index=0;index<capacity;++index)
        {
            const auto& tab=tabs[start+index];
            ImGui::PushID(tab.path.c_str());
            ImGui::SetCursorPos({first+w*index,0});
            const auto p=ImGui::GetCursorScreenPos();
            const auto type=tab.type;
            const auto color=type==Asset::AssetType::Material?Violet:type==Asset::AssetType::Texture?Lime:Blue;
            const auto symbol=type==Asset::AssetType::Material?Glyph::Material:
                type==Asset::AssetType::Texture?Glyph::Texture:Glyph::Mesh;
            const bool selected=path==tab.path;
            const bool dirty=selected && viewer.IsDirty();
            const bool click=ImGui::InvisibleButton("##asset",{w-2,height});
            const bool over=ImGui::IsItemHovered();
            const bool overX=over && ImGui::GetMousePos().x>=p.x+w-28;
            if(over)
            {
                if(overX) ImGui::SetItemTooltip("Close tab");
                else ImGui::SetItemTooltip("%s",tab.path.c_str());
                if(ImGui::IsMouseClicked(2) || (click && overX)) close=tab.path;
            }
            if(click && !overX && !selected) viewer.Request(tab.path);
            if(ImGui::BeginDragDropSource())
            {
                ImGui::SetDragDropPayload("ANT_ASSET_TAB",tab.path.c_str(),tab.path.size()+1);
                ImGui::TextUnformatted(tab.label.c_str());
                ImGui::EndDragDropSource();
            }
            if(ImGui::BeginDragDropTarget())
            {
                if(auto* item=ImGui::AcceptDragDropPayload("ANT_ASSET_TAB"))
                {
                    move=static_cast<const char*>(item->Data);
                    before=tab.path;
                }
                ImGui::EndDragDropTarget();
            }
            if(ImGui::BeginPopupContextItem("Tab"))
            {
                ImGui::TextDisabled("%s",tab.label.c_str());
                if(!selected && ImGui::MenuItem("Open asset")) viewer.Request(tab.path);
                if(ImGui::MenuItem("Copy asset path")) ImGui::SetClipboardText(tab.path.c_str());
                ImGui::Separator();
                if(ImGui::MenuItem("Close tab",selected?"Ctrl+W":nullptr)) close=tab.path;
                ImGui::EndPopup();
            }
            d.AddRectFilled({p.x,p.y+3},{p.x+w-2,p.y+height},selected?Header:over?Layer:Strip,5,ImDrawFlags_RoundCornersTop);
            if(selected) d.AddLine({p.x+4,p.y+3},{p.x+w-6,p.y+3},color,2);
            Icon(d,symbol,{p.x+17,p.y+height*.5f+1},16,color);
            Text(d,{p.x+32,p.y+height*.5f-7},16,selected?Ink:Caption,tab.label.c_str(),selected,w-59);
            const auto x=p.x+w-16,y=p.y+height*.5f+1;
            if(overX) d.AddRectFilled({x-9,y-9},{x+9,y+9},Hover,3);
            if(dirty && !overX) d.AddCircleFilled({x,y},3.4f,Amber);
            else if(over || selected) Icon(d,Glyph::Close,{x,y},13,overX?Ink:Muted);
            ImGui::PopID();
        }
        if(overflow)
        {
            ImGui::SetCursorPos({first+capacity*w,3});
            if(Tool("all",Glyph::Chevron,nullptr,"Open assets",Fill::Raised,29,height-6)) ImGui::OpenPopup("Tabs");
            if(ImGui::BeginPopup("Tabs"))
            {
                ImGui::SeparatorText("Open assets");
                for(const auto& tab:tabs)
                    if(ImGui::MenuItem(tab.path.c_str(),nullptr,path==tab.path) && path!=tab.path)
                        viewer.Request(tab.path);
                ImGui::EndPopup();
            }
        }
        ImGui::EndDisabled();
        ImGui::PopID();
        if(!move.empty()) viewer.MoveTab(move,before);
        if(!close.empty()) viewer.CloseTab(close);
    }

    void TabShortcuts(EditorAssetViewer& viewer)
    {
        const auto& io=ImGui::GetIO();
        if(io.WantTextInput || !io.KeyCtrl || io.KeyShift || io.KeyAlt || io.KeySuper ||
            ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup)) return;
        if(ImGui::IsKeyPressed(ImGuiKey_PageUp,false)) viewer.CycleTab(EditorAssetViewer::Direction::Previous);
        if(ImGui::IsKeyPressed(ImGuiKey_PageDown,false)) viewer.CycleTab(EditorAssetViewer::Direction::Next);
        if(viewer.Active() && ImGui::IsKeyPressed(ImGuiKey_W,false)) viewer.RequestClose();
    }

    void DrawLevelTabs(EditorContext& context,EditorSceneDialogs& dialogs,float width,bool& newLevel)
    {
        auto& doc=context.GetDocument();
        if(!doc.IsOpen() || width<750) return;
        auto tabs=doc.Tabs();
        // The document returns the active level first. A tab must stay under
        // the pointer when activation changes or another tab closes.
        auto& order=dialogs.m_TabOrder;
        std::erase_if(order,[&](const auto& id){
            return std::ranges::none_of(tabs,[&](const auto& tab){return tab.m_Scene==id;});
        });
        for(const auto& tab:tabs)
            if(std::ranges::find(order,tab.m_Scene)==order.end()) order.push_back(tab.m_Scene);
        std::ranges::sort(tabs,{},[&](const auto& tab){return std::ranges::find(order,tab.m_Scene);});
        const bool open=!context.IsPlaying() && !dialogs.IsBusy() && !doc.IsTransactionActive();
        if(open) TabShortcuts(context.AssetViewer());
        const float limit=width-191-(context.AssetViewer().Tabs().empty()?0.f:74.f);
        const float start=ImGui::GetCursorPosX()+18;
        const bool narrow=limit-start<145*static_cast<float>(tabs.size());
        auto& d=*ImGui::GetWindowDrawList();
        for(const auto& tab:tabs)
        {
            if(narrow && !tab.m_bActive) continue;
            if(ImGui::GetCursorPosX()+110>limit) break;
            const auto file=tab.m_Path.stem().u8string();
            const auto label=tab.m_Path.empty() ? "Untitled" : reinterpret_cast<const char*>(file.c_str());
            const float w=std::min(std::clamp(ImGui::CalcTextSize(label).x+76,132.f,200.f),limit-ImGui::GetCursorPosX());
            auto a=ImGui::GetCursorScreenPos();
            const auto h=ImGui::GetFrameHeight();
            ImGui::PushID(tab.m_Scene.ToString().c_str());
            const bool clicked=ImGui::InvisibleButton("##level",{w,h});
            const bool closable=!tab.m_bDirty && tabs.size()>1 && open;
            const bool close=closable && ImGui::GetMousePos().x>a.x+w-27;
            if(clicked && close) dialogs.Report(doc.CloseTab(tab.m_Scene));
            else if(clicked && !tab.m_bActive && open) dialogs.Report(doc.SwitchTab(tab.m_Scene));
            const bool over=ImGui::IsItemHovered();
            d.AddRectFilled({a.x,a.y+2},{a.x+w,a.y+h+2},tab.m_bActive?Header:over?Layer:Canvas,5,ImDrawFlags_RoundCornersTop);
            if(tab.m_bActive) d.AddRectFilled({a.x+4,a.y+2},{a.x+w-4,a.y+4},Accent);
            Icon(d,Glyph::Scene,{a.x+18,a.y+h/2+2},16,Amber);
            Text(d,{a.x+34,a.y+h/2-7},17,tab.m_bActive?Ink:Muted,label,true,w-56);
            if(tab.m_bDirty) d.AddCircleFilled({a.x+w-16,a.y+h/2+2},3.5f,Amber);
            if(over && closable) Icon(d,Glyph::Close,{a.x+w-16,a.y+h*.5f+1},14,close?Ink:Muted);
            if(open && ImGui::BeginPopupContextItem("Level options"))
            {
                if(tab.m_bActive && ImGui::MenuItem("Save level","Ctrl+S")) dialogs.Save();
                if(tab.m_bActive && ImGui::MenuItem("Save as...")) dialogs.Save(true);
                if(!tab.m_Path.empty() && ImGui::MenuItem("Copy file path"))
                    ImGui::SetClipboardText(reinterpret_cast<const char*>(tab.m_Path.u8string().c_str()));
                ImGui::Separator();
                if(ImGui::MenuItem("Close level",nullptr,false,closable)) dialogs.Report(doc.CloseTab(tab.m_Scene));
                if(ImGui::MenuItem("Close other saved levels",nullptr,false,tabs.size()>1))
                    for(const auto& candidate:tabs)
                        if(candidate.m_Scene!=tab.m_Scene && !candidate.m_bDirty) dialogs.Report(doc.CloseTab(candidate.m_Scene));
                ImGui::EndPopup();
            }
            if(over)
            {
                ImGui::SetItemTooltip("%s",close?"Close level":reinterpret_cast<const char*>(tab.m_Path.u8string().c_str()));
                if(!tab.m_bDirty && !context.IsPlaying() && !dialogs.IsBusy() && tabs.size()>1 &&
                   ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) dialogs.Report(doc.CloseTab(tab.m_Scene));
            }
            ImGui::PopID();
        }
        if(narrow && ImGui::SmallButton("...")) ImGui::OpenPopup("More levels");
        if(ImGui::BeginPopup("More levels"))
        {
            for(const auto& tab:tabs)
            {
                const auto f=tab.m_Path.stem().u8string();
                ImGui::PushID(tab.m_Scene.ToString().c_str());
                if(ImGui::MenuItem(f.empty()?"Untitled":reinterpret_cast<const char*>(f.c_str()),nullptr,
                                    tab.m_bActive,!context.IsPlaying() && !dialogs.IsBusy() && !doc.IsTransactionActive()) &&
                   !tab.m_bActive) dialogs.Report(doc.SwitchTab(tab.m_Scene));
                ImGui::PopID();
            }
            ImGui::EndPopup();
        }
        const auto pos=ImGui::GetWindowPos();
        const auto h=ImGui::GetFrameHeight();
        const bool canOpen=!context.IsPlaying() && !dialogs.IsBusy() && !doc.IsTransactionActive();
        ImGui::BeginDisabled(!canOpen);
        if(ImGui::GetCursorPosX()+37<width-193)
        {
            const auto x=ImGui::GetCursorPosX();
            ImGui::SetCursorPos({x,4});
            if(Tool("NewLevel",Glyph::Plus,nullptr,"New level   Ctrl+N",Fill::Quiet,25,23)) newLevel=true;
        }
        ImGui::EndDisabled();
        DrawAssetTabs(context.AssetViewer(),ImGui::GetCursorPosX()+3,width-190,h,canOpen);
        ImGui::SetCursorPos({width-177,0});
        ImGui::BeginDisabled(!canOpen);
        if(ImGui::InvisibleButton("Project settings",{171,h})) dialogs.m_ShowProjectSettings=true;
        if(ImGui::IsItemHovered())
        {
            d.AddRectFilled({pos.x+width-177,pos.y+2},{pos.x+width-6,pos.y+h-1},Layer,4);
            ImGui::SetItemTooltip("Project settings and startup level");
        }
        ImGui::EndDisabled();
        Icon(d,Glyph::Project,{pos.x+width-160,pos.y+h*.5f},17,Blue);
        Icon(d,Glyph::Settings,{pos.x+width-21,pos.y+h*.5f},16,Muted);
        Text(d,{pos.x+width-142,pos.y+h*.5f-9},17,Ink,context.GetProjectContext().GetProjectName().c_str(),true,108);
    }

    void DrawArrangeMenu(EditorContext& context,EditorSceneDialogs& dialogs)
    {
        const auto count=context.GetSelection().Count();
        ImGui::TextDisabled("Align bounds to the active actor");
        const auto axes=[&](const char* name,ArrangeRule rule,bool enabled=true){
            if(ImGui::BeginMenu(name,enabled))
            {
                int i=0;
                for(auto label:{"World X","World Y","World Z"})
                {
                    if(ImGui::MenuItem(label)) dialogs.Report(ArrangeSelection(context,unsigned(i),rule));
                    ++i;
                }
                ImGui::EndMenu();
            }
        };
        axes("Minimum",ArrangeRule::Min);
        axes("Center",ArrangeRule::Centre);
        axes("Maximum",ArrangeRule::Max);
        ImGui::Separator();
        ImGui::TextDisabled("Distribute between the end actors");
        axes("Equal centers",ArrangeRule::EvenCentres,count>=3);
        axes("Equal gaps",ArrangeRule::EvenGaps,count>=3);
        ImGui::Separator();
        if(ImGui::MenuItem("Drop to floor","End")) dialogs.Report(SnapSelectionToFloor(context));
    }

    void DrawPackagePanel(EditorContext& context,EditorSceneDialogs& dialogs)
    {
        using Phase=EditorScenePlayPhase;
        const char* title="Package project";
        if(std::exchange(dialogs.m_PackagePanel,false)) ImGui::OpenPopup(title);
        if(!ImGui::IsPopupOpen(title)) return;
        const auto* screen=ImGui::GetMainViewport();
        const auto& task=dialogs.GetScenePlayStatus();
        const auto& report=task.m_PackageOnly?task:dialogs.m_LastPackage;
        const auto& doc=context.GetDocument();
        const auto& project=context.GetProjectContext();
        const auto& descriptor=project.GetDescriptor();
        const bool cooking=report.m_Phase==Phase::Queued || report.m_Phase==Phase::Cooking;
        const bool validating=report.m_Phase==Phase::Running;
        const bool busy=cooking || validating;
        const bool success=report.m_Phase==Phase::Completed;
        const bool failed=report.m_Phase==Phase::Failed;
        const bool unsaved=doc.IsDirty() || doc.HasDirtyBackgroundTab() || doc.HasPendingGameplayUpgrade();
        const bool canBuild=dialogs.CanRequestScenePlay() && !context.IsPlaying() && !context.Timeline().Output();
        const bool launched=report.m_PackageOnly;
        const auto startup=descriptor.m_StartupScene.GetAssetPath().ToString();
        std::string level;
        if(!doc.GetPath().empty())
        {
            const auto path=project.MakeAssetPath(doc.GetPath());
            if(path.IsValid()) level=path.m_Path.ToString();
        }
        bool visible=true;
        ImGui::SetNextWindowPos(screen->GetCenter(),ImGuiCond_Appearing,{.5f,.5f});
        ImGui::SetNextWindowSize({std::min(617.f,screen->Size.x-32),std::min(launched?490.f:403.f,screen->Size.y-32)});
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{20,16});
        if(!ImGui::BeginPopupModal(title,&visible,ImGuiWindowFlags_NoResize|ImGuiWindowFlags_NoSavedSettings))
        {
            ImGui::PopStyleVar();
            return;
        }
        ImGui::PopStyleVar();
        const float w=ImGui::GetContentRegionAvail().x;
        auto& d=*ImGui::GetWindowDrawList();
        const auto p=ImGui::GetCursorScreenPos();
        d.AddRectFilled(p,{p.x+w,p.y+62},Field,5);
        Icon(d,Glyph::Project,{p.x+30,p.y+31},28,Blue);
        Text(d,{p.x+57,p.y+8},19,Ink,project.GetProjectName().c_str(),true,w-185);
        Text(d,{p.x+57,p.y+33},16,Muted,"Windows x64    /    Direct3D 12");
        Text(d,{p.x+w-106,p.y+22},16,Caption,descriptor.m_EngineVersion.c_str(),true,100);
        ImGui::Dummy({w,66});
        ImGui::BeginChild("##build-info",{0,-43});
        ImGui::SeparatorText("Entry level");
        const auto choice=[&](bool useDefault,const char* name,const std::string& path){
            ImGui::BeginDisabled(busy || path.empty());
            if(ImGui::RadioButton(name,dialogs.m_PackageDefault==useDefault)) dialogs.m_PackageDefault=useDefault;
            ImGui::SameLine(161);
            const auto a=ImGui::GetCursorScreenPos();
            const auto span=std::max(62.f,ImGui::GetContentRegionAvail().x);
            ImGui::Dummy({span,22});
            Text(*ImGui::GetWindowDrawList(),{a.x,a.y+3},16,Muted,path.empty()?"Save a level first":path.c_str(),
                false,span);
            if(!path.empty()) ImGui::SetItemTooltip("%s",path.c_str());
            ImGui::EndDisabled();
        };
        choice(true,"Project default",startup);
        choice(false,"Current level",level);
        ImGui::SeparatorText("Output");
        ImGui::TextDisabled("Saved/Builds/Windows    /    A separate folder for each build");
        if(launched)
        {
            const auto a=ImGui::GetCursorScreenPos();
            auto& panel=*ImGui::GetWindowDrawList();
            const auto width=ImGui::GetContentRegionAvail().x;
            const auto statusColor=failed?Red:success?Lime:busy?Blue:Muted;
            panel.AddRectFilled(a,{a.x+width,a.y+58},Field,5);
            Icon(panel,failed?Glyph::Bolt:success?Glyph::Check:Glyph::Clock,{a.x+21,a.y+28},20,statusColor);
            Text(panel,{a.x+41,a.y+8},17,statusColor,failed?"Package failed":report.m_Message.c_str(),true,width-53);
            const auto summary=success?std::to_string(report.m_AssetCount)+" assets     "+
                std::to_string(report.m_CacheHits)+" cached     "+std::to_string(int(std::ceil(report.m_Duration)))+" s":
                failed?report.m_Message:report.m_Entry;
            Text(panel,{a.x+41,a.y+32},15,Caption,summary.c_str(),false,width-52);
            ImGui::Dummy({width,60});
            ImGui::SetItemTooltip("%s\n%s",report.m_Message.c_str(),report.m_Entry.c_str());
            if(!report.m_Output.empty())
            {
                const auto utf=[](const auto& file) {
                    const auto data=file.u8string();return std::string(data.begin(),data.end());
                };
                const auto output=utf(report.m_Output);
                const auto logs=utf(report.m_Output.parent_path());
                ImGui::BeginDisabled(!success);
                if(Action("path",Glyph::Copy,"Copy game folder",output.c_str(),Blue,Fill::Raised))
                    ImGui::SetClipboardText(output.c_str());
                ImGui::EndDisabled();
                ImGui::SameLine();
                if(Action("logs",Glyph::Console,"Copy logs folder",logs.c_str(),Caption,Fill::Raised))
                    ImGui::SetClipboardText(logs.c_str());
            }
        }
        else
        {
            ImGui::Spacing();
            ImGui::TextWrapped("The editor will cook the level and its dependencies, then verify the game with AntRuntime. "
                "Distribute the entire Game folder and run AntRuntime.exe to play.");
        }
        if(unsaved) ImGui::TextColored({.98f,.73f,.35f,1},"Save all open levels before packaging.");
        ImGui::EndChild();
        ImGui::Separator();
        if(Action("dismiss",Glyph::Close,busy?"Run in background":"Close","Esc",Caption,Fill::Quiet) ||
            ImGui::IsKeyPressed(ImGuiKey_Escape,false)) ImGui::CloseCurrentPopup();
        ImGui::SameLine();
        ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(),ImGui::GetWindowWidth()-216));
        if(busy)
        {
            if(Action("stop",Glyph::Stop,"Cancel build",nullptr,Red,Fill::Danger,196)) dialogs.CancelScenePlay();
        }
        else if(unsaved)
        {
            if(Action("save",Glyph::Save,"Save all levels",nullptr,Blue,Fill::Primary,196))
            {
                ImGui::CloseCurrentPopup();
                if(doc.GetPath().empty()) dialogs.Save();
                else dialogs.SaveAll();
            }
        }
        else
        {
            ImGui::BeginDisabled(!canBuild || (dialogs.m_PackageDefault?startup.empty():level.empty()));
            if(Action("package",Glyph::Project,success?"Build again":"Package for Windows",nullptr,Ink,Fill::Primary,196))
                (void)dialogs.RequestScenePlay(dialogs.m_PackageDefault?
                    EditorScenePlayAction::PackageDefault:EditorScenePlayAction::PackageCurrent);
            ImGui::EndDisabled();
        }
        ImGui::EndPopup();
    }

    void DrawProjectSettings(EditorContext& ctx,EditorSceneDialogs& dialogs)
    {
        constexpr auto title="Project Settings";
        if(std::exchange(dialogs.m_ShowProjectSettings,false))
        {
            ImGui::OpenPopup(title);
            dialogs.m_ProjectError.clear();
        }
        if(!ImGui::IsPopupOpen(title)) return;
        const auto* viewport=ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(viewport->GetCenter(),ImGuiCond_Appearing,{.5f,.5f});
        ImGui::SetNextWindowSize({std::min(610.f,viewport->Size.x-36.f),std::min(475.f,viewport->Size.y-36.f)});
        bool open=true;
        if(!ImGui::BeginPopupModal(title,&open,ImGuiWindowFlags_NoResize)) return;
        auto& doc=ctx.GetDocument();
        const auto& project=ctx.GetProjectContext();
        const auto& descriptor=project.GetDescriptor();
        const auto& startup=descriptor.m_StartupScene;
        auto& error=dialogs.m_ProjectError;
        const auto fail=[&](Ant::Status result){
            if(result) {ImGui::CloseCurrentPopup();return true;}
            error=result.GetError();
            return false;
        };
        const auto line=[&](Glyph icon,const char* label,const std::string& info,ImU32 ink=Ink)
        {
            const auto p=ImGui::GetCursorScreenPos();
            const auto w=ImGui::GetContentRegionAvail().x;
            auto& d=*ImGui::GetWindowDrawList();
            d.AddRectFilled(p,{p.x+w,p.y+33},Field,4);
            Icon(d,icon,{p.x+18,p.y+16},17,Muted);
            Text(d,{p.x+36,p.y+7},16,Muted,label);
            Text(d,{p.x+151,p.y+7},17,ink,info.c_str(),false,w-163);
            ImGui::Dummy({w,33});
            ImGui::SetItemTooltip("%s",info.c_str());
        };
        const auto path=project.GetProjectFile().u8string();
        const auto file=std::string(path.begin(),path.end());
        const auto& light=ctx.GetLightingPreview();
        ImGui::BeginChild("##project info",{0,-43});
        line(Glyph::Mark,"Project",project.GetProjectName()+"    /    "+descriptor.m_EngineVersion,Blue);
        line(Glyph::File,"Location",file);
        ImGui::SeparatorText("Startup level");
        const auto startPath=startup.IsValid()?startup.GetAssetPath().ToString():std::string{};
        const auto active=[&]() -> std::string {
            if(doc.GetPath().empty()) return {};
            const auto mapped=project.MakeAssetPath(doc.GetPath());
            return mapped.IsValid()?mapped.m_Path.ToString():std::string{};
        }();
        const bool current=!startPath.empty() && active==startPath;
        line(Glyph::Play,"Default",startPath.empty()?"None":startPath,Lime);
        line(Glyph::Scene,"Current",active.empty()?"Untitled":active+(doc.IsDirty()?"  *":""));
        ImGui::TextWrapped("The default level opens with the project and starts the packaged game unless a build explicitly selects another level.");
        ImGui::Spacing();
        const bool busy=ctx.IsPlaying() || doc.IsTransactionActive() || dialogs.IsBusy();
        ImGui::BeginDisabled(busy || current || doc.IsDirty() || active.empty());
        if(Tool("startup",Glyph::Check,current?"Already the default":"Set current as default",
                "Save the startup level in the .antproject file",Fill::Primary,194,30))
        {
            if(fail(ctx.UseCurrentLevelAtStartup())) dialogs.m_Notification="Updated project startup level";
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(busy || current || startPath.empty());
        if(Tool("jump",Glyph::Scene,"Open default","Open the startup level in a tab",Fill::Raised,139,30))
        {
            const auto resolved=project.ResolveAssetPath(startup.GetAssetPath());
            if(resolved.IsValid()) fail(doc.OpenTab(resolved.m_Path));
            else error=resolved.GetErrorMessage();
        }
        ImGui::EndDisabled();
        if(active.empty() || doc.IsDirty()) ImGui::TextDisabled("Save the current level to set it as the default.");
        ImGui::SeparatorText("Project tools");
        line(Glyph::Sun,"Default preset",light.m_StartupPreset.empty()?"Scene lights":light.m_StartupPreset);
        if(Tool("player",Glyph::Person,"Player and Camera","Configure the player and camera for this level",Fill::Raised,177,28))
        {
            dialogs.m_ShowPlayer=true;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if(Tool("mixer",Glyph::Sun,"Lighting Mixer","Edit presets and render settings",Fill::Raised,153,28))
        {
            if(!dialogs.m_LightingPanel) dialogs.ToggleLighting();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if(Tool("cover",Glyph::Camera,"Capture cover","Use the viewport as the project cover",Fill::Raised,165,28))
        {
            ctx.m_CaptureRequest=ViewportCapture::ProjectCover;
            ImGui::CloseCurrentPopup();
        }
        if(!error.empty())
        {
            ImGui::PushStyleColor(ImGuiCol_Text,Red);
            ImGui::TextWrapped("%s",error.c_str());
            ImGui::PopStyleColor();
            ImGui::SetScrollHereY(1);
        }
        ImGui::EndChild();
        ImGui::Separator();
        if(Tool("copy",Glyph::Copy,"Copy project path","Copy the full .antproject path",Fill::Quiet,167,28))
            ImGui::SetClipboardText(file.c_str());
        ImGui::SameLine();
        ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(),ImGui::GetWindowWidth()-106));
        if(ImGui::Button("Done",{94,28}) || ImGui::IsKeyPressed(ImGuiKey_Escape,false)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    void DrawStatusStrip(EditorContext& ctx,EditorSceneDialogs& dialogs,ImGuiViewport* viewport)
    {
        const auto h=EditorSceneDialogs::StatusHeight;
        const float w=viewport->WorkSize.x;
        ImGui::SetNextWindowPos({viewport->WorkPos.x,viewport->WorkPos.y+viewport->WorkSize.y-h});
        ImGui::SetNextWindowSize({w,h});
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{7,1});
        ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize,{1,1});
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize,0.f);
        ImGui::PushStyleColor(ImGuiCol_WindowBg,Header);
        ImGui::Begin("##AntStatus",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoMove|
            ImGuiWindowFlags_NoDocking|ImGuiWindowFlags_NoFocusOnAppearing|ImGuiWindowFlags_NoSavedSettings);
        auto panel=[&](const char* id,Glyph glyph,const char* text,const char* title){
            if(Tool(id,glyph,text,title,dialogs.m_Utility==title ? Fill::Active : Fill::Quiet,0,24))
                dialogs.ToggleUtility(title);
            ImGui::SameLine();
        };
        if(Action("drawer",Glyph::Drawer,"Content Drawer",dialogs.m_Bindings.Hint(EditorAction::Drawer,"Content drawer").c_str(),Blue,
            dialogs.m_ContentDrawer?Fill::Active:Fill::Quiet,0,false,24))
        {
            dialogs.m_ContentDrawer=!dialogs.m_ContentDrawer;
            dialogs.m_FocusAssetSearch=dialogs.m_ContentDrawer;
        }
        ImGui::SameLine();
        panel("log",Glyph::Console,"Output Log","Log Console");
        if(w>1050) panel("issues",Glyph::Bolt,"Diagnostics","Diagnostics Reports");
        auto& doc=ctx.GetDocument();
        const auto& play=dialogs.GetScenePlayStatus();
        const bool dirty=doc.IsDirty() || doc.HasDirtyBackgroundTab() || doc.HasPendingGameplayUpgrade();
        const auto& timeline=ctx.Timeline();
        const bool staged=play.m_Phase!=EditorScenePlayPhase::Idle;
        const auto phase=play.m_Phase;
        const char* state=timeline.Unwritten()?"Keys not saved":timeline.Saving()?"Saving keys...":play.m_PackageOnly?
            (phase==EditorScenePlayPhase::Completed?"Build verified":phase==EditorScenePlayPhase::Failed?"Build failed":
             phase==EditorScenePlayPhase::Running?"Validating":phase==EditorScenePlayPhase::Canceled?"Canceled":"Packaging"):
            staged ?
            (phase==EditorScenePlayPhase::Failed?"Play failed":phase==EditorScenePlayPhase::Completed?"Finished":
             phase==EditorScenePlayPhase::Canceled?"Canceled":phase==EditorScenePlayPhase::Running?"Playing":"Cooking"):
            ctx.IsPlaying()?(ctx.IsPlayPaused()?"Paused":"Playing"):dirty?"Unsaved changes":doc.GetPath().empty()?"Untitled":"All saved";
        const auto pos=ImGui::GetWindowPos();
        auto& d=*ImGui::GetWindowDrawList();
        if(!dialogs.m_PreferenceProblem.empty())
        {
            ImGui::TextColored({.97f,.74f,.37f,1},"Preferences not saved");
            ImGui::SetItemTooltip("%s",dialogs.m_PreferenceProblem.c_str());
        }
        else if(w>=1150 && ctx.m_Appearance.showHints)
        {
            const auto count=std::to_string(ctx.GetSelection().Count())+" selected   /   "+
                             std::to_string(ctx.GetWorld().GetActorCount())+" actors";
            Text(d,{pos.x+w*.5f-66,pos.y+5},16,Muted,count.c_str());
        }
        if(ctx.m_Appearance.showFrameRate && w>=950)
        {
            const auto text=std::to_string(int(std::lround(ImGui::GetIO().Framerate)))+" fps";
            Text(d,{pos.x+w-344,pos.y+5},16,Sea,text.c_str(),true,76);
        }
        const std::string rate=ctx.IsSimulating()?"Simulation":ctx.IsPlaying()?"Play world":"Edit world";
        Text(d,{pos.x+w-260,pos.y+5},16,Muted,rate.c_str());
        d.AddLine({pos.x+w-167,pos.y+5},{pos.x+w-167,pos.y+22},Border);
        const auto tint=timeline.Unwritten()?Red:timeline.Saving()?Blue:phase==EditorScenePlayPhase::Failed?Red:dirty?Amber:Lime;
        Icon(d,timeline.Unwritten()?Glyph::Bolt:timeline.Saving()?Glyph::Clock:dirty?Glyph::Save:Glyph::Check,
            {pos.x+w-146,pos.y+13},15,tint);
        Text(d,{pos.x+w-131,pos.y+4},16,Ink,state,false,126);
        if(ImGui::IsMouseHoveringRect({pos.x+w-166,pos.y},{pos.x+w,pos.y+h}))
        {
            if(timeline.Unwritten() && ImGui::IsWindowHovered())
            {
                ImGui::SetTooltip("%s\nClick to return to the timeline",timeline.Issue().c_str());
                if(ImGui::IsMouseClicked(0))
                {
                    dialogs.m_FullViewport=false;
                    dialogs.m_ContentDrawer=false;
                    dialogs.m_FocusPanel="Sequence##Timeline";
                }
            }
            else if(timeline.Saving()) ImGui::SetTooltip("Writing keys to the level sequence");
            else if(play.m_PackageOnly && ImGui::IsWindowHovered())
            {
                ImGui::SetTooltip("%s\nClick for build details",play.m_Message.c_str());
                if(ImGui::IsMouseClicked(0)) dialogs.m_PackagePanel=true;
            }
            else if(staged) ImGui::SetTooltip("%s",play.m_Message.c_str());
            else if(doc.HasPendingGameplayUpgrade()) ImGui::SetTooltip("Gameplay components imported (save to keep)");
            else if(doc.HasDirtyBackgroundTab()) ImGui::SetTooltip("Another open level has unsaved changes");
            else if(!doc.GetPath().empty()) ImGui::SetTooltip("%s",reinterpret_cast<const char*>(doc.GetPath().u8string().c_str()));
        }
        ImGui::End();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(3);
    }
}
#endif
