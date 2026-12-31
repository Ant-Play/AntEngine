#include "EditorContext.h"
#include "EditorSceneDialogs.h"
#include "EditorSceneImports.h"
#include "EditorVirtualPreview.h"
#include "IO/AtomicFileWriter.h"
#include "AntMeshLoader.h"

#include "Actor.h"
#include "BoxColliderComponent.h"
#include "EditorInspectorModel.h"
#include "ManagedComponent.h"
#include "MaterialAsset.h"
#include "PrefabDocument.h"
#include "DirectionalLightComponent.h"
#include "SkyLightComponent.h"
#include "SceneComponent.h"
#include "SceneDocument.h"
#include "SceneReflection.h"
#include "ScriptComponent.h"
#include "StaticMeshComponent.h"
#include "TextureAsset.h"
#include "VirtualAsset.h"

#include <catch_amalgamated.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <thread>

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

TEST_CASE("Startup geometry is staged from verified pages only after a successful scene load",
    "[Editor][Imports][VirtualPreview]")
{
    using namespace Ant::Asset;
    using Ant::Editor::EditorVirtualPreview;
    DocumentProject fixture;
    auto& context = fixture.context;
    auto& manager = context.GetAssetManager();
    const auto root = fixture.root / "Content";
    const auto config = fixture.root / "Config/Rendering.json";
    const auto file = root / "Preview.antmesh";
    const auto meta = root / "Preview.antmeta";
    fs::create_directories(config.parent_path());
    const auto write = [](const fs::path& target, std::string_view data) {
        std::ofstream stream(target, std::ios::binary | std::ios::trunc);
        stream.write(data.data(), static_cast<std::streamsize>(data.size()));
        REQUIRE(stream.good());
    };
    std::vector<StaticMeshVertex> vertices;
    std::vector<std::uint32_t> indices;
    for (unsigned y = 0; y <= 48; ++y)
        for (unsigned x = 0; x <= 64; ++x)
        {
            vertices.push_back({{x / 64., y / 48., .0002 * ((x + y * 2) % 11)}, {x / 64., y / 48.}});
            if (x == 64 || y == 48) continue;
            const auto a = y * 65 + x;
            indices.insert(indices.end(), {a, a+1, a+66, a, a+66, a+65});
        }
    const auto bytes = SaveAntMesh(StaticMeshAsset(std::move(vertices), std::move(indices)));
    REQUIRE(bytes);
    write(file, bytes.GetValue());
    const auto hash = Ant::IO::AtomicFileWriter::ComputeFingerprint(bytes.GetValue()).ToHexString();
    write(meta, R"({"FileVersion":1,"Id":"446ffa5c-0bf8-453d-a4b9-2c6eaabf5415","Type":"StaticMesh",)"
        R"("Tags":{"VirtualGeometry":"true","AntImportPayloadSHA256":")" + hash + R"("}})");
    write(config, R"({"Version":1,"Profile":"Desktop"})");
    REQUIRE(context.RescanProject().IsValid());
    const AssetReference ref("asset://Game/Preview.antmesh");
    const auto loaded = manager.Load(ref);
    INFO(loaded.m_Handle.IsValid());
    REQUIRE(loaded.IsValid());
    const auto handle = loaded.m_Handle;
    const auto refs = manager.GetReferenceCountForTesting(handle);
    const auto& live = context.GetViewportAssetResolver();
    (void)live.GetMutationRevision();
    REQUIRE_FALSE(live.ResolveVirtualAsset(handle));
    Succeeds(context.WaitForVirtualPreviews(std::chrono::steady_clock::now()+std::chrono::seconds(15)));
    const auto index = live.ResolveVirtualAsset(handle);
    REQUIRE(index);
    REQUIRE(index->ReadPage(0));
    const auto page = index->m_PayloadFile;
    const auto pages = ReadFile(page);
    const auto metadata = ReadFile(meta);
    const std::array candidates{context.GetAssetRegistry().FindByPath(ref.GetAssetPath())};
    REQUIRE(candidates.front());

    const auto check = [&](bool ready, bool abandon = false) {
        EditorVirtualPreview resolver(context.GetAssetRegistry(),manager,context.GetProjectContext(),context.AssetViewer());
        auto batch = resolver.BeginStartupReads(candidates);
        if (!batch) SKIP("Startup geometry reads are disabled or unavailable on this machine");
        CHECK(resolver.GetStats().m_Ready == 0);
        if (abandon) batch.reset();
        else resolver.PublishStartupReads(std::move(batch), true);
        CHECK(resolver.GetStats().m_Ready == (ready ? 1u : 0u));
        CHECK(resolver.GetStats().m_CacheHits == (ready ? 1u : 0u));
        CHECK(resolver.GetStats().m_Failed == 0);
        CHECK(manager.GetReferenceCountForTesting(handle) == refs);
        if (ready)
        {
            const auto hit = resolver.ResolveVirtualAsset(handle);
            REQUIRE(hit);
            CHECK(hit->m_PayloadFile == page);
            CHECK(hit->ReadPage(0).GetValue() == index->ReadPage(0).GetValue());
            CHECK(resolver.ResolveVirtualMeshFallback(handle) != manager.ResolveStaticMesh(handle));
        }
    };

    check(true);
    check(false, true);
    write(meta, metadata + "\n");
    check(false);
    write(meta, metadata);
    auto other = bytes.GetValue();
    other.back() ^= 1;
    write(file, other);
    check(false);
    write(file, bytes.GetValue());
    write(page, "truncated");
    check(false);
    CHECK(ReadFile(page) == "truncated");
    write(page, pages);
    check(true);
    write(config, R"({"Version":1,"Profile":"Desktop","VirtualGeometry":false})");
    EditorVirtualPreview disabled(context.GetAssetRegistry(),manager,context.GetProjectContext(),context.AssetViewer());
    CHECK_FALSE(disabled.BeginStartupReads(candidates));
    CHECK(manager.Release(handle));
}

TEST_CASE("The scene import window rejects changed input without publishing another asset",
          "[Editor][Imports][Performance]")
{
    using namespace Ant::Asset;
    DocumentProject project;
    auto& context = project.context;
    const auto folder = project.root / "Content/Textures";
    AssetData scene;
    scene.m_Type = AssetType::Scene;
    const auto payload = SaveAntTexture(TextureAsset(256, 256, TexturePixelFormat::R8G8B8A8Unorm,
        1024, std::vector<std::uint8_t>(256 * 256 * 4, 125)));
    for (int i = 0; i < 28; ++i)
    {
        const auto name = "Input" + std::to_string(i);
        std::ofstream out(folder/(name + ".anttex"), std::ios::binary);
        out.write(payload.data(), static_cast<std::streamsize>(payload.size()));
        REQUIRE(out.good());
        std::ofstream(folder/(name+".antmeta")) << "{\"FileVersion\":1,\"Id\":\"" <<
            Ant::Guid::NewGuid().ToString() << "\",\"Type\":\"Texture\"}";
        scene.m_Dependencies.emplace_back("asset://Game/Textures/" + name + ".anttex");
    }
    REQUIRE(context.RescanProject().IsValid());
    auto& manager = context.GetAssetManager();
    const auto count = manager.GetLoadedCount();
    {
        Ant::Editor::EditorSceneImports window(context, true);
        window.Schedule(scene);
        const auto& stats = context.GetLastImportStats();
        if (!stats.workers)
            SKIP("Parallel decode is disabled or the system has insufficient headroom");
        REQUIRE(stats.scheduled >= 2);
        CHECK(stats.scheduled <= stats.workers * 3);
        const auto* first = context.GetAssetRegistry().FindByPath(scene.m_Dependencies[0].GetAssetPath());
        const auto* second = context.GetAssetRegistry().FindByPath(scene.m_Dependencies[1].GetAssetPath());
        REQUIRE(first);
        REQUIRE(second);
        std::ofstream(first->m_SourceFile, std::ios::binary | std::ios::app).put('X');
        const auto changed = window.Take(*first);
        REQUIRE(changed);
        CHECK_FALSE(changed->IsValid());
        CHECK(changed->m_ErrorMessage.find("changed") != std::string::npos);
        auto staged = *second;
        staged.m_bPackageEntry = true;
        CHECK_FALSE(window.Take(staged));
        auto loaded = window.Take(*second);
        REQUIRE(loaded);
        REQUIRE(loaded->IsValid());
        REQUIRE(loaded->m_LoadedAsset.m_Texture);
        CHECK(loaded->m_LoadedAsset.m_Texture->GetWidth() == 256);
        CHECK_FALSE(window.Take(*second));
        CHECK(stats.consumed == 1);
        CHECK(manager.GetLoadedCount() == count);
    }
    // Early scope exit joins or cancels all remaining work. The next
    // ordinary open uses the original decoder and publishes normally.
    CHECK(manager.GetLoadedCount() == count);
    Succeeds(context.GetDocument().OpenStartup());
}

