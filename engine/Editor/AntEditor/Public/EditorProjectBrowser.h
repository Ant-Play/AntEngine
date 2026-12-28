#pragma once

#include "DebugUIPanel.h"
#include "Misc/Result.h"

#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>

namespace Ant::Editor
{
    class EditorContext;

    // A request is consumed between frames, never while ImGui is traversing its panels.
    class EditorProjectBrowser final : public Ant::DebugUI::IDebugUIPanel
    {
    public:
        struct Request
        {
            std::filesystem::path m_File;
            bool m_bCreate = false;
        };

        std::string_view GetName() const noexcept override { return "Projects"; }
        void Draw(const Ant::DebugUI::DebugUIFrameContext&) override;
        void ConfigureFonts();
        void SetWindow(void* window) noexcept { m_Window = window; }
        void ReportError(std::string error) { m_Error = std::move(error); }
        [[nodiscard]] std::optional<Request> TakeRequest() { return std::exchange(m_Pending, std::nullopt); }
        [[nodiscard]] static std::filesystem::path NewProjectFile(
            const std::filesystem::path& parent, std::string_view name);
        [[nodiscard]] static Ant::Status Activate(EditorContext& context, const Request& request);

    private:
        void Browse(bool folder);
        void* m_Window = nullptr;
        std::optional<Request> m_Pending;
        std::array<char, 256> m_Name{"MyProject"};
        std::array<char, 4096> m_Folder{};
        std::array<char, 4096> m_File{};
        std::string m_Error;
        bool m_bCreate = true;
    };
}
