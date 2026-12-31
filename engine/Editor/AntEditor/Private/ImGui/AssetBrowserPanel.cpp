#include "EditorImGuiPanels.h"

#include "Actor.h"
#include "ContentImport.h"
#include "DebugUIPanel.h"
#include "EditorAssetBrowserModel.h"
#include "EditorContext.h"
#include "EditorContentQuery.h"
#include "EditorAssetViewer.h"
#include "EditorProjectBrowser.h"
#include "EditorThumbnails.h"
#include "EditorUI.h"
#include <set>
#include <map>
#include <cmath>
#include <cstdio>
#include <utility>
#include "EditorImGuiTrace.h"
#include "EditorSceneDialogs.h"
#include "StaticMeshComponent.h"
#include "World.h"

#include <memory>
#include <array>
#include <optional>
#include <string>
#include <string_view>

#if defined(_WIN32)
#include <imgui.h>
#include <imgui_internal.h>
#include <algorithm>
#endif

namespace Ant::Editor
{
    namespace
    {
        class AssetBrowserPanel final : public Ant::DebugUI::IDebugUIPanel
        {
        public:
            AssetBrowserPanel(EditorContext& context, EditorSceneDialogs& dialogs)
                : m_Context(context)
                , m_Dialogs(dialogs)
            {
            }

            std::string_view GetName() const noexcept override
            {
                return "Asset Browser";
            }

