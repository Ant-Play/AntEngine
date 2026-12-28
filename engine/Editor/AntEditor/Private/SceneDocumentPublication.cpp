#include "SceneDocumentPublication.h"

#include "Actor.h"
#include "EditorContext.h"
#include "HeightfieldColliderComponent.h"
#include "SkyLightComponent.h"
#include "StaticMeshComponent.h"

namespace Ant::Editor
{
    std::string DescribeSceneFailure(const Ant::Serialization::SceneOperationFailure& failure)
    {
        for (const auto& item : failure.m_Diagnostics.GetRecords())
        {
            if (item.m_Severity != Ant::Serialization::SerializationDiagnosticSeverity::Error)
                continue;
            return item.m_FieldPath.empty() ? item.m_Message
                                            : item.m_FieldPath + ": " + item.m_Message;
        }
        return "scene operation failed (status " +
               std::to_string(static_cast<int>(failure.m_Status)) + ")";
    }

    namespace
    {
        using namespace Ant::Asset;
        using namespace Ant::Serialization;

        class BindSceneAssets final : public ISceneStagingEnrichment
        {
          public:
            explicit BindSceneAssets(std::span<const AssetAcquisitionRecord> assets)
                : m_Assets(assets)
            {
            }

            Ant::Result<void, SceneOperationFailure> Enrich(Ant::Scene::World& world) override
            {
                using Result = Ant::Result<void, SceneOperationFailure>;
                const auto ids = world.GetSceneObjectRegistry().GetComponentAuthoredOrderSnapshot();
                for (const auto id : ids)
                {
                    const auto result = world.GetSceneObjectRegistry().ResolveComponent(id);
                    if (!result.IsResolved() || !result.m_Component ||
                        !result.m_Component->GetOwner())
                        continue;
                    auto* component = world.ResolveComponent(result.m_Component->GetOwner()->GetHandle(),
                                                             result.m_Component->GetHandle());
                    if (auto* sky = dynamic_cast<Ant::Scene::SkyLightComponent*>(component))
                    {
                        const auto& reference = sky->GetEnvironmentReference();
                        const auto handle = Find(reference, AssetType::Texture);
                        if (reference.IsValid() && !handle.IsValid())
                        {
                            SceneOperationFailure failure(SceneOperationStatus::ResolvedValidationFailed);
                            failure.m_Diagnostics.AddError("sky environment texture is missing from the prepared asset dependencies");
                            return Result::Failure(std::move(failure));
                        }
                        sky->SetLoadedEnvironmentHandle(handle);
                        continue;
                    }
                    if (auto* collider = dynamic_cast<Ant::Scene::HeightfieldColliderComponent*>(component))
                    {
                        const auto& reference = collider->GetHeightfieldReference();
                        const auto handle = Find(reference, AssetType::Heightfield);
                        if (reference.IsValid() && !handle.IsValid())
                        {
                            SceneOperationFailure failure(SceneOperationStatus::ResolvedValidationFailed);
                            failure.m_Diagnostics.AddError(
                                "heightfield is missing from the prepared asset dependencies");
                            return Result::Failure(std::move(failure));
                        }
                        collider->SetLoadedHeightfieldHandle(handle);
                        continue;
                    }
                    auto* mesh = dynamic_cast<Ant::Scene::StaticMeshComponent*>(component);
                    if (!mesh)
                        continue;
                    const auto meshHandle =
                        Find(mesh->GetStaticMeshReference(), AssetType::StaticMesh);
                    const auto materialHandle =
                        Find(mesh->GetMaterialReference(), AssetType::Material);
                    if ((mesh->GetStaticMeshReference().IsValid() && !meshHandle.IsValid()) ||
                        (mesh->GetMaterialReference().IsValid() && !materialHandle.IsValid()))
                    {
                        SceneOperationFailure failure(
                            SceneOperationStatus::ResolvedValidationFailed);
                        failure.m_Diagnostics.AddError("mesh or material reference is missing from "
                                                       "the prepared asset dependencies");
                        return Result::Failure(std::move(failure));
                    }
                    mesh->SetLoadedStaticMeshHandle(meshHandle);
                    mesh->SetLoadedMaterialHandle(materialHandle);
                }
                return Result::Success();
            }

          private:
            AssetHandle Find(const AssetReference& ref, AssetType expected) const
            {
                if (!ref.IsValid())
                    return {};
                for (const auto& entry : m_Assets)
                {
                    if (entry.m_Reference.GetTypeHint() != expected)
                        continue;
                    if (ref.IsPersistent() ? ref.GetId() == entry.m_Reference.GetId()
                                           : ref.GetAssetPath() == entry.m_Reference.GetAssetPath())
                        return entry.m_Handle;
                }
                return {};
            }
            std::span<const AssetAcquisitionRecord> m_Assets;
        };
    } // namespace

    Ant::Result<Ant::Scene::PreparedWorldReplacement, std::string> PrepareSceneInWorld(
        Ant::Serialization::ValidatedSceneDocument&& document,
        Ant::Serialization::SceneValidationServices services,
        std::span<const Ant::Asset::AssetAcquisitionRecord> dependencies,
        Ant::Scene::World& destination)
    {
        using Result = Ant::Result<Ant::Scene::PreparedWorldReplacement, std::string>;
        auto staged = Ant::Serialization::InstantiateSceneDocument(std::move(document), services);
        if (!staged)
            return Result::Failure(DescribeSceneFailure(staged.GetError()));
        BindSceneAssets enrichment(dependencies);
        auto enriched = staged.GetValue().Enrich(enrichment);
        if (!enriched)
            return Result::Failure(DescribeSceneFailure(enriched.GetError()));
        auto valid = Ant::Serialization::ValidateResolvedStagingScene(staged.GetValue(), services);
        if (!valid)
            return Result::Failure(DescribeSceneFailure(valid.GetError()));
        auto replacement = Ant::Serialization::PrepareSceneReplacement(std::move(staged.GetValue()), destination);
        return replacement ? Result::Success(std::move(replacement.GetValue()))
                           : Result::Failure(DescribeSceneFailure(replacement.GetError()));
    }

