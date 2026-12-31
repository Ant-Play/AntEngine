#include "GameplaySession.h"
#include "HeightfieldColliderComponent.h"
#include "HeightfieldQueries.h"
#include "Logging/Log.h"
#include "StaticMeshComponent.h"

#include "Actor.h"
#include "AssetId.h"
#include "CameraComponent.h"
#include "GameplayActions.h"
#include "GameplayClock.h"
#include "GameplayData.h"
#include "GameplayPhysics.h"
#include "InputEvent.h"
#include "ManagedScriptBackend.h"
#include "ManagedComponent.h"
#include "PrefabDocument.h"
#include "RuntimePackage.h"
#include "SceneObjectRegistry.h"
#include "ScriptComponent.h"
#include "World.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <charconv>
#include <cmath>
#include <cwchar>
#include <chrono>
#include <deque>
#include <future>
#include <limits>
#include <optional>
#include <stdexcept>
#include <utility>

namespace Ant::Game
{
    namespace
    {
        using namespace Ant::Script;
        using Ant::Application::InputEvent;
        using Ant::Math::Quaternion;
        using Ant::Math::Vector3;
        using Ant::Scene::ActorHandle;
        using Ant::Scene::ComponentHandle;
        using Ant::Scene::SceneObjectId;

        ANT_DEFINE_LOG_CATEGORY_STATIC(LogCheckpoints, Log, VeryVerbose);

        constexpr double FixedDelta = GameplayClock::StepSeconds;
        constexpr double GroundProbe = 0.065;
        constexpr double ContactSkin = 0.001;
        constexpr double WalkableNormalZ = 0.65;
        std::atomic_uint64_t NextSceneGeneration{1};

        constexpr std::uint8_t InteractRay = static_cast<std::uint8_t>(CollisionKind::Block) |
                                             static_cast<std::uint8_t>(CollisionKind::Interact);

        std::string CanonicalSceneId(std::string_view text)
        {
            const auto id = Ant::Asset::AssetId::Parse(text);
            return id && id.GetValue().IsPersistent() ? id.GetValue().ToString() : std::string{};
        }

        bool SamePath(const std::filesystem::path& first, const std::filesystem::path& second)
        {
            if (first.empty() || second.empty())
                return false;
            const auto left = std::filesystem::weakly_canonical(std::filesystem::absolute(first));
            const auto right = std::filesystem::weakly_canonical(std::filesystem::absolute(second));
#if defined(_WIN32)
            if (_wcsicmp(left.c_str(), right.c_str()) == 0)
                return true;
#else
            if (left == right)
                return true;
#endif
            std::error_code error;
            return std::filesystem::equivalent(left, right, error);
        }

        bool IsSavablePosition(const Vector3& position)
        {
            return std::abs(position.X()) <= Private::MaxSavedPosition &&
                   std::abs(position.Y()) <= Private::MaxSavedPosition &&
                   std::abs(position.Z()) <= Private::MaxSavedPosition;
        }

        std::string SceneError(const Ant::Serialization::SceneOperationFailure& failure)
        {
            for (const auto& diagnostic : failure.m_Diagnostics.GetRecords())
                if (diagnostic.m_Severity == Ant::Serialization::SerializationDiagnosticSeverity::Error)
                    return diagnostic.m_FieldPath + " " + diagnostic.m_Message;
            return "could not stage prefab scene";
        }

        void ValidateNativeCollider(const Ant::Scene::ActorComponent& component)
        {
            if (const auto* heightfield = dynamic_cast<const Ant::Scene::HeightfieldColliderComponent*>(&component))
            {
                if (heightfield->GetHeightfieldReference().IsValid() &&
                    (!heightfield->GetLoadedHeightfieldHandle().IsValid() ||
                     !Private::IsQueryableHeightfieldTransform(heightfield->GetWorldTransform().ToMatrixWithScale())))
                    throw std::runtime_error("invalid heightfield binding or transform on component " +
                        component.GetSceneObjectId().ToString());
                return;
            }
            const auto* collider = dynamic_cast<const Ant::Scene::BoxColliderComponent*>(&component);
            if (!collider)
                return;
            const auto shape = Ant::Scene::ResolveBoxCollider(*collider);
            if (!shape)
                throw std::runtime_error("invalid prefab collider " + component.GetSceneObjectId().ToString() +
                    " on " + component.GetOwner()->GetSceneObjectId().ToString() + ": " + std::string(shape.GetError()));
        }
    } // namespace

    struct GameplaySession::State final
    {
        struct Binding final
        {
            ActorHandle m_Actor;
            ComponentHandle m_Component;
            Ant::SharedPtr<ManagedScriptBackend> m_Backend;
        };

        struct Trigger final
        {
            ActorHandle m_Actor;
            std::string m_Id;
        };

        struct ScenePrefetch final
        {
            std::string m_Scene;
            std::string m_Source;
        };

        struct LiveInstance final
        {
            Private::SavedPrefabInstance m_Record;
            GameplayPrefabAsset m_Assets;
            ActorHandle m_Handle;
        };

        struct StagedInstance final
        {
            Private::SavedPrefabInstance m_Record;
            GameplayPrefabAsset m_Assets;
            Ant::Serialization::InstantiatedSceneLoad m_Load;
        };

        State(Ant::Scene::World& world, const std::filesystem::path& packageRoot,
              const GameplayOptions& options, SceneRequest sceneRequest,
              SceneRequest prefetchRequest, PrefetchCancellation cancelPrefetch,
              PrefabSource prefabSource, RegionAccess regionAccess,
              const Ant::Asset::IRenderAssetResolver* collisionAssets)
            : m_World(world), m_Queries(world, collisionAssets), m_Physics(m_Queries, collisionAssets),
              m_RecordFile(options.m_bTransient ? std::filesystem::path{} : options.m_RecordFile),
              m_SceneRequest(std::move(sceneRequest)),
              m_PrefetchRequest(std::move(prefetchRequest)),
              m_CancelPrefetch(std::move(cancelPrefetch)), m_PrefabSource(std::move(prefabSource)),
              m_RegionAccess(std::move(regionAccess)),
              m_bTransient(options.m_bTransient)
        {
            if (!options.m_TransientConfigFile.empty() &&
                (!m_bTransient || !options.m_TransientConfigFile.is_absolute()))
                throw std::runtime_error("a project gameplay source requires transient play and an absolute path");
            const auto config = options.m_TransientConfigFile.empty()
                ? ResolveRuntimeFile(packageRoot, GameplayConfigPath) : options.m_TransientConfigFile;
            auto configuration = Private::ReadGameplayConfig(config);
            m_Scenes = std::move(configuration.m_Scenes);
            m_ProjectBindings=m_ActiveBindings=configuration.m_Input;
            m_Input.SetBindings(m_ProjectBindings);
            m_Menu=std::move(configuration.m_Menu);
            m_ActionDefinitions=std::move(configuration.m_Actions);
            m_ProjectActions.SetSources(m_ActionDefinitions);
            if (m_bTransient) m_ProjectActions.SetContext(InputContext::EditorPlay);
            m_Motions=Private::ReadMotionSources(config.parent_path(), configuration.m_Skins);
            if (!m_bTransient)
                m_SaveFile = options.m_SaveFile.empty()
                                 ? Private::DefaultSavePath(configuration.m_SaveSlot)
                                 : options.m_SaveFile;
            if ((!m_RecordFile.empty() && !options.m_ReplayFile.empty()) ||
                SamePath(m_SaveFile, m_RecordFile) || SamePath(m_SaveFile, options.m_ReplayFile))
                throw std::runtime_error("the save, recording and replay must use separate files");
            if (!m_SaveFile.empty())
            {
                const auto settings = m_SaveFile.parent_path() / "settings.json";
                if (SamePath(settings, m_SaveFile) || SamePath(settings, m_RecordFile) ||
                    SamePath(settings, options.m_ReplayFile))
                    throw std::runtime_error("settings.json is reserved for user settings");
                try
                {
                    auto saved=Private::ReadGameplayUserSettings(settings);
                    m_Volume=saved.m_Volume;
                    if (!ApplyOverrides(m_ProjectBindings,saved.m_Controls,m_ActiveBindings))
                        throw std::runtime_error("saved bindings conflict with the project controls");
                    m_Controls=std::move(saved.m_Controls);
                    m_Input.SetBindings(m_ActiveBindings);
                }
                catch (const std::exception& error)
                {
                    Emit("SettingsLoadFailed", {}, error.what());
                }
                if (options.m_ReplayFile.empty())
                    m_SettingsFile = settings;
            }
            if (const auto& module = options.m_TransientModule)
            {
                if (!m_bTransient || !module->m_Assembly.is_absolute() || !module->m_RuntimeConfig.is_absolute())
                    throw std::runtime_error("external managed build outputs require transient gameplay and absolute paths");
                if (!module->m_ManagedSchema.empty())
                {
                    if (!module->m_ManagedSchema.is_absolute())
                        throw std::runtime_error("the transient managed component schema requires an absolute path");
                    m_ManagedSchema = LoadManagedComponentSchema(module->m_ManagedSchema);
                }
                m_Module = Ant::MakeShared<ManagedScriptModule>(module->m_Assembly, module->m_RuntimeConfig, packageRoot);
            }
            else
            {
                const auto files = ReadGameplayModuleFiles(packageRoot, options.m_TransientConfigFile);
                if (std::filesystem::is_regular_file(packageRoot / ManagedSchemaPackagePath))
                    m_ManagedSchema = LoadManagedComponentSchema(ResolveRuntimeFile(packageRoot, ManagedSchemaPackagePath));
                m_Module = Ant::MakeShared<ManagedScriptModule>(
                    ResolveRuntimeFile(packageRoot, files.m_Assembly),
                    ResolveRuntimeFile(packageRoot, files.m_RuntimeConfig), packageRoot);
            }
            if (!options.m_ReplayFile.empty())
                m_Replay = Private::ReadGameplayRecording(options.m_ReplayFile);
            if (options.m_bResume && !m_bTransient)
            {
                if (m_SaveFile.empty())
                    throw std::runtime_error("resume requires a writable user save path or --save");
                m_Resume = Private::ReadGameplaySave(m_SaveFile, m_Scenes, m_RegionAccess.m_Declared);
                m_SavedRegions = std::move(m_Resume->m_Regions);
                m_Flags = std::move(m_Resume->m_Flags);
                m_Numbers = std::move(m_Resume->m_Numbers);
                m_References = std::move(m_Resume->m_References);
                m_StoredInstances = std::move(m_Resume->m_Instances);
                m_AnimationState=std::move(m_Resume->m_Motions);
            }
        }

        Ant::Scene::Actor* Resolve(ActorHandle handle) const
        {
            auto* actor = m_World.ResolveActor(handle);
            return actor && !actor->IsPendingKill() ? actor : nullptr;
        }

        ActorHandle FindActor(SceneObjectId id) const
        {
            const auto result = m_World.GetSceneObjectRegistry().ResolveActor(id);
            return result.IsResolved() && !result.m_Actor->IsPendingKill()
                       ? result.m_Actor->GetHandle()
                       : ActorHandle{};
        }

        ActorHandle FindActor(const char* id) const
        {
            const auto parsed =
                SceneObjectId::Parse(id ? std::string_view(id) : std::string_view{});
            return parsed ? FindActor(parsed.GetValue()) : ActorHandle{};
        }

        ManagedActorHandle ToManaged(ActorHandle actor) const
        {
            return actor.IsValid()
                       ? ManagedActorHandle{m_Generation, actor.m_Index, actor.m_Generation}
                       : ManagedActorHandle{};
        }

        void Emit(std::string name, std::string subject = {}, std::string value = {})
        {
            if (m_Events.size() - m_NextFrameStart >= MaxEventsPerFrame)
            {
                ++m_DiscardedEvents;
                return;
            }
            std::optional<Vector3> position;
            SceneObjectId id;
            if (SceneObjectId::TryParse(subject, id))
            {
                const auto actor = m_World.GetSceneObjectRegistry().ResolveActor(id);
                if (actor.IsResolved() && actor.m_Actor->GetRootComponent())
                    position = actor.m_Actor->GetActorLocation();
            }
            m_Events.push_back(
                {std::move(name), std::move(subject), std::move(value), m_Steps, position});
        }

        void ScriptDiagnostic(std::string message)
        {
            auto& error = m_PrefabInitializationError ? *m_PrefabInitializationError : m_Error;
            if (error.empty())
                error = std::move(message);
        }

