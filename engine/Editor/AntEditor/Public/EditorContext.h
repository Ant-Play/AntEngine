#pragma once

#include "AssetImporter.h"
#include "AssetManager.h"
#include "AssetRegistry.h"
#include "ActorTypeCatalog.h"
#include "EditorAssetBrowserModel.h"
#include "EditorDiagnosticsModel.h"
#include "EditorLogBuffer.h"
#include "EditorSelection.h"
#include "EditorSequence.h"
#include "ForwardLightUniformData.h"
#include "ManagedComponent.h"
#include "EditorSceneDocument.h"
#include "ProjectContext.h"
#include "EditorGameTemplate.h"
#include "EditorPerformance.h"
#include "EditorAppearance.h"
#include "EditorProjectImage.h"
#include "RenderCamera.h"
#include "TypeRegistry.h"
#include "World.h"
#include "Templates/SharedPtr.h"
#include "Templates/UniquePtr.h"

#include <chrono>
#include <filesystem>
#include <functional>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>
#include <unordered_set>
#include <map>
#include <array>

namespace Ant::Application { struct InputEvent; }
namespace Ant::Render { struct SceneTransformPreview; struct ProjectRenderSettings; }
namespace Ant::Game { class GameplaySession; class SceneSimulation; }

namespace Ant::Editor
{
    class EditorVirtualPreview;
    class EditorSurfaceIndex;
    class EditorManagedTypes;
    class EditorSceneImports;
    class EditorAssetViewer;
    class EditorProjectBrowser;
    class EditorProjectLoad;

    // Preview values remain local until the user explicitly saves a preset.
    struct EditorLightingPreview final
    {
        std::vector<std::string> m_Presets;
        std::string m_Preset;
        std::string m_StartupPreset;
        Ant::Render::SceneLightingOptions m_Lighting;
        bool m_Changed = false;
        bool m_Compare = false;
        std::map<std::string,Ant::Render::DaylightSettings,std::less<>> m_Catalog;
        Ant::Render::SceneLightingOptions m_StartupLighting;
        [[nodiscard]] Ant::Render::ProjectRenderSettings LoadProject(const std::filesystem::path& root);
        [[nodiscard]] bool SelectPreset(std::string_view name);
        void Restore();
        [[nodiscard]] Ant::Status SavePreset(std::string name,bool makeDefault,bool replace,bool includeRendering);
        bool CanSave() const noexcept {return !m_Config.empty();}
    private:
        std::filesystem::path m_Config;
        std::string m_FileContents;
    };

    struct EditorSceneViewState
    {
        using Id=Ant::Scene::SceneObjectId;
        std::unordered_set<Id> m_Hidden;
        std::optional<std::unordered_set<Id>> m_BeforeIsolation;
        void RevealAll() noexcept {m_Hidden.clear(); m_BeforeIsolation.reset();}
        [[nodiscard]] bool Isolated() const noexcept {return m_BeforeIsolation.has_value();}
        std::unordered_set<Id> m_Locked;
        struct Camera
        {
            Ant::Math::Transform m_Pose, m_Perspective;
            Ant::Math::Vector3 m_Pivot;
            double m_OrbitDistance, m_OrthoHeight, m_Fov, m_Near, m_Far;
            int m_Projection;
        };
        std::optional<Camera> m_LastView;
        std::array<std::optional<Camera>,9> m_Bookmarks{};
        std::array<std::string,9> m_ViewNames{};
        std::optional<Camera> m_OpeningView;
        std::string m_ViewFingerprint;
        bool m_ViewsLoaded=false;
        std::string m_ViewIssue;
        [[nodiscard]] bool Editable(Id id) const { return !m_Hidden.contains(id) && !m_Locked.contains(id); }
    };

    struct EditorComparison final
    {
        enum class Request { None, Capture, Discard };
        void Toggle() noexcept
        {
            if(!frame) pending=Request::Capture;
            else visible=!visible;
        }
        Request pending=Request::None;
        bool visible=false,horizontal=false,swap=false,dragging=false;
        float split=.5f;
        std::uint64_t frame=0;
        Guid scene;
        std::string label;
    };

