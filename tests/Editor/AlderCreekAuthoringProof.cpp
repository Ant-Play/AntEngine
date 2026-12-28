#include "Actor.h"
#include "AssetManager.h"
#include "ContentImport.h"
#include "Cryptography/Sha256.h"
#include "EditorContext.h"
#include "EditorSceneDocument.h"
#include "MaterialAsset.h"
#include "StaticMeshAsset.h"
#include "StaticMeshComponent.h"
#include "TextureAsset.h"
#include "World.h"

#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>

namespace
{
    using namespace Ant;
    using namespace Ant::Asset;
    using namespace Ant::Math;
    namespace fs = std::filesystem;

    void Check(bool condition, std::string message)
    {
        if (!condition)
            throw std::runtime_error(std::move(message));
    }

    void Require(const Status& status)
    {
        if (!status)
            throw std::runtime_error(status.GetError());
    }

    Sha256Digest FileDigest(const fs::path& file)
    {
        std::ifstream input(file, std::ios::binary);
        Check(static_cast<bool>(input), "could not read authoring evidence file");
        Sha256Hasher hasher;
        std::array<std::byte, 64 * 1024> buffer;
        while (input.read(reinterpret_cast<char*>(buffer.data()), buffer.size()) || input.gcount() != 0)
            hasher.Update(std::span(buffer).first(static_cast<std::size_t>(input.gcount())));
        Check(input.eof(), "could not hash complete authoring evidence file");
        return hasher.Finalize();
    }

    std::map<fs::path, Sha256Digest> Inventory(const fs::path& root)
    {
        std::map<fs::path, Sha256Digest> result;
        for (const auto& file : fs::recursive_directory_iterator(root))
            if (file.is_regular_file())
                result[file.path().lexically_relative(root)] = FileDigest(file.path());
        return result;
    }

    const Scene::Actor& FindGate(const Editor::EditorContext& editor)
    {
        const Scene::Actor* result = nullptr;
        editor.GetWorld().ForEachActor([&](const Scene::Actor& actor) {
            if (actor.GetDebugLabel() == "Edited Printworks gate")
                result = &actor;
        });
        Check(result != nullptr, "could not resolve edited gate instance");
        return *result;
    }

    const Scene::StaticMeshComponent& GetMesh(const Scene::Actor& actor)
    {
        const auto* mesh = actor.GetComponent<Scene::StaticMeshComponent>();
        Check(mesh != nullptr, "gate instance lost its static mesh component");
        return *mesh;
    }

    std::string SceneBytes(Editor::EditorSceneDocument& document)
    {
        auto canonical = document.GetCanonicalScene();
        Check(canonical.HasValue(), "could not read canonical gate document");
        return std::move(canonical.GetValue());
    }

    const MaterialAsset& GetWireMaterial(
        const AssetManager& assets, const StaticMeshAsset& mesh, AssetHandle& handle)
    {
        for (const auto& section : mesh.GetSections())
        {
            const auto loaded = assets.FindLoadedHandle(section.m_Material.GetAssetPath());
            const auto material = assets.ResolveMaterial(loaded);
            if (material && material->GetSurfaceParameters().m_bAlphaMasked)
            {
                handle = loaded;
                return *material;
            }
        }
        throw std::runtime_error("could not resolve Printworks wire material from the imported mesh sections");
    }

