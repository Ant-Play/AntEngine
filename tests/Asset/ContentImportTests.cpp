#include "AntMeshLoader.h"
#include "AssetSerializer.h"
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
#include <map>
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

    Ant::Json::Value::Array SeedFromManifest(const fs::path& group)
    {
        using Ant::Json::Value;
        const auto file = group / "import.antimport.json";
        const auto document = Ant::Json::Parse(Read(file), file.string());
        REQUIRE(document);
        Value::Array seed;
        for (const auto& row : document.GetValue().GetObject().at("Assets").GetArray())
        {
            const auto& fields = row.GetObject();
            Value::Object identity;
            for (const auto* name : {"Key", "Id", "File", "Type"}) identity.emplace(name, fields.at(name));
            if (fields.at("Key").GetString().starts_with("locator:"))
                identity.emplace("Fingerprint", fields.at("Fingerprint"));
            seed.push_back(Value::FromObject(std::move(identity)));
        }
        return seed;
    }

    void WriteIdentitySeed(const fs::path& path, Ant::Json::Value::Array assets)
    {
        using Ant::Json::Value;
        Write(path, Ant::Json::Write(Value::FromObject({{"FileVersion", Value::FromInt64(1)},
                                                       {"Assets", Value::FromArray(std::move(assets))}})));
    }

    void ChangeIdentitySeedField(Ant::Json::Value::Array& assets, std::string_view assetKey,
                                 std::string field, std::string value)
    {
        using Ant::Json::Value;
        for (auto& asset : assets)
        {
            if (asset.GetObject().at("Key").GetString() != assetKey) continue;
            auto fields = asset.GetObject();
            fields.insert_or_assign(std::move(field), Value::FromString(std::move(value)));
            asset = Value::FromObject(std::move(fields));
            return;
        }
        FAIL("Missing seed row " << assetKey);
    }

    std::map<fs::path, std::string> ReadGroup(const fs::path& group)
    {
        std::map<fs::path, std::string> result;
        for (const auto& file : fs::directory_iterator(group))
            result.emplace(file.path().filename(), Read(file.path()));
        return result;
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
    const auto tangent = mesh.GetVertices()[0].m_Tangent;
    const auto bitangent = mesh.GetVertices()[0].m_Normal.Cross(Vector3(tangent.X(), tangent.Y(), tangent.Z())) * tangent.W();
    CHECK(bitangent.Dot(Vector3(0, 0, -1)) > .99);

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

TEST_CASE("GLTF blend requires explicit thin glass and preserves material instance inheritance", "[ContentImport][Material]")
{
    FixtureDirectory fixture;
    const auto source = fixture.m_Path / "window.glb";
    const ImportRequest request{.m_Source = source, .m_Destination = fixture.m_Path / "Content" / "Kit",
        .m_AssetPrefix = "asset://Game/Kit"};
    const auto writeGlass = [&](std::string_view fields) {
        auto gltf = Gltf(R"({"mesh":0,"name":"Window","extras":{"antId":"window"}})", true, false);
        const std::string_view original = R"("extras":{"antId":"brass"})";
        const auto offset = gltf.find(original);
        REQUIRE(offset != std::string::npos);
        gltf.replace(offset, original.size(), fields);
        Write(source, Glb(std::move(gltf), Geometry()));
    };
    writeGlass(R"("alphaMode":"BLEND","extras":{"antId":"brass"})");
    const auto unmarked = Import(request);
    CHECK_FALSE(unmarked.m_bPublished);
    CHECK(unmarked.m_ErrorMessage.find("extras.antThinGlass") != std::string::npos);
    writeGlass(R"("alphaMode":"MASK","extras":{"antId":"brass","antThinGlass":true})");
    CHECK_FALSE(Import(request).m_bPublished);
    writeGlass(R"("alphaMode":"BLEND","extras":{"antId":"brass","antThinGlass":true})");
    const auto imported = Import(request);
    INFO(imported.m_ErrorMessage);
    REQUIRE(imported.m_bPublished);
    const auto& parent = FindBy(imported, "material:brass");
    CHECK(Read(parent.m_File).starts_with("AntMaterial 5\n"));
    const auto definition = Ant::Serialization::AssetSerializer::LoadMaterial(Read(parent.m_File));
    REQUIRE_FALSE(definition.m_Diagnostics.HasErrors());
    CHECK(definition.m_Document.m_Surface.m_bThinGlass);
    Write(fixture.m_Path / "Content" / "Inherited.antmat", "AntMaterial 4\nParent = " + parent.m_AssetPath.ToString() +
        "\nOverride.Roughness = 0.22\n");
    Write(fixture.m_Path / "Content" / "Masked.antmat", "AntMaterial 4\nParent = " + parent.m_AssetPath.ToString() +
        "\nOverride.AlphaMode = MASK\n");
    AssetRegistry registry;
    REQUIRE(registry.ScanContentRoots("Sample", {{"Game", fixture.m_Path / "Content"}}).m_bPublished);
    const auto decoder = Ant::Serialization::CreateRuntimeAssetImporter({});
    AssetManager manager(registry, decoder);
    const auto inherited = manager.Load(AssetPath::Parse("asset://Game/Inherited.antmat").GetValue());
    const auto masked = manager.Load(AssetPath::Parse("asset://Game/Masked.antmat").GetValue());
    REQUIRE(inherited.IsValid());
    REQUIRE(masked.IsValid());
    const auto glassMaterial = manager.ResolveMaterial(inherited.m_Handle);
    const auto maskMaterial = manager.ResolveMaterial(masked.m_Handle);
    REQUIRE(glassMaterial);
    REQUIRE(maskMaterial);
    CHECK(glassMaterial->GetSurfaceParameters().m_bThinGlass);
    CHECK(glassMaterial->GetSurfaceParameters().m_Roughness == .22f);
    CHECK(maskMaterial->GetSurfaceParameters().m_bAlphaMasked);
    CHECK_FALSE(maskMaterial->GetSurfaceParameters().m_bThinGlass);
    // Default panes must remain on v5. Optical surfaces opt into v12/v13.
    using Ant::Serialization::AssetSerializer;
    writeGlass(R"("alphaMode":"BLEND","extras":{"antId":"brass","antThinGlass":true,"antGlassThickness":0.007,"antGlassIor":1.47})");
    const auto thick = Import(request);
    INFO(thick.m_ErrorMessage);
    REQUIRE(thick.m_bPublished);
    const auto data = Read(FindBy(thick, "material:brass").m_File);
    CHECK(data.starts_with("AntMaterial 12\n"));
    const auto decoded = AssetSerializer::LoadMaterial(data);
    REQUIRE_FALSE(decoded.m_Diagnostics.HasErrors());
    CHECK(decoded.m_Document.m_Surface.m_GlassThickness == .007f);
    CHECK(decoded.m_Document.m_Surface.m_GlassIor == 1.47f);
    auto child = AssetSerializer::LoadMaterial("AntMaterial 4\nParent = " + parent.m_AssetPath.ToString() + "\n");
    REQUIRE(AssetSerializer::EditMaterialOverride(child.m_Document,"GlassIor","1.33"));
    REQUIRE(AssetSerializer::EditMaterialOverride(child.m_Document,"SurfaceRipple","0.064"));
    const auto saved = AssetSerializer::SaveMaterial(child.m_Document);
    CHECK(saved.m_Text.starts_with("AntMaterial 13\n"));
    const auto loaded = AssetSerializer::LoadMaterial(saved.m_Text);
    REQUIRE_FALSE(loaded.m_Diagnostics.HasErrors());
    CHECK(loaded.m_Document.m_Surface.m_GlassIor == 1.33f);
    CHECK(loaded.m_Document.m_Surface.m_SurfaceRipple == .064f);
    CHECK_FALSE(AssetSerializer::EditMaterialOverride(child.m_Document,"GlassIor","0.83"));
    CHECK(AssetSerializer::LoadMaterial("AntMaterial 10\nGlassThickness = 0.54\n").m_Diagnostics.HasErrors());
    writeGlass(R"("alphaMode":"BLEND","extras":{"antId":"brass","antThinGlass":true,"antGlassIor":3.0})");
    CHECK_FALSE(Import(request).m_bPublished);
    writeGlass(R"("alphaMode":"BLEND","extras":{"antId":"brass","antThinGlass":true,"antGlassThickness":0.01,"antVaporDensity":0.2})");
    CHECK_FALSE(Import(request).m_bPublished);
    writeGlass(R"("alphaMode":"OPAQUE","extras":{"antId":"brass","antGlassThickness":0.003})");
    CHECK_FALSE(Import(request).m_bPublished);
}

TEST_CASE("Constant glTF specular factors survive import and material instance resolution", "[ContentImport][Material]")
{
    FixtureDirectory fixture;
    const auto source = fixture.m_Path / "eye.glb";
    const ImportRequest request{.m_Source = source, .m_Destination = fixture.m_Path / "Content" / "Kit",
        .m_AssetPrefix = "asset://Game/Kit"};
    const auto importWith = [&](std::string_view extensions) {
        auto gltf = Gltf(R"({"mesh":0,"extras":{"antId":"eye"}})", true, false);
        const std::string_view key = R"("extras":{"antId":"brass"})";
        const auto offset = gltf.find(key);
        REQUIRE(offset != std::string::npos);
        const std::string supplied = ",\"extensions\":" + std::string(extensions);
        gltf.insert(offset + key.size(), supplied);
        Write(source, Glb(std::move(gltf), Geometry()));
        return Import(request);
    };
    const auto imported = importWith(R"({"KHR_materials_specular":{"specularFactor":0.32,"specularColorFactor":[2,0.25,1]}})");
    INFO(imported.m_ErrorMessage);
    REQUIRE(imported.m_bPublished);
    const auto& parent = FindBy(imported, "material:brass");
    const auto materialBytes = Read(parent.m_File);
    CHECK(materialBytes.starts_with("AntMaterial 5\n"));
    const auto material = Ant::Serialization::AssetSerializer::LoadMaterial(materialBytes);
    REQUIRE_FALSE(material.m_Diagnostics.HasErrors());
    CHECK(material.m_Document.m_Surface.m_SpecularFactor == .32f);
    CHECK(material.m_Document.m_Surface.m_SpecularColor.R() == 2.f);
    CHECK(material.m_Document.m_Surface.m_SpecularColor.G() == .25f);

    const auto missingTexture = importWith(R"({"KHR_materials_specular":{"specularTexture":{"index":0}}})");
    CHECK_FALSE(missingTexture.m_bPublished);
    CHECK(missingTexture.m_ErrorMessage.find("materials[0].extensions.KHR_materials_specular.specularTexture") != std::string::npos);
    const auto invalid = importWith(R"({"KHR_materials_specular":{"specularFactor":1.2}})");
    CHECK_FALSE(invalid.m_bPublished);
    CHECK(invalid.m_ErrorMessage.find("KHR_materials_specular.specularFactor") != std::string::npos);
    CHECK_FALSE(importWith(R"({"KHR_materials_specular":{"specularColorFactor":[1,-0.2,1]}})").m_bPublished);
    const auto unsupported = importWith(R"({"KHR_materials_ior":{"ior":1.5}})");
    CHECK_FALSE(unsupported.m_bPublished);
    CHECK(unsupported.m_ErrorMessage.find("materials[0].extensions.KHR_materials_ior") != std::string::npos);
    CHECK(Read(parent.m_File) == materialBytes);

    Write(fixture.m_Path / "Content" / "EyeFinish.antmat", "AntMaterial 4\nParent = " + parent.m_AssetPath.ToString() +
        "\nOverride.SpecularFactor = 0.2\n");
    AssetRegistry registry;
    REQUIRE(registry.ScanContentRoots("Sample", {{"Game", fixture.m_Path / "Content"}}).m_bPublished);
    const auto decoder = Ant::Serialization::CreateRuntimeAssetImporter({});
    AssetManager manager(registry, decoder);
    const auto loaded = manager.Load(AssetPath::Parse("asset://Game/EyeFinish.antmat").GetValue());
    REQUIRE(loaded.IsValid());
    const auto finish = manager.ResolveMaterial(loaded.m_Handle);
    REQUIRE(finish);
    CHECK(finish->GetSurfaceParameters().m_SpecularFactor == .2f);
    CHECK(finish->GetSurfaceParameters().m_SpecularColor.R() == 2.f);
}

TEST_CASE("Emissive strength survives glTF import into scene-linear materials", "[ContentImport][Material]")
{
    FixtureDirectory fixture;
    const auto source = fixture.m_Path / "neon.glb";
    const ImportRequest request{.m_Source = source, .m_Destination = fixture.m_Path / "Content" / "Kit",
        .m_AssetPrefix = "asset://Game/Kit"};
    const auto importLight = [&](std::string_view extension) {
        auto gltf = Gltf(R"({"mesh":0,"extras":{"antId":"neon"}})", true, false);
        constexpr std::string_view key = R"("extras":{"antId":"brass"})";
        const auto offset = gltf.find(key);
        REQUIRE(offset != std::string::npos);
        gltf.insert(offset + key.size(), R"(,"emissiveFactor":[1,0.25,0.0625],"extensions":{"KHR_materials_emissive_strength":)" +
            std::string(extension) + "}");
        gltf.insert(1, R"("extensionsRequired":["KHR_materials_emissive_strength"],)");
        Write(source, Glb(std::move(gltf), Geometry()));
        return Import(request);
    };
    for (float scale : {0.f, 1.f, 4.f})
    {
        const auto imported = importLight(scale == 1 ? "{}" : "{\"emissiveStrength\":" + std::to_string(scale) + "}");
        REQUIRE(imported.m_bPublished);
        const auto material = Ant::Serialization::AssetSerializer::LoadMaterial(Read(FindBy(imported, "material:brass").m_File));
        REQUIRE_FALSE(material.m_Diagnostics.HasErrors());
        const auto color = material.m_Document.m_Surface.m_Emissive;
        CHECK(color.R() == scale);
        CHECK(color.G() == scale * .25f);
        CHECK(color.B() == scale * .0625f);
    }
    CHECK_FALSE(importLight(R"({"emissiveStrength":-1})").m_bPublished);
    CHECK_FALSE(importLight(R"({"emissiveStrength":"2"})").m_bPublished);
}

TEST_CASE("Cloth sheen and diffuse wrap survive authoring, round trips and instance edits", "[asset][import]")
{
    using Ant::Serialization::AssetSerializer;
    FixtureDirectory fixture;
    const auto source = fixture.m_Path / "fibre.glb";
    const ImportRequest request{.m_Source = source, .m_Destination = fixture.m_Path / "Content" / "Kit",
        .m_AssetPrefix = "asset://Game/Kit"};
    const auto importProfile = [&](std::string_view extras) {
        auto gltf = Gltf(R"({"mesh":0,"extras":{"antId":"uniform"}})", true, false);
        constexpr std::string_view key = R"("extras":{"antId":"brass")";
        const auto at = gltf.find(key);
        REQUIRE(at != std::string::npos);
        gltf.insert(at+key.size(), extras);
        Write(source, Glb(std::move(gltf), Geometry()));
        return Import(request);
    };
    const auto imported = importProfile(R"(,"antFabricSheen":0.46,"antDiffuseWrap":0.17)");
    REQUIRE(imported.m_bPublished);
    const auto& parent = FindBy(imported,"material:brass");
    const auto original = Read(parent.m_File);
    REQUIRE(original.starts_with("AntMaterial 8\n"));
    const auto base = AssetSerializer::LoadMaterial(original);
    REQUIRE_FALSE(base.m_Diagnostics.HasErrors());
    CHECK(base.m_Document.m_Surface.m_DiffuseWrap == .17f);
    CHECK(base.m_Document.m_Surface.m_FabricSheen == .46f);
    CHECK_FALSE(importProfile(R"(,"antFabricSheen":-1)").m_bPublished);
    CHECK_FALSE(importProfile(R"(,"antDiffuseWrap":1.01)").m_bPublished);
    CHECK(Read(parent.m_File) == original);
    CHECK(AssetSerializer::LoadMaterial("AntMaterial 6\nDiffuseWrap = .25\n").m_Diagnostics.HasErrors());
    auto edit = AssetSerializer::LoadMaterial("AntMaterial 4\nParent = "+parent.m_AssetPath.ToString()+"\n");
    REQUIRE_FALSE(edit.m_Diagnostics.HasErrors());
    REQUIRE(AssetSerializer::EditMaterialOverride(edit.m_Document,"DiffuseWrap","0"));
    REQUIRE(AssetSerializer::EditMaterialOverride(edit.m_Document,"FabricSheen","0.81"));
    CHECK_FALSE(AssetSerializer::EditMaterialOverride(edit.m_Document,"FabricSheen","3"));
    const auto saved = AssetSerializer::SaveMaterial(edit.m_Document);
    REQUIRE(saved.m_Text.starts_with("AntMaterial 9\n"));
    const auto loaded = AssetSerializer::LoadMaterial(saved.m_Text);
    REQUIRE_FALSE(loaded.m_Diagnostics.HasErrors());
    CHECK(loaded.m_Document.m_Surface.m_FabricSheen == .81f);
    CHECK(loaded.m_Document.m_Surface.m_DiffuseWrap == 0.f);

    auto optics = importProfile(R"(,"antFiberAnisotropy":0.62,"antIrisDepth":0.34)");
    REQUIRE(optics.m_bPublished);
    const auto optical = Read(FindBy(optics,"material:brass").m_File);
    REQUIRE(optical.starts_with("AntMaterial 10\n"));
    const auto lens = AssetSerializer::LoadMaterial(optical);
    REQUIRE_FALSE(lens.m_Diagnostics.HasErrors());
    CHECK(lens.m_Document.m_Surface.m_FiberAnisotropy == .62f);
    CHECK(lens.m_Document.m_Surface.m_IrisDepth == .34f);
    CHECK_FALSE(importProfile(R"(,"antIrisDepth":1.2)").m_bPublished);
    CHECK_FALSE(importProfile(R"(,"antFiberAnisotropy":-0.1)").m_bPublished);
    REQUIRE(AssetSerializer::EditMaterialOverride(edit.m_Document,"IrisDepth","0.47"));
    REQUIRE(AssetSerializer::EditMaterialOverride(edit.m_Document,"FiberAnisotropy","0"));
    const auto optSaved = AssetSerializer::SaveMaterial(edit.m_Document);
    REQUIRE(optSaved.m_Text.starts_with("AntMaterial 11\n"));
    const auto optRead = AssetSerializer::LoadMaterial(optSaved.m_Text);
    REQUIRE_FALSE(optRead.m_Diagnostics.HasErrors());
    CHECK(optRead.m_Document.m_Surface.m_IrisDepth == .47f);
    CHECK(optRead.m_Document.m_Surface.m_FiberAnisotropy == 0.f);
    CHECK(optRead.m_Document.m_Surface.m_PortraitResponse == 0.f);
    auto character = importProfile(R"(,"antPortraitResponse":0.85,"antDiffuseWrap":0.31)");
    REQUIRE(character.m_bPublished);
    const auto portrait = Read(FindBy(character,"material:brass").m_File);
    REQUIRE(portrait.starts_with("AntMaterial 14\n"));
    const auto decodedPortrait = AssetSerializer::LoadMaterial(portrait);
    REQUIRE_FALSE(decodedPortrait.m_Diagnostics.HasErrors());
    CHECK(decodedPortrait.m_Document.m_Surface.m_PortraitResponse == .85f);
    REQUIRE(AssetSerializer::EditMaterialOverride(edit.m_Document,"PortraitResponse","0.76"));
    const auto savedPortrait = AssetSerializer::SaveMaterial(edit.m_Document);
    REQUIRE(savedPortrait.m_Text.starts_with("AntMaterial 15\n"));
    const auto readPortrait = AssetSerializer::LoadMaterial(savedPortrait.m_Text);
    REQUIRE_FALSE(readPortrait.m_Diagnostics.HasErrors());
    CHECK(readPortrait.m_Document.m_Surface.m_PortraitResponse == .76f);
    CHECK_FALSE(importProfile(R"(,"antPortraitResponse":1.1)").m_bPublished);
    CHECK_FALSE(AssetSerializer::EditMaterialOverride(edit.m_Document,"PortraitResponse","-0.1"));
    CHECK(AssetSerializer::LoadMaterial(original+"PortraitResponse = 0.5\n").m_Diagnostics.HasErrors());
    CHECK(AssetSerializer::LoadMaterial(original + "IrisDepth = 0.5\n").m_Diagnostics.HasErrors());
}

TEST_CASE("Constant glTF clearcoat survives import, instance editing and material reload", "[ContentImport][Material]")
{
    using Ant::Serialization::AssetSerializer;
    FixtureDirectory fixture;
    const auto source = fixture.m_Path / "enamel.glb";
    const ImportRequest request{.m_Source = source, .m_Destination = fixture.m_Path / "Content" / "Kit",
        .m_AssetPrefix = "asset://Game/Kit"};
    const auto importWith = [&](std::string_view coat) {
        auto gltf = Gltf(R"({"mesh":0,"extras":{"antId":"enamel"}})", true, false);
        constexpr std::string_view key = R"("extras":{"antId":"brass"})";
        const auto offset = gltf.find(key);
        REQUIRE(offset != std::string::npos);
        gltf.insert(offset + key.size(), ",\"extensions\":{\"KHR_materials_clearcoat\":" + std::string(coat) + "}");
        gltf.insert(1, "\"extensionsRequired\":[\"KHR_materials_clearcoat\"],");
        Write(source, Glb(std::move(gltf), Geometry()));
        return Import(request);
    };
    const auto imported = importWith(R"({"clearcoatFactor":0.52,"clearcoatRoughnessFactor":0.28})");
    INFO(imported.m_ErrorMessage);
    REQUIRE(imported.m_bPublished);
    const auto& parent = FindBy(imported, "material:brass");
    const auto bytes = Read(parent.m_File);
    REQUIRE(bytes.starts_with("AntMaterial 6\n"));
    const auto base = AssetSerializer::LoadMaterial(bytes);
    REQUIRE_FALSE(base.m_Diagnostics.HasErrors());
    CHECK(base.m_Document.m_Surface.m_ClearcoatFactor == .52f);
    CHECK(base.m_Document.m_Surface.m_ClearcoatRoughness == .28f);
    for (const std::string_view field : {"clearcoatTexture", "clearcoatRoughnessTexture", "clearcoatNormalTexture"})
    {
        const auto unsupported = importWith("{\"" + std::string(field) + "\":{\"index\":0}}");
        CHECK_FALSE(unsupported.m_bPublished);
        CHECK(unsupported.m_ErrorMessage.find("materials[0].extensions.KHR_materials_clearcoat." + std::string(field)) != std::string::npos);
    }
    CHECK_FALSE(importWith(R"({"clearcoatFactor":1.2})").m_bPublished);
    CHECK_FALSE(importWith(R"({"clearcoatRoughnessFactor":-0.1})").m_bPublished);
    CHECK(Read(parent.m_File) == bytes);

    const auto content = fixture.m_Path / "Content";
    const auto legacyText = "AntMaterial 4\nParent = " + parent.m_AssetPath.ToString() + "\nOverride.Roughness = 0.8\n";
    Write(content / "Inherited.antmat", legacyText);
    auto edited = AssetSerializer::LoadMaterial(legacyText);
    REQUIRE_FALSE(edited.m_Diagnostics.HasErrors());
    REQUIRE(AssetSerializer::EditMaterialOverride(edited.m_Document, "ClearcoatFactor", "0"));
    REQUIRE(AssetSerializer::EditMaterialOverride(edited.m_Document, "ClearcoatRoughness", "0.67"));
    CHECK_FALSE(AssetSerializer::EditMaterialOverride(edited.m_Document, "ClearcoatRoughness", "1.25"));
    const auto saved = AssetSerializer::SaveMaterial(edited.m_Document);
    REQUIRE_FALSE(saved.m_Diagnostics.HasErrors());
    CHECK(saved.m_Text.starts_with("AntMaterial 7\n"));
    Write(content / "Edited.antmat", saved.m_Text);
    REQUIRE(AssetSerializer::EditMaterialOverride(edited.m_Document, "ClearcoatFactor", std::nullopt));
    const auto restored = AssetSerializer::SaveMaterial(edited.m_Document);
    REQUIRE_FALSE(restored.m_Diagnostics.HasErrors());
    Write(content / "Restored.antmat", restored.m_Text);
    const auto oldBase = AssetSerializer::LoadMaterial("AntMaterial 5\nSpecularFactor = 0.25\n");
    REQUIRE_FALSE(oldBase.m_Diagnostics.HasErrors());
    CHECK(oldBase.m_Document.m_Surface.m_ClearcoatFactor == 0);
    CHECK(oldBase.m_Document.m_Surface.m_ClearcoatRoughness == 0);

    AssetRegistry registry;
    REQUIRE(registry.ScanContentRoots("Sample", {{"Game", content}}).m_bPublished);
    const auto decoder = Ant::Serialization::CreateRuntimeAssetImporter({});
    AssetManager manager(registry, decoder);
    const auto verify = [&](std::string path, float coverage, float roughness) {
        const auto loaded = manager.Load(AssetPath::Parse("asset://Game/" + path + ".antmat").GetValue());
        REQUIRE(loaded.IsValid());
        const auto material = manager.ResolveMaterial(loaded.m_Handle);
        REQUIRE(material);
        CHECK(material->GetSurfaceParameters().m_ClearcoatFactor == coverage);
        CHECK(material->GetSurfaceParameters().m_ClearcoatRoughness == roughness);
        CHECK(material->GetSurfaceParameters().m_Roughness == .8f);
    };
    verify("Inherited", .52f, .28f);
    verify("Edited", 0, .67f);
    verify("Restored", .52f, .67f);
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

TEST_CASE("Identity seed restores a clean group and follows authored identity through renames and edits",
          "[ContentImport][IdentitySeed]")
{
    FixtureDirectory original, clean;
    const auto source = original.m_Path / "Fixture.glb";
    const auto write = [&](std::string_view nodes) { Write(source, Glb(Gltf(nodes, true), Geometry())); };
    write(R"({"mesh":0,"name":"Left","extras":{"antId":"left"}},
             {"mesh":0,"name":"Right","translation":[2,0,0],"extras":{"antId":"right"}})");
    ImportRequest request{.m_Source = source, .m_Destination = original.m_Path / "Content" / "Kit",
                          .m_AssetPrefix = "asset://Game/Kit"};
    const auto first = Import(request);
    INFO(first.m_ErrorMessage);
    REQUIRE(first.m_bPublished);
    CHECK_FALSE(first.m_UnusedIdentitySeedKeys.has_value());
    request.m_IdentitySeedFile = original.m_Path / "seed.json";
    WriteIdentitySeed(request.m_IdentitySeedFile, SeedFromManifest(request.m_Destination));
    request.m_Destination = clean.m_Path / "Content" / "Kit";
    const auto restored = Import(request);
    INFO(restored.m_ErrorMessage);
    REQUIRE(restored.m_bPublished);
    REQUIRE(restored.m_UnusedIdentitySeedKeys);
    CHECK(restored.m_UnusedIdentitySeedKeys->empty());
    REQUIRE(restored.m_Assets.size() == first.m_Assets.size());
    for (const auto& old : first.m_Assets)
    {
        const auto& published = FindBy(restored, old.m_Key);
        CHECK(published.m_Id == old.m_Id);
        CHECK(published.m_File.filename() == old.m_File.filename());
        CHECK(published.m_AssetPath == old.m_AssetPath);
        CHECK(Read(published.m_File) == Read(old.m_File));
    }

    write(R"({"mesh":0,"name":"Starboard","translation":[2,0,0],"extras":{"antId":"right"}},
             {"mesh":0,"name":"Port","extras":{"antId":"left"}})");
    const auto renamed = Import(request);
    INFO(renamed.m_ErrorMessage);
    REQUIRE(renamed.m_bPublished);
    CHECK(FindBy(renamed, "mesh:left").m_DisplayName == "Port");
    CHECK(FindBy(renamed, "mesh:left").m_File == FindBy(restored, "mesh:left").m_File);
    CHECK(FindBy(renamed, "mesh:left").m_Id == FindBy(restored, "mesh:left").m_Id);

    write(R"({"mesh":0,"name":"Port","extras":{"antId":"left"}},
             {"mesh":0,"name":"New","translation":[3,0,0],"extras":{"antId":"added"}})");
    const auto edited = Import(request);
    INFO(edited.m_ErrorMessage);
    REQUIRE(edited.m_bPublished);
    REQUIRE(edited.m_UnusedIdentitySeedKeys);
    CHECK(*edited.m_UnusedIdentitySeedKeys == std::vector<std::string>{"mesh:right"});
    CHECK(FindBy(edited, "mesh:left").m_Id == FindBy(first, "mesh:left").m_Id);
    CHECK(FindBy(edited, "mesh:added").m_Id != FindBy(first, "mesh:right").m_Id);
}

TEST_CASE("Guarded locator seeds follow the same payload through locator order changes", "[ContentImport][IdentitySeed]")
{
    FixtureDirectory original, clean;
    const auto source = original.m_Path / "Fixture.glb";
    Write(source, Glb(Gltf(R"({"mesh":0,"name":"Left"},{"mesh":0,"name":"Right","translation":[2,0,0]})",
                          true), Geometry()));
    ImportRequest request{.m_Source = source, .m_Destination = original.m_Path / "Content" / "Kit",
                          .m_AssetPrefix = "asset://Game/Kit"};
    const auto first = Import(request);
    INFO(first.m_ErrorMessage);
    REQUIRE(first.m_bPublished);
    request.m_IdentitySeedFile = original.m_Path / "seed.json";
    WriteIdentitySeed(request.m_IdentitySeedFile, SeedFromManifest(request.m_Destination));
    request.m_Destination = clean.m_Path / "Content" / "Kit";
    Write(source, Glb(Gltf(R"({"mesh":0,"name":"Starboard","translation":[2,0,0]},{"mesh":0,"name":"Port"})",
                          true), Geometry()));
    const auto restored = Import(request);
    INFO(restored.m_ErrorMessage);
    REQUIRE(restored.m_bPublished);
    REQUIRE(restored.m_UnusedIdentitySeedKeys);
    CHECK(restored.m_UnusedIdentitySeedKeys->empty());
    CHECK(FindBy(restored, "mesh:1", true).m_Id == FindBy(first, "mesh:0", true).m_Id);
    CHECK(FindBy(restored, "mesh:0", true).m_File.filename() == FindBy(first, "mesh:1", true).m_File.filename());

    FixtureDirectory changed;
    request.m_Destination = changed.m_Path / "Content" / "Kit";
    Write(source, Glb(Gltf(R"({"mesh":0,"name":"New surface","translation":[4,0,0]},
                              {"mesh":0,"name":"Right","translation":[2,0,0]})", true), Geometry()));
    const auto edited = Import(request);
    INFO(edited.m_ErrorMessage);
    REQUIRE(edited.m_bPublished);
    REQUIRE(edited.m_UnusedIdentitySeedKeys);
    CHECK(*edited.m_UnusedIdentitySeedKeys == std::vector<std::string>{"locator:mesh:0"});
    CHECK(FindBy(edited, "mesh:0", true).m_Id != FindBy(first, "mesh:0", true).m_Id);
    CHECK(FindBy(edited, "mesh:1", true).m_Id == FindBy(first, "mesh:1", true).m_Id);
}

TEST_CASE("Identity seed conflicts and invalid basenames preserve each published file", "[ContentImport][IdentitySeed]")
{
    FixtureDirectory fixture;
    const auto source = fixture.m_Path / "Fixture.glb";
    Write(source, Glb(Gltf(R"({"mesh":0,"name":"Left","extras":{"antId":"left"}},
                              {"mesh":0,"name":"Right","extras":{"antId":"right"}})", true), Geometry()));
    ImportRequest request{.m_Source = source, .m_Destination = fixture.m_Path / "Content" / "Kit",
                          .m_AssetPrefix = "asset://Game/Kit"};
    const auto first = Import(request);
    INFO(first.m_ErrorMessage);
    REQUIRE(first.m_bPublished);
    const auto published = ReadGroup(request.m_Destination);
    const auto& right = FindBy(first, "mesh:right");
    request.m_IdentitySeedFile = fixture.m_Path / "seed.json";
    auto seed = SeedFromManifest(request.m_Destination);
    SECTION("duplicate Key") { ChangeIdentitySeedField(seed, "mesh:left", "Key", "mesh:right"); }
    SECTION("duplicate UUID") { ChangeIdentitySeedField(seed, "mesh:left", "Id", right.m_Id.ToString()); }
    SECTION("duplicate File") { ChangeIdentitySeedField(seed, "mesh:left", "File", right.m_File.filename().string()); }
    SECTION("case-folded sidecar collision")
    {
        ChangeIdentitySeedField(seed, "mesh:left", "File", "Same.antmesh");
        ChangeIdentitySeedField(seed, "material:brass", "File", "same.antmat");
    }
    SECTION("outside basename") { ChangeIdentitySeedField(seed, "mesh:left", "File", "../shadow.antmesh"); }
    SECTION("wrong type") { ChangeIdentitySeedField(seed, "mesh:left", "Type", "Material"); }
    SECTION("Windows reserved basename") { ChangeIdentitySeedField(seed, "mesh:left", "File", "CON.antmesh"); }
    SECTION("conflicts with existing UUID")
    {
        ChangeIdentitySeedField(seed, "mesh:left", "Id", Ant::Guid::NewGuid().ToString());
    }
    SECTION("conflicts with existing filename") { ChangeIdentitySeedField(seed, "mesh:left", "File", "Replacement.antmesh"); }
    SECTION("conflicts with explicit map")
    {
        request.m_MappingFile = fixture.m_Path / "map.json";
        Write(request.m_MappingFile, R"({"mesh:0":"new"})");
    }
    WriteIdentitySeed(request.m_IdentitySeedFile, std::move(seed));
    const auto failure = Import(request);
    CHECK_FALSE(failure.m_bPublished);
    CHECK_FALSE(failure.m_ErrorMessage.empty());
    CHECK(ReadGroup(request.m_Destination) == published);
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