    struct EditorVirtualPreviewStats final
    {
        std::size_t m_Pending = 0;
        std::size_t m_Ready = 0;
        std::size_t m_Failed = 0;
        std::size_t m_CacheHits = 0;
        std::size_t m_Staged = 0; // Subset of pending, built but not yet published.
    };
    struct EditorImportStats final
    {
        std::size_t workers = 0, scheduled = 0, consumed = 0;
        std::uintmax_t sourceBytes = 0, peakWindowBytes = 0;
        double waitMs = 0;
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

    struct SimulationReview
    {
        struct Body
        {
            Ant::Scene::SceneObjectId m_Id;
            std::string m_Label;
            Ant::Math::Transform m_Original, m_Simulated;
        };
        std::uint64_t m_Session=0, m_Step=0;
        std::vector<Body> m_Bodies;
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
        EditorProjectBrowser& GetProjectBrowser() noexcept { return *m_ProjectBrowser; }
        [[nodiscard]] EditorAssetViewer& AssetViewer() noexcept {return *m_AssetViewer;}
        [[nodiscard]] bool IsInspectingAsset() const noexcept;
        [[nodiscard]] bool IsPlaying() const noexcept { return m_Playing; }
        [[nodiscard]] bool IsPlayPaused() const noexcept { return m_PlayPaused; }
        [[nodiscard]] Ant::Status Play(bool simulate=false);
        // Interactive requests are cancelable until the play world is activated.
        [[nodiscard]] Ant::Status RequestViewportPlay();
        [[nodiscard]] bool PreparingViewportPlay() const noexcept { return m_PlayRequest.has_value(); }
        [[nodiscard]] bool IsSimulating() const noexcept { return bool(m_Simulation); }
        [[nodiscard]] Ant::Result<SimulationReview,std::string> ReviewSimulation() const;
        [[nodiscard]] Ant::Status KeepSimulation(const SimulationReview& review,
                                                std::span<const Ant::Scene::SceneObjectId> actors);
        void PausePlay(bool pause) noexcept;
        void StepPlay() noexcept;
        void StopPlay();
        [[nodiscard]] Ant::Status TickPlay(double seconds);
        [[nodiscard]] bool HandlePlayInput(const Ant::Application::InputEvent& input);
        void SetPlayInputCapture(bool captured);
        [[nodiscard]] std::string_view GetPlayPrompt() const noexcept;
        [[nodiscard]] std::optional<EditorPlayManagedState> GetPlayManagedState() const;
        EditorSceneViewState& SceneView() { return m_Views[m_Document.GetSceneId()]; }
        const EditorSceneViewState& SceneView() const
        {
            static const EditorSceneViewState empty;
            auto it=m_Views.find(m_Document.GetSceneId());
            return it==m_Views.end()?empty:it->second;
        }
        EditorPerformance m_Performance;
        EditorAppearance m_Appearance;
        EditorNavigation m_Navigation;
        ViewportCapture m_CaptureRequest=ViewportCapture::None;
        EditorComparison m_Comparison;
        std::optional<Ant::Guid> m_PreviewAfterSave;
        std::string m_CaptureNotice,m_CaptureError;
        void LoadViewSettings();
        [[nodiscard]] Ant::Status SaveViewSettings();
        [[nodiscard]] std::span<const Ant::Scene::ActorHandle> HiddenActors();
        [[nodiscard]] Ant::Status ToggleIsolation();
        [[nodiscard]] bool ShouldStartWithGrid() const;
        [[nodiscard]] EditorSurfaceIndex& SurfaceIndex() const noexcept {return *m_SurfaceIndex;}
        void SetTransformPreview(std::span<const EditorActorTransform> poses);
        [[nodiscard]] std::uint64_t PreviewGeneration() const noexcept {return m_PreviewGeneration;}
        [[nodiscard]] std::span<const Ant::Render::SceneTransformPreview> GetTransformPreview() const noexcept;
        [[nodiscard]] Ant::Status SelectActors(std::span<const std::string> labelsOrIds);
        [[nodiscard]] bool CanEditSelection() const;
        [[nodiscard]] EditorSequence& Timeline() noexcept {return m_Timeline;}
        [[nodiscard]] const EditorSequence& Timeline() const noexcept {return m_Timeline;}
        EditorLightingPreview& GetLightingPreview() noexcept { return m_LightingPreview; }
        bool ShouldOutlineSelection() const noexcept { return !m_Playing && m_bOutlineSelection; }
        void SetOutlineSelection(bool enabled) noexcept { m_bOutlineSelection=enabled; }
        void SetEditorView(Ant::Render::RenderCamera camera) noexcept { m_EditorView = camera; }
        [[nodiscard]] const Ant::Render::RenderCamera* GetEditorView() const noexcept
        { return (!m_Playing || IsSimulating()) && m_EditorView ? &*m_EditorView : nullptr; }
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
        [[nodiscard]] Ant::Status CreateProject(const std::filesystem::path& projectFile, bool discard = false,
            GameTemplate gameTemplate = GameTemplate::Blank, FirstWorkspace first = FirstWorkspace::Level);
        [[nodiscard]] FirstWorkspace TakeFirstWorkspace() noexcept
        {
            const auto value=m_FirstWorkspace;
            m_FirstWorkspace=FirstWorkspace::Level;
            return value;
        }
        [[nodiscard]] EditorProjectOpenResult RescanProject();
        [[nodiscard]] const EditorImportStats& GetLastImportStats() const noexcept { return m_LastImportStats; }
        // An empty optional clears the named override. A present empty value clears a texture slot.
        [[nodiscard]] Ant::Result<Ant::Asset::AssetReference,std::string> CreateMaterial(
            const std::filesystem::path& path,const Ant::Asset::AssetReference& parent={});
        [[nodiscard]] Ant::Result<std::string, std::string> EditMaterialInstance(
            const Ant::Asset::AssetReference& material, std::string_view name,
            std::optional<std::string_view> value, std::string_view expectedFingerprint = {});
        [[nodiscard]] EditorAssetLoadResult LoadSceneAsset(const EditorAssetEntry& entry, bool discard = false);
        [[nodiscard]] std::string GetGameplaySceneKey() const;
        [[nodiscard]] Ant::Status UseCurrentLevelAtStartup();
        [[nodiscard]] const Ant::Project::ProjectContext& GetProjectContext() const noexcept;
        [[nodiscard]] std::filesystem::path GetGameplayConfigurationPath() const;
        // Panel reads must never run an SDK probe or publish on the frame thread.
        void RequestManagedComponentSchema(bool refresh = false);
        void PollManagedComponentSchema();
        [[nodiscard]] bool IsManagedSchemaPending() const noexcept;
        [[nodiscard]] double ManagedSchemaBuildMs() const noexcept;
        [[nodiscard]] Ant::Status RefreshManagedComponentSchema();
        void EnsureManagedComponentSchema();
        [[nodiscard]] const Ant::Script::ManagedComponentSchema& GetManagedComponentSchema() const noexcept;
        [[nodiscard]] const std::string& GetManagedComponentSchemaDiagnostic() const noexcept;
        [[nodiscard]] std::optional<bool> GetManagedSchemaBuildCacheHit() const noexcept;
        [[nodiscard]] std::optional<Ant::Script::ManagedAuthoredComponent> InspectManagedComponent(
            Ant::Scene::SceneObjectId target) const;
        [[nodiscard]] const Ant::Asset::AssetRegistry& GetAssetRegistry() const noexcept;
        [[nodiscard]] Ant::Asset::AssetRegistry& GetAssetRegistry() noexcept;
        [[nodiscard]] Ant::Asset::AssetManager& GetAssetManager() noexcept;
        [[nodiscard]] const Ant::Asset::AssetManager& GetAssetManager() const noexcept;
        [[nodiscard]] const Ant::Asset::IRenderAssetResolver& GetViewportAssetResolver() const noexcept;
        [[nodiscard]] EditorVirtualPreviewStats GetVirtualPreviewStats() const noexcept;
        // Only a renderer-bound editor should speculate on initial geometry.
        void EnableStartupGeometryReads(bool enabled) noexcept { m_StartupGeometryReads=enabled; }
        // Before interactive rendering, grant the next frame its publication budget.
        void BeginVirtualPreviewFrame(bool texturePipelinesReady) noexcept;
        // For bounded, offscreen rendering only. Interactive tools poll the counters instead.
        [[nodiscard]] Ant::Status WaitForVirtualPreviews(std::chrono::steady_clock::time_point deadline);
        void AdoptWorldAssetAcquisitions(
            std::vector<Ant::Asset::AssetHandle> acquisitions);

