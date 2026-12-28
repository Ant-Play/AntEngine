#include "AssetManager.h"

#include "AssetPublicationInternals.h"
#include "HeightfieldAsset.h"
#include "IO/AtomicFileWriter.h"
#include "MaterialAsset.h"
#include "StaticMeshAsset.h"
#include "TextureAsset.h"
#include "Logging/Log.h"

#include <algorithm>
#include <functional>
#include <limits>
#include <map>
#include <new>
#include <optional>
#include <set>
#include <utility>
#include <vector>

namespace Ant::Asset
{
    ANT_DEFINE_LOG_CATEGORY_STATIC(LogAssetManager, Log, VeryVerbose);

    struct AssetLoadContext final
    {
        std::vector<AssetHandle> m_AcquiredHandles;
        std::vector<AssetHandle> m_TentativeHandles;
        std::vector<AssetPath> m_LoadStack;
        std::uint64_t m_RegistryRevision = 0;
    };

    class AssetManager::AssetLoadTransaction final
    {
    public:
        AssetLoadTransaction(AssetManager& manager, AssetLoadContext& context) noexcept
            : m_Manager(manager)
            , m_Context(context)
        {
        }

        AssetLoadTransaction(const AssetLoadTransaction&) = delete;
        AssetLoadTransaction& operator=(const AssetLoadTransaction&) = delete;

        ~AssetLoadTransaction()
        {
            if (m_bCommitted)
            {
                return;
            }

            const bool retiredTentativeHandle = !m_Context.m_TentativeHandles.empty();
            for (auto acquired = m_Context.m_AcquiredHandles.rbegin();
                 acquired != m_Context.m_AcquiredHandles.rend();
                 ++acquired)
            {
                const bool bReleased = m_Manager.ReleaseInternal(*acquired);
                (void)bReleased;
            }
            if (retiredTentativeHandle)
            {
                m_Manager.m_MutationRevision =
                    m_Manager.m_MutationRevision ==
                            std::numeric_limits<std::uint64_t>::max()
                        ? 1
                        : m_Manager.m_MutationRevision + 1;
            }
        }

        void Commit() noexcept
        {
            m_bCommitted = true;
        }

    private:
        AssetManager& m_Manager;
        AssetLoadContext& m_Context;
        bool m_bCommitted = false;
    };

    namespace
    {
        constexpr std::size_t MaxAssetDependencyDepth = 64;

        [[nodiscard]] bool HasSameIdentity(
            const AssetData& left,
            const AssetData& right) noexcept
        {
            return left.m_Id == right.m_Id && left.m_Path == right.m_Path &&
                left.m_Type == right.m_Type;
        }

        void InvalidateRuntimeHandles(LoadedAsset& asset) noexcept
        {
            if (asset.m_Material != nullptr)
            {
                asset.m_Material->ClearLoadedTextureHandles();
            }
        }

        [[nodiscard]] Ant::SharedPtr<MaterialAsset> CloneMaterialForManager(
            const MaterialAsset& material)
        {
            return Ant::MakeShared<MaterialAsset>(
                material.GetBaseColor(),
                material.GetAlbedoTextureReference(),
                AssetHandle{},
                material.GetDebugName(),
                material.GetSurfaceParameters(),
                material.GetTextureReference(MaterialTextureSlot::Normal),
                material.GetTextureReference(MaterialTextureSlot::Orm),
                material.GetParent(), material.GetOverrides());
        }

        class MaterialRuntimeHandleGuard final
        {
        public:
            MaterialRuntimeHandleGuard() = default;
            MaterialRuntimeHandleGuard(const MaterialRuntimeHandleGuard&) = delete;
            MaterialRuntimeHandleGuard& operator=(const MaterialRuntimeHandleGuard&) = delete;

            ~MaterialRuntimeHandleGuard()
            {
                if (m_Material != nullptr)
                {
                    m_Material->ClearLoadedTextureHandles();
                }
            }

            void Track(const Ant::SharedPtr<MaterialAsset>& material) noexcept
            {
                m_Material = material;
            }
            void Commit() noexcept { m_Material.Reset(); }

        private:
            Ant::SharedPtr<MaterialAsset> m_Material;
        };

        class AssetLoadStackGuard final
        {
        public:
            AssetLoadStackGuard(std::vector<AssetPath>& loadStack, const AssetPath& path)
                : m_LoadStack(loadStack)
            {
                m_LoadStack.push_back(path);
            }

            AssetLoadStackGuard(const AssetLoadStackGuard&) = delete;
            AssetLoadStackGuard& operator=(const AssetLoadStackGuard&) = delete;

            ~AssetLoadStackGuard()
            {
                m_LoadStack.pop_back();
            }

        private:
            std::vector<AssetPath>& m_LoadStack;
        };

        class ActiveAssetLoadContextGuard final
        {
        public:
            ActiveAssetLoadContextGuard(
                AssetLoadContext*& activeContext,
                AssetLoadContext& context) noexcept
                : m_ActiveContext(activeContext)
                , m_PreviousContext(activeContext)
            {
                m_ActiveContext = &context;
            }

            ActiveAssetLoadContextGuard(const ActiveAssetLoadContextGuard&) = delete;
            ActiveAssetLoadContextGuard& operator=(const ActiveAssetLoadContextGuard&) = delete;

            ~ActiveAssetLoadContextGuard()
            {
                m_ActiveContext = m_PreviousContext;
            }

        private:
            AssetLoadContext*& m_ActiveContext;
            AssetLoadContext* m_PreviousContext = nullptr;
        };

        class OwnershipMutationGuard final
        {
        public:
            explicit OwnershipMutationGuard(bool& ownershipMutationActive) noexcept
                : m_OwnershipMutationActive(ownershipMutationActive)
                , m_bPreviousState(ownershipMutationActive)
            {
                m_OwnershipMutationActive = true;
            }

            OwnershipMutationGuard(const OwnershipMutationGuard&) = delete;
            OwnershipMutationGuard& operator=(const OwnershipMutationGuard&) = delete;

            ~OwnershipMutationGuard()
            {
                m_OwnershipMutationActive = m_bPreviousState;
            }

        private:
            bool& m_OwnershipMutationActive;
            bool m_bPreviousState = false;
        };

        class DeferredDrainGuard final
        {
        public:
            explicit DeferredDrainGuard(bool& deferredDrainActive) noexcept
                : m_DeferredDrainActive(deferredDrainActive)
                , m_bPreviousState(deferredDrainActive)
            {
                m_DeferredDrainActive = true;
            }

            DeferredDrainGuard(const DeferredDrainGuard&) = delete;
            DeferredDrainGuard& operator=(const DeferredDrainGuard&) = delete;

            ~DeferredDrainGuard()
            {
                m_DeferredDrainActive = m_bPreviousState;
            }

        private:
            bool& m_DeferredDrainActive;
            bool m_bPreviousState = false;
        };

        class ImporterExecutionGuard final
        {
        public:
            explicit ImporterExecutionGuard(bool& importerExecutionActive) noexcept
                : m_ImporterExecutionActive(importerExecutionActive)
                , m_bPreviousState(importerExecutionActive)
            {
                m_ImporterExecutionActive = true;
            }

            ImporterExecutionGuard(const ImporterExecutionGuard&) = delete;
            ImporterExecutionGuard& operator=(const ImporterExecutionGuard&) = delete;

            ~ImporterExecutionGuard()
            {
                m_ImporterExecutionActive = m_bPreviousState;
            }

        private:
            bool& m_ImporterExecutionActive;
            bool m_bPreviousState = false;
        };

        [[nodiscard]] AssetLoadResult ValidateReferenceMatchesData(
            const AssetReference& reference,
            const AssetData& data)
        {
            if (!reference.IsPersistent() && reference.GetAssetPath().IsValid() &&
                reference.GetAssetPath() != data.m_Path)
            {
                return AssetLoadResult{
                    .m_ErrorMessage = "asset reference id/path mismatch: id " +
                        reference.GetId().ToString() + " resolved to " +
                        data.m_Path.ToString() + " but reference path is " +
                        reference.GetAssetPath().ToString(),
                };
            }

            if (reference.GetTypeHint() != AssetType::Unknown &&
                reference.GetTypeHint() != data.m_Type)
            {
                return AssetLoadResult{
                    .m_ErrorMessage = "asset reference type mismatch for " +
                        data.m_Path.ToString() + ": expected " +
                        std::string(AssetTypeToString(reference.GetTypeHint())) +
                        " but registry type is " +
                        std::string(AssetTypeToString(data.m_Type)),
                };
            }

            return AssetLoadResult{ .m_bSuccess = true };
        }

        [[nodiscard]] AssetLoadResult ValidateImportedAsset(
            const LoadedAsset& asset,
            const AssetData& expectedData)
        {
            if (asset.m_Data.m_Id != expectedData.m_Id || asset.m_Data.m_Path != expectedData.m_Path)
            {
                return AssetLoadResult{ .m_ErrorMessage = "importer returned an asset with mismatched identity" };
            }
            if (asset.m_Data.m_Type != expectedData.m_Type ||
                asset.m_Type != expectedData.m_Type)
            {
                return AssetLoadResult{ .m_ErrorMessage = "importer returned an asset with mismatched type" };
            }

            const bool bHasUnexpectedPayload =
                (expectedData.m_Type != AssetType::StaticMesh && asset.m_StaticMesh != nullptr) ||
                (expectedData.m_Type != AssetType::Material && asset.m_Material != nullptr) ||
                (expectedData.m_Type != AssetType::Texture && asset.m_Texture != nullptr) ||
                (expectedData.m_Type != AssetType::Heightfield && asset.m_Heightfield != nullptr) ||
                (expectedData.m_Type != AssetType::Scene && asset.m_SceneDocument != nullptr) ||
                (expectedData.m_Type != AssetType::Prefab && asset.m_PrefabDocument != nullptr) ||
                (expectedData.m_Type != AssetType::Script && asset.m_ScriptProgram != nullptr);
            const bool bHasExpectedPayload =
                (expectedData.m_Type == AssetType::StaticMesh && asset.m_StaticMesh != nullptr) ||
                (expectedData.m_Type == AssetType::Material && asset.m_Material != nullptr) ||
                (expectedData.m_Type == AssetType::Texture && asset.m_Texture != nullptr) ||
                (expectedData.m_Type == AssetType::Heightfield && asset.m_Heightfield != nullptr) ||
                (expectedData.m_Type == AssetType::Scene && asset.m_SceneDocument != nullptr) ||
                (expectedData.m_Type == AssetType::Prefab && asset.m_PrefabDocument != nullptr) ||
                (expectedData.m_Type == AssetType::Script && asset.m_ScriptProgram != nullptr);
            if (!bHasExpectedPayload || bHasUnexpectedPayload)
            {
                return AssetLoadResult{ .m_ErrorMessage = "importer returned an asset with invalid payload" };
            }
            if (!asset.m_DependentHandles.empty() || !asset.m_MeshSectionMaterials.empty())
            {
                return AssetLoadResult{ .m_ErrorMessage = "importer returned an asset with prepopulated dependencies" };
            }
            if (asset.m_Material != nullptr &&
                asset.m_Material->HasLoadedTextureHandles())
            {
                return AssetLoadResult{ .m_ErrorMessage = "importer returned an asset with a prepopulated runtime handle" };
            }
            if (asset.m_ReferenceCount != 1)
            {
                return AssetLoadResult{ .m_ErrorMessage = "importer returned an asset with invalid reference count" };
            }
            return AssetLoadResult{ .m_bSuccess = true };
        }

        [[nodiscard]] AssetLoadResult MakeCycleFailure(
            const AssetLoadContext& context,
            const AssetPath& repeatedPath)
        {
            std::string message = "asset dependency cycle detected: ";
            for (const AssetPath& path : context.m_LoadStack)
            {
                message += path.ToString() + " -> ";
            }
            message += repeatedPath.ToString();
            return AssetLoadResult{ .m_ErrorMessage = std::move(message) };
        }

        void PrepareAcquisitionRecord(AssetLoadContext& context)
        {
            context.m_AcquiredHandles.reserve(context.m_AcquiredHandles.size() + 1);
        }

        void PreparePublicationRecord(AssetLoadContext& context)
        {
            PrepareAcquisitionRecord(context);
            context.m_TentativeHandles.reserve(context.m_TentativeHandles.size() + 1);
        }

        void ReplaceDependentAcquisitionsWithOwner(
            AssetLoadContext& context,
            const std::vector<AssetHandle>& dependentHandles,
            AssetHandle ownerHandle)
        {
            context.m_AcquiredHandles.push_back(ownerHandle);
            for (const AssetHandle dependentHandle : dependentHandles)
            {
                for (std::size_t index = context.m_AcquiredHandles.size(); index > 0; --index)
                {
                    if (context.m_AcquiredHandles[index - 1] == dependentHandle)
                    {
                        context.m_AcquiredHandles.erase(
                            context.m_AcquiredHandles.begin() +
                            static_cast<std::ptrdiff_t>(index - 1));
                        break;
                    }
                }
            }
        }
    }

    class AssetManager::PreparedAcquisitionBuilder final
    {
    public:
        PreparedAcquisitionBuilder(
            AssetManager& manager,
            PreparedAssetAcquisitionPublication::State& state,
            AssetRegistry::PreparationLease& registryLease) noexcept
            : m_Manager(manager)
            , m_LedgerPlan(&state)
            , m_DependencyPlan(state.m_DependencyPlan)
            , m_RegistryLease(registryLease)
        {
        }

        PreparedAcquisitionBuilder(
            AssetManager& manager,
            PreparedDependencyAcquisitions& dependencies,
            const PreparedAssetRegistryPublication::State& candidate,
            AssetRegistry::PreparationLease& registryLease) noexcept
            : m_Manager(manager)
            , m_DependencyPlan(dependencies)
            , m_RegistryCandidate(&candidate)
            , m_RegistryLease(registryLease)
        {
        }

