#include "EditorBindings.h"
#include "EditorAxisFormula.h"
#include "EditorTextureInspector.h"
#include <cmath>
#include <thread>
#if defined(_WIN32)
#include "Actor.h"
#include "StaticMeshComponent.h"
#include "AntMeshLoader.h"
#include "AssetMetadata.h"
#include "IO/AtomicFileWriter.h"
#include "EditorOrthographicViews.h"
#include "EditorUI.h"
#endif
#include "EditorContext.h"
#include "EditorProjectLoad.h"
#include "EditorInspectorModel.h"
#include "EditorLightMixer.h"
#include "EditorSurfaceIndex.h"
#include "Intersection/GeometryQueries.h"
#include <algorithm>
#include "EditorPlacement.h"
#include "EditorSceneDialogs.h"
#include "Misc/Guid.h"
#include <catch_amalgamated.hpp>
#include <array>
#include <filesystem>
#include <fstream>

namespace
{
    using namespace Ant::Editor;

    struct Scratch
    {
        std::filesystem::path root=std::filesystem::temp_directory_path()/("Display-"+Ant::Guid::NewGuid().ToString());
        ~Scratch(){std::error_code error;std::filesystem::remove_all(root,error);}
    };
}

#if defined(_WIN32)
TEST_CASE("Numeric slider markers stay below the text and respond to logical pointer positions",
          "[Editor][Interface][Input]")
{
    struct Context
    {
        ImGuiContext* previous=ImGui::GetCurrentContext();
        ImGuiContext* local=ImGui::CreateContext();
        Context(){ImGui::SetCurrentContext(local);}
        ~Context(){ImGui::DestroyContext(local);ImGui::SetCurrentContext(previous);}
    } context;
    auto& io=ImGui::GetIO();
    io.IniFilename=io.LogFilename=nullptr;
    io.DisplaySize={800,560};
    REQUIRE(io.Fonts->Build());
    float value=0;
    int count=50;
    const auto draw=[&]{
        ImGui::NewFrame();
        ImGui::SetNextWindowSize({640,420});
        ImGui::SetNextWindowPos({0,0});
        ImGui::Begin("Numeric controls");
        ImGui::PushStyleColor(ImGuiCol_SliderGrab,IM_COL32(255,0,220,255));
        ImGui::PushStyleColor(ImGuiCol_SliderGrabActive,IM_COL32(255,0,220,255));
        const auto check=[&](float y,const auto& field){
            auto* list=ImGui::GetWindowDrawList();
            const int first=list->VtxBuffer.Size;
            ImGui::SetCursorScreenPos({40,y});
            ImGui::SetNextItemWidth(300);
            field();
            const auto edge=ImGui::GetItemRectMax().y;
            bool present=false;
            for(int i=first;i<list->VtxBuffer.Size;++i)
            {
                const auto& v=list->VtxBuffer[i];
                CHECK(v.col!=IM_COL32(255,0,220,255));
                if(v.col==UI::PrimaryText || v.col==UI::Ink)
                {
                    CHECK(v.pos.y>=edge-4);
                    present=true;
                }
            }
            CHECK(present);
        };
        check(80,[&]{UI::ValueSlider("##gain",&value,-6.f,6.f,"Exposure   %.2f EV");});
        check(130,[&]{UI::ValueSlider("Tiles",&count,0,100,"%d px");});
        ImGui::PopStyleColor(2);
        ImGui::End();
        ImGui::Render();
    };
    draw();
    CHECK(value==0.f);
    CHECK(count==50);
    for(float y:{86.f,136.f})
    {
        io.AddMousePosEvent(264.f,y);
        draw();
        io.AddMouseButtonEvent(0,true);
        draw();
        io.AddMouseButtonEvent(0,false);
        draw();
    }
    CHECK(value>2.f);
    CHECK(count>65);
}

