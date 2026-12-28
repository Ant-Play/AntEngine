#include "GameInstance.h"

#include "Actor.h"
#include "HeightfieldColliderComponent.h"
#include "ScriptComponent.h"
#include "SkyLightComponent.h"
#include "StaticMeshAsset.h"
#include "StaticMeshComponent.h"

#include <stdexcept>

namespace Ant::Game
{
    using Ant::Asset::AssetType;

    Ant::Status GameInstance::EnableGameplay(const std::filesystem::path& root,
                                             const GameplayOptions& options)
    try
    {
        if (m_Gameplay || m_bPlaying)
            return Ant::Status::Failure("gameplay must be enabled once before play");
        GameplaySession::RegionAccess regions;
        for (const auto& [id, region] : m_Regions) regions.m_Declared.push_back(id.ToString());
        if (!regions.m_Declared.empty())
        {
            regions.m_Active = [this] {
                std::vector<std::string> result;
                for (const auto id : GetActiveRegions()) result.push_back(id.ToString());
                return result;
            };
            regions.m_Owner = [this](Ant::Scene::ActorHandle actor) -> std::optional<std::string> {
                const auto owner = GetActorRegion(actor);
                if (owner) return owner->ToString();
                return std::nullopt;
            };
        }
        m_Gameplay = Ant::MakeUnique<GameplaySession>(
            m_World, root, options,
            [this](std::string_view value) {
                const auto id = Ant::Asset::AssetId::Parse(value);
                return id ? RequestScene(id.GetValue())
                          : Ant::Status::Failure("invalid requested scene ID");
            },
            [this](std::string_view value) {
                const auto id = Ant::Asset::AssetId::Parse(value);
                return id ? PrefetchScene(id.GetValue())
                          : Ant::Status::Failure("invalid prefetched scene ID");
            },
            [this] { CancelPrefetch(); },
            [this](std::string_view asset) { return LoadGameplayPrefabAsset(m_Registry, m_Assets, asset, &m_Stream); },
            std::move(regions), &m_Assets);
        if (auto status = ActivateGameplayScene(GetActiveScene().ToString()); !status)
            return status;
        return m_Gameplay->RequestResumeScene();
    }
    catch (const std::exception& error)
    {
        return Ant::Status::Failure(error.what());
    }

    Ant::Status GameInstance::ActivateGameplayScene(std::string_view id)
    {
        if (!m_Gameplay) return Ant::Status::Success();
        if (auto status = m_Gameplay->ActivateScene(id, m_ActiveLegacyBindingDigest); !status) return status;
        return RestoreRegions(m_Gameplay->TakeSavedRegions());
    }

    void GameInstance::DeactivateGameplayScene()
    {
        if (m_Gameplay)
            m_Gameplay->DeactivateScene();
    }

    void GameInstance::BindComponents()
    {
        m_Scripts.clear();
        m_World.ForEachActor([&](const Ant::Scene::Actor& view) {
            BindActorComponents(*m_World.ResolveActor(view.GetHandle()), m_Handles);
        });
    }

    void GameInstance::BindActorComponents(Ant::Scene::Actor& actor,
        const std::map<Ant::Asset::AssetId, Ant::Asset::AssetHandle>& handles)
    {
        actor.ForEachComponent([&](Ant::Scene::ActorComponent& component) {
                if (auto* mesh = dynamic_cast<Ant::Scene::StaticMeshComponent*>(&component))
                {
                    const auto handle =
                        FindAsset(mesh->GetStaticMeshReference(), AssetType::StaticMesh, handles);
                    mesh->SetLoadedStaticMeshHandle(handle);
                    mesh->SetLoadedMaterialHandle(
                        FindAsset(mesh->GetMaterialReference(), AssetType::Material, handles));
                    if (const auto asset = m_Assets.ResolveStaticMesh(handle);
                        asset && asset->GetSkeleton())
                    {
                        const auto clipCount = asset->GetSkeleton()->m_Clips.size();
                        const auto first = clipCount > 0 ? 0 : Ant::Asset::BindPoseClip;
                        const auto second = clipCount > 1 ? 1 : first;
                        if (!mesh->PlaySkinAnimation(asset, first, second, 0.5))
                            throw std::runtime_error("could not bind skin animation on actor " +
                                                     actor.GetSceneObjectId().ToString());
                    }
                }
                if (auto* sky = dynamic_cast<Ant::Scene::SkyLightComponent*>(&component))
                {
                    sky->SetLoadedEnvironmentHandle(
                        FindAsset(sky->GetEnvironmentReference(), AssetType::Texture, handles));
                }
                if (auto* collider = dynamic_cast<Ant::Scene::HeightfieldColliderComponent*>(&component))
                {
                    collider->SetLoadedHeightfieldHandle(
                        FindAsset(collider->GetHeightfieldReference(), AssetType::Heightfield, handles));
                }
                auto* script = dynamic_cast<Ant::Script::ScriptComponent*>(&component);
                if (script == nullptr || script->GetScriptName().empty())
                {
                    return;
                }

                const auto reference = ParseScriptReference(script->GetScriptName());
                const auto handle = FindAsset(reference, AssetType::Script, handles);
                auto program = m_Assets.ResolveScriptProgram(handle);
                if (!program || actor.GetRootComponent() == nullptr)
                {
                    throw std::runtime_error("could not bind root transform script on actor " +
                                             actor.GetSceneObjectId().ToString());
                }
                auto backend =
                    Ant::MakeShared<Ant::Script::BytecodeScriptBackend>(std::move(program));
                script->SetBackend(backend);
                m_Scripts.push_back({actor.GetHandle(), script->GetHandle(), std::move(backend)});
        });
    }

