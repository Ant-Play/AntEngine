#include "GameplaySession.h"

#include "Actor.h"
#include "AssetId.h"
#include "CameraComponent.h"
#include "GameplayActions.h"
#include "GameplayClock.h"
#include "GameplayData.h"
#include "InputEvent.h"
#include "ManagedScriptBackend.h"
#include "RuntimePackage.h"
#include "SceneObjectRegistry.h"
#include "ScriptComponent.h"
#include "World.h"

#include <algorithm>
#include <atomic>
#include <charconv>
#include <cmath>
#include <cwchar>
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

        constexpr double FixedDelta = GameplayClock::StepSeconds;
        constexpr double GroundProbe = 0.065;
        constexpr double ContactSkin = 0.001;
        constexpr double WalkableNormalZ = 0.65;
        constexpr double LookDegreesPerCount = 0.12;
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

        State(Ant::Scene::World& world, const std::filesystem::path& packageRoot,
              const GameplayOptions& options, SceneRequest sceneRequest,
              SceneRequest prefetchRequest, PrefetchCancellation cancelPrefetch)
            : m_World(world), m_Queries(world),
              m_RecordFile(options.m_bTransient ? std::filesystem::path{} : options.m_RecordFile),
              m_SceneRequest(std::move(sceneRequest)),
              m_PrefetchRequest(std::move(prefetchRequest)),
              m_CancelPrefetch(std::move(cancelPrefetch)), m_bTransient(options.m_bTransient)
        {
            auto configuration =
                Private::ReadGameplayConfig(ResolveRuntimeFile(packageRoot, GameplayConfigPath));
            m_Scenes = std::move(configuration.m_Scenes);
            m_Input.SetBindings(configuration.m_Input);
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
                    m_Volume = Private::ReadGameplayUserSettings(settings).m_Volume;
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
                m_Module = Ant::MakeShared<ManagedScriptModule>(module->m_Assembly, module->m_RuntimeConfig, packageRoot);
            }
            else
            {
                const auto files = ReadGameplayModuleFiles(packageRoot);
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
                m_Resume = Private::ReadGameplaySave(m_SaveFile, m_Scenes);
                m_Flags = m_Resume->m_Flags;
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
            if (m_Error.empty())
                m_Error = std::move(message);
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
            switch (command)
            {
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
                actor->SetActorLocation(actor->GetActorLocation() + Vector3(x, y, z));
                return 1;
            case ManagedCommand::SetBlocking:
                return actor && m_Queries.SetBlocking(handle, x != 0);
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
                if (name.empty() || name.size() > 256 ||
                    (m_Flags.size() >= 2048 && !m_Flags.contains(name)))
                    return -1;
                m_Flags.insert_or_assign(std::string(name), x != 0);
                return 1;
            case ManagedCommand::SaveCheckpoint:
                if (m_bDeactivating)
                    return 0;
                if (m_SaveFile.empty() && !m_bTransient)
                    throw std::runtime_error("set --save to a writable user path");
                m_SaveRequested = std::string(sourceId);
                return 1;
            case ManagedCommand::Emit:
                if (name.empty() || name.size() > 128 ||
                    (text && std::string_view(text).size() > 4096))
                    return -1;
                Emit(std::string(name), std::string(sourceId), text ? text : "");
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
            for (const auto& binding : m_Bindings)
            {
                if (binding.m_Actor == actor && Resolve(actor) &&
                    m_World.ResolveComponent(actor, binding.m_Component))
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
        }

        void Activate(std::string_view id)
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
            if (!m_Bindings.empty())
            {
                // A published replacement has already unregistered its components.
                m_Bindings.clear();
                m_Removals.clear();
            }
            const auto& scene = definition->second;
            m_Player = FindActor(scene.m_Player);
            m_Camera = FindActor(scene.m_Camera);
            auto* player = Resolve(m_Player);
            auto* camera = Resolve(m_Camera);
            if (!player || !player->GetRootComponent() || !camera || !camera->GetRootComponent() ||
                !camera->GetComponent<Ant::Scene::CameraComponent>())
            {
                throw std::runtime_error("gameplay player or camera actor is invalid");
            }
            m_Settings = scene.m_Settings;
            m_Capsule = {player->GetActorLocation(), m_Settings.m_Radius, m_Settings.m_Height};
            m_Yaw = m_Settings.m_Yaw;
            m_Pitch = m_Settings.m_Pitch;
            m_VerticalSpeed = 0;
            m_bGrounded = false;
            m_bDeactivating = false;
            m_CurrentScene = canonical;
            m_Generation = NextSceneGeneration.fetch_add(1, std::memory_order_relaxed);
            if (canonical == m_PendingScene)
                m_PendingScene.clear();

            std::vector<GameplayCollider> colliders;
            for (const auto& collider : scene.m_Colliders)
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

            if (m_Resume && m_Resume->m_Scene == canonical)
            {
                m_Capsule.m_Feet = m_Resume->m_Position;
                m_Yaw = m_Resume->m_Yaw;
                m_Pitch = m_Resume->m_Pitch;
                m_Resume.reset();
                m_bRestored = true;
                player->SetActorLocation(m_Capsule.m_Feet);
                Emit("CheckpointRestored", scene.m_Player.ToString());
            }

            for (const auto& component : scene.m_Components)
            {
                const auto handle = FindActor(component.m_Actor);
                auto* actor = Resolve(handle);
                if (!actor)
                    throw std::runtime_error("gameplay component owner is missing " +
                                             component.m_Actor.ToString());
                auto backend = Ant::MakeShared<ManagedScriptBackend>(
                    m_Module, component.m_Type, component.m_Arguments, component.m_Actor.ToString(),
                    ToManaged(handle),
                    [this, generation = m_Generation, id = component.m_Actor.ToString()](
                        ManagedCommand cmd, ManagedActorHandle target, const char* key,
                        const char* text, double x, double y, double z,
                        ManagedActorHandle* result) {
                        return Command(generation, id, cmd, target, key, text, x, y, z, result);
                    },
                    [this](std::string message) { ScriptDiagnostic(std::move(message)); });
                auto script = Ant::MakeUnique<Ant::Script::ScriptComponent>();
                script->SetScriptName(component.m_Type);
                script->SetBackend(backend);
                auto* added = actor->AddComponent(std::move(script));
                if (!added)
                    throw std::runtime_error("could not register gameplay component " +
                                             component.m_Type);
                m_Bindings.push_back({handle, added->GetHandle(), std::move(backend)});
            }
            UpdateCamera();
            Emit("SceneActivated", canonical);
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
            transform.SetPosition(m_Capsule.m_Feet + Vector3::UpVector() * m_Settings.m_EyeHeight);
            transform.SetRotation(cameraBasis * pitch * yaw);
            camera->SetActorTransform(transform);
        }

        bool Slide(GameplayCapsule& capsule, Vector3 delta)
        {
            bool hitWall = false;
            for (int iteration = 0; iteration < 5 && delta.LengthSquared() > 1e-12; ++iteration)
            {
                const auto hit = m_Queries.SweepCapsule(capsule, delta, m_Player);
                if (!hit)
                {
                    capsule.m_Feet = capsule.m_Feet + delta;
                    break;
                }
                hitWall |= hit->m_Normal.Z() < WalkableNormalZ;
                if (hit->m_Penetration > 0)
                    capsule.m_Feet = capsule.m_Feet + hit->m_Normal * (hit->m_Penetration + ContactSkin);
                else
                    capsule.m_Feet = capsule.m_Feet + (delta * hit->m_Time + hit->m_Normal * ContactSkin);
                delta = delta * (1 - hit->m_Time);
                const auto intoPlane = delta.Dot(hit->m_Normal);
                if (intoPlane < 0)
                    delta = delta - hit->m_Normal * intoPlane;
            }
            return hitWall;
        }

        bool SnapToGround(GameplayCapsule& capsule, double distance)
        {
            const Vector3 down(0, 0, -distance);
            const auto hit = m_Queries.SweepCapsule(capsule, down, m_Player);
            if (!hit || hit->m_Normal.Z() < WalkableNormalZ)
                return false;
            capsule.m_Feet = capsule.m_Feet +
                (down * hit->m_Time + hit->m_Normal * (hit->m_Penetration + ContactSkin));
            return true;
        }

        void SimulateMovement(const GameplayActions& actions)
        {
            m_Yaw = std::remainder(m_Yaw + actions.m_LookX * LookDegreesPerCount, 360.0);
            m_Pitch = std::clamp(m_Pitch - actions.m_LookY * LookDegreesPerCount, -85.0, 85.0);
            auto* player = Resolve(m_Player);
            if (!player || !player->GetRootComponent())
                throw std::runtime_error("gameplay player was removed");
            m_Capsule.m_Feet = player->GetActorLocation();

            const auto yaw = Quaternion::FromAxisAngleDegrees(Vector3::UpVector(), m_Yaw);
            const auto direction = Vector3(static_cast<double>(actions.m_MoveForward),
                                           static_cast<double>(actions.m_MoveRight), 0)
                                       .Normalized();
            const auto delta = yaw.RotateVector(direction) * (m_Settings.m_WalkSpeed * FixedDelta);
            auto walked = m_Capsule;
            const bool hitWall = Slide(walked, delta);
            if (hitWall && m_bGrounded && m_Settings.m_StepHeight > 0)
            {
                const auto up = Vector3::UpVector() * m_Settings.m_StepHeight;
                if (!m_Queries.SweepCapsule(m_Capsule, up, m_Player))
                {
                    auto raised = m_Capsule;
                    raised.m_Feet = raised.m_Feet + up;
                    (void)Slide(raised, delta);
                    if ((raised.m_Feet - walked.m_Feet).Dot(delta) > ContactSkin * delta.Length() &&
                        SnapToGround(raised, m_Settings.m_StepHeight + GroundProbe))
                        walked = raised;
                }
            }
            m_Capsule = walked;
            m_bGrounded = SnapToGround(m_Capsule, GroundProbe);
            if (!m_bGrounded)
            {
                m_VerticalSpeed = std::max(-40.0, m_VerticalSpeed - 9.81 * FixedDelta);
                m_bGrounded = SnapToGround(m_Capsule, -m_VerticalSpeed * FixedDelta);
                if (!m_bGrounded)
                    (void)Slide(m_Capsule, Vector3(0, 0, m_VerticalSpeed * FixedDelta));
            }
            if (m_bGrounded)
                m_VerticalSpeed = 0;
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

        void UpdateInteraction(bool interact)
        {
            m_Prompt.clear();
            const auto direction =
                Quaternion::FromAxisAngleDegrees(Vector3::RightVector(), -m_Pitch)
                    .RotateVector(Vector3::ForwardVector());
            const auto yaw = Quaternion::FromAxisAngleDegrees(Vector3::UpVector(), m_Yaw);
            const auto eyes = m_Capsule.m_Feet + Vector3::UpVector() * m_Settings.m_EyeHeight;
            const auto hit =
                m_Queries.Raycast(eyes, yaw.RotateVector(direction),
                                  m_Settings.m_InteractionDistance, InteractRay, m_Player);
            if (!hit || hit->m_Kind != CollisionKind::Interact)
                return;
            if (interact)
                Notify(hit->m_Actor, ManagedEvent::Interact, m_Player);
            m_bUpdatingPrompt = true;
            Notify(hit->m_Actor, ManagedEvent::Prompt, m_Player);
            m_bUpdatingPrompt = false;
        }

        Ant::Status FixedTick()
        {
            const auto actions = m_Replay.empty() ? m_Input.Sample()
                                                  : m_Replay.at(static_cast<std::size_t>(m_Steps));
            if (!m_RecordFile.empty())
                m_Record.push_back(actions);
            ++m_Steps;
            SimulateMovement(actions);
            for (const auto& binding : m_Bindings)
            {
                binding.m_Backend->SetInput({actions.m_MoveForward, actions.m_MoveRight,
                                             actions.m_LookX, actions.m_LookY,
                                             actions.m_bInteract ? 1u : 0u});
            }
            m_World.Tick(FixedDelta);
            UpdateTriggers();
            UpdateInteraction(actions.m_bInteract);
            UpdateCamera();
            for (const auto& [owner, component] : std::exchange(m_Removals, {}))
            {
                if (auto* actor = Resolve(owner))
                    (void)actor->RemoveComponent(component);
            }
            m_World.EndFrame();
            std::erase_if(m_Bindings, [&](const Binding& binding) {
                return !Resolve(binding.m_Actor) ||
                       !m_World.ResolveComponent(binding.m_Actor, binding.m_Component);
            });
            UpdateTriggers();
            if (!m_Error.empty())
                return Ant::Status::Failure(m_Error);
            if (auto save = std::exchange(m_SaveRequested, {}))
            {
                if (!m_bTransient)
                {
                    Private::WriteGameplaySave(
                        m_SaveFile, {m_CurrentScene, m_Scenes.at(m_CurrentScene).m_Player,
                                     m_Capsule.m_Feet, m_Yaw, m_Pitch, m_Flags});
                }
                Emit("CheckpointSaved", std::move(*save));
            }
            return Ant::Status::Success();
        }

        bool ReplayFinished() const
        {
            return !m_Replay.empty() && m_Steps >= m_Replay.size() && m_PendingScene.empty();
        }

        Ant::Scene::World& m_World;
        GameplayQueries m_Queries;
        std::filesystem::path m_SaveFile;
        std::filesystem::path m_RecordFile;
        std::filesystem::path m_SettingsFile;
        SceneRequest m_SceneRequest;
        SceneRequest m_PrefetchRequest;
        PrefetchCancellation m_CancelPrefetch;
        std::optional<ScenePrefetch> m_Prefetch;
        Private::SceneDefinitions m_Scenes;
        Ant::SharedPtr<const ManagedScriptModule> m_Module;
        std::optional<Private::GameplaySave> m_Resume;
        std::optional<std::string> m_SaveRequested;
        Private::StateFlags m_Flags;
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
        std::string m_Error;
        ActorHandle m_Player;
        ActorHandle m_Camera;
        Private::PlayerSettings m_Settings;
        GameplayCapsule m_Capsule;
        GameplayInputRouter m_Input;
        GameplayClock m_Clock;
        double m_Yaw = 0;
        double m_Pitch = 0;
        double m_VerticalSpeed = 0;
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
                                     PrefetchCancellation cancelPrefetch)
        : m_State(Ant::MakeUnique<State>(world, packageRoot, options, std::move(sceneRequest),
                                          std::move(prefetchRequest), std::move(cancelPrefetch)))
    {
    }

    GameplaySession::~GameplaySession()
    {
        try
        {
            m_State->RemoveBindings();
        }
        catch (...)
        {
        }
    }

    Ant::Status GameplaySession::ActivateScene(std::string_view sceneId)
    try
    {
        m_State->Activate(sceneId);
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
            state.Deactivate();
            state.RemoveBindings();
            if (state.m_bSettingsDirty && !state.m_SettingsFile.empty())
                Private::WriteGameplayUserSettings(state.m_SettingsFile, {state.m_Volume});
            if (!state.m_RecordFile.empty() && !state.m_Record.empty())
                Private::WriteGameplayRecording(state.m_RecordFile, state.m_Record);
        }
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

    bool GameplaySession::HandleInput(const InputEvent& event)
    {
        auto& state = *m_State;
        const auto response = state.m_Input.Handle(event);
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
        m_State->m_Input.SetUiCaptured(captured);
    }

    void GameplaySession::SetPaused(bool paused)
    {
        auto& state = *m_State;
        if (!state.m_Clock.SetPaused(paused))
            return;
        state.m_Input.SetPaused(paused);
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
            state.Emit("VolumeChanged", {}, std::to_string(value));
        }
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

    GameplaySnapshot GameplaySession::GetSnapshot() const
    {
        const auto& state = *m_State;
        return {state.m_Steps,     state.m_CurrentScene,  state.m_Capsule.m_Feet,
                state.m_Yaw,       state.m_Pitch,         state.m_Module->GetLiveComponentCount(),
                state.m_bRestored, state.ReplayFinished()};
    }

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
