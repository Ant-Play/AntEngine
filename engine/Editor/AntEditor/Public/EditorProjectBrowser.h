#pragma once

#include "DebugUIPanel.h"
#include "EditorGameTemplate.h"
#include "Misc/Result.h"
#include "Templates/UniquePtr.h"

#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Ant::Editor
{
    class EditorContext;
    struct EditorAppearance;
    class EditorThumbnails;
    class EditorProjectLoad;

    // Startup activation happens between frames. In-editor requests go through the unsaved-scene dialog.
    class EditorProjectBrowser final : public Ant::DebugUI::IDebugUIPanel
    {
    public:
        EditorProjectBrowser();
        ~EditorProjectBrowser() override;

        struct Request
        {
            std::filesystem::path m_File;
            bool m_bCreate = false;
            GameTemplate m_Template = GameTemplate::Blank;
            FirstWorkspace m_Workspace = FirstWorkspace::Level;
        };

        std::string_view GetName() const noexcept override { return "Projects"; }
        void Draw(const Ant::DebugUI::DebugUIFrameContext&) override;
        void ConfigureFonts(bool browser = true);
        void PrepareInterface(const EditorAppearance& settings);
        [[nodiscard]] static Status CheckInterfaceFrame();
        EditorThumbnails* Thumbnails() noexcept;
        void DrawPicker(std::optional<bool> create);
        void ShowOpening(EditorProjectLoad* task) noexcept {m_Opening=task;}

        void LoadRecent(std::filesystem::path history);
        [[nodiscard]] Ant::Status BrowseProjects(const std::filesystem::path& directory);
        void Remember(const std::filesystem::path& file);
        [[nodiscard]] bool IsPinned(const std::filesystem::path& file) const;
        [[nodiscard]] Status SetPinned(const std::filesystem::path& file,bool pinned);
        const auto& Recent() const noexcept { return m_Recent; }
        void SetWindow(void* window) noexcept { m_Window = window; }
        void ReportError(std::string error) { m_Error = std::move(error); }
        [[nodiscard]] std::optional<Request> TakeRequest() { return std::exchange(m_Pending, std::nullopt); }
        [[nodiscard]] static std::filesystem::path NewProjectFile(
            const std::filesystem::path& parent, std::string_view name);
        [[nodiscard]] static Ant::Status Activate(EditorContext& context, const Request& request);

    private:
        void Browse(bool folder,bool library=false);
        void DrawBrowser(bool modal);
        void DrawOpening();
        EditorProjectLoad* m_Opening=nullptr;
        void SaveRecent() const;
        void LoadPins();
        struct ProjectRow
        {
            std::size_t index;
            std::string path,name,parent,tail;
            bool pinned;
        };
        std::vector<ProjectRow> m_Rows;
        std::vector<std::filesystem::path> m_Pinned;
        std::string m_PinDigest;
        bool m_OnlyPinned=false,m_RefreshRows=true;
        int m_ProjectSort=0;
        void RebuildRows();
        struct Previews;
        Ant::UniquePtr<Previews> m_Previews;
        std::filesystem::path m_History;
        std::vector<std::filesystem::path> m_Recent;
        std::vector<std::filesystem::path> m_Discovered;
        bool m_bLocalList=false;
        std::array<char, 256> m_Search{};
        GameTemplate m_Template = GameTemplate::ThirdPerson;
        FirstWorkspace m_Workspace = FirstWorkspace::Level;
        bool m_ProjectTiles=true;
        std::filesystem::path m_FolderLibrary;
        void* m_Window = nullptr;
        std::optional<Request> m_Pending;
        std::array<char, 256> m_Name{"MyProject"};
        std::array<char, 4096> m_Folder{};
        std::array<char, 4096> m_File{};
        std::string m_Error;
        bool m_bCreate = true;
    };
}
