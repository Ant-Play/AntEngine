#include "EditorContext.h"
#include "Actor.h"
#include "AntMeshLoader.h"
#include "PointLightComponent.h"
#include "RigidBodyComponent.h"
#include "TextureAsset.h"
#include "AssetSerializer.h"
#include "AssetReference.h"
#include "BoxColliderComponent.h"
#include "CameraComponent.h"
#include "DirectionalLightComponent.h"
#include "EditorSceneDocument.h"
#include "EditorSceneDocumentImpl.h"
#include "ManagedComponent.h"
#include "RuntimePackage.h"
#include "SceneDocument.h"
#include "SceneDocumentPublication.h"
#include "SceneAssetServices.h"
#include "Serialization/Json.h"
#include "SkyLightComponent.h"
#include "StaticMeshComponent.h"
#include "World.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <stdexcept>

namespace Ant::Editor
{
    namespace
    {
        using namespace Ant::Math;
        using namespace Ant::Scene;
        using Ant::Asset::AssetReference;
        using Ant::Project::InitialProjectFile;
        namespace fs = std::filesystem;

        Actor& Spawn(World& world, const std::string& label)
        {
            auto* actor = world.ResolveActor(world.SpawnActor(label));
            if (!actor) throw std::runtime_error("could not create " + label);
            actor->SetDebugLabel(label);
            return *actor;
        }

        std::string StarterAsset(const std::string& name)
        {
            return "asset://Game/Starter/" + name;
        }

        // The course is made of normal actors. Editing a platform also moves its collision.
        Actor& Block(World& world, std::string label, Vector3 at, Vector3 size, std::string material,
                     bool solid = true, double slope = 0, const std::string& mesh = "Block")
        {
            auto& actor = Spawn(world, label);
            auto& root = actor.AddComponent<SceneComponent>();
            actor.SetRootComponent(&root);
            actor.SetActorTransform(Transform(at,Quaternion::FromAxisAngleDegrees(Vector3::RightVector(),slope),
                                               Vector3(1,1,1)));
            auto& model = actor.AddComponent<StaticMeshComponent>();
            model.SetStaticMeshReference(AssetReference(StarterAsset(mesh + ".antmesh")));
            if(!material.empty()) model.SetMaterialReference(AssetReference(StarterAsset(material + ".antmat")));
            model.SetRelativeTransform(Transform(Vector3::Zero(),Quaternion::Identity(),size));
            model.AttachTo(root);
            if (solid)
            {
                auto& box = actor.AddComponent<BoxColliderComponent>();
                if (!box.SetSettings({.m_HalfExtents = size * .5}))
                    throw std::runtime_error("invalid platform collider");
                box.AttachTo(root);
            }
            return actor;
        }

        // Decorative parts belong to the object they move with. Keep each part editable.
        void Detail(Actor& actor, Vector3 local, Vector3 scale, const char* material, double roll=0.)
        {
            auto& mesh=actor.AddComponent<StaticMeshComponent>();
            mesh.SetStaticMeshReference(AssetReference(StarterAsset("Block.antmesh")));
            mesh.SetMaterialReference(AssetReference(StarterAsset(std::string(material)+".antmat")));
            mesh.SetRelativeTransform(Transform(local, Quaternion::FromAxisAngleDegrees(Vector3::ForwardVector(),roll),scale));
            mesh.AttachTo(*actor.GetRootComponent());
        }

        void AddBox(Actor& owner, Vector3 centre, Vector3 halfExtents)
        {
            auto& box = owner.AddComponent<BoxColliderComponent>();
            if (!box.SetSettings({.m_HalfExtents = halfExtents}))
                throw std::runtime_error("invalid starter collider");
            box.SetRelativeTransform(Transform(centre,Quaternion::Identity(),Vector3(1,1,1)));
            box.AttachTo(*owner.GetRootComponent());
        }

        Actor& Place(World& world, const std::string& label, const std::string& mesh, Vector3 at,
                     double yaw = 0, Vector3 scale = Vector3(1,1,1))
        {
            auto& actor = Spawn(world,label);
            auto& model = actor.AddComponent<StaticMeshComponent>();
            model.SetStaticMeshReference(AssetReference(StarterAsset(mesh + ".antmesh")));
            actor.SetRootComponent(&model);
            actor.SetActorTransform(Transform(at, Quaternion::FromAxisAngleDegrees(Vector3::UpVector(),yaw),scale));
            return actor;
        }

