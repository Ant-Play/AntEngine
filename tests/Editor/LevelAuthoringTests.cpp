#include "EditorContext.h"
#include "EditorSceneDialogs.h"
#include "EditorPlacement.h"
#include "EditorAxisFormula.h"
#include "EditorCameraPilot.h"
#include "ProjectRenderSettings.h"
#include "EditorInspectorModel.h"
#include "EditorAssetViewer.h"
#include "EditorContentQuery.h"
#include "AssetSerializer.h"
#include "StaticMeshAsset.h"
#include "MaterialAsset.h"
#include "TextureAsset.h"
#include "RigidBodyComponent.h"
#include "EditorSceneDocument.h"
#include "Actor.h"
#include "StaticMeshComponent.h"
#include "BoxColliderComponent.h"

#include <catch_amalgamated.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <set>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace
{
    using namespace Ant::Editor;
    using namespace Ant::Math;
    using namespace Ant::Scene;
    namespace fs=std::filesystem;
    struct LevelFixture
    {
        fs::path path=fs::temp_directory_path()/("AE-Level-"+Ant::Guid::NewGuid().ToString());
        bool retain=false;
        explicit LevelFixture(bool keepProof=true)
        {
            if(!keepProof) return;
#if defined(_WIN32)
            wchar_t directory[2048]{};
            const auto count=GetEnvironmentVariableW(L"ANT_EDITOR_LEVEL_PROOF",directory,2048);
            if(count>0 && count<2048) {path=directory;retain=true;}
#endif
        }
        ~LevelFixture()
        {
            if(!retain)
            {
                std::error_code ec;
                fs::remove_all(path,ec);
            }
        }
    };
    void Ok(Ant::Status status)
    {
        INFO(status.GetError());
        REQUIRE(status);
    }
}

TEST_CASE("Lighting presets separate preview, project quality and startup, and reject concurrent changes",
          "[Editor][LevelWorkflow][Lighting]")
{
    using namespace Ant::Render;
    LevelFixture fixture(false);
    EditorContext editor;
    Ok(editor.CreateProject(fixture.path/"Mixer.antproject"));
    auto& preview=editor.GetLightingPreview();
    const auto file=fixture.path/ProjectRenderConfig;
    const auto read=[&]{
        const auto bytes=Ant::Asset::ReadAssetSourceFile(file);
        REQUIRE(bytes);
        return bytes.GetValue();
    };
    const auto original=read();
    const auto project=preview.LoadProject(fixture.path);
    CHECK(project.m_ActivePreset=="Scene");
    REQUIRE(preview.SelectPreset("Dusk"));
    CHECK_FALSE(preview.SelectPreset("Nonexistent"));
    REQUIRE(preview.m_Lighting.m_Daylight);
    const auto before=preview.m_Lighting.m_Daylight->m_ToSun;
    preview.m_Lighting.m_Daylight->m_ToSun=Vector3(1,1,2).Normalized();
    preview.m_Lighting.m_Daylight->m_EnvironmentYawDegrees=123;
    preview.m_Lighting.m_ExposureEV=-1.25f;
    preview.m_Lighting.m_bEnableDiffuseGI=false;
    preview.m_Lighting.m_CameraBloom=.12f;
    CHECK_FALSE(preview.SavePreset("Dusk",false,false,false));
    CHECK_FALSE(preview.SavePreset(" Name ",false,false,false));
    CHECK(read()==original);
    Ok(preview.SavePreset("North light",false,false,false));
    const auto saved=ReadProjectRenderSettings(fixture.path);
    CHECK(saved.m_ActivePreset=="Scene");
    CHECK(saved.m_Presets.at("Dusk").m_ToSun.IsNearlyEqual(before,1.e-6));
    CHECK(saved.m_Presets.at("North light").m_ToSun.IsNearlyEqual(Vector3(1,1,2).Normalized(),1.e-6));
    CHECK(saved.m_Presets.at("North light").m_EnvironmentYawDegrees==123);
    CHECK(saved.m_Presets.at("North light").m_ExposureEV==-1.25f);
    CHECK(saved.m_Lighting.m_bEnableDiffuseGI);
    CHECK(saved.m_Lighting.m_CameraBloom==project.m_Lighting.m_CameraBloom);
    CHECK_FALSE(preview.m_Lighting.m_bEnableDiffuseGI);
    preview.Restore();
    CHECK(preview.m_Preset==project.m_ActivePreset);
    CHECK(preview.m_Lighting.m_bEnableDiffuseGI);
    CHECK(preview.m_Lighting.m_Daylight->m_bUseSceneLights);

    REQUIRE(preview.SelectPreset("North light"));
    preview.m_Lighting.m_Daylight->m_bUseSceneLights=true;
    preview.m_Lighting.m_Daylight->m_LocalLightScale=1.35f;
    preview.m_Lighting.m_bEnableDiffuseGI=false;
    preview.m_Lighting.m_CameraBloom=.12f;
    Ok(preview.SavePreset("North light",true,true,true));
    EditorLightingPreview reopened;
    const auto finalSettings=reopened.LoadProject(fixture.path);
    CHECK(finalSettings.m_Virtual.m_bEnableVirtualTexture==project.m_Virtual.m_bEnableVirtualTexture);
    CHECK(reopened.m_Preset=="North light");
    CHECK(reopened.m_Lighting.m_Daylight->m_bUseSceneLights);
    CHECK(reopened.m_Lighting.m_Daylight->m_LocalLightScale==1.35f);
    CHECK(reopened.m_Lighting.m_ExposureEV==-1.25f);
    CHECK_FALSE(reopened.m_Lighting.m_bEnableDiffuseGI);
    CHECK(reopened.m_Lighting.m_CameraBloom==.12f);
    const auto beforeFailure=read();
    preview.m_Lighting.m_CameraBloom=1.f;
    CHECK_FALSE(preview.SavePreset("Invalid quality",false,false,true));
    CHECK(read()==beforeFailure);
    Ok(reopened.SavePreset("Concurrent",false,false,false));
    const auto external=read();
    CHECK_FALSE(preview.SavePreset("Stale",false,false,false));
    CHECK(read()==external);
    CHECK_FALSE(preview.m_Catalog.contains("Stale"));
}

TEST_CASE("Lighting can create a missing rendering file without imposing a new default",
          "[Editor][LevelWorkflow][Lighting]")
{
    LevelFixture fixture(false);
    EditorLightingPreview preview;
    CHECK_FALSE(preview.CanSave());
    CHECK_FALSE(preview.SavePreset("Initial",false,false,false));
    (void)preview.LoadProject(fixture.path);
    preview.m_Lighting.m_ExposureEV=1.7f;
    Ok(preview.SavePreset("Initial",false,false,false));
    const auto project=Ant::Render::ReadProjectRenderSettings(fixture.path);
    CHECK(project.m_ActivePreset.empty());
    CHECK(project.m_Presets.at("Initial").m_bUseSceneLights);
    CHECK(project.m_Presets.at("Initial").m_ExposureEV==1.7f);
    preview.Restore();
    CHECK(preview.m_Lighting.m_ExposureEV==0.f);
}

TEST_CASE("The project startup level is an explicit, conflict-checked choice independent of Save As",
          "[Editor][LevelWorkflow][Project]")
{
    LevelFixture fixture(false);
    const auto project=fixture.path/"Changes.antproject";
    EditorContext editor;
    Ok(editor.CreateProject(project,false,GameTemplate::Blank));
    const auto read=[](const fs::path& file) {
        const auto data=Ant::Asset::ReadAssetSourceFile(file);
        REQUIRE(data);
        return data.GetValue();
    };
    const auto initial=read(project);
    const auto& settings=editor.GetProjectContext().GetDescriptor();
    auto& doc=editor.GetDocument();
    const auto originalPath=doc.GetPath();
    const auto second=originalPath.parent_path()/"Second.antscene";
    const auto third=originalPath.parent_path()/"Third.antscene";
    const auto original=read(originalPath);
    Ok(doc.SaveAs(second));
    CHECK(read(project)==initial);
    Ok(doc.CreateActor("Pending"));
    CHECK_FALSE(editor.UseCurrentLevelAtStartup());
    CHECK(read(project)==initial);
    Ok(doc.Undo());
    REQUIRE_FALSE(doc.IsDirty());
    const auto level=read(second);
    Ok(editor.UseCurrentLevelAtStartup());
    CHECK(settings.m_StartupScene.GetAssetPath().ToString()=="asset://Game/Scenes/Second.antscene");
    CHECK(read(originalPath)==original);
    CHECK(read(second)==level);
    CHECK_FALSE(doc.IsDirty());
    EditorContext reopened;
    REQUIRE(reopened.OpenProject(project).IsValid());
    Ok(reopened.GetDocument().OpenStartup());
    CHECK(reopened.GetDocument().GetSceneId()==doc.GetSceneId());
    CHECK(reopened.GetDocument().GetPath()==second);
    CHECK(reopened.GetProjectContext().GetProjectName()=="Changes");
    CHECK(reopened.GetProjectContext().GetContentRoots().size()==1);

    Ok(doc.SaveAs(third));
    const auto current=read(project);
    {std::ofstream output(third,std::ios::binary|std::ios::app); output<<" ";}
    CHECK_FALSE(editor.UseCurrentLevelAtStartup());
    CHECK(read(project)==current);
    Ok(doc.Reopen());
    Ok(editor.UseCurrentLevelAtStartup());
    const auto external=read(project);
    CHECK(external!=current);
    CHECK_FALSE(reopened.UseCurrentLevelAtStartup());
    CHECK(read(project)==external);
    CHECK(reopened.GetProjectContext().GetDescriptor().m_StartupScene.GetAssetPath().ToString()==
          "asset://Game/Scenes/Second.antscene");
}

TEST_CASE("Selection by shared mesh and bounds-aware alignment respect locks, widths and undo",
          "[Editor][LevelWorkflow][Alignment]")
{
    LevelFixture fixture(false);
    EditorContext context;
    Ok(context.CreateProject(fixture.path/"Arrange.antproject"));
    auto& doc=context.GetDocument();
    auto& world=context.GetWorld();
    const auto place=[&](double x,double width){
        const auto cube=MakePlacement(context,"Cube");
        REQUIRE(cube);
        Ok(cube.GetValue().Commit(context,cube.GetValue().Pose({x,2,1},Vector3::UpVector(),0,false,0)));
        const auto id=doc.GetSelectedActorId();
        Ok(doc.SetTransform(id,Transform({x,2,1},Quaternion::Identity(),{width,1,1})));
        return id;
    };
    const auto at=[&](SceneObjectId id){
        const auto* actor=world.GetSceneObjectRegistry().ResolveActor(id).m_Actor;
        REQUIRE(actor);
        return ActorBounds(context,actor->GetHandle());
    };
    const auto a=place(0,1),b=place(3,2),c=place(10,3);
    auto& view=context.SceneView();
    view.m_Locked.insert(a);
    Ok(SelectEditableActors(context,SelectionRule::SameMesh));
    CHECK(doc.GetSelectedActorIds()==std::vector<SceneObjectId>{b,c});
    view.m_Locked.clear();
    Ok(SelectEditableActors(context,SelectionRule::SameMesh));
    CHECK(doc.GetSelectedActorIds().size()==3);
    CHECK(doc.GetSelectedActorId()==c);
    const auto count=doc.History().size();
    Ok(ArrangeSelection(context,0,ArrangeRule::EvenGaps));
    const auto left=at(a),middle=at(b),right=at(c);
    const auto gap1=middle.centre.X()-middle.extent.X()-(left.centre.X()+left.extent.X());
    const auto gap2=right.centre.X()-right.extent.X()-(middle.centre.X()+middle.extent.X());
    CHECK(std::abs(left.centre.X())<1.e-6);
    CHECK(std::abs(right.centre.X()-10)<1.e-6);
    CHECK(std::abs(gap2-gap1)<1.e-6);
    CHECK(std::abs(middle.centre.X()-4.5)<1.e-6);
    CHECK(doc.History().size()==count+1);
    Ok(doc.Undo());
    CHECK(std::abs(at(b).centre.X()-3)<1.e-6);
    Ok(ArrangeSelection(context,0,ArrangeRule::EvenCentres));
    CHECK(std::abs(at(b).centre.X()-5)<1.e-6);
    Ok(ArrangeSelection(context,0,ArrangeRule::Min));
    CHECK(std::abs(at(a).centre.X()-at(a).extent.X()-8.5)<1.e-6);
    CHECK(std::abs(at(c).centre.X()-10)<1.e-6);
    CHECK_FALSE(ArrangeSelection(context,0,ArrangeRule::EvenGaps));
    Ok(doc.Undo());
    CHECK(std::abs(at(b).centre.X()-5)<1.e-6);
    view.m_Locked.insert(c);
    CHECK_FALSE(ArrangeSelection(context,1,ArrangeRule::Centre));
    view.m_Hidden.insert(b);
    Ok(SelectEditableActors(context,SelectionRule::All));
    CHECK(doc.GetSelectedActorIds().size()==4);
    Ok(SelectEditableActors(context,SelectionRule::Invert));
    CHECK(doc.GetSelectedActorIds().empty());
}

