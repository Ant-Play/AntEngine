// An ordinary, independently authored Blank project. No gallery rendering paths in the runtime.
#include "EditorContext.h"
#include "EditorGameplaySetup.h"

#include "Actor.h"
#include "EditorAssetViewer.h"
#include "EditorPlacement.h"
#include "ProjectRenderSettings.h"
#include "PointLightComponent.h"
#include "StaticMeshComponent.h"

#include <catch_amalgamated.hpp>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <numbers>
#include <string>
#include <vector>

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
    using Ant::Asset::AssetReference;
    using Ant::Scene::SceneObjectId;
    namespace fs=std::filesystem;

    struct GalleryProject
    {
        fs::path root=fs::temp_directory_path()/("AntGallery-"+Ant::Guid::NewGuid().ToString());
        bool keep=false;
        GalleryProject()
        {
#if defined(_WIN32)
            wchar_t arg[2048]{};
            const auto n=GetEnvironmentVariableW(L"ANT_EDITOR_GALLERY_OUT",arg,2048);
            if(n>=2048) throw std::runtime_error("Gallery path is too long");
            if(n) {root=arg;keep=true;}
#endif
        }
        ~GalleryProject()
        {
            if(!keep) {std::error_code ec;fs::remove_all(root,ec);}
        }
    };

    void Apply(Ant::Status status)
    {
        INFO(status.GetError());
        REQUIRE(status);
    }

    Quaternion X(double angle) {return Quaternion::FromAxisAngleDegrees(Vector3::UnitX(),angle);}
    Quaternion Y(double angle) {return Quaternion::FromAxisAngleDegrees(Vector3::UnitY(),angle);}
    Quaternion Z(double angle) {return Quaternion::FromAxisAngleDegrees(Vector3::UnitZ(),angle);}
    Transform Part(Vector3 p,Vector3 size,Quaternion rotation=Quaternion::Identity()) {return {p,rotation,size};}
}

TEST_CASE("Build a textured two-color finish with an independent polish control","[.][Editor][Glaze]")
{
    using namespace Ant::Serialization;
    using Pin=MaterialPin;
    using Op=GraphOp;
    GalleryProject fixture;
    REQUIRE_FALSE(fs::exists(fixture.root));
    EditorContext context;
    const auto file=fixture.root/"Cobalt.antproject";
    Apply(context.CreateProject(file,false,GameTemplate::ThirdPerson));
    auto& viewer=context.AssetViewer();
    constexpr auto bronze="asset://Game/Starter/Bronze.antmat";
    Apply(viewer.Open(bronze));
    REQUIRE(viewer.GraphEditable());
    const auto baseline=viewer.Appearance();
    MaterialGraph graph;
    graph.m_OutputX=912;
    graph.m_OutputY=109;
    auto add=[&](Op op,float x,float y,const char* name){
        const auto id=graph.Add(op,x,y);
        REQUIRE(id>0);
        graph.Find(id)->m_Label=name;
        return id;
    };
    const auto blue=add(Op::Color,12,20,"Cobalt");
    graph.Find(blue)->m_Value={.018f,.077f,.42f,1};
    const auto teal=add(Op::Color,12,147,"Verdigris");
    graph.Find(teal)->m_Value={.036f,.68f,.47f,1};
    const auto patina=add(Op::Scalar,12,274,"Oxidation");
    graph.Find(patina)->m_Value[0]=.38f;
    const auto mix=add(Op::Mix,307,57,"Mix");
    Apply(graph.Connect(blue,mix,0));
    Apply(graph.Connect(teal,mix,1));
    Apply(graph.Connect(patina,mix,2));
    Apply(graph.Connect(mix,0,int(Pin::BaseColor)));
    const auto metal=add(Op::Scalar,600,172,"Metallic");
    graph.Find(metal)->m_Value[0]=.78f;
    Apply(graph.Connect(metal,0,int(Pin::Metallic)));
    const auto polish=add(Op::Scalar,12,391,"Polish");
    graph.Find(polish)->m_Value[0]=.54f;
    const auto invert=add(Op::OneMinus,307,294,"One Minus");
    Apply(graph.Connect(polish,invert,0));
    Apply(graph.Connect(invert,0,int(Pin::Roughness)));
    const auto finish=add(Op::Scalar,307,476,"Lacquer");
    graph.Find(finish)->m_Value[0]=.71f;
    Apply(graph.Connect(finish,0,int(Pin::Coat)));
    for(int i=0;i<3;++i)
    {
        const int pin=int(Pin::AlbedoMap)+i;
        const auto texture=add(Op::Texture,600,280+i*121.f,MaterialGraph::Name(Pin(pin)));
        graph.Find(texture)->m_Texture=baseline.textures[i];
        Apply(graph.Connect(texture,0,pin));
    }
    Apply(viewer.PreviewGraph(graph));
    REQUIRE(viewer.IsDirty());
    const auto preview=viewer.Appearance();
    CHECK(preview.color!=baseline.color);
    CHECK(std::abs(preview.roughness-.46f)<1e-6f);
    CHECK(preview.textures==baseline.textures);
    Apply(viewer.SaveMaterial());
    EditorContext opened;
    REQUIRE(opened.OpenProject(file).IsValid());
    Apply(opened.GetDocument().OpenStartup());
    auto& restored=opened.AssetViewer();
    Apply(restored.Open(bronze));
    CHECK(restored.m_ShowGraph);
    CHECK(restored.GraphSource()==graph.Serialize());
    CHECK(restored.Appearance()==preview);
    CHECK_FALSE(restored.IsDirty());
}