        [[nodiscard]] bool Build(
            AssetAcquisitionLedgerKind kind,
            const std::optional<AssetData>& scene,
            std::span<const AssetReference> dependencies,
            std::span<const std::byte> authoritativeSceneContent,
            const AssetAcquisitionLedger* currentLedger)
        {
            if (!ValidateCurrentLedger(currentLedger))
            {
                return false;
            }

            Ant::SharedPtr<AssetAcquisitionLedger::State> ledger =
                Ant::MakeShared<AssetAcquisitionLedger::State>();
            ledger->m_Manager = &m_Manager;
            ledger->m_PublicationIdentity = m_LedgerPlan->m_PublishedManagerRevision;
            ledger->m_Kind = kind;
            ledger->m_Dependencies.reserve(dependencies.size());
            m_LedgerPlan->m_DeferredRetiredReleases.reserve(m_OldRecords.size());

            std::map<AssetId, AssetType> desiredIdentities;
            if (scene.has_value())
            {
                desiredIdentities.emplace(scene->m_Id, scene->m_Type);
                const AssetHandle existing = FindCandidateHandle(*scene);
                if (existing.IsValid())
                {
                    LoadedAsset refreshed;
                    if (!ImportForPreparation(*scene, authoritativeSceneContent, refreshed))
                    {
                        return false;
                    }
                    m_LedgerPlan->m_RefreshedSceneHandle = existing;
                    m_LedgerPlan->m_RefreshedSceneDocument = std::move(refreshed.m_SceneDocument);
                    m_LedgerPlan->m_LoadedSceneDependencies = scene->m_Dependencies;
                }
                const AssetHandle handle = AcquireOrTransfer(
                    *scene,
                    authoritativeSceneContent);
                if (!handle.IsValid())
                {
                    return false;
                }
                ledger->m_Scene = AssetAcquisitionRecord{
                    .m_Reference = MakeCanonicalReference(*scene),
                    .m_Handle = handle,
                };
            }

            for (const AssetReference& dependency : dependencies)
            {
                const AssetData* canonical = ResolveCanonical(dependency);
                if (canonical == nullptr)
                {
                    return false;
                }
                if (scene.has_value() && canonical->m_Id == scene->m_Id)
                {
                    SetFailure(
                        AssetAcquisitionPrepareErrorCode::DuplicateRequestedIdentity,
                        dependency,
                        "Scene dependency list contains the Scene root identity");
                    return false;
                }
                const auto [identityIt, inserted] =
                    desiredIdentities.emplace(canonical->m_Id, canonical->m_Type);
                if (!inserted)
                {
                    if (identityIt->second != canonical->m_Type)
                    {
                        SetFailure(
                            AssetAcquisitionPrepareErrorCode::TypeMismatch,
                            dependency,
                            "one dependency identity has conflicting type hints");
                        return false;
                    }
                    continue;
                }

                const AssetHandle handle = AcquireOrTransfer(*canonical, {});
                if (!handle.IsValid())
                {
                    return false;
                }
                ledger->m_Dependencies.push_back(AssetAcquisitionRecord{
                    .m_Reference = MakeCanonicalReference(*canonical),
                    .m_Handle = handle,
                });
            }

            for (const AssetId& identity : m_OldRecordOrder)
            {
                const AssetAcquisitionRecord& oldRecord =
                    m_OldRecords.find(identity)->second;
                if (!m_TransferredOldIdentities.contains(identity))
                {
                    m_LedgerPlan->m_DeferredRetiredReleases.push_back(oldRecord.m_Handle);
                }
            }

            m_LedgerPlan->m_PreparedLedger = std::move(ledger);
            m_LedgerPlan->m_PreallocatedPermit =
                Ant::MakeUnique<AssetStateCommitPermit::State>();
            return true;
        }

        [[nodiscard]] const AssetAcquisitionPrepareFailure& GetFailure() const noexcept
        {
            return m_Failure;
        }

        [[nodiscard]] bool PreparePrefabUpdate(const AssetData& data,
            std::span<const std::byte> bytes)
        {
            for (const auto& dependency : data.m_Dependencies)
                if (!ResolveCanonical(dependency))
                    return false;
            auto handle = FindCandidateHandle(data);
            if (!handle.IsValid())
            {
                SetFailure(AssetAcquisitionPrepareErrorCode::MissingRegistryEntry,
                    MakeCanonicalReference(data), "edited prefab is absent from the prepared scene dependencies");
                return false;
            }
            LoadedAsset refreshed;
            if (!ImportForPreparation(data, bytes, refreshed))
                return false;
            m_LedgerPlan->m_RefreshedPrefabHandle = handle;
            m_LedgerPlan->m_RefreshedPrefabDocument = std::move(refreshed.m_PrefabDocument);
            m_LedgerPlan->m_LoadedPrefabDependencies = data.m_Dependencies;
            return true;
        }

        [[nodiscard]] bool PrepareImportedRefresh(
            LoadedAssetMetadataRebind& update, const LoadedAsset& loaded,
            std::vector<AssetHandle>& retired)
        {
            LoadedAsset replacement;
            if (!ImportForPreparation(update.m_CandidateData, {}, replacement))
                return false;
            m_LoadStack.push_back(update.m_CandidateData.m_Id);
            const bool bound = BindRenderDependencies(replacement, loaded.m_DependentHandles, &retired);
            m_LoadStack.pop_back();
            if (!bound)
            {
                return false;
            }
            if (replacement.m_Material)
                m_RefreshedMaterials.emplace(update.m_Handle.m_Index, replacement.m_Material);
            update.m_Replacement.emplace(std::move(replacement));
            return true;
        }

    private:
        [[nodiscard]] static AssetReference MakeCanonicalReference(
            const AssetData& data)
        {
            return AssetReference::FromIdAndPath(data.m_Id, data.m_Path, data.m_Type);
        }

        void SetFailure(
            AssetAcquisitionPrepareErrorCode code,
            AssetReference reference,
            std::string message)
        {
            if (m_Failure.m_Code == AssetAcquisitionPrepareErrorCode::None)
            {
                m_Failure = AssetAcquisitionPrepareFailure{
                    .m_Code = code,
                    .m_FailingReference = std::move(reference),
                    .m_Message = std::move(message),
                };
            }
        }

        [[nodiscard]] bool ValidateCurrentLedger(
            const AssetAcquisitionLedger* currentLedger)
        {
            if (currentLedger == nullptr)
            {
                return true;
            }
            AssetAcquisitionLedger::State* state = currentLedger->m_State.Get();
            if (state != nullptr &&
                (state->m_Manager != nullptr && state->m_Manager != &m_Manager))
            {
                SetFailure(
                    AssetAcquisitionPrepareErrorCode::WrongCurrentLedger,
                    {},
                    "current acquisition ledger belongs to another AssetManager");
                return false;
            }
            if (state != nullptr && state->m_bRetired)
            {
                SetFailure(
                    AssetAcquisitionPrepareErrorCode::CurrentLedgerAlreadyRetired,
                    {},
                    "current acquisition ledger was already retired");
                return false;
            }

            if (state == nullptr)
            {
                return true;
            }

            m_LedgerPlan->m_bHasCurrentLedgerBinding = true;
            m_LedgerPlan->m_CurrentLedgerState = currentLedger->m_State;
            m_LedgerPlan->m_CapturedCurrentLedgerPublicationIdentity =
                state->m_PublicationIdentity;
            if (state->m_Kind == AssetAcquisitionLedgerKind::Empty)
            {
                return true;
            }

            const auto addOldRecord = [this](const AssetAcquisitionRecord& record)
            {
                if (!record.m_Reference.IsPersistent() || !record.m_Handle.IsValid())
                {
                    return false;
                }
                const LoadedAsset* loaded = m_Manager.m_LoadedAssets.Resolve(record.m_Handle);
                if (loaded == nullptr || loaded->m_Data.m_Id != record.m_Reference.GetId())
                {
                    return false;
                }
                const AssetId& identity = record.m_Reference.GetId();
                const auto [oldRecord, inserted] =
                    m_OldRecords.emplace(identity, record);
                (void)oldRecord;
                if (inserted)
                {
                    m_OldRecordOrder.push_back(identity);
                }
                return inserted;
            };
            if (state->m_Scene.has_value() && !addOldRecord(*state->m_Scene))
            {
                SetFailure(
                    AssetAcquisitionPrepareErrorCode::WrongCurrentLedger,
                    {},
                    "current Scene acquisition record is invalid");
                return false;
            }
            for (const AssetAcquisitionRecord& record : state->m_Dependencies)
            {
                if (!addOldRecord(record))
                {
                    SetFailure(
                        AssetAcquisitionPrepareErrorCode::WrongCurrentLedger,
                        record.m_Reference,
                        "current dependency acquisition record is invalid or duplicated");
                    return false;
                }
            }
            return true;
        }

        [[nodiscard]] const AssetData* ResolveCanonical(
            const AssetReference& reference)
        {
            if (!reference.IsValid() || !reference.GetAssetPath().IsValid())
            {
                SetFailure(
                    AssetAcquisitionPrepareErrorCode::InvalidDependencyReference,
                    reference,
                    "dependency reference is malformed");
                return nullptr;
            }
            const AssetData* canonicalByPath = nullptr;
            const AssetData* canonical = nullptr;
            if (m_RegistryCandidate != nullptr)
            {
                const auto& candidate = *m_RegistryCandidate;
                const auto path = candidate.m_ByPath.find(reference.GetAssetPath().ToString());
                if (path != candidate.m_ByPath.end())
                {
                    canonicalByPath = &candidate.m_Assets[path->second];
                }
                if (reference.IsPersistent())
                {
                    const auto id = candidate.m_ById.find(reference.GetId());
                    canonical = id == candidate.m_ById.end() ? nullptr : &candidate.m_Assets[id->second];
                }
                else
                {
                    canonical = canonicalByPath;
                }
            }
            else
            {
                canonicalByPath = m_Manager.m_Registry->FindByPath(reference.GetAssetPath());
                canonical = reference.IsPersistent()
                    ? m_Manager.m_Registry->FindById(reference.GetId()) : canonicalByPath;
            }
            if (canonical == nullptr)
            {
                SetFailure(
                    AssetAcquisitionPrepareErrorCode::MissingRegistryEntry,
                    reference,
                    "dependency identity is missing from the Registry snapshot");
                return nullptr;
            }
            if (!canonical->m_SourceContentError.empty())
            {
                SetFailure(AssetAcquisitionPrepareErrorCode::ImportFailure, reference, canonical->m_SourceContentError);
                return nullptr;
            }
            if (!canonical->m_Id.IsPersistent())
            {
                SetFailure(
                    AssetAcquisitionPrepareErrorCode::InvalidDependencyReference,
                    reference,
                    "dependency has no persistent identity in the Registry snapshot");
                return nullptr;
            }
            if (canonicalByPath != nullptr && canonicalByPath != canonical)
            {
                SetFailure(
                    AssetAcquisitionPrepareErrorCode::InvalidDependencyReference,
                    reference,
                    "dependency reference ID and path do not name the same asset");
                return nullptr;
            }
            if (reference.GetTypeHint() != AssetType::Unknown &&
                reference.GetTypeHint() != canonical->m_Type)
            {
                SetFailure(
                    AssetAcquisitionPrepareErrorCode::TypeMismatch,
                    reference,
                    "dependency type hint does not match the Registry asset type");
                return nullptr;
            }
            return canonical;
        }

        [[nodiscard]] AssetHandle FindCandidateHandle(const AssetData& data)
        {
            AssetHandle byId;
            const auto idIt = m_DependencyPlan.m_CandidateById.find(data.m_Id);
            if (idIt != m_DependencyPlan.m_CandidateById.end())
            {
                byId = idIt->second;
            }
            AssetHandle byPath;
            const auto pathIt = m_DependencyPlan.m_CandidateByPath.find(data.m_Path);
            if (pathIt != m_DependencyPlan.m_CandidateByPath.end())
            {
                byPath = pathIt->second;
            }
            if (byId.IsValid() && byPath.IsValid() && byId != byPath)
            {
                SetFailure(
                    AssetAcquisitionPrepareErrorCode::CacheConflict,
                    MakeCanonicalReference(data),
                    "AssetManager path and ID caches disagree");
                return {};
            }
            return byId.IsValid() ? byId : byPath;
        }

        [[nodiscard]] bool RecordExistingIncrement(
            AssetHandle handle,
            const AssetData& data)
        {
            LoadedAsset* loaded = m_Manager.m_LoadedAssets.Resolve(handle);
            if (loaded == nullptr || loaded->m_Data.m_Id != data.m_Id ||
                loaded->m_Type != data.m_Type)
            {
                SetFailure(
                    AssetAcquisitionPrepareErrorCode::CacheConflict,
                    MakeCanonicalReference(data),
                    "cached handle does not match the canonical Registry identity");
                return false;
            }
            ExistingAssetReferenceIncrement* increment = nullptr;
            for (ExistingAssetReferenceIncrement& candidate :
                 m_DependencyPlan.m_ExistingIncrements)
            {
                if (candidate.m_Handle == handle)
                {
                    increment = &candidate;
                    break;
                }
            }
            if (increment == nullptr)
            {
                m_DependencyPlan.m_ExistingIncrements.push_back(
                    ExistingAssetReferenceIncrement{ .m_Handle = handle });
                increment = &m_DependencyPlan.m_ExistingIncrements.back();
            }
            if (loaded->m_ReferenceCount == std::numeric_limits<std::uint32_t>::max() ||
                increment->m_Delta >=
                    std::numeric_limits<std::uint32_t>::max() -
                        loaded->m_ReferenceCount)
            {
                SetFailure(
                    AssetAcquisitionPrepareErrorCode::ReferenceCountOverflow,
                    MakeCanonicalReference(data),
                    "prepared acquisition would overflow an asset reference count");
                return false;
            }
            ++increment->m_Delta;
            return true;
        }

