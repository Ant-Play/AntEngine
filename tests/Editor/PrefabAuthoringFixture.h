#pragma once

#include "Actor.h"
#include "CameraComponent.h"
#include "EditorContext.h"
#include "PrefabDocument.h"
#include "SceneComponent.h"
#include "StaticMeshComponent.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Ant::Editor::AuthoringTest
{
    using Json = Ant::Json::Value;
    using Clock = std::chrono::steady_clock;
    using Ant::Scene::SceneObjectId;
    using namespace Ant::Serialization;
    namespace fs = std::filesystem;

    struct Fixture final
    {
        Ant::Asset::AssetReference m_Asset;
        Ant::Guid m_SceneId;
        SceneObjectId m_TemplateActor;
        SceneObjectId m_TemplateRoot;
        SceneObjectId m_TemplateChild;
        std::vector<PrefabInstance> m_Instances;
        std::uint64_t m_InitialSceneBytes = 0;
        std::string m_Blueprint;
        bool m_Production = false;
    };

    inline void Check(bool condition, std::string_view message)
    {
        if (!condition)
            throw std::runtime_error(std::string(message));
    }

    inline void Check(const Ant::Status& status, std::string_view operation)
    {
        if (!status)
            throw std::runtime_error(std::string(operation) + ": " + status.GetError());
    }

    template <typename T, typename Error>
    T Require(Ant::Result<T, Error> result)
    {
        if (!result)
            throw std::runtime_error(std::string(result.GetError()));
        return std::move(result.GetValue());
    }

    template <typename T>
    T Require(Ant::Result<T, SceneOperationFailure> result)
    {
        if (!result)
        {
            for (const auto& diagnostic : result.GetError().m_Diagnostics.GetRecords())
                if (diagnostic.m_Severity == SerializationDiagnosticSeverity::Error)
                    throw std::runtime_error(diagnostic.m_Message);
            throw std::runtime_error("scene serialization failed without an error diagnostic");
        }
        return std::move(result.GetValue());
    }

    inline void WriteFile(const fs::path& path, std::string_view bytes)
    {
        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        file.close();
        Check(static_cast<bool>(file), "could not write benchmark fixture");
    }

    inline std::string InstanceLabel(std::size_t index)
    {
        return "Placement " + std::to_string(index);
    }

    inline bool HasOverride(std::size_t index)
    {
        return index % 10 == 0;
    }

    inline Fixture CreateFixture(const fs::path& project, const fs::path& sceneFile,
                          const fs::path& prefabFile, std::size_t count, bool production, bool mixed = false)
    {
        WriteFile(project,
            R"({"FileVersion":1,"Name":"PrefabAuthoringScale","ContentRoots":[{"Name":"Game","Path":"Content"}]})");
        Ant::Editor::EditorContext context;
        if (production)
            for (const auto* directory : {"Meshes", "Materials", "Textures"})
                fs::copy(fs::path(ANT_PREFAB_SCALE_ASSETS) / directory, sceneFile.parent_path() / directory,
                    fs::copy_options::recursive);
        const auto opened = context.OpenProject(project);
        Check(opened.IsValid(), opened.GetErrorMessage());
        auto& doc = context.GetDocument();
        Check(doc.New(), "new fixture document");
        if (production)
            Check(doc.CreateMeshActor(Ant::Asset::AssetReference("asset://Game/Meshes/Triangle.antmesh")), "create production fixture actor");
        else
            Check(doc.CreateActor("Module"), "create fixture actor");
        const auto sourceActor = doc.GetSelectedActorId();
        if (production)
        {
            Check(doc.RenameActor(sourceActor, "Module"), "name production fixture actor");
            const auto* actor = context.GetWorld().GetSceneObjectRegistry().ResolveActor(sourceActor).m_Actor;
            Check(actor && actor->GetRootComponent(), "production fixture is missing a mesh root");
            Check(doc.SetProperty(actor->GetRootComponent()->GetSceneObjectId(), "Material",
                Ant::Reflection::PropertyValue::FromAssetReference("asset://Game/Materials/Checker.antmat")), "bind material to production prefab");
        }
        Check(doc.AddComponent(sourceActor, "SceneComponent"), "add fixture child component");
        std::vector<SceneObjectId> ordinarySources;
        if (mixed)
        {
            Check(doc.AddComponent(sourceActor, "BoxColliderComponent"), "add prefab collision shape");
            for (const auto* type : {"CameraComponent", "DirectionalLightComponent", "BoxColliderComponent"})
            {
                Check(doc.CreateActor(type), "create mixed fixture actor");
                ordinarySources.push_back(doc.GetSelectedActorId());
                Check(doc.AddComponent(ordinarySources.back(), type), "add mixed fixture component");
                if (std::string_view(type) == "CameraComponent")
                {
                    const auto* actor = context.GetWorld().GetSceneObjectRegistry().ResolveActor(ordinarySources.back()).m_Actor;
                    const auto* camera = actor ? actor->GetComponent<Ant::Scene::CameraComponent>() : nullptr;
                    Check(camera != nullptr, "mixed fixture camera did not resolve");
                    auto view = Ant::Math::Transform::Identity();
                    view.SetLocation({0, 0, -8});
                    Check(doc.SetProperty(camera->GetSceneObjectId(), "RelativeTransform",
                        Ant::Reflection::PropertyValue::FromTransform(view)), "frame the mixed scene");
                }
            }
        }
        const SceneValidationServices services{&context.GetTypeRegistry(), &context.GetActorTypeCatalog()};
        const auto authored = Require(CaptureSceneDocument(context.GetWorld(), doc.GetSceneId(), services));
        const auto prefab = Require(MakePrefabDocument(authored.GetDocument(), sourceActor));
        const auto& base = prefab.m_Template.m_Actors.front();
        Check(base.m_Components.size() == (mixed ? 3u : 2u), "fixture prefab is missing components");
        std::vector<PrefabDocument> ordinary;
        for (const auto id : ordinarySources)
            ordinary.push_back(Require(MakePrefabDocument(authored.GetDocument(), id)));
        Fixture fixture;
        fixture.m_Production = production;
        fixture.m_Asset = Ant::Asset::AssetReference::FromIdAndPath(
            Require(Ant::Asset::AssetId::Persistent(prefab.m_Template.m_SceneId)),
            Require(Ant::Asset::AssetPath::Parse("asset://Game/Module.antprefab")),
            Ant::Asset::AssetType::Prefab);
        fixture.m_TemplateActor = base.m_Id;
        fixture.m_TemplateRoot = base.m_RootComponentId;
        fixture.m_TemplateChild = base.m_Components[1].m_Id;
        WriteFile(prefabFile, Require(WritePrefabDocument(prefab, services)));

        SceneDocument scene;
        scene.m_SceneId = Ant::Guid::NewGuid();
        Check(count <= scene.m_ComponentOrder.max_size() / 2,
              "instance count cannot fit the scene's component order");
        scene.m_Actors.reserve(count);
        scene.m_ComponentOrder.reserve(count * 2);
        scene.m_PrefabInstances.reserve(count);
        for (std::size_t index = 0; index < count; ++index)
        {
            if (mixed && index % 4 != 0)
            {
                (void)Require(PlacePrefab(scene, ordinary[index % 4 - 1], fixture.m_Asset));
                scene.m_PrefabInstances.pop_back();
                continue;
            }
            (void)Require(PlacePrefab(scene, prefab, fixture.m_Asset));
            if (!HasOverride(index))
                continue;
            for (auto& property : scene.m_Actors.back().m_Properties)
                if (property.m_Name == "DebugLabel")
                    property.m_Value = Ant::Reflection::PropertyValue::FromString(InstanceLabel(index));
            scene.m_PrefabInstances.back().m_Overrides.insert({base.m_Id, "DebugLabel"});
        }
        fixture.m_SceneId = scene.m_SceneId;
        fixture.m_Instances = scene.m_PrefabInstances;
        const auto validated = Require(ValidateSceneDocument(std::move(scene), services));
        const auto bytes = Require(WriteSceneDocument(validated));
        WriteFile(sceneFile, bytes);
        fixture.m_InitialSceneBytes = bytes.size();
        fixture.m_Blueprint = bytes;
        return fixture;
    }

} // namespace Ant::Editor::AuthoringTest