        Ant::Status Request(std::string_view candidate)
        {
            const auto id = CanonicalSceneId(candidate);
            if (!m_Scenes.contains(id))
                return Ant::Status::Failure("requested gameplay scene is not configured");
            if (id == m_CurrentScene || id == m_PendingScene)
                return Ant::Status::Success();
            auto status = m_SceneRequest(id);
            if (status)
            {
                m_PendingScene = id;
                if (auto previous = std::exchange(m_Prefetch, {});
                    previous && previous->m_Scene != id)
                    Emit("ScenePrefetchCanceled", std::move(previous->m_Source),
                         std::move(previous->m_Scene));
            }
            return status;
        }

        int Prefetch(std::string_view candidate, std::string_view source)
        {
            if (m_bDeactivating || !m_PrefetchRequest || !m_CancelPrefetch)
                return 0;
            const auto id = CanonicalSceneId(candidate);
            if (!m_Scenes.contains(id))
                throw std::runtime_error("prefetched gameplay scene is not configured");
            if (id == m_CurrentScene || id == m_PendingScene)
                return 0;
            const auto status = m_PrefetchRequest(id);
            if (!status)
                throw std::runtime_error(status.GetError());
            const bool changed =
                !m_Prefetch || m_Prefetch->m_Scene != id || m_Prefetch->m_Source != source;
            if (m_Prefetch && m_Prefetch->m_Scene != id)
                Emit("ScenePrefetchCanceled", m_Prefetch->m_Source, m_Prefetch->m_Scene);
            m_Prefetch = ScenePrefetch{id, std::string(source)};
            if (changed)
                Emit("ScenePrefetchRequested", m_Prefetch->m_Source, id);
            return 1;
        }

        void CancelActivePrefetch()
        {
            if (auto previous = std::exchange(m_Prefetch, {}))
            {
                m_CancelPrefetch();
                Emit("ScenePrefetchCanceled", std::move(previous->m_Source),
                     std::move(previous->m_Scene));
            }
        }

        StagedInstance StagePrefab(std::string_view prefab, const Private::SavedPrefabInstance* saved,
                                   const Vector3& offset = {})
        {
            using namespace Ant::Serialization;
            if (!m_PrefabSource)
                throw std::runtime_error("runtime prefab assets are unavailable");
            auto asset = m_PrefabSource(prefab);
            if (!asset.m_Id.IsPersistent() || !asset.m_Document || !asset.m_BindAssets ||
                asset.m_Document->m_Template.m_Actors.size() != 1)
                throw std::runtime_error("runtime prefab source is incomplete");

            Private::SavedPrefabInstance record;
            record.m_Scene = m_CurrentScene;
            record.m_Prefab = asset.m_Id;
            record.m_PrefabRevision = asset.m_Document->m_Revision;
            const auto& templateActor = asset.m_Document->m_Template.m_Actors.front();
            if (templateActor.m_Components.size() >= Private::MaxSavedPrefabObjects)
                throw std::runtime_error("runtime prefab exceeds its object limit");
            if (saved)
            {
                const auto actorMapping = saved->m_Mapping.find(templateActor.m_Id);
                if (saved->m_Prefab != asset.m_Id || saved->m_PrefabRevision > record.m_PrefabRevision ||
                    actorMapping == saved->m_Mapping.end() || actorMapping->second != saved->m_Actor)
                    throw std::runtime_error("checkpoint prefab identity or revision differs from " +
                        asset.m_Id.ToString() + " for instance " + saved->m_Actor.ToString());
                record.m_Mapping = saved->m_Mapping;
            }

            auto expanded = ExpandRuntimePrefab(*asset.m_Document, record.m_Mapping);
            if (!expanded)
                throw std::runtime_error(expanded.GetError());
            if (saved && saved->m_PrefabRevision == record.m_PrefabRevision &&
                record.m_Mapping != saved->m_Mapping)
                throw std::runtime_error("checkpoint object mapping differs from prefab revision for instance " +
                    saved->m_Actor.ToString());
            const auto& registry = m_World.GetSceneObjectRegistry();
            const auto checkDuplicates = [&](const auto& mapping) {
                for (const auto& [source, object] : mapping)
                {
                    if (registry.ResolveActor(object).m_Status != Ant::Scene::SceneObjectResolveStatus::NotFound ||
                        registry.IsReserved(object))
                        throw std::runtime_error("duplicate live/checkpoint prefab object " + object.ToString() +
                            " in scene " + m_CurrentScene);
                }
            };
            checkDuplicates(saved ? saved->m_Mapping : record.m_Mapping);
            auto& actor = expanded.GetValue().m_Actors.front();
            record.m_Actor = actor.m_Id;
            const auto root = std::ranges::find(actor.m_Components, actor.m_RootComponentId, &SceneComponentRecord::m_Id);
            if (root == actor.m_Components.end())
                throw std::runtime_error("runtime prefab has no root component");
            const auto property = std::ranges::find(root->m_Properties, "RelativeTransform", &ScenePropertyRecord::m_Name);
            auto transform = property == root->m_Properties.end() ? Ant::Math::Transform::Identity()
                                                                 : property->m_Value.AsTransform();
            record.m_Position = saved ? saved->m_Position : transform.GetPosition() + offset;
            if (!IsSavablePosition(record.m_Position))
                throw std::runtime_error("runtime prefab root position is out of range");
            transform.SetPosition(record.m_Position);
            using Ant::Reflection::PropertyValue;
            if (property == root->m_Properties.end())
                root->m_Properties.push_back({"RelativeTransform", Ant::Reflection::PropertyValueType::Transform,
                    PropertyValue::FromTransform(transform), {}});
            else
                property->m_Value = PropertyValue::FromTransform(transform);

            const SceneValidationServices services{m_World.GetTypeRegistry(), m_World.GetActorTypeCatalog()};
            auto validated = ValidateSceneDocument(std::move(expanded.GetValue()), services);
            if (!validated)
                throw std::runtime_error(SceneError(validated.GetError()));
            auto load = InstantiateSceneDocument(std::move(validated.GetValue()), services);
            if (!load)
                throw std::runtime_error(SceneError(load.GetError()));

            struct BindAssets final : ISceneStagingEnrichment
            {
                SceneObjectId m_Actor;
                const std::function<void(Ant::Scene::Actor&)>* m_Bind = nullptr;
                std::string m_Error;

                Ant::Result<void, SceneOperationFailure> Enrich(Ant::Scene::World& staging) override
                try
                {
                    const auto resolved = staging.GetSceneObjectRegistry().ResolveActor(m_Actor);
                    auto* actor = resolved.IsResolved() ? staging.ResolveActor(resolved.m_Actor->GetHandle()) : nullptr;
                    if (!actor)
                        throw std::runtime_error("staged runtime prefab actor is missing");
                    (*m_Bind)(*actor);
                    actor->ForEachComponent(ValidateNativeCollider);
                    return Ant::Result<void, SceneOperationFailure>::Success();
                }
                catch (const std::exception& error)
                {
                    m_Error = error.what();
                    return Ant::Result<void, SceneOperationFailure>::Failure(
                        SceneOperationFailure(SceneOperationStatus::InstantiationFailed));
                }
            } enrichment;
            enrichment.m_Actor = record.m_Actor;
            enrichment.m_Bind = &asset.m_BindAssets;
            if (auto enriched = load.GetValue().Enrich(enrichment); !enriched)
                throw std::runtime_error(enrichment.m_Error.empty() ? SceneError(enriched.GetError()) : enrichment.m_Error);
            if (auto checked = ValidateResolvedStagingScene(load.GetValue(), services); !checked)
                throw std::runtime_error(SceneError(checked.GetError()));
            return {std::move(record), std::move(asset), std::move(load.GetValue())};
        }

        void CheckPrefabScripts(const Ant::Scene::Actor& actor) const
        {
            if (m_PrefabInitializationError && !m_PrefabInitializationError->empty())
                throw std::runtime_error(*m_PrefabInitializationError);
            if (!actor.GetRootComponent() || !IsSavablePosition(actor.GetActorLocation()))
                throw std::runtime_error("runtime prefab activation produced an invalid root transform");
            actor.ForEachComponent([&](const Ant::Scene::ActorComponent& component) {
                ValidateNativeCollider(component);
                const auto* script = dynamic_cast<const ScriptComponent*>(&component);
                if (script && script->GetDiagnostics().HasErrors())
                    throw std::runtime_error(script->GetDiagnostics().GetRecords().back().m_Message);
            });
        }

        ActorHandle PublishPrefab(StagedInstance staged, bool bindManaged)
        {
            const auto id = staged.m_Record.m_Actor;
            if (m_InstanceOrder.size() == m_InstanceOrder.capacity())
                m_InstanceOrder.reserve(std::max<std::size_t>(8, 2 * m_InstanceOrder.size()));
            const auto [entry, inserted] = m_LiveInstances.try_emplace(id,
                LiveInstance{std::move(staged.m_Record), std::move(staged.m_Assets), {}});
            if (!inserted)
                throw std::runtime_error("duplicate runtime prefab instance " + id.ToString());
            try
            {
                auto published = staged.m_Load.PublishSingleActor(m_World, [&](Ant::Scene::Actor& actor) {
                    entry->second.m_Handle = actor.GetHandle();
                    if (bindManaged)
                        BindAuthoredComponents(actor);
                }, [&](Ant::Scene::Actor& actor) { CheckPrefabScripts(actor); });
                if (!published)
                    throw std::runtime_error(published.GetError());
                m_InstanceOrder.push_back(id);
                return published.GetValue();
            }
            catch (...)
            {
                m_LiveInstances.erase(entry);
                throw;
            }
        }

        template <typename F>
        decltype(auto) InitializePrefabs(F&& action)
        {
            auto previousFlags = m_Flags;
            auto previousNumbers = m_Numbers;
            auto previousReferences = m_References;
            auto previousSave = m_SaveRequested;
            const auto previousEvents = m_Events.size();
            const auto previousDiscarded = m_DiscardedEvents;
            const auto previousBindings = m_Bindings.size();
            const auto previousRemovals = m_Removals.size();
            std::string error;
            struct ResetErrorPointer final
            {
                std::string*& m_Pointer;
                ~ResetErrorPointer() { m_Pointer = nullptr; }
            } reset{m_PrefabInitializationError};
            m_PrefabInitializationError = &error;
            try
            {
                return std::forward<F>(action)();
            }
            catch (...)
            {
                m_Flags.swap(previousFlags);
                m_Numbers.swap(previousNumbers);
                m_References.swap(previousReferences);
                m_SaveRequested.swap(previousSave);
                m_Events.resize(previousEvents);
                m_DiscardedEvents = previousDiscarded;
                m_Bindings.resize(previousBindings);
                m_Removals.resize(previousRemovals);
                throw;
            }
        }

        ActorHandle SpawnPrefab(std::string_view source, std::string_view prefab, const Vector3& offset)
        {
            if (m_bDeactivating || m_PrefabInitializationError || prefab.empty() || prefab.size() > 4096 ||
                !IsSavablePosition(offset) || m_LiveInstances.size() + m_StoredInstances.size() >= Private::MaxSavedPrefabInstances)
                return {};
            try
            {
                auto staged = StagePrefab(prefab, nullptr, offset);
                return InitializePrefabs([&] { return PublishPrefab(std::move(staged), true); });
            }
            catch (const std::exception& error)
            {
                Emit("PrefabSpawnFailed", std::string(source), error.what());
                return {};
            }
        }

        void RestorePrefabInstances()
        {
            std::vector<StagedInstance> staged;
            for (const auto& instance : m_StoredInstances)
                if (instance.m_Scene == m_CurrentScene)
                    staged.push_back(StagePrefab(instance.m_Prefab.ToString(), &instance));
            if (staged.empty())
                return;
            InitializePrefabs([&] {
                try
                {
                    for (auto& instance : staged)
                        (void)PublishPrefab(std::move(instance), false);
                    for (const auto id : m_InstanceOrder)
                    {
                        const auto& instance = m_LiveInstances.at(id);
                        auto* actor = Resolve(instance.m_Handle);
                        if (!actor)
                            throw std::runtime_error("restored prefab actor did not remain active " + id.ToString());
                        BindAuthoredComponents(*actor);
                        CheckPrefabScripts(*actor);
                    }
                }
                catch (...)
                {
                    RemoveLivePrefabInstances();
                    throw;
                }
            });
            std::erase_if(m_StoredInstances, [&](const auto& instance) { return instance.m_Scene == m_CurrentScene; });
        }