TEST_CASE("A saved game variant has independent player bindings and keeps the original controls","[.][Editor][PlayerVariant]")
{
    GalleryProject fixture;
    REQUIRE_FALSE(fs::exists(fixture.root));
    const auto file=fixture.root/"Switchback.antproject";
    EditorContext editor;
    Apply(editor.CreateProject(file,false,GameTemplate::ThirdPerson));
    auto& doc=editor.GetDocument();
    const auto oldKey=editor.GetGameplaySceneKey();
    const auto original=doc.GetPath();
    EditorGameplaySetup base;
    Apply(base.Load(editor));
    REQUIRE(base.HasGameplay());
    REQUIRE(base.HasLevel());
    REQUIRE(base.CanWrite());
    Apply(base.Validate(editor));
    Apply(doc.SaveAs(fixture.root/"Content/Scenes/HighPass.antscene"));
    REQUIRE(editor.GetGameplaySceneKey()!=oldKey);
    CHECK_FALSE(editor.UseCurrentLevelAtStartup());
    CHECK_FALSE(base.Save(editor));
    EditorGameplaySetup custom;
    Apply(custom.Load(editor));
    CHECK_FALSE(custom.HasLevel());
    REQUIRE(custom.m_Arm==base.m_Arm);
    REQUIRE(custom.m_Walk==base.m_Walk);
    Apply(editor.SelectActors(std::array{std::string("Player")}));
    custom.m_Player=doc.GetSelectedActorId();
    custom.m_Camera=custom.m_Player;
    CHECK_FALSE(custom.Save(editor));
    Apply(editor.SelectActors(std::array{std::string("Camera")}));
    custom.m_Camera=doc.GetSelectedActorId();
    CHECK(custom.m_Player!=base.m_Player);
    CHECK(custom.m_Camera!=base.m_Camera);
    custom.m_Sprint=custom.m_Walk*.5;
    CHECK_FALSE(custom.Save(editor));
    custom.m_Sprint=7.1;
    custom.m_Walk=4.2;
    custom.m_Arm=4.25;
    custom.m_Shoulder=.58;
    REQUIRE(custom.NeedsHudEntry());
    const auto hud=fixture.root/"Game/presentation.json";
    const auto controls=fixture.root/"Game/gameplay.json";
    auto read=[](const fs::path& path){
        const auto source=Ant::Asset::ReadAssetSourceFile(path);
        REQUIRE(source);
        return source.GetValue();
    };
    const auto oldHud=read(hud);
    const auto oldControls=read(controls);
    {std::ofstream stream(hud,std::ios::binary|std::ios::app);stream<<" ";}
    CHECK_FALSE(custom.Save(editor));
    CHECK(read(controls)==oldControls);
    CHECK(read(hud)==oldHud+" ");
    {std::ofstream stream(hud,std::ios::binary|std::ios::trunc);stream<<oldHud;}
    auto stale=custom;
    Apply(custom.Save(editor));
    CHECK_FALSE(custom.NeedsHudEntry());
    const auto newHud=read(hud);
    CHECK(newHud.find(oldKey)!=std::string::npos);
    CHECK(newHud.find(editor.GetGameplaySceneKey())!=std::string::npos);
    CHECK(custom.HasLevel());
    CHECK_FALSE(stale.Save(editor));
    Apply(editor.UseCurrentLevelAtStartup());
    EditorGameplaySetup restored;
    Apply(restored.Load(editor));
    CHECK(restored.m_Player==custom.m_Player);
    CHECK(restored.m_Camera==custom.m_Camera);
    CHECK(restored.m_Sprint==custom.m_Sprint);
    CHECK(restored.m_Arm==custom.m_Arm);
    Apply(doc.OpenTab(original));
    Apply(restored.Load(editor));
    CHECK(restored.m_Player==base.m_Player);
    CHECK(restored.m_Camera==base.m_Camera);
    CHECK(restored.m_Arm==base.m_Arm);
    CHECK(restored.m_Walk==base.m_Walk);
    EditorContext reopened;
    REQUIRE(reopened.OpenProject(file).IsValid());
    Apply(reopened.GetDocument().OpenStartup());
    CHECK(reopened.GetDocument().GetPath().filename()=="HighPass.antscene");
    Apply(restored.Load(reopened));
    Apply(restored.Validate(reopened));
    CHECK(restored.m_Player==custom.m_Player);
    CHECK(restored.m_Walk==custom.m_Walk);
    CHECK_FALSE(reopened.GetDocument().IsDirty());
}

