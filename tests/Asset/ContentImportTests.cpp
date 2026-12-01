#include "AntMeshLoader.h"
#include "AssetManager.h"
#include "ContentImport.h"
#include "EditorContext.h"
#include "MaterialAsset.h"
#include "SceneAssetServices.h"
#include "Serialization/Json.h"
#include "TextureAsset.h"

#include <catch_amalgamated.hpp>

#include <bit>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>

namespace
{
    using namespace Ant::Asset;
    using namespace Ant::ContentImport;
    using namespace Ant::Math;
    namespace fs = std::filesystem;

    class FixtureDirectory final
    {
      public:
        FixtureDirectory()
            : m_Path(fs::current_path() /
                     ("content-import-test-" + Ant::Guid::NewGuid().ToString()))
        {
            fs::create_directories(m_Path / "Content");
        }

        ~FixtureDirectory()
        {
            std::error_code error;
            fs::remove_all(m_Path, error);
        }

        FixtureDirectory(const FixtureDirectory&) = delete;
        FixtureDirectory& operator=(const FixtureDirectory&) = delete;
        fs::path m_Path;
    };

    void Write(const fs::path& file, std::string_view bytes)
    {
        std::ofstream stream(file, std::ios::binary);
        stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        REQUIRE(stream.good());
    }

    std::string Read(const fs::path& file)
    {
        std::ifstream stream(file, std::ios::binary);
        REQUIRE(stream.good());
        return std::string(std::istreambuf_iterator<char>(stream), {});
    }

    void AppendUInt(std::string& bytes, std::uint32_t value)
    {
        for (unsigned shift = 0; shift < 32; shift += 8)
        {
            bytes.push_back(static_cast<char>((value >> shift) & 255));
        }
    }

    std::string Geometry()
    {
        std::string bytes;
        // Positions, normals, UVs, and mirrored UVs.
        for (const float value :
             {0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 1.f,
              0.f, 0.f, 1.f, 0.f, 0.f, 1.f, 0.f, 0.f, 1.f, 1.f, 0.f, 0.f, 0.f, 1.f, 1.f})
        {
            AppendUInt(bytes, std::bit_cast<std::uint32_t>(value));
        }
        return bytes;
    }

