#pragma once

#include "AssetImporter.h"
#include "AssetManager.h"
#include "AssetRegistry.h"
#include "ActorTypeCatalog.h"
#include "EditorAssetBrowserModel.h"
#include "EditorDiagnosticsModel.h"
#include "EditorLogBuffer.h"
#include "EditorSelection.h"
#include "ForwardLightUniformData.h"
#include "ManagedComponent.h"
#include "EditorSceneDocument.h"
#include "ProjectContext.h"
#include "RenderCamera.h"
#include "TypeRegistry.h"
#include "World.h"
#include "Templates/SharedPtr.h"
#include "Templates/UniquePtr.h"

#include <filesystem>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace Ant::Application { struct InputEvent; }
namespace Ant::Game { class GameplaySession; }

namespace Ant::Editor
{
    class EditorVirtualPreview;

    struct EditorVirtualPreviewStats final
    {
        std::size_t m_Pending = 0;
        std::size_t m_Ready = 0;
        std::size_t m_Failed = 0;
    };
    struct EditorProjectOpenResult final
    {
        bool m_bSuccess = false;
        std::string m_ErrorMessage;
        std::vector<Ant::Asset::AssetDiagnostic> m_Diagnostics;

        [[nodiscard]] bool IsValid() const noexcept { return m_bSuccess; }
        [[nodiscard]] const std::string& GetErrorMessage() const noexcept { return m_ErrorMessage; }
    };

    struct EditorPlayManagedState final
    {
        std::filesystem::path m_Assembly;
        std::uint64_t m_Steps = 0;
        std::size_t m_ComponentCount = 0;
        bool m_bCacheHit = false;
    };

    class EditorContext final
    {
    public:
        EditorContext();
        ~EditorContext();

        EditorContext(const EditorContext&) = delete;
        EditorContext& operator=(const EditorContext&) = delete;
        EditorContext(EditorContext&&) = delete;
        EditorContext& operator=(EditorContext&&) = delete;

        [[nodiscard]] Ant::Scene::World& GetWorld() noexcept;
        [[nodiscard]] const Ant::Scene::World& GetWorld() const noexcept;
        [[nodiscard]] const Ant::Scene::World& GetViewportWorld() const noexcept;
        [[nodiscard]] bool IsPlaying() const noexcept { return m_Playing; }
        [[nodiscard]] bool IsPlayPaused() const noexcept { return m_PlayPaused; }
        [[nodiscard]] Ant::Status Play();
        void PausePlay(bool pause) noexcept;
        void StepPlay() noexcept;
        void StopPlay();
        [[nodiscard]] Ant::Status TickPlay(double seconds);
        [[nodiscard]] bool HandlePlayInput(const Ant::Application::InputEvent& input);
        void SetPlayInputCapture(bool captured);
        [[nodiscard]] std::string_view GetPlayPrompt() const noexcept;
        [[nodiscard]] std::optional<EditorPlayManagedState> GetPlayManagedState() const;
        void SetEditorView(Ant::Render::RenderCamera camera) noexcept { m_EditorView = camera; }
        [[nodiscard]] const Ant::Render::RenderCamera* GetEditorView() const noexcept
        { return !m_Playing && m_EditorView ? &*m_EditorView : nullptr; }
        [[nodiscard]] const Ant::Reflection::TypeRegistry& GetTypeRegistry() const noexcept;
        [[nodiscard]] const Ant::Scene::ActorTypeCatalog& GetActorTypeCatalog() const noexcept;
        [[nodiscard]] EditorSelection& GetSelection() noexcept;
        [[nodiscard]] const EditorSelection& GetSelection() const noexcept;
        [[nodiscard]] Ant::Render::LightingDebugView GetLightingView() const noexcept { return m_LightingView; }
        void SetLightingView(Ant::Render::LightingDebugView view) noexcept { m_LightingView = view; }
        [[nodiscard]] EditorSceneDocument& GetDocument() noexcept { return m_Document; }
        [[nodiscard]] const EditorSceneDocument& GetDocument() const noexcept { return m_Document; }
        [[nodiscard]] EditorAssetBrowserModel& GetAssetBrowserModel() noexcept;
        [[nodiscard]] const EditorAssetBrowserModel& GetAssetBrowserModel() const noexcept;
        [[nodiscard]] EditorLogBuffer& GetLogBuffer() noexcept;
        [[nodiscard]] const EditorLogBuffer& GetLogBuffer() const noexcept;
        [[nodiscard]] Ant::SharedPtr<EditorLogBuffer> GetLogBufferSink() noexcept;
        [[nodiscard]] EditorDiagnosticsModel& GetDiagnosticsModel() noexcept;
        [[nodiscard]] const EditorDiagnosticsModel& GetDiagnosticsModel() const noexcept;
        [[nodiscard]] EditorProjectOpenResult OpenProject(const std::filesystem::path& projectFile, bool discard = false);
        [[nodiscard]] Ant::Status CreateProject(const std::filesystem::path& projectFile, bool discard = false);
        [[nodiscard]] EditorProjectOpenResult RescanProject();
        // An empty optional clears the named override. A present empty value clears a texture slot.
        [[nodiscard]] Ant::Result<std::string, std::string> EditMaterialInstance(
            const Ant::Asset::AssetReference& material, std::string_view name,
            std::optional<std::string_view> value, std::string_view expectedFingerprint = {});
        [[nodiscard]] EditorAssetLoadResult LoadSceneAsset(const EditorAssetEntry& entry, bool discard = false);
        [[nodiscard]] const Ant::Project::ProjectContext& GetProjectContext() const noexcept;
        [[nodiscard]] std::filesystem::path GetGameplayConfigurationPath() const;
        [[nodiscard]] Ant::Status RefreshManagedComponentSchema();
        void EnsureManagedComponentSchema();
        [[nodiscard]] const Ant::Script::ManagedComponentSchema& GetManagedComponentSchema() const noexcept
        { return m_ManagedComponentSchema; }
        [[nodiscard]] const std::string& GetManagedComponentSchemaDiagnostic() const noexcept
        { return m_ManagedComponentSchemaDiagnostic; }
        [[nodiscard]] std::optional<bool> GetManagedSchemaBuildCacheHit() const noexcept
        { return m_ManagedSchemaBuildCacheHit; }
        [[nodiscard]] std::optional<Ant::Script::ManagedAuthoredComponent> InspectManagedComponent(
            Ant::Scene::SceneObjectId target) const;
        [[nodiscard]] const Ant::Asset::AssetRegistry& GetAssetRegistry() const noexcept;
        [[nodiscard]] Ant::Asset::AssetRegistry& GetAssetRegistry() noexcept;
        [[nodiscard]] Ant::Asset::AssetManager& GetAssetManager() noexcept;
        [[nodiscard]] const Ant::Asset::AssetManager& GetAssetManager() const noexcept;
        [[nodiscard]] const Ant::Asset::IRenderAssetResolver& GetViewportAssetResolver() const noexcept;
        [[nodiscard]] EditorVirtualPreviewStats GetVirtualPreviewStats() const noexcept;
        void AdoptWorldAssetAcquisitions(
            std::vector<Ant::Asset::AssetHandle> acquisitions);