        void RemoveLivePrefabInstances()
        {
            for (const auto& [id, instance] : m_LiveInstances)
                (void)m_World.DestroyActor(instance.m_Handle);
            m_World.EndFrame();
            m_LiveInstances.clear();
            m_InstanceOrder.clear();
        }

        std::vector<Private::SavedPrefabInstance> SnapshotPrefabInstances() const
        {
            auto instances = m_StoredInstances;
            instances.reserve(instances.size() + m_LiveInstances.size());
            for (const auto id : m_InstanceOrder)
            {
                const auto& live = m_LiveInstances.at(id);
                const auto* actor = Resolve(live.m_Handle);
                if (!actor || !actor->GetRootComponent())
                    continue;
                auto& record = instances.emplace_back(live.m_Record);
                record.m_Position = actor->GetActorLocation();
                if (!IsSavablePosition(record.m_Position))
                    throw std::runtime_error("prefab instance position is outside checkpoint range " + id.ToString());
            }
            return instances;
        }

        bool CanWriteState(std::string_view name) const
        {
            return !name.empty() && name.size() <= 256 &&
                (m_Flags.size() + m_Numbers.size() + m_References.size() < Private::MaxGameplayStateEntries ||
                 m_Flags.contains(name) || m_Numbers.contains(name) || m_References.contains(name));
        }

        int Command(std::uint64_t generation, std::string_view sourceId, ManagedCommand command,
                    ManagedActorHandle target, const char* key, const char* text, double x,
                    double y, double z, ManagedActorHandle* result)
        {
            if (generation != m_Generation || m_CurrentScene.empty())
                return 0;

            const ActorHandle handle = target.m_Scene == generation
                                           ? ActorHandle{target.m_Index, target.m_Generation}
                                           : ActorHandle{};
            const std::string_view name = key ? key : "";
            auto* actor = Resolve(handle);
            if (m_PrefabInitializationError)
            {
                // Initialization can edit its own actor and checkpoint state. Structural and
                // cross-actor changes would escape the prefab's rollback on a failing callback.
                if (command == ManagedCommand::DestroyActor || command == ManagedCommand::SpawnPrefab ||
                    command == ManagedCommand::RequestScene || command == ManagedCommand::PrefetchScene ||
                    command == ManagedCommand::CancelPrefetch || command == ManagedCommand::BeginView ||
                    command == ManagedCommand::EndView)
                    return 0;
                if ((command == ManagedCommand::TranslateActor || command == ManagedCommand::SetBlocking ||
                     command == ManagedCommand::PlayAnimation || command == ManagedCommand::SeekAnimation ||
                     command == ManagedCommand::SetHeading) &&
                    (!actor || actor->GetSceneObjectId().ToString() != sourceId))
                    return 0;
            }
            switch (command)
            {
            case ManagedCommand::Player:
                if (!result) return -1;
                *result = Resolve(m_Player) ? ToManaged(m_Player) : ManagedActorHandle{};
                return Resolve(m_Player) != nullptr;
            case ManagedCommand::ReadPosition: {
                if (!result) return -1;
                *result = {};
                if (!actor || !actor->GetRootComponent() || (x != 0 && x != 1 && x != 2)) return 0;
                const auto position = actor->GetActorLocation();
                const double value = x == 0 ? position.X() : x == 1 ? position.Y() : position.Z();
                if (!std::isfinite(value)) return 0;
                result->m_Scene = std::bit_cast<std::uint64_t>(value);
                return 1;
            }
            case ManagedCommand::BeginView: {
                // Views are tied to a nearby live actor, never a saved handle.
                // Keep the player's capsule grounded in the aisle for a safe exit.
                if (!actor || !actor->GetRootComponent() || handle == m_Player || handle == m_Camera ||
                    !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z) || z < 0 || z > 3 ||
                    (m_ViewAnchor.IsValid() && m_ViewAnchor != handle && Resolve(m_ViewAnchor)))
                    return 0;
                const auto delta = actor->GetActorLocation() - StandingEye();
                if (!(delta.Dot(delta) <= m_Settings.m_InteractionDistance * m_Settings.m_InteractionDistance)) return 0;
                m_ViewAnchor = handle;
                m_ViewFraction = z > 0 ? 0 : 1;
                m_ViewDuration = z;
                m_Yaw = std::remainder(x, 360.0);
                m_Pitch = std::clamp(y, -85.0, 85.0);
                return 1;
            }
            case ManagedCommand::EndView:
                if (!actor || m_ViewAnchor != handle) return 0;
                m_ViewAnchor = {};
                return 1;
            case ManagedCommand::HasView:
                return actor && m_ViewAnchor == handle;
            case ManagedCommand::IsAlive:
                return actor != nullptr;
            case ManagedCommand::FindActor:
                if (!result)
                    return -1;
                *result = ToManaged(FindActor(key));
                return result->m_Scene != 0;
            case ManagedCommand::DestroyActor:
                return actor && handle != m_Player && handle != m_Camera &&
                       m_World.DestroyActor(handle);
            case ManagedCommand::TranslateActor:
                if (!actor || !actor->GetRootComponent() || !std::isfinite(x) ||
                    !std::isfinite(y) || !std::isfinite(z))
                    return 0;
                if (const auto newPosition = actor->GetActorLocation() + Vector3(x, y, z);
                    !m_LiveInstances.contains(actor->GetSceneObjectId()) || IsSavablePosition(newPosition))
                    actor->SetActorLocation(newPosition);
                else
                    return 0;
                return 1;
            case ManagedCommand::SetBlocking:
                if (!actor || !m_Queries.SetBlocking(handle, x != 0)) return 0;
                m_Physics.BlockingChanged(handle);
                return 1;
            case ManagedCommand::PrepareForMotion: {
                if (!actor || actor->GetSceneObjectId().ToString() != sourceId) return 0;
                bool found = false;
                actor->ForEachComponent([&](Ant::Scene::ActorComponent& component) {
                    if (auto* mesh = dynamic_cast<Ant::Scene::StaticMeshComponent*>(&component))
                    {
                        mesh->PrepareForMotion();
                        found = true;
                    }
                });
                return found;
            }
            case ManagedCommand::SetLocalMeshRotation: {
                SceneObjectId id;
                if (!actor || !SceneObjectId::TryParse(name, id) ||
                    (x != 0 && x != 1 && x != 2) || !std::isfinite(y) ||
                    actor->GetSceneObjectId().ToString() != sourceId)
                    return 0;
                // A script can articulate its own visual leaves. Roots and parents may
                // also carry collision, the camera or other scripts' reference frames.
                Ant::Scene::StaticMeshComponent* part = nullptr;
                actor->ForEachComponent([&](Ant::Scene::ActorComponent& c) {
                    if (c.GetSceneObjectId() == id)
                        part = dynamic_cast<Ant::Scene::StaticMeshComponent*>(&c);
                });
                if (!part || !part->GetAttachParent() || part->GetAttachChildCount() != 0)
                    return 0;
                auto local = part->GetRelativeTransform();
                const Vector3 axis(x == 0 ? 1.0 : 0.0, x == 1 ? 1.0 : 0.0, x == 2 ? 1.0 : 0.0);
                local.SetRotation(Quaternion::FromAxisAngleDegrees(axis, std::remainder(y, 360.0)));
                part->SetRelativeTransform(local);
                return 1;
            }
            case ManagedCommand::SetHeading: {
                if (!actor || !actor->GetRootComponent() || !std::isfinite(x)) return 0;
                auto transform = actor->GetActorTransform();
                transform.SetRotation(Quaternion::FromAxisAngleDegrees(Vector3::UpVector(), std::remainder(x, 360.0)));
                actor->SetActorTransform(transform);
                return 1;
            }
            case ManagedCommand::PlayAnimation:
            case ManagedCommand::SeekAnimation: {
                if (!actor || name.empty() || !std::isfinite(x) || x < 0) return 0;
                std::vector<std::pair<Ant::Scene::StaticMeshComponent*, std::size_t>> targets;
                bool matched = true;
                actor->ForEachComponent([&](Ant::Scene::ActorComponent& component) {
                    auto* mesh = dynamic_cast<Ant::Scene::StaticMeshComponent*>(&component);
                    if (!mesh || !mesh->HasSkinPlayback()) return;
                    if (const auto clip = mesh->FindSkinClip(name)) targets.emplace_back(mesh, *clip);
                    else matched = false;
                });
                if (!matched || targets.empty()) return 0;
                for (const auto& [mesh, clip] : targets)
                {
                    const bool applied = command == ManagedCommand::SeekAnimation
                        ? mesh->SeekSkinAnimation(clip, x, y != 0)
                        : mesh->CrossFadeSkinAnimation(clip, x);
                    if (!applied) return 0;
                }
                return 1;
            }
            case ManagedCommand::RequestScene: {
                if (m_bDeactivating)
                    return 0;
                const auto status = Request(name);
                if (!status)
                    throw std::runtime_error(status.GetError());
                return 1;
            }
            case ManagedCommand::ReadState: {
                const auto value = m_Flags.find(name);
                return value != m_Flags.end() && value->second;
            }
            case ManagedCommand::WriteState:
                if (!CanWriteState(name))
                    return -1;
                m_Flags.insert_or_assign(std::string(name), x != 0);
                m_Numbers.erase(std::string(name));
                m_References.erase(std::string(name));
                return 1;
            case ManagedCommand::ReadInt32:
            case ManagedCommand::ReadDouble: {
                if (!result)
                    return -1;
                *result = {};
                const auto existing = m_Numbers.find(name);
                if (existing == m_Numbers.end())
                    return 0;
                if (command == ManagedCommand::ReadInt32)
                {
                    const auto* value = std::get_if<std::int32_t>(&existing->second);
                    if (!value)
                        return 0;
                    result->m_Scene = static_cast<std::uint32_t>(*value);
                }
                else
                {
                    const auto* value = std::get_if<double>(&existing->second);
                    if (!value)
                        return 0;
                    result->m_Scene = std::bit_cast<std::uint64_t>(*value);
                }
                return 1;
            }
            case ManagedCommand::WriteInt32:
            case ManagedCommand::WriteDouble: {
                if (!CanWriteState(name) || !std::isfinite(x))
                    return 0;
                const bool isInteger = command == ManagedCommand::WriteInt32;
                if (isInteger && (x < INT32_MIN || x > INT32_MAX || std::trunc(x) != x))
                    return 0;
                const auto value = isInteger ? Private::SavedNumber(static_cast<std::int32_t>(x))
                                             : Private::SavedNumber(x);
                m_Numbers.insert_or_assign(std::string(name), value);
                m_Flags.erase(std::string(name));
                m_References.erase(std::string(name));
                return 1;
            }
            case ManagedCommand::ReadObjectReference: {
                if (!result)
                    return -1;
                *result = {};
                const auto ref = m_References.find(name);
                if (ref != m_References.end())
                {
                    const auto found = FindActor(ref->second.m_Object);
                    const auto owner = m_RegionAccess.m_Owner ? m_RegionAccess.m_Owner(found) : std::nullopt;
                    if (owner.value_or(m_CurrentScene) == ref->second.m_Scene) *result = ToManaged(found);
                }
                return result->m_Scene != 0;
            }
            case ManagedCommand::WriteObjectReference:
                if (!CanWriteState(name))
                    return 0;
                if (!actor && target.m_Scene == 0 && target.m_Index == 0 && target.m_Generation == 0)
                {
                    m_References.erase(std::string(name));
                    return 1;
                }
                if (!actor)
                    return 0;
                m_References.insert_or_assign(std::string(name), Private::SavedObjectReference{
                    m_RegionAccess.m_Owner ? m_RegionAccess.m_Owner(handle).value_or(m_CurrentScene) : m_CurrentScene,
                    actor->GetSceneObjectId()});
                m_Flags.erase(std::string(name));
                m_Numbers.erase(std::string(name));
                return 1;
            case ManagedCommand::SpawnPrefab: {
                if (!result)
                    return -1;
                *result = {};
                auto offset = Vector3(x, y, z);
                if (target.m_Scene != 0)
                {
                    if (!actor || !actor->GetRootComponent())
                        return 0;
                    offset = offset + actor->GetActorLocation();
                }
                *result = ToManaged(SpawnPrefab(sourceId, name, offset));
                return result->m_Scene != 0;
            }
            case ManagedCommand::SaveCheckpoint:
            case ManagedCommand::QueueCheckpoint:
                if (m_bDeactivating)
                    return 0;
                if (m_SaveFile.empty() && !m_bTransient)
                    throw std::runtime_error("set --save to a writable user path");
                // One snapshot per fixed step. A synchronous request always
                // retains its guarantee, even if another script queues a save.
                m_SaveRequested = SaveRequest{std::string(sourceId), command == ManagedCommand::QueueCheckpoint &&
                    (!m_SaveRequested || m_SaveRequested->m_Background)};
                return 1;
            case ManagedCommand::Emit:
                if (name.empty() || name.size() > 128 ||
                    (text && std::string_view(text).size() > 4096))
                    return -1;
                Emit(std::string(name), std::string(sourceId), text ? text : "");
                return 1;
            case ManagedCommand::ShowMessage:
                if (!std::isfinite(x) || x < 0 || x > 60 || !text || std::string_view(text).size() > 4096)
                    return -1;
                m_Message = text;
                m_MessageUntil = m_Steps + static_cast<std::uint64_t>(std::ceil(x / FixedDelta));
                return 1;
            case ManagedCommand::SetPrompt:
                if (!m_bUpdatingPrompt || (text && std::string_view(text).size() > 4096))
                    return -1;
                m_Prompt = text ? text : "";
                return 1;
            case ManagedCommand::RemoveComponent: {
                std::uint64_t instance = 0;
                const auto parsed =
                    std::from_chars(name.data(), name.data() + name.size(), instance);
                if (parsed.ec != std::errc{} || parsed.ptr != name.data() + name.size())
                    return -1;
                const auto binding = std::ranges::find_if(m_Bindings, [&](const Binding& value) {
                    return value.m_Actor == handle && value.m_Backend->GetInstanceId() == instance;
                });
                if (binding == m_Bindings.end() || !actor)
                    return 0;
                m_Removals.emplace_back(binding->m_Actor, binding->m_Component);
                return 1;
            }
            case ManagedCommand::PrefetchScene:
                return Prefetch(name, sourceId);
            case ManagedCommand::CancelPrefetch:
                if (m_Prefetch && m_Prefetch->m_Source == sourceId &&
                    m_Prefetch->m_Scene == CanonicalSceneId(name))
                {
                    CancelActivePrefetch();
                    return 1;
                }
                return 0;
            }
            return -1;
        }

