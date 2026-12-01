#include "EditorContext.h"
#include "EditorSceneDialogs.h"

#include "Actor.h"
#include "PrefabDocument.h"
#include "DirectionalLightComponent.h"
#include "SkyLightComponent.h"
#include "SceneComponent.h"
#include "SceneDocument.h"
#include "StaticMeshComponent.h"

#include <catch_amalgamated.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace
{
    namespace fs = std::filesystem;

    struct DocumentProject
    {
        fs::path root =
            fs::temp_directory_path() / ("AntDocument-" + Ant::Guid::NewGuid().ToString());
        fs::path file = root / "Sample.antproject";
        fs::path startup = root / "Content/Scenes/Startup.antscene";
        Ant::Editor::EditorContext context;

        DocumentProject()
        {
            fs::copy(ANT_SAMPLE_PROJECT_DIR, root, fs::copy_options::recursive);
            const auto opened = context.OpenProject(file);
            INFO(opened.GetErrorMessage());
            REQUIRE(opened.IsValid());
        }
        ~DocumentProject()
        {
            std::error_code error;
            fs::remove_all(root, error);
        }
    };

    void Succeeds(const Ant::Status& status)
    {
        INFO(status.GetError());
        REQUIRE(status.HasValue());
    }

    std::string ReadFile(const fs::path& path)
    {
        std::ifstream input(path, std::ios::binary);
        REQUIRE(input);
        return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
    }
} // namespace

TEST_CASE("Saved scene play uses the active savepoint and Save and Play saves first", "[Editor][Play]")
{
    using namespace Ant::Editor;
    DocumentProject fixture;
    auto& doc = fixture.context.GetDocument();
    Succeeds(doc.OpenStartup());
    const auto original = ReadFile(fixture.startup);
    Succeeds(doc.RenameActor(doc.GetSelectedActorId(), "Edited before play"));
    REQUIRE(doc.IsDirty());

    EditorSceneDialogs dialogs(fixture.context);
    REQUIRE(dialogs.RequestScenePlay(EditorScenePlayAction::PlaySaved));
    CHECK(dialogs.GetScenePlayStatus().m_Phase == EditorScenePlayPhase::Queued);
    CHECK_FALSE(dialogs.RequestScenePlay(EditorScenePlayAction::SaveAndPlay));
    const auto savedPlay = dialogs.TakeScenePlayRequest();
    REQUIRE(savedPlay);
    CHECK(fs::equivalent(savedPlay->m_ProjectFile, fixture.file));
    CHECK(savedPlay->m_Scene.ToString() == "asset://Game/Scenes/Startup.antscene");
    CHECK(doc.IsDirty());
    CHECK(ReadFile(fixture.startup) == original);
    CHECK_FALSE(dialogs.TakeScenePlayRequest());

    dialogs.SetScenePlayStatus({ EditorScenePlayPhase::Cooking, "Cooking" });
    CHECK_FALSE(dialogs.CanRequestScenePlay());
    dialogs.SetScenePlayStatus({ EditorScenePlayPhase::Running, "Playing" });
    CHECK_FALSE(dialogs.CanRequestScenePlay());
    dialogs.SetScenePlayStatus({ EditorScenePlayPhase::Completed, "Finished" });
    REQUIRE(dialogs.RequestScenePlay(EditorScenePlayAction::SaveAndPlay));
    CHECK_FALSE(doc.IsDirty());
    CHECK(ReadFile(fixture.startup).find("Edited before play") != std::string::npos);
    CHECK(dialogs.TakeScenePlayRequest().has_value());
}

