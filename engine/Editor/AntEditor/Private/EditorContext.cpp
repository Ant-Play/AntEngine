#include "EditorContext.h"

#include "Actor.h"
#include "ActorComponent.h"
#include "AssetSerializer.h"
#include "MaterialAsset.h"
#include "SceneDocument.h"
#include "SceneReflection.h"
#include "SceneSerializer.h"
#include "StaticMeshComponent.h"
#include "TypeRegistry.h"
#include "World.h"

#include <fstream>
#include <iterator>
#include <vector>
#include <utility>

namespace Ant::Editor
{
    namespace
    {
        Ant::Asset::AssetImporter CreateEditorAssetImporter()
        {
            Ant::Asset::AssetImporter importer = Ant::Asset::AssetImporter::CreateDefault();
            importer.Register(
                Ant::Asset::AssetType::Material,
                ".antmat",
                [](const Ant::Asset::AssetImportRequest& request)
                {
                    std::ifstream input(request.m_Data.m_SourceFile, std::ios::binary);
                    if (!input)
                    {
                        return Ant::Asset::AssetImportResult{
                            .m_ErrorMessage = "failed to open material document",
                        };
                    }

                    const std::string text{
                        std::istreambuf_iterator<char>(input),
                        std::istreambuf_iterator<char>() };
                    Ant::Serialization::MaterialAssetLoadResult loadResult =
                        Ant::Serialization::AssetSerializer::LoadMaterial(
                            text,
                            request.m_Data.m_SourceFile.string());
                    if (loadResult.m_Diagnostics.HasErrors())
                    {
                        return Ant::Asset::AssetImportResult{
                            .m_ErrorMessage = "failed to load material document",
                        };
                    }

                    Ant::Asset::LoadedAsset loaded;
                    loaded.m_Data = request.m_Data;
                    loaded.m_Type = Ant::Asset::AssetType::Material;
                    loaded.m_Material = Ant::MakeShared<Ant::Asset::MaterialAsset>(
                        loadResult.m_Document.m_BaseColor,
                        loadResult.m_Document.m_AlbedoTexture,
                        Ant::Asset::AssetHandle{},
                        loadResult.m_Document.m_DebugName);
                    return Ant::Asset::AssetImportResult{
                        .m_bSuccess = true,
                        .m_LoadedAsset = std::move(loaded),
                    };
                });
            importer.Register(
                Ant::Asset::AssetType::Scene,
                ".antscene",
                [](const Ant::Asset::AssetImportRequest& request)
                {
                    std::ifstream input(request.m_Data.m_SourceFile, std::ios::binary);
                    if (!input)
                    {
                        return Ant::Asset::AssetImportResult{
                            .m_ErrorMessage = "failed to open scene document",
                        };
                    }

                    const std::string text{
                        std::istreambuf_iterator<char>(input),
                        std::istreambuf_iterator<char>() };
                    Ant::Reflection::TypeRegistry registry;
                    Ant::Reflection::RegistrationResult registration =
                        Ant::Scene::RegisterSceneReflection(registry);
                    if (!registration.m_bSuccess)
                    {
                        return Ant::Asset::AssetImportResult{
                            .m_ErrorMessage = "failed to register scene reflection: " +
                                registration.m_Message,
                        };
                    }
                    Ant::Scene::World world;
                    Ant::Serialization::SceneLoadResult loadResult =
                        Ant::Serialization::SceneSerializer::LoadWorld(
                            text,
                            world,
                            registry,
                            request.m_Data.m_SourceFile.string());
                    if (loadResult.m_Diagnostics.HasErrors())
                    {
                        return Ant::Asset::AssetImportResult{
                            .m_ErrorMessage = "failed to load scene document",
                        };
                    }

                    auto document = Ant::MakeShared<Ant::Serialization::SceneDocument>();
                    std::uint64_t nextObjectId = 1;
                    world.ForEachActor(
                        [&](const Ant::Scene::Actor& actor)
                        {
                            Ant::Serialization::SceneActorRecord actorRecord;
                            actorRecord.m_Id = Ant::Serialization::SceneObjectId(nextObjectId++);
                            actorRecord.m_TypeName = "Actor";
                            actorRecord.m_Label = actor.GetDebugLabel();
                            actor.ForEachComponent(
                                [&](const Ant::Scene::ActorComponent& component)
                                {
                                    actorRecord.m_Components.push_back(Ant::Serialization::SceneComponentRecord{
                                        .m_Id = Ant::Serialization::SceneObjectId(nextObjectId++),
                                        .m_TypeName = Ant::Scene::GetComponentReflectionTypeName(component),
                                    });
                                });
                            document->m_Actors.push_back(std::move(actorRecord));
                        });

                    Ant::Asset::LoadedAsset loaded;
                    loaded.m_Data = request.m_Data;
                    loaded.m_Type = Ant::Asset::AssetType::Scene;
                    loaded.m_SceneDocument = std::move(document);
                    return Ant::Asset::AssetImportResult{
                        .m_bSuccess = true,
                        .m_LoadedAsset = std::move(loaded),
                    };
                });
            return importer;
        }

