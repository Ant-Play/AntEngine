#include "EditorMaterialGraphPanel.h"
#if defined(_WIN32)

#include "EditorContext.h"
#include "EditorProjectBrowser.h"
#include "EditorThumbnails.h"
#include "EditorUI.h"
#include "EditorImGuiTrace.h"
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

namespace Ant::Editor
{
    using namespace UI;

    namespace
    {
        using Graph=Serialization::MaterialGraph;
        using Op=Serialization::GraphOp;
        using Node=Serialization::MaterialNode;
        using Type=Serialization::GraphType;
        using Pin=Serialization::MaterialPin;
        using Point=ImVec2;

        constexpr float Box=202, SurfaceBox=252, Bar=34, Row=30, Start=56;
        constexpr auto Mint=IM_COL32(94,212,183,255), Gold=IM_COL32(244,191,94,255);
        constexpr auto Aqua=IM_COL32(108,185,250,255), Purple=IM_COL32(183,147,250,255);

        ImU32 Tint(Type type)
        {
            return type==Type::Scalar?Mint:type==Type::Texture?Purple:Gold;
        }

        float Height(const Node* node)
        {
            if(!node) return Start+Graph::PinCount*Row-8;
            if(Graph::Inputs(node->m_Op)) return Start+Graph::Inputs(node->m_Op)*Row-8;
            return node->m_Op==Op::Color || node->m_Op==Op::Texture?102.f:81.f;
        }

        const char* Socket(Op op,int i)
        {
            if(i==2) return "Amount";
            if(op==Op::Power) return i?"Exponent":"Base";
            if(op==Op::Channel) return "RGBA";
            if(Graph::Inputs(op)==1) return "Input";
            return i?"B":"A";
        }

        const char* TypeName(Type type)
        {
            return type==Type::Color?"Color":type==Type::Texture?"Texture":"Scalar";
        }

        std::string Number(float f)
        {
            char b[28]{};
            std::snprintf(b,sizeof b,"%.4g",f);
            return b;
        }

        ImU32 Swatch(const std::array<float,4>& rgba)
        {
            const auto encode=[](float f){return std::pow(std::clamp(f,0.f,1.f),1/2.2f);};
            return ImGui::ColorConvertFloat4ToU32({encode(rgba[0]),encode(rgba[1]),encode(rgba[2]),1});
        }

        const char* Description(Op op)
        {
            switch(op)
            {
            case Op::Scalar:return "A constant or a scalar weight";
            case Op::Color:return "Linear red, green, blue and opacity";
            case Op::Texture:return "Texture binding for an albedo, normal or ORM slot";
            case Op::Mix:return "Blend A to B using a weight between zero and one";
            case Op::Power:return "Raise the positive part of the base to a power";
            case Op::Channel:return "Read one channel from a color";
            case Op::Saturate:return "Clamp each channel to the unit interval";
            case Op::OneMinus:return "Invert each channel";
            case Op::Multiply:return "Scale a color or multiply components";
            case Op::Add:return "Add components";
            case Op::Subtract:return "Subtract B from A";
            }
            return "";
        }
    }

    EditorMaterialGraphPanel::EditorMaterialGraphPanel(EditorContext& context)
        :m_Context(context),m_View(context.AssetViewer()) {}

    void EditorMaterialGraphPanel::Open()
    {
        m_Graph=m_View.ReadGraph();
        if(m_ClipboardProject!=m_Context.GetProjectContext().GetProjectFile()) m_Clipboard={};
        m_Marquee.reset();
        m_Group.clear();
        m_Find=m_MapPan=false;
        m_NoticeUntil=0;
        Frame();
        m_Scale=1;
        m_Pan={};
        m_Panning=false;
        m_Message.clear();
        m_Move.reset();
        m_Wire.reset();
        m_Drag=-1;
        Saved();
        Select(m_Graph.m_Pins[0]);
        Refresh();
    }

    void EditorMaterialGraphPanel::Select(int id)
    {
        m_Adjusting=false;
        m_Selected=id;
        m_Group.clear();
        if(id) m_Group.insert(id);
    }

    void EditorMaterialGraphPanel::SelectMany(GraphSelection ids,int preferred)
    {
        m_Adjusting=false;
        m_Group=std::move(ids);
        m_Selected=m_Group.empty()?0:m_Group.contains(preferred)?preferred:*m_Group.begin();
    }

    void EditorMaterialGraphPanel::Pick(int id,bool append,bool toggle)
    {
        if(!id) {Select(0);return;}
        if(toggle && m_Group.contains(id))
        {
            m_Group.erase(id);
            if(m_Selected==id) m_Selected=m_Group.empty()?0:*m_Group.begin();
        }
        else
        {
            if(!append && !toggle && !m_Group.contains(id)) m_Group.clear();
            m_Group.insert(id);
            m_Selected=id;
        }
        m_Adjusting=false;
    }

    void EditorMaterialGraphPanel::Restore(Snapshot&& snapshot)
    {
        m_Graph=std::move(snapshot.graph);
        SelectMany(std::move(snapshot.selectedNodes),snapshot.selected);
    }

    void EditorMaterialGraphPanel::Saved()
    {
        m_Undo.clear();
        m_Redo.clear();
        m_Adjusting=false;
    }

    void EditorMaterialGraphPanel::Refresh()
    {
        Serialization::MaterialAssetDocument doc;
        if(auto status=m_Graph.Evaluate(doc,&m_Values); !status) m_Message=status.GetError();
    }

    EditorMaterialGraphPanel::Snapshot EditorMaterialGraphPanel::State() const
    {
        return {m_Graph,m_Selected,m_Group,!m_View.GraphSource().empty(),m_View.Appearance()};
    }

    bool EditorMaterialGraphPanel::Apply(Snapshot before,bool sliding)
    {
        if(auto status=m_View.PreviewGraph(m_Graph); !status)
        {
            m_Message=status.GetError();
            Restore(std::move(before));
            return false;
        }
        if(!sliding || !m_Adjusting)
        {
            if(m_Undo.size()>=64) m_Undo.erase(m_Undo.begin());
            m_Undo.push_back(std::move(before));
        }
        m_Adjusting=sliding;
        m_Redo.clear();
        m_Message.clear();
        Refresh();
        return true;
    }

    void EditorMaterialGraphPanel::History(bool redo)
    {
        auto& from=redo?m_Redo:m_Undo;
        auto& to=redo?m_Undo:m_Redo;
        if(from.empty() || m_Move || m_Wire) return;
        const auto current=State();
        const auto& target=from.back();
        if(!target.bound && current.bound) (void)m_View.FlattenGraph();
        auto status=target.bound?m_View.PreviewGraph(target.graph):m_View.PreviewMaterial(target.data);
        if(!status)
        {
            if(!target.bound && current.bound) (void)m_View.PreviewGraph(current.graph);
            m_Message=status.GetError();
            return;
        }
        to.push_back(current);
        Restore(std::move(from.back()));
        from.pop_back();
        m_Message.clear();
        Refresh();
    }

    void EditorMaterialGraphPanel::MoveSelection(Point delta)
    {
        if(!m_Move) return;
        const auto& source=m_Move->graph;
        const float x=m_Drag?source.Find(m_Drag)->m_X:source.m_OutputX;
        const float y=m_Drag?source.Find(m_Drag)->m_Y:source.m_OutputY;
        if(m_Snap!=ImGui::GetIO().KeyShift)
        {
            delta.x=std::round((x+delta.x)/16)*16-x;
            delta.y=std::round((y+delta.y)/16)*16-y;
        }
        if(!m_Drag)
        {
            m_Graph.m_OutputX=x+delta.x;
            m_Graph.m_OutputY=y+delta.y;
            return;
        }
        for(std::size_t i=0;i<m_Graph.m_Nodes.size();++i)
        {
            auto& node=m_Graph.m_Nodes[i];
            if(!m_Group.contains(node.m_Id)) continue;
            node.m_X=source.m_Nodes[i].m_X+delta.x;
            node.m_Y=source.m_Nodes[i].m_Y+delta.y;
        }
    }

