#include "GameInstance.h"

#include "Actor.h"
#include "HeightfieldColliderComponent.h"
#include "PrefabDocument.h"
#include "ScriptComponent.h"
#include "SkyLightComponent.h"
#include "StaticMeshAsset.h"
#include "StaticMeshComponent.h"

#include <stdexcept>
#include <utility>

namespace Ant::Game
{
    namespace
    {
        using namespace Ant::Asset;

        const AssetData& ResolvePrefab(const AssetRegistry& registry, std::string_view name)
        {
            if (const auto id = AssetId::Parse(name); id && id.GetValue().IsPersistent())
            {
                const auto* asset = registry.FindById(id.GetValue());
                if (!asset || asset->m_Type != AssetType::Prefab)
                    throw std::runtime_error("no prefab asset " + std::string(name));
                return *asset;
            }
            const auto reference = AssetReference::Parse(name);
            if (!reference || !reference.GetValue().IsValid())
                throw std::runtime_error("expected a prefab asset ID or reference");
            const auto& asset = ResolveAssetReference(registry, reference.GetValue(), AssetType::Prefab);
            if (!asset.m_Id.IsPersistent())
                throw std::runtime_error("prefab asset needs a persistent ID " + std::string(name));
            return asset;
        }

        struct PrefabAssetLease final
        {
            PrefabAssetLease(AssetManager& assets, PackageAssetStream* stream)
                : m_Assets(assets), m_Stream(stream) {}

            ~PrefabAssetLease()
            {
                for (const auto& [id, handle] : m_Handles)
                    if (handle.IsValid())
                        (void)m_Assets.Release(handle);
                if (m_Stream)
                    m_Stream->Release(m_Ticket);
            }

            void Load(const AssetData& asset)
            {
                auto& handle = m_Handles.try_emplace(asset.m_Id).first->second;
                const auto loaded = m_Assets.Load(
                    AssetReference::FromIdAndPath(asset.m_Id, asset.m_Path, asset.m_Type));
                if (!loaded.IsValid())
                    throw std::runtime_error(loaded.GetErrorMessage());
                handle = loaded.m_Handle;
            }

            AssetManager& m_Assets;
            PackageAssetStream* m_Stream;
            StreamRequestId m_Ticket = 0;
            std::map<AssetId, AssetHandle> m_Handles;
        };
    }

    GameplayPrefabAsset LoadGameplayPrefabAsset(const AssetRegistry& registry, AssetManager& assets,
        std::string_view name, PackageAssetStream* stream, GameplaySourceScriptLoader sourceScripts)
    {
        const auto& prefab = ResolvePrefab(registry, name);
        auto lease = Ant::MakeShared<PrefabAssetLease>(assets, stream);
        if (stream)
        {
            lease->m_Ticket = stream->Request(prefab.m_Id);
            std::string error;
            if (stream->Wait(lease->m_Ticket, error) != StreamRequestState::Ready)
                throw std::runtime_error("could not load prefab closure: " + error);
            for (const auto id : stream->Assets(lease->m_Ticket))
                lease->Load(*registry.FindById(id));
        }
        else
        {
            std::set<AssetId> visited;
            std::vector<const AssetData*> pending{&prefab};
            while (!pending.empty())
            {
                const auto& asset = *pending.back();
                pending.pop_back();
                if (!visited.insert(asset.m_Id).second)
                    continue;
                if (!sourceScripts || asset.m_Type != AssetType::Script)
                    lease->Load(asset);
                for (const auto& reference : asset.m_Dependencies)
                    pending.push_back(&ResolveAssetReference(registry, reference, AssetType::Unknown));
            }
        }
        auto document = assets.ResolvePrefabDocument(lease->m_Handles.at(prefab.m_Id));
        if (!document)
            throw std::runtime_error("could not decode prefab " + prefab.m_Id.ToString());
        return {prefab.m_Id, std::move(document),
            [&registry, lease = std::move(lease), sourceScripts = std::move(sourceScripts)](Ant::Scene::Actor& actor) {
                const auto find = [&](const AssetReference& reference, AssetType type) {
                    return reference.IsValid()
                        ? lease->m_Handles.at(ResolveAssetReference(registry, reference, type).m_Id)
                        : AssetHandle{};
                };
                actor.ForEachComponent([&](Ant::Scene::ActorComponent& component) {
                    if (auto* mesh = dynamic_cast<Ant::Scene::StaticMeshComponent*>(&component))
                    {
                        const auto handle = find(mesh->GetStaticMeshReference(), AssetType::StaticMesh);
                        mesh->SetLoadedStaticMeshHandle(handle);
                        mesh->SetLoadedMaterialHandle(find(mesh->GetMaterialReference(), AssetType::Material));
                        if (const auto asset = lease->m_Assets.ResolveStaticMesh(handle);
                            asset && asset->GetSkeleton())
                        {
                            const auto clips = asset->GetSkeleton()->m_Clips.size();
                            const auto first = clips > 0 ? 0 : BindPoseClip;
                            const auto second = clips > 1 ? 1 : first;
                            if (!mesh->PlaySkinAnimation(asset, first, second, 0.5))
                                throw std::runtime_error("could not bind prefab skin animation");
                        }
                    }
                    if (auto* sky = dynamic_cast<Ant::Scene::SkyLightComponent*>(&component))
                        sky->SetLoadedEnvironmentHandle(find(sky->GetEnvironmentReference(), AssetType::Texture));
                    if (auto* collider = dynamic_cast<Ant::Scene::HeightfieldColliderComponent*>(&component))
                        collider->SetLoadedHeightfieldHandle(
                            find(collider->GetHeightfieldReference(), AssetType::Heightfield));
                    auto* script = dynamic_cast<Ant::Script::ScriptComponent*>(&component);
                    if (!script || script->GetScriptName().empty())
                        return;
                    const auto reference = ParseScriptReference(script->GetScriptName());
                    auto program = sourceScripts ? sourceScripts(ResolveAssetReference(registry, reference, AssetType::Script))
                        : lease->m_Assets.ResolveScriptProgram(find(reference, AssetType::Script));
                    if (!program || !actor.GetRootComponent())
                        throw std::runtime_error("could not bind prefab bytecode script " + script->GetScriptName());
                    script->SetBackend(Ant::MakeShared<Ant::Script::BytecodeScriptBackend>(std::move(program)));
                });
            }};
    }
}