TEST_CASE("Orthographic wireframes keep local topology through edits and update on a mesh rescan",
          "[Editor][Viewport][Cache]")
{
    using namespace Ant::Asset;
    Scratch temp;
    EditorContext context;
    const auto root=temp.root/"Ortho";
    REQUIRE(context.CreateProject(root/"Room.antproject",false,GameTemplate::ThirdPerson));
    REQUIRE(context.SelectActors(std::array{std::string("Cargo 1")}));
    const auto* actor=context.GetWorld().ResolveActor(context.GetSelection().GetSelectedActor());
    REQUIRE(actor);
    auto* component=actor->GetComponent<Ant::Scene::StaticMeshComponent>();
    REQUIRE(component);
    const auto mesh=component->GetLoadedStaticMeshHandle();
    auto& assets=context.GetAssetManager();
    const auto original=assets.ResolveStaticMesh(mesh);
    REQUIRE(original);
    struct Session
    {
        ImGuiContext* previous=ImGui::GetCurrentContext();
        ImGuiContext* local=ImGui::CreateContext();
        Session(){ImGui::SetCurrentContext(local);}
        ~Session(){ImGui::DestroyContext(local);ImGui::SetCurrentContext(previous);}
    } session;
    auto& io=ImGui::GetIO();
    io.IniFilename=io.LogFilename=nullptr;
    io.DisplaySize={1280,720};
    io.BackendFlags|=ImGuiBackendFlags_RendererHasVtxOffset;
    REQUIRE(io.Fonts->Build());
    EditorSceneDialogs dialogs(context);
    EditorOrthographicViews views;
    const auto frame=[&]{
        ImGui::NewFrame();
        ImGui::SetNextWindowSize({1180,660});
        ImGui::Begin("Room");
        views.Layout(ImGui::GetCursorPos(),ImGui::GetContentRegionAvail(),true);
        (void)views.Draw(context,dialogs,1,.1);
        ImGui::End();
        ImGui::Render();
    };
    frame();
    const auto cooked=views.TopologyBuilds();
    REQUIRE(cooked>0);
    REQUIRE(WriteSelectionAxis(context,0,1.,true));
    frame();
    CHECK(views.TopologyBuilds()==cooked);
    REQUIRE(context.GetDocument().Undo());
    frame();
    CHECK(views.TopologyBuilds()==cooked);
    auto points=original->GetVertices();
    for(auto& vertex:points) vertex.m_Position=vertex.m_Position*1.25;
    const auto changed=SaveCookedAntMesh(StaticMeshAsset(std::move(points),original->GetIndices(),original->GetSections()));
    REQUIRE(changed);
    const auto file=root/"Content/Starter/Cargo.antmesh";
    REQUIRE(std::filesystem::is_regular_file(file));
    {
        std::ofstream output(file,std::ios::binary|std::ios::trunc);
        output.write(changed.GetValue().data(),std::streamsize(changed.GetValue().size()));
        REQUIRE(output.good());
    }
    // Reimport is published by a new digest in the sidecar, never by
    // observing a half-written payload before its import receipt exists.
    const auto revision=context.GetWorld().GetMutationRevision();
    REQUIRE(context.RescanProject().IsValid());
    frame();
    CHECK(assets.ResolveStaticMesh(mesh).Get()==original.Get());
    CHECK(views.TopologyBuilds()==cooked);
    const auto metadata=root/"Content/Starter/Cargo.antmeta";
    auto receipt=AssetMetadataSerializer::LoadFromFile(metadata);
    REQUIRE(receipt.IsValid());
    receipt.m_Metadata.m_Tags["AntImportPayloadSHA256"]=
        Ant::IO::AtomicFileWriter::ComputeFingerprint(changed.GetValue()).ToHexString();
    REQUIRE(AssetMetadataSerializer::SaveToFile(metadata,receipt.m_Metadata));
    const auto status=context.RescanProject();
    INFO(status.GetErrorMessage());
    REQUIRE(status.IsValid());
    CHECK(context.GetWorld().GetMutationRevision()==revision);
    REQUIRE(assets.ResolveStaticMesh(mesh).Get()!=original.Get());
    frame();
    CHECK(views.TopologyBuilds()>cooked);
    const auto after=views.TopologyBuilds();
    frame();
    CHECK(views.TopologyBuilds()==after);
}
#endif

TEST_CASE("Folder history is reversible across save, pose edits, empty folders and palette changes",
          "[Editor][Hierarchy][History]")
{
    Scratch temp;
    EditorContext editor;
    REQUIRE(editor.CreateProject(temp.root/"Folder.antproject",false,GameTemplate::ThirdPerson));
    auto& doc=editor.GetDocument();
    REQUIRE(editor.SelectActors(std::array{std::string("Cargo 1"),std::string("Cargo 2")}));
    const auto selection=doc.GetSelectedActorIds();
    const auto loaded=doc.GetCanonicalScene().GetValue();
    const auto world=editor.GetWorld().GetMutationRevision();
    const auto before=doc.GetFolderRevision();
    const auto first=doc.History().front().m_Version;
    REQUIRE(doc.MoveToFolder(selection,"Group/A"));
    CHECK(doc.IsDirty());
    CHECK(doc.GetFolderRevision()>before);
    CHECK(doc.GetLastEditTiming().m_AffectedObjects==2);
    REQUIRE(doc.MoveToFolder(selection,"Training course/Obstacles"));
    CHECK_FALSE(doc.IsDirty());
    REQUIRE(doc.CreateFolder("Empty",0));
    CHECK(doc.IsDirty());
    const auto bytes=doc.GetHistoryBytes();
    REQUIRE(doc.SetFolderColor("Empty",0));
    CHECK(doc.GetHistoryBytes()==bytes);
    REQUIRE(doc.DissolveFolder("Empty"));
    CHECK_FALSE(doc.IsDirty());
    REQUIRE(doc.RestoreHistory(doc.GetSceneId(),first));
    CHECK(doc.GetCanonicalScene().GetValue()==loaded);
    CHECK(doc.GetSelectedActorIds()==selection);
    REQUIRE(doc.MoveToFolder(selection,"Group/A"));
    REQUIRE(doc.SetFolderColor("Group/A",0x233b72));
    REQUIRE(doc.MoveFolder("Group","New/Section"));
    CHECK(editor.GetWorld().GetMutationRevision()==world);
    const auto organized=doc.GetCanonicalScene().GetValue();
    CHECK(organized!=loaded);
    REQUIRE(doc.Save());
    REQUIRE(doc.Undo());
    CHECK(doc.IsDirty());
    REQUIRE(doc.Redo());
    CHECK_FALSE(doc.IsDirty());
    CHECK(doc.GetCanonicalScene().GetValue()==organized);
    REQUIRE(WriteSelectionAxis(editor,0,.5,true));
    REQUIRE(doc.DissolveFolder("New/Section/A"));
    REQUIRE(doc.Undo());
    CHECK(doc.IsDirty());
    REQUIRE(doc.Undo());
    CHECK_FALSE(doc.IsDirty());
    CHECK(doc.GetCanonicalScene().GetValue()==organized);
    REQUIRE(doc.Reopen());
    CHECK(doc.GetCanonicalScene().GetValue()==organized);
}

