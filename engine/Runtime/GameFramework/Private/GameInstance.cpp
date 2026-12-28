#include "GameInstance.h"
#include "GameplayData.h"

#include "Actor.h"
#include "MaterialAsset.h"
#include "PrefabDocument.h"
#include "SceneAssetServices.h"
#include "ScriptComponent.h"
#include "ScriptReflection.h"
#include "StaticMeshComponent.h"
#include "TextureAsset.h"

#include <algorithm>
#include <cstdint>
#include <stdexcept>
#include <utility>

namespace Ant::Game
{
    using namespace Ant::Asset;
    using namespace Ant::Serialization;

    namespace
    {
        void RequireRegistration(const Ant::Reflection::RegistrationResult& result)
        {
            if (!result.m_bSuccess)
            {
                throw std::runtime_error("could not register runtime scene types: " + result.m_Message);
            }
        }

        void RequireSceneOperation(const SceneOperationFailure& failure)
        {
            std::string message = "runtime startup scene failed";
            for (const auto& diagnostic : failure.m_Diagnostics.GetRecords())
            {
                if (diagnostic.m_Severity == SerializationDiagnosticSeverity::Error)
                {
                    message += ": " + diagnostic.m_FieldPath + " " + diagnostic.m_Message;
                    break;
                }
            }
            throw std::runtime_error(message);
        }

        AssetRegistry LoadRegistry(const std::filesystem::path& root, const RuntimeManifest& manifest)
        {
            std::map<AssetId, const RuntimeAssetEntry*> byId;
            for (const auto& entry : manifest.m_Assets)
            {
                byId.emplace(entry.m_Id, &entry);
            }

            std::vector<AssetData> data;
            data.reserve(manifest.m_Assets.size());
            for (const auto& entry : manifest.m_Assets)
            {
                AssetData asset{
                    .m_Id = entry.m_Id,
                    .m_Path = entry.m_LogicalPath,
                    .m_Type = entry.m_Type,
                    .m_SourceFile = root / entry.m_File.m_Path,
                    .m_DisplayName = std::filesystem::path(entry.m_LogicalPath.GetRelativePath()).stem().string(),
                    .m_bPackageEntry = true,
                };
                for (const auto& dependency : entry.m_Dependencies)
                {
                    const auto& target = *byId.at(dependency);
                    asset.m_Dependencies.push_back(AssetReference::FromIdAndPath(
                        target.m_Id, target.m_LogicalPath, target.m_Type));
                }
                data.push_back(std::move(asset));
            }

            auto registry = AssetRegistry::FromRuntimeEntries(std::move(data));
            if (!registry)
            {
                throw std::runtime_error(registry.GetError());
            }
            return std::move(registry.GetValue());
        }

        AssetImporter CreateLoader(SceneValidationServices services)
        {
            auto loader = CreateRuntimeAssetImporter(services);
            Ant::Script::RegisterScriptProgramLoader(loader);
            return loader;
        }
    }

    RuntimeSceneServices::RuntimeSceneServices()
    {
        RequireRegistration(Ant::Script::RegisterRuntimeReflection(m_Registry));
        RequireRegistration(m_Registry.Freeze());
        RequireRegistration(m_Catalog.Freeze(m_Registry));
    }

    SceneValidationServices RuntimeSceneServices::Get() const noexcept
    {
        return { &m_Registry, &m_Catalog };
    }

