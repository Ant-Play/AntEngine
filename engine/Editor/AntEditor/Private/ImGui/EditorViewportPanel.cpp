#include "EditorImGuiPanels.h"

#include "DebugUIPanel.h"
#include "EditorContext.h"
#include "EditorImGuiTrace.h"
#include "SceneRenderer.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <memory>
#include <sstream>
#include <string_view>

#if defined(_WIN32)
#include <imgui.h>
#endif

namespace Ant::Editor
{
    namespace
    {
        void DrawOverlayLine(
            ImDrawList& drawList,
            ImVec2& textPosition,
            const char* text)
        {
            drawList.AddText(
                textPosition,
                ImGui::GetColorU32(ImGuiCol_Text),
                text);
            textPosition.y += ImGui::GetTextLineHeightWithSpacing();
        }

        template <typename... Args>
        void DrawOverlayLineF(
            ImDrawList& drawList,
            ImVec2& textPosition,
            const char* format,
            Args... args)
        {
            std::array<char, 160> buffer{};
            std::snprintf(buffer.data(), buffer.size(), format, args...);
            DrawOverlayLine(drawList, textPosition, buffer.data());
        }

        std::uint32_t ToViewportImageDimension(float value) noexcept
        {
            const float clampedValue = value < 1.0f ? 1.0f : value;
            return static_cast<std::uint32_t>(std::lround(clampedValue));
        }

        bool IsViewportImageReadyForPanelSize(
            const Ant::DebugUI::DebugUIViewportImage& image,
            const ImVec2& viewportSize)
        {
            return image.m_TextureView != nullptr &&
                image.m_Width == static_cast<float>(ToViewportImageDimension(viewportSize.x)) &&
                image.m_Height == static_cast<float>(ToViewportImageDimension(viewportSize.y));
        }

        void TraceViewportPanel(
            const Ant::DebugUI::DebugUIViewportImage& image,
            const ImVec2& viewportMin,
            const ImVec2& viewportSize,
            bool bImageReady,
            bool bSubmittedViewportItem,
            const ImVec2& itemRectMin,
            const ImVec2& itemRectMax)
        {
            if (!ImGuiTrace::IsEnabled())
            {
                return;
            }

            const ImVec2 windowPos = ImGui::GetWindowPos();
            const ImVec2 windowSize = ImGui::GetWindowSize();
            const ImGuiIO& io = ImGui::GetIO();

            std::ostringstream stream;
            stream << "[DebugUI][ViewportPanel]"
                   << " Frame=" << ImGui::GetFrameCount()
                   << " WindowPos=(" << windowPos.x << ',' << windowPos.y << ')'
                   << " WindowSize=(" << windowSize.x << ',' << windowSize.y << ')'
                   << " CursorScreenPos=(" << viewportMin.x << ',' << viewportMin.y << ')'
                   << " ContentRegionAvail=(" << viewportSize.x << ',' << viewportSize.y << ')'
                   << " ImageReady=" << bImageReady
                   << " SubmittedItem=" << bSubmittedViewportItem
                   << " TextureView=" << static_cast<const void*>(image.m_TextureView)
                   << " TextureSize=(" << image.m_Width << ',' << image.m_Height << ')'
                   << " ItemRect=(" << itemRectMin.x << ',' << itemRectMin.y
                   << ")-(" << itemRectMax.x << ',' << itemRectMax.y << ')'
                   << " Mouse=(" << io.MousePos.x << ',' << io.MousePos.y << ')'
                   << " WantCaptureMouse=" << io.WantCaptureMouse;
            ImGuiTrace::AppendLine(stream.str());
        }

        class EditorViewportPanel final : public Ant::DebugUI::IDebugUIPanel
        {
        public:
            explicit EditorViewportPanel(EditorContext& context)
                : m_Context(context)
            {
            }

            std::string_view GetName() const noexcept override
            {
                return "Viewport";
            }