TEST_CASE("Save and Play waits for a successful Save As and respects cancellation", "[Editor][Play]")
{
    using namespace Ant::Editor;
    DocumentProject fixture;
    auto& doc = fixture.context.GetDocument();
    Succeeds(doc.New());
    Succeeds(doc.CreateActor("Untitled test"));
    EditorSceneDialogs dialogs(fixture.context);

    REQUIRE(dialogs.RequestScenePlay(EditorScenePlayAction::SaveAndPlay));
    CHECK(dialogs.GetPrompt() == EditorSceneDialogs::Prompt::SavePath);
    CHECK_FALSE(dialogs.TakeScenePlayRequest());
    dialogs.Cancel();
    CHECK(dialogs.GetScenePlayStatus().m_Phase == EditorScenePlayPhase::Idle);
    CHECK(doc.GetPath().empty());
    CHECK_FALSE(dialogs.TakeScenePlayRequest());

    REQUIRE(dialogs.RequestScenePlay(EditorScenePlayAction::SaveAndPlay));
    dialogs.SaveAs(fixture.root / "OutsideContent.antscene");
    CHECK(dialogs.GetPrompt() == EditorSceneDialogs::Prompt::Error);
    CHECK(dialogs.GetScenePlayStatus().m_Phase == EditorScenePlayPhase::Failed);
    CHECK_FALSE(dialogs.TakeScenePlayRequest());
    dialogs.Cancel();

    REQUIRE(dialogs.RequestScenePlay(EditorScenePlayAction::SaveAndPlay));
    dialogs.SaveAs(fixture.root / "Content/Scenes/SavedForPlay.antscene");
    CHECK(dialogs.GetPrompt() == EditorSceneDialogs::Prompt::None);
    const auto request = dialogs.TakeScenePlayRequest();
    REQUIRE(request);
    CHECK(request->m_Scene.ToString() == "asset://Game/Scenes/SavedForPlay.antscene");
    CHECK(fs::is_regular_file(doc.GetPath()));
    CHECK_FALSE(doc.IsDirty());
}

TEST_CASE("Lighting controls round-trip and older scene-v2 lights get opt-in defaults", "[Editor][Lighting][M15]")
{
    using namespace Ant;
    using namespace Ant::Serialization;
    DocumentProject fixture;
    auto& context=fixture.context;
    auto& doc=context.GetDocument();
    Succeeds(doc.New());
    Succeeds(doc.CreateActor("Environment"));
    const auto actorId=doc.GetSelectedActorId();
    Succeeds(doc.AddComponent(actorId,"DirectionalLightComponent"));
    Succeeds(doc.AddComponent(actorId,"SkyLightComponent"));
    const auto& objects=context.GetWorld().GetSceneObjectRegistry();
    auto* actor=objects.ResolveActor(actorId).m_Actor;
    REQUIRE(actor);
    const auto sunId=actor->GetComponent<Scene::DirectionalLightComponent>()->GetSceneObjectId();
    const auto skyId=actor->GetComponent<Scene::SkyLightComponent>()->GetSceneObjectId();
    Succeeds(doc.SetProperty(sunId,"CastShadows",Reflection::PropertyValue::FromBool(true)));
    Succeeds(doc.SetProperty(sunId,"ShadowResolution",Reflection::PropertyValue::FromUInt64(1024)));
    CHECK_FALSE(doc.SetProperty(sunId,"ShadowResolution",Reflection::PropertyValue::FromUInt64(117)));
    Succeeds(doc.SetProperty(skyId,"Intensity",Reflection::PropertyValue::FromFloat(.75f)));
    Succeeds(doc.Undo());
    Succeeds(doc.Redo());
    Succeeds(doc.SaveAs(fixture.root/"Content/Scenes/Lighting.antscene"));
    Succeeds(doc.Reopen());
    actor=objects.ResolveActor(actorId).m_Actor;
    REQUIRE(actor);
    REQUIRE(actor->GetComponent<Scene::DirectionalLightComponent>()->GetLightingSettings().m_Resolution==1024);
    CHECK(actor->GetComponent<Scene::SkyLightComponent>()->GetLightingSettings().m_Intensity==.75f);
    SceneValidationServices services{&context.GetTypeRegistry(),&context.GetActorTypeCatalog()};
    auto snapshot=CaptureSceneDocument(context.GetWorld(),doc.GetSceneId(),services);
    REQUIRE(snapshot.HasValue());
    auto old=snapshot.GetValue().GetDocument();
    for(auto& component:old.m_Actors.front().m_Components)
        if(component.m_TypeName=="DirectionalLightComponent")
            std::erase_if(component.m_Properties,[](const auto& p){return p.m_Name=="CastShadows" || p.m_Name.starts_with("Shadow");});
    auto upgraded=ValidateSceneDocument(std::move(old),services);
    REQUIRE(upgraded.HasValue());
    for(const auto& component:upgraded.GetValue().GetDocument().m_Actors.front().m_Components)
        if(component.m_TypeName=="DirectionalLightComponent")
        {
            auto field=std::ranges::find(component.m_Properties,std::string("CastShadows"),&ScenePropertyRecord::m_Name);
            REQUIRE(field!=component.m_Properties.end());
            CHECK_FALSE(field->m_Value.AsBool());
            auto resolution=std::ranges::find(component.m_Properties,std::string("ShadowResolution"),&ScenePropertyRecord::m_Name);
            REQUIRE(resolution!=component.m_Properties.end());
            CHECK(resolution->m_Value.AsUInt64()==512);
        }
}