        [[nodiscard]] AssetHandle AcquireOrTransfer(
            const AssetData& data,
            std::span<const std::byte> authoritativeContent)
        {
            if (std::find(m_LoadStack.begin(), m_LoadStack.end(), data.m_Id) != m_LoadStack.end())
            {
                SetFailure(AssetAcquisitionPrepareErrorCode::DependencyCycle, MakeCanonicalReference(data),
                    "asset dependency cycle detected during detached preparation");
                return {};
            }
            const auto transferred = m_OldRecords.find(data.m_Id);
            if (transferred != m_OldRecords.end() &&
                !m_TransferredOldIdentities.contains(data.m_Id))
            {
                const LoadedAsset* loaded =
                    m_Manager.m_LoadedAssets.Resolve(transferred->second.m_Handle);
                if (loaded == nullptr || loaded->m_Data.m_Id != data.m_Id ||
                    loaded->m_Type != data.m_Type)
                {
                    SetFailure(
                        AssetAcquisitionPrepareErrorCode::WrongCurrentLedger,
                        transferred->second.m_Reference,
                        "transferred acquisition no longer resolves to its identity");
                    return {};
                }
                m_TransferredOldIdentities.insert(data.m_Id);
                return transferred->second.m_Handle;
            }

            const AssetHandle candidateHandle = FindCandidateHandle(data);
            if (candidateHandle.IsValid())
            {
                if (LoadedAsset* prepared =
                        m_DependencyPlan.m_DetachedInsertions.ResolvePrepared(candidateHandle))
                {
                    if (prepared->m_ReferenceCount ==
                        std::numeric_limits<std::uint32_t>::max())
                    {
                        SetFailure(
                            AssetAcquisitionPrepareErrorCode::ReferenceCountOverflow,
                            MakeCanonicalReference(data),
                            "prepared asset reference count overflow");
                        return {};
                    }
                    ++prepared->m_ReferenceCount;
                    return candidateHandle;
                }
                return RecordExistingIncrement(candidateHandle, data)
                    ? candidateHandle
                    : AssetHandle{};
            }

            if (m_LoadStack.size() >= MaxAssetDependencyDepth)
            {
                SetFailure(
                    AssetAcquisitionPrepareErrorCode::DependencyDepthExceeded,
                    MakeCanonicalReference(data),
                    "asset dependency depth limit 64 exceeded");
                return {};
            }
            LoadedAsset imported;
            if (!ImportForPreparation(data, authoritativeContent, imported))
            {
                return {};
            }
            m_LoadStack.push_back(data.m_Id);
            const bool bound = BindRenderDependencies(imported);
            m_LoadStack.pop_back();
            if (!bound)
            {
                return {};
            }

            const AssetHandle handle =
                m_DependencyPlan.m_DetachedInsertions.Emplace(std::move(imported));
            if (!handle.IsValid())
            {
                SetFailure(
                    AssetAcquisitionPrepareErrorCode::HandleCapacityOverflow,
                    MakeCanonicalReference(data),
                    "detached HandleTable capacity is exhausted");
                return {};
            }
            const auto [pathIt, pathInserted] =
                m_DependencyPlan.m_CandidateByPath.emplace(data.m_Path, handle);
            const auto [idIt, idInserted] =
                m_DependencyPlan.m_CandidateById.emplace(data.m_Id, handle);
            (void)pathIt;
            (void)idIt;
            if (!pathInserted || !idInserted)
            {
                SetFailure(
                    AssetAcquisitionPrepareErrorCode::CacheConflict,
                    MakeCanonicalReference(data),
                    "candidate cache insertion conflicted with an existing identity");
                return {};
            }
            return handle;
        }

        [[nodiscard]] bool BindRenderDependencies(
            LoadedAsset& loaded, std::span<const AssetHandle> prior = {},
            std::vector<AssetHandle>* retired = nullptr)
        {
            std::vector<AssetHandle> unused(prior.begin(), prior.end());
            const auto acquire = [&](const AssetReference& reference, AssetType expected)
            {
                const AssetData* dependency = ResolveCanonical(reference);
                if (dependency == nullptr)
                {
                    return AssetHandle{};
                }
                if (dependency->m_Type != expected)
                {
                    SetFailure(AssetAcquisitionPrepareErrorCode::TypeMismatch, reference,
                        "render payload dependency has the wrong type");
                    return AssetHandle{};
                }
                if (std::ranges::find(m_LoadStack, dependency->m_Id) != m_LoadStack.end())
                {
                    SetFailure(AssetAcquisitionPrepareErrorCode::DependencyCycle, reference,
                        "asset dependency cycle detected during render dependency binding");
                    return AssetHandle{};
                }
                if (!unused.empty())
                {
                    const auto handle = FindCandidateHandle(*dependency);
                    if (m_Failure.m_Code != AssetAcquisitionPrepareErrorCode::None)
                    {
                        return AssetHandle{};
                    }
                    const auto found = handle.IsValid()
                        ? std::find(unused.begin(), unused.end(), handle) : unused.end();
                    if (found != unused.end())
                    {
                        unused.erase(found);
                        return handle;
                    }
                }
                return AcquireOrTransfer(*dependency, {});
            };

            if (loaded.m_Material != nullptr)
            {
                loaded.m_Material = CloneMaterialForManager(*loaded.m_Material);
                if (const auto& reference = loaded.m_Material->GetParent(); reference.IsValid())
                {
                    const auto handle = acquire(reference, AssetType::Material);
                    if (!handle.IsValid())
                        return false;
                    const MaterialAsset* parent = nullptr;
                    const auto refreshed = m_RefreshedMaterials.find(handle.m_Index);
                    if (refreshed != m_RefreshedMaterials.end())
                        parent = refreshed->second.Get();
                    else
                    {
                        const auto* record = m_DependencyPlan.m_DetachedInsertions.ResolvePrepared(handle);
                        if (!record)
                            record = m_Manager.m_LoadedAssets.Resolve(handle);
                        if (record)
                            parent = record->m_Material.Get();
                    }
                    if (!parent)
                    {
                        SetFailure(AssetAcquisitionPrepareErrorCode::TypeMismatch, reference,
                            "material parent did not resolve to a material payload");
                        return false;
                    }
                    loaded.m_Material->ApplyParent(*parent);
                    loaded.m_DependentHandles.push_back(handle);
                }
                for (const auto slot : MaterialTextureSlots)
                {
                    const auto& reference = loaded.m_Material->GetTextureReference(slot);
                    if (!reference.IsValid())
                    {
                        continue;
                    }
                    const auto handle = acquire(reference, AssetType::Texture);
                    if (!handle.IsValid())
                    {
                        return false;
                    }
                    // The clone is private to this plan. Its bindings become visible
                    // together with the payload and the manager revision at publication.
                    loaded.m_Material->m_LoadedTextureHandles[static_cast<std::size_t>(slot)] = handle;
                    loaded.m_DependentHandles.push_back(handle);
                }
            }
            if (loaded.m_StaticMesh != nullptr)
            {
                for (const auto& section : loaded.m_StaticMesh->GetSections())
                {
                    AssetHandle handle;
                    if (section.m_Material.IsValid())
                    {
                        handle = acquire(section.m_Material, AssetType::Material);
                        if (!handle.IsValid())
                        {
                            return false;
                        }
                        loaded.m_DependentHandles.push_back(handle);
                    }
                    loaded.m_MeshSectionMaterials.push_back(handle);
                }
            }
            if (retired != nullptr)
            {
                retired->insert(retired->end(), unused.begin(), unused.end());
            }
            return true;
        }

        [[nodiscard]] bool ImportForPreparation(
            const AssetData& data, std::span<const std::byte> bytes, LoadedAsset& imported)
        {
            if (!m_Manager.m_Importer->HasImporter(data.m_Type, data.m_SourceFile))
            {
                SetFailure(AssetAcquisitionPrepareErrorCode::MissingImporter, MakeCanonicalReference(data),
                    "no importer is registered for the requested asset");
                return false;
            }
            std::string snapshot;
            if (m_RegistryCandidate != nullptr)
            {
                const auto digest = data.m_Tags.find("AntImportPayloadSHA256");
                if (m_RegistryCandidate->m_bMaterialUpdate &&
                    m_RegistryCandidate->m_AuthoritativeAssetPath == data.m_Path)
                {
                    bytes = m_RegistryCandidate->m_AuthoritativeContent;
                }
                else if (digest != data.m_Tags.end() ||
                    (data.m_Type == AssetType::Material && data.m_MaterialSourceDigest != Ant::Sha256Digest{}))
                {
                    const auto maxBytes = data.m_Type == AssetType::Heightfield
                        ? MaxAntHeightfieldBytes : std::numeric_limits<std::size_t>::max();
                    auto source = ReadAssetSourceFile(data.m_SourceFile, maxBytes);
                    if (digest != data.m_Tags.end() && (!source ||
                        Ant::IO::AtomicFileWriter::ComputeFingerprint(source.GetValue()).ToHexString() != digest->second))
                    {
                        SetFailure(AssetAcquisitionPrepareErrorCode::ImportFailure, MakeCanonicalReference(data),
                            "native payload does not match the import receipt");
                        return false;
                    }
                    if (!source || (data.m_Type == AssetType::Material &&
                        data.m_MaterialSourceDigest != Ant::Sha256Digest{} &&
                        Ant::ComputeSha256(std::as_bytes(std::span(source.GetValue()))) != data.m_MaterialSourceDigest))
                    {
                        SetFailure(AssetAcquisitionPrepareErrorCode::ImportFailure, MakeCanonicalReference(data),
                            "material payload changed during asset refresh");
                        return false;
                    }
                    snapshot = std::move(source.GetValue());
                    bytes = std::as_bytes(std::span(snapshot));
                }
            }
            m_Manager.m_bImporterOwnershipViolation = false;
            AssetImportResult result;
            {
                ImporterExecutionGuard guard(m_Manager.m_bImporterExecutionActive);
                result = bytes.empty() ? m_Manager.m_Importer->Import(data)
                                       : m_Manager.m_Importer->Import(data, bytes);
            }
            if (std::exchange(m_Manager.m_bImporterOwnershipViolation, false))
            {
                SetFailure(AssetAcquisitionPrepareErrorCode::ImporterOwnershipViolation, MakeCanonicalReference(data),
                    "importer attempted an AssetManager ownership operation");
                return false;
            }
            if (m_RegistryLease.HadMutationViolation())
            {
                SetFailure(AssetAcquisitionPrepareErrorCode::RegistryMutationViolation, MakeCanonicalReference(data),
                    "importer attempted an AssetRegistry mutation");
                return false;
            }
            if (!result.IsValid())
            {
                SetFailure(AssetAcquisitionPrepareErrorCode::ImportFailure, MakeCanonicalReference(data),
                    std::move(result.m_ErrorMessage));
                return false;
            }
            auto validation = ValidateImportedAsset(result.m_LoadedAsset, data);
            if (!validation.IsValid())
            {
                SetFailure(AssetAcquisitionPrepareErrorCode::ImportFailure, MakeCanonicalReference(data),
                    std::move(validation.m_ErrorMessage));
                return false;
            }
            imported = std::move(result.m_LoadedAsset);
            return true;
        }

        AssetManager& m_Manager;
        PreparedAssetAcquisitionPublication::State* m_LedgerPlan = nullptr;
        PreparedDependencyAcquisitions& m_DependencyPlan;
        const PreparedAssetRegistryPublication::State* m_RegistryCandidate = nullptr;
        AssetRegistry::PreparationLease& m_RegistryLease;
        AssetAcquisitionPrepareFailure m_Failure;
        std::map<AssetId, AssetAcquisitionRecord> m_OldRecords;
        std::vector<AssetId> m_OldRecordOrder;
        std::set<AssetId> m_TransferredOldIdentities;
        std::map<std::uint32_t, Ant::SharedPtr<MaterialAsset>> m_RefreshedMaterials;
        std::vector<AssetId> m_LoadStack;
    };

    namespace
    {
        [[nodiscard]] std::uint64_t NextManagerRevision(
            std::uint64_t revision) noexcept
        {
            return revision == std::numeric_limits<std::uint64_t>::max()
                ? 1
                : revision + 1;
        }

        [[nodiscard]] AssetAcquisitionPreparation MakeAcquisitionFailure(
            AssetAcquisitionPrepareErrorCode code,
            std::string message,
            AssetReference reference = {})
        {
            return AssetAcquisitionPreparation::Failure(
                AssetAcquisitionPrepareFailure{
                    .m_Code = code,
                    .m_FailingReference = std::move(reference),
                    .m_Message = std::move(message),
                });
        }

        [[nodiscard]] AssetAcquisitionPrepareErrorCode MapExtractionFailure(
            AssetDependencyExtractionErrorCode code) noexcept
        {
            return code == AssetDependencyExtractionErrorCode::AllocationFailed
                ? AssetAcquisitionPrepareErrorCode::AllocationFailed
                : AssetAcquisitionPrepareErrorCode::DependencyExtractionFailed;
        }
    }

    AssetAcquisitionPreparation AssetManager::PrepareAcquisitionReplacement(
        AssetAcquisitionBatchRequest request)
    {
        return PrepareAcquisition(std::move(request), nullptr, nullptr);
    }

    AssetAcquisitionPreparation AssetManager::PrepareSceneContentUpdate(
        AssetRegistry& registry, AssetAcquisitionBatchRequest request)
    {
        return PrepareAcquisition(std::move(request), &registry, nullptr);
    }