            void Draw(const Ant::DebugUI::DebugUIFrameContext& context) override
            {
#if defined(_WIN32)
                if (context.m_RenderViewport != nullptr)
                {
                    *context.m_RenderViewport = {};
                }

                constexpr ImGuiWindowFlags viewportFlags =
                    ImGuiWindowFlags_NoScrollbar |
                    ImGuiWindowFlags_NoScrollWithMouse;

                const bool isViewportVisible = ImGui::Begin("Viewport", nullptr, viewportFlags);
                if (isViewportVisible)
                {
                    const ImVec2 viewportMin = ImGui::GetCursorScreenPos();
                    const ImVec2 viewportSize = ImGui::GetContentRegionAvail();
                    ImVec2 itemRectMin = viewportMin;
                    ImVec2 itemRectMax = viewportMin;
                    bool bSubmittedViewportItem = false;
                    const bool bImageReady = IsViewportImageReadyForPanelSize(
                        context.m_RenderViewportImage,
                        viewportSize);
                    if (context.m_RenderViewport != nullptr &&
                        viewportSize.x > 1.0f &&
                        viewportSize.y > 1.0f)
                    {
                        context.m_RenderViewport->m_X = viewportMin.x;
                        context.m_RenderViewport->m_Y = viewportMin.y;
                        context.m_RenderViewport->m_Width = viewportSize.x;
                        context.m_RenderViewport->m_Height = viewportSize.y;
                        context.m_RenderViewport->m_bValid = true;
                    }

                    if (viewportSize.x > 0.0f && viewportSize.y > 0.0f)
                    {
                        if (bImageReady &&
                            context.m_ImageRenderer != nullptr &&
                            context.m_ImageRenderer->DrawImage(
                                context.m_RenderViewportImage,
                                viewportSize.x,
                                viewportSize.y))
                        {
                        }
                        else
                        {
                            ImGui::InvisibleButton("SceneViewportCanvas", viewportSize);
                        }
                        bSubmittedViewportItem = true;
                        itemRectMin = ImGui::GetItemRectMin();
                        itemRectMax = ImGui::GetItemRectMax();
                    }

                    TraceViewportPanel(
                        context.m_RenderViewportImage,
                        viewportMin,
                        viewportSize,
                        bImageReady,
                        bSubmittedViewportItem,
                        itemRectMin,
                        itemRectMax);

                    ImDrawList* drawList = ImGui::GetWindowDrawList();
                    ImVec2 textPosition(viewportMin.x + 8.0f, viewportMin.y + 8.0f);
                    DrawOverlayLineF(
                        *drawList,
                        textPosition,
                        "Frame: %llu",
                        static_cast<unsigned long long>(context.m_FrameIndex));
                    DrawOverlayLineF(
                        *drawList,
                        textPosition,
                        "Back buffer: %u",
                        context.m_BackBufferIndex);
                    DrawOverlayLineF(
                        *drawList,
                        textPosition,
                        "Adapter: %.*s",
                        static_cast<int>(context.m_AdapterName.size()),
                        context.m_AdapterName.data());
                    if (context.m_SceneStats != nullptr)
                    {
                        textPosition.y += ImGui::GetTextLineHeightWithSpacing() * 0.35f;
                        DrawOverlayLineF(
                            *drawList,
                            textPosition,
                            "Primitives: %llu",
                            static_cast<unsigned long long>(context.m_SceneStats->m_PrimitiveCount));
                        DrawOverlayLineF(
                            *drawList,
                            textPosition,
                            "Visible: %llu",
                            static_cast<unsigned long long>(context.m_SceneStats->m_VisiblePrimitiveCount));
                        DrawOverlayLineF(
                            *drawList,
                            textPosition,
                            "Draws: %llu",
                            static_cast<unsigned long long>(context.m_SceneStats->m_DrawCount));
                        DrawOverlayLineF(
                            *drawList,
                            textPosition,
                            "Uniform bytes: %llu",
                            static_cast<unsigned long long>(context.m_SceneStats->m_UniformUploadBytes));
                    }
                }
                ImGui::End();
#else
                (void)context;
#endif
            }

        private:
            EditorContext& m_Context;
        };
    }

    std::unique_ptr<Ant::DebugUI::IDebugUIPanel> CreateEditorViewportPanel(EditorContext& context)
    {
        return std::make_unique<EditorViewportPanel>(context);
    }
}