        void AddDaylight(World& world,bool environment=true)
        {
            auto& sun = Spawn(world,"Sun");
            auto& light = sun.AddComponent<DirectionalLightComponent>();
            sun.SetRootComponent(&light);
            light.SetIntensity(9.65f);
            light.SetLightColor({1.f,.808f,.599f,1.f});
            sun.SetActorTransform(Transform(Vector3(0,0,6),
                Quaternion::FindBetween(Vector3::ForwardVector(),Vector3(.54,.736,.41).Normalized()),Vector3(1,1,1)));
            if (!light.SetLightingSettings({.m_CastShadows=true,.m_Resolution=2048,.m_NormalBias=.008f}))
                throw std::runtime_error("invalid sun shadow setup");
            auto& sky = Spawn(world,"Sky");
            auto& ambient = sky.AddComponent<SkyLightComponent>();
            sky.SetRootComponent(&ambient);
            if (!ambient.SetLightingSettings({.m_SkyColor={.42f,.66f,1.f,1.f},
                .m_GroundColor={.21f,.19f,.17f,1.f}, .m_Intensity=.39f}))
                throw std::runtime_error("invalid sky light setup");
            if(environment) ambient.SetEnvironmentReference(AssetReference(StarterAsset("Summit.anttex")));
        }

        void BuildCourse(World& world, bool thirdPerson)
        {
            auto& player = Spawn(world,"Player");
            auto& playerRoot = player.AddComponent<SceneComponent>();
            player.SetRootComponent(&playerRoot);
            player.SetActorLocation({0,0,.006});
            if (thirdPerson)
            {
                auto& model = player.AddComponent<StaticMeshComponent>();
                model.SetStaticMeshReference(AssetReference(StarterAsset("Kestrel.antmesh")));
                model.AttachTo(playerRoot);
            }
            auto& deck=Place(world,"Foundation","Deck",{6,0,0});
            AddBox(deck,{0,0,-.32},{14,11,.32});
            auto& hurdle=Place(world,"Hurdle","Hurdle",{5.,0,.32});
            AddBox(hurdle,{0,0,0},{.5,1.46,.32});
            auto& landing=Place(world,"Landing pad","Landing",{9.8,0,.44});
            AddBox(landing,{0,0,0},{1.225,1.475,.44});
            for (int i=0;i<2;++i)
            {
                auto& cargo = Place(world,"Cargo "+std::to_string(i+1),"Cargo",
                    {2.72+1.35*i,2.58+.97*i,.457}, i==0 ? -12. : 15.);
                AddBox(cargo,{0,0,0},{.45,.45,.45});
                auto& rigid = cargo.AddComponent<RigidBodyComponent>();
                if (!rigid.SetSettings({.m_Motion=2,.m_MassKg=5.f,.m_Friction=.42f,.m_Restitution=.09f}))
                    throw std::runtime_error("invalid cargo rigid body");
            }
            auto& scanner=Place(world,"Finish arch","Scanner",{15.7,0,0});
            for (int s : {-1,1})
            {
                AddBox(scanner,{0,s*2.11,1.33},{.45,.34,1.33});
                const std::string side = s<0 ? " west" : " east";
                auto& accent=Spawn(world,"Gate light"+side);
                auto& source=accent.AddComponent<PointLightComponent>();
                accent.SetRootComponent(&source);
                accent.SetActorLocation({15.04,s*1.71,1.24});
                if (!source.SetLightingSettings({.m_Color={.09f,.72f,1.f,1.f},
                    .m_Intensity=3.6f,.m_Range=3.7f,.m_SourceRadius=.12f}))
                    throw std::runtime_error("invalid gate light");
                for (int n=0;n<7;++n)
                {
                    const auto name=side+" "+std::to_string(n+1);
                    auto& wall=Place(world,"Retaining wall"+name,"Parapet",{-6.+4*n,s*11.08,-1.47});
                    AddBox(wall,{0,0,2.16},{2,.63,.77});
                    Place(world,"Side rail"+name,"Guard",{-6.+4*n,s*10.93,1.41});
                }
                Block(world,"End barrier"+side,{6+s*13.7,0,.31},{.6,21.1,.62},"Graphite");
                for (int i=-2;i<=2;i++)
                    Place(world,"Lookout rail"+side+std::to_string(i),"Guard",{6+s*13.7,4.*i,.62},90);
                // Keep the back rail solid for the camera boom and prevent walking off the edge.
                AddBox(deck,{s*13.7,0,.86},{.29,10.51,.86});
                for (int j=0;j<3;++j)
                {
                    const auto name=side+std::to_string(j);
                    Place(world,"Ridge"+name,"Crag",{2.+j*15.,s*(21.+3*j),-5.},17.*s*j,
                        {11.,9.,j==1?10.:7.});
                    Place(world,"Support"+name,"Pylon",{-4.6+j*10.,s*(10.4+.58*j),-1.},s*15.,
                        {1.,1.,j==1 ? 1.38 : .91});
                }
            }
            Place(world,"Aerial guideway","Viaduct",{38,0,2.34},-13);
            Place(world,"West relay","Pylon",{27,-9.,-3},32,{1.28,1.27,1.49});
            Place(world,"East relay","Pylon",{29,10.,-4},-24,{1.3,1.3,1.11});
            auto& finish = Spawn(world,"Finish zone");
            auto& sensor=finish.AddComponent<BoxColliderComponent>();
            finish.SetRootComponent(&sensor);
            if (!sensor.SetSettings({.m_HalfExtents={.55,1.56,1.8},.m_Kind=CollisionKind::Trigger}))
                throw std::runtime_error("invalid finish trigger");
            finish.SetActorLocation({15.7,0,1.77});

            for (int i=0;i<8;++i)
            {
                const double h=(i+1)*.19;
                auto& stair=Block(world,"Stair "+std::to_string(i+1),{2.+i*.68,-5.,h*.5},
                    {.68,3.4,h},"Concrete");
                Detail(stair,{-.321,0,h*.5-.02},{.055,3.33,.042},"Bronze");
                Detail(stair,{-.343,0,h*.5-.083},{.012,2.75,.015},"Beacon");
            }
            Block(world,"Upper deck",{8.16,-5.,.76},{2.12,3.4,1.52},"Concrete");
            auto& ramp=Place(world,"Ramp","Ramp",{12.12,-5.,.59});
            ramp.SetActorTransform(Transform({12.12,-5.,.59}, Quaternion::FromAxisAngleDegrees(
                Vector3::RightVector(),14.68),{1,1,1}));
            AddBox(ramp,{0,0,0},{3.1,1.7,.17});
            auto& bay=Place(world,"East loading bay","Bay",{7.,6.8,1.26});
            AddBox(bay,{0,0,0},{4,2.275,1.26});
            Detail(bay,{0,-2.273,1.03},{8.04,.14,.29},"Graphite");
            Detail(bay,{0,-2.36,1.04},{7.78,.05,.049},"Pulse");
            for (int j=0;j<8;++j)
                Detail(bay,{j-3.5,-2.31,-.18},{.096,.10,1.95},"Steel");
            for (double x : {5.,9.})
                Place(world,"Safety rail "+std::to_string(int(x)),"Guard",{x,8.94,2.52});
            auto& bank=Place(world,"Bank","Bank",{.13,6.8,1.09});
            bank.SetActorTransform(Transform({.13,6.8,1.09}, Quaternion::FromAxisAngleDegrees(
                Vector3::RightVector(),-22.6),{1,1,1}));
            AddBox(bank,{0,0,0},{3.28,2.275,.17});
            for (int i=0;i<3;++i)
            {
                const double h=1.95-i*.61;
                auto& step=Block(world,"Jump post "+std::to_string(i+1),{12.9+2.3*i,6.8,h*.5},
                    {1.62,1.62,h},"Graphite");
                Detail(step,{0,0,h*.5-.075},{1.65,1.65,.15},"Safety");
            }
        }

