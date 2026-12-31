#include "EditorContext.h"
#include "SceneTransformPreview.h"
#include "EditorVirtualPreview.h"
#include "EditorSurfaceIndex.h"
#include "EditorManagedTypes.h"
#include "EditorAssetViewer.h"
#include "EditorProjectBrowser.h"
#include "EditorProjectLoad.h"
#include "EditorSceneImports.h"

#include "Actor.h"
#include "ActorComponent.h"
#include "CameraComponent.h"
#include "DirectionalLightComponent.h"
#include "PointLightComponent.h"
#include "GameBuild.h"
#include "GameInstance.h"
#include "GameplaySession.h"
#include "Logging/Log.h"
#include "ManagedScriptBackend.h"
#include "EditorGameplaySetup.h"
#include "SceneSimulation.h"
#include "RigidBodyComponent.h"
#include "SceneComponent.h"
#include "HeightfieldColliderComponent.h"
#include "RuntimePackage.h"
#include "SceneAssetServices.h"
#include "SceneDocumentPublication.h"
#include "ScriptComponent.h"
#include "ScriptCompiler.h"
#include "ScriptProgram.h"
#include "ScriptReflection.h"
#include "SkyLightComponent.h"
#include "StaticMeshComponent.h"
#include "TypeRegistry.h"
#include "World.h"

#include <stdexcept>
#include <algorithm>
#include <cmath>
#include <vector>
#include <unordered_map>
#include <utility>

namespace Ant::Editor
{
    ANT_DEFINE_LOG_CATEGORY_STATIC(LogViewportPlay, Log, VeryVerbose);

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
                        if (auto* sky = dynamic_cast<Ant::Scene::SkyLightComponent*>(&component))
                        {
                            sky->SetLoadedEnvironmentHandle({});
                            return;
                        }
                        if (auto* collider = dynamic_cast<Ant::Scene::HeightfieldColliderComponent*>(&component))
                        {
                            collider->SetLoadedHeightfieldHandle({});
                            return;
                        }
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

    Asset::AssetImportResult EditorContext::Decoder::Import(const Asset::AssetData& data,
        std::optional<std::span<const std::byte>> content) const
    {
        if(progress && !progress->Visiting(data.m_DisplayName))
            return {.m_ErrorMessage="Opening cancelled"};
        auto staged = batch && !content ? batch->Take(data) : std::nullopt;
        auto result = staged ? std::move(*staged) : importer.Import(data,content);
        if (batch && result.IsValid() && data.m_Type == Asset::AssetType::Scene)
            batch->Schedule(data);
        if(progress && result.IsValid()) progress->Imported();
        return result;
    }