TEST_CASE("Paste publishes a complete actor group and preserves existing components and bindings",
          "[Editor][LevelWorkflow][Clipboard][Append]")
{
    LevelFixture fixture(false);
    EditorContext context;
    Ok(context.CreateProject(fixture.path/"Append.antproject",false,GameTemplate::ThirdPerson));
    auto& document=context.GetDocument();
    auto& world=context.GetWorld();
    Ok(context.SelectActors(std::array{std::string("Cargo 1"),std::string("Cargo 2")}));
    const auto selected=document.GetSelectedActorIds();
    REQUIRE(selected.size()==2);
    const auto id=selected.front();
    const auto actor=[&] {return world.GetSceneObjectRegistry().ResolveActor(id).m_Actor;};
    auto* original=actor();
    REQUIRE(original);
    const auto handle=original->GetHandle();
    const auto* mesh=dynamic_cast<const StaticMeshComponent*>(original->GetRootComponent());
    REQUIRE(mesh);
    const auto binding=mesh->GetLoadedStaticMeshHandle();
    REQUIRE(binding.IsValid());
    const auto count=world.GetActorCount();
    const auto dependencies=context.GetAssetManager().GetLoadedCount();
    auto stable=[&]{
        REQUIRE(actor()==original);
        REQUIRE(actor()->GetHandle()==handle);
        REQUIRE(actor()->GetRootComponent()==mesh);
        CHECK(mesh->GetLoadedStaticMeshHandle()==binding);
        CHECK(context.GetAssetManager().GetLoadedCount()==dependencies);
    };
    const auto before=document.GetCanonicalScene();
    REQUIRE(before);
    Ok(document.CopySelection());
    const auto revision=world.GetMutationRevision();
    const auto bytes=document.GetHistoryBytes();
    {
        auto pending=world.BeginMutationBatch();
        REQUIRE(pending);
        CHECK_FALSE(document.PasteActors());
        CHECK_FALSE(document.IsDirty());
        CHECK(world.GetMutationRevision()==revision);
        CHECK(document.GetHistoryBytes()==bytes);
        CHECK(world.GetActorCount()==count);
        CHECK(document.GetSelectedActorIds()==selected);
    }
    stable();
    Ok(document.PasteActors());
    REQUIRE(world.GetActorCount()==count+2);
    stable();
    const auto copies=document.GetSelectedActorIds();
    REQUIRE(copies.size()==2);
    CHECK(copies!=selected);
    for(auto copy:copies)
    {
        const auto* placed=world.GetSceneObjectRegistry().ResolveActor(copy).m_Actor;
        REQUIRE(placed);
        const auto* root=dynamic_cast<const StaticMeshComponent*>(placed->GetRootComponent());
        REQUIRE(root);
        CHECK(root->GetLoadedStaticMeshHandle().IsValid());
        CHECK_FALSE(root->GetMaterialReference().IsValid());
    }
    const auto after=document.GetCanonicalScene();
    REQUIRE(after);
    Ok(document.Undo());
    stable();
    CHECK(document.GetCanonicalScene().GetValue()==before.GetValue());
    CHECK(document.GetSelectedActorIds()==selected);
    CHECK_FALSE(document.IsDirty());
    Ok(document.Redo());
    stable();
    CHECK(document.GetSelectedActorIds()==copies);
    CHECK(document.GetCanonicalScene().GetValue()==after.GetValue());
    Ok(document.Save());
    Ok(document.Undo());
    CHECK(document.IsDirty());
    Ok(document.Redo());
    CHECK_FALSE(document.IsDirty());
    Ok(document.Reopen());
    CHECK(world.GetActorCount()==count+2);
    CHECK(document.GetCanonicalScene().GetValue()==after.GetValue());
}

TEST_CASE("The actor clipboard snapshots a spatial group and remaps it into another level",
          "[Editor][LevelWorkflow][Clipboard]")
{
    LevelFixture fixture(false);
    EditorContext editor;
    Ok(editor.CreateProject(fixture.path/"Set.antproject"));
    auto& doc=editor.GetDocument();
    auto& world=editor.GetWorld();
    const auto original=doc.GetPath();
    Ok(doc.SaveAs(original.parent_path()/"New.antscene"));
    const auto destination=doc.GetSceneId();
    Ok(doc.CreateFolder("Art",0x112233));
    Ok(doc.OpenTab(original));
    const auto get=[&](SceneObjectId id){
        auto* actor=world.GetSceneObjectRegistry().ResolveActor(id).m_Actor;
        REQUIRE(actor!=nullptr);
        return actor;
    };
    const auto add=[&](double x){
        auto item=MakePlacement(editor,"Cube");
        REQUIRE(item);
        Ok(item.GetValue().Commit(editor,item.GetValue().Pose({x,1,0},Vector3::UpVector(),0,false,0)));
        return doc.GetSelectedActorId();
    };
    const auto a=add(-2),b=add(2);
    const double z=get(a)->GetActorLocation().Z();
    Ok(doc.CreateFolder("Art",0x66bbdd));
    Ok(doc.CreateFolder("Art/Props",0x00ffff));
    Ok(doc.CreateFolder("Unrelated"));
    Ok(doc.MoveToFolder(std::array{a,b},"Art/Props"));
    editor.GetSelection().SetSelectedActors(get(b)->GetHandle(),{get(a)->GetHandle()});
    Ok(doc.Save());
    REQUIRE(doc.GetSelectedActorIds()==std::vector<SceneObjectId>{a,b});
    REQUIRE_FALSE(doc.ClipboardCount());
    CHECK_FALSE(doc.PasteActors());
    Ok(doc.CopySelection());
    CHECK_FALSE(doc.IsDirty());
    CHECK(doc.ClipboardCount()==2);
    editor.SceneView().m_Locked.insert(a);
    CHECK_FALSE(doc.CopySelection(true));
    CHECK(doc.ClipboardCount()==2);
    editor.SceneView().m_Locked.clear();
    Ok(doc.RenameActor(a,"Changed after copy"));
    Ok(doc.SwitchTab(destination));
    const auto before=world.GetActorCount();
    Ok(doc.PasteActors(Vector3(9,3,2)));
    REQUIRE(world.GetActorCount()==before+2);
    const auto selection=doc.GetSelectedActorIds();
    REQUIRE(selection.size()==2);
    CHECK(selection[0]!=a);
    CHECK(selection[1]!=b);
    CHECK(get(selection[0])->GetDebugLabel()!="Changed after copy");
    CHECK(std::abs(get(selection[0])->GetActorLocation().X()-7)<1.e-5);
    CHECK(std::abs(get(selection[1])->GetActorLocation().X()-11)<1.e-5);
    CHECK(std::abs(get(selection[1])->GetActorLocation().Y()-3)<1.e-5);
    CHECK(std::abs(get(selection[0])->GetActorLocation().Z()-2-z)<1.e-5);
    CHECK(doc.GetActorFolders().size()==2);
    const auto folders=doc.GetFolders();
    REQUIRE(folders.size()==2);
    CHECK(folders[0].m_Color==0x112233);
    CHECK(folders[1].m_Color==0x00ffff);
    Ok(doc.Undo());
    CHECK(world.GetActorCount()==before);
    CHECK(doc.GetFolders().size()==1);
    Ok(doc.Redo());
    CHECK(world.GetActorCount()==before+2);
    Ok(doc.PasteActors());
    const auto pasted=doc.GetSelectedActorIds();
    REQUIRE(pasted.size()==2);
    CHECK(pasted[0]!=selection[0]);
    CHECK(std::abs(get(pasted[1])->GetActorLocation().X()-2)<1.e-6);
    Ok(doc.CopySelection(true));
    CHECK(world.GetActorCount()==before+2);
    Ok(doc.PasteActors());
    CHECK(world.GetActorCount()==before+4);
    Ok(doc.SaveNamedTabs());
    REQUIRE(doc.GetSelectedActorIds().size()==2);
    const auto oldSelection=doc.GetSelectedActorIds();
    Ok(doc.SaveAs(original.parent_path()/"Fork.antscene"));
    const auto newSelection=doc.GetSelectedActorIds();
    REQUIRE(newSelection.size()==2);
    CHECK(newSelection[0]!=oldSelection[0]);
    CHECK(newSelection[1]!=oldSelection[1]);
    Ok(doc.Reopen());
    CHECK(world.GetActorCount()==before+4);
    REQUIRE(editor.OpenProject(fixture.path/"Set.antproject").IsValid());
    CHECK(doc.ClipboardCount()==0);
}

TEST_CASE("A blank level can be built, grouped, aligned, saved, reopened and played","[Editor][LevelWorkflow]")
{
    LevelFixture fixture;
    REQUIRE_FALSE(fs::exists(fixture.path));
    const auto project=fixture.path/"Courtyard.antproject";
    EditorContext context;
    Ok(context.CreateProject(project));
    auto& doc=context.GetDocument();
    auto& world=context.GetWorld();
    auto lookup=[&](SceneObjectId id){
        const auto resolved=world.GetSceneObjectRegistry().ResolveActor(id);
        REQUIRE(resolved.IsResolved());
        return resolved.m_Actor;
    };
    auto place=[&](std::string name,Vector3 point,double yaw=0.) {
        auto placement=MakePlacement(context,name);
        INFO(name);
        REQUIRE(placement);
        const auto pose=placement.GetValue().Pose(point,Vector3::UpVector(),.05,false,yaw);
        Ok(placement.GetValue().Commit(context,pose));
        const auto id=doc.GetSelectedActorId();
        REQUIRE(id.IsValid());
        return id;
    };
    auto group=[&](const std::vector<SceneObjectId>& ids){
        std::vector<ActorHandle> extra;
        for(std::size_t k=0;k+1<ids.size();++k) extra.push_back(lookup(ids[k])->GetHandle());
        context.GetSelection().SetSelectedActors(lookup(ids.back())->GetHandle(),std::move(extra));
    };
    auto color=[&](SceneObjectId actor,LinearColor tint){
        std::vector<SceneObjectId> targets;
        lookup(actor)->ForEachComponent([&](const ActorComponent& item){
            if(dynamic_cast<const StaticMeshComponent*>(&item)) targets.push_back(item.GetSceneObjectId());
        });
        for(auto id:targets)
            Ok(doc.SetProperty(id,"MaterialBaseColor",Ant::Reflection::PropertyValue::FromLinearColor(tint)));
    };
    const auto ground=place("Floor",{1,0,-.2});
    Ok(doc.SetTransform(ground,Transform({1,0,-.1},Quaternion::Identity(),{2,2,1})));
    color(ground,{.29f,.34f,.41f,1});
    REQUIRE(lookup(ground)->GetComponent<BoxColliderComponent>());
    const auto top=PickEditorSurface(context,Ray({0,0,4},{0,0,-1}),100.);
    CHECK(top.m_Actor==lookup(ground)->GetHandle());
    CHECK(std::abs(top.m_Point.Z())<1.e-5);
    const auto arch=place("Arch",{3.8,0,.0});
    REQUIRE(lookup(arch)->GetComponentCount()>=7);
    Ok(doc.Undo());
    CHECK(world.GetActorCount()==4);
    Ok(doc.Redo());
    color(arch,{.9f,.225f,.045f,1});
    const auto left=place("Stairs",{1.15,-2.32,0});
    auto right=place("Ramp",{1.7,2.43,0});
    color(left,{.58f,.62f,.66f,1});
    color(right,{.12f,.27f,.44f,1});
    const auto one=place("Cube",{-1,-1.12,.0},15);
    const auto two=place("Cube",{0,-1.12,.0},-10);
    color(one,{.96f,.39f,.06f,1});
    color(two,{.10f,.25f,.43f,1});
    const std::vector<SceneObjectId> pair{one,two};
    REQUIRE(context.SelectActors(std::array{one.ToString(),two.ToString()}));
    CHECK(doc.GetSelectedActorIds().size()==2);
    CHECK(doc.GetSelectedActorId()==two);
    CHECK_FALSE(context.SelectActors(std::array{std::string("Arch"),std::string("does-not-exist")}));
    CHECK_FALSE(context.SelectActors(std::array{std::string("Cube")}));
    CHECK(doc.GetSelectedActorId()==two);
    REQUIRE(context.SelectActors(std::array{std::string("Arch")}));
    CHECK(doc.GetSelectedActorId()==arch);
    group(pair);
    REQUIRE(doc.GetSelectedActorIds().size()==2);
    auto summary=ReadSelectionAxes(context);
    CHECK(summary.mixed[0]);
    CHECK_FALSE(summary.mixed[2]);
    REQUIRE(SelectionBounds(context).extent.X()>.9);
    const auto initialRevision=context.GetWorld().GetMutationRevision();
    const auto initialHistory=doc.GetHistoryBytes();
    Ok(PreviewSelectionAxis(context,0,.5,true));
    CHECK(context.GetTransformPreview().size()==2);
    CHECK(std::abs(lookup(one)->GetActorLocation().X()+1)<.001);
    CHECK(context.GetWorld().GetMutationRevision()==initialRevision);
    CHECK(doc.GetHistoryBytes()==initialHistory);
    context.SetTransformPreview({});
    const auto offset=ParseAxisFormula(0,"+= 45 cm + 50mm");
    REQUIRE(offset);
    Ok(ApplyAxisFormula(context,0,offset.GetValue(),false,true));
    CHECK(context.GetTransformPreview().size()==2);
    CHECK(context.GetWorld().GetMutationRevision()==initialRevision);
    CHECK(doc.GetHistoryBytes()==initialHistory);
    context.SetTransformPreview({});
    Ok(ApplyAxisFormula(context,0,offset.GetValue(),false,false));
    CHECK(std::abs(lookup(one)->GetActorLocation().X()+.5)<.001);
    CHECK(std::abs(lookup(two)->GetActorLocation().X()-.5)<.001);
    const auto stretch=ParseAxisFormula(0,"*=3/2");
    REQUIRE(stretch);
    Ok(ApplyAxisFormula(context,0,stretch.GetValue(),false,false));
    CHECK(std::abs(lookup(one)->GetActorLocation().X()+.75)<.001);
    CHECK(std::abs(lookup(two)->GetActorLocation().X()-.75)<.001);
    Ok(doc.Undo());
    Ok(doc.Undo());
    CHECK(lookup(one)->GetActorLocation().Equals({-1,lookup(one)->GetActorLocation().Y(),lookup(one)->GetActorLocation().Z()}));
    CHECK(doc.GetSelectedActorIds().size()==2);
    auto from=lookup(two)->GetActorTransform();
    from.SetLocation({8,7,6});
    const auto rot=lookup(one)->GetActorTransform().GetRotation();
    Ok(PasteSelectionTransform(context,from,0));
    CHECK(lookup(one)->GetActorLocation().Equals({8,7,6}));
    CHECK(lookup(two)->GetActorLocation().Equals({8,7,6}));
    CHECK(lookup(one)->GetActorTransform().GetRotation().IsNearlyEqual(rot));
    Ok(doc.Undo());
    REQUIRE(doc.GetSelectedActorIds().size()==2);
    CHECK_FALSE(PasteSelectionTransform(context,from,3));
    Ok(WriteSelectionAxis(context,0,.5,true));
    CHECK(std::abs(lookup(one)->GetActorLocation().X()+.5)<.001);
    CHECK(std::abs(lookup(two)->GetActorLocation().X()-.5)<.001);
    Ok(doc.Undo());
    CHECK(std::abs(lookup(one)->GetActorLocation().X()+1)<.001);
    Ok(doc.Redo());
    Ok(WriteSelectionAxis(context,2,2.,false));
    CHECK(std::abs(lookup(one)->GetActorLocation().Z()-2.)<.001);
    CHECK(std::abs(lookup(two)->GetActorLocation().Z()-2.)<.001);
    Ok(ResetSelectionRow(context,1));
    CHECK(lookup(two)->GetActorTransform().GetRotation().W()==1);
    Ok(SnapSelectionToFloor(context));
    CHECK(std::abs(lookup(one)->GetActorLocation().Z()-.5)<.001);
    CHECK(std::abs(lookup(two)->GetActorLocation().Z()-.5)<.001);
    context.SceneView().m_Locked.insert(one);
    CHECK_FALSE(WriteSelectionAxis(context,1,.25,true));
    CHECK_FALSE(PreviewSelectionAxis(context,1,.25,true));
    CHECK_FALSE(ApplyAxisFormula(context,0,offset.GetValue(),false,false));
    CHECK_FALSE(PasteSelectionTransform(context,from));
    CHECK(context.GetTransformPreview().empty());
    context.SceneView().m_Locked.clear();
    Ok(doc.MoveToFolder(pair,"Props"));
    CHECK(doc.GetActorFolders().size()==2);
    CHECK(doc.GetSelectedActorIds().size()==2);
    CHECK_FALSE(doc.MoveToFolder(pair,"Bad//Folder"));
    Ok(doc.Undo());
    CHECK(doc.GetActorFolders().empty());
    Ok(doc.Redo());
    Ok(doc.DeleteActors(pair));
    CHECK(doc.GetActorFolders().empty());
    Ok(doc.Undo());
    CHECK(doc.GetActorFolders().size()==2);
    CHECK(doc.GetSelectedActorIds().size()==2);
    const auto pedestal=place("Cylinder",{-.75,1.58,.0});
    color(pedestal,{.14f,.31f,.5f,1});
    const auto sphere=place("Sphere",{-.75,1.58,1.0});
    color(sphere,{.91f,.5f,.1f,1});
    const auto column=place("Wall",{5.,-3.74,0});
    color(column,{.42f,.5f,.57f,1});
    const auto lamp=place("Point Light",{2,0,1.1});
    const std::vector<SceneObjectId> modules{ground,arch,left,right,column};
    Ok(doc.MoveToFolder(modules,"Architecture"));
    Ok(doc.MoveToFolder(std::array{pedestal,sphere},"Props"));
    Ok(doc.MoveToFolder(std::array{lamp},"Lighting"));
    Ok(doc.Save());
    EditorSceneDialogs favorites(context);
    favorites.SyncProjectTools();
    favorites.m_PlaceFavorites.insert("Cube");
    favorites.m_AssetFavorites.insert("asset://Game/Starter/Sphere.antmesh");
    favorites.RememberTool("Arch");
    EditorSceneDialogs reloaded(context);
    reloaded.SyncProjectTools();
    CHECK(reloaded.m_PreferenceProblem.empty());
    CHECK(reloaded.m_PlaceFavorites.contains("Cube"));
    CHECK(reloaded.m_AssetFavorites.contains("asset://Game/Starter/Sphere.antmesh"));
    REQUIRE(reloaded.m_RecentTools.size()==1);
    CHECK(reloaded.m_RecentTools.front()=="Arch");
    const auto original=doc.GetCanonicalScene();
    REQUIRE(original);
    REQUIRE_FALSE(doc.IsDirty());
    REQUIRE(original.GetValue().find("EditorFolder")!=std::string::npos);
    const auto count=world.GetActorCount();
    Ok(doc.Reopen());
    REQUIRE(world.GetActorCount()==count);
    CHECK(doc.GetActorFolders().size()==10);
    CHECK_FALSE(doc.IsDirty());
    const auto hit=PickEditorSurface(context,Ray({-.5,-1.1,5},{0,0,-1}),30);
    CHECK(hit.m_Actor==lookup(one)->GetHandle());
    context.SceneView().m_Hidden.insert(one);
    REQUIRE(context.HiddenActors().size()==1);
    CHECK(PickEditorSurface(context,Ray({-.5,-1.1,5},{0,0,-1}),30).m_Actor==lookup(ground)->GetHandle());
    const auto prototype=MakePlacement(context,"Cube");
    REQUIRE(prototype);
    const auto normal=Vector3(0,1,1).Normalized();
    const auto placement=prototype.GetValue().Pose({0,0,0},normal,.25,true,0);
    CHECK(placement.GetRotation().RotateVector(Vector3::UpVector()).Equals(normal,1.e-6));
    CHECK(std::abs(placement.GetLocation().Dot(normal)-.5)<1.e-6);
    const auto turned=prototype.GetValue().Pose({.4,.7,-.7},normal,.25,true,115,1.75);
    CHECK(turned.GetRotation().RotateVector(Vector3::UpVector()).Equals(normal,1.e-6));
    CHECK(std::abs(turned.GetLocation().Dot(normal)-.875)<1.e-6);
    CHECK(turned.GetScale().Equals({1.75,1.75,1.75},1.e-6));
    Ok(context.Play());
    CHECK(context.HiddenActors().empty());
    CHECK(context.GetViewportWorld().GetActorCount()==count);
    Ok(context.TickPlay(1./60));
    context.PausePlay(true);
    context.StepPlay();
    Ok(context.TickPlay(1./60));
    context.StopPlay();
    Ok(context.TickPlay(0));
    CHECK(context.HiddenActors().size()==1);
    const auto after=doc.GetCanonicalScene();
    REQUIRE(after);
    CHECK(after.GetValue()==original.GetValue());
    CHECK_FALSE(doc.IsDirty());
    context.SceneView().m_Hidden.clear();
    const auto mainId=doc.GetSceneId();
    const auto newScene=doc.GetPath().parent_path()/"Alternate.antscene";
    Ok(doc.SaveAs(newScene));
    CHECK(doc.GetSceneId()!=mainId);
    Ok(doc.OpenTab(fixture.path/"Content/Scenes/Startup.antscene"));
    REQUIRE(doc.Tabs().size()==2);
    CHECK(doc.GetSceneId()==mainId);
    CHECK(doc.GetActorFolders().size()==10);
    Ok(doc.CreateActor("Saved by batch"));
    Ok(doc.SwitchTab(doc.Tabs().back().m_Scene));
    Ok(doc.CreateActor("Alternate edit"));
    const auto alternate=doc.GetSceneId();
    Ok(doc.SaveNamedTabs());
    CHECK(doc.GetSceneId()==alternate);
    CHECK_FALSE(doc.IsDirty());
    CHECK_FALSE(doc.HasDirtyBackgroundTab());
    Ok(doc.SwitchTab(mainId));
    Ok(doc.Reopen());
    CHECK(world.GetActorCount()==count+1);
}

