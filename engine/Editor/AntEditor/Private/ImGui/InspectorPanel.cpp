#include "EditorImGuiPanels.h"

#include <unordered_set>

#include "Actor.h"
#include "DebugUIPanel.h"
#include "EditorContext.h"
#include "EditorUI.h"
#include "EditorActorStyle.h"
#include "EditorCameraControls.h"
#include "EditorPlacement.h"
#include "EditorAxisFormula.h"
#include <cstdio>
#include "EditorWorkbench.h"
#include "EditorSequencePanel.h"
#include "EditorProjectBrowser.h"
#include "EditorThumbnails.h"
#if defined(_WIN32)
#include <imgui_internal.h>
#endif
#include <array>
#include <cmath>
#include <utility>
#include "EditorImGuiTrace.h"
#include "EditorInspectorModel.h"
#include "EditorPropertyFields.h"
#include "EditorSceneDialogs.h"
#include "SceneReflection.h"

#include <algorithm>
#include <optional>
#include <sstream>
#include <string>

namespace Ant::Editor
{
    namespace
    {
#if defined(_WIN32)
        using Value = Ant::Reflection::PropertyValue;
        using Id = Ant::Scene::SceneObjectId;

        std::string DisplayValue(const Value& value)
        {
            using Type = Ant::Reflection::PropertyValueType;
            std::ostringstream out;
            switch (value.GetType())
            {
            case Type::Bool: return value.AsBool() ? "true" : "false";
            case Type::Int64: out << value.AsInt64(); break;
            case Type::UInt64: out << value.AsUInt64(); break;
            case Type::Float: out << value.AsFloat(); break;
            case Type::Double: out << value.AsDouble(); break;
            case Type::Vector2: out << value.AsVector2().X() << ", " << value.AsVector2().Y(); break;
            case Type::Vector3: out << value.AsVector3().X() << ", " << value.AsVector3().Y() << ", " << value.AsVector3().Z(); break;
            case Type::Quaternion:
            {
                const auto& q = value.AsQuaternion();
                out << q.X() << ", " << q.Y() << ", " << q.Z() << ", " << q.W();
                break;
            }
            case Type::LinearColor:
            {
                const auto& c = value.AsLinearColor();
                out << c.R() << ", " << c.G() << ", " << c.B() << ", " << c.A();
                break;
            }
            case Type::Transform:
            {
                const auto& p = value.AsTransform().GetLocation();
                out << "Location (" << p.X() << ", " << p.Y() << ", " << p.Z() << ')';
                break;
            }
            default: return PropertyText(value);
            }
            return out.str();
        }
#endif
        class InspectorPanel final : public Ant::DebugUI::IDebugUIPanel
        {
        public:
            InspectorPanel(EditorContext& context, EditorSceneDialogs& dialogs)
                : m_Context(context), m_Dialogs(dialogs), m_Model(context.GetTypeRegistry()) {}

            std::string_view GetName() const noexcept override { return "Inspector"; }

            void Draw(const Ant::DebugUI::DebugUIFrameContext& frame) override
            {
#if defined(_WIN32)
                m_Context.PollManagedComponentSchema();
                if(m_PreviewAxis)
                {
                    if(!m_Context.GetDocument().IsTransactionActive()) m_Context.SetTransformPreview({});
                    m_PreviewAxis=false;
                }
                if(m_Dialogs.m_Pilot && m_Dialogs.m_Pilot->Current(m_Context))
                {
                    DrawCameraDetails(m_Dialogs);
                    return;
                }
                if(m_Context.Timeline().Viewing() && !m_Context.IsPlaying() && !m_Dialogs.m_LightingPanel)
                {
                    DrawSequenceDetails(m_Context,m_Dialogs);
                    return;
                }
                if(m_Dialogs.m_LightingPanel)
                {
                    DrawLightingDetails(m_Context,m_Dialogs,frame);
                    return;
                }
                if (ImGui::Begin("Inspector"))
                {
                    UI::PaneHeading(UI::Glyph::Inspector,"Details");
                    const auto revision=m_Context.GetSelection().Revision();
                    const auto& world=m_Context.GetWorld();
                    auto& doc=m_Context.GetDocument();
                    if (m_CachedScene!=doc.GetSceneId() || m_CachedRevision!=world.GetMutationRevision() ||
                        revision!=m_SelectionRevision || !m_HasSnapshot)
                    {
                        const auto selection=doc.GetSelectedActorIds();
                        m_SelectionRevision=revision;
                        m_Draft.reset();
                        m_Scalar.reset();
                        m_FormulaAxis=-1;
                        if(m_CachedScene!=doc.GetSceneId()) m_Pinned.reset();
                        if (m_CachedSelection!=selection)
                        {
                            m_Category.clear();
                            m_RevealSelection=true;
                        }
                        m_HasSnapshot=true;
                        m_CachedRevision=world.GetMutationRevision();
                        m_CachedScene=doc.GetSceneId();
                        m_CachedSelection=selection;
                        m_CachedAxes=ReadSelectionAxes(m_Context);
                        m_Snapshot=m_Model.BuildSharedSnapshot(world,m_Context.GetSelection());
                        // Managed bindings are authored through their own schema,
                        // and cannot be assigned across arbitrary script instances.
                        if(selection.size()>1)
                            std::erase_if(m_Snapshot.m_Components,[](const auto& component){
                                return component.m_TypeName==Ant::Script::ManagedComponentTypeName ||
                                    Ant::Script::IsManagedFieldComponentType(component.m_TypeName);
                            });
                        if(m_Snapshot.m_bHasActor) RefreshActorCard();
                    }
                    const auto& selection=m_CachedSelection;
                    const auto& snapshot=m_Snapshot;
                    const Id actor = m_Context.GetDocument().GetSelectedActorId();
                    if (m_Draft && (m_Draft->m_Actor != actor || m_Draft->m_Scene != m_Context.GetDocument().GetSceneId() ||
                        m_Draft->m_Revision != m_Context.GetWorld().GetMutationRevision() || m_Dialogs.IsBusy()))
                        m_Draft.reset();
                    bool rename=std::exchange(m_Dialogs.m_RenameSelected,false);
                    if (!snapshot.m_bHasActor)
                    {
                        m_Editing.reset();
                        ImGui::TextDisabled("Select an actor to inspect its properties.");
                    }
                    else
                    {
                        using namespace UI;
                        const bool multi=selection.size()>1;
                        const bool editable=m_Context.CanEditSelection();
                        if(!editable && !m_Context.IsPlaying()) ImGui::TextDisabled("Hidden or locked selection");
                        ImGui::BeginDisabled(m_Dialogs.IsBusy() || !editable || doc.IsTransactionActive());
                        const float w=ImGui::GetContentRegionAvail().x;
                        const auto prefab=m_Context.GetDocument().GetPrefabInstance(actor);
                        const bool narrow=w<303;
                        const bool tall=w>230 && ImGui::GetContentRegionAvail().y>283;
                        const float heading=std::max(44.f,w-(multi?(narrow?37.f:103.f):prefab?35.f:narrow?65.f:111.f));
                        rename=ActorCard(heading,multi,tall)||rename;
                        const float actionY=ImGui::GetItemRectMin().y+(tall?9.f:0.f);
                        if(multi)
                        {
                            ImGui::SameLine();
                            ImGui::SetCursorScreenPos({ImGui::GetCursorScreenPos().x,actionY});
                            if(Tool("arrange",Glyph::Grid,narrow?nullptr:"Arrange","Align or distribute the selection",
                                    Fill::Raised,narrow?29.f:93.f,25)) ImGui::OpenPopup("Alignment");
                            if(ImGui::BeginPopup("Alignment"))
                            {
                                DrawArrangeMenu(m_Context,m_Dialogs);
                                ImGui::EndPopup();
                            }
                        }
                        if(!multi)
                        {
                            ImGui::SameLine();
                            ImGui::SetCursorScreenPos({ImGui::GetCursorScreenPos().x,actionY});
                            if (Tool("Rename",Glyph::Rename,nullptr,"Rename actor   F2",Fill::Quiet,25,24) || rename)
                                BeginEdit(actor, "DebugLabel", Kind::Label, Value::FromString(snapshot.m_DisplayLabel));
                            ImGuiTrace::TraceLastItem("Inspector", "LabelInput", "Label");
                        }
                        if(!prefab && !multi)
                        {
                            ImGui::SameLine();
                            ImGui::SetCursorScreenPos({ImGui::GetCursorScreenPos().x,actionY});
                            if(Tool("component",Glyph::Plus,narrow?nullptr:"Add","Add component",Fill::Raised,narrow?26.f:71.f,24))
                                ImGui::OpenPopup("Add component");
                        }
                        if (!prefab && !multi && ImGui::BeginPopup("Add component"))
                        {
                            DrawManagedTypes(actor);
                            ImGui::SeparatorText("Native components");
                            for (const auto* type : m_Context.GetTypeRegistry().GetTypes())
                            {
                                if (type->GetName() == Ant::Script::ManagedComponentTypeName ||
                                    Ant::Script::IsManagedFieldComponentType(type->GetName()))
                                    continue;
                                if (Ant::Scene::FindSceneComponentTypeDescriptor(m_Context.GetTypeRegistry(), type->GetName()) &&
                                    type->IsConstructible() && ImGui::Selectable(type->GetName().c_str()))
                                    m_Dialogs.Report(m_Context.GetDocument().AddComponent(actor, type->GetName()));
                            }
                            ImGui::EndPopup();
                        }
                        if (prefab && !multi)
                        {
                            DrawPrefabOverrides(*prefab);
                            DrawManagedTypes(actor);
                        }
                        DrawDetailsFilter(snapshot,w);
                        ImGui::BeginChild("Properties");
                        if (std::exchange(m_RevealSelection,false)) ImGui::SetScrollY(0);
                        m_Shown=0;
                        if(m_Category.empty() || m_Category=="#Transform") DrawTransform(snapshot,actor);
                        if(multi)
                        {
                            if(snapshot.m_Components.empty())
                                ImGui::TextDisabled("Only transforms are shared.");
                            for (const auto& component:snapshot.m_Components)
                                if(component.m_TypeName=="RigidBodyComponent") DrawComponent(snapshot,component,true);
                            for (const auto& component:snapshot.m_Components)
                                if(component.m_TypeName!="RigidBodyComponent") DrawComponent(snapshot,component,true);
                            ImGui::Separator();
                            if(Tool("group",Glyph::Folder,"Group","Move to folder   Ctrl+G",Fill::Raised)) m_Dialogs.m_RequestFolder=true;
                            ImGui::SameLine();
                            if(Tool("floor",Glyph::Plane,"Drop","Snap selection to floor   End",Fill::Raised))
                                m_Dialogs.Report(SnapSelectionToFloor(m_Context));
                        }
                        else
                        {
                            if(m_Category.empty()) DrawRows(snapshot,actor);
                            for (const EditorInspectorComponentRow& component : snapshot.m_Components)
                                DrawComponent(snapshot, component, prefab.has_value());
                        }
                        if(m_Shown==0 && m_Favorites)
                        {
                            ImGui::Spacing();
                            ImGui::TextWrapped("No matching favorites. Right-click a property name in All to add it here.");
                        }
                        ImGui::EndChild();
                        ImGui::EndDisabled();
                    }
                    DrawEdit();
                }
                ImGui::End();
#endif
            }

