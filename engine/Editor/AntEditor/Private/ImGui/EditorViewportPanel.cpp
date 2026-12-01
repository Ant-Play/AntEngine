#include "EditorImGuiPanels.h"

#include "DebugUIPanel.h"
#include "EditorContext.h"
#include "EditorImGuiTrace.h"
#include "EditorSceneDialogs.h"
#include "Actor.h"
#include "SceneRenderer.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <memory>
#include <optional>
#include <sstream>
#include <string_view>

#if defined(_WIN32)
#include <imgui.h>
#endif

namespace Ant::Editor
{
    namespace
    {
#if defined(_WIN32)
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

#endif
        class EditorViewportPanel final : public Ant::DebugUI::IDebugUIPanel
        {
        public:
            EditorViewportPanel(EditorContext& context, EditorSceneDialogs& dialogs)
                : m_Context(context)
                , m_Dialogs(dialogs)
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
                    int lighting = static_cast<int>(m_Context.GetLightingView());
                    ImGui::SetNextItemWidth(120);
                    if (ImGui::Combo("Lighting view", &lighting, "Lit\0Lighting only\0Shadow map\0Normals\0Shadow factor\0Selection\0"))
                        m_Context.SetLightingView(static_cast<Ant::Render::LightingDebugView>(lighting));
                    const auto selected = m_Context.GetDocument().GetSelectedActorId();
                    if (selected.IsValid())
                    {
                        ImGui::SetNextItemWidth(95);
                        ImGui::Combo("Tool", &m_Tool, "View\0Move\0Rotate\0Scale\0");
                        if (m_Tool != 0)
                        {
                            ImGui::SameLine();
                            ImGui::SetNextItemWidth(48);
                            ImGui::Combo("Axis", &m_Axis, "X\0Y\0Z\0");
                            ImGui::SameLine();
                            ImGui::TextDisabled("Drag horizontally. Release to apply, Esc to cancel.");
                        }
                    }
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
                        HandleTransformDrag(selected);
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
#if defined(_WIN32)
            struct TransformDrag
            {
                Ant::Scene::SceneObjectId m_Actor;
                Ant::Guid m_Scene;
                std::uint64_t m_Revision;
                Ant::Math::Transform m_Original;
                float m_StartX;
            };

            void HandleTransformDrag(Ant::Scene::SceneObjectId selected)
            {
                const auto& world = m_Context.GetWorld();
                const auto scene = m_Context.GetDocument().GetSceneId();
                if (m_Dialogs.IsBusy() || m_Tool == 0 || !selected.IsValid() || ImGui::IsKeyPressed(ImGuiKey_Escape) ||
                    (m_Drag && (m_Drag->m_Actor != selected || m_Drag->m_Scene != scene ||
                        m_Drag->m_Revision != world.GetMutationRevision())))
                {
                    m_Drag.reset();
                    return;
                }
                const float mouseX = ImGui::GetMousePos().x;
                if (ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
                {
                    const auto* actor = world.GetSceneObjectRegistry().ResolveActor(selected).m_Actor;
                    if (actor && actor->GetRootComponent())
                        m_Drag.emplace(TransformDrag{selected, scene, world.GetMutationRevision(), actor->GetActorTransform(), mouseX});
                }
                if (!m_Drag) return;
                using Ant::Math::Vector3;
                const auto axis = m_Axis == 0 ? Vector3::UnitX() : m_Axis == 1 ? Vector3::UnitY() : Vector3::UnitZ();
                const double delta = static_cast<double>(mouseX - m_Drag->m_StartX);
                const double amount = m_Tool == 3 ? delta * 0.01 : delta;
                if (ImGui::IsMouseDown(ImGuiMouseButton_Left))
                {
                    ImGui::SetTooltip("%s %c  %+.3f", m_Tool == 1 ? "Move" : m_Tool == 2 ? "Rotate (deg)" : "Scale",
                        "XYZ"[m_Axis], amount);
                    return;
                }
                if (ImGui::IsMouseReleased(ImGuiMouseButton_Left) && delta != 0)
                {
                    auto transform = m_Drag->m_Original;
                    if (m_Tool == 1) transform.SetLocation(transform.GetLocation() + axis * amount);
                    else if (m_Tool == 2) transform.SetRotation(
                        (Ant::Math::Quaternion::FromAxisAngleDegrees(axis, amount) * transform.GetRotation()).Normalized());
                    else transform.SetScale(transform.GetScale() + axis * amount);
                    m_Dialogs.Report(m_Context.GetDocument().SetTransform(selected, transform));
                }
                m_Drag.reset();
            }

            std::optional<TransformDrag> m_Drag;
            int m_Tool = 0;
            int m_Axis = 0;
#endif
            EditorContext& m_Context;
            EditorSceneDialogs& m_Dialogs;
        };
    }

    Ant::UniquePtr<Ant::DebugUI::IDebugUIPanel> CreateEditorViewportPanel(EditorContext& context, EditorSceneDialogs& dialogs)
    {
        return Ant::MakeUnique<EditorViewportPanel>(context, dialogs);
    }
}