TEST_CASE("Editor document preserves authored identity, selection, history and disk savepoints",
          "[Editor][Document]")
{
    DocumentProject fixture;
    auto& document = fixture.context.GetDocument();
    auto& world = fixture.context.GetWorld();
    Succeeds(document.OpenStartup());
    const auto id = document.GetSelectedActorId();
    const auto sceneId = document.GetSceneId();
    REQUIRE(id.IsValid());
    REQUIRE_FALSE(document.IsDirty());
    const auto handle = fixture.context.GetSelection().GetSelectedActor();
    auto* actor = world.ResolveActor(handle);
    REQUIRE(actor);
    Succeeds(document.RenameActor(id, "Renamed"));
    REQUIRE(world.ResolveActor(handle) == actor);
    REQUIRE(actor->GetDebugLabel() == "Renamed");
    CHECK(document.IsDirty());
    Succeeds(document.Undo());
    CHECK_FALSE(document.IsDirty());
    CHECK(actor->GetDebugLabel() == "Triangle");
    Succeeds(document.Redo());
    Succeeds(document.Save());
    const auto bytes = ReadFile(fixture.startup);
    REQUIRE_FALSE(document.IsDirty());
    Succeeds(document.Undo());
    REQUIRE(document.IsDirty());
    Succeeds(document.Redo());
    CHECK_FALSE(document.IsDirty());
    Succeeds(document.Reopen());
    CHECK(document.GetSceneId() == sceneId);
    CHECK(document.GetSelectedActorId() == id);
    CHECK_FALSE(document.CanUndo());
    REQUIRE(world.GetSceneObjectRegistry().ResolveActor(id).m_Actor->GetDebugLabel() == "Renamed");
    Succeeds(document.Save());
    CHECK(ReadFile(fixture.startup) == bytes);
}

TEST_CASE("Structural commands retain references through undo, redo and Save As forks",
          "[Editor][Document]")
{
    DocumentProject fixture;
    auto& doc = fixture.context.GetDocument();
    Succeeds(doc.OpenStartup());
    const auto id = doc.GetSelectedActorId();
    const auto originalSceneId = doc.GetSceneId();
    const auto original = ReadFile(fixture.startup);
    Succeeds(doc.AddComponent(id, "CameraComponent"));
    const auto& objects = fixture.context.GetWorld().GetSceneObjectRegistry();
    const auto ids = objects.GetComponentAuthoredOrderSnapshot();
    REQUIRE(ids.size() == 2);
    Succeeds(doc.ReparentComponent(ids[1], {}));
    Succeeds(doc.Undo());
    REQUIRE_FALSE(doc.ReparentComponent(ids[0], ids[1]));
    Succeeds(doc.DuplicateActor(id));
    const auto copy = doc.GetSelectedActorId();
    REQUIRE(copy.IsValid());
    REQUIRE(copy != id);
    REQUIRE(fixture.context.GetWorld().GetActorCount() == 2);
    Succeeds(doc.DeleteActor(copy));
    CHECK_FALSE(objects.ResolveActor(copy).IsResolved());
    Succeeds(doc.Undo());
    CHECK(doc.GetSelectedActorId() == copy);
    Succeeds(doc.RemoveComponent(ids[1]));
    CHECK_FALSE(doc.CanRedo());
    Succeeds(doc.Undo());
    CHECK(objects.ResolveComponent(ids[1]).IsResolved());

    const auto newFile = fixture.root / "Content/Scenes/Fork.antscene";
    Succeeds(doc.SaveAs(newFile));
    CHECK_FALSE(doc.IsDirty());
    CHECK_FALSE(doc.CanUndo());
    CHECK(ReadFile(fixture.startup) == original);
    CHECK(doc.GetSceneId() != originalSceneId);
    CHECK(doc.GetSelectedActorId().IsValid());
    CHECK(doc.GetSelectedActorId() != copy);
    CHECK_FALSE(objects.ResolveActor(id).IsResolved());
    auto path = Ant::Asset::AssetPath::Parse("asset://Game/Scenes/Fork.antscene").GetValue();
    const auto* registered = fixture.context.GetAssetRegistry().FindByPath(path);
    REQUIRE(registered);
    CHECK(registered->m_Id.m_Guid == doc.GetSceneId());
    CHECK(registered->m_Id.IsPersistent());
    auto fileId = registered->m_Id;
    Succeeds(doc.Reopen());
    REQUIRE(fixture.context.RescanProject().IsValid());
    REQUIRE(fixture.context.GetAssetRegistry().FindById(fileId));
    CHECK(fixture.context.GetWorld().GetActorCount() == 2);
}