        private:
#if defined(_WIN32)
            enum class Kind { Property, ManagedField, Label, Transform };
            struct Draft
            {
                Id m_Actor;
                Id m_Target;
                Ant::Guid m_Scene;
                std::uint64_t m_Revision;
                std::string m_Name;
                Kind m_Kind;
                Value m_Value;
                std::string m_Text;
                std::string m_Error;
                std::vector<Id> m_Targets;
            };

            EditorInspectorSnapshot m_Snapshot;
            std::vector<Id> m_CachedSelection;
            std::uint64_t m_CachedRevision=0, m_SelectionRevision=0;
            SelectionAxes m_CachedAxes{};
            Ant::Guid m_CachedScene;
            bool m_HasSnapshot=false, m_RevealSelection=false;
            std::string m_Category;

            std::uint64_t m_CardRevision=0;
            std::optional<std::size_t> m_CardIndex;
            std::string m_CardPath, m_CardSubtitle;
            UI::ActorStyle m_CardStyle{};

            void RefreshActorCard()
            {
                const auto& library=m_Context.GetAssetBrowserModel();
                m_CardRevision=library.Revision();
                m_CardIndex.reset();
                m_CardPath.clear();
                m_CardSubtitle.clear();
                const auto* actor=m_Context.GetWorld().GetSceneObjectRegistry()
                    .ResolveActor(m_Context.GetDocument().GetSelectedActorId()).m_Actor;
                if(!actor) return;
                m_CardStyle=UI::StyleOf(*actor);
                if(m_CachedSelection.size()>1)
                {
                    m_CardSubtitle="Active   /   "+m_Snapshot.m_DisplayLabel;
                    return;
                }
                m_CardSubtitle=m_CardStyle.type;
                if(auto* mesh=actor->GetComponent<Ant::Scene::StaticMeshComponent>())
                {
                    const auto& ref=mesh->GetStaticMeshReference();
                    if(ref.IsValid())
                    {
                        m_CardPath=ref.GetAssetPath().ToString();
                        const auto& entries=library.GetEntries();
                        const auto entry=std::ranges::find(entries,m_CardPath,&EditorAssetEntry::m_AssetPathText);
                        if(entry!=entries.end())
                        {
                            m_CardIndex=static_cast<std::size_t>(entry-entries.begin());
                            m_CardSubtitle+="   /   "+entry->m_DisplayName;
                            return;
                        }
                    }
                }
                const auto components=m_Snapshot.m_Components.size();
                m_CardSubtitle+="   /   "+std::to_string(components)+(components==1?" component":" components");
            }

            // Cards cache indices, never borrowed pointers across registry rebuilds.
            bool ActorCard(float width,bool multi,bool tall)
            {
                using namespace UI;
                const auto& library=m_Context.GetAssetBrowserModel();
                if(m_CardRevision!=library.Revision()) RefreshActorCard();
                const auto p=ImGui::GetCursorScreenPos();
                auto& draw=*ImGui::GetWindowDrawList();
                const auto& entries=library.GetEntries();
                const auto extent=tall?42.f:25.f;
                const ImVec2 end{p.x+extent,p.y+extent};
                const auto glyph=multi?Glyph::Layers:m_CardStyle.glyph;
                const auto tint=multi?PrimaryText:m_CardStyle.tint;
                const auto label=multi?std::to_string(m_CachedSelection.size())+" actors selected":m_Snapshot.m_DisplayLabel;
                const bool asset=m_CardIndex && *m_CardIndex<entries.size();
                if(tall) draw.AddRectFilled(p,end,Field,5);
                auto* thumbs=m_Context.GetProjectBrowser().Thumbnails();
                if(!tall || !asset || !thumbs || !thumbs->Draw(entries[*m_CardIndex],{p.x+1,p.y+1},{40,40}))
                    Icon(draw,glyph,{p.x+extent*.5f,p.y+extent*.5f},tall?24.f:19.f,tint);
                const bool camera=!multi && glyph==Glyph::Camera;
                if(ImGui::InvisibleButton("##source",{extent,extent}))
                {
                    if(asset) m_Dialogs.RevealAsset(m_CardPath);
                    if(camera) m_Dialogs.m_StartPilot=0;
                }
                const auto hovered=ImGui::IsItemHovered();
                if(tall) draw.AddRect(p,end,hovered&&asset?PrimaryText:Hairline,5);
                if(hovered && (asset||camera)) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                if(asset) ImGui::SetItemTooltip("Find mesh in Content Browser\n%s",m_CardPath.c_str());
                else if(camera) ImGui::SetItemTooltip("Pilot camera   %s",m_Dialogs.m_Bindings.Label(EditorAction::Pilot));
                else ImGui::SetItemTooltip("%s",m_CardSubtitle.c_str());
                ImGui::SameLine(0,tall?9.f:4.f);
                const auto x=ImGui::GetCursorScreenPos().x;
                const auto area=std::max(10.f,width-(x-p.x));
                Text(draw,{x,p.y+(tall?0.f:2.f)},tall?20.f:18.f,Ink,label.c_str(),true,area-3);
                if(tall)
                {
                    draw.AddCircleFilled({x+3,p.y+31},2.5f,tint,12);
                    Text(draw,{x+11,p.y+22},15,Caption,m_CardSubtitle.c_str(),false,std::max(8.f,area-12));
                }
                ImGui::InvisibleButton("##subject",{area,extent});
                ImGui::SetItemTooltip("%s\n%s%s",label.c_str(),m_CardSubtitle.c_str(),
                    multi?"":"\nDouble-click to rename");
                return !multi && ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
            }

            std::optional<Ant::Math::Transform> m_CopyTransform;
            struct PropertyCopy
            {
                std::string field;
                Value value;
                Ant::Guid level;
            };
            std::optional<PropertyCopy> m_Copy;
            bool m_Favorites=false,m_PreviewAxis=false;
            int m_Shown=0;