        void Notify(ActorHandle actor, ManagedEvent event, ActorHandle other = {})
        {
            std::vector<Binding> recipients;
            for (const auto& binding : m_Bindings)
                if (binding.m_Actor == actor)
                    recipients.push_back(binding);
            for (const auto& binding : recipients)
            {
                if (Resolve(actor) && m_World.ResolveComponent(actor, binding.m_Component))
                {
                    binding.m_Backend->Notify(event, ToManaged(other));
                }
            }
        }

        void RemoveBindings()
        {
            const auto bindings = std::exchange(m_Bindings, {});
            for (const auto& binding : bindings)
            {
                auto* actor = m_World.ResolveActor(binding.m_Actor);
                if (actor && !actor->IsPendingKill())
                    (void)actor->RemoveComponent(binding.m_Component);
            }
            m_World.EndFrame();
            m_Removals.clear();
        }

        void Deactivate()
        {
            if (m_CurrentScene.empty() || m_bDeactivating)
                return;
            m_bDeactivating = true;
            for (const auto& trigger : m_Triggers)
            {
                Emit("TriggerLeave", trigger.m_Id);
                Notify(trigger.m_Actor, ManagedEvent::TriggerLeave, m_Player);
            }
            m_Triggers.clear();
            CancelActivePrefetch();
            m_Prompt.clear();
            m_Message.clear();
            m_RetiredInstances = SnapshotPrefabInstances();
        }

        void BindManagedComponent(Ant::Scene::Actor& actor, const std::string& type, const std::string& arguments)
        {
            const auto handle = actor.GetHandle();
            const auto id = actor.GetSceneObjectId().ToString();
            auto backend = Ant::MakeShared<ManagedScriptBackend>(
                m_Module, type, arguments, id, ToManaged(handle),
                [this, generation = m_Generation, id](ManagedCommand cmd, ManagedActorHandle target,
                    const char* key, const char* value, double x, double y, double z,
                    ManagedActorHandle* result) {
                    return Command(generation, id, cmd, target, key, value, x, y, z, result);
                },
                [this](std::string message) { ScriptDiagnostic(std::move(message)); });
            auto script = Ant::MakeUnique<ScriptComponent>();
            script->SetScriptName(type);
            script->SetBackend(backend);
            auto* added = actor.AddComponent(std::move(script));
            if (!added)
                throw std::runtime_error("could not register gameplay component " + type + " on " + id);
            m_Bindings.push_back({handle, added->GetHandle(), std::move(backend)});
        }

        static int Bus(std::string_view name)
        {
            return name=="ambient" ? 0 : name=="effects" ? 1 : name=="interface" ? 2 : -1;
        }

        void DescribeMenu()
        {
            for (auto& section : m_Menu.m_Sections)
                for (auto& item : section.m_Items)
                {
                    const auto key=RebindableAction(item.m_Action);
                    const auto bus=Bus(item.m_Action);
                    if (key)
                        item.m_Value=m_ActiveBindings.Describe(*key);
                    else if (item.m_Action=="volume" || bus>=0)
                    {
                        const auto gain=bus<0 ? m_Volume : m_Controls.m_Gains[bus];
                        item.m_Percent=static_cast<int>(std::lround(gain*100));
                        item.m_Value=std::to_string(item.m_Percent)+"%";
                    }
                }
        }

        bool MenuInput(const InputEvent& event)
        {
            using Type=Ant::Application::InputEventType;
            if (!m_Clock.IsPaused() || m_Menu.m_Sections.empty() || !m_bFocused || m_bUiOwner) return false;
            if (event.m_Type!=Type::KeyDown && event.m_Type!=Type::MouseButtonDown) return false;
            if (event.m_Key.m_bIsRepeat) return true;
            const auto key=event.m_Key.m_KeyCode;
            auto& page=m_Menu.m_Sections[m_Menu.m_Section];
            auto& selected=page.m_Items[m_Menu.m_Selected];
            const auto bus=Bus(selected.m_Action);
            m_Menu.m_Message.clear();
            if (m_Menu.m_bListening)
            {
                if (key==0x1b) { m_Menu.m_bListening=false; return true; }
                const auto value=InputToken(event);
                if (!value || *value=="F6" || *value=="Tab" || *value=="Enter" ||
                    std::ranges::any_of(m_ActionDefinitions,[&](const ActionSource& s) {
                        return s.m_Input==*value && s.m_Context==InputContext::Game;
                    }))
                {
                    m_Menu.m_Message="这个键已保留，请换一个";
                    return true;
                }
                auto pending=m_Controls;
                pending.m_Keys[selected.m_Action]=*value;
                if (!ApplyOverrides(m_ProjectBindings,pending,m_ActiveBindings))
                {
                    m_Menu.m_Message="按键冲突或当前动作不支持该设备";
                    return true;
                }
                m_Controls=std::move(pending);
                m_Menu.m_bListening=false;
                m_Input.SetBindings(m_ActiveBindings);
                m_bSettingsDirty=true;
                DescribeMenu();
                Emit("InputRebound",selected.m_Action,*value);
                return true;
            }
            if (key==0x09)
            {
                m_Menu.m_Section=(m_Menu.m_Section+1)%m_Menu.m_Sections.size();
                m_Menu.m_Selected=0;
            }
            else if (key==0x26 || key==0x28)
                m_Menu.m_Selected=(m_Menu.m_Selected+(key==0x26 ? page.m_Items.size()-1 : 1))%page.m_Items.size();
            else if (key==0x25 || key==0x27)
            {
                const auto change=key==0x25 ? -.05 : .05;
                if (bus>=0 || selected.m_Action=="volume")
                {
                    auto& value=bus<0 ? m_Volume : m_Controls.m_Gains[bus];
                    value=std::clamp(value+change,0.,1.);
                    Emit("MixerGain",selected.m_Action,std::to_string(value));
                    m_bSettingsDirty=true;
                }
            }
            else if (key==0x0d)
            {
                if (selected.m_Action=="continue")
                    return false;
                if (selected.m_Action=="reset")
                {
                    m_Controls={};
                    m_ActiveBindings=m_ProjectBindings;
                    m_Input.SetBindings(m_ProjectBindings);
                    m_bSettingsDirty=true;
                }
                else if (RebindableAction(selected.m_Action))
                    m_Menu.m_bListening=true;
            }
            else return false;
            DescribeMenu();
            return true;
        }

        struct AnimatedMesh
        {
            ActorHandle m_Actor;
            ComponentHandle m_Component;
            SceneObjectId m_Id;
            bool m_bNew = true;
        };

        void BindMotion(Ant::Scene::Actor& actor)
        {
            if (m_Motions.empty()) return;
            actor.ForEachComponent([&](Ant::Scene::ActorComponent& component) {
                auto* mesh = dynamic_cast<Ant::Scene::StaticMeshComponent*>(&component);
                if (!mesh || !mesh->GetSkinRig()) return;
                const auto& path = mesh->GetStaticMeshReference().GetPath();
                const auto found = m_Motions.find(path);
                if (found == m_Motions.end()) return;
                const auto bound = found->second.Bind(*mesh->GetSkinRig());
                if (!mesh->BindMotionSet(bound))
                    throw std::runtime_error("cannot bind animation set " + path);
                m_Animated.push_back({actor.GetHandle(),component.GetHandle(),component.GetSceneObjectId()});
            });
        }

        void PreparePoses()
        {
            if (m_Animated.empty()) return;
            std::erase_if(m_Animated,[&](const AnimatedMesh& bound) {
                return !m_World.ResolveComponent(bound.m_Actor,bound.m_Component);
            });
            const auto* camera = Resolve(m_Camera);
            if (!camera) return;
            // Inspection routes animate the camera component relative to the gameplay actor.
            const auto* lens = camera->GetComponent<Ant::Scene::CameraComponent>();
            const auto view = lens ? lens->GetWorldTransform() : camera->GetActorTransform();
            const auto forward = view.GetRotation().RotateVector(Vector3::UnitZ());
            for (auto& binding : m_Animated)
            {
                auto* mesh=dynamic_cast<Ant::Scene::StaticMeshComponent*>(
                    m_World.ResolveComponent(binding.m_Actor,binding.m_Component));
                if (!mesh || !mesh->GetMotionSet() || !mesh->IsActive()) continue;
                if (binding.m_bNew)
                {
                    // Script initialization has selected the current job. Preserve its authority if
                    // the restored job has changed during streaming or a content upgrade.
                    const auto saved=m_AnimationState.find(binding.m_Id);
                    const auto active=mesh->GetPlaybackState();
                    if (saved!=m_AnimationState.end() && active && active->m_Target==saved->second.m_Target)
                    {
                        if (!mesh->RestorePlayback(saved->second))
                            throw std::runtime_error("invalid saved animation for " + binding.m_Id.ToString());
                        ++m_PoseResumes;
                    }
                    binding.m_bNew=false;
                }
                const auto transform=mesh->GetWorldTransform();
                const auto delta=transform.GetPosition()+Vector3::UnitZ()*.9-view.GetPosition();
                const auto distance=delta.LengthSquared();
                const bool outside=delta.Dot(forward)<-1;
                const unsigned stride=distance<6*6 ? 1 : (outside || distance>26*26) ? 4 : distance>14*14 ? 2 : 1;
                std::array<std::optional<double>,2> floors;
                // Query at last pose's foot XY. The floor is converted to mesh space before IK.
                if (distance<12*12)
                {
                    const auto* pose=mesh->GetSkinPose();
                    const auto& feet=mesh->GetMotionSet()->m_Feet;
                    for (std::size_t i=0; pose && i<feet.size() && i<floors.size(); ++i)
                    {
                        const auto joint=feet[i].m_Joint;
                        if (joint>=pose->m_JointPositions.size()) continue;
                        const auto probe=transform.TransformPoint(pose->m_JointPositions[joint]);
                        const auto hit=m_Queries.Raycast(probe+Vector3(0,0,.18), Vector3::DownVector(), .56,
                            static_cast<std::uint8_t>(CollisionKind::Block),binding.m_Actor);
                        if (hit && hit->m_Normal.Z()>=WalkableNormalZ)
                        {
                            const auto local=transform.InverseTransformPoint(hit->m_Point);
                            if (std::abs(local.Z())<.15) floors[i]=local.Z();
                        }
                    }
                }
                mesh->SetPoseBudget(stride,floors);
            }
        }