    Ant::Status GameInstance::CheckScripts(std::string_view event) const
    {
        for (const auto& binding : m_Scripts)
        {
            const auto* component = dynamic_cast<const Ant::Script::ScriptComponent*>(
                m_World.ResolveComponent(binding.m_Actor, binding.m_Component));
            if (!component)
                continue;
            const auto& diagnostics = component->GetDiagnostics();
            if (diagnostics.HasErrors())
            {
                return Ant::Status::Failure(std::string(event) + " script " +
                                            component->GetScriptName() + " on component " +
                                            component->GetSceneObjectId().ToString() + ": " +
                                            diagnostics.GetRecords().back().m_Message);
            }
        }
        return m_Gameplay ? m_Gameplay->CheckScripts() : Ant::Status::Success();
    }

    Ant::Status GameInstance::BeginPlay()
    {
        if (m_bPlaying)
        {
            return Ant::Status::Failure("runtime world is already playing");
        }
        m_bPlaying = true;
        try
        {
            m_World.BeginPlay();
        }
        catch (const std::exception& error)
        {
            return Ant::Status::Failure(std::string("runtime BeginPlay failed: ") + error.what());
        }
        return CheckScripts("BeginPlay");
    }

    Ant::Status GameInstance::Tick(double deltaSeconds)
    {
        if (!m_bPlaying)
        {
            return Ant::Status::Failure("runtime world has not begun play");
        }
        try
        {
            if (m_Gameplay)
            {
                if (auto status = m_Gameplay->Tick(deltaSeconds); !status)
                    return status;
            }
            else
            {
                m_World.Tick(deltaSeconds);
                m_World.EndFrame();
            }
        }
        catch (const std::exception& error)
        {
            return Ant::Status::Failure(std::string("runtime Tick failed: ") + error.what());
        }
        return CheckScripts("Tick");
    }

    Ant::Status GameInstance::EndPlay()
    {
        if (m_bPlaying)
        {
            m_bPlaying = false;
            try
            {
                DeactivateGameplayScene();
                m_World.EndPlay();
            }
            catch (const std::exception& error)
            {
                return Ant::Status::Failure(std::string("runtime EndPlay failed: ") + error.what());
            }
        }
        if (m_Gameplay)
        {
            if (auto status = m_Gameplay->Finish(); !status)
                return status;
        }
        return CheckScripts("EndPlay");
    }

    std::vector<GameScriptSummary> GameInstance::GetScriptSummaries() const
    {
        std::vector<GameScriptSummary> summaries;
        summaries.reserve(m_Scripts.size());
        for (const auto& binding : m_Scripts)
        {
            const auto* component = dynamic_cast<const Ant::Script::ScriptComponent*>(
                m_World.ResolveComponent(binding.m_Actor, binding.m_Component));
            const auto* root = component && component->GetOwner()
                                   ? component->GetOwner()->GetRootComponent()
                                   : nullptr;
            if (!root)
                continue;
            summaries.push_back({.m_ComponentId = component->GetSceneObjectId().ToString(),
                                 .m_AssetPath = component->GetScriptName(),
                                 .m_Execution = binding.m_Backend->GetSummary(),
                                 .m_RootPosition = root->GetRelativeTransform().GetPosition(),
                                 .m_RootRotation = root->GetRelativeTransform().GetRotation()});
        }
        return summaries;
    }
} // namespace Ant::Game
