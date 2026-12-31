#include "EditorImGuiPanels.h"

#include "DebugUIPanel.h"
#include "EditorContext.h"
#include "EditorImGuiTrace.h"
#include "EditorSceneDialogs.h"
#include "EditorSceneModel.h"
#include "EditorOutlinerTree.h"
#include "EditorContentQuery.h"
#include "SpotLightComponent.h"
#include "SceneComponent.h"
#include "EditorPlacement.h"
#include "EditorUI.h"
#include "EditorActorStyle.h"
#include "CameraComponent.h"
#include "DirectionalLightComponent.h"
#include "PointLightComponent.h"
#include "SkyLightComponent.h"
#include "StaticMeshComponent.h"
#include "StaticMeshAsset.h"
#include "BoxColliderComponent.h"
#include "RigidBodyComponent.h"
#include "Actor.h"
#include <algorithm>
#include <utility>
#include "SceneReflection.h"

#include <memory>
#include <string>
#include <string_view>
#include <unordered_set>
#include <unordered_map>
#include <map>
#include <cstring>

#if defined(_WIN32)
#include <imgui.h>
#include <imgui_internal.h>
#include <array>
#endif

namespace Ant::Editor
{
    namespace
    {
#if defined(_WIN32)
        using UI::ActorStyle;
        using UI::StyleOf;

        void DrawComponent(const Ant::Scene::ActorComponent& component, const Ant::Scene::SceneComponent* root)
        {
            const auto* node = Ant::Scene::TryGetSceneComponent(component);
            const bool hasChildren = node != nullptr && node->GetAttachChildCount() > 0;
            const std::string type = Ant::Scene::GetComponentReflectionTypeName(component);
            const std::string id = component.GetSceneObjectId().ToString();
            ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_SpanAvailWidth;
            if (!hasChildren) flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
            const bool open = ImGui::TreeNodeEx(id.c_str(), flags, "%s%s",
                type.empty() ? "Unregistered component" : type.c_str(), node != nullptr && node == root ? " (root)" : "");
            ImGuiTrace::TraceLastItem("Scene Hierarchy", "ComponentText", type);
            if (open && hasChildren)
            {
                for (std::size_t i = 0; i < node->GetAttachChildCount(); ++i)
                {
                    if (const auto* child = node->GetAttachChild(i)) DrawComponent(*child, root);
                }
                ImGui::TreePop();
            }
        }
#endif
        class SceneHierarchyPanel final : public Ant::DebugUI::IDebugUIPanel
        {
        public:
            SceneHierarchyPanel(EditorContext& context, EditorSceneDialogs& dialogs)
                : m_Context(context)
                , m_Dialogs(dialogs)
            {
            }

            std::string_view GetName() const noexcept override
            {
                return "Scene Hierarchy";
            }