    GameInstance::GameInstance(const std::filesystem::path& root, const RuntimeManifest& manifest, bool validateAll,
                               unsigned assetWorkers, std::optional<float> skinGICell)
        : m_Registry(LoadRegistry(root, manifest))
        , m_Stream(root, manifest, m_Registry, CreateLoader(m_Services.Get()), assetWorkers, skinGICell)
        , m_Assets(m_Registry, m_Stream)
        , m_Scenes(manifest.m_DeferredScenes.begin(), manifest.m_DeferredScenes.end())
    {
        const auto regions = std::ranges::find(manifest.m_Files, "Game/regions.json", &RuntimeFile::m_Path);
        if (regions != manifest.m_Files.end()) LoadRegionLayout(ReadPackageFile(root, *regions));
        m_Scenes.insert(manifest.m_StartupScene);
        const auto gameplay = std::ranges::find(manifest.m_Files, GameplayConfigPath, &RuntimeFile::m_Path);
        if (gameplay != manifest.m_Files.end())
        {
            m_VerifiedGameplay = Ant::MakeUnique<Private::GameplayConfiguration>(
                Private::ReadVerifiedGameplayConfig(ReadPackageFile(root, *gameplay)));
            for (auto id : m_Scenes)
                if (!m_VerifiedGameplay->m_Scenes.contains(id.ToString()))
                    throw std::runtime_error("missing gameplay configuration for declared scene " + id.ToString());
        }
        const auto services = m_Services.Get();
        m_World.SetTypeRegistry(services.m_TypeRegistry);
        if (!m_World.SetActorTypeCatalog(services.m_ActorTypeCatalog))
            throw std::runtime_error("could not set the runtime world actor catalog");
        m_ActiveTicket = m_Stream.Request(manifest.m_StartupScene, StreamPriority::Interactive);
        std::string error;
        if (m_Stream.Wait(m_ActiveTicket, error) != StreamRequestState::Ready)
            throw std::runtime_error(error);
        InstallScene(m_ActiveTicket, manifest.m_StartupScene);
        if (validateAll)
        {
            for (const auto id : manifest.m_DeferredScenes)
            {
                if (m_Regions.contains(id)) continue;
                const auto ticket = m_Stream.Request(id);
                const auto state = m_Stream.Wait(ticket, error);
                if (state == StreamRequestState::Ready && m_VerifiedGameplay)
                {
                    const auto& data = *m_Registry.FindById(id);
                    auto native = m_Stream.Import(data);
                    if (!native.IsValid()) throw std::runtime_error(native.m_ErrorMessage);
                    ValidateGameplayReferences(id, *native.m_LoadedAsset.m_SceneDocument);
                }
                m_Stream.Release(ticket);
                if (state != StreamRequestState::Ready) throw std::runtime_error(error);
            }
            for (auto& [id, region] : m_Regions)
            {
                region.m_Ticket = m_Stream.Request(id);
                if (m_Stream.Wait(region.m_Ticket, error) != StreamRequestState::Ready)
                    throw std::runtime_error(error);
                InstallRegion(id, region);
            }
            for (auto& [id, region] : m_Regions) UnloadRegion(region);
            for (const auto& file : manifest.m_Files) (void)ReadPackageFile(root, file);
        }
    }

    GameInstance::~GameInstance() noexcept
    {
        if (m_bPlaying)
        {
            try
            {
                (void)EndPlay();
            }
            catch (...)
            {
                // World teardown catches and records remaining callback failures.
            }
        }
    }

    void GameInstance::ValidateGameplayReferences(AssetId id, const SceneDocument& scene) const
    {
        if (!m_VerifiedGameplay) return;
        const auto& definition = m_VerifiedGameplay->m_Scenes.at(id.ToString());
        std::map<Ant::Scene::SceneObjectId,const SceneActorRecord*> actors;
        for (const auto& actor : scene.m_Actors) actors.emplace(actor.m_Id,&actor);
        const auto rooted = [&](Ant::Scene::SceneObjectId target) -> const SceneActorRecord& {
            const auto found = actors.find(target);
            if (found == actors.end() || !found->second->m_RootComponentId.IsValid())
                throw std::runtime_error("gameplay references missing or rootless actor " + target.ToString() +
                    " in scene " + id.ToString());
            return *found->second;
        };
        (void)rooted(definition.m_Player);
        const auto& camera = rooted(definition.m_Camera);
        if (!std::ranges::any_of(camera.m_Components, [](const auto& component) { return component.m_TypeName == "CameraComponent"; }))
            throw std::runtime_error("gameplay camera actor has no camera component " + definition.m_Camera.ToString());
        if (definition.UseSidecar(scene.m_LegacyGameplayBindingDigest, id.ToString()))
        {
            definition.CheckConflicts(scene);
            for (const auto& collider : definition.m_Colliders) (void)rooted(collider.m_Actor);
            for (const auto& component : definition.m_Components) (void)rooted(component.m_Actor);
        }
    }

