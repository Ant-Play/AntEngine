#include "EditorImGuiPanels.h"

#include "DebugUIPanel.h"
#include "EditorContext.h"
#include "EditorDiagnosticsModel.h"
#include "Misc/DiagnosticsReport.h"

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
        class EnsurePanel final : public Ant::DebugUI::IDebugUIPanel
        {
        public:
            explicit EnsurePanel(EditorContext& context)
                : m_Context(context)
            {
            }

            std::string_view GetName() const noexcept override
            {
                return "Ensures";
            }

            void Draw(const Ant::DebugUI::DebugUIFrameContext& context) override
            {
                (void)context;
#if defined(_WIN32)
                if (ImGui::Begin("Ensures"))
                {
                    std::vector<Ant::Core::DiagnosticsReport> ensureReports =
                        m_Context.GetDiagnosticsModel().GetReports(
                            Ant::Core::DiagnosticsReportKind::Ensure);
                    std::vector<EditorEnsureSummary> summaries =
                        m_Context.GetDiagnosticsModel().GetEnsureSummaries();

                    if (ImGui::Button("Clear"))
                    {
                        m_Context.GetDiagnosticsModel().Clear();
                        ensureReports.clear();
                        summaries.clear();
                    }

                    ImGui::SameLine();
                    ImGui::TextDisabled(
                        "%zu reports | %zu callsites | dropped %zu",
                        ensureReports.size(),
                        summaries.size(),
                        m_Context.GetDiagnosticsModel().GetDroppedReportCount());

                    if (ImGui::BeginTable(
                            "EnsureSummaryTable",
                            4,
                            ImGuiTableFlags_RowBg |
                                ImGuiTableFlags_BordersInnerV |
                                ImGuiTableFlags_Resizable |
                                ImGuiTableFlags_NoSavedSettings |
                                ImGuiTableFlags_SizingStretchSame))
                    {
                        ImGui::TableSetupColumn("Hits", ImGuiTableColumnFlags_WidthFixed, 64.0f);
                        ImGui::TableSetupColumn("Expression", ImGuiTableColumnFlags_WidthFixed, 260.0f);
                        ImGui::TableSetupColumn("Source", ImGuiTableColumnFlags_WidthFixed, 260.0f);
                        ImGui::TableSetupColumn("Message", ImGuiTableColumnFlags_WidthStretch, 1.0f);
                        ImGui::TableHeadersRow();

                        for (const EditorEnsureSummary& summary : summaries)
                        {
                            ImGui::TableNextRow();
                            ImGui::TableSetColumnIndex(0);
                            ImGui::Text("%zu", summary.m_HitCount);

                            ImGui::TableSetColumnIndex(1);
                            ImGui::TextWrapped("%s", summary.m_Expression.c_str());

                            ImGui::TableSetColumnIndex(2);
                            const std::string source =
                                summary.m_File + ":" + std::to_string(summary.m_Line);
                            ImGui::TextWrapped("%s", source.c_str());

                            ImGui::TableSetColumnIndex(3);
                            ImGui::TextWrapped("%s", summary.m_Message.c_str());
                        }

                        ImGui::EndTable();
                    }
                }
                ImGui::End();
#endif
            }

        private:
            EditorContext& m_Context;
        };
    }

    Ant::UniquePtr<Ant::DebugUI::IDebugUIPanel> CreateEnsurePanel(EditorContext& context)
    {
        return Ant::MakeUnique<EnsurePanel>(context);
    }
}