    private:
        friend class EditorSceneDocument;
        void ReleaseWorldAssetAcquisitions() noexcept;
        void ReleasePlayAssets() noexcept;
        Ant::Status BindPlayScripts();
        Ant::Status SwitchPlayScene();

        Ant::Reflection::TypeRegistry m_TypeRegistry;
        Ant::Scene::ActorTypeCatalog m_ActorTypeCatalog;
        Ant::Scene::World m_World;
        Ant::UniquePtr<Ant::Scene::World> m_PlayWorld;
        Ant::UniquePtr<Ant::Game::GameplaySession> m_PlayGameplay;
        std::filesystem::path m_PlayAssembly;
        bool m_PlayBuildCacheHit = false;
        Ant::Asset::AssetAcquisitionLedger m_PlayLedger;
        std::optional<Ant::Asset::AssetId> m_RequestedPlayScene;
        std::optional<Ant::Render::RenderCamera> m_EditorView;
        double m_PlayRemainder = 0;
        bool m_Playing = false;
        bool m_PlayPaused = false;
        bool m_PlayStep = false;
        Ant::Asset::AssetImporter m_AssetImporter;
        Ant::Asset::AssetRegistry m_AssetRegistry;
        Ant::UniquePtr<Ant::Asset::AssetManager> m_AssetManager;
        EditorSelection m_Selection;
        Ant::Render::LightingDebugView m_LightingView = Ant::Render::LightingDebugView::Lit;
        EditorAssetBrowserModel m_AssetBrowserModel;
        Ant::SharedPtr<EditorLogBuffer> m_LogBuffer;
        EditorDiagnosticsModel m_DiagnosticsModel;
        Ant::Project::ProjectContext m_ProjectContext;
        Ant::UniquePtr<EditorVirtualPreview> m_VirtualPreview;
        Ant::Script::ManagedComponentSchema m_ManagedComponentSchema;
        std::string m_ManagedComponentSchemaDiagnostic;
        std::optional<bool> m_ManagedSchemaBuildCacheHit;
        bool m_bManagedComponentSchemaChecked = false;
        std::vector<Ant::Asset::AssetHandle> m_WorldAssetAcquisitions;
        EditorSceneDocument m_Document;
    };
}
