#include "EditorPlacement.h"
#include "EditorSurfaceIndex.h"
#include "EditorAxisFormula.h"
#include "EditorContext.h"
#include "Actor.h"
#include "StaticMeshComponent.h"
#include "StaticMeshAsset.h"
#include "Intersection/GeometryQueries.h"

#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace Ant::Editor
{
    using namespace Ant::Math;
    using namespace Ant::Scene;
    std::span<const PlacementTool> PlacementTools()
    {
        using T=PlacementTool::Type;
        static constexpr PlacementTool tools[]={
            {"Cube","Shapes","Block",T::Mesh,true},
            {"Sphere","Shapes","Sphere",T::Mesh},
            {"Cylinder","Shapes","Cylinder",T::Mesh},
            {"Floor","Shapes","Block",T::Assembly,true},
            {"Wall","Shapes","Block",T::Assembly,true},
            {"Ramp","Shapes","Block",T::Assembly,true},
            {"Stairs","Shapes","Block",T::Assembly,true},
            {"Arch","Shapes","Block",T::Assembly,true},
            {"Physics Cube","Physics","Block",T::Mesh,true},
            {"Point Light","Lights","PointLightComponent",T::Light},
            {"Spot Light","Lights","SpotLightComponent",T::Light},
            {"Sun","Lights","DirectionalLightComponent",T::Light},
            {"Sky Light","Lights","SkyLightComponent",T::Light},
            {"Camera","Scene","CameraComponent",T::Camera},
            {"Empty Actor","Scene","",T::Empty}
        };
        return tools;
    }

    void EditorBounds::Include(Vector3 point)
    {
        if(!valid) { centre=point; extent={}; valid=true; return; }
        const auto a=centre-extent,b=centre+extent;
        const Vector3 lo{std::min(a.X(),point.X()),std::min(a.Y(),point.Y()),std::min(a.Z(),point.Z())};
        const Vector3 hi{std::max(b.X(),point.X()),std::max(b.Y(),point.Y()),std::max(b.Z(),point.Z())};
        centre=(lo+hi)*.5;
        extent=(hi-lo)*.5;
    }

    void EditorBounds::Include(const EditorBounds& bounds)
    {
        if(!bounds.valid) return;
        Include(bounds.centre-bounds.extent);
        Include(bounds.centre+bounds.extent);
    }

    std::array<Vector3,8> EditorBounds::Corners() const
    {
        std::array<Vector3,8> result;
        for(unsigned k=0;k<8;++k)
            result[k]=centre+Vector3((k&1?1:-1)*extent.X(),(k&2?1:-1)*extent.Y(),(k&4?1:-1)*extent.Z());
        return result;
    }

    static EditorBounds LocalBox(const Ant::Asset::StaticMeshAsset& asset)
    {
        const auto& box=asset.GetLocalBounds();
        return {box.Origin(),box.BoxExtent().Cast<double>(),true};
    }

    static EditorBounds Transformed(const EditorBounds& source,const Transform& transform)
    {
        EditorBounds bounds;
        for(auto p:source.Corners()) bounds.Include(transform.TransformPoint(p));
        return bounds;
    }

    EditorBounds ActorBounds(const EditorContext& context,ActorHandle handle)
    {
        EditorBounds bounds;
        if(const auto* actor=context.GetWorld().ResolveActor(handle))
        {
            actor->ForEachComponent([&](const ActorComponent& component){
                const auto* mesh=dynamic_cast<const StaticMeshComponent*>(&component);
                if(!mesh || !mesh->IsActive()) return;
                auto asset=context.GetAssetManager().ResolveStaticMesh(mesh->GetLoadedStaticMeshHandle());
                if(asset) bounds.Include(Transformed(LocalBox(*asset),mesh->GetWorldTransform()));
            });
            if(!bounds.valid) bounds={actor->GetActorLocation(),{.35,.35,.35},true};
        }
        return bounds;
    }

    EditorBounds SelectionBounds(const EditorContext& context)
    {
        EditorBounds bounds=ActorBounds(context,context.GetSelection().GetSelectedActor());
        for(auto handle:context.GetSelection().GetAdditionalActors()) bounds.Include(ActorBounds(context,handle));
        return bounds;
    }

    EditorSurfaceHit PickEditorSurface(const EditorContext& context,const Ray& ray,double distance,bool includeLocked)
    {
        EditorSurfaceHit result;
        result.m_Distance=distance;
        const auto& view=context.SceneView();
        context.GetWorld().ForEachActor([&](const Actor& actor) {
            if(actor.IsPendingKill() || view.m_Hidden.contains(actor.GetSceneObjectId()) ||
                (!includeLocked && view.m_Locked.contains(actor.GetSceneObjectId()))) return;
            actor.ForEachComponent([&](const ActorComponent& component) {
                const auto* mesh=dynamic_cast<const StaticMeshComponent*>(&component);
                if(!mesh || !mesh->IsActive()) return;
                auto asset=context.GetAssetManager().ResolveStaticMesh(mesh->GetLoadedStaticMeshHandle());
                if(!asset) return;
                const auto* skin=mesh->GetSkinPose();
                const auto& pose=mesh->GetWorldTransform();
                if(!skin)
                {
                    const auto box=Transformed(LocalBox(*asset),pose);
                    if(!RaycastBox(ray,Box::FromCenterExtents(box.centre,box.extent)).Hit) return;
                }
                const auto matrix=pose.ToMatrixWithScale();
                const auto& vertices=asset->GetVertices();
                const auto& indices=asset->GetIndices();
                auto vertex=[&](std::uint32_t index){
                    return matrix.TransformPoint(skin?asset->EvaluateSkinnedPosition(index,*skin):vertices[index].m_Position);
                };
                const auto trace=[&](std::size_t begin,std::size_t end){
                    for(auto i=begin;i+2<end;i+=3)
                    {
                        const auto hit=RaycastTriangle(ray,vertex(indices[i]),vertex(indices[i+1]),vertex(indices[i+2]),result.m_Distance);
                        if(hit.Hit && hit.Time<result.m_Distance)
                        {
                            const auto normal=hit.Normal.Dot(ray.Direction())>0?-hit.Normal:hit.Normal;
                            result={actor.GetHandle(),mesh->GetSceneObjectId(),hit.Point,normal,hit.Time,i};
                        }
                    }
                };
                if(skin) trace(0,indices.size());
                else context.SurfaceIndex().Visit(asset,matrix,ray,result.m_Distance,trace);
            });
        });
        return result;
    }

    Asset::AssetReference PickedMaterial(const EditorContext& context,const EditorSurfaceHit& hit)
    {
        const auto& registry=context.GetWorld().GetSceneObjectRegistry();
        const auto found=registry.ResolveComponent(hit.m_Component,hit.m_Actor);
        const auto* mesh=dynamic_cast<const StaticMeshComponent*>(found.m_Component);
        if(!mesh || !found.IsResolved()) return {};
        if(mesh->GetMaterialReference().IsValid()) return mesh->GetMaterialReference();
        const auto data=context.GetAssetManager().ResolveStaticMesh(mesh->GetLoadedStaticMeshHandle());
        if(data)
            for(const auto& slot:data->GetSections())
                if(hit.m_FirstIndex>=slot.m_FirstIndex && hit.m_FirstIndex-slot.m_FirstIndex<slot.m_IndexCount)
                    return slot.m_Material;
        return {};
    }

    static std::array<double,9> Axes(const Transform& t)
    {
        const auto p=t.GetLocation(),s=t.GetScale();
        const auto q=t.GetRotation().ToRotator();
        return {p.X(),p.Y(),p.Z(),q.Roll(),q.Pitch(),q.Yaw(),s.X(),s.Y(),s.Z()};
    }

    SelectionAxes ReadSelectionAxes(const EditorContext& context)
    {
        SelectionAxes result;
        const auto& objects=context.GetWorld().GetSceneObjectRegistry();
        const auto ids=context.GetDocument().GetSelectedActorIds();
        const auto primary=objects.ResolveActor(context.GetDocument().GetSelectedActorId());
        if(!primary.IsResolved()) return result;
        result.values=Axes(primary.m_Actor->GetActorTransform());
        for(const auto id:ids)
        {
            const auto actor=objects.ResolveActor(id);
            if(!actor.IsResolved() || actor.m_Actor==primary.m_Actor) continue;
            const auto v=Axes(actor.m_Actor->GetActorTransform());
            for(unsigned i=0;i<9;++i) result.mixed[i]=result.mixed[i]||std::abs(v[i]-result.values[i])>1.e-6;
        }
        return result;
    }

    static Ant::Status ChangeSelection(EditorContext& context,int row,int axis,const AxisFormula& formula,
                                       bool uniform,bool preview=false)
    {
        if(!context.CanEditSelection() || row<0 || row>2 || axis< -1 || axis>2 || !std::isfinite(formula.operand))
            return Ant::Status::Failure("The selection is locked or the transform is invalid");
        auto& doc=context.GetDocument();
        std::vector<EditorActorTransform> edits;
        for(auto id:doc.GetSelectedActorIds())
        {
            const auto found=context.GetWorld().GetSceneObjectRegistry().ResolveActor(id);
            if(!found.IsResolved()) return Ant::Status::Failure("Selection changed while editing");
            auto transform=found.m_Actor->GetActorTransform();
            auto v=Axes(transform);
            if(axis<0)
                std::fill_n(v.begin()+row*3,3,row==2?1.:0.);
            else
            {
                const int n=row*3+axis;
                const double target=formula.Evaluate(v[n]);
                if(!std::isfinite(target)) return Ant::Status::Failure("Axis result is out of range");
                if(row==2 && uniform && std::abs(v[n])>1.e-8)
                {
                    const double ratio=target/v[n];
                    for(unsigned i=6;i<9;++i) v[i]*=ratio;
                }
                else v[n]=target;
            }
            if(row==0) transform.SetLocation({v[0],v[1],v[2]});
            if(row==1) transform.SetRotation(Quaternion::FromRotator({v[4],v[5],v[3]}));
            if(row==2) transform.SetScale({v[6],v[7],v[8]});
            if(!transform.IsValid() || transform.ToMatrix().ContainsNaN())
                return Ant::Status::Failure("Invalid transform");
            edits.push_back({id,transform});
        }
        if(edits.empty()) return Ant::Status::Failure("No actor selected");
        if(preview)
        {
            context.SetTransformPreview(edits);
            return Ant::Status::Success();
        }
        return doc.SetTransforms(edits);
    }

    Ant::Status ApplyAxisFormula(EditorContext& context,int cell,const AxisFormula& formula,bool proportional,bool preview)
    {
        if(cell<0 || cell>=9 || context.IsInspectingAsset()) return Ant::Status::Failure("Invalid transform target");
        return ChangeSelection(context,cell/3,cell%3,formula,proportional,preview);
    }

    Ant::Status PreviewSelectionAxis(EditorContext& context,int cell,double value,bool relative,bool uniform)
    {
        return ApplyAxisFormula(context,cell,{relative?AxisFormula::Operation::Add:AxisFormula::Operation::Set,value},uniform,true);
    }

    Ant::Status PasteSelectionTransform(EditorContext& context,const Transform& source,int row)
    {
        if(!context.CanEditSelection() || context.IsInspectingAsset() || row< -1 || row>2 ||
            !source.IsValid() || source.ToMatrix().ContainsNaN())
            return Ant::Status::Failure("Choose an editable selection and a valid transform");
        const auto& registry=context.GetWorld().GetSceneObjectRegistry();
        std::vector<EditorActorTransform> edits;
        for(auto id:context.GetDocument().GetSelectedActorIds())
        {
            const auto* actor=registry.ResolveActor(id).m_Actor;
            if(!actor || !actor->GetRootComponent()) return Ant::Status::Failure("One of the actors has no transform");
            auto next=actor->GetActorTransform();
            switch(row)
            {
            case 0:next.SetLocation(source.GetLocation());break;
            case 1:next.SetRotation(source.GetRotation());break;
            case 2:next.SetScale(source.GetScale());break;
            default:next=source;break;
            }
            edits.push_back({id,next});
        }
        return context.GetDocument().SetTransforms(edits);
    }

    Ant::Status WriteSelectionAxis(EditorContext& context,int cell,double value,bool relative,bool uniform)
    {
        return ApplyAxisFormula(context,cell,{relative?AxisFormula::Operation::Add:AxisFormula::Operation::Set,value},uniform,false);
    }

    Ant::Status ResetSelectionRow(EditorContext& context,int row)
    {
        return ChangeSelection(context,row,-1,{},false);
    }

    Ant::Status SelectEditableActors(EditorContext& context,SelectionRule rule)
    {
        if(!context.GetDocument().IsOpen() || context.IsPlaying() || context.IsInspectingAsset() ||
           context.GetDocument().IsTransactionActive())
            return Status::Failure("Return to the level to select actors");
        auto& selection=context.GetSelection();
        const auto& world=context.GetWorld();
        const auto& state=context.SceneView();
        const auto primary=selection.GetSelectedActor();
        const auto* active=world.ResolveActor(primary);
        const bool match=rule==SelectionRule::SameMesh || rule==SelectionRule::SameMaterial;
        const auto members=[&](const Actor& actor,const auto& visit){
            actor.ForEachComponent([&](const ActorComponent& part){
                const auto* mesh=dynamic_cast<const StaticMeshComponent*>(&part);
                if(!mesh) return;
                const auto& ref=rule==SelectionRule::SameMesh?mesh->GetStaticMeshReference():mesh->GetMaterialReference();
                if(!ref.IsValid()) return;
                const auto& registry=context.GetAssetRegistry();
                const auto* asset=ref.IsPersistent()?registry.FindById(ref.GetId()):registry.FindByPath(ref.GetAssetPath());
                if(asset) visit(asset);
            });
        };
        std::unordered_set<const Ant::Asset::AssetData*> shared;
        if(match)
        {
            if(active) members(*active,[&](const auto* item){shared.insert(item);});
            if(shared.empty()) return Status::Failure(rule==SelectionRule::SameMesh?
                "The active actor has no mesh asset":"The active actor has no explicit material assignment");
        }
        std::unordered_set<SceneObjectId> prior;
        if(rule==SelectionRule::Invert)
            for(auto id:context.GetDocument().GetSelectedActorIds()) prior.insert(id);
        ActorHandle main;
        std::vector<ActorHandle> others;
        world.ForEachActor([&](const Actor& actor){
            const auto id=actor.GetSceneObjectId();
            if(actor.IsPendingKill() || !state.Editable(id) || prior.contains(id)) return;
            if(match)
            {
                bool found=false;
                members(actor,[&](const auto* item){found|=shared.contains(item);});
                if(!found) return;
            }
            if(actor.GetHandle()==primary) main=primary;
            else others.push_back(actor.GetHandle());
        });
        if(!main.IsValid() && !others.empty()) {main=others.back();others.pop_back();}
        selection.SetSelectedActors(main,std::move(others));
        return Status::Success();
    }

    Ant::Status ArrangeSelection(EditorContext& context,unsigned axis,ArrangeRule rule)
    {
        const bool centre=rule==ArrangeRule::EvenCentres;
        const bool distribute=centre || rule==ArrangeRule::EvenGaps;
        const auto ids=context.GetDocument().GetSelectedActorIds();
        if(!context.CanEditSelection() || axis>2 || ids.size()<(distribute?3u:2u))
            return Status::Failure("Select enough unlocked, visible actors to arrange them");
        const auto direction=axis==0?Vector3::UnitX():axis==1?Vector3::UnitY():Vector3::UnitZ();
        const auto coordinate=[axis](Vector3 p){return axis==0?p.X():axis==1?p.Y():p.Z();};
        struct Item
        {
            EditorActorTransform pose;
            double center,half;
        };
        std::vector<Item> group;
        group.reserve(ids.size());
        const auto& registry=context.GetWorld().GetSceneObjectRegistry();
        for(const auto id:ids)
        {
            const auto* actor=registry.ResolveActor(id).m_Actor;
            if(!actor || !actor->GetRootComponent()) return Status::Failure("Every actor needs a spatial root");
            const auto bounds=ActorBounds(context,actor->GetHandle());
            group.push_back({{id,actor->GetActorTransform()},coordinate(bounds.centre),coordinate(bounds.extent)});
        }
        // Last selected is the alignment anchor. Distribution fixes both end objects in world space.
        const double side=rule==ArrangeRule::Min?-1.:rule==ArrangeRule::Max?1.:0.;
        const double anchor=group.back().center+side*group.back().half;
        double step=0;
        if(distribute)
        {
            std::stable_sort(group.begin(),group.end(),[](const auto& a,const auto& b){return a.center<b.center;});
            double room=group.back().center-group.front().center;
            if(!centre)
            {
                room-=group.front().half+group.back().half;
                for(std::size_t i=1;i+1<group.size();++i) room-=group[i].half*2;
                if(room< -1.e-6) return Status::Failure("Move the end objects apart to fit the selection without overlap");
            }
            step=room/double(group.size()-1);
        }
        double next=group.front().center+group.front().half;
        std::vector<EditorActorTransform> changes;
        changes.reserve(group.size());
        for(std::size_t i=distribute?1:0;i+1<group.size();++i)
        {
            auto& entry=group[i];
            const double target=!distribute?anchor-side*entry.half:centre?group.front().center+step*i:
                                next+step+entry.half;
            next=target+entry.half;
            auto& pose=entry.pose.m_Transform;
            pose.SetLocation(pose.GetLocation()+direction*(target-entry.center));
            changes.push_back(entry.pose);
        }
        return context.GetDocument().SetTransforms(changes);
    }

    Ant::Status SnapSelectionToFloor(EditorContext& context)
    {
        if(!context.CanEditSelection()) return Ant::Status::Failure("Selection is locked");
        const auto ids=context.GetDocument().GetSelectedActorIds();
        std::vector<EditorActorTransform> edits;
        auto& view=context.SceneView();
        auto previous=view.m_Hidden;
        struct Restore
        {
            EditorSceneViewState& view;
            std::unordered_set<SceneObjectId>& old;
            ~Restore(){view.m_Hidden.swap(old);}
        } restore{view,previous};
        view.m_Hidden.insert(ids.begin(),ids.end());
        for(auto id:ids)
        {
            const auto resolved=context.GetWorld().GetSceneObjectRegistry().ResolveActor(id);
            if(!resolved.IsResolved()) return Ant::Status::Failure("Invalid selection");
            const auto bounds=ActorBounds(context,resolved.m_Actor->GetHandle());
            auto t=resolved.m_Actor->GetActorTransform();
            const auto hit=PickEditorSurface(context,Ray(bounds.centre,{0,0,-1}),1.e5);
            const double z=hit.m_Actor.IsValid()?hit.m_Point.Z():0.;
            t.SetLocation(t.GetLocation()+Vector3(0,0,z-bounds.centre.Z()+bounds.extent.Z()));
            edits.push_back({id,t});
        }
        return context.GetDocument().SetTransforms(edits);
    }

    Transform EditorPlacement::Pose(Vector3 hit,Vector3 normal,double snap,bool align,double yaw,double scale) const
    {
        if(!std::isfinite(scale) || scale<=0) scale=1;
        if(normal.IsNearlyZero()) normal=Vector3::UpVector();
        normal=normal.Normalized();
        if(snap>0)
        {
            auto round=[&](double v){return std::round(v/snap)*snap;};
            const Vector3 grid{round(hit.X()),round(hit.Y()),round(hit.Z())};
            // Snap in the tangential plane. Keep flush contact on tilted and vertical surfaces.
            hit=grid+normal*normal.Dot(hit-grid);
        }
        auto rotation=Quaternion::FromAxisAngleDegrees(Vector3::UpVector(),yaw);
        if(align) rotation=(rotation*Quaternion::FindBetween(Vector3::UpVector(),normal)).Normalized();
        double offset=0;
        if(local.valid)
        {
            double minimum=1.e30;
            for(const auto& p:local.Corners()) minimum=std::min(minimum,rotation.RotateVector(p).Dot(normal));
            offset=-minimum*scale;
        }
        else if(!component.empty()) offset=1.5;
        return {hit+normal*offset,rotation,{scale,scale,scale}};
    }

    Ant::Status EditorPlacement::Commit(EditorContext& context,const Transform& pose) const
    {
        if(!parts.empty()) return context.GetDocument().PlaceAssembly(label,pose,mesh,parts,collision);
        return context.GetDocument().PlaceActor(label,pose,mesh.IsValid()?&mesh:nullptr,component,collision);
    }

    Ant::Result<EditorPlacement,std::string> MakePlacement(EditorContext& context,std::string_view name)
    {
        using Result=Ant::Result<EditorPlacement,std::string>;
        const auto tools=PlacementTools();
        const auto tool=std::ranges::find_if(tools,[&](const auto& row){return row.name==name;});
        EditorPlacement spec;
        std::string path(name);
        if(tool!=tools.end())
        {
            spec.label=tool->name;
            spec.collision=tool->collision;
            if(tool->type!=PlacementTool::Type::Mesh && tool->type!=PlacementTool::Type::Assembly)
            {
                spec.component=tool->source;
                return Result::Success(std::move(spec));
            }
            path=std::string("asset://Game/Starter/")+tool->source+".antmesh";
        }
        auto& browser=context.GetAssetBrowserModel();
        const auto& entries=browser.GetEntries();
        const auto it=std::ranges::find_if(entries,[&](const auto& entry){
            return entry.m_AssetPathText==path && entry.m_Type==Ant::Asset::AssetType::StaticMesh;
        });
        if(it==entries.end()) return Result::Failure("No mesh registered at "+path);
        if(spec.label.empty()) spec.label=it->m_DisplayName;
        spec.mesh=Ant::Asset::AssetReference::FromIdAndPath(it->m_Data.m_Id,it->m_Data.m_Path,it->m_Type);
        const auto loaded=browser.PreviewAsset(*it);
        if(!loaded.m_bSuccess) return Result::Failure(loaded.m_ErrorMessage);
        const auto asset=context.GetAssetManager().ResolveStaticMesh(loaded.m_Handle);
        if(!asset) return Result::Failure("Could not resolve the mesh bounds");
        spec.geometry=asset;
        if(name=="Physics Cube") spec.component="RigidBodyComponent";
        const auto box=LocalBox(*asset);
        auto part=[&](Vector3 centre,Vector3 scale,double pitch=0.) {
            const Transform local(centre,Quaternion::FromAxisAngleDegrees(Vector3::RightVector(),pitch),scale);
            spec.parts.push_back(local);
            spec.local.Include(Transformed(box,local));
        };
        if(name=="Floor") part({0,0,0},{6,6,.2});
        else if(name=="Wall") part({0,0,0},{.25,4,3});
        else if(name=="Ramp") part({0,0,0},{4.2,2.25,.18},-22.);
        else if(name=="Arch")
        {
            part({0,-1.3,1.42},{.48,.4,2.84});
            part({0,1.3,1.42},{.48,.4,2.84});
            part({0,0,3},{.51,3.02,.32});
        }
        else if(name=="Stairs")
        {
            for(int i=0;i<8;++i) part({(i-3.5)*.38,0.,.095*(i+1)},{.38,2,.19*(i+1)});
        }
        else spec.local=box;
        return Result::Success(std::move(spec));
    }
}