            bool Section(const char* id,const char* title,UI::Glyph glyph,ImU32 tint,float reserve,bool force)
            {
                using namespace UI;
                const auto start=ImGui::GetCursorScreenPos();
                const float width=ImGui::GetContentRegionAvail().x;
                auto& draw=*ImGui::GetWindowDrawList();
                auto* state=ImGui::GetStateStorage();
                const auto key=ImGui::GetID(id);
                const bool open=state->GetBool(key,true);
                const bool pressed=ImGui::InvisibleButton(id,{std::max(24.f,width-reserve),26},ImGuiButtonFlags_EnableNav);
                const bool hover=ImGui::IsItemHovered();
                if(pressed) state->SetBool(key,!open);
                const bool expanded=force || (pressed?!open:open);
                draw.AddRectFilled({start.x-3,start.y},{start.x+width+3,start.y+26},hover?Hover:Layer,3);
                Icon(draw,expanded?Glyph::Chevron:Glyph::Next,{start.x+9,start.y+13},13,Caption);
                Icon(draw,glyph,{start.x+29,start.y+13},15,tint);
                Text(draw,{start.x+43,start.y+4},16,Ink,title,true,std::max(20.f,width-reserve-44));
                ImGui::SetItemTooltip("%s",title);
                return expanded;
            }

            void PinField(const std::string& path)
            {
                auto& pins=m_Dialogs.m_PropertyFavorites;
                const auto marked=pins.contains(path);
                if(ImGui::MenuItem(marked?"Remove from favorites":"Add to favorites"))
                {
                    if(marked) pins.erase(path); else pins.insert(path);
                    m_Dialogs.SaveProjectTools();
                }
            }

            struct PoseReference
            {
                std::string name;
                Ant::Math::Transform pose;
                std::array<double,9> values;
            };
            std::optional<PoseReference> m_Pinned;
            std::array<char,161> m_Expression{};
            int m_FormulaAxis=-1;

            void FormulaPopup()
            {
                using namespace UI;
                ImGui::SetNextWindowSizeConstraints({300,0},{380,320});
                if(!ImGui::BeginPopup("Axis formula")) return;
                const int cell=m_FormulaAxis;
                auto& doc=m_Context.GetDocument();
                if(cell<0 || m_CachedSelection!=doc.GetSelectedActorIds() || !m_Context.CanEditSelection() ||
                    m_CachedRevision!=m_Context.GetWorld().GetMutationRevision() || doc.IsTransactionActive() ||
                    m_Dialogs.IsBusy() || m_Context.IsPlaying())
                {
                    ImGui::CloseCurrentPopup();
                    ImGui::EndPopup();
                    return;
                }
                const int row=cell/3;
                const auto unit=row==0?" m":row==1?" deg":"x";
                const char* example=row==0?"2m + 35cm     += 5mm":row==1?"(pi / 2) rad     -= 15deg":"80%     *= 1.25";
                ImGui::Text("%s  /  %c",row==0?"Position":row==1?"Rotation":"Scale","XYZ"[cell%3]);
                ImGui::SameLine();
                ImGui::TextDisabled("     %zu selected",m_CachedSelection.size());
                ImGui::Separator();
                if(ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
                ImGui::SetNextItemWidth(-1);
                const bool enter=ImGui::InputTextWithHint("##expression",example,m_Expression.data(),m_Expression.size(),
                    ImGuiInputTextFlags_EnterReturnsTrue|ImGuiInputTextFlags_AutoSelectAll);
                ImGuiTrace::TraceLastItem("Inspector","Expression","Input");
                const auto expr=ParseAxisFormula(cell,m_Expression.data());
                const auto preview=expr?ApplyAxisFormula(m_Context,cell,expr.GetValue(),m_Uniform,true):
                    Ant::Status::Failure(expr.GetError());
                m_PreviewAxis=bool(preview);
                if(preview)
                {
                    const double value=m_CachedAxes.values[cell];
                    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(PrimaryText),"Active    %.8g%s   ->   %.8g%s",
                        value,unit,expr.GetValue().Evaluate(value),unit);
                    ImGui::TextDisabled("%s",expr.GetValue().operation==AxisFormula::Operation::Set?
                        "Set the same value on each actor":"Adjust each actor from its own value");
                }
                else
                {
                    if(m_Expression[0]) ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(Red),"%s",preview.GetError().c_str());
                    else ImGui::TextDisabled("Enter a value or an expression");
                    ImGui::TextDisabled("Use +=   -=   *=   /= for relative edits");
                }
                ImGui::TextDisabled("%s",example);
                if(row==2 && m_Uniform) ImGui::TextDisabled("Scale proportions locked");
                ImGui::Separator();
                ImGui::BeginDisabled(!preview);
                const bool clicked=Tool("apply",Glyph::Check,"Apply","Apply   Enter",Fill::Primary,98);
                ImGui::EndDisabled();
                ImGui::SameLine();
                const bool cancel=Tool("cancel",Glyph::Close,"Cancel","Discard   Esc",Fill::Quiet,98) ||
                    ImGui::IsKeyPressed(ImGuiKey_Escape);
                if(cancel || (preview && (enter || clicked)))
                {
                    m_Context.SetTransformPreview({});
                    m_PreviewAxis=false;
                    if(!cancel) m_Dialogs.Report(ApplyAxisFormula(m_Context,cell,expr.GetValue(),m_Uniform,false));
                    ImGui::CloseCurrentPopup();
                }
                ImGui::EndPopup();
            }

            void TransformActions(const EditorInspectorSnapshot& snapshot,Id actor,int row)
            {
                if(!ImGui::BeginPopup("Transform actions")) return;
                ImGui::SeparatorText(row<0?"World transform":row==0?"Position":row==1?"Rotation":"Scale");
                if(ImGui::MenuItem("Copy from active actor"))
                    m_CopyTransform=snapshot.m_WorldTransform;
                if(ImGui::MenuItem(row<0?"Paste transform":"Paste this row",nullptr,false,m_CopyTransform.has_value()))
                    m_Dialogs.Report(PasteSelectionTransform(m_Context,*m_CopyTransform,row));
                if(m_Pinned)
                {
                    ImGui::SeparatorText("Pinned pose");
                    ImGui::TextDisabled("%s",m_Pinned->name.c_str());
                    if(ImGui::MenuItem(row<0?"Match pinned pose":"Match pinned row"))
                        m_Dialogs.Report(PasteSelectionTransform(m_Context,m_Pinned->pose,row));
                    if(ImGui::MenuItem("Replace with active pose"))
                        m_Pinned=PoseReference{snapshot.m_DisplayLabel,snapshot.m_WorldTransform,m_CachedAxes.values};
                    ImGui::Separator();
                }
                if(row<0 && m_CachedSelection.size()==1 && ImGui::MenuItem("Edit precise values..."))
                    BeginEdit(actor,"Transform",Kind::Transform,Value::FromTransform(snapshot.m_WorldTransform));
                if(row>=0 && ImGui::MenuItem("Reset this row"))
                    m_Dialogs.Report(ResetSelectionRow(m_Context,row));
                if(row<0 && ImGui::MenuItem("Snap to floor","End"))
                    m_Dialogs.Report(SnapSelectionToFloor(m_Context));
                ImGui::Separator();
                PinField("Transform");
                ImGui::EndPopup();
            }