    EditorContext::EditorContext()
        : m_TypeRegistry(CreateEditorTypeRegistry())
        , m_LogBuffer(Ant::MakeShared<EditorLogBuffer>())
        , m_Document(*this)
    {
        m_SurfaceIndex=Ant::MakeUnique<EditorSurfaceIndex>();
        m_ProjectBrowser = Ant::MakeUnique<EditorProjectBrowser>();
        m_ManagedTypes = Ant::MakeUnique<EditorManagedTypes>();
        m_AssetViewer = Ant::MakeUnique<EditorAssetViewer>(*this);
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
            m_Decoder);
        m_VirtualPreview = Ant::MakeUnique<EditorVirtualPreview>(m_AssetRegistry, *m_AssetManager, m_ProjectContext,*m_AssetViewer);
        m_AssetBrowserModel.SetRegistry(&m_AssetRegistry);
        m_AssetBrowserModel.SetAssetManager(m_AssetManager.Get());
    }

    void EditorContext::SetTransformPreview(std::span<const EditorActorTransform> poses)
    {
        if(m_Playing || poses.empty())
        {
            if(!m_TransformPreview.empty()) ++m_PreviewGeneration;
            m_TransformPreview.clear();
            return;
        }
        const auto& world=GetWorld();
        const bool sameBatch=m_TransformPreview.size()==poses.size() &&
            m_PreviewScene==m_Document.GetSceneId() && m_PreviewRevision==world.GetMutationRevision();
        ++m_PreviewGeneration;
        m_PreviewScene=m_Document.GetSceneId();
        m_PreviewRevision=world.GetMutationRevision();
        if(!sameBatch)
        {
            m_TransformPreview.clear();
            m_TransformPreview.reserve(poses.size());
        }
        std::size_t index=0;
        for(const auto& pose:poses)
        {
            const auto* actor=sameBatch?world.ResolveActor(m_TransformPreview[index].m_Actor):nullptr;
            if(!actor || actor->GetSceneObjectId()!=pose.m_Actor)
            {
                const auto found=world.GetSceneObjectRegistry().ResolveActor(pose.m_Actor);
                actor=found.IsResolved()?found.m_Actor:nullptr;
            }
            if(!actor || !pose.m_Transform.IsValid())
            {
                m_TransformPreview.clear();
                return;
            }
            if(sameBatch) m_TransformPreview[index]={actor->GetHandle(),pose.m_Transform};
            else m_TransformPreview.push_back({actor->GetHandle(),pose.m_Transform});
            ++index;
        }
    }

    std::span<const Ant::Render::SceneTransformPreview> EditorContext::GetTransformPreview() const noexcept
    {
        if (m_Playing || m_TransformPreview.empty() || m_Document.GetSceneId()!=m_PreviewScene ||
            m_PreviewRevision != GetWorld().GetMutationRevision())
            return {};
        return m_TransformPreview;
    }

    Ant::Status EditorContext::ToggleIsolation()
    {
        if(IsPlaying() || m_Document.IsTransactionActive() || !m_Document.IsOpen() || IsInspectingAsset())
            return Ant::Status::Failure("Return to an editable level to change isolation");
        auto& scene=SceneView();
        if(scene.m_BeforeIsolation)
        {
            scene.m_Hidden.swap(*scene.m_BeforeIsolation);
            scene.m_BeforeIsolation.reset();
            return Ant::Status::Success();
        }

        const auto ids=m_Document.GetSelectedActorIds();
        if(ids.empty()) return Ant::Status::Failure("Select one or more actors to isolate");
        using Id=Ant::Scene::SceneObjectId;
        const std::unordered_set<Id> focus(ids.begin(),ids.end());
        auto hidden=scene.m_Hidden;
        m_World.ForEachActor([&](const Ant::Scene::Actor& actor) {
            const auto id=actor.GetSceneObjectId();
            if(focus.contains(id)) {hidden.erase(id);return;}
            // Keep the current lighting rig and camera, respecting lights
            // that were already hidden. Isolation is local to the editor.
            if(actor.GetComponent<Ant::Scene::CameraComponent>() ||
               actor.GetComponent<Ant::Scene::DirectionalLightComponent>() ||
               actor.GetComponent<Ant::Scene::SkyLightComponent>() ||
               actor.GetComponent<Ant::Scene::PointLightComponent>()) return;
            hidden.insert(id);
        });
        scene.m_BeforeIsolation.emplace(std::move(scene.m_Hidden));
        scene.m_Hidden=std::move(hidden);
        return Ant::Status::Success();
    }

    std::span<const Ant::Scene::ActorHandle> EditorContext::HiddenActors()
    {
        m_HiddenHandles.clear();
        if(!m_Playing)
        {
            const auto& objects=m_World.GetSceneObjectRegistry();
            for(const auto id:SceneView().m_Hidden)
                if(const auto found=objects.ResolveActor(id);found.IsResolved())
                    m_HiddenHandles.push_back(found.m_Actor->GetHandle());
        }
        return m_HiddenHandles;
    }

    Ant::Status EditorContext::SelectActors(std::span<const std::string> labelsOrIds)
    {
        if (m_Playing || m_Document.IsTransactionActive() || !m_Document.IsOpen() || labelsOrIds.empty())
            return Ant::Status::Failure("Open a level and finish the current edit before selecting actors");
        using Handle=Ant::Scene::ActorHandle;
        std::unordered_map<std::string, Handle> byId,byLabel;
        GetWorld().ForEachActor([&](const Ant::Scene::Actor& actor){
            if (actor.IsPendingKill()) return;
            byId.emplace(actor.GetSceneObjectId().ToString(),actor.GetHandle());
            auto [it,added]=byLabel.emplace(actor.GetDebugLabel(),actor.GetHandle());
            if (!added) it->second={};
        });
        std::vector<Handle> matches;
        for (const auto& target:labelsOrIds)
        {
            if (const auto it=byId.find(target);it!=byId.end()) matches.push_back(it->second);
            else
            {
                const auto named=byLabel.find(target);
                if (named==byLabel.end()) return Ant::Status::Failure("Actor not found: "+target);
                if (!named->second.IsValid())
                    return Ant::Status::Failure("Duplicate actor label, select by ID: "+target);
                matches.push_back(named->second);
            }
        }
        std::unordered_set<std::uint32_t> distinct;
        for (const auto handle:matches)
            if (!distinct.insert(handle.m_Index).second)
                return Ant::Status::Failure("The same actor was requested more than once");
        // Resolve the complete request before mutating selection.
        const auto primary=matches.back();
        matches.pop_back();
        GetSelection().SetSelectedActors(primary,std::move(matches));
        return Ant::Status::Success();
    }

    bool EditorContext::CanEditSelection() const
    {
        if(m_Playing || m_Document.IsTransactionActive()) return false;
        const auto& state=SceneView();
        if(state.m_Hidden.empty() && state.m_Locked.empty()) return true;
        for(auto id:m_Document.GetSelectedActorIds()) if(!state.Editable(id)) return false;
        return true;
    }

    const Ant::Scene::World& EditorContext::GetViewportWorld() const noexcept
    {
        if(IsInspectingAsset() && !m_AssetViewer->InLevel()) return m_AssetViewer->World();
        return m_Playing ? *m_PlayWorld : m_World;
    }

    Ant::Status EditorContext::BindPlayScripts()
    {
        using Ant::Script::ScriptComponent;
        std::vector<ScriptComponent*> scripts;
        m_PlayWorld->ForEachActor([&](const Ant::Scene::Actor& view) {
            m_PlayWorld->ResolveActor(view.GetHandle())->ForEachComponent([&](Ant::Scene::ActorComponent& component) {
                auto* script = dynamic_cast<ScriptComponent*>(&component);
                if (script && !script->GetScriptName().empty()) scripts.push_back(script);
            });
        });
        for (auto* script : scripts)
        {
            const auto reference = Ant::Asset::AssetReference::Parse(script->GetScriptName());
            if (!reference || !reference.GetValue().IsValid())
                return Ant::Status::Failure("invalid script asset reference in Play: " + script->GetScriptName());
            const auto& ref = reference.GetValue();
            const auto* asset = ref.IsPersistent() ? m_AssetRegistry.FindById(ref.GetId()) : m_AssetRegistry.FindByPath(ref.GetAssetPath());
            if (!asset || asset->m_Type != Ant::Asset::AssetType::Script)
                return Ant::Status::Failure("the Play script asset could not be resolved: " + script->GetScriptName());
            const auto source = Ant::Asset::ReadAssetSourceFile(asset->m_SourceFile);
            if (!source) return Ant::Status::Failure(source.GetError());
            auto bytes = asset->m_SourceFile.extension() == ".antbc" ? source.GetValue() :
                Ant::GameBuild::CompileScript(source.GetValue(), asset->m_Path.ToString());
            auto program = Ant::Script::DecodeScriptProgram(bytes);
            if (!program) return Ant::Status::Failure(program.GetError());
            script->SetBackend(Ant::MakeShared<Ant::Script::BytecodeScriptBackend>(
                Ant::MakeShared<Ant::Script::ScriptProgram>(std::move(program.GetValue()))));
        }
        return Ant::Status::Success();
    }

    void EditorContext::ReleasePlayAssets() noexcept
    {
        m_AssetManager->RetireLedgerForTeardown(std::move(m_PlayLedger));
        m_AssetManager->DrainDeferredRetiredReleases();
    }

    bool EditorContext::ShouldStartWithGrid() const
    {
        // Empty and light-only levels need an orientation plane. A small
        // authored scene can still have geometry even with one actor.
        bool geometry=false;
        m_World.ForEachActor([&](const Ant::Scene::Actor& actor){
            if(geometry || actor.IsPendingKill()) return;
            actor.ForEachComponent([&](const Ant::Scene::ActorComponent& item){
                if(!item.IsActive() || geometry) return;
                if(const auto* mesh=dynamic_cast<const Ant::Scene::StaticMeshComponent*>(&item))
                    geometry=mesh->GetStaticMeshReference().IsValid() || mesh->GetLoadedStaticMeshHandle().IsValid();
            });
        });
        return !geometry;
    }

    Ant::Status EditorContext::RequestViewportPlay()
    try
    {
        if (m_Playing || m_PlayRequest)
            return Ant::Status::Failure("Play is already active or preparing");
        if (!m_Document.IsOpen() || IsInspectingAsset() || m_Document.IsTransactionActive() || m_Timeline.Output())
            return Ant::Status::Failure("Finish the edit and return to the level before playing");

        const auto& file = m_ProjectContext.GetProjectFile();
        const auto config = GetGameplayConfigurationPath();
        if (file.empty() || !std::filesystem::is_regular_file(config) ||
            !Ant::GameBuild::CookProfile::Load(file).m_Managed)
            return Play();

        // A new launch verifies sources even after a successful play session.
        // Share an in-flight inspector build and verify again before activation.
        if (!IsManagedSchemaPending())
            RequestManagedComponentSchema(true);
        m_PlayRequest.emplace(PendingPlay{m_Document.GetSceneId(), m_World.GetMutationRevision(), config});
        m_ManagedTypes->SetPlayRequested(true);
        return Ant::Status::Success();
    }
    catch (const std::exception& error)
    {
        return Ant::Status::Failure(error.what());
    }

    Ant::Status EditorContext::Play(bool simulate)
    {
        if (m_PlayRequest)
            return Ant::Status::Failure("Cancel the pending viewport launch first");
        return StartPlayWorld(simulate, false);
    }

    Ant::Status EditorContext::StartPlayWorld(bool simulate, bool prepared)
    {
        if(auto pending=m_Timeline.FlushWrites();!pending) return pending;
        if(IsInspectingAsset()) return Ant::Status::Failure("Return to the level before playing");
        if (m_Playing)
            return Ant::Status::Failure("Play is already active");
        const auto activateStart = std::chrono::steady_clock::now();
        Script::ManagedActivationTiming timing;
        std::optional<Script::ScopedManagedActivationTiming> capture;
        if (prepared) capture.emplace(timing);
        auto candidate = m_Document.CreatePlayWorld();
        if (!candidate)
            return Ant::Status::Failure(candidate.GetError());
        m_PlayWorld = std::move(candidate.GetValue());
        const auto fail = [&](std::string error) {
            m_Simulation.Reset();
            m_PlayGameplay.Reset();
            m_PlayAssembly.clear();
            m_PlayBuildCacheHit = false;
            m_PlayWorld.Reset();
            ReleasePlayAssets();
            return Ant::Status::Failure(std::move(error));
        };
        try
        {
            if(!simulate)
            {
                const auto scripts=BindPlayScripts();
                if(!scripts) return fail(scripts.GetError());
            }
            const auto root = m_ProjectContext.GetProjectRoot();
            const auto gameplaySource = GetGameplayConfigurationPath();
            if (prepared && !std::filesystem::is_regular_file(gameplaySource))
                return fail("The gameplay configuration changed while preparing Play");
            if(simulate)
                m_Simulation=Ant::MakeUnique<Ant::Game::SceneSimulation>(*m_PlayWorld,m_AssetManager.Get());
            else if (!root.empty() && std::filesystem::is_regular_file(gameplaySource))
            {
                Ant::Game::GameplayOptions options{.m_bTransient = true};
                options.m_TransientConfigFile = gameplaySource;
                const auto profile = Ant::GameBuild::CookProfile::Load(m_ProjectContext.GetProjectFile());
                if (prepared && !profile.m_Managed)
                    return fail("The managed project changed while preparing Play");
                if (profile.m_Managed)
                {
                    const auto cache = Ant::Project::NormalizeProjectPath(Ant::GameBuild::DefaultCacheDirectory(root));
                    const auto managed = Ant::Project::NormalizeProjectPath(cache / "Managed");
                    if (!Ant::Project::IsPathInsideDirectory(cache, root) ||
                        !Ant::Project::IsPathInsideDirectory(managed, cache) ||
                        Ant::Project::IsPathInsideDirectory(managed, root / "Game"))
                        return fail("the managed build cache must stay in the project's Saved directory");
                    std::optional<Ant::GameBuild::ManagedPublishResult> immediate;
                    if (!prepared)
                        immediate.emplace(Ant::GameBuild::PublishManagedGame(*profile.m_Managed, root, cache));
                    const auto* built = immediate ? &*immediate : m_ManagedTypes->Prepared();
                    if (!built || (prepared &&
                        !Ant::GameBuild::IsManagedPublishCurrent(*profile.m_Managed, root, cache, *built)))
                        return fail("Managed inputs or build outputs changed. Start Play again.");
                    options.m_TransientModule = Ant::Game::GameplayOptions::TransientModule{
                        built->m_Assembly, built->m_RuntimeConfig, built->m_Schema};
                    m_PlayAssembly = built->m_Assembly;
                    m_PlayBuildCacheHit = built->m_bCacheHit;
                }
                m_PlayGameplay = Ant::MakeUnique<Ant::Game::GameplaySession>(*m_PlayWorld, root, options,
                    [this](std::string_view id) {
                        const auto asset = Ant::Asset::AssetId::Parse(id);
                        if (!asset || !m_AssetRegistry.FindById(asset.GetValue()))
                            return Ant::Status::Failure("requested Play scene is not a registered project asset");
                        m_RequestedPlayScene = asset.GetValue();
                        return Ant::Status::Success();
                    }, Ant::Game::GameplaySession::SceneRequest{}, Ant::Game::GameplaySession::PrefetchCancellation{},
                    [this](std::string_view asset) {
                        return Ant::Game::LoadGameplayPrefabAsset(m_AssetRegistry, *m_AssetManager, asset, nullptr,
                            [](const Ant::Asset::AssetData& script) {
                                const auto source = Ant::Asset::ReadAssetSourceFile(script.m_SourceFile);
                                if (!source)
                                    throw std::runtime_error(source.GetError());
                                const auto bytes = script.m_SourceFile.extension() == ".antbc" ? source.GetValue() :
                                    Ant::GameBuild::CompileScript(source.GetValue(), script.m_Path.ToString());
                                auto program = Ant::Script::DecodeScriptProgram(bytes);
                                if (!program)
                                    throw std::runtime_error(program.GetError());
                                return Ant::MakeShared<Ant::Script::ScriptProgram>(std::move(program.GetValue()));
                            });
                    }, Ant::Game::GameplaySession::RegionAccess{}, m_AssetManager.Get());
                const auto id=GetGameplaySceneKey();
                const auto activated = m_PlayGameplay->ActivateScene(id, m_Document.GetLegacyGameplayBindingDigest());
                if (!activated) return fail(activated.GetError());
                m_PlayGameplay->SetUiInputCapture(true);
            }
            m_PlayWorld->BeginPlay();
        }
        catch (const std::exception& error)
        {
            return fail(error.what());
        }
        m_PlayRemainder = 0;
        m_PlayPaused = m_PlayStep = false;
        m_Timeline.StopPreview();
        m_Playing = true;
        if (prepared)
            ANT_LOG(LogViewportPlay, Display,
                "Viewport activation ms={:.3f} hostMs={:.3f} moduleMs={:.3f} createMs={:.3f} beginMs={:.3f}",
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now()-activateStart).count(),
                timing.m_HostMilliseconds, timing.m_LoadModuleMilliseconds, timing.m_Create.m_Milliseconds,
                timing.m_BeginPlay.m_Milliseconds);
        if(simulate)
        {
            ++m_SimulationSession;
            m_SimulationStep=0;
            m_SimulationSource=m_World.GetMutationRevision();
            m_SimulatedScene=m_Document.GetSceneId();
        }
        return Ant::Status::Success();
    }

    Ant::Result<SimulationReview,std::string> EditorContext::ReviewSimulation() const
    {
        using Result=Ant::Result<SimulationReview,std::string>;
        using namespace Ant::Scene;
        if(!IsSimulating() || !m_Playing || !m_PlayPaused || m_PlayStep)
            return Result::Failure("Pause the physics simulation before reviewing changes");
        if(!m_Document.IsOpen() || m_Document.IsTransactionActive() || m_Document.GetSceneId()!=m_SimulatedScene ||
           m_World.GetMutationRevision()!=m_SimulationSource)
            return Result::Failure("The source level changed. Stop and restart simulation.");
        SimulationReview review{m_SimulationSession,m_SimulationStep,{}};
        const auto& state=SceneView();
        m_World.ForEachActor([&](const Actor& source){
            const auto id=source.GetSceneObjectId();
            const auto* body=source.GetComponent<RigidBodyComponent>();
            if(!body || !body->IsActive() || body->GetSettings().m_Motion!=2 || !state.Editable(id)) return;
            const auto* result=m_PlayWorld->GetSceneObjectRegistry().ResolveActor(id).m_Actor;
            if(!result || result->IsPendingKill()) return;
            const auto* other=result->GetComponent<RigidBodyComponent>();
            const auto* root=source.GetRootComponent();
            const auto* output=result->GetRootComponent();
            if(!root || !output || !other || !other->IsActive() ||
               body->GetSceneObjectId()!=other->GetSceneObjectId() || root->GetSceneObjectId()!=output->GetSceneObjectId())
                return;
            const auto& before=root->GetRelativeTransform();
            const auto& after=output->GetRelativeTransform();
            if(before.IsNearlyEqual(after,1.e-5)) return;
            review.m_Bodies.push_back({id,source.GetDebugLabel(),before,after});
        });
        return Result::Success(std::move(review));
    }

    Ant::Status EditorContext::KeepSimulation(const SimulationReview& review,
                                             std::span<const Ant::Scene::SceneObjectId> actors)
    {
        // Trust only the paused world, never transforms supplied by the dialog or a previous run.
        if(actors.empty()) return Status::Failure("Select at least one changed body");
        const auto current=ReviewSimulation();
        if(!current) return Status::Failure(current.GetError());
        if(review.m_Session!=current.GetValue().m_Session || review.m_Step!=current.GetValue().m_Step)
            return Status::Failure("The simulation advanced. Review the current frame first.");
        std::unordered_set<Ant::Scene::SceneObjectId> requested(actors.begin(),actors.end());
        std::vector<EditorActorTransform> edits;
        for(const auto& change:current.GetValue().m_Bodies)
            if(requested.contains(change.m_Id)) edits.push_back({change.m_Id,change.m_Simulated});
        if(edits.size()!=actors.size())
            return Status::Failure("The selection includes a locked, missing, unchanged or duplicate body");
        const auto applied=m_Document.SetTransforms(edits);
        if(!applied) return applied;
        StopPlay();
        return Status::Success();
    }

    void EditorContext::PausePlay(bool pause) noexcept
    {
        m_PlayPaused = m_Playing && pause;
        m_PlayRemainder = 0;
        m_PlayStep = false;
        if (m_PlayGameplay) m_PlayGameplay->SetPaused(pause);
    }

    void EditorContext::StepPlay() noexcept
    {
        m_PlayStep = m_Playing && m_PlayPaused;
        if (m_PlayStep && m_PlayGameplay) m_PlayGameplay->RequestSingleStep();
    }

    void EditorContext::StopPlay()
    {
        m_ManagedTypes->SetPlayRequested(false);
        m_PlayRequest.reset();
        if (!m_Playing)
            return;
        m_Simulation.Reset();
        if (m_PlayGameplay) m_PlayGameplay->DeactivateScene();
        m_PlayWorld->EndPlay();
        m_PlayGameplay.Reset();
        m_PlayAssembly.clear();
        m_PlayBuildCacheHit = false;
        m_RequestedPlayScene.reset();
        m_Playing = m_PlayPaused = m_PlayStep = false;
        // The renderer can still hold this world's address for the current frame.
    }

    Ant::Status EditorContext::SwitchPlayScene()
    {
        using namespace Ant::Serialization;
        const auto request = std::exchange(m_RequestedPlayScene, std::nullopt);
        const auto* asset = request ? m_AssetRegistry.FindById(*request) : nullptr;
        if (!asset || asset->m_Type != Ant::Asset::AssetType::Scene)
            return Ant::Status::Failure("the requested Play scene was not found");
        const auto bytes = Ant::Asset::ReadAssetSourceFile(asset->m_SourceFile);
        if (!bytes) return Ant::Status::Failure(bytes.GetError());
        const SceneValidationServices services{&m_TypeRegistry, &m_ActorTypeCatalog};
        auto scene = PrepareSceneAssetDocument(SceneBytes(bytes.GetValue()), asset->m_Id, services, asset->m_SourceFile.string());
        if (!scene) return Ant::Status::Failure(DescribeSceneFailure(scene.GetError()));
        const auto bindingDigest = scene.GetValue().GetDocument().m_LegacyGameplayBindingDigest;
        auto pending = m_AssetManager->PreparePathlessSceneDependencyAcquisitionReplacement(
            {SceneBytes(bytes.GetValue()), &m_PlayLedger});
        if (!pending) return Ant::Status::Failure(pending.GetError().m_Message);
        m_PlayGameplay->DeactivateScene();
        m_PlayWorld->EndPlay();
        auto world = PrepareSceneInWorld(std::move(scene.GetValue()), services,
            pending.GetValue().GetPreparedDependencies(), *m_PlayWorld);
        if (!world) return Ant::Status::Failure(world.GetError());
        auto worldPermit = m_PlayWorld->PreflightPreparedReplacement(std::move(world.GetValue()));
        if (!worldPermit) return Ant::Status::Failure("could not prepare the requested Play world");
        auto assetPermit = m_AssetManager->AcquirePreparedAcquisitionCommitPermit(std::move(pending.GetValue()));
        if (!assetPermit.IsValid()) return Ant::Status::Failure("Play asset publication changed while preparing");
        struct Commit { Ant::Asset::AssetStateCommitPermit& m_Permit; Ant::Asset::AssetAcquisitionLedger& m_Ledger; };
        Commit commit{assetPermit.m_Permit, m_PlayLedger};
        const auto replaced = m_PlayWorld->CommitPreparedReplacement(std::move(worldPermit.GetValue()),
            {&commit, [](void* context) noexcept {
                auto& publication = *static_cast<Commit*>(context);
                publication.m_Permit.PublishLedgerReplacementAtCommitHook(publication.m_Ledger);
            }});
        if (!replaced.m_bPublished)
            return Ant::Status::Failure("could not activate the requested Play world");
        assetPermit.m_Permit.CompleteAfterActivation();
        m_AssetManager->DrainDeferredRetiredReleases();
        const auto scripts = BindPlayScripts();
        if (!scripts) return scripts;
        const auto activated = m_PlayGameplay->ActivateScene(asset->m_Id.ToString(), bindingDigest);
        if (!activated) return activated;
        m_PlayWorld->BeginPlay();
        return Ant::Status::Success();
    }

    Ant::Status EditorContext::TickPlay(double seconds)
    try
    {
        if (!m_Playing)
        {
            m_PlayWorld.Reset();
            if (!m_PlayLedger.IsEmpty()) ReleasePlayAssets();
            if (!m_PlayRequest)
                return Ant::Status::Success();

            if (IsInspectingAsset() || !m_Document.IsOpen() || m_Document.IsTransactionActive() ||
                m_Timeline.Output() || m_Document.GetSceneId() != m_PlayRequest->scene ||
                m_World.GetMutationRevision() != m_PlayRequest->worldRevision)
            {
                m_ManagedTypes->SetPlayRequested(false);
                m_PlayRequest.reset();
                return Ant::Status::Failure("The level changed. Start Play again when ready.");
            }
            PollManagedComponentSchema();
            if (IsManagedSchemaPending())
                return Ant::Status::Success();
            const auto request = std::exchange(m_PlayRequest, std::nullopt);
            if (!m_ManagedTypes->Diagnostic().empty())
                return Ant::Status::Failure(m_ManagedTypes->Diagnostic());
            if (request->configuration != GetGameplayConfigurationPath())
                return Ant::Status::Failure("The gameplay configuration changed. Start Play again.");
            // Do not advance physics using the time spent waiting for the SDK.
            return StartPlayWorld(false, true);
        }
        if (m_PlayGameplay)
        {
            auto result = m_PlayGameplay->Tick(seconds);
            if (result && m_RequestedPlayScene) result = SwitchPlayScene();
            m_PlayPaused = m_PlayGameplay->IsPaused();
            m_PlayStep = false;
            if (!result) StopPlay();
            return result;
        }
        if (!std::isfinite(seconds) || seconds < 0)
            return Ant::Status::Failure("invalid Play frame time");
        constexpr double Step = 1.0 / 60.0;
        m_PlayRemainder += m_PlayPaused ? (m_PlayStep ? Step : 0.0) : std::clamp(seconds, 0.0, 0.25);
        m_PlayStep = false;
        while (m_PlayRemainder >= Step)
        {
            if(m_Simulation) {m_Simulation->Advance(); ++m_SimulationStep;}
            m_PlayWorld->Tick(Step);
            m_PlayWorld->EndFrame();
            m_PlayRemainder -= Step;
        }
        return Ant::Status::Success();
    }
    catch (const std::exception& error)
    {
        StopPlay();
        return Ant::Status::Failure(error.what());
    }

    bool EditorContext::HandlePlayInput(const Ant::Application::InputEvent& input)
    {
        return m_Playing && m_PlayGameplay && m_PlayGameplay->HandleInput(input);
    }

    void EditorContext::SetPlayInputCapture(bool captured)
    {
        if (m_PlayGameplay) m_PlayGameplay->SetUiInputCapture(captured);
    }

    std::string_view EditorContext::GetPlayPrompt() const noexcept
    {
        return m_PlayGameplay ? m_PlayGameplay->GetPrompt() : std::string_view{};
    }

    std::optional<EditorPlayManagedState> EditorContext::GetPlayManagedState() const
    {
        if (!m_Playing || !m_PlayGameplay)
            return std::nullopt;
        const auto state = m_PlayGameplay->GetSnapshot();
        return EditorPlayManagedState{m_PlayAssembly, state.m_Steps, state.m_ManagedComponents, m_PlayBuildCacheHit};
    }

    EditorContext::~EditorContext()
    {
        m_AssetViewer.Reset();
        m_VirtualPreview.Reset();
        try { StopPlay(); }
        catch (const std::exception&) {}
        m_PlayGameplay.Reset();
        m_PlayWorld.Reset();
        ReleasePlayAssets();
        m_Document.ResetForProject();
        *m_SurfaceIndex={};
        ReleaseWorldAssetAcquisitions();
    }

    const Ant::Asset::IRenderAssetResolver& EditorContext::GetViewportAssetResolver() const noexcept
    {
        if (m_AssetViewer)
            if (const auto* custom=m_AssetViewer->OverrideResolver()) return *custom;
        return *m_VirtualPreview;
    }

    bool EditorContext::IsInspectingAsset() const noexcept
    {
        return m_AssetViewer && m_AssetViewer->Active();
    }

    void EditorContext::BeginVirtualPreviewFrame(bool texturePipelinesReady) noexcept
    {
        m_VirtualPreview->BeginFrame(texturePipelinesReady);
    }

    Ant::Status EditorContext::WaitForVirtualPreviews(std::chrono::steady_clock::time_point deadline)
    {
        return m_VirtualPreview->WaitForBuilds(deadline);
    }

    EditorVirtualPreviewStats EditorContext::GetVirtualPreviewStats() const noexcept
    {
        return m_VirtualPreview->GetStats();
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
        if(auto pending=m_Timeline.FlushWrites();!pending) return EditorProjectOpenResult{.m_ErrorMessage=pending.GetError()};
        if (!discard && m_AssetViewer->IsDirty())
            return EditorProjectOpenResult{.m_ErrorMessage="Save material changes before opening another project"};
        if (IsPlaying())
            return EditorProjectOpenResult{ .m_ErrorMessage = "stop Play before opening a project" };
        if (m_Document.IsTransactionActive())
            return EditorProjectOpenResult{ .m_ErrorMessage = "finish the active document transaction first" };
        if (m_Document.HasDirtyBackgroundTab() || (!discard && m_Document.IsDirty()))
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

        m_AssetViewer->Reset();
        m_FirstWorkspace=FirstWorkspace::Level;
        m_PreviewAfterSave.reset();
        m_Timeline={};
        m_Document.ResetForProject();
        *m_SurfaceIndex={};
        ReleaseWorldAssetAcquisitions();
        InvalidateLoadedSceneHandles(m_World);
        m_AssetBrowserModel.SetAssetManager(nullptr);
        ClearWorld(m_World);
        m_Selection.Clear();

        m_Views.clear();
        m_TransformPreview.clear();
        m_EditorView.reset();
        m_ProjectContext = std::move(candidateContext);
        m_LastImportStats = {};
        m_PlayRequest.reset();
        m_ManagedTypes->Reset();
        m_AssetImporter = std::move(candidateImporter);
        m_AssetRegistry = std::move(candidateRegistry);
        m_AssetManager->Reset(m_AssetRegistry, m_Decoder);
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
        if (IsPlaying())
            return EditorProjectOpenResult{ .m_ErrorMessage = "stop Play before rescanning content" };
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
        auto rebind = m_AssetManager->PrepareCompatibleRebind(candidate.GetValue(), {.m_bRefreshImportedAssets = true});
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

    std::filesystem::path EditorContext::GetGameplayConfigurationPath() const
    {
        const auto& file = m_ProjectContext.GetProjectFile();
        if (file.empty()) return {};
        const auto root = m_ProjectContext.GetProjectRoot();
        return Ant::GameBuild::CookProfile::Load(file).FindFileSource(root, Ant::Game::GameplayConfigPath)
            .value_or(root / Ant::Game::GameplayConfigPath);
    }

    std::string EditorContext::GetGameplaySceneKey() const
    {
        if(!m_Document.GetPath().empty())
            if(const auto path=m_ProjectContext.MakeAssetPath(m_Document.GetPath());path.IsValid())
                if(const auto* asset=m_AssetRegistry.FindByPath(path.m_Path);asset && asset->m_Id.IsPersistent())
                    return asset->m_Id.ToString();
        return m_Document.GetSceneId().ToString();
    }

    Ant::Status EditorContext::UseCurrentLevelAtStartup()
    {
        if (IsPlaying() || IsInspectingAsset() || m_Document.IsTransactionActive())
            return Status::Failure("Finish the current edit or Play session first");
        if (!m_Document.IsOpen() || m_Document.GetPath().empty() || m_Document.IsDirty())
            return Status::Failure("Save the current level before making it the project startup level");
        EditorGameplaySetup bindings;
        if(auto loaded=bindings.Load(*this);!loaded) return loaded;
        if(bindings.HasGameplay())
        {
            if(!bindings.HasLevel() || bindings.NeedsHudEntry()) return Status::Failure("Choose a player and camera in Play > Player and Camera before setting this level as default.");
            if(auto valid=bindings.Validate(*this);!valid) return valid;
        }
        return m_ProjectContext.SetStartupScene(m_Document.GetPath(),m_Document.GetOpenedDiskFingerprint());
    }

    const Ant::Project::ProjectContext& EditorContext::GetProjectContext() const noexcept
    {
        return m_ProjectContext;
    }

    void EditorContext::RequestManagedComponentSchema(bool refresh)
    {
        if (!IsPlaying() && !m_ProjectContext.GetProjectFile().empty())
            m_ManagedTypes->Request(m_ProjectContext.GetProjectFile(), m_ProjectContext.GetProjectRoot(), refresh);
    }

    void EditorContext::PollManagedComponentSchema()
    {
        m_ManagedTypes->Poll();
    }

    bool EditorContext::IsManagedSchemaPending() const noexcept { return m_ManagedTypes->Pending(); }
    double EditorContext::ManagedSchemaBuildMs() const noexcept { return m_ManagedTypes->ElapsedMs(); }

    const Ant::Script::ManagedComponentSchema& EditorContext::GetManagedComponentSchema() const noexcept
    {
        return m_ManagedTypes->Schema();
    }

    const std::string& EditorContext::GetManagedComponentSchemaDiagnostic() const noexcept
    {
        return m_ManagedTypes->Diagnostic();
    }

    std::optional<bool> EditorContext::GetManagedSchemaBuildCacheHit() const noexcept
    {
        return m_ManagedTypes->CacheHit();
    }

    void EditorContext::EnsureManagedComponentSchema()
    {
        if (!IsPlaying() && !m_ProjectContext.GetProjectFile().empty())
            m_ManagedTypes->Require(m_ProjectContext.GetProjectFile(), m_ProjectContext.GetProjectRoot(), false);
    }

    std::optional<Ant::Script::ManagedAuthoredComponent> EditorContext::InspectManagedComponent(
        Ant::Scene::SceneObjectId target) const
    {
        const auto resolved = m_World.GetSceneObjectRegistry().ResolveComponent(target);
        if (!resolved.IsResolved() || !resolved.m_Component->GetOwner())
            return {};
        return Ant::Script::ReadAuthoredManagedComponent(*resolved.m_Component->GetOwner(), target);
    }

    Ant::Status EditorContext::RefreshManagedComponentSchema()
    {
        if (IsPlaying())
            return Ant::Status::Failure("stop Play before refreshing managed types");
        if (m_ProjectContext.GetProjectFile().empty())
            return Ant::Status::Failure("open a project before refreshing managed types");
        m_ManagedTypes->Require(m_ProjectContext.GetProjectFile(), m_ProjectContext.GetProjectRoot(), true);
        if (!m_ManagedTypes->Diagnostic().empty())
            return Ant::Status::Failure(m_ManagedTypes->Diagnostic());
        return Ant::Status::Success();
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
