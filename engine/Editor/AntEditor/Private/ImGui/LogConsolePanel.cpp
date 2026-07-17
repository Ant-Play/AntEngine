#include "EditorImGuiPanels.h"

#include "DebugUIPanel.h"
#include "EditorContext.h"
#include "EditorImGuiTrace.h"
#include "EditorLogBuffer.h"
#include "Logging/LogVerbosity.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#if defined(_WIN32)
#include <imgui.h>
#endif

namespace Ant::Editor
{
    namespace
    {
#if defined(_WIN32)
        ImVec4 GetLogVerbosityColor(Ant::Core::LogVerbosity verbosity) noexcept
        {
            switch (verbosity)
            {
            case Ant::Core::LogVerbosity::Fatal:
            case Ant::Core::LogVerbosity::Error:
                return ImVec4(1.0f, 0.25f, 0.25f, 1.0f);
            case Ant::Core::LogVerbosity::Warning:
                return ImVec4(1.0f, 0.85f, 0.25f, 1.0f);
            case Ant::Core::LogVerbosity::Verbose:
            case Ant::Core::LogVerbosity::VeryVerbose:
                return ImVec4(0.65f, 0.65f, 0.65f, 1.0f);
            case Ant::Core::LogVerbosity::Display:
            case Ant::Core::LogVerbosity::Log:
            default:
                return ImGui::GetStyleColorVec4(ImGuiCol_Text);
            }
        }
#endif

        class LogConsolePanel final : public Ant::DebugUI::IDebugUIPanel
        {
        public:
            explicit LogConsolePanel(EditorContext& context)
                : m_Context(context)
            {
            }

            std::string_view GetName() const noexcept override
            {
                return "Log Console";
            }

            void Draw(const Ant::DebugUI::DebugUIFrameContext& context) override
            {
                (void)context;
#if defined(_WIN32)
                if (ImGui::Begin("Log Console"))
                {
                    EditorLogFilter filter = MakeFilter();
                    UpdateFilterRevision(filter);
                    Ant::SharedPtr<const EditorLogSnapshot> snapshot =
                        m_Context.GetLogBuffer().BuildSnapshot(filter, m_FilterRevision);
                    const std::vector<std::string>& categories = snapshot->m_Categories;
                    PruneDisabledCategories(categories);

                    ImGui::SetNextItemWidth(std::max(
                        180.0f,
                        std::min(460.0f, ImGui::GetContentRegionAvail().x * 0.38f)));
                    ImGui::InputText("##LogSearch", m_TextFilter.data(), m_TextFilter.size());
                    ImGuiTrace::TraceLastItem("Log Console", "SearchInput", "Search");
                    ImGui::SameLine();
                    ImGui::SetNextItemWidth(std::max(
                        140.0f,
                        std::min(320.0f, ImGui::GetContentRegionAvail().x * 0.24f)));
                    ImGui::InputText("##LogFieldSearch", m_FieldFilter.data(), m_FieldFilter.size());
                    ImGuiTrace::TraceLastItem("Log Console", "FieldSearchInput", "Fields");
                    ImGui::SameLine();
                    if (ImGui::Button(MakeCategoryButtonLabel(categories).c_str()))
                    {
                        ImGui::OpenPopup("LogCategoryFilter");
                    }
                    DrawCategoryPopup(categories);
                    ImGui::SameLine();
                    if (ImGui::Button("Clear"))
                    {
                        m_Context.GetLogBuffer().Clear();
                        m_DisabledCategories.clear();
                    }

                    ImGui::Checkbox("Errors", &m_bShowErrors);
                    ImGui::SameLine();
                    ImGui::Checkbox("Warnings", &m_bShowWarnings);
                    ImGui::SameLine();
                    ImGui::Checkbox("Logs", &m_bShowMessages);
                    ImGui::SameLine();
                    ImGui::Checkbox("Verbose", &m_bShowVerbose);
                    ImGui::SameLine();

                    filter = MakeFilter();
                    UpdateFilterRevision(filter);
                    snapshot = m_Context.GetLogBuffer().BuildSnapshot(filter, m_FilterRevision);
                    const std::vector<Ant::SharedPtr<const EditorLogRecord>>& records =
                        snapshot->m_VisibleRecords;
                    ImGui::TextDisabled(
                        "%zu / %zu shown | cap %zu | dropped %zu",
                        records.size(),
                        m_Context.GetLogBuffer().GetRecordCount(),
                        m_Context.GetLogBuffer().GetCapacity(),
                        m_Context.GetLogBuffer().GetDroppedRecordCount());

                    if (ImGui::BeginChild("LogRecords"))
                    {
                        if (ImGui::BeginTable("LogRecordsTable", 4,
                                ImGuiTableFlags_RowBg |
                                    ImGuiTableFlags_BordersInnerV |
                                    ImGuiTableFlags_Resizable |
                                    ImGuiTableFlags_NoSavedSettings |
                                    ImGuiTableFlags_SizingStretchSame))
                        {
                            ImGui::TableSetupColumn(
                                "Level",
                                ImGuiTableColumnFlags_WidthFixed,
                                88.0f);
                            ImGui::TableSetupColumn(
                                "Category",
                                ImGuiTableColumnFlags_WidthFixed,
                                180.0f);
                            ImGui::TableSetupColumn(
                                "Context",
                                ImGuiTableColumnFlags_WidthFixed,
                                220.0f);
                            ImGui::TableSetupColumn(
                                "Message",
                                ImGuiTableColumnFlags_WidthStretch,
                                1.0f);
                            ImGui::TableHeadersRow();

                            ImGuiListClipper clipper;
                            clipper.Begin(static_cast<int>(records.size()));
                            while (clipper.Step())
                            {
                                for (int index = clipper.DisplayStart; index < clipper.DisplayEnd; ++index)
                                {
                                    DrawRecordRow(*records[static_cast<std::size_t>(index)]);
                                }
                            }
                            ImGui::EndTable();
                        }
                    }
                    ImGui::EndChild();
                }
                ImGui::End();
#endif
            }