        void DispatchMotionMarkers()
        {
            for (const auto& binding : m_Animated)
            {
                auto* mesh=dynamic_cast<Ant::Scene::StaticMeshComponent*>(
                    m_World.ResolveComponent(binding.m_Actor,binding.m_Component));
                const auto* actor=Resolve(binding.m_Actor);
                if (!mesh || !actor) continue;
                if (const auto active=mesh->GetPlaybackState())
                    m_AnimationState.insert_or_assign(binding.m_Id,*active);
                const auto& meter=mesh->GetPoseMeter();
                auto& prior=m_PoseMeters[binding.m_Id];
                if (prior.m_Samples > meter.m_Samples || prior.m_Skipped > meter.m_Skipped) prior={};
                m_Totals.m_PoseSamples+=meter.m_Samples-prior.m_Samples;
                m_Totals.m_Skipped+=meter.m_Skipped-prior.m_Skipped;
                m_Totals.m_SampleMilliseconds+=meter.m_SampleMilliseconds-prior.m_SampleMilliseconds;
                prior=meter;
                for (const auto& marker : mesh->TakeMotionEvents())
                {
                    ++m_MotionMarkers;
                    Emit("MotionMarker",actor->GetSceneObjectId().ToString(),marker);
                }
                if (const auto* pose=mesh->GetSkinPose())
                    for (const auto adjustment : pose->m_FootCorrections)
                    {
                        m_MaxIK=std::max(m_MaxIK,std::abs(adjustment));
                        if (std::abs(adjustment)>1e-5) ++m_FootContacts;
                    }
            }
        }

        void BindAuthoredComponents(Ant::Scene::Actor& actor)
        {
            BindMotion(actor);
            for (const auto& binding : ReadManagedBindings(actor, m_ManagedSchema))
                BindManagedComponent(actor, binding.m_DispatchType, binding.m_Arguments);
        }

        void Activate(std::string_view id, std::string_view legacyBindingDigest)
        {
            const auto canonical = CanonicalSceneId(id);
            const auto definition = m_Scenes.find(canonical);
            if (definition == m_Scenes.end())
                throw std::runtime_error("loaded scene lacks gameplay configuration");
            if (canonical == m_CurrentScene)
            {
                if (!m_bDeactivating)
                    throw std::runtime_error("gameplay scene is already active");
                m_bDeactivating = false;
                return;
            }
            if (!m_CurrentScene.empty())
            {
                // The world replacement retired these actors before the new activation.
                m_LiveInstances.clear();
                m_InstanceOrder.clear();
                m_StoredInstances = std::move(m_RetiredInstances);
            }
            if (!m_Bindings.empty())
            {
                // A published replacement has already unregistered its components.
                m_Bindings.clear();
                m_Removals.clear();
            }
            const auto& scene = definition->second;
            const bool useSidecar = scene.UseSidecar(legacyBindingDigest, canonical);
            const auto legacyColliders = useSidecar ? std::span(scene.m_Colliders)
                                                   : std::span<const LegacyGameplayCollider>{};
            const auto legacyComponents = useSidecar ? std::span(scene.m_Components)
                                                    : std::span<const LegacyGameplayComponent>{};
            m_ViewAnchor = {};
            m_Player = FindActor(scene.m_Player);
            m_Camera = FindActor(scene.m_Camera);
            auto* player = Resolve(m_Player);
            auto* camera = Resolve(m_Camera);
            if (!player || !player->GetRootComponent() || !camera || !camera->GetRootComponent() ||
                !camera->GetComponent<Ant::Scene::CameraComponent>())
            {
                throw std::runtime_error("gameplay player or camera actor is invalid");
            }
            std::vector<GameplayCollider> colliders;
            for (const auto& collider : legacyColliders)
            {
                const auto actor = FindActor(collider.m_Actor);
                const auto* target = Resolve(actor);
                if (!target || !target->GetRootComponent())
                    throw std::runtime_error("gameplay collider actor has no root " +
                                             collider.m_Actor.ToString());
                colliders.push_back(
                    {actor, collider.m_Kind, collider.m_Center, collider.m_HalfExtents});
            }
            m_Queries.SetColliders(std::move(colliders));
            if (const auto diagnostics = m_Queries.CollectColliderDiagnostics(); !diagnostics.empty())
                throw std::runtime_error(diagnostics.front());

            m_Settings = scene.m_Settings;
            m_Support = {};
            m_SafeFeet.reset();
            m_PlanarVelocity = {};
            m_Capsule = {player->GetActorLocation(), m_Settings.m_Radius, m_Settings.m_Height};
            m_Yaw = m_Settings.m_Yaw;
            m_Heading = m_Yaw;
            m_ArmFraction = 1;
            m_JumpBuffer = m_GroundGrace = 0;
            m_Pitch = m_Settings.m_Pitch;
            m_VerticalSpeed = 0;
            m_bGrounded = false;
            m_GroundHeightfieldNormal.reset();
            m_bDeactivating = false;
            m_CurrentScene = canonical;
            m_Generation = NextSceneGeneration.fetch_add(1, std::memory_order_relaxed);
            if (canonical == m_PendingScene)
                m_PendingScene.clear();

            RestorePrefabInstances();
            m_Physics.Reset(m_Resume && m_Resume->m_Scene == canonical ?
                std::move(m_Resume->m_Bodies) : Private::SavedBodies{});
            m_Physics.Synchronize(m_World);
            if (m_Resume && m_Resume->m_Scene == canonical)
            {
                m_Capsule.m_Feet = m_Resume->m_Position;
                m_Yaw = m_Resume->m_Yaw;
                m_Pitch = m_Resume->m_Pitch;
                const auto velocity = m_Resume->m_Velocity;
                m_PlanarVelocity = Vector3(velocity.X(), velocity.Y(), 0);
                m_VerticalSpeed = velocity.Z();
                m_Resume.reset();
                m_bRestored = true;
                player->SetActorLocation(m_Capsule.m_Feet);
                Emit("CheckpointRestored", scene.m_Player.ToString());
            }

            m_Animated.clear();
            std::vector<std::pair<ActorHandle, ManagedBinding>> authored;
            m_World.ForEachActor([&](const Ant::Scene::Actor& actor) {
                const auto id = actor.GetSceneObjectId();
                if (actor.IsPendingKill() || m_LiveInstances.contains(id))
                    return;
                if (auto* live = Resolve(actor.GetHandle())) BindMotion(*live);
                for (auto& binding : ReadManagedBindings(actor, m_ManagedSchema))
                {
                    const auto duplicate = std::ranges::find_if(legacyComponents, [&](const auto& entry) {
                        return entry.m_Actor == id &&
                            (entry.m_Type == binding.m_TypeId || entry.m_Type == binding.m_ClrType);
                    });
                    if (duplicate != legacyComponents.end())
                        throw std::runtime_error("managed type " + binding.m_TypeId + " on actor " +
                            id.ToString() + " is defined in both the scene and legacy gameplay bindings");
                    authored.emplace_back(actor.GetHandle(), std::move(binding));
                }
            });
            for (const auto& component : legacyComponents)
            {
                const auto handle = FindActor(component.m_Actor);
                auto* actor = Resolve(handle);
                if (!actor)
                    throw std::runtime_error("gameplay component owner is missing " +
                                             component.m_Actor.ToString());
                BindManagedComponent(*actor, component.m_Type, component.m_Arguments);
            }
            for (const auto& [handle, binding] : authored)
                if (auto* actor = Resolve(handle))
                    BindManagedComponent(*actor, binding.m_DispatchType, binding.m_Arguments);
            UpdateCamera();
            Emit("SceneActivated", canonical);
        }

        [[nodiscard]] Vector3 StandingEye() const noexcept
        {
            return m_Capsule.m_Feet + Vector3::UpVector() * m_Settings.m_EyeHeight;
        }

        [[nodiscard]] Vector3 EyePosition() const noexcept
        {
            const auto standing = StandingEye();
            if (m_ViewAnchor.IsValid())
                if (auto* seat = Resolve(m_ViewAnchor); seat && seat->GetRootComponent())
                {
                    const auto delta = seat->GetActorLocation() - standing;
                    if (delta.Dot(delta) <= m_Settings.m_InteractionDistance * m_Settings.m_InteractionDistance)
                        return standing + delta * (m_ViewFraction * m_ViewFraction * (3.0 - 2.0 * m_ViewFraction));
                }
            return standing;
        }

        void UpdateCamera()
        {
            auto* camera = Resolve(m_Camera);
            if (!camera || !camera->GetRootComponent())
                throw std::runtime_error("gameplay camera was removed");
            const auto yaw = Quaternion::FromAxisAngleDegrees(Vector3::UpVector(), m_Yaw);
            const auto pitch = Quaternion::FromAxisAngleDegrees(Vector3::RightVector(), -m_Pitch);
            const Quaternion cameraBasis(0.5, 0.5, 0.5, 0.5);
            auto transform = camera->GetActorTransform();
            const auto rotation = cameraBasis * pitch * yaw;
            m_CameraPosition = EyePosition();
            if (m_Settings.m_ArmLength > 0 && !m_ViewAnchor.IsValid())
            {
                // Retract immediately against a wall and ease back only when the whole lens clears.
                constexpr double radius = .145;
                const auto offset = rotation.RotateVector(Vector3(m_Settings.m_Shoulder, 0, -m_Settings.m_ArmLength));
                const GameplayCapsule lens{m_CameraPosition - Vector3::UpVector() * radius, radius, radius * 2};
                const auto hit = m_Queries.SweepCapsule(lens, offset, m_Player);
                const double limit = hit ? std::max(0., hit->m_Time - .02 / offset.Length()) : 1.;
                m_ArmFraction = std::min(limit, m_ArmFraction + (1. - m_ArmFraction) * .21);
                m_CameraPosition = m_CameraPosition + offset * m_ArmFraction;
            }
            transform.SetPosition(m_CameraPosition);
            transform.SetRotation(rotation);
            camera->SetActorTransform(transform);
        }

        bool Slide(GameplayCapsule& capsule, Vector3 delta, bool observeWall = false)
        {
            const bool walking = delta.Z() == 0;
            bool canStepUp = false;
            for (int iteration = 0; iteration < 5 && delta.LengthSquared() > 1e-12; ++iteration)
            {
                const auto hit = m_Queries.SweepCapsule(capsule, delta, m_Player);
                if (!hit)
                {
                    capsule.m_Feet = capsule.m_Feet + delta;
                    break;
                }
                const bool steepHeightfield = hit->m_HeightfieldNormal &&
                    hit->m_HeightfieldNormal->Z() < WalkableNormalZ;
                const bool hitWall = steepHeightfield || hit->m_Normal.Z() < WalkableNormalZ;
                canStepUp |= hitWall && !hit->m_HeightfieldNormal;
                if (observeWall && hitWall && !m_LastStep.m_BlockingActor.IsValid())
                {
                    m_LastStep.m_BlockingActor = hit->m_Actor;
                    m_LastStep.m_BlockingNormal = steepHeightfield ? *hit->m_HeightfieldNormal : hit->m_Normal;
                    if (walking && delta.Dot(hit->m_Normal) < 0)
                        (void)m_Physics.Push(hit->m_Actor, -hit->m_Normal, hit->m_Point, 0.45);
                }
                auto slideNormal = hit->m_Normal;
                if (walking && hitWall)
                {
                    // A wall contact doesn't provide a climbing path. A ledge can
                    // still be negotiated by the separate raised step trial.
                    const auto face = steepHeightfield ? *hit->m_HeightfieldNormal : hit->m_Normal;
                    slideNormal = Vector3(face.X(), face.Y(), 0).Normalized();
                    if (slideNormal.IsNearlyZero())
                        slideNormal = hit->m_Normal;
                }
                if (hit->m_Penetration > 0)
                    capsule.m_Feet = capsule.m_Feet + hit->m_Normal * (hit->m_Penetration + ContactSkin);
                else
                    capsule.m_Feet = capsule.m_Feet + (delta * hit->m_Time + slideNormal * ContactSkin);
                delta = delta * (1 - hit->m_Time);
                if (walking && steepHeightfield && delta.Z() > 0)
                    delta = Vector3(delta.X(), delta.Y(), 0);
                const auto intoPlane = delta.Dot(slideNormal);
                if (intoPlane < 0)
                    delta = delta - slideNormal * intoPlane;
            }
            return canStepUp;
        }