        std::string BuildSceneDiagnosticsMessage(
            const Ant::Serialization::SerializationDiagnostics& diagnostics)
        {
            const std::vector<Ant::Serialization::SerializationDiagnostic>& records =
                diagnostics.GetRecords();
            if (!records.empty() && !records.front().m_Message.empty())
            {
                return records.front().m_Message;
            }
            return "failed to load scene document";
        }

        bool ReadTextFile(
            const std::filesystem::path& path,
            std::string& outText,
            std::string& outError)
        {
            std::ifstream input(path, std::ios::binary);
            if (!input)
            {
                outError = "failed to open scene document";
                return false;
            }

            outText = std::string{
                std::istreambuf_iterator<char>(input),
                std::istreambuf_iterator<char>() };
            return true;
        }

        bool RegisterSceneTypes(
            Ant::Reflection::TypeRegistry& registry,
            std::string& outError)
        {
            Ant::Reflection::RegistrationResult registration =
                Ant::Scene::RegisterSceneReflection(registry);
            if (!registration.m_bSuccess)
            {
                outError = "failed to register scene reflection: " + registration.m_Message;
                return false;
            }
            return true;
        }

        std::vector<Ant::Scene::ActorHandle> CollectActorHandles(const Ant::Scene::World& world)
        {
            std::vector<Ant::Scene::ActorHandle> handles;
            world.ForEachActor(
                [&handles](const Ant::Scene::Actor& actor)
                {
                    handles.push_back(actor.GetHandle());
                });
            return handles;
        }

        void ClearWorld(Ant::Scene::World& world)
        {
            const std::vector<Ant::Scene::ActorHandle> handles = CollectActorHandles(world);
            for (const Ant::Scene::ActorHandle handle : handles)
            {
                world.DestroyActor(handle);
            }
            world.ProcessPendingDestroy();
        }

        bool LoadComponentAssetReference(
            Ant::Asset::AssetManager& assetManager,
            const Ant::Asset::AssetReference& reference,
            Ant::Asset::AssetType expectedType,
            Ant::Asset::AssetHandle& outHandle,
            std::string& outError)
        {
            if (!reference.IsValid())
            {
                return true;
            }

            Ant::Asset::AssetLoadResult loadResult = assetManager.Load(reference);
            if (!loadResult.IsValid())
            {
                outError = "failed to load scene dependency " +
                    reference.ToSerializedString() + ": " +
                    loadResult.GetErrorMessage();
                return false;
            }

            switch (expectedType)
            {
            case Ant::Asset::AssetType::StaticMesh:
                if (assetManager.ResolveStaticMesh(loadResult.m_Handle) == nullptr)
                {
                    outError = "scene dependency resolved to the wrong asset type: " +
                        reference.ToSerializedString();
                    return false;
                }
                break;
            case Ant::Asset::AssetType::Material:
                if (assetManager.ResolveMaterial(loadResult.m_Handle) == nullptr)
                {
                    outError = "scene dependency resolved to the wrong asset type: " +
                        reference.ToSerializedString();
                    return false;
                }
                break;
            default:
                break;
            }

            outHandle = loadResult.m_Handle;
            return true;
        }

        bool ResolveLoadedSceneHandles(
            Ant::Scene::World& world,
            Ant::Asset::AssetManager& assetManager,
            std::string& outError)
        {
            const std::vector<Ant::Scene::ActorHandle> handles = CollectActorHandles(world);
            for (const Ant::Scene::ActorHandle actorHandle : handles)
            {
                Ant::Scene::Actor* actor = world.ResolveActor(actorHandle);
                if (actor == nullptr)
                {
                    continue;
                }

                bool bSuccess = true;
                actor->ForEachComponent(
                    [&](Ant::Scene::ActorComponent& component)
                    {
                        if (!bSuccess)
                        {
                            return;
                        }

                        auto* staticMesh =
                            dynamic_cast<Ant::Scene::StaticMeshComponent*>(&component);
                        if (staticMesh == nullptr)
                        {
                            return;
                        }

                        Ant::Asset::AssetHandle meshHandle;
                        if (!LoadComponentAssetReference(
                                assetManager,
                                staticMesh->GetStaticMeshReference(),
                                Ant::Asset::AssetType::StaticMesh,
                                meshHandle,
                                outError))
                        {
                            bSuccess = false;
                            return;
                        }
                        if (meshHandle.IsValid())
                        {
                            staticMesh->SetLoadedStaticMeshHandle(meshHandle);
                        }

                        Ant::Asset::AssetHandle materialHandle;
                        if (!LoadComponentAssetReference(
                                assetManager,
                                staticMesh->GetMaterialReference(),
                                Ant::Asset::AssetType::Material,
                                materialHandle,
                                outError))
                        {
                            bSuccess = false;
                            return;
                        }
                        if (materialHandle.IsValid())
                        {
                            staticMesh->SetLoadedMaterialHandle(materialHandle);
                        }
                    });
                if (!bSuccess)
                {
                    return false;
                }
            }
            return true;
        }
    }