    AssetAcquisitionPreparation AssetManager::PrepareAcquisition(
        AssetAcquisitionBatchRequest request, AssetRegistry* sceneUpdateRegistry,
        const PreparedAssetRegistryPublication* additiveCandidate)
    {
        if (RejectImporterOwnershipOperation())
        {
            return MakeAcquisitionFailure(
                AssetAcquisitionPrepareErrorCode::ManagerBusy,
                "AssetManager is busy");
        }
        if (m_bPermanentTeardown ||
            m_ActiveLoadContext != nullptr || m_bOwnershipMutationActive ||
            m_bCommitPermitActive)
        {
            return MakeAcquisitionFailure(
                AssetAcquisitionPrepareErrorCode::ManagerBusy,
                "AssetManager is busy");
        }
        if (!m_DeferredRetiredReleases.empty())
        {
            return MakeAcquisitionFailure(
                AssetAcquisitionPrepareErrorCode::DeferredCleanupPending,
                "deferred retired acquisitions must be drained first");
        }
        if (m_Registry == nullptr || m_Importer == nullptr ||
            !IsRegistryRevisionCurrent(m_RegistryRevision))
        {
            return MakeAcquisitionFailure(
                AssetAcquisitionPrepareErrorCode::RegistryChanged,
                "AssetManager Registry binding is stale");
        }
        if (sceneUpdateRegistry != nullptr && (sceneUpdateRegistry != m_Registry || !request.m_Scene.has_value()))
        {
            return MakeAcquisitionFailure(AssetAcquisitionPrepareErrorCode::InvalidSceneReference,
                "Scene content update requires a Scene in the bound Registry");
        }
        if (!request.m_Scene.has_value() &&
            !request.m_AuthoritativeSceneContent.empty())
        {
            return MakeAcquisitionFailure(
                AssetAcquisitionPrepareErrorCode::InvalidSceneReference,
                "an absent Scene requests the explicit Empty ledger and cannot carry bytes");
        }
        if (request.m_Scene.has_value() &&
            (!request.m_Scene->IsValid() || !request.m_Scene->IsPersistent() ||
             (request.m_Scene->GetTypeHint() != AssetType::Unknown &&
              request.m_Scene->GetTypeHint() != AssetType::Scene)))
        {
            return MakeAcquisitionFailure(
                AssetAcquisitionPrepareErrorCode::InvalidSceneReference,
                "Scene acquisition requires a persistent Scene reference",
                request.m_Scene.value_or(AssetReference{}));
        }
        if (request.m_Scene.has_value() && additiveCandidate == nullptr &&
            request.m_AuthoritativeSceneContent.empty())
        {
            return MakeAcquisitionFailure(
                AssetAcquisitionPrepareErrorCode::AuthoritativeSceneContentRequired,
                "standalone Scene acquisition requires authoritative content",
                *request.m_Scene);
        }

        const std::uint64_t registryRevision = m_Registry->GetRevision();
        const std::uint64_t configurationRevision =
            m_Registry->GetExtractorConfigurationRevision();
        AssetRegistry::PreparationLease registryLease =
            m_Registry->AcquirePreparationLease(
                registryRevision,
                configurationRevision);
        if (!registryLease.IsValid())
        {
            return MakeAcquisitionFailure(
                AssetAcquisitionPrepareErrorCode::RegistryChanged,
                "could not acquire a stable Registry preparation lease");
        }
        OwnershipMutationGuard ownershipMutationGuard(m_bOwnershipMutationActive);

        try
        {
            Ant::UniquePtr<PreparedAssetAcquisitionPublication::State> state =
                Ant::MakeUnique<PreparedAssetAcquisitionPublication::State>();
            state->m_Manager = this;
            state->m_Registry = m_Registry;
            state->m_Importer = m_Importer;
            state->m_CapturedRegistryRevision = registryRevision;
            state->m_CapturedExtractorConfigurationRevision =
                configurationRevision;
            state->m_CapturedManagerRevision = m_MutationRevision;
            state->m_PublishedManagerRevision =
                NextManagerRevision(m_MutationRevision);
            state->m_DependencyPlan.m_DetachedInsertions =
                m_LoadedAssets.PrepareDetachedInsertionBatch();
            state->m_DependencyPlan.m_CandidateByPath = m_ByPath;
            state->m_DependencyPlan.m_CandidateById = m_ById;

            std::optional<AssetData> sceneData;
            std::vector<AssetReference> dependencies;
            std::span<const std::byte> effectiveContent;
            if (request.m_Scene.has_value())
            {
                state->m_AuthoritativeContent.assign(
                    request.m_AuthoritativeSceneContent.begin(), request.m_AuthoritativeSceneContent.end());
                AuthoritativeAssetDependencyPreparationResult extraction =
                    m_Registry->ExtractAuthoritativeDependenciesForPreparation(
                        registryLease,
                        *request.m_Scene,
                        state->m_AuthoritativeContent, additiveCandidate);
                if (!extraction.HasValue())
                {
                    return MakeAcquisitionFailure(
                        MapExtractionFailure(extraction.GetError().m_Code),
                        extraction.GetError().m_Message,
                        *request.m_Scene);
                }
                sceneData = extraction.GetValue().m_CanonicalData;
                sceneData->m_SourceContentError.clear();
                dependencies = std::move(extraction.GetValue().m_Dependencies);
                sceneData->m_Dependencies = dependencies;
                if (sceneUpdateRegistry != nullptr)
                {
                    const auto it = sceneUpdateRegistry->m_ById.find(sceneData->m_Id);
                    if (it == sceneUpdateRegistry->m_ById.end())
                    {
                        return MakeAcquisitionFailure(AssetAcquisitionPrepareErrorCode::MissingRegistryEntry,
                            "registered Scene disappeared before preparing its content update");
                    }
                    const AssetData& registered = sceneUpdateRegistry->m_Assets[it->second];
                    if (!registered.m_SourceContentError.empty())
                    {
                        auto& diagnostics = state->m_RepairedSceneDiagnostics.emplace(sceneUpdateRegistry->m_Diagnostics);
                        std::erase_if(diagnostics, [&](const AssetDiagnostic& record)
                        {
                            return record.m_AssetPath == registered.m_Path &&
                                record.m_SourceFile == registered.m_SourceFile && record.m_Message == registered.m_SourceContentError;
                        });
                    }
                    if (state->m_RepairedSceneDiagnostics || registered.m_Dependencies != dependencies)
                    {
                        state->m_SceneUpdateRegistry = sceneUpdateRegistry;
                        state->m_SceneUpdateIndex = it->second;
                        state->m_RegistrySceneDependencies = dependencies;
                        state->m_UpdatedRegistryRevision = NextManagerRevision(registryRevision);
                    }
                }
                effectiveContent = extraction.GetValue().m_EffectiveContent;
                state->m_ContentDigest = extraction.GetValue().m_ContentDigest;
            }

            PreparedAcquisitionBuilder builder(*this, *state, registryLease);
            if (!builder.Build(
                    request.m_Scene.has_value()
                        ? AssetAcquisitionLedgerKind::SceneRooted
                        : AssetAcquisitionLedgerKind::Empty,
                    sceneData,
                    dependencies,
                    effectiveContent,
                    request.m_CurrentLedger))
            {
                return AssetAcquisitionPreparation::Failure(builder.GetFailure());
            }
            if (registryLease.HadMutationViolation())
            {
                return MakeAcquisitionFailure(
                    AssetAcquisitionPrepareErrorCode::RegistryMutationViolation,
                    "Registry mutation was attempted during acquisition preparation");
            }
            if (m_Registry->GetRevision() != registryRevision ||
                m_Registry->GetExtractorConfigurationRevision() !=
                    configurationRevision)
            {
                return MakeAcquisitionFailure(
                    AssetAcquisitionPrepareErrorCode::RegistryChanged,
                    "Registry changed during acquisition preparation");
            }
            state->m_RegistryLease = std::move(registryLease);
            return AssetAcquisitionPreparation::Success(
                PreparedAssetAcquisitionPublication(std::move(state)));
        }
        catch (const std::bad_alloc&)
        {
            return MakeAcquisitionFailure(
                AssetAcquisitionPrepareErrorCode::AllocationFailed,
                "acquisition preparation allocation failed");
        }
        catch (const std::exception& exception)
        {
            return MakeAcquisitionFailure(
                AssetAcquisitionPrepareErrorCode::ImportFailure,
                std::string("acquisition preparation threw: ") + exception.what());
        }
        catch (...)
        {
            return MakeAcquisitionFailure(
                AssetAcquisitionPrepareErrorCode::ImportFailure,
                "acquisition preparation threw");
        }
    }

    AssetAcquisitionPreparation
    AssetManager::PreparePathlessSceneDependencyAcquisitionReplacement(
        PathlessSceneDependencyAcquisitionRequest request)
    {
        if (RejectImporterOwnershipOperation())
        {
            return MakeAcquisitionFailure(
                AssetAcquisitionPrepareErrorCode::ManagerBusy,
                "AssetManager is busy");
        }
        if (request.m_AuthoritativeSceneContent.empty())
        {
            return MakeAcquisitionFailure(
                AssetAcquisitionPrepareErrorCode::AuthoritativeSceneContentRequired,
                "pathless recovery requires authoritative Scene content");
        }
        if (m_bPermanentTeardown ||
            m_ActiveLoadContext != nullptr || m_bOwnershipMutationActive ||
            m_bCommitPermitActive)
        {
            return MakeAcquisitionFailure(
                AssetAcquisitionPrepareErrorCode::ManagerBusy,
                "AssetManager is busy");
        }
        if (!m_DeferredRetiredReleases.empty())
        {
            return MakeAcquisitionFailure(
                AssetAcquisitionPrepareErrorCode::DeferredCleanupPending,
                "deferred retired acquisitions must be drained first");
        }
        if (m_Registry == nullptr || m_Importer == nullptr ||
            !IsRegistryRevisionCurrent(m_RegistryRevision))
        {
            return MakeAcquisitionFailure(
                AssetAcquisitionPrepareErrorCode::RegistryChanged,
                "AssetManager Registry binding is stale");
        }

        const std::uint64_t registryRevision = m_Registry->GetRevision();
        const std::uint64_t configurationRevision =
            m_Registry->GetExtractorConfigurationRevision();
        AssetRegistry::PreparationLease registryLease =
            m_Registry->AcquirePreparationLease(
                registryRevision,
                configurationRevision);
        if (!registryLease.IsValid())
        {
            return MakeAcquisitionFailure(
                AssetAcquisitionPrepareErrorCode::RegistryChanged,
                "could not acquire a stable Registry preparation lease");
        }
        OwnershipMutationGuard ownershipMutationGuard(m_bOwnershipMutationActive);

        try
        {
            Ant::UniquePtr<PreparedAssetAcquisitionPublication::State> state =
                Ant::MakeUnique<PreparedAssetAcquisitionPublication::State>();
            state->m_Manager = this;
            state->m_Registry = m_Registry;
            state->m_Importer = m_Importer;
            state->m_CapturedRegistryRevision = registryRevision;
            state->m_CapturedExtractorConfigurationRevision =
                configurationRevision;
            state->m_CapturedManagerRevision = m_MutationRevision;
            state->m_PublishedManagerRevision =
                NextManagerRevision(m_MutationRevision);
            state->m_AuthoritativeContent.assign(
                request.m_AuthoritativeSceneContent.begin(),
                request.m_AuthoritativeSceneContent.end());
            state->m_DependencyPlan.m_DetachedInsertions =
                m_LoadedAssets.PrepareDetachedInsertionBatch();
            state->m_DependencyPlan.m_CandidateByPath = m_ByPath;
            state->m_DependencyPlan.m_CandidateById = m_ById;

            AuthoritativeAssetDependencyPreparationResult extraction =
                m_Registry->ExtractPathlessAuthoritativeDependenciesForPreparation(
                    registryLease,
                    state->m_AuthoritativeContent);
            if (!extraction.HasValue())
            {
                return MakeAcquisitionFailure(
                    MapExtractionFailure(extraction.GetError().m_Code),
                    extraction.GetError().m_Message);
            }
            state->m_ContentDigest = extraction.GetValue().m_ContentDigest;
            PreparedAcquisitionBuilder builder(*this, *state, registryLease);
            if (!builder.Build(
                    AssetAcquisitionLedgerKind::PathlessSceneDependencies,
                    std::nullopt,
                    extraction.GetValue().m_Dependencies,
                    {},
                    request.m_CurrentLedger))
            {
                return AssetAcquisitionPreparation::Failure(builder.GetFailure());
            }
            if (const auto* update = request.m_PrefabUpdate)
            {
                const auto extractor = m_Registry->m_DependencyExtractors.find(AssetType::Prefab);
                const auto index = m_Registry->m_ById.find(update->m_Asset.GetId());
                if (update->m_Registry != m_Registry || !update->m_Asset.IsPersistent() ||
                    update->m_Asset.GetTypeHint() != AssetType::Prefab ||
                    update->m_AuthoritativeContent.empty() ||
                    index == m_Registry->m_ById.end() || extractor == m_Registry->m_DependencyExtractors.end())
                    return MakeAcquisitionFailure(AssetAcquisitionPrepareErrorCode::InvalidDependencyReference,
                        "edited prefab must resolve in the active Registry");
                AssetData prefab = m_Registry->m_Assets[index->second];
                if (prefab.m_Type != AssetType::Prefab || prefab.m_Path != update->m_Asset.GetAssetPath())
                    return MakeAcquisitionFailure(AssetAcquisitionPrepareErrorCode::InvalidDependencyReference,
                        "edited prefab reference differs from its registered asset");
                auto description = extractor->second->DescribeContent({
                    .m_AssetData = prefab, .m_AuthoritativeContent = update->m_AuthoritativeContent});
                if (!description)
                    return MakeAcquisitionFailure(MapExtractionFailure(description.GetError().m_Code),
                        description.GetError().m_Message);
                prefab.m_Dependencies = std::move(description.GetValue().m_Dependencies);
                if (!builder.PreparePrefabUpdate(prefab, update->m_AuthoritativeContent))
                    return AssetAcquisitionPreparation::Failure(builder.GetFailure());
                state->m_PrefabUpdateRegistry = update->m_Registry;
                state->m_PrefabUpdateIndex = index->second;
                state->m_RegistryPrefabDependencies = std::move(prefab.m_Dependencies);
                state->m_UpdatedRegistryRevision = NextManagerRevision(registryRevision);
            }
            if (registryLease.HadMutationViolation())
            {
                return MakeAcquisitionFailure(
                    AssetAcquisitionPrepareErrorCode::RegistryMutationViolation,
                    "Registry mutation was attempted during acquisition preparation");
            }
            state->m_RegistryLease = std::move(registryLease);
            return AssetAcquisitionPreparation::Success(
                PreparedAssetAcquisitionPublication(std::move(state)));
        }
        catch (const std::bad_alloc&)
        {
            return MakeAcquisitionFailure(
                AssetAcquisitionPrepareErrorCode::AllocationFailed,
                "pathless acquisition preparation allocation failed");
        }
        catch (const std::exception& exception)
        {
            return MakeAcquisitionFailure(
                AssetAcquisitionPrepareErrorCode::ImportFailure,
                std::string("pathless acquisition preparation threw: ") +
                    exception.what());
        }
        catch (...)
        {
            return MakeAcquisitionFailure(
                AssetAcquisitionPrepareErrorCode::ImportFailure,
                "pathless acquisition preparation threw");
        }
    }