TEST_CASE("Cancelling a pending viewport launch never exchanges the editable world", "[Editor][Managed][Play]")
{
    DocumentProject project;
    auto& ctx = project.context;
    auto& doc = ctx.GetDocument();
    Succeeds(doc.OpenStartup());
    const auto bytes = ReadFile(project.startup);
    fs::create_directories(project.root / "Game");
    std::ofstream(project.root / "Game/gameplay.json") << "{}";
    std::ofstream(project.root / "Sample.antcook") <<
        R"({"Version":1,"Managed":{"Project":"Game/Unavailable.csproj","Assembly":"Unavailable","Inputs":[]}})";

    Succeeds(ctx.RequestViewportPlay());
    CHECK(ctx.PreparingViewportPlay());
    CHECK_FALSE(ctx.IsPlaying());
    CHECK_FALSE(ctx.RequestViewportPlay());
    CHECK_FALSE(ctx.Play(true));
    ctx.StopPlay();
    Succeeds(ctx.TickPlay(0));
    CHECK_FALSE(ctx.PreparingViewportPlay());
    CHECK_FALSE(ctx.IsPlaying());

    Succeeds(ctx.RequestViewportPlay());
    Succeeds(doc.CreateActor("Changed while preparing"));
    CHECK_FALSE(ctx.TickPlay(0));
    CHECK_FALSE(ctx.PreparingViewportPlay());
    CHECK_FALSE(ctx.IsPlaying());
    CHECK(&ctx.GetViewportWorld() == &ctx.GetWorld());
    CHECK(doc.IsDirty());
    Succeeds(doc.Undo());
    Succeeds(ctx.RequestViewportPlay());
    REQUIRE(ctx.OpenProject(project.file, true).IsValid());
    CHECK_FALSE(ctx.PreparingViewportPlay());
    CHECK_FALSE(ctx.IsManagedSchemaPending());
    CHECK_FALSE(ctx.IsPlaying());
    CHECK(ctx.GetManagedComponentSchemaDiagnostic().empty());
    CHECK(ReadFile(project.startup) == bytes);
}

TEST_CASE("Foliage strokes preserve their seed, references and history across scene tabs", "[Editor][Document][M40][M42]")
{
    using Document = Ant::Editor::EditorSceneDocument;
    DocumentProject fixture;
    auto& document = fixture.context.GetDocument();
    Succeeds(document.OpenStartup());
    const auto original = document.GetSceneId();
    const auto fork = fixture.root / "Content/Scenes/Terrace.antscene";
    Succeeds(document.SaveAs(fork));
    const auto terrace = document.GetSceneId();
    REQUIRE(terrace != original);
    const auto before = ReadFile(fork);

    Document::Brush brush;
    brush.m_bProject = false;
    brush.m_Count = 8;
    brush.m_Radius = 4;
    brush.m_Seed = 1228;
    brush.m_Spacing = .56;
    brush.m_Exclude.push_back({0, 0, 1});
    brush.m_Layers = {{"asset://Game/Meshes/Triangle.antmesh", 0},
                      {"asset://Game/Meshes/Triangle.antmesh", 14}};
    std::vector<Document::Placement> first, next;
    Succeeds(document.PaintFoliage(brush, first));
    REQUIRE(first.size() == 8);
    const auto last = document.GetSelectedActorId();
    Succeeds(document.OpenTab(fixture.startup));
    REQUIRE(document.GetSceneId() == original);
    CHECK(document.HasDirtyBackgroundTab());
    CHECK_FALSE(document.CloseTab(terrace));
    CHECK_FALSE(document.IsDirty());
    Succeeds(document.SwitchTab(terrace));
    CHECK(document.GetSelectedActorId() == last);
    REQUIRE(document.IsDirty());
    Succeeds(document.Undo());
    CHECK_FALSE(document.IsDirty());
    CHECK(ReadFile(fork) == before);
    Succeeds(document.PaintFoliage(brush, next));
    REQUIRE(next.size() == first.size());
    for (std::size_t i = 0; i < next.size(); ++i)
    {
        const auto a = first[i].m_Transform.GetPosition();
        const auto b = next[i].m_Transform.GetPosition();
        CHECK(a.X() == b.X());
        CHECK(a.Y() == b.Y());
        CHECK(a.X()*a.X()+a.Y()*a.Y() >= 1);
        CHECK(first[i].m_Seed == next[i].m_Seed);
    }
    Succeeds(document.Save());
    Succeeds(document.Reopen());
    CHECK(ReadFile(fork).find("FoliageComponent") != std::string::npos);
    const auto references = document.FindReferences("asset://Game/Meshes/Triangle.antmesh");
    REQUIRE(references);
    CHECK(references.GetValue().size() >= next.size()*2);
    brush.m_Exclude.front() = {0, 0, 10};
    CHECK_FALSE(document.PaintFoliage(brush, next));
    brush.m_Layers.back().m_Path = "asset://Game/Meshes/Missing.antmesh";
    brush.m_Exclude.clear();
    CHECK_FALSE(document.PaintFoliage(brush, next));
    CHECK_FALSE(document.IsDirty());
    Succeeds(document.CloseTab(terrace));
    CHECK(document.GetSceneId() == original);
    CHECK_FALSE(document.CloseTab(original));
}