TEST_CASE("Static surface pruning retains triangle order under mirrored and degenerate transforms",
          "[Editor][Placement][Picking]")
{
    using namespace Ant::Math;
    using namespace Ant::Asset;
    std::vector<StaticMeshVertex> vertices;
    std::vector<std::uint32_t> indices;
    constexpr std::uint32_t side=25;
    for(std::uint32_t y=0;y<side;++y)
        for(std::uint32_t x=0;x<side;++x)
        {
            vertices.push_back({.m_Position={double(x),double(y),.1*std::sin(x*.25)*y}});
            if(x && y)
            {
                const auto n=y*side+x;
                indices.insert(indices.end(),{n-side-1,n-side,n,n-side-1,n,n-1});
            }
        }
    // Three extra indices exercise a partial final block and an exact tie.
    indices.insert(indices.end(),{0,1,side+1});
    EditorSurfaceIndex tree;
    auto asset=Ant::MakeShared<StaticMeshAsset>(std::move(vertices),std::move(indices));
    const auto& data=asset->GetIndices();
    const auto& points=asset->GetVertices();
    std::size_t queries=0,tested=0;
    for(const Vector3 scale:{Vector3(1,1,1),Vector3(2,.08,-3),Vector3(-2,1,0),Vector3(0,1,2)})
    {
        const auto m=Transform({1.e6,-3.e5,21},Quaternion::FromAxisAngleDegrees({.6,.8,0},35),scale).ToMatrixWithScale();
        for(int k=0;k<39;++k)
        {
            const auto at=points[(k*71)%points.size()].m_Position;
            const auto p=m.TransformPoint(at);
            const Ray ray(p+Vector3(0,0,24),{k%3?-.02:0.,k%2?0.:.01,-1});
            auto intersect=[&](bool useTree){
                std::pair<double,std::size_t> best{k==37?5.:80.,data.size()};
                const auto vertex=[&](std::size_t i){return m.TransformPoint(points[data[i]].m_Position);};
                std::size_t endOfRange=0;
                auto trace=[&](std::size_t first,std::size_t last){
                    REQUIRE(first>=endOfRange);
                    REQUIRE(last<=data.size());
                    endOfRange=last;
                    if(useTree) tested+=last-first;
                    for(auto i=first;i<last;i+=3)
                    {
                        const auto hit=RaycastTriangle(ray,vertex(i),vertex(i+1),vertex(i+2),best.first);
                        if(hit.Hit && hit.Time<best.first) best={hit.Time,i};
                    }
                };
                if(useTree) tree.Visit(asset,m,ray,best.first,trace);
                else trace(0,data.size());
                return best;
            };
            CHECK(intersect(true)==intersect(false));
            ++queries;
        }
    }
    CHECK(tested<queries*data.size()/2);
    CHECK(tree.Builds()==1);
    CHECK(tree.Storage()>0);
    Ant::WeakPtr<StaticMeshAsset> weak=asset;
    asset.Reset();
    CHECK_FALSE(weak.Lock());
}