    AssetStateCommitPermitResult
    AssetManager::AcquirePreparedAcquisitionCommitPermit(
        PreparedAssetAcquisitionPublication&& prepared) noexcept
    {
        if (RejectImporterOwnershipOperation())
        {
            return AssetStateCommitPermitResult{
                .m_Status = AssetStateCommitPermitStatus::Busy,
            };
        }
        const auto reject = [&prepared](AssetStateCommitPermitStatus status) noexcept
        {
            prepared.Abort();
            return AssetStateCommitPermitResult{ .m_Status = status };
        };
        PreparedAssetAcquisitionPublication::State* state = prepared.m_State.Get();
        if (state == nullptr || state->m_Phase != PreparedAcquisitionPhase::Prepared)
        {
            return reject(AssetStateCommitPermitStatus::InvalidOrConsumedToken);
        }
        if (state->m_Manager != this)
        {
            return reject(AssetStateCommitPermitStatus::WrongManager);
        }
        if (state->m_Registry != m_Registry || state->m_Importer != m_Importer)
        {
            return reject(AssetStateCommitPermitStatus::WrongRegistry);
        }
        if (m_bPermanentTeardown ||
            m_ActiveLoadContext != nullptr || m_bOwnershipMutationActive ||
            m_bCommitPermitActive)
        {
            return reject(AssetStateCommitPermitStatus::Busy);
        }
        if (!m_DeferredRetiredReleases.empty())
        {
            return reject(AssetStateCommitPermitStatus::DeferredCleanupPending);
        }
        if (m_Registry == nullptr || !state->m_RegistryLease.IsValid() ||
            m_Registry->GetRevision() != state->m_CapturedRegistryRevision ||
            m_Registry->GetExtractorConfigurationRevision() !=
                state->m_CapturedExtractorConfigurationRevision)
        {
            return reject(AssetStateCommitPermitStatus::StaleRegistry);
        }
        if (m_MutationRevision != state->m_CapturedManagerRevision ||
            !state->m_DependencyPlan.m_DetachedInsertions.IsCurrent())
        {
            return reject(AssetStateCommitPermitStatus::StaleManager);
        }
        if (state->m_bHasCurrentLedgerBinding)
        {
            Ant::SharedPtr<AssetAcquisitionLedger::State> currentLedgerState =
                state->m_CurrentLedgerState.Lock();
            if (currentLedgerState == nullptr || currentLedgerState->m_bRetired ||
                currentLedgerState->m_Manager != this ||
                currentLedgerState->m_PublicationIdentity !=
                    state->m_CapturedCurrentLedgerPublicationIdentity)
            {
                return reject(AssetStateCommitPermitStatus::WrongCurrentLedger);
            }
            state->m_LockedCurrentLedgerState = std::move(currentLedgerState);
        }
        if (state->m_PreallocatedPermit == nullptr)
        {
            return reject(AssetStateCommitPermitStatus::InvalidOrConsumedToken);
        }

        Ant::UniquePtr<AssetStateCommitPermit::State> permitState =
            std::move(state->m_PreallocatedPermit);
        state->m_Phase = PreparedAcquisitionPhase::Permitted;
        permitState->m_Manager = this;
        permitState->m_RegistryLease = std::move(state->m_RegistryLease);
        permitState->m_bHasLedgerReplacement = true;
        permitState->m_Acquisition = std::move(prepared.m_State);
        m_bOwnershipMutationActive = true;
        m_bCommitPermitActive = true;
        return AssetStateCommitPermitResult{
            .m_Status = AssetStateCommitPermitStatus::PermitAcquired,
            .m_Permit = AssetStateCommitPermit(std::move(permitState)),
        };
    }

    Ant::Result<PreparedAssetManagerRebind, AssetManagerRebindPrepareFailure>
    AssetManager::PrepareCompatibleRebind(
        PreparedAssetRegistryPublication& registryPublication,
        AssetManagerRebindRequest request)
    {
        const auto fail = [](AssetManagerRebindPrepareError code, std::string message)
        {
            return Ant::Result<
                PreparedAssetManagerRebind,
                AssetManagerRebindPrepareFailure>::Failure(
                AssetManagerRebindPrepareFailure{
                    .m_Code = code,
                    .m_Message = std::move(message),
                });
        };
        if (RejectImporterOwnershipOperation())
        {
            return fail(
                AssetManagerRebindPrepareError::ManagerBusy,
                "AssetManager or Registry is busy");
        }
        PreparedAssetRegistryPublication::State* registryState =
            registryPublication.m_State.Get();
        if (registryState == nullptr ||
            registryState->m_Phase != RegistryPublicationPhase::Unpaired)
        {
            return fail(
                AssetManagerRebindPrepareError::InvalidRegistryPublication,
                "Registry publication token is invalid or already paired");
        }
        if (registryState->m_Destination != m_Registry)
        {
            return fail(
                AssetManagerRebindPrepareError::WrongRegistry,
                "Registry publication token targets another Registry");
        }
        if (m_bPermanentTeardown ||
            m_ActiveLoadContext != nullptr || m_bOwnershipMutationActive ||
            m_bCommitPermitActive || m_Registry->IsMutationActive())
        {
            return fail(
                AssetManagerRebindPrepareError::ManagerBusy,
                "AssetManager or Registry is busy");
        }
        if (!m_DeferredRetiredReleases.empty())
        {
            return fail(
                AssetManagerRebindPrepareError::DeferredCleanupPending,
                "deferred retired acquisitions must be drained first");
        }
        if (m_RegistryRevision != registryState->m_CapturedRevision ||
            m_Registry->GetRevision() != registryState->m_CapturedRevision ||
            m_Registry->GetExtractorConfigurationRevision() !=
                registryState->m_CapturedConfigurationRevision)
        {
            return fail(
                AssetManagerRebindPrepareError::StaleRegistry,
                "Registry publication or AssetManager binding is stale");
        }
        if (request.m_AcquisitionReplacement != nullptr &&
            (registryState->m_bFullScan || !request.m_AcquisitionReplacement->m_Scene.has_value()))
        {
            return fail(
                AssetManagerRebindPrepareError::AcquisitionRequiresAdditiveCandidate,
                "paired Scene acquisition requires an additive Scene candidate");
        }
        if (request.m_bRefreshImportedAssets && !registryState->m_bFullScan && !registryState->m_bMaterialUpdate)
        {
            return fail(AssetManagerRebindPrepareError::InvalidRegistryPublication,
                "imported payload refresh requires a full Registry candidate");
        }

        try
        {
            Ant::UniquePtr<PreparedAssetManagerRebind::State> state =
                Ant::MakeUnique<PreparedAssetManagerRebind::State>();
            if (request.m_AcquisitionReplacement != nullptr)
            {
                auto acquisition = PrepareAcquisition(
                    *request.m_AcquisitionReplacement, nullptr, &registryPublication);
                if (!acquisition.HasValue())
                {
                    AssetManagerRebindPrepareFailure failure{
                        .m_Code = AssetManagerRebindPrepareError::AcquisitionPreparationFailed,
                        .m_Message = acquisition.GetError().m_Message,
                    };
                    failure.m_AcquisitionFailure.emplace(std::move(acquisition.GetError()));
                    return Ant::Result<PreparedAssetManagerRebind, AssetManagerRebindPrepareFailure>::Failure(
                        std::move(failure));
                }
                state->m_Acquisition.emplace(std::move(acquisition.GetValue()));
            }
            OwnershipMutationGuard ownershipMutationGuard(m_bOwnershipMutationActive);
            auto registryLease = request.m_bRefreshImportedAssets
                ? m_Registry->AcquirePreparationLease(registryState->m_CapturedRevision,
                    registryState->m_CapturedConfigurationRevision)
                : AssetRegistry::PreparationLease{};
            if (request.m_bRefreshImportedAssets && !registryLease.IsValid())
            {
                return fail(AssetManagerRebindPrepareError::StaleRegistry,
                    "could not guard Registry during imported payload refresh");
            }
            state->m_Manager = this;
            state->m_Registry = registryState->m_Destination;
            state->m_RegistryPublication = registryState;
            state->m_CapturedManagerRevision = m_MutationRevision;
            state->m_PublishedManagerRevision =
                NextManagerRevision(m_MutationRevision);
            state->m_LoadedAssetUpdates.reserve(m_ByPath.size());

            std::vector<AssetHandle> visitedHandles;
            visitedHandles.reserve(m_ByPath.size());
            std::vector<AssetHandle> removedImportedHandles;
            std::size_t persistentHandleCount = 0;
            for (const auto& [path, handle] : m_ByPath)
            {
                if (std::find(visitedHandles.begin(), visitedHandles.end(), handle) !=
                    visitedHandles.end())
                {
                    return fail(
                        AssetManagerRebindPrepareError::CorruptCacheBijection,
                        "multiple path cache entries reference one loaded handle");
                }
                LoadedAsset* loaded = m_LoadedAssets.Resolve(handle);
                if (loaded == nullptr || loaded->m_Data.m_Path != path)
                {
                    return fail(
                        AssetManagerRebindPrepareError::CorruptCacheBijection,
                        "loaded asset and path cache are not a canonical bijection");
                }
                const bool persistent = loaded->m_Data.m_Id.IsPersistent();
                const AssetData* candidateData = nullptr;
                if (persistent)
                {
                    ++persistentHandleCount;
                    const auto currentId = m_ById.find(loaded->m_Data.m_Id);
                    if (currentId == m_ById.end() || currentId->second != handle)
                    {
                        return fail(
                            AssetManagerRebindPrepareError::CorruptCacheBijection,
                            "loaded asset is missing its matching persistent-ID cache key");
                    }
                    const auto candidateId =
                        registryState->m_ById.find(loaded->m_Data.m_Id);
                    if (candidateId == registryState->m_ById.end())
                    {
                        if (request.m_bRefreshImportedAssets &&
                            (loaded->m_Type == AssetType::StaticMesh || loaded->m_Type == AssetType::Material ||
                                loaded->m_Type == AssetType::Texture || loaded->m_Type == AssetType::Heightfield) &&
                            loaded->m_Data.m_Tags.contains("AntImportPayloadSHA256"))
                        {
                            removedImportedHandles.push_back(handle);
                            visitedHandles.push_back(handle);
                            continue;
                        }
                        return fail(
                            AssetManagerRebindPrepareError::MissingLoadedIdentity,
                            "candidate Registry removed a currently loaded identity");
                    }
                    candidateData = &registryState->m_Assets[candidateId->second];
                }
                else
                {
                    const auto candidatePath =
                        registryState->m_ByPath.find(path.ToString());
                    if (candidatePath == registryState->m_ByPath.end())
                    {
                        return fail(
                            AssetManagerRebindPrepareError::
                                IncompatibleTransientIdentity,
                            "candidate Registry changed a transient asset path");
                    }
                    candidateData =
                        &registryState->m_Assets[candidatePath->second];
                    if (candidateData->m_Id.IsPersistent() ||
                        candidateData->m_Path != loaded->m_Data.m_Path)
                    {
                        return fail(
                            AssetManagerRebindPrepareError::
                                IncompatibleTransientIdentity,
                            "candidate Registry changed a transient asset identity");
                    }
                }
                if (candidateData->m_Type != loaded->m_Type)
                {
                    return fail(
                        AssetManagerRebindPrepareError::LoadedTypeChanged,
                        "candidate Registry changed a loaded asset type");
                }
                for (const AssetHandle dependency : loaded->m_DependentHandles)
                {
                    const LoadedAsset* dependent = m_LoadedAssets.Resolve(dependency);
                    bool dependencyPresent = false;
                    if (dependent != nullptr)
                    {
                        if (dependent->m_Data.m_Id.IsPersistent())
                        {
                            dependencyPresent = registryState->m_ById.contains(
                                dependent->m_Data.m_Id);
                        }
                        else
                        {
                            const auto candidateDependency =
                                registryState->m_ByPath.find(
                                    dependent->m_Data.m_Path.ToString());
                            dependencyPresent =
                                candidateDependency != registryState->m_ByPath.end() &&
                                !registryState
                                     ->m_Assets[candidateDependency->second]
                                     .m_Id.IsPersistent() &&
                                registryState
                                        ->m_Assets[candidateDependency->second]
                                        .m_Type == dependent->m_Type;
                        }
                    }
                    if (dependent == nullptr || (!request.m_bRefreshImportedAssets && !dependencyPresent))
                    {
                        return fail(
                            AssetManagerRebindPrepareError::
                                BrokenLoadedDependencyClosure,
                            "candidate Registry breaks a loaded dependency closure");
                    }
                }
                const auto [pathIt, pathInserted] =
                    state->m_DependencyPlan.m_CandidateByPath.emplace(candidateData->m_Path, handle);
                bool idInserted = true;
                if (candidateData->m_Id.IsPersistent())
                {
                    idInserted = state->m_DependencyPlan.m_CandidateById
                                     .emplace(candidateData->m_Id, handle)
                                     .second;
                }
                (void)pathIt;
                if (!pathInserted || !idInserted)
                {
                    return fail(
                        AssetManagerRebindPrepareError::CorruptCacheBijection,
                        "candidate cache keys are not unique");
                }
                LoadedAssetMetadataRebind update{
                    .m_Handle = handle,
                    .m_CandidateData = *candidateData,
                };
                state->m_LoadedAssetUpdates.push_back(std::move(update));
                visitedHandles.push_back(handle);
            }
            if (visitedHandles.size() != m_LoadedAssets.GetLiveCount() ||
                m_ById.size() != persistentHandleCount ||
                state->m_DependencyPlan.m_CandidateById.size() != persistentHandleCount - removedImportedHandles.size())
            {
                return fail(
                    AssetManagerRebindPrepareError::CorruptCacheBijection,
                    "AssetManager cache counts do not cover every loaded handle exactly once");
            }
            if (request.m_bRefreshImportedAssets)
            {
                state->m_DependencyPlan.m_DetachedInsertions = m_LoadedAssets.PrepareDetachedInsertionBatch();
                PreparedAcquisitionBuilder builder(*this, state->m_DependencyPlan, *registryState, registryLease);
                const auto importedSourceChanged = [](const AssetData& previous, const AssetData& next) {
                    const auto current = previous.m_Tags.find("AntImportPayloadSHA256");
                    const auto candidate = next.m_Tags.find("AntImportPayloadSHA256");
                    return candidate != next.m_Tags.end() &&
                        (current == previous.m_Tags.end() || current->second != candidate->second);
                };
                std::string refreshError;
                const auto refresh = [&](LoadedAssetMetadataRebind& update) {
                    const auto& old = *m_LoadedAssets.Resolve(update.m_Handle);
                    if (builder.PrepareImportedRefresh(update, old, state->m_DeferredRetiredReleases))
                        return true;
                    const auto& details = builder.GetFailure();
                    refreshError = "could not refresh " + update.m_CandidateData.m_Path.ToString() +
                        ": " + details.m_FailingReference.GetPath() + " " + details.m_Message;
                    return false;
                };
                std::map<AssetPath, LoadedAssetMetadataRebind*> loadedMaterials;
                for (auto& update : state->m_LoadedAssetUpdates)
                {
                    const auto& loaded = *m_LoadedAssets.Resolve(update.m_Handle);
                    const auto& data = update.m_CandidateData;
                    if (data.m_Type == AssetType::Material)
                    {
                        loadedMaterials.emplace(data.m_Path, &update);
                        continue;
                    }
                    if (!importedSourceChanged(loaded.m_Data, data))
                        continue;
                    if (loaded.m_Type != AssetType::StaticMesh && loaded.m_Type != AssetType::Texture &&
                        loaded.m_Type != AssetType::Heightfield)
                        return fail(AssetManagerRebindPrepareError::ImportedPayloadRefreshFailed,
                            "unsupported imported asset type for " + data.m_Path.ToString());
                    if (!refresh(update))
                        return fail(AssetManagerRebindPrepareError::ImportedPayloadRefreshFailed, std::move(refreshError));
                }

                // Materials prepared during a rescan use the candidate graph. Evaluate each
                // parent before its children, including parents not yet acquired by a scene.
                enum class MaterialVisit { Visiting, Unchanged, Changed };
                std::map<AssetPath, MaterialVisit> visitedMaterials;
                std::function<bool(const AssetData&, std::size_t)> prepareMaterial =
                    [&](const AssetData& candidate, std::size_t depth)
                {
                    if (!candidate.m_SourceContentError.empty())
                    {
                        refreshError = candidate.m_SourceContentError;
                        return false;
                    }
                    const auto [it, inserted] = visitedMaterials.emplace(candidate.m_Path, MaterialVisit::Visiting);
                    if (!inserted && it->second != MaterialVisit::Visiting)
                        return true;
                    if (!inserted || depth == MaxAssetDependencyDepth)
                    {
                        refreshError = "material parent cycle or depth limit at " + candidate.m_Path.ToString();
                        return false;
                    }
                    bool parentChanged = false;
                    for (const auto& reference : candidate.m_Dependencies)
                    {
                        if (reference.GetTypeHint() != AssetType::Material)
                            continue;
                        const auto path = registryState->m_ByPath.find(reference.GetPath());
                        const auto id = registryState->m_ById.find(reference.GetId());
                        const bool persistent = reference.IsPersistent();
                        if ((persistent && (id == registryState->m_ById.end() ||
                                (path != registryState->m_ByPath.end() && path->second != id->second))) ||
                            (!persistent && path == registryState->m_ByPath.end()))
                        {
                            refreshError = "unresolved parent " + reference.ToSerializedString() +
                                " for " + candidate.m_Path.ToString();
                            return false;
                        }
                        const auto& parent = registryState->m_Assets[persistent ? id->second : path->second];
                        if (parent.m_Type != AssetType::Material)
                        {
                            refreshError = "invalid parent type for " + candidate.m_Path.ToString();
                            return false;
                        }
                        if (!prepareMaterial(parent, depth + 1))
                            return false;
                        parentChanged |= visitedMaterials.at(parent.m_Path) == MaterialVisit::Changed;
                    }
                    const auto loaded = loadedMaterials.find(candidate.m_Path);
                    const auto* previous = loaded != loadedMaterials.end()
                        ? &m_LoadedAssets.Resolve(loaded->second->m_Handle)->m_Data
                        : candidate.m_Id.IsPersistent() ? m_Registry->FindById(candidate.m_Id)
                                                      : m_Registry->FindByPath(candidate.m_Path);
                    const bool changed = parentChanged || !previous ||
                        previous->m_MaterialSourceDigest != candidate.m_MaterialSourceDigest ||
                        importedSourceChanged(*previous, candidate);
                    if (changed && loaded != loadedMaterials.end() && !refresh(*loaded->second))
                        return false;
                    it->second = changed ? MaterialVisit::Changed : MaterialVisit::Unchanged;
                    return true;
                };
                for (const auto& [path, update] : loadedMaterials)
                {
                    if (!prepareMaterial(update->m_CandidateData, 0))
                        return fail(AssetManagerRebindPrepareError::ImportedPayloadRefreshFailed, std::move(refreshError));
                }
                // The same deferred releases run after the permit commits. Probe the graph
                // here so a removed registry entry never strands an independently owned handle.
                struct RemainingReferences final
                {
                    AssetHandle m_Handle;
                    std::uint64_t m_Count = 0;
                    const std::vector<AssetHandle>* m_Dependencies = nullptr;
                };
                std::map<std::uint32_t, RemainingReferences> remaining;
                for (const auto handle : visitedHandles)
                {
                    const auto& record = *m_LoadedAssets.Resolve(handle);
                    remaining.emplace(handle.m_Index, RemainingReferences{
                        handle, record.m_ReferenceCount, &record.m_DependentHandles });
                }
                for (const auto& update : state->m_LoadedAssetUpdates)
                {
                    if (update.m_Replacement)
                    {
                        remaining.at(update.m_Handle.m_Index).m_Dependencies =
                            &update.m_Replacement->m_DependentHandles;
                    }
                }
                for (const auto& increment : state->m_DependencyPlan.m_ExistingIncrements)
                {
                    remaining.at(increment.m_Handle.m_Index).m_Count += increment.m_Delta;
                }
                auto releases = state->m_DeferredRetiredReleases;
                for (std::size_t index = 0; index < releases.size(); ++index)
                {
                    const auto handle = releases[index];
                    auto found = remaining.find(handle.m_Index);
                    if (found == remaining.end())
                    {
                        const auto* detached = state->m_DependencyPlan.m_DetachedInsertions.ResolvePrepared(handle);
                        if (detached != nullptr)
                        {
                            found = remaining.emplace(handle.m_Index, RemainingReferences{
                                handle, detached->m_ReferenceCount, &detached->m_DependentHandles }).first;
                        }
                    }
                    if (found == remaining.end() || found->second.m_Handle != handle || found->second.m_Count == 0)
                    {
                        return fail(AssetManagerRebindPrepareError::BrokenLoadedDependencyClosure,
                            "retiring imported dependencies would release an invalid or unowned handle");
                    }
                    if (--found->second.m_Count == 0)
                    {
                        const auto& dependencies = *found->second.m_Dependencies;
                        releases.insert(releases.end(), dependencies.begin(), dependencies.end());
                    }
                }
                for (const auto handle : removedImportedHandles)
                {
                    if (remaining.at(handle.m_Index).m_Count != 0)
                    {
                        return fail(AssetManagerRebindPrepareError::MissingLoadedIdentity,
                            "reimport removed " + m_LoadedAssets.Resolve(handle)->m_Data.m_Path.ToString() +
                            " which still has a live owner outside the retired dependency graph");
                    }
                }
                for (const auto& [index, reference] : remaining)
                {
                    (void)index;
                    if (reference.m_Count == 0)
                    {
                        continue;
                    }
                    for (const auto dependency : *reference.m_Dependencies)
                    {
                        const auto found = remaining.find(dependency.m_Index);
                        if ((found != remaining.end() &&
                                (found->second.m_Handle != dependency || found->second.m_Count == 0)) ||
                            (found == remaining.end() &&
                                state->m_DependencyPlan.m_DetachedInsertions.ResolvePrepared(dependency) == nullptr))
                        {
                            return fail(AssetManagerRebindPrepareError::BrokenLoadedDependencyClosure,
                                "retiring imported dependencies would strand a live dependency reference");
                        }
                    }
                }
            }
            if (!state->m_Acquisition.has_value())
            {
                state->m_PreallocatedPermit = Ant::MakeUnique<AssetStateCommitPermit::State>();
            }

            registryState->m_PairedManagerPlan = state.Get();
            registryState->m_PairedManagerDetach =
                &PreparedAssetManagerRebind::DetachFromRegistryStateDestruction;
            registryState->m_Phase = RegistryPublicationPhase::Paired;
            return Ant::Result<
                PreparedAssetManagerRebind,
                AssetManagerRebindPrepareFailure>::Success(
                PreparedAssetManagerRebind(std::move(state)));
        }
        catch (const std::bad_alloc&)
        {
            return fail(
                AssetManagerRebindPrepareError::AllocationFailed,
                "compatible rebind allocation failed");
        }
        catch (const std::exception& exception)
        {
            return fail(
                AssetManagerRebindPrepareError::CorruptCacheBijection,
                std::string("compatible rebind preparation threw: ") +
                    exception.what());
        }
        catch (...)
        {
            return fail(
                AssetManagerRebindPrepareError::CorruptCacheBijection,
                "compatible rebind preparation threw");
        }
    }