TEST_CASE("Hierarchy folders are undoable scene metadata, independent of world transforms","[Editor][Folders]")
{
    LevelFixture temporary(false);
    EditorContext editor;
    Ok(editor.CreateProject(temporary.path/"Sets.antproject"));
    auto& doc=editor.GetDocument();
    auto& world=editor.GetWorld();
    const auto before=doc.GetCanonicalScene();
    REQUIRE(before);
    const auto id=doc.GetSelectedActorId();
    const auto handle=world.GetSceneObjectRegistry().ResolveActor(id).m_Actor->GetHandle();
    const auto revision=world.GetMutationRevision();
    const auto start=doc.GetFolderRevision();
    for(const auto* bad:{"","/Sets","Sets/","a//b","x/./y","../A","A/..","A/ B","A /B","a\\b","x\ny"})
        CHECK_FALSE(doc.CreateFolder(bad));
    CHECK_FALSE(doc.CreateFolder("Bad",0x1000000));
    CHECK_FALSE(doc.IsDirty());
    Ok(doc.CreateFolder("Set/Entrance",0x55c5ee));
    CHECK(doc.GetFolderRevision()>start);
    REQUIRE(doc.GetFolders().size()==2);
    CHECK_FALSE(doc.CreateFolder("Set"));
    Ok(doc.Undo());
    CHECK(doc.GetFolders().empty());
    REQUIRE(doc.GetCanonicalScene().GetValue()==before.GetValue());
    Ok(doc.Redo());
    Ok(doc.MoveToFolder(std::array{id},"Set/Entrance/Cameras"));
    Ok(doc.SetFolderColor("Set/Entrance/Cameras",0xf98842));
    Ok(doc.CreateFolder("Set B"));
    Ok(doc.CreateFolder("Set/Empty"));
    CHECK_FALSE(doc.MoveFolder("Set","Set/Entrance/Loop"));
    CHECK_FALSE(doc.MoveFolder("Set","Set B"));
    CHECK_FALSE(doc.MoveFolder("Set/Empty","Set/Entrance"));
    editor.SceneView().m_Locked.insert(id);
    CHECK_FALSE(doc.MoveFolder("Set","Locked"));
    CHECK_FALSE(doc.MoveToFolder(std::array{id},""));
    CHECK_FALSE(doc.DissolveFolder("Set"));
    editor.SceneView().m_Locked.clear();
    Ok(doc.MoveFolder("Set","Hall"));
    REQUIRE(doc.GetActorFolders().size()==1);
    CHECK(doc.GetActorFolders()[0].m_Folder=="Hall/Entrance/Cameras");
    const auto folders=doc.GetFolders();
    REQUIRE(folders.size()==5);
    CHECK(folders[1].m_Path=="Hall/Empty");
    CHECK(folders[2].m_Color==0x55c5ee);
    CHECK(folders[3].m_Color==0xf98842);
    CHECK(folders[4].m_Path=="Set B");
    Ok(doc.DissolveFolder("Hall/Entrance"));
    REQUIRE(doc.GetActorFolders().front().m_Folder=="Hall/Cameras");
    Ok(doc.Undo());
    CHECK(doc.GetActorFolders().front().m_Folder=="Hall/Entrance/Cameras");
    Ok(doc.Redo());
    CHECK(world.GetMutationRevision()==revision);
    CHECK(world.GetSceneObjectRegistry().ResolveActor(id).m_Actor->GetHandle()==handle);
    CHECK(doc.GetSelectedActorId()==id);
    const auto sorted=doc.GetCanonicalScene();
    REQUIRE(sorted);
    const auto pose=world.ResolveActor(handle)->GetActorTransform();
    auto moved=pose;
    moved.SetLocation(pose.GetLocation()+Vector3{0,1,0});
    Ok(doc.SetTransform(id,moved));
    REQUIRE(doc.GetActorFolders().size()==1);
    CHECK(doc.GetActorFolders().front().m_Folder=="Hall/Cameras");
    CHECK(doc.GetFolders().size()==4);
    Ok(doc.Undo());
    CHECK(doc.GetCanonicalScene().GetValue()==sorted.GetValue());
    Ok(doc.Save());
    Ok(doc.Reopen());
    REQUIRE(doc.GetFolders().size()==4);
    CHECK(doc.GetFolders()[1].m_Color==0xf98842);
    CHECK(doc.GetFolders()[2].m_Path=="Hall/Empty");
    Ok(doc.CreateFolder("Cameras"));
    CHECK_FALSE(doc.DissolveFolder("Hall"));
    REQUIRE(doc.GetActorFolders().front().m_Folder=="Hall/Cameras");
    Ok(doc.DissolveFolder("Cameras"));
    Ok(doc.DissolveFolder("Hall"));
    REQUIRE(doc.GetActorFolders().front().m_Folder=="Cameras");
    Ok(doc.MoveToFolder(std::array{id},""));
    CHECK(doc.GetActorFolders().empty());
    CHECK(doc.GetFolders().size()==3);
    CHECK_FALSE(doc.SetFolderColor("Missing",0));
    Ok(doc.Save());
    Ok(doc.Reopen());
    REQUIRE(doc.GetFolders().size()==3);
    CHECK_FALSE(doc.IsDirty());
}

TEST_CASE("Multi-selection exposes common component values and edits atomically","[Editor][Details]")
{
    using Value=Ant::Reflection::PropertyValue;
    LevelFixture fixture(false);
    EditorContext context;
    Ok(context.CreateProject(fixture.path/"Scaffold.antproject"));
    auto& doc=context.GetDocument();
    auto& world=context.GetWorld();
    auto block=MakePlacement(context,"Physics Cube");
    REQUIRE(block);
    Ok(block.GetValue().Commit(context,block.GetValue().Pose({-1,0,1},Vector3::UpVector(),0,false,0)));
    const auto left=doc.GetSelectedActorId();
    Ok(block.GetValue().Commit(context,block.GetValue().Pose({1,0,1},Vector3::UpVector(),0,false,0)));
    const auto right=doc.GetSelectedActorId();
    const auto select=[&]{Ok(context.SelectActors(std::array{left.ToString(),right.ToString()}));};
    select();
    EditorInspectorModel inspector(context.GetTypeRegistry());
    const auto read=[&]{return inspector.BuildSharedSnapshot(world,context.GetSelection());};
    const auto actor=[&](SceneObjectId id) {
        const auto resolved=world.GetSceneObjectRegistry().ResolveActor(id);
        REQUIRE(resolved.IsResolved());
        return resolved.m_Actor;
    };
    const auto settings=[&](SceneObjectId id) {
        const auto* physics=actor(id)->GetComponent<RigidBodyComponent>();
        REQUIRE(physics);
        return physics->GetSettings();
    };
    const auto initial=read();
    const auto* mass=initial.FindPropertyRow("Components[RigidBodyComponent].MassKg");
    REQUIRE(mass);
    REQUIRE(mass->m_SelectionTargets.size()==2);
    CHECK_FALSE(mass->m_bMixed);
    const auto old=settings(left).m_MassKg;
    const auto component=actor(left)->GetComponent<RigidBodyComponent>()->GetSceneObjectId();
    Ok(doc.SetProperty(component,"MassKg",Value::FromFloat(old+3)));
    select();
    const auto next=read();
    const auto* mixed=next.FindPropertyRow(mass->m_PropertyPath);
    REQUIRE(mixed);
    CHECK(mixed->m_bMixed);
    const auto canonical=doc.GetCanonicalScene();
    REQUIRE(canonical);
    const auto history=doc.GetHistoryBytes();
    CHECK_FALSE(doc.SetCommonProperty(mixed->m_SelectionTargets,"MassKg",Value::FromFloat(-50)));
    CHECK_FALSE(doc.SetCommonProperty(std::array{component,component},"MassKg",Value::FromFloat(10)));
    CHECK_FALSE(doc.SetCommonProperty(mixed->m_SelectionTargets,"MassKg",Value::FromString("bad")));
    context.SceneView().m_Locked.insert(left);
    CHECK_FALSE(doc.SetCommonProperty(mixed->m_SelectionTargets,"MassKg",Value::FromFloat(12)));
    context.SceneView().m_Locked.clear();
    CHECK(doc.GetCanonicalScene().GetValue()==canonical.GetValue());
    CHECK(doc.GetHistoryBytes()==history);
    Ok(doc.SetCommonProperty(mixed->m_SelectionTargets,"MassKg",Value::FromFloat(42)));
    CHECK(settings(left).m_MassKg==42);
    CHECK(settings(right).m_MassKg==42);
    REQUIRE(doc.GetSelectedActorIds().size()==2);
    Ok(doc.Undo());
    CHECK(doc.GetCanonicalScene().GetValue()==canonical.GetValue());
    CHECK(settings(left).m_MassKg==old+3);
    CHECK(settings(right).m_MassKg==old);
    REQUIRE(doc.GetSelectedActorIds().size()==2);
    Ok(doc.Redo());
    Ok(doc.SetCommonProperty(mixed->m_SelectionTargets,"Friction",Value::FromFloat(.7f)));
    const auto shared=read();
    const auto* mesh=shared.FindPropertyRow("Components[StaticMeshComponent].MaterialBaseColor");
    REQUIRE(mesh);
    const auto tint=Ant::Math::LinearColor(.2f,.6f,.9f,1);
    Ok(doc.SetCommonProperty(mesh->m_SelectionTargets,"MaterialBaseColor",Value::FromLinearColor(tint)));
    Ok(doc.Save());
    Ok(doc.Reopen());
    select();
    const auto reopened=read();
    const auto* saved=reopened.FindPropertyRow(mesh->m_PropertyPath);
    REQUIRE(saved);
    CHECK_FALSE(saved->m_bMixed);
    CHECK(saved->m_Value.IsSemanticallyEqual(Value::FromLinearColor(tint)));
    CHECK(settings(left).m_MassKg==42);
    CHECK(settings(right).m_Friction==.7f);
    Ok(doc.AddComponent(left,"StaticMeshComponent"));
    select();
    CHECK_FALSE(read().FindPropertyRow(mesh->m_PropertyPath));
    CHECK_FALSE(doc.SetCommonProperty(mesh->m_SelectionTargets,"MaterialBaseColor",Value::FromLinearColor(tint)));
}