    std::string Gltf(std::string_view nodes, bool embedded = false, bool twoSections = true,
                     std::string_view image = {})
    {
        const std::string header = embedded
                                       ? R"({"byteLength":120})"
                                       : R"({"byteLength":120,"uri":"geometry%20payload.bin"})";
        return R"({"asset":{"version":"2.0"},"buffers":[)" + header + R"(],
            "bufferViews":[{"buffer":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":36},
                {"buffer":0,"byteOffset":72,"byteLength":24},{"buffer":0,"byteOffset":96,"byteLength":24}],
            "accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"},
                {"bufferView":1,"componentType":5126,"count":3,"type":"VEC3"},
                {"bufferView":2,"componentType":5126,"count":3,"type":"VEC2"},
                {"bufferView":3,"componentType":5126,"count":3,"type":"VEC2"}],
            "materials":[{"name":"Brass","extras":{"antId":"brass"})" +
            (image.empty() ? "" : R"(,"pbrMetallicRoughness":{"baseColorTexture":{"index":0}})") +
            R"(},{"name":"Steel","extras":{"antId":"steel"}}],
            "meshes":[{"primitives":[{"attributes":{"POSITION":0,"NORMAL":1,"TEXCOORD_0":2},"material":0})" +
            (twoSections ? R"(,{"attributes":{"POSITION":0,"NORMAL":1,"TEXCOORD_0":3},"material":1})" : "") +
            R"(]}],"nodes":[)" + std::string(nodes) + "]" +
            (image.empty() ? std::string() :
                R"(,"textures":[{"source":0}],"images":[{"uri":")" + std::string(image) +
                R"(.png","extras":{"antId":")" + std::string(image) + R"("}}])") + "}";
    }

    std::string Glb(std::string json, std::string geometry)
    {
        json.append((4 - json.size() % 4) % 4, ' ');
        geometry.append((4 - geometry.size() % 4) % 4, '\0');
        std::string output;
        AppendUInt(output, 0x46546c67);
        AppendUInt(output, 2);
        AppendUInt(output, static_cast<std::uint32_t>(28 + json.size() + geometry.size()));
        AppendUInt(output, static_cast<std::uint32_t>(json.size()));
        AppendUInt(output, 0x4e4f534a);
        output += json;
        AppendUInt(output, static_cast<std::uint32_t>(geometry.size()));
        AppendUInt(output, 0x004e4942);
        output += geometry;
        return output;
    }

    const ImportedAsset& FindBy(const ImportResult& result, std::string_view key,
                                bool locator = false)
    {
        for (const auto& asset : result.m_Assets)
        {
            if ((locator ? asset.m_Locator : asset.m_Key) == key)
            {
                return asset;
            }
        }
        FAIL("Expected asset " << key);
        return result.m_Assets.front();
    }

    StaticMeshAsset ReadMesh(const ImportedAsset& asset)
    {
        const auto decoded = LoadAntMesh(asset.m_File);
        INFO(decoded.GetErrorMessage());
        REQUIRE(decoded.IsValid());
        return decoded.GetAsset();
    }

    ImportedAsset ImportEditableMesh(const ImportRequest& request, bool twoSections,
                                      std::string_view image = {})
    {
        Write(request.m_Source, Glb(Gltf(R"({"mesh":0,"name":"Door","extras":{"antId":"door"}})",
            true, twoSections, image), Geometry()));
        const auto result = Import(request);
        INFO(result.m_ErrorMessage);
        REQUIRE(result.m_bPublished);
        return FindBy(result, "mesh:door");
    }

    void OpenEditableMesh(Ant::Editor::EditorContext& editor, const FixtureDirectory& fixture,
                          const ImportedAsset& mesh)
    {
        const auto project = fixture.m_Path / "HotImport.antproject";
        Write(project, R"({"FileVersion":1,"Name":"HotImport","ContentRoots":[{"Name":"Game","Path":"Content"}]})");
        const auto opened = editor.OpenProject(project);
        INFO(opened.m_ErrorMessage);
        REQUIRE(opened.IsValid());
        auto& document = editor.GetDocument();
        REQUIRE(document.New());
        REQUIRE(document.CreateMeshActor(AssetReference::FromIdAndPath(mesh.m_Id, mesh.m_AssetPath, mesh.m_Type)));
        REQUIRE(document.RenameActor(document.GetSelectedActorId(), "Unsaved rename"));
        CHECK(document.IsDirty());
        CHECK(document.CanUndo());
    }
} // namespace

TEST_CASE("External GLB becomes sectioned native geometry with usable material dependencies",
          "[ContentImport][M19]")
{
    FixtureDirectory fixture;
    const auto source = fixture.m_Path / "door.glb";
    Write(source,
          Glb(Gltf(R"({"mesh":0,"name":"Door","extras":{"antId":"door"}})", true), Geometry()));
    const auto result = Import({.m_Source = source,
                                .m_Destination = fixture.m_Path / "Content" / "Kit",
                                .m_AssetPrefix = "asset://Game/Kit"});
    INFO(result.m_ErrorMessage);
    REQUIRE(result.m_bPublished);
    REQUIRE(result.m_SourceDependencies.size() == 1);
    REQUIRE(result.m_Assets.size() == 3);
    const auto& door = FindBy(result, "mesh:door");
    const auto mesh = ReadMesh(door);
    REQUIRE(mesh.GetSections().size() == 2);
    CHECK(mesh.GetSections()[0].m_FirstIndex == 0);
    CHECK(mesh.GetSections()[1].m_FirstIndex == 3);
    CHECK(mesh.GetSections()[0].m_Material.GetId() == FindBy(result, "material:brass").m_Id);
    CHECK(mesh.GetSections()[1].m_Material.GetId() == FindBy(result, "material:steel").m_Id);
    REQUIRE(mesh.GetVertices().size() == 6);
    CHECK(mesh.GetVertices()[1].m_Position.IsNearlyEqual(Vector3(0, 1, 0), 1e-9));
    CHECK(mesh.GetVertices()[2].m_Position.IsNearlyEqual(Vector3(0, 0, 1), 1e-9));
    CHECK(mesh.GetIndices()[1] == 2);
    CHECK(mesh.GetVertices()[0].m_Tangent.W() == -mesh.GetVertices()[3].m_Tangent.W());
    CHECK(mesh.GetVertices()[0].m_Tangent.W() != 0);

    AssetRegistry registry;
    const auto scan = registry.ScanContentRoots("Sample", {{"Game", fixture.m_Path / "Content"}});
    REQUIRE(scan.m_bPublished);
    const auto* meshEntry = registry.FindById(door.m_Id);
    REQUIRE(meshEntry);
    CHECK(meshEntry->m_Dependencies.size() == 2);
    const auto importer = Ant::Serialization::CreateRuntimeAssetImporter({});
    AssetManager manager(registry, importer);
    const auto loaded = manager.Load(door.m_AssetPath);
    INFO(loaded.m_ErrorMessage);
    REQUIRE(loaded.IsValid());
    for (std::size_t section = 0; section < 2; ++section)
    {
        REQUIRE(manager.ResolveMaterial(
                    manager.ResolveMeshSectionMaterial(loaded.m_Handle, section)) != nullptr);
    }
}