            void DrawDetailsFilter(const EditorInspectorSnapshot& snapshot,float width)
            {
                using namespace UI;
                if(Search("properties",m_Filter.data(),m_Filter.size(),"Search properties",std::max(48.f,width-69)))
                    m_RevealSelection=true;
                ImGui::SameLine();
                if(Action("favorites",Glyph::Star,nullptr,"Show favorites    Right-click a property name to add it",
                    m_Favorites?Amber:Muted,m_Favorites?Fill::Active:Fill::Raised,28,false,25))
                {
                    m_Favorites=!m_Favorites;
                    m_RevealSelection=true;
                    m_Category.clear();
                }
                ImGui::SameLine();
                if(Action("components",Glyph::Filter,nullptr,"Filter by component",
                    Caption,m_Category.empty()?Fill::Raised:Fill::Active,28,false,25))
                    ImGui::OpenPopup("Properties");
                const auto use=[&](std::string key){
                    m_Category=std::move(key);
                    m_RevealSelection=true;
                    m_Favorites=false;
                };
                const auto componentName=[](std::string name){
                    if(name.ends_with("Component") && name.size()>9) name.resize(name.size()-9);
                    if(name=="StaticMesh") name="Mesh";
                    if(name=="BoxCollider") name="Collider";
                    if(name=="RigidBody") name="Body";
                    if(name=="DirectionalLight") name="Sun";
                    if(name=="PointLight") name="Light";
                    if(name=="SkyLight") name="Sky";
                    return name;
                };
                if(ImGui::BeginPopup("Properties"))
                {
                    ImGui::SeparatorText("Details");
                    if(ImGui::MenuItem("All properties",nullptr,m_Category.empty() && !m_Favorites)) use({});
                    if(ImGui::MenuItem("Transform",nullptr,m_Category=="#Transform")) use("#Transform");
                    ImGui::SeparatorText("Components");
                    std::unordered_set<std::string> shown;
                    for(const auto& component:snapshot.m_Components)
                    {
                        if(!shown.insert(component.m_TypeName).second ||
                            Ant::Script::IsManagedFieldComponentType(component.m_TypeName)) continue;
                        if(ImGui::MenuItem(componentName(component.m_TypeName).c_str(),nullptr,
                            m_Category==component.m_TypeName)) use(component.m_TypeName);
                    }
                    ImGui::EndPopup();
                }
                if(m_Favorites)
                {
                    if(Action("clearFavorites",Glyph::Star,"Favorites","Show all properties",Amber,Fill::Raised,width,false,24)) use({});
                    return;
                }
                if(width<184 || ImGui::GetContentRegionAvail().y<133)
                {
                    if(!m_Category.empty() && Tool("clearFilter",Glyph::Close,"Show all",nullptr,Fill::Active,width,23)) use({});
                    return;
                }
                // The filter menu always exposes the full list on narrow panels.
                const auto root=ImGui::GetCursorScreenPos();
                auto& d=*ImGui::GetWindowDrawList();
                d.AddRectFilled(root,{root.x+width,root.y+25},Field,4);
                float x=0;
                bool visible=false;
                const auto tab=[&](const std::string& key,const std::string& label){
                    const auto w=ImGui::CalcTextSize(label.c_str()).x+20;
                    if(x+w>width) return;
                    if(x>0) ImGui::SameLine(0,0);
                    const bool chosen=m_Category==key;
                    visible|=chosen;
                    ImGui::PushID(key.c_str());
                    const auto pos=ImGui::GetCursorScreenPos();
                    if(ImGui::InvisibleButton("##filter",{w,25},ImGuiButtonFlags_EnableNav)) use(chosen?"":key);
                    if(chosen || ImGui::IsItemHovered())
                        d.AddRectFilled({pos.x+2,pos.y+2},{pos.x+w-2,pos.y+23},chosen?Layer:Hover,3);
                    Text(d,{pos.x+10,pos.y+4},16,chosen?Ink:Muted,label.c_str(),chosen,w-14);
                    ImGui::PopID();
                    x+=w;
                };
                tab({},"All");
                tab("#Transform","Transform");
                std::unordered_set<std::string> seen;
                for(const auto& row:snapshot.m_Components)
                    if(seen.insert(row.m_TypeName).second && !Ant::Script::IsManagedFieldComponentType(row.m_TypeName))
                        tab(row.m_TypeName,componentName(row.m_TypeName));
                if(!visible && !m_Category.empty() && Tool("clearFilter",Glyph::Close,componentName(m_Category).c_str(),
                    "Show all properties",Fill::Active,width,23)) use({});
            }

            Ant::Status Assign(const EditorInspectorPropertyRow& row,const Value& value)
            {
                auto& doc=m_Context.GetDocument();
                if (!row.m_SelectionTargets.empty())
                    return doc.SetCommonProperty(row.m_SelectionTargets,row.m_PropertyName,value);
                return doc.SetProperty(row.m_TargetId,row.m_PropertyName,value);
            }

            void BeginProperty(const EditorInspectorPropertyRow& row)
            {
                BeginEdit(row.m_TargetId,row.m_PropertyName,Kind::Property,row.m_Value);
                m_Draft->m_Targets=row.m_SelectionTargets;
            }

            bool Matches(const char* text) const
            {
                return !m_Filter[0] || ImGuiTextFilter(m_Filter.data()).PassFilter(text);
            }