            void Draw(const Ant::DebugUI::DebugUIFrameContext& context) override
            {
                (void)context;
#if defined(_WIN32)
                if(m_Dialogs.m_FocusActorSearch || m_Dialogs.m_RequestFolder || m_Dialogs.m_RenameSelected)
                    m_Dialogs.m_LightingPanel=false;
                if(m_Dialogs.m_LightingPanel)
                {
                    DrawLightingMixer(m_Context,m_Dialogs);
                    return;
                }
                if (ImGui::Begin("Scene Hierarchy"))
                {
                    EditorSceneDocument& doc = m_Context.GetDocument();
                    const auto file=doc.GetPath().stem().u8string();
                    const auto* title=file.empty()?"Untitled":reinterpret_cast<const char*>(file.c_str());
                    UI::PaneHeading(UI::Glyph::Outliner,"Outliner",title);
                    ImGui::BeginDisabled(m_Dialogs.IsBusy() || m_Context.IsPlaying() || doc.IsTransactionActive());
                    using namespace UI;
                    const auto selected=doc.GetSelectedActorId();
                    using Id=Ant::Scene::SceneObjectId;
                    const float w=ImGui::GetContentRegionAvail().x;
                    const bool wide=w>270.f;
                    if(!m_Dialogs.m_ActorFilter.empty())
                    {
                        const auto query=std::exchange(m_Dialogs.m_ActorFilter,{});
                        if(query.size()<m_Search.size())
                            std::memcpy(m_Search.data(),query.c_str(),query.size()+1);
                    }
                    Search("actors",m_Search.data(),m_Search.size(),"Search actors",w-(wide?143:72),
                        std::exchange(m_Dialogs.m_FocusActorSearch,false));
                    const bool acceptFilter=(ImGui::IsItemActive() || ImGui::IsItemDeactivated()) &&
                        ImGui::IsKeyPressed(ImGuiKey_Enter,false);
                    if(ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
                        ImGui::SetTooltip("Search name, type or folder\n"
                            "type:light  folder:Environment  -name:Fill\n"
                            "mesh:Cargo  material:Bronze  component:RigidBody\n"
                            "selected:yes  locked:no  hidden:no\n"
                            "Enter  Select first    Ctrl+Enter  Select results");
                    ImGui::SameLine();
                    if(Action("filter",Glyph::Filter,nullptr,"Filter actors",Caption,m_Type||m_StateFilter ? Fill::Active : Fill::Raised,27,false,25))
                        ImGui::OpenPopup("Types");
                    if(ImGui::BeginPopup("Types"))
                    {
                        if(ImGui::MenuItem("Clear filters",nullptr,false,m_Type || m_StateFilter || m_Search[0]))
                        {
                            m_Type=m_StateFilter=0;m_Search.fill(0);m_Tree.dirty=true;
                        }
                        ImGui::SeparatorText("Actor type");
                        constexpr const char* types[]={"All actors","Cameras","Lights","Meshes & bodies","Other"};
                        for (int i=0;i<5;++i)
                            if (ImGui::MenuItem(types[i],nullptr,m_Type==i)) {m_Type=i; m_Tree.dirty=true;}
                        ImGui::Separator();
                        ImGui::SeparatorText("Visibility and selection");
                        constexpr const char* states[]={"Any state","Selected only","Hidden only","Locked only"};
                        for(int i=0;i<4;++i)
                            if(ImGui::MenuItem(states[i],nullptr,m_StateFilter==i))
                            {
                                m_StateFilter=i;
                                m_Tree.dirty=true;
                            }
                        if(ImGui::MenuItem("Saved selections...","Ctrl+Shift+G")) m_EditSet=true;
                        if(ImGui::MenuItem("Show all actors","Ctrl+H")) m_Context.SceneView().RevealAll();
                        ImGui::SeparatorText("Folders");
                        if (ImGui::MenuItem("Expand all folders"))
                        {
                            m_Tree.collapsed.clear(); m_Tree.dirty=true;
                            RememberFolders();
                        }
                        if (ImGui::MenuItem("Collapse all folders"))
                        {
                            for (const auto& [path,group]:m_Tree.groups)
                                if (!path.empty()) m_Tree.collapsed.insert(path);
                            m_Tree.dirty=true;
                            RememberFolders();
                        }
                        if (ImGui::MenuItem("Original scene order",nullptr,m_Tree.sort==Tree::Sort::Authored))
                        {
                            m_Tree.sort=Tree::Sort::Authored; m_Tree.dirty=true;
                        }
                        ImGui::EndPopup();
                    }
                    ImGui::SameLine();
                    if(Action("folder",Glyph::Folder,nullptr,"Create a folder   Ctrl+G groups selected actors",Amber,Fill::Raised,27,false,25))
                        RequestFolder({},"");
                    if(wide)
                    {
                        ImGui::SameLine();
                        if(Tool("new",Glyph::Plus,nullptr,"Create actor",Fill::Quiet,27,24))
                            m_Dialogs.Report(doc.CreateActor("Actor"));
                        ImGui::SameLine();
                        const bool any=!m_Dialogs.Selections().empty();
                        if(Action("sets",any?Glyph::BookmarkFilled:Glyph::Bookmark,nullptr,"Selection sets   Ctrl+Shift+G",
                            any?Amber:Muted,Fill::Quiet,27,false,25)) m_EditSet=true;
                    }
                    if(!ImGui::GetIO().WantTextInput && !ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup) &&
                        ImGui::Shortcut(ImGuiMod_Ctrl|ImGuiMod_Shift|ImGuiKey_G,ImGuiInputFlags_RouteGlobal))
                        m_EditSet=true;
                    SelectionMenu();
                    if(std::exchange(m_Dialogs.m_RequestFolder,false) && selected.IsValid() && m_Context.CanEditSelection())
                        RequestFolder(doc.GetSelectedActorIds(),"");
                    const auto& world=m_Context.GetWorld();
                    if (m_Scene!=doc.GetSceneId() || m_Revision!=world.GetMutationRevision() ||
                        m_FolderRevision!=doc.GetFolderRevision() || m_Model.GetRows().size()!=world.GetActorCount())
                    {
                        const bool changedScene=m_Scene!=doc.GetSceneId();
                        if(changedScene)
                        {
                            m_Expanded.clear();m_Anchor={};m_Tree.Reset();
                            m_LastPrimary={};
                            m_PendingFolder.clear();m_ShowFolder=false;
                            m_FolderSource.clear();
                        }
                        m_Scene=doc.GetSceneId();
                        m_Revision=world.GetMutationRevision();
                        m_FolderRevision=doc.GetFolderRevision();
                        m_Model.Refresh(world);
                        m_Styles.clear();
                        m_Ids.clear();
                        for(const auto& row:m_Model.GetRows())
                        {
                            const auto* actor=world.ResolveActor(row.m_Handle);
                            auto style=actor ? StyleOf(*actor) : ActorStyle{};
                            if(actor && style.filter==3)
                            {
                                const auto* mesh=actor->GetComponent<Ant::Scene::StaticMeshComponent>();
                                if(mesh)
                                {
                                    auto asset=m_Context.GetAssetManager().ResolveStaticMesh(mesh->GetLoadedStaticMeshHandle());
                                    if(asset && asset->GetSkeleton()) style={Glyph::Person,Lime,"Skinned",3};
                                }
                            }
                            m_Styles.push_back(style);
                            m_Ids.push_back(actor ? actor->GetSceneObjectId() : Id{});
                        }
                        m_Tree.Refresh(doc,m_Ids);
                        m_SelectionRevision=0;
                        if(changedScene)
                        {
                            const auto& remembered=m_Dialogs.m_FoldedByLevel;
                            if(const auto it=remembered.find(m_Scene.ToString());it!=remembered.end())
                            {
                                for(const auto& path:it->second)
                                    if(m_Tree.groups.contains(path)) m_Tree.collapsed.insert(path);
                            }
                            else
                                for(const auto& [path,group]:m_Tree.groups)
                                    if(group.descendants.size()>5) m_Tree.collapsed.insert(path);
                        }
                    }
                    if (m_SelectionRevision!=m_Context.GetSelection().Revision())
                    {
                        m_SelectionRevision=m_Context.GetSelection().Revision();
                        if(m_StateFilter==1 || m_Search[0]) m_Tree.dirty=true;
                        m_CurrentSelection=doc.GetSelectedActorIds();
                        m_Membership.clear();
                        m_Membership.insert(m_CurrentSelection.begin(),m_CurrentSelection.end());
                    }
                    const auto& ids=m_CurrentSelection;
                    const auto& selectedIds=m_Membership;
                    auto& state=m_Context.SceneView();
                    if (m_Tree.query!=m_Search.data())
                    {
                        m_Tree.query=m_Search.data();
                        m_Query=EditorContentQuery(m_Tree.query,EditorContentQuery::Scope::Actors);
                        m_Tree.dirty=true;
                    }
                    if (selected!=m_LastPrimary) m_Tree.Reveal(selected);
                    bool duplicate=false,erase=false;
                    std::optional<std::string> move;
                    std::optional<std::pair<std::string,std::string>> branch;
                    std::optional<std::string> dissolve;
                    std::optional<std::pair<std::string,std::uint32_t>> tint;
                    auto drop=[&](const std::string& key){
                        if(ImGui::BeginDragDropTarget())
                        {
                            if (const auto* payload=ImGui::AcceptDragDropPayload("ANT_OUTLINER"))
                                if(payload->IsDelivery()) move=key;
                            if (const auto* payload=ImGui::AcceptDragDropPayload("ANT_FOLDER"))
                            {
                                if(payload->IsDelivery() && payload->DataSize>0)
                                {
                                    const std::string source(static_cast<const char*>(payload->Data),
                                        static_cast<std::size_t>(payload->DataSize));
                                    branch.emplace(source,Tree::Join(key,Tree::Label(source)));
                                }
                            }
                            ImGui::EndDragDropTarget();
                        }
                    };

                    // The root also accepts drops, even when the list is scrolled.
                    const float typeWidth=w>284?92.f:0.f;
                    const auto heading=[&](const char* key,const char* label,float space,Tree::Sort sort){
                        const auto p=ImGui::GetCursorScreenPos();
                        if(ImGui::InvisibleButton(key,{space,23}))
                        {
                            if (m_Tree.sort==sort) m_Tree.descending=!m_Tree.descending;
                            else {m_Tree.sort=sort;m_Tree.descending=false;}
                            m_Tree.dirty=true;
                        }
                        auto& d=*ImGui::GetWindowDrawList();
                        d.AddRectFilled(p,{p.x+space,p.y+23},ImGui::IsItemHovered()?Hover:Layer,2);
                        Text(d,{p.x+8,p.y+3},16,m_Tree.sort==sort?Blue:Muted,label,true);
                        if (m_Tree.sort==sort)
                        {
                            const float y=m_Tree.descending ? 2.f:-2.f;
                            d.AddTriangleFilled({p.x+space-18,p.y+12-y},{p.x+space-11,p.y+12-y},
                                {p.x+space-14.5f,p.y+12+y},Blue);
                        }
                        drop("");
                        ImGui::SetItemTooltip("Sort by %s. Drop here to move to the level root.",label);
                    };
                    const bool shallow=ImGui::GetWindowHeight()<258.f;
                    if (w>148 && !shallow)
                    {
                        heading("Sort actors","Actor",w-typeWidth,Tree::Sort::Label);
                        if (typeWidth>0)
                        {
                            ImGui::SameLine(0,1);
                            heading("Sort type","Type",typeWidth-1,Tree::Sort::Type);
                        }
                    }
                    const bool visibility=m_Query.NeedsVisibility();
                    if((m_StateFilter==2 || visibility) && state.m_Hidden!=m_FilterHidden)
                    {
                        m_FilterHidden=state.m_Hidden;
                        m_Tree.dirty=true;
                    }
                    if((m_StateFilter==3 || visibility) && state.m_Locked!=m_FilterLocked)
                    {
                        m_FilterLocked=state.m_Locked;
                        m_Tree.dirty=true;
                    }
                    const bool filtering=m_Type || m_Search[0] || m_StateFilter;
                    if (m_Tree.dirty)
                    {
                        auto match=[&](std::size_t n,const auto& path){
                            const auto& style=m_Styles[n];
                            if(m_Type && style.filter!=m_Type) return false;
                            const auto id=m_Ids[n];
                            const bool chosen=selectedIds.contains(id);
                            const bool hidden=state.m_Hidden.contains(id);
                            const bool locked=state.m_Locked.contains(id);
                            if((m_StateFilter==1 && !chosen) || (m_StateFilter==2 && !hidden) ||
                               (m_StateFilter==3 && !locked)) return false;
                            if(!m_Search[0]) return true;
                            const auto& row=m_Model.GetRows()[n];
                            const auto identity=m_Query.NeedsIdentity()?id.ToString():std::string{};
                            return m_Query.MatchesActor({row.m_DisplayLabel,style.type,path,identity,{},{},{},
                                style.filter==3,style.filter==2,chosen,hidden,locked},
                                m_Query.NeedsComponents()?world.ResolveActor(row.m_Handle):nullptr,m_Context.GetAssetManager());
                        };
                        auto less=[&](std::size_t a,std::size_t b){
                            if (m_Tree.sort==Tree::Sort::Type)
                                if (const int byType=ImStricmp(m_Styles[a].type,m_Styles[b].type)) return byType<0;
                            const int byName=ImStricmp(m_Model.GetRows()[a].m_DisplayLabel.c_str(),
                                                      m_Model.GetRows()[b].m_DisplayLabel.c_str());
                            return byName ? byName<0 : a<b;
                        };
                        m_Tree.Rebuild(filtering,match,less);
                    }
                    auto& m_Order=m_Tree.order;
                    if(acceptFilter && !m_Order.empty())
                    {
                        if(ImGui::GetIO().KeyCtrl)
                        {
                            std::vector<Ant::Scene::ActorHandle> extra;
                            const auto& registry=world.GetSceneObjectRegistry();
                            for(auto id:m_Order)
                                if(auto hit=registry.ResolveActor(id);hit.IsResolved()) extra.push_back(hit.m_Actor->GetHandle());
                            if(!extra.empty())
                            {
                                const auto primary=extra.front();
                                extra.erase(extra.begin());
                                m_Context.GetSelection().SetSelectedActors(primary,std::move(extra));
                            }
                        }
                        else m_Dialogs.Report(doc.SelectActor(m_Order.front()));
                    }
                    ImGui::BeginChild("Actors",{0,shallow?0.f:-27.f});
                    if(filtering && m_Order.empty())
                    {
                        ImGui::Spacing();
                        ImGui::TextDisabled("No actors match");
                        if(Action("clear-search",Glyph::Close,"Clear filters",nullptr,Muted,Fill::Raised,119,false,24))
                        {
                            m_Type=m_StateFilter=0; m_Search.fill(0);m_Tree.dirty=true;
                        }
                    }
                    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,ImVec2(4,1));
                    const auto width=ImGui::GetContentRegionAvail().x;
                    auto& draw=*ImGui::GetWindowDrawList();
                    const auto indentFor=[&](int depth) {
                        return std::min(14.f*depth,std::max(0.f,width-168.f));
                    };
                    auto selectRange=[&](Id id){
                        auto a=std::ranges::find(m_Order,m_Anchor),b=std::ranges::find(m_Order,id);
                        if(a==m_Order.end() || b==m_Order.end()) {m_Dialogs.Report(doc.SelectActor(id)); return;}
                        if(a>b) std::swap(a,b);
                        std::vector<Ant::Scene::ActorHandle> others;
                        const auto& registry=world.GetSceneObjectRegistry();
                        for(;a<=b;++a)
                            if(*a!=id)
                                if(auto row=registry.ResolveActor(*a);row.IsResolved()) others.push_back(row.m_Actor->GetHandle());
                        const auto main=registry.ResolveActor(id);
                        if(main.IsResolved()) m_Context.GetSelection().SetSelectedActors(main.m_Actor->GetHandle(),std::move(others));
                    };
                    auto actorRow=[&](std::size_t n, int depth) {
                        const auto& row=m_Model.GetRows()[n];
                        const auto* actor=world.ResolveActor(row.m_Handle);
                        if(!actor) return;
                        const auto id=actor->GetSceneObjectId();
                        const bool chosen=selectedIds.contains(id);
                        const bool hidden=state.m_Hidden.contains(id);
                        const bool locked=state.m_Locked.contains(id);
                        ImGui::PushID(id.ToString().c_str());
                        const auto pos=ImGui::GetCursorScreenPos();
                        const float indent=indentFor(depth);
                        if(depth) draw.AddLine({pos.x+13+indent,pos.y},{pos.x+13+indent,pos.y+25},Border);
                        const float w=std::max(50.f,width);
                        const bool over=ImGui::IsMouseHoveringRect(pos,{pos.x+w,pos.y+24});
                        if(chosen||over)
                            draw.AddRectFilled(pos,{pos.x+w,pos.y+24},chosen?Selection:Hover,3);
                        if (id==selected) draw.AddRectFilled(pos,{pos.x+3,pos.y+24},PrimaryText,1);
                        if(depth && !chosen)
                        {
                            const float x=pos.x+13+indent;
                            draw.AddLine({x,pos.y+12},{x+8,pos.y+12},Border);
                        }
                        const auto textColor=hidden?Muted:Ink;
                        if(ImGui::InvisibleButton("eye",{23,24}))
                        {
                            if(hidden) state.m_Hidden.erase(id);
                            else state.m_Hidden.insert(id);
                        }
                        Icon(draw,hidden?Glyph::EyeOff:Glyph::Eye,{pos.x+11,pos.y+12},14,
                            chosen||over?Ink:hidden?Amber:IM_COL32(131,136,146,255));
                        ImGui::SetItemTooltip("%s in this viewport",hidden?"Show":"Hide");
                        ImGui::SameLine(0,1+indent);
                        const auto a=ImGui::GetCursorScreenPos();
                        const float body=std::max(18.f,w-49.f-indent);
                        const bool action=ImGui::InvisibleButton("row",{body,24},ImGuiButtonFlags_EnableNav);
                        const bool hover=ImGui::IsItemHovered();
                        bool expanded=m_Expanded.contains(id);
                        if(hover && ImGui::IsMouseClicked(0))
                        {
                            if(ImGui::GetMousePos().x-a.x<17 && row.m_ComponentCount)
                            {
                                if(expanded) m_Expanded.erase(id);
                                else m_Expanded.insert(id);
                            }
                            else
                            {
                                if(ImGui::GetIO().KeyShift) selectRange(id);
                                else
                                {
                                    m_Anchor=id;
                                    if(ImGui::GetIO().KeyCtrl) m_Context.GetSelection().ToggleSelectedActor(row.m_Handle);
                                    else if(!chosen) m_Dialogs.Report(doc.SelectActor(id));
                                }
                                if(ImGui::IsMouseDoubleClicked(0)) m_Dialogs.m_FocusActor=true;
                            }
                        }
                        if(action && chosen && ids.size()>1 && !ImGui::GetIO().KeyMods &&
                           !ImGui::IsMouseDragPastThreshold(0) && ImGui::GetMousePos().x>=a.x+17)
                            m_Dialogs.Report(doc.SelectActor(id));
                        if(!locked && ImGui::BeginDragDropSource())
                        {
                            const auto key=id.ToString();
                            ImGui::SetDragDropPayload("ANT_OUTLINER",key.c_str(),key.size()+1);
                            ImGui::Text("Move %zu actors",doc.GetSelectedActorIds().size());
                            ImGui::EndDragDropSource();
                        }
                        if(id==selected && selected!=m_LastPrimary && !ImGui::IsItemVisible()) ImGui::SetScrollHereY(.5f);
                        if(ImGui::IsItemVisible())
                        {
                            const auto style=m_Styles[n];
                            if(row.m_ComponentCount)
                                Icon(draw,expanded?Glyph::Chevron:Glyph::Next,{a.x+8,a.y+12},13,chosen?Ink:Muted);
                            Icon(draw,style.glyph,{a.x+26,a.y+12},16,chosen?Ink:style.tint);
                            const bool types=typeWidth>0 && body>177;
                            const float column=pos.x+w-(locked||over?96.f:84.f);
                            const float nameSpace=(types?column:a.x+body)-a.x-48;
                            Text(draw,{a.x+42,a.y+3},17,textColor,row.m_DisplayLabel.c_str(),chosen,std::max(20.f,nameSpace));
                            if(types) Text(draw,{column,a.y+4},15,chosen?Ink:Muted,style.type,false,locked||over?68.f:83.f);
                        }
                        ImGuiTrace::TraceLastItem("Scene Hierarchy","ActorSelectable",row.m_DisplayLabel);
                        if(ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
                            ImGui::SetTooltip("%s   /   %s\n%zu components",row.m_DisplayLabel.c_str(),m_Styles[n].type,row.m_ComponentCount);
                        if(ImGui::BeginPopupContextItem("Actions"))
                        {
                            if(!chosen) m_Dialogs.Report(doc.SelectActor(id));
                            const auto targets=doc.GetSelectedActorIds();
                            const bool editable=m_Context.CanEditSelection();
                            if(ImGui::MenuItem("Frame selection","F")) m_Dialogs.m_FocusActor=true;
                            if(ImGui::MenuItem("Save selection...","Ctrl+Shift+G")) m_EditSet=true;
                            if(ImGui::MenuItem("Rename","F2",false,editable && targets.size()==1)) m_Dialogs.m_RenameSelected=true;
                            if(actor->GetComponent<Ant::Scene::StaticMeshComponent>() && ImGui::MenuItem("Select same mesh"))
                                m_Dialogs.Report(SelectEditableActors(m_Context,SelectionRule::SameMesh));
                            if(ImGui::MenuItem("Select same type"))
                            {
                                std::vector<Ant::Scene::ActorHandle> additional;
                                for(std::size_t k=0;k<m_Styles.size();++k)
                                    if(k!=n && m_Styles[k].glyph==m_Styles[n].glyph)
                                        additional.push_back(m_Model.GetRows()[k].m_Handle);
                                m_Context.GetSelection().SetSelectedActors(row.m_Handle,std::move(additional));
                            }
                            if(ImGui::BeginMenu("Move to folder",editable))
                            {
                                if(ImGui::MenuItem("New folder...")) RequestFolder(targets,"");
                                if(ImGui::MenuItem("Level root")) move="";
                                ImGui::Separator();
                                for(const auto& [name,items]:m_Tree.groups)
                                    if(!name.empty() && ImGui::MenuItem(name.c_str())) move=name;
                                ImGui::EndMenu();
                            }
                            ImGui::Separator();
                            if(ImGui::MenuItem(hidden?"Show selection":"Hide selection"))
                                for(const auto key:targets)
                                    if(hidden) state.m_Hidden.erase(key); else state.m_Hidden.insert(key);
                            if(ImGui::MenuItem(state.Isolated()?"Restore visibility":"Isolate selection","Shift+H"))
                                m_Dialogs.Report(m_Context.ToggleIsolation());
                            if(ImGui::MenuItem("Show all","Ctrl+H")) state.RevealAll();
                            ImGui::Separator();
                            if(ImGui::MenuItem("Duplicate","Ctrl+D",false,editable)) duplicate=true;
                            if(ImGui::MenuItem("Delete selection","Del",false,editable)) erase=true;
                            ImGui::EndPopup();
                        }
                        ImGui::SameLine(0,1);
                        if(ImGui::InvisibleButton("lock",{22,24}))
                        {
                            if(locked) state.m_Locked.erase(id);
                            else state.m_Locked.insert(id);
                        }
                        if(locked||over) Icon(draw,locked?Glyph::Lock:Glyph::Unlock,{pos.x+w-13,pos.y+12},15,locked?Amber:Muted);
                        ImGui::SetItemTooltip("%s actor editing",locked?"Unlock":"Lock");
                        if(expanded)
                        {
                            ImGui::Indent(34+indent);
                            actor->ForEachComponent([actor](const Ant::Scene::ActorComponent& component){
                                const auto* node=Ant::Scene::TryGetSceneComponent(component);
                                if(!node || !node->GetAttachParent()) DrawComponent(component,actor->GetRootComponent());
                            });
                            ImGui::Unindent(34+indent);
                        }
                        ImGui::PopID();
                    };
                    const auto folderRow=[&](const Tree::Group& group,int depth){
                        const auto& name=group.path;
                        const auto& members=group.descendants;
                        ImGui::PushID(name.c_str());
                        const auto p=ImGui::GetCursorScreenPos();
                        const bool folded=m_Tree.collapsed.contains(name) && !filtering;
                        const bool hidden=!members.empty() && !state.m_Hidden.empty() &&
                            std::ranges::all_of(members,[&](auto n){return state.m_Hidden.contains(m_Ids[n]);});
                        const bool over=ImGui::IsMouseHoveringRect(p,{p.x+width,p.y+24});
                        draw.AddRectFilled(p,{p.x+width,p.y+24},over?Hover:Header,2);
                        ImGui::BeginDisabled(members.empty());
                        if(ImGui::InvisibleButton("folder_eye",{23,24}))
                        {
                            for(auto k:members)
                            {
                                if(hidden) state.m_Hidden.erase(m_Ids[k]);
                                else state.m_Hidden.insert(m_Ids[k]);
                            }
                        }
                        if(!members.empty()) Icon(draw,hidden?Glyph::EyeOff:Glyph::Eye,{p.x+11,p.y+12},14,
                                                 hidden?Amber:over?Ink:Muted);
                        ImGui::EndDisabled();
                        ImGui::SameLine(0,1);
                        const float indent=indentFor(depth);
                        const ImVec2 a{p.x+24+indent,p.y};
                        if(ImGui::InvisibleButton("##folder",{std::max(30.f,width-24),24}))
                        {
                            m_Tree.Toggle(name);
                            RememberFolders();
                        }
                        const auto rgb=group.color;
                        const auto color=rgb ? IM_COL32(rgb>>16,(rgb>>8)&255,rgb&255,255) : Amber;
                        Icon(draw,folded?Glyph::Next:Glyph::Chevron,{a.x+8,a.y+12},13,Muted);
                        Icon(draw,folded?Glyph::Folder:Glyph::FolderOpen,{a.x+26,a.y+12},17,color);
                        Text(draw,{a.x+42,a.y+3},17,Ink,group.label.c_str(),true,std::max(17.f,width-indent-117));
                        const auto amount=std::to_string(members.size());
                        const auto badge=std::max(24.f,ImGui::CalcTextSize(amount.c_str()).x+9.f);
                        draw.AddRectFilled({p.x+width-badge-7,p.y+3},{p.x+width-7,p.y+21},Strip,5);
                        Text(draw,{p.x+width-badge-1,p.y+4},15,Caption,amount.c_str(),true,badge-5);
                        ImGui::SetItemTooltip("%s",name.c_str());
                        if(ImGui::BeginDragDropSource())
                        {
                            ImGui::SetDragDropPayload("ANT_FOLDER",name.data(),name.size());
                            ImGui::Text("Move %s   (%zu)",name.c_str(),members.size());
                            ImGui::EndDragDropSource();
                        }
                        drop(name);
                        if(ImGui::BeginPopupContextItem("Folder actions"))
                        {
                            ImGui::TextDisabled("%s",name.c_str());
                            const bool editable=std::ranges::none_of(members,[&](auto n){return state.m_Locked.contains(m_Ids[n]);});
                            if(ImGui::MenuItem("New subfolder...")) RequestFolder({},name+"/");
                            if(ImGui::MenuItem("Rename or move...",nullptr,false,editable)) RequestFolder({},name,true);
                            if(ImGui::BeginMenu("Folder color"))
                            {
                                constexpr std::uint32_t colors[]={0x5aadff,0x47c9b0,0x94cc56,0xffc254,0xf37965,0xb692fe,0xec8ebb};
                                for(auto value:colors)
                                {
                                    ImGui::PushID(static_cast<int>(value));
                                    const auto dot=ImGui::ColorConvertU32ToFloat4(IM_COL32(value>>16,(value>>8)&255,value&255,255));
                                    if(ImGui::ColorButton("Tint",dot,ImGuiColorEditFlags_NoTooltip,{21,21}))
                                    {
                                        tint.emplace(name,value);
                                        ImGui::CloseCurrentPopup();
                                    }
                                    ImGui::PopID();
                                    if(value!=colors[6]) ImGui::SameLine();
                                }
                                if(ImGui::MenuItem("Default color")) tint.emplace(name,0);
                                ImGui::EndMenu();
                            }
                            ImGui::Separator();
                            if(ImGui::MenuItem("Select contents",nullptr,false,!members.empty()))
                            {
                                std::vector<Ant::Scene::ActorHandle> handles;
                                for(auto k:members) handles.push_back(m_Model.GetRows()[k].m_Handle);
                                const auto main=handles.back(); handles.pop_back();
                                m_Context.GetSelection().SetSelectedActors(main,std::move(handles));
                            }
                            if(ImGui::MenuItem(hidden?"Show contents":"Hide contents",nullptr,false,!members.empty()))
                                for(auto k:members)
                                {
                                    if(hidden) state.m_Hidden.erase(m_Ids[k]);
                                    else state.m_Hidden.insert(m_Ids[k]);
                                }
                            if(ImGui::MenuItem(editable?"Lock contents":"Unlock contents",nullptr,false,!members.empty()))
                                for(auto k:members)
                                {
                                    if(editable) state.m_Locked.insert(m_Ids[k]);
                                    else state.m_Locked.erase(m_Ids[k]);
                                }
                            ImGui::Separator();
                            if(ImGui::MenuItem("Remove folder, keep contents",nullptr,false,editable)) dissolve=name;
                            ImGui::EndPopup();
                        }
                        ImGui::PopID();
                    };
                    const auto drawLine=[&](int index){
                        const auto& row=m_Tree.lines[static_cast<std::size_t>(index)];
                        if(row.group) folderRow(*row.group,row.depth);
                        else actorRow(row.actor,row.depth);
                    };
                    const int count=static_cast<int>(m_Tree.lines.size());
                    if(!count) ImGui::TextDisabled(filtering ? "No matching actors" : "This level is empty");
                    else
                    {
                        // Clip uniform runs separately. Expanding one component
                        // hierarchy must not force submission of every scene row.
                        const int focus=selected!=m_LastPrimary?m_Tree.FindRow(selected):-1;
                        const auto run=[&](int begin,int end){
                            if(begin>=end) return;
                            ImGuiListClipper clipper;
                            clipper.Begin(end-begin,25);
                            if(focus>=begin && focus<end) clipper.IncludeItemByIndex(focus-begin);
                            while(clipper.Step())
                                for(int i=clipper.DisplayStart;i<clipper.DisplayEnd;++i) drawLine(i+begin);
                        };
                        int first=0;
                        if(!m_Expanded.empty())
                        {
                            std::vector<int> expanded;
                            expanded.reserve(m_Expanded.size());
                            for(auto id:m_Expanded)
                                if(const auto found=m_Tree.FindRow(id);found>=0) expanded.push_back(found);
                            std::ranges::sort(expanded);
                            for(int index:expanded)
                            {
                                run(first,index);
                                drawLine(index);
                                first=index+1;
                            }
                        }
                        run(first,count);
                    }
                    m_LastPrimary=selected;
                    ImGui::PopStyleVar();
                    ImGui::EndChild();
                    if(!shallow)
                    {
                        const auto countText=std::to_string(filtering?m_Order.size():m_Model.GetRows().size())+
                            (filtering?" matches":" actors");
                        const auto at=ImGui::GetCursorScreenPos();
                        Text(*ImGui::GetWindowDrawList(),{at.x+2,at.y+3},15,Muted,countText.c_str());
                        Text(*ImGui::GetWindowDrawList(),{at.x+101,at.y+3},15,ids.empty()?Muted:PrimaryText,
                            (std::to_string(ids.size())+" selected").c_str(),true);
                        ImGui::SetCursorPosX(ImGui::GetCursorPosX()+std::max(0.f,w-29.f));
                        if(filtering)
                        {
                            if(Tool("clear",Glyph::Close,nullptr,"Clear all filters",Fill::Quiet,27,21))
                            {
                                m_Search.fill(0);
                                m_StateFilter=m_Type=0;
                                m_Tree.dirty=true;
                            }
                        }
                        else if(Tool("all",Glyph::Eye,nullptr,"Reveal all   Ctrl+H",Fill::Quiet,27,21))
                            m_Context.SceneView().RevealAll();
                    }
                    if(branch)
                    {
                        m_Dialogs.Report(doc.MoveFolder(branch->first,branch->second));
                        m_Tree.Expand(branch->second);
                    }
                    if(dissolve) m_Dialogs.Report(doc.DissolveFolder(*dissolve));
                    if(tint) m_Dialogs.Report(doc.SetFolderColor(tint->first,tint->second));
                    if(duplicate) m_Dialogs.Report(doc.DuplicateActors(doc.GetSelectedActorIds()));
                    if(erase) m_Dialogs.Report(doc.DeleteActors(doc.GetSelectedActorIds()));
                    if(move && !m_ShowFolder)
                    {
                        auto moved=m_PendingFolder.empty()?doc.GetSelectedActorIds():std::exchange(m_PendingFolder,{});
                        if(!std::ranges::any_of(moved,[&](Id id){return state.m_Locked.contains(id);}))
                            m_Dialogs.Report(doc.MoveToFolder(moved,*move));
                        m_Tree.Expand(*move);
                    }
                    if(std::exchange(m_ShowFolder,false)) ImGui::OpenPopup("Actor folder");
                    if(ImGui::BeginPopupModal("Actor folder",nullptr,ImGuiWindowFlags_AlwaysAutoResize))
                    {
                        const bool rename=!m_FolderSource.empty();
                        const bool create=!rename && m_PendingFolder.empty();
                        ImGui::TextUnformatted(create ? "Create folder" : rename ? "Rename or move folder" : "Move selection to folder");
                        if(ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
                        ImGui::SetNextItemWidth(340);
                        const bool enter=ImGui::InputTextWithHint("##folder","Folder name",m_Folder.data(),m_Folder.size(),
                            ImGuiInputTextFlags_AutoSelectAll|ImGuiInputTextFlags_EnterReturnsTrue);
                        ImGui::TextDisabled("Use / for levels of nesting, e.g.  Architecture/Doors");
                        ImGui::BeginDisabled(!m_Folder.front());
                        if((ImGui::Button("Apply") || enter) && m_Folder.front())
                        {
                            if(create) m_Dialogs.Report(doc.CreateFolder(m_Folder.data()));
                            else if(rename) m_Dialogs.Report(doc.MoveFolder(m_FolderSource,m_Folder.data()));
                            else m_Dialogs.Report(doc.MoveToFolder(m_PendingFolder,m_Folder.data()));
                            m_Tree.Expand(m_Folder.data());
                            m_PendingFolder.clear();
                            ImGui::CloseCurrentPopup();
                        }
                        ImGui::EndDisabled();
                        ImGui::SameLine();
                        if(ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape))
                        { m_PendingFolder.clear(); ImGui::CloseCurrentPopup(); }
                        ImGui::EndPopup();
                    }
                    ImGui::EndDisabled();
                }
                ImGui::End();
#endif
            }