TEST_CASE("Material overrides save atomically and parent changes refresh live descendants", "[Editor][Material]")
{
    using namespace Ant::Asset;
    DocumentProject fixture;
    auto& context = fixture.context;
    auto& assets = context.GetAssetManager();
    const auto directory = fixture.root / "Content/Materials";
    const auto parent = directory / "Checker.antmat";
    const auto child = directory / "Finish.antmat";
    const auto grandchild = directory / "Sign.antmat";
    const auto childRef = AssetReference("asset://Game/Materials/Finish.antmat");
    const auto grandchildRef = AssetReference("asset://Game/Materials/Sign.antmat");
    const auto write = [](const fs::path& path, std::string_view content) {
        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        file << content;
        REQUIRE(file.good());
    };
    write(directory / "Finish.antmeta", R"({"FileVersion":1,"Id":"AD0D7391-0678-4F5B-B4AB-66CC171FAA11","Type":"Material"})");
    write(directory / "Sign.antmeta", R"({"FileVersion":1,"Id":"AD0D7391-0678-4F5B-B4AB-66CC171FAA12","Type":"Material"})");
    write(child,
        "AntMaterial 4\nDebugName = \"Finish\"\nParent = asset://Game/Materials/Checker.antmat\n"
        "Override.Roughness = 0.25\nOverride.DoubleSided = true\n");
    write(grandchild,
        "AntMaterial 4\nParent = asset://Game/Materials/Finish.antmat\nOverride.AlbedoTexture = \n");
    REQUIRE(context.RescanProject().IsValid());
    const auto finish = assets.Load(childRef);
    const auto sign = assets.Load(grandchildRef);
    REQUIRE(finish.IsValid());
    REQUIRE(sign.IsValid());
    const auto inherited = assets.ResolveMaterial(sign.m_Handle);
    REQUIRE(inherited);
    CHECK(inherited->GetBaseColor().G() == Catch::Approx(.4f));
    CHECK(inherited->GetSurfaceParameters().m_Roughness == Catch::Approx(.25f));
    CHECK(inherited->GetSurfaceParameters().m_bDoubleSided);
    CHECK_FALSE(inherited->GetLoadedAlbedoTextureHandle().IsValid());
    CHECK(assets.ResolveMaterial(finish.m_Handle)->GetLoadedAlbedoTextureHandle().IsValid());

    auto edit = context.EditMaterialInstance(childRef, "BaseColor", "Color(0.4, 0.8, 0.1, 1)");
    INFO((edit.HasValue() ? "" : edit.GetError()));
    REQUIRE(edit.HasValue());
    CHECK(assets.ResolveMaterial(sign.m_Handle)->GetBaseColor().G() == Catch::Approx(.8f));
    const auto edited = ReadFile(child);
    CHECK_FALSE(context.EditMaterialInstance(childRef, "NormalTexture", "asset://Game/Materials/Checker.antmat"));
    CHECK(ReadFile(child) == edited);
    CHECK(assets.ResolveMaterial(sign.m_Handle)->GetBaseColor().G() == Catch::Approx(.8f));
    CHECK_FALSE(context.EditMaterialInstance(childRef, "BaseColor", std::nullopt, "incorrect-fingerprint"));

    const auto cleared = context.EditMaterialInstance(childRef, "BaseColor", std::nullopt, edit.GetValue());
    INFO((cleared.HasValue() ? "" : cleared.GetError()));
    REQUIRE(cleared);
    CHECK(ReadFile(child).find("Override.BaseColor") == std::string::npos);
    CHECK(assets.ResolveMaterial(sign.m_Handle)->GetBaseColor().G() == Catch::Approx(.4f));

    const auto originalParent = ReadFile(parent);
    write(parent, "AntMaterial 3\nBaseColor = Color(0.2, 0.6, 0.8, 1)\nAlphaMode = MASK\nAlphaCutoff = 0.7\n");
    REQUIRE(context.RescanProject().IsValid());
    CHECK(assets.ResolveMaterial(sign.m_Handle)->GetBaseColor().G() == Catch::Approx(.6f));
    CHECK(assets.ResolveMaterial(sign.m_Handle)->GetSurfaceParameters().m_AlphaCutoff == Catch::Approx(.7f));
    CHECK(assets.ResolveMaterial(sign.m_Handle)->GetSurfaceParameters().m_bDoubleSided);

    const auto stable = assets.ResolveMaterial(sign.m_Handle);
    write(parent, "AntMaterial 4\nParent = asset://Game/Materials/Sign.antmat\n");
    CHECK_FALSE(context.RescanProject().IsValid());
    CHECK(assets.ResolveMaterial(sign.m_Handle) == stable);
    write(parent, originalParent);
    REQUIRE(context.RescanProject().IsValid());
    CHECK(assets.ResolveMaterial(sign.m_Handle)->GetBaseColor().G() == Catch::Approx(.4f));
    CHECK(assets.Release(sign.m_Handle));
    CHECK(assets.Release(finish.m_Handle));
}