            void Draw(const Ant::DebugUI::DebugUIFrameContext& context) override
            {
                (void)context;
#if defined(_WIN32)
                const bool drawer=m_Dialogs.m_ContentDrawer && !m_Context.IsPlaying();
                if(!drawer && !m_Dialogs.m_PinContent)
                {
                    m_WasDrawer=false;
                    return;
                }
                if(drawer)
                {
                    // Keep the tab in its original dock, so the drawer never changes the saved split ratios.
                    if(m_Dialogs.m_PinContent)
                    {
                        ImGui::Begin("Asset Browser");
                        ImGui::End();
                    }
                    const auto* vp=ImGui::GetMainViewport();
                    const auto height=std::clamp(vp->WorkSize.y*.5f,210.f,520.f);
                    ImGui::SetNextWindowSize({vp->WorkSize.x-12,height});
                    ImGui::SetNextWindowPos({vp->WorkPos.x+6,vp->WorkPos.y+vp->WorkSize.y-height-EditorSceneDialogs::StatusHeight-4});
                    if(!m_WasDrawer) ImGui::SetNextWindowFocus();
                }
                m_WasDrawer=drawer;
                if (ImGui::Begin(drawer?"Content Drawer##floating":"Asset Browser",nullptr,
                    drawer?ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoDocking|ImGuiWindowFlags_NoMove|
                        ImGuiWindowFlags_NoSavedSettings:ImGuiWindowFlags_None))
                {
                    using namespace UI;
                    using Ant::Asset::AssetType;
                    auto* previews=m_Context.GetProjectBrowser().Thumbnails();
                    auto& doc=m_Context.GetDocument();
                    const auto& project=m_Context.GetProjectContext().GetProjectFile();
                    if(m_Project!=project)
                    {
                        m_Project=project;
                        m_Selection.Set();m_LastPreview.clear();m_Folder.clear();m_Filter.fill(0);m_Type=0;
                        m_Revision=m_FolderRevision=0;m_LastType=-1;m_NewSet=false;
                        m_Forward.clear();m_Back.clear();
                        m_StartMaterial=false;m_ParentMaterial={};m_CreateError.clear();
                    }
                    if(!m_Dialogs.m_ContentFilter.empty())
                    {
                        const auto& filter=m_Dialogs.m_ContentFilter;
                        m_Filter.fill(0);
                        std::copy_n(filter.data(),std::min(filter.size(),m_Filter.size()-1),m_Filter.data());
                        m_Dialogs.m_ContentFilter.clear();
                        m_Type=0;Navigate("");
                    }
                    const bool reveal=!m_Dialogs.m_RevealAsset.empty();
                    if(reveal)
                    {
                        m_Selection.Set(std::exchange(m_Dialogs.m_RevealAsset,{}));
                        const auto& asset=m_Selection.Primary();
                        Navigate(asset.substr(0,asset.find_last_of('/')));
                        m_Filter.fill(0);
                        m_Type=0;
                    }
                    ImGui::BeginDisabled(m_Dialogs.IsBusy() || m_Context.IsPlaying());
                    const float width=ImGui::GetContentRegionAvail().x;
                    const bool small=width<840.f;
                    const bool browsing=ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) &&
                        !m_Dialogs.IsBusy() && !m_Context.IsPlaying() && !ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup);
                    if(browsing && ImGui::Shortcut(ImGuiMod_Ctrl|ImGuiKey_F)) m_Dialogs.m_FocusAssetSearch=true;
                    if(drawer)
                    {
                        const auto bar=ImGui::GetCursorScreenPos();
                        auto& header=*ImGui::GetWindowDrawList();
                        Icon(header,Glyph::Drawer,{bar.x+12,bar.y+13},18,Blue);
                        Text(header,{bar.x+29,bar.y+4},17,Ink,"Content Drawer",true);
                        ImGui::Dummy({162,25});
                        if(width>=745)
                        {
                            ImGui::SameLine(0,5);
                            ImGui::BeginDisabled(!m_Selection.Size());
                            if(Action("tabs",Glyph::AssetStack,"Open tabs","Open selected assets in tabs",Blue,Fill::Quiet,0,false,25))
                                OpenSelected(m_Context.GetAssetBrowserModel().GetEntries());
                            ImGui::EndDisabled();ImGui::SameLine();
                            if(Action("set",Glyph::Plus,"Collection","Create a collection",Violet,Fill::Quiet,0,false,25)) NewSet(false);
                            ImGui::SameLine();
                            ImGui::BeginDisabled(m_Filter[0]==0);
                            if(Action("remember",Glyph::Bookmark,"Save search","Save the current search expression",
                                Amber,Fill::Quiet,0,false,25)) NewSet(true);
                            ImGui::EndDisabled();
                            if(width>920 && m_Selection.Size())
                                Text(header,{bar.x+width-289,bar.y+4},16,Blue,
                                    (std::to_string(m_Selection.Size())+" selected").c_str(),true);
                        }
                        ImGui::SameLine(std::max(150.f,width-149));
                        if(Tool("dock",Glyph::Panel,"Dock","Pin the Content Browser below the viewport",Fill::Raised,109,24))
                            m_Dialogs.PinContent(true);
                        ImGui::SameLine();
                        if(Tool("close",Glyph::Close,nullptr,"Close drawer   Esc",Fill::Quiet,26,24)) m_Dialogs.m_ContentDrawer=false;
                        if(ImGui::IsKeyPressed(ImGuiKey_Escape,false) && !ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup))
                            m_Dialogs.m_ContentDrawer=false;
                        ImGui::Separator();
                    }
                    if(Tool("tree",Glyph::Panel,nullptr,"Show sources",m_Dialogs.m_ShowSources?Fill::Raised:Fill::Quiet,26,25))
                    {
                        m_Dialogs.m_ShowSources=!m_Dialogs.m_ShowSources;
                        m_Dialogs.QueueProjectTools();
                    }
                    ImGui::SameLine();
                    if(Tool("new",Glyph::Plus,small?nullptr:"New","New material",Fill::Active,0,25))
                        StartMaterial(nullptr);
                    ImGui::SameLine();
                    if(Tool("import",Glyph::Import,small?nullptr:"Import","Import glTF, GLB or PNG",Fill::Raised,0,25))
                    {
                        m_Source.fill(0); m_Destination.fill(0); m_Mapping.fill(0); m_LinearTexture=false;
                        ImGui::OpenPopup("Import Content");
                    }
                    DrawImport();
                    ImGui::SameLine();
                    if(Tool("scan",Glyph::Refresh,nullptr,"Rescan content and rebuild previews",Fill::Quiet,27,25))
                    {
                        const auto result=m_Context.RescanProject();
                        if(!result.IsValid()) m_Dialogs.Report(Ant::Status::Failure(result.GetErrorMessage()));
                    }
                    const auto& entries=m_Context.GetAssetBrowserModel().GetEntries();
                    ImGui::SameLine();
                    bool reset=false;
                    auto history=[&](const char* id,Glyph glyph,auto& from,auto& to) {
                        ImGui::BeginDisabled(from.empty());
                        const bool key=browsing && !ImGui::GetIO().WantTextInput &&
                            ImGui::Shortcut(ImGuiMod_Alt|(glyph==Glyph::Undo?ImGuiKey_LeftArrow:ImGuiKey_RightArrow));
                        if((Tool(id,glyph,nullptr,id,Fill::Quiet,24,25) || key) && !from.empty())
                        {
                            to.push_back(m_Folder);
                            m_Folder=from.back(); from.pop_back(); reset=true;
                        }
                        ImGui::EndDisabled();
                        ImGui::SameLine();
                    };
                    if(width>750)
                    {
                        history("Previous folder",Glyph::Undo,m_Back,m_Forward);
                        history("Next folder",Glyph::Redo,m_Forward,m_Back);
                    }
                    const auto caption=Collection()?m_Folder.substr(1):m_Folder.empty()?std::string("Content"):m_Folder=="*"?
                        std::string("Favorites"):m_Folder.substr(m_Folder.find_last_of('/')+1);
                    if(Tool("path",Glyph::FolderOpen,small?nullptr:caption.c_str(),"Browse folders",
                            Fill::Quiet,small?28.f:111.f,25))
                        ImGui::OpenPopup("Folders");
                    if(ImGui::BeginPopup("Folders"))
                    {
                        if(ImGui::MenuItem("Content",nullptr,m_Folder.empty())) Navigate("");
                        if(ImGui::MenuItem("Favorites",nullptr,m_Folder=="*")) Navigate("*");
                        std::set<std::string> paths;
                        for(const auto& item:entries)
                        {
                            const auto& path=item.m_AssetPathText;
                            for(auto k=path.find('/',8);k!=path.npos;k=path.find('/',k+1)) paths.insert(path.substr(0,k));
                        }
                        for(const auto& path:paths)
                            if(ImGui::MenuItem(path.c_str()+8,nullptr,path==m_Folder)) Navigate(path);
                        ImGui::EndPopup();
                    }
                    ImGui::SameLine();
                    auto& options=m_Dialogs.m_ContentView;
                    const auto previous=options;
                    auto& m_Grid=options.grid;
                    auto& m_Labels=options.labels;
                    const float remaining=ImGui::GetContentRegionAvail().x;
                    const bool facets=width>=950 && ImGui::GetContentRegionAvail().y>286;
                    const float combo=facets?0.f:small?93.f:124.f;
                    const bool details=remaining>480.f;
                    const bool infoAllowed=width>955 && ImGui::GetContentRegionAvail().y>(facets?272:247);
                    const float reserve=(details?185.f:108.f)+(infoAllowed?33.f:0.f);
                    reset|=Search("content",m_Filter.data(),m_Filter.size(),"Search assets",
                        std::max(68.f,remaining-combo-reserve),std::exchange(m_Dialogs.m_FocusAssetSearch,false));
                    const bool firstResult=ImGui::IsItemActive() && ImGui::IsKeyPressed(ImGuiKey_DownArrow,false);
                    if(ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
                        ImGui::SetTooltip("type:mesh   name:   path:   tag:   uses:   id:   favorite:yes   loaded:yes   warning:yes\n"
                            "Combine with spaces, use commas for alternatives or - to exclude. Down selects the first result.");
                    if(width>384) ImGui::SameLine();
                    if(!facets)
                    {
                        ImGui::SetNextItemWidth(combo);
                        reset|=ImGui::Combo("##kind",&m_Type,"All assets\0Meshes\0Materials\0Scenes\0Prefabs\0Textures\0Scripts\0Heightfields\0");
                        ImGui::SameLine();
                    }
                    if(Tool("grid",Glyph::Grid,nullptr,"Thumbnail grid    Ctrl+wheel to resize",m_Grid?Fill::Active:Fill::Quiet,27,25))
                    {reset|=!m_Grid; m_Grid=true;}
                    ImGuiTrace::TraceLastItem("Asset Browser","View","Grid");
                    ImGui::SameLine();
                    if(Tool("list",Glyph::List,nullptr,"List view",m_Grid?Fill::Quiet:Fill::Active,27,25))
                    {reset|=m_Grid; m_Grid=false;}
                    ImGuiTrace::TraceLastItem("Asset Browser","View","List");
                    if(infoAllowed)
                    {
                        ImGui::SameLine();
                        if(Tool("summary",Glyph::Panel,nullptr,"Asset preview and actions",
                            options.info?Fill::Active:Fill::Quiet,27,25)) options.info=!options.info;
                        ImGuiTrace::TraceLastItem("Asset Browser","View","Info");
                    }
                    ImGui::SameLine();
                    if(Tool("density",Glyph::Settings,nullptr,"Sort and display options",Fill::Quiet,27,25))
                        ImGui::OpenPopup("Content options");
                    if(ImGui::BeginPopup("Content options"))
                    {
                        ImGui::SeparatorText("Sort");
                        for(int i=0;i<int(m_SortNames.size());++i)
                            if(ImGui::MenuItem(m_SortNames[i],nullptr,options.sort==i)) options.sort=i;
                        ImGui::SeparatorText("Display");
                        ImGui::SetNextItemWidth(165);
                        UI::ValueSlider("Tile size",&options.tile,84,220,"%d px",ImGuiSliderFlags_AlwaysClamp);
                        if(ImGui::Checkbox("Show sources",&m_Dialogs.m_ShowSources)) m_Dialogs.QueueProjectTools();
                        ImGui::Checkbox("Show type labels",&options.labels);
                        ImGui::Checkbox("Preview in wide layouts",&options.info);
                        if(ImGui::MenuItem("Reset view")) options={};
                        ImGui::Separator();
                        if(ImGui::MenuItem("New collection...")) NewSet(false);
                        if(ImGui::MenuItem("Save search...",nullptr,false,m_Filter[0]!=0)) NewSet(true);
                        ImGui::EndPopup();
                    }
                    if(previous.sort!=options.sort) {m_LastType=-1;reset=true;}
                    const auto revision=m_Context.GetAssetBrowserModel().Revision();
                    reset|=m_LastFolder!=m_Folder || m_Type!=m_LastType;
                    if(m_Revision!=revision || m_LastType!=m_Type || m_LastFilter!=m_Filter.data() || m_LastFolder!=m_Folder)
                    {
                        m_Revision=revision;
                        m_LastType=m_Type;
                        m_LastFilter=m_Filter.data();
                        m_LastFolder=m_Folder;
                        const EditorContentQuery filter(m_Filter.data());
                        const auto group=Collection()?m_Dialogs.m_Collections.find(m_Folder.substr(1)):
                            m_Dialogs.m_Collections.end();
                        constexpr AssetType kinds[]={AssetType::StaticMesh,AssetType::Material,AssetType::Scene,
                            AssetType::Prefab,AssetType::Texture,AssetType::Script,AssetType::Heightfield};
                        const auto prefix=m_Folder+"/";
                        // Keep source order within each type, retaining only indices into the current registry revision.
                        std::array<std::vector<std::size_t>,6> groups;
                        m_Counts.fill(0);
                        for(std::size_t idx=0;idx<entries.size();++idx)
                        {
                            const auto& entry=entries[idx];
                            const auto favorite=m_Dialogs.m_AssetFavorites.contains(entry.m_AssetPathText);
                            if(Collection())
                            {
                                if(group==m_Dialogs.m_Collections.end() ||
                                   !group->second.contains(EditorContentSelection::Key(entry))) continue;
                            }
                            else if(m_Folder=="*") {if(!favorite) continue;}
                            else if(!m_Folder.empty() && !entry.m_AssetPathText.starts_with(prefix)) continue;
                            if(!filter.Matches(entry,favorite)) continue;
                            ++m_Counts[0];
                            for(int i=0;i<7;++i) if(kinds[i]==entry.m_Type) ++m_Counts[i+1];
                            if(m_Type && entry.m_Type!=kinds[m_Type-1]) continue;
                            const auto rank=entry.m_Type==AssetType::Scene?0:entry.m_Type==AssetType::StaticMesh?1:
                                entry.m_Type==AssetType::Material?2:entry.m_Type==AssetType::Prefab?3:entry.m_Type==AssetType::Texture?4:5;
                            groups[rank].push_back(idx);
                        }
                        m_Visible.clear();
                        m_Visible.reserve(entries.size());
                        for(const auto& batch:groups) m_Visible.insert(m_Visible.end(),batch.begin(),batch.end());
                        if(options.sort) std::stable_sort(m_Visible.begin(),m_Visible.end(),[&](auto l,auto r){
                            const auto& a=entries[l];
                            const auto& b=entries[r];
                            if(options.sort==3) return a.m_AssetPathText<b.m_AssetPathText;
                            if(options.sort==4 && a.m_bLoaded!=b.m_bLoaded) return a.m_bLoaded;
                            const auto cmp=ImStricmp(a.m_DisplayName.c_str(),b.m_DisplayName.c_str());
                            return options.sort==2?cmp>0:cmp<0;
                        });
                        m_Positions.clear();
                        for(std::size_t i=0;i<m_Visible.size();++i)
                            m_Positions.emplace(entries[m_Visible[i]].m_AssetPathText,i);
                        m_Selection.RestrictTo(entries,m_Visible);
                    }
                    const auto& visible=m_Visible;
                    const auto warnings=m_Context.GetAssetBrowserModel().GetDiagnosticsCount();
                    if(details)
                    {
                        ImGui::SameLine();
                        if(warnings) ImGui::TextColored({1,.71f,.43f,1},"%zu warnings",warnings);
                        else ImGui::TextDisabled("%zu / %zu",visible.size(),entries.size());
                    }

                    if(facets) DrawFacets(width);
                    std::optional<EditorAssetEntry> chosen,batchMaterial;
                    Ant::Scene::SceneObjectId assignTo;
                    const auto* selected=m_Context.GetWorld().GetSceneObjectRegistry().ResolveActor(doc.GetSelectedActorId()).m_Actor;
                    const bool hasMesh=selected && m_Context.CanEditSelection() && selected->GetComponent<Ant::Scene::StaticMeshComponent>();
                    if(m_Dialogs.m_ShowSources && width>612)
                        Sources(std::clamp(width*.187f,154.f,236.f),entries,revision);
                    const float infoWidth=options.info && infoAllowed?std::clamp(width*.19f,258.f,303.f):0.f;
                    ImGui::BeginChild("Content",{infoWidth?-infoWidth-ImGui::GetStyle().ItemSpacing.x:0.f,0});
                    if(ImGui::IsWindowFocused() && !ImGui::GetIO().WantTextInput && !ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup))
                    {
                        if(ImGui::Shortcut(ImGuiMod_Ctrl|ImGuiKey_A,ImGuiInputFlags_RouteGlobal|ImGuiInputFlags_RouteOverFocused))
                            m_Selection.SelectAll(entries,visible);
                        if(ImGui::Shortcut(ImGuiMod_Ctrl|ImGuiKey_Enter,ImGuiInputFlags_RouteGlobal)) OpenSelected(entries);
                        if(m_Selection.Size() && ImGui::Shortcut(ImGuiMod_Ctrl|ImGuiKey_C,ImGuiInputFlags_RouteGlobal))
                        {
                            std::string paths;
                            for(const auto i:visible) if(m_Selection.Contains(entries[i].m_AssetPathText))
                            {
                                if(!paths.empty()) paths+='\n';
                                paths+=entries[i].m_AssetPathText;
                            }
                            if(!paths.empty())
                            {
                                ImGui::SetClipboardText(paths.c_str());
                                m_Dialogs.m_Notification=std::to_string(m_Selection.Size())+" asset paths copied";
                            }
                        }
                    }
                    if(reset) ImGui::SetScrollY(0);
                    const float available=ImGui::GetContentRegionAvail().x;
                    const auto grid=Zoom(available,ImGui::GetWindowHeight());
                    const auto columns=grid.columns;
                    const float tile=grid.tile,h=grid.height,gap=grid.gap;
                    MoveSelection(entries,grid,ImGui::GetWindowHeight(),firstResult);
                    const int current=PrimaryIndex(entries);
                    if(current>=0 && ImGui::IsWindowFocused() && !ImGui::GetIO().WantTextInput &&
                        !ImGui::GetIO().KeyMods && !ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup))
                    {
                        const auto& entry=entries[visible[current]];
                        if(ImGui::IsKeyPressed(ImGuiKey_Enter,false)) chosen=entry;
                        else if(ImGui::IsKeyPressed(ImGuiKey_Space,false) &&
                            (entry.m_Type==AssetType::StaticMesh || entry.m_Type==AssetType::Material || entry.m_Type==AssetType::Texture))
                            Inspect(entry);
                    }
                    if(reveal && current>=0)
                        ImGui::SetScrollFromPosY(ImGui::GetCursorPosY()+float(current/columns)*(h+gap)+h*.5f,.5f);
                    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,ImVec2(7,gap));
                    if(visible.empty())
                    {
                        ImGui::TextDisabled("No matching assets");
                        if(ImGui::SmallButton("Clear filters")){m_Filter.fill(0);m_Type=0;m_Folder.clear();}
                    }
                    ImGuiListClipper clip;
                    clip.Begin((int(visible.size())+columns-1)/columns,h+gap);
                    while(clip.Step())
                    for(int index=clip.DisplayStart*columns;index<std::min(int(visible.size()),clip.DisplayEnd*columns);++index)
                    {
                        const auto& entry=entries[visible[index]];
                        if(index%columns) ImGui::SameLine();
                        ImGui::PushID(entry.m_AssetPathText.c_str());
                        auto p=ImGui::GetCursorScreenPos();
                        const bool mesh=entry.m_Type==AssetType::StaticMesh, scene=entry.m_Type==AssetType::Scene;
                        const bool material=entry.m_Type==AssetType::Material, prefab=entry.m_Type==AssetType::Prefab;
                        const bool texture=entry.m_Type==AssetType::Texture;
                        const auto glyph=mesh?Glyph::Cube:material?Glyph::Material:scene?Glyph::Scene:
                                         texture?Glyph::Texture:prefab?Glyph::Layers:Glyph::File;
                        const ImU32 tint=mesh?Blue:material?Violet:scene?Amber:texture?Lime:Accent;
                        const bool inspectable=mesh || material || texture;
                        const char* action=mesh?"Create mesh actor":scene?"Open scene":prefab?"Place prefab":
                            inspectable?"Inspect asset":"Load asset";
                        const bool active=m_Selection.Contains(entry.m_AssetPathText);
                        const bool sub=m_Labels && h>108;
                        const float thumb=h-(sub?42:25);
                        bool live=false;
                        if(m_Grid && scene && entry.m_Path==doc.GetPath() && context.m_ImageRenderer &&
                            context.m_RenderViewportImage.m_TextureView && context.m_RenderViewportImage.m_Height>0 &&
                            context.m_RenderViewportImage.m_Width>0)
                        {
                            const auto& view=context.m_RenderViewportImage;
                            const auto scale=std::max((tile-2)/view.m_Width,(thumb-2)/view.m_Height);
                            const float dx=view.m_Width*scale,dy=view.m_Height*scale;
                            ImGui::PushClipRect({p.x+1,p.y+1},{p.x+tile-1,p.y+thumb-1},true);
                            ImGui::SetCursorScreenPos({p.x+(tile-dx)*.5f,p.y+(thumb-dy)*.5f});
                            live=context.m_ImageRenderer->DrawImage(view,dx,dy);
                            ImGui::PopClipRect();
                            ImGui::SetCursorScreenPos(p);
                        }
                        if(ImGui::InvisibleButton("##asset",{std::max(10.f,tile),h},ImGuiButtonFlags_EnableNav))
                            m_Selection.Pick(entries,visible,index,ImGui::GetIO().KeyCtrl,ImGui::GetIO().KeyShift);
                        const bool hover=ImGui::IsItemHovered();
                        if(hover && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) chosen=entry;
                        if(infoWidth && m_Selection.Size()==0 && hover &&
                            ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort|ImGuiHoveredFlags_NoSharedDelay))
                            m_LastPreview=entry.m_AssetPathText;
                        ImGuiTrace::TraceLastItem("Asset Browser","AssetText",entry.m_DisplayName);
                        if(active) ImGuiTrace::TraceLastItem("Asset Browser","Selection",entry.m_DisplayName);
                        if(entry.m_AssetPathText==m_Selection.Primary())
                            ImGuiTrace::TraceLastItem("Asset Browser","Primary",entry.m_DisplayName);
                        if(mesh && ImGui::BeginDragDropSource())
                        {
                            ImGui::SetDragDropPayload("ANT_PLACE",entry.m_AssetPathText.c_str(),entry.m_AssetPathText.size()+1);
                            ImGui::TextUnformatted(entry.m_DisplayName.c_str());
                            ImGui::EndDragDropSource();
                        }
                        if(material && ImGui::BeginDragDropSource())
                        {
                            const auto reference=Ant::Asset::AssetReference::FromIdAndPath(
                                entry.m_Data.m_Id,entry.m_Data.m_Path,entry.m_Type).ToSerializedString();
                            ImGui::SetDragDropPayload("ANT_MATERIAL",reference.c_str(),reference.size()+1);
                            ImGui::TextUnformatted(entry.m_DisplayName.c_str());
                            ImGui::EndDragDropSource();
                        }
                        auto& draw=*ImGui::GetWindowDrawList();
                        auto at=[&](float x,float y){return ImVec2(p.x+x,p.y+y);};
                        draw.AddRectFilled(live?at(0,thumb):p,at(tile,h),active?Selection:hover?Hover:Layer,4);
                        if(m_Grid)
                        {
                            if(!live) draw.AddRectFilledMultiColor(at(1,1),at(tile-1,thumb),
                                IM_COL32(50,54,61,255),IM_COL32(50,54,61,255),Field,Field);
                            const float imgWidth=std::min(tile-4,thumb*1.385f);
                            if(!live && (!previews || !previews->Draw(entry,at((tile-imgWidth)*.5f,2),{imgWidth,thumb-3})))
                            {
                                if(scene)
                                {
                                    auto peak=[&](float x,float y,float r,ImU32 col) {
                                        draw.AddTriangleFilled(at(x-r,y+r*.85f),at(x,y-r*.6f),at(x+r,y+r*.85f),col);
                                    };
                                    const float mid=tile*.5f;
                                    draw.AddCircleFilled(at(mid+thumb*.19f,thumb*.32f),thumb*.104f,Amber,22);
                                    peak(mid+thumb*.13f,thumb*.56f,thumb*.22f,IM_COL32(59,117,132,255));
                                    peak(mid-thumb*.13f,thumb*.475f,thumb*.32f,IM_COL32(71,181,165,255));
                                    draw.AddTriangleFilled(at(mid-thumb*.27f,thumb*.48f),at(mid-thumb*.13f,thumb*.28f),
                                        at(mid+.001f,thumb*.48f),Ink);
                                }
                                else Icon(draw,glyph,at(tile*.5f,thumb*.5f),std::min(29.f,thumb*.6f),tint);
                            }
                            draw.AddLine(at(2,thumb),at(tile-2,thumb),tint,1.65f);
                            Icon(draw,glyph,at(13,thumb+13),15,tint);
                            Text(draw,at(25,thumb+4),16,Ink,entry.m_DisplayName.c_str(),true,std::max(5.f,tile-30));
                            if(sub) Text(draw,at(9,thumb+22),14,active?Ink:Muted,
                                mesh?"Static Mesh":Ant::Asset::AssetTypeToString(entry.m_Type),false,tile-14);
                        }
                        else
                        {
                            Icon(draw,glyph,at(16,h*.5f),17,tint);
                            Text(draw,at(34,6),16,Ink,entry.m_DisplayName.c_str(),false,std::max(18.f,tile*.38f-40));
                            Text(draw,at(tile*.38f,7),15,tint,Ant::Asset::AssetTypeToString(entry.m_Type),false,tile*.20f);
                            if(tile>330) Text(draw,at(tile*.58f,7),15,Muted,entry.m_AssetPathText.c_str(),false,tile*.42f-9);
                        }
                        if(m_Dialogs.m_AssetFavorites.contains(entry.m_AssetPathText)) Icon(draw,Glyph::Star,at(12,12),16,Amber);
                        if(entry.m_bHasWarning) draw.AddCircleFilled(at(tile-8,8),3.5f,Amber);
                        if(active||hover) draw.AddRect(p,at(tile,h),active?Accent:Muted,4,0,1.5f);
                        if((!infoWidth || (m_Selection.Size() && !active)) && hover && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
                        {
                            ImGui::BeginTooltip();
                            ImGui::PushTextWrapPos(440.f);
                            ImGui::Text("%s   /   %s",entry.m_DisplayName.c_str(),Ant::Asset::AssetTypeToString(entry.m_Type));
                            if(previews && previews->Draw(entry,ImGui::GetCursorScreenPos(),{144,104})) ImGui::Dummy({144,104});
                            ImGui::TextDisabled("%s",entry.m_AssetPathText.c_str());
                            ImGui::TextDisabled("%s   %s",entry.m_IdText.c_str(),entry.m_bLoaded?"Loaded":"Not loaded");
                            if (!entry.m_Data.m_SourceContentError.empty()) ImGui::TextUnformatted(entry.m_Data.m_SourceContentError.c_str());
                            ImGui::Separator();
                            ImGui::Text("Double-click to %s",action);
                            if(inspectable) ImGui::TextUnformatted("Press Space on a selected asset to inspect.");
                            if(material) ImGui::TextUnformatted("Drag onto a mesh in the viewport to apply.");
                            ImGui::PopTextWrapPos();
                            ImGui::EndTooltip();
                        }
                        if(ImGui::BeginPopupContextItem("Asset actions"))
                        {
                            if(!m_Selection.Contains(entry.m_AssetPathText)) m_Selection.Set(entry.m_AssetPathText);
                            ImGui::TextDisabled("%s",entry.m_DisplayName.c_str());
                            if(m_Selection.Size()>1)
                            {
                                if(ImGui::MenuItem("Open selected in tabs","Ctrl+Enter")) OpenSelected(entries);
                                if(ImGui::MenuItem("Favorite selection"))
                                {
                                    for(const auto& key:m_Selection.Paths()) m_Dialogs.m_AssetFavorites.insert(key);
                                    m_Dialogs.SaveProjectTools();
                                    m_LastType=-1;
                                }
                            }
                            AddToSets(entries);
                            if(Collection() && ImGui::MenuItem("Remove from collection"))
                            {
                                auto& members=m_Dialogs.m_Collections[m_Folder.substr(1)];
                                for(const auto& key:m_Selection.Members(entries,m_Visible)) members.erase(key);
                                m_Dialogs.SaveProjectTools();
                                m_LastType=-1;
                            }
                            ImGui::Separator();
                            if(material && ImGui::MenuItem("Paint on meshes"))
                            {
                                m_Dialogs.Paint(Ant::Asset::AssetReference::FromIdAndPath(
                                    entry.m_Data.m_Id,entry.m_Data.m_Path,entry.m_Type));
                            }
                            if(material && ImGui::MenuItem("Apply to selected actors",nullptr,false,hasMesh))
                                batchMaterial=entry;
                            if(mesh && ImGui::MenuItem("Inspect mesh","Space")) Inspect(entry);
                            if(material && ImGui::MenuItem("Create material instance...")) StartMaterial(&entry);
                            if(ImGui::MenuItem(action)) chosen=entry;
                            if(scene && ImGui::MenuItem("Open in new tab")) m_RequestTab=entry.m_Path;
                            if(hasMesh && (mesh||material) && ImGui::BeginMenu("Assign to component"))
                            {
                                int ordinal=0;
                                selected->ForEachComponent([&](const Ant::Scene::ActorComponent& component) {
                                    if(!dynamic_cast<const Ant::Scene::StaticMeshComponent*>(&component)) return;
                                    const auto label=selected->GetDebugLabel()+" / Mesh "+std::to_string(++ordinal);
                                    if(ImGui::MenuItem(label.c_str()))
                                    {
                                        chosen=entry;
                                        assignTo=component.GetSceneObjectId();
                                    }
                                });
                                ImGui::EndMenu();
                            }
                            if(ImGui::MenuItem("Reference Viewer","Ctrl+Alt+R"))
                                m_Dialogs.m_ReferenceRequest=entry.m_AssetPathText;
                            if(ImGui::MenuItem("Filter to this folder"))
                                Navigate(entry.m_AssetPathText.substr(0,entry.m_AssetPathText.find_last_of('/')));
                            const bool favorite=m_Dialogs.m_AssetFavorites.contains(entry.m_AssetPathText);
                            if(ImGui::MenuItem(favorite?"Remove from favorites":"Add to favorites"))
                            {
                                if(favorite) m_Dialogs.m_AssetFavorites.erase(entry.m_AssetPathText);
                                else m_Dialogs.m_AssetFavorites.insert(entry.m_AssetPathText);
                                m_Dialogs.SaveProjectTools();
                                m_LastType=-1;
                            }
                            if(ImGui::MenuItem("Copy asset path")) ImGui::SetClipboardText(entry.m_AssetPathText.c_str());
                            ImGui::EndPopup();
                        }
                        ImGui::PopID();
                    }
                    ImGui::PopStyleVar();
                    ImGui::EndChild();
                    if(options!=previous) m_Dialogs.QueueProjectTools();
                    if(infoWidth)
                    {
                        // Keep the last deliberate hover while the pointer
                        // crosses the gap to the preview's action buttons.
                        if(m_Selection.Size()) m_LastPreview=m_Selection.Primary();
                        const auto preview=m_Positions.find(m_LastPreview);
                        const auto index=preview!=m_Positions.end()?preview->second:0;
                        const auto* asset=index<visible.size()?&entries[visible[index]]:nullptr;
                        ImGui::SameLine();
                        DrawPreview(asset,previews,infoWidth,chosen,batchMaterial,hasMesh,context);
                    }
                    if(m_Selection.Size() && !ImGui::GetIO().WantTextInput &&
                       ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) &&
                       ImGui::Shortcut(ImGuiMod_Ctrl|ImGuiMod_Alt|ImGuiKey_R,ImGuiInputFlags_RouteGlobal))
                        m_Dialogs.m_ReferenceRequest=m_Selection.Primary();
                    DrawNewSet(entries);
                    if(batchMaterial) ApplyToSelected(*batchMaterial);
                    DrawCreateMaterial();
                    if(!m_RequestTab.empty())
                    {
                        m_Dialogs.Report(doc.OpenTab(std::exchange(m_RequestTab,{})));
                        m_Dialogs.m_ContentDrawer=false;
                    }
                    if (chosen)
                    {
                        Activate(*chosen,assignTo);
                        if(drawer && chosen->m_Type==AssetType::Scene) m_Dialogs.m_ContentDrawer=false;
                    }
                    ImGui::EndDisabled();
                }
                ImGui::End();