TEST_CASE("Placed mesh assemblies and colliders preserve existing handles and undo without rebinding the level",
          "[Editor][Placement][History]")
{
    Scratch temp;
    EditorContext editor;
    REQUIRE(editor.CreateProject(temp.root/"Place.antproject",false,GameTemplate::ThirdPerson));
    auto& doc=editor.GetDocument();
    auto& world=editor.GetWorld();
    const auto before=doc.GetCanonicalScene().GetValue();
    const auto count=world.GetActorCount();
    REQUIRE(editor.SelectActors(std::array{std::string("Cargo 1")}));
    const auto original=editor.GetSelection().GetSelectedActor();
    const auto* actor=world.ResolveActor(original);
    REQUIRE(actor);
    for(const auto* name:{"Cube","Physics Cube","Arch","Stairs","Point Light","Camera"})
    {
        CAPTURE(name);
        auto spec=MakePlacement(editor,name);
        REQUIRE(spec);
        auto& tool=spec.GetValue();
        const auto version=editor.GetAssetManager().GetMutationRevision();
        REQUIRE(tool.Commit(editor,tool.Pose({1,3,4},{0,0,1},.25,false,0)));
        const auto timing=doc.GetLastEditTiming();
        const auto* placed=world.ResolveActor(editor.GetSelection().GetSelectedActor());
        REQUIRE(placed);
        CHECK(world.ResolveActor(original)==actor);
        CHECK(world.GetActorCount()==count+1);
        std::size_t components=0,meshes=0;
        placed->ForEachComponent([&](const Ant::Scene::ActorComponent& component){
            ++components;
            if(const auto* mesh=dynamic_cast<const Ant::Scene::StaticMeshComponent*>(&component))
            {
                ++meshes;
                CHECK(editor.GetAssetManager().ResolveStaticMesh(mesh->GetLoadedStaticMeshHandle()));
            }
        });
        CHECK(timing.m_AffectedObjects==1+components);
        if(tool.mesh.IsValid()) CHECK(meshes==std::max<std::size_t>(1,tool.parts.size()));
        const auto added=doc.GetCanonicalScene().GetValue();
        REQUIRE(added!=before);
        REQUIRE(doc.Undo());
        CHECK_FALSE(doc.IsDirty());
        CHECK(world.GetActorCount()==count);
        CHECK(editor.GetSelection().GetSelectedActor()==original);
        CHECK(doc.GetCanonicalScene().GetValue()==before);
        REQUIRE(doc.Redo());
        CHECK(world.ResolveActor(original)==actor);
        CHECK(doc.GetCanonicalScene().GetValue()==added);
        REQUIRE(doc.Undo());
        CHECK(doc.GetCanonicalScene().GetValue()==before);
        CHECK(editor.GetAssetManager().GetMutationRevision()==version);
    }
    REQUIRE(doc.Reopen());
    CHECK(doc.GetLastEditTiming().m_ReusedDependencies);
    CHECK(doc.GetCanonicalScene().GetValue()==before);
}

TEST_CASE("Isolated light drafts write only colors strength and range in one reversible edit",
          "[Editor][Lights][History]")
{
    Scratch temp;
    EditorContext editor;
    REQUIRE(editor.CreateProject(temp.root/"Lights.antproject",false,GameTemplate::ThirdPerson));
    auto& doc=editor.GetDocument();
    const auto original=doc.GetCanonicalScene().GetValue();
    const auto selection=doc.GetSelectedActorIds();
    EditorLightMixer mix;
    mix.Refresh(editor);
    REQUIRE(mix.Rows().size()>=4);
    const auto index=[&](EditorLightType type) {
        const auto rows=mix.Rows();
        const auto found=std::ranges::find(rows,type,&EditorLightRow::m_Type);
        REQUIRE(found!=rows.end());
        return std::size_t(found-rows.begin());
    };
    const auto key=index(EditorLightType::Sun),sky=index(EditorLightType::Sky),point=index(EditorLightType::Point);
    const auto sun=mix.Rows()[key],fill=mix.Rows()[sky],lamp=mix.Rows()[point];
    const auto source=mix.Preview(editor);
    REQUIRE(source);
    const auto sample=[&](auto layer,const EditorLightRow& target){
        const auto* value=layer->Find(target.m_Key);
        REQUIRE(value);
        return *value;
    };
    CHECK(sample(source,lamp)==lamp.m_Source);
    mix.ToggleMute(key);
    CHECK(sample(mix.Preview(editor),sun).m_Intensity==0);
    mix.ToggleSolo(key);
    CHECK(sample(mix.Preview(editor),sun)==sun.m_Source);
    CHECK(sample(mix.Preview(editor),lamp).m_Intensity==0);
    mix.ToggleSolo(key);
    CHECK(sample(mix.Preview(editor),sun).m_Intensity==0);
    CHECK_FALSE(mix.Apply(editor));
    CHECK_FALSE(doc.IsDirty());
    mix.Reset();
    auto warm=lamp.m_Source;
    warm.m_Intensity=1.35f;
    warm.m_Color={1,.38f,.17f,1};
    warm.m_Range=-5.f;
    CHECK_FALSE(mix.Adjust(point,warm));
    warm.m_Range=4.9f;
    REQUIRE(mix.Adjust(point,warm));
    auto cool=fill.m_Source;
    cool.m_Color={.29f,.45f,.83f,1};
    REQUIRE(mix.Adjust(sky,cool));
    CHECK(sample(mix.Preview(editor),lamp)==warm);
    CHECK(sample(source,lamp)==lamp.m_Source);
    CHECK(mix.Changed()==2);
    CHECK_FALSE(doc.IsDirty());
    CHECK(doc.GetCanonicalScene().GetValue()==original);
    editor.SceneView().m_Locked.insert(lamp.m_Actor);
    CHECK_FALSE(mix.Apply(editor));
    CHECK(doc.GetCanonicalScene().GetValue()==original);
    editor.SceneView().m_Locked.clear();
    mix.ToggleSolo(point);
    REQUIRE(mix.Apply(editor));
    CHECK_FALSE(mix.Solo());
    CHECK_FALSE(mix.Changed());
    CHECK(doc.GetSelectedActorIds()==selection);
    const auto edited=doc.GetCanonicalScene().GetValue();
    CHECK(edited!=original);
    CHECK(mix.Rows()[key].m_Source==sun.m_Source);
    CHECK(mix.Rows()[point].m_Source==warm);
    CHECK(mix.Rows()[sky].m_Source==cool);
    REQUIRE(doc.Undo());
    CHECK_FALSE(doc.IsDirty());
    CHECK(doc.GetCanonicalScene().GetValue()==original);
    REQUIRE(doc.Redo());
    CHECK(doc.GetCanonicalScene().GetValue()==edited);
    REQUIRE(doc.Save());
    REQUIRE(doc.Reopen());
    mix.Refresh(editor);
    CHECK(doc.GetCanonicalScene().GetValue()==edited);
    CHECK(mix.Rows()[point].m_Source==warm);
    REQUIRE(mix.Adjust(point,lamp.m_Source));
    REQUIRE(doc.SetProperty(mix.Rows()[point].m_Component,"Intensity",
        Ant::Reflection::PropertyValue::FromFloat(4.f)));
    CHECK_FALSE(mix.Preview(editor));
    CHECK_FALSE(mix.Apply(editor));
    mix.Refresh(editor);
    CHECK(mix.Rows()[point].m_Draft.m_Intensity==4.f);
    CHECK(mix.Changed()==0);
}

