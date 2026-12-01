#include "EditorContext.h"

#include "Actor.h"
#include "ActorComponent.h"
#include "SceneAssetServices.h"
#include "ScriptReflection.h"
#include "StaticMeshComponent.h"
#include "TypeRegistry.h"
#include "World.h"

#include <stdexcept>
#include <vector>
#include <utility>

namespace Ant::Editor
{
    namespace
    {
        Ant::Reflection::TypeRegistry CreateEditorTypeRegistry()
        {
            Ant::Reflection::TypeRegistry registry;
            Ant::Reflection::RegistrationResult registration =
                Ant::Script::RegisterRuntimeReflection(registry);
            if (registration.m_bSuccess)
            {
                registration = registry.Freeze();
            }
            if (!registration.m_bSuccess)
            {
                throw std::runtime_error(
                    "failed to compose editor reflection registry: " + registration.m_Message);
            }
            return registry;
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


        void InvalidateLoadedSceneHandles(Ant::Scene::World& world)
        {
            const std::vector<Ant::Scene::ActorHandle> handles = CollectActorHandles(world);
            for (const Ant::Scene::ActorHandle actorHandle : handles)
            {
                Ant::Scene::Actor* actor = world.ResolveActor(actorHandle);
                if (actor == nullptr)
                {
                    continue;
                }

                actor->ForEachComponent(
                    [&](Ant::Scene::ActorComponent& component)
                    {
                        auto* staticMesh =
                            dynamic_cast<Ant::Scene::StaticMeshComponent*>(&component);
                        if (staticMesh == nullptr)
                        {
                            return;
                        }

                        const Ant::Asset::AssetHandle meshHandle =
                            staticMesh->GetLoadedStaticMeshHandle();
                        if (meshHandle.IsValid())
                        {
                            staticMesh->SetLoadedStaticMeshHandle({});
                        }

                        const Ant::Asset::AssetHandle materialHandle =
                            staticMesh->GetLoadedMaterialHandle();
                        if (materialHandle.IsValid())
                        {
                            staticMesh->SetLoadedMaterialHandle({});
                        }
                    });
            }
        }

    }

    EditorContext::EditorContext()
        : m_TypeRegistry(CreateEditorTypeRegistry())
        , m_LogBuffer(Ant::MakeShared<EditorLogBuffer>())
        , m_Document(*this)
    {
        const Ant::Reflection::RegistrationResult catalogFreeze =
            m_ActorTypeCatalog.Freeze(m_TypeRegistry);
        if (!catalogFreeze.m_bSuccess)
        {
            throw std::runtime_error(
                "failed to compose editor actor type catalog: " + catalogFreeze.m_Message);
        }
        m_World.SetTypeRegistry(&m_TypeRegistry);
        if (m_World.GetTypeRegistry() != &m_TypeRegistry
            || !m_World.SetActorTypeCatalog(&m_ActorTypeCatalog))
        {
            throw std::runtime_error("failed to bind editor authoring services");
        }
        const Ant::Serialization::SceneValidationServices services{ &m_TypeRegistry, &m_ActorTypeCatalog };
        const auto registered = Ant::Serialization::RegisterSceneDependencyExtractor(m_AssetRegistry, services);
        if (!registered.IsRegistered())
        {
            throw std::runtime_error(registered.m_Message);
        }
        m_AssetImporter = Ant::Serialization::CreateRuntimeAssetImporter(services);
        const auto registeredMaterial = Ant::Serialization::RegisterMaterialDependencyExtractor(m_AssetRegistry);
        if (!registeredMaterial.IsRegistered())
        {
            throw std::runtime_error(registeredMaterial.m_Message);
        }
        m_AssetManager = Ant::MakeUnique<Ant::Asset::AssetManager>(
            m_AssetRegistry,
            m_AssetImporter);
        m_AssetBrowserModel.SetRegistry(&m_AssetRegistry);
        m_AssetBrowserModel.SetAssetManager(m_AssetManager.Get());
    }

    EditorContext::~EditorContext()
    {
        m_Document.ResetForProject();
        ReleaseWorldAssetAcquisitions();
    }

    Ant::Scene::World& EditorContext::GetWorld() noexcept
    {
        return m_World;
    }

    const Ant::Scene::World& EditorContext::GetWorld() const noexcept
    {
        return m_World;
    }

    const Ant::Reflection::TypeRegistry& EditorContext::GetTypeRegistry() const noexcept
    {
        return m_TypeRegistry;
    }