        private:
            EditorContext& m_Context;
            EditorSceneDialogs& m_Dialogs;
            EditorSceneModel m_Model;
            std::array<char,256> m_Search{};
            int m_Type=0;
#if defined(_WIN32)
            using ObjectId=Ant::Scene::SceneObjectId;
            std::unordered_set<ObjectId> m_Expanded;
            using Tree=EditorOutlinerTree;
            Tree m_Tree;
            std::vector<ObjectId> m_Ids, m_PendingFolder;
            std::string m_FolderSource;
            std::uint64_t m_FolderRevision=0,m_SelectionRevision=0;
            std::vector<ObjectId> m_CurrentSelection;
            std::unordered_set<ObjectId> m_Membership;
            ObjectId m_Anchor;
            bool m_ShowFolder=false;
            std::array<char,257> m_Folder{};
            std::array<char,97> m_SetName{};
            std::string m_SetError;
            bool m_EditSet=false;
            int m_StateFilter=0;
            std::unordered_set<ObjectId> m_FilterHidden,m_FilterLocked;
            EditorContentQuery m_Query{"",EditorContentQuery::Scope::Actors};

            void SelectionMenu()
            {
                using namespace UI;
                using Op=EditorSceneDialogs::SelectionOp;
                if(std::exchange(m_EditSet,false)) ImGui::OpenPopup("Selection sets");
                if(!ImGui::BeginPopup("Selection sets")) return;
                if(ImGui::IsWindowAppearing())
                {
                    m_SetName.fill(0);
                    m_SetError.clear();
                }
                auto& doc=m_Context.GetDocument();
                const auto size=m_Context.GetSelection().Count();
                ImGui::SeparatorText("Selection sets");
                ImGui::SetNextItemWidth(207);
                const auto enter=ImGui::InputTextWithHint("##group","Name this selection",m_SetName.data(),
                    m_SetName.size(),ImGuiInputTextFlags_EnterReturnsTrue);
                ImGui::SameLine();
                ImGui::BeginDisabled(!size || !m_SetName[0]);
                const bool add=Action("save",Glyph::Bookmark,"Save","Save the selected actors",Blue,Fill::Raised,79,false,25);
                ImGui::EndDisabled();
                if((enter || add) && size && m_SetName[0])
                {
                    if(auto status=m_Dialogs.SaveSelection(m_SetName.data());!status) m_SetError=status.GetError();
                    else {m_SetName.fill(0);m_SetError.clear();}
                }
                if(!m_SetError.empty()) ImGui::TextColored({1,.53f,.44f,1},"%s",m_SetError.c_str());
                if(m_Dialogs.Selections().empty())
                    ImGui::TextDisabled("Select actors to reuse them in this level.");
                else
                {
                    ImGui::Spacing();
                    std::string remove,update;
                    for(const auto& [name,members]:m_Dialogs.Selections())
                    {
                        ImGui::PushID(name.c_str());
                        const auto p=ImGui::GetCursorScreenPos();
                        if(ImGui::Selectable("##set",false,0,{253,26}))
                        {
                            const auto& io=ImGui::GetIO();
                            const auto mode=io.KeyCtrl?Op::Subtract:io.KeyShift?Op::Add:Op::Replace;
                            m_Dialogs.Report(m_Dialogs.RecallSelection(name,mode));
                            m_StateFilter=m_Type=0;
                            m_Search.fill(0);
                            m_Tree.dirty=true;
                        }
                        auto& d=*ImGui::GetWindowDrawList();
                        Icon(d,Glyph::BookmarkFilled,{p.x+11,p.y+13},15,Amber);
                        Text(d,{p.x+27,p.y+4},16,Ink,name.c_str(),true,175);
                        Text(d,{p.x+205,p.y+4},16,Muted,std::to_string(members.size()).c_str(),false,47);
                        ImGui::SetItemTooltip("%s\nShift adds to selection    Ctrl subtracts",name.c_str());
                        ImGui::SameLine();
                        if(Tool("actions",Glyph::More,nullptr,"Manage selection",Fill::Quiet,28,25)) ImGui::OpenPopup("Manage");
                        if(ImGui::BeginPopup("Manage"))
                        {
                            if(ImGui::MenuItem("Frame saved actors"))
                            {
                                if(auto status=m_Dialogs.RecallSelection(name,Op::Replace);status) m_Dialogs.m_FocusActor=true;
                                else m_Dialogs.Report(status);
                            }
                            if(ImGui::MenuItem("Replace with current selection",nullptr,false,size!=0)) update=name;
                            if(ImGui::MenuItem("Remove set")) remove=name;
                            ImGui::EndPopup();
                        }
                        ImGui::PopID();
                    }
                    if(!remove.empty()) m_Dialogs.Report(m_Dialogs.DeleteSelection(remove));
                    if(!update.empty()) m_Dialogs.Report(m_Dialogs.SaveSelection(update,true));
                }
                ImGui::Separator();
                ImGui::TextDisabled("%zu selected in this level",doc.GetSelectedActorIds().size());
                ImGui::EndPopup();
            }
            void RememberFolders()
            {
                if(m_Context.GetDocument().GetPath().empty()) return;
                auto& folded=m_Dialogs.m_FoldedByLevel[m_Scene.ToString()];
                folded.clear();
                folded.insert(m_Tree.collapsed.begin(),m_Tree.collapsed.end());
                m_Dialogs.QueueProjectTools();
            }
            void RequestFolder(const std::vector<ObjectId>& ids,const std::string& name,bool rename=false)
            {
                m_FolderSource=rename ? name : "";
                m_PendingFolder=ids;
                m_Folder.fill(0);
                std::memcpy(m_Folder.data(),name.data(),std::min(name.size(),m_Folder.size()-1));
                m_ShowFolder=true;
            }
            Ant::Guid m_Scene;
            std::uint64_t m_Revision=0;
            std::vector<ActorStyle> m_Styles;
#endif
            Ant::Scene::SceneObjectId m_LastPrimary;
        };
    }

    Ant::UniquePtr<Ant::DebugUI::IDebugUIPanel> CreateSceneHierarchyPanel(EditorContext& context, EditorSceneDialogs& dialogs)
    {
        return Ant::MakeUnique<SceneHierarchyPanel>(context, dialogs);
    }
}