    private:
        friend class EditorSceneDocument;
        friend class EditorAssetViewer;
        using MaterialEdit=std::function<Ant::Status(Ant::Serialization::MaterialAssetDocument&)>;
        [[nodiscard]] Ant::Result<std::string,std::string> CommitMaterialEdit(
            const Ant::Asset::AssetReference& material,std::string_view expectedFingerprint,
            const MaterialEdit& edit);
        void ReleaseWorldAssetAcquisitions() noexcept;
        void ReleasePlayAssets() noexcept;
        Ant::Status StartPlayWorld(bool simulate, bool prepared);
        Ant::Status BindPlayScripts();
        Ant::Status SwitchPlayScene();

        Ant::Reflection::TypeRegistry m_TypeRegistry;
        Ant::Scene::ActorTypeCatalog m_ActorTypeCatalog;
        Ant::Scene::World m_World;
        Ant::UniquePtr<Ant::Scene::World> m_PlayWorld;
        Ant::UniquePtr<Ant::Game::GameplaySession> m_PlayGameplay;
        Ant::UniquePtr<Ant::Game::SceneSimulation> m_Simulation;
        std::filesystem::path m_PlayAssembly;
        bool m_PlayBuildCacheHit = false;
        Ant::Asset::AssetAcquisitionLedger m_PlayLedger;
        std::optional<Ant::Asset::AssetId> m_RequestedPlayScene;
        std::optional<Ant::Render::RenderCamera> m_EditorView;
        FirstWorkspace m_FirstWorkspace=FirstWorkspace::Level;
        double m_PlayRemainder = 0;
        std::uint64_t m_SimulationSession=0, m_SimulationStep=0, m_SimulationSource=0;
        Ant::Guid m_SimulatedScene;
        struct PendingPlay
        {
            Ant::Guid scene;
            std::uint64_t worldRevision;
            std::filesystem::path configuration;
        };
        std::optional<PendingPlay> m_PlayRequest;
        bool m_Playing = false;
        Ant::UniquePtr<EditorProjectBrowser> m_ProjectBrowser;
        bool m_PlayPaused = false;
        bool m_PlayStep = false;
        Ant::Asset::AssetImporter m_AssetImporter;
        friend class EditorProjectLoad;
        friend class EditorSceneImports;
        bool m_StartupGeometryReads = false;
        EditorImportStats m_LastImportStats;
        struct Decoder final : Asset::IAssetDecoder
        {
            explicit Decoder(const Asset::AssetImporter& source):importer(source) {}
            const Asset::AssetImporter& importer;
            EditorProjectLoad* progress=nullptr;
            EditorSceneImports* batch = nullptr;
            Asset::AssetImportResult Import(const Asset::AssetData& data,
                std::optional<std::span<const std::byte>> content) const override;
            bool HasImporter(Asset::AssetType type,const std::filesystem::path& file) const override
            {
                return importer.HasImporter(type,file);
            }
        } m_Decoder{m_AssetImporter};
        Ant::Asset::AssetRegistry m_AssetRegistry;
        Ant::UniquePtr<Ant::Asset::AssetManager> m_AssetManager;
        EditorSelection m_Selection;
        std::map<Ant::Guid,EditorSceneViewState> m_Views;
        std::vector<Ant::Scene::ActorHandle> m_HiddenHandles;
        std::vector<Ant::Render::SceneTransformPreview> m_TransformPreview;
        Ant::Guid m_PreviewScene;
        std::uint64_t m_PreviewRevision=0,m_PreviewGeneration=0;
        bool m_bOutlineSelection=true;
        EditorLightingPreview m_LightingPreview;
        EditorSequence m_Timeline;
        Ant::Render::LightingDebugView m_LightingView = Ant::Render::LightingDebugView::Lit;
        EditorAssetBrowserModel m_AssetBrowserModel;
        Ant::SharedPtr<EditorLogBuffer> m_LogBuffer;
        EditorDiagnosticsModel m_DiagnosticsModel;
        Ant::Project::ProjectContext m_ProjectContext;
        Ant::UniquePtr<EditorVirtualPreview> m_VirtualPreview;
        Ant::UniquePtr<EditorSurfaceIndex> m_SurfaceIndex;
        Ant::UniquePtr<EditorAssetViewer> m_AssetViewer;
        Ant::UniquePtr<EditorManagedTypes> m_ManagedTypes;
        std::vector<Ant::Asset::AssetHandle> m_WorldAssetAcquisitions;
        EditorSceneDocument m_Document;
    };
}