#endif
            }

        private:
#if defined(_WIN32)
            using Entries=std::vector<EditorAssetEntry>;
            struct Metrics
            {
                int columns;
                float tile,height,gap;
                float Pitch() const {return height+gap;}
                static Metrics From(const EditorSceneDialogs::ContentView& options,float width,float height)
                {
                    const auto columns=options.grid?std::max(1,int((width+7)/options.tile)):1;
                    const float tile=std::max(10.f,std::floor((width+7)/columns)-7);
                    const float h=options.grid?std::clamp(height-1.f,70.f,float(options.tile+8)):34.f;
                    return {columns,tile,h,options.grid?7.f:2.f};
                }
            };

            // Keep the item under the mouse on the same scanline when the
            // number of columns changes, even near the end of a long list.
            Metrics Zoom(float width,float height)
            {
                auto& style=m_Dialogs.m_ContentView;
                const auto grid=Metrics::From(style,width,height);
                const auto& io=ImGui::GetIO();
                if(!style.grid || !io.KeyCtrl || io.MouseWheel==0 || m_Visible.empty() ||
                    !ImGui::IsWindowHovered() || ImGui::GetDragDropPayload()) return grid;
                const auto next=std::clamp(style.tile+int(std::round(io.MouseWheel*(io.KeyShift?30:10))),84,220);
                if(next==style.tile) return grid;
                const auto origin=ImGui::GetCursorScreenPos();
                const float x=io.MousePos.x-origin.x,y=std::max(0.f,io.MousePos.y-origin.y);
                const int col=std::clamp(int(x/(grid.tile+7)),0,grid.columns-1);
                const auto index=std::min(int(m_Visible.size())-1,int(y/grid.Pitch())*grid.columns+col);
                const auto fraction=std::fmod(y,grid.Pitch())/grid.Pitch();
                style.tile=next;
                const auto result=Metrics::From(style,width,height);
                const auto target=(index/result.columns+fraction)*result.Pitch();
                ImGui::SetScrollY(std::max(0.f,ImGui::GetScrollY()+target-y));
                return result;
            }

            int PrimaryIndex(const Entries& entries) const
            {
                if(m_Selection.Primary().empty()) return -1;
                const auto it=m_Positions.find(m_Selection.Primary());
                if(it==m_Positions.end() || it->second>=m_Visible.size()) return -1;
                const auto index=m_Visible[it->second];
                return index<entries.size() && entries[index].m_AssetPathText==it->first?int(it->second):-1;
            }

            bool MoveSelection(const Entries& entries,const Metrics& grid,float height,bool fromSearch)
            {
                if(m_Visible.empty()) return false;
                const auto& io=ImGui::GetIO();
                const int index=PrimaryIndex(entries);
                const int page=std::max(1,int(height/grid.Pitch()))*grid.columns;
                int next=index;
                if(fromSearch) next=0;
                else
                {
                    if(!ImGui::IsWindowFocused() || io.WantTextInput || io.KeyCtrl || io.KeyAlt || io.KeySuper ||
                        ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup)) return false;
                    if(ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) --next;
                    else if(ImGui::IsKeyPressed(ImGuiKey_RightArrow)) ++next;
                    else if(ImGui::IsKeyPressed(ImGuiKey_DownArrow)) next+=grid.columns;
                    else if(ImGui::IsKeyPressed(ImGuiKey_UpArrow)) next-=grid.columns;
                    else if(ImGui::IsKeyPressed(ImGuiKey_PageDown)) next+=page;
                    else if(ImGui::IsKeyPressed(ImGuiKey_PageUp)) next-=page;
                    else if(ImGui::IsKeyPressed(ImGuiKey_Home)) next=0;
                    else if(ImGui::IsKeyPressed(ImGuiKey_End)) next=int(m_Visible.size())-1;
                    else return false;
                    if(index<0 && !ImGui::IsKeyPressed(ImGuiKey_End)) next=0;
                }
                next=std::clamp(next,0,int(m_Visible.size())-1);
                m_Selection.Pick(entries,m_Visible,next,false,!fromSearch && io.KeyShift);
                if(fromSearch)
                {
                    ImGui::ClearActiveID();
                    ImGui::SetWindowFocus();
                }
                const auto row=float(next/grid.columns)*grid.Pitch();
                if(row<ImGui::GetScrollY()) ImGui::SetScrollY(row);
                else if(row+grid.height>ImGui::GetScrollY()+height)
                    ImGui::SetScrollY(row+grid.height-height+1.f);
                return true;
            }

            std::map<std::string,std::size_t,std::less<>> m_Positions;
            std::string m_LastPreview;

            static constexpr std::array<const char*,5> m_SortNames={
                "Asset type","Name A to Z","Name Z to A","Folder","Loaded first"};
            std::array<unsigned,8> m_Counts{};

            void DrawPreview(const EditorAssetEntry* item,EditorThumbnails* previews,float width,
                std::optional<EditorAssetEntry>& chosen,std::optional<EditorAssetEntry>& batch,bool target,
                const Ant::DebugUI::DebugUIFrameContext& frame)
            {
                using namespace UI;
                using Ant::Asset::AssetType;
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{10,8});
                ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding,5.f);
                ImGui::PushStyleColor(ImGuiCol_ChildBg,Strip);
                if(ImGui::BeginChild("##summary",{width,0},ImGuiChildFlags_AlwaysUseWindowPadding))
                {
                    if(!item) ImGui::TextDisabled("No asset in this view");
                    else
                    {
                        const auto& entry=*item;
                        const auto type=entry.m_Type;
                        const bool mesh=type==AssetType::StaticMesh,material=type==AssetType::Material;
                        const bool texture=type==AssetType::Texture,scene=type==AssetType::Scene;
                        const bool prefab=type==AssetType::Prefab;
                        const auto icon=mesh?Glyph::Cube:material?Glyph::Material:texture?Glyph::Texture:
                            scene?Glyph::Scene:prefab?Glyph::Layers:Glyph::File;
                        const auto tint=mesh?Blue:material?Violet:texture?Lime:scene?Amber:PrimaryText;
                        const auto p=ImGui::GetCursorScreenPos();
                        const auto space=ImGui::GetContentRegionAvail();
                        const auto w=space.x;
                        auto& d=*ImGui::GetWindowDrawList();
                        Icon(d,icon,{p.x+10,p.y+12},18,tint);
                        const char* typeName=mesh?"Static mesh":Ant::Asset::AssetTypeToString(type);
                        Text(d,{p.x+26,p.y+4},16,tint,typeName,true,w-100);
                        if(entry.m_bLoaded)
                            d.AddCircleFilled({p.x+w-72,p.y+12},3,Lime,16);
                        ImGui::Dummy({w-65,24});
                        ImGui::SameLine(0,6);
                        const bool saved=m_Dialogs.m_AssetFavorites.contains(entry.m_AssetPathText);
                        if(Action("star",Glyph::Star,nullptr,saved?"Remove from favorites":"Add to favorites",
                            saved?Amber:Muted,saved?Fill::Raised:Fill::Quiet,26,false,24))
                        {
                            if(saved) m_Dialogs.m_AssetFavorites.erase(entry.m_AssetPathText);
                            else m_Dialogs.m_AssetFavorites.insert(entry.m_AssetPathText);
                            m_Dialogs.SaveProjectTools();
                            m_LastType=-1;
                        }
                        ImGui::SameLine(0,2);
                        if(Tool("path",Glyph::Copy,nullptr,"Copy asset path",Fill::Quiet,26,24))
                        {
                            ImGui::SetClipboardText(entry.m_AssetPathText.c_str());
                            m_Dialogs.m_Notification="Asset path copied";
                        }

                        const auto a=ImGui::GetCursorScreenPos();
                        const auto h=std::clamp(std::floor(space.y-170.f),56.f,174.f);
                        d.AddRectFilled(a,{a.x+w,a.y+h},Field,5);
                        bool rendered=false;
                        if(scene && entry.m_Path==m_Context.GetDocument().GetPath() && frame.m_ImageRenderer &&
                            frame.m_RenderViewportImage.m_TextureView && frame.m_RenderViewportImage.m_Width>0 &&
                            frame.m_RenderViewportImage.m_Height>0)
                        {
                            const auto& v=frame.m_RenderViewportImage;
                            const auto scale=std::min(w/v.m_Width,h/v.m_Height);
                            const auto dx=v.m_Width*scale,dy=v.m_Height*scale;
                            ImGui::SetCursorScreenPos({a.x+(w-dx)*.5f,a.y+(h-dy)*.5f});
                            rendered=frame.m_ImageRenderer->DrawImage(v,dx,dy);
                            ImGui::SetCursorScreenPos(a);
                        }
                        if(!rendered && previews)
                            rendered=previews->Draw(entry,{a.x+2,a.y+2},{w-4,h-4});
                        if(!rendered) Icon(d,icon,{a.x+w*.5f,a.y+h*.5f},36,tint);
                        ImGui::Dummy({w,h});
                        const auto title=ImGui::GetCursorScreenPos();
                        Text(d,{title.x,title.y+2},19,Ink,entry.m_DisplayName.c_str(),true,w);
                        ImGui::Dummy({w,24});
                        const auto& path=entry.m_AssetPathText;
                        const auto folder=path.substr(0,path.find_last_of('/'));
                        const auto q=ImGui::GetCursorScreenPos();
                        Icon(d,Glyph::Folder,{q.x+7,q.y+9},14,Muted);
                        Text(d,{q.x+19,q.y+1},15,Muted,folder.c_str(),false,w-21);
                        if(ImGui::InvisibleButton("##path",{w,19})) Navigate(folder);
                        ImGui::SetItemTooltip("Browse folder\n%s",path.c_str());
                        const auto* meta=previews?previews->Metadata(entry):nullptr;
                        std::string info;
                        if(meta && !meta->summary.empty()) info=meta->summary;
                        else if(scene && rendered) info=std::to_string(m_Context.GetWorld().GetActorCount())+" actors   /   Current level";
                        else if(meta && meta->failed) info="Preview unavailable";
                        else info=entry.m_bLoaded?"Loaded":"On disk";
                        const auto metaPos=ImGui::GetCursorScreenPos();
                        Text(d,metaPos,15,Caption,info.c_str(),false,w);
                        ImGui::Dummy({w,18});
                        const auto count=entry.m_Data.m_Dependencies.size();
                        const auto size=meta && meta->bytes?std::to_string((meta->bytes+1023)/1024)+" KiB    /    ":"";
                        Text(d,ImGui::GetCursorScreenPos(),14,Muted,
                            (size+std::to_string(count)+(count==1?" dependency":" dependencies")).c_str(),false,w);
                        ImGui::Dummy({w,17});
                        ImGui::Separator();
                        const float part=std::floor((w-40)*.5f);
                        if(mesh || texture || material)
                        {
                            if(Action("open",Glyph::Eye,"Inspect","Inspect asset    Space",PrimaryText,
                                Fill::Active,material||mesh?part:w-36,false,28)) Inspect(entry);
                        }
                        else if(Action("open",scene?Glyph::Scene:Glyph::AddActor,prefab?"Place":"Open",nullptr,
                            PrimaryText,Fill::Active,w-36,false,28)) chosen=entry;
                        if(mesh || material)
                        {
                            ImGui::SameLine(0,4);
                            if(mesh && Action("place",Glyph::AddActor,"Place","Create mesh actor",Ink,Fill::Raised,part,false,28))
                                chosen=entry;
                            if(material)
                            {
                                if(target)
                                {
                                    if(Action("apply",Glyph::Check,"Apply","Assign to selected actors",Ink,Fill::Raised,part,false,28))
                                        batch=entry;
                                }
                                else if(Action("paint",Glyph::Brush,"Paint","Paint on meshes",Ink,Fill::Raised,part,false,28))
                                    m_Dialogs.Paint(Ant::Asset::AssetReference::FromIdAndPath(entry.m_Data.m_Id,entry.m_Data.m_Path,type));
                            }
                        }
                        ImGui::SameLine(0,4);
                        if(Action("references",Glyph::Branch,nullptr,"Reference Viewer    Ctrl+Alt+R",Caption,
                            Fill::Raised,31,false,28)) m_Dialogs.m_ReferenceRequest=path;
                    }
                }
                ImGui::EndChild();
                ImGui::PopStyleColor();
                ImGui::PopStyleVar(2);
            }

            void DrawFacets(float width)
            {
                using namespace UI;
                constexpr const char* titles[]={"All","Meshes","Materials","Scenes","Prefabs","Textures","Scripts","Terrain"};
                constexpr Glyph glyphs[]={Glyph::Layers,Glyph::Cube,Glyph::Material,Glyph::Scene,Glyph::Stack,
                    Glyph::Texture,Glyph::File,Glyph::Grid};
                const ImU32 tints[]={PrimaryText,Blue,Violet,Amber,Sea,Lime,Caption,Caption};
                ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,{5,4});
                for(int i=0;i<8;++i)
                {
                    if(i && !m_Counts[i] && m_Type!=i) continue;
                    if(i) ImGui::SameLine();
                    const auto label=std::string(titles[i])+"   "+std::to_string(m_Counts[i]);
                    const float space=std::min(149.f,std::ceil(ImGui::CalcTextSize(label.c_str()).x)+42);
                    if(Action(titles[i],glyphs[i],label.c_str(),titles[i],tints[i],m_Type==i?Fill::Active:Fill::Quiet,
                        space,false,25)) m_Type=i;
                    ImGuiTrace::TraceLastItem("Asset Browser","Filter",titles[i]);
                }
                ImGui::SameLine();
                if(ImGui::GetCursorPosX()+194<width)
                {
                    ImGui::SetCursorPosX(width-182);
                    auto& sort=m_Dialogs.m_ContentView.sort;
                    ImGui::SetNextItemWidth(187);
                    if(ImGui::BeginCombo("##sort",m_SortNames[sort]))
                    {
                        for(int i=0;i<int(m_SortNames.size());++i)
                            if(ImGui::Selectable(m_SortNames[i],sort==i)) {sort=i;m_LastType=-1;}
                        ImGui::EndCombo();
                    }
                }
                else ImGui::Dummy({1,1});
                ImGui::PopStyleVar();
                ImGui::Separator();
            }

            EditorContentSelection m_Selection;
            bool m_NewSet=false,m_QuerySet=false;
            std::array<char,97> m_SetName{};
            std::string m_SetError;

            bool Collection() const noexcept {return m_Folder.starts_with('@');}

            void NewSet(bool query)
            {
                m_NewSet=true;
                m_QuerySet=query;
                m_SetError.clear();
                m_SetName.fill(0);
            }

            void DrawNewSet(const std::vector<EditorAssetEntry>& entries)
            {
                const auto* title=m_QuerySet?"Save asset search":"New asset collection";
                if(std::exchange(m_NewSet,false)) ImGui::OpenPopup(title);
                if(!ImGui::BeginPopupModal(title,nullptr,ImGuiWindowFlags_AlwaysAutoResize)) return;
                if(m_QuerySet) ImGui::TextDisabled("%s",m_Filter.data());
                else ImGui::TextDisabled("%zu selected assets",m_Selection.Size());
                if(ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
                ImGui::SetNextItemWidth(314);
                const auto submit=ImGui::InputTextWithHint("##name","Name",m_SetName.data(),m_SetName.size(),
                    ImGuiInputTextFlags_EnterReturnsTrue|ImGuiInputTextFlags_AutoSelectAll);
                if(!m_SetError.empty()) ImGui::TextColored({1,.6f,.45f,1},"%s",m_SetError.c_str());
                if(ImGui::Button("Save",{124,28}) || submit)
                {
                    const std::string name=m_SetName.data();
                    if(name.find_first_not_of(' ')==name.npos || name.find("##")!=name.npos ||
                       std::ranges::any_of(name,[](unsigned char c){return c<32;})) m_SetError="Choose a valid name.";
                    else if(m_QuerySet?m_Dialogs.m_SavedSearches.contains(name):m_Dialogs.m_Collections.contains(name))
                        m_SetError="This name is already in use.";
                    else
                    {
                        if(m_QuerySet) m_Dialogs.m_SavedSearches.emplace(name,m_Filter.data());
                        else
                        {
                            const auto members=m_Selection.Members(entries,m_Visible);
                            m_Dialogs.m_Collections[name].insert(members.begin(),members.end());
                            Navigate("@"+name);
                            m_Type=0;m_Filter.fill(0);
                        }
                        m_Dialogs.SaveProjectTools();
                        m_LastType=-1;
                        ImGui::CloseCurrentPopup();
                    }
                }
                ImGui::SameLine();
                if(ImGui::Button("Cancel",{124,28}) || ImGui::IsKeyPressed(ImGuiKey_Escape,false))
                    ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }

            void AddToSets(const std::vector<EditorAssetEntry>& entries)
            {
                if(!ImGui::BeginMenu("Add to collection")) return;
                if(ImGui::MenuItem("New collection...")) NewSet(false);
                for(auto& [name,members]:m_Dialogs.m_Collections)
                    if(ImGui::MenuItem(name.c_str()))
                    {
                        const auto keys=m_Selection.Members(entries,m_Visible);
                        members.insert(keys.begin(),keys.end());
                        m_Dialogs.SaveProjectTools();
                        m_LastType=-1;
                    }
                ImGui::EndMenu();
            }

            void OpenSelected(const std::vector<EditorAssetEntry>& entries)
            {
                std::size_t opened=0;
                for(auto index:m_Visible)
                {
                    const auto& row=entries[index];
                    if(!m_Selection.Contains(row.m_AssetPathText)) continue;
                    if(row.m_Type!=Asset::AssetType::Material && row.m_Type!=Asset::AssetType::StaticMesh &&
                       row.m_Type!=Asset::AssetType::Texture) continue;
                    if(auto status=m_Context.AssetViewer().RememberTab(row.m_AssetPathText);!status)
                    {
                        m_Dialogs.Report(status);
                        return;
                    }
                    ++opened;
                }
                m_Dialogs.m_Notification=opened?std::to_string(opened)+" assets available in the tab bar":
                    "Select meshes, materials or textures";
            }

            void ApplyToSelected(const EditorAssetEntry& surface)
            {
                auto& doc=m_Context.GetDocument();
                std::vector<Scene::SceneObjectId> meshes;
                const auto& registry=m_Context.GetWorld().GetSceneObjectRegistry();
                for(auto id:doc.GetSelectedActorIds())
                {
                    const auto* owner=registry.ResolveActor(id).m_Actor;
                    const auto first=meshes.size();
                    if(owner) owner->ForEachComponent([&](const Scene::ActorComponent& component){
                        if(dynamic_cast<const Scene::StaticMeshComponent*>(&component))
                            meshes.push_back(component.GetSceneObjectId());
                    });
                    if(first==meshes.size())
                    {
                        m_Dialogs.Report(Status::Failure("Each selected actor needs at least one mesh"));
                        return;
                    }
                }
                auto result=doc.AssignMaterial(meshes,Asset::AssetReference::FromIdAndPath(
                    surface.m_Data.m_Id,surface.m_Data.m_Path,surface.m_Type));
                if(!result) m_Dialogs.Report(result);
                else
                {
                    m_Dialogs.m_Notification="Applied "+surface.m_DisplayName+" to "+std::to_string(meshes.size())+" meshes";
                    m_Dialogs.m_ContentDrawer=false;
                }
            }

            void CollectionSources()
            {
                using namespace UI;
                ImGui::Spacing();
                auto& draw=*ImGui::GetWindowDrawList();
                const auto p=ImGui::GetCursorScreenPos();
                const float w=ImGui::GetContentRegionAvail().x;
                draw.AddLine(p,{p.x+w,p.y},Border);
                Text(draw,{p.x+4,p.y+8},16,Caption,"Collections",true);
                ImGui::Dummy({std::max(30.f,w-31),29});ImGui::SameLine();
                if(Tool("plus",Glyph::Plus,nullptr,"New collection from selection",Fill::Quiet,25,25)) NewSet(false);
                std::string removeSet,removeSearch;
                for(const auto& [name,members]:m_Dialogs.m_Collections)
                {
                    ImGui::PushID(name.c_str());
                    const auto q=ImGui::GetCursorScreenPos();
                    const auto key="@"+name;
                    if(ImGui::Selectable("##set",m_Folder==key,0,{0,24}))
                    {
                        m_Filter.fill(0);m_Type=0;Navigate(key);
                    }
                    Icon(draw,Glyph::AssetStack,{q.x+14,q.y+12},16,Violet);
                    Text(draw,{q.x+29,q.y+4},16,Ink,name.c_str(),false,w-66);
                    Text(draw,{q.x+w-30,q.y+4},15,Muted,std::to_string(members.size()).c_str());
                    ImGui::SetItemTooltip("%s    %zu saved references",name.c_str(),members.size());
                    if(ImGui::BeginPopupContextItem("Actions"))
                    {
                        if(ImGui::MenuItem("Remove collection")) removeSet=name;
                        ImGui::TextDisabled("Source assets are kept.");
                        ImGui::EndPopup();
                    }
                    ImGui::PopID();
                }
                if(m_Dialogs.m_Collections.empty()) ImGui::TextDisabled("Use + to create a set");
                if(!m_Dialogs.m_SavedSearches.empty()) ImGui::SeparatorText("Saved searches");
                for(const auto& [name,query]:m_Dialogs.m_SavedSearches)
                {
                    const auto key="query/"+name;
                    ImGui::PushID(key.c_str());
                    const auto q=ImGui::GetCursorScreenPos();
                    if(ImGui::Selectable("##search",query==m_Filter.data(),0,{0,24}))
                    {
                        Navigate("");
                        m_Type=0;m_Filter.fill(0);
                        std::copy_n(query.c_str(),std::min(query.size(),m_Filter.size()-1),m_Filter.data());
                    }
                    Icon(draw,Glyph::Search,{q.x+14,q.y+12},15,Blue);
                    Text(draw,{q.x+29,q.y+4},16,Ink,name.c_str(),false,w-34);
                    ImGui::SetItemTooltip("%s",query.c_str());
                    if(ImGui::BeginPopupContextItem("Actions"))
                    {
                        if(ImGui::MenuItem("Remove saved search")) removeSearch=name;
                        ImGui::EndPopup();
                    }
                    ImGui::PopID();
                }
                if(!removeSet.empty() || !removeSearch.empty())
                {
                    if(!removeSet.empty())
                    {
                        if(m_Folder=="@"+removeSet) Navigate("");
                        m_Dialogs.m_Collections.erase(removeSet);
                        std::erase(m_Back,"@"+removeSet);
                        std::erase(m_Forward,"@"+removeSet);
                    }
                    if(!removeSearch.empty()) m_Dialogs.m_SavedSearches.erase(removeSearch);
                    m_Dialogs.SaveProjectTools();
                }
            }

            bool m_StartMaterial=false;
            Ant::Asset::AssetReference m_ParentMaterial;
            std::array<char,128> m_MaterialName{};
            std::string m_CreateError,m_CreateFolder;

            void StartMaterial(const EditorAssetEntry* source)
            {
                using namespace Ant::Asset;
                const auto& roots=m_Context.GetProjectContext().GetContentRoots();
                if(roots.empty()) return;
                m_ParentMaterial=source ? AssetReference::FromIdAndPath(source->m_Data.m_Id,source->m_Data.m_Path,AssetType::Material)
                                        : AssetReference{};
                m_CreateFolder=Collection() || m_Folder.empty() || m_Folder=="*" ? "asset://"+roots.front().m_Name+"/Materials" : m_Folder;
                if (source) m_CreateFolder=source->m_AssetPathText.substr(0,source->m_AssetPathText.find_last_of('/'));
                std::snprintf(m_MaterialName.data(),m_MaterialName.size(),"%s",
                              source?("MI_"+source->m_DisplayName).c_str():"M_Surface");
                m_CreateError.clear();
                m_StartMaterial=true;
            }

            void DrawCreateMaterial()
            {
                using namespace UI;
                constexpr const char* title="Create material";
                if(std::exchange(m_StartMaterial,false)) ImGui::OpenPopup(title);
                if(!ImGui::BeginPopupModal(title,nullptr,ImGuiWindowFlags_AlwaysAutoResize)) return;
                if(m_ParentMaterial.IsValid())
                    ImGui::TextWrapped("Parent   %s",m_ParentMaterial.GetAssetPath().ToString().c_str());
                ImGui::TextDisabled("%s",m_CreateFolder.c_str());
                if(ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
                ImGui::SetNextItemWidth(382);
                const bool enter=ImGui::InputTextWithHint("##name","Material name",m_MaterialName.data(),
                    m_MaterialName.size(),ImGuiInputTextFlags_AutoSelectAll|ImGuiInputTextFlags_EnterReturnsTrue);
                if(ImGui::IsItemEdited()) m_CreateError.clear();
                const std::string name=m_MaterialName.data();
                const bool usable=!name.empty() && name.find_first_of("/\\:")==std::string::npos &&
                    name.front()!=' ' && name.back()!=' ' && name.front()!='.' && name.back()!='.';
                ImGui::PushTextWrapPos(387);
                if(!m_CreateError.empty()) ImGui::TextColored({1,.47f,.37f,1},"%s",m_CreateError.c_str());
                else ImGui::TextDisabled("Creates an .antmat and its .antmeta alongside it.");
                ImGui::PopTextWrapPos();
                if(Tool("cancel",Glyph::Close,"Cancel",nullptr,Fill::Quiet) || ImGui::IsKeyPressed(ImGuiKey_Escape))
                    ImGui::CloseCurrentPopup();
                ImGui::SameLine(227);
                ImGui::BeginDisabled(!usable);
                if((Tool("create",Glyph::Plus,"Create",nullptr,Fill::Primary,156,30) || enter) && usable)
                {
                    const auto target=Ant::Asset::AssetPath::Parse(m_CreateFolder+"/"+name+".antmat");
                    if(!target) m_CreateError="Choose a valid asset name.";
                    else
                    {
                        const auto file=m_Context.GetProjectContext().ResolveAssetPath(target.GetValue());
                        if(!file.IsValid()) m_CreateError=file.GetErrorMessage();
                        else
                        {
                            const auto material=m_Context.CreateMaterial(file.m_Path,m_ParentMaterial);
                            if(!material) m_CreateError=material.GetError();
                            else
                            {
                                m_Dialogs.m_ContentDrawer=false;
                                m_Selection.Set(target.GetValue().ToString());
                                m_Context.AssetViewer().Request(m_Selection.Primary());
                                m_Type=0;m_Filter.fill(0);Navigate(m_CreateFolder);
                                ImGui::CloseCurrentPopup();
                            }
                        }
                    }
                }
                ImGui::EndDisabled();
                ImGui::EndPopup();
            }

            void Navigate(std::string folder)
            {
                if(folder==m_Folder) return;
                m_Back.push_back(m_Folder);
                if(m_Back.size()>64) m_Back.erase(m_Back.begin());
                m_Forward.clear();
                m_Folder=std::move(folder);
            }

            void Sources(float width,const std::vector<EditorAssetEntry>& entries,std::uint64_t revision)
            {
                using namespace UI;
                if(m_FolderRevision!=revision)
                {
                    m_Paths.clear();
                    for(const auto& item:entries)
                    {
                        const auto& path=item.m_AssetPathText;
                        for(auto k=path.find('/',8);k!=path.npos;k=path.find('/',k+1))
                            ++m_Paths[path.substr(0,k)];
                    }
                    m_FolderRevision=revision;
                }
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{6,4});
                ImGui::PushStyleColor(ImGuiCol_ChildBg,Strip);
                ImGui::BeginChild("Sources",{width,0},ImGuiChildFlags_AlwaysUseWindowPadding);
                ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,{3,2});
                auto& draw=*ImGui::GetWindowDrawList();
                auto row=[&](const std::string& key,const char* title,int depth,std::size_t count,Glyph icon,ImU32 tint) {
                    auto a=ImGui::GetCursorScreenPos();
                    float w=ImGui::GetContentRegionAvail().x;
                    ImGui::PushID(key.c_str());
                    if(ImGui::Selectable("##source",m_Folder==key,0,{0,23})) Navigate(key);
                    const float x=std::min(w*.48f,depth*13.f)+4;
                    Icon(draw,icon,{a.x+x+10,a.y+11.5f},17,tint);
                    Text(draw,{a.x+x+26,a.y+3},16,Ink,title,m_Folder==key,std::max(8.f,w-66-x));
                    Text(draw,{a.x+w-29,a.y+4},14,m_Folder==key?Ink:Muted,std::to_string(count).c_str());
                    if(ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("%s",key.empty()?"Content":key.c_str());
                    ImGui::PopID();
                };
                row("","Content",0,entries.size(),Glyph::Layers,Blue);
                row("*","Favorites",0,m_Dialogs.m_AssetFavorites.size(),Glyph::Star,Amber);
                for(const auto& [path,count]:m_Paths)
                {
                    const auto name=path.substr(path.find_last_of('/')+1);
                    const auto depth=std::count(path.begin(),path.end(),'/')-2;
                    if(depth==0 && path=="asset://Game") continue;
                    row(path,name.c_str(),static_cast<int>(depth),count,
                        path==m_Folder?Glyph::FolderOpen:Glyph::Folder,IM_COL32(139,182,232,255));
                }
                CollectionSources();
                ImGui::PopStyleVar();
                ImGui::EndChild();
                ImGui::PopStyleVar();
                ImGui::PopStyleColor();
                ImGui::SameLine();
            }

            static std::filesystem::path PathFromInput(const auto& input)
            {
                return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(input.data())));
            }

            void DrawImport()
            {
                if (!ImGui::BeginPopupModal("Import Content", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
                ImGui::InputText("glTF, GLB, or PNG", m_Source.data(), m_Source.size());
                ImGui::InputText("Project content directory", m_Destination.data(), m_Destination.size());
                ImGui::InputText("Identity mapping (optional)", m_Mapping.data(), m_Mapping.size());
                ImGui::Checkbox("Linear PNG", &m_LinearTexture);
                ImGui::BeginDisabled(m_Source.front() == '\0' || m_Destination.front() == '\0');
                if (ImGui::Button("Import"))
                {
                    const auto status = ImportContent();
                    ImGui::CloseCurrentPopup();
                    m_Dialogs.Report(status);
                }
                ImGui::EndDisabled();
                ImGui::SameLine();
                if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }

            Ant::Status ImportContent()
            {
                const auto& project = m_Context.GetProjectContext();
                auto destination = PathFromInput(m_Destination);
                if (destination.is_relative()) destination = project.GetProjectRoot() / destination;
                destination = Ant::Project::NormalizeProjectPath(destination);
                const auto logical = project.MakeAssetPath(destination);
                if (!logical.IsValid())
                    return Ant::Status::Failure(logical.GetErrorMessage());
                const auto imported = Ant::ContentImport::Import({PathFromInput(m_Source), std::move(destination),
                    PathFromInput(m_Mapping), m_LinearTexture, logical.m_Path.ToString()});
                if (!imported.m_bPublished)
                    return Ant::Status::Failure(imported.m_ErrorMessage);
                const auto rescanned = m_Context.RescanProject();
                return rescanned.IsValid() ? Ant::Status::Success() :
                    Ant::Status::Failure("content was imported; project rescan failed: " + rescanned.GetErrorMessage());
            }

            std::array<char, 1024> m_Source{}, m_Destination{}, m_Mapping{};
            std::array<char,256> m_Filter{};
            int m_Type=0;
            bool m_LinearTexture = false;
            std::filesystem::path m_Project,m_RequestTab;
            bool m_WasDrawer=false;
            std::vector<std::string> m_Back,m_Forward;
            std::map<std::string,std::size_t> m_Paths;
            std::uint64_t m_FolderRevision=0;

            std::string m_Folder,m_LastFolder,m_LastFilter;
            std::vector<std::size_t> m_Visible;
            std::uint64_t m_Revision=0;
            int m_LastType=-1;
#endif
            void Inspect(const EditorAssetEntry& entry)
            {
                m_Dialogs.m_ContentDrawer=false;
                m_Dialogs.m_FocusAssetSearch=false;
                m_Context.AssetViewer().Request(entry.m_AssetPathText);
            }
            void Activate(const EditorAssetEntry& entry, Ant::Scene::SceneObjectId assignTo)
            {
                if (!assignTo.IsValid() && (entry.m_Type==Ant::Asset::AssetType::Material ||
                    entry.m_Type==Ant::Asset::AssetType::Texture))
                {
                    Inspect(entry);
                    return;
                }
                if (entry.m_Type == Ant::Asset::AssetType::Scene)
                {
                    m_Dialogs.Open(entry.m_Path);
                    return;
                }
                const auto reference = Ant::Asset::AssetReference::FromIdAndPath(
                    entry.m_Data.m_Id, entry.m_Data.m_Path, entry.m_Type);
                if (assignTo.IsValid())
                {
                    m_Dialogs.Report(m_Context.GetDocument().SetProperty(assignTo,
                        entry.m_Type == Ant::Asset::AssetType::StaticMesh ? "StaticMesh" : "Material",
                        Ant::Reflection::PropertyValue::FromAssetReference(reference.ToSerializedString())));
                }
                else if (entry.m_Type == Ant::Asset::AssetType::StaticMesh)
                {
                    m_Dialogs.Report(m_Context.GetDocument().CreateMeshActor(reference));
                }
                else if (entry.m_Type == Ant::Asset::AssetType::Prefab)
                {
                    m_Dialogs.Report(m_Context.GetDocument().PlacePrefab(reference));
                }
                else
                {
                    const auto load = m_Context.GetAssetBrowserModel().PreviewAsset(entry);
                    if (!load.m_bSuccess) m_Dialogs.Report(Ant::Status::Failure(load.m_ErrorMessage));
                }
                m_Context.GetAssetBrowserModel().Refresh();
            }

            EditorContext& m_Context;
            EditorSceneDialogs& m_Dialogs;
        };
    }

    Ant::UniquePtr<Ant::DebugUI::IDebugUIPanel> CreateAssetBrowserPanel(EditorContext& context, EditorSceneDialogs& dialogs)
    {
        return Ant::MakeUnique<AssetBrowserPanel>(context, dialogs);
    }
}