    void GameInstance::InstallScene(StreamRequestId ticket, AssetId sceneId)
    {
        std::map<AssetId, AssetHandle> handles;
        bool published = false;
        bool lifecycleWarning = false;
        try
        {
            for (const auto id : m_Stream.Assets(ticket))
            {
                const auto& entry = *m_Registry.FindById(id);
                const auto pos = handles.emplace(id, AssetHandle{}).first;
                auto loaded = m_Assets.Load(AssetReference::FromIdAndPath(id, entry.m_Path, entry.m_Type));
                if (!loaded.IsValid()) throw std::runtime_error(loaded.GetErrorMessage());
                pos->second = loaded.m_Handle;
            }
            const auto services = m_Services.Get();
            const auto document = m_Assets.ResolveSceneDocument(handles.at(sceneId));
            if (!document) throw std::runtime_error("missing decoded scene " + sceneId.ToString());
            ValidateGameplayReferences(sceneId, *document);
            auto legacyBindingDigest = document->m_LegacyGameplayBindingDigest;
            auto validated = ValidateSceneDocument(SceneDocument(*document), services);
            if (!validated) RequireSceneOperation(validated.GetError());
            auto staging = InstantiateSceneDocument(std::move(validated.GetValue()), services);
            if (!staging) RequireSceneOperation(staging.GetError());
            auto checked = ValidateResolvedStagingScene(staging.GetValue(), services);
            if (!checked) RequireSceneOperation(checked.GetError());

            const bool playing = m_bPlaying;
            if (playing)
            {
                DeactivateGameplayScene();
                m_World.EndPlay();
            }
            try
            {
                auto prepared = PrepareSceneReplacement(std::move(staging.GetValue()), m_World);
                if (!prepared) RequireSceneOperation(prepared.GetError());
                const auto committed = m_World.CommitPreparedReplacement(std::move(prepared.GetValue()));
                if (!committed.m_bPublished)
                    throw std::runtime_error(std::string("runtime world publication failed: ") + committed.m_ErrorMessage.c_str());
                published = true;
                lifecycleWarning = !committed.m_LifecycleDiagnostics.GetWarnings().empty() ||
                    committed.m_LifecycleDiagnostics.GetDroppedWarningCount() != 0;
            }
            catch (...)
            {
                if (playing)
                {
                    (void)ActivateGameplayScene(m_ActiveScene.ToString());
                    m_World.BeginPlay();
                }
                throw;
            }
            if (m_ActiveScene.IsPersistent())
                for (auto& [id, region] : m_Regions) UnloadRegion(region);
            m_ActiveScene = sceneId;
            m_ActiveLegacyBindingDigest.swap(legacyBindingDigest);
            m_Handles.swap(handles);
            m_Scripts.clear();
            BindComponents();
            if (lifecycleWarning) throw std::runtime_error("gameplay world replacement reported a lifecycle diagnostic");
            if (playing)
            {
                const auto activated = ActivateGameplayScene(sceneId.ToString());
                if (!activated) throw std::runtime_error(std::string(activated.GetError()));
                m_World.BeginPlay();
            }
            m_Stream.Published(ticket);
        }
        catch (...)
        {
            // Prior to publication this rolls back new acquisitions. Afterwards it retires the old closure.
            for (auto [id, handle] : handles)
                if (handle.IsValid()) (void)m_Assets.Release(handle);
            if (published && m_bPlaying)
            {
                DeactivateGameplayScene();
                m_World.EndPlay();
                m_bPlaying = false;
            }
            throw;
        }
        for (auto [id, handle] : handles) (void)m_Assets.Release(handle);
    }

    Ant::Status GameInstance::PrefetchScene(AssetId id)
    {
        if (!m_Scenes.contains(id)) return Ant::Status::Failure("prefetch requires a declared scene root");
        if (id == m_ActiveScene || (m_PrefetchTicket && id == m_PrefetchScene)) return Ant::Status::Success();
        try
        {
            const auto ticket = m_Stream.Request(id, StreamPriority::Prefetch);
            CancelPrefetch();
            m_PrefetchTicket = ticket;
            m_PrefetchScene = id;
            return Ant::Status::Success();
        }
        catch (const std::exception& e) { return Ant::Status::Failure(e.what()); }
    }

    void GameInstance::CancelPrefetch() noexcept
    {
        m_Stream.Release(std::exchange(m_PrefetchTicket, 0));
    }

    Ant::Status GameInstance::RequestScene(AssetId id)
    {
        if (!m_Scenes.contains(id)) return Ant::Status::Failure("scene is absent from the package roots");
        if (m_PendingTicket && id == m_PendingScene) return Ant::Status::Success();
        try
        {
            const auto ticket = id == m_ActiveScene ? 0 : m_Stream.Request(id, StreamPriority::Interactive);
            m_Stream.Release(m_PendingTicket);
            CancelPrefetch();
            m_PendingTicket = ticket;
            m_PendingScene = id;
            return Ant::Status::Success();
        }
        catch (const std::exception& e) { return Ant::Status::Failure(e.what()); }
    }

    Ant::Status GameInstance::PumpStreaming()
    {
        if (!m_PendingTicket) return Ant::Status::Success();
        std::string error;
        const auto state = m_Stream.State(m_PendingTicket, error);
        if (state == StreamRequestState::Pending) return Ant::Status::Success();
        const auto ticket = std::exchange(m_PendingTicket, 0);
        if (state == StreamRequestState::Ready)
        {
            try
            {
                InstallScene(ticket, m_PendingScene);
                m_Stream.Release(std::exchange(m_ActiveTicket, ticket));
                return Ant::Status::Success();
            }
            catch (const std::exception& e) { error = e.what(); }
        }
        m_Stream.Release(ticket);
        return Ant::Status::Failure(error.empty() ? "scene request canceled" : error);
    }

    AssetHandle GameInstance::FindAsset(const AssetReference& reference, AssetType type,
        const std::map<AssetId, AssetHandle>& handles) const
    {
        if (!reference.IsValid())
        {
            return {};
        }
        return handles.at(ResolveAssetReference(m_Registry, reference, type).m_Id);
    }

}
