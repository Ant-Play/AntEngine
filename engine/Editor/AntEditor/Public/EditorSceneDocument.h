#pragma once

#include "AssetReference.h"
#include "Identifiers/SceneObjectId.h"
#include "Math/Transform.h"
#include "Misc/Result.h"
#include "PrefabInstance.h"
#include "PropertyValue.h"
#include "Templates/UniquePtr.h"

#include <filesystem>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Ant::Scene { class World; }

namespace Ant::Editor
{
    class EditorContext;

    struct EditorEditTiming final
    {
        double m_DocumentCopyMs = 0;
        double m_ValidationMs = 0;
        double m_TemplateReadMs = 0;
        double m_IndexMs = 0;
        double m_WorldPublicationMs = 0;
        double m_SaveMs = 0;
        std::size_t m_AffectedObjects = 0;
    };

    struct EditorActorTransform final
    {
        Ant::Scene::SceneObjectId m_Actor;
        Ant::Math::Transform m_Transform;
    };

    struct EditorPrefabDiffItem final
    {
        std::string m_Kind;
        Ant::Scene::SceneObjectId m_TemplateObject;
        Ant::Scene::SceneObjectId m_InstanceObject;
        std::string m_Field;
    };

    struct EditorPrefabDiff final
    {
        std::uint64_t m_InstanceRevision = 0;
        std::uint64_t m_TemplateRevision = 0;
        std::string m_TemplateFingerprint;
        std::string m_BlockingError;
        std::vector<EditorPrefabDiffItem> m_Items;
    };

    // Commands refer to authored IDs. Reload and undo may retire runtime handles.
    class EditorSceneDocument final
    {
      public:
        explicit EditorSceneDocument(EditorContext& context);
        ~EditorSceneDocument();
        EditorSceneDocument(const EditorSceneDocument&) = delete;
        EditorSceneDocument& operator=(const EditorSceneDocument&) = delete;

        [[nodiscard]] bool IsOpen() const noexcept;
        [[nodiscard]] bool IsDirty() const;
        [[nodiscard]] bool CanUndo() const noexcept;
        [[nodiscard]] bool CanRedo() const noexcept;
        [[nodiscard]] const std::filesystem::path& GetPath() const noexcept;
        [[nodiscard]] Ant::Guid GetSceneId() const noexcept;
        [[nodiscard]] EditorEditTiming GetLastEditTiming() const noexcept;
        [[nodiscard]] std::size_t GetHistoryBytes() const noexcept;
        [[nodiscard]] Ant::Result<std::string, std::string> GetCanonicalScene();
        [[nodiscard]] std::string GetOpenedDiskFingerprint() const;
        [[nodiscard]] Ant::Scene::SceneObjectId GetSelectedActorId() const noexcept;
        [[nodiscard]] Ant::Status SelectActor(Ant::Scene::SceneObjectId id);

        [[nodiscard]] Ant::Status New(bool discard = false);
        [[nodiscard]] Ant::Status Open(const std::filesystem::path& path, bool discard = false);
        [[nodiscard]] Ant::Status OpenStartup(bool discard = false);
        [[nodiscard]] Ant::Status Reopen(bool discard = false);
        [[nodiscard]] Ant::Status Save();
        [[nodiscard]] Ant::Status SaveAs(const std::filesystem::path& path);
        [[nodiscard]] Ant::Status WriteRecovery();
        [[nodiscard]] bool HasRecoverySnapshot() const;
        void DiscardOwnRecovery() noexcept;
        [[nodiscard]] Ant::Status Recover(bool discard = false);
        [[nodiscard]] Ant::Status Undo();
        [[nodiscard]] Ant::Status Redo();
        [[nodiscard]] bool IsTransactionActive() const noexcept;
        [[nodiscard]] Ant::Status BeginTransaction();
        [[nodiscard]] Ant::Status CommitTransaction();
        [[nodiscard]] Ant::Status CancelTransaction();

        [[nodiscard]] Ant::Status CreateActor(std::string label);
        [[nodiscard]] Ant::Status CreateMeshActor(const Ant::Asset::AssetReference& mesh);
        [[nodiscard]] Ant::Status DeleteActor(Ant::Scene::SceneObjectId id);
        [[nodiscard]] Ant::Status DuplicateActor(Ant::Scene::SceneObjectId id);
        [[nodiscard]] Ant::Status RenameActor(Ant::Scene::SceneObjectId id, std::string label);
        [[nodiscard]] Ant::Status SetTransform(Ant::Scene::SceneObjectId actor,
                                               const Ant::Math::Transform& transform);
        [[nodiscard]] Ant::Status SetTransforms(std::span<const EditorActorTransform> transforms);
        [[nodiscard]] Ant::Status SetProperty(Ant::Scene::SceneObjectId target,
                                              std::string_view name,
                                              const Ant::Reflection::PropertyValue& value);
        [[nodiscard]] Ant::Status AddComponent(Ant::Scene::SceneObjectId actor,
                                               std::string_view typeName);
        [[nodiscard]] Ant::Status RemoveComponent(Ant::Scene::SceneObjectId id);
        [[nodiscard]] Ant::Status ReparentComponent(Ant::Scene::SceneObjectId id,
                                                    Ant::Scene::SceneObjectId parent);

        [[nodiscard]] Ant::Status CreatePrefab(const std::filesystem::path& path,
                                               Ant::Scene::SceneObjectId actor);
        [[nodiscard]] Ant::Status PlacePrefab(const Ant::Asset::AssetReference& asset);
        [[nodiscard]] std::optional<Ant::Serialization::PrefabInstance> GetPrefabInstance(
            Ant::Scene::SceneObjectId target) const;
        [[nodiscard]] Ant::Status RefreshPrefab(Ant::Scene::SceneObjectId target,
                                               std::string_view expectedTemplateFingerprint = {});
        [[nodiscard]] Ant::Result<EditorPrefabDiff, std::string> PreviewPrefabRefresh(Ant::Scene::SceneObjectId target);
        [[nodiscard]] Ant::Status ApplyPrefabOverride(Ant::Scene::SceneObjectId target, std::string_view name);
        [[nodiscard]] Ant::Status RevertPrefabOverride(Ant::Scene::SceneObjectId target, std::string_view name);

      private:
        friend class EditorContext;
        [[nodiscard]] Ant::Result<Ant::UniquePtr<Ant::Scene::World>, std::string> CreatePlayWorld();
        void ResetForProject();
        class Impl;
        Ant::UniquePtr<Impl> m_Impl;
    };
} // namespace Ant::Editor