TEST_CASE("Asset search and range selection combine fields without acquiring resources",
          "[Editor][Assets][ContentQuery]")
{
    LevelFixture fixture(false);
    EditorContext editor;
    Ok(editor.CreateProject(fixture.path/"Finder.antproject",false,GameTemplate::ThirdPerson));
    const auto& entries=editor.GetAssetBrowserModel().GetEntries();
    const auto count=editor.GetAssetManager().GetLoadedCount();
    std::vector<std::size_t> results;
    const EditorContentQuery filter("type:material uses:ALLOY -name:steel");
    for(std::size_t i=0;i<entries.size();++i)
        if(filter.Matches(entries[i],false)) results.push_back(i);
    REQUIRE(results.size()==3);
    EditorContentSelection selected;
    selected.Pick(entries,results,0,false,false);
    selected.Pick(entries,results,2,false,true);
    CHECK(selected.Size()==3);
    selected.Pick(entries,results,1,true,false);
    CHECK(selected.Size()==2);
    selected.RestrictTo(entries,std::span(results).first(1));
    CHECK(selected.Size()==1);
    selected.SelectAll(entries,results);
    CHECK(selected.Members(entries,results).size()==3);
    const auto& first=entries[results.front()];
    CHECK(EditorContentQuery("path:Starter favorite:yes").Matches(first,true));
    CHECK_FALSE(EditorContentQuery("favorite:yes").Matches(first,false));
    CHECK(EditorContentQuery("name:missing, type:material").Matches(first,false));
    CHECK(EditorContentQuery(first.m_AssetPathText).Matches(first,false));
    EditorAssetEntry fake;
    fake.m_DisplayName="Painted Metal";
    fake.m_bLoaded=true;fake.m_bHasWarning=false;
    fake.m_Data.m_Tags["Source"]="Brick";
    CHECK(EditorContentQuery("name:\"painted metal\" tag:brick loaded:yes -warning:true").Matches(fake,false));
    CHECK_FALSE(EditorContentQuery("name:\"metal painted\"").Matches(fake,false));
    EditorSceneDialogs settings(editor);
    settings.SyncProjectTools();
    const auto ids=selected.Members(entries,results);
    settings.m_Collections["Surfaces"].insert(ids.begin(),ids.end());
    settings.m_SavedSearches["Metal"]="type:material uses:Alloy";
    settings.SaveProjectTools();
    EditorSceneDialogs restored(editor);
    restored.SyncProjectTools();
    CHECK(restored.m_Collections==settings.m_Collections);
    CHECK(restored.m_SavedSearches==settings.m_SavedSearches);
    CHECK(editor.GetAssetManager().GetLoadedCount()==count);
}

TEST_CASE("Named workspaces and actor sets are per-project, versioned and safe to restore",
          "[Editor][Workspace][Selections]")
{
    LevelFixture fixture(false);
    EditorContext context;
    const auto file=fixture.path/"Workspace.antproject";
    Ok(context.CreateProject(file,false,GameTemplate::ThirdPerson));
    auto& doc=context.GetDocument();
    EditorSceneDialogs options(context);
    options.SyncProjectTools();
    REQUIRE(options.m_PreferenceProblem.empty());
    Ok(context.SelectActors(std::array{std::string("Cargo 1"),std::string("Cargo 2")}));
    const auto group=doc.GetSelectedActorIds();
    REQUIRE(group.size()==2);
    CHECK_FALSE(options.SaveSelection(" "));
    Ok(options.SaveSelection("Crates"));
    CHECK_FALSE(options.SaveSelection("Crates"));
    Ok(context.SelectActors(std::array{std::string("Player")}));
    const auto player=doc.GetSelectedActorId();
    Ok(options.RecallSelection("Crates",EditorSceneDialogs::SelectionOp::Add));
    CHECK(doc.GetSelectedActorIds().size()==3);
    Ok(options.RecallSelection("Crates",EditorSceneDialogs::SelectionOp::Subtract));
    CHECK(doc.GetSelectedActorIds()==std::vector{player});
    Ok(options.RecallSelection("Crates",EditorSceneDialogs::SelectionOp::Replace));
    CHECK(doc.GetSelectedActorIds()==group);
    CHECK_FALSE(doc.IsDirty());
    options.m_ViewOptions.snap=true;
    options.m_ViewOptions.rotation=3;
    options.m_ViewOptions.speed=313;
    options.m_PropertyFavorites.insert("Transform");
    options.m_ShowPlace=true;
    options.m_SidebarLeft=true;
    options.m_QuadView=true;
    Ok(context.AssetViewer().RememberTab("asset://Game/Starter/Kestrel.antmesh"));
    auto preset=options.CapturePreset();
    preset.side=263;
    preset.inspector=584;
    Ok(options.StorePreset("Modelling",preset));
    CHECK_FALSE(options.StorePreset("Modelling",preset));
    auto invalid=preset;
    invalid.view.rotation=42;
    CHECK_FALSE(options.StorePreset("Invalid",invalid));
    options.m_StartupPreset="Modelling";
    options.SaveProjectTools();
    REQUIRE(options.m_PreferenceProblem.empty());
    EditorContext other;
    REQUIRE(other.OpenProject(file).IsValid());
    Ok(other.GetDocument().OpenStartup());
    EditorSceneDialogs loaded(other);
    loaded.SyncProjectTools();
    REQUIRE(loaded.m_PreferenceProblem.empty());
    CHECK(loaded.m_SidebarLeft);
    CHECK(loaded.m_QuadView);
    CHECK(loaded.m_ShowPlace);
    CHECK(loaded.m_PropertyFavorites.contains("Transform"));
    REQUIRE(loaded.m_RebuildLayout);
    CHECK(loaded.m_RebuildLayout->side==263);
    CHECK(loaded.m_RebuildLayout->inspector==584);
    CHECK(loaded.m_ViewOptions==preset.view);
    CHECK(other.AssetViewer().Tabs().size()==1);
    CHECK_FALSE(other.AssetViewer().Active());
    Ok(loaded.RecallSelection("Crates",EditorSceneDialogs::SelectionOp::Replace));
    CHECK(other.GetDocument().GetSelectedActorIds()==group);
    Ok(loaded.DeleteSelection("Crates"));
    Ok(loaded.DeletePreset("Modelling"));
    CHECK(loaded.m_StartupPreset.empty());
    CHECK(loaded.m_PreferenceProblem.empty());
    // A stale editor must never overwrite the other editor's changes.
    const auto read=[&]{
        std::ifstream in(options.m_PreferencePath,std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in),std::istreambuf_iterator<char>());
    };
    const auto newer=read();
    options.m_ViewOptions.rotation=0;
    options.m_PropertyFavorites.clear();
    options.SaveProjectTools();
    CHECK_FALSE(options.m_PreferenceProblem.empty());
    CHECK(read()==newer);
    const auto startup=doc.GetSceneId();
    Ok(doc.SaveAs(doc.GetPath().parent_path()/"Other.antscene"));
    REQUIRE(doc.GetSceneId()!=startup);
    CHECK(options.Selections().empty());
    CHECK_FALSE(options.RecallSelection("Crates",EditorSceneDialogs::SelectionOp::Replace));
}

TEST_CASE("Asset tabs keep the view, release acquisitions and respect a material close prompt",
          "[Editor][AssetViewer][Tabs]")
{
    LevelFixture temporary(false);
    EditorContext context;
    Ok(context.CreateProject(temporary.path/"Tabs.antproject",false,GameTemplate::ThirdPerson));
    const auto scene=context.GetDocument().GetSceneId();
    auto& view=context.AssetViewer();
    auto& manager=context.GetAssetManager();
    const auto loaded=manager.GetLoadedCount();
    constexpr auto bronze="asset://Game/Starter/Bronze.antmat";
    constexpr auto character="asset://Game/Starter/Kestrel.antmesh";
    constexpr auto texture="asset://Game/Starter/TreadColor.anttex";
    Ok(view.RememberTab(character));
    Ok(view.RememberTab(bronze));
    Ok(view.RememberTab(texture));
    Ok(view.RememberTab(bronze));
    CHECK_FALSE(view.RememberTab("asset://Game/Starter/Missing.antmesh"));
    REQUIRE(view.Tabs().size()==3);
    CHECK(manager.GetLoadedCount()==loaded);
    view.CycleTab(EditorAssetViewer::Direction::Previous);
    Ok(view.Advance(0));
    REQUIRE(view.Texture());
    view.CycleTab(EditorAssetViewer::Direction::Next);
    Ok(view.Advance(0));
    CHECK_FALSE(view.Active());
    view.CycleTab(EditorAssetViewer::Direction::Previous);
    Ok(view.Advance(0));
    REQUIRE(view.Texture());
    view.MoveTab(texture,character);
    CHECK(view.Tabs().front().path==texture);
    view.CycleTab(EditorAssetViewer::Direction::Next);
    Ok(view.Advance(0));
    REQUIRE(view.Mesh());
    Ok(view.Sample(0,.01));
    view.m_Yaw=67;
    view.m_Zoom=.81f;
    view.SetKeyLight(42,3.5f);
    view.ShowFloor(false);
    view.CycleTab(EditorAssetViewer::Direction::Next);
    Ok(view.Advance(0));
    REQUIRE(view.Material());
    auto style=view.Appearance();
    style.roughness=.33f;
    Ok(view.PreviewMaterial(style));
    view.CloseTab(bronze);
    Ok(view.Advance(0));
    REQUIRE(view.HasSavePrompt());
    view.CancelNavigation();
    CHECK(view.Appearance()==style);
    CHECK(view.IsDirty());
    CHECK(view.Tabs().size()==3);
    view.Request(character);
    CHECK(view.HasSavePrompt());
    view.RevertMaterial();
    Ok(view.Advance(0));
    CHECK(view.m_Yaw==67);
    CHECK(view.m_Zoom==.81f);
    CHECK(view.m_LightAngle==42);
    CHECK(view.m_KeyStrength==3.5f);
    CHECK(!view.HasFloor());
    CHECK(view.Clip()==0);
    CHECK(view.Time()==Catch::Approx(.01));
    view.RequestLevel();
    Ok(view.Advance(0));
    REQUIRE_FALSE(view.Active());
    CHECK(view.Tabs().size()==3);
    view.CloseTab(texture);
    Ok(view.Open(bronze));
    view.RequestClose();
    Ok(view.Advance(0));
    REQUIRE(view.Tabs().size()==1);
    CHECK(view.Tabs().front().path==character);
    CHECK(context.GetDocument().GetSceneId()==scene);
    CHECK_FALSE(context.GetDocument().IsDirty());
    CHECK(manager.GetLoadedCount()==loaded);
    view.Reset();
    CHECK(view.Tabs().empty());
}

TEST_CASE("Asset inspection borrows real geometry, owns its lighting and releases all acquisitions","[Editor][AssetViewer]")
{
    LevelFixture temporary(false);
    EditorContext editor;
    Ok(editor.CreateProject(temporary.path/"ContentLab.antproject",false,GameTemplate::ThirdPerson));
    auto& doc=editor.GetDocument();
    REQUIRE(doc.GetFolders().size()>=6);
    CHECK(doc.GetActorFolders().size()==editor.GetWorld().GetActorCount());
    Ok(doc.CreateActor("Unsaved marker"));
    const auto scene=doc.GetCanonicalScene();
    REQUIRE(scene);
    const auto selected=doc.GetSelectedActorId();
    const auto count=editor.GetAssetManager().GetLoadedCount();
    const auto revision=editor.GetWorld().GetMutationRevision();
    auto& viewer=editor.AssetViewer();
    for(int n=0;n<3;++n)
    {
        viewer.Request("asset://Game/Starter/Kestrel.antmesh");
        REQUIRE_FALSE(viewer.Active());
        Ok(viewer.Advance(0));
        REQUIRE(viewer.Active());
        CHECK_FALSE(editor.Play());
        CHECK(&editor.GetViewportWorld()!=&editor.GetWorld());
        REQUIRE(viewer.Mesh());
        const auto* rig=viewer.Mesh()->GetSkeleton();
        REQUIRE(rig);
        REQUIRE_FALSE(rig->m_Clips.empty());
        CHECK(viewer.Mesh()->GetSections().size()>1);
        Ok(viewer.Sample(0,0));
        viewer.m_Animate=true;
        Ok(viewer.Advance(.03));
        CHECK(viewer.Time()>0);
        CHECK_FALSE(viewer.Sample(rig->m_Clips.size(),0));
        viewer.UpdateCamera(800,600);
        const auto eye=viewer.Camera().m_WorldTransform.GetLocation();
        viewer.m_Turntable=true;
        Ok(viewer.Advance(.05));
        viewer.UpdateCamera(800,600);
        CHECK_FALSE(viewer.Camera().m_WorldTransform.GetLocation().Equals(eye,1.e-6));
        viewer.Pan(16,-9);
        viewer.ShowFloor(false);
        viewer.SetKeyLight(60,2);
        viewer.Reframe();
        CHECK_FALSE(viewer.HasFloor());
        Ok(viewer.Open("asset://Game/Starter/Bronze.antmat"));
        REQUIRE(viewer.Material());
        CHECK(viewer.HasFloor());
        CHECK(viewer.Material()->GetSurfaceParameters().m_Metallic>0);
        CHECK(viewer.Mesh()->GetVertexCount()>1000);
        CHECK(viewer.OverrideResolver()==&editor.GetViewportAssetResolver());
        CHECK_FALSE(viewer.Open("asset://Game/Starter/Missing.antmesh"));
        CHECK_FALSE(viewer.Open("asset://Game/Scenes/Startup.antscene"));
        REQUIRE(viewer.Material());
        Ok(viewer.Open("asset://Game/Starter/TreadColor.anttex"));
        REQUIRE(viewer.Texture());
        CHECK(viewer.Texture()->GetMips().size()>1);
        CHECK_FALSE(viewer.Mesh());
        viewer.RequestClose();
        CHECK(viewer.Active());
        Ok(viewer.Advance(0));
        CHECK_FALSE(viewer.Active());
        CHECK(editor.GetAssetManager().GetLoadedCount()==count);
        CHECK(&editor.GetViewportWorld()==&editor.GetWorld());
        CHECK(doc.GetCanonicalScene().GetValue()==scene.GetValue());
        CHECK(doc.GetSelectedActorId()==selected);
        CHECK(editor.GetWorld().GetMutationRevision()==revision);
        CHECK(doc.IsDirty());
    }
    Ok(doc.Undo());
    CHECK_FALSE(doc.IsDirty());
}

