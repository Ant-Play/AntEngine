#include "EditorProjectBrowser.h"

#include "EditorContext.h"
#include "EditorSceneDocument.h"

#include <algorithm>
#include <cstring>
#include <memory>
#include <string_view>

#if defined(_WIN32)
#include <imgui.h>
#include <windows.h>
#include <shobjidl.h>
#include <wrl/client.h>
#endif

namespace Ant::Editor
{
    namespace fs = std::filesystem;

    namespace
    {
        fs::path FromUtf8(std::string_view text)
        {
            return fs::path(std::u8string(reinterpret_cast<const char8_t*>(text.data()), text.size()));
        }

        std::string ToUtf8(const fs::path& path)
        {
            const auto text = path.u8string();
            return std::string(text.begin(), text.end());
        }
    }

    fs::path EditorProjectBrowser::NewProjectFile(const fs::path& parent, std::string_view name)
    {
        if (parent.empty() || name.empty() || name.front() == ' ' || name.back() == ' ' || name.back() == '.' ||
            name.find_first_of("<>:\"/\\|?*") != name.npos ||
            std::any_of(name.begin(), name.end(), [](unsigned char c) { return c < 32; }))
            return {};
        const auto folder = FromUtf8(name);
        if (folder.has_parent_path() || folder.has_root_path()) return {};
        return parent / folder / FromUtf8(std::string(name) + ".antproject");
    }

    Ant::Status EditorProjectBrowser::Activate(EditorContext& context, const Request& request)
    {
        if (request.m_File.empty())
            return Ant::Status::Failure("Choose a project file or enter a valid project name and folder.");
        if (request.m_bCreate) return context.CreateProject(request.m_File);
        auto opened = context.OpenProject(request.m_File);
        if (!opened.IsValid()) return Ant::Status::Failure(opened.GetErrorMessage());
        return context.GetDocument().OpenStartup();
    }

#if defined(_WIN32)
    void EditorProjectBrowser::ConfigureFonts()
    {
        if (!ImGui::GetCurrentContext()) return;
        wchar_t root[MAX_PATH]{};
        const auto length = GetWindowsDirectoryW(root, MAX_PATH);
        if (!length || length >= MAX_PATH) return;
        const auto fonts = fs::path(root) / "Fonts";
        auto& io = ImGui::GetIO();
        std::error_code ec;
        const auto ui = fonts / "segoeui.ttf";
        if (!fs::is_regular_file(ui, ec)) return;
        if (auto* regular = io.Fonts->AddFontFromFileTTF(ToUtf8(ui).c_str(), 17.f))
        {
            io.FontDefault = regular;
            const auto cjk = fonts / "msyh.ttc";
            if (fs::is_regular_file(cjk, ec))
            {
                ImFontConfig merge;
                merge.MergeMode = true;
                io.Fonts->AddFontFromFileTTF(ToUtf8(cjk).c_str(), 17.f, &merge);
            }
        }
    }

