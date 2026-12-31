#include "EditorImGuiPanels.h"
#include "EditorImGuiTrace.h"
#include "DebugUIPanel.h"
#include "EditorAssetViewer.h"
#include "EditorWorkbench.h"
#include "EditorMaterialGraphPanel.h"
#include "EditorContext.h"
#include "EditorProjectBrowser.h"
#include "EditorSceneDialogs.h"
#include "EditorThumbnails.h"
#include "EditorTextureInspector.h"
#include <utility>
#include "EditorUI.h"
#include "EditorViewportComparison.h"
#include "MaterialAsset.h"
#include "StaticMeshAsset.h"
#include "TextureAsset.h"
#include "Math/Float16.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#if defined(_WIN32)
#include <imgui.h>
#include <imgui_internal.h>
#endif

namespace Ant::Editor
{
    namespace
    {
        using namespace Ant::Asset;
#if defined(_WIN32)
        using namespace UI;
        constexpr auto fixedPane=ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
            ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNavFocus;

        const char* Label(AssetType type)
        {
            return type==AssetType::Material ? "Material" : type==AssetType::Texture ? "Texture" : "Mesh";
        }
        Glyph Symbol(AssetType type)
        {
            return type==AssetType::Material ? Glyph::Material : type==AssetType::Texture ? Glyph::Texture : Glyph::Cube;
        }
        ImU32 Color(AssetType type)
        {
            return type==AssetType::Material ? Violet : type==AssetType::Texture ? Lime : Blue;
        }

        void Fact(const char* key,const std::string& value)
        {
            auto& draw=*ImGui::GetWindowDrawList();
            const auto p=ImGui::GetCursorScreenPos();
            const auto w=ImGui::GetContentRegionAvail().x;
            Text(draw,p,16,Muted,key,false,w*.48f);
            Text(draw,{p.x+w*.5f,p.y},16,Ink,value.c_str(),true,w*.5f);
            ImGui::Dummy({w,20});
            ImGui::SetItemTooltip("%s",value.c_str());
        }
        std::string Number(double value,const char* units="")
        {
            char text[80]{};
            std::snprintf(text,sizeof(text),"%.3g%s",value,units);
            return text;
        }
#endif