TEST_CASE("Staging failures preserve the open World, cached assets, selection and redo",
          "[Editor][Document]")
{
    DocumentProject fixture;
    auto& doc = fixture.context.GetDocument();
    auto& world = fixture.context.GetWorld();
    Succeeds(doc.OpenStartup());
    const auto id = doc.GetSelectedActorId();
    Succeeds(doc.RenameActor(id, "Second"));
    Succeeds(doc.Undo());
    const auto actor = world.GetSceneObjectRegistry().ResolveActor(id).m_Actor;
    REQUIRE(actor);
    const auto mesh = actor->GetComponent<Ant::Scene::StaticMeshComponent>();
    REQUIRE(mesh);
    const auto handle = mesh->GetLoadedStaticMeshHandle();
    const auto loaded = fixture.context.GetAssetManager().GetLoadedCount();
    CHECK_FALSE(doc.SetProperty(
        mesh->GetSceneObjectId(), "StaticMesh",
        Ant::Reflection::PropertyValue::FromAssetReference("asset://Game/Meshes/Absent.antmesh")));
    CHECK_FALSE(doc.IsDirty());
    CHECK(doc.CanRedo());
    CHECK(fixture.context.GetAssetManager().GetLoadedCount() == loaded);
    CHECK(world.GetSceneObjectRegistry().ResolveActor(id).m_Actor == actor);
    CHECK(mesh->GetLoadedStaticMeshHandle() == handle);
    CHECK_FALSE(doc.Open(fixture.root / "Content/Scenes/Absent.antscene"));
    CHECK(doc.GetSelectedActorId() == id);
    Succeeds(doc.Redo());
    REQUIRE_FALSE(doc.New());
    REQUIRE_FALSE(fixture.context.OpenProject(fixture.file).IsValid());
    std::ofstream(fixture.startup, std::ios::binary | std::ios::trunc) << "external content";
    CHECK_FALSE(doc.Save());
    CHECK(ReadFile(fixture.startup) == "external content");
    CHECK(doc.IsDirty());
    CHECK_FALSE(doc.Reopen(true));
    CHECK(actor->GetDebugLabel() == "Second");
}