    AssetStateCommitPermitResult AssetManager::AcquirePreparedRebindCommitPermit(
        AssetRegistry& registry,
        PreparedAssetRegistryPublication&& registryPublication,
        PreparedAssetManagerRebind&& managerRebind) noexcept
    {
        if (RejectImporterOwnershipOperation())
        {
            return AssetStateCommitPermitResult{
                .m_Status = AssetStateCommitPermitStatus::Busy,
            };
        }
        const auto reject = [&registryPublication, &managerRebind](
                                AssetStateCommitPermitStatus status) noexcept
        {
            managerRebind.m_State.Reset();
            registryPublication.m_State.Reset();
            return AssetStateCommitPermitResult{ .m_Status = status };
        };
        PreparedAssetRegistryPublication::State* registryState =
            registryPublication.m_State.Get();
        PreparedAssetManagerRebind::State* rebindState = managerRebind.m_State.Get();
        if (registryState == nullptr || rebindState == nullptr ||
            registryState->m_Phase != RegistryPublicationPhase::Paired ||
            rebindState->m_Phase != PreparedManagerRebindPhase::Prepared)
        {
            return reject(AssetStateCommitPermitStatus::InvalidOrConsumedToken);
        }
        if (rebindState->m_Manager != this)
        {
            return reject(AssetStateCommitPermitStatus::WrongManager);
        }
        if (&registry != m_Registry || registryState->m_Destination != &registry ||
            rebindState->m_Registry != &registry)
        {
            return reject(AssetStateCommitPermitStatus::WrongRegistry);
        }
        if (registryState->m_PairedManagerPlan != rebindState ||
            rebindState->m_RegistryPublication != registryState)
        {
            return reject(AssetStateCommitPermitStatus::MismatchedPublication);
        }
        if (m_bPermanentTeardown ||
            m_ActiveLoadContext != nullptr || m_bOwnershipMutationActive ||
            m_bCommitPermitActive || (registry.IsMutationActive() && !rebindState->m_Acquisition.has_value()))
        {
            return reject(AssetStateCommitPermitStatus::Busy);
        }
        if (!m_DeferredRetiredReleases.empty())
        {
            return reject(AssetStateCommitPermitStatus::DeferredCleanupPending);
        }
        if (registry.GetRevision() != registryState->m_CapturedRevision ||
            registry.GetExtractorConfigurationRevision() !=
                registryState->m_CapturedConfigurationRevision)
        {
            return reject(AssetStateCommitPermitStatus::StaleRegistry);
        }
        const auto& detached = rebindState->m_DependencyPlan.m_DetachedInsertions;
        if (m_MutationRevision != rebindState->m_CapturedManagerRevision ||
            (detached.IsPrepared() && !detached.IsCurrent()))
        {
            return reject(AssetStateCommitPermitStatus::StaleManager);
        }
        if (!rebindState->m_Acquisition.has_value() && rebindState->m_PreallocatedPermit == nullptr)
        {
            return reject(AssetStateCommitPermitStatus::InvalidOrConsumedToken);
        }

        Ant::UniquePtr<AssetStateCommitPermit::State> permitState;
        if (rebindState->m_Acquisition.has_value())
        {
            auto acquisitionPermit = AcquirePreparedAcquisitionCommitPermit(
                std::move(*rebindState->m_Acquisition));
            if (!acquisitionPermit.IsValid())
            {
                return reject(acquisitionPermit.m_Status);
            }
            permitState = std::move(acquisitionPermit.m_Permit.m_State);
        }
        else
        {
            auto registryLease = registry.AcquirePreparationLease(
                registryState->m_CapturedRevision, registryState->m_CapturedConfigurationRevision);
            if (!registryLease.IsValid())
            {
                return reject(AssetStateCommitPermitStatus::StaleRegistry);
            }
            permitState = std::move(rebindState->m_PreallocatedPermit);
            permitState->m_RegistryLease = std::move(registryLease);
            permitState->m_Manager = this;
        }
        rebindState->m_Phase = PreparedManagerRebindPhase::Permitted;
        registryState->m_Phase = RegistryPublicationPhase::Permitted;
        permitState->m_Rebind = std::move(managerRebind.m_State);
        permitState->m_RegistryPublication =
            std::move(registryPublication.m_State);
        m_bOwnershipMutationActive = true;
        m_bCommitPermitActive = true;
        return AssetStateCommitPermitResult{
            .m_Status = AssetStateCommitPermitStatus::PermitAcquired,
            .m_Permit = AssetStateCommitPermit(std::move(permitState)),
        };
    }

    AssetManager::AssetManager(
        std::reference_wrapper<const AssetRegistry> registry,
        std::reference_wrapper<const IAssetDecoder> importer)
        : m_Registry(&registry.get())
        , m_Importer(&importer.get())
        , m_RegistryRevision(registry.get().GetRevision())
    {
    }

    AssetManager::~AssetManager() noexcept
    {
        m_bPermanentTeardown = true;
        m_bOwnershipMutationActive = true;
        m_ActiveLoadContext = nullptr;
        {
            DeferredDrainGuard deferredDrainGuard(m_bDeferredDrainActive);
            for (const AssetHandle handle : m_DeferredRetiredReleases)
            {
                if (!ReleaseInternal(handle))
                {
                    std::terminate();
                }
            }
            m_DeferredRetiredReleases.clear();
        }
        InvalidateLoadedRuntimeHandles();
        m_ByPath.clear();
        m_ById.clear();
        m_LoadedAssets.DestroyAll();
    }

    void AssetManager::Reset(
        std::reference_wrapper<const AssetRegistry> registry,
        std::reference_wrapper<const IAssetDecoder> importer)
    {
        if (RejectImporterOwnershipOperation())
        {
            return;
        }
        if (m_bPermanentTeardown)
        {
            return;
        }
        if (m_ActiveLoadContext != nullptr)
        {
            return;
        }
        if (m_bOwnershipMutationActive)
        {
            return;
        }
        if (!m_DeferredRetiredReleases.empty())
        {
            return;
        }
        if (registry.get().IsMutationActive())
        {
            return;
        }

        OwnershipMutationGuard ownershipMutationGuard(m_bOwnershipMutationActive);
        InvalidateLoadedRuntimeHandles();
        m_LoadedAssets.Clear();
        m_ByPath.clear();
        m_ById.clear();
        m_Registry = &registry.get();
        m_Importer = &importer.get();
        m_RegistryRevision = registry.get().GetRevision();
        m_MutationRevision = NextManagerRevision(m_MutationRevision);
    }

