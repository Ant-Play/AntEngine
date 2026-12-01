#pragma once

#include "AssetReference.h"
#include "Identifiers/SceneObjectId.h"
#include "Math/Transform.h"
#include "Misc/Result.h"
#include "PrefabInstance.h"
#include "PropertyValue.h"
#include "Templates/UniquePtr.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace Ant::Editor
{
    class EditorContext;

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
        [[nodiscard]] Ant::Status RefreshPrefab(Ant::Scene::SceneObjectId target);
        [[nodiscard]] Ant::Status ApplyPrefabOverride(Ant::Scene::SceneObjectId target, std::string_view name);
        [[nodiscard]] Ant::Status RevertPrefabOverride(Ant::Scene::SceneObjectId target, std::string_view name);

      private:
        friend class EditorContext;
        void ResetForProject();
        class Impl;
        Ant::UniquePtr<Impl> m_Impl;
    };
} // namespace Ant::Editor