TEST_CASE("Recovery across editor sessions creates an unsaved copy and preserves the original",
          "[Editor][Document]")
{
    DocumentProject fixture;
    const auto original = ReadFile(fixture.startup);
    const auto sceneFile = fixture.root / "Content/Scenes/Recovered.antscene";
    Ant::Guid id;
    {
        Ant::Editor::EditorContext source;
        REQUIRE(source.OpenProject(fixture.file).IsValid());
        auto& doc = source.GetDocument();
        Succeeds(doc.OpenStartup());
        Succeeds(doc.CreateActor("Recovered Actor"));
        id = doc.GetSceneId();
        Succeeds(doc.WriteRecovery());
        CHECK(doc.HasRecoverySnapshot());
        CHECK(doc.IsDirty());
    }
    auto& recovered = fixture.context.GetDocument();
    Succeeds(recovered.Recover());
    REQUIRE(recovered.GetPath().empty());
    REQUIRE(recovered.IsDirty());
    CHECK(recovered.GetSceneId() == id);
    REQUIRE(fixture.context.GetWorld().GetActorCount() == 2);
    CHECK_FALSE(recovered.Save());
    Succeeds(recovered.SaveAs(sceneFile));
    CHECK_FALSE(recovered.IsDirty());
    CHECK(recovered.GetSceneId() != id);
    CHECK_FALSE(recovered.HasRecoverySnapshot());
    CHECK(ReadFile(fixture.startup) == original);
}

TEST_CASE("A new scene has bounded branching history and a one-file persistent identity",
          "[Editor][Document]")
{
    DocumentProject fixture;
    auto& doc = fixture.context.GetDocument();
    Succeeds(doc.New());
    CHECK_FALSE(doc.IsDirty());
    Succeeds(doc.CreateActor("First"));
    const auto chosen = doc.GetSelectedActorId();
    const auto stableScene = doc.GetSceneId();
    for (int i = 0; i < 135; ++i)
        Succeeds(doc.RenameActor(chosen, "Label " + std::to_string(i)));
    unsigned steps = 0;
    while (doc.CanUndo())
    {
        Succeeds(doc.Undo());
        ++steps;
    }
    CHECK(steps == 128);
    Succeeds(doc.RenameActor(chosen, "Branch"));
    CHECK_FALSE(doc.CanRedo());
    const auto output = fixture.root / "Content/Scenes/New.antscene";
    Succeeds(doc.SaveAs(output));
    CHECK(doc.GetSceneId() == stableScene);
    CHECK(doc.GetSelectedActorId() == chosen);
    CHECK_FALSE(fs::exists(fixture.root / "Content/Scenes/New.antmeta"));
    Succeeds(doc.Reopen());
    CHECK(fixture.context.GetWorld().GetSceneObjectRegistry().ResolveActor(chosen).IsResolved());
}

TEST_CASE("Browser previews balance acquisitions when repeated and replaced",
          "[Editor][Document][Asset]")
{
    DocumentProject fixture;
    auto& model = fixture.context.GetAssetBrowserModel();
    const auto entries = model.GetEntries();
    const auto find = [&](Ant::Asset::AssetType type) {
        return std::find_if(entries.begin(), entries.end(),
                            [&](const auto& entry) { return entry.m_Type == type; });
    };
    const auto mesh = find(Ant::Asset::AssetType::StaticMesh);
    const auto texture = find(Ant::Asset::AssetType::Texture);
    REQUIRE(mesh != entries.end());
    REQUIRE(texture != entries.end());
    const auto first = model.PreviewAsset(*mesh);
    REQUIRE(first.m_bSuccess);
    CHECK(model.PreviewAsset(*mesh).m_Handle == first.m_Handle);
    CHECK(fixture.context.GetAssetManager().GetReferenceCountForTesting(first.m_Handle) == 1);
    const auto second = model.PreviewAsset(*texture);
    REQUIRE(second.m_bSuccess);
    CHECK_FALSE(fixture.context.GetAssetManager().IsLoaded(first.m_Handle));
    model.SetAssetManager(nullptr);
    CHECK_FALSE(fixture.context.GetAssetManager().IsLoaded(second.m_Handle));
}

