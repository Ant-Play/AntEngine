#pragma once

#include "EditorContext.h"
#include "IO/AtomicFileWriter.h"
#include "PrefabDocument.h"
#include "SceneDocumentEdits.h"
#include "SceneDocumentPublication.h"

#include <functional>
#include <chrono>
#include <unordered_map>

namespace Ant::Editor
{
    class EditorSceneDocument::Impl final
    {
      public:
        using Id = Ant::Scene::SceneObjectId;
        using Document = Ant::Serialization::SceneDocument;
        using Validated = Ant::Serialization::ValidatedSceneDocument;
        using Edit = std::function<Ant::Status(Document&, Id&)>;
        using Digest = Ant::IO::ContentFingerprint;

        struct EditTimer final
        {
            explicit EditTimer(double& output) : m_Output(output) {}
            ~EditTimer() { Stop(); }
            void Stop() noexcept
            {
                if (m_Stopped) return;
                m_Stopped = true;
                m_Output += std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - m_Start).count();
            }
            double& m_Output;
            std::chrono::steady_clock::time_point m_Start = std::chrono::steady_clock::now();
            bool m_Stopped = false;
        };

        struct PropertyTarget
        {
            Id m_Id;
            std::string m_Name;
        };
        struct TransformPatch
        {
            Id m_Component;
            Ant::Math::Transform m_Before;
            Ant::Math::Transform m_After;
            bool m_OverrideBefore = false;
            bool m_OverrideAfter = false;
        };
        struct CleanTransform
        {
            Ant::Math::Transform m_Value;
            bool m_Override = false;
        };
        struct ManagedScalarPatch
        {
            Id m_Id;
            Ant::Reflection::PropertyValue m_Before;
            Ant::Reflection::PropertyValue m_After;
            bool m_OverrideBefore = false;
            bool m_OverrideAfter = false;
        };
        struct Group
        {
            std::string m_Start;
            Id m_Selection;
            std::vector<Id> m_AdditionalSelection;
            std::vector<TransformPatch> m_Transforms;
            bool m_HasGenericEdit = false;
        };
        struct PrefabChange
        {
            Ant::Asset::AssetReference m_Asset;
            std::filesystem::path m_Path;
            std::optional<std::string> m_Before;
            std::string m_After;
        };
        struct PropertyPrefabSource
        {
            Ant::Serialization::PrefabDocument m_Document;
            std::filesystem::path m_Path;
            Digest m_Digest;
        };
        struct ActorPatch
        {
            Ant::Serialization::SceneActorRecord m_Actor;
            Ant::Serialization::PrefabInstance m_Instance;
            std::vector<std::pair<std::size_t, Id>> m_Components;
            std::size_t m_ActorIndex = 0;
            std::size_t m_InstanceIndex = 0;
            std::size_t m_Bytes = 0;
            bool m_Insert = false;
            Digest m_TemplateDigest;
        };
        struct Change
        {
            std::size_t m_Offset = 0;
            std::string m_Removed;
            std::string m_Inserted;
            Id m_SelectionBefore;
            Id m_SelectionAfter;
            std::vector<Id> m_AdditionalBefore;
            std::vector<Id> m_AdditionalAfter;
            PropertyTarget m_Property;
            std::optional<PrefabChange> m_Prefab;
            std::optional<ActorPatch> m_Actor;
            std::vector<TransformPatch> m_Transforms;
            std::uint64_t m_VersionBefore = 0;
            std::uint64_t m_VersionAfter = 0;
            Ant::UniquePtr<ManagedScalarPatch> m_ManagedScalar;
            [[nodiscard]] std::size_t Cost() const noexcept;
        };

