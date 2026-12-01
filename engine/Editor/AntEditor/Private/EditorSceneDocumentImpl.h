#pragma once

#include "EditorContext.h"
#include "IO/AtomicFileWriter.h"
#include "PrefabDocument.h"
#include "SceneDocumentEdits.h"
#include "SceneDocumentPublication.h"

#include <functional>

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

        struct PropertyTarget
        {
            Id m_Id;
            std::string m_Name;
        };
        struct Group
        {
            std::string m_Start;
            Id m_Selection;
        };
        struct PrefabChange
        {
            Ant::Asset::AssetReference m_Asset;
            std::filesystem::path m_Path;
            std::optional<std::string> m_Before;
            std::string m_After;
        };
        struct Change
        {
            std::size_t m_Offset = 0;
            std::string m_Removed;
            std::string m_Inserted;
            Id m_SelectionBefore;
            Id m_SelectionAfter;
            PropertyTarget m_Property;
            std::optional<PrefabChange> m_Prefab;
            [[nodiscard]] std::size_t Cost() const noexcept;
        };

        explicit Impl(EditorContext& context);
        Ant::Serialization::SceneValidationServices Services() const noexcept;
        Id Selection() const noexcept;
        void RestoreSelection(Id id) noexcept;
        Ant::Serialization::SceneCaptureResult CaptureWithPrefabInstances() const;
        bool Dirty() const;
        void AcceptImage(std::string& bytes, Ant::SharedPtr<const Document> snapshot) noexcept;
        void ClearHistory() noexcept;
        static void MakePatch(Change& change, const std::string& previous, const std::string& next);
        void AppendHistory(Ant::UniquePtr<Change> change) noexcept;
        void Reset();
        Ant::Status SyncExternalChanges();
        Ant::Status Install(Validated&& document, SceneAssetPublication mode,
                            const Ant::Asset::AssetData* asset, std::string_view source,
                            std::filesystem::path path, bool recovery);
        Ant::Status Store(const std::filesystem::path& input, bool saveAs);
        Ant::Status Apply(const Edit& edit, PropertyTarget property = {},
                          std::optional<PrefabChange> prefab = std::nullopt);
        Ant::Status Replay(bool redo);
        Ant::Status ApplyToWorld(Validated&& document, std::string_view bytes,
                                 const PropertyTarget& property, const PrefabChange* prefab = nullptr,
                                 bool undo = false);
        Ant::Status ValidatePrefabAssets(
            const Document& document, const PrefabChange* updated = nullptr, bool undo = false) const;
        Ant::Status TrackPrefabProperty(Document& document, Id id, std::string_view name) const;
        Ant::Status RefreshInstance(Id target, std::optional<std::string_view> revert);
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
        Digest m_ImageDigest;
        std::optional<Digest> m_CleanDigest;
        std::optional<Digest> m_DiskDigest;
        bool m_StorageUncertain = false;
        std::uint64_t m_WorldRevision = 0;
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