        class EditorAssetPanel final : public Ant::DebugUI::IDebugUIPanel
        {
        public:
            EditorAssetPanel(EditorContext& context,EditorSceneDialogs& dialogs)
                :m_Context(context),m_Dialogs(dialogs),m_View(context.AssetViewer()) {}
            std::string_view GetName() const noexcept override {return "Asset Viewer";}
            void Draw(const Ant::DebugUI::DebugUIFrameContext& frame) override
            {
#if defined(_WIN32)
                if(!m_View.Active())
                {
                    m_Back.clear();
                    m_Forward.clear();
                    return;
                }
                if(!m_Dialogs.m_StampTool.empty()) m_Dialogs.StopPlacement();
                const auto* vp=ImGui::GetMainViewport();
                const auto size=vp->Size;
                const auto start=vp->Pos;
                const bool compact=size.x<1130;
                const float lower=std::min(265.f,size.x*.38f);
                const float upper=std::max(lower,size.x-std::min(492.f,size.x*.54f));
                const auto preferred=m_View.m_ShowGraph?m_GraphSize:m_DetailSize;
                const auto ideal=m_View.InLevel() && m_View.m_ShowGraph?
                    std::clamp(size.x*.327f,272.f,640.f):std::clamp(size.x*.235f,265.f,406.f);
                const auto sidebar=std::floor(std::clamp(preferred>0?preferred:ideal,lower,upper));
                const auto width=std::max(1.f,size.x-sidebar-4);
                const auto height=std::max(1.f,size.y-97);
                const auto& item=m_View.Entry();
                if (m_Revision!=m_View.Revision())
                {
                    m_Revision=m_View.Revision();
                    m_Resize=0;
                    m_LightDrag=false;
                    if(m_View.m_ShowGraph) m_Graph.Open();
                    m_Image={};
                    m_Image.native=std::exchange(m_View.m_NativeTexture,false);
m_Orbit=m_Panning=false;
                    m_Search.fill(0);
                    m_Undo.clear(); m_Redo.clear();
                    m_Adjusting=false;
                    if(auto* cache=m_Context.GetProjectBrowser().Thumbnails())
                        cache->SetSources(m_Context.GetAssetBrowserModel().GetEntries());
                }
                if(auto* cache=m_Context.GetProjectBrowser().Thumbnails()) cache->Flush();
                ImGui::SetNextWindowPos(start);
                ImGui::SetNextWindowSize(size);
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{0,0});
                ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize,0);
                ImGui::PushStyleColor(ImGuiCol_WindowBg,Canvas);
                ImGui::Begin("##AssetDocument",nullptr,fixedPane);
                ImGui::PopStyleColor();
                ImGui::PopStyleVar(2);
                if(m_Dialogs.m_DockId) ImGui::DockSpace(m_Dialogs.m_DockId,{},ImGuiDockNodeFlags_KeepAliveOnly);
                auto& draw=*ImGui::GetWindowDrawList();
                const auto at=[&](float x,float y){return ImVec2(start.x+x,start.y+y);};
                draw.AddRectFilled(start,at(size.x,33),Canvas);
                draw.AddRectFilled(at(0,33),at(size.x,71),Header);
                draw.AddRectFilled(at(0,size.y-26),at(size.x,size.y),Header);
                Icon(draw,Glyph::Mark,at(25,17),24,Blue);
                Text(draw,at(46,7),18,Ink,"AntEditor",true);
                ImGui::SetCursorPos({143,3});
                if(Tool("level",Glyph::Scene,"Level","Return to level   Esc",Fill::Quiet,90,28))
                    m_View.RequestLevel();
                DrawAssetTabs(m_View,242,size.x-178,33,true);
                TabShortcuts(m_View);
                Text(draw,at(size.x-164,8),16,Muted,m_Context.GetProjectContext().GetProjectName().c_str(),true,150);
                ImGui::SetCursorPos({10,38});
                ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,{4,4});
                auto history=[&](Glyph icon,const char* name,auto& from,auto& to){
                    ImGui::BeginDisabled(from.empty());
                    if(Tool(name,icon,nullptr,name,Fill::Quiet,28,28))
                    {
                        to.push_back(item.m_AssetPathText);
                        m_View.Request(from.back());
                        from.pop_back();
                    }
                    ImGui::EndDisabled();
                    ImGui::SameLine();
                };
                history(Glyph::Undo,"Back",m_Back,m_Forward);
                history(Glyph::Redo,"Forward",m_Forward,m_Back);
                if(Tool("browser",Glyph::FolderOpen,compact?nullptr:"Browse","Locate in content browser",Fill::Quiet,0,28))
                {
                    m_Dialogs.RevealAsset(item.m_AssetPathText);
                    m_View.RequestLevel();
                }
                ImGui::SameLine();
                if(Tool("picker",Glyph::Search,compact?nullptr:"Open asset","Inspect another asset",Fill::Quiet,0,28))
                    ImGui::OpenPopup("Choose asset");
                Picker();
                ImGui::SameLine();
                Divider(20);
                ImGui::SameLine();
                const bool keys=!ImGui::GetIO().WantTextInput && !ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup);
                if(keys && !m_Resize && !(m_View.m_ShowGraph && m_Graph.EditingCanvas()) && ImGui::IsKeyPressed(ImGuiKey_Escape,false)) m_View.RequestLevel();
                if(Tool("fit",Glyph::Focus,"Fit","Frame asset   F",Fill::Quiet,0,28) ||
                   (keys && !ImGui::GetIO().KeyMods && ImGui::IsKeyPressed(ImGuiKey_F,false)))
                    {m_View.Reframe();m_Image.pan={};}
                ImGui::SameLine();
                if(m_View.Texture())
                {
                    m_Image.Toolbar(keys,compact);
                }
                else if(!m_View.InLevel())
                {
                    if(Tool("spin",Glyph::Rotate,compact && m_View.Material()?nullptr:"Turntable","Rotate camera around the asset",
                            m_View.m_Turntable?Fill::Active:Fill::Raised,0,28))
                        m_View.m_Turntable=!m_View.m_Turntable;
                    ImGui::SameLine();
                }
                if(m_View.Material())
                {
                    if(Action("scene-preview",Glyph::Scene,"In level","Preview using the current level and lights   L",
                            m_View.InLevel()?Blue:Caption,m_View.InLevel()?Fill::Active:Fill::Raised,93,false,28) ||
                       (keys && !ImGui::GetIO().KeyMods && ImGui::IsKeyPressed(ImGuiKey_L,false)))
                        m_View.RequestLevelPreview(!m_View.InLevel());
                    ImGui::SameLine();
                    ImGui::BeginDisabled(!m_View.IsDirty());
                    Action("before",Glyph::Eye,compact?nullptr:"Before","Hold to see the saved surface   B",
                           m_View.ComparingSaved()?Amber:Caption,m_View.ComparingSaved()?Fill::Active:Fill::Quiet,
                           compact?31.f:83.f,false,28);
                    m_View.CompareSaved(ImGui::IsItemActive() || (keys && !ImGui::GetIO().KeyMods && ImGui::IsKeyDown(ImGuiKey_B)));
                    ImGui::EndDisabled();
                    ImGui::SameLine();
                }
                if(m_View.GraphEditable())
                {
                    if(Tool("nodes",Glyph::GraphNodes,"Graph","Edit the material graph",m_View.m_ShowGraph?Fill::Active:Fill::Raised,0,28))
                    {
                        m_View.m_ShowGraph=!m_View.m_ShowGraph;
                        if(m_View.m_ShowGraph) m_Graph.Open();
                        m_Undo.clear();m_Redo.clear();
                    }
                    ImGui::SameLine();
                }
                const bool graph=m_View.m_ShowGraph && m_View.GraphEditable();
                if(graph || !m_View.GraphSource().empty())
                {
                    ImGui::BeginDisabled(!m_View.IsDirty());
                    if(Tool("revert",Glyph::Refresh,compact?nullptr:"Revert","Revert to saved material",Fill::Quiet,0,28))
                    {
                        m_View.RevertMaterial();
                        m_Graph.Open();
                    }
                    ImGui::SameLine();
                    if(Tool("apply",Glyph::Save,"Save","Save material   Ctrl+S",Fill::Primary,0,28) ||
                        (keys && m_View.IsDirty() && ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_S,false)))
                        if(Save()) m_Graph.Saved();
                    ImGui::EndDisabled();
                    ImGui::SameLine();
                }
                if(!m_View.Texture())
                {
                    const float right=size.x-(compact?95:285);
                    ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(),right));
                    if(Action("comparison",Glyph::Split,compact?nullptr:"Compare","Capture or toggle the viewport split   F8",
                        m_Context.m_Comparison.visible?Blue:Caption,
                        m_Context.m_Comparison.visible?Fill::Active:Fill::Quiet,compact?31.f:107.f,false,28))
                        m_Context.m_Comparison.Toggle();
                    ImGui::SameLine();
                }
                ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(),size.x-(compact?57:171)));
                if(Tool("copy",Glyph::Copy,compact?nullptr:"Copy asset path","Copy logical asset path",Fill::Quiet,0,28))
                    ImGui::SetClipboardText(item.m_AssetPathText.c_str());
                ImGui::PopStyleVar();
                ImGui::SetCursorPos({0,71});
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{0,0});
                const float studioW=graph?sidebar:width;
                const float shelf=graph && !m_View.InLevel()?42.f:0.f;
                const auto minHeight=std::min(height*.4f,shelf+116.f);
                const auto maxHeight=std::max(minHeight,height-134.f);
                const auto idealHeight=m_View.InLevel()?std::min(sidebar*.67f,height*.57f):
                    std::min(sidebar*.95f,height*.46f)+shelf;
                const auto paneHeight=graph?std::floor(std::clamp(m_PreviewShare>0?height*m_PreviewShare:
                    idealHeight,minHeight,maxHeight)):height;
                const auto studioH=std::max(.5f,paneHeight-shelf);
                if(shelf)
                {
                    ImGui::BeginChild("Studio controls",{studioW,shelf},0,ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoScrollWithMouse);
                    StudioTools(studioW,true);
                    ImGui::EndChild();
                    ImGui::SetCursorPos({0,71+shelf});
                }
                ImGui::BeginChild("Asset canvas",{studioW,studioH},0,ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoScrollWithMouse);
                ImGui::PopStyleVar();
                CanvasView(frame,studioW,studioH,keys);
                ImGui::EndChild();
                ImGui::SetCursorPos(graph?ImVec2(0,75+paneHeight):ImVec2(width+4,71));
                ImGui::PushStyleColor(ImGuiCol_ChildBg,Surface);
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{14,12});
                ImGui::BeginChild(graph?"Graph Details":"Asset Details",{sidebar,graph?height-paneHeight-4:height},
                    ImGuiChildFlags_AlwaysUseWindowPadding);
                if(ImGui::IsWindowAppearing()) ImGui::SetScrollY(0);
                if(graph) m_Graph.Inspect();
                else Details(keys);
                ImGui::EndChild();
                ImGui::PopStyleVar();
                ImGui::PopStyleColor();
                if(graph)
                {
                    ImGui::SetCursorPos({sidebar+4,71});
                    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{0,0});
                    ImGui::BeginChild("Material Graph",{width,height},0,ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoScrollWithMouse);
                    ImGui::PopStyleVar();
                    m_Graph.Canvas({width,height},keys);
                    ImGui::EndChild();
                }
                Splitters(start,size,graph,sidebar,height,lower,upper,paneHeight,minHeight,maxHeight);
                Icon(draw,Symbol(item.m_Type),at(18,size.y-13),15,Color(item.m_Type));
                Text(draw,at(35,size.y-22),16,Ink,item.m_AssetPathText.c_str(),false,size.x*.59f);
                Text(draw,at(size.x-197,size.y-22),16,Muted,"Esc    Return to level",true,192);
                if(m_View.IsDirty()) Text(draw,at(size.x-374,size.y-22),16,Amber,"Unsaved material",true);
                SavePrompt();
                ImGui::End();
