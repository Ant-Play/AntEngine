#include "EditorImGuiPanels.h"

#include "DebugUIPanel.h"
#include "EditorContext.h"
#include "EditorImGuiTrace.h"
#include "EditorLogBuffer.h"
#include "Logging/LogVerbosity.h"

#include <array>
#include <memory>
#include <string_view>
#include <vector>

#if defined(_WIN32)
#include <imgui.h>
#endif

namespace Ant::Editor
{
    namespace
    {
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
                    ImGui::InputText("Category", m_CategoryFilter.data(), m_CategoryFilter.size());
                    ImGuiTrace::TraceLastItem("Log Console", "CategoryInput", "Category");
                    ImGui::InputText("Text", m_TextFilter.data(), m_TextFilter.size());
                    ImGuiTrace::TraceLastItem("Log Console", "TextInput", "Text");
                    ImGui::SameLine();
                    if (ImGui::Button("Clear"))
                    {
                        m_Context.GetLogBuffer().Clear();
                    }

                    EditorLogFilter filter;
                    filter.m_CategorySubstring = m_CategoryFilter.data();
                    filter.m_TextSubstring = m_TextFilter.data();
                    filter.m_MaxVerbosity = Ant::Core::LogVerbosity::VeryVerbose;

                    const std::vector<EditorLogRecord> records =
                        m_Context.GetLogBuffer().GetFilteredRecords(filter);
                    if (ImGui::BeginChild("LogRecords"))
                    {
                        for (const EditorLogRecord& record : records)
                        {
                            const std::string_view verbosity = Ant::Core::ToString(record.m_Verbosity);
                            ImGui::Text("[%.*s] %s: %s",
                                static_cast<int>(verbosity.size()),
                                verbosity.data(),
                                record.m_Category.c_str(),
                                record.m_Message.c_str());
                        }
                    }
                    ImGui::EndChild();
                }
                ImGui::End();
#endif
            }

        private:
            EditorContext& m_Context;
            std::array<char, 64> m_CategoryFilter{};
            std::array<char, 128> m_TextFilter{};
        };
    }

    std::unique_ptr<Ant::DebugUI::IDebugUIPanel> CreateLogConsolePanel(EditorContext& context)
    {
        return std::make_unique<LogConsolePanel>(context);
    }
}