            void DrawTransform(const EditorInspectorSnapshot& snapshot,Id actor)
            {
                using namespace UI;
                using namespace Ant::Math;
                if (!Matches("World Transform Position Rotation Scale") ||
                    (m_Favorites && !m_Dialogs.m_PropertyFavorites.contains("Transform"))) return;
                ++m_Shown;
                auto& doc=m_Context.GetDocument();
                const auto revision=m_Context.GetWorld().GetMutationRevision();
                if (m_Editing && (m_Editing->actor!=actor || m_Editing->scene!=doc.GetSceneId() ||
                    m_Editing->revision!=revision || m_Context.IsPlaying() || m_Dialogs.IsBusy()))
                    m_Editing.reset();
                const auto& ids=m_CachedSelection;
                if(m_Editing && (m_Editing->selection!=ids || !m_Context.CanEditSelection())) m_Editing.reset();
                const auto& selection=m_CachedAxes;
                constexpr const char* labels[]={"Position","Rotation","Scale"};
                constexpr const char* axes[]={"X","Y","Z"};
                constexpr ImU32 tints[]={Red,Lime,Blue};
                const float width=ImGui::GetContentRegionAvail().x;
                const float nameWidth=width<259 ? 53.f:71.f;
                const float field=std::max(29.f,std::floor((width-nameWidth-33)/3));
                auto& draw=*ImGui::GetWindowDrawList();
                const bool expanded=Section("Transform","Transform",Glyph::Axis,Blue,83,m_Filter[0]!=0 || m_Favorites);
                if(ImGui::IsItemClicked(1)) ImGui::OpenPopup("Transform actions");
                ImGui::SameLine(0,4);
                if(Action("pin",Glyph::Pin,nullptr,m_Pinned?"Clear pinned pose":"Pin active world pose to compare transforms",
                    m_Pinned?Amber:Caption,m_Pinned?Fill::Active:Fill::Quiet,25,false,24))
                {
                    if(m_Pinned) m_Pinned.reset();
                    else m_Pinned=PoseReference{snapshot.m_DisplayLabel,snapshot.m_WorldTransform,m_CachedAxes.values};
                }
                ImGuiTrace::TraceLastItem("Inspector","Transform","Pin");
                ImGui::SameLine(0,1);
                if(Tool("link",m_Uniform?Glyph::Lock:Glyph::Unlock,nullptr,
                    "Preserve scale proportions",m_Uniform?Fill::Active:Fill::Quiet,25,24)) m_Uniform=!m_Uniform;
                ImGui::SameLine(0,1);
                if(Tool("full",Glyph::More,nullptr,"Transform actions",Fill::Quiet,25,24)) ImGui::OpenPopup("Transform actions");
                TransformActions(snapshot,actor,-1);
                if(!expanded) {m_Editing.reset();return;}
                if(m_Pinned)
                {
                    const auto p=ImGui::GetCursorScreenPos();
                    draw.AddRectFilled(p,{p.x+width,p.y+24},Field,3);
                    Icon(draw,Glyph::Pin,{p.x+12,p.y+12},14,Amber);
                    Text(draw,{p.x+26,p.y+3},15,Caption,m_Pinned->name.c_str(),false,std::max(15.f,width-113));
                    ImGui::Dummy({std::max(16.f,width-84),24});
                    ImGui::SameLine(0,4);
                    if(Action("match",Glyph::Check,"Match","Apply the pinned world pose to the selection",PrimaryText,
                        Fill::Raised,78,false,24))
                        m_Dialogs.Report(PasteSelectionTransform(m_Context,m_Pinned->pose));
                    ImGuiTrace::TraceLastItem("Inspector","Transform","Match");
                }
                bool showFormula=false;
                ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,ImVec2(4,3));
                ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,ImVec2(3,4));
                for (int row=0;row<3;++row)
                {
                    const auto p=ImGui::GetCursorScreenPos();
                    ImGui::PushID(30+row);
                    draw.AddLine({p.x-2,p.y+26},{p.x+width,p.y+26},IM_COL32(255,255,255,9));
                    ImGui::InvisibleButton("##row",{nameWidth-4,23});
                    Text(draw,{p.x+3,p.y+4},16,ImGui::IsItemHovered()?Ink:Caption,labels[row],false,nameWidth-5);
                    ImGui::SetItemTooltip("Right-click to copy, paste or reset %s",labels[row]);
                    if(ImGui::IsItemClicked(1)) ImGui::OpenPopup("Transform actions");
                    TransformActions(snapshot,actor,row);
                    ImGui::PopID();
                    for(int axis=0;axis<3;++axis)
                    {
                        ImGui::SameLine();
                        const int cell=row*3+axis;
                        ImGui::PushID(cell);
                        const auto v=ImGui::GetCursorScreenPos();
                        const float prefix=field>52?14.f:3.f;
                        draw.AddRectFilled(v,{v.x+field,v.y+25},Field,3);
                        if(prefix>3)
                        {
                            draw.AddRectFilled(v,{v.x+prefix+2,v.y+25},
                                (tints[axis]&~IM_COL32_A_MASK)|(41u<<IM_COL32_A_SHIFT),3,ImDrawFlags_RoundCornersLeft);
                            Text(draw,{v.x+4,v.y+5},14,tints[axis],axes[axis],true);
                        }
                        else draw.AddRectFilled({v.x,v.y+3},{v.x+2,v.y+21},tints[axis]);
                        ImGui::SetCursorPosX(ImGui::GetCursorPosX()+prefix);
                        ImGui::SetNextItemWidth(field-prefix);
                        const bool editing=m_Editing && m_Editing->cell==cell;
                        const double original=selection.values[cell];
                        double value=editing?m_Editing->value:std::abs(original)<1.e-8?0.:original;
                        const bool mixed=selection.mixed[cell]&&!editing;
                        if(mixed) ImGui::PushStyleColor(ImGuiCol_Text,IM_COL32(0,0,0,0));
                        const bool changed=ImGui::DragScalar("##axis",ImGuiDataType_Double,&value,
                            row==1?.5f:.01f,nullptr,nullptr,row==1?"%.1f":"%.2f",ImGuiSliderFlags_NoRoundToFormat);
                        if(mixed)
                        {
                            ImGui::PopStyleColor();
                            Text(draw,{v.x+prefix+6,v.y+3},16,Muted,"---");
                        }
                        ImGuiTrace::TraceLastItem("Inspector",labels[row],axes[axis]);
                        if(ImGui::IsItemActivated())
                            m_Editing=AxisEdit{actor,doc.GetSceneId(),revision,cell,value,ids,
                                ImGui::GetIO().KeyCtrl||ImGui::TempInputIsActive(ImGui::GetItemID())};
                        if(m_Editing && m_Editing->cell==cell)
                        {
                            if(changed) m_Editing->value=value;
                            const bool cancel=ImGui::IsKeyPressed(ImGuiKey_Escape);
                            if(!cancel && ImGui::IsItemDeactivatedAfterEdit() && std::isfinite(value) &&
                               (value!=original || (selection.mixed[cell] && m_Editing->absolute)) &&
                               doc.GetSelectedActorIds()==ids && revision==m_Context.GetWorld().GetMutationRevision())
                            {
                                const bool relative=ids.size()>1 && !m_Editing->absolute;
                                m_Dialogs.Report(WriteSelectionAxis(m_Context,cell,relative?value-original:value,relative,m_Uniform));
                            }
                            if(!cancel && ImGui::IsItemActive() && std::isfinite(value) &&
                                (changed || value!=original))
                            {
                                const bool relative=ids.size()>1 && !m_Editing->absolute;
                                m_PreviewAxis=bool(PreviewSelectionAxis(m_Context,cell,relative?value-original:value,
                                    relative,m_Uniform));
                            }
                            if(cancel || ImGui::IsItemDeactivated()) m_Editing.reset();
                        }
                        if(ImGui::IsItemClicked(ImGuiMouseButton_Right))
                        {
                            m_Expression.fill(0);
                            if(!selection.mixed[cell])
                                std::snprintf(m_Expression.data(),m_Expression.size(),"%.10g",original);
                            m_FormulaAxis=cell;
                            showFormula=true;
                        }
                        double delta=m_Pinned?value-m_Pinned->values[cell]:0.;
                        if(row==1) delta=std::remainder(delta,360.);
                        if(m_Pinned && (selection.mixed[cell] || std::abs(delta)>1.e-6))
                            draw.AddCircleFilled({v.x+field-3,v.y+3},2,Amber);
                        if(ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
                        {
                            ImGui::BeginTooltip();
                            ImGui::Text("%s %s   %.8g%s",labels[row],axes[axis],value,row==1?" deg":row==0?" m":"");
                            if(m_Pinned) ImGui::Text("Pinned   %.8g     Active change   %+.8g",m_Pinned->values[cell],delta);
                            ImGui::TextDisabled("Drag to adjust    Ctrl+click for a value\nRight-click for units and expressions");
                            ImGui::EndTooltip();
                        }
                        ImGui::PopID();
                    }
                    ImGui::SameLine(0,2);
                    ImGui::PushID(20+row);
                    if(Tool("reset",Glyph::Refresh,nullptr,"Reset row for selection",Fill::Quiet,23,23))
                        m_Dialogs.Report(ResetSelectionRow(m_Context,row));
                    ImGui::PopID();
                }
                ImGui::PopStyleVar(2);
                if(showFormula) ImGui::OpenPopup("Axis formula");
                FormulaPopup();
            }

            struct ScalarDraft
            {
                Id target,actor;
                Ant::Guid scene;
                std::uint64_t revision;
                std::string field;
                double value;
            };
            std::optional<ScalarDraft> m_Scalar;
            std::array<char,160> m_AssetQuery{};

            void DrawNumber(const EditorInspectorPropertyRow& row,float width)
            {
                const auto revision=m_Context.GetWorld().GetMutationRevision();
                auto& doc=m_Context.GetDocument();
                const auto actor=doc.GetSelectedActorId();
                if(m_Scalar && (m_Scalar->revision!=revision || m_Scalar->scene!=doc.GetSceneId() ||
                    actor!=m_Scalar->actor || !m_Context.CanEditSelection())) m_Scalar.reset();
                const bool small=row.m_Value.GetType()==Ant::Reflection::PropertyValueType::Float;
                const bool active=m_Scalar && m_Scalar->target==row.m_TargetId && m_Scalar->field==row.m_PropertyName;
                const double original=small ? double(row.m_Value.AsFloat()) : row.m_Value.AsDouble();
                double value=active ? m_Scalar->value : original;
                const double low=row.m_MinValue.value_or(-1.e15),high=row.m_MaxValue.value_or(1.e15);
                const float step=std::clamp(static_cast<float>(std::abs(original))*.003f,.001f,1.f);
                ImGui::SetNextItemWidth(width);
                const auto p=ImGui::GetCursorScreenPos();
                const bool mixed=row.m_bMixed && !active;
                if(mixed) ImGui::PushStyleColor(ImGuiCol_Text,IM_COL32(0,0,0,0));
                const bool changed=ImGui::DragScalar("##adjust",ImGuiDataType_Double,&value,step,
                    &low,&high,"%.6g",ImGuiSliderFlags_AlwaysClamp|ImGuiSliderFlags_NoRoundToFormat);
                if(mixed)
                {
                    ImGui::PopStyleColor();
                    UI::Text(*ImGui::GetWindowDrawList(),{p.x+7,p.y+4},15,UI::Muted,"Multiple values",false,width-8);
                }
                if(ImGui::IsItemActivated())
                    m_Scalar=ScalarDraft{row.m_TargetId,actor,doc.GetSceneId(),revision,row.m_PropertyName,value};
                if(m_Scalar && m_Scalar->target==row.m_TargetId && m_Scalar->field==row.m_PropertyName)
                {
                    if(changed) m_Scalar->value=value;
                    if(ImGui::IsKeyPressed(ImGuiKey_Escape)) m_Scalar.reset();
                    else if(ImGui::IsItemDeactivated())
                    {
                        if(ImGui::IsItemDeactivatedAfterEdit() && std::isfinite(value) && (value!=original || row.m_bMixed))
                            m_Dialogs.Report(Assign(row,
                                small?Value::FromFloat(static_cast<float>(value)):Value::FromDouble(value)));
                        m_Scalar.reset();
                    }
                }
                ImGui::SetItemTooltip("Drag to adjust  /  Ctrl+click to enter an exact value");
            }

            enum class Combo { None, Motion, Response, ColliderSpace };

            static Combo Choice(const EditorInspectorPropertyRow& row)
            {
                if(row.m_Value.GetType()!=Ant::Reflection::PropertyValueType::Int64) return Combo::None;
                if(row.m_PropertyPath.starts_with("Components[RigidBodyComponent") && row.m_PropertyName=="Motion")
                    return Combo::Motion;
                if(row.m_PropertyPath.starts_with("Components[BoxColliderComponent"))
                {
                    if(row.m_PropertyName=="Kind") return Combo::Response;
                    if(row.m_PropertyName=="Space") return Combo::ColliderSpace;
                }
                return Combo::None;
            }

