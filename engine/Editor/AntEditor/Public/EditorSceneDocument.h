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
    struct EditorLightRow;

    struct EditorEditTiming final
    {
        double m_DocumentCopyMs = 0;
        double m_ValidationMs = 0;
        double m_TemplateReadMs = 0;
        double m_IndexMs = 0;
        double m_WorldPublicationMs = 0;
        // Subtimings inside validation and publication. Do not add these to the totals.
        double m_ResolveTargetsMs = 0;
        double m_CheckPrefabsMs = 0;
        double m_HistoryPreparationMs = 0;
        double m_PublishTransformsMs = 0;
        double m_SaveMs = 0;
        std::size_t m_AffectedObjects = 0;
        bool m_ReusedDependencies = false;
        bool m_ReusedSavepoint = false;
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

        struct Tab
        {
            Ant::Guid m_Scene;
            std::filesystem::path m_Path;
            bool m_bActive=false, m_bDirty=false;
        };
        struct Reference
        {
            Ant::Scene::SceneObjectId m_Actor, m_Target;
            std::string m_Label, m_Field, m_Path, m_Id;
            bool m_Asset=false, m_Missing=false;
        };
        [[nodiscard]] Ant::Result<std::vector<Reference>,std::string> FindReferences(std::string_view value);
        [[nodiscard]] Ant::Status ReplaceReferences(std::string_view from,std::string_view to,
                                                    std::vector<Reference>& affected);
        struct Brush
        {
            struct Layer { std::string m_Path; float m_Distance=0; };
            std::vector<Layer> m_Layers;
            std::string m_Label="Foliage";
            Ant::Math::Vector3 m_Center{};
            double m_Radius=0, m_Spacing=.2, m_Scale=1, m_Yaw=0;
            std::uint32_t m_Count=1, m_Species=1, m_Seed=1;
            std::vector<Ant::Math::Vector3> m_Exclude; // Local XY, circle radius
            bool m_bProject=true;
        };
        struct Placement
        {
            Ant::Scene::SceneObjectId m_Id;
            Ant::Math::Transform m_Transform;
            std::uint32_t m_Seed;
        };
        [[nodiscard]] Ant::Status PaintFoliage(const Brush& brush,std::vector<Placement>& placed);
        struct PosePreview
        {
            std::vector<std::string> m_Clips;
            std::size_t m_Joints=0;
            double m_Seconds=0;
        };
        [[nodiscard]] Ant::Result<PosePreview,std::string> PreviewPose(
            Ant::Scene::SceneObjectId target,std::string_view clip,double seconds);
        [[nodiscard]] std::vector<Tab> Tabs() const;
        [[nodiscard]] bool HasDirtyBackgroundTab() const noexcept;
        [[nodiscard]] Ant::Status OpenTab(const std::filesystem::path& path);
        [[nodiscard]] Ant::Status OpenRepaired(const std::filesystem::path& path, std::string_view from,
                                               std::string_view to, std::string& original);
        [[nodiscard]] Ant::Status SwitchTab(Ant::Guid scene);
        [[nodiscard]] Ant::Status CloseTab(Ant::Guid scene, bool discard=false);
        [[nodiscard]] bool IsOpen() const noexcept;
        [[nodiscard]] bool IsDirty() const;
        [[nodiscard]] bool CanUndo() const noexcept;
        [[nodiscard]] bool CanRedo() const noexcept;
        [[nodiscard]] const std::filesystem::path& GetPath() const noexcept;
        [[nodiscard]] Ant::Guid GetSceneId() const noexcept;
        [[nodiscard]] std::string_view GetLegacyGameplayBindingDigest() const noexcept;
        [[nodiscard]] bool HasPendingGameplayUpgrade() const noexcept;
        [[nodiscard]] EditorEditTiming GetLastEditTiming() const noexcept;
        [[nodiscard]] std::size_t GetHistoryBytes() const noexcept;
        struct HistoryEntry
        {
            std::uint64_t m_Version;
            std::string m_Label;
            std::size_t m_Bytes;
            bool m_bCurrent=false,m_bSaved=false,m_bWritesAsset=false;
        };
        [[nodiscard]] std::vector<HistoryEntry> History() const;
        [[nodiscard]] Ant::Status RestoreHistory(Ant::Guid scene,std::uint64_t version);
        [[nodiscard]] Ant::Result<std::string, std::string> GetCanonicalScene();
        [[nodiscard]] std::string GetOpenedDiskFingerprint() const;
        [[nodiscard]] Ant::Scene::SceneObjectId GetSelectedActorId() const noexcept;
        // The primary actor is last when the selection is nonempty.
        [[nodiscard]] std::vector<Ant::Scene::SceneObjectId> GetSelectedActorIds() const;
        [[nodiscard]] Ant::Status SelectActor(Ant::Scene::SceneObjectId id);

        enum class LevelTemplate { Empty, Daylight, Basic };
        [[nodiscard]] Ant::Status New(bool discard = false);
        [[nodiscard]] Ant::Status NewLevel(LevelTemplate type,bool discard=false);
        [[nodiscard]] Ant::Status SaveNamedTabs();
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
        // A viewport drag modifies only render previews until a single atomic
        // release. Reserve the document without serializing its entire scene.
        [[nodiscard]] bool IsTransformGestureActive() const noexcept;
        [[nodiscard]] Ant::Status BeginTransformGesture();
        [[nodiscard]] Ant::Status CommitTransformGesture(std::span<const EditorActorTransform> transforms);
        [[nodiscard]] Ant::Status BeginTransaction();
        [[nodiscard]] Ant::Status CommitTransaction();
        [[nodiscard]] Ant::Status CancelTransaction();

        [[nodiscard]] Ant::Status CreateActor(std::string label);
        [[nodiscard]] Ant::Status CreateComponentActor(std::string label, std::string_view component,
            const Ant::Math::Transform& transform);
        [[nodiscard]] Ant::Status CreateMeshActor(const Ant::Asset::AssetReference& mesh);
        [[nodiscard]] Ant::Status DeleteActor(Ant::Scene::SceneObjectId id);
        [[nodiscard]] Ant::Status DeleteActors(std::span<const Ant::Scene::SceneObjectId> ids);
        [[nodiscard]] Ant::Status MoveToFolder(std::span<const Ant::Scene::SceneObjectId> ids, std::string folder);
        struct FolderEntry { Ant::Scene::SceneObjectId m_Actor; std::string m_Folder; };
        [[nodiscard]] std::vector<FolderEntry> GetActorFolders() const;
        struct Folder { std::string m_Path; std::uint32_t m_Color=0; };
        [[nodiscard]] std::vector<Folder> GetFolders() const;
        [[nodiscard]] std::uint64_t GetFolderRevision() const noexcept;
        [[nodiscard]] Ant::Status CreateFolder(std::string path,std::uint32_t rgb=0);
        [[nodiscard]] Ant::Status SetFolderColor(std::string_view path,std::uint32_t rgb);
        [[nodiscard]] Ant::Status MoveFolder(std::string_view from,std::string_view to);
        [[nodiscard]] Ant::Status DissolveFolder(std::string_view path);
        // A modular shape is one actor, one selection and one history entry.
        [[nodiscard]] Ant::Status PlaceAssembly(std::string label, const Ant::Math::Transform& transform,
            const Ant::Asset::AssetReference& mesh, std::span<const Ant::Math::Transform> parts, bool collision,
            const Ant::Asset::AssetReference& material={});
        [[nodiscard]] Ant::Status PlaceActor(std::string label, const Ant::Math::Transform& transform,
            const Ant::Asset::AssetReference* mesh=nullptr, std::string_view component={}, bool collision=false);
        // A project-local snapshot survives tab switches but never follows the user to another project.
        [[nodiscard]] std::size_t ClipboardCount() const noexcept;
        [[nodiscard]] Ant::Status CopySelection(bool cut=false);
        [[nodiscard]] Ant::Status PasteActors(std::optional<Ant::Math::Vector3> groundPoint=std::nullopt);
        [[nodiscard]] Ant::Status DuplicateActor(Ant::Scene::SceneObjectId id);
        // The ordered copies form a selection with one shared object-ID mapping and undo step.
        [[nodiscard]] Ant::Status DuplicateActors(std::span<const Ant::Scene::SceneObjectId> ids,
                                                  std::vector<Ant::Scene::SceneObjectId>* copies = nullptr);
        [[nodiscard]] Ant::Status RenameActor(Ant::Scene::SceneObjectId id, std::string label);
        [[nodiscard]] Ant::Status SetTransform(Ant::Scene::SceneObjectId actor,
                                               const Ant::Math::Transform& transform);
        [[nodiscard]] Ant::Status SetTransforms(std::span<const EditorActorTransform> transforms);
        [[nodiscard]] Ant::Status SetProperty(Ant::Scene::SceneObjectId target,
                                              std::string_view name,
                                              const Ant::Reflection::PropertyValue& value);
        [[nodiscard]] Ant::Status AssignMaterial(std::span<const Ant::Scene::SceneObjectId> meshes,
                                                 const Ant::Asset::AssetReference& material);
        [[nodiscard]] Ant::Status SetCommonProperty(std::span<const Ant::Scene::SceneObjectId> components,
                                                     std::string_view name,
                                                     const Ant::Reflection::PropertyValue& value);
        [[nodiscard]] Ant::Status AddComponent(Ant::Scene::SceneObjectId actor,
                                               std::string_view typeName);
        [[nodiscard]] Ant::Result<Ant::Scene::SceneObjectId, std::string> AddManagedComponent(
            Ant::Scene::SceneObjectId actor, std::string_view type);
        [[nodiscard]] Ant::Status SetManagedField(Ant::Scene::SceneObjectId binding,
            std::string_view field, const Ant::Reflection::PropertyValue& value);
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
        friend class EditorLightMixer;
        [[nodiscard]] Ant::Status WriteLightValues(std::span<const EditorLightRow> rows);
        [[nodiscard]] Ant::Result<Ant::UniquePtr<Ant::Scene::World>, std::string> CreatePlayWorld();
        void ResetForProject();
        void OnMaterialRebind(std::uint64_t previous, std::uint64_t published) noexcept;
        class Impl;
        Ant::UniquePtr<Impl> m_Impl;
        struct Clipboard;
        Ant::UniquePtr<Clipboard> m_Clipboard;
        struct Suspended
        {
            Ant::UniquePtr<Impl> m_State;
            Ant::Scene::SceneObjectId m_Selection;
            std::vector<Ant::Scene::SceneObjectId> m_Additional;
            bool m_bDirty=false;
        };
        std::vector<Suspended> m_Inactive;
    };
} // namespace Ant::Editor