TEST_CASE("Two editor sessions cannot overwrite a newer scene save", "[Editor][Document][Storage]")
{
    DocumentProject fixture;
    auto& first = fixture.context.GetDocument();
    Ant::Editor::EditorContext other;
    REQUIRE(other.OpenProject(fixture.file).IsValid());
    auto& second = other.GetDocument();
    Succeeds(first.OpenStartup());
    Succeeds(second.OpenStartup());
    Succeeds(first.RenameActor(first.GetSelectedActorId(), "First writer"));
    Succeeds(second.RenameActor(second.GetSelectedActorId(), "Second writer"));
    Succeeds(first.Save());
    const auto authoritative = ReadFile(fixture.startup);
    CHECK_FALSE(second.Save());
    CHECK(second.IsDirty());
    CHECK(ReadFile(fixture.startup) == authoritative);
    Succeeds(second.SaveAs(fixture.root / "Content/Scenes/Second.antscene"));
    Succeeds(first.Reopen());
    REQUIRE(fixture.context.GetWorld()
                .GetSceneObjectRegistry()
                .ResolveActor(first.GetSelectedActorId())
                .m_Actor->GetDebugLabel() == "First writer");
}

TEST_CASE("Prefab apply and history publish disk, registry, and cached asset together",
          "[Editor][Document][Prefab]")
{
    using namespace Ant::Asset;
    DocumentProject fixture;
    auto& context = fixture.context;
    auto& doc = context.GetDocument();
    Succeeds(doc.OpenStartup());
    const auto path = fixture.root / "Content/Prefab.antprefab";
    Succeeds(doc.CreatePrefab(path, doc.GetSelectedActorId()));
    const auto logical = AssetPath::Parse("asset://Game/Prefab.antprefab").GetValue();
    const auto& registry = context.GetAssetRegistry();
    const auto* data = registry.FindByPath(logical);
    REQUIRE(data);
    const auto prefab = AssetReference::FromIdAndPath(data->m_Id, logical, AssetType::Prefab);
    const auto before = ReadFile(path);
    REQUIRE(registry.GetDependencies(logical).size() == 2);

    Succeeds(doc.PlacePrefab(prefab));
    const auto actor = doc.GetSelectedActorId();
    auto& objects = context.GetWorld().GetSceneObjectRegistry();
    const auto component = objects.ResolveActor(actor).m_Actor->GetRootComponent()->GetSceneObjectId();
    Succeeds(doc.SetProperty(component, "Material",
        Ant::Reflection::PropertyValue::FromAssetReference("")));
    REQUIRE(doc.GetPrefabInstance(actor)->m_Overrides.size() == 1);
    auto& manager = context.GetAssetManager();
    const auto handle = manager.FindLoadedHandle(logical);
    REQUIRE(handle.IsValid());
    const auto loaded = manager.GetLoadedCount();
    Succeeds(doc.ApplyPrefabOverride(component, "Material"));
    CHECK(registry.GetDependencies(logical).size() == 1);
    REQUIRE(manager.ResolvePrefabDocument(handle));
    CHECK(manager.ResolvePrefabDocument(handle)->m_Revision == 2);
    CHECK(manager.GetLoadedCount() == loaded);
    CHECK(doc.GetPrefabInstance(actor)->m_Overrides.empty());
    const auto after = ReadFile(path);
    REQUIRE(before != after);

    const auto active = objects.ResolveActor(actor).m_Actor;
    const auto revision = registry.GetRevision();
    {
        std::ofstream changed(path, std::ios::binary | std::ios::app);
        changed << ' ';
    }
    REQUIRE_FALSE(doc.Undo());
    CHECK(ReadFile(path) == after + ' ');
    CHECK(objects.ResolveActor(actor).m_Actor == active);
    CHECK(doc.GetSelectedActorId() == actor);
    CHECK(doc.CanUndo());
    CHECK_FALSE(doc.CanRedo());
    CHECK(registry.GetRevision() == revision);
    CHECK(manager.GetLoadedCount() == loaded);
    {
        std::ofstream restored(path, std::ios::binary | std::ios::trunc);
        restored << after;
    }
    Succeeds(doc.Undo());
    CHECK(ReadFile(path) == before);
    CHECK(registry.GetDependencies(logical).size() == 2);
    CHECK(manager.ResolvePrefabDocument(handle)->m_Revision == 1);
    CHECK(doc.GetPrefabInstance(actor)->m_Overrides.size() == 1);
    Succeeds(doc.Redo());
    CHECK(ReadFile(path) == after);
    CHECK(registry.GetDependencies(logical).size() == 1);
    CHECK(manager.ResolvePrefabDocument(handle)->m_Revision == 2);
}