TEST_CASE("Plain shared values retain verified scene acquisitions through undo and clean reopen",
          "[Editor][Properties][History]")
{
    using namespace Ant::Reflection;
    Scratch temp;
    EditorContext editor;
    REQUIRE(editor.CreateProject(temp.root/"Cargo.antproject",false,GameTemplate::ThirdPerson));
    auto& doc=editor.GetDocument();
    const auto select=[&]{
        REQUIRE(editor.SelectActors(std::array{std::string("Cargo 1"),std::string("Cargo 2")}));
    };
    select();
    EditorInspectorModel model(editor.GetTypeRegistry());
    const auto snapshot=model.BuildSharedSnapshot(editor.GetWorld(),editor.GetSelection());
    const auto* mass=snapshot.FindPropertyRow("Components[RigidBodyComponent].MassKg");
    REQUIRE(mass);
    REQUIRE(mass->m_SelectionTargets.size()==2);
    const auto before=doc.GetCanonicalScene().GetValue();
    const auto original=doc.GetSelectedActorIds();
    const auto& assets=editor.GetAssetManager();
    const auto loaded=assets.GetLoadedCount();
    const auto revision=assets.GetMutationRevision();
    const auto edit=[&](float kg){
        return doc.SetCommonProperty(mass->m_SelectionTargets,"MassKg",PropertyValue::FromFloat(kg));
    };
    CHECK_FALSE(edit(-1.f));
    CHECK_FALSE(doc.IsDirty());
    CHECK(doc.GetCanonicalScene().GetValue()==before);
    REQUIRE(edit(33.f));
    CHECK(doc.IsDirty());
    CHECK(doc.GetLastEditTiming().m_ReusedDependencies);
    CHECK(assets.GetMutationRevision()==revision);
    CHECK(assets.GetLoadedCount()==loaded);
    const auto after=doc.GetCanonicalScene().GetValue();
    REQUIRE(after!=before);
    const auto verify=[&](float desired){
        const auto view=model.BuildSharedSnapshot(editor.GetWorld(),editor.GetSelection());
        const auto* row=view.FindPropertyRow("Components[RigidBodyComponent].MassKg");
        REQUIRE(row);
        CHECK_FALSE(row->m_bMixed);
        CHECK(row->m_Value.AsFloat()==desired);
    };
    verify(33.f);
    REQUIRE(doc.Undo());
    CHECK(doc.GetLastEditTiming().m_ReusedSavepoint);
    CHECK(doc.GetLastEditTiming().m_ReusedDependencies);
    CHECK(doc.GetSelectedActorIds()==original);
    CHECK(doc.GetCanonicalScene().GetValue()==before);
    REQUIRE(doc.Redo());
    CHECK(doc.GetCanonicalScene().GetValue()==after);
    verify(33.f);
    REQUIRE(doc.Undo());
    REQUIRE(doc.Reopen());
    CHECK(doc.GetLastEditTiming().m_ReusedDependencies);
    CHECK(doc.GetCanonicalScene().GetValue()==before);
    CHECK(assets.GetLoadedCount()==loaded);
    select();
    const auto scanVersion=editor.GetAssetRegistry().GetRevision();
    REQUIRE(editor.RescanProject().IsValid());
    REQUIRE(editor.GetAssetRegistry().GetRevision()!=scanVersion);
    REQUIRE(edit(44.f));
    CHECK_FALSE(doc.GetLastEditTiming().m_ReusedSavepoint);
    CHECK_FALSE(doc.GetLastEditTiming().m_ReusedDependencies);
    verify(44.f);
    REQUIRE(doc.Undo());
    CHECK(doc.GetCanonicalScene().GetValue()==before);
}

