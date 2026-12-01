#include "GameInstance.h"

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
                auto bytes = ReadPackageFile(root, entry.m_File);
                if (ReadCookedAssetVersion(entry.m_Type, bytes) != entry.m_File.m_Version)
                {
                    throw std::runtime_error("manifest version disagrees with staged asset content " +
                        entry.m_LogicalPath.ToString());
                }
                AssetData asset{
                    .m_Id = entry.m_Id,
                    .m_Path = entry.m_LogicalPath,
                    .m_Type = entry.m_Type,
                    .m_SourceFile = ResolveRuntimeFile(root, entry.m_File.m_Path),
                    .m_DisplayName = std::filesystem::path(entry.m_LogicalPath.GetRelativePath()).stem().string(),
                    .m_StagedContent = Ant::MakeShared<std::string>(std::move(bytes)),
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

    GameInstance::GameInstance(const std::filesystem::path& root, const RuntimeManifest& manifest)
        : m_Registry(LoadRegistry(root, manifest))
        , m_Loader(CreateLoader(m_Services.Get()))
        , m_Assets(m_Registry, m_Loader)
    {
        LoadAssets(manifest);
        LoadWorld(manifest);
        BindComponents();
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

    void GameInstance::LoadAssets(const RuntimeManifest& manifest)
    {
        for (const auto& entry : manifest.m_Assets)
        {
            const auto reference = AssetReference::FromIdAndPath(
                entry.m_Id, entry.m_LogicalPath, entry.m_Type);
            const auto load = m_Assets.Load(reference);
            if (!load.IsValid())
            {
                throw std::runtime_error("could not load staged " +
                    entry.m_LogicalPath.ToString() + ": " + load.GetErrorMessage());
            }
            m_Handles.emplace(entry.m_Id, load.m_Handle);
        }

        for (const auto& entry : manifest.m_Assets)
        {
            const auto handle = m_Handles.at(entry.m_Id);
            std::vector<AssetDependency> references;
            switch (entry.m_Type)
            {
            case AssetType::Scene:
                references = CollectSceneDependencies(*m_Assets.ResolveSceneDocument(handle));
                break;
            case AssetType::Prefab:
                references = CollectSceneDependencies(m_Assets.ResolvePrefabDocument(handle)->m_Template);
                break;
            case AssetType::Material:
                for (const auto slot : MaterialTextureSlots)
                {
                    const auto& reference = m_Assets.ResolveMaterial(handle)->GetTextureReference(slot);
                    if (reference.IsValid())
                    {
                        references.push_back({ reference, AssetType::Texture });
                    }
                }
                break;
            case AssetType::Texture:
            {
                const auto texture = m_Assets.ResolveTexture(handle);
                const auto rowPitch = static_cast<std::uint64_t>(texture->GetWidth()) * 4;
                if (texture->GetWidth() == 0 || texture->GetHeight() == 0 ||
                    rowPitch != texture->GetRowPitchInBytes() ||
                    texture->GetPixels().size() / rowPitch != texture->GetHeight() ||
                    texture->GetPixels().size() % rowPitch != 0)
                {
                    throw std::runtime_error("invalid staged texture dimensions " + entry.m_LogicalPath.ToString());
                }
                break;
            }
            default:
                break;
            }

            std::vector<AssetId> dependencies;
            for (const auto& dependency : references)
            {
                dependencies.push_back(ResolveAssetReference(
                    m_Registry, dependency.m_Reference, dependency.m_ExpectedType).m_Id);
            }
            std::ranges::sort(dependencies);
            dependencies.erase(std::unique(dependencies.begin(), dependencies.end()), dependencies.end());
            if (dependencies != entry.m_Dependencies)
            {
                throw std::runtime_error("manifest dependencies disagree with staged asset content " +
                    entry.m_LogicalPath.ToString());
            }
        }
    }

    void GameInstance::LoadWorld(const RuntimeManifest& manifest)
    {
        const auto services = m_Services.Get();
        const auto& asset = *m_Registry.FindById(manifest.m_StartupScene);
        auto scene = PrepareSceneAssetDocument(std::as_bytes(std::span(*asset.m_StagedContent)),
            asset.m_Id, services, asset.m_Path.ToString());
        if (!scene)
        {
            RequireSceneOperation(scene.GetError());
        }

        m_World.SetTypeRegistry(services.m_TypeRegistry);
        if (!m_World.SetActorTypeCatalog(services.m_ActorTypeCatalog))
        {
            throw std::runtime_error("could not set the runtime world actor catalog");
        }

        auto staging = InstantiateSceneDocument(std::move(scene.GetValue()), services);
        if (!staging)
        {
            RequireSceneOperation(staging.GetError());
        }
        auto validated = ValidateResolvedStagingScene(staging.GetValue(), services);
        if (!validated)
        {
            RequireSceneOperation(validated.GetError());
        }
        auto prepared = PrepareSceneReplacement(std::move(staging.GetValue()), m_World);
        if (!prepared)
        {
            RequireSceneOperation(prepared.GetError());
        }
        auto committed = m_World.CommitPreparedReplacement(std::move(prepared.GetValue()));
        if (!committed.m_bPublished || !committed.m_LifecycleDiagnostics.GetWarnings().empty() ||
            committed.m_LifecycleDiagnostics.GetDroppedWarningCount() != 0)
        {
            throw std::runtime_error(std::string("runtime world publication failed: ") + committed.m_ErrorMessage.c_str());
        }
    }

    AssetHandle GameInstance::FindAsset(const AssetReference& reference, AssetType type) const
    {
        if (!reference.IsValid())
        {
            return {};
        }
        return m_Handles.at(ResolveAssetReference(m_Registry, reference, type).m_Id);
    }

    void GameInstance::BindComponents()
    {
        m_World.ForEachActor([&](const Ant::Scene::Actor& view)
        {
            auto* actor = m_World.ResolveActor(view.GetHandle());
            actor->ForEachComponent([&](Ant::Scene::ActorComponent& component)
            {
                if (auto* mesh = dynamic_cast<Ant::Scene::StaticMeshComponent*>(&component))
                {
                    mesh->SetLoadedStaticMeshHandle(FindAsset(mesh->GetStaticMeshReference(), AssetType::StaticMesh));
                    mesh->SetLoadedMaterialHandle(FindAsset(mesh->GetMaterialReference(), AssetType::Material));
                }
                auto* script = dynamic_cast<Ant::Script::ScriptComponent*>(&component);
                if (script == nullptr || script->GetScriptName().empty())
                {
                    return;
                }

                const auto reference = ParseScriptReference(script->GetScriptName());
                const auto handle = FindAsset(reference, AssetType::Script);
                auto program = m_Assets.ResolveScriptProgram(handle);
                if (!program || actor->GetRootComponent() == nullptr)
                {
                    throw std::runtime_error("could not bind root transform script on actor " +
                        actor->GetSceneObjectId().ToString());
                }
                auto backend = Ant::MakeShared<Ant::Script::BytecodeScriptBackend>(std::move(program));
                script->SetBackend(backend);
                m_Scripts.push_back({ script, std::move(backend) });
            });
        });
    }

    Ant::Status GameInstance::CheckScripts(std::string_view event) const
    {
        for (const auto& binding : m_Scripts)
        {
            const auto& diagnostics = binding.m_Component->GetDiagnostics();
            if (diagnostics.HasErrors())
            {
                return Ant::Status::Failure(std::string(event) + " script " +
                    binding.m_Component->GetScriptName() + " on component " +
                    binding.m_Component->GetSceneObjectId().ToString() + ": " +
                    diagnostics.GetRecords().back().m_Message);
            }
        }
        return Ant::Status::Success();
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
            m_World.Tick(deltaSeconds);
            m_World.EndFrame();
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
                m_World.EndPlay();
            }
            catch (const std::exception& error)
            {
                return Ant::Status::Failure(std::string("runtime EndPlay failed: ") + error.what());
            }
        }
        return CheckScripts("EndPlay");
    }

    std::vector<GameScriptSummary> GameInstance::GetScriptSummaries() const
    {
        std::vector<GameScriptSummary> summaries;
        summaries.reserve(m_Scripts.size());
        for (const auto& binding : m_Scripts)
        {
            const auto& component = *binding.m_Component;
            const auto* root = component.GetOwner()->GetRootComponent();
            summaries.push_back({ .m_ComponentId = component.GetSceneObjectId().ToString(),
                .m_AssetPath = component.GetScriptName(),
                .m_Execution = binding.m_Backend->GetSummary(),
                .m_RootPosition = root->GetRelativeTransform().GetPosition(),
                .m_RootRotation = root->GetRelativeTransform().GetRotation() });
        }
        return summaries;
    }
}