    std::size_t CheckWireTangents(const AssetManager& assets, const StaticMeshAsset& mesh, AssetHandle handle)
    {
        std::size_t count = 0;
        const auto& vertices = mesh.GetVertices();
        const auto& indices = mesh.GetIndices();
        for (const auto& section : mesh.GetSections())
        {
            if (assets.FindLoadedHandle(section.m_Material.GetAssetPath()) != handle)
                continue;
            for (std::uint32_t i = section.m_FirstIndex; i < section.m_FirstIndex + section.m_IndexCount; i += 3)
            {
                const auto& a = vertices[indices[i]], &b = vertices[indices[i + 1]], &c = vertices[indices[i + 2]];
                const auto u = b.m_UV - a.m_UV, v = c.m_UV - a.m_UV;
                const auto determinant = u.X() * v.Y() - u.Y() * v.X();
                Check(std::abs(determinant) > 1e-10, "wire triangle lost its UV coverage");
                const auto ab = b.m_Position - a.m_Position, ac = c.m_Position - a.m_Position;
                const auto du = ((ab * v.Y() - ac * u.Y()) / determinant).Normalized();
                const auto dv = ((ac * u.X() - ab * v.X()) / determinant).Normalized();
                const auto authored = a.m_Tangent;
                const Vector3 tangent(authored.X(), authored.Y(), authored.Z());
                const auto bitangent = a.m_Normal.Cross(tangent) * authored.W();
                // The exported UV origin is upper-left, while glTF normal-map
                // green increases up. Its bitangent is the negative V derivative.
                Check(tangent.Dot(du) > .99 && bitangent.Dot(-dv) > .99,
                    "imported Printworks tangent frame disagrees with glTF +Y-up normal-map derivatives");
                ++count;
            }
        }
        Check(count >= 4, "could not audit all imported Printworks wire panels");
        return count;
    }
}

void VerifyAlderCreekMaterial(const Ant::Asset::AssetManager&, const Ant::Asset::MaterialAsset&,
                             const std::filesystem::path&);