TEST_CASE("M19 reimport preserves identity across moved sources and reordered renamed nodes",
          "[ContentImport][M19]")
{
    FixtureDirectory fixture;
    const auto movedPath = fixture.m_Path / "Moved";
    fs::create_directory(movedPath);
    Write(fixture.m_Path / "geometry payload.bin", Geometry());
    Write(movedPath / "geometry payload.bin", Geometry());
    const auto original = fixture.m_Path / "Original.gltf";
    Write(original, Gltf(R"({"mesh":0,"name":"Duplicate","extras":{"antId":"left"}},
        {"mesh":0,"name":"Duplicate","translation":[2,0,0],"extras":{"antId":"right"}})"));
    ImportRequest request{.m_Source = original,
                          .m_Destination = fixture.m_Path / "Content" / "Kit",
                          .m_AssetPrefix = "asset://Game/Kit"};
    const auto first = Import(request);
    INFO(first.m_ErrorMessage);
    REQUIRE(first.m_bPublished);
    REQUIRE(first.m_SourceDependencies.size() == 2);
    request.m_Source = movedPath / "Renamed.gltf";
    Write(request.m_Source,
          Gltf(R"({"mesh":0,"name":"Starboard","translation":[2,0,0],"extras":{"antId":"right"}},
        {"mesh":0,"name":"Port","extras":{"antId":"left"}})"));
    const auto second = Import(request);
    INFO(second.m_ErrorMessage);
    REQUIRE(second.m_bPublished);
    for (const auto* key : {"mesh:left", "mesh:right", "material:brass", "material:steel"})
    {
        CHECK(FindBy(first, key).m_Id == FindBy(second, key).m_Id);
        CHECK(FindBy(first, key).m_File == FindBy(second, key).m_File);
    }
    CHECK(FindBy(second, "mesh:left").m_DisplayName == "Port");
    CHECK(ReadMesh(FindBy(second, "mesh:right")).GetVertices()[0].m_Position.IsNearlyEqual(Vector3(0, 2, 0), 1e-9));
}

TEST_CASE("Ambiguous reimport preserves all published files until explicit mapping",
          "[ContentImport][M19]")
{
    FixtureDirectory fixture;
    Write(fixture.m_Path / "geometry payload.bin", Geometry());
    ImportRequest request{.m_Source = fixture.m_Path / "Doors.gltf",
                          .m_Destination = fixture.m_Path / "Content" / "Kit",
                          .m_AssetPrefix = "asset://Game/Kit"};
    Write(request.m_Source, Gltf(R"({"mesh":0,"name":"Duplicate"},{"mesh":0,"name":"Duplicate"})"));
    const auto first = Import(request);
    INFO(first.m_ErrorMessage);
    REQUIRE(first.m_bPublished);
    const auto left = FindBy(first, "mesh:0", true);
    const auto right = FindBy(first, "mesh:1", true);
    const auto manifestFile = request.m_Destination / "import.antimport.json";
    const auto manifest = Read(manifestFile);
    const auto previous = Read(left.m_File);
    const auto failed = Import(request);
    CHECK_FALSE(failed.m_bPublished);
    CHECK(failed.m_ErrorMessage.find(left.m_Id.ToString()) != std::string::npos);
    CHECK(failed.m_ErrorMessage.find(right.m_Id.ToString()) != std::string::npos);
    CHECK(Read(manifestFile) == manifest);
    CHECK(Read(left.m_File) == previous);
    request.m_MappingFile = fixture.m_Path / "mapping.json";
    Write(request.m_MappingFile, "{\"mesh:0\":\"" + right.m_Id.ToString() + "\",\"mesh:1\":\"" +
                                     left.m_Id.ToString() + "\"}");
    const auto mapped = Import(request);
    INFO(mapped.m_ErrorMessage);
    REQUIRE(mapped.m_bPublished);
    CHECK(FindBy(mapped, "mesh:0", true).m_Id == right.m_Id);
    CHECK(FindBy(mapped, "mesh:1", true).m_Id == left.m_Id);
}

TEST_CASE("Native skin carries inverse bind, evaluates two clips and includes the animated mesh in "
          "bounds",
          "[ContentImport][M25]")
{
    MeshSkeleton skeleton;
    skeleton.m_Joints.push_back({"Root", -1, Transform::Identity(), Matrix4x4::Identity()});
    skeleton.m_Joints.push_back(
        {"Hand", 0, Transform(Vector3(0, 0, 1), Quaternion::Identity(), Vector3(1, 1, 1)),
         Matrix4x4::Translation(Vector3(0, 0, -1))});
    skeleton.m_Clips = {
        {"Lift",
         1,
         {{1,
           MeshAnimationPath::Translation,
           MeshAnimationInterpolation::Linear,
           {{0, Vector4(0, 0, 1, 0)}, {1, Vector4(0, 0, 3, 0)}}}}},
        {"Reach",
         1,
         {{0,
           MeshAnimationPath::Translation,
           MeshAnimationInterpolation::Step,
           {{0, Vector4(0, 0, 0, 0)}, {1, Vector4(4, 0, 0, 0)}}}}},
    };
    const StaticMeshAsset source(
        {{Vector3(0, 0, 1)}, {Vector3(0, 1, 1)}, {Vector3(1, 0, 1)}}, {0, 1, 2}, {},
        std::vector<MeshSkinVertex>(3, MeshSkinVertex{{1, 0, 0, 0}, {1, 0, 0, 0}}),
        std::move(skeleton));
    const auto encoded = SaveAntMesh(source);
    REQUIRE(encoded);
    std::istringstream input(encoded.GetValue());
    const auto decoded = LoadAntMesh(input);
    INFO(decoded.GetErrorMessage());
    REQUIRE(decoded.IsValid());
    const auto& mesh = decoded.GetAsset();
    const auto bind = mesh.EvaluateSkinPose(BindPoseClip, 0, BindPoseClip, 0, 0);
    REQUIRE(bind);
    CHECK(mesh.EvaluateSkinnedPosition(0, *bind).IsNearlyEqual(Vector3(0, 0, 1), 1e-9));
    const auto blend = mesh.EvaluateSkinPose(0, 0.5, 1, 1, 0.5);
    REQUIRE(blend);
    CHECK(mesh.EvaluateSkinnedPosition(0, *blend).IsNearlyEqual(Vector3(2, 0, 1.5), 1e-9));
    for (std::size_t vertex = 0; vertex < mesh.GetVertexCount(); ++vertex)
    {
        CHECK(blend->m_Bounds.Contains(mesh.EvaluateSkinnedPosition(vertex, *blend)));
    }
    CHECK_FALSE(mesh.EvaluateSkinPose(2, 0, 1, 1, 0.5));
}

TEST_CASE("Open editor rebinds added and removed mesh sections with stable handles and undo",
    "[ContentImport][M19][Rescan]")
{
    FixtureDirectory fixture;
    const ImportRequest request{.m_Source = fixture.m_Path / "Door.glb",
        .m_Destination = fixture.m_Path / "Content" / "Kit",
        .m_AssetPrefix = "asset://Game/Kit"};
    const auto first = ImportEditableMesh(request, false);
    Ant::Editor::EditorContext editor;
    OpenEditableMesh(editor, fixture, first);
    auto& document = editor.GetDocument();
    auto& manager = editor.GetAssetManager();
    const auto actor = document.GetSelectedActorId();
    const auto authored = document.GetCanonicalScene();
    REQUIRE(authored);
    const auto door = manager.FindLoadedHandle(first.m_AssetPath);
    REQUIRE(door.IsValid());
    const auto firstPayload = manager.ResolveStaticMesh(door);
    REQUIRE(firstPayload.Get() != nullptr);
    const auto brass = manager.ResolveMeshSectionMaterial(door, 0);
    REQUIRE(brass.IsValid());
    CHECK_FALSE(manager.ResolveMeshSectionMaterial(door, 1).IsValid());

    CHECK(ImportEditableMesh(request, true).m_Id == first.m_Id);
    const auto added = editor.RescanProject();
    INFO(added.m_ErrorMessage);
    REQUIRE(added.IsValid());
    REQUIRE(manager.ResolveStaticMesh(door)->GetSections().size() == 2);
    CHECK(manager.ResolveStaticMesh(door) != firstPayload);
    CHECK(manager.FindLoadedHandle(first.m_AssetPath) == door);
    CHECK(manager.ResolveMeshSectionMaterial(door, 0) == brass);
    const auto steel = manager.ResolveMeshSectionMaterial(door, 1);
    REQUIRE(steel.IsValid());
    const auto steelPayload = manager.ResolveMaterial(steel);
    REQUIRE(steelPayload.Get() != nullptr);
    const auto steelRef = manager.ResolveStaticMesh(door)->GetSections()[1].m_Material;
    const auto independent = manager.Load(steelRef);
    REQUIRE(independent.IsValid());
    CHECK(independent.m_Handle == steel);

    CHECK(ImportEditableMesh(request, false).m_Id == first.m_Id);
    const auto revision = manager.GetMutationRevision();
    const auto rejected = editor.RescanProject();
    CHECK_FALSE(rejected.IsValid());
    CHECK(rejected.m_ErrorMessage.find("live owner") != std::string::npos);
    CHECK(manager.GetMutationRevision() == revision);
    CHECK(manager.ResolveMeshSectionMaterial(door, 1) == steel);
    CHECK(manager.ResolveMaterial(steel) == steelPayload);
    CHECK(editor.GetAssetRegistry().FindById(steelRef.GetId()) != nullptr);

    REQUIRE(manager.Release(independent.m_Handle));
    const auto removed = editor.RescanProject();
    INFO(removed.m_ErrorMessage);
    REQUIRE(removed.IsValid());
    CHECK(manager.FindLoadedHandle(first.m_AssetPath) == door);
    REQUIRE(manager.ResolveStaticMesh(door)->GetSections().size() == 1);
    CHECK(manager.ResolveMeshSectionMaterial(door, 0) == brass);
    CHECK_FALSE(manager.IsLoaded(steel));
    CHECK(editor.GetAssetRegistry().FindById(steelRef.GetId()) == nullptr);
    CHECK_FALSE(manager.HasDeferredRetiredReleases());
    CHECK(document.GetSelectedActorId() == actor);
    CHECK(document.IsDirty());
    auto after = document.GetCanonicalScene();
    REQUIRE(after);
    CHECK(after.GetValue() == authored.GetValue());
    REQUIRE(document.Undo());
    CHECK(document.GetSelectedActorId() == actor);
    CHECK(document.CanRedo());
}

#if defined(_WIN32)
TEST_CASE("Open editor atomically rebinds a material to a newly imported PNG",
    "[ContentImport][M19][Rescan][PNG]")
{
    FixtureDirectory fixture;
    const fs::path originals(ANT_STATION_SOURCE_ART_DIR);
    fs::copy_file(originals / "StationPaint.png", fixture.m_Path / "paint-a.png");
    fs::copy_file(originals / "StationWarning.png", fixture.m_Path / "paint-b.png");
    const ImportRequest request{.m_Source = fixture.m_Path / "Door.glb",
        .m_Destination = fixture.m_Path / "Content" / "Kit",
        .m_AssetPrefix = "asset://Game/Kit"};
    const auto first = ImportEditableMesh(request, false, "paint-a");
    Ant::Editor::EditorContext editor;
    OpenEditableMesh(editor, fixture, first);
    auto& manager = editor.GetAssetManager();
    const auto door = manager.FindLoadedHandle(first.m_AssetPath);
    REQUIRE(door.IsValid());
    const auto brass = manager.ResolveMeshSectionMaterial(door, 0);
    const auto oldMaterial = manager.ResolveMaterial(brass);
    REQUIRE(oldMaterial.Get() != nullptr);
    const auto oldTexture = oldMaterial->GetLoadedAlbedoTextureHandle();
    const auto oldTextureId = oldMaterial->GetAlbedoTextureReference().GetId();
    REQUIRE(manager.IsLoaded(oldTexture));

    Write(request.m_Source, Glb(Gltf(R"({"mesh":0,"name":"Door","extras":{"antId":"door"}})",
        true, false, "paint-b"), Geometry()));
    const auto updated = Import(request);
    INFO(updated.m_ErrorMessage);
    REQUIRE(updated.m_bPublished);
    const auto& incoming = FindBy(updated, "texture:srgb:paint-b");
    const auto correct = Read(incoming.m_File);
    Write(incoming.m_File, "malformed staged texture");
    const auto revision = manager.GetMutationRevision();
    const auto bindingEpoch = MaterialAsset::GetBindingEpoch();
    const auto rejected = editor.RescanProject();
    CHECK_FALSE(rejected.IsValid());
    CHECK(rejected.m_ErrorMessage.find("native payload does not match the import receipt") != std::string::npos);
    CHECK(manager.GetMutationRevision() == revision);
    CHECK(MaterialAsset::GetBindingEpoch() == bindingEpoch);
    CHECK(manager.ResolveMaterial(brass) == oldMaterial);
    CHECK(oldMaterial->GetLoadedAlbedoTextureHandle() == oldTexture);
    CHECK(editor.GetAssetRegistry().FindById(incoming.m_Id) == nullptr);
    CHECK(editor.GetAssetRegistry().FindById(oldTextureId) != nullptr);

    Write(incoming.m_File, correct);
    const auto refreshed = editor.RescanProject();
    INFO(refreshed.m_ErrorMessage);
    REQUIRE(refreshed.IsValid());
    CHECK(manager.ResolveMeshSectionMaterial(door, 0) == brass);
    const auto newMaterial = manager.ResolveMaterial(brass);
    REQUIRE(newMaterial.Get() != nullptr);
    CHECK(newMaterial != oldMaterial);
    CHECK_FALSE(oldMaterial->GetLoadedAlbedoTextureHandle().IsValid());
    CHECK(newMaterial->GetAlbedoTextureReference().GetId() == incoming.m_Id);
    const auto bound = manager.ResolveTexture(newMaterial->GetLoadedAlbedoTextureHandle());
    REQUIRE(bound.Get() != nullptr);
    CHECK(bound->GetHeight() == 64);
    CHECK_FALSE(manager.IsLoaded(oldTexture));
    CHECK(editor.GetAssetRegistry().FindById(oldTextureId) == nullptr);
    CHECK(editor.GetDocument().IsDirty());
    CHECK(editor.GetDocument().CanUndo());
}

TEST_CASE("Replacing one SourceArt PNG reimports only its native pixels and retains references",
          "[ContentImport][M19][PNG]")
{
    FixtureDirectory fixture;
    const fs::path originals(ANT_STATION_SOURCE_ART_DIR);
    const auto art = fixture.m_Path / "SourceArt";
    fs::create_directory(art);
    for (const auto name :
         {"StationKit.gltf", "StationKit.bin", "StationPaint.png", "StationWarning.png",
          "StationNormal.png", "StationOrm.png", "Technician.glb"})
    {
        fs::copy_file(originals / name, art / name);
    }
    ImportRequest request{.m_Source = art / "StationKit.gltf",
                          .m_Destination = fixture.m_Path / "Content" / "Kit",
                          .m_AssetPrefix = "asset://Game/Kit"};
    const auto first = Import(request);
    INFO(first.m_ErrorMessage);
    REQUIRE(first.m_bPublished);
    REQUIRE(first.m_SourceDependencies.size() == 6);
    const auto& paint = FindBy(first, "texture:srgb:station_paint");
    const auto& orm = FindBy(first, "texture:linear:station_orm");
    const auto paintBytes = Read(paint.m_File);
    const auto decoded = LoadAntTexture(paintBytes);
    REQUIRE(decoded);
    REQUIRE(decoded.GetValue().GetMips().size() == 8);
    CHECK(decoded.GetValue().GetFormat() == TexturePixelFormat::R8G8B8A8Srgb);
    const auto decodedOrm = LoadAntTexture(Read(orm.m_File));
    REQUIRE(decodedOrm);
    CHECK(decodedOrm.GetValue().GetFormat() == TexturePixelFormat::R8G8B8A8Unorm);
    AssetRegistry registry;
    const auto roots = std::vector<AssetContentRoot>{{"Game", fixture.m_Path / "Content"}};
    REQUIRE(registry.ScanContentRoots("Imported Kit", roots).m_bPublished);
    const auto importer = Ant::Serialization::CreateRuntimeAssetImporter({});
    AssetManager manager(registry, importer);
    const auto loadedPaint = manager.Load(paint.m_AssetPath);
    REQUIRE(loadedPaint.IsValid());
    const auto oldPaint = manager.ResolveTexture(loadedPaint.m_Handle);
    REQUIRE(oldPaint.Get() != nullptr);
    std::vector<std::string> payloads;
    for (const auto& asset : first.m_Assets)
    {
        payloads.push_back(Read(asset.m_File));
    }
    fs::copy_file(art / "StationOrm.png", art / "StationPaint.png",
                  fs::copy_options::overwrite_existing);
    const auto second = Import(request);
    INFO(second.m_ErrorMessage);
    REQUIRE(second.m_bPublished);
    REQUIRE(second.m_Assets.size() == first.m_Assets.size());
    for (std::size_t index = 0; index < first.m_Assets.size(); ++index)
    {
        const auto& original = first.m_Assets[index];
        const auto& current = FindBy(second, original.m_Key);
        CHECK(original.m_Id == current.m_Id);
        const bool changed = Read(current.m_File) != payloads[index];
        CHECK(changed == (original.m_Id == paint.m_Id));
    }
    auto candidate = registry.PrepareContentRoots("Imported Kit", roots);
    REQUIRE(candidate);
    auto rebind =
        manager.PrepareCompatibleRebind(candidate.GetValue(), {.m_bRefreshImportedAssets = true});
    REQUIRE(rebind);
    CHECK(manager.ResolveTexture(loadedPaint.m_Handle) == oldPaint);
    auto permit = manager.AcquirePreparedRebindCommitPermit(
        registry, std::move(candidate.GetValue()), std::move(rebind.GetValue()));
    REQUIRE(permit.IsValid());
    permit.m_Permit.PublishWithoutLedgerReplacementAtCommitHook();
    permit.m_Permit.CompleteAfterActivation();
    const auto newPaint = manager.ResolveTexture(loadedPaint.m_Handle);
    REQUIRE(newPaint.Get() != nullptr);
    CHECK(newPaint != oldPaint);
    CHECK(newPaint->GetPixels() != oldPaint->GetPixels());
    CHECK(manager.FindLoadedHandle(paint.m_AssetPath) == loadedPaint.m_Handle);

    request.m_Source = art / "Technician.glb";
    request.m_Destination = fixture.m_Path / "Content" / "Robot";
    request.m_AssetPrefix = "asset://Game/Robot";
    const auto robot = Import(request);
    INFO(robot.m_ErrorMessage);
    REQUIRE(robot.m_bPublished);
    const auto technician = ReadMesh(FindBy(robot, "mesh:technician"));
    REQUIRE(technician.GetSkeleton() != nullptr);
    CHECK(technician.GetSkeleton()->m_Joints.size() == 11);
    REQUIRE(technician.GetSkeleton()->m_Clips.size() == 2);
    CHECK(technician.GetSkeleton()->m_Clips[0].m_Name == "Idle");
    CHECK(technician.GetSkeleton()->m_Clips[1].m_Name == "Service Walk");
    const auto pose = technician.EvaluateSkinPose(0, 0.4, 1, 0.25, .65);
    REQUIRE(pose);
    for (std::size_t index = 0; index < technician.GetVertexCount(); ++index)
    {
        REQUIRE(pose->m_Bounds.Contains(technician.EvaluateSkinnedPosition(index, *pose)));
    }
}
#endif