        std::string ReadTemplateFile(const fs::path& file)
        {
            std::ifstream stream(file,std::ios::binary);
            if (!stream) throw std::runtime_error("Missing starter file: "+file.filename().string()+
                ". Rebuild AntEditor to install its templates.");
            stream.seekg(0,std::ios::end);
            const auto length = stream.tellg();
            if (length<=0 || length>256*1024*1024) throw std::runtime_error("Invalid starter file size");
            std::string data(static_cast<std::size_t>(length),'\0');
            if (!stream.seekg(0).read(data.data(),length)) throw std::runtime_error("Could not read starter file");
            if ((file.extension()==".antmesh" && !Ant::Asset::LoadAntMeshBytes(data).IsValid()) ||
                (file.extension()==".anttex" && !Ant::Asset::LoadAntTexture(data)) ||
                (file.extension()==".antmat" && Ant::Serialization::AssetSerializer::LoadMaterial(data).m_Diagnostics.HasErrors()))
                throw std::runtime_error("Invalid starter asset: " + file.filename().string());
            return data;
        }

        void AddGameFiles(std::vector<InitialProjectFile>& files, const fs::path& projectFile,
                          Ant::Serialization::SceneDocument& scene, GameTemplate kind)
        {
            const bool thirdPerson = kind == GameTemplate::ThirdPerson;
            const auto root = Ant::Game::GetExecutablePath().parent_path() / "Templates/Games";
            const auto asset = [&](std::string name, const char* suffix) {
                const auto base = fs::path("Content/Starter") / name;
                for (const auto* ext : {suffix, ".antmeta"})
                {
                    auto relative = base;
                    relative += ext;
                    files.push_back({relative, ReadTemplateFile(root/relative)});
                }
            };
            for (const auto* name : {"Block","Sphere","Cylinder"}) asset(name,".antmesh");
            asset("Summit",".anttex");
            files.push_back({"Config/Rendering.json",ReadTemplateFile(root/"Config/Rendering.json")});
            auto profile=projectFile.filename();
            profile.replace_extension(".antcook");
            if (kind==GameTemplate::Blank)
            {
                files.push_back({profile,ReadTemplateFile(root/"Blank.antcook")});
                return;
            }
            if (thirdPerson) asset("Kestrel",".antmesh");
            for (const auto* name : {"Deck","Guard","Parapet","Cargo","Hurdle","Landing","Scanner","Pylon","Viaduct","Crag","Bay","Bank","Ramp"})
                asset(name,".antmesh");
            for (const auto* name : {"Porcelain","Paving","Slate","Ink","Lagoon","Orange","Gold","Steel","Visor",
                                     "Pulse","Snow","Graphite","Rubber","Nickel","Beacon","Safety","Asphalt",
                                     "Concrete","Casing","Bronze","Ridge"})
                asset(name,".antmat");
            for (const auto* layer : {"Cast","Alloy","Tread"})
                for (const auto* slot : {"Color","Normal","Masks"}) asset(std::string(layer)+slot,".anttex");
            for (const auto* relative : {"Game/Starter.cs","Game/Starter.csproj"})
                files.push_back({relative,ReadTemplateFile(root/relative)});
            files.push_back({profile,ReadTemplateFile(root/"Starter.antcook")});

            const auto find = [&](std::string_view label) -> Ant::Serialization::SceneActorRecord& {
                for (auto& actor:scene.m_Actors) if (actor.m_Label == label) return actor;
                throw std::runtime_error("missing gameplay actor");
            };
            // Assign the starter kit's authoring hierarchy once. No runtime
            // systems or editor panels infer folders from user labels.
            scene.m_EditorFolders={
                {"Architecture",0x8aabcf},{"Architecture/Perimeter",0x8aabcf},
                {"Architecture/Rails",0x8aabcf},{"Architecture/Supports",0x8aabcf},
                {"Gameplay",0x5da9ff},{"Lighting",0xffbc54},{"Mountains",0x5acdb1},
                {"Training course",0xb69bf8},{"Training course/Loading bay",0x8d9bff},
                {"Training course/Obstacles",0xdb91fa},{"Training course/Stairs",0xb69bf8}
            };
            const auto folder=[](std::string_view label) -> const char* {
                if (label=="Camera" || label=="Player" || label=="Finish zone") return "Gameplay";
                if (label=="Sun" || label=="Sky" || label.starts_with("Gate light")) return "Lighting";
                if (label.starts_with("Ridge")) return "Mountains";
                if (label.starts_with("Retaining wall") || label.starts_with("End barrier"))
                    return "Architecture/Perimeter";
                if (label.starts_with("Side rail") || label.starts_with("Lookout rail"))
                    return "Architecture/Rails";
                if (label.starts_with("Support") || label.ends_with("relay")) return "Architecture/Supports";
                if (label=="Foundation" || label=="Aerial guideway") return "Architecture";
                if (label.starts_with("Stair ") || label=="Upper deck" || label=="Ramp")
                    return "Training course/Stairs";
                if (label=="East loading bay" || label.starts_with("Safety rail") || label=="Bank")
                    return "Training course/Loading bay";
                return "Training course/Obstacles";
            };
            for (auto& item:scene.m_Actors) item.m_EditorFolder=folder(item.m_Label);

            const auto bind = [&](std::string_view label, const char* type) {
                Ant::Script::AppendManagedComponentRecord(scene,find(label),
                    SceneObjectId::Create(Ant::Guid::NewGuid()).GetValue(),type);
            };
            bind("Finish zone","starter.finish");
            if (thirdPerson) bind("Player","starter.courier");

            using Ant::Json::Value;
            auto config = Value::FromObject({
                {"version",Value::FromInt64(2)},
                {"assembly",Value::FromString("Game/Starter.dll")},
                {"saveSlot",Value::FromString("game-"+scene.m_SceneId.ToString())},
                {"input",Value::FromObject({
                    {"jump",Value::FromArray({Value::FromString("Space")})},
                    {"sprint",Value::FromArray({Value::FromString("Shift")})}})},
                {"scenes",Value::FromArray({Value::FromObject({
                    {"id",Value::FromString(scene.m_SceneId.ToString())},
                    {"player",Value::FromString(find("Player").m_Id.ToString())},
                    {"camera",Value::FromString(find("Camera").m_Id.ToString())},
                    {"walkSpeed",Value::FromDouble(3.9)},{"sprintSpeed",Value::FromDouble(6.3)},
                    {"acceleration",Value::FromDouble(24.)},{"jumpSpeed",Value::FromDouble(5.45)},
                    {"stepHeight",Value::FromDouble(.27)},{"radius",Value::FromDouble(.31)},
                    {"height",Value::FromDouble(1.85)},{"eyeHeight",Value::FromDouble(thirdPerson?1.32:1.64)},
                    {"pitch",Value::FromDouble(thirdPerson?-10.:-4.)},
                    {"cameraDistance",Value::FromDouble(thirdPerson ? 3.95 : 0.)},
                    {"cameraShoulder",Value::FromDouble(thirdPerson ? .47 : 0.)},
                    {"turnToMovement",Value::FromDouble(thirdPerson ? 620. : 0.)}
                })})}
            });
            files.push_back({"Game/gameplay.json",Ant::Json::Write(config,true)});
            auto presentation=Value::FromObject({
                {"version",Value::FromInt64(1)},
                {"inFrameUI",Value::FromBool(true)},
                {"showReticle",Value::FromBool(!thirdPerson)},
                {"zones",Value::FromArray({Value::FromObject({
                    {"scene",Value::FromString(scene.m_SceneId.ToString())},
                    {"title",Value::FromString("Training Course")},
                    {"objective",Value::FromString("WASD  Move     Mouse  Look\n{sprint}  Sprint       {jump}  Jump")}
                })})},
                {"cues",Value::FromArray({})}
            });
            files.push_back({"Game/presentation.json",Ant::Json::Write(presentation,true)});
        }
    }