    void EditorProjectBrowser::Browse(bool folder)
    {
        const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        if (FAILED(init))
        {
            m_Error = "The Windows file dialog is unavailable. Enter the path below.";
            return;
        }
        struct Apartment { ~Apartment() { CoUninitialize(); } } apartment;
        using Microsoft::WRL::ComPtr;
        ComPtr<IFileOpenDialog> picker;
        DWORD options = 0;
        const COMDLG_FILTERSPEC types[] = {{L"AntEngine project", L"*.antproject"}};
        if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&picker))) ||
            FAILED(picker->GetOptions(&options)) ||
            FAILED(picker->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR | FOS_PATHMUSTEXIST |
                                      (folder ? FOS_PICKFOLDERS : FOS_FILEMUSTEXIST))) ||
            (!folder && FAILED(picker->SetFileTypes(1, types))))
        {
            m_Error = "Could not open the Windows file dialog. You can paste the path instead.";
            return;
        }
        picker->SetTitle(folder ? L"Choose a parent folder for the new project" : L"Open an AntEngine project");
        const auto shown = picker->Show(static_cast<HWND>(m_Window));
        if (shown == HRESULT_FROM_WIN32(ERROR_CANCELLED)) return;
        ComPtr<IShellItem> item;
        PWSTR native = nullptr;
        if (FAILED(shown) || FAILED(picker->GetResult(&item)) ||
            FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &native)))
        {
            m_Error = "Choose a local folder or project file.";
            return;
        }
        const std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> path(native, CoTaskMemFree);
        const auto selected = ToUtf8(path.get());
        auto& destination = folder ? m_Folder : m_File;
        if (selected.size() >= destination.size())
        {
            m_Error = "The selected path is too long.";
            return;
        }
        std::memcpy(destination.data(), selected.c_str(), selected.size() + 1);
        m_Error.clear();
        if (!folder) m_Pending = Request{FromUtf8(selected), false};
    }

    void EditorProjectBrowser::Draw(const Ant::DebugUI::DebugUIFrameContext&)
    {
        const auto* viewport = ImGui::GetMainViewport();
        const auto size = viewport->Size;
        const float unit = std::clamp(std::min(size.x / 1000.f, size.y / 650.f), .85f, 1.6f);
        constexpr ImU32 background = IM_COL32(18, 22, 29, 255);
        constexpr ImU32 surface = IM_COL32(32, 39, 50, 255);
        constexpr ImU32 border = IM_COL32(58, 68, 84, 255);
        constexpr ImU32 mint = IM_COL32(87, 222, 187, 255);
        constexpr ImU32 ink = IM_COL32(233, 238, 246, 255);
        constexpr ImU32 muted = IM_COL32(164, 180, 199, 255);
        ImGui::SetNextWindowPos(viewport->Pos);
        ImGui::SetNextWindowSize(size);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, background);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
        ImGui::Begin("AntEditor projects", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
            ImGuiWindowFlags_HorizontalScrollbar |
            ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoBringToFrontOnFocus);
        ImGui::PopStyleVar(3);
        ImGui::PopStyleColor();
        auto* draw = ImGui::GetWindowDrawList();
        const float w = std::clamp((size.x - 36.f) / unit, 370.f, 650.f);
        const float left = std::max(8.f, (size.x - w * unit) * .5f);
        const float top = std::max(12.f, (size.y - 450.f * unit) * .47f);
        const auto pos = [&](float x, float y) {
            return ImVec2(viewport->Pos.x + left + unit * x, viewport->Pos.y + top + unit * y);
        };
        const auto title = [&](float x, float y, const char* text, float font, ImU32 color) {
            draw->AddText(ImGui::GetFont(), font * unit, pos(x, y), color, text);
        };
        // A simple isometric mark and grid keep this screen independent of any project media.
        for (int i = -16; i <= 16; ++i)
        {
            float x = w * .5f + i * 84.f;
            for (float sign : {1.f, -1.f})
                draw->AddLine(pos(x - sign*840, -260), pos(x + sign*840, 700), IM_COL32(31, 37, 47, 255));
        }
        const ImVec2 cap[]{pos(3,15),pos(27,2),pos(51,15),pos(27,28)};
        draw->AddConvexPolyFilled(cap, 4, mint);
        const ImVec2 side[]{pos(3,20),pos(25,32),pos(25,56),pos(3,44)};
        draw->AddConvexPolyFilled(side, 4, IM_COL32(47,159,153,255));
        const ImVec2 face[]{pos(29,32),pos(51,20),pos(51,44),pos(29,56)};
        draw->AddConvexPolyFilled(face, 4, IM_COL32(42,119,135,255));
        title(69, 1, "AntEditor", 32, ink);
        title(71, 38, "AntEngine   /   Projects", 14, muted);
        draw->AddRectFilled(pos(0,85),pos(w,442),surface,12*unit);
        draw->AddRect(pos(0,85),pos(w,442),border,12*unit);
        ImGui::PushFont(nullptr, 17.f * unit);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 5.f * unit);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10.f*unit, 9.f*unit));
        ImGui::PushStyleColor(ImGuiCol_Text, ink);
        ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(18, 24, 32, 255));
        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, IM_COL32(22, 31, 41, 255));
        ImGui::PushStyleColor(ImGuiCol_FrameBgActive, IM_COL32(22, 31, 41, 255));
        ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(55, 69, 87, 255));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, IM_COL32(69, 88, 108, 255));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, IM_COL32(80, 98, 118, 255));
        const auto tab = [&](float x, const char* label, bool create) {
            ImGui::SetCursorScreenPos(pos(x,99));
            ImGui::PushStyleColor(ImGuiCol_Text, m_bCreate==create ? mint : muted);
            ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(0,0,0,0));
            if (ImGui::Button(label,ImVec2(148*unit,40*unit)))
            {
                m_bCreate=create;
                m_Error.clear();
            }
            ImGui::PopStyleColor(2);
        };
        tab(23,"New Project",true);
        tab(176,"Open Project",false);
        draw->AddLine(pos(0,150),pos(w,150),border);
        const float active = m_bCreate ? 23.f : 176.f;
        draw->AddRectFilled(pos(active,148),pos(active+148,151),mint);
        bool enter=false;
        if (m_bCreate)
        {
            title(32,174,"Project name",15,ink);
            ImGui::SetCursorScreenPos(pos(32,197));
            ImGui::SetNextItemWidth((w-64)*unit);
            enter=ImGui::InputText("##name",m_Name.data(),m_Name.size(),
                ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_EnterReturnsTrue);
        }
        else
        {
            title(32,174,"Open a project",21,ink);
            title(32,206,"Browse for an .antproject file or paste its path.",13,muted);
        }
        title(32,252,m_bCreate ? "Parent folder" : "Project file",15,ink);
        auto& location=m_bCreate ? m_Folder : m_File;
        ImGui::SetCursorScreenPos(pos(32,275));
        ImGui::SetNextItemWidth((w-178)*unit);
        enter |= ImGui::InputTextWithHint("##location",m_bCreate ? "Choose where to create the project" : "Path to .antproject",
            location.data(), location.size(), ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::SetCursorScreenPos(pos(w-133,275));
        if (ImGui::Button("Browse...",ImVec2(101*unit,34*unit))) Browse(m_bCreate);

        const auto target = m_bCreate ? NewProjectFile(FromUtf8(m_Folder.data()),m_Name.data()) : FromUtf8(m_File.data());
        ImGui::SetCursorScreenPos(pos(32,324));
        ImGui::PushTextWrapPos(left + (w-32)*unit);
        ImGui::PushStyleColor(ImGuiCol_Text,m_Error.empty() ? muted : IM_COL32(255,162,141,255));
        if (!m_Error.empty())
            ImGui::TextUnformatted(m_Error.c_str());
        else if (m_bCreate && m_Folder[0] && target.empty())
            ImGui::TextUnformatted("Enter a valid project name without path separators.");
        else
            ImGui::TextUnformatted(m_bCreate ? "Creates a new folder with a starter scene and a camera."
                                             : "The project's startup scene will open in the editor.");
        ImGui::PopStyleColor();
        ImGui::PopTextWrapPos();
        ImGui::SetCursorScreenPos(pos(w-203,378));
        ImGui::PushStyleColor(ImGuiCol_Button,mint);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered,IM_COL32(125,236,206,255));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive,IM_COL32(62,195,161,255));
        ImGui::PushStyleColor(ImGuiCol_Text,IM_COL32(12,37,37,255));
        ImGui::BeginDisabled(target.empty() || m_Pending.has_value());
        if ((ImGui::Button(m_bCreate ? "Create project" : "Open project",ImVec2(171*unit,40*unit)) || enter)
            && !target.empty() && !m_Pending)
            m_Pending=Request{target,m_bCreate};
        ImGui::EndDisabled();
        ImGui::PopStyleColor(4);
        ImGui::PopStyleColor(7);
        ImGui::PopStyleVar(2);
        ImGui::PopFont();
        ImGui::End();
    }
#else
    void EditorProjectBrowser::ConfigureFonts() {}
    void EditorProjectBrowser::Draw(const Ant::DebugUI::DebugUIFrameContext&) {}
#endif
}