TEST_CASE("Batched layout preferences drain on project switch and never overwrite independent edits",
          "[Editor][Preferences][Async]")
{
    Scratch temp;
    const auto one=temp.root/"First/First.antproject",two=temp.root/"Second/Second.antproject";
    EditorContext context;
    REQUIRE(context.CreateProject(one));
    {
        EditorSceneDialogs view(context);
        view.SyncProjectTools();
        view.m_ContentView.tile=100;
        view.QueueProjectTools();
        view.m_ContentView.tile=140;
        view.QueueProjectTools();
        CHECK(view.SavingPreferences());
        // Exceed the debounce threshold, then enqueue a successor while the
        // first write may still be committing. No worker can read live state.
        std::this_thread::sleep_for(std::chrono::milliseconds(310));
        view.SyncProjectTools();
        view.m_ContentView.tile=175;
        view.QueueProjectTools();
        view.m_ContentView.tile=200;
        REQUIRE(context.CreateProject(two));
        view.SyncProjectTools();
        CHECK_FALSE(view.SavingPreferences());
        CHECK(view.m_ContentView.tile==126);
        view.m_ContentView.tile=96;
        view.QueueProjectTools();
    }
    EditorSceneDialogs current(context);
    current.SyncProjectTools();
    REQUIRE(current.m_PreferenceProblem.empty());
    CHECK(current.m_ContentView.tile==96);
    REQUIRE(context.OpenProject(one).IsValid());
    current.SyncProjectTools();
    REQUIRE(current.m_PreferenceProblem.empty());
    CHECK(current.m_ContentView.tile==175);
    EditorSceneDialogs second(context);
    second.SyncProjectTools();
    second.m_ContentView.tile=150;
    second.QueueProjectTools();
    current.m_ContentView.tile=155;
    current.SaveProjectTools();
    REQUIRE(current.m_PreferenceProblem.empty());
    second.FlushProjectTools();
    CHECK_FALSE(second.m_PreferenceProblem.empty());
    EditorSceneDialogs finalState(context);
    finalState.SyncProjectTools();
    CHECK(finalState.m_ContentView.tile==155);
}

TEST_CASE("Startup owns the pending level until a launcher request completes", "[Editor][Projects]")
{
    Scratch temp;
    EditorContext target;
    EditorProjectLoad task;
    const auto path=temp.root/"Load.antproject";
    CHECK_FALSE(task.Begin(target,{}));
    REQUIRE(task.Begin(target,{path,true,GameTemplate::ThirdPerson}));
    CHECK(task.Active());
    CHECK_FALSE(task.Cancel());
    CHECK_FALSE(task.Begin(target,{path}));
    CHECK(task.Progress().project==path);
    REQUIRE(task.Finish());
    const auto created=task.Progress();
    CHECK(created.phase==EditorProjectLoad::Phase::Ready);
    CHECK(created.scanned>=40);
    CHECK(created.loaded>=20);
    CHECK_FALSE(task.Active());
    CHECK_FALSE(task.Finish());
    const auto before=target.GetDocument().GetCanonicalScene();
    REQUIRE(before);
    REQUIRE(task.Begin(target,{path}));
    REQUIRE(task.Cancel());
    CHECK_FALSE(task.Finish());
    CHECK(task.Cancelled());
    REQUIRE(task.Begin(target,{temp.root/"missing.antproject"}));
    CHECK_FALSE(task.Finish());
    CHECK_FALSE(task.Cancelled());
    REQUIRE(task.Begin(target,{path}));
    REQUIRE(task.Finish());
    const auto complete=task.Progress();
    CHECK(complete.phase==EditorProjectLoad::Phase::Ready);
    CHECK(complete.loaded==created.loaded);
    CHECK(complete.scanned==created.scanned);
    REQUIRE(target.GetDocument().GetCanonicalScene().GetValue()==before.GetValue());
    REQUIRE(target.SelectActors(std::array{std::string("Camera")}));
    REQUIRE(WriteSelectionAxis(target,2,.25,true));
    CHECK_FALSE(task.Begin(target,{path}));
    CHECK(target.GetDocument().IsDirty());
    REQUIRE(target.GetDocument().Undo());
    CHECK_FALSE(target.GetDocument().IsDirty());
}