        bool SnapToGround(GameplayCapsule& capsule, double distance, std::optional<double> maxStepSurfaceZ = {})
        {
            const Vector3 down(0, 0, -distance);
            const auto hit =
                m_Queries.FindWalkableGround(capsule, distance, WalkableNormalZ, m_Player, maxStepSurfaceZ);
            if (!hit)
                return false;
            const auto correction = hit->m_HeightfieldNormal
                ? hit->m_Normal * hit->m_Penetration +
                    Vector3::UpVector() * (ContactSkin / hit->m_Normal.Z())
                : hit->m_Normal * (hit->m_Penetration + ContactSkin);
            capsule.m_Feet = capsule.m_Feet + (down * hit->m_Time + correction);
            m_GroundHeightfieldNormal = hit->m_HeightfieldNormal;
            m_Support = hit->m_Actor;
            return true;
        }

        void SimulateMovement(const GameplayActions& actions, bool liveInput)
        {
            if (m_ViewAnchor.IsValid())
            {
                const auto* anchor = Resolve(m_ViewAnchor);
                if (actions.m_MoveForward || actions.m_MoveRight || !anchor || !anchor->GetRootComponent())
                    m_ViewAnchor = {};
                else
                {
                    const auto delta = anchor->GetActorLocation() - StandingEye();
                    if (!(delta.Dot(delta) <= m_Settings.m_InteractionDistance * m_Settings.m_InteractionDistance))
                        m_ViewAnchor = {};
                    else if (m_ViewDuration > 0)
                        m_ViewFraction = std::min(1.0, m_ViewFraction + FixedDelta / m_ViewDuration);
                }
            }
            const auto previousYaw = m_Yaw, previousPitch = m_Pitch;
            m_Yaw = std::remainder(m_Yaw + actions.m_LookX * GameplayLookDegreesPerCount, 360.0);
            m_Pitch = std::clamp(m_Pitch - actions.m_LookY * GameplayLookDegreesPerCount, -85.0, 85.0);
            auto* player = Resolve(m_Player);
            if (!player || !player->GetRootComponent())
                throw std::runtime_error("gameplay player was removed");
            m_Capsule.m_Feet = player->GetActorLocation();
            const auto previousFeet = m_Capsule.m_Feet;
            if (m_bGrounded && m_Support.IsValid())
            {
                const auto carry = m_Physics.Travel(m_Support);
                if (carry.LengthSquared() > 1e-16)
                {
                    // Sweep against other obstacles before following a translating platform.
                    const auto barrier = m_Queries.SweepCapsule(m_Capsule, carry, m_Support);
                    const auto fraction = barrier ? std::max(0.0, barrier->m_Time - ContactSkin / carry.Length()) : 1.0;
                    m_LastStep.m_SupportDelta = carry * fraction;
                    m_Capsule.m_Feet = m_Capsule.m_Feet + m_LastStep.m_SupportDelta;
                }
            }

            const auto yaw = Quaternion::FromAxisAngleDegrees(Vector3::UpVector(), m_Yaw);
            const auto direction = Vector3(static_cast<double>(actions.m_MoveForward),
                                           static_cast<double>(actions.m_MoveRight), 0)
                                       .Normalized();
            const auto speed = actions.m_bSprint && m_Settings.m_SprintSpeed > 0 ?
                m_Settings.m_SprintSpeed : m_Settings.m_WalkSpeed;
            const auto desired = yaw.RotateVector(direction) * speed;
            if (m_Settings.m_JumpSpeed > 0)
            {
                // Both windows are measured in fixed steps. A held button never auto-repeats.
                if (actions.m_bJump) m_JumpBuffer = 7;
                if (m_bGrounded) m_GroundGrace = 5;
                if (m_JumpBuffer && m_GroundGrace && !m_ViewAnchor.IsValid())
                {
                    m_VerticalSpeed = m_Settings.m_JumpSpeed;
                    m_bGrounded = false;
                    m_Support = {};
                    m_JumpBuffer = m_GroundGrace = 0;
                    Emit("Jumped", m_Scenes.at(m_CurrentScene).m_Player.ToString());
                }
                if (m_JumpBuffer) --m_JumpBuffer;
                if (m_GroundGrace) --m_GroundGrace;
            }
            if (m_Settings.m_TurnRate > 0 && !desired.IsNearlyZero())
            {
                const auto target = std::atan2(desired.Y(),desired.X()) * (180. / std::acos(-1.));
                const auto step = m_Settings.m_TurnRate * FixedDelta;
                m_Heading = std::remainder(m_Heading + std::clamp(std::remainder(target - m_Heading,360.),-step,step),360.);
                auto transform = player->GetActorTransform();
                transform.SetRotation(Quaternion::FromAxisAngleDegrees(Vector3::UpVector(),m_Heading));
                player->SetActorTransform(transform);
            }
            const auto change = desired - m_PlanarVelocity;
            const auto maximum = m_Settings.m_Acceleration * FixedDelta;
            m_PlanarVelocity = maximum > 0 && change.LengthSquared() > maximum * maximum
                ? m_PlanarVelocity + change.Normalized() * maximum : desired;
            const auto delta = m_Settings.m_Acceleration > 0 ? m_PlanarVelocity * FixedDelta :
                yaw.RotateVector(direction) * (speed * FixedDelta);
            auto walked = m_Capsule;
            const bool canStepUp = Slide(walked, delta, true);
            auto probe = GroundProbe;
            if (m_bGrounded && m_GroundHeightfieldNormal)
            {
                const auto movement = walked.m_Feet - previousFeet;
                const auto horizontal = Vector3(movement.X(), movement.Y(), 0);
                const auto normal = *m_GroundHeightfieldNormal;
                probe += std::max(0.0, horizontal.Dot(normal) / normal.Z());
            }
            if (canStepUp && m_bGrounded && m_Settings.m_StepHeight > 0)
            {
                const auto up = Vector3::UpVector() * m_Settings.m_StepHeight;
                const auto stepTop = m_Capsule.m_Feet.Z() + up.Z();
                if (!m_Queries.SweepCapsule(m_Capsule, up, m_Player))
                {
                    auto raised = m_Capsule;
                    raised.m_Feet = raised.m_Feet + up;
                    (void)Slide(raised, delta);
                    if ((raised.m_Feet - walked.m_Feet).Dot(delta) > ContactSkin * delta.Length() &&
                        SnapToGround(raised, m_Settings.m_StepHeight + GroundProbe, stepTop) &&
                        raised.m_Feet.Z() > m_Capsule.m_Feet.Z() + ContactSkin)
                    {
                        walked = raised;
                        m_LastStep.m_bSteppedUp = true;
                    }
                }
            }
            m_Capsule = walked;
            if (!m_LastStep.m_bSteppedUp)
            {
                m_GroundHeightfieldNormal.reset();
                m_bGrounded = m_VerticalSpeed <= 0 && SnapToGround(m_Capsule, probe);
            }
            if (!m_bGrounded)
            {
                m_VerticalSpeed = std::max(-40.0, m_VerticalSpeed - 9.81 * FixedDelta);
                const auto dz = m_VerticalSpeed * FixedDelta;
                m_bGrounded = dz <= 0 && SnapToGround(m_Capsule, -dz);
                if (!m_bGrounded)
                {
                    const auto z = m_Capsule.m_Feet.Z();
                    (void)Slide(m_Capsule, Vector3(0, 0, dz));
                    if (dz > 0 && m_Capsule.m_Feet.Z() < z + dz - ContactSkin)
                        m_VerticalSpeed = 0;
                }
            }
            if (m_bGrounded)
                m_VerticalSpeed = 0;
            else
                m_Support = {};
            if (m_Physics.Count() != 0)
            {
                // A door or lift may move into an idle capsule. Avoid accumulating an unresolved
                // correction or carrying a player through a low ceiling.
                const auto uncorrected = m_Capsule.m_Feet;
                const bool clear = m_Queries.ResolvePenetration(m_Capsule, m_Capsule.m_Radius, m_Player);
                if (!clear && m_SafeFeet && (*m_SafeFeet - uncorrected).LengthSquared() <= 36)
                {
                    auto safe = m_Capsule;
                    safe.m_Feet = *m_SafeFeet;
                    if (!m_Queries.SweepCapsule(safe, {}, m_Player))
                        m_Capsule = safe;
                }
                if (!m_Capsule.m_Feet.Equals(uncorrected, 1e-9))
                {
                    m_bGrounded = SnapToGround(m_Capsule, GroundProbe);
                    if (!m_bGrounded) m_Support = {};
                    if (!clear)
                    {
                        Emit("PlayerUnstuck", m_Scenes.at(m_CurrentScene).m_Player.ToString());
                        m_VerticalSpeed = 0;
                        m_PlanarVelocity = {};
                    }
                }
                if (clear && m_bGrounded && !m_Physics.CanPush(m_Support) &&
                    !m_Physics.Travel(m_Support).LengthSquared())
                    m_SafeFeet = m_Capsule.m_Feet;
            }
            m_LastStep.m_Support = m_Support;
            m_LastStep.m_Velocity = (m_Capsule.m_Feet - previousFeet) / FixedDelta;
            m_LastStep.m_bGrounded = m_bGrounded;
            if (liveInput)
            {
                if ((actions.m_LookX || actions.m_LookY) && (m_Yaw != previousYaw || m_Pitch != previousPitch))
                    ++m_LiveLookSteps;
                const auto movement = m_Capsule.m_Feet - previousFeet;
                if ((actions.m_MoveForward || actions.m_MoveRight) && movement.Dot(delta) > 1e-8)
                    ++m_LiveMovementSteps;
            }
            player->SetActorLocation(m_Capsule.m_Feet);
        }

        void UpdateTriggers()
        {
            auto previous = std::exchange(m_Triggers, {});
            for (const auto handle : m_Queries.OverlapTriggers(m_Capsule, m_Player))
            {
                if (const auto* actor = Resolve(handle))
                    m_Triggers.push_back({handle, actor->GetSceneObjectId().ToString()});
            }
            for (const auto& trigger : previous)
            {
                if (std::ranges::find(m_Triggers, trigger.m_Actor, &Trigger::m_Actor) ==
                    m_Triggers.end())
                {
                    Emit("TriggerLeave", trigger.m_Id);
                    Notify(trigger.m_Actor, ManagedEvent::TriggerLeave, m_Player);
                }
            }
            for (const auto& trigger : m_Triggers)
            {
                if (std::ranges::find(previous, trigger.m_Actor, &Trigger::m_Actor) ==
                    previous.end())
                {
                    Emit("TriggerEnter", trigger.m_Id);
                    Notify(trigger.m_Actor, ManagedEvent::TriggerEnter, m_Player);
                }
            }
        }

        std::optional<GameplayHit> InteractionHit() const
        {
            const auto direction =
                Quaternion::FromAxisAngleDegrees(Vector3::RightVector(), -m_Pitch)
                    .RotateVector(Vector3::ForwardVector());
            const auto yaw = Quaternion::FromAxisAngleDegrees(Vector3::UpVector(), m_Yaw);
            const auto eyes = EyePosition();
            return m_Queries.Raycast(eyes, yaw.RotateVector(direction),
                                     m_Settings.m_InteractionDistance, InteractRay, m_Player);
        }

        void UpdateInteraction(bool interact)
        {
            m_Prompt.clear();
            const auto hit = InteractionHit();
            if (interact && hit) m_LastStep.m_InteractionRayHit = hit->m_Actor;
            if (hit && hit->m_Kind == CollisionKind::Block && m_Physics.CanPush(hit->m_Actor))
            {
                m_Prompt = m_ActiveBindings.Describe(GameplayBinding::Interact) + "  推动";
                if (interact && m_Physics.Push(hit->m_Actor, hit->m_Point - EyePosition(), hit->m_Point, 1.8))
                {
                    m_LastStep.m_InteractedWith = hit->m_Actor;
                    const auto id = Resolve(hit->m_Actor)->GetSceneObjectId().ToString();
                    Emit("BodyPushed", id);
                    m_SaveRequested = SaveRequest{id, true};
                }
                return;
            }
            if (!hit || hit->m_Kind != CollisionKind::Interact)
                return;
            if (interact)
            {
                m_LastStep.m_InteractedWith = hit->m_Actor;
                Notify(hit->m_Actor, ManagedEvent::Interact, m_Player);
            }
            m_bUpdatingPrompt = true;
            Notify(hit->m_Actor, ManagedEvent::Prompt, m_Player);
            m_bUpdatingPrompt = false;
        }

