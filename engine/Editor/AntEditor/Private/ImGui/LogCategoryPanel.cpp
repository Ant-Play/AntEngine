#include "EditorImGuiPanels.h"

#include "DebugUIPanel.h"
#include "EditorContext.h"
#include "Logging/LogRegistry.h"
#include "Logging/LogVerbosity.h"

#include <array>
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
        constexpr std::array<Ant::Core::LogVerbosity, 7> LogVerbosityValues = {
            Ant::Core::LogVerbosity::Fatal,
            Ant::Core::LogVerbosity::Error,
            Ant::Core::LogVerbosity::Warning,
            Ant::Core::LogVerbosity::Display,
            Ant::Core::LogVerbosity::Log,
            Ant::Core::LogVerbosity::Verbose,
            Ant::Core::LogVerbosity::VeryVerbose,
        };

        class LogCategoryPanel final : public Ant::DebugUI::IDebugUIPanel
        {
        public:
            explicit LogCategoryPanel(EditorContext& context)
                : m_Context(context)
            {
            }

            std::string_view GetName() const noexcept override
            {
                return "Log Categories";
            }

            void Draw(const Ant::DebugUI::DebugUIFrameContext& context) override
            {
                (void)context;
                (void)m_Context;
#if defined(_WIN32)
                if (ImGui::Begin("Log Categories"))
                {
                    Ant::Core::LogRegistry& registry = Ant::Core::LogRegistry::Get();
                    const std::vector<Ant::Core::LogCategorySnapshot> snapshots =
                        registry.GetCategorySnapshots();

                    if (ImGui::Button("Reset All"))
                    {
                        registry.ResetAllCategoryVerbosity();
                    }

                    if (ImGui::BeginTable(
                            "LogCategoryTable",
                            6,
                            ImGuiTableFlags_RowBg |
                                ImGuiTableFlags_BordersInnerV |
                                ImGuiTableFlags_Resizable |
                                ImGuiTableFlags_NoSavedSettings |
                                ImGuiTableFlags_SizingStretchSame))
                    {
                        ImGui::TableSetupColumn("Category", ImGuiTableColumnFlags_WidthStretch, 1.0f);
                        ImGui::TableSetupColumn("Current", ImGuiTableColumnFlags_WidthFixed, 96.0f);
                        ImGui::TableSetupColumn("Default", ImGuiTableColumnFlags_WidthFixed, 96.0f);
                        ImGui::TableSetupColumn("Compiled", ImGuiTableColumnFlags_WidthFixed, 96.0f);
                        ImGui::TableSetupColumn("Override", ImGuiTableColumnFlags_WidthFixed, 112.0f);
                        ImGui::TableSetupColumn("Break", ImGuiTableColumnFlags_WidthFixed, 56.0f);
                        ImGui::TableHeadersRow();

                        for (const Ant::Core::LogCategorySnapshot& snapshot : snapshots)
                        {
                            DrawCategoryRow(registry, snapshot);
                        }

                        ImGui::EndTable();
                    }
                }
                ImGui::End();
#endif
            }

        private:
#if defined(_WIN32)
            static void DrawCategoryRow(
                Ant::Core::LogRegistry& registry,
                const Ant::Core::LogCategorySnapshot& snapshot)
            {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextUnformatted(snapshot.m_Name.c_str());

                ImGui::TableSetColumnIndex(1);
                const std::string comboId = "##Verbosity" + snapshot.m_Name;
                if (ImGui::BeginCombo(
                        comboId.c_str(),
                        Ant::Core::ToString(snapshot.m_CurrentVerbosity).data()))
                {
                    for (Ant::Core::LogVerbosity verbosity : LogVerbosityValues)
                    {
                        const std::string_view label = Ant::Core::ToString(verbosity);
                        const bool bSelected = verbosity == snapshot.m_CurrentVerbosity;
                        if (ImGui::Selectable(label.data(), bSelected))
                        {
                            const bool bApplied =
                                registry.SetCategoryVerbosity(snapshot.m_Name, verbosity);
                            (void)bApplied;
                        }
                    }
                    ImGui::EndCombo();
                }

                ImGui::TableSetColumnIndex(2);
                ImGui::TextUnformatted(Ant::Core::ToString(snapshot.m_DefaultVerbosity).data());

                ImGui::TableSetColumnIndex(3);
                ImGui::TextUnformatted(Ant::Core::ToString(snapshot.m_CompileTimeVerbosity).data());

                ImGui::TableSetColumnIndex(4);
                ImGui::TextUnformatted(snapshot.m_bHasRuntimeOverride ? "runtime" : "default");
                ImGui::SameLine();
                const std::string resetId = "Reset##" + snapshot.m_Name;
                if (ImGui::SmallButton(resetId.c_str()))
                {
                    const bool bReset = registry.ResetCategoryVerbosity(snapshot.m_Name);
                    (void)bReset;
                }

                ImGui::TableSetColumnIndex(5);
                bool bBreakOnLog = snapshot.m_bBreakOnLog;
                const std::string breakId = "##Break" + snapshot.m_Name;
                if (ImGui::Checkbox(breakId.c_str(), &bBreakOnLog))
                {
                    const bool bApplied = registry.SetBreakOnLog(snapshot.m_Name, bBreakOnLog);
                    (void)bApplied;
                }
            }
#endif

            EditorContext& m_Context;
        };
    }

    Ant::UniquePtr<Ant::DebugUI::IDebugUIPanel> CreateLogCategoryPanel(EditorContext& context)
    {
        return Ant::MakeUnique<LogCategoryPanel>(context);
    }
}
