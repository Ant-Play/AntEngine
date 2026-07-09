#include "EditorImGuiPanels.h"

#include "DebugUIPanel.h"
#include "EditorContext.h"
#include "EditorDiagnosticsModel.h"
#include "Misc/DiagnosticsReport.h"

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
        std::string_view ToReportKindText(Ant::Core::DiagnosticsReportKind kind) noexcept
        {
            switch (kind)
            {
            case Ant::Core::DiagnosticsReportKind::Ensure:
                return "Ensure";
            case Ant::Core::DiagnosticsReportKind::Fatal:
                return "Fatal";
            }

            return "Unknown";
        }

        class DiagnosticsReportPanel final : public Ant::DebugUI::IDebugUIPanel
        {
        public:
            explicit DiagnosticsReportPanel(EditorContext& context)
                : m_Context(context)
            {
            }

            std::string_view GetName() const noexcept override
            {
                return "Diagnostics Reports";
            }

            void Draw(const Ant::DebugUI::DebugUIFrameContext& context) override
            {
                (void)context;
#if defined(_WIN32)
                if (ImGui::Begin("Diagnostics Reports"))
                {
                    std::vector<Ant::Core::DiagnosticsReport> reports =
                        m_Context.GetDiagnosticsModel().GetReports();
                    if (m_SelectedIndex >= reports.size())
                    {
                        m_SelectedIndex = reports.empty() ? 0 : reports.size() - 1;
                    }

                    if (ImGui::Button("Clear"))
                    {
                        m_Context.GetDiagnosticsModel().Clear();
                        reports.clear();
                        m_SelectedIndex = 0;
                    }

                    ImGui::SameLine();
                    ImGui::TextDisabled(
                        "%zu reports | cap %zu | dropped %zu",
                        reports.size(),
                        m_Context.GetDiagnosticsModel().GetCapacity(),
                        m_Context.GetDiagnosticsModel().GetDroppedReportCount());

                    if (ImGui::BeginChild("DiagnosticsReportList", ImVec2(240.0f, 0.0f), true))
                    {
                        for (std::size_t index = 0; index < reports.size(); ++index)
                        {
                            const Ant::Core::DiagnosticsReport& report = reports[index];
                            const std::string label =
                                std::string(ToReportKindText(report.m_Kind)) +
                                " | " +
                                report.m_Expression +
                                "##Report" +
                                std::to_string(index);
                            if (ImGui::Selectable(label.c_str(), index == m_SelectedIndex))
                            {
                                m_SelectedIndex = index;
                            }
                        }
                    }
                    ImGui::EndChild();

                    ImGui::SameLine();
                    if (ImGui::BeginChild("DiagnosticsReportDetails", ImVec2(0.0f, 0.0f), true))
                    {
                        if (!reports.empty() && m_SelectedIndex < reports.size())
                        {
                            const std::string formattedReport =
                                Ant::Core::FormatDiagnosticsReport(reports[m_SelectedIndex]);
                            ImGui::TextWrapped("%s", formattedReport.c_str());
                        }
                    }
                    ImGui::EndChild();
                }
                ImGui::End();
#endif
            }

        private:
            EditorContext& m_Context;
            std::size_t m_SelectedIndex = 0;
        };
    }

    Ant::UniquePtr<Ant::DebugUI::IDebugUIPanel> CreateDiagnosticsReportPanel(EditorContext& context)
    {
        return Ant::MakeUnique<DiagnosticsReportPanel>(context);
    }
}