TEST_CASE("Tagged editor textures publish checked preview pages from the project derived cache", "[Editor][Virtual]")
{
    using namespace Ant::Asset;
    DocumentProject fixture;
    auto& context = fixture.context;
    auto& manager = context.GetAssetManager();
    const auto folder = fixture.root / "Content/Textures";
    const auto cache = fixture.root / "Saved/DerivedData/VirtualPreview";
    const auto path = folder / "Preview.anttex";
    const auto meta = folder / "Preview.antmeta";
    const auto writeTexture = [&](std::uint8_t channel) {
        std::vector<std::uint8_t> rgba(128 * 128 * 4, 255);
        for (std::size_t offset = 0; offset < rgba.size(); offset += 4)
            rgba[offset] = channel;
        const auto bytes = SaveAntTexture(TextureAsset(128, 128, TexturePixelFormat::R8G8B8A8Srgb,
            128 * 4, std::move(rgba)));
        std::ofstream output(path, std::ios::binary | std::ios::trunc);
        output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        REQUIRE(output.good());
    };
    writeTexture(111);
    std::ofstream(meta) <<
        R"({"FileVersion":1,"Id":"ad0d7391-0678-4f5b-b4ab-66cc171faa21","Type":"Texture","Tags":{"VirtualTexture":"true"}})";
    REQUIRE(context.RescanProject().IsValid());
    const auto loaded = manager.Load(AssetReference("asset://Game/Textures/Preview.anttex"));
    REQUIRE(loaded.IsValid());
    const auto& viewport = context.GetViewportAssetResolver();
    (void)viewport.GetMutationRevision();
    CHECK_FALSE(viewport.ResolveVirtualAsset(loaded.m_Handle));
    CHECK(context.GetVirtualPreviewStats().m_Pending == 1);
    CHECK(viewport.ResolveTexture(loaded.m_Handle)->GetWidth() == 128);

    const auto ready = [&]() -> Ant::SharedPtr<const VirtualAssetIndex> {
        for (int attempt = 0; attempt < 2'000; ++attempt)
        {
            (void)viewport.GetMutationRevision();
            if (const auto index = viewport.ResolveVirtualAsset(loaded.m_Handle))
                return index;
            if (context.GetVirtualPreviewStats().m_Failed)
                break;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        return {};
    };
    const auto first = ready();
    REQUIRE(first);
    CHECK(context.GetVirtualPreviewStats().m_Ready == 1);
    CHECK(viewport.ResolveVirtualTextureFallback(loaded.m_Handle)->GetWidth() == 64);
    CHECK(fs::is_regular_file(first->m_PayloadFile));
    CHECK(fs::equivalent(first->m_PayloadFile.parent_path(), cache / "Pages"));
    REQUIRE(first->ReadPage(0));
    CHECK(static_cast<std::uint8_t>(first->ReadPage(0).GetValue().front()) == 111);

    CHECK(context.GetVirtualPreviewStats().m_CacheHits == 0);
    const auto rescan=[&]{
        REQUIRE(context.RescanProject().IsValid());
        (void)viewport.GetMutationRevision();
        CHECK_FALSE(viewport.ResolveVirtualAsset(loaded.m_Handle));
        auto next=ready();
        REQUIRE(next);
        return next;
    };
    const auto hit=rescan();
    CHECK(hit->m_PayloadFile==first->m_PayloadFile);
    CHECK(context.GetVirtualPreviewStats().m_CacheHits==1);
    {
        auto record=cache/"Records"/hit->m_PayloadFile.filename();
        record.replace_extension(".asset");
        REQUIRE(fs::is_regular_file(record));
        std::ofstream(record,std::ios::binary|std::ios::trunc)<<"incomplete cached asset";
    }
    const auto repaired=rescan();
    CHECK(context.GetVirtualPreviewStats().m_CacheHits==0);
    REQUIRE(repaired->ReadPage(0));
    CHECK(static_cast<std::uint8_t>(repaired->ReadPage(0).GetValue().front())==111);
    std::ofstream(meta) <<
        R"({"FileVersion":1,"Id":"ad0d7391-0678-4f5b-b4ab-66cc171faa21","Type":"Texture","Tags":{"VirtualTexture":"true","Note":"revision"}})";
    const auto metadataChanged=rescan();
    CHECK(metadataChanged->m_PayloadFile!=first->m_PayloadFile);
    CHECK(context.GetVirtualPreviewStats().m_CacheHits==0);

    writeTexture(19);
    REQUIRE(context.RescanProject().IsValid());
    (void)viewport.GetMutationRevision();
    CHECK_FALSE(viewport.ResolveVirtualAsset(loaded.m_Handle));
    const auto changed = ready();
    REQUIRE(changed);
    CHECK(changed->m_PayloadFile != first->m_PayloadFile);
    CHECK(changed->m_PayloadFile != metadataChanged->m_PayloadFile);
    CHECK(context.GetVirtualPreviewStats().m_CacheHits==0);
    REQUIRE(changed->ReadPage(0));
    CHECK(static_cast<std::uint8_t>(changed->ReadPage(0).GetValue().front()) == 19);
    CHECK(manager.Release(loaded.m_Handle));
}

TEST_CASE("Preview publication drains a full queue and ignores unloaded tickets", "[Editor][Virtual][Cache]")
{
    using namespace Ant::Asset;
    DocumentProject fixture;
    auto& context=fixture.context;
    auto& assets=context.GetAssetManager();
    const auto folder=fixture.root/"Content/Textures";
    // The queue can run at most 3 * 32 payloads concurrently. Even when
    // admission is full, the remaining intents must progress without a rescan.
    constexpr int count=103;
    std::array<std::string,count> paths;
    for(int i=0;i<count;++i)
    {
        const auto name="Pane"+std::to_string(i);
        paths[i]="asset://Game/Textures/"+name+".anttex";
        std::vector<std::uint8_t> data(128*128*4,255);
        for(std::size_t k=0;k<data.size();k+=4) data[k]=std::uint8_t(i+1);
        auto serialized=SaveAntTexture(TextureAsset(128,128,TexturePixelFormat::R8G8B8A8Srgb,512,std::move(data)));
        std::ofstream output(folder/(name+".anttex"),std::ios::binary);
        output.write(serialized.data(),static_cast<std::streamsize>(serialized.size()));
        REQUIRE(output.good());
        std::ofstream(folder/(name+".antmeta"))<<"{\"FileVersion\":1,\"Id\":\""<<Ant::Guid::NewGuid().ToString()
            <<"\",\"Type\":\"Texture\",\"Tags\":{\"VirtualTexture\":\"true\"}}";
    }
    REQUIRE(context.RescanProject().IsValid());
    const auto& resolver=context.GetViewportAssetResolver();
    std::array<AssetHandle,count> handles;
    for(int i=0;i<count;++i)
    {
        auto loaded=assets.Load(AssetReference(paths[i]));
        REQUIRE(loaded.IsValid());
        handles[i]=loaded.m_Handle;
    }
    (void)resolver.GetMutationRevision();
    context.BeginVirtualPreviewFrame(false);
    for(const auto h:handles) (void)resolver.ResolveVirtualAsset(h);
    CHECK(context.GetVirtualPreviewStats().m_Pending==count);
    const auto started=std::chrono::steady_clock::now();
    const auto revision=resolver.GetMutationRevision();
    while(context.GetVirtualPreviewStats().m_Staged<8 &&
          std::chrono::steady_clock::now()-started<std::chrono::seconds(15))
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        (void)resolver.GetMutationRevision();
    }
    REQUIRE(resolver.GetMutationRevision()==revision);
    // Compilation can outlive preview construction. No new texture may reach
    // a live draw, even when multiple views poll in the same frame.
    REQUIRE(context.GetVirtualPreviewStats().m_Staged>=8);
    REQUIRE(context.GetVirtualPreviewStats().m_Ready==0);
    CHECK_FALSE(resolver.ResolveVirtualAsset(handles.front()));
    context.BeginVirtualPreviewFrame(true);
    const auto publication=resolver.GetMutationRevision();
    REQUIRE(publication>revision);
    if (const auto* delta = resolver.LastVirtualPublication())
    {
        CHECK(delta->m_From == revision);
        CHECK(delta->m_To == publication);
        CHECK(delta->m_Changed.size() == 2);
        for (const auto& h : delta->m_Changed) CHECK(resolver.ResolveVirtualAsset(h));
    }
    CHECK(context.GetVirtualPreviewStats().m_Ready==2);
    CHECK(resolver.GetMutationRevision()==publication);
    context.BeginVirtualPreviewFrame(true);
    CHECK(resolver.GetMutationRevision()>publication);
    CHECK(context.GetVirtualPreviewStats().m_Ready==4);
    // The explicit capture barrier below drains even with a closed live gate.
    context.BeginVirtualPreviewFrame(false);
    for(int i=0;i<count;i+=3) CHECK(assets.Release(handles[i]));
    (void)resolver.GetMutationRevision();
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(40);
    if (const auto* delta = resolver.LastVirtualPublication())
        CHECK(delta->m_From == 0);
    Succeeds(context.WaitForVirtualPreviews(deadline));
    const auto stats=context.GetVirtualPreviewStats();
    CHECK(stats.m_Ready==count - (count+2)/3);
    CHECK(stats.m_Failed==0);
    CHECK(stats.m_Pending==0);
    for(int i=0;i<count;++i)
    {
        if(i%3==0)
        {
            CHECK_FALSE(assets.IsLoaded(handles[i]));
            continue;
        }
        const auto index=resolver.ResolveVirtualAsset(handles[i]);
        REQUIRE(index);
        const auto page=index->ReadPage(0);
        REQUIRE(page);
        CHECK(static_cast<unsigned char>(page.GetValue().front())==i+1);
        CHECK(assets.Release(handles[i]));
    }
    (void)resolver.GetMutationRevision();
    CHECK(context.GetVirtualPreviewStats().m_Ready==0);
}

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
    CHECK_FALSE(savedPlay->m_TaskId.IsZero());
    CHECK(savedPlay->m_TaskId == dialogs.GetScenePlayStatus().m_TaskId);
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

TEST_CASE("A queued staged Play task can be canceled before launching Cook", "[Editor][Play][M21]")
{
    using namespace Ant::Editor;
    DocumentProject fixture;
    Succeeds(fixture.context.GetDocument().OpenStartup());
    EditorSceneDialogs dialogs(fixture.context);
    REQUIRE(dialogs.RequestScenePlay(EditorScenePlayAction::PlaySaved));
    const auto task = dialogs.GetScenePlayStatus().m_TaskId;
    REQUIRE_FALSE(task.IsZero());
    dialogs.CancelScenePlay();
    CHECK(dialogs.GetScenePlayStatus().m_TaskId == task);
    CHECK(dialogs.GetScenePlayStatus().m_Phase == EditorScenePlayPhase::Canceled);
    CHECK_FALSE(dialogs.TakeScenePlayRequest());
    CHECK_FALSE(dialogs.TakeScenePlayCancel());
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

TEST_CASE("Viewport Play simulates unsaved edits in an isolated world and steps once while paused",
          "[Editor][Play][M21]")
{
    using namespace Ant;
    DocumentProject fixture;
    auto& context = fixture.context;
    auto& doc = context.GetDocument();
    Succeeds(doc.OpenStartup());
    const auto saved = ReadFile(fixture.startup);
    fs::create_directory(fixture.root / "Content/Scripts");
    std::ofstream(fixture.root / "Content/Scripts/Motion.antscript")
        << "AntScript 1\nTick MoveRootPerSecond 60 0 0\n";
    REQUIRE(context.RescanProject().IsValid());
    Succeeds(doc.CreateActor("Unsaved mover"));
    const auto id = doc.GetSelectedActorId();
    Succeeds(doc.AddComponent(id, "ScriptComponent"));
    const auto* author = context.GetWorld().GetSceneObjectRegistry().ResolveActor(id).m_Actor;
    REQUIRE(author);
    const auto* script = author->GetComponent<Script::ScriptComponent>();
    REQUIRE(script);
    Succeeds(doc.SetProperty(script->GetSceneObjectId(), "ScriptName",
        Reflection::PropertyValue::FromString("asset://Game/Scripts/Motion.antscript")));
    const auto start = context.GetWorld().GetSceneObjectRegistry().ResolveActor(id).m_Actor->GetActorLocation();
    Succeeds(context.Play());
    REQUIRE(&context.GetViewportWorld() != &context.GetWorld());
    const auto getLocation = [&] {
        const auto* mover = context.GetViewportWorld().GetSceneObjectRegistry().ResolveActor(id).m_Actor;
        REQUIRE(mover);
        return mover->GetActorLocation();
    };
    context.PausePlay(true);
    Succeeds(context.TickPlay(0.25));
    CHECK(getLocation().Equals(start, 1e-12));
    context.StepPlay();
    Succeeds(context.TickPlay(0.25));
    CHECK_THAT(getLocation().X() - start.X(), Catch::Matchers::WithinAbs(1.0, 1e-6));
    Succeeds(context.TickPlay(0.25));
    CHECK_THAT(getLocation().X() - start.X(), Catch::Matchers::WithinAbs(1.0, 1e-6));

    context.StopPlay();
    Succeeds(context.TickPlay(0.0));
    CHECK(&context.GetViewportWorld() == &context.GetWorld());
    CHECK(getLocation().Equals(start, 1e-12));
    CHECK(doc.GetSelectedActorId() == id);
    CHECK(doc.IsDirty());
    CHECK(doc.CanUndo());
    CHECK(ReadFile(fixture.startup) == saved);
}

TEST_CASE("Batch transform validation inspects proposed prefab values without altering live objects",
          "[Editor][Prefab][Transform]")
{
    using namespace Ant;
    using namespace Ant::Serialization;
    using Value=Ant::Reflection::PropertyValue;
    DocumentProject fixture;
    auto& context=fixture.context;
    auto& doc=context.GetDocument();
    Succeeds(doc.OpenStartup());
    const auto path=fixture.root/"Content/Bounds.antprefab";
    Succeeds(doc.CreatePrefab(path,doc.GetSelectedActorId()));
    Succeeds(doc.PlacePrefab(Asset::AssetReference("asset://Game/Bounds.antprefab")));
    const auto id=doc.GetSelectedActorId();
    const SceneValidationServices services{&context.GetTypeRegistry(),&context.GetActorTypeCatalog()};
    const auto asset=ParsePrefabDocument(ReadFile(path),services);
    REQUIRE(asset);
    const auto text=doc.GetCanonicalScene();
    REQUIRE(text);
    const auto parsed=ParseMigrateValidateSceneDocument(std::as_bytes(std::span(text.GetValue())),services);
    REQUIRE(parsed);
    const auto& level=parsed.GetValue().GetDocument();
    const auto actor=std::ranges::find(level.m_Actors,id,&SceneActorRecord::m_Id);
    REQUIRE(actor!=level.m_Actors.end());
    const auto root=std::ranges::find(actor->m_Components,actor->m_RootComponentId,&SceneComponentRecord::m_Id);
    REQUIRE(root!=actor->m_Components.end());
    const auto field=std::ranges::find(root->m_Properties,"RelativeTransform",&ScenePropertyRecord::m_Name);
    REQUIRE(field!=root->m_Properties.end());
    const auto start=field->m_Value.AsTransform();
    auto moved=start;
    moved.SetLocation(start.GetLocation()+Math::Vector3(3,5,2));
    const auto next=Value::FromTransform(moved);
    const auto invalid=Value::FromBool(true);
    auto candidate=*doc.GetPrefabInstance(id);
    const std::array pending{PrefabPendingValue{&field->m_Value,&next}};
    const std::array bad{PrefabPendingValue{&field->m_Value,&invalid}};
    Succeeds(ValidatePrefabMapping(*actor,candidate,asset.GetValue()));
    CHECK_FALSE(ValidatePrefabMapping(*actor,candidate,asset.GetValue(),true,pending));
    CHECK_FALSE(ValidatePrefabMapping(*actor,candidate,asset.GetValue(),true,bad));
    auto change=next;
    Succeeds(ReconcilePrefabValue(*actor,candidate,asset.GetValue(),root->m_Id,"RelativeTransform",change));
    Succeeds(ValidatePrefabMapping(*actor,candidate,asset.GetValue(),true,pending));
    CHECK(field->m_Value.AsTransform().IsNearlyEqual(start));
    CHECK(doc.GetCanonicalScene().GetValue()==text.GetValue());
    Succeeds(doc.SetTransform(id,moved));
    CHECK(doc.GetPrefabInstance(id)->m_Overrides.size()==1);
    Succeeds(doc.SetTransform(id,start));
    CHECK(doc.GetPrefabInstance(id)->m_Overrides.empty());
    Succeeds(doc.Undo());
    CHECK(doc.GetPrefabInstance(id)->m_Overrides.size()==1);
    Succeeds(doc.Redo());
    CHECK(doc.GetCanonicalScene().GetValue()==text.GetValue());
}

TEST_CASE("Repeated mesh prefabs retain unrelated actors, bindings, and last-use dependencies",
          "[Editor][Prefab][M17]")
{
    using namespace Ant;
    using namespace Ant::Asset;
    DocumentProject fixture;
    auto& context = fixture.context;
    auto& doc = context.GetDocument();
    Succeeds(doc.OpenStartup());
    const auto source = doc.GetSelectedActorId();
    const auto path = fixture.root / "Content/Shared.antprefab";
    Succeeds(doc.CreatePrefab(path, source));
    const auto logical = AssetPath::Parse("asset://Game/Shared.antprefab").GetValue();
    const auto* asset = context.GetAssetRegistry().FindByPath(logical);
    REQUIRE(asset);
    const auto reference = AssetReference::FromIdAndPath(asset->m_Id, logical, AssetType::Prefab);
    Succeeds(doc.PlacePrefab(reference));
    const auto first = doc.GetSelectedActorId();
    const auto& objects = context.GetWorld().GetSceneObjectRegistry();
    const auto* survivor = objects.ResolveActor(first).m_Actor;
    REQUIRE(survivor);
    const auto prefabHandle = context.GetAssetManager().FindLoadedHandle(logical);
    REQUIRE(prefabHandle.IsValid());
    const auto count = context.GetAssetManager().GetReferenceCountForTesting(prefabHandle);

    Succeeds(doc.PlacePrefab(reference));
    const auto second = doc.GetSelectedActorId();
    CHECK(objects.ResolveActor(first).m_Actor == survivor);
    const auto* secondActor = objects.ResolveActor(second).m_Actor;
    REQUIRE(secondActor);
    REQUIRE(secondActor->GetRootComponent());
    const auto component = secondActor->GetRootComponent()->GetSceneObjectId();
    CHECK(context.GetAssetManager().GetReferenceCountForTesting(prefabHandle) == count);
    Succeeds(doc.DeleteActor(second));
    CHECK(objects.ResolveActor(first).m_Actor == survivor);
    const auto original = ReadFile(path);
    std::ofstream(path, std::ios::binary | std::ios::app) << ' ';
    REQUIRE_FALSE(doc.Undo());
    CHECK_FALSE(objects.ResolveActor(second).IsResolved());
    std::ofstream(path, std::ios::binary | std::ios::trunc) << original;
    Succeeds(doc.Undo());
    CHECK(objects.ResolveActor(first).m_Actor == survivor);
    const auto* restored = dynamic_cast<const Scene::StaticMeshComponent*>(objects.ResolveComponent(component).m_Component);
    REQUIRE(restored);
    REQUIRE(context.GetAssetManager().ResolveStaticMesh(restored->GetLoadedStaticMeshHandle()));
    REQUIRE(context.GetAssetManager().ResolveMaterial(restored->GetLoadedMaterialHandle()));
    const auto preview = doc.PreviewPrefabRefresh(second);
    REQUIRE(preview);
    CHECK(preview.GetValue().m_BlockingError.empty());
    REQUIRE(preview.GetValue().m_TemplateFingerprint.size() == 64);
    std::ofstream(path, std::ios::binary | std::ios::app) << ' ';
    CHECK_FALSE(doc.RefreshPrefab(second, preview.GetValue().m_TemplateFingerprint));
    std::ofstream(path, std::ios::binary | std::ios::trunc) << original;
    Succeeds(doc.DeleteActor(second));
    Succeeds(doc.DeleteActor(first));
    CHECK_FALSE(context.GetAssetManager().FindLoadedHandle(logical).IsValid());
    Succeeds(doc.Undo());
    CHECK(objects.ResolveActor(first).IsResolved());
    CHECK(context.GetAssetManager().FindLoadedHandle(logical).IsValid());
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
    Succeeds(doc.SetProperty(skyId, "Environment",
        Reflection::PropertyValue::FromAssetReference("asset://Game/Textures/Checker.anttex")));
    const auto skyTexture = [&] {
        const auto* current = objects.ResolveActor(actorId).m_Actor->GetComponent<Scene::SkyLightComponent>();
        return context.GetAssetManager().ResolveTexture(current->GetLoadedEnvironmentHandle());
    };
    REQUIRE(skyTexture());
    Succeeds(doc.Undo());
    CHECK_FALSE(skyTexture());
    Succeeds(doc.Redo());
    REQUIRE(skyTexture());
    Succeeds(doc.SaveAs(fixture.root/"Content/Scenes/Lighting.antscene"));
    Succeeds(doc.Reopen());
    actor=objects.ResolveActor(actorId).m_Actor;
    REQUIRE(actor);
    REQUIRE(actor->GetComponent<Scene::DirectionalLightComponent>()->GetLightingSettings().m_Resolution==1024);
    CHECK(actor->GetComponent<Scene::SkyLightComponent>()->GetLightingSettings().m_Intensity==.75f);
    REQUIRE(skyTexture());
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

TEST_CASE("Reopen of an unchanged savepoint replaces the World and retains owned asset handles",
          "[Editor][Document][M17]")
{
    DocumentProject fixture;
    auto& context = fixture.context;
    auto& doc = context.GetDocument();
    Succeeds(doc.OpenStartup());
    const auto actor = doc.GetSelectedActorId();
    const auto oldHandle = context.GetSelection().GetSelectedActor();
    const auto sceneId = doc.GetSceneId();
    const auto assetRevision = context.GetAssetManager().GetMutationRevision();

    Succeeds(doc.Reopen());
    CHECK(doc.GetSceneId() == sceneId);
    CHECK(doc.GetSelectedActorId() == actor);
    CHECK_FALSE(doc.IsDirty());
    CHECK_FALSE(doc.CanUndo());
    CHECK(context.GetWorld().ResolveActor(oldHandle) == nullptr);
    CHECK(context.GetWorld().GetSceneObjectRegistry().ResolveActor(actor).IsResolved());
    CHECK(context.GetAssetManager().GetMutationRevision() == assetRevision);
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

TEST_CASE("Transform commits and replay retain live handles and reject an entire invalid selection",
          "[Editor][Document][M27]")
{
    using namespace Ant;
    DocumentProject fixture;
    auto& context = fixture.context;
    auto& doc = context.GetDocument();
    auto& world = context.GetWorld();
    const auto& objects = world.GetSceneObjectRegistry();
    Succeeds(doc.OpenStartup());
    const auto meshActor = doc.GetSelectedActorId();
    Succeeds(doc.AddComponent(meshActor, "BoxColliderComponent"));
    Succeeds(doc.CreateActor("Second root"));
    const auto second = doc.GetSelectedActorId();
    Succeeds(doc.Save());
    const auto original = doc.GetCanonicalScene();
    REQUIRE(original);
    const auto disk = doc.GetOpenedDiskFingerprint();
    const auto* mesh = objects.ResolveActor(meshActor).m_Actor;
    const auto* other = objects.ResolveActor(second).m_Actor;
    REQUIRE(mesh);
    REQUIRE(other);
    const auto* shape = mesh->GetComponent<Scene::BoxColliderComponent>();
    const auto* root = mesh->GetComponent<Scene::StaticMeshComponent>();
    REQUIRE(shape);
    REQUIRE(root);
    const auto meshHandle = root->GetLoadedStaticMeshHandle();
    const auto initialShape = Scene::ResolveBoxCollider(*shape);
    REQUIRE(initialShape);
    const auto initialRevision = shape->GetTransformRevision();
    const auto meshBefore = mesh->GetActorTransform();
    const auto secondBefore = other->GetActorTransform();
    auto meshAfter = meshBefore;
    meshAfter.SetLocation(meshBefore.GetLocation() + Math::Vector3(2, 0, 0));
    auto secondAfter = secondBefore;
    secondAfter.SetLocation(secondBefore.GetLocation() + Math::Vector3(0, 3, 0));
    auto invalid = secondAfter;
    invalid.SetRotation(Math::Quaternion(0, 0, 0, 0));
    const auto bytesBefore = doc.GetHistoryBytes();
    const auto worldBefore = world.GetMutationRevision();
    const std::array invalidEdits{Editor::EditorActorTransform{meshActor, meshAfter},
                                  Editor::EditorActorTransform{second, invalid}};
    CHECK_FALSE(doc.SetTransforms(invalidEdits));
    CHECK(world.GetMutationRevision() == worldBefore);
    CHECK(doc.GetHistoryBytes() == bytesBefore);
    CHECK(mesh->GetActorTransform().IsNearlyEqual(meshBefore));
    CHECK(other->GetActorTransform().IsNearlyEqual(secondBefore));

    auto collapsed = meshBefore;
    collapsed.SetScale({0, 1, 1});
    const std::array colliderEdits{Editor::EditorActorTransform{second, secondAfter},
                                   Editor::EditorActorTransform{meshActor, collapsed}};
    const auto rejectedCollider = doc.SetTransforms(colliderEdits);
    CHECK_FALSE(rejectedCollider);
    CHECK(rejectedCollider.GetError().find(meshActor.ToString()) != std::string::npos);
    CHECK(rejectedCollider.GetError().find(shape->GetSceneObjectId().ToString()) != std::string::npos);
    CHECK(world.GetMutationRevision() == worldBefore);
    CHECK(doc.GetHistoryBytes() == bytesBefore);
    CHECK(mesh->GetActorTransform().IsNearlyEqual(meshBefore));
    CHECK(other->GetActorTransform().IsNearlyEqual(secondBefore));

    auto& selection = context.GetSelection();
    selection.SetSelectedActor(mesh->GetHandle());
    selection.ToggleSelectedActor(other->GetHandle());
    const auto selected = doc.GetSelectedActorIds();
    const std::array edits{Editor::EditorActorTransform{meshActor, meshAfter},
                           Editor::EditorActorTransform{second, secondAfter}};
    {
        auto pending = world.BeginMutationBatch();
        REQUIRE(pending);
        CHECK_FALSE(doc.SetTransforms(edits));
        CHECK(world.GetMutationRevision() == worldBefore);
        CHECK(doc.GetHistoryBytes() == bytesBefore);
    }
    Succeeds(doc.SetTransforms(edits));
    CHECK(doc.GetLastEditTiming().m_AffectedObjects == 2);
    CHECK(doc.GetSelectedActorIds() == selected);
    CHECK(doc.GetOpenedDiskFingerprint() == disk);
    CHECK(doc.IsDirty());
    CHECK(root->GetLoadedStaticMeshHandle() == meshHandle);
    CHECK(shape->GetTransformRevision() != initialRevision);
    const auto movedShape = Scene::ResolveBoxCollider(*shape);
    REQUIRE(movedShape);
    CHECK(movedShape.GetValue().m_Center.IsNearlyEqual(initialShape.GetValue().m_Center + Math::Vector3(2, 0, 0)));
    Succeeds(doc.Undo());
    CHECK_FALSE(doc.IsDirty());
    CHECK(doc.GetSelectedActorIds() == selected);
    CHECK(mesh->GetActorTransform().IsNearlyEqual(meshBefore));
    CHECK(other->GetActorTransform().IsNearlyEqual(secondBefore));
    Succeeds(doc.Redo());
    CHECK(mesh->GetActorTransform().IsNearlyEqual(meshAfter));
    CHECK(other->GetActorTransform().IsNearlyEqual(secondAfter));
    REQUIRE(doc.GetCanonicalScene());
    const std::array reset{Editor::EditorActorTransform{meshActor, meshBefore},
                           Editor::EditorActorTransform{second, secondBefore}};
    Succeeds(doc.SetTransforms(reset));
    CHECK_FALSE(doc.IsDirty());
    CHECK(doc.GetCanonicalScene().GetValue() == original.GetValue());

    Succeeds(doc.BeginTransaction());
    Succeeds(doc.SetTransforms(edits));
    CHECK(doc.IsDirty());
    CHECK_FALSE(doc.SetTransforms(invalidEdits));
    Succeeds(doc.CancelTransaction());
    CHECK_FALSE(doc.IsDirty());
    CHECK(objects.ResolveActor(meshActor).m_Actor == mesh);
    CHECK(doc.GetSelectedActorIds() == selected);
    CHECK(doc.GetCanonicalScene().GetValue() == original.GetValue());
    CHECK(doc.GetOpenedDiskFingerprint() == disk);

    Succeeds(doc.BeginTransaction());
    Succeeds(doc.SetTransform(meshActor, meshAfter));
    Succeeds(doc.SetTransform(second, secondAfter));
    Succeeds(doc.CommitTransaction());
    Succeeds(doc.Undo());
    CHECK(mesh->GetActorTransform().IsNearlyEqual(meshBefore));
    CHECK(other->GetActorTransform().IsNearlyEqual(secondBefore));
    CHECK_FALSE(doc.IsDirty());
    Succeeds(doc.Redo());
    Succeeds(doc.Save());
    CHECK(doc.GetOpenedDiskFingerprint() != disk);
    Succeeds(doc.Reopen());
    CHECK(objects.ResolveActor(meshActor).m_Actor->GetActorTransform().IsNearlyEqual(meshAfter));
    CHECK(objects.ResolveActor(second).m_Actor->GetActorTransform().IsNearlyEqual(secondAfter));
}

TEST_CASE("Collider inspector and Save agree with authored geometry validation", "[Editor][Document][M27][Collider]")
{
    using namespace Ant;
    DocumentProject fixture;
    auto& context = fixture.context;
    auto& doc = context.GetDocument();
    auto& world = context.GetWorld();
    Succeeds(doc.OpenStartup());
    const auto actorId = doc.GetSelectedActorId();
    Succeeds(doc.AddComponent(actorId, "BoxColliderComponent"));
    Succeeds(doc.Save());
    const auto before = ReadFile(fixture.startup);
    auto* actor = world.ResolveActor(context.GetSelection().GetSelectedActor());
    REQUIRE(actor);
    auto* shape = actor->GetComponent<Scene::BoxColliderComponent>();
    REQUIRE(shape);
    const auto shapeId = shape->GetSceneObjectId();
    const auto checkDiagnostic = [&](std::string_view message) {
        CHECK(message.find(actorId.ToString()) != std::string_view::npos);
        CHECK(message.find(shapeId.ToString()) != std::string_view::npos);
        CHECK(message.find("RelativeTransform") != std::string_view::npos);
    };

    const auto thin = doc.SetProperty(shapeId, "HalfExtents",
        Reflection::PropertyValue::FromVector3({1e-12, 1, 1}));
    CHECK_FALSE(thin);
    checkDiagnostic(thin.GetError());
    CHECK_FALSE(doc.IsDirty());

    const auto original = actor->GetActorTransform();
    auto collapsed = original;
    collapsed.SetScale({0, 1, 1});
    // A direct runtime mutation can bypass editor transactions. Inspector and
    // Save must still diagnose that live value without replacing the saved file.
    actor->SetActorTransform(collapsed);
    Editor::EditorInspectorModel inspector(context.GetTypeRegistry());
    const auto snapshot = inspector.BuildSnapshot(world, context.GetSelection());
    const auto row = std::ranges::find(snapshot.m_Components, shapeId,
        &Editor::EditorInspectorComponentRow::m_Id);
    REQUIRE(row != snapshot.m_Components.end());
    checkDiagnostic(row->m_Diagnostics);
    const auto saveInvalid = doc.Save();
    CHECK_FALSE(saveInvalid);
    checkDiagnostic(saveInvalid.GetError());
    CHECK(ReadFile(fixture.startup) == before);

    actor->SetActorTransform(original);
    Succeeds(doc.SetProperty(shapeId, "CoordinateSpace", Reflection::PropertyValue::FromInt64(1)));
    Succeeds(doc.SetTransform(actorId, collapsed));
    Succeeds(doc.Save());
    Succeeds(doc.Reopen());
    const auto* reloaded = world.GetSceneObjectRegistry().ResolveActor(actorId).m_Actor;
    REQUIRE(reloaded);
    const auto* legacy = reloaded->GetComponent<Scene::BoxColliderComponent>();
    REQUIRE(legacy);
    REQUIRE(legacy->GetSettings().m_Space == Scene::BoxColliderSpace::LegacyWorldAxes);
    const auto geometry = Scene::ResolveBoxCollider(*legacy);
    REQUIRE(geometry);
    CHECK(geometry.GetValue().m_HalfAxes[0].Equals(Math::Vector3(0.5, 0, 0)));
}

TEST_CASE("Grouped copies remap managed component bindings and preserve prefab-local fields on refresh",
          "[Editor][Document][Prefab][M27]")
{
    using namespace Ant;
    using namespace Ant::Serialization;
    using Reflection::PropertyValue;
    DocumentProject fixture;
    auto& context = fixture.context;
    auto& doc = context.GetDocument();
    const auto& objects = context.GetWorld().GetSceneObjectRegistry();
    Succeeds(doc.OpenStartup());
    const auto templateActor = doc.GetSelectedActorId();
    const auto path = fixture.root / "Content/Group.antprefab";
    Succeeds(doc.CreatePrefab(path, templateActor));
    Succeeds(doc.PlacePrefab(Asset::AssetReference("asset://Game/Group.antprefab")));
    const auto prefab = doc.GetSelectedActorId();
    Succeeds(doc.AddComponent(prefab, "BoxColliderComponent"));
    Succeeds(doc.CreateActor("Internal receiver"));
    const auto internal = doc.GetSelectedActorId();
    Succeeds(doc.CreateActor("External receiver"));
    const auto external = doc.GetSelectedActorId();
    const SceneValidationServices services{&context.GetTypeRegistry(), &context.GetActorTypeCatalog()};
    const auto canonical = doc.GetCanonicalScene();
    REQUIRE(canonical);
    auto parsed = ParseMigrateValidateSceneDocument(std::as_bytes(std::span(canonical.GetValue())), services);
    REQUIRE(parsed);
    auto scene = parsed.GetValue().GetDocument();
    auto placed = std::ranges::find(scene.m_Actors, prefab, &SceneActorRecord::m_Id);
    REQUIRE(placed != scene.m_Actors.end());
    auto* instance = FindPrefabInstance(scene, prefab);
    REQUIRE(instance);
    const auto newId = [] { return Scene::SceneObjectId::Create(Guid::NewGuid()).GetValue(); };
    const auto binding = newId();
    Script::AppendManagedComponentRecord(scene, *placed, binding, "fixture.router");
    instance->m_LocalComponents.insert(binding);
    for (const auto& [fieldName, target] : {std::pair{"route", internal}, std::pair{"outside", external}})
    {
        const auto field = newId();
        Script::AppendManagedFieldRecord(scene, *placed, field, binding,
            {fieldName, fieldName, Script::ManagedFieldKind::Actor, PropertyValue::FromSceneObjectReference({})},
            PropertyValue::FromSceneObjectReference(target));
        instance->m_LocalComponents.insert(field);
    }
    auto validated = ValidateSceneDocument(std::move(scene), services);
    REQUIRE(validated);
    const auto encoded = WriteSceneDocument(validated.GetValue());
    REQUIRE(encoded);
    const auto scenePath = fixture.root / "Content/Scenes/Group.antscene";
    std::ofstream(scenePath, std::ios::binary) << encoded.GetValue();
    Succeeds(doc.Open(scenePath, true));

    const auto checkFields = [&](auto owner, auto expectedBinding, auto expectedRoute) {
        const auto* actor = objects.ResolveActor(owner).m_Actor;
        REQUIRE(actor);
        const auto fields = Script::ReadAuthoredManagedComponent(*actor, expectedBinding);
        REQUIRE(fields);
        REQUIRE(fields->m_Fields.size() == 2);
        for (const auto& field : fields->m_Fields)
            CHECK(field.m_Value.AsSceneObjectReference().m_Id == (field.m_Field == "route" ? expectedRoute : external));
    };
    const auto getCopiedBinding = [&](auto owner) {
        const auto copiedInstance = doc.GetPrefabInstance(owner);
        REQUIRE(copiedInstance);
        REQUIRE(copiedInstance->m_LocalComponents.size() == 4);
        Scene::SceneObjectId result;
        for (const auto local : copiedInstance->m_LocalComponents)
        {
            const auto* component = objects.ResolveComponent(local).m_Component;
            REQUIRE(component);
            if (Scene::GetComponentReflectionTypeName(*component) == Script::ManagedComponentTypeName)
                result = local;
        }
        REQUIRE(result.IsValid());
        return result;
    };
    checkFields(prefab, binding, internal);
    Succeeds(doc.SelectActor(prefab));
    context.GetSelection().ToggleSelectedActor(objects.ResolveActor(internal).m_Actor->GetHandle());
    const std::array targets{prefab, internal};
    const std::array invalidGroup{prefab, prefab};
    const auto history = doc.GetHistoryBytes();
    CHECK_FALSE(doc.DuplicateActors(invalidGroup));
    CHECK(doc.GetHistoryBytes() == history);
    std::vector<Scene::SceneObjectId> copies;
    Succeeds(doc.DuplicateActors(targets, &copies));
    REQUIRE(copies.size() == 2);
    CHECK(doc.GetSelectedActorIds() == copies);
    const auto copiedBinding = getCopiedBinding(copies[0]);
    CHECK(copiedBinding != binding);
    checkFields(copies[0], copiedBinding, copies[1]);
    checkFields(prefab, binding, internal);
    Succeeds(doc.Undo());
    CHECK(doc.GetSelectedActorIds() == std::vector<Scene::SceneObjectId>(targets.begin(), targets.end()));
    CHECK_FALSE(objects.ResolveActor(copies[0]).IsResolved());
    CHECK_FALSE(objects.ResolveComponent(copiedBinding).IsResolved());
    Succeeds(doc.Redo());
    CHECK(doc.GetSelectedActorIds() == copies);
    CHECK(getCopiedBinding(copies[0]) == copiedBinding);

    const auto copyRoot = objects.ResolveActor(copies[0]).m_Actor->GetRootComponent()->GetSceneObjectId();
    auto transform = objects.ResolveActor(copies[0]).m_Actor->GetActorTransform();
    transform.SetLocation({4, 0, 0});
    Succeeds(doc.SetTransform(copies[0], transform));
    const auto current = doc.GetPrefabInstance(copies[0]);
    REQUIRE(current);
    const auto templateRoot = FindTemplateObject(*current, copyRoot);
    REQUIRE(current->m_Overrides.contains({templateRoot, "RelativeTransform"}));
    const auto originalTemplate = ReadFile(path);
    std::ofstream(path, std::ios::binary | std::ios::trunc) << "invalid prefab replacement";
    const auto undoHistory = doc.GetHistoryBytes();
    const auto* copyActor = objects.ResolveActor(copies[0]).m_Actor;
    CHECK_FALSE(doc.Undo());
    CHECK(doc.GetHistoryBytes() == undoHistory);
    CHECK_FALSE(doc.CanRedo());
    CHECK(copyActor->GetActorTransform().IsNearlyEqual(transform));
    CHECK(doc.GetPrefabInstance(copies[0])->m_Overrides.contains({templateRoot, "RelativeTransform"}));
    std::ofstream(path, std::ios::binary | std::ios::trunc) << originalTemplate;
    Succeeds(doc.Undo());
    CHECK_FALSE(doc.GetPrefabInstance(copies[0])->m_Overrides.contains({templateRoot, "RelativeTransform"}));
    Succeeds(doc.Redo());
    CHECK(doc.GetPrefabInstance(copies[0])->m_Overrides.contains({templateRoot, "RelativeTransform"}));

    auto changed = ParsePrefabDocument(ReadFile(path), services);
    REQUIRE(changed);
    ++changed.GetValue().m_Revision;
    auto written = WritePrefabDocument(changed.GetValue(), services);
    REQUIRE(written);
    std::ofstream(path, std::ios::binary | std::ios::trunc) << written.GetValue();
    auto diff = doc.PreviewPrefabRefresh(copies[0]);
    REQUIRE(diff);
    CHECK(std::ranges::none_of(diff.GetValue().m_Items, [copiedBinding](const auto& item) {
        return item.m_InstanceObject == copiedBinding && item.m_Kind == "component-removed";
    }));
    CHECK_FALSE(doc.RefreshPrefab(copies[0], "stale fingerprint"));
    Succeeds(doc.RefreshPrefab(copies[0], diff.GetValue().m_TemplateFingerprint));
    CHECK(getCopiedBinding(copies[0]) == copiedBinding);
    const auto* refreshed = objects.ResolveActor(copies[0]).m_Actor;
    REQUIRE(refreshed);
    CHECK(refreshed->GetActorTransform().IsNearlyEqual(transform));
    const auto* collider = refreshed->GetComponent<Scene::BoxColliderComponent>();
    REQUIRE(collider);
    CHECK(collider->GetAttachParent() == refreshed->GetRootComponent());
    checkFields(copies[0], copiedBinding, copies[1]);
    Succeeds(doc.Save());
    Succeeds(doc.Reopen());
    checkFields(copies[0], copiedBinding, copies[1]);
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
