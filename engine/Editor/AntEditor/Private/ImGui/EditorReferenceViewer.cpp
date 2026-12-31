#include "EditorReferenceViewer.h"

#if defined(_WIN32)
#include "EditorAssetViewer.h"
#include "EditorContext.h"
#include "EditorProjectBrowser.h"
#include "EditorSceneDialogs.h"
#include "EditorThumbnails.h"
#include "EditorUI.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace Ant::Editor
{
    namespace
    {
        using namespace UI;
        using Asset::AssetType;

        struct NodeStyle {Glyph icon; ImU32 color;};
        NodeStyle Style(AssetType type)
        {
            switch(type)
            {
            case AssetType::Scene:return {Glyph::Scene,Amber};
            case AssetType::StaticMesh:return {Glyph::Mesh,Blue};
            case AssetType::Texture:return {Glyph::Texture,IM_COL32(112,204,193,255)};
            case AssetType::Material:return {Glyph::Material,Violet};
            case AssetType::Prefab:return {Glyph::Layers,IM_COL32(117,151,244,255)};
            case AssetType::Script:return {Glyph::File,Lime};
            default:return {Glyph::File,Muted};
            }
        }

        bool Inspectable(AssetType type)
        {
            return type==AssetType::StaticMesh || type==AssetType::Material || type==AssetType::Texture;
        }

        void Preview(ImDrawList& d,EditorThumbnails* thumbnails,const EditorAssetEntry& item,ImVec2 p,ImVec2 size)
        {
            const auto style=Style(item.m_Type);
            d.AddRectFilled(p,{p.x+size.x,p.y+size.y},Field,4);
            if(!thumbnails || !thumbnails->Draw(item,p,size))
                Icon(d,style.icon,{p.x+size.x*.5f,p.y+size.y*.5f},size.y*.57f,style.color);
        }
    }

    void EditorReferenceViewer::Navigate(std::string path)
    {
        if(path==m_Path) return;
        if(!m_Path.empty())
        {
            if(m_Back.size()>=100) m_Back.erase(m_Back.begin());
            m_Back.push_back(m_Path);
        }
        m_Forward.clear();
        m_Path=std::move(path);
        m_Filter={};
        m_Refresh=true;
    }

    void EditorReferenceViewer::Refresh(const EditorAssetBrowserModel& model)
    {
        if(m_Revision!=model.Revision())
        {
            m_Revision=model.Revision();
            m_Graph.Build(model.GetEntries());
            m_Refresh=true;
        }
        if(!m_Refresh) return;
        m_Refresh=false;
        m_First={};
        m_Root=m_Graph.Find(m_Path);
        const auto& entries=model.GetEntries();
        const ImGuiTextFilter search(m_Filter.data());
        for(unsigned side=0;side<2;++side)
        {
            auto& links=m_Rows[side];
            links.clear();
            if(!m_Root) continue;
            links=m_Graph.Traverse(*m_Root,side==0,unsigned(m_Depth));
            if(search.IsActive())
                std::erase_if(links,[&](const auto& edge){
                    return !search.PassFilter(edge.m_Error.empty()?entries[edge.m_Index].m_AssetPathText.c_str():
                                                                       edge.m_Error.c_str());
                });
        }
    }

    void EditorReferenceViewer::Draw(EditorContext& context,EditorSceneDialogs& dialogs)
    {
        using namespace UI;
        constexpr auto title="Reference Viewer";
        const auto& model=context.GetAssetBrowserModel();
        if(!dialogs.m_ReferenceRequest.empty())
        {
            const auto& project=context.GetProjectContext().GetProjectFile();
            if(project!=m_Project)
            {
                m_Path.clear();
                m_Back.clear();
                m_Forward.clear();
                m_Project=project;
                m_Revision=0;
            }
            Navigate(std::exchange(dialogs.m_ReferenceRequest,{}));
            ImGui::OpenPopup(title);
        }
        if(!ImGui::IsPopupOpen(title)) return;
        const auto* viewport=ImGui::GetMainViewport();
        const auto width=std::min(1100.f,viewport->Size.x-28);
        const auto height=std::min(674.f,viewport->Size.y-38);
        ImGui::SetNextWindowSize({width,height});
        ImGui::SetNextWindowPos(viewport->GetCenter(),ImGuiCond_Appearing,{.5f,.5f});
        bool open=true;
        if(!ImGui::BeginPopupModal(title,&open,ImGuiWindowFlags_NoResize|ImGuiWindowFlags_NoScrollbar)) return;
        const auto history=[&](const char* id,Glyph icon,auto& from,auto& to,ImGuiKey key){
            ImGui::BeginDisabled(from.empty());
            if((Tool(id,icon,nullptr,id,Fill::Raised,30,27) ||
                ImGui::Shortcut(ImGuiMod_Alt|key)) && !from.empty())
            {
                to.push_back(m_Path);
                m_Path=std::move(from.back());
                from.pop_back();
                m_Filter={};
                m_Refresh=true;
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
        };
        history("Back",Glyph::Undo,m_Back,m_Forward,ImGuiKey_LeftArrow);
        history("Forward",Glyph::Redo,m_Forward,m_Back,ImGuiKey_RightArrow);
        const bool narrow=width<790;
        if(Tool("copy",Glyph::Copy,narrow?nullptr:"Copy path","Copy the current asset path")) ImGui::SetClipboardText(m_Path.c_str());
        ImGui::SameLine();
        ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(),width-(narrow?331.f:435.f)));
        m_Refresh|=Search("filter",m_Filter.data(),m_Filter.size(),"Filter links",narrow?155.f:252.f);
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("Depth");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(96);
        const char* choices[]={"Direct","2 hops","3 hops","4 hops"};
        int selected=m_Depth-1;
        if(ImGui::Combo("##depth",&selected,choices,4))
        {
            m_Depth=selected+1;
            m_Refresh=true;
        }
        Refresh(model);
        if(!m_Root)
        {
            ImGui::TextWrapped("This asset is not in the saved registry. Save or rescan the project and try again.");
            if(ImGui::Button("Close") || ImGui::IsKeyPressed(ImGuiKey_Escape,false)) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
            return;
        }
        const auto& entries=model.GetEntries();
        const auto& asset=entries[*m_Root];
        auto* thumbnails=context.GetProjectBrowser().Thumbnails();
        const auto style=Style(asset.m_Type);
        const auto p=ImGui::GetCursorScreenPos();
        const float w=ImGui::GetContentRegionAvail().x,h=std::max(198.f,ImGui::GetContentRegionAvail().y-46);
        const float lane=std::floor(w*.297f),gap=std::floor(w*.053f);
        const float mid=w-2*(lane+gap),left=p.x+lane+gap;
        const float center=p.y+h*.5f+3;
        const float cardH=std::clamp(h*.54f,132.f,248.f);
        const float top=center-cardH*.5f;
        auto& d=*ImGui::GetWindowDrawList();
        d.AddRectFilled(p,{p.x+w,p.y+h},Canvas,6);
        for(float y=p.y+17;y<p.y+h;y+=19)
            for(float x=p.x+13;x<p.x+w;x+=19) d.AddCircleFilled({x,y},1,IM_COL32(41,43,47,190),4);
        std::string next;
        const float rowH=std::clamp((h-84)/5.f,52.f,76.f);
        const int count=std::max(1,int((h-84)/rowH));
        for(unsigned side=0;side<2;++side)
        {
            ImGui::PushID(int(side));
            const float x=side?p.x+w-lane:p.x;
            const float inner=x+13,nodeW=lane-26;
            const float joint=side?left+mid:left;
            const auto& rows=m_Rows[side];
            int& first=m_First[side];
            const int total=int(rows.size()),maxStart=std::max(0,total-count);
            const bool over=ImGui::IsMouseHoveringRect({x,p.y},{x+lane,p.y+h});
            if(over && ImGui::GetIO().MouseWheel) first-=ImGui::GetIO().MouseWheel>0?1:-1;
            first=std::clamp(first,0,maxStart);
            const int visible=std::min(count,total-first);
            const auto heading=std::string(side?"Dependencies":"Referenced by")+"   "+std::to_string(total);
            Icon(d,side?Glyph::Layers:Glyph::FolderOpen,{inner+10,p.y+23},17,Muted);
            Text(d,{inner+27,p.y+13},18,Ink,heading.c_str(),true,nodeW-23);
            if(rows.empty())
                Text(d,{inner+10,center-10},16,Muted,m_Filter[0]?"No matches":"No references",false,nodeW-20);
            const float firstY=center-rowH*visible*.5f;
            for(int row=0;row<visible;++row)
            {
                const auto& link=rows[std::size_t(first+row)];
                const auto* item=link.m_Error.empty()?&entries[link.m_Index]:nullptr;
                const auto tint=item?Style(item->m_Type).color:Red;
                const float y=firstY+row*rowH,sy=y+rowH*.5f;
                const ImVec2 a{inner,y+4},b{inner+nodeW,y+rowH-4};
                ImGui::PushID(first+row);
                ImGui::SetCursorScreenPos(a);
                if(ImGui::InvisibleButton("node",{nodeW,rowH-8}) && item) next=item->m_AssetPathText;
                const bool hovered=ImGui::IsItemHovered();
                const float src=side?joint:b.x, dst=side?a.x:joint;
                const float sy1=side?center:sy,sy2=side?sy:center;
                const auto stroke=hovered?tint:IM_COL32(84,92,104,255);
                d.AddBezierCubic({src,sy1},{src+gap*.75f,sy1},{dst-gap*.75f,sy2},{dst,sy2},stroke,hovered?2.5f:1.65f);
                d.AddRectFilled(a,b,hovered?Hover:Layer,5);
                d.AddRectFilled(a,{a.x+3,b.y},tint,3);
                d.AddCircleFilled({side?a.x:b.x,sy},3,tint,12);
                if(item)
                {
                    const float thumb=std::min(46.f,rowH-20);
                    if(nodeW>=168) Preview(d,thumbnails,*item,{a.x+10,sy-thumb*.5f},{thumb,thumb});
                    const float offset=nodeW>=168?thumb+19:12.f;
                    const auto meta=std::string(Asset::AssetTypeToString(item->m_Type))+
                        (link.m_Depth>1?"   /   "+std::to_string(link.m_Depth)+" hops":"");
                    Text(d,{a.x+offset,sy-18},17,Ink,item->m_DisplayName.c_str(),true,nodeW-offset-5);
                    Text(d,{a.x+offset,sy+2},15,Muted,meta.c_str(),false,nodeW-offset-5);
                    if(hovered)
                    {
                        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                        ImGui::SetItemTooltip("%s\n%s %s",item->m_AssetPathText.c_str(),
                            side?"Used by":"References",entries[link.m_Via].m_AssetPathText.c_str());
                    }
                }
                else
                {
                    Text(d,{a.x+13,sy-9},16,Red,link.m_Error.c_str(),true,nodeW-20);
                    ImGui::SetItemTooltip("%s\nUsed by %s",link.m_Error.c_str(),entries[link.m_Via].m_AssetPathText.c_str());
                }
                ImGui::PopID();
            }

            if(total>count)
            {
                const auto at=p.y+h-35;
                ImGui::SetCursorScreenPos({inner,at});
                ImGui::BeginDisabled(first==0);
                if(Tool("less",Glyph::Undo,nullptr,"Previous page",Fill::Raised,27,25)) first=std::max(0,first-count);
                ImGui::EndDisabled();
                ImGui::SameLine();
                ImGui::BeginDisabled(first==maxStart);
                if(Tool("more",Glyph::Redo,nullptr,"Next page",Fill::Raised,27,25)) first=std::min(maxStart,first+count);
                ImGui::EndDisabled();
                const auto range=std::to_string(first+1)+" - "+std::to_string(first+visible)+" of "+std::to_string(total);
                Text(d,{inner+74,at+4},15,Muted,range.c_str(),false,nodeW-75);
            }
            ImGui::PopID();
        }

        d.AddRectFilled({left,top},{left+mid,top+cardH},Layer,7);
        d.AddRect({left,top},{left+mid,top+cardH},style.color,7,0,1.5f);
        for(float x:{left,left+mid})
        {
            d.AddCircleFilled({x,center},6,Canvas,16);
            d.AddCircle({x,center},5,style.color,16,2.f);
        }
        const auto thumb=std::min(mid-24,cardH-76);
        Preview(d,thumbnails,asset,{left+(mid-thumb)*.5f,top+10},{thumb,thumb});
        Icon(d,style.icon,{left+23,top+cardH-42},20,style.color);
        Text(d,{left+41,top+cardH-54},20,Ink,asset.m_DisplayName.c_str(),true,mid-49);
        Text(d,{left+41,top+cardH-29},16,style.color,Asset::AssetTypeToString(asset.m_Type),false,mid-49);
        ImGui::SetCursorScreenPos({left,top});
        ImGui::InvisibleButton("##root",{mid,cardH});
        ImGui::SetItemTooltip("%s",m_Path.c_str());
        if(!asset.m_Data.m_SourceContentError.empty())
        {
            Text(d,{left,p.y+16},16,Red,"Source has errors",true,mid);
            if(ImGui::IsItemHovered()) ImGui::SetTooltip("%s",asset.m_Data.m_SourceContentError.c_str());
        }
        const bool inspect=Inspectable(asset.m_Type);
        const bool scene=asset.m_Type==AssetType::Scene;
        const bool detail=inspect || scene;
        const float buttonW=std::min(115.f,detail?(mid-6)*.5f:mid);
        const auto buttons=buttonW*(detail?2:1)+(detail?6:0);
        ImGui::SetCursorScreenPos({left+(mid-buttons)*.5f,top+cardH+12});
        if(Tool("browse",Glyph::FolderOpen,buttonW<88?nullptr:"Browse","Show in the Content Browser",Fill::Raised,buttonW,29))
        {
            dialogs.RevealAsset(m_Path);
            ImGui::CloseCurrentPopup();
        }
        if(detail)
        {
            ImGui::SameLine();
            if(Tool("inspect",inspect?Glyph::Eye:Glyph::Scene,buttonW<88?nullptr:inspect?"Inspect":"Open",
                    inspect?"Open the asset viewer":"Open the level in a tab",Fill::Primary,buttonW,29))
            {
                if(inspect) context.AssetViewer().Request(m_Path);
                else dialogs.Report(context.GetDocument().OpenTab(asset.m_Path));
                dialogs.m_ContentDrawer=false;
                ImGui::CloseCurrentPopup();
            }
        }
        ImGui::SetCursorScreenPos({p.x,p.y+h+7});
        Text(d,{p.x+4,p.y+h+12},15,Muted,m_Path.c_str(),false,w-180);
        Text(d,{p.x+w-161,p.y+h+12},15,Muted,"Saved registry   /   Esc",false,160);
        ImGui::Dummy({w,26});
        if(!next.empty()) Navigate(std::move(next));
        if(ImGui::IsKeyPressed(ImGuiKey_Escape,false)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}
#endif