TEST_CASE("Texture probes respect pitch, HDR values and bounded histogram sampling","[Editor][Textures]")
{
    using namespace Ant::Asset;
    TextureMip padded{2,2,12,{255,0,0,255, 0,255,0,127, 55,55,55,55,
                            0,0,255,0, 128,64,32,1, 55,55,55,55}};
    const auto first=ReadPixel(padded,4,0,1);
    CHECK(first.values[2]==1.f);
    CHECK(first.values[3]==0.f);
    const auto last=ReadPixel(padded,4,1,1);
    CHECK(last.values[0]==Catch::Approx(128.f/255.f));
    CHECK(last.values[3]==Catch::Approx(1.f/255.f));
    CHECK(ReadPixel(padded,4,2,1).values[0]==0.f);
    PixelDistribution chart;
    chart.Measure(padded,4);
    CHECK(chart.samples==4);
    CHECK(chart.histogram[0].back()==1);
    CHECK(chart.histogram[0].front()==2);
    CHECK(chart.low[3]==0.f);
    const TextureMip hdr{1,1,8,{0,0xc0,0,0x44,0,0x38,0,0x3c}};
    chart.Measure(hdr,8);
    CHECK(chart.samples==1);
    CHECK(chart.high[0]==-2.f);
    CHECK(chart.low[1]==4.f);
    CHECK(chart.high[2]==.5f);
    CHECK(chart.histogram[3].back()==1);
    chart.Measure({1024,512,4096,std::vector<std::uint8_t>(1024u*512u*4u,255)},4);
    CHECK(chart.samples==65536);
    CHECK(chart.histogram[2].back()==chart.samples);
}

TEST_CASE("Transform arithmetic handles explicit units and bounds malformed input","[Editor][Details]")
{
    const auto result=[](int axis,const char* value,double expected){
        CAPTURE(axis,value);
        const auto expression=ParseAxisFormula(axis,value);
        REQUIRE(expression);
        CHECK(std::abs(expression.GetValue().Evaluate(2.)-expected)<1e-8);
    };
    result(0,"2 m + 35cm",2.35);
    result(2,"+= (2+1) * 25mm",2.075);
    result(1,"-= .2m / 2",1.9);
    result(0,"2m/50cm",4.);
    result(2,"*=.5",1.);
    result(3,"pi rad / 2",90.);
    result(3,"(pi/2) rad",90.);
    result(4,"-45deg * 2",-90.);
    result(5,"-1e+2",-100.);
    result(6,"*= (50% + 25%)",1.5);
    result(7,"1.25x",1.25);
    result(8,"/= 2+2",.5);
    for(const auto* bad:{"","(1 + 2","1 2","6deg","7q","1e999","nan","inf","1/0","/=0",
            "*=2cm","2m*1m","1e305 * 1e70","1/5m","1+","pi()","1;exit()","((((((((((((1))))))))))))"})
    {
        CAPTURE(bad);
        CHECK_FALSE(ParseAxisFormula(0,bad));
    }
    CHECK_FALSE(ParseAxisFormula(4,"3 cm"));
    CHECK_FALSE(ParseAxisFormula(7,"15deg"));
    CHECK_FALSE(ParseAxisFormula(9,"2"));
    CHECK_FALSE(ParseAxisFormula(-1,"2"));
    CHECK_FALSE(ParseAxisFormula(2,std::string(161,'0')));
}

TEST_CASE("Shortcut editing protects built-ins and restores the entire map atomically","[Editor][Keymap]")
{
    EditorBindings keys;
    CHECK(keys.Label(EditorAction::Play)==std::string("F5"));
    for(const auto* invalid:{"","Ctrl+S","Ctrl+Z","Ctrl+Shift+S","Q","F9","Ctrl+F8","Crtl+X","F17","Ctrl++A"})
        CHECK_FALSE(keys.Rebind(EditorAction::Commands,invalid));
    CHECK_FALSE(keys.Rebind(EditorAction::Commands,"F5"));
    REQUIRE(keys.Rebind(EditorAction::Commands,"Ctrl+Shift+M"));
    CHECK(keys.Customized(EditorAction::Commands));
    CHECK(keys.Hint(EditorAction::Commands,"Find")=="Find   Ctrl+Shift+M");
    std::array<std::string,EditorBindings::Count> copy;
    for(std::size_t i=0;i<copy.size();++i) copy[i]=EditorBindings::Commands[i].shortcut;
    copy.back()=copy.front();
    CHECK_FALSE(keys.Restore(copy));
    CHECK(keys.Customized(EditorAction::Commands));
    copy.back()=EditorBindings::Commands.back().shortcut;
    std::swap(copy.front(),copy[static_cast<std::size_t>(EditorAction::Simulate)]);
    REQUIRE(keys.Restore(copy));
    CHECK(keys.Label(EditorAction::Commands)==std::string("Alt+S"));
}