            void DrawChoice(Combo combo,const EditorInspectorPropertyRow& row,float width)
            {
                struct Option {std::int64_t key; const char* label;};
                constexpr Option motion[]={{0,"Static"},{1,"Kinematic"},{2,"Dynamic"}};
                constexpr Option response[]={{1,"Block"},{2,"Trigger"},{4,"Interact"}};
                constexpr Option space[]={{0,"Component local"},{1,"World axes (legacy)"}};
                std::span<const Option> items=motion;
                if(combo==Combo::Response) items=response;
                if(combo==Combo::ColliderSpace) items=space;
                const auto current=row.m_Value.AsInt64();
                const auto selected=std::ranges::find(items,current,&Option::key);
                ImGui::SetNextItemWidth(width);
                const char* text=row.m_bMixed ? "Multiple values" : selected==items.end()?"Unknown":selected->label;
                if(ImGui::BeginCombo("##choice",text))
                {
                    for(const auto& item:items)
                        if(ImGui::Selectable(item.label,!row.m_bMixed && item.key==current))
                            m_Dialogs.Report(Assign(row,Value::FromInt64(item.key)));
                    ImGui::EndCombo();
                }
            }

            void DrawAssetSlot(const EditorInspectorPropertyRow& row,float width)
            {
                using namespace Ant::Asset;
                const auto type=row.m_PropertyName=="StaticMesh"?AssetType::StaticMesh:AssetType::Material;
                const auto& current=row.m_Value.AsAssetReference().m_Path;
                const auto ref=AssetReference::Parse(current);
                const auto path=ref ? ref.GetValue().GetAssetPath().ToString():current;
                std::string caption=path.empty()?"None":path.substr(path.find_last_of('/')+1);
                if(auto end=caption.find_last_of('.');end!=std::string::npos) caption.resize(end);
                const bool reveal=ref && !row.m_bMixed && width>106.f && !path.empty();
                const auto& entries=m_Context.GetAssetBrowserModel().GetEntries();
                if(reveal && ImGui::GetContentRegionAvail().x>151.f)
                {
                    const auto p=ImGui::GetCursorScreenPos();
                    const auto entry=std::ranges::find(entries,path,&EditorAssetEntry::m_AssetPathText);
                    auto* cache=m_Context.GetProjectBrowser().Thumbnails();
                    ImGui::GetWindowDrawList()->AddRectFilled(p,{p.x+34,p.y+25},UI::Field,3);
                    if(entry==entries.end() || !cache || !cache->Draw(*entry,p,{34,25}))
                        UI::Icon(*ImGui::GetWindowDrawList(),type==AssetType::StaticMesh?UI::Glyph::Cube:UI::Glyph::Material,
                                {p.x+17,p.y+12},16,UI::Muted);
                    if(ImGui::InvisibleButton("##locate",{34,25})) m_Dialogs.RevealAsset(path);
                    ImGui::SetItemTooltip("Find %s in Content Browser",caption.c_str());
                    ImGui::SameLine(0,3);
                    width-=37;
                }
                ImGui::SetNextItemWidth(reveal ? width-28 : width);
                std::optional<std::string> change;
                if(ImGui::BeginCombo("##asset",row.m_bMixed?"Multiple values":caption.c_str(),ImGuiComboFlags_HeightLarge))
                {
                    if(ImGui::IsWindowAppearing()) m_AssetQuery.fill(0);
                    UI::Search("search",m_AssetQuery.data(),m_AssetQuery.size(),"Filter assets",260,ImGui::IsWindowAppearing());
                    if(ImGui::Selectable("None",current.empty())) change="";
                    const ImGuiTextFilter filter(m_AssetQuery.data());
                    for(const auto& entry:m_Context.GetAssetBrowserModel().GetEntries())
                    {
                        if(entry.m_Type!=type || !filter.PassFilter(entry.m_AssetPathText.c_str())) continue;
                        ImGui::PushID(entry.m_AssetPathText.c_str());
                        const auto p=ImGui::GetCursorScreenPos();
                        if(ImGui::Selectable("##assign",entry.m_AssetPathText==path,0,{0,34}))
                            change=AssetReference::FromIdAndPath(entry.m_Data.m_Id,entry.m_Data.m_Path,type).ToSerializedString();
                        auto& draw=*ImGui::GetWindowDrawList();
                        auto* cache=m_Context.GetProjectBrowser().Thumbnails();
                        if(!cache || !cache->Draw(entry,p,{43,32}))
                            UI::Icon(draw,type==AssetType::StaticMesh?UI::Glyph::Cube:UI::Glyph::Material,
                                {p.x+20,p.y+16},18,UI::Muted);
                        UI::Text(draw,{p.x+52,p.y+7},17,UI::Ink,entry.m_DisplayName.c_str(),false,210);
                        ImGui::SetItemTooltip("%s",entry.m_AssetPathText.c_str());
                        ImGui::PopID();
                    }
                    ImGui::EndCombo();
                }
                else if(ImGui::BeginDragDropTarget())
                {
                    const auto* payload=ImGui::AcceptDragDropPayload(type==AssetType::StaticMesh?"ANT_PLACE":"ANT_MATERIAL");
                    if(payload && payload->DataSize>1)
                    {
                        std::string source(static_cast<const char*>(payload->Data),payload->DataSize-1);
                        if(type==AssetType::Material || source.starts_with("asset://")) change=std::move(source);
                    }
                    ImGui::EndDragDropTarget();
                }
                if(change)
                    m_Dialogs.Report(Assign(row,Value::FromAssetReference(*change)));
                else ImGui::SetItemTooltip("%s",path.empty()?"Choose an asset, or drop one here":path.c_str());
                if(reveal)
                {
                    ImGui::SameLine(0,2);
                    if(UI::Tool("browse",UI::Glyph::FolderOpen,nullptr,"Find in Content Browser",UI::Fill::Quiet,25,24))
                        m_Dialogs.RevealAsset(path);
                }
            }