        explicit Impl(EditorContext& context);
        Ant::Serialization::SceneValidationServices Services() const noexcept;
        Id Selection() const noexcept;
        void RestoreSelection(Id id) noexcept;
        std::vector<Id> AdditionalSelection() const;
        void RestoreSelection(Id primary, std::span<const Id> additional,
                              std::vector<Ant::Scene::ActorHandle> handles) noexcept;
        Ant::Serialization::SceneCaptureResult CaptureWithPrefabInstances() const;
        bool Dirty() const;
        void AcceptImage(std::string& bytes, Ant::SharedPtr<const Document> snapshot) noexcept;
        const Document* Snapshot() const noexcept { return m_Working ? &*m_Working : m_Snapshot.Get(); }
        Ant::Status EnsureImage();
        Document& WorkingDocument();
        Ant::Status EditManagedScalar(Id slot, const Ant::Reflection::PropertyValue& value);
        Ant::Status ApplyManagedScalar(ManagedScalarPatch& patch, bool redo, bool firstEdit);
        void RebuildIndex();
        Ant::Status EditTransforms(std::span<const EditorActorTransform> edits, bool componentIds = false);
        Ant::Status ApplyTransformPatch(std::span<TransformPatch> patches, bool redo, bool prepareEdit = false,
                                        bool cancel = false);
        Ant::Result<PropertyPrefabSource, std::string> ReadPrefabForPropertyEdit(const Ant::Asset::AssetReference& asset);
        std::optional<Ant::Status> TryPlacePrefab(Document local, Digest source);
        std::optional<Ant::Status> TryDeletePrefab(Id actor);
        Ant::Status CommitActorPatch(ActorPatch patch, Id after);
        Ant::Status ApplyActorPatch(const ActorPatch& patch, bool insert);
        Ant::Status ValidateActorPatchSource(const ActorPatch& patch, Digest* observed = nullptr,
                                             bool* cachedMatches = nullptr);
        bool HasMatchingCachedPrefab(const Ant::Serialization::PrefabDocument& source,
                                     const Ant::Asset::AssetId& id) const;
        void ClearHistory() noexcept;
        static void MakePatch(Change& change, const std::string& previous, const std::string& next);
        void AppendHistory(Ant::UniquePtr<Change> change) noexcept;
        void Reset();
        Ant::Status SyncExternalChanges();
        Ant::Status Install(Validated&& document, SceneAssetPublication mode,
                            const Ant::Asset::AssetData* asset, std::string_view source,
                            std::filesystem::path path, bool recovery, bool reuseDependencies = false,
                            bool migratedGameplay = false);
        Ant::Status Store(const std::filesystem::path& input, bool saveAs);
        Ant::Status Apply(const Edit& edit, PropertyTarget property = {},
                          std::optional<PrefabChange> prefab = std::nullopt,
                          const std::vector<Id>* groupSelection = nullptr);
        Ant::Status Replay(bool redo);
        Ant::Status ApplyToWorld(Validated&& document, std::string_view bytes,
                                 const PropertyTarget& property, const PrefabChange* prefab = nullptr,
                                 bool undo = false);
        Ant::Status ValidatePrefabAssets(
            const Document& document, const PrefabChange* updated = nullptr, bool undo = false) const;
        Ant::Status TrackPrefabProperty(Document& document, Id id, std::string_view name) const;
        Ant::Status RefreshInstance(Id target, std::optional<std::string_view> revert,
                                    std::string_view expectedTemplateFingerprint = {});
        Ant::Status WritePrefabChange(const PrefabChange& change, bool undo) const;
        Ant::Result<Ant::Asset::AssetData, std::string> Locate(
            const std::filesystem::path& input) const;
        std::filesystem::path RecoveryPath() const;
        std::filesystem::path LatestRecovery() const;
        void RetireOwnRecovery() noexcept;

        EditorContext& m_Context;
        Ant::Asset::AssetAcquisitionLedger m_Ledger;
        Ant::Guid m_SceneId;
        std::filesystem::path m_Path;
        std::string m_Image;
        Ant::SharedPtr<const Document> m_Snapshot;
        std::optional<Document> m_Working;
        bool m_ImageInvalid = false;
        struct DocumentIndex
        {
            std::unordered_map<Id, std::size_t> m_Actors;
            std::unordered_map<Id, std::size_t> m_Components;
            std::unordered_map<Id, std::pair<std::size_t, std::size_t>> m_ComponentRows;
            std::unordered_map<Id, std::size_t> m_Instances;
            std::map<Ant::Asset::AssetId, std::size_t> m_AssetUses;
            bool m_HasObjectReferences = false;
        };
        std::optional<DocumentIndex> m_Index;
        std::unordered_map<Id, CleanTransform> m_CleanTransforms;
        std::map<Id, std::pair<Ant::Reflection::PropertyValue, bool>> m_CleanManagedScalars;
        bool m_TracksCleanProperties = false;
        std::uint64_t m_ContentVersion = 0;
        std::uint64_t m_NextContentVersion = 0;
        std::uint64_t m_CleanVersion = 0;
        EditorEditTiming m_Timing;
        Digest m_ImageDigest;
        std::optional<Digest> m_CleanDigest;
        std::optional<Digest> m_DiskDigest;
        bool m_StorageUncertain = false;
        bool m_LegacyGameplayUpgradePending = false;
        std::uint64_t m_WorldRevision = 0;
        std::uint64_t m_DiskRegistryRevision = 0;
        std::vector<Ant::UniquePtr<Change>> m_History;
        std::optional<Group> m_Group;
        std::size_t m_Cursor = 0;
        std::size_t m_HistoryBytes = 0;
        Ant::Guid m_RecoveryOperation;
        Ant::Guid m_SessionId = Ant::Guid::NewGuid();
        Ant::IO::FileSnapshotEvidence m_RecoveryFile;
        Ant::IO::FileSnapshotEvidence m_RestoredFile;

        static constexpr std::size_t MaxChanges = 128;
        static constexpr std::size_t MaxHistoryBytes = 16u * 1024u * 1024u;
    };
} // namespace Ant::Editor