TEST_CASE("Editor preferences belong to one workspace and reject stale writes","[Editor][Preferences]")
{
    Scratch temp;
    const auto path=temp.root/"Style.antproject";
    EditorContext context;
    REQUIRE(context.CreateProject(path));
    EditorSceneDialogs options(context);
    options.SyncProjectTools();
    REQUIRE(options.m_PreferenceProblem.empty());
    const EditorAppearance appearance{1,2,125,false,true,true};
    const EditorNavigation navigation{145,true,false,false,90};
    context.m_Appearance=appearance;
    context.m_Navigation=navigation;
    options.m_ContentView={158,3,false,false,true};
    REQUIRE(options.m_Bindings.Rebind(EditorAction::Drawer,"Ctrl+Shift+M"));
    options.SaveProjectTools();
    REQUIRE(options.m_PreferenceProblem.empty());
    const auto data=temp.root/"Saved/Editor/AntEditorTools.json";
    REQUIRE(std::filesystem::is_regular_file(data));
    {
        EditorSceneDialogs readback(context);
        readback.SyncProjectTools();
        REQUIRE(readback.m_PreferenceProblem.empty());
        CHECK(context.m_Appearance==appearance);
        CHECK(context.m_Navigation==navigation);
        CHECK(readback.m_ContentView==options.m_ContentView);
        CHECK(context.m_Performance.m_FrameLimit==90);
        CHECK(readback.m_Bindings.Label(EditorAction::Drawer)==std::string("Ctrl+Shift+M"));
        context.m_Appearance.accent=3;
        readback.SaveProjectTools();
        CHECK(readback.m_PreferenceProblem.empty());
    }
    context.m_Appearance.accent=4;
    options.SaveProjectTools();
    CHECK_FALSE(options.m_PreferenceProblem.empty());
    EditorSceneDialogs newest(context);
    newest.SyncProjectTools();
    CHECK(context.m_Appearance.accent==3);
    CHECK_FALSE(context.GetDocument().IsDirty());

    {std::ofstream out(data);out<<R"({"Version":1,"Interface":{"Theme":0,"Accent":1,"Scale":37}})";}
    const auto previous=std::filesystem::file_size(data);
    EditorSceneDialogs malformed(context);
    malformed.SyncProjectTools();
    CHECK_FALSE(malformed.m_PreferenceProblem.empty());
    CHECK(context.m_Appearance==EditorAppearance{});
    malformed.SaveProjectTools();
    CHECK(std::filesystem::file_size(data)==previous);
}

#if defined(_WIN32)
#include "D3D12ImGuiDisplay.h"
TEST_CASE("Display scaling honors client coordinates and deferred ImGui events","[Editor][Scale]")
{
    using namespace Ant::D3D12::ImGuiDisplay;
    CHECK(Fit(1.50f,{1920,1080})==1.50f);
    CHECK(Fit(1.50f,{960,540})==1.10f);
    CHECK(Fit(2.f,{800,480})==1.f);
    CHECK(Fit(.5f,{1920,1080})==.85f);
    struct Session
    {
        ImGuiContext* previous=ImGui::GetCurrentContext();
        ImGuiContext* context=ImGui::CreateContext();
        Session(){ImGui::SetCurrentContext(context);}
        ~Session(){ImGui::DestroyContext(context);ImGui::SetCurrentContext(previous);}
    } session;
    auto& io=ImGui::GetIO();
    io.IniFilename=io.LogFilename=nullptr;
    io.ConfigInputTrickleEventQueue=true;
    REQUIRE(io.Fonts->Build());
    int clicks=0;
    const auto frame=[&](float scale){
        io.DisplaySize={1280*scale,720*scale};
        io.DisplayFramebufferScale={scale,scale};
        Ant::D3D12::ImGuiDisplay::NewFrame();
        ImGui::SetNextWindowPos({0,0});
        ImGui::SetNextWindowSize({1280,720});
        ImGui::Begin("Logical control",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoMove);
        ImGui::SetCursorPos({300,240});
        if(ImGui::Button("Apply",{72,34})) ++clicks;
        ImGui::End();
        ImGui::Render();
        REQUIRE(ImGui::GetDrawData()->DisplaySize.x==1280);
        CHECK(ImGui::GetDrawData()->FramebufferScale.x==scale);
    };
    for(float s:{1.f,1.25f,1.5f,2.f})
    {
        frame(s);
        io.AddMousePosEvent(340*s,260*s);
        frame(s);
        CHECK(io.MousePos.x==340.f);
        CHECK(io.MousePos.y==260.f);
        {
            NativePointer physical;
            CHECK(io.MousePos.x==340*s);
        }
        CHECK(io.MousePos.x==340.f);
        const int before=clicks;
        io.AddMouseButtonEvent(0,true);
        io.AddMouseButtonEvent(0,false);
        io.AddMousePosEvent(500*s,300*s);
        for(int n=0;n<5;++n) frame(s);
        CHECK(clicks==before+1);
        CHECK(io.MousePos.x==500);
        CHECK(io.MousePos.y==300);
        io.AddMousePosEvent(-FLT_MAX,-FLT_MAX);
        frame(s);
        CHECK_FALSE(ImGui::IsMousePosValid());
    }
}
#endif