TEST_CASE("Build an independent material gallery from Blank and reopen its authored startup level","[.][Editor][Gallery]")
{
    GalleryProject fixture;
    REQUIRE_FALSE(fs::exists(fixture.root));
    const auto file=fixture.root/"Helios.antproject";
    EditorContext editor;
    Apply(editor.CreateProject(file,false,GameTemplate::Blank));
    auto& world=editor.GetWorld();
    auto& doc=editor.GetDocument();
    auto& view=editor.AssetViewer();
    REQUIRE(world.GetActorCount()==3);
    Apply(doc.SaveAs(fixture.root/"Content/Scenes/Atrium.antscene"));

    const auto finish=[&](std::string name,std::array<float,3> color,float metal,float roughness,
                          float coat=0.f,float power=0.f){
        auto material=editor.CreateMaterial("Content/Surfaces/"+name+".antmat");
        REQUIRE(material);
        Apply(view.Open(material.GetValue().GetAssetPath().ToString()));
        auto style=view.Appearance();
        style.color={color[0],color[1],color[2],1};
        style.metallic=metal;style.roughness=roughness;
        style.coat=coat;style.coatRoughness=.16f;
        style.emissive={color[0]*power,color[1]*power,color[2]*power};
        Apply(view.PreviewMaterial(style));
        Apply(view.SaveMaterial());
        view.Reset();
        return material.GetValue();
    };
    const auto porcelain=finish("Calcite",{.78f,.74f,.64f},0,.61f);
    const auto stone=finish("Basalt",{.105f,.125f,.145f},0,.41f);
    const auto slate=finish("Graphite",{.016f,.023f,.034f},.58f,.27f);
    const auto copper=finish("BurnishedCopper",{.91f,.35f,.132f},.86f,.31f,.32f);
    const auto gold=finish("Brass",{.84f,.51f,.18f},.88f,.24f);
    const auto jade=finish("Jade",{.014f,.335f,.293f},.21f,.16f,.94f);
    const auto clay=finish("Terracotta",{.67f,.127f,.043f},.11f,.41f);
    const auto ribbon=finish("LightStrip",{1.f,.53f,.17f},0,.48f,0,4.f);

    auto& lighting=editor.GetLightingPreview();
    (void)lighting.LoadProject(fixture.root);
    REQUIRE(lighting.SelectPreset("Dusk"));
    auto& rig=*lighting.m_Lighting.m_Daylight;
    rig.m_ToSun=Vector3(-.76,-.34,.57).Normalized();
    rig.m_SunColor={1.f,.85f,.64f,1};
    rig.m_SunIntensity=7.25f;
    rig.m_SkyIntensity=.43f;
    rig.m_SkyColor={.59f,.76f,1.f,1};
    rig.m_GroundColor={.23f,.19f,.16f,1};
    rig.m_EnvironmentTint={.94f,.96f,1.f,1};
    rig.m_EnvironmentIntensity=.68f;
    rig.m_EmissiveScale=1;
    lighting.m_Lighting.m_ExposureEV=-.15f;
    Apply(lighting.SavePreset("Gallery",true,false,false));

    Apply(editor.SelectActors(std::array{std::string("Camera")}));
    Apply(doc.SetTransform(doc.GetSelectedActorId(),Part({-7.15,0,2.30},{1,1,1},
        Quaternion(.5,.5,.5,.5)*Y(5))));
    auto primitive=[&](const char* name){
        auto item=MakePlacement(editor,name);
        REQUIRE(item);
        return item.GetValue().mesh;
    };
    const auto block=primitive("Cube"),column=primitive("Cylinder"),sphere=primitive("Sphere");
    std::map<std::string,std::vector<SceneObjectId>> groups;
    std::string folder="Architecture/Deck";
    const auto mesh=[&](std::string label,const AssetReference& shape,const AssetReference& surface,Transform pose){
        Apply(doc.PlaceActor(label,pose,&shape));
        const auto id=doc.GetSelectedActorId();
        const auto* object=world.GetSceneObjectRegistry().ResolveActor(id).m_Actor;
        REQUIRE(object);
        const auto* model=object->GetComponent<Ant::Scene::StaticMeshComponent>();
        REQUIRE(model);
        Apply(doc.SetProperty(model->GetSceneObjectId(),"Material",
            Ant::Reflection::PropertyValue::FromAssetReference(surface.ToSerializedString())));
        groups[folder].push_back(id);
        return id;
    };
    const auto build=[&](std::string label,const AssetReference& surface,std::vector<Transform> parts,
                         Transform pose=Transform::Identity()){
        Apply(doc.PlaceAssembly(label,pose,block,parts,false,surface));
        groups[folder].push_back(doc.GetSelectedActorId());
    };
    auto accent=[&](const char* label,Vector3 position,LinearColor color,float intensity,float range){
        Apply(doc.CreateComponentActor(label,"PointLightComponent",Part(position,{1,1,1})));
        const auto id=doc.GetSelectedActorId();
        const auto* object=world.GetSceneObjectRegistry().ResolveActor(id).m_Actor;
        REQUIRE(object);
        const auto* light=object->GetComponent<Ant::Scene::PointLightComponent>();
        REQUIRE(light);
        const auto key=light->GetSceneObjectId();
        using V=Ant::Reflection::PropertyValue;
        Apply(doc.SetProperty(key,"Color",V::FromLinearColor(color)));
        Apply(doc.SetProperty(key,"Intensity",V::FromFloat(intensity)));
        Apply(doc.SetProperty(key,"Range",V::FromFloat(range)));
        Apply(doc.SetProperty(key,"SourceRadius",V::FromFloat(.15f)));
        groups["Lighting/Exhibits"].push_back(id);
    };
    Apply(doc.BeginTransaction());
    mesh("Lower terrace",block,slate,Part({0,0,-.25},{18,21,.26}));
    std::vector<Transform> tiles;
    for(int u=-4;u<=3;++u) for(int v=-4;v<=4;++v)
        tiles.push_back(Part({2.*u+1.,2.*v,-.067},{1.988,1.988,.134}));
    build("Limestone paving",porcelain,std::move(tiles));
    build("Brass inlays",gold,{Part({-4.7,-1.55,.006},{6.6,.033,.011}),Part({-4.7,1.55,.006},{6.6,.033,.011})});
    build("Terrace steps",stone,{Part({4.24,0,.07},{3.8,15,.14}),Part({4.49,0,.21},{3.3,15,.14}),
        Part({4.74,0,.35},{2.8,15,.14})});

    folder="Architecture/Colonnade";
    for(int side:{-1,1})
    {
        const auto s=double(side);
        const auto suffix=side<0?" West":" East";
        mesh(std::string("Gallery wall")+suffix,block,side<0?clay:porcelain,
             Part({5.1,5.05*s,2.41},{.54,4.65,4.82}));
        std::vector<Transform> uprights;
        for(int k=0;k<8;++k)
            uprights.push_back(Part({-3.+k*1.08,s*6.1,2.7},{.33,.66,5.4}));
        build(std::string("Columns")+suffix,porcelain,std::move(uprights));
        for(int k=0;k<2;++k)
            mesh(std::string("Portal trim")+suffix+std::to_string(k),block,k?gold:slate,
                 Part({4.68,(2.91+.12*k)*s,2.53},{.25,.08,4.42}));
        std::vector<Transform> ribs;
        for(int k=0;k<12;++k)
            ribs.push_back(Part({4.75,(3.55+k*.19)*s,2.49},{.19,.06,4.10},Z(15*s)));
        build(std::string("Acoustic fins")+suffix,side>0?porcelain:clay,std::move(ribs));
    }
    build("Lintels",porcelain,{Part({4.95,0,5.05},{.87,15,.67}),
        Part({-.15,-6.1,5.1},{10.5,1.2,.6}),Part({-.15,6.1,5.1},{10.5,1.2,.6})});
    std::vector<Transform> rails;
    for(int i=0;i<11;++i) rails.push_back(Part({-4.+.8*i,0,5.28},{.12,12,.22}));
    build("Skylight",stone,std::move(rails));

    for(int index:{0,-1,1})
    {
        const auto name=std::string(index==0?"Orbit":index<0?"Helix":"Prism");
        folder="Sculpture/"+name;
        const bool main=index==0;
        const double x=main?-.65:.8,y=index*3.28,diameter=main?3.3:2.;
        mesh(name+" / Plinth",column,slate,Part({x,y,.105},{diameter,diameter,.21}));
        mesh(name+" / Light",column,ribbon,Part({x,y,.23},{diameter*.97,diameter*.97,.044}));
        mesh(name+" / Cap",column,stone,Part({x,y,.31},{diameter,diameter,.12}));
        if(main)
        {
            mesh("Halo",column,gold,Part({x,y,.382},{1.86,1.86,.034}));
            mesh("Diffuser",column,ribbon,Part({x,y,.402},{1.75,1.75,.015}));
            mesh("Solar core",sphere,copper,Part({x,y,1.9},{1.45,1.45,1.45}));
            for(int ring=0;ring<2;++ring)
            {
                std::vector<Transform> segments;
                const double radius=ring?1.43:1.1;
                constexpr int n=52;
                for(int i=0;i<n;++i)
                {
                    const double theta=360.*i/n;
                    segments.push_back(Part(X(theta).RotateVector({0,0,radius}),
                        {ring?.075:.1,2.*radius*std::tan(std::numbers::pi/n)+.005,ring?.042:.068},X(theta)));
                }
                build(ring?"Outer orbit":"Inner orbit",ring?gold:slate,std::move(segments),
                      Part({x,y,1.9},{1,1,1},ring?Z(34)*Y(25):Z(-47)*Y(-34)));
            }
        }
        else if(index<0)
        {
            std::vector<Transform> layers;
            for(int k=0;k<17;++k) layers.push_back(Part({x,y,.44+.124*k},{1.18,.85,.089},Z(11*k)));
            build("Twisted brass",gold,std::move(layers));
            mesh("Helix spine",column,slate,Part({x,y,1.42},{.33,.33,2.1}));
        }
        else
        {
            mesh("Prism base",column,gold,Part({x,y,.6},{.78,.78,.46}));
            mesh("Jade prism",block,jade,Part({x,y,1.58},{1.29,1.29,1.29},X(33)*Y(24)*Z(27)));
        }
    }
    accent("Orbit fill",{-.65,0,.65},{1,.35f,.09f,1},2.f,2.85f);
    accent("Prism kicker",{.97,2.55,2.95},{.2f,.65f,1.f,1},5.6f,4.f);
    accent("Helix key",{-.75,-3.65,2.85},{1.f,.68f,.37f,1},12.f,4.3f);
    Apply(doc.CommitTransaction());
    const auto count=world.GetActorCount();
    CHECK(count>25);
    Apply(doc.Undo());
    CHECK(world.GetActorCount()==3);
    Apply(doc.Redo());
    REQUIRE(world.GetActorCount()==count);
    Apply(doc.CreateFolder("Architecture",0x659dd4));
    Apply(doc.CreateFolder("Sculpture",0xe4af66));
    Apply(doc.CreateFolder("Lighting",0x71b876));
    for(auto& [category,actors]:groups) Apply(doc.MoveToFolder(actors,category));
    Apply(doc.Save());
    Apply(editor.UseCurrentLevelAtStartup());
    const auto authored=doc.GetCanonicalScene();
    REQUIRE(authored);

    EditorContext opened;
    REQUIRE(opened.OpenProject(file).IsValid());
    Apply(opened.GetDocument().OpenStartup());
    CHECK(opened.GetDocument().GetPath().filename()=="Atrium.antscene");
    CHECK(opened.GetWorld().GetActorCount()==count);
    const auto loaded=opened.GetLightingPreview().LoadProject(fixture.root);
    CHECK(loaded.m_ActivePreset=="Gallery");
    // Key the sculptural rings in a separate view track. Pose sampling must never edit the static level.
    auto& timeline=opened.Timeline();
    Apply(timeline.Open(opened));
    Apply(opened.SelectActors(std::array{std::string("Inner orbit"),std::string("Outer orbit"),std::string("Jade prism")}));
    Apply(timeline.KeyActors(opened));
    auto clip=timeline.Data();
    clip.m_LastFrame=180;
    for(std::size_t row=0;row<clip.m_Tracks.size();++row)
    {
        auto& track=clip.m_Tracks[row];
        const auto original=track.m_Keys.front();
        const bool isPrism=track.m_Name=="Jade prism";
        const bool inner=track.m_Name=="Inner orbit";
        for(int step=0;step<=8;++step)
        {
            auto key=original;
            key.m_Blend=Ant::Render::SequenceInterpolation::Linear;
            key.m_Frame=step*180/8;
            const double degrees=(inner?-1.:1.)*step*45.;
            key.m_Pose.SetRotation((original.m_Pose.GetRotation()*Z(degrees)).Normalized());
            if(isPrism)
                key.m_Pose.SetLocation(original.m_Pose.GetLocation()+Vector3(0,0,.18*(1.-std::cos(degrees*std::numbers::pi/180))));
            track.SetKey(key);
        }
    }
    Ant::Render::SequenceTrack lens{{},"Camera",false,{}};
    const auto key=[&](int frame,Vector3 position,double yaw,double down,double fov,const char* name) {
        const auto rotation=Quaternion(.5,.5,.5,.5)*Y(down)*Z(yaw);
        lens.SetKey({frame,Transform(position,rotation,{1,1,1}),Ant::Render::SequenceInterpolation::Smooth,fov,.05,500});
        clip.m_Markers.push_back({frame,name});
    };
    key(0,{-7.15,0,2.30},0,5,60,"Atrium");
    key(45,{-5.1,-2.05,2.52},24,9,52,"Copper");
    key(90,{-3.95,.2,1.45},-4,-5,54,"Orbit");
    key(135,{-5.1,2.05,2.52},-24,9,52,"Jade");
    key(180,{-7.15,0,2.30},0,5,60,"Return");
    clip.m_Tracks.insert(clip.m_Tracks.begin(),std::move(lens));
    Apply(timeline.Commit(std::move(clip)));
    timeline.Seek(90);
    REQUIRE(timeline.Viewing());
    timeline.Close();
    const auto reloaded=opened.GetDocument().GetCanonicalScene();
    REQUIRE(reloaded);
    CHECK(reloaded.GetValue()==authored.GetValue());
    Apply(opened.SelectActors(std::array{std::string("Solar core")}));
    Apply(opened.Play(true));
    Apply(opened.TickPlay(1./30.));
    opened.StopPlay();
    Apply(opened.TickPlay(0));
    CHECK_FALSE(opened.GetDocument().IsDirty());
}
