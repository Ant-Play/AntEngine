#pragma once

#include "AssetPath.h"
#include "Misc/Guid.h"
#include "Templates/UniquePtr.h"
#include "Templates/SharedPtr.h"

namespace Ant::Render { struct SceneLightPreview; }

#include <filesystem>
#include <optional>
#include <string>

namespace Ant::DebugUI
{
    class DebugUISystem;
}

namespace Ant::Editor
{
    class EditorContext;

    enum class EditorScenePlayAction { PlaySaved, SaveAndPlay, PackageCurrent, PackageDefault };
    enum class EditorScenePlayPhase { Idle, Queued, Cooking, Running, Completed, Failed, Canceled };

    struct EditorScenePlayRequest final
    {
        std::filesystem::path m_ProjectFile;
        Ant::Asset::AssetPath m_Scene;
        Ant::Guid m_TaskId;
        bool m_PackageOnly=false;
    };

    struct EditorScenePlayStatus final
    {
        EditorScenePlayPhase m_Phase = EditorScenePlayPhase::Idle;
        std::string m_Message;
        Ant::Guid m_TaskId;
        bool m_PackageOnly=false;
        std::filesystem::path m_Output;
        int m_AssetCount=0,m_CacheHits=0;
        double m_Duration=0;
        std::string m_Entry;
    };

    enum class EditorLayout { Level, Build, Placement, Content };
    enum class EditorProjection { Perspective, Top, Bottom, Front, Back, Left, Right };

    struct EditorWorkspaceStart
    {
        std::optional<EditorLayout> m_Layout;
        bool m_Immersive = false;
        bool m_QuadView = false,m_Section=false;
        bool m_ContentDrawer = false;
        bool m_LightingPanel = false,m_PackagePanel=false,m_ShowLights=false;
        std::optional<int> m_Preferences;
        std::optional<unsigned> m_PilotFormat;
        bool m_FrameSelection = false;
        bool m_MotionPath = false;
        std::optional<EditorProjection> m_Projection;
        std::optional<bool> m_Grid;
        std::string m_References;
        std::string m_ContentFilter,m_PaintAsset,m_ActorFilter,m_QuickQuery,m_StampTool;
    };

    class EditorPanelRegistry final
    {
    public:
        explicit EditorPanelRegistry(EditorContext& context, EditorWorkspaceStart start={});
        ~EditorPanelRegistry();

        EditorPanelRegistry(const EditorPanelRegistry&) = delete;
        EditorPanelRegistry& operator=(const EditorPanelRegistry&) = delete;
        EditorPanelRegistry(EditorPanelRegistry&&) = delete;
        EditorPanelRegistry& operator=(EditorPanelRegistry&&) = delete;

        void Register(Ant::DebugUI::DebugUISystem& debugUI);
        void Unregister(Ant::DebugUI::DebugUISystem& debugUI);
        [[nodiscard]] bool IsRegistered() const noexcept;
        [[nodiscard]] Ant::SharedPtr<const Render::SceneLightPreview> LightPreview();
        [[nodiscard]] bool SoloSelectedLight();
        [[nodiscard]] bool BeginClosePrompt();
        [[nodiscard]] std::optional<bool> TakeCloseDecision() noexcept;
        [[nodiscard]] bool RequestScenePlay(EditorScenePlayAction action);
        [[nodiscard]] std::optional<EditorScenePlayRequest> TakeScenePlayRequest() noexcept;
        [[nodiscard]] bool TakeScenePlayCancel() noexcept;
        [[nodiscard]] const EditorScenePlayStatus& GetScenePlayStatus() const noexcept;
        void SetScenePlayStatus(EditorScenePlayStatus status);

    private:
        class Impl;
        Ant::UniquePtr<Impl> m_Impl;
    };
}