#else
                (void)frame;
#endif
            }

        private:
            EditorContext& m_Context;
            EditorSceneDialogs& m_Dialogs;
            EditorAssetViewer& m_View;
#if defined(_WIN32)
            EditorMaterialGraphPanel m_Graph{m_Context};
            std::vector<std::string> m_Back,m_Forward;
            std::array<char,160> m_Search{},m_TextureSearch{};
            EditorTextureInspector m_Image;
            std::uint64_t m_Revision=0;
            bool m_Orbit=false,m_Panning=false,m_LightDrag=false;

            std::vector<EditorMaterialAppearance> m_Undo,m_Redo;
            bool m_Adjusting=false;

            bool Save()
            {
                const auto result=m_View.SaveMaterial();
                if(!result)
                {
                    m_View.m_Error=result.GetError();
                    return false;
                }
                m_Undo.clear();m_Redo.clear();
                if(auto* cache=m_Context.GetProjectBrowser().Thumbnails())
                    cache->SetSources(m_Context.GetAssetBrowserModel().GetEntries());
                return true;
            }

            void SavePrompt()
            {
                constexpr const char* name="Save material changes?";
                if(m_View.HasSavePrompt() && !ImGui::IsPopupOpen(name)) ImGui::OpenPopup(name);
                if(!ImGui::BeginPopupModal(name,nullptr,ImGuiWindowFlags_AlwaysAutoResize)) return;
                ImGui::Text("%s has unsaved changes.",m_View.Entry().m_DisplayName.c_str());
                ImGui::TextDisabled("Saving updates every object that uses this material.");
                if(!m_View.m_Error.empty()) ImGui::TextWrapped("%s",m_View.m_Error.c_str());
                if(Tool("save",Glyph::Save,"Save",nullptr,Fill::Primary,102,30) && Save()) ImGui::CloseCurrentPopup();
                ImGui::SameLine();
                if(Tool("discard",Glyph::Undo,"Discard",nullptr,Fill::Raised,109,30))
                {
                    m_View.RevertMaterial(); ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine();
                if(Tool("cancel",Glyph::Close,"Cancel",nullptr,Fill::Quiet,100,30) ||
                   ImGui::IsKeyPressed(ImGuiKey_Escape,false))
                {
                    m_View.CancelNavigation();
                    m_Dialogs.m_RevealAsset.clear();
                    m_Dialogs.m_ContentDrawer=false;
                    ImGui::CloseCurrentPopup();
                }
                ImGui::EndPopup();
            }

            void StepMaterial(const EditorMaterialAppearance& before,const Ant::Status& result,bool continuous)
            {
                if(!result) {m_View.m_Error=result.GetError();return;}
                if(m_View.Appearance()==before) return;
                if(!continuous || !m_Adjusting) m_Undo.push_back(before);
                if(m_Undo.size()>80) m_Undo.erase(m_Undo.begin());
                m_Redo.clear();
                m_Adjusting=continuous;
            }

            void TextureSlots()
            {
                const auto before=m_View.Appearance();
                auto values=before;
                const auto& assets=m_Context.GetAssetBrowserModel().GetEntries();
                auto* thumbs=m_Context.GetProjectBrowser().Thumbnails();
                const char* labels[]={"Base color","Normal","Occlusion, roughness, metallic"};
                for(std::size_t i=0;i<values.textures.size();++i)
                {
                    ImGui::PushID(int(i));
                    auto& ref=values.textures[i];
                    const auto path=ref.GetAssetPath().ToString();
                    const auto found=std::ranges::find(assets,path,&EditorAssetEntry::m_AssetPathText);
                    const bool has=found!=assets.end();
                    const auto p=ImGui::GetCursorScreenPos();
                    const float w=ImGui::GetContentRegionAvail().x;
                    auto& d=*ImGui::GetWindowDrawList();
                    const bool edit=m_View.Editable() && m_View.GraphSource().empty();
                    const float box=w-(edit?34.f:0.f);
                    const auto change=[&]{
                        m_TextureSearch.fill(0);
                        ImGui::OpenPopup("Choose texture");
                    };
                    if(ImGui::InvisibleButton("##texture",{box,49},ImGuiButtonFlags_EnableNav))
                    {
                        if(has) Visit(path);
                        else if(edit) change();
                    }
                    d.AddRectFilled(p,{p.x+box,p.y+49},ImGui::IsItemHovered()?Hover:Layer,4);
                    d.AddRectFilled({p.x+3,p.y+3},{p.x+58,p.y+46},Field,3);
                    if(!has || !thumbs || !thumbs->Draw(*found,{p.x+4,p.y+4},{53,41}))
                        Icon(d,Glyph::Texture,{p.x+30,p.y+24},20,has?Lime:Muted);
                    const char* name=has?found->m_DisplayName.c_str():ref.IsValid()?"Unavailable":"None";
                    Text(d,{p.x+67,p.y+4},17,has?Ink:Muted,name,true,box-74);
                    Text(d,{p.x+67,p.y+25},15,Muted,labels[i],false,box-74);
                    ImGui::SetItemTooltip("%s\n%s",labels[i],has?path.c_str():"Unassigned");
                    if(edit)
                    {
                        ImGui::SameLine(0,3);
                        if(Tool("pick",Glyph::Chevron,nullptr,"Replace or clear this texture",Fill::Raised,30,49)) change();
                    }
                    ImGui::SetNextWindowSize({330,348},ImGuiCond_Appearing);
                    if(ImGui::BeginPopup("Choose texture"))
                    {
                        ImGui::TextDisabled("%s",labels[i]);
                        Search("find-texture",m_TextureSearch.data(),m_TextureSearch.size(),
                               "Filter textures",ImGui::GetContentRegionAvail().x,ImGui::IsWindowAppearing());
                        if(ImGui::Selectable("None",!ref.IsValid())) ref={};
                        ImGui::Separator();
                        const ImGuiTextFilter filter(m_TextureSearch.data());
                        for(const auto& entry:assets)
                        {
                            if(entry.m_Type!=AssetType::Texture || !filter.PassFilter(entry.m_AssetPathText.c_str())) continue;
                            ImGui::PushID(entry.m_AssetPathText.c_str());
                            const auto q=ImGui::GetCursorScreenPos();
                            if(ImGui::Selectable("##assign",path==entry.m_AssetPathText,0,{0,36}))
                                ref=AssetReference::FromIdAndPath(entry.m_Data.m_Id,entry.m_Data.m_Path,entry.m_Type);
                            if(ImGui::IsItemVisible())
                            {
                                auto& list=*ImGui::GetWindowDrawList();
                                if(!thumbs || !thumbs->Draw(entry,{q.x+3,q.y+1},{43,34}))
                                    Icon(list,Glyph::Texture,{q.x+24,q.y+18},16,Lime);
                                Text(list,{q.x+54,q.y+8},17,Ink,entry.m_DisplayName.c_str(),false,215);
                                ImGui::SetItemTooltip("%s",entry.m_AssetPathText.c_str());
                            }
                            ImGui::PopID();
                        }
                        ImGui::EndPopup();
                    }
                    ImGui::PopID();
                }
                if(values!=before) StepMaterial(before,m_View.PreviewMaterial(values),false);
            }

            void Appearance(bool keys)
            {
                ImGui::SeparatorText(m_View.Material()->GetParent().IsValid()?"Material instance":"Material");
                const auto before=m_View.Appearance();
                auto values=before;
                ImGui::BeginDisabled(!m_View.Editable());
                ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
                bool changed=ImGui::ColorEdit4("##color",values.color.data(),
                    ImGuiColorEditFlags_Float|ImGuiColorEditFlags_AlphaBar|ImGuiColorEditFlags_AlphaPreviewHalf);
                changed|=Parameter("Metallic",values.metallic,0,1);
                changed|=Parameter("Roughness",values.roughness,0,1);
                changed|=Parameter("Normal",values.normalScale,0,4);
                ImGui::PushStyleColor(ImGuiCol_Header,Layer);
                if(ImGui::CollapsingHeader("Specular, clear coat & emission"))
                {
                    changed|=Parameter("Specular",values.specular,0,1);
                    changed|=Parameter("Clear coat",values.coat,0,1);
                    changed|=Parameter("Coat rough.",values.coatRoughness,0,1);
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextDisabled("Emission");
                    ImGui::SameLine(0,12);
                    ImGui::SetNextItemWidth(-1);
                    changed|=ImGui::ColorEdit3("##emissive",values.emissive.data(),
                                               ImGuiColorEditFlags_HDR|ImGuiColorEditFlags_Float);
                }
                ImGui::PopStyleColor();
                if(changed) StepMaterial(before,m_View.PreviewMaterial(values),true);
                if(!ImGui::IsAnyItemActive()) m_Adjusting=false;
                const auto undo=[&](auto& from,auto& to,const char* label,Glyph icon,ImGuiKey key){
                    ImGui::BeginDisabled(from.empty());
                    const bool activate=Tool(label,icon,nullptr,label,Fill::Quiet,26,27) ||
                        (keys && ImGui::Shortcut(ImGuiMod_Ctrl|key,ImGuiInputFlags_RouteGlobal));
                    if(activate && !from.empty())
                    {
                        const auto current=m_View.Appearance();
                        if(const auto result=m_View.PreviewMaterial(from.back());result)
                        {
                            to.push_back(current);
                            from.pop_back();
                        }
                        else m_View.m_Error=result.GetError();
                    }
                    ImGui::EndDisabled();
                    ImGui::SameLine();
                };
                undo(m_Undo,m_Redo,"Undo   Ctrl+Z",Glyph::Undo,ImGuiKey_Z);
                undo(m_Redo,m_Undo,"Redo   Ctrl+Y",Glyph::Redo,ImGuiKey_Y);
                ImGui::BeginDisabled(!m_View.IsDirty());
                if(Tool("reset",Glyph::Refresh,"Revert","Reset to saved material",Fill::Raised,82,27))
                {
                    m_Undo.push_back(m_View.Appearance());
                    m_View.RevertMaterial();m_Redo.clear();
                }
                ImGui::SameLine();
                if((Tool("save",Glyph::Save,"Save","Save material   Ctrl+S",Fill::Primary,75,27) ||
                    (keys && ImGui::Shortcut(ImGuiMod_Ctrl|ImGuiKey_S,ImGuiInputFlags_RouteGlobal))) && m_View.IsDirty())
                    Save();
                ImGui::EndDisabled();
                if(m_View.Material()->GetParent().IsValid() &&
                   Tool("inherit",Glyph::Undo,"Inherit appearance","Restore these parameters and texture slots from the parent",
                        Fill::Raised,167,25))
                {
                    const auto current=m_View.Appearance();
                    StepMaterial(current,m_View.InheritAppearance(),false);
                }
                ImGui::EndDisabled();
                if(!m_View.Editable()) ImGui::TextDisabled("Read-only import");
            }

            void Visit(const std::string& path)
            {
                if(path==m_View.Entry().m_AssetPathText) return;
                m_Back.push_back(m_View.Entry().m_AssetPathText);
                if(m_Back.size()>64) m_Back.erase(m_Back.begin());
                m_Forward.clear();
                m_View.Request(path);
            }
            void Picker()
            {
                if(!ImGui::BeginPopup("Choose asset")) return;
                Search("assets",m_Search.data(),m_Search.size(),"Search mesh, texture or material",360,ImGui::IsWindowAppearing());
                const ImGuiTextFilter filter(m_Search.data());
                ImGui::BeginChild("Items",{360,258});
                for(const auto& asset:m_Context.GetAssetBrowserModel().GetEntries())
                {
                    const auto type=asset.m_Type;
                    if((type!=AssetType::Material && type!=AssetType::Texture && type!=AssetType::StaticMesh) ||
                       !filter.PassFilter(asset.m_AssetPathText.c_str())) continue;
                    ImGui::PushID(asset.m_AssetPathText.c_str());
                    const auto p=ImGui::GetCursorScreenPos();
                    if(ImGui::Selectable("##item",asset.m_AssetPathText==m_View.Entry().m_AssetPathText,0,{0,31}))
                    {
                        Visit(asset.m_AssetPathText);
                        ImGui::CloseCurrentPopup();
                    }
                    auto& draw=*ImGui::GetWindowDrawList();
                    Icon(draw,Symbol(type),{p.x+14,p.y+16},17,Color(type));
                    Text(draw,{p.x+35,p.y+7},17,Ink,asset.m_DisplayName.c_str(),true,210);
                    Text(draw,{p.x+256,p.y+8},15,Muted,Label(type));
                    ImGui::SetItemTooltip("%s",asset.m_AssetPathText.c_str());
                    ImGui::PopID();
                }
                ImGui::EndChild();
                ImGui::EndPopup();
            }

            void LevelTools(float width)
            {
                const auto users=m_View.UserCount();
                const auto index=m_View.FocusedUser();
                const auto name=index?std::string(m_View.UserLabel(*index)):
                    users?std::string("Level camera   /   ")+std::to_string(users)+(users==1?" direct use":" direct uses"):std::string("No direct uses");
                ImGui::SetCursorPos({10,10});
                ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding,4);
                ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{8,5});
                ImGui::PushStyleColor(ImGuiCol_FrameBg,IM_COL32(17,22,28,239));
                ImGui::SetNextItemWidth(std::min(width-86,272.f));
                if(ImGui::BeginCombo("##uses",name.c_str(),ImGuiComboFlags_HeightLarge))
                {
                    if(ImGui::Selectable("Level camera",!index)) m_View.Reframe();
                    if(users) ImGui::SeparatorText("Frame an actor");
                    for(std::size_t i=0;i<users;++i)
                    {
                        ImGui::PushID(int(i));
                        const auto label=std::string(m_View.UserLabel(i));
                        if(ImGui::Selectable(label.c_str(),index==i)) m_View.FrameUser(i);
                        ImGui::PopID();
                    }
                    ImGui::EndCombo();
                }
                ImGui::SetItemTooltip("Visible actors with this material bound directly. F restores the level camera.");
                ImGui::PopStyleColor();
                ImGui::PopStyleVar(2);
                ImGui::SameLine(0,4);
                ImGui::BeginDisabled(!users);
                if(Action("prev-use",Glyph::PrevKey,nullptr,"Frame previous actor",Caption,Fill::Raised,27,false,28) && users)
                    m_View.FrameUser(index?(*index+users-1)%users:users-1);
                ImGui::SameLine(0,2);
                if(Action("next-use",Glyph::NextKey,nullptr,"Frame next actor",Caption,Fill::Raised,27,false,28) && users)
                    m_View.FrameUser(index?(*index+1)%users:0);
                ImGui::EndDisabled();
            }

            float m_DetailSize=0,m_GraphSize=0,m_PreviewShare=0;
            int m_Resize=0;
            float m_ResizeValue=0;

            void Splitters(ImVec2 window,ImVec2 size,bool graph,float sidebar,float height,float lower,float upper,
                float preview,float previewMin,float previewMax)
            {
                // Resize the GPU target on release. While dragging, the guide
                // moves in logical coordinates and the texture stays resident.
                const float x=graph?sidebar:size.x-sidebar-4;
                for(int axis=1;axis<=(graph?2:1);++axis)
                {
                    const bool horizontal=axis==2;
                    const ImVec2 point=horizontal?ImVec2{0,71+preview}:ImVec2{x,71};
                    const ImVec2 region=horizontal?ImVec2{sidebar,4}:ImVec2{4,height};
                    ImGui::SetCursorPos(point);
                    ImGui::InvisibleButton(horizontal?"##inspector-split":"##studio-split",region);
                    ImGuiTrace::TraceLastItem("Studio","Divider",horizontal?"Preview":"Sidebar");
                    const bool hover=ImGui::IsItemHovered(),active=ImGui::IsItemActive();
                    if(hover || active) ImGui::SetMouseCursor(horizontal?ImGuiMouseCursor_ResizeNS:ImGuiMouseCursor_ResizeEW);
                    auto& value=horizontal?m_PreviewShare:graph?m_GraphSize:m_DetailSize;
                    if(hover && ImGui::IsMouseDoubleClicked(0))
                    {
                        value=0;
                        m_Resize=0;
                    }
                    else if(ImGui::IsItemActivated())
                    {
                        m_Resize=axis;
                        m_ResizeValue=horizontal?preview:sidebar;
                    }
                    if(m_Resize==axis)
                    {
                        if(ImGui::IsKeyPressed(ImGuiKey_Escape,false)) m_Resize=0;
                        else if(ImGui::IsItemDeactivated())
                        {
                            value=horizontal?m_ResizeValue/height:m_ResizeValue;
                            m_Resize=0;
                        }
                        else if(active && ImGui::IsMouseDragging(0))
                        {
                            const auto delta=ImGui::GetMouseDragDelta(0);
                            m_ResizeValue=horizontal?std::clamp(preview+delta.y,previewMin,previewMax):
                                std::clamp(sidebar+(graph?delta.x:-delta.x),lower,upper);
                            const auto line=horizontal?window.y+71+m_ResizeValue:
                                window.x+(graph?m_ResizeValue:size.x-m_ResizeValue-4);
                            auto& fg=*ImGui::GetForegroundDrawList();
                            if(horizontal) fg.AddLine({window.x,line},{window.x+sidebar,line},Accent,2);
                            else fg.AddLine({line,window.y+71},{line,window.y+71+height},Accent,2);
                        }
                    }
                    if(hover || active)
                    {
                        auto p=ImGui::GetItemRectMin(),q=ImGui::GetItemRectMax();
                        ImGui::GetWindowDrawList()->AddRectFilled(p,q,active?Accent:PrimaryText);
                    }
                    ImGui::SetItemTooltip("Drag to resize    Double-click to reset    Esc to cancel");
                }
            }

            void StudioTools(float width,bool shelf=false)
            {
                const bool narrow=width<311;
                const bool small=width<420;
                const bool material=m_View.Material()!=nullptr;
                const auto rig=m_View.LightPreset();
                constexpr const char* names[]{"Neutral","Soft","Warm","Cool"};
                constexpr const char* hints[]{"Neutral key and fill","Bright ambient fill","Low warm light","Cool rim light"};
                const ImU32 tints[]{Ink,Sea,Amber,Blue};
                const float button=narrow?25.f:30.f;
                const float tray=5*button+16;
                const float light=small&&material?(narrow?(shelf?89.f:36.f):106.f):124.f;
                const float pad=shelf?3.f:10.f;

                ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding,7.f);
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{4,4});
                ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,{2,2});
                ImGui::PushStyleColor(ImGuiCol_ChildBg,IM_COL32(17,21,27,240));
                ImGui::SetCursorPos({pad,pad});
                ImGui::BeginChild("##studio-light",{light,36},ImGuiChildFlags_AlwaysUseWindowPadding,
                    ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoScrollWithMouse);
                if(Action("illumination",Glyph::Sun,narrow && material && !shelf?nullptr:names[int(rig)],
                    "Preview lighting    Ctrl+drag in the studio to adjust",tints[int(rig)],Fill::Quiet,
                    light-8,!narrow || !material,28)) ImGui::OpenPopup("Studio lighting");
                if(ImGui::BeginPopup("Studio lighting"))
                {
                    ImGui::SeparatorText("Lighting");
                    for(int i=0;i<4;++i)
                    {
                        if(ImGui::MenuItem(names[i],nullptr,i==int(rig)))
                        {
                            const auto status=m_View.SetLightPreset(StudioLight(i));
                            if(!status) m_View.m_Error=status.GetError();
                        }
                        ImGui::SetItemTooltip("%s",hints[i]);
                    }
                    ImGui::Separator();
                    auto floor=m_View.HasFloor();
                    if(ImGui::Checkbox("Studio floor",&floor)) m_View.ShowFloor(floor);
                    ImGui::EndPopup();
                }
                ImGui::EndChild();
                if(material && width>tray+light+2*pad+2)
                {
                    ImGui::SetCursorPos({width-tray-pad,pad});
                    ImGui::BeginChild("##studio-shapes",{tray,36},ImGuiChildFlags_AlwaysUseWindowPadding,
                        ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoScrollWithMouse);
                    constexpr Glyph glyphs[]={Glyph::Ball,Glyph::Cube,Glyph::Cylinder,Glyph::Plane,Glyph::SelectBox};
                    constexpr const char* labels[]={"Sphere","Beveled cube","Cylinder","Flat plane","Use selected actor mesh"};
                    for(int i=0;i<5;++i)
                    {
                        const bool enabled=i!=4 || m_View.CanPreviewSelection();
                        if(i) ImGui::SameLine();
                        ImGui::PushID(i);
                        ImGui::BeginDisabled(!enabled);
                        const bool active=m_View.Shape()==MaterialShape(i);
                        if(Action("shape",glyphs[i],nullptr,enabled?labels[i]:"Select a mesh actor in the level first",
                            active?Ink:Caption,active?Fill::Active:Fill::Quiet,button,false,28))
                        {
                            const auto status=m_View.SetShape(MaterialShape(i));
                            if(!status) m_View.m_Error=status.GetError();
                        }
                        ImGuiTrace::TraceLastItem("Studio","Surface",labels[i]);
                        ImGui::EndDisabled();
                        if(!enabled && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled|ImGuiHoveredFlags_DelayShort))
                            ImGui::SetTooltip("Select a mesh actor in the level first");
                        ImGui::PopID();
                    }
                    ImGui::EndChild();
                }
                ImGui::PopStyleColor();
                ImGui::PopStyleVar(3);
            }

            void CanvasView(const Ant::DebugUI::DebugUIFrameContext& frame,float width,float height,bool keys)
            {
                auto& draw=*ImGui::GetWindowDrawList();
                const auto p=ImGui::GetCursorScreenPos();
                const ImVec2 size{width,height};
                const auto& image=frame.m_RenderViewportImage;
                const auto* texture=m_View.Texture();
                const bool animated=m_View.Mesh() && m_View.Mesh()->GetSkeleton() && m_View.Clip()!=BindPoseClip;
                const auto pixels=ImGui::GetIO().DisplayFramebufferScale;
                const float renderWidth=std::round(width*pixels.x),renderHeight=std::round(height*pixels.y);
                if(frame.m_RenderViewport)
                    *frame.m_RenderViewport={p.x*pixels.x,p.y*pixels.y,renderWidth,renderHeight,!texture};
                if(!texture) ImGui::SetNextItemAllowOverlap();
                const bool submitted=!texture && frame.m_ImageRenderer && image.m_TextureView &&
                    image.m_Width==renderWidth && image.m_Height==renderHeight &&
                    frame.m_ImageRenderer->DrawImage(image,width,height);
                if(!submitted) ImGui::InvisibleButton("##view",size);
                const auto& io=ImGui::GetIO();
                const bool blocked=!texture && ComparisonInput(m_Context,frame,p,size);
                const bool hover=!blocked && ImGui::IsItemHovered() && (texture || (m_View.m_ShowGraph && !m_View.InLevel()) || io.MousePos.y>=p.y+46);
                if(hover && keys)
                {
                    const float zoom=std::exp(-io.MouseWheel*.13f);
                    if(m_View.InLevel()) m_View.OrbitLevel(0,0,io.MouseWheel);
                    else if(texture && io.MouseWheel!=0)
                    {
                        const auto& mip=texture->GetMips()[m_Image.level];
                        const auto fit=std::max(.00001f,std::min((width-60)/mip.m_Width,(height-96)/mip.m_Height));
                        const auto old=m_View.m_Zoom;
                        m_View.m_Zoom=std::clamp(old*zoom,std::min(1.f,fit*pixels.x/48.f),std::max(12.f,fit*pixels.x*2));
                        const float ratio=old/m_View.m_Zoom;
                        m_Image.pan={m_Image.pan.x*ratio+(io.MousePos.x-p.x-width*.5f)*(1-ratio),
                                     m_Image.pan.y*ratio+(io.MousePos.y-p.y-height*.5f)*(1-ratio)};
                    }
                    else if(!texture) m_View.m_Zoom=std::clamp(m_View.m_Zoom*zoom,.075f,12.f);
                    if(ImGui::IsMouseClicked(0) && (!animated || io.MousePos.y<p.y+height-68))
                    {
                        if(texture) m_Panning=!io.KeyCtrl;
                        else if(io.KeyShift) m_Panning=true;
                        else if(io.KeyCtrl && !m_View.InLevel()) m_LightDrag=true;
                        else m_Orbit=true;
                    }
                    if(ImGui::IsMouseClicked(2)) m_Panning=true;
                }
                if(!ImGui::IsMouseDown(0)) m_Orbit=m_LightDrag=false;
                if(!ImGui::IsMouseDown(0) && !ImGui::IsMouseDown(2)) m_Panning=false;
                if(!keys) m_Orbit=m_Panning=m_LightDrag=false;
                if(m_LightDrag && !m_View.InLevel() && !texture)
                {
                    ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
                    m_View.SetKeyLight(std::remainder(m_View.m_LightAngle+io.MouseDelta.x*.45f,360.f),
                        std::clamp(m_View.m_KeyStrength-io.MouseDelta.y*.028f,0.f,16.f));
                }
                if(m_Orbit && m_View.InLevel()) m_View.OrbitLevel(io.MouseDelta.x,io.MouseDelta.y,0);
                else if(m_Orbit)
                {
                    m_View.m_Yaw=std::remainder(m_View.m_Yaw-io.MouseDelta.x*.38f,360.f);
                    m_View.m_Elevation=std::clamp(m_View.m_Elevation+io.MouseDelta.y*.31f,-88.f,88.f);
                }
                if(m_Panning)
                {
                    if(texture)
                    {
                        m_Image.pan.x+=io.MouseDelta.x;
                        m_Image.pan.y+=io.MouseDelta.y;
                    }
                    else m_View.Pan(io.MouseDelta.x,io.MouseDelta.y);
                }
                if(texture)
                {
                    const auto& mip=texture->GetMips()[m_Image.level];
                    const float base=std::max(.00001f,std::min((width-60)/mip.m_Width,(height-96)/mip.m_Height));
                    if(std::exchange(m_Image.native,false))
                    {
                        m_View.m_Zoom=base*pixels.x;
                        m_Image.pan={};
                    }
                    const float pitch=base/std::max(.000001f,m_View.m_Zoom);
                    m_Image.magnification=pitch*pixels.x;
                    const auto align=[](float value,float axis){return std::round(value*axis)/axis;};
                    const ImVec2 displayed{std::max(1.f,pitch*mip.m_Width),std::max(1.f,pitch*mip.m_Height)};
                    const ImVec2 origin{align(p.x+(width-displayed.x)*.5f+m_Image.pan.x,pixels.x),
                        align(p.y+(height-displayed.y)*.5f+m_Image.pan.y,pixels.y)};
                    draw.AddRectFilled(p,{p.x+width,p.y+height},Field);
                    if(m_Image.alpha && !m_Image.channel)
                    {
                        const ImVec2 lo{std::max(p.x,origin.x),std::max(p.y,origin.y)};
                        const ImVec2 hi{std::min(p.x+width,origin.x+displayed.x),std::min(p.y+height,origin.y+displayed.y)};
                        if(hi.x>lo.x && hi.y>lo.y)
                            ImGui::RenderColorRectWithAlphaCheckerboard(&draw,lo,hi,0,16,
                                {std::fmod(origin.x-lo.x,32.f),std::fmod(origin.y-lo.y,32.f)});
                    }
                    draw.AddRect({origin.x-1,origin.y-1},{origin.x+displayed.x+1,origin.y+displayed.y+1},Border);
                    if(auto* cache=m_Context.GetProjectBrowser().Thumbnails())
                        if(!cache->DrawTexture(m_View,static_cast<unsigned>(m_Image.level),m_Image.channel,origin,displayed,m_Image.alpha))
                            Text(draw,{p.x+width-162,p.y+18},16,PrimaryText,"Loading detail...");
                    m_Image.Crosshair(*texture,origin,displayed,hover);
                }
                else
                {
                    m_View.UpdateCamera(width,height);
                    DrawComparison(m_Context,frame,p,size);
                }
                const auto badge=[&](float x,float y,const char* title){
                    const float w=std::min(width-2*x,ImGui::GetFont()->CalcTextSizeA(16,FLT_MAX,0,title).x+22);
                    draw.AddRectFilled({p.x+x,p.y+y},{p.x+x+w,p.y+y+28},IM_COL32(19,22,26,218),5);
                    Text(draw,{p.x+x+11,p.y+y+5},16,Ink,title,false,w-20);
                };
                if(texture)
                    badge(14,14,(std::string("Mip ")+std::to_string(m_Image.level)+"    "+Number(100.0*m_Image.magnification,"%")).c_str());
                else if(m_View.InLevel()) LevelTools(width);
                else if(!m_View.m_ShowGraph) StudioTools(width);
                if(m_View.ComparingSaved())
                    badge(14,m_View.m_ShowGraph?height-40:height-78,"Saved material");
                if(!animated && !m_View.m_ShowGraph)
                    badge(14,height-42,texture?"Ctrl+click pin     Wheel zoom     1 native     F fit":
                        width>680 && !m_View.InLevel()?"LMB orbit     MMB pan     Wheel zoom     Ctrl+drag light     F fit":
                        "LMB orbit     MMB pan     Wheel zoom     F fit");
                if(animated && width>290)
                {
                    const auto& clip=m_View.Mesh()->GetSkeleton()->m_Clips[m_View.Clip()];
                    draw.AddRectFilled({p.x+12,p.y+height-58},{p.x+width-12,p.y+height-12},IM_COL32(20,23,27,236),6);
                    ImGui::SetCursorPos({20,height-50});
                    if(Tool("transport",m_View.m_Animate?Glyph::Pause:Glyph::Play,nullptr,"Play or pause animation   Space",Fill::Run,36,30)
                        || (keys && ImGui::IsKeyPressed(ImGuiKey_Space,false))) m_View.m_Animate=!m_View.m_Animate;
                    ImGui::SameLine();
                    float t=static_cast<float>(m_View.Time());
                    ImGui::SetNextItemWidth(width-204);
                    if(ImGui::SliderFloat("##scrub",&t,0,float(clip.m_Duration),""))
                    {
                        m_View.m_Animate=false;
                        if(const auto status=m_View.Sample(m_View.Clip(),t);!status) m_View.m_Error=status.GetError();
                    }
                    ImGui::SameLine();
                    ImGui::Text("%.2f / %.2f s",double(t),clip.m_Duration);
                }
            }

            void PreviewLink(const AssetReference& ref,const char* label)
            {
                if(!ref.IsValid()) return;
                const auto path=ref.GetAssetPath().ToString();
                if(path.empty()) return;
                const auto& assets=m_Context.GetAssetBrowserModel().GetEntries();
                const auto found=std::ranges::find(assets,path,&EditorAssetEntry::m_AssetPathText);
                if(found==assets.end()) {ImGui::TextWrapped("%s",path.c_str());return;}
                const auto& item=*found;
                ImGui::PushID(path.c_str());
                const auto p=ImGui::GetCursorScreenPos();
                const float w=ImGui::GetContentRegionAvail().x;
                if(ImGui::InvisibleButton(label,{w,53},ImGuiButtonFlags_EnableNav)) Visit(path);
                auto& d=*ImGui::GetWindowDrawList();
                d.AddRectFilled(p,{p.x+w,p.y+53},ImGui::IsItemHovered()?Hover:Layer,4);
                d.AddRectFilled({p.x+3,p.y+3},{p.x+67,p.y+50},Field,3);
                auto* thumbs=m_Context.GetProjectBrowser().Thumbnails();
                if(!thumbs || !thumbs->Draw(item,{p.x+4,p.y+4},{62,45}))
                    Icon(d,Symbol(item.m_Type),{p.x+34,p.y+26},24,Color(item.m_Type));
                Text(d,{p.x+78,p.y+6},17,Ink,item.m_DisplayName.c_str(),true,w-101);
                Text(d,{p.x+78,p.y+28},15,Muted,label,false,w-101);
                Icon(d,Glyph::Next,{p.x+w-12,p.y+26},14,Muted);
                ImGui::SetItemTooltip("Inspect %s",path.c_str());
                ImGui::PopID();
            }

            static bool Parameter(const char* name,float& value,float low,float high,const char* units="")
            {
                ImGui::PushID(name);
                const float width=ImGui::GetContentRegionAvail().x;
                const auto p=ImGui::GetCursorScreenPos();
                Text(*ImGui::GetWindowDrawList(),{p.x,p.y+3},16,Muted,name);
                ImGui::Dummy({std::min(81.f,width*.32f),23});
                ImGui::SameLine(0,4);
                ImGui::SetNextItemWidth(std::max(42.f,ImGui::GetContentRegionAvail().x-76));
                const bool changed=ImGui::SliderFloat("##slide",&value,low,high,"",ImGuiSliderFlags_NoRoundToFormat);
                ImGui::SameLine(0,6);
                ImGui::TextUnformatted(Number(value,units).c_str());
                ImGui::PopID();
                return changed;
            }

            void Details(bool keys)
            {
                const auto& item=m_View.Entry();
                const auto p=ImGui::GetCursorScreenPos();
                auto& d=*ImGui::GetWindowDrawList();
                const auto width=ImGui::GetContentRegionAvail().x;
                const auto* mesh=m_View.Mesh();
                auto* mat=m_View.Material();
                const auto* tex=m_View.Texture();
                const auto* rig=mesh?mesh->GetSkeleton():nullptr;
                const auto tint=Color(item.m_Type);
                d.AddRectFilled(p,{p.x+47,p.y+47},Layer,6);
                Icon(d,rig?Glyph::Person:Symbol(item.m_Type),{p.x+23,p.y+24},26,tint);
                Text(d,{p.x+60,p.y+1},22,Ink,item.m_DisplayName.c_str(),true,width-63);
                Text(d,{p.x+60,p.y+26},16,tint,rig?"Skeletal Mesh":mesh&&!mat?"Static Mesh":Label(item.m_Type),true);
                ImGui::Dummy({width,52});
                if(!m_View.m_Error.empty()) ImGui::TextWrapped("%s",m_View.m_Error.c_str());
                if(tex)
                {
                    ImGui::SeparatorText("Source");
                    Fact("Dimensions",std::to_string(tex->GetWidth())+" x "+std::to_string(tex->GetHeight()));
                    Fact("Format",tex->GetFormat()==TexturePixelFormat::R16G16B16A16Float?"RGBA16F":
                        tex->GetFormat()==TexturePixelFormat::R8G8B8A8Srgb?"RGBA8 sRGB":"RGBA8 linear");
                    Fact("Mip levels",std::to_string(tex->GetMips().size()));
                    ImGui::SeparatorText("Preview");
                    ImGui::TextUnformatted("Mip level");
                    ImGui::SetNextItemWidth(width);
                    const auto& shown=tex->GetMips()[m_Image.level];
                    const auto name=std::to_string(m_Image.level)+"     "+std::to_string(shown.m_Width)+" x "+std::to_string(shown.m_Height);
                    if(ImGui::BeginCombo("##mip",name.c_str()))
                    {
                        int index=0;
                        for(const auto& level:tex->GetMips())
                        {
                            const auto label=std::to_string(index)+"     "+std::to_string(level.m_Width)+" x "+std::to_string(level.m_Height);
                            if(ImGui::Selectable(label.c_str(),m_Image.level==index))
                            {
                                m_Image.SetLevel(index);
                                m_View.m_Zoom=1.f;
                            }
                            ++index;
                        }
                        ImGui::EndCombo();
                    }
                    m_Image.Inspect(*tex,m_View.m_Exposure);
                }
                else if(mesh)
                {
                    if(mat)
                    {
                        if(m_View.GraphSource().empty()) Appearance(keys);
                        else
                        {
                            ImGui::SeparatorText("Surface");
                            ImGui::TextDisabled("Controlled by the material graph");
                            if(Tool("showGraph",Glyph::GraphNodes,"Open graph",nullptr,Fill::Raised))
                            {
                                m_View.m_ShowGraph=true;
                                m_Graph.Open();
                            }
                            const auto values=m_View.Appearance();
                            Fact("Metallic",Number(values.metallic,""));
                            Fact("Roughness",Number(values.roughness,""));
                        }
                        mat=m_View.Material();
                    }
                    else
                    {
                        ImGui::SeparatorText("Geometry");
                        Fact("Vertices",std::to_string(mesh->GetVertexCount()));
                        Fact("Triangles",std::to_string(mesh->GetIndexCount()/3));
                        const auto extent=mesh->GetLocalBounds().BoxExtent()*2.;
                        Fact("Size (m)",Number(extent.X())+" x "+Number(extent.Y())+" x "+Number(extent.Z()));
                        Fact("Sections",std::to_string(mesh->GetSections().size()));
                        if(rig)
                        {
                            Fact("Joints",std::to_string(rig->m_Joints.size()));
                            ImGui::SeparatorText("Animation");
                            ImGui::SetNextItemWidth(width);
                            const auto current=m_View.Clip();
                            if(ImGui::BeginCombo("##clip",current==BindPoseClip?"Bind pose":rig->m_Clips[current].m_Name.c_str()))
                            {
                                if(ImGui::Selectable("Bind pose",current==BindPoseClip)) (void)m_View.Sample(BindPoseClip,0);
                                for(std::size_t n=0;n<rig->m_Clips.size();++n)
                                {
                                    if(!ImGui::Selectable(rig->m_Clips[n].m_Name.c_str(),current==n)) continue;
                                    if(const auto sampled=m_View.Sample(n,0);!sampled) m_View.m_Error=sampled.GetError();
                                    else m_View.m_Animate=true;
                                }
                                ImGui::EndCombo();
                            }
                            if(current!=BindPoseClip)
                            {
                                Parameter("Playback",m_View.m_PlayRate,.1f,2," x");
                            }
                        }
                    }
                    if(!m_View.InLevel())
                    {
                        ImGui::SeparatorText("Studio light");
                        float angle=m_View.m_LightAngle,strength=m_View.m_KeyStrength;
                        bool changed=Parameter("Direction",angle,-180,180," deg");
                        changed|=Parameter("Intensity",strength,0,16);
                        if(changed) m_View.SetKeyLight(angle,strength);
                        auto floor=m_View.HasFloor();
                        if(ImGui::Checkbox("Studio floor",&floor)) m_View.ShowFloor(floor);
                        ImGui::SameLine();
                        if(Tool("resetLight",Glyph::Refresh,"Reset light",nullptr,Fill::Raised,0,24)) (void)m_View.SetLightPreset(m_View.LightPreset());
                    }
                    if(mat)
                    {
                        ImGui::SeparatorText("Textures");
                        PreviewLink(mat->GetParent(),"Parent material");
                        TextureSlots();
                    }
                    else if(!mesh->GetSections().empty())
                    {
                        ImGui::SeparatorText("Material slots");
                        int index=0;
                        for(const auto& section:mesh->GetSections())
                        {
                            ImGui::PushID(index);
                            const auto label="Section "+std::to_string(index+1)+"    "+std::to_string(section.m_IndexCount/3)+" tris";
                            PreviewLink(section.m_Material,label.c_str());
                            ImGui::PopID();
                            ++index;
                        }
                    }
                }
            }
#endif
        };
    }

    Ant::UniquePtr<Ant::DebugUI::IDebugUIPanel> CreateEditorAssetPanel(EditorContext& context, EditorSceneDialogs& dialogs)
    {
        return Ant::MakeUnique<EditorAssetPanel>(context,dialogs);
    }
}