TEST_CASE("Reference graphs navigate saved dependencies in both directions without retaining live assets",
          "[Editor][AssetViewer][Graph]")
{
    LevelFixture fixture(false);
    EditorContext editor;
    Ok(editor.CreateProject(fixture.path/"References.antproject",false,GameTemplate::ThirdPerson));
    const auto& model=editor.GetAssetBrowserModel();
    const auto& entries=model.GetEntries();
    EditorAssetGraph graph;
    graph.Build(entries);
    const auto bronze=graph.Find("asset://Game/Starter/Bronze.antmat");
    const auto texture=graph.Find("asset://Game/Starter/AlloyColor.anttex");
    const auto scene=graph.Find("asset://Game/Scenes/Startup.antscene");
    REQUIRE(bronze);
    REQUIRE(texture);
    REQUIRE(scene);
    const auto outgoing=graph.Traverse(*bronze,false,1);
    CHECK(outgoing.size()==3);
    CHECK(std::ranges::any_of(outgoing,[&](const auto& n){
        return n.m_Index==*texture && n.m_Via==*bronze && n.m_Depth==1 && n.m_Error.empty();
    }));
    const auto incoming=graph.Traverse(*texture,true,1);
    CHECK(std::ranges::any_of(incoming,[&](const auto& n){return n.m_Index==*bronze;}));
    const auto direct=graph.Traverse(*scene,false,1);
    CHECK(direct.size()>10);
    const auto all=graph.Traverse(*scene,false,4);
    CHECK(all.size()>direct.size());
    CHECK(std::ranges::none_of(all,[&](const auto& n){return n.m_Index==*scene || !n.m_Error.empty();}));
    CHECK(graph.Traverse(*scene,false,0).empty());
    CHECK(graph.Traverse(entries.size(),true,1).empty());
    CHECK_FALSE(graph.Find("asset://Game/Nowhere"));
    // A back edge cannot create an infinite walk or duplicate a node.
    auto modified=entries;
    auto& deps=modified[*texture].m_Data.m_Dependencies;
    deps.emplace_back(entries[*bronze].m_AssetPathText);
    deps.emplace_back(entries[*bronze].m_AssetPathText);
    graph.Build(modified);
    CHECK(graph.Traverse(*texture,false,8).size()==3);
    // A new asset at an old path must not conceal a broken persistent link.
    modified[*texture].m_IdText.clear();
    graph.Build(modified);
    const auto broken=graph.Traverse(*bronze,false,1);
    CHECK(std::ranges::any_of(broken,[](const auto& n){return n.m_Error.find("AlloyColor")!=std::string::npos;}));
    CHECK(graph.Traverse(*texture,true,1).empty());
    CHECK_FALSE(editor.GetDocument().IsDirty());
}

TEST_CASE("A new material and instance get persistent IDs and safe independent overrides","[Editor][AssetViewer][MaterialCreate]")
{
    LevelFixture fixture(false);
    EditorContext editor;
    const auto project=fixture.path/"MaterialLab.antproject";
    Ok(editor.CreateProject(project));
    auto& doc=editor.GetDocument();
    auto& viewer=editor.AssetViewer();
    auto create=editor.CreateMaterial("Content/Materials/Copper.antmat");
    INFO((create ? "created" : create.GetError()));
    REQUIRE(create);
    const auto base=create.GetValue();
    CHECK(base.IsPersistent());
    REQUIRE(fs::exists(fixture.path/"Content/Materials/Copper.antmeta"));
    REQUIRE(fs::exists(fixture.path/"Content/Materials/Copper.antmat"));
    CHECK_FALSE(editor.CreateMaterial("Content/Materials/Copper.antmat"));
    CHECK_FALSE(editor.CreateMaterial("../Bad.antmat"));
    CHECK_FALSE(editor.CreateMaterial("Content/NotMaterial.antmesh"));
    Ok(viewer.Open(base.GetAssetPath().ToString()));
    auto initial=viewer.Appearance();
    initial.roughness=.35f; initial.metallic=.7f; initial.color={.9f,.4f,.25f,1};
    Ok(viewer.PreviewMaterial(initial));
    Ok(viewer.SaveMaterial());
    viewer.Reset();
    auto created=editor.CreateMaterial("Content/Materials/Patina.antmat",base);
    INFO((created?"instance created":created.GetError()));
    REQUIRE(created);
    const auto instance=created.GetValue();
    CHECK(instance.GetId()!=base.GetId());
    EditorAssetGraph graph;
    graph.Build(editor.GetAssetBrowserModel().GetEntries());
    const auto child=graph.Find(instance.GetAssetPath().ToString());
    REQUIRE(child);
    const auto parent=graph.Find(base.GetAssetPath().ToString());
    REQUIRE(parent);
    const auto uses=graph.Traverse(*parent,true,1);
    REQUIRE(uses.size()==1);
    CHECK(uses.front().m_Index==*child);
    Ok(viewer.Open(instance.GetAssetPath().ToString()));
    REQUIRE(viewer.Material());
    CHECK(viewer.Material()->GetParent().GetId()==base.GetId());
    CHECK(viewer.Appearance()==initial);
    auto adjusted=initial;
    adjusted.roughness=.8f;
    Ok(viewer.PreviewMaterial(adjusted));
    Ok(viewer.SaveMaterial());
    CHECK(viewer.Material()->GetOverrides()==Ant::Asset::MaterialOverride::Roughness);
    viewer.Reset();
    Ok(viewer.Open(base.GetAssetPath().ToString()));
    CHECK(viewer.Appearance()==initial);
    viewer.Reset();
    CHECK_FALSE(doc.IsDirty());
    REQUIRE(editor.OpenProject(project).IsValid());
    Ok(doc.OpenStartup());
    Ok(viewer.Open(instance.GetAssetPath().ToString()));
    CHECK(viewer.Entry().m_Data.m_Id==instance.GetId());
    CHECK(viewer.Appearance()==adjusted);
    CHECK_FALSE(doc.IsDirty());
}

TEST_CASE("Texture and surface previews keep leases private, publish dependencies, and restore inheritance",
          "[Editor][AssetViewer][PBR]")
{
    using namespace Ant::Asset;
    LevelFixture fixture(false);
    EditorContext editor;
    const auto file=fixture.path/"Surface.antproject";
    Ok(editor.CreateProject(file,false,GameTemplate::ThirdPerson));
    auto& viewer=editor.AssetViewer();
    auto& manager=editor.GetAssetManager();
    auto ref=[&](std::string filename){
        const auto path="asset://Game/Starter/"+filename;
        const auto& items=editor.GetAssetBrowserModel().GetEntries();
        const auto found=std::ranges::find(items,path,&EditorAssetEntry::m_AssetPathText);
        REQUIRE(found!=items.end());
        return AssetReference::FromIdAndPath(found->m_Data.m_Id,found->m_Data.m_Path,found->m_Type);
    };
    const auto base=ref("Bronze.antmat");
    const auto texture=ref("TreadColor.anttex");
    const auto masks=ref("TreadMasks.anttex");
    const auto normal=ref("TreadNormal.anttex");
    const auto path=base.GetAssetPath().ToString();
    Ok(viewer.Open(path));
    const auto original=viewer.Appearance();
    const auto live=manager.ResolveMaterial(manager.FindLoadedHandle(base.GetAssetPath()));
    REQUIRE(live);
    const auto handle=manager.FindLoadedHandle(texture.GetAssetPath());
    REQUIRE(handle.IsValid());
    const auto count=manager.GetReferenceCountForTesting(handle);
    auto modified=original;
    modified.textures={texture,normal,masks};
    modified.coat=.67f;
    modified.coatRoughness=.18f;
    modified.specular=.68f;
    modified.emissive={.04f,.07f,.19f};
    auto invalid=modified;
    invalid.textures[1]=base;
    CHECK_FALSE(viewer.PreviewMaterial(invalid));
    CHECK_FALSE(viewer.IsDirty());
    CHECK(manager.GetReferenceCountForTesting(handle)==count);
    Ok(viewer.PreviewMaterial(modified));
    REQUIRE(viewer.Material()->GetLoadedAlbedoTextureHandle()==handle);
    CHECK(manager.GetReferenceCountForTesting(handle)==count+1);
    CHECK(live->GetAlbedoTextureReference()==original.textures[0]);
    for(int i=0;i<10;++i)
    {
        modified.roughness=.02f*i;
        Ok(viewer.PreviewMaterial(modified));
        CHECK(manager.GetReferenceCountForTesting(handle)==count+1);
    }
    viewer.RevertMaterial();
    CHECK(manager.GetReferenceCountForTesting(handle)==count);
    CHECK(viewer.Appearance()==original);
    Ok(viewer.PreviewMaterial(modified));
    Ok(viewer.SaveMaterial());
    CHECK_FALSE(viewer.IsDirty());
    CHECK(viewer.Appearance()==modified);
    CHECK(manager.GetReferenceCountForTesting(handle)==count+1);
    EditorAssetGraph graph;
    graph.Build(editor.GetAssetBrowserModel().GetEntries());
    const auto edges=graph.Traverse(*graph.Find(path),false,1);
    CHECK(edges.size()==3);
    const auto idx=graph.Find(texture.GetAssetPath().ToString());
    REQUIRE(idx);
    CHECK(std::ranges::any_of(edges,[&](const auto& edge){return edge.m_Index==*idx;}));
    viewer.Reset();
    auto& level=editor.GetDocument();
    const auto assetVersion=manager.GetMutationRevision();
    Ok(level.Reopen());
    CHECK(level.GetLastEditTiming().m_ReusedDependencies);
    CHECK(manager.GetMutationRevision()==assetVersion);
    REQUIRE(manager.ResolveTexture(handle));
    Ok(viewer.Open(path));
    CHECK(viewer.Appearance()==modified);
    CHECK(viewer.Material()->GetLoadedAlbedoTextureHandle()==handle);
    viewer.Reset();

    auto child=editor.CreateMaterial("Content/Materials/Glaze.antmat",base);
    REQUIRE(child);
    const auto instance=child.GetValue().GetAssetPath().ToString();
    Ok(viewer.Open(instance));
    REQUIRE(viewer.Appearance()==modified);
    auto glaze=modified;
    glaze.emissive={.8f,.3f,.1f};
    glaze.textures[0]={};
    glaze.textures[2]=ref("CastMasks.anttex");
    Ok(viewer.PreviewMaterial(glaze));
    Ok(viewer.SaveMaterial());
    CHECK(HasMaterialOverride(viewer.Material()->GetOverrides(),MaterialOverride::Emissive));
    CHECK(HasMaterialOverride(viewer.Material()->GetOverrides(),MaterialOverride::AlbedoTexture));
    CHECK_FALSE(viewer.Material()->GetLoadedAlbedoTextureHandle().IsValid());
    viewer.Reset();
    Ok(level.Reopen());
    CHECK_FALSE(level.GetLastEditTiming().m_ReusedDependencies);
    REQUIRE(editor.OpenProject(file).IsValid());
    Ok(editor.GetDocument().OpenStartup());
    Ok(viewer.Open(instance));
    CHECK(viewer.Appearance()==glaze);
    Ok(viewer.InheritAppearance());
    CHECK(viewer.Material()->GetOverrides()==MaterialOverride::None);
    CHECK(viewer.Material()->GetLoadedAlbedoTextureHandle().IsValid());
    Ok(viewer.PreviewMaterial(glaze));
    CHECK_FALSE(viewer.IsDirty());
    Ok(viewer.InheritAppearance());
    Ok(viewer.SaveMaterial());
    CHECK(viewer.Appearance()==modified);
    viewer.Reset();
    Ok(viewer.Open(path));
    modified.emissive={.77f,.12f,.35f};
    modified.textures[0]=ref("CastColor.anttex");
    Ok(viewer.PreviewMaterial(modified));
    Ok(viewer.SaveMaterial());
    viewer.Reset();
    Ok(viewer.Open(instance));
    CHECK(viewer.Appearance()==modified);
    CHECK_FALSE(editor.GetDocument().IsDirty());
}