int main(int argc, char** argv)
{
    try
    {
        if (argc != 5)
            return 2;
        const fs::path project(argv[1]), scene(argv[2]), sources(argv[3]), receipts(argv[4]);
        const auto group = project.parent_path() / "Content" / "Printworks";
        Editor::EditorContext editor;
        const auto open = editor.OpenProject(project);
        Check(open.IsValid(), open.GetErrorMessage());
        auto& document = editor.GetDocument();
        Require(document.Open(scene));
        const auto disk = FileDigest(scene);
        const auto prefabPath = scene.parent_path() / "Gate.antprefab";
        const auto prefabDisk = FileDigest(prefabPath);
        const auto original = SceneBytes(document);
        const auto actorId = FindGate(editor).GetSceneObjectId();
        const auto initial = GetMesh(FindGate(editor)).GetRelativeTransform();
        const auto& assets = editor.GetAssetManager();
        const auto meshHandle = GetMesh(FindGate(editor)).GetLoadedStaticMeshHandle();
        const auto meshIdentity = GetMesh(FindGate(editor)).GetStaticMeshReference();
        const auto startingMesh = assets.ResolveStaticMesh(meshHandle);
        Check(startingMesh && document.GetPrefabInstance(actorId).has_value(), "imported gate prefab is unavailable");
        const auto startingSections = startingMesh->GetSections().size();
        AssetHandle materialHandle;
        const auto& material = GetWireMaterial(assets, *startingMesh, materialHandle);
        const auto materialId = materialHandle;
        const auto textureHandle = material.GetLoadedAlbedoTextureHandle();
        const auto startingTexture = assets.ResolveTexture(textureHandle);
        Check(startingTexture && material.GetSurfaceParameters().m_bDoubleSided &&
            material.GetLoadedTextureHandle(MaterialTextureSlot::Normal).IsValid(), "wire surface lost material import settings");
        const auto wireTriangles = CheckWireTangents(assets, *startingMesh, materialHandle);
        VerifyAlderCreekMaterial(assets, material, receipts);

        auto interleavedEdit = initial;
        interleavedEdit.SetLocation({3, 1.125, .375});
        Require(document.SetTransform(actorId, interleavedEdit));
        const auto edited = SceneBytes(document);
        const auto historyBytes = document.GetHistoryBytes();
        Check(document.IsDirty() && document.CanUndo() && edited != original, "could not author an in-memory transform override");
        const auto checkLive = [&]() {
            const auto& actor = FindGate(editor);
            const auto& component = GetMesh(actor);
            Check(actor.GetSceneObjectId() == actorId && component.GetLoadedStaticMeshHandle() == meshHandle &&
                component.GetStaticMeshReference() == meshIdentity && document.GetPrefabInstance(actorId).has_value(),
                "reimport changed the edited instance or loaded mesh identity");
            Check(document.IsDirty() && document.CanUndo() && document.GetHistoryBytes() == historyBytes && SceneBytes(document) == edited,
                "reimport changed the edited scene or its undo history");
            Check(FileDigest(scene) == disk && FileDigest(prefabPath) == prefabDisk,
                "reimport changed scene or prefab bytes on disk");
            auto mesh = assets.ResolveStaticMesh(meshHandle);
            Check(static_cast<bool>(mesh), "reimport invalidated the loaded static mesh");
            const auto& wire = GetWireMaterial(assets, *mesh, materialHandle);
            Check(materialHandle == materialId && wire.GetLoadedAlbedoTextureHandle() == textureHandle,
                "reimport changed the loaded wire or texture handle");
            return mesh;
        };

        const std::array stages{"hierarchy-mirror-rename", "slot-added", "slot-removed", "texture-replaced", "invalid-identity"};
        for (std::size_t index = 0; index < stages.size(); ++index)
        {
            const std::string name(stages[index]);
            const bool invalid = name == "invalid-identity";
            const auto before = invalid ? Inventory(group) : std::map<fs::path, Sha256Digest>{};
            const auto import = ContentImport::Import({sources / (name + ".glb"), group, {}, false, "asset://Game/Printworks"});
            std::ofstream receipt(receipts / (name + "-import.json"));
            receipt << ContentImport::WriteImportResult(import);
            Check(static_cast<bool>(receipt), "could not write native reimport receipt");
            if (invalid)
            {
                Check(!import.m_bPublished && import.m_ErrorMessage.find("antId") != std::string::npos && before == Inventory(group),
                    "rejected AntImport rewrote the previous native group");
                (void)checkLive();
                continue;
            }
            Check(import.m_bPublished, import.m_ErrorMessage);
            const auto rescan = editor.RescanProject();
            Check(rescan.IsValid(), rescan.GetErrorMessage());
            const auto after = checkLive();
            Check(after->GetIndexCount() == startingMesh->GetIndexCount() &&
                after->GetSections().size() == startingSections + (name == "slot-added" ? 1 : 0),
                "reimport triangle or material section counts disagree with the authored edit");
            Check(after->GetVertices().front().m_Position.DistanceTo(startingMesh->GetVertices().front().m_Position) > .05,
                "mirror and parent transform had no effect on imported geometry");
            Check(CheckWireTangents(assets, *after, materialHandle) == wireTriangles,
                "mirror or slot edit changed the imported wire faces");
            if (name == "texture-replaced")
            {
                const auto texture = assets.ResolveTexture(textureHandle);
                Check(texture && texture->GetPixels() != startingTexture->GetPixels(),
                    "replacement texels did not reach the stable loaded texture handle");
            }
            std::cout << "Authoring stage " << name << " triangles " << after->GetIndexCount() / 3
                      << " sections " << after->GetSections().size() << '\n';
        }

        Require(document.Undo());
        Check(SceneBytes(document) == original && !document.IsDirty(), "undo did not restore the previously saved instance");
        Require(document.Redo());
        Check(SceneBytes(document) == edited && document.IsDirty(), "redo did not restore the unsaved transform override");
        Check(FileDigest(scene) == disk && FileDigest(prefabPath) == prefabDisk,
            "undo or redo changed the scene or prefab file without saving");
        std::cout << "AlderCreekAuthoringProof {\"liveHandlesPreserved\":true,\"diskBytesPreserved\":true,"
                     "\"undoRedoPreserved\":true,\"rejectedGroupPreserved\":true,\"wireUvFrames\":" << wireTriangles << "}\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