    const Ant::Scene::ActorTypeCatalog& EditorContext::GetActorTypeCatalog() const noexcept
    {
        return m_ActorTypeCatalog;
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

    void EditorContext::AdoptWorldAssetAcquisitions(
        std::vector<Ant::Asset::AssetHandle> acquisitions)
    {
        try
        {
            m_WorldAssetAcquisitions.reserve(
                m_WorldAssetAcquisitions.size() + acquisitions.size());
        }
        catch (...)
        {
            for (auto acquisition = acquisitions.rbegin();
                 acquisition != acquisitions.rend();
                 ++acquisition)
            {
                const bool bReleased = m_AssetManager->Release(*acquisition);
                (void)bReleased;
            }
            throw;
        }
        m_WorldAssetAcquisitions.insert(
            m_WorldAssetAcquisitions.end(),
            acquisitions.begin(),
            acquisitions.end());
    }

    void EditorContext::ReleaseWorldAssetAcquisitions() noexcept
    {
        for (auto acquisition = m_WorldAssetAcquisitions.rbegin();
             acquisition != m_WorldAssetAcquisitions.rend();
             ++acquisition)
        {
            const bool bReleased = m_AssetManager->Release(*acquisition);
            (void)bReleased;
        }
        m_WorldAssetAcquisitions.clear();
    }

    EditorProjectOpenResult EditorContext::OpenProject(const std::filesystem::path& projectFile, bool discard)
    {
        if (m_Document.IsTransactionActive())
            return EditorProjectOpenResult{ .m_ErrorMessage = "finish the active document transaction first" };
        if (!discard && m_Document.IsDirty())
        {
            return EditorProjectOpenResult{ .m_ErrorMessage = "the current scene has unsaved changes" };
        }
        Ant::Project::ProjectContextOpenResult projectResult =
            Ant::Project::ProjectContext::Open(projectFile);
        if (!projectResult.IsValid())
        {
            return EditorProjectOpenResult{ .m_ErrorMessage = projectResult.GetErrorMessage() };
        }

        Ant::Project::ProjectContext candidateContext = std::move(projectResult.m_Context);
        Ant::Asset::AssetImporter candidateImporter =
            Ant::Serialization::CreateRuntimeAssetImporter({ &m_TypeRegistry, &m_ActorTypeCatalog });
        Ant::Asset::AssetRegistry candidateRegistry;
        const auto registered = Ant::Serialization::RegisterSceneDependencyExtractor(
            candidateRegistry, { &m_TypeRegistry, &m_ActorTypeCatalog });
        if (!registered.IsRegistered())
        {
            return EditorProjectOpenResult{ .m_ErrorMessage = registered.m_Message };
        }
        const auto registeredMaterial = Ant::Serialization::RegisterMaterialDependencyExtractor(candidateRegistry);
        if (!registeredMaterial.IsRegistered())
        {
            return EditorProjectOpenResult{ .m_ErrorMessage = registeredMaterial.m_Message };
        }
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

        m_Document.ResetForProject();
        ReleaseWorldAssetAcquisitions();
        InvalidateLoadedSceneHandles(m_World);
        m_AssetBrowserModel.SetAssetManager(nullptr);
        ClearWorld(m_World);
        m_Selection.Clear();

        m_ProjectContext = std::move(candidateContext);
        m_AssetImporter = std::move(candidateImporter);
        m_AssetRegistry = std::move(candidateRegistry);
        m_AssetManager->Reset(m_AssetRegistry, m_AssetImporter);
        m_AssetBrowserModel.SetRegistry(&m_AssetRegistry);
        m_AssetBrowserModel.SetAssetManager(m_AssetManager.Get());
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

        std::vector<Ant::Asset::AssetContentRoot> roots;
        for (const auto& root : m_ProjectContext.GetContentRoots())
            roots.push_back({root.m_Name, root.m_Path});
        auto candidate = m_AssetRegistry.PrepareContentRoots(m_ProjectContext.GetProjectName(), std::move(roots));
        if (!candidate)
        {
            const auto& diagnostics = candidate.GetError().m_Diagnostics;
            return EditorProjectOpenResult{
                .m_ErrorMessage = diagnostics.empty() ? "asset registry scan failed" : diagnostics.front().m_Message,
                .m_Diagnostics = diagnostics,
            };
        }
        auto diagnostics = candidate.GetValue().GetDiagnostics();
        auto rebind = m_AssetManager->PrepareCompatibleRebind(candidate.GetValue());
        if (!rebind) return EditorProjectOpenResult{ .m_ErrorMessage = rebind.GetError().m_Message };
        auto permit = m_AssetManager->AcquirePreparedRebindCommitPermit(
            m_AssetRegistry, std::move(candidate.GetValue()), std::move(rebind.GetValue()));
        if (!permit.IsValid()) return EditorProjectOpenResult{ .m_ErrorMessage = "project assets changed during rescan" };
        permit.m_Permit.PublishWithoutLedgerReplacementAtCommitHook();
        permit.m_Permit.CompleteAfterActivation();
        m_AssetManager->DrainDeferredRetiredReleases();
        m_AssetBrowserModel.RefreshFromRegistry();
        return EditorProjectOpenResult{ .m_bSuccess = true, .m_Diagnostics = std::move(diagnostics) };
    }

    EditorAssetLoadResult EditorContext::LoadSceneAsset(const EditorAssetEntry& entry, bool discard)
    {
        if (entry.m_Type != Ant::Asset::AssetType::Scene)
        {
            return EditorAssetLoadResult{ .m_ErrorMessage = "asset is not a scene" };
        }
        const auto path = entry.m_Data.m_Path;
        const auto status = m_Document.Open(entry.m_Data.m_SourceFile, discard);
        if (!status)
        {
            return EditorAssetLoadResult{ .m_ErrorMessage = status.GetError() };
        }
        return EditorAssetLoadResult{
            .m_bSuccess = true,
            .m_Handle = m_AssetManager->FindLoadedHandle(path),
            .m_Type = Ant::Asset::AssetType::Scene,
        };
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
        return *m_AssetManager;
    }

    const Ant::Asset::AssetManager& EditorContext::GetAssetManager() const noexcept
    {
        return *m_AssetManager;
    }
}