    void EditorMaterialGraphPanel::BeginConnection(Port port)
    {
        m_Message.clear();
        m_Wire=port;
        Select(port.id);
    }

    void EditorMaterialGraphPanel::Connect(Port end)
    {
        auto start=*m_Wire;
        m_Wire.reset();
        if(start==end) return;
        if(start.slot>=0) std::swap(start,end);
        if(start.slot>=0 || end.slot<0)
        {
            m_Message="Connect one output to one input.";
            return;
        }
        auto before=State();
        if(auto status=m_Graph.Connect(start.id,end.id,end.slot); !status)
        {
            m_Message=status.GetError();
            return;
        }
        Apply(std::move(before));
    }

    void EditorMaterialGraphPanel::Release(Port port)
    {
        if(port.slot<0) return;
        auto before=State();
        if(auto status=m_Graph.Connect(0,port.id,port.slot); !status)
        {
            m_Message=status.GetError();
            return;
        }
        Apply(std::move(before));
    }

    void EditorMaterialGraphPanel::Remove()
    {
        if(m_Group.empty()) return;
        auto before=State();
        for(const auto id:m_Group) (void)m_Graph.Remove(id);
        Select(0);
        Apply(std::move(before));
    }

    void EditorMaterialGraphPanel::Duplicate()
    {
        if(m_Group.empty()) return;
        auto before=State();
        float top=FLT_MAX,bottom=-FLT_MAX;
        for(const auto& node:m_Graph.m_Nodes) if(m_Group.contains(node.m_Id))
        {
            top=std::min(top,node.m_Y);
            bottom=std::max(bottom,node.m_Y+Height(&node));
        }
        auto status=EditorGraphClipboard::Duplicate(m_Graph,32,bottom-top+20,m_Group,m_Selected);
        if(!status) {m_Message=status.GetError();return;}
        if(Apply(std::move(before))) Frame();
    }

    void EditorMaterialGraphPanel::Copy()
    {
        if(m_Group.empty()) return;
        m_Clipboard.Capture(m_Graph,m_Group,m_Selected);
        m_ClipboardProject=m_Context.GetProjectContext().GetProjectFile();
        m_Notice="Copied "+std::to_string(m_Clipboard.Size())+
            (m_Clipboard.Size()==1?" node":" nodes")+"     /     Ctrl+V to paste";
        m_NoticeUntil=ImGui::GetTime()+2.5;
        m_Message.clear();
    }

    void EditorMaterialGraphPanel::Paste(Point p)
    {
        if(m_Clipboard.Empty()) {m_Message="Copy one or more nodes first.";return;}
        auto before=State();
        const auto status=m_Clipboard.Paste(m_Graph,p.x,p.y,m_Group,m_Selected);
        if(!status) {m_Message=status.GetError();return;}
        if(Apply(std::move(before)))
        {
            m_NoticeUntil=0.;
            if(m_Group.size()>1) Frame();
        }
    }

    void EditorMaterialGraphPanel::Align(bool vertical,bool distribute)
    {
        if(m_Group.size()<(distribute?3u:2u)) return;
        auto before=State();
        std::vector<Node*> nodes;
        for(auto& node:m_Graph.m_Nodes)
            if(m_Group.contains(node.m_Id)) nodes.push_back(&node);
        const auto coord=[&](Node* n)->float&{return vertical?n->m_Y:n->m_X;};
        if(distribute)
        {
            std::stable_sort(nodes.begin(),nodes.end(),[&](auto l,auto r){return coord(l)<coord(r);});
            const auto extent=[&](Node* n){return vertical?Height(n):Box;};
            float total=0;
            for(auto* node:nodes) total+=extent(node);
            const auto span=coord(nodes.back())+extent(nodes.back())-coord(nodes.front());
            const float gap=std::max(12.f,(span-total)/float(nodes.size()-1));
            float position=coord(nodes.front());
            for(auto* node:nodes)
            {
                coord(node)=position;
                position+=extent(node)+gap;
            }
        }
        else
        {
            const auto anchor=coord(m_Graph.Find(m_Selected));
            for(auto* node:nodes) coord(node)=anchor;
        }
        Apply(std::move(before));
    }

    void EditorMaterialGraphPanel::Create(Op kind)
    {
        auto before=State();
        const int id=m_Graph.Add(kind,m_AddAt.x,m_AddAt.y);
        if(!id) {m_Message="The graph already has 256 nodes.";return;}
        Select(id);
        Apply(std::move(before));
    }


    void EditorMaterialGraphPanel::Arrange()
    {
        // Nodes with several consumers go to the left of the deepest consumer.
        // First encounter order follows surface pins so parallel strands stay aligned.
        auto before=State();
        std::map<int,int> levels;
        std::vector<int> order;
        auto visit=[&](auto&& self,int id,int rank)->void {
            if(!id || levels[id]>=rank) return;
            if(!levels[id]) order.push_back(id);
            levels[id]=rank;
            for(auto source:m_Graph.Find(id)->m_Input) self(self,source,rank+1);
        };
        for(auto id:m_Graph.m_Pins) visit(visit,id,1);
        for(const auto& n:m_Graph.m_Nodes) visit(visit,n.m_Id,1);
        std::map<int,float> heights;
        for(auto id:order)
        {
            auto& n=*m_Graph.Find(id);
            const auto rank=levels[id];
            n.m_X=m_Graph.m_OutputX-318*rank;
            auto& y=heights[rank];
            n.m_Y=y;
            y+=Height(&n)+24;
        }
        for(auto& n:m_Graph.m_Nodes)
            n.m_Y+=m_Graph.m_OutputY+(Height(nullptr)+24-heights[levels[n.m_Id]])*.5f;
        if(Apply(std::move(before))) Frame();
    }

    void EditorMaterialGraphPanel::Insert(int pin,Op op)
    {
        auto before=State();
        const auto old=m_Graph.m_Pins[pin];
        const auto wanted=Graph::PinType(Pin(pin));
        const auto& values=m_View.Appearance();
        const float x=m_Graph.m_OutputX-312;
        float y=m_Graph.m_OutputY+pin*Row;
        const int id=m_Graph.Add(op,x,y);
        if(!id) {m_Message="The graph already has 256 nodes.";return;}
        auto& node=*m_Graph.Find(id);
        // Prefer the closest free space along the row.
        auto freeAt=[&](float line){
            return std::ranges::none_of(m_Graph.m_Nodes,[&](const auto& n) {
                return n.m_Id!=id && std::abs(n.m_X-x)<Box+22 && n.m_Y<line+Height(&node)+18 &&
                    n.m_Y+Height(&n)+18>line;
            });
        };
        for(float offset=0;offset<=60000;offset+=24)
        {
            if(freeAt(y+offset)) {node.m_Y=y+offset;break;}
            if(freeAt(y-offset)) {node.m_Y=y-offset;break;}
        }
        if(old)
        {
            node.m_Input[0]=old;
            if(op==Op::Add || op==Op::Subtract) node.m_Constants[1]=0;
            if(op==Op::Mix) node.m_Constants[2]=0;
        }
        else
        {
            node.m_Label=Graph::Name(Pin(pin));
            if(wanted==Type::Texture) node.m_Texture=values.textures[pin-int(Pin::AlbedoMap)];
            else if(Pin(pin)==Pin::BaseColor) node.m_Value=values.color;
            else if(Pin(pin)==Pin::Emission)
                node.m_Value={values.emissive[0],values.emissive[1],values.emissive[2],1};
            else
            {
                const std::array<float,Graph::PinCount> scalars{0,values.metallic,values.roughness,0,0,0,0,
                    values.normalScale,values.specular,values.coat,values.coatRoughness};
                node.m_Value[0]=scalars[pin];
            }
        }
        m_Graph.m_Pins[pin]=id;
        Select(id);
        if(Apply(std::move(before))) Frame();
    }