            void DrawRows(const EditorInspectorSnapshot& snapshot, Id target,bool root=false)
            {
                using namespace UI;
                for (const auto& row : snapshot.m_PropertyRows)
                {
                    if (row.m_TargetId!=target || row.m_PropertyPath=="Actor.DebugLabel") continue;
                    const bool favorite=m_Dialogs.m_PropertyFavorites.contains(row.m_PropertyPath);
                    if(m_Favorites && !favorite) continue;
                    if (root && !m_Filter[0] && row.m_PropertyName=="RelativeTransform") continue;
                    if (!Matches(row.m_DisplayName.c_str()) && !Matches(row.m_PropertyPath.c_str())) continue;
                    ImGui::PushID(row.m_PropertyPath.c_str());
                    const auto val=DisplayValue(row.m_Value);
                    const float w=ImGui::GetContentRegionAvail().x;
                    const float key=std::max(64.f,std::floor(w*.45f));
                    const auto p=ImGui::GetCursorScreenPos();
                    auto& draw=*ImGui::GetWindowDrawList();
                    const auto choice=Choice(row);
                    const char* title=choice==Combo::Motion?"Motion":choice==Combo::Response?"Response":
                        choice==Combo::ColliderSpace?"Space":row.m_DisplayName.c_str();
                    ++m_Shown;
                    ImGui::InvisibleButton("##name",{key-6,22});
                    const bool hover=ImGui::IsItemHovered();
                    const auto left=row.m_bMixed?11.f:4.f;
                    if(row.m_bMixed) draw.AddCircleFilled({p.x+3,p.y+11},2.5,Amber);
                    draw.AddLine({p.x-3,p.y+26},{p.x+w,p.y+26},IM_COL32(255,255,255,9));
                    draw.AddLine({p.x+key-5,p.y-1},{p.x+key-5,p.y+26},IM_COL32(255,255,255,11));
                    Text(draw,{p.x+left,p.y+4},16,hover || row.m_bMixed?Ink:Caption,title,
                        false,key-left-(favorite || hover?26.f:10.f));
                    if(favorite || hover) Icon(draw,Glyph::Star,{p.x+key-16,p.y+12},14,favorite?Amber:Muted);
                    if(row.m_bMixed) ImGui::SetItemTooltip("Mixed values on %zu components. Editing replaces all of them.",row.m_SelectionTargets.size());
                    else ImGui::SetItemTooltip("%s    Right-click for actions",row.m_PropertyPath.c_str());
                    if(ImGui::BeginPopupContextItem("Options"))
                    {
                        ImGui::SeparatorText(title);
                        PinField(row.m_PropertyPath);
                        const bool references=row.m_ValueType==Ant::Reflection::PropertyValueType::AssetReference ||
                            row.m_ValueType==Ant::Reflection::PropertyValueType::SceneObjectReference;
                        if(ImGui::MenuItem("Copy value",nullptr,false,!row.m_bMixed))
                            m_Copy=PropertyCopy{row.m_PropertyName,row.m_Value,m_Context.GetDocument().GetSceneId()};
                        if(ImGui::MenuItem("Paste value",nullptr,false,row.m_bEditable && !row.m_bReadOnly && m_Copy &&
                            m_Copy->field==row.m_PropertyName && m_Copy->value.GetType()==row.m_Value.GetType() &&
                            (!references || m_Copy->level==m_Context.GetDocument().GetSceneId())))
                            m_Dialogs.Report(Assign(row,m_Copy->value));
                        if(ImGui::MenuItem("Copy property path")) ImGui::SetClipboardText(row.m_PropertyPath.c_str());
                        ImGui::EndPopup();
                    }
                    ImGui::SameLine();
                    using Type=Ant::Reflection::PropertyValueType;
                    const auto kind=row.m_Value.GetType();
                    const float fieldWidth=std::max(32.f,w-key);
                    if(row.m_bEditable && choice!=Combo::None)
                        DrawChoice(choice,row,fieldWidth);
                    else if(row.m_bEditable && (kind==Type::Double || kind==Type::Float))
                        DrawNumber(row,fieldWidth);
                    else if(row.m_bEditable && kind==Type::LinearColor)
                    {
                        const auto& rgba=row.m_Value.AsLinearColor();
                        if(ImGui::ColorButton("##tint",{rgba.R(),rgba.G(),rgba.B(),rgba.A()},
                            ImGuiColorEditFlags_Float|ImGuiColorEditFlags_AlphaPreviewHalf,{fieldWidth,23}))
                            BeginProperty(row);
                    }
                    else if(row.m_bEditable && kind==Type::AssetReference &&
                        (row.m_PropertyName=="StaticMesh" || row.m_PropertyName=="Material"))
                        DrawAssetSlot(row,fieldWidth);
                    else if (kind==Type::Bool && row.m_bEditable)
                    {
                        bool checked=row.m_Value.AsBool();
                        if(row.m_bMixed) ImGui::PushItemFlag(ImGuiItemFlags_MixedValue,true);
                        if(ImGui::Checkbox("##value",&checked))
                            m_Dialogs.Report(Assign(row,Value::FromBool(checked)));
                        if(row.m_bMixed) ImGui::PopItemFlag();
                    }
                    else
                    {
                        const float vw=std::max(32.f,w-key);
                        const auto x=ImGui::GetCursorScreenPos();
                        ImGui::BeginDisabled(!row.m_bEditable);
                        ImGui::PushStyleColor(ImGuiCol_Button,Field);
                        if(ImGui::Button("##value",{vw,23})) BeginProperty(row);
                        ImGui::PopStyleColor();
                        Text(draw,{x.x+6,x.y+3},15,Ink,row.m_bMixed?"Multiple values":val.empty()?"None":val.c_str(),false,vw-16);
                        ImGui::EndDisabled();
                        if(ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort|ImGuiHoveredFlags_AllowWhenDisabled))
                        {
                            ImGui::BeginTooltip(); ImGui::PushTextWrapPos(430);
                            ImGui::TextUnformatted(val.c_str()); ImGui::PopTextWrapPos(); ImGui::EndTooltip();
                        }
                    }
                    ImGui::PopID();
                }
            }

            struct AxisEdit {Id actor;Ant::Guid scene;std::uint64_t revision;int cell;double value;
                std::vector<Id> selection;bool absolute;};
            bool m_Uniform=false;
            std::optional<AxisEdit> m_Editing;
            std::array<char,160> m_Filter{};

            void DrawPrefabOverrides(const Ant::Serialization::PrefabInstance& instance)
            {
                if (!ImGui::TreeNode("Prefab overrides"))
                    return;
                ImGui::TextUnformatted(instance.m_Asset.GetPath().c_str());
                ImGui::Text("Revision %llu", static_cast<unsigned long long>(instance.m_Revision));
                for (const auto& key : instance.m_Overrides)
                {
                    const auto id = instance.m_Mapping.at(key.m_TemplateObject);
                    const auto description = key.m_Property + " / " + id.ToString();
                    ImGui::PushID(description.c_str());
                    ImGui::TextWrapped("%s", description.c_str());
                    if (ImGui::SmallButton("Apply to prefab"))
                        m_Dialogs.Report(m_Context.GetDocument().ApplyPrefabOverride(id, key.m_Property));
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Revert override"))
                        m_Dialogs.Report(m_Context.GetDocument().RevertPrefabOverride(id, key.m_Property));
                    ImGui::PopID();
                }
                ImGui::TreePop();
            }

            void DrawComponent(const EditorInspectorSnapshot& snapshot,
                               const EditorInspectorComponentRow& component, bool fromPrefab)
            {
                if (!m_Category.empty() && m_Category!=component.m_TypeName) return;
                if(m_Favorites && !std::ranges::any_of(snapshot.m_PropertyRows,[&](const auto& row){
                    return row.m_TargetId==component.m_Id && m_Dialogs.m_PropertyFavorites.contains(row.m_PropertyPath);
                })) return;
                if (m_Filter[0] && !Matches(component.m_DisplayName.c_str()) &&
                    !std::ranges::any_of(snapshot.m_PropertyRows,[&](const auto& row) {
                        return row.m_TargetId==component.m_Id &&
                            (Matches(row.m_DisplayName.c_str()) || Matches(row.m_PropertyPath.c_str()));
                    })) return;
                if (Ant::Script::IsManagedFieldComponentType(component.m_TypeName))
                    return;
                if (component.m_TypeName == Ant::Script::ManagedComponentTypeName)
                {
                    DrawManagedComponent(component.m_Id);
                    return;
                }
                ImGui::PushID(component.m_Id.ToString().c_str());
                auto title=component.m_DisplayName;
                if(title.ends_with("Component") && title.size()>9) title.resize(title.size()-9);
                if(title=="StaticMesh") title="Static Mesh";
                if(title=="DirectionalLight") title="Directional Light";
                if(title=="PointLight") title="Point Light";
                if(title=="SkyLight") title="Sky Light";
                if(title=="BoxCollider") title="Box Collider";
                if(title=="RigidBody") title="Rigid Body";
                const bool light=title.find("Light")!=title.npos;
                const auto symbol=title=="Camera"?UI::Glyph::Camera:light?UI::Glyph::Sun:
                    title=="Rigid Body"?UI::Glyph::Bolt:title=="Box Collider"?UI::Glyph::Crosshair:
                    title=="Static Mesh"?UI::Glyph::Cube:UI::Glyph::Layers;
                const bool opened=Section("component",title.c_str(),symbol,light?UI::Amber:
                    title=="Rigid Body"?UI::Violet:title=="Box Collider"?UI::Lime:UI::Blue,
                    fromPrefab?0.f:31.f,m_Filter[0] || !m_Category.empty() || m_Favorites);
                if(!fromPrefab)
                {
                    ImGui::SameLine(std::max(118.f,ImGui::GetWindowWidth()-35));
                    if(UI::Tool("actions",UI::Glyph::More,nullptr,"Component actions",UI::Fill::Quiet,24,23))
                        ImGui::OpenPopup("Component options");
                    if(ImGui::BeginPopup("Component options"))
                    {
                        ImGui::TextDisabled("%s",component.m_DisplayName.c_str());
                        if(ImGui::MenuItem("Remove component"))
                            m_Dialogs.Report(m_Context.GetDocument().RemoveComponent(component.m_Id));
                        ImGui::EndPopup();
                    }
                }
                if(opened)
                {
                    if (!component.m_Diagnostics.empty()) ImGui::TextWrapped("%s", component.m_Diagnostics.c_str());
                    DrawRows(snapshot, component.m_Id,component.m_bRoot);
                    if (!fromPrefab && component.m_bSpatial && !component.m_bRoot &&
                        ImGui::BeginCombo("Parent", component.m_ParentId.IsValid() ? component.m_ParentId.ToString().c_str() : "None"))
                    {
                        if (ImGui::Selectable("None", !component.m_ParentId.IsValid()))
                            m_Dialogs.Report(m_Context.GetDocument().ReparentComponent(component.m_Id, {}));
                        for (const auto& other : snapshot.m_Components)
                        {
                            if (!other.m_bSpatial || other.m_Id == component.m_Id) continue;
                            const std::string label = other.m_TypeName + " / " + other.m_Id.ToString();
                            if (ImGui::Selectable(label.c_str(), component.m_ParentId == other.m_Id))
                                m_Dialogs.Report(m_Context.GetDocument().ReparentComponent(component.m_Id, other.m_Id));
                        }
                        ImGui::EndCombo();
                    }

                }
                ImGui::PopID();
            }

            void DrawManagedTypes(Id actor)
            {
                ImGui::SetNextItemWidth(226);
                if (!ImGui::BeginCombo("##scriptType", "+  Add C# component"))
                    return;
                m_Context.RequestManagedComponentSchema();
                if (!m_Context.IsManagedSchemaPending() && ImGui::Selectable("Refresh C# types"))
                    m_Context.RequestManagedComponentSchema(true);
                if (m_Context.IsManagedSchemaPending())
                {
                    ImGui::TextDisabled("Preparing C# types...");
                    ImGui::EndCombo();
                    return;
                }
                const auto& diagnostic = m_Context.GetManagedComponentSchemaDiagnostic();
                if (!diagnostic.empty())
                    ImGui::TextWrapped("%s", diagnostic.c_str());
                for (const auto& type : m_Context.GetManagedComponentSchema().m_Types)
                {
                    ImGui::PushID(type.m_Id.c_str());
                    if (ImGui::Selectable(type.m_DisplayName.c_str()))
                    {
                        const auto added = m_Context.GetDocument().AddManagedComponent(actor, type.m_Id);
                        if (!added)
                            m_Dialogs.Report(Ant::Status::Failure(added.GetError()));
                    }
                    ImGui::PopID();
                }
                ImGui::EndCombo();
            }

            void DrawManagedComponent(Id id)
            {
                using namespace Ant::Script;
                m_Context.RequestManagedComponentSchema();
                const bool pending = m_Context.IsManagedSchemaPending();
                const auto component = m_Context.InspectManagedComponent(id);
                if (!component)
                    return;
                const auto& schema = m_Context.GetManagedComponentSchema();
                const auto* type = schema.FindType(component->m_Type);
                if (!type)
                    type = schema.FindClrType(component->m_Type);
                ImGui::PushID(id.ToString().c_str());
                if (ImGui::TreeNodeEx("managed", ImGuiTreeNodeFlags_DefaultOpen, "%s",
                    type ? type->m_DisplayName.c_str() : component->m_Type.c_str()))
                {
                    const auto& diagnostic = m_Context.GetManagedComponentSchemaDiagnostic();
                    if (pending)
                        ImGui::TextDisabled("Preparing C# types...");
                    else if (!diagnostic.empty())
                    {
                        ImGui::TextWrapped("%s", diagnostic.c_str());
                        if (ImGui::SmallButton("Retry C# build"))
                            m_Context.RequestManagedComponentSchema(true);
                    }
                    else if (!type)
                        ImGui::TextWrapped("The C# type is missing. Restore its declaration and refresh C# types.");
                    if (type && !pending)
                    {
                        for (const auto& field : type->m_Fields)
                        {
                            ImGui::PushID(field.m_Id.c_str());
                            try
                            {
                                const auto value = component->GetFieldValue(field);
                                ValidateManagedFieldValue(field.m_Kind, value);
                                ImGui::TextWrapped("%s  %s", field.m_DisplayName.c_str(), DisplayValue(value).c_str());
                                ImGui::SameLine();
                                if (ImGui::SmallButton("Edit"))
                                    BeginEdit(id, field.m_Id, Kind::ManagedField, value);
                            }
                            catch (const std::exception& error)
                            {
                                ImGui::TextWrapped("%s  %s", field.m_DisplayName.c_str(), error.what());
                            }
                            ImGui::PopID();
                        }
                    }
                    for (const auto& field : component->m_Fields)
                        if (pending || !type || !type->FindField(field.m_Field))
                            ImGui::TextWrapped("%s  %s (stored)", field.m_Field.c_str(), DisplayValue(field.m_Value).c_str());
                    const auto prefab = m_Context.GetDocument().GetPrefabInstance(id);
                    if ((!prefab || prefab->m_LocalComponents.contains(id)) && ImGui::SmallButton("Remove component"))
                        m_Dialogs.Report(m_Context.GetDocument().RemoveComponent(id));
                    ImGui::TreePop();
                }
                ImGui::PopID();
            }

            void DrawManagedReferencePicker(Draft& draft)
            {
                using Type = Ant::Reflection::PropertyValueType;
                if (draft.m_Value.GetType() == Type::SceneObjectReference && ImGui::BeginCombo("Choose actor", "Scene actors"))
                {
                    if (ImGui::Selectable("None"))
                        draft.m_Text.clear();
                    m_Context.GetWorld().ForEachActor([&](const Ant::Scene::Actor& actor) {
                        const auto id = actor.GetSceneObjectId().ToString();
                        ImGui::PushID(id.c_str());
                        if (ImGui::Selectable(actor.GetDebugLabel().c_str(), draft.m_Text == id))
                            draft.m_Text = id;
                        ImGui::PopID();
                    });
                    ImGui::EndCombo();
                }
                if (draft.m_Value.GetType() == Type::AssetReference && ImGui::BeginCombo("Choose asset", "Project assets"))
                {
                    if (ImGui::Selectable("None"))
                        draft.m_Text.clear();
                    for (const auto& entry : m_Context.GetAssetBrowserModel().GetEntries())
                    {
                        if (ImGui::Selectable(entry.m_AssetPathText.c_str()))
                            draft.m_Text = entry.m_AssetPathText;
                    }
                    ImGui::EndCombo();
                }
            }

            void BeginEdit(Id target, const std::string& name, Kind kind, const Value& value)
            {
                m_Draft.emplace(Draft{m_Context.GetDocument().GetSelectedActorId(), target, m_Context.GetDocument().GetSceneId(),
                    m_Context.GetWorld().GetMutationRevision(), name, kind, value, PropertyText(value), {}});
            }

            void DrawEdit()
            {
                constexpr const char* title = "Edit value";
                if (m_Draft && !ImGui::IsPopupOpen(title)) ImGui::OpenPopup(title);
                if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
                if (m_Draft)
                {
                    Draft& draft = *m_Draft;
                    ImGui::TextUnformatted(draft.m_Name.c_str());
                    if(!draft.m_Targets.empty()) ImGui::TextDisabled("Set on %zu components",draft.m_Targets.size());
                    if (draft.m_Kind == Kind::ManagedField)
                        DrawManagedReferencePicker(draft);
                    if (ImGui::IsWindowAppearing() && draft.m_Kind==Kind::Label) ImGui::SetKeyboardFocusHere();
                    const bool valid = DrawPropertyFields(draft.m_Value, draft.m_Text);
                    if (!draft.m_Error.empty()) ImGui::TextWrapped("%s", draft.m_Error.c_str());
                    ImGui::BeginDisabled(!valid);
                    if (ImGui::Button("Apply") || (valid && ImGui::IsKeyPressed(ImGuiKey_Enter)))
                    {
                        auto& doc = m_Context.GetDocument();
                        Ant::Status result = Ant::Status::Success();
                        switch (draft.m_Kind)
                        {
                        case Kind::Label: result = doc.RenameActor(draft.m_Target, draft.m_Value.AsString()); break;
                        case Kind::Transform: result = doc.SetTransform(draft.m_Target, draft.m_Value.AsTransform()); break;
                        case Kind::Property:
                            result = draft.m_Targets.empty() ? doc.SetProperty(draft.m_Target,draft.m_Name,draft.m_Value)
                                : doc.SetCommonProperty(draft.m_Targets,draft.m_Name,draft.m_Value);
                            break;
                        case Kind::ManagedField: result = doc.SetManagedField(draft.m_Target, draft.m_Name, draft.m_Value); break;
                        }
                        if (result) m_Draft.reset();
                        else draft.m_Error = result.GetError();
                    }
                    ImGui::EndDisabled();
                    ImGui::SameLine();
                    if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) m_Draft.reset();
                }
                if (!m_Draft) ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }

            std::optional<Draft> m_Draft;
#endif
            EditorContext& m_Context;
            EditorSceneDialogs& m_Dialogs;
            EditorInspectorModel m_Model;
        };
    }

    Ant::UniquePtr<Ant::DebugUI::IDebugUIPanel> CreateInspectorPanel(EditorContext& context, EditorSceneDialogs& dialogs)
    {
        return Ant::MakeUnique<InspectorPanel>(context, dialogs);
    }
}