        struct SaveRequest
        {
            std::string m_Source;
            bool m_Background;
        };
        struct Checkpoint
        {
            std::string m_Source;
            std::uint64_t m_Step;
            Private::GameplaySave m_Snapshot;
        };

        void AdvanceCheckpoints(bool drain)
        {
            // The worker owns a complete snapshot. It never reads actors,
            // scripts or any of the simulation's mutable state.
            while (!m_Saves.empty())
            {
                auto& save = m_Saves.front();
                if (!m_Writer.valid())
                {
                    m_Writer = std::async(std::launch::async, [path = m_SaveFile, snapshot = std::move(save.m_Snapshot)] {
                        const auto start = std::chrono::steady_clock::now();
                        Private::WriteGameplaySave(path, snapshot);
                        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
                    });
                }
                if (!drain && m_Writer.wait_for(std::chrono::milliseconds(0)) != std::future_status::ready)
                    break;
                try
                {
                    const double ms = m_Writer.get();
                    ANT_LOG(LogCheckpoints, Display, "Committed snapshot step={} completed={} writeMs={}",
                        save.m_Step, m_Steps, ms);
                    Emit("CheckpointSaved", save.m_Source);
                }
                catch (const std::exception& e)
                {
                    ANT_LOG(LogCheckpoints, Error, "Checkpoint step={} failed: {}", save.m_Step, e.what());
                    Emit("CheckpointFailed", save.m_Source, e.what());
                    m_SaveError = e.what();
                }
                m_Saves.pop_front();
            }
        }

        void CommitCheckpoint(SaveRequest request)
        {
            if (!m_bTransient)
            {
                Private::GameplaySave snapshot{m_CurrentScene, m_Scenes.at(m_CurrentScene).m_Player,
                    m_Capsule.m_Feet, m_Yaw, m_Pitch, m_Flags, m_Numbers, m_References,
                    SnapshotPrefabInstances(),
                    m_RegionAccess.m_Active ? m_RegionAccess.m_Active() : std::vector<std::string>{}};
                snapshot.m_Bodies = m_Physics.Snapshot();
                snapshot.m_Motions = m_AnimationState;
                if (m_Settings.m_Acceleration > 0 || !snapshot.m_Bodies.empty())
                    snapshot.m_Velocity = m_PlanarVelocity + Vector3(0, 0, m_VerticalSpeed);
                // Bound memory even if a faulty script saves on every tick.
                // Never let a later synchronous commit overtake a queued one.
                if (!request.m_Background || m_Saves.size() >= 4) AdvanceCheckpoints(true);
                if (request.m_Background)
                {
                    m_Saves.push_back({std::move(request.m_Source), m_Steps, std::move(snapshot)});
                    AdvanceCheckpoints(false);
                    return;
                }
                Private::WriteGameplaySave(m_SaveFile, snapshot);
            }
            Emit("CheckpointSaved", std::move(request.m_Source));
        }

        Ant::Status FixedTick()
        {
            const auto provided = std::exchange(m_NextFixedInput, {});
            const auto actions = provided ? *provided : m_Replay.empty() ? m_Input.Sample()
                : m_Replay.at(static_cast<std::size_t>(m_Steps));
            m_LastStep = {};
            m_LastActions=actions;
            if (!m_RecordFile.empty())
                m_Record.push_back(actions);
            ++m_Steps;
            for (const auto& [name,value] : m_ProjectActions.Sample())
            {
                Emit("InputAction", name, std::to_string(value));
                if (name=="Zoom")
                {
                    if (auto* camera=Resolve(m_Camera))
                        if (auto* lens=camera->GetComponent<Ant::Scene::CameraComponent>())
                            lens->SetPerspective(std::clamp(lens->GetFieldOfViewYDegrees()-value*2.,34.,85.),
                                lens->GetAspectRatio(),lens->GetNearClipPlane(),lens->GetFarClipPlane());
                }
            }
            m_Physics.Step(m_World);
            SimulateMovement(actions, !provided && m_Replay.empty());
            for (const auto& binding : m_Bindings)
            {
                binding.m_Backend->SetInput({actions.m_MoveForward, actions.m_MoveRight,
                                             actions.m_LookX, actions.m_LookY,
                                             actions.m_bInteract ? 1u : 0u,
                                             (actions.m_bJump ? ManagedInput::Jump : 0u) |
                                             (actions.m_bSprint ? ManagedInput::Sprint : 0u) |
                                             (m_bGrounded ? ManagedInput::Grounded : 0u)});
            }
            PreparePoses();
            m_World.Tick(FixedDelta);
            DispatchMotionMarkers();
            if (const auto diagnostics = m_Queries.CollectColliderDiagnostics(); !diagnostics.empty())
                return Ant::Status::Failure(diagnostics.front());
            UpdateTriggers();
            UpdateInteraction(actions.m_bInteract);
            UpdateCamera();
            for (const auto& [owner, component] : std::exchange(m_Removals, {}))
            {
                if (auto* actor = Resolve(owner))
                    (void)actor->RemoveComponent(component);
            }
            m_World.EndFrame();
            if (std::erase_if(m_LiveInstances, [&](const auto& entry) {
                return m_World.ResolveActor(entry.second.m_Handle) == nullptr;
            }) != 0)
                std::erase_if(m_InstanceOrder, [&](const auto id) { return !m_LiveInstances.contains(id); });
            std::erase_if(m_Bindings, [&](const Binding& binding) {
                return !Resolve(binding.m_Actor) ||
                       !m_World.ResolveComponent(binding.m_Actor, binding.m_Component);
            });
            UpdateTriggers();
            if (!m_Error.empty())
                return Ant::Status::Failure(m_Error);
            if (auto save = std::exchange(m_SaveRequested, {}))
                CommitCheckpoint(std::move(*save));
            return Ant::Status::Success();
        }

        bool ReplayFinished() const
        {
            return !m_Replay.empty() && m_Steps >= m_Replay.size() && m_PendingScene.empty();
        }