TEST_CASE("Material graph wires, types, constraints and serialization are checked atomically","[Editor][MaterialGraph]")
{
    using namespace Ant::Serialization;
    using Pin=MaterialPin;
    using Op=GraphOp;
    MaterialAssetDocument material;
    auto graph=MaterialGraph::FromMaterial(material);
    const int tint=graph.m_Pins[int(Pin::BaseColor)];
    graph.Find(tint)->m_Value={.25f,.5f,1,1};
    const auto scalar=graph.Add(Op::Scalar,50,120);
    const auto mix=graph.Add(Op::Mix,295,100);
    const auto channel=graph.Add(Op::Channel,420,120);
    const auto mult=graph.Add(Op::Multiply,340,202);
    const auto map=graph.Add(Op::Texture,50,200);
    graph.Find(scalar)->m_Value[0]=.5f;
    graph.Find(channel)->m_Channel=1;
    Ok(graph.Connect(tint,mix,0));
    Ok(graph.Connect(scalar,mix,1));
    Ok(graph.Connect(scalar,mix,2));
    Ok(graph.Connect(mix,channel,0));
    Ok(graph.Connect(channel,mult,0));
    Ok(graph.Connect(scalar,mult,1));
    Ok(graph.Connect(mult,0,int(Pin::Metallic)));
    Ok(graph.Connect(mix,0,int(Pin::BaseColor)));
    const auto original=graph.Serialize();
    CHECK_FALSE(graph.Connect(mult,mix,2));
    CHECK_FALSE(graph.Connect(mix,0,int(Pin::Roughness)));
    CHECK_FALSE(graph.Connect(map,mult,1));
    CHECK_FALSE(graph.Connect(tint,mix,2));
    CHECK_FALSE(graph.Connect(tint,0,int(Pin::AlbedoMap)));
    CHECK_FALSE(graph.Connect(1,0,-1));
    CHECK_FALSE(graph.Connect(333,0,0));
    CHECK(graph.Serialize()==original);
    CHECK(MaterialGraph::Parse(original).Serialize()==original);
    material.m_EditorGraph=original;
    auto source=AssetSerializer::SaveMaterial(material);
    REQUIRE_FALSE(source.m_Diagnostics.HasErrors());
    CHECK(source.m_Text.starts_with("AntMaterial 16\n"));
    auto loaded=AssetSerializer::LoadMaterial(source.m_Text);
    REQUIRE_FALSE(loaded.m_Diagnostics.HasErrors());
    CHECK(loaded.m_Document.m_EditorGraph==original);
    CHECK(loaded.m_Document.m_BaseColor.R()==.375f);
    CHECK(loaded.m_Document.m_Surface.m_Metallic==.25f);
    CHECK(AssetSerializer::LoadMaterial(source.m_Text+"EditorGraph = {}\n").m_Diagnostics.HasErrors());
    CHECK(AssetSerializer::LoadMaterial("AntMaterial 16\n").m_Diagnostics.HasErrors());
    CHECK(AssetSerializer::LoadMaterial("AntMaterial 16\nEditorGraph = {}\n").m_Diagnostics.HasErrors());
    CHECK(AssetSerializer::LoadMaterial("AntMaterial 1\nEditorGraph = {}\n").m_Diagnostics.HasErrors());
    material.m_EditorGraph="{";
    CHECK(AssetSerializer::SaveMaterial(material).m_Diagnostics.HasErrors());
    auto flat=loaded.m_Document;
    flat.m_EditorGraph.clear();
    const auto cooked=AssetSerializer::SaveMaterial(flat);
    CHECK(cooked.m_Text.find("EditorGraph")==std::string::npos);
    CHECK(AssetSerializer::LoadMaterial(cooked.m_Text).m_Document.m_BaseColor.R()==.375f);
    REQUIRE(graph.Remove(mult));
    CHECK(graph.m_Pins[int(Pin::Metallic)]==0);
    graph.Find(mix)->m_Input[0]=mix;
    CHECK_FALSE(graph.Evaluate(flat));
    CHECK(flat.m_BaseColor.R()==.375f);
    CHECK_THROWS(graph.Serialize());
}

TEST_CASE("A saved parameter graph controls the live material and can be flattened or discarded","[Editor][MaterialGraph]")
{
    using namespace Ant::Serialization;
    LevelFixture fixture(false);
    EditorContext editor;
    Ok(editor.CreateProject(fixture.path/"Graph.antproject",false,GameTemplate::ThirdPerson));
    auto& viewer=editor.AssetViewer();
    constexpr auto source="asset://Game/Starter/Bronze.antmat";
    Ok(viewer.Open(source));
    REQUIRE(viewer.GraphEditable());
    CHECK(viewer.GraphSource().empty());
    const auto original=viewer.Appearance();
    auto graph=viewer.ReadGraph();
    graph.m_OutputX+=30;
    Ok(viewer.PreviewGraph(graph));
    CHECK(viewer.IsDirty());
    CHECK(viewer.Appearance()==original);
    viewer.RevertMaterial();
    CHECK_FALSE(viewer.IsDirty());
    const auto node=graph.Add(GraphOp::Scalar,250,230);
    graph.Find(node)->m_Value[0]=.625f;
    graph.Find(node)->m_Label="Weight";
    Ok(graph.Connect(node,0,int(MaterialPin::Roughness)));
    const auto texture=graph.Add(GraphOp::Texture,100,130);
    const auto& assets=editor.GetAssetBrowserModel().GetEntries();
    const auto item=std::ranges::find(assets,"asset://Game/Starter/CastColor.anttex",&EditorAssetEntry::m_AssetPathText);
    REQUIRE(item!=assets.end());
    graph.Find(texture)->m_Texture=Ant::Asset::AssetReference::FromIdAndPath(item->m_Data.m_Id,item->m_Data.m_Path,item->m_Type);
    Ok(graph.Connect(texture,0,int(MaterialPin::AlbedoMap)));
    Ok(viewer.PreviewGraph(graph));
    CHECK_FALSE(viewer.PreviewMaterial(original));
    CHECK(viewer.Appearance().roughness==.625f);
    const auto serial=graph.Serialize();
    CHECK(viewer.GraphSource()==serial);
    const auto pending=viewer.Appearance();
    viewer.RequestClose();
    CHECK(viewer.HasSavePrompt());
    viewer.CancelNavigation();
    graph.m_Pins[0]=9000;
    CHECK_FALSE(viewer.PreviewGraph(graph));
    CHECK(viewer.GraphSource()==serial);
    Ok(viewer.SaveMaterial());
    REQUIRE_FALSE(viewer.IsDirty());
    Ok(viewer.Open(source));
    CHECK(viewer.m_ShowGraph);
    CHECK(viewer.ReadGraph().Serialize()==serial);
    CHECK(viewer.Appearance()==pending);
    Ok(viewer.FlattenGraph());
    REQUIRE(viewer.IsDirty());
    viewer.RevertMaterial();
    CHECK(viewer.GraphSource()==serial);
    Ok(viewer.FlattenGraph());
    Ok(viewer.SaveMaterial());
    Ok(viewer.Open(source));
    CHECK(viewer.GraphSource().empty());
    CHECK(viewer.Appearance()==pending);
    CHECK_FALSE(editor.GetDocument().IsDirty());
}

TEST_CASE("Actor filters match whole query groups and exclude negative terms across fields","[Editor][Outliner]")
{
    using Filter=EditorContentQuery;
    constexpr auto scope=Filter::Scope::Actors;
    const Filter::ActorRow crate{"Cargo 01","Rigid body","Arena/Racks","item008","StaticMeshComponent\nRigidBodyComponent",
        "asset://Game/Starter/Cargo.antmesh","asset://Game/Surface/Copper.antmat",true,false,true,false,true};
    const Filter::ActorRow lamp{"West light","Spot light","Arena/Key","item009","SpotLightComponent",
        "","",false,true,false,true,false};
    CHECK(Filter("type:mesh folder:arena material:copper selected:yes -hidden:yes",scope).MatchesActor(crate));
    CHECK(Filter("name:\"Cargo 01\" component:body -type:light",scope).MatchesActor(crate));
    CHECK_FALSE(Filter("-cargo",scope).MatchesActor(crate));
    CHECK_FALSE(Filter("arena -rigid",scope).MatchesActor(crate));
    CHECK_FALSE(Filter("type:light",scope).MatchesActor(crate));
    CHECK(Filter("folder:racks -name:cargo, hidden:yes type:light",scope).MatchesActor(lamp));
    CHECK(Filter("id:008 locked:yes mesh:Cargo uses:copper",scope).MatchesActor(crate));
    CHECK_FALSE(Filter("uses:Cargo -locked:yes",scope).MatchesActor(crate));
    CHECK_FALSE(Filter("type:light -folder:arena",scope).MatchesActor(lamp));
    CHECK(Filter("material:x",scope).NeedsComponents());
    CHECK(Filter("id:q",scope).NeedsIdentity());
    CHECK_FALSE(Filter("name:light",scope).NeedsComponents());
}

TEST_CASE("Studio geometry, lights and navigation are per tab and never author the selected mesh", "[Editor][Studio]")
{
    LevelFixture fixture(false);
    EditorContext context;
    Ok(context.CreateProject(fixture.path/"Swatches.antproject",false,GameTemplate::ThirdPerson));
    Ok(context.SelectActors(std::array{std::string("Cargo 1")}));
    const auto& world=context.GetWorld();
    const auto id=context.GetDocument().GetSelectedActorId();
    const auto revision=world.GetMutationRevision();
    const auto ledger=context.GetDocument().GetCanonicalScene().GetValue();
    const auto* crate=world.GetSceneObjectRegistry().ResolveActor(id).m_Actor;
    REQUIRE(crate);
    const auto* mesh=crate->GetComponent<StaticMeshComponent>();
    REQUIRE(mesh);
    const auto oldSurface=mesh->GetMaterialReference();
    const auto handle=mesh->GetLoadedStaticMeshHandle();
    const auto geometry=context.GetAssetManager().ResolveStaticMesh(handle);
    const auto leases=context.GetAssetManager().GetReferenceCountForTesting(handle);
    REQUIRE(geometry);
    auto& viewer=context.AssetViewer();
    constexpr auto material="asset://Game/Starter/Bronze.antmat";
    Ok(viewer.Open(material));
    const auto snapshot=viewer.Appearance();
    const auto* resolver=viewer.OverrideResolver();
    REQUIRE(resolver);
    auto generation=resolver->GetMutationRevision();
    std::set<std::size_t> sizes;
    const auto* sphere=viewer.Mesh();
    for(auto shape:{MaterialShape::Box,MaterialShape::Cylinder,MaterialShape::Plane,
                    MaterialShape::Sphere,MaterialShape::Selected})
    {
        Ok(viewer.SetShape(shape));
        CHECK(viewer.Shape()==shape);
        CHECK(viewer.Mesh()->Validate().IsValid());
        sizes.insert(viewer.Mesh()->GetVertexCount());
        CHECK(viewer.Material());
        CHECK(viewer.Appearance()==snapshot);
        CHECK_FALSE(viewer.IsDirty());
        CHECK(resolver->GetMutationRevision()!=generation);
        generation=resolver->GetMutationRevision();
    }
    CHECK(sizes.size()==5);
    Ok(viewer.SetShape(MaterialShape::Sphere));
    CHECK(viewer.Mesh()==sphere);
    Ok(viewer.SetShape(MaterialShape::Selected));
    REQUIRE(viewer.Mesh()==geometry.Get());
    CHECK_FALSE(viewer.SetShape(MaterialShape(90)));
    CHECK(viewer.Mesh()==geometry.Get());
    for(auto rig:{StudioLight::Neutral,StudioLight::Cool,StudioLight::Soft,StudioLight::Warm})
    {
        Ok(viewer.SetLightPreset(rig));
        CHECK(viewer.LightPreset()==rig);
        CHECK_FALSE(viewer.IsDirty());
        CHECK(viewer.Appearance()==snapshot);
    }
    viewer.SetKeyLight(32,6.25f);
    viewer.ShowFloor(false);
    viewer.m_Elevation=22;
    Ok(viewer.Open("asset://Game/Starter/Kestrel.antmesh"));
    CHECK_FALSE(viewer.SetShape(MaterialShape::Box));
    CHECK(viewer.LightPreset()==StudioLight::Neutral);
    Ok(viewer.Open(material));
    CHECK(viewer.Shape()==MaterialShape::Selected);
    CHECK(viewer.Mesh()==geometry.Get());
    CHECK(viewer.LightPreset()==StudioLight::Warm);
    CHECK(viewer.m_LightAngle==32);
    CHECK(viewer.m_KeyStrength==6.25f);
    CHECK(viewer.m_Elevation==22);
    CHECK_FALSE(viewer.HasFloor());
    CHECK(viewer.Appearance()==snapshot);
    auto changed=snapshot;
    changed.roughness=.31f;
    Ok(viewer.PreviewMaterial(changed));
    Ok(viewer.SetShape(MaterialShape::Cylinder));
    CHECK(viewer.IsDirty());
    CHECK(viewer.Appearance()==changed);
    viewer.RevertMaterial();
    Ok(viewer.SetLevelPreview(true));
    CHECK_FALSE(viewer.SetLightPreset(StudioLight::Cool));
    CHECK_FALSE(viewer.SetShape(MaterialShape::Plane));
    Ok(viewer.SetLevelPreview(false));
    CHECK(viewer.Shape()==MaterialShape::Cylinder);
    viewer.RequestClose();
    Ok(viewer.Advance(.016));
    CHECK(context.GetAssetManager().GetReferenceCountForTesting(handle)==leases);
    CHECK(world.GetMutationRevision()==revision);
    CHECK(context.GetDocument().GetCanonicalScene().GetValue()==ledger);
    CHECK(mesh->GetMaterialReference()==oldSurface);
    CHECK_FALSE(context.GetDocument().IsDirty());
}