        private:
            [[nodiscard]] EditorLogFilter MakeFilter() const
            {
                EditorLogFilter filter;
                filter.m_TextSubstring = m_TextFilter.data();
                filter.m_FieldSubstring = m_FieldFilter.data();
                filter.m_DisabledCategories = m_DisabledCategories;
                filter.m_bShowErrors = m_bShowErrors;
                filter.m_bShowWarnings = m_bShowWarnings;
                filter.m_bShowMessages = m_bShowMessages;
                filter.m_bShowVerbose = m_bShowVerbose;
                return filter;
            }

            void UpdateFilterRevision(const EditorLogFilter& filter)
            {
                if (filter == m_LastFilter)
                {
                    return;
                }

                m_LastFilter = filter;
                ++m_FilterRevision;
                if (m_FilterRevision == 0)
                {
                    ++m_FilterRevision;
                }
            }

            [[nodiscard]] bool IsCategoryDisabled(const std::string& category) const
            {
                return std::find(
                    m_DisabledCategories.begin(),
                    m_DisabledCategories.end(),
                    category) != m_DisabledCategories.end();
            }

            void SetCategoryEnabled(const std::string& category, bool bEnabled)
            {
                if (bEnabled)
                {
                    m_DisabledCategories.erase(
                        std::remove(
                            m_DisabledCategories.begin(),
                            m_DisabledCategories.end(),
                            category),
                        m_DisabledCategories.end());
                    return;
                }

                if (!IsCategoryDisabled(category))
                {
                    m_DisabledCategories.push_back(category);
                }
            }

            void PruneDisabledCategories(const std::vector<std::string>& categories)
            {
                m_DisabledCategories.erase(
                    std::remove_if(
                        m_DisabledCategories.begin(),
                        m_DisabledCategories.end(),
                        [&categories](const std::string& disabledCategory)
                        {
                            return std::find(
                                categories.begin(),
                                categories.end(),
                                disabledCategory) == categories.end();
                        }),
                    m_DisabledCategories.end());
            }

            [[nodiscard]] std::string MakeCategoryButtonLabel(
                const std::vector<std::string>& categories) const
            {
                if (categories.empty() || m_DisabledCategories.empty())
                {
                    return "Categories: All";
                }

                const std::size_t enabledCount =
                    categories.size() -
                    std::min(m_DisabledCategories.size(), categories.size());
                if (enabledCount == 0)
                {
                    return "Categories: None";
                }

                return "Categories: " + std::to_string(enabledCount) + "/" +
                    std::to_string(categories.size());
            }

#if defined(_WIN32)
            void DrawCategoryPopup(const std::vector<std::string>& categories)
            {
                if (!ImGui::BeginPopup("LogCategoryFilter"))
                {
                    return;
                }

                if (ImGui::Button("All"))
                {
                    m_DisabledCategories.clear();
                }
                ImGui::SameLine();
                if (ImGui::Button("None"))
                {
                    m_DisabledCategories = categories;
                }

                ImGui::Separator();
                for (const std::string& category : categories)
                {
                    bool bEnabled = !IsCategoryDisabled(category);
                    if (ImGui::Checkbox(category.c_str(), &bEnabled))
                    {
                        SetCategoryEnabled(category, bEnabled);
                    }
                }

                ImGui::EndPopup();
            }

            void DrawRecordRow(const EditorLogRecord& record) const
            {
                const std::string_view verbosity = Ant::Core::ToString(record.m_Verbosity);
                const ImVec4 color = GetLogVerbosityColor(record.m_Verbosity);

                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextColored(
                    color,
                    "%.*s",
                    static_cast<int>(verbosity.size()),
                    verbosity.data());

                ImGui::TableSetColumnIndex(1);
                ImGui::TextColored(color, "%s", record.m_Category.c_str());

                ImGui::TableSetColumnIndex(2);
                ImGui::TextDisabled("#%llu %s",
                    static_cast<unsigned long long>(record.m_Sequence),
                    record.m_ThreadIdText.c_str());
                if (!record.m_File.empty() || !record.m_Function.empty())
                {
                    ImGui::TextDisabled(
                        "%s:%d %s",
                        record.m_File.c_str(),
                        record.m_Line,
                        record.m_Function.c_str());
                }

                ImGui::TableSetColumnIndex(3);
                ImGui::PushStyleColor(ImGuiCol_Text, color);
                ImGui::TextWrapped("%s", record.m_Message.c_str());
                ImGui::PopStyleColor();
                for (const Ant::Core::LogField& field : record.m_Fields)
                {
                    ImGui::TextDisabled("%s=%s", field.m_Name.c_str(), field.m_Value.c_str());
                }
            }
#endif

            EditorContext& m_Context;
            std::array<char, 128> m_TextFilter{};
            std::array<char, 128> m_FieldFilter{};
            std::vector<std::string> m_DisabledCategories;
            EditorLogFilter m_LastFilter;
            std::uint64_t m_FilterRevision = 0;
            bool m_bShowErrors = true;
            bool m_bShowWarnings = true;
            bool m_bShowMessages = true;
            bool m_bShowVerbose = true;
        };
    }

    Ant::UniquePtr<Ant::DebugUI::IDebugUIPanel> CreateLogConsolePanel(EditorContext& context)
    {
        return Ant::MakeUnique<LogConsolePanel>(context);
    }
}