        Ant::Scene::World& m_World;
        GameplayQueries m_Queries;
        Private::GameplayPhysics m_Physics;
        Private::MotionSources m_Motions;
        Private::MotionSnapshots m_AnimationState;
        std::vector<AnimatedMesh> m_Animated;
        std::uint64_t m_PoseResumes=0, m_MotionMarkers=0, m_FootContacts=0;
        double m_MaxIK=0;
        AnimationSummary m_Totals;
        std::map<SceneObjectId,Ant::Scene::StaticMeshComponent::PoseMeter> m_PoseMeters;
        ActorHandle m_Support{};
        std::optional<Vector3> m_SafeFeet;
        Vector3 m_PlanarVelocity{};
        std::filesystem::path m_SaveFile;
        std::filesystem::path m_RecordFile;
        std::filesystem::path m_SettingsFile;
        SceneRequest m_SceneRequest;
        SceneRequest m_PrefetchRequest;
        PrefetchCancellation m_CancelPrefetch;
        PrefabSource m_PrefabSource;
        RegionAccess m_RegionAccess;
        std::optional<ScenePrefetch> m_Prefetch;
        Private::SceneDefinitions m_Scenes;
        Ant::SharedPtr<const ManagedScriptModule> m_Module;
        ManagedComponentSchema m_ManagedSchema;
        std::optional<Private::GameplaySave> m_Resume;
        std::vector<std::string> m_SavedRegions;
        std::optional<SaveRequest> m_SaveRequested;
        std::deque<Checkpoint> m_Saves;
        std::future<double> m_Writer;
        std::string m_SaveError;
        Private::StateFlags m_Flags;
        Private::SavedNumbers m_Numbers;
        Private::SavedReferences m_References;
        std::vector<Private::SavedPrefabInstance> m_StoredInstances;
        std::vector<Private::SavedPrefabInstance> m_RetiredInstances;
        std::map<SceneObjectId, LiveInstance> m_LiveInstances;
        std::vector<SceneObjectId> m_InstanceOrder;
        std::vector<Binding> m_Bindings;
        std::vector<std::pair<ActorHandle, ComponentHandle>> m_Removals;
        std::vector<Trigger> m_Triggers;
        static constexpr std::size_t RetainedEvents = 4096, MaxEventsPerFrame = 4096;
        std::uint64_t m_DiscardedEvents = 0;
        std::vector<GameplayEvent> m_Events;
        std::vector<GameplayActions> m_Replay;
        std::vector<GameplayActions> m_Record;
        std::size_t m_FrameStart = 0;
        std::size_t m_NextFrameStart = 0;
        std::string m_CurrentScene;
        std::string m_PendingScene;
        std::string m_Prompt;
        std::string m_Message;
        std::uint64_t m_MessageUntil = 0;
        std::string m_Error;
        std::string* m_PrefabInitializationError = nullptr;
        ActorHandle m_Player;
        ActorHandle m_Camera;
        ActorHandle m_ViewAnchor{};
        double m_ViewFraction = 0, m_ViewDuration = 0;
        Private::PlayerSettings m_Settings;
        GameplayCapsule m_Capsule;
        std::optional<Vector3> m_GroundHeightfieldNormal;
        GameplayInputRouter m_Input;
        GameplayInputBindings m_ProjectBindings,m_ActiveBindings;
        ProjectActions m_ProjectActions;
        std::vector<ActionSource> m_ActionDefinitions;
        bool m_bFocused=true, m_bUiOwner=false;
        UserControls m_Controls;
        GameMenu m_Menu;
        std::optional<GameplayActions> m_NextFixedInput;
        GameplayStepObservation m_LastStep;
        GameplayActions m_LastActions;
        std::uint64_t m_LiveMovementSteps = 0, m_LiveLookSteps = 0;
        GameplayClock m_Clock;
        double m_Yaw = 0;
        double m_Pitch = 0;
        double m_VerticalSpeed = 0;
        Vector3 m_CameraPosition{};
        double m_ArmFraction = 1;
        double m_Heading = 0;
        unsigned m_GroundGrace = 0, m_JumpBuffer = 0;
        double m_Volume = 1;
        std::uint64_t m_Generation = 0;
        std::uint64_t m_Steps = 0;
        bool m_bGrounded = false;
        bool m_bDeactivating = false;
        bool m_bUpdatingPrompt = false;
        bool m_bRestored = false;
        bool m_bFinished = false;
        bool m_bTransient = false;
        bool m_bSettingsDirty = false;
    };

    GameplaySession::GameplaySession(Ant::Scene::World& world,
                                     const std::filesystem::path& packageRoot,
                                     const GameplayOptions& options, SceneRequest sceneRequest,
                                     SceneRequest prefetchRequest,
                                     PrefetchCancellation cancelPrefetch, PrefabSource prefabSource,
                                     RegionAccess regionAccess,
                                     const Ant::Asset::IRenderAssetResolver* collisionAssets)
        : m_State(Ant::MakeUnique<State>(world, packageRoot, options, std::move(sceneRequest),
                                          std::move(prefetchRequest), std::move(cancelPrefetch),
                                          std::move(prefabSource), std::move(regionAccess), collisionAssets))
    {
    }

    GameplaySession::~GameplaySession()
    {
        try { m_State->AdvanceCheckpoints(true); }
        catch (...) {}
        try
        {
            m_State->Deactivate();
        }
        catch (...)
        {
        }
        try
        {
            m_State->RemoveLivePrefabInstances();
            m_State->RemoveBindings();
        }
        catch (...)
        {
        }
    }

    Ant::Status GameplaySession::ActivateScene(std::string_view sceneId, std::string_view legacyBindingDigest)
    try
    {
        m_State->Activate(sceneId, legacyBindingDigest);
        return CheckScripts();
    }
    catch (const std::exception& error)
    {
        return Ant::Status::Failure(error.what());
    }

    void GameplaySession::DeactivateScene()
    {
        m_State->Deactivate();
    }

    Ant::Status GameplaySession::RequestResumeScene()
    {
        return m_State->m_Resume ? m_State->Request(m_State->m_Resume->m_Scene)
                                 : Ant::Status::Success();
    }

    std::vector<std::string> GameplaySession::TakeSavedRegions()
    {
        if (m_State->m_Resume) return {};
        return std::exchange(m_State->m_SavedRegions, {});
    }

    void GameplaySession::BindRegionActor(Ant::Scene::Actor& actor)
    {
        m_State->BindAuthoredComponents(actor);
    }

    void GameplaySession::ValidateRegionActor(const Ant::Scene::Actor& actor) const
    {
        if (m_State->m_PrefabInitializationError && !m_State->m_PrefabInitializationError->empty())
            throw std::runtime_error(*m_State->m_PrefabInitializationError);
        actor.ForEachComponent(ValidateNativeCollider);
    }

    std::vector<Ant::Scene::ActorHandle> GameplaySession::PublishRegion(
        const std::function<std::vector<Ant::Scene::ActorHandle>()>& publish)
    {
        return m_State->InitializePrefabs(publish);
    }

    void GameplaySession::PruneRegionActors()
    {
        m_State->m_Physics.Prune(m_State->m_World);
        std::erase_if(m_State->m_Bindings, [&](const auto& binding) {
            return !m_State->m_World.ResolveComponent(binding.m_Actor, binding.m_Component);
        });
    }

    Ant::Status GameplaySession::Tick(double renderDelta)
    try
    {
        auto& state = *m_State;
        if (state.m_NextFrameStart >= 2 * State::RetainedEvents)
        {
            const auto retired = state.m_NextFrameStart - State::RetainedEvents;
            state.m_Events.erase(state.m_Events.begin(), state.m_Events.begin() + static_cast<std::ptrdiff_t>(retired));
            state.m_NextFrameStart -= retired;
            state.m_DiscardedEvents += retired;
        }
        state.m_FrameStart = state.m_NextFrameStart;
        state.AdvanceCheckpoints(false);
        if (!state.m_PendingScene.empty() || state.ReplayFinished())
        {
            state.m_NextFrameStart = state.m_Events.size();
            return CheckScripts();
        }

        if (!state.m_Clock.AddFrame(renderDelta))
            return Ant::Status::Failure("invalid gameplay frame delta");
        while (!state.ReplayFinished() && state.m_PendingScene.empty() &&
               state.m_Clock.ConsumeStep())
        {
            if (auto status = state.FixedTick(); !status)
                return status;
        }
        state.m_NextFrameStart = state.m_Events.size();
        return CheckScripts();
    }
    catch (const std::exception& error)
    {
        return Ant::Status::Failure(error.what());
    }

    Ant::Status GameplaySession::Finish()
    try
    {
        auto& state = *m_State;
        if (!std::exchange(state.m_bFinished, true))
        {
            state.AdvanceCheckpoints(true);
            state.Deactivate();
            state.RemoveLivePrefabInstances();
            state.RemoveBindings();
            if (state.m_bSettingsDirty && !state.m_SettingsFile.empty())
                Private::WriteGameplayUserSettings(state.m_SettingsFile, {state.m_Volume,state.m_Controls});
            if (!state.m_RecordFile.empty() && !state.m_Record.empty())
                Private::WriteGameplayRecording(state.m_RecordFile, state.m_Record);
        }
        if (!state.m_SaveError.empty()) return Ant::Status::Failure(state.m_SaveError);
        return CheckScripts();
    }
    catch (const std::exception& error)
    {
        return Ant::Status::Failure(error.what());
    }

    Ant::Status GameplaySession::CheckScripts() const
    {
        const auto& error = m_State->m_Error;
        return error.empty() ? Ant::Status::Success() : Ant::Status::Failure(error);
    }

    Ant::Status GameplaySession::SetNextFixedInput(GameplayActions input)
    {
        if (!m_State->m_Replay.empty() || m_State->m_bFinished)
            return Ant::Status::Failure("fixed-step input is unavailable during replay or after play");
        if (input.m_MoveForward < -1 || input.m_MoveForward > 1 || input.m_MoveRight < -1 || input.m_MoveRight > 1 ||
            input.m_LookX < -32768 || input.m_LookX > 32767 || input.m_LookY < -32768 || input.m_LookY > 32767)
            return Ant::Status::Failure("fixed-step action is outside gameplay input limits");
        m_State->m_NextFixedInput = input;
        return Ant::Status::Success();
    }

    bool GameplaySession::HandleInput(const InputEvent& event, GameplayInputFeedback* feedback)
    {
        auto& state = *m_State;
        using Type=Ant::Application::InputEventType;
        if (feedback) *feedback=GameplayInputFeedback::None;
        if (event.m_Type==Type::FocusLost || event.m_Type==Type::FocusGained)
        {
            state.m_bFocused=event.m_Type==Type::FocusGained;
            state.m_Menu.m_bListening=false;
        }
        if (state.MenuInput(event)) return true;
        if (state.m_bFocused && !state.m_bUiOwner && IsPaused() && !state.m_Menu.m_Sections.empty() &&
            event.m_Type==Type::KeyDown && event.m_Key.m_KeyCode==0x0d && !event.m_Key.m_bIsRepeat)
        {
            SetPaused(false);
            return true;
        }
        if (state.m_ProjectActions.Handle(event))
        {
            if (IsPaused())
                for (const auto& [name,value] : state.m_ProjectActions.Sample())
                    state.Emit("MenuAction", name, std::to_string(value));
            return true;
        }
        const auto response = state.m_Input.Handle(event);
        if (feedback)
            *feedback = state.m_Replay.empty() ? response.m_Feedback : GameplayInputFeedback::None;
        switch (response.m_Control)
        {
        case GameplayControl::Pause:
            SetPaused(!state.m_Clock.IsPaused());
            break;
        case GameplayControl::SingleStep:
            RequestSingleStep();
            break;
        case GameplayControl::VolumeUp:
            SetVolume(state.m_Volume + 0.1);
            break;
        case GameplayControl::VolumeDown:
            SetVolume(state.m_Volume - 0.1);
            break;
        case GameplayControl::None:
            break;
        }
        return response.m_bHandled;
    }

    void GameplaySession::SetUiInputCapture(bool captured)
    {
        m_State->m_bUiOwner=captured;
        m_State->m_Input.SetUiCaptured(captured);
        m_State->m_ProjectActions.SetContext(captured || m_State->m_bTransient ? InputContext::EditorPlay :
            IsPaused()?InputContext::Menu:InputContext::Game);
    }

    void GameplaySession::SetPaused(bool paused)
    {
        auto& state = *m_State;
        if (!state.m_Clock.SetPaused(paused))
            return;
        state.m_Input.SetPaused(paused);
        state.m_ProjectActions.SetContext(paused ? InputContext::Menu :
            state.m_bTransient || state.m_bUiOwner ? InputContext::EditorPlay : InputContext::Game);
        state.m_Menu.m_bListening=false;
        state.m_Menu.m_Message.clear();
        if (paused)
        {
            state.m_Menu.m_Selected=state.m_Menu.m_Section=0;
            state.DescribeMenu();
        }
        state.Emit("PauseChanged", {}, paused ? "paused" : "running");
    }

    void GameplaySession::RequestSingleStep()
    {
        m_State->m_Clock.RequestSingleStep();
    }

    void GameplaySession::SetVolume(double value)
    {
        if (!std::isfinite(value))
            return;
        auto& state = *m_State;
        value = std::clamp(value, 0.0, 1.0);
        if (std::exchange(state.m_Volume, value) != value)
        {
            state.m_bSettingsDirty = true;
            state.DescribeMenu();
            state.Emit("VolumeChanged", {}, std::to_string(value));
        }
    }

    const GameMenu& GameplaySession::GetMenu() const noexcept { return m_State->m_Menu; }
    const UserControls& GameplaySession::GetUserControls() const noexcept { return m_State->m_Controls; }
    std::optional<Vector3> GameplaySession::GetEmitterPosition(std::string_view owner) const
    {
        SceneObjectId id;
        if (!SceneObjectId::TryParse(owner,id)) return {};
        const auto actor=m_State->m_World.GetSceneObjectRegistry().ResolveActor(id);
        if (!actor.IsResolved() || actor.m_Actor->IsPendingKill() || !actor.m_Actor->GetRootComponent()) return {};
        return actor.m_Actor->GetActorLocation();
    }
    std::string GameplaySession::GetBindingName(GameplayBinding binding) const
    {
        return m_State->m_ActiveBindings.Describe(binding);
    }

    bool GameplaySession::IsPaused() const noexcept
    {
        return m_State->m_Clock.IsPaused();
    }
    double GameplaySession::GetVolume() const noexcept
    {
        return m_State->m_Volume;
    }
    std::string_view GameplaySession::GetPrompt() const noexcept
    {
        if (!m_State->m_Message.empty() && m_State->m_Steps < m_State->m_MessageUntil)
            return m_State->m_Message;
        return m_State->m_Prompt;
    }
    std::span<const GameplayEvent> GameplaySession::GetEvents() const noexcept
    {
        return std::span<const GameplayEvent>(m_State->m_Events).subspan(m_State->m_FrameStart);
    }
    std::uint64_t GameplaySession::GetDiscardedEventCount() const noexcept { return m_State->m_DiscardedEvents; }

    std::span<const GameplayEvent> GameplaySession::GetEventHistory() const noexcept
    {
        return m_State->m_Events;
    }
    const GameplayQueries& GameplaySession::GetQueries() const noexcept
    {
        return m_State->m_Queries;
    }

    GameplaySnapshot GameplaySession::GetSnapshot(bool readManagedCount) const
    {
        const auto& state = *m_State;
        return {state.m_Steps,     state.m_CurrentScene,  state.m_Capsule.m_Feet,
                state.m_Yaw,       state.m_Pitch,         readManagedCount ? GetLiveManagedComponentCount() : 0,
                state.m_bRestored, state.ReplayFinished(), state.m_LiveMovementSteps, state.m_LiveLookSteps,
                state.m_CameraPosition, state.m_Heading, state.m_bGrounded};
    }

    std::size_t GameplaySession::GetLiveManagedComponentCount() const noexcept
    {
        return m_State->m_Module->GetLiveComponentCount();
    }

    GameplayStepObservation GameplaySession::GetLastStepObservation() const noexcept { return m_State->m_LastStep; }

    std::vector<GameplayBodyObservation> GameplaySession::GetPhysicsBodies() const
    {
        std::vector<GameplayBodyObservation> result;
        for (const auto& [id, saved] : m_State->m_Physics.Snapshot())
        {
            const auto& state = saved.m_State;
            result.push_back({id, state.m_Pose.m_Position, state.m_LinearVelocity, state.m_Pose.m_Rotation,
                              state.m_bSleeping, saved.m_bKinematic, m_State->m_Physics.IsResident(id)});
        }
        return result;
    }

    Vector3 GameplaySession::GetPlayerEyePosition() const noexcept
    {
        return m_State->EyePosition();
    }

    std::optional<GameplayHit> GameplaySession::GetInteractionHit() const { return m_State->InteractionHit(); }

    bool GameplaySession::CanPush(ActorHandle actor) const { return m_State->m_Physics.CanPush(actor); }

    AnimationSummary GameplaySession::GetAnimationSummary() const
    {
        auto result=m_State->m_Totals;
        result.m_Contacts=m_State->m_FootContacts;
        result.m_Markers=m_State->m_MotionMarkers;
        result.m_Resumed=m_State->m_PoseResumes;
        result.m_MaxCorrection=m_State->m_MaxIK;
        for (const auto& binding : m_State->m_Animated)
        {
            const auto* mesh=dynamic_cast<const Ant::Scene::StaticMeshComponent*>(
                m_State->m_World.ResolveComponent(binding.m_Actor,binding.m_Component));
            if (mesh && mesh->GetMotionSet() && mesh->GetSkinRig())
            {
                ++result.m_Active;
                result.m_Joints+=mesh->GetSkinRig()->m_Joints.size();
            }
        }
        return result;
    }

    GameplayActions GameplaySession::GetLastActions() const noexcept { return m_State->m_LastActions; }
    GameplayCapsule GameplaySession::GetPlayerCapsule() const noexcept { return m_State->m_Capsule; }

    const std::filesystem::path& GameplaySession::GetManagedHostPath() const noexcept
    {
        return m_State->m_Module->GetHostPath();
    }

    const std::filesystem::path& GameplaySession::GetManagedDotnetRoot() const noexcept
    {
        return m_State->m_Module->GetDotnetRoot();
    }

    std::string_view GameplaySession::GetManagedRuntime() const noexcept
    {
        return m_State->m_Module->GetRuntimeDescription();
    }
} // namespace Ant::Game