    EditorContext::EditorContext()
        : m_LogBuffer(Ant::MakeShared<EditorLogBuffer>())
        , m_AssetImporter(CreateEditorAssetImporter())
        , m_AssetManager(m_AssetRegistry, m_AssetImporter)
    {
        m_AssetBrowserModel.SetRegistry(&m_AssetRegistry);
        m_AssetBrowserModel.SetAssetManager(&m_AssetManager);
    }

    EditorContext::~EditorContext() = default;

    Ant::Scene::World& EditorContext::GetWorld() noexcept
    {
        return m_World;
    }

    const Ant::Scene::World& EditorContext::GetWorld() const noexcept
    {
        return m_World;
    }

    EditorSelection& EditorContext::GetSelection() noexcept
    {
        return m_Selection;
    }

    const EditorSelection& EditorContext::GetSelection() const noexcept
    {
        return m_Selection;
    }

    EditorAssetBrowserModel& EditorContext::GetAssetBrowserModel() noexcept
    {
        return m_AssetBrowserModel;
    }

    const EditorAssetBrowserModel& EditorContext::GetAssetBrowserModel() const noexcept
    {
        return m_AssetBrowserModel;
    }

    EditorLogBuffer& EditorContext::GetLogBuffer() noexcept
    {
        return *m_LogBuffer;
    }

    const EditorLogBuffer& EditorContext::GetLogBuffer() const noexcept
    {
        return *m_LogBuffer;
    }

    Ant::SharedPtr<EditorLogBuffer> EditorContext::GetLogBufferSink() noexcept
    {
        return m_LogBuffer;
    }

    EditorDiagnosticsModel& EditorContext::GetDiagnosticsModel() noexcept
    {
        return m_DiagnosticsModel;
    }

    const EditorDiagnosticsModel& EditorContext::GetDiagnosticsModel() const noexcept
    {
        return m_DiagnosticsModel;
    }

    EditorProjectOpenResult EditorContext::OpenProject(const std::filesystem::path& projectFile)
    {
        Ant::Project::ProjectContextOpenResult projectResult =
            Ant::Project::ProjectContext::Open(projectFile);
        if (!projectResult.IsValid())
        {
            return EditorProjectOpenResult{ .m_ErrorMessage = projectResult.GetErrorMessage() };
        }

        Ant::Project::ProjectContext candidateContext = std::move(projectResult.m_Context);
        Ant::Asset::AssetImporter candidateImporter = CreateEditorAssetImporter();
        Ant::Asset::AssetRegistry candidateRegistry;
        const Ant::Asset::AssetRegistryScanResult scanResult =
            candidateRegistry.ScanContentRoots(candidateContext);
        if (!scanResult.m_bPublished)
        {
            const std::string diagnosticMessage = scanResult.m_Diagnostics.empty()
                ? "unknown fatal scan error"
                : scanResult.m_Diagnostics.front().m_Message;
            return EditorProjectOpenResult{
                .m_ErrorMessage = "asset registry initialization failed: " + diagnosticMessage,
                .m_Diagnostics = scanResult.m_Diagnostics,
            };
        }

        m_ProjectContext = std::move(candidateContext);
        m_AssetImporter = std::move(candidateImporter);
        m_AssetRegistry = std::move(candidateRegistry);
        m_AssetManager.Reset(m_AssetRegistry, m_AssetImporter);
        m_AssetBrowserModel.SetRegistry(&m_AssetRegistry);
        m_AssetBrowserModel.SetAssetManager(&m_AssetManager);
        m_AssetBrowserModel.RefreshFromRegistry();
        return EditorProjectOpenResult{
            .m_bSuccess = true,
            .m_Diagnostics = scanResult.m_Diagnostics,
        };
    }