    Ant::Status EditorSceneDocument::NewLevel(LevelTemplate kind,bool discard)
    {
        if(IsTransactionActive() || m_Impl->m_Context.IsPlaying())
            return Ant::Status::Failure("Finish the current edit and stop Play before changing levels");
        if(!discard && IsDirty()) return Ant::Status::Failure("The current level has unsaved changes");
        if(kind==LevelTemplate::Empty) return New(discard);
        try
        {
            World draft;
            const auto services=m_Impl->Services();
            draft.SetTypeRegistry(services.m_TypeRegistry);
            if(!draft.SetActorTypeCatalog(services.m_ActorTypeCatalog))
                return Ant::Status::Failure("Could not create a level");
            const auto& entries=m_Impl->m_Context.GetAssetBrowserModel().GetEntries();
            const auto has=[&](const char* path){
                return std::ranges::any_of(entries,[&](const auto& value){return value.m_AssetPathText==path;});
            };
            auto& eye=Spawn(draft,"Camera");
            auto& camera=eye.AddComponent<CameraComponent>();
            eye.SetRootComponent(&camera);
            camera.SetPerspective(60.,16./9.,.05,500.);
            const auto direction=Quaternion::FromAxisAngleDegrees(Vector3::UnitX(),22.)*Quaternion(.5,.5,.5,.5);
            eye.SetActorTransform(Transform(direction.RotateVector({0,0,-9.}),direction,{1,1,1}));
            AddDaylight(draft,has("asset://Game/Starter/Summit.anttex"));
            if(kind==LevelTemplate::Basic)
            {
                if(!has("asset://Game/Starter/Block.antmesh"))
                    return Ant::Status::Failure("This level requires the starter Block mesh. Choose Daylight or Empty.");
                Block(draft,"Floor",{0,0,-.25},{16,16,.5},"");
            }
            auto captured=Ant::Serialization::CaptureSceneDocument(draft,Ant::Guid::NewGuid(),services);
            if(!captured) return Ant::Status::Failure(DescribeSceneFailure(captured.GetError()));
            auto result=m_Impl->Install(std::move(captured.GetValue()),SceneAssetPublication::InMemory,nullptr,{},{},false);
            if(result) m_Impl->m_CleanDigest.reset();
            return result;
        }
        catch(const std::exception& e) { return Ant::Status::Failure(e.what()); }
    }