TEST_CASE("Camera pilot keeps drafts private and commits lens and pose in one undo step","[Editor][CameraPilot]")
{
    LevelFixture fixture(false);
    EditorContext context;
    Ok(context.CreateProject(fixture.path/"Lenses.antproject",false,GameTemplate::ThirdPerson));
    auto& doc=context.GetDocument();
    const auto select=[&](const char* which){Ok(context.SelectActors(std::array{std::string(which)}));};
    select("Cargo 1");
    CHECK_FALSE(EditorCameraPilot::FromSelection(context));
    select("Camera");
    const auto actor=doc.GetSelectedActorId();
    const auto before=doc.GetCanonicalScene().GetValue();
    const auto revision=context.GetWorld().GetMutationRevision();
    auto entry=EditorCameraPilot::FromSelection(context);
    REQUIRE(entry);
    auto pilot=entry.GetValue();
    REQUIRE(pilot.Current(context));
    CHECK_FALSE(pilot.Changed());
    pilot.pose.SetLocation(pilot.pose.GetLocation()+Vector3(.5,1.25,.125));
    pilot.pose.SetRotation((pilot.pose.GetRotation()*Quaternion::FromAxisAngleDegrees(Vector3::UnitZ(),35.)).Normalized());
    pilot.fov=37.5;
    pilot.format=2;
    CHECK(pilot.Changed());
    CHECK(pilot.Travel()>1.3);
    CHECK(doc.GetCanonicalScene().GetValue()==before);
    CHECK(context.GetWorld().GetMutationRevision()==revision);
    CHECK_FALSE(doc.IsDirty());
    select("Sun");
    CHECK_FALSE(pilot.Apply(context));
    select("Camera");
    context.SceneView().m_Locked.insert(actor);
    CHECK_FALSE(pilot.Apply(context));
    context.SceneView().m_Locked.clear();
    auto invalid=pilot;
    invalid.fov=180.;
    CHECK_FALSE(invalid.Apply(context));
    invalid=pilot;
    invalid.format=100;
    CHECK_FALSE(invalid.Apply(context));
    CHECK_FALSE(doc.IsTransactionActive());
    CHECK_FALSE(doc.IsDirty());
    Ok(pilot.Apply(context));
    CHECK(doc.IsDirty());
    CHECK_FALSE(pilot.Current(context));
    CHECK_FALSE(pilot.Apply(context));
    auto after=doc.GetCanonicalScene().GetValue();
    auto current=EditorCameraPilot::FromSelection(context);
    REQUIRE(current);
    CHECK(std::abs(current.GetValue().Aspect()-2.39)<1.e-6);
    CHECK(std::abs(current.GetValue().fov-37.5)<1.e-6);
    CHECK(current.GetValue().pose.IsNearlyEqual(pilot.pose,1.e-6));
    Ok(doc.Undo());
    CHECK_FALSE(doc.IsDirty());
    CHECK(doc.GetCanonicalScene().GetValue()==before);
    Ok(doc.Redo());
    CHECK(doc.GetCanonicalScene().GetValue()==after);
    Ok(doc.Save());
    Ok(doc.Reopen());
    select("Camera");
    auto reloaded=EditorCameraPilot::FromSelection(context);
    REQUIRE(reloaded);
    CHECK(reloaded.GetValue().pose.IsNearlyEqual(pilot.pose,1.e-6));
    CHECK(std::abs(reloaded.GetValue().Aspect()-2.39)<1.e-6);
    CHECK(std::abs(reloaded.GetValue().fov-37.5)<1.e-6);
    pilot.Reset();
    CHECK_FALSE(pilot.Changed());
}

TEST_CASE("Isolating a selection retains lighting and restores previous hidden actors","[Editor][Outliner]")
{
    LevelFixture fixture(false);
    EditorContext editor;
    Ok(editor.CreateProject(fixture.path/"Isolation.antproject",false,GameTemplate::ThirdPerson));
    auto& document=editor.GetDocument();
    const auto scene=document.GetCanonicalScene();
    const auto original=editor.GetWorld().GetMutationRevision();
    auto& state=editor.SceneView();
    const auto id=[&](const char* actor){
        Ok(editor.SelectActors(std::array{std::string(actor)}));
        return document.GetSelectedActorId();
    };
    const auto camera=id("Camera"),sun=id("Sun"),sky=id("Sky"),player=id("Player");
    const auto crate2=id("Cargo 2"),crate=id("Cargo 1");
    state.m_Hidden={sky,crate,crate2};
    const auto hidden=state.m_Hidden;
    Ok(editor.ToggleIsolation());
    REQUIRE(state.Isolated());
    CHECK_FALSE(state.m_Hidden.contains(crate));
    CHECK_FALSE(state.m_Hidden.contains(camera));
    CHECK_FALSE(state.m_Hidden.contains(sun));
    CHECK(state.m_Hidden.contains(sky));
    CHECK(state.m_Hidden.contains(player));
    CHECK(state.m_Hidden.contains(crate2));
    CHECK(editor.CanEditSelection());
    state.m_Hidden.erase(crate2);
    Ok(editor.ToggleIsolation());
    CHECK_FALSE(state.Isolated());
    CHECK(state.m_Hidden==hidden);
    Ok(editor.ToggleIsolation());
    state.RevealAll();
    CHECK_FALSE(state.Isolated());
    CHECK(state.m_Hidden.empty());
    CHECK(editor.GetWorld().GetMutationRevision()==original);
    CHECK(document.GetCanonicalScene().GetValue()==scene.GetValue());
    CHECK_FALSE(document.IsDirty());
    editor.GetSelection().Clear();
    CHECK_FALSE(editor.ToggleIsolation());
}

TEST_CASE("A transform gesture reserves the level but never rolls back an unrelated edit","[Editor][Gesture]")
{
    LevelFixture fixture(false);
    EditorContext editor;
    Ok(editor.CreateProject(fixture.path/"Gestures.antproject",false,GameTemplate::ThirdPerson));
    auto& doc=editor.GetDocument();
    Ok(editor.SelectActors(std::array{std::string("Cargo 1")}));
    auto* actor=editor.GetWorld().ResolveActor(editor.GetSelection().GetSelectedActor());
    REQUIRE(actor);
    const auto original=actor->GetActorTransform();
    auto desired=original;
    desired.SetLocation(original.GetLocation()+Vector3(.5,0,0));
    const auto id=actor->GetSceneObjectId();
    const std::array edits{EditorActorTransform{id,desired}};
    const auto selection=doc.GetSelectedActorIds();
    const auto image=doc.GetCanonicalScene();
    REQUIRE(image);

    Ok(doc.BeginTransformGesture());
    REQUIRE(doc.IsTransactionActive());
    editor.SetTransformPreview(edits);
    CHECK_FALSE(doc.SetTransform(id,desired));
    CHECK_FALSE(doc.CreateActor("Other"));
    CHECK_FALSE(doc.Save());
    CHECK_FALSE(editor.Play(true));
    CHECK_FALSE(doc.CommitTransaction());
    CHECK_FALSE(doc.IsDirty());
    CHECK(doc.GetCanonicalScene().GetValue()==image.GetValue());
    Ok(doc.CancelTransaction());
    CHECK_FALSE(doc.IsTransactionActive());
    CHECK(editor.GetTransformPreview().empty());
    CHECK(doc.GetSelectedActorIds()==selection);
    CHECK(actor->GetActorTransform().HasSameMatrix(original));

    Ok(doc.BeginTransformGesture());
    editor.SceneView().m_Locked.insert(id);
    CHECK_FALSE(doc.CommitTransformGesture(edits));
    Ok(doc.CancelTransaction());
    editor.SceneView().m_Locked.clear();
    Ok(doc.BeginTransformGesture());
    editor.GetSelection().Clear();
    CHECK_FALSE(doc.CommitTransformGesture(edits));
    Ok(doc.CancelTransaction());
    Ok(editor.SelectActors(std::array{std::string("Cargo 1")}));

    Ok(doc.BeginTransformGesture());
    Ok(doc.CommitTransformGesture(edits));
    REQUIRE(doc.CanUndo());
    CHECK_FALSE(doc.IsTransactionActive());
    CHECK(actor->GetActorTransform().HasSameMatrix(desired));
    Ok(doc.Undo());
    CHECK_FALSE(doc.IsDirty());
    CHECK(doc.CanRedo());
    Ok(doc.BeginTransformGesture());
    editor.SetTransformPreview(edits);
    Ok(doc.CancelTransaction());
    CHECK(doc.CanRedo());
    CHECK_FALSE(doc.IsDirty());
    Ok(doc.Redo());
    Ok(doc.Undo());

    Ok(doc.BeginTransformGesture());
    const auto changed=original.GetLocation()+Vector3(0,2,0);
    actor->SetActorLocation(changed);
    CHECK_FALSE(doc.CommitTransformGesture(edits));
    Ok(doc.CancelTransaction());
    CHECK(actor->GetActorLocation().Equals(changed,1.e-12));
    CHECK(doc.IsDirty());
}

TEST_CASE("In-level material inspection isolates bindings, camera navigation and revert","[Editor][AssetViewer][LevelMaterial]")
{
    LevelFixture temporary(false);
    EditorContext editor;
    Ok(editor.CreateProject(temporary.path/"Display.antproject",false,GameTemplate::ThirdPerson));
    auto& doc=editor.GetDocument();
    Ok(editor.SelectActors(std::array{std::string("Cargo 1")}));
    const auto serial=doc.GetCanonicalScene();
    REQUIRE(serial);
    const auto ids=doc.GetSelectedActorIds();
    const auto revision=editor.GetWorld().GetMutationRevision();
    const auto loaded=editor.GetAssetManager().GetLoadedCount();
    auto& viewer=editor.AssetViewer();
    CHECK_FALSE(viewer.SetLevelPreview(true));
    Ok(viewer.Open("asset://Game/Starter/AlloyColor.anttex"));
    CHECK_FALSE(viewer.SetLevelPreview(true));
    constexpr auto source="asset://Game/Starter/Bronze.antmat";
    Ok(viewer.Open(source));
    REQUIRE_FALSE(viewer.InLevel());
    CHECK(&editor.GetViewportWorld()!=&editor.GetWorld());
    const auto original=viewer.Appearance();
    auto edited=original;
    edited.roughness=.925f;
    edited.color={.12f,.88f,.34f,1.f};
    Ok(viewer.PreviewMaterial(edited));
    CHECK_FALSE(viewer.LevelOverride().surface);
    viewer.RequestLevelPreview(true);
    CHECK_FALSE(viewer.InLevel());
    Ok(viewer.Advance(0));
    REQUIRE(viewer.InLevel());
    CHECK(&editor.GetViewportWorld()==&editor.GetWorld());
    REQUIRE(viewer.UserCount()>0);
    CHECK_FALSE(viewer.UserLabel(0).empty());
    CHECK_FALSE(viewer.FrameUser(viewer.UserCount()));
    const auto& resolver=editor.GetViewportAssetResolver();
    const auto overlay=viewer.LevelOverride();
    REQUIRE(overlay.surface);
    const auto material=editor.GetAssetManager().ResolveMaterial(overlay.handle);
    REQUIRE(material);
    const auto version=resolver.GetMutationRevision();
    CHECK(resolver.ResolveMaterial(overlay.handle)==overlay.surface);
    CHECK(overlay.surface.Get()==viewer.Material());
    CHECK(overlay.surface!=material);
    CHECK(material->GetSurfaceParameters().m_Roughness==original.roughness);
    viewer.UpdateCamera(920,500);
    const auto initial=viewer.Camera().m_WorldTransform;
    REQUIRE(viewer.FrameUser(0));
    CHECK(viewer.FocusedUser()==0);
    viewer.OrbitLevel(28,-14,1);
    viewer.Pan(15,20);
    viewer.UpdateCamera(920,500);
    CHECK_FALSE(initial.HasSameMatrix(viewer.Camera().m_WorldTransform));
    viewer.Reframe();
    viewer.UpdateCamera(920,500);
    CHECK(initial.HasSameMatrix(viewer.Camera().m_WorldTransform));
    CHECK_FALSE(viewer.FocusedUser());
    viewer.CompareSaved(true);
    CHECK(viewer.ComparingSaved());
    CHECK(resolver.GetMutationRevision()>version);
    CHECK(resolver.ResolveMaterial(overlay.handle)==material);
    viewer.CompareSaved(false);
    CHECK(resolver.ResolveMaterial(overlay.handle)==overlay.surface);
    viewer.RevertMaterial();
    CHECK_FALSE(viewer.IsDirty());
    CHECK(resolver.ResolveMaterial(overlay.handle)==material);
    CHECK(editor.GetWorld().GetMutationRevision()==revision);
    CHECK(doc.GetSelectedActorIds()==ids);
    CHECK(doc.GetCanonicalScene().GetValue()==serial.GetValue());
    CHECK_FALSE(doc.IsDirty());
    Ok(viewer.PreviewMaterial(edited));
    Ok(viewer.SaveMaterial());
    CHECK_FALSE(viewer.LevelOverride().surface);
    CHECK(resolver.ResolveMaterial(overlay.handle)->GetSurfaceParameters().m_Roughness==edited.roughness);
    viewer.RequestLevel();
    Ok(viewer.Advance(0));
    CHECK_FALSE(viewer.Active());
    CHECK(editor.GetAssetManager().GetLoadedCount()==loaded);
    CHECK(doc.GetSelectedActorIds()==ids);
    CHECK(doc.GetCanonicalScene().GetValue()==serial.GetValue());
    CHECK_FALSE(doc.IsDirty());
    Ok(viewer.Open(source));
    CHECK(viewer.InLevel());
    CHECK(viewer.Appearance()==edited);
}

TEST_CASE("Material edits are staged, confirmed, rebound and protected against external updates","[Editor][AssetViewer][Materials]")
{
    LevelFixture temporary(false);
    EditorContext editor;
    Ok(editor.CreateProject(temporary.path/"Studio.antproject",false,GameTemplate::ThirdPerson));
    auto& doc=editor.GetDocument();
    const auto savedScene=doc.GetCanonicalScene();
    REQUIRE(savedScene);
    constexpr auto source="asset://Game/Starter/Bronze.antmat";
    auto& viewer=editor.AssetViewer();
    Ok(viewer.Open(source));
    REQUIRE(viewer.Editable());
    const auto original=viewer.Appearance();
    const auto path=viewer.Entry().m_Path;
    const auto read=[&]{
        std::ifstream stream(path,std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(stream),std::istreambuf_iterator<char>());
    };
    const auto initial=read();
    REQUIRE_FALSE(initial.empty());
    auto edit=original;
    edit.roughness=.2f;edit.metallic=.515f;edit.normalScale=.45f;edit.color[1]=.83f;
    Ok(viewer.PreviewMaterial(edit));
    CHECK(viewer.IsDirty());
    CHECK(viewer.Appearance()==edit);
    CHECK(read()==initial);
    viewer.RequestClose();
    Ok(viewer.Advance(.01));
    REQUIRE(viewer.HasSavePrompt());
    viewer.CancelNavigation();
    CHECK(viewer.Active());
    CHECK(viewer.IsDirty());
    viewer.RevertMaterial();
    CHECK_FALSE(viewer.IsDirty());
    CHECK(viewer.Appearance()==original);
    auto invalid=original;
    invalid.roughness=2;
    CHECK_FALSE(viewer.PreviewMaterial(invalid));
    CHECK_FALSE(viewer.IsDirty());
    Ok(viewer.PreviewMaterial(edit));
    viewer.Request("asset://Game/Starter/TreadColor.anttex");
    Ok(viewer.Advance(.01));
    CHECK(viewer.HasSavePrompt());
    Ok(viewer.SaveMaterial());
    REQUIRE_FALSE(viewer.IsDirty());
    REQUIRE(viewer.Material());
    CHECK(viewer.Appearance()==edit);
    CHECK(read()!=initial);
    Ok(viewer.Advance(.01));
    REQUIRE(viewer.Texture());
    Ok(viewer.Open(source));
    CHECK(viewer.Appearance()==edit);
    CHECK(doc.GetCanonicalScene().GetValue()==savedScene.GetValue());
    CHECK_FALSE(doc.IsDirty());
    Ok(viewer.PreviewMaterial(original));
    const auto changed=read()+"\n";
    {std::ofstream out(path,std::ios::binary);out<<changed;}
    CHECK_FALSE(viewer.SaveMaterial());
    CHECK(read()==changed);
    REQUIRE(viewer.IsDirty());
    viewer.RequestClose();
    viewer.RevertMaterial();
    Ok(viewer.Advance(0));
    CHECK_FALSE(viewer.Active());
}

