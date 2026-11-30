#include "EditorContext.h"

#include "Actor.h"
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