    Ant::Status EditorContext::CreateProject(const std::filesystem::path& projectFile, bool discard, GameTemplate kind, FirstWorkspace first)
    {
        if (IsPlaying() || m_Document.IsTransactionActive())
            return Ant::Status::Failure("finish Play and any active transaction before creating a project");
        if (m_Document.HasDirtyBackgroundTab() || (!discard && m_Document.IsDirty()))
            return Ant::Status::Failure("the current scene has unsaved changes");
        try
        {
            World startup;
            startup.SetTypeRegistry(&m_TypeRegistry);
            if (!startup.SetActorTypeCatalog(&m_ActorTypeCatalog))
                return Ant::Status::Failure("could not configure authoring services for the starter scene");
            auto& actor = Spawn(startup,"Camera");
            auto& camera = actor.AddComponent<CameraComponent>();
            actor.SetRootComponent(&camera);
            AddDaylight(startup);
            const bool third = kind==GameTemplate::ThirdPerson;
            if (kind!=GameTemplate::Blank)
            {
                BuildCourse(startup,third);
                camera.SetPerspective(60.,16./9.,.05,500.);
                const auto aim=Quaternion(.5,.5,.5,.5) * Quaternion::FromAxisAngleDegrees(Vector3::RightVector(),third ? 10. : 4.);
                const auto eye=third ? Vector3(0,0,1.326) + aim.RotateVector(Vector3(.47,0,-3.95)) : Vector3(0,0,1.646);
                actor.SetActorTransform(Transform(eye,aim,Vector3(1,1,1)));
            }
            else
            {
                const auto aim = Quaternion(.5,.5,.5,.5) * Quaternion::FromAxisAngleDegrees(Vector3::RightVector(),25.);
                actor.SetActorTransform(Transform(aim.RotateVector({0,0,-8}),aim,Vector3(1,1,1)));
                camera.SetPerspective(60.,16./9.,.05,500.);
            }
            auto scene = Ant::Serialization::CaptureSceneDocument(
                startup,Ant::Guid::NewGuid(),{&m_TypeRegistry,&m_ActorTypeCatalog});
            if (!scene) return Ant::Status::Failure(DescribeSceneFailure(scene.GetError()));
            auto document = scene.GetValue().GetDocument();
            std::vector<InitialProjectFile> files;
            AddGameFiles(files,projectFile,document,kind);
            const auto valid=Ant::Serialization::ValidateSceneDocument(std::move(document),
                {&m_TypeRegistry,&m_ActorTypeCatalog});
            if (!valid) return Ant::Status::Failure(DescribeSceneFailure(valid.GetError()));
            auto bytes=Ant::Serialization::WriteSceneDocument(valid.GetValue());
            if (!bytes) return Ant::Status::Failure(DescribeSceneFailure(bytes.GetError()));
            auto created=Ant::Project::ProjectContext::Create(projectFile,bytes.GetValue(),files);
            if (!created.IsValid()) return Ant::Status::Failure(created.GetErrorMessage());
            const auto opened=OpenProject(created.m_Context.GetProjectFile(),discard);
            if(!opened.IsValid()) return Ant::Status::Failure(opened.GetErrorMessage());
            auto status=m_Document.OpenStartup();
            if(status)
            {
                m_FirstWorkspace=first;
                m_PreviewAfterSave=m_Document.GetSceneId();
            }
            return status;
        }
        catch (const std::exception& error)
        {
            return Ant::Status::Failure(error.what());
        }
    }
}
