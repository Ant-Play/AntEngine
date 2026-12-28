#include "EditorContext.h"
#include "EditorVirtualPreview.h"

#include "Actor.h"
#include "ActorComponent.h"
#include "CameraComponent.h"
#include "GameBuild.h"
#include "GameInstance.h"
#include "GameplaySession.h"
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
        m_VirtualPreview = Ant::MakeUnique<EditorVirtualPreview>(m_AssetRegistry, *m_AssetManager, m_ProjectContext);
        m_AssetBrowserModel.SetRegistry(&m_AssetRegistry);
        m_AssetBrowserModel.SetAssetManager(m_AssetManager.Get());
    }

    const Ant::Scene::World& EditorContext::GetViewportWorld() const noexcept
    {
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

    Ant::Status EditorContext::Play()
    {
        if (m_Playing)
            return Ant::Status::Failure("Play is already active");
        auto candidate = m_Document.CreatePlayWorld();
        if (!candidate)
            return Ant::Status::Failure(candidate.GetError());
        m_PlayWorld = std::move(candidate.GetValue());
        const auto fail = [&](std::string error) {
            m_PlayGameplay.Reset();
            m_PlayAssembly.clear();
            m_PlayBuildCacheHit = false;
            m_PlayWorld.Reset();
            ReleasePlayAssets();
            return Ant::Status::Failure(std::move(error));
        };
        try
        {
            const auto scripts = BindPlayScripts();
            if (!scripts) return fail(scripts.GetError());
            const auto root = m_ProjectContext.GetProjectRoot();
            const auto gameplaySource = GetGameplayConfigurationPath();
            if (!root.empty() && std::filesystem::is_regular_file(gameplaySource))
            {
                Ant::Game::GameplayOptions options{.m_bTransient = true};
                options.m_TransientConfigFile = gameplaySource;
                const auto profile = Ant::GameBuild::CookProfile::Load(m_ProjectContext.GetProjectFile());
                if (profile.m_Managed)
                {
                    const auto cache = Ant::Project::NormalizeProjectPath(Ant::GameBuild::DefaultCacheDirectory(root));
                    const auto managed = Ant::Project::NormalizeProjectPath(cache / "Managed");
                    if (!Ant::Project::IsPathInsideDirectory(cache, root) ||
                        !Ant::Project::IsPathInsideDirectory(managed, cache) ||
                        Ant::Project::IsPathInsideDirectory(managed, root / "Game"))
                        return fail("the managed build cache must stay in the project's Saved directory");
                    const auto built = Ant::GameBuild::PublishManagedGame(*profile.m_Managed, root, cache);
                    options.m_TransientModule = Ant::Game::GameplayOptions::TransientModule{
                        built.m_Assembly, built.m_RuntimeConfig, built.m_Schema};
                    m_PlayAssembly = built.m_Assembly;
                    m_PlayBuildCacheHit = built.m_bCacheHit;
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
                auto id = m_Document.GetSceneId().ToString();
                if (const auto path = m_ProjectContext.MakeAssetPath(m_Document.GetPath()); path.IsValid())
                    if (const auto* asset = m_AssetRegistry.FindByPath(path.m_Path); asset && asset->m_Id.IsPersistent())
                        id = asset->m_Id.ToString();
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
        m_Playing = true;
        return Ant::Status::Success();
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
        if (!m_Playing)
            return;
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
            return Ant::Status::Success();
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
        m_VirtualPreview.Reset();
        try { StopPlay(); }
        catch (const std::exception&) {}
        m_PlayGameplay.Reset();
        m_PlayWorld.Reset();
        ReleasePlayAssets();
        m_Document.ResetForProject();
        ReleaseWorldAssetAcquisitions();
    }

    const Ant::Asset::IRenderAssetResolver& EditorContext::GetViewportAssetResolver() const noexcept
    {
        return *m_VirtualPreview;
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

    Ant::Status EditorContext::CreateProject(const std::filesystem::path& projectFile, bool discard)
    {
        if (IsPlaying())
            return Ant::Status::Failure("stop Play before creating a project");
        if (m_Document.IsTransactionActive())
            return Ant::Status::Failure("finish the active document transaction first");
        if (m_Document.HasDirtyBackgroundTab() || (!discard && m_Document.IsDirty()))
            return Ant::Status::Failure("the current scene has unsaved changes");

        Ant::Scene::World startup;
        startup.SetTypeRegistry(&m_TypeRegistry);
        if (!startup.SetActorTypeCatalog(&m_ActorTypeCatalog))
            return Ant::Status::Failure("could not configure authoring services for the starter scene");
        auto* actor = startup.ResolveActor(startup.SpawnActor("Camera"));
        if (!actor)
            return Ant::Status::Failure("could not create the starter camera actor");
        auto& camera = actor->AddComponent<Ant::Scene::CameraComponent>();
        actor->SetRootComponent(&camera);
        auto scene = Ant::Serialization::CaptureSceneDocument(
            startup, Ant::Guid::NewGuid(), {&m_TypeRegistry, &m_ActorTypeCatalog});
        if (!scene)
            return Ant::Status::Failure(DescribeSceneFailure(scene.GetError()));
        auto bytes = Ant::Serialization::WriteSceneDocument(scene.GetValue());
        if (!bytes)
            return Ant::Status::Failure(DescribeSceneFailure(bytes.GetError()));
        const auto created = Ant::Project::ProjectContext::Create(projectFile, bytes.GetValue());
        if (!created.IsValid())
            return Ant::Status::Failure(created.GetErrorMessage());
        const auto opened = OpenProject(created.m_Context.GetProjectFile(), discard);
        return opened.IsValid() ? m_Document.OpenStartup() : Ant::Status::Failure(opened.GetErrorMessage());
    }

    EditorProjectOpenResult EditorContext::OpenProject(const std::filesystem::path& projectFile, bool discard)
    {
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

        m_Document.ResetForProject();
        ReleaseWorldAssetAcquisitions();
        InvalidateLoadedSceneHandles(m_World);
        m_AssetBrowserModel.SetAssetManager(nullptr);
        ClearWorld(m_World);
        m_Selection.Clear();

        m_ProjectContext = std::move(candidateContext);
        m_ManagedComponentSchema = {};
        m_ManagedComponentSchemaDiagnostic.clear();
        m_ManagedSchemaBuildCacheHit.reset();
        m_bManagedComponentSchemaChecked = false;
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

    const Ant::Project::ProjectContext& EditorContext::GetProjectContext() const noexcept
    {
        return m_ProjectContext;
    }

    void EditorContext::EnsureManagedComponentSchema()
    {
        if (!m_bManagedComponentSchemaChecked)
            (void)RefreshManagedComponentSchema();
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
        m_bManagedComponentSchemaChecked = true;
        m_ManagedSchemaBuildCacheHit.reset();
        if (m_ProjectContext.GetProjectFile().empty())
            return Ant::Status::Failure("open a project before refreshing managed types");
        try
        {
            const auto profile = Ant::GameBuild::CookProfile::Load(m_ProjectContext.GetProjectFile());
            if (!profile.m_Managed)
            {
                m_ManagedComponentSchema = {};
                m_ManagedComponentSchemaDiagnostic.clear();
                return Ant::Status::Success();
            }
            const auto root = m_ProjectContext.GetProjectRoot();
            const auto cache = Ant::Project::NormalizeProjectPath(Ant::GameBuild::DefaultCacheDirectory(root));
            const auto managed = Ant::Project::NormalizeProjectPath(cache / "Managed");
            if (!Ant::Project::IsPathInsideDirectory(cache, root) ||
                !Ant::Project::IsPathInsideDirectory(managed, cache))
                throw std::runtime_error("the managed build cache must stay in the project's Saved directory");
            if (m_ManagedComponentSchema.m_Types.empty())
                if (const auto prior = Ant::GameBuild::LastManagedComponentSchema(*profile.m_Managed, cache))
                    m_ManagedComponentSchema = Ant::Script::LoadManagedComponentSchema(*prior);
            const auto built = Ant::GameBuild::PublishManagedGame(*profile.m_Managed, root, cache);
            m_ManagedComponentSchema = Ant::Script::LoadManagedComponentSchema(built.m_Schema);
            m_ManagedSchemaBuildCacheHit = built.m_bCacheHit;
            m_ManagedComponentSchemaDiagnostic.clear();
            return Ant::Status::Success();
        }
        catch (const std::exception& error)
        {
            m_ManagedComponentSchemaDiagnostic =
                std::string("Managed types could not be refreshed. Fix the C# project or .NET SDK and refresh again. ") +
                error.what();
            return Ant::Status::Failure(m_ManagedComponentSchemaDiagnostic);
        }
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