    EditorProjectOpenResult EditorContext::RescanProject()
    {
        if (m_ProjectContext.GetProjectFile().empty())
        {
            return EditorProjectOpenResult{ .m_ErrorMessage = "no project is open" };
        }

        const Ant::Asset::AssetRegistryScanResult scanResult =
            m_AssetRegistry.ScanContentRoots(m_ProjectContext);
        if (!scanResult.m_bPublished)
        {
            const std::string diagnosticMessage = scanResult.m_Diagnostics.empty()
                ? "unknown fatal scan error"
                : scanResult.m_Diagnostics.front().m_Message;
            return EditorProjectOpenResult{
                .m_ErrorMessage = "asset registry initialization failed: " + diagnosticMessage,
                .m_Diagnostics = scanResult.m_Diagnostics,
            };
        }

        m_AssetManager.Reset(m_AssetRegistry, m_AssetImporter);
        m_AssetBrowserModel.SetRegistry(&m_AssetRegistry);
        m_AssetBrowserModel.SetAssetManager(&m_AssetManager);
        m_AssetBrowserModel.RefreshFromRegistry();
        return EditorProjectOpenResult{
            .m_bSuccess = true,
            .m_Diagnostics = scanResult.m_Diagnostics,
        };
    }

    EditorAssetLoadResult EditorContext::LoadSceneAsset(const EditorAssetEntry& entry)
    {
        if (entry.m_Type != Ant::Asset::AssetType::Scene)
        {
            return EditorAssetLoadResult{ .m_ErrorMessage = "asset is not a scene" };
        }

        EditorAssetLoadResult loadResult = m_AssetBrowserModel.LoadAsset(entry);
        if (!loadResult.m_bSuccess)
        {
            return loadResult;
        }

        std::string sceneText;
        std::string errorMessage;
        if (!ReadTextFile(entry.m_Data.m_SourceFile, sceneText, errorMessage))
        {
            return EditorAssetLoadResult{ .m_ErrorMessage = std::move(errorMessage) };
        }

        Ant::Reflection::TypeRegistry registry;
        if (!RegisterSceneTypes(registry, errorMessage))
        {
            return EditorAssetLoadResult{ .m_ErrorMessage = std::move(errorMessage) };
        }

        Ant::Scene::World validationWorld;
        Ant::Serialization::SceneLoadResult validationLoad =
            Ant::Serialization::SceneSerializer::LoadWorld(
                sceneText,
                validationWorld,
                registry,
                entry.m_Data.m_SourceFile.string());
        if (validationLoad.m_Diagnostics.HasErrors())
        {
            return EditorAssetLoadResult{
                .m_ErrorMessage = BuildSceneDiagnosticsMessage(validationLoad.m_Diagnostics),
            };
        }
        if (!ResolveLoadedSceneHandles(validationWorld, m_AssetManager, errorMessage))
        {
            return EditorAssetLoadResult{ .m_ErrorMessage = std::move(errorMessage) };
        }

        ClearWorld(m_World);
        m_Selection.Clear();

        Ant::Serialization::SceneLoadResult sceneLoad =
            Ant::Serialization::SceneSerializer::LoadWorld(
                sceneText,
                m_World,
                registry,
                entry.m_Data.m_SourceFile.string());
        if (sceneLoad.m_Diagnostics.HasErrors())
        {
            return EditorAssetLoadResult{
                .m_ErrorMessage = BuildSceneDiagnosticsMessage(sceneLoad.m_Diagnostics),
            };
        }
        if (!ResolveLoadedSceneHandles(m_World, m_AssetManager, errorMessage))
        {
            return EditorAssetLoadResult{ .m_ErrorMessage = std::move(errorMessage) };
        }

        const std::vector<Ant::Scene::ActorHandle> loadedActors =
            CollectActorHandles(m_World);
        if (!loadedActors.empty())
        {
            m_Selection.SetSelectedActor(loadedActors.front());
        }

        m_AssetBrowserModel.RefreshFromRegistry();
        return loadResult;
    }

    const Ant::Project::ProjectContext& EditorContext::GetProjectContext() const noexcept
    {
        return m_ProjectContext;
    }

    const Ant::Asset::AssetRegistry& EditorContext::GetAssetRegistry() const noexcept
    {
        return m_AssetRegistry;
    }

    Ant::Asset::AssetRegistry& EditorContext::GetAssetRegistry() noexcept
    {
        return m_AssetRegistry;
    }

    Ant::Asset::AssetManager& EditorContext::GetAssetManager() noexcept
    {
        return m_AssetManager;
    }

    const Ant::Asset::AssetManager& EditorContext::GetAssetManager() const noexcept
    {
        return m_AssetManager;
    }
}