    AssetLoadResult AssetManager::Load(const AssetReference& reference)
    {
        if (RejectImporterOwnershipOperation())
        {
            return AssetLoadResult{
                .m_ErrorMessage =
                    "AssetManager::Load is not allowed during importer execution",
            };
        }
        if (m_bPermanentTeardown)
        {
            return AssetLoadResult{ .m_ErrorMessage = "AssetManager is tearing down" };
        }
        if (m_ActiveLoadContext != nullptr)
        {
            return AssetLoadResult{
                .m_ErrorMessage = "AssetManager::Load is not allowed while an asset load transaction is active",
            };
        }
        if (m_bOwnershipMutationActive)
        {
            return AssetLoadResult{
                .m_ErrorMessage = "AssetManager::Load is not allowed while an ownership mutation is active",
            };
        }
        if (!m_DeferredRetiredReleases.empty())
        {
            return AssetLoadResult{
                .m_ErrorMessage = "AssetManager has deferred retired acquisitions",
            };
        }
        if (!IsRegistryRevisionCurrent(m_RegistryRevision))
        {
            return MakeRegistryChangedFailure();
        }

        OwnershipMutationGuard ownershipMutationGuard(m_bOwnershipMutationActive);
        AssetLoadContext context;
        context.m_RegistryRevision = m_RegistryRevision;
        AssetLoadTransaction transaction(*this, context);
        ActiveAssetLoadContextGuard activeContextGuard(m_ActiveLoadContext, context);
        AssetLoadResult result = LoadReference(reference, context);
        if (result.IsValid() && !IsRegistryRevisionCurrent(context.m_RegistryRevision))
        {
            result = MakeRegistryChangedFailure();
        }
        if (result.IsValid())
        {
            transaction.Commit();
            m_MutationRevision = NextManagerRevision(m_MutationRevision);
        }
        return result;
    }

    AssetLoadResult AssetManager::LoadReference(
        const AssetReference& reference,
        AssetLoadContext& context)
    {
        if (!IsRegistryRevisionCurrent(context.m_RegistryRevision))
        {
            return MakeRegistryChangedFailure();
        }
        if (!reference.IsValid())
        {
            return AssetLoadResult{ .m_ErrorMessage = "invalid asset reference" };
        }
        if (m_Registry == nullptr)
        {
            return AssetLoadResult{ .m_ErrorMessage = "asset registry is not available" };
        }
        if (reference.IsPersistent())
        {
            const AssetData* data = nullptr;
            if (reference.GetAssetPath().IsValid())
            {
                const AssetData* pathData =
                    m_Registry->FindByPath(reference.GetAssetPath());
                if (pathData != nullptr && pathData->m_Id == reference.GetId())
                {
                    data = pathData;
                }
            }
            if (data == nullptr)
            {
                data = m_Registry->FindById(reference.GetId());
            }
            if (data != nullptr)
            {
                AssetLoadResult validation = ValidateReferenceMatchesData(reference, *data);
                if (!validation.IsValid())
                {
                    return validation;
                }
                return LoadData(*data, context);
            }
            return AssetLoadResult{
                .m_ErrorMessage = "missing persistent asset id " + reference.GetId().ToString(),
            };
        }
        if (reference.GetAssetPath().IsValid())
        {
            const AssetData* data = m_Registry->FindByPath(reference.GetAssetPath());
            if (data == nullptr)
            {
                return AssetLoadResult{
                    .m_ErrorMessage = "missing asset " + reference.GetAssetPath().ToString(),
                };
            }
            AssetLoadResult validation = ValidateReferenceMatchesData(reference, *data);
            if (!validation.IsValid())
            {
                return validation;
            }
            return LoadData(*data, context);
        }
        return AssetLoadResult{ .m_ErrorMessage = "invalid asset reference" };
    }

    AssetLoadResult AssetManager::Load(const AssetPath& path)
    {
        if (RejectImporterOwnershipOperation())
        {
            return AssetLoadResult{
                .m_ErrorMessage =
                    "AssetManager::Load is not allowed during importer execution",
            };
        }
        if (m_bPermanentTeardown)
        {
            return AssetLoadResult{ .m_ErrorMessage = "AssetManager is tearing down" };
        }
        if (m_ActiveLoadContext != nullptr)
        {
            return AssetLoadResult{
                .m_ErrorMessage = "AssetManager::Load is not allowed while an asset load transaction is active",
            };
        }
        if (m_bOwnershipMutationActive)
        {
            return AssetLoadResult{
                .m_ErrorMessage = "AssetManager::Load is not allowed while an ownership mutation is active",
            };
        }
        if (!m_DeferredRetiredReleases.empty())
        {
            return AssetLoadResult{
                .m_ErrorMessage = "AssetManager has deferred retired acquisitions",
            };
        }
        if (!IsRegistryRevisionCurrent(m_RegistryRevision))
        {
            return MakeRegistryChangedFailure();
        }

        OwnershipMutationGuard ownershipMutationGuard(m_bOwnershipMutationActive);
        AssetLoadContext context;
        context.m_RegistryRevision = m_RegistryRevision;
        AssetLoadTransaction transaction(*this, context);
        ActiveAssetLoadContextGuard activeContextGuard(m_ActiveLoadContext, context);
        if (m_Registry == nullptr)
        {
            return AssetLoadResult{ .m_ErrorMessage = "asset registry is not available" };
        }
        const AssetData* data = m_Registry->FindByPath(path);
        if (data == nullptr)
        {
            return AssetLoadResult{ .m_ErrorMessage = "missing asset " + path.ToString() };
        }
        AssetLoadResult result = LoadData(*data, context);
        if (result.IsValid() && !IsRegistryRevisionCurrent(context.m_RegistryRevision))
        {
            result = MakeRegistryChangedFailure();
        }
        if (result.IsValid())
        {
            transaction.Commit();
            m_MutationRevision = NextManagerRevision(m_MutationRevision);
        }
        return result;
    }

    Ant::SharedPtr<StaticMeshAsset> AssetManager::ResolveStaticMesh(AssetHandle handle) const noexcept
    {
        if (m_bPermanentTeardown || m_bDeferredDrainActive ||
            IsTentativeHandle(handle))
        {
            return nullptr;
        }
        const LoadedAsset* asset = m_LoadedAssets.Resolve(handle);
        return asset != nullptr && asset->m_Type == AssetType::StaticMesh ? asset->m_StaticMesh : nullptr;
    }

    Ant::SharedPtr<MaterialAsset> AssetManager::ResolveMaterial(AssetHandle handle) const noexcept
    {
        if (m_bPermanentTeardown || m_bDeferredDrainActive ||
            IsTentativeHandle(handle))
        {
            return nullptr;
        }
        const LoadedAsset* asset = m_LoadedAssets.Resolve(handle);
        return asset != nullptr && asset->m_Type == AssetType::Material ? asset->m_Material : nullptr;
    }

    AssetHandle AssetManager::ResolveMeshSectionMaterial(AssetHandle mesh, std::size_t sectionIndex) const noexcept
    {
        if (m_bPermanentTeardown || m_bDeferredDrainActive || IsTentativeHandle(mesh))
        {
            return {};
        }
        const LoadedAsset* asset = m_LoadedAssets.Resolve(mesh);
        return asset != nullptr && sectionIndex < asset->m_MeshSectionMaterials.size() ?
            asset->m_MeshSectionMaterials[sectionIndex] : AssetHandle{};
    }

    Ant::SharedPtr<TextureAsset> AssetManager::ResolveTexture(AssetHandle handle) const noexcept
    {
        if (m_bPermanentTeardown || m_bDeferredDrainActive ||
            IsTentativeHandle(handle))
        {
            return nullptr;
        }
        const LoadedAsset* asset = m_LoadedAssets.Resolve(handle);
        return asset != nullptr && asset->m_Type == AssetType::Texture ? asset->m_Texture : nullptr;
    }

    Ant::SharedPtr<const HeightfieldAsset> AssetManager::ResolveHeightfield(AssetHandle handle) const noexcept
    {
        if (m_bPermanentTeardown || m_bDeferredDrainActive || IsTentativeHandle(handle))
            return {};
        const auto* asset = m_LoadedAssets.Resolve(handle);
        return asset != nullptr && asset->m_Type == AssetType::Heightfield ? asset->m_Heightfield : nullptr;
    }

    Ant::SharedPtr<const VirtualAssetIndex> AssetManager::ResolveVirtualAsset(AssetHandle handle) const noexcept
    {
        if (m_bPermanentTeardown || m_bDeferredDrainActive || IsTentativeHandle(handle))
            return {};
        const auto* asset = m_LoadedAssets.Resolve(handle);
        return asset ? asset->m_VirtualAsset : nullptr;
    }

    Ant::SharedPtr<const Ant::Serialization::SceneDocument> AssetManager::ResolveSceneDocument(AssetHandle handle) const noexcept
    {
        if (m_bPermanentTeardown || m_bDeferredDrainActive ||
            IsTentativeHandle(handle))
        {
            return nullptr;
        }
        const LoadedAsset* asset = m_LoadedAssets.Resolve(handle);
        return asset != nullptr && asset->m_Type == AssetType::Scene ? asset->m_SceneDocument : nullptr;
    }

    Ant::SharedPtr<const Ant::Serialization::PrefabDocument> AssetManager::ResolvePrefabDocument(AssetHandle handle) const noexcept
    {
        if (m_bPermanentTeardown || m_bDeferredDrainActive || IsTentativeHandle(handle))
            return nullptr;
        const LoadedAsset* asset = m_LoadedAssets.Resolve(handle);
        return asset != nullptr && asset->m_Type == AssetType::Prefab ? asset->m_PrefabDocument : nullptr;
    }

    Ant::SharedPtr<const Ant::Script::ScriptProgram> AssetManager::ResolveScriptProgram(AssetHandle handle) const noexcept
    {
        if (m_bPermanentTeardown || m_bDeferredDrainActive || IsTentativeHandle(handle))
        {
            return nullptr;
        }
        const LoadedAsset* asset = m_LoadedAssets.Resolve(handle);
        return asset != nullptr && asset->m_Type == AssetType::Script ? asset->m_ScriptProgram : nullptr;
    }

    AssetHandle AssetManager::FindLoadedHandle(const AssetPath& path) const noexcept
    {
        if (m_bPermanentTeardown || m_bDeferredDrainActive)
        {
            return {};
        }
        const auto found = m_ByPath.find(path);
        if (found == m_ByPath.end())
        {
            return {};
        }
        return IsLoaded(found->second) ? found->second : AssetHandle{};
    }

    AssetReference AssetManager::GetAssetReference(AssetHandle handle) const
    {
        if (m_bPermanentTeardown || m_bDeferredDrainActive ||
            IsTentativeHandle(handle))
        {
            return {};
        }
        const LoadedAsset* asset = m_LoadedAssets.Resolve(handle);
        if (asset == nullptr)
        {
            return {};
        }
        if (asset->m_Data.m_Id.IsPersistent())
        {
            return AssetReference::FromIdAndPath(
                asset->m_Data.m_Id,
                asset->m_Data.m_Path,
                asset->m_Data.m_Type);
        }
        return AssetReference(asset->m_Data.m_Path.ToString());
    }

    bool AssetManager::Release(AssetHandle handle)
    {
        if (RejectImporterOwnershipOperation())
        {
            return false;
        }
        if (m_bPermanentTeardown || m_bDeferredDrainActive ||
            IsTentativeHandle(handle))
        {
            return false;
        }
        if (m_ActiveLoadContext != nullptr)
        {
            return false;
        }
        if (m_bOwnershipMutationActive)
        {
            return false;
        }
        if (!m_DeferredRetiredReleases.empty())
        {
            return false;
        }

        OwnershipMutationGuard ownershipMutationGuard(m_bOwnershipMutationActive);
        const bool released = ReleaseInternal(handle);
        if (released)
        {
            m_MutationRevision = NextManagerRevision(m_MutationRevision);
        }
        return released;
    }

    bool AssetManager::ReleaseInternal(AssetHandle handle) noexcept
    {
        LoadedAsset* asset = m_LoadedAssets.Resolve(handle);
        if (asset == nullptr)
        {
            return false;
        }
        if (asset->m_ReferenceCount > 1)
        {
            --asset->m_ReferenceCount;
            return true;
        }

        // Transaction rollback reaches this noexcept path; all ownership teardown below is
        // allocation-free so failure cannot strand a partially released asset graph.
        InvalidateRuntimeHandles(*asset);
        std::vector<AssetHandle> dependentHandles = std::move(asset->m_DependentHandles);
        RemoveCacheKeys(*asset, handle);
        const bool bRemoved = m_LoadedAssets.Remove(handle);
        for (const AssetHandle dependentHandle : dependentHandles)
        {
            const bool bDependencyReleased = ReleaseInternal(dependentHandle);
            (void)bDependencyReleased;
        }
        return bRemoved;
    }

    bool AssetManager::IsLoaded(AssetHandle handle) const noexcept
    {
        if (m_bPermanentTeardown || m_bDeferredDrainActive ||
            IsTentativeHandle(handle))
        {
            return false;
        }
        return m_LoadedAssets.Resolve(handle) != nullptr;
    }

    std::size_t AssetManager::GetLoadedCount() const noexcept
    {
        if (m_bPermanentTeardown || m_bDeferredDrainActive)
        {
            return 0;
        }
        return m_LoadedAssets.GetLiveCount() - GetTentativeLoadedCount();
    }

    std::uint64_t AssetManager::GetMutationRevision() const noexcept
    {
        return m_MutationRevision;
    }

    bool AssetManager::HasDeferredRetiredReleases() const noexcept
    {
        return !m_bPermanentTeardown && !m_bDeferredDrainActive &&
            !m_DeferredRetiredReleases.empty();
    }

    void AssetManager::DrainDeferredRetiredReleases() noexcept
    {
        if (RejectImporterOwnershipOperation())
        {
            return;
        }
        if (m_bPermanentTeardown ||
            m_ActiveLoadContext != nullptr || m_bOwnershipMutationActive ||
            m_bCommitPermitActive || m_DeferredRetiredReleases.empty())
        {
            return;
        }
        OwnershipMutationGuard ownershipMutationGuard(m_bOwnershipMutationActive);
        DeferredDrainGuard deferredDrainGuard(m_bDeferredDrainActive);
        for (const AssetHandle handle : m_DeferredRetiredReleases)
        {
            const bool released = ReleaseInternal(handle);
            if (!released)
            {
                std::terminate();
            }
        }
        m_DeferredRetiredReleases.clear();
    }