#if defined(_WIN32)
TEST_CASE("Project covers round trip padded BGRA rows and reject corrupt files","[Editor][Projects][Cover]")
{
    LevelFixture fixture(false);
    using Ant::Editor::ViewportCapture;
    constexpr std::array<std::uint8_t,24> pixels{0,0,255,0,0,255,0,12,9,9,9,9,
                                                255,0,0,0,255,255,255,255,9,9,9,9};
    const auto input=std::as_bytes(std::span(pixels));
    REQUIRE_FALSE(SaveEditorCapture(fixture.path,ViewportCapture::ProjectCover,4,2,12,input));
    auto preview=SaveEditorCapture(fixture.path,ViewportCapture::ProjectPreview,2,2,12,input);
    REQUIRE(preview);
    CHECK(LoadEditorCover(fixture.path).m_Width==2);
    auto path=SaveEditorCapture(fixture.path,ViewportCapture::ProjectCover,2,2,12,input);
    REQUIRE(path);
    const auto image=LoadEditorCover(fixture.path);
    CHECK(image.m_Width==2);
    CHECK(image.m_Height==2);
    CHECK(image.m_Pixels==std::vector<std::uint8_t>{255,0,0,255,0,255,0,255,0,0,255,255,255,255,255,255});
    CHECK(path.GetValue()!=preview.GetValue());
    REQUIRE(SaveEditorCapture(fixture.path,ViewportCapture::ProjectPreview,1,1,12,input.first(12)));
    CHECK(LoadEditorCover(fixture.path).m_Pixels==image.m_Pixels);
    {std::ofstream output(path.GetValue(),std::ios::binary); output<<"This is a malformed file, no pixels here";}
    CHECK(LoadEditorCover(fixture.path).m_Pixels.empty());
    REQUIRE(SaveEditorCapture(fixture.path,ViewportCapture::ProjectCover,2,2,12,input));
    CHECK(LoadEditorCover(fixture.path).m_Pixels==image.m_Pixels);
}
#endif

TEST_CASE("Edit history restores only retained states of the active level","[Editor][History]")
{
    LevelFixture fixture(false);
    EditorContext editor;
    Ok(editor.CreateProject(fixture.path/"History.antproject"));
    auto& doc=editor.GetDocument();
    const auto id=doc.GetSceneId();
    REQUIRE(doc.History().size()==1);
    const auto start=doc.History().front();
    CHECK(start.m_bCurrent);
    CHECK(start.m_bSaved);
    const auto actor=doc.GetSelectedActorId();
    Ok(doc.CreateFolder("Helpers"));
    Ok(doc.MoveToFolder(std::array{actor},"Helpers"));
    Ok(doc.RenameActor(actor,"New camera"));
    const auto end=doc.History();
    REQUIRE(end.size()==4);
    CHECK(end[1].m_Label=="Create folder");
    CHECK(end[2].m_Label=="Organize actors");
    CHECK(end[3].m_Label=="Rename actor");
    CHECK(end[3].m_bCurrent);
    CHECK_FALSE(doc.RestoreHistory(Ant::Guid::NewGuid(),start.m_Version));
    Ok(doc.RestoreHistory(id,start.m_Version));
    CHECK_FALSE(doc.IsDirty());
    CHECK(doc.GetFolders().empty());
    Ok(doc.RestoreHistory(id,end[3].m_Version));
    CHECK(doc.GetActorFolders().size()==1);
    Ok(doc.Save());
    CHECK(doc.History().back().m_bSaved);
    Ok(doc.RestoreHistory(id,end[1].m_Version));
    Ok(doc.CreateActor("Other"));
    CHECK_FALSE(doc.CanRedo());
    CHECK_FALSE(doc.RestoreHistory(id,end[3].m_Version));
    CHECK(doc.History().back().m_bCurrent);
}

TEST_CASE("Per-level views survive reloading and reject corrupt or competing writes","[Editor][Views]")
{
    LevelFixture temporary(false);
    const auto project=temporary.path/"Views.antproject";
    EditorContext editor;
    Ok(editor.CreateProject(project));
    auto& doc=editor.GetDocument();
    const auto image=doc.GetCanonicalScene();
    REQUIRE(image);
    const auto path=project.parent_path()/"Saved/Editor/Views"/(doc.GetSceneId().ToString()+".json");
    const auto revision=editor.GetWorld().GetMutationRevision();
    editor.LoadViewSettings();
    CHECK_FALSE(fs::exists(path));
    const EditorSceneViewState::Camera view{
        Transform({0,10,14},Quaternion::FromAxisAngleDegrees(Vector3::RightVector(),35),{1,1,1}),
        Transform::Identity(),{-.7,.5,0},12.5,10,52,.05,500,1};
    auto& state=editor.SceneView();
    state.m_Bookmarks[3]=view;
    state.m_ViewNames[3]="North gate";
    state.m_OpeningView=view;
    Ok(editor.SaveViewSettings());
    REQUIRE(fs::exists(path));
    CHECK_FALSE(doc.IsDirty());
    CHECK(editor.GetWorld().GetMutationRevision()==revision);
    CHECK(doc.GetCanonicalScene().GetValue()==image.GetValue());
    const auto reopen=[&](EditorContext& target) {
        REQUIRE(target.OpenProject(project).IsValid());
        Ok(target.GetDocument().OpenStartup());
        target.LoadViewSettings();
    };
    EditorContext other;
    reopen(other);
    auto& restored=other.SceneView();
    INFO(restored.m_ViewIssue);
    REQUIRE(restored.m_ViewIssue.empty());
    REQUIRE(restored.m_OpeningView);
    REQUIRE(restored.m_Bookmarks[3]);
    CHECK(restored.m_OpeningView->m_Pose.IsNearlyEqual(view.m_Pose));
    CHECK(restored.m_ViewNames[3]=="North gate");
    CHECK(restored.m_Bookmarks[3]->m_Projection==1);
    CHECK(restored.m_Bookmarks[3]->m_OrthoHeight==10);
    CHECK(restored.m_Bookmarks[3]->m_Pivot.Equals(view.m_Pivot,1.e-8));
    restored.m_ViewNames[3]="Gate A";
    Ok(other.SaveViewSettings());
    state.m_ViewNames[3]="Gate B";
    CHECK_FALSE(editor.SaveViewSettings());
    reopen(editor);
    CHECK(editor.SceneView().m_ViewNames[3]=="Gate A");
    const std::string bad=R"({"Version":100,"Slots":[11]})";
    {std::ofstream output(path,std::ios::binary);output<<bad;}
    reopen(editor);
    CHECK_FALSE(editor.SceneView().m_ViewIssue.empty());
    CHECK_FALSE(editor.SceneView().m_Bookmarks[3]);
    CHECK_FALSE(editor.SaveViewSettings());
    std::ifstream input(path,std::ios::binary);
    const std::string bytes{std::istreambuf_iterator<char>(input),std::istreambuf_iterator<char>()};
    CHECK(bytes==bad);
}

TEST_CASE("Keeping physics transforms validates the paused frame and commits one reversible edit",
          "[Editor][LevelSimulation]")
{
    LevelFixture fixture(false);
    EditorContext editor;
    Ok(editor.CreateProject(fixture.path/"Physics.antproject"));
    auto& doc=editor.GetDocument();
    Ok(doc.NewLevel(EditorSceneDocument::LevelTemplate::Basic));
    const auto add=[&](double x){
        auto cube=MakePlacement(editor,"Physics Cube");
        REQUIRE(cube);
        Ok(cube.GetValue().Commit(editor,cube.GetValue().Pose({x,0,3},Vector3::UpVector(),0,false,0)));
        return doc.GetSelectedActorId();
    };
    // Save As creates a distinct scene and remaps its objects. Capture IDs in the new scene.
    Ok(doc.SaveAs(fixture.path/"Content/Scenes/Drop.antscene"));
    const auto left=add(-2),middle=add(0),right=add(2);
    Ok(doc.Save());
    const auto at=[&](SceneObjectId id){
        const auto* actor=editor.GetWorld().GetSceneObjectRegistry().ResolveActor(id).m_Actor;
        REQUIRE(actor);
        return actor->GetActorLocation().Z();
    };
    const auto start=at(left);
    const auto before=doc.History().size();
    CHECK_FALSE(editor.ReviewSimulation());
    Ok(editor.Play(true));
    CHECK_FALSE(editor.ReviewSimulation());
    Ok(editor.TickPlay(.2));
    editor.PausePlay(true);
    auto previous=editor.ReviewSimulation();
    REQUIRE(previous);
    CHECK(previous.GetValue().m_Bodies.size()==3);
    editor.StepPlay();
    CHECK_FALSE(editor.ReviewSimulation());
    Ok(editor.TickPlay(.1));
    CHECK_FALSE(editor.KeepSimulation(previous.GetValue(),std::array{left}));
    CHECK(at(left)==start);
    editor.PausePlay(false);
    for(int i=0;i<120;++i) Ok(editor.TickPlay(1./60));
    editor.PausePlay(true);
    editor.SceneView().m_Locked.insert(left);
    editor.SceneView().m_Hidden.insert(middle);
    auto filtered=editor.ReviewSimulation();
    REQUIRE(filtered);
    REQUIRE(filtered.GetValue().m_Bodies.size()==1);
    CHECK(filtered.GetValue().m_Bodies.front().m_Id==right);
    CHECK_FALSE(editor.KeepSimulation(filtered.GetValue(),std::array{left,right}));
    editor.SceneView().m_Locked.clear();
    editor.SceneView().m_Hidden.clear();
    auto ready=editor.ReviewSimulation();
    REQUIRE(ready);
    CHECK_FALSE(editor.KeepSimulation(ready.GetValue(),std::array{right,right}));
    CHECK(editor.IsSimulating());
    CHECK_FALSE(doc.IsDirty());
    for(auto& body:ready.GetValue().m_Bodies) body.m_Simulated=Transform::Identity();
    Ok(editor.KeepSimulation(ready.GetValue(),std::array{left,right}));
    REQUIRE_FALSE(editor.IsPlaying());
    Ok(editor.TickPlay(0));
    CHECK(doc.IsDirty());
    CHECK(at(middle)==start);
    CHECK(std::abs(at(left)-.5)<.02);
    CHECK(std::abs(at(right)-.5)<.02);
    const auto history=doc.History();
    REQUIRE(history.size()==before+1);
    CHECK(history.back().m_Label=="Keep simulated transforms");
    Ok(doc.Undo());
    CHECK_FALSE(doc.IsDirty());
    CHECK(at(left)==start);
    CHECK(at(right)==start);
    Ok(doc.Redo());
    Ok(doc.Save());
    Ok(doc.Reopen());
    CHECK(at(middle)==start);
    CHECK(std::abs(at(left)-.5)<.02);
    CHECK(std::abs(at(right)-.5)<.02);

    Ok(editor.Play(true));
    Ok(editor.TickPlay(.2));
    editor.PausePlay(true);
    CHECK_FALSE(editor.KeepSimulation(previous.GetValue(),std::array{middle}));
    editor.StopPlay();
    Ok(editor.TickPlay(0));
    CHECK_FALSE(doc.IsDirty());
}

TEST_CASE("Level templates and independent physics do not modify the authoring world","[Editor][LevelSimulation]")
{
    const auto root=fs::temp_directory_path()/("AntSimulation-"+Ant::Guid::NewGuid().ToString());
    struct Cleanup {fs::path path; ~Cleanup(){std::error_code ec;fs::remove_all(path,ec);}} cleanup{root};
    EditorContext editor;
    Ok(editor.CreateProject(root/"Test.antproject"));
    auto& doc=editor.GetDocument();
    using Kind=EditorSceneDocument::LevelTemplate;
    Ok(doc.NewLevel(Kind::Daylight));
    CHECK(editor.GetWorld().GetActorCount()==3);
    CHECK(doc.IsDirty());
    CHECK_FALSE(doc.NewLevel(Kind::Basic));
    Ok(doc.NewLevel(Kind::Basic,true));
    REQUIRE(editor.GetWorld().GetActorCount()==4);
    auto cube=MakePlacement(editor,"Physics Cube");
    REQUIRE(cube);
    Ok(cube.GetValue().Commit(editor,cube.GetValue().Pose({1,0,3},Vector3::UpVector(),0,false,0)));
    const auto id=doc.GetSelectedActorId();
    const auto pose=[&](const World& world){
        auto object=world.GetSceneObjectRegistry().ResolveActor(id);
        REQUIRE(object.IsResolved());
        return object.m_Actor->GetActorLocation();
    };
    const auto start=pose(editor.GetWorld());
    Ok(editor.Play(true));
    REQUIRE(editor.IsSimulating());
    editor.PausePlay(true);
    Ok(editor.TickPlay(.2));
    CHECK(pose(editor.GetViewportWorld()).Equals(start,1.e-7));
    editor.StepPlay();
    Ok(editor.TickPlay(.2));
    CHECK(pose(editor.GetViewportWorld()).Z()<start.Z());
    editor.PausePlay(false);
    for(int i=0;i<130;++i) Ok(editor.TickPlay(1./60));
    CHECK(std::abs(pose(editor.GetViewportWorld()).Z()-.5)<.02);
    CHECK(pose(editor.GetWorld()).Equals(start,1.e-7));
    CHECK_FALSE(doc.NewLevel(Kind::Empty,true));
    editor.StopPlay();
    Ok(editor.TickPlay(0));
    CHECK_FALSE(editor.IsSimulating());
    CHECK(pose(editor.GetViewportWorld()).Equals(start,1.e-7));
    CHECK(doc.IsDirty());
    Ok(doc.Undo());
    CHECK(editor.GetWorld().GetActorCount()==4);
    Ok(doc.NewLevel(Kind::Empty,true));
    CHECK(editor.GetWorld().GetActorCount()==0);
}