    void EditorMaterialGraphPanel::PinMenu()
    {
        if(ImGui::BeginPopup("Surface pin"))
        {
            const int i=m_SurfacePin;
            ImGui::SeparatorText(Graph::Name(Pin(i)));
            const auto type=Graph::PinType(Pin(i));
            if(!m_Graph.m_Pins[i])
            {
                if(ImGui::MenuItem("Create input from surface"))
                    Insert(i,type==Type::Texture?Op::Texture:type==Type::Scalar?Op::Scalar:Op::Color);
            }
            else
            {
                if(ImGui::MenuItem("Select source")) Select(m_Graph.m_Pins[i]);
                if(ImGui::MenuItem("Disconnect","Alt + Click")) Release({0,i});
                if(type!=Type::Texture)
                {
                    ImGui::SeparatorText("Insert");
                    for(auto op:{Op::Multiply,Op::Add,Op::Subtract,Op::Mix,Op::OneMinus,Op::Power,Op::Saturate})
                        if(ImGui::MenuItem(Graph::Name(op))) Insert(i,op);
                }
            }
            ImGui::EndPopup();
        }
    }

    void EditorMaterialGraphPanel::Palette()
    {
        if(ImGui::BeginPopup("Add expression"))
        {
            Search("filter",m_Search.data(),m_Search.size(),"Find a node",240,ImGui::IsWindowAppearing());
            ImGuiTextFilter filter(m_Search.data());
            int first=-1;
            bool added=false;
            for(const auto op:Graph::Operations)
            {
                if(!filter.PassFilter(Graph::Name(op))) continue;
                if(first<0) first=int(op);
                const auto origin=ImGui::GetCursorScreenPos();
                ImGui::PushID(int(op));
                if(ImGui::Selectable("##New",false,0,{240,26}))
                {
                    Create(op);
                    added=true;
                }
                auto& d=*ImGui::GetWindowDrawList();
                const auto color=op==Op::Color?Gold:op==Op::Texture?Purple:op==Op::Scalar?Mint:Aqua;
                d.AddCircleFilled({origin.x+10,origin.y+13},4,color);
                Text(d,{origin.x+26,origin.y+4},16,Ink,Graph::Name(op));
                ImGui::SetItemTooltip("%s",Description(op));
                ImGui::PopID();
            }
            if(first<0) ImGui::TextDisabled("No matching operation");
            else if(!added && ImGui::IsKeyPressed(ImGuiKey_Enter,false))
            {
                Create(Op(first));
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
    }

    bool EditorMaterialGraphPanel::Texture(Node& node)
    {
        const auto& entries=m_Context.GetAssetBrowserModel().GetEntries();
        auto* thumbnails=m_Context.GetProjectBrowser().Thumbnails();
        bool changed=false;
        auto& ref=node.m_Texture;
        const auto path=ref.GetAssetPath().ToString();
        const auto item=std::ranges::find(entries,path,&EditorAssetEntry::m_AssetPathText);
        ImGui::SetNextItemWidth(-1);
        if(ImGui::BeginCombo("##texture",item==entries.end()?"Choose a texture":item->m_DisplayName.c_str()))
        {
            if(ImGui::IsWindowAppearing()) m_Search.fill(0);
            Search("filter",m_Search.data(),m_Search.size(),"Filter textures",226,ImGui::IsWindowAppearing());
            ImGuiTextFilter filter(m_Search.data());
            if(ImGui::Selectable("No texture",!ref.IsValid())) {ref={};changed=true;}
            for(const auto& entry:entries)
            {
                if(entry.m_Type!=Asset::AssetType::Texture || !filter.PassFilter(entry.m_AssetPathText.c_str())) continue;
                ImGui::PushID(entry.m_AssetPathText.c_str());
                const auto p=ImGui::GetCursorScreenPos();
                if(ImGui::Selectable("##choose",path==entry.m_AssetPathText,0,{0,34}))
                {
                    ref=Asset::AssetReference::FromIdAndPath(entry.m_Data.m_Id,entry.m_Data.m_Path,entry.m_Type);
                    changed=true;
                }
                if(ImGui::IsItemVisible())
                {
                    auto& draw=*ImGui::GetWindowDrawList();
                    if(!thumbnails || !thumbnails->Draw(entry,{p.x+2,p.y+1},{37,32}))
                        Icon(draw,Glyph::Texture,{p.x+18,p.y+17},16,Purple);
                    Text(draw,{p.x+48,p.y+8},16,Ink,entry.m_DisplayName.c_str(),false,176);
                    ImGui::SetItemTooltip("%s",entry.m_AssetPathText.c_str());
                }
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        if(item!=entries.end())
        {
            const auto p=ImGui::GetCursorScreenPos();
            ImGui::Dummy({110,90});
            if(thumbnails) (void)thumbnails->Draw(*item,p,{110,90});
            ImGui::SetItemTooltip("%s",path.c_str());
        }
        return changed;
    }

    void EditorMaterialGraphPanel::Inspect()
    {
        if(!ImGui::IsAnyItemActive()) m_Adjusting=false;
        const auto w=ImGui::GetContentRegionAvail().x;
        if(m_Group.size()>1)
        {
            const auto p=ImGui::GetCursorScreenPos();
            auto& draw=*ImGui::GetWindowDrawList();
            Icon(draw,Glyph::Layers,{p.x+11,p.y+12},18,PrimaryText);
            const auto count=std::to_string(m_Group.size())+" nodes selected";
            Text(draw,{p.x+28,p.y+2},18,Ink,count.c_str(),true,w-32);
            ImGui::Dummy({w,27});
            const float col=std::floor((w-6.f)/2);
            if(Tool("frame-nodes",Glyph::Focus,"Focus","Frame selected nodes   Shift+F",Fill::Active,col,27)) FrameGroup();
            ImGui::SameLine(0,6);
            if(Tool("dup-nodes",Glyph::Copy,"Duplicate","Duplicate with wiring   Ctrl+D",Fill::Raised,col,27)) Duplicate();
            ImGui::SeparatorText("Align to active node");
            if(ImGui::Button("Left edges",{col,27})) Align(false,false);
            ImGui::SameLine(0,6);
            if(ImGui::Button("Top edges",{col,27})) Align(true,false);
            ImGui::BeginDisabled(m_Group.size()<3);
            if(ImGui::Button("Space across",{col,27})) Align(false,true);
            ImGui::SameLine(0,6);
            if(ImGui::Button("Space down",{col,27})) Align(true,true);
            ImGui::EndDisabled();
            ImGui::SeparatorText("Selection");
            for(const auto& node:m_Graph.m_Nodes) if(m_Group.contains(node.m_Id))
            {
                ImGui::PushID(node.m_Id);
                const auto* title=node.m_Label.empty()?Graph::Name(node.m_Op):node.m_Label.c_str();
                const auto q=ImGui::GetCursorScreenPos();
                if(ImGui::Selectable("##picked",node.m_Id==m_Selected,0,{0,25}))
                {
                    if(ImGui::GetIO().KeyCtrl) Pick(node.m_Id,false,true);
                    else m_Selected=node.m_Id;
                }
                draw.AddCircleFilled({q.x+9,q.y+12},3.5f,Tint(m_Values.at(node.m_Id).m_Type),12);
                Text(draw,{q.x+22,q.y+4},16,Caption,title,node.m_Id==m_Selected,w-27);
                ImGui::PopID();
            }
            return;
        }
        auto* node=m_Graph.Find(m_Selected);
        if(!node)
        {
            ImGui::SeparatorText("Surface output");
            const auto appearance=m_View.Appearance();
            ImGui::ColorButton("Base color",{appearance.color[0],appearance.color[1],appearance.color[2],
                appearance.color[3]},ImGuiColorEditFlags_NoDragDrop,{w,33});
            ImGui::Text("Metallic         %.3f",appearance.metallic);
            ImGui::Text("Roughness     %.3f",appearance.roughness);
            ImGui::Text("Clear coat     %.3f",appearance.coat);
            ImGui::SeparatorText("Connections");
            ImGui::TextWrapped("Drag between ports to connect. Hold Alt and click an input to disconnect.");
            ImGui::TextWrapped("Unconnected inputs keep the saved value.");
        }
        else
        {
            const auto op=node->m_Op;
            const auto& value=m_Values.at(m_Selected);
            const auto origin=ImGui::GetCursorScreenPos();
            auto& title=*ImGui::GetWindowDrawList();
            Icon(title,Glyph::GraphNodes,{origin.x+10,origin.y+10},17,Tint(value.m_Type));
            Text(title,{origin.x+26,origin.y+1},17,Ink,Graph::Name(op),true);
            Text(title,{origin.x+w-62,origin.y+2},15,Muted,TypeName(value.m_Type));
            ImGui::Dummy({w,24});
            ImGui::PushID(m_Selected);
            std::array<char,129> label{};
            std::copy(node->m_Label.begin(),node->m_Label.end(),label.begin());
            ImGui::SetNextItemWidth(-1);
            bool changed=false,continuous=true;
            auto before=State();
            if(ImGui::InputTextWithHint("##label","Node label",label.data(),label.size()))
            {
                node->m_Label=label.data();
                changed=true;
            }
            if(op==Op::Scalar)
            {
                ImGui::SeparatorText("Value");
                ImGui::SetNextItemWidth(-1);
                changed|=ImGui::DragFloat("##value",node->m_Value.data(),.005f,0,0,"%.4f");
                ImGui::SetItemTooltip("Drag to adjust. Double-click to enter a value.");
            }
            else if(op==Op::Color)
            {
                ImGui::SeparatorText("Linear RGBA");
                ImGui::SetNextItemWidth(-1);
                changed|=ImGui::ColorEdit4("##color",node->m_Value.data(),
                    ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR | ImGuiColorEditFlags_NoInputs);
                ImGui::SameLine();
                const float remaining=ImGui::GetContentRegionAvail().x;
                ImGui::SetNextItemWidth(remaining);
                changed|=ImGui::DragFloat4("##rgba",node->m_Value.data(),.003f,0,0,"%.3f");
                const auto& c=node->m_Value;
                if(ImGui::ColorButton("##full",{c[0],c[1],c[2],c[3]},ImGuiColorEditFlags_AlphaPreviewHalf,{w,36}))
                    ImGui::OpenPopup("Pick color");
                if(ImGui::BeginPopup("Pick color"))
                {
                    ImGui::SetNextItemWidth(280);
                    changed|=ImGui::ColorPicker4("##picker",node->m_Value.data(),
                        ImGuiColorEditFlags_HDR|ImGuiColorEditFlags_Float|ImGuiColorEditFlags_AlphaBar);
                    ImGui::EndPopup();
                }
            }
            else if(op==Op::Texture)
            {
                ImGui::SeparatorText("Texture asset");
                if(Texture(*node)) {changed=true;continuous=false;}
            }
            else
            {
                ImGui::SeparatorText("Inputs");
                if(op==Op::Channel)
                {
                    ImGui::SetNextItemWidth(-1);
                    if(ImGui::Combo("##channel",&node->m_Channel,"Red\0Green\0Blue\0Alpha\0"))
                    {changed=true;continuous=false;}
                }
                for(int i=0;i<Graph::Inputs(op);++i)
                {
                    ImGui::PushID(i);
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextUnformatted(Socket(op,i));
                    ImGui::SameLine(95);
                    if(const auto* source=m_Graph.Find(node->m_Input[i]))
                    {
                        const char* name=source->m_Label.empty()?Graph::Name(source->m_Op):source->m_Label.c_str();
                        if(ImGui::Button(name,{w-117,25})) Select(source->m_Id);
                        ImGui::SameLine();
                        if(Tool("clear",Glyph::Close,nullptr,"Break link",Fill::Quiet,20,24))
                        {
                            node->m_Input[i]=0;
                            changed=true;
                            continuous=false;
                        }
                    }
                    else
                    {
                        ImGui::SetNextItemWidth(-1);
                        changed|=ImGui::DragFloat("##default",&node->m_Constants[i],.005f,0,0,"%.4f");
                    }
                    ImGui::PopID();
                }
            }
            ImGui::PushTextWrapPos(); ImGui::TextDisabled("%s",Description(op)); ImGui::PopTextWrapPos();
            if(changed) Apply(std::move(before),continuous);
            ImGui::PopID();
        }
        if(!m_View.InLevel())
        {
            ImGui::SeparatorText("Preview light");
            float angle=m_View.m_LightAngle;
            ImGui::SetNextItemWidth(-1);
            if(UI::ValueSlider("##lamp",&angle,-180,180,"Direction   %.0f deg")) m_View.SetKeyLight(angle,m_View.m_KeyStrength);
        }
        else
        {
            ImGui::SeparatorText("Level preview");
            ImGui::TextWrapped("Orbit with the left mouse button. Hold B to compare with the saved material.");
        }
        if(!m_View.GraphSource().empty())
        {
            ImGui::Spacing();
            if(Tool("flatten",Glyph::Layers,"Convert to parameters","Keep resolved values and remove nodes",Fill::Raised,w,26))
                ImGui::OpenPopup("Convert material?");
            if(ImGui::BeginPopupModal("Convert material?",nullptr,ImGuiWindowFlags_AlwaysAutoResize))
            {
                ImGui::TextUnformatted("Keep the current surface and remove the graph?");
                ImGui::TextDisabled("Use Revert before saving to restore the last saved file.");
                if(ImGui::Button("Convert",{112,26}))
                {
                    if(m_View.FlattenGraph()) m_View.m_ShowGraph=false;
                    ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine();
                if(ImGui::Button("Cancel",{112,26}) || ImGui::IsKeyPressed(ImGuiKey_Escape,false))
                    ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }
        }
    }

    void EditorMaterialGraphPanel::SelectBranch()
    {
        auto ids=InputBranch(m_Graph,m_Selected);
        if(ids.empty()) {m_Message="There are no input nodes.";return;}
        SelectMany(std::move(ids),m_Selected);
        FrameGroup();
    }

    void EditorMaterialGraphPanel::SelectionMenu(Point location)
    {
        if(!ImGui::BeginPopup("Node actions")) return;
        const auto count=m_Group.size();
        if(ImGui::MenuItem("Frame selection","Shift+F",false,count!=0)) FrameGroup();
        if(ImGui::MenuItem("Select input branch","Ctrl+I")) SelectBranch();
        ImGui::Separator();
        if(ImGui::MenuItem("Copy","Ctrl+C",false,count!=0)) Copy();
        if(ImGui::MenuItem("Cut","Ctrl+X",false,count!=0)) {Copy();Remove();}
        if(ImGui::MenuItem("Paste","Ctrl+V",false,!m_Clipboard.Empty())) Paste(location);
        if(ImGui::MenuItem("Duplicate","Ctrl+D",false,count!=0)) Duplicate();
        if(ImGui::MenuItem("Delete","Del",false,count!=0)) Remove();
        if(count>1)
        {
            ImGui::Separator();
            if(ImGui::MenuItem("Align left")) Align(false,false);
            if(ImGui::MenuItem("Align top")) Align(true,false);
            if(ImGui::MenuItem("Distribute horizontally",nullptr,false,count>2)) Align(false,true);
            if(ImGui::MenuItem("Distribute vertically",nullptr,false,count>2)) Align(true,true);
        }
        ImGui::EndPopup();
    }

    void EditorMaterialGraphPanel::FindMenu(float width,float height)
    {
        ImGui::SetNextWindowSize({std::clamp(width-32.f,255.f,372.f),std::clamp(height-68,145.f,357.f)});
        m_Find=ImGui::BeginPopup("Find expressions");
        if(!m_Find) return;
        if(ImGui::IsWindowAppearing()) m_LocateIndex=0;
        if(Search("find",m_Query.data(),m_Query.size(),"Find by label, type or texture",ImGui::GetContentRegionAvail().x,
            ImGui::IsWindowAppearing())) m_LocateIndex=0;
        std::vector<int> matches;
        const auto match=[this](const char* str){
            return !m_Query[0] || ImStristr(str,nullptr,m_Query.data(),nullptr)!=nullptr;
        };
        for(const auto& node:m_Graph.m_Nodes)
        {
            const auto type=m_Values.at(node.m_Id).m_Type;
            if(match(node.m_Label.c_str()) || match(Graph::Name(node.m_Op)) || match(TypeName(type)) ||
                (type==Type::Texture && match(node.m_Texture.GetAssetPath().ToString().c_str())))
                matches.push_back(node.m_Id);
        }
        ImGui::TextDisabled("%zu results",matches.size());
        const int last=std::max(0,int(matches.size())-1);
        const bool down=ImGui::IsKeyPressed(ImGuiKey_DownArrow),up=ImGui::IsKeyPressed(ImGuiKey_UpArrow);
        m_LocateIndex=std::clamp(m_LocateIndex+int(down)-int(up),0,last);
        int chosen=0;
        ImGui::BeginChild("##results");
        for(int i=0;i<int(matches.size());++i)
        {
            const auto& node=*m_Graph.Find(matches[i]);
            ImGui::PushID(node.m_Id);
            const auto pos=ImGui::GetCursorScreenPos();
            const float space=ImGui::GetContentRegionAvail().x;
            const auto type=m_Values.at(node.m_Id).m_Type;
            const auto* title=node.m_Label.empty()?Graph::Name(node.m_Op):node.m_Label.c_str();
            const bool current=i==m_LocateIndex;
            if(ImGui::Selectable("##result",current,ImGuiSelectableFlags_DontClosePopups,{0,30}) ||
                (current && ImGui::IsKeyPressed(ImGuiKey_Enter,false))) chosen=node.m_Id;
            ImGuiTrace::TraceLastItem("Graph","Find",title);
            auto& d=*ImGui::GetWindowDrawList();
            d.AddCircleFilled({pos.x+10,pos.y+15},4,Tint(type),16);
            Text(d,{pos.x+23,pos.y+6},16,Ink,title,current,std::max(8.f,space-125));
            Text(d,{pos.x+space-96,pos.y+6},15,Tint(type),Graph::Name(node.m_Op),false,92);
            if(current && (up || down || ImGui::IsWindowAppearing())) ImGui::SetScrollHereY();
            ImGui::PopID();
        }
        ImGui::EndChild();
        if(chosen)
        {
            Select(chosen);
            FrameGroup();
            ImGui::CloseCurrentPopup();
            m_Find=false;
        }
        ImGui::EndPopup();
    }

    void EditorMaterialGraphPanel::Canvas(Point size,bool keys)
    {
        const auto& io=ImGui::GetIO();
        const auto mouse=io.MousePos;
        auto& d=*ImGui::GetWindowDrawList();
        const auto base=ImGui::GetCursorScreenPos();
        const auto screen=[&](float x,float y){return Point{base.x+x,base.y+y};};
        d.AddRectFilled(base,screen(size.x,size.y),IM_COL32(24,26,30,255));
        d.AddRectFilled(base,screen(size.x,38),Surface);
        ImGui::SetCursorPos({9,5});
        const bool create=Tool("expression",Glyph::Add,size.x<471?nullptr:"Add node","Add a parameter or operation   Tab",Fill::Raised,0,27) ||
            (keys && ImGui::IsKeyPressed(ImGuiKey_Tab,false));
        ImGui::SameLine();
        if(Tool("frame",Glyph::Focus,nullptr,"Frame graph   Home",Fill::Quiet,29,27) ||
            (keys && ImGui::IsKeyPressed(ImGuiKey_Home,false))) Frame();
        ImGui::SameLine();
        if(Tool("layout",Glyph::Layers,size.x<760?nullptr:"Arrange","Arrange dependencies   Ctrl+L",Fill::Quiet,0,27) ||
            (keys && io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_L,false))) Arrange();
        ImGui::SameLine();
        ImGui::BeginDisabled(m_Undo.empty());
        if(Tool("back",Glyph::Undo,nullptr,"Undo   Ctrl+Z",Fill::Quiet,29,27)) History(false);
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(m_Redo.empty());
        if(Tool("next",Glyph::Redo,nullptr,"Redo   Ctrl+Y",Fill::Quiet,29,27)) History(true);
        ImGui::EndDisabled();
        ImGui::SameLine();Divider(19);ImGui::SameLine();
        ImGui::BeginDisabled(!m_Selected);
        if(Tool("duplicate",Glyph::Copy,nullptr,"Duplicate selection   Ctrl+D",Fill::Quiet,29,27)) Duplicate();
        ImGui::SameLine();
        if(Tool("delete",Glyph::Trash,nullptr,"Remove selection   Delete",Fill::Quiet,29,27)) Remove();
        ImGui::EndDisabled();
        const bool canUse=keys && !m_Wire && !m_Move && !m_Marquee;
        bool find=canUse && io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_F,false);
        if(size.x>=442)
        {
            ImGui::SameLine();
            if(Action("find",Glyph::Search,nullptr,"Find nodes   Ctrl+F",Caption,Fill::Quiet,30,false,27)) find=true;
            ImGuiTrace::TraceLastItem("Graph","Command","Find");
            ImGui::SameLine();
            if(Action("snap",Glyph::Magnet,nullptr,"Snap nodes to the grid   Hold Shift to invert",
                m_Snap?PrimaryText:Muted,m_Snap?Fill::Active:Fill::Quiet,29,false,27)) m_Snap=!m_Snap;
            if(size.x>744 && size.y>528)
            {
                ImGui::SameLine();
                if(Action("overview",Glyph::Partition,nullptr,"Graph overview",
                    m_Mini?PrimaryText:Muted,m_Mini?Fill::Active:Fill::Quiet,29,false,27)) m_Mini=!m_Mini;
            }
        }
        if(find)
        {
            ImGui::SetNextWindowPos(screen(std::max(0.f,size.x-386),40));
            ImGui::OpenPopup("Find expressions");
        }
        FindMenu(size.x,size.y);
        if(canUse && !m_Find)
        {
            if(io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Z,false)) History(io.KeyShift);
            if(io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Y,false)) History(true);
            if(io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_D,false)) Duplicate();
            if(io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_C,false)) Copy();
            if(io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_X,false)) {Copy();Remove();}
            if(io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_I,false)) SelectBranch();
            if(io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_A,false))
            {
                GraphSelection all;
                for(const auto& n:m_Graph.m_Nodes) all.insert(n.m_Id);
                SelectMany(std::move(all),m_Selected);
            }
            if(ImGui::IsKeyPressed(ImGuiKey_Delete,false)) Remove();
            if(io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_F,false)) FrameGroup();
            if(m_Group.size()>1 && ImGui::IsKeyPressed(ImGuiKey_Escape,false)) Select(m_Selected);
        }
        if(size.x>678)
        {
            const auto count=m_Group.size()>1?std::to_string(m_Group.size())+" selected":
                std::to_string(m_Graph.m_Nodes.size())+" nodes";
            Text(d,screen(size.x-208,10),16,m_Group.size()>1?PrimaryText:Muted,count.c_str());
            Icon(d,Glyph::Check,screen(size.x-87,19),16,Mint);
            Text(d,screen(size.x-72,10),16,Mint,"Preview",true);
        }

        const float top=38,bottom=size.y-31;
        ImGui::SetCursorPos({0,top});
        ImGui::InvisibleButton("##graph",{size.x,std::max(1.f,bottom-top)},ImGuiButtonFlags_MouseButtonLeft|
            ImGuiButtonFlags_MouseButtonMiddle|ImGuiButtonFlags_MouseButtonRight);
        ImGuiTrace::TraceLastItem("Graph","Canvas","Nodes");
        const auto at=[&](float x,float y) {
            return screen(m_Pan.x+x*m_Scale,m_Pan.y+y*m_Scale);
        };
        const auto space=[&](Point p){
            return Point{(p.x-base.x-m_Pan.x)/m_Scale,(p.y-base.y-m_Pan.y)/m_Scale};
        };
        float x0=m_Graph.m_OutputX,y0=m_Graph.m_OutputY,x1=x0+SurfaceBox,y1=y0+Height(nullptr);
        float sx=FLT_MAX,sy=FLT_MAX,ex=-FLT_MAX,ey=-FLT_MAX;
        for(const auto& node:m_Graph.m_Nodes)
        {
            const float w=node.m_X+Box,h=node.m_Y+Height(&node);
            x0=std::min(x0,node.m_X);y0=std::min(y0,node.m_Y);
            x1=std::max(x1,w);y1=std::max(y1,h);
            if(m_Group.contains(node.m_Id))
            {
                sx=std::min(sx,node.m_X);sy=std::min(sy,node.m_Y);
                ex=std::max(ex,w);ey=std::max(ey,h);
            }
        }
        if(m_Frame || m_AddSize.x!=size.x || m_AddSize.y!=size.y)
        {
            const bool selected=m_FrameGroup && ex>sx && ey>sy;
            const float minX=selected?sx:x0,minY=selected?sy:y0,maxX=selected?ex:x1,maxY=selected?ey:y1;
            m_Scale=std::clamp(std::min((size.x-50)/(maxX-minX),
                (bottom-top-(size.y<600?28:60))/(maxY-minY)),.19f,selected?1.55f:1.24f);
            m_Pan={std::round((size.x-(minX+maxX)*m_Scale)*.5f),
                std::round((bottom+top-(minY+maxY)*m_Scale)*.5f)};
            m_Frame=m_FrameGroup=false;
            m_AddSize=size;
        }
        const bool overview=m_Mini && size.x>744 && size.y>528;
        const auto mapLo=screen(size.x-181,bottom-112),mapHi=screen(size.x-12,bottom-12);
        const auto mapOrigin=Point{(mapLo.x+mapHi.x)*.5f,(mapLo.y+mapHi.y)*.5f};
        const float mapScale=std::min(149.f/(x1-x0),80.f/(y1-y0));
        const auto miniPoint=[&](float x,float y){
            return Point{mapOrigin.x+(x-(x0+x1)*.5f)*mapScale,mapOrigin.y+(y-(y0+y1)*.5f)*mapScale};
        };
        const bool onMap=ImGui::IsItemHovered() && overview && ImRect(mapLo,mapHi).Contains(mouse);
        if(!overview || !ImGui::IsMouseDown(0)) m_MapPan=false;
        if(onMap && ImGui::IsMouseClicked(0) && !m_Wire && !m_Marquee) m_MapPan=true;
        if(m_MapPan)
        {
            const auto x=std::clamp((mouse.x-mapOrigin.x)/mapScale+(x0+x1)*.5f,x0,x1);
            const auto y=std::clamp((mouse.y-mapOrigin.y)/mapScale+(y0+y1)*.5f,y0,y1);
            m_Pan={size.x*.5f-x*m_Scale,(top+bottom)*.5f-y*m_Scale};
        }
        const bool inside=ImGui::IsItemHovered() && !onMap && !m_MapPan;
        if(canUse && !m_Find && io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_V,false))
            Paste(space(inside?mouse:screen(size.x*.4f,(top+bottom)*.45f)));
        if(inside && io.MouseWheel!=0 && !m_Move && !m_Marquee)
        {
            const auto cursor=space(mouse);
            m_Scale=std::clamp(m_Scale*std::pow(1.14f,io.MouseWheel),.16f,2.8f);
            m_Pan={mouse.x-base.x-cursor.x*m_Scale,mouse.y-base.y-cursor.y*m_Scale};
        }
        if(inside && ImGui::IsMouseClicked(2)) m_Panning=true;
        if(!ImGui::IsMouseDown(2)) m_Panning=false;
        if(m_Panning)
        {
            m_Pan.x+=io.MouseDelta.x;m_Pan.y+=io.MouseDelta.y;
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
        }
        const auto point=[&](Port link){
            const auto* node=m_Graph.Find(link.id);
            if(!node) return at(m_Graph.m_OutputX,m_Graph.m_OutputY+Start+link.slot*Row);
            if(link.slot>=0) return at(node->m_X,node->m_Y+Start+link.slot*Row);
            return at(node->m_X+Box,node->m_Y+(Graph::Inputs(node->m_Op)?Start:Height(node)*.5f+Bar*.5f));
        };

        d.PushClipRect(screen(0,top),screen(size.x,bottom),true);
        const auto grid=[&](float unit,ImU32 color){
            const float step=unit*m_Scale;
            if(step<11) return;
            for(float x=std::fmod(m_Pan.x,step);x<size.x;x+=step)
                d.AddLine(screen(std::floor(x),top),screen(std::floor(x),bottom),color);
            for(float y=std::fmod(m_Pan.y-top,step)+top;y<bottom;y+=step)
                d.AddLine(screen(0,std::floor(y)),screen(size.x,std::floor(y)),color);
        };
        grid(24,IM_COL32(32,34,38,255));
        grid(120,IM_COL32(39,42,47,255));

        const auto curve=[&](Point a,Point b,ImU32 c,float width){
            const float bend=std::min(388.f*m_Scale,std::max(48.f*m_Scale,std::abs(b.x-a.x)*.47f));
            const Point c1{a.x+bend,a.y},c2{b.x-bend,b.y};
            d.AddBezierCubic(a,c1,c2,b,IM_COL32(5,7,11,185),width+3.f);
            d.AddBezierCubic(a,c1,c2,b,c,width);
        };
        const auto wires=[&](int id,const auto& pins){
            int i=0;
            for(int source:pins)
            {
                if(source)
                {
                    const bool hot=m_Group.contains(source) || m_Group.contains(id);
                    const auto a=point({source,-1}),b=point({id,i});
                    const auto color=Tint(m_Values.at(source).m_Type);
                    const auto weight=hot?3.2f:std::clamp(2.f*m_Scale,1.4f,2.2f);
                    // Detour around a middle column. Use the nearest free horizontal
                    // channel, with tangent-continuous joins on either end.
                    float lo=b.x,hi=a.x;
                    if(b.x-a.x>(Box+76)*m_Scale)
                    {
                        for(const auto& n:m_Graph.m_Nodes)
                        {
                            if(n.m_Id==id || n.m_Id==source) continue;
                            const auto pos=at(n.m_X,n.m_Y);
                            if(pos.x<=a.x+26*m_Scale || pos.x+(Box+26)*m_Scale>=b.x) continue;
                            if(pos.y>std::max(a.y,b.y)+11*m_Scale ||
                               pos.y+Height(&n)*m_Scale<std::min(a.y,b.y)-11*m_Scale) continue;
                            lo=std::min(lo,pos.x);
                            hi=std::max(hi,pos.x+Box*m_Scale);
                        }
                    }
                    if(hi>lo)
                    {
                        float y=(a.y+b.y)*.5f;
                        const auto clear=[&](float v) {
                            return std::ranges::none_of(m_Graph.m_Nodes,[&](const auto& n){
                                const auto p=at(n.m_X,n.m_Y);
                                return n.m_Id!=id && n.m_Id!=source && p.x<hi && p.x+Box*m_Scale>lo &&
                                    v>p.y-7*m_Scale && v<p.y+(Height(&n)+8)*m_Scale;
                            });
                        };
                        for(int lane=0;lane<80;++lane)
                        {
                            float distance=lane*3*m_Scale;
                            if(clear(y-distance)) {y-=distance;break;}
                            if(clear(y+distance)) {y+=distance;break;}
                        }
                        curve(a,{lo,y},color,weight);
                        d.AddLine({lo,y},{hi,y},color,weight);
                        curve({hi,y},b,color,weight);
                    }
                    else curve(a,b,color,weight);
                }
                ++i;
            }
        };
        for(const auto& node:m_Graph.m_Nodes) wires(node.m_Id,node.m_Input);
        wires(0,m_Graph.m_Pins);
        std::optional<Port> over;
        int hit=-1;
        const auto port=[&](Port link,ImU32 c,bool filled){
            const auto pt=point(link);
            const float r=std::clamp(5.9f*m_Scale,3.5f,9.f);
            const bool hovered=inside && std::hypot(mouse.x-pt.x,mouse.y-pt.y)<r+7;
            if(hovered)
            {
                over=link;
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                d.AddCircle(pt,r+5,c,20,1.4f);
            }
            d.AddCircleFilled(pt,r+2,Field,20);
            if(filled || hovered) d.AddCircleFilled(pt,r,c,20);
            else d.AddCircle(pt,r,c,20,2);
        };

        const auto drawNode=[&](const Node* node){
            const int id=node?node->m_Id:0;
            const auto x=node?node->m_X:m_Graph.m_OutputX,y=node?node->m_Y:m_Graph.m_OutputY;
            const float w=node?Box:SurfaceBox,h=Height(node);
            const auto p=[&](float dx,float dy){return at(x+dx,y+dy);};
            Point start=p(0,0),end=p(w,h);
            if(end.x<base.x-15 || end.y<base.y+top-15 || start.x>base.x+size.x+15 || start.y>base.y+bottom+15) return;
            const bool hovered=inside && mouse.x>=start.x && mouse.y>=start.y && mouse.x<=end.x && mouse.y<=end.y;
            if(hovered) {hit=id;over.reset();}
            const auto* signal=node?&m_Values.at(id):nullptr;
            const auto hue=signal?Tint(signal->m_Type):Aqua;
            const bool math=node && Graph::Inputs(node->m_Op);
            const auto tab=math?Aqua:hue;
            const float radius=7*m_Scale;
            d.AddRectFilled(p(-2,4),p(w+2,h+7),IM_COL32(4,5,7,120),radius);
            d.AddRectFilled(start,end,IM_COL32(44,47,53,255),radius);
            const auto shaded=tab==Mint?IM_COL32(27,70,67,255):tab==Purple?IM_COL32(70,50,99,255):
                              tab==Gold?IM_COL32(94,69,36,255):IM_COL32(34,65,104,255);
            d.AddRectFilled(start,p(w,Bar),shaded,radius,ImDrawFlags_RoundCornersTop);
            const bool marked=m_Group.contains(id);
            d.AddRect(start,end,m_Selected==id?Accent:marked?PrimaryText:hovered?Muted:IM_COL32(77,80,88,255),
                radius,0,m_Selected==id?2.4f:marked?2.f:1.f);
            if(marked && m_Group.size()>1)
            {
                const auto marker=p(w-16,Bar*.5f);
                d.AddCircleFilled(marker,7*m_Scale,m_Selected==id?Accent:Deep,12);
                Icon(d,Glyph::Check,marker,10*m_Scale,Ink);
            }
            const auto font=[&](float dx,float dy,float height,ImU32 color,const char* str,bool bold=false,float wrap=0){
                if(m_Scale<.43f && !bold) return;
                const float fontSize=m_Scale<.42f?height*m_Scale:std::max(12.f,height*m_Scale);
                Text(d,p(dx,dy-.5f*(fontSize/m_Scale-height)),fontSize,color,str,bold,wrap*m_Scale);
            };
            Icon(d,node?(math?Glyph::Bolt:node->m_Op==Op::Texture?Glyph::Texture:
                node->m_Op==Op::Color?Glyph::Material:Glyph::Dots):Glyph::Mark,p(19,Bar*.5f),17*m_Scale,tab);
            const auto* label=node?(node->m_Label.empty()?Graph::Name(node->m_Op):node->m_Label.c_str()):"Material output";
            font(36,8,16.5f,Ink,label,true,w-48);
            if(node)
            {
                if(node->m_Op==Op::Color)
                {
                    d.AddRectFilled(p(12,45),p(w-17,90),Swatch(signal->m_Value),4*m_Scale);
                    d.AddRect(p(12,45),p(w-17,90),IM_COL32(255,255,255,64),4*m_Scale);
                }
                else if(node->m_Op==Op::Scalar)
                {
                    d.AddRectFilled(p(13,45),p(w-19,70),Field,4*m_Scale);
                    font(21,49,16,Mint,Number(signal->m_Value[0]).c_str(),true);
                    d.AddRectFilled(p(13,70),p(13+(w-32)*std::clamp(signal->m_Value[0],0.f,1.f),72),Mint);
                }
                else if(node->m_Op==Op::Texture)
                {
                    const auto path=node->m_Texture.GetAssetPath().ToString();
                    const auto& items=m_Context.GetAssetBrowserModel().GetEntries();
                    const auto item=std::ranges::find(items,path,&EditorAssetEntry::m_AssetPathText);
                    auto* cache=m_Context.GetProjectBrowser().Thumbnails();
                    if(item==items.end() || !cache || !cache->Draw(*item,p(12,45),{47*m_Scale,46*m_Scale}))
                        Icon(d,Glyph::Texture,p(35,68),23*m_Scale,Purple);
                    font(69,59,15,Ink,item==items.end()?"Unassigned":item->m_DisplayName.c_str(),false,w-81);
                }
                else
                {
                    for(int i=0;i<Graph::Inputs(node->m_Op);++i)
                    {
                        int wire=node->m_Input[i];
                        port({id,i},wire?Tint(m_Values.at(wire).m_Type):Mint,wire!=0);
                        font(14,Start-9+i*Row,15,Ink,Socket(node->m_Op,i));
                        if(!wire) font(86,Start-9+i*Row,15,Muted,Number(node->m_Constants[i]).c_str());
                    }
                    if(signal->m_Type==Type::Scalar)
                        font(w-62,Start-9,15,Mint,Number(signal->m_Value[0]).c_str(),true,49);
                    else d.AddRectFilled(p(w-48,Start-10),p(w-14,Start+10),Swatch(signal->m_Value),3);
                }
                port({id,-1},hue,true);
                return;
            }
            for(int i=0;i<Graph::PinCount;++i)
            {
                const auto pin=Pin(i);
                const int source=m_Graph.m_Pins[i];
                const auto tone=Tint(Graph::PinType(pin));
                const float cy=Start+i*Row;
                if(i==4 || i==7 || i==9) d.AddLine(p(12,cy-15),p(w-12,cy-15),Border);
                font(16,cy-9,16,source?Ink:Muted,Graph::Name(pin),source!=0,w-90);
                if(source)
                {
                    const auto& val=m_Values.at(source);
                    if(val.m_Type==Type::Color)
                        d.AddRectFilled(p(w-68,cy-8.5f),p(w-15,cy+8.5f),Swatch(val.m_Value),3);
                    else if(val.m_Type==Type::Texture)
                        Icon(d,Glyph::Texture,p(w-27,cy),16*m_Scale,Purple);
                    else font(w-68,cy-8.5f,15,Mint,Number(val.m_Value[0]).c_str(),false,55);
                }
                else if(m_Scale>.67f) font(w-68,cy-8.5f,15,Muted,"Base");
                port({0,i},tone,source!=0);
            }
        };
        for(const auto& node:m_Graph.m_Nodes) if(m_Selected!=node.m_Id) drawNode(&node);
        drawNode(nullptr);
        if(const auto* selected=m_Graph.Find(m_Selected)) drawNode(selected);

        if(inside && ImGui::IsMouseClicked(0))
        {
            if(over)
            {
                if(io.KeyAlt && over->slot>=0) Release(*over);
                else BeginConnection(*over);
            }
            else if(hit>=0)
            {
                Pick(hit,io.KeyShift,io.KeyCtrl);
                if(!hit || m_Group.contains(hit))
                {
                    m_Drag=hit;
                    m_DragStart=space(mouse);
                }
            }
            else m_Marquee=Marquee{space(mouse),m_Group,m_Selected,io.KeyShift,io.KeyCtrl};
        }
        if(m_Marquee)
        {
            const auto box=*m_Marquee;
            if(ImGui::IsKeyPressed(ImGuiKey_Escape,false))
            {
                SelectMany(box.previous,box.active);
                m_Marquee.reset();
            }
            else
            {
                const auto to=space(mouse);
                const ImRect region{Point{std::min(box.start.x,to.x),std::min(box.start.y,to.y)},
                    Point{std::max(box.start.x,to.x),std::max(box.start.y,to.y)}};
                auto selected=box.append||box.toggle?box.previous:GraphSelection{};
                if(ImGui::IsMouseDragPastThreshold(0))
                {
                    const auto a=at(region.Min.x,region.Min.y),b=at(region.Max.x,region.Max.y);
                    d.AddRectFilled(a,b,(Accent&~IM_COL32_A_MASK)|(43u<<IM_COL32_A_SHIFT));
                    d.AddRect(a,b,PrimaryText);
                    for(const auto& n:m_Graph.m_Nodes)
                    {
                        if(!region.Overlaps(ImRect(n.m_X,n.m_Y,n.m_X+Box,n.m_Y+Height(&n)))) continue;
                        if(box.toggle && selected.contains(n.m_Id)) selected.erase(n.m_Id);
                        else selected.insert(n.m_Id);
                    }
                }
                SelectMany(std::move(selected),box.active);
                if(!ImGui::IsMouseDown(0)) m_Marquee.reset();
            }
        }
        if(m_Drag>=0 && ImGui::IsKeyPressed(ImGuiKey_Escape,false))
        {
            if(m_Move) Restore(std::move(*m_Move));
            m_Drag=-1;
            m_Move.reset();
        }
        if(m_Drag>=0 && ImGui::IsMouseDragging(0))
        {
            if(!m_Move) m_Move=State();
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
            const auto current=space(mouse);
            MoveSelection({current.x-m_DragStart.x,current.y-m_DragStart.y});
        }
        if(m_Wire)
        {
            const auto source=point(*m_Wire);
            if(m_Wire->slot<0) curve(source,mouse,Ink,2.5f);
            else curve(mouse,source,Ink,2.5f);
            if(ImGui::IsKeyPressed(ImGuiKey_Escape,false)) m_Wire.reset();
            else if(!ImGui::IsMouseDown(0))
            {
                if(over) Connect(*over);
                else m_Wire.reset();
            }
        }
        if(!ImGui::IsMouseDown(0))
        {
            if(m_Move) {Apply(std::move(*m_Move));m_Move.reset();}
            m_Drag=-1;
        }
        if(over && !m_Wire)
            ImGui::SetTooltip("%s",over->id==0?"Right-click for input actions    Alt + click to break":
                over->slot>=0?"Drag to connect    Alt + click to break":"Drag to an input");
        if(overview)
        {
            if(onMap || m_MapPan) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            d.AddRectFilled(mapLo,mapHi,IM_COL32(13,17,23,240),6);
            d.PushClipRect(mapLo,mapHi,true);
            const auto from=space(screen(0,top)),to=space(screen(size.x,bottom));
            const auto a=miniPoint(from.x,from.y),b=miniPoint(to.x,to.y);
            d.AddRectFilled(a,b,IM_COL32(112,173,255,32));
            for(const auto& n:m_Graph.m_Nodes)
            {
                const auto c=miniPoint(n.m_X,n.m_Y),v=miniPoint(n.m_X+Box,n.m_Y+Height(&n));
                const auto color=Tint(m_Values.at(n.m_Id).m_Type);
                d.AddRectFilled(c,v,(color&~IM_COL32_A_MASK)|(170u<<IM_COL32_A_SHIFT),1);
                if(m_Group.contains(n.m_Id)) d.AddRect(c,v,Ink,1);
            }
            d.AddRectFilled(miniPoint(m_Graph.m_OutputX,m_Graph.m_OutputY),
                            miniPoint(m_Graph.m_OutputX+SurfaceBox,m_Graph.m_OutputY+Height(nullptr)),Accent,1);
            d.AddRect(a,b,PrimaryText,1);
            d.PopClipRect();
            d.AddRect(mapLo,mapHi,onMap?PrimaryText:Border,6);
        }
        d.PopClipRect();

        if(inside && ImGui::IsMouseClicked(1) && over && over->id==0)
        {
            m_SurfacePin=over->slot;
            ImGui::OpenPopup("Surface pin");
        }
        else if(inside && ImGui::IsMouseClicked(1) && hit>=0)
        {
            Pick(hit,false,false);
            m_AddAt=space(mouse);
            ImGui::OpenPopup("Node actions");
        }
        else if(create || (inside && ImGui::IsMouseClicked(1)))
        {
            m_AddAt=space(inside?mouse:screen(size.x*.43f,top+45));
            m_Search.fill(0);
            ImGui::OpenPopup("Add expression");
        }
        Palette();
        PinMenu();
        SelectionMenu(m_AddAt);
        d.AddRectFilled(screen(0,bottom),screen(size.x,size.y),Surface);
        const auto& message=m_View.m_Error.empty()?m_Message:m_View.m_Error;
        const bool notice=ImGui::GetTime()<m_NoticeUntil && message.empty();
        const char* hint=m_Wire?"Release on a port to connect     Esc cancels":
            onMap?"Click or drag to move around the graph":
            m_Group.size()>1?"Drag to move     Shift+F focus     Ctrl+D duplicate     Esc clear":
            "Drag to select     Tab add     Ctrl+F find     MMB pan     Wheel zoom";
        Text(d,screen(13,bottom+7),15,!message.empty()?Red:notice?Mint:Muted,
            !message.empty()?message.c_str():notice?m_Notice.c_str():hint,false,size.x-114);
        const auto zoom=std::to_string(int(std::round(m_Scale*100)))+"%";
        Text(d,screen(size.x-64,bottom+7),15,Muted,zoom.c_str(),true);
    }
}
#endif