    void AssetManager::RetireLedgerForTeardown(
        AssetAcquisitionLedger&& ledger) noexcept
    {
        if (RejectImporterOwnershipOperation())
        {
            return;
        }
        if (m_bPermanentTeardown ||
            m_ActiveLoadContext != nullptr || m_bOwnershipMutationActive ||
            m_bCommitPermitActive)
        {
            return;
        }
        AssetAcquisitionLedger::State* state = ledger.m_State.Get();
        if (state == nullptr)
        {
            return;
        }
        if (state->m_Manager != this || state->m_bRetired)
        {
            std::terminate();
        }
        OwnershipMutationGuard ownershipMutationGuard(m_bOwnershipMutationActive);
        DeferredDrainGuard deferredDrainGuard(m_bDeferredDrainActive);
        if (state->m_Scene.has_value() &&
            !ReleaseInternal(state->m_Scene->m_Handle))
        {
            std::terminate();
        }
        for (const AssetAcquisitionRecord& dependency : state->m_Dependencies)
        {
            if (!ReleaseInternal(dependency.m_Handle))
            {
                std::terminate();
            }
        }
        const bool wasNonEmpty =
            state->m_Kind != AssetAcquisitionLedgerKind::Empty;
        state->m_bRetired = true;
        ledger.m_State.Reset();
        if (wasNonEmpty)
        {
            m_MutationRevision = NextManagerRevision(m_MutationRevision);
        }
    }

    std::uint32_t AssetManager::GetReferenceCountForTesting(AssetHandle handle) const noexcept
    {
        if (m_bPermanentTeardown || m_bDeferredDrainActive ||
            IsTentativeHandle(handle))
        {
            return 0;
        }
        const LoadedAsset* asset = m_LoadedAssets.Resolve(handle);
        return asset != nullptr ? asset->m_ReferenceCount : 0;
    }

    bool AssetManager::SetReferenceCountForTesting(
        AssetHandle handle,
        std::uint32_t referenceCount) noexcept
    {
        if (RejectImporterOwnershipOperation())
        {
            return false;
        }
        if (m_bPermanentTeardown ||
            m_ActiveLoadContext != nullptr || m_bOwnershipMutationActive || referenceCount == 0 ||
            IsTentativeHandle(handle))
        {
            return false;
        }
        LoadedAsset* asset = m_LoadedAssets.Resolve(handle);
        if (asset == nullptr)
        {
            return false;
        }
        asset->m_ReferenceCount = referenceCount;
        m_MutationRevision = NextManagerRevision(m_MutationRevision);
        return true;
    }

    bool AssetManager::RejectImporterOwnershipOperation() noexcept
    {
        if (!m_bImporterExecutionActive)
        {
            return false;
        }
        m_bImporterOwnershipViolation = true;
        return true;
    }

    std::size_t AssetManager::GetPathCacheEntryCountForTesting() const noexcept
    {
        if (m_bPermanentTeardown || m_bDeferredDrainActive)
        {
            return 0;
        }
        return static_cast<std::size_t>(std::count_if(
            m_ByPath.begin(),
            m_ByPath.end(),
            [this](const auto& entry)
            {
                return !IsTentativeHandle(entry.second);
            }));
    }

    std::size_t AssetManager::GetIdCacheEntryCountForTesting() const noexcept
    {
        if (m_bPermanentTeardown || m_bDeferredDrainActive)
        {
            return 0;
        }
        return static_cast<std::size_t>(std::count_if(
            m_ById.begin(),
            m_ById.end(),
            [this](const auto& entry)
            {
                return !IsTentativeHandle(entry.second);
            }));
    }

    bool AssetManager::IsTentativeHandle(AssetHandle handle) const noexcept
    {
        if (m_ActiveLoadContext == nullptr)
        {
            return false;
        }
        return std::find(
                   m_ActiveLoadContext->m_TentativeHandles.begin(),
                   m_ActiveLoadContext->m_TentativeHandles.end(),
                   handle) != m_ActiveLoadContext->m_TentativeHandles.end();
    }

    std::size_t AssetManager::GetTentativeLoadedCount() const noexcept
    {
        if (m_ActiveLoadContext == nullptr)
        {
            return 0;
        }

        return static_cast<std::size_t>(std::count_if(
            m_ActiveLoadContext->m_TentativeHandles.begin(),
            m_ActiveLoadContext->m_TentativeHandles.end(),
            [this](AssetHandle handle)
            {
                return m_LoadedAssets.Resolve(handle) != nullptr;
            }));
    }

    bool AssetManager::IsRegistryRevisionCurrent(std::uint64_t expectedRevision) const noexcept
    {
        return m_Registry != nullptr && !m_Registry->IsMutationActive() &&
            m_Registry->GetRevision() == expectedRevision;
    }

    AssetLoadResult AssetManager::MakeRegistryChangedFailure() const
    {
        return AssetLoadResult{
            .m_ErrorMessage =
                "asset registry changed; call AssetManager::Reset before loading assets",
        };
    }

    AssetLoadResult AssetManager::LoadData(
        const AssetData& registryData,
        AssetLoadContext& context)
    {
        if (m_Importer == nullptr)
        {
            return AssetLoadResult{ .m_ErrorMessage = "asset importer is not available" };
        }
        if (!IsRegistryRevisionCurrent(context.m_RegistryRevision))
        {
            return MakeRegistryChangedFailure();
        }

        if (!registryData.m_SourceContentError.empty())
        {
            return AssetLoadResult{ .m_ErrorMessage = registryData.m_SourceContentError };
        }
        const AssetData data = registryData;

        if (data.m_Id.IsPersistent())
        {
            const auto found = m_ById.find(data.m_Id);
            if (found != m_ById.end())
            {
                if (LoadedAsset* loaded = m_LoadedAssets.Resolve(found->second))
                {
                    if (HasSameIdentity(loaded->m_Data, data))
                    {
                        if (loaded->m_ReferenceCount ==
                            std::numeric_limits<std::uint32_t>::max())
                        {
                            return AssetLoadResult{
                                .m_ErrorMessage = "asset reference count limit reached for " +
                                    data.m_Path.ToString(),
                            };
                        }
                        PrepareAcquisitionRecord(context);
                        ++loaded->m_ReferenceCount;
                        context.m_AcquiredHandles.push_back(found->second);
                        ANT_LOG(LogAssetManager, Verbose, "Asset cache hit by id: {}", data.m_Id.ToString());
                        return AssetLoadResult{ .m_Handle = found->second, .m_bSuccess = true };
                    }
                }
            }
        }

        const auto foundByPath = m_ByPath.find(data.m_Path);
        if (foundByPath != m_ByPath.end())
        {
            if (LoadedAsset* loaded = m_LoadedAssets.Resolve(foundByPath->second))
            {
                if (HasSameIdentity(loaded->m_Data, data))
                {
                    if (loaded->m_ReferenceCount ==
                        std::numeric_limits<std::uint32_t>::max())
                    {
                        return AssetLoadResult{
                            .m_ErrorMessage = "asset reference count limit reached for " +
                                data.m_Path.ToString(),
                        };
                    }
                    PrepareAcquisitionRecord(context);
                    ++loaded->m_ReferenceCount;
                    context.m_AcquiredHandles.push_back(foundByPath->second);
                    ANT_LOG(LogAssetManager, Verbose, "Asset cache hit by path: {}", data.m_Path.ToString());
                    return AssetLoadResult{ .m_Handle = foundByPath->second, .m_bSuccess = true };
                }
            }
        }

        if (std::find(context.m_LoadStack.begin(), context.m_LoadStack.end(), data.m_Path) !=
            context.m_LoadStack.end())
        {
            return MakeCycleFailure(context, data.m_Path);
        }
        if (context.m_LoadStack.size() >= MaxAssetDependencyDepth)
        {
            return AssetLoadResult{
                .m_ErrorMessage = "asset dependency depth limit 64 exceeded while loading " +
                    data.m_Path.ToString(),
            };
        }
        AssetLoadStackGuard loadStackGuard(context.m_LoadStack, data.m_Path);

        const std::size_t importAcquisitionStart = context.m_AcquiredHandles.size();
        m_bImporterOwnershipViolation = false;
        AssetImportResult importResult;
        {
            ImporterExecutionGuard importerExecutionGuard(m_bImporterExecutionActive);
            importResult = m_Importer->Import(data);
        }
        const bool bImporterOwnershipViolation = m_bImporterOwnershipViolation;
        m_bImporterOwnershipViolation = false;
        LoadedAsset& importedAsset = importResult.m_LoadedAsset;
        MaterialRuntimeHandleGuard runtimeHandleGuard;
        if (!IsRegistryRevisionCurrent(context.m_RegistryRevision))
        {
            return MakeRegistryChangedFailure();
        }
        if (bImporterOwnershipViolation)
        {
            return AssetLoadResult{
                .m_ErrorMessage = "importer attempted a public AssetManager ownership operation for " +
                    data.m_Path.ToString(),
            };
        }
        if (!importResult.IsValid())
        {
            ANT_LOG(
                LogAssetManager,
                Warning,
                "Failed to import {}: {}",
                data.m_Path.ToString(),
                importResult.m_ErrorMessage);
            return AssetLoadResult{ .m_ErrorMessage = importResult.m_ErrorMessage };
        }
        if (context.m_AcquiredHandles.size() != importAcquisitionStart)
        {
            return AssetLoadResult{
                .m_ErrorMessage = "importer performed unmanaged asset loads for " +
                    data.m_Path.ToString(),
            };
        }

        AssetLoadResult importedAssetValidation = ValidateImportedAsset(importedAsset, data);
        if (!importedAssetValidation.IsValid())
        {
            return importedAssetValidation;
        }
        if (importedAsset.m_Type == AssetType::Material && importedAsset.m_Material != nullptr)
        {
            importedAsset.m_Material = CloneMaterialForManager(*importedAsset.m_Material);
            runtimeHandleGuard.Track(importedAsset.m_Material);
            if (const auto& parent = importedAsset.m_Material->GetParent(); parent.IsValid())
            {
                const auto acquired = LoadReference(parent, context);
                if (!acquired.IsValid())
                    return {.m_ErrorMessage = "failed to load material parent for " + data.m_Path.ToString() +
                        ": " + acquired.GetErrorMessage()};
                const auto* resolved = m_LoadedAssets.Resolve(acquired.m_Handle);
                if (!resolved || !resolved->m_Material)
                    return {.m_ErrorMessage = "material parent has the wrong type for " + data.m_Path.ToString()};
                importedAsset.m_Material->ApplyParent(*resolved->m_Material);
                importedAsset.m_DependentHandles.push_back(acquired.m_Handle);
            }
            for (const auto slot : MaterialTextureSlots)
            {
                const AssetReference& reference = importedAsset.m_Material->GetTextureReference(slot);
                if (!reference.IsValid())
                {
                    continue;
                }
                AssetLoadResult textureLoad = LoadReference(reference, context);
                if (!textureLoad.IsValid())
                {
                    return AssetLoadResult{
                        .m_ErrorMessage = "failed to load material texture dependency for " +
                            data.m_Path.ToString() + ": " + textureLoad.GetErrorMessage(),
                    };
                }
                const LoadedAsset* textureAsset = m_LoadedAssets.Resolve(textureLoad.m_Handle);
                if (textureAsset == nullptr || textureAsset->m_Type != AssetType::Texture ||
                    textureAsset->m_Texture == nullptr)
                {
                    return AssetLoadResult{
                        .m_ErrorMessage = "material texture dependency resolved to the wrong asset type for " +
                            data.m_Path.ToString(),
                    };
                }
                importedAsset.m_Material->SetLoadedTextureHandle(slot, textureLoad.m_Handle);
                importedAsset.m_DependentHandles.push_back(textureLoad.m_Handle);
            }
        }
        if (importedAsset.m_StaticMesh != nullptr)
        {
            for (const auto& section : importedAsset.m_StaticMesh->GetSections())
            {
                AssetHandle material;
                if (section.m_Material.IsValid())
                {
                    const auto loaded = LoadReference(section.m_Material, context);
                    if (!loaded.IsValid())
                    {
                        return AssetLoadResult{ .m_ErrorMessage = "failed to load mesh section material for " +
                            data.m_Path.ToString() + ": " + loaded.GetErrorMessage() };
                    }
                    const auto* dependency = m_LoadedAssets.Resolve(loaded.m_Handle);
                    if (dependency == nullptr || dependency->m_Type != AssetType::Material)
                    {
                        return AssetLoadResult{ .m_ErrorMessage = "mesh section dependency must resolve to a Material" };
                    }
                    material = loaded.m_Handle;
                    importedAsset.m_DependentHandles.push_back(material);
                }
                importedAsset.m_MeshSectionMaterials.push_back(material);
            }
        }

        if (!IsRegistryRevisionCurrent(context.m_RegistryRevision))
        {
            return MakeRegistryChangedFailure();
        }

        PreparePublicationRecord(context);
        AssetHandle handle = m_LoadedAssets.Insert(std::move(importResult.m_LoadedAsset));
        context.m_TentativeHandles.push_back(handle);
        const LoadedAsset* loadedAsset = m_LoadedAssets.Resolve(handle);
        ANT_CHECK(loadedAsset != nullptr);
        ReplaceDependentAcquisitionsWithOwner(
            context,
            loadedAsset->m_DependentHandles,
            handle);
        const AssetData* canonicalPathData = m_Registry->FindByPath(data.m_Path);
        if (canonicalPathData != nullptr && HasSameIdentity(*canonicalPathData, data))
        {
            m_ByPath[data.m_Path] = handle;
        }
        if (data.m_Id.IsPersistent())
        {
            const AssetData* canonicalIdData = m_Registry->FindById(data.m_Id);
            if (canonicalIdData != nullptr && HasSameIdentity(*canonicalIdData, data))
            {
                m_ById[data.m_Id] = handle;
            }
        }

        ANT_LOG(
            LogAssetManager,
            Verbose,
            "Loaded {} asset {}",
            AssetTypeToString(data.m_Type),
            data.m_Path.ToString());
        if (!IsRegistryRevisionCurrent(context.m_RegistryRevision))
        {
            return MakeRegistryChangedFailure();
        }
        runtimeHandleGuard.Commit();
        return AssetLoadResult{ .m_Handle = handle, .m_bSuccess = true };
    }

    void AssetManager::InvalidateLoadedRuntimeHandles() noexcept
    {
        for (const auto& [path, handle] : m_ByPath)
        {
            (void)path;
            if (LoadedAsset* asset = m_LoadedAssets.Resolve(handle))
            {
                InvalidateRuntimeHandles(*asset);
            }
        }
    }

    void AssetManager::RemoveCacheKeys(const LoadedAsset& asset, AssetHandle handle) noexcept
    {
        const auto pathIt = m_ByPath.find(asset.m_Data.m_Path);
        if (pathIt != m_ByPath.end() && pathIt->second == handle)
        {
            m_ByPath.erase(pathIt);
        }
        if (asset.m_Data.m_Id.IsPersistent())
        {
            const auto idIt = m_ById.find(asset.m_Data.m_Id);
            if (idIt != m_ById.end() && idIt->second == handle)
            {
                m_ById.erase(idIt);
            }
        }
    }
}
