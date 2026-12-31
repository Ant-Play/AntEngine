#include "EditorQuickFind.h"

#if defined(_WIN32)
#include "Actor.h"
#include "EditorActorStyle.h"
#include "EditorContentQuery.h"
#include "EditorContext.h"
#include "EditorAssetViewer.h"
#include "EditorProjectBrowser.h"
#include "EditorSceneDialogs.h"
#include "EditorThumbnails.h"
#include "EditorImGuiTrace.h"
#include "SceneReflection.h"
#include "SceneComponent.h"
#include <imgui_internal.h>

#include <algorithm>
#include <cstdio>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace Ant::Editor
{
    using namespace UI;
    using Ant::Asset::AssetType;

    namespace
    {
        constexpr auto WindowTitle="Command palette";
        using Scope=EditorQuickFind::Scope;
        constexpr const char* Titles[]={"All","Commands","Actors","Assets"};
        constexpr Glyph Symbols[]={Glyph::Search,Glyph::Bolt,Glyph::Layers,Glyph::FolderOpen};

        Glyph AssetSymbol(AssetType type)
        {
            switch(type)
            {
            case AssetType::Material: return Glyph::Material;
            case AssetType::StaticMesh: return Glyph::Mesh;
            case AssetType::Texture: return Glyph::Texture;
            case AssetType::Scene: return Glyph::Scene;
            case AssetType::Prefab: return Glyph::Layers;
            default: return Glyph::File;
            }
        }
        ImU32 Color(Scope kind)
        {
            return kind==Scope::Commands?Amber:kind==Scope::Actors?PrimaryText:Sea;
        }

        int Grade(const char* query,const char* label)
        {
            if(!*query) return 0;
            const auto* hit=ImStristr(label,nullptr,query,nullptr);
            if(!hit) return 4;
            if(hit==label) return ImStricmp(query,label)==0?0:1;
            return hit[-1]==' ' || hit[-1]=='_'?2:3;
        }
    }

    void EditorQuickFind::Request(Scope scope,std::string_view text)
    {
        m_Request=scope;
        m_Query.fill(0);
        if(text.size()<m_Query.size()) std::ranges::copy(text,m_Query.begin());
    }

    bool EditorQuickFind::Visible() const
    {
        return m_Request.has_value() || ImGui::IsPopupOpen(WindowTitle);
    }

    EditorQuickFind::Recent EditorQuickFind::Identity(const Match& row)
    {
        return {row.kind,row.kind==Scope::Commands?row.label:row.kind==Scope::Assets?row.detail:std::string{},row.actor};
    }

    void EditorQuickFind::Collect()
    {
        m_Visible.clear();
        m_LastInspected=-1;
        for(std::size_t i=0;i<m_Matches.size();++i)
            if(m_Mode==Scope::All || m_Matches[i].kind==m_Mode)
                m_Visible.push_back(i);
        m_Highlight=0;
    }

    void EditorQuickFind::Refresh(EditorContext& context,EditorSceneDialogs& dialogs,std::span<Command> commands,bool editable)
    {
        const auto& assets=context.GetAssetBrowserModel();
        const auto& world=context.GetWorld();
        auto& doc=context.GetDocument();
        if (!m_Refresh && m_AssetRevision==assets.Revision() && m_WorldRevision==world.GetMutationRevision() &&
            m_FolderRevision==doc.GetFolderRevision() && m_SelectionRevision==context.GetSelection().Revision() &&
            m_Editable==editable) return;
        m_Matches.clear();
        m_Count={};
        m_AssetRevision=assets.Revision();
        m_WorldRevision=world.GetMutationRevision();
        m_FolderRevision=doc.GetFolderRevision();
        m_SelectionRevision=context.GetSelection().Revision();
        m_Editable=editable;
        m_Refresh=false;
        const auto* query=m_Query.data();
        const auto add=[&](Match row)
        {
            // Recency breaks ties, but never outranks a better title match.
            const auto recent=std::ranges::find_if(m_Recent,[&](const Recent& entry){
                return row.kind==entry.kind && row.actor==entry.actor &&
                    (row.kind==Scope::Actors || (row.kind==Scope::Commands?row.label:row.detail)==entry.key);
            });
            const auto n=m_Count[int(row.kind)]++;
            row.recent=recent!=m_Recent.end();
            const auto rank=row.recent?int(recent-m_Recent.begin()):12;
            row.score=Grade(query,row.label.c_str())*40+rank;
            if(!*query && !row.recent && n>1) row.score+=1;
            ++m_Count[0];
            m_Matches.push_back(std::move(row));
        };

        const EditorContentQuery sceneFilter(query,EditorContentQuery::Scope::Actors);
        for(std::size_t i=0;i<commands.size();++i)
        {
            const auto& command=commands[i];
            if(!command.available) continue;
            if(!sceneFilter.MatchesCommand(command.label,command.keys)) continue;
            add({Scope::Commands,command.glyph,command.label,command.keys,"Command",i});
        }
        if(editable)
        {
            using Id=Ant::Scene::SceneObjectId;
            std::unordered_map<Id,std::string> folders;
            for(const auto& entry:doc.GetActorFolders()) folders.emplace(entry.m_Actor,entry.m_Folder);
            const auto& view=context.SceneView();
            const auto selection=doc.GetSelectedActorIds();
            const std::unordered_set<Id> selected(selection.begin(),selection.end());
            const bool identity=sceneFilter.NeedsIdentity() || std::string_view(query).size()>=8;
            world.ForEachActor([&](const Ant::Scene::Actor& actor){
                if(actor.IsPendingKill()) return;
                const auto id=actor.GetSceneObjectId();
                const auto it=folders.find(id);
                const auto folder=it!=folders.end()?std::string_view(it->second):std::string_view{};
                const auto style=StyleOf(actor);
                const auto& name=actor.GetDebugLabel();
                const auto guid=identity?id.ToString():std::string{};
                const auto* root=actor.GetRootComponent();
                const auto rootName=root?Ant::Scene::GetComponentReflectionTypeName(*root):std::string{};
                if(!sceneFilter.MatchesActor({name,style.type,folder,guid,{},{},{},
                    style.filter==3,style.filter==2,selected.contains(id),view.m_Hidden.contains(id),view.m_Locked.contains(id)},
                    &actor,context.GetAssetManager()) && !ImStristr(rootName.c_str(),nullptr,query,nullptr) &&
                    !(identity && ImStristr(guid.c_str(),nullptr,query,nullptr))) return;
                const auto where=folder.empty()?std::string("Level root"):std::string(folder);
                add({Scope::Actors,style.glyph,name.empty()?style.type:name,where+"   /   "+style.type,style.type,0,id});
            });
            const EditorContentQuery content(query);
            const auto& items=assets.GetEntries();
            for(std::size_t n=0;n<items.size();++n)
            {
                const auto& entry=items[n];
                if(!content.Matches(entry,dialogs.m_AssetFavorites.contains(entry.m_AssetPathText))) continue;
                const auto type=entry.m_Type==AssetType::StaticMesh?"Static mesh":Asset::AssetTypeToString(entry.m_Type);
                add({Scope::Assets,AssetSymbol(entry.m_Type),entry.m_DisplayName,entry.m_AssetPathText,type,n});
            }
        }
        std::stable_sort(m_Matches.begin(),m_Matches.end(),[](const auto& a,const auto& b){return a.score<b.score;});
        Collect();
    }

    void EditorQuickFind::Draw(EditorContext& context,EditorSceneDialogs& dialogs,std::span<Command> commands,bool editable)
    {
        if(m_Request)
        {
            m_Mode=*m_Request;
            m_Request.reset();
            m_Refresh=true;
            ImGui::OpenPopup(WindowTitle);
        }
        auto* viewport=ImGui::GetMainViewport();
        const float width=std::min(842.f,viewport->WorkSize.x-18);
        const float height=std::min(510.f,viewport->WorkSize.y-34);
        ImGui::SetNextWindowPos({viewport->GetWorkCenter().x,viewport->WorkPos.y+(viewport->WorkSize.y-height)*.35f},
            ImGuiCond_Always,{.5f,0});
        ImGui::SetNextWindowSize({width,height});
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{13,12});
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,9);
        const bool open=ImGui::BeginPopupModal(WindowTitle,nullptr,ImGuiWindowFlags_NoTitleBar|ImGuiWindowFlags_NoResize|
            ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoScrollbar);
        ImGui::PopStyleVar(2);
        if(!open) return;
        bool focus=ImGui::IsWindowAppearing();
        bool reset=m_Refresh;
        if(!editable) m_Mode=Scope::Commands;
        const auto& io=ImGui::GetIO();
        if(editable && ImGui::IsKeyPressed(ImGuiKey_Tab,false))
        {
            m_Mode=Scope((int(m_Mode)+(io.KeyShift?3:1))%4);
            focus=reset=true;
            Collect();
        }
        constexpr const char* hints[]={"Find a command, actor or asset","Search commands and shortcuts",
            "Search actors, folders or components","Search assets by name, type or path"};
        const float full=ImGui::GetContentRegionAvail().x;
        const bool compact=full<555;
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,{5,5});
        if(Search("commands",m_Query.data(),m_Query.size(),hints[int(m_Mode)],full-34,focus))
            reset=m_Refresh=true;
        ImGui::SameLine();
        if(Tool("close",Glyph::Close,nullptr,"Close   Esc",Fill::Quiet,28,25)) ImGui::CloseCurrentPopup();
        Refresh(context,dialogs,commands,editable);
        for(int i=0;i<4;++i)
        {
            if(i) ImGui::SameLine();
            const auto mode=Scope(i);
            const bool current=m_Mode==mode;
            const auto title=std::string(Titles[i])+"   "+std::to_string(m_Count[i]);
            ImGui::BeginDisabled(!editable && mode!=Scope::Commands);
            const auto slot=compact?std::floor((full-15)*.25f):0.f;
            if(Action(Titles[i],Symbols[i],compact?nullptr:title.c_str(),Titles[i],
                current?Ink:Caption,current?Fill::Active:Fill::Quiet,slot,false,27))
            {
                m_Mode=mode;
                reset=true;
                Collect();
            }
            ImGui::EndDisabled();
        }
        ImGui::Separator();
        const int count=int(m_Visible.size());
        const float body=std::max(84.f,ImGui::GetContentRegionAvail().y-35);
        const bool preview=count && full>700 && body>=295;
        const float heightRow=body<232?34.f:45.f;
        const auto page=std::max(1,int(body/(heightRow+5))-1);
        const bool up=ImGui::IsKeyPressed(ImGuiKey_UpArrow),down=ImGui::IsKeyPressed(ImGuiKey_DownArrow);
        const bool next=ImGui::IsKeyPressed(ImGuiKey_PageDown),prev=ImGui::IsKeyPressed(ImGuiKey_PageUp);
        const bool begin=io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Home);
        const bool end=io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_End);
        const bool moved=up||down||prev||next||begin||end;
        if(count)
        {
            m_Highlight=std::clamp(m_Highlight+page*(int(next)-int(prev)),0,count-1);
            if(up||down) m_Highlight=(m_Highlight+int(down)-int(up)+count)%count;
            if(begin||end) m_Highlight=end?count-1:0;
        }
        const bool escape=ImGui::IsKeyPressed(ImGuiKey_Escape,false);
        const bool enter=ImGui::IsKeyPressed(ImGuiKey_Enter,false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter,false);
        int chosen=enter && count && !escape?m_Highlight:-1;
        bool alternate=io.KeyCtrl;
        const auto& assets=context.GetAssetBrowserModel().GetEntries();
        auto* thumbs=context.GetProjectBrowser().Thumbnails();
        const auto lookup=[&](int n)->const Match& { return m_Matches[m_Visible[n]]; };
        if(ImGui::BeginChild("Results",{preview?full-253.f:0,body},ImGuiChildFlags_NavFlattened))
        {
            if(reset) ImGui::SetScrollY(0);
            if(!count)
            {
                ImGui::Dummy({0,body*.20f});
                ImGui::Indent(20);
                ImGui::TextUnformatted("No matches");
                ImGui::TextWrapped("Try fewer words or switch categories with Tab.");
                if(editable)
                {
                    ImGui::Spacing();
                    ImGui::TextDisabled("type:mesh      folder:Lighting      material:Bronze");
                }
                ImGui::Unindent(20);
            }
            ImGuiListClipper clip;
            clip.Begin(count,heightRow+5);
            if(count && moved) clip.IncludeItemByIndex(m_Highlight);
            while(clip.Step())
                for(int i=clip.DisplayStart;i<clip.DisplayEnd;++i)
                {
                    const auto p=ImGui::GetCursorScreenPos();
                    const auto& row=lookup(i);
                    const auto tint=Color(row.kind);
                    const float w=ImGui::GetContentRegionAvail().x;
                    ImGui::PushID(i);
                    if(ImGui::InvisibleButton("##hit",{w,heightRow})) chosen=i;
                    const bool hover=ImGui::IsItemHovered();
                    if(!moved && !reset && hover && (io.MouseDelta.x || io.MouseDelta.y)) m_Highlight=i;
                    const bool active=i==m_Highlight;
                    if(active && moved)
                    {
                        const auto min=ImGui::GetWindowPos().y,max=min+ImGui::GetWindowHeight();
                        if(p.y<min || p.y+heightRow>max) ImGui::SetScrollHereY(.5f);
                    }
                    auto& d=*ImGui::GetWindowDrawList();
                    if(active || hover) d.AddRectFilled(p,{p.x+w,p.y+heightRow},active?Selection:Layer,5);
                    const bool art=row.kind==Scope::Assets && thumbs &&
                        thumbs->Draw(assets[row.index],{p.x+5,p.y+3},{heightRow-6,heightRow-6});
                    if(row.kind==Scope::Commands && row.label.starts_with("Place "))
                        ModelIcon(d,std::string_view(row.label).substr(6),{p.x+22,p.y+heightRow*.5f},27);
                    else if(!art) Icon(d,row.icon,{p.x+21,p.y+heightRow*.5f},20,active?Ink:tint);
                    const float left=heightRow<40?40.f:51.f;
                    const bool sub=heightRow>=40 && row.kind!=Scope::Commands;
                    const auto* tag=row.kind==Scope::Commands?row.detail.c_str():row.kind==Scope::Actors?"Actor":row.type.c_str();
                    const auto reserve=*tag?ImGui::CalcTextSize(tag).x+24:0;
                    Text(d,{p.x+left,p.y+(sub?3:heightRow*.5f-9)},17,Ink,row.label.c_str(),true,w-left-reserve-16);
                    if(sub) Text(d,{p.x+left,p.y+23},14,active?Ink:Muted,row.detail.c_str(),false,w-left-12);
                    if(*tag)
                    {
                        if(row.kind==Scope::Commands) Keycap(d,{p.x+w-reserve,p.y+heightRow*.5f-10},tag,reserve-8,active?Deep:Layer);
                        else Text(d,{p.x+w-reserve+8,p.y+(sub?4:9)},14,active?Ink:tint,tag);
                    }
                    if(row.recent && !m_Query[0])
                        Icon(d,Glyph::Clock,{p.x+w-reserve-12,p.y+heightRow*.5f},13,Muted);
                    if(active) ImGuiTrace::TraceLastItem("Quick find",Titles[int(row.kind)],row.label);
                    ImGui::PopID();
                }
        }
        ImGui::EndChild();
        const auto* current=count?&lookup(m_Highlight):nullptr;
        const auto kind=current?current->kind:m_Mode;
        const auto* verb=kind==Scope::Commands?"Run":kind==Scope::Actors?"Frame":"Open";
        const auto* other=kind==Scope::Actors?"Select":"Browse";
        if(preview && current)
        {
            const auto& row=*current;
            ImGui::SameLine();
            ImGui::PushStyleColor(ImGuiCol_ChildBg,Strip);
            ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding,6);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{12,12});
            if(ImGui::BeginChild("Preview",{0,body},ImGuiChildFlags_AlwaysUseWindowPadding,ImGuiWindowFlags_NoScrollbar))
            {
                const auto p=ImGui::GetCursorScreenPos();
                const float w=ImGui::GetContentRegionAvail().x;
                auto& d=*ImGui::GetWindowDrawList();
                const auto tint=Color(kind);
                const auto* actor=row.actor.IsValid()?context.GetWorld().GetSceneObjectRegistry().ResolveActor(row.actor).m_Actor:nullptr;
                const EditorAssetEntry* image=kind==Scope::Assets?&assets[row.index]:nullptr;
                if(m_LastInspected!=m_Highlight)
                {
                    m_LastInspected=m_Highlight;
                    m_ThumbnailIndex.reset();
                    if(actor)
                        if(const auto* mesh=actor->GetComponent<Scene::StaticMeshComponent>())
                        {
                            const auto& ref=mesh->GetStaticMeshReference();
                            if(ref.IsValid())
                            {
                                const auto path=ref.GetAssetPath().ToString();
                                const auto match=std::ranges::find(assets,path,&EditorAssetEntry::m_AssetPathText);
                                if(match!=assets.end()) m_ThumbnailIndex=std::size_t(match-assets.begin());
                            }
                        }
                }
                if(m_ThumbnailIndex) image=&assets[*m_ThumbnailIndex];
                const float side=std::min(148.f,body-180);
                d.AddRectFilled(p,{p.x+w,p.y+side},Canvas,5);
                if(!image || !thumbs || !thumbs->Draw(*image,{p.x+(w-side)*.5f,p.y},{side,side}))
                {
                    const ImVec2 mid{p.x+w*.5f,p.y+side*.5f};
                    d.AddCircleFilled(mid,42,Field,48);
                    d.AddCircle(mid,42,Border,48);
                    if(kind==Scope::Commands && row.label.starts_with("Place "))
                        ModelIcon(d,std::string_view(row.label).substr(6),mid,49);
                    else Icon(d,row.icon,mid,43,tint);
                }
                ImGui::Dummy({w,side});
                const auto t=ImGui::GetCursorScreenPos();
                Text(d,{t.x,t.y+4},18,Ink,row.label.c_str(),true,w);
                Text(d,{t.x,t.y+26},15,tint,row.type.c_str(),true,w);
                ImGui::Dummy({w,47});
                if(actor)
                {
                    const auto xyz=actor->GetActorLocation();
                    const auto parts=actor->GetComponentCount();
                    ImGui::TextDisabled("%zu %s",parts,parts==1?"component":"components");
                    ImGui::TextDisabled("X %.2f   Y %.2f   Z %.2f",xyz.X(),xyz.Y(),xyz.Z());
                }
                else if(kind==Scope::Assets)
                {
                    const auto& item=assets[row.index];
                    const auto dependencies=item.m_Data.m_Dependencies.size();
                    ImGui::TextDisabled("%zu %s",dependencies,dependencies==1?"dependency":"dependencies");
                    ImGui::TextDisabled("%s",item.m_bHasWarning?"Check diagnostics":item.m_bLoaded?"Loaded":"On disk");
                }
                else if(row.detail.empty()) ImGui::TextDisabled("No shortcut assigned");
                else ImGui::TextDisabled("Shortcut    %s",row.detail.c_str());
                ImGui::SetCursorPosY(std::max(ImGui::GetCursorPosY(),body-47));
                const auto button=kind==Scope::Commands?w:std::floor((w-6)*.5f);
                if(Action("accept",kind==Scope::Commands?Glyph::Bolt:kind==Scope::Actors?Glyph::Focus:Glyph::Next,
                    verb,"Enter",Ink,Fill::Primary,button))
                {
                    chosen=m_Highlight;
                    alternate=false;
                }
                if(kind!=Scope::Commands)
                {
                    ImGui::SameLine();
                    if(Action("alternate",kind==Scope::Actors?Glyph::Select:Glyph::FolderOpen,
                        other,"Ctrl+Enter",Ink,Fill::Raised,button))
                    {
                        chosen=m_Highlight;
                        alternate=true;
                    }
                }
            }
            ImGui::EndChild();
            ImGui::PopStyleVar(2);
            ImGui::PopStyleColor();
        }
        ImGui::Separator();
        const auto bar=ImGui::GetCursorScreenPos();
        auto& draw=*ImGui::GetWindowDrawList();
        const auto matches=(count?std::to_string(m_Highlight+1)+" / ":"")+std::to_string(count);
        Text(draw,{bar.x+3,bar.y+3},15,Muted,matches.c_str());
        const std::string hint=!count?"Tab    Switch      Esc    Close":compact?"Tab    Switch      Enter    Choose":
            std::string("Tab    Switch      Page Up / Down    Move      Enter    ")+verb+
            (kind==Scope::Commands?"":std::string("      Ctrl+Enter    ")+other);
        const float left=std::max(90.f,full-ImGui::CalcTextSize(hint.c_str()).x-8);
        Text(draw,{bar.x+left,bar.y+3},15,Muted,hint.c_str(),false,full-left);
        ImGui::Dummy({full,20});
        ImGui::PopStyleVar();
        if(escape || chosen>=0) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        if(escape || chosen<0) return;
        const auto& row=lookup(chosen);
        auto recent=Identity(row);
        std::erase(m_Recent,recent);
        m_Recent.insert(m_Recent.begin(),std::move(recent));
        if(m_Recent.size()>10) m_Recent.pop_back();
        if(row.kind==Scope::Commands)
        {
            if(row.index<commands.size() && commands[row.index].available && commands[row.index].label==row.label)
                commands[row.index].execute();
        }
        else if(editable && row.kind==Scope::Actors)
        {
            const auto selected=context.GetDocument().SelectActor(row.actor);
            if(selected)
            {
                context.SceneView().m_Hidden.erase(row.actor);
                dialogs.m_FocusActor=!alternate;
            }
            dialogs.Report(selected);
        }
        else if(editable && row.kind==Scope::Assets)
        {
            const auto& entry=assets[row.index];
            if(alternate) dialogs.RevealAsset(entry.m_AssetPathText);
            else if(entry.m_Type==AssetType::Scene) dialogs.Report(context.GetDocument().OpenTab(entry.m_Path));
            else if(entry.m_Type==AssetType::Material || entry.m_Type==AssetType::Texture || entry.m_Type==AssetType::StaticMesh)
                context.AssetViewer().Request(entry.m_AssetPathText);
            else dialogs.RevealAsset(entry.m_AssetPathText);
        }
    }
}
#endif
