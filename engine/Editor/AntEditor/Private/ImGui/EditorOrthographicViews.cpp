#include "EditorOrthographicViews.h"

#if defined(_WIN32)
#include "Actor.h"
#include "Intersection/GeometryQueries.h"
#include "CameraComponent.h"
#include "DirectionalLightComponent.h"
#include "EditorSceneDialogs.h"
#include "PointLightComponent.h"
#include "SceneTransformPreview.h"
#include "SkyLightComponent.h"
#include "StaticMeshAsset.h"
#include "StaticMeshComponent.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <limits>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace Ant::Editor
{
    namespace
    {
        using namespace UI;
        using namespace Ant::Scene;
        using Vec=Math::Vector3;
        using Point=ImVec2;
        constexpr auto SkyBlue=IM_COL32(101,174,242,255);
        constexpr auto axisX=IM_COL32(246,99,102,255),axisY=IM_COL32(79,200,143,255),axisZ=IM_COL32(91,160,255,255);

        struct Plane
        {
            const char* label;
            Vec x,y;
            ImU32 across,up;
        };
        constexpr Plane Planes[]={
            {"Top",{0,1,0},{1,0,0},axisY,axisX},
            {"Front",{0,1,0},{0,0,1},axisY,axisZ},
            {"Right",{1,0,0},{0,0,1},axisX,axisZ}
        };

        ImU32 Alpha(ImU32 color,int a) {return (color&~IM_COL32_A_MASK)|(ImU32(a)<<IM_COL32_A_SHIFT);}
        ImU32 Axis(Vec v)
        {
            return std::abs(v.X())>.5?axisX:std::abs(v.Y())>.5?axisY:axisZ;
        }

        double GridStep(double want)
        {
            const double power=std::pow(10.,std::floor(std::log10(std::max(1.e-6,want))));
            return power*(want>5*power?10:want>2*power?5:want>power?2:1);
        }

        std::string Distance(double d)
        {
            char buffer[48]{};
            if(d>=1000) std::snprintf(buffer,sizeof buffer,"%.4g km",d/1000);
            else if(d>=1) std::snprintf(buffer,sizeof buffer,"%.4g m",d);
            else if(d>=.01) std::snprintf(buffer,sizeof buffer,"%.4g cm",d*100);
            else std::snprintf(buffer,sizeof buffer,"%.4g mm",d*1000);
            return buffer;
        }

        // Keep the grid registered to the world origin at any magnification.
        void FlatGrid(ImDrawList& d,Point p,Point size,const Plane& plane,Vec centre,double px)
        {
            const auto step=GridStep(17/px);
            const auto lines=[&](double origin,double width,bool vertical,ImU32 color) {
                const double interval=step*px;
                const double first=std::floor((origin-width*.5/px)/step);
                for(int i=0;i*interval<=width+interval;++i)
                {
                    const double index=first+i;
                    const auto at=std::round(float(width*.5+(index*step-origin)*px));
                    Point a=p,b{p.x+size.x,p.y+size.y};
                    if(vertical) a.x=b.x=p.x+at;
                    else a.y=b.y=p.y+size.y-at;
                    auto tone=index==0?Alpha(color,132):std::fmod(index,5)==0?IM_COL32(77,85,100,130):IM_COL32(65,72,86,74);
                    d.AddLine(a,b,tone);
                }
            };
            lines(centre.Dot(plane.x),size.x,true,plane.up);
            lines(centre.Dot(plane.y),size.y,false,plane.across);
        }

        void ScaleBar(ImDrawList& d,Point pos,Point size,double px)
        {
            const double units=GridStep(42/px);
            const float x=pos.x+13,y=pos.y+size.y-14,width=float(units*px);
            d.AddRectFilled({x-6,y-12},{x+width+75,y+11},IM_COL32(16,20,25,200),4);
            d.AddLine({x,y},{x+width,y},Muted);
            d.AddLine({x,y-4},{x,y+2},Muted);
            d.AddLine({x+width,y-4},{x+width,y+2},Muted);
            Text(d,{x+width+8,y-10},15,Muted,Distance(units).c_str());
        }
    }

    void DrawEditorGrid(ImDrawList& draw,const Render::RenderCamera& camera,
        Point p,Point size,bool ortho,Vec pivot,double span)
    {
        const auto& transform=camera.m_WorldTransform;
        if(ortho)
        {
            const auto& r=transform.GetRotation();
            const auto x=r.RotateVector(Vec::UnitX()),y=r.RotateVector(Vec::UnitY());
            const auto px=size.y/std::max(.001,span);
            FlatGrid(draw,p,size,{"",x,y,Axis(x),Axis(y)},pivot,px);
            if(size.x>345) ScaleBar(draw,{p.x+109,p.y},size,px);
            return;
        }
        const auto eye=transform.GetLocation();
        const double height=std::clamp(std::abs(eye.Z()),.1,100000.);
        const double step=GridStep(height*17/std::max(80.f,size.y));
        const double radius=std::min(step*85,height*13);
        // Clip each interval in camera space. Falloff removes the finite square
        // boundary when flying, and reduces aliasing toward the horizon.
        const auto project=[&](Vec v) {
            const auto ndc=camera.m_ProjectionMatrix.TransformPoint(v);
            return Point{p.x+float((ndc.X()+1)*size.x*.5),p.y+float((1-ndc.Y())*size.y*.5)};
        };
        auto line=[&](Vec a,Vec b,ImU32 tone,double offset,int opacity) {
            const Vec first=camera.m_ViewMatrix.TransformPoint(a);
            const Vec delta=camera.m_ViewMatrix.TransformVector(b-a);
            constexpr double nearZ=.05;
            constexpr int samples=16;
            for(int k=0;k<samples;++k)
            {
                auto v=first+delta*(double(k)/samples);
                auto w=first+delta*(double(k+1)/samples);
                if(v.Z()<nearZ && w.Z()<nearZ) continue;
                if(v.Z()<nearZ) v=v+(w-v)*((nearZ-v.Z())/(w.Z()-v.Z()));
                if(w.Z()<nearZ) w=w+(v-w)*((nearZ-w.Z())/(v.Z()-w.Z()));
                const auto s=project(v),t=project(w);
                if(std::max(s.x,t.x)<p.x || std::min(s.x,t.x)>p.x+size.x ||
                   std::max(s.y,t.y)<p.y || std::min(s.y,t.y)>p.y+size.y) continue;
                const auto along=2.*(k+.5)/samples-1;
                const double fade=std::clamp((1-std::sqrt(along*along+offset*offset))*1.45,0.,1.);
                if(fade>.04) draw.AddLine(s,t,Alpha(tone,int(fade*opacity)));
            }
        };
        auto series=[&](bool x) {
            const auto across=x?Vec::UnitX():Vec::UnitY();
            const auto up=x?Vec::UnitY():Vec::UnitX();
            const double origin=up.Dot(eye);
            const double first=std::floor((origin-radius)/step);
            for(int i=0;i*step<2*radius+step;++i)
            {
                const double n=first+i;
                const bool major=std::fmod(n,5)==0;
                const Vec center=across*across.Dot(eye)+up*(n*step);
                const auto tint=n==0?(x?axisX:axisY):major?IM_COL32(38,59,87,255):IM_COL32(55,75,100,255);
                line(center-across*radius,center+across*radius,tint,(n*step-origin)/radius,n==0?208:major?146:73);
            }
        };
        series(true);
        series(false);
    }

    EditorOrthographicViews::Rect EditorOrthographicViews::Layout(Point start,Point size,bool enabled)
    {
        m_Active=enabled && size.x>=520 && size.y>=310;
        if(!m_Active) return {start,size};
        const float dx=std::floor(size.x*m_Split.x),dy=std::floor(size.y*m_Split.y);
        constexpr float gap=3;
        m_Panes[0]={start,{dx-gap,dy-gap}};
        m_Panes[1]={{start.x,start.y+dy+gap},{dx-gap,size.y-dy-gap}};
        m_Panes[2]={{start.x+dx+gap,start.y+dy+gap},{size.x-dx-gap,size.y-dy-gap}};
        return {{start.x+dx+gap,start.y},{size.x-dx-gap,dy-gap}};
    }

    void EditorOrthographicViews::Build(EditorContext& context)
    {
        const auto& world=context.GetWorld();
        const auto scene=context.GetDocument().GetSceneId();
        const auto assetRevision=context.GetAssetManager().GetMutationRevision();
        if(m_Scene==scene && m_Revision==world.GetMutationRevision() && m_AssetRevision==assetRevision) return;
        m_AssetRevision=assetRevision;
        const bool switched=m_Scene!=scene;
        m_Scene=scene;
        m_Revision=world.GetMutationRevision();
        if(switched) {m_Ruler={};m_Cut={};m_Measure=m_Pan=-1;}
        m_Shapes.clear();
        m_Shapes.reserve(world.GetActorCount());
        using Asset::StaticMeshAsset;
        // A move or undo invalidates world-space lines, not the source
        // topology. Weak identity prevents stale hits after a mesh reimport
        // without retaining the old asset or acquiring a manager handle.
        for(auto& [key,entry]:m_Features) entry.used=false;
        auto edges=[&](const Ant::SharedPtr<StaticMeshAsset>& asset)->const std::vector<Segment>& {
            auto& cache=m_Features[asset.Get()];
            cache.used=true;
            if(cache.asset.Lock().Get()==asset.Get()) return cache.edges;
            ++m_TopologyBuilds;
            cache.asset=asset;
            auto& result=cache.edges;
            result.clear();
            const auto& mesh=*asset;
            const auto& indices=mesh.GetIndices();
            const auto& vertices=mesh.GetVertices();
            if(indices.size()>120000 || vertices.empty()) return result;
            // Index seams split coincident positions on hard normals, UVs and
            // materials. Weld exact positions for edge detection only.
            struct PositionHash
            {
                std::size_t operator()(const std::array<double,3>& p) const noexcept
                {
                    std::size_t seed=0;
                    for(double v:p) seed^=std::hash<double>{}(v)+0x9e3779b9u+(seed<<6)+(seed>>2);
                    return seed;
                }
            };
            std::unordered_map<std::array<double,3>,std::uint32_t,PositionHash> uniquePositions;
            uniquePositions.reserve(vertices.size());
            std::vector<std::uint32_t> welded;
            welded.reserve(vertices.size());
            for(std::uint32_t i=0;i<vertices.size();++i)
            {
                const auto& v=vertices[i].m_Position;
                welded.push_back(uniquePositions.try_emplace(std::array{v.X(),v.Y(),v.Z()},i).first->second);
            }
            // Remove coplanar diagonals and keep the creases of the source geometry.
            struct Edge {Vec normal; bool shared=false,hard=false;};
            std::unordered_map<std::uint64_t,Edge> table;
            table.reserve(indices.size());
            std::vector<std::uint64_t> order;
            order.reserve(indices.size());
            for(std::size_t i=0;i+2<indices.size();i+=3)
            {
                const auto a=vertices[indices[i]].m_Position;
                const auto b=vertices[indices[i+1]].m_Position;
                const auto c=vertices[indices[i+2]].m_Position;
                const auto n=(b-a).Cross(c-a);
                if(n.LengthSquared()<1.e-18) continue;
                const auto normal=n.Normalized();
                for(int j=0;j<3;++j)
                {
                    const auto u=welded[indices[i+j]],v=welded[indices[i+(j+1)%3]];
                    const auto key=(std::uint64_t(std::min(u,v))<<32)|std::max(u,v);
                    auto [edge,unique]=table.try_emplace(key,Edge{normal});
                    if(unique) order.push_back(key);
                    else
                    {
                        edge->second.shared=true;
                        edge->second.hard|=std::abs(normal.Dot(edge->second.normal))<.973;
                    }
                }
            }
            for(auto key:order)
            {
                const auto& edge=table.at(key);
                if(!edge.shared || edge.hard)
                    result.push_back({vertices[key>>32].m_Position,vertices[std::uint32_t(key)].m_Position});
            }
            if(result.size()>2304)
                std::stable_sort(result.begin(),result.end(),[](const auto& left,const auto& right){
                    return (left.a-left.b).LengthSquared()>(right.a-right.b).LengthSquared();
                });
            // Keep a single extra segment to distinguish a truncated wireframe.
            if(result.size()>2305)
            {
                result.resize(2305);
                result.shrink_to_fit();
            }
            return result;
        };

        std::size_t budget=65000;
        world.ForEachActor([&](const Actor& actor){
            if(actor.IsPendingKill()) return;
            auto& line=m_Shapes.emplace_back();
            line.id=actor.GetSceneObjectId();
            line.handle=actor.GetHandle();
            line.origin=actor.GetActorLocation();
            line.bounds=ActorBounds(context,line.handle);
            if(actor.GetComponent<CameraComponent>()) {line.glyph=Glyph::Camera;line.color=SkyBlue;}
            else if(actor.GetComponent<PointLightComponent>()) {line.glyph=Glyph::Bulb;line.color=Amber;}
            else if(actor.GetComponent<DirectionalLightComponent>()) {line.glyph=Glyph::Sun;line.color=Amber;}
            else if(actor.GetComponent<SkyLightComponent>()) {line.glyph=Glyph::Sky;line.color=SkyBlue;}
            actor.ForEachComponent([&](const ActorComponent& component) {
                auto* mesh=dynamic_cast<const StaticMeshComponent*>(&component);
                if(!mesh || !mesh->IsActive()) return;
                auto asset=context.GetAssetManager().ResolveStaticMesh(mesh->GetLoadedStaticMeshHandle());
                if(!asset) return;
                line.mesh=true;
                if(!budget) {line.simplified=true;return;}
                const auto& segments=edges(asset);
                const auto count=std::min({segments.size(),budget,std::size_t(2304)});
                if(!count) {line.simplified=true;return;}
                const auto matrix=mesh->GetWorldTransform().ToMatrixWithScale();
                budget-=count;
                line.simplified|=count!=segments.size();
                line.edges.reserve(line.edges.size()+count);
                for(const auto& edge:std::span(segments).first(count))
                    line.edges.push_back({matrix.TransformPoint(edge.a),matrix.TransformPoint(edge.b)});
            });
        });
        std::erase_if(m_Features,[](const auto& entry){return !entry.second.used;});
        if(switched) Fit(context,false);
    }

    void EditorOrthographicViews::Fit(EditorContext& context,bool selected)
    {
        EditorBounds bounds;
        if(selected) bounds=SelectionBounds(context);
        if(!bounds.valid)
        {
            // Frame the editable cluster first. A distant skyline or terrain
            // should not make a room or a play space a few pixels wide.
            std::array<std::vector<double>,3> centres;
            for(const auto& row:m_Shapes) if(row.mesh && !context.SceneView().m_Hidden.contains(row.id))
            {
                bounds.Include(row.bounds);
                centres[0].push_back(row.bounds.centre.X());
                centres[1].push_back(row.bounds.centre.Y());
                centres[2].push_back(row.bounds.centre.Z());
            }
            if(centres[0].size()>16 && !selected)
            {
                EditorBounds core;
                const auto count=centres[0].size();
                for(auto& c:centres) std::ranges::sort(c);
                for(auto i:{count/10,count-count/10-1})
                    core.Include(Vec{centres[0][i],centres[1][i],centres[2][i]});
                const double large=std::max({core.extent.X(),core.extent.Y(),core.extent.Z()});
                if(large>0 && bounds.extent.Length()>3.*core.extent.Length())
                {
                    const double limit=large*1.28;
                    EditorBounds work=core;
                    for(const auto& row:m_Shapes) if(row.mesh && !context.SceneView().m_Hidden.contains(row.id) &&
                        (row.bounds.centre-core.centre).Length()<limit && row.bounds.extent.Length()<limit)
                        work.Include(row.bounds);
                    for(const auto& row:m_Shapes)
                        if(row.glyph==Glyph::Camera && (row.origin-core.centre).Length()<large*3.2) work.Include(row.origin);
                    bounds=work;
                }
            }
        }
        m_Centre=bounds.valid?bounds.centre:Vec::Zero();
        const auto ext=bounds.valid?bounds.extent:Vec(10,10,5);
        for(int k=0;k<3;++k)
        {
            const auto& plane=Planes[k];
            const auto size=m_Panes[k].size;
            const double aspect=std::max(1.f,size.x)/std::max(1.f,size.y);
            m_Height[k]=std::clamp(std::max(ext.Dot(plane.y),ext.Dot(plane.x)/aspect)*2.48,
                selected?3.:12.,500000.);
        }
    }

    void EditorOrthographicViews::Slice(int index,const EditorContext& context)
    {
        const auto& plane=Planes[index];
        const auto normal=plane.x.Cross(plane.y);
        const auto bounds=SelectionBounds(context);
        m_Cut[index]=bounds.valid?
            bounds.centre.Dot(normal)-std::abs(bounds.extent.Dot(normal))-.02 :
            m_Centre.Dot(normal)-m_Height[index]*.08;
    }

    void EditorOrthographicViews::Cancel(EditorContext& context)
    {
        if(m_Move && m_Move->active)
        {
            context.SetTransformPreview({});
            if(context.GetDocument().IsTransformGestureActive()) (void)context.GetDocument().CancelTransaction();
        }
        m_Move.reset();
        m_Pan=m_Measure=-1;
    }

    void EditorOrthographicViews::Drag(EditorContext& context,EditorSceneDialogs& dialogs,
        int index,Point dx,Vec horizontal,Vec vertical,double snap,double units)
    {
        if(!m_Move || m_Move->view!=index) return;
        auto& doc=context.GetDocument();
        if(ImGui::IsKeyPressed(ImGuiKey_Escape,false) || dialogs.IsBusy() ||
            m_Move->scene!=doc.GetSceneId() || m_Move->revision!=context.GetWorld().GetMutationRevision() ||
            (m_Move->active!=doc.IsTransactionActive()) ||
            std::ranges::any_of(m_Move->initial,[&](const auto& row){return !context.SceneView().Editable(row.m_Actor);}))
        {
            Cancel(context);
            return;
        }
        auto& move=*m_Move;
        if(ImGui::IsMouseDragging(0,2) || move.active)
        {
            if(!move.active)
            {
                auto opened=doc.BeginTransformGesture();
                if(!opened) {dialogs.Report(opened);m_Move.reset();return;}
                move.active=true;
            }
            const auto quantize=[&](double amount) {return snap>0?std::round(amount/snap)*snap:amount;};
            move.delta=horizontal*(move.axis==2?0:quantize(dx.x*units))+
                vertical*(move.axis==1?0:quantize(-dx.y*units));
            move.current=move.initial;
            for(auto& edit:move.current) edit.m_Transform.SetLocation(edit.m_Transform.GetLocation()+move.delta);
            context.SetTransformPreview(move.current);
        }
        if(!ImGui::IsMouseDown(0))
        {
            if(move.active)
            {
                if(!ImGui::IsMouseReleased(0) || move.delta.LengthSquared()<1.e-16)
                {
                    Cancel(context);
                    return;
                }
                context.SetTransformPreview({});
                auto result=doc.CommitTransformGesture(move.current);
                if(!result)
                {
                    dialogs.Report(result);
                    if(doc.IsTransformGestureActive()) dialogs.Report(doc.CancelTransaction());
                }
            }
            m_Move.reset();
        }
    }

    bool EditorOrthographicViews::DrawPane(int index,EditorContext& context,EditorSceneDialogs& dialogs,int tool,double snap)
    {
        const auto& plane=Planes[index];
        const auto p=ImGui::GetCursorScreenPos(),size=ImGui::GetContentRegionAvail();
        const auto& io=ImGui::GetIO();
        const Point mouse=io.MousePos;
        auto& d=*ImGui::GetWindowDrawList();
        const auto at=[&](float x,float y){return Point{p.x+x,p.y+y};};
        d.AddRectFilled(p,at(size.x,size.y),IM_COL32(25,29,35,255));
        ImGui::InvisibleButton("##drawing",size,ImGuiButtonFlags_MouseButtonLeft|ImGuiButtonFlags_MouseButtonRight|
            ImGuiButtonFlags_MouseButtonMiddle);
        const bool hovered=ImGui::IsItemHovered();
        const bool editable=hovered && !dialogs.IsBusy() && !context.GetDocument().IsTransactionActive() &&
            !ImGui::IsKeyPressed(ImGuiKey_Escape) && !ImGui::GetDragDropPayload();
        const auto centre=at(.5f*size.x,.5f*size.y);
        auto& height=m_Height[index];
        double px=size.y/height;
        const auto project=[&](Vec world) {
            const auto v=world-m_Centre;
            return Point{centre.x+float(v.Dot(plane.x)*px),centre.y-float(v.Dot(plane.y)*px)};
        };
        const auto world=[&](Point screen) {
            return m_Centre+plane.x*((screen.x-centre.x)/px)+plane.y*((centre.y-screen.y)/px);
        };
        const bool header=mouse.y<p.y+38 && (mouse.x<p.x+119 || mouse.x>p.x+size.x-148);
        auto& cut=m_Cut[index];
        const auto normal=plane.x.Cross(plane.y);
        if(editable && !header && !m_Move)
        {
            if(io.MouseWheel && io.KeyAlt)
            {
                if(!cut) Slice(index,context);
                *cut+=io.MouseWheel*height*.025;
            }
            else if(io.MouseWheel)
            {
                const auto anchor=world(mouse);
                height=std::clamp(height*std::pow(.84,io.MouseWheel),.006,1000000.);
                px=size.y/height;
                m_Centre=m_Centre+anchor-world(mouse);
            }
            if(ImGui::IsMouseClicked(1)) m_Pan=index;
            if(ImGui::IsMouseClicked(2))
            {
                m_Measure=index;
                m_Ruler[index]=Ruler{world(mouse),world(mouse)};
            }
        }
        if(m_Pan==index)
        {
            if(!ImGui::IsMouseDown(1)) m_Pan=-1;
            else
            {
                ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
                m_Centre=m_Centre+plane.y*(io.MouseDelta.y/px)-plane.x*(io.MouseDelta.x/px);
            }
        }
        if(m_Measure==index)
        {
            auto& ruler=*m_Ruler[index];
            ruler.end=world(mouse);
            if(io.KeyShift)
            {
                const auto delta=ruler.end-ruler.start;
                const auto axis=std::abs(delta.Dot(plane.x))>std::abs(delta.Dot(plane.y))?plane.x:plane.y;
                ruler.end=ruler.start+axis*delta.Dot(axis);
            }
            if(!ImGui::IsMouseDown(2))
            {
                if((ruler.end-ruler.start).Length()*px<4) m_Ruler[index].reset();
                m_Measure=-1;
            }
        }
        if(hovered && ImGui::IsKeyPressed(ImGuiKey_Escape,false))
        {
            m_Ruler[index].reset();
            m_Measure=-1;
        }
        if(m_Move) Drag(context,dialogs,index,{mouse.x-m_Move->start.x,mouse.y-m_Move->start.y},
            plane.x,plane.y,snap,1/px);

        FlatGrid(d,p,size,plane,m_Centre,px);
        const bool solid=m_Solid[index] &&
            m_Surfaces[index].Draw(context,p,size,plane.x,plane.y,m_Centre,px,
                cut.value_or(-std::numeric_limits<double>::infinity()));
        auto& selection=context.GetSelection();
        const auto& state=context.SceneView();
        std::unordered_set<std::uint32_t> selected;
        if(selection.GetSelectedActor().IsValid()) selected.insert(selection.GetSelectedActor().m_Index);
        for(auto item:selection.GetAdditionalActors()) selected.insert(item.m_Index);
        std::unordered_map<std::uint32_t,Vec> preview;
        const auto& live=context.GetWorld();
        std::unordered_map<std::uint32_t,Math::Matrix4x4> changedBasis;
        for(const auto& edit:context.GetTransformPreview())
        {
            if(const auto* edited=live.ResolveActor(edit.m_Actor))
            {
                auto before=edited->GetActorTransform();
                preview.emplace(edit.m_Actor.m_Index,edit.m_Transform.GetLocation()-before.GetLocation());
                const auto matrix=before.ToMatrixWithScale();
                before.SetLocation(edit.m_Transform.GetLocation());
                if(!before.HasSameMatrix(edit.m_Transform) && std::abs(matrix.RotDeterminant())>1.e-12)
                    changedBasis.emplace(edit.m_Actor.m_Index,matrix.Inverse()*edit.m_Transform.ToMatrixWithScale());
            }
        }
        ActorHandle icon;
        int simple=0;
        EditorBounds active;
        // Draw the selection last so a dense wireframe cannot conceal the handles.
        for(int pass=0;pass<2;++pass) for(const auto& row:m_Shapes)
        {
            const bool chosen=selected.contains(row.handle.m_Index);
            if(chosen!=(pass==1) || state.m_Hidden.contains(row.id)) continue;
            const auto it=preview.find(row.handle.m_Index);
            const auto delta=it==preview.end()?Vec{}:it->second;
            const bool locked=state.m_Locked.contains(row.id);
            const auto transform=changedBasis.find(row.handle.m_Index);
            const auto moved=[&](Vec v){
                return transform==changedBasis.end()?v+delta:transform->second.TransformPoint(v);
            };
            auto bounds=row.bounds;
            if(transform==changedBasis.end()) bounds.centre=bounds.centre+delta;
            else
            {
                bounds={};
                for(const auto& v:row.bounds.Corners()) bounds.Include(moved(v));
            }
            if(cut && bounds.centre.Dot(normal)+std::abs(bounds.extent.Dot(normal))<*cut) continue;
            if(chosen) active.Include(bounds);
            const auto c=project(bounds.centre);
            const float w=float(bounds.extent.Dot(plane.x)*px),h=float(bounds.extent.Dot(plane.y)*px);
            if(c.x+w<p.x-16 || c.x-w>p.x+size.x+16 || c.y+h<p.y-16 || c.y-h>p.y+size.y+16) continue;
            const auto tone=chosen?Amber:locked?IM_COL32(108,117,130,165):IM_COL32(125,160,184,160);
            if(!row.mesh)
            {
                const auto origin=project(moved(row.origin));
                if(row.glyph==Glyph::Camera)
                {
                    if(const auto* actor=live.ResolveActor(row.handle))
                    {
                        const auto* camera=actor->GetComponent<CameraComponent>();
                        if(camera)
                        {
                            const auto pose=camera->GetWorldTransform();
                            const double reach=std::clamp(57/px,.12,4.);
                            const double half=std::tan(camera->GetFieldOfViewYDegrees()*.008726646259971648)*reach;
                            std::array<Point,4> corners;
                            for(int k=0;k<4;++k)
                            {
                                const auto point=moved(pose.TransformPoint(Vec((k==1 || k==2?1.:-1.)*half*
                                    camera->GetAspectRatio(),(k>1?1.:-1.)*half,reach)));
                                corners[k]=project(point);
                                d.AddLine(origin,corners[k],Alpha(row.color,150));
                            }
                            d.AddPolyline(corners.data(),4,Alpha(row.color,167),ImDrawFlags_Closed,1.2f);
                        }
                    }
                }
                const bool over=hovered && !locked && std::hypot(origin.x-mouse.x,origin.y-mouse.y)<10.f;
                if(over) icon=row.handle;
                d.AddCircleFilled(origin,10,chosen?Selection:IM_COL32(16,23,34,218),16);
                Icon(d,row.glyph,origin,14,chosen?Ink:row.color);
                continue;
            }
            if(solid && !chosen) continue;
            const Point lo{c.x-w,c.y-h},hi{c.x+w,c.y+h};
            if(chosen) d.AddRectFilled(lo,hi,Alpha(Amber,26));
            if(row.simplified || (w<3 && h<3))
            {
                if(row.simplified) ++simple;
                if(row.edges.empty() || (w<3 && h<3)) d.AddRect(lo,hi,tone);
            }
            if((w>=3 || h>=3) && (!solid || chosen))
            {
                for(const auto& edge:row.edges)
                {
                    auto u=moved(edge.a),v=moved(edge.b);
                    if(cut)
                    {
                        const double x=u.Dot(normal)-*cut,y=v.Dot(normal)-*cut;
                        if(x<0 && y<0) continue;
                        if(x<0) u=u+(v-u)*(x/(x-y));
                        if(y<0) v=v+(u-v)*(y/(y-x));
                    }
                    const auto a=project(u),b=project(v);
                    if(std::max(a.x,b.x)<p.x || std::min(a.x,b.x)>p.x+size.x ||
                       std::max(a.y,b.y)<p.y || std::min(a.y,b.y)>p.y+size.y) continue;
                    if(std::abs(a.x-b.x)+std::abs(a.y-b.y)<1.f) continue;
                    d.AddLine(a,b,tone,chosen?1.55f:1.f);
                }
            }
        }
        int axis=-1;
        if(active.valid && tool==1 && context.CanEditSelection())
        {
            const auto pivot=project(active.centre);
            const auto handle=[&](float x,float y){return Point{pivot.x+x,pivot.y+y};};
            const float dim=size.y<230?32.f:46.f;
            const auto dx=mouse.x-pivot.x,dy=pivot.y-mouse.y;
            if(std::abs(dx)<9 && std::abs(dy)<9) axis=0;
            else if(std::abs(dy)<7 && dx>0 && dx<dim+7) axis=1;
            else if(std::abs(dx)<7 && dy>0 && dy<dim+7) axis=2;
            const bool hot=editable && !header && axis>=0;
            const auto right=hot && axis==1?Ink:plane.across,up=hot && axis==2?Ink:plane.up;
            d.AddLine(pivot,handle(dim,0),right,3);
            d.AddLine(pivot,handle(0,-dim),up,3);
            d.AddTriangleFilled(handle(dim+5,0),handle(dim-6,5),handle(dim-6,-5),right);
            d.AddTriangleFilled(handle(0,-dim-5),handle(-5,-dim+6),handle(5,-dim+6),up);
            d.AddRectFilled(handle(-6,-6),handle(6,6),hot && !axis?Amber:Ink,2);
            d.AddRect(handle(-6,-6),handle(6,6),Field,2);
            if(hot)
            {
                ImGui::SetMouseCursor(axis==1?ImGuiMouseCursor_ResizeEW:axis==2?ImGuiMouseCursor_ResizeNS:
                    ImGuiMouseCursor_ResizeAll);
                if(ImGui::IsMouseClicked(0))
                {
                    Move move{context.GetDocument().GetSceneId(),live.GetMutationRevision(),{},{},{},mouse,index,axis};
                    for(const auto id:context.GetDocument().GetSelectedActorIds())
                    {
                        const auto* actor=live.GetSceneObjectRegistry().ResolveActor(id).m_Actor;
                        if(actor && actor->GetRootComponent()) move.initial.push_back({id,actor->GetActorTransform()});
                    }
                    if(!move.initial.empty() && move.initial.size()==selection.Count()) m_Move=std::move(move);
                }
            }
        }
        if(editable && !header && !m_Move && axis<0 && ImGui::IsMouseClicked(0))
        {
            if(!icon.IsValid())
            {
                const auto point=world(mouse);
                // Use the actual triangle pick path for the slice under the cursor.
                double reach=height;
                for(const auto& row:m_Shapes) if(row.bounds.valid)
                    reach=std::max(reach,std::abs((row.bounds.centre-point).Dot(normal))+row.bounds.extent.Length()+1);
                const auto start=cut?std::max(-reach,*cut-point.Dot(normal)):-reach;
                if(start<reach) icon=PickEditorSurface(context,Math::Ray(point+normal*start,normal),reach-start,false).m_Actor;
            }
            if(io.KeyCtrl || io.KeyShift)
            {
                if(icon.IsValid()) selection.ToggleSelectedActor(icon);
            }
            else selection.SetSelectedActor(icon);
            if(icon.IsValid() && ImGui::IsMouseDoubleClicked(0)) {dialogs.m_FocusActor=true;m_Focus=true;}
        }
        if(m_Ruler[index])
        {
            const auto& ruler=*m_Ruler[index];
            const auto a=project(ruler.start),b=project(ruler.end);
            const auto label=Distance((ruler.end-ruler.start).Length());
            const auto q=Point{(a.x+b.x)*.5f,(a.y+b.y)*.5f};
            d.AddLine(a,b,Amber,2);
            d.AddCircleFilled(a,4,Amber);d.AddCircleFilled(b,4,Amber);
            d.AddRectFilled({q.x-44,q.y-13},{q.x+44,q.y+13},Field,4);
            Text(d,{q.x-33,q.y-9},16,Amber,label.c_str(),true,74);
        }
        d.AddRectFilled(at(8,8),at(size.x<296?77.f:117.f,35),IM_COL32(14,17,22,229),5);
        Icon(d,Glyph::Grid,at(24,21),14,SkyBlue);
        Text(d,at(39,13),16,Ink,plane.label,true);
        if(hovered && mouse.y<p.y+35 && mouse.x<p.x+117)
            ImGui::SetTooltip("RMB pan     Wheel zoom     MMB measure     Shift constrain");
        if(size.x>=224)
        {
            ImGui::SetCursorPos({size.x-142,7});
            if(Tool("section",Glyph::Layers,nullptr,"Section through the selection    Alt + wheel to adjust",
                cut?Fill::Active:Fill::Raised,26,26))
            {
                if(cut) cut.reset();
                else Slice(index,context);
            }
        }
        if(cut)
        {
            char label[44]{};
            std::snprintf(label,sizeof label,"%c   %.3g m",index==0?'Z':index==1?'X':'Y',index==1?*cut:-*cut);
            d.AddRectFilled(at(size.x-111,size.y-31),at(size.x-6,size.y-5),Alpha(Deep,235),4);
            Text(d,at(size.x-101,size.y-27),15,Blue,label,true,89);
        }
        ImGui::SetCursorPos({size.x-107,7});
        if(Tool("mode",solid?Glyph::Cube:Glyph::Grid,nullptr,solid?"Show wireframe":"Show solid surfaces",
                Fill::Raised,26,26))
            m_Solid[index]=!m_Solid[index];
        ImGui::SameLine();
        if(Tool("focus",Glyph::Focus,nullptr,"Frame selection or all actors",Fill::Raised,26,26)) Fit(context,true);
        ImGui::SameLine();
        const bool full=Tool("maximize",Glyph::Maximize,nullptr,"Make this the active viewport",Fill::Raised,26,26);
        ScaleBar(d,p,size,px);
        if(size.x>354 && simple && !solid && !cut)
        {
            const auto note=std::to_string(simple)+" simplified";
            Text(d,at(size.x-114,size.y-24),14,Muted,note.c_str());
        }
        if(hovered && !header)
        {
            d.AddRect(p,at(size.x,size.y),Alpha(Accent,160),1,0,1.5f);
            if(!m_Move && ImGui::IsKeyPressed(ImGuiKey_F,false) && !io.WantTextInput) m_Focus=true;
        }
        return full;
    }

    std::optional<int> EditorOrthographicViews::Draw(EditorContext& context,EditorSceneDialogs& dialogs,int tool,double snap)
    {
        if(!m_Active)
        {
            Cancel(context);
            return {};
        }
        Build(context);
        if(std::exchange(dialogs.m_StartSection,false))
            for(int i=0;i<3;++i) Slice(i,context);
        if(std::exchange(m_Focus,false)) Fit(context,true);
        std::optional<int> expand;
        for(int i=0;i<3;++i)
        {
            ImGui::PushID(i);
            ImGui::SetCursorPos(m_Panes[i].position);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{0,0});
            if(ImGui::BeginChild("##orthographic",m_Panes[i].size,0,
                ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoScrollWithMouse))
            {
                if(DrawPane(i,context,dialogs,tool,snap)) expand=i;
            }
            ImGui::EndChild();
            ImGui::PopStyleVar();
            ImGui::PopID();
        }
        const auto& top=m_Panes[0];
        const float width=top.size.x+6+m_Panes[2].size.x;
        const float height=top.size.y+6+m_Panes[2].size.y;
        auto splitter=[&](const char* id,Point start,Point size,int axis) {
            ImGui::SetCursorPos(start);
            ImGui::InvisibleButton(id,size);
            if(ImGui::IsItemActive() || ImGui::IsItemHovered())
            {
                const auto delta=ImGui::GetIO().MouseDelta;
                const auto cursor=axis==1?ImGuiMouseCursor_ResizeEW:ImGuiMouseCursor_ResizeNS;
                ImGui::SetMouseCursor(cursor);
                ImGui::GetWindowDrawList()->AddRectFilled(ImGui::GetItemRectMin(),ImGui::GetItemRectMax(),Selection);
                if(ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) m_Split={.48f,.52f};
                else if(ImGui::IsItemActive())
                {
                    if(axis==1) m_Split.x=std::clamp(m_Split.x+delta.x/width,.35f,.61f);
                    else m_Split.y=std::clamp(m_Split.y+delta.y/height,.35f,.65f);
                }
            }
        };
        splitter("##across",{top.position.x+top.size.x,top.position.y},{6,height},1);
        splitter("##down",{top.position.x,top.position.y+top.size.y},{width,6},2);
        return expand;
    }
}
#endif