    SceneDocumentPublication::Result SceneDocumentPublication::Prepare(
        EditorContext& context, Ant::Asset::AssetAcquisitionLedger& ledger,
        Ant::Serialization::ValidatedSceneDocument&& document, std::string_view bytes,
        SceneAssetPublication mode, const Ant::Asset::AssetData* asset, bool replaceWorld,
        const Ant::Asset::PrefabContentUpdateRequest* prefabUpdate)
    {
        using namespace Ant::Asset;
        using namespace Ant::Serialization;
        auto& registry = context.GetAssetRegistry();
        auto& manager = context.GetAssetManager();
        const SceneValidationServices services{&context.GetTypeRegistry(),
                                               &context.GetActorTypeCatalog()};
        SceneDocumentPublication pending;
        pending.m_Context = &context;
        pending.m_Ledger = &ledger;
        auto prepareWorld = [&](std::span<const AssetAcquisitionRecord> deps) -> Ant::Status {
            if (!replaceWorld)
                return Ant::Status::Success();
            auto replacement = PrepareSceneInWorld(std::move(document), services, deps, context.GetWorld());
            if (!replacement)
                return Ant::Status::Failure(replacement.GetError());
            auto permit =
                context.GetWorld().PreflightPreparedReplacement(std::move(replacement.GetValue()));
            if (!permit)
                return Ant::Status::Failure("the current World changed during scene preparation");
            pending.m_World.emplace(std::move(permit.GetValue()));
            return Ant::Status::Success();
        };

        AssetAcquisitionBatchRequest request;
        request.m_CurrentLedger = &ledger;
        if (asset)
            request.m_Scene =
                AssetReference::FromIdAndPath(asset->m_Id, asset->m_Path, AssetType::Scene);
        AssetStateCommitPermitResult permit;
        if (mode == SceneAssetPublication::NewFile)
        {
            if (!asset)
                return Result::Failure("missing asset identity for a new scene");
            auto candidate = registry.PrepareAdditivePublication(*asset, SceneBytes(bytes));
            if (!candidate)
                return Result::Failure(candidate.GetError().m_Diagnostics.empty()
                                           ? "could not register the new scene"
                                           : candidate.GetError().m_Diagnostics.front().m_Message);
            auto paired = manager.PrepareCompatibleRebind(candidate.GetValue(), {&request});
            if (!paired)
                return Result::Failure(paired.GetError().m_Message);
            auto world = prepareWorld(paired.GetValue().GetPreparedDependencies());
            if (!world)
                return Result::Failure(world.GetError());
            permit = manager.AcquirePreparedRebindCommitPermit(
                registry, std::move(candidate.GetValue()), std::move(paired.GetValue()));
        }
        else
        {
            request.m_AuthoritativeSceneContent = SceneBytes(bytes);
            auto prepared = mode == SceneAssetPublication::ExistingFile
                                ? manager.PrepareSceneContentUpdate(registry, request)
                                : manager.PreparePathlessSceneDependencyAcquisitionReplacement(
                                      {SceneBytes(bytes), &ledger, prefabUpdate});
            if (!prepared)
                return Result::Failure(prepared.GetError().m_Message);
            auto world = prepareWorld(prepared.GetValue().GetPreparedDependencies());
            if (!world)
                return Result::Failure(world.GetError());
            permit = manager.AcquirePreparedAcquisitionCommitPermit(std::move(prepared.GetValue()));
        }
        if (!permit.IsValid())
            return Result::Failure(
                "the asset registry or loaded assets changed during preparation");
        pending.m_Assets = std::move(permit.m_Permit);
        return Result::Success(std::move(pending));
    }

    Ant::Status SceneDocumentPublication::Publish()
    {
        if (!m_Assets.IsValid())
            return Ant::Status::Failure("asset publication permit was consumed");
        if (m_World)
        {
            const auto result = m_Context->GetWorld().CommitPreparedReplacement(
                std::move(*m_World), {this, [](void* opaque) noexcept {
                                          auto& publication =
                                              *static_cast<SceneDocumentPublication*>(opaque);
                                          publication.m_Assets.PublishLedgerReplacementAtCommitHook(
                                              *publication.m_Ledger);
                                      }});
            if (!result.m_bPublished)
                return Ant::Status::Failure("the staged scene could not replace the live World");
            // A lifecycle callback may make a new edit after publication. Force the
            // document to recapture it before comparing the savepoint or replaying history.
            m_AuthoredRevision =
                result.m_bAuthoredMutationDuringActivation ? 0 : result.m_PublishedMutationRevision;
        }
        else
        {
            m_Assets.PublishLedgerReplacementAtCommitHook(*m_Ledger);
            m_AuthoredRevision = m_Context->GetWorld().GetMutationRevision();
        }
        m_Assets.CompleteAfterActivation();
        m_Context->GetAssetManager().DrainDeferredRetiredReleases();
        return Ant::Status::Success();
    }
} // namespace Ant::Editor
