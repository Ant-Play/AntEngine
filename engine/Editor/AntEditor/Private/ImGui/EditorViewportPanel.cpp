#include "EditorImGuiPanels.h"

#include "DebugUIPanel.h"
#include "EditorContext.h"
#include "EditorImGuiTrace.h"
#include "EditorSceneDialogs.h"
#include "Actor.h"
#include "BoxColliderComponent.h"
#include "CameraComponent.h"
#include "Intersection/GeometryQueries.h"
#include "SceneRenderer.h"
#include "StaticMeshAsset.h"
#include "StaticMeshComponent.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <limits>
#include <memory>
#include <numbers>
#include <optional>
#include <sstream>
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
        using Ant::Math::Matrix4x4;
        using Ant::Math::Quaternion;
        using Ant::Math::Ray;
        using Ant::Math::Transform;
        using Ant::Math::Vector3;
        using Ant::Scene::SceneObjectId;

        Ray MakeRay(const Ant::Render::RenderCamera& camera, ImVec2 minimum, ImVec2 size, ImVec2 at)
        {
            const double x = 2.0 * (at.x - minimum.x) / size.x - 1.0;
            const double y = 1.0 - 2.0 * (at.y - minimum.y) / size.y;
            const auto inverse = camera.m_ViewProjectionMatrix.Inverse();
            const auto nearPoint = inverse.TransformPoint({x, y, 0.0});
            const auto farPoint = inverse.TransformPoint({x, y, 1.0});
            return {nearPoint, farPoint - nearPoint};
        }

        std::optional<ImVec2> Project(const Ant::Render::RenderCamera& camera,
                                      ImVec2 minimum, ImVec2 size, Vector3 point)
        {
            if (camera.m_ViewMatrix.TransformPoint(point).Z() <= 0.001)
                return std::nullopt;
            const auto clip = camera.m_ViewProjectionMatrix.TransformPoint(point);
            const auto x = minimum.x + ((clip.X() + 1.0) * 0.5) * size.x;
            const auto y = minimum.y + ((1.0 - clip.Y()) * 0.5) * size.y;
            constexpr auto maxScreenCoordinate = std::numeric_limits<float>::max();
            if (!(std::abs(x) < maxScreenCoordinate && std::abs(y) < maxScreenCoordinate))
                return std::nullopt;
            return ImVec2(static_cast<float>(x), static_cast<float>(y));
        }

        struct ViewportHit
        {
            Ant::Scene::ActorHandle m_Actor;
            SceneObjectId m_Component;
        };

        ViewportHit PickMesh(const EditorContext& context, const Ray& ray, double farClip)
        {
            ViewportHit nearest;
            double depth = farClip;
            context.GetWorld().ForEachActor([&](const Ant::Scene::Actor& actor) {
                actor.ForEachComponent([&](const Ant::Scene::ActorComponent& component) {
                    const auto* mesh = dynamic_cast<const Ant::Scene::StaticMeshComponent*>(&component);
                    if (!mesh || !mesh->IsActive())
                        return;
                    const auto asset = context.GetAssetManager().ResolveStaticMesh(mesh->GetLoadedStaticMeshHandle());
                    if (!asset)
                        return;
                    const auto matrix = mesh->GetWorldTransform().ToMatrixWithScale();
                    const auto& indices = asset->GetIndices();
                    const auto& vertices = asset->GetVertices();
                    const auto* skin = mesh->GetSkinPose();
                    const auto worldVertex = [&](std::uint32_t index) {
                        return matrix.TransformPoint(skin ? asset->EvaluateSkinnedPosition(index, *skin) : vertices[index].m_Position);
                    };
                    for (std::size_t index = 0; index + 2 < indices.size(); index += 3)
                    {
                        const auto hit = Ant::Math::RaycastTriangle(ray,
                            worldVertex(indices[index]), worldVertex(indices[index + 1]), worldVertex(indices[index + 2]), depth);
                        if (hit.Hit && hit.Time < depth)
                        {
                            depth = hit.Time;
                            nearest = {actor.GetHandle(), mesh->GetSceneObjectId()};
                        }
                    }
                });
            });
            return nearest;
        }

        float DistanceToSegment(ImVec2 p, ImVec2 a, ImVec2 b)
        {
            const float x = b.x - a.x, y = b.y - a.y;
            const float length = x * x + y * y;
            const float t = length > 0.01f ? std::clamp(((p.x - a.x) * x + (p.y - a.y) * y) / length, 0.0f, 1.0f) : 0.0f;
            return std::hypot(p.x - (a.x + t * x), p.y - (a.y + t * y));
        }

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
                m_Context.SetPlayInputCapture(!isViewportVisible || !ImGui::IsWindowFocused());
                if (isViewportVisible)
                {
                    int lighting = static_cast<int>(m_Context.GetLightingView());
                    ImGui::SetNextItemWidth(120);
                    if (ImGui::Combo("Lighting view", &lighting, "Lit\0Lighting only\0Shadow map\0Normals\0Shadow factor\0Selection\0Diffuse GI\0"))
                        m_Context.SetLightingView(static_cast<Ant::Render::LightingDebugView>(lighting));
                    const auto virtualPreview = m_Context.GetVirtualPreviewStats();
                    if (virtualPreview.m_Pending || virtualPreview.m_Ready || virtualPreview.m_Failed)
                    {
                        ImGui::SameLine();
                        ImGui::Text("Virtual assets: %zu ready, %zu pending, %zu failed",
                            virtualPreview.m_Ready, virtualPreview.m_Pending, virtualPreview.m_Failed);
                    }
                    if (!m_Context.IsPlaying())
                    {
                        ImGui::SetNextItemWidth(95);
                        ImGui::Combo("Tool", &m_Tool, "Select\0Move\0Rotate\0Scale\0");
                        ImGui::SameLine();
                        ImGui::Checkbox("Local", &m_Local);
                        ImGui::SameLine();
                        ImGui::Checkbox("Snap", &m_Snap);
                        ImGui::SameLine();
                        if (ImGui::Button("Reset camera")) m_CameraScene = {};
                        ImGui::SameLine();
                        ImGui::Checkbox("Show all colliders", &m_ShowAllColliders);
                        if (ImGui::IsItemHovered())
                            ImGui::SetTooltip("Block (orange), Trigger (green), Interact (blue). Selected actors' colliders are always visible.");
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
                        if (!m_Context.IsPlaying())
                            HandleViewport(itemRectMin, viewportSize);
                        else
                            m_Drag.reset();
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
                    if (m_Context.IsPlaying())
                    {
                        DrawOverlayLine(*drawList, textPosition, m_Context.IsPlayPaused() ? "Paused" : "Playing");
                        const auto prompt = m_Context.GetPlayPrompt();
                        if (!prompt.empty()) DrawOverlayLineF(*drawList, textPosition, "%.*s", static_cast<int>(prompt.size()), prompt.data());
                    }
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
                std::vector<EditorActorTransform> m_Originals;
                std::uint64_t m_Revision;
                SceneObjectId m_Primary;
                Vector3 m_Origin;
                Vector3 m_Start;
                Vector3 m_Normal;
                Vector3 m_First;
                Vector3 m_Second;
                int m_Tool;
                double m_UnitScale;
            };

            Ant::Render::RenderCamera UpdateCamera(ImVec2 size, bool hovered)
            {
                const auto scene = m_Context.GetDocument().GetSceneId();
                if (!m_CameraScene || scene != *m_CameraScene)
                {
                    m_CameraScene = scene;
                    m_Camera = Transform({0, 0, -8}, Quaternion::Identity(), {1, 1, 1});
                    bool found = false;
                    m_Context.GetWorld().ForEachActor([&](const Ant::Scene::Actor& actor) {
                        actor.ForEachComponent([&](const Ant::Scene::ActorComponent& component) {
                            const auto* camera = dynamic_cast<const Ant::Scene::CameraComponent*>(&component);
                            if (!found && camera && camera->IsActive())
                            {
                                m_Camera = camera->GetWorldTransform();
                                m_Fov = camera->GetFieldOfViewYDegrees();
                                m_Near = camera->GetNearClipPlane();
                                m_Far = camera->GetFarClipPlane();
                                found = true;
                            }
                        });
                    });
                }
                if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) m_Flying = true;
                if (!ImGui::IsMouseDown(ImGuiMouseButton_Right)) m_Flying = false;
                if (m_Flying && !m_Drag && !m_Dialogs.IsBusy() && ImGui::IsWindowFocused())
                {
                    const auto& io = ImGui::GetIO();
                    const auto rotation = (Quaternion::FromAxisAngleDegrees(Vector3::UnitY(), io.MouseDelta.x * 0.15) *
                        m_Camera.GetRotation() * Quaternion::FromAxisAngleDegrees(Vector3::UnitX(), io.MouseDelta.y * 0.15)).Normalized();
                    m_Camera.SetRotation(rotation);
                    Vector3 move((ImGui::IsKeyDown(ImGuiKey_D) ? 1.0 : 0.0) - (ImGui::IsKeyDown(ImGuiKey_A) ? 1.0 : 0.0),
                        (ImGui::IsKeyDown(ImGuiKey_E) ? 1.0 : 0.0) - (ImGui::IsKeyDown(ImGuiKey_Q) ? 1.0 : 0.0),
                        (ImGui::IsKeyDown(ImGuiKey_W) ? 1.0 : 0.0) - (ImGui::IsKeyDown(ImGuiKey_S) ? 1.0 : 0.0));
                    const auto speed = io.KeyShift ? 20.0 : 5.0;
                    m_Camera.SetLocation(m_Camera.GetLocation() + rotation.RotateVector(move.Normalized()) * (speed * io.DeltaTime));
                }
                Ant::Render::RenderCamera view;
                view.m_WorldTransform = m_Camera;
                view.m_ViewportWidth = size.x;
                view.m_ViewportHeight = size.y;
                view.m_ViewMatrix = m_Camera.ToInverseMatrixWithScale();
                view.m_ProjectionMatrix = Matrix4x4::PerspectiveFovLH(m_Fov, size.x / size.y, m_Near, m_Far);
                view.m_ViewProjectionMatrix = view.m_ViewMatrix * view.m_ProjectionMatrix;
                if (const auto* previous = m_Context.GetEditorView())
                    view.m_PreviousViewProjectionMatrix = previous->m_ViewProjectionMatrix;
                else
                    view.m_PreviousViewProjectionMatrix = view.m_ViewProjectionMatrix;
                m_Context.SetEditorView(view);
                return view;
            }

            void HandleViewport(ImVec2 minimum, ImVec2 size)
            {
                const auto mouse = ImGui::GetMousePos();
                const bool hovered = ImGui::IsItemHovered();
                const auto view = UpdateCamera(size, hovered);
                const auto& world = m_Context.GetWorld();
                auto& doc = m_Context.GetDocument();
                const auto primary = doc.GetSelectedActorId();
                auto& draw = *ImGui::GetWindowDrawList();
                draw.PushClipRect(minimum, ImVec2(minimum.x + size.x, minimum.y + size.y), true);
                DrawColliders(draw, view, minimum, size);
                draw.PopClipRect();
                if (m_Dialogs.IsBusy() || doc.IsTransactionActive() || ImGui::IsKeyPressed(ImGuiKey_Escape) ||
                    (m_Drag && (m_Drag->m_Primary != primary || m_Drag->m_Revision != world.GetMutationRevision())))
                {
                    m_Drag.reset();
                    return;
                }
                const auto ray = MakeRay(view, minimum, size, mouse);
                if (ImGui::BeginDragDropTarget())
                {
                    if (const auto* payload = ImGui::AcceptDragDropPayload("ANT_MATERIAL"))
                    {
                        const auto target = PickMesh(m_Context, ray, m_Far);
                        if (target.m_Component.IsValid() && payload->DataSize > 1)
                            m_Dialogs.Report(doc.SetProperty(target.m_Component, "Material",
                                Ant::Reflection::PropertyValue::FromAssetReference(
                                    std::string(static_cast<const char*>(payload->Data), payload->DataSize - 1))));
                    }
                    ImGui::EndDragDropTarget();
                }

                draw.PushClipRect(minimum, ImVec2(minimum.x + size.x, minimum.y + size.y), true);
                const auto* actor = world.GetSceneObjectRegistry().ResolveActor(primary).m_Actor;
                const bool click = hovered && !m_Flying && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
                if (!m_Drag && m_Tool != 0 && actor && actor->GetRootComponent())
                    DrawGizmo(draw, view, minimum, size, *actor, ray, mouse, click);
                if (click && !m_Drag)
                {
                    const auto hit = PickMesh(m_Context, ray, m_Far);
                    auto& selection = m_Context.GetSelection();
                    if (ImGui::GetIO().KeyCtrl || ImGui::GetIO().KeyShift)
                        selection.ToggleSelectedActor(hit.m_Actor);
                    else
                        selection.SetSelectedActor(hit.m_Actor);
                }
                if (m_Drag)
                    DrawDragPreview(draw, view, minimum, size, ray);
                draw.PopClipRect();
            }

            void DrawColliders(ImDrawList& draw, const Ant::Render::RenderCamera& view,
                               ImVec2 minimum, ImVec2 size) const
            {
                using namespace Ant::Scene;
                const auto& world = m_Context.GetWorld();
                auto errorPosition = ImVec2(minimum.x + 8, minimum.y + size.y - ImGui::GetTextLineHeightWithSpacing() - 6);
                const auto drawActor = [&](const Actor& actor) {
                    actor.ForEachComponent([&](const ActorComponent& component) {
                        const auto* collider = dynamic_cast<const BoxColliderComponent*>(&component);
                        if (!collider)
                            return;
                        const auto box = ResolveBoxCollider(*collider);
                        if (!box)
                        {
                            const auto message = FormatBoxColliderDiagnostic(
                                actor.GetSceneObjectId(), collider->GetSceneObjectId(), box.GetError());
                            draw.AddText(errorPosition, IM_COL32(255, 130, 100, 255), message.c_str());
                            errorPosition.y -= ImGui::GetTextLineHeightWithSpacing();
                            return;
                        }

                        ImU32 color = IM_COL32(255, 165, 50, 225);
                        if (!collider->IsActive())
                            color = IM_COL32(160, 160, 160, 160);
                        else if (collider->GetSettings().m_Kind == CollisionKind::Trigger)
                            color = IM_COL32(110, 240, 120, 225);
                        else if (collider->GetSettings().m_Kind == CollisionKind::Interact)
                            color = IM_COL32(95, 190, 255, 225);
                        for (std::size_t corner = 0; corner < 8; ++corner)
                        {
                            for (const auto edgeBit : {1u, 2u, 4u})
                            {
                                if (!(corner & edgeBit))
                                    DrawColliderEdge(draw, view, minimum, size, box.GetValue().Corner(corner),
                                                     box.GetValue().Corner(corner | edgeBit), color);
                            }
                        }
                    });
                };
                if (m_ShowAllColliders)
                    world.ForEachActor(drawActor);
                else
                {
                    const auto& selection = m_Context.GetSelection();
                    if (const auto* primary = world.ResolveActor(selection.GetSelectedActor()))
                        drawActor(*primary);
                    for (const auto handle : selection.GetAdditionalActors())
                        if (const auto* additional = world.ResolveActor(handle))
                            drawActor(*additional);
                }
            }

            void DrawColliderEdge(ImDrawList& draw, const Ant::Render::RenderCamera& view,
                                  ImVec2 minimum, ImVec2 size, Vector3 start, Vector3 end, ImU32 color) const
            {
                const auto nearPlane = std::max(m_Near, 0.002);
                const auto startDepth = view.m_ViewMatrix.TransformPoint(start).Z();
                const auto endDepth = view.m_ViewMatrix.TransformPoint(end).Z();
                if (std::max(startDepth, endDepth) < nearPlane)
                    return;
                if (startDepth < nearPlane)
                    start = start + (end - start) * ((nearPlane - startDepth) / (endDepth - startDepth));
                else if (endDepth < nearPlane)
                    end = end + (start - end) * ((nearPlane - endDepth) / (startDepth - endDepth));
                const auto from = Project(view, minimum, size, start);
                const auto to = Project(view, minimum, size, end);
                if (from && to)
                    draw.AddLine(*from, *to, color, 1.5f);
            }

            void DrawGizmo(ImDrawList& draw, const Ant::Render::RenderCamera& view,
                           ImVec2 minimum, ImVec2 size, const Ant::Scene::Actor& actor,
                           const Ray& ray, ImVec2 mouse, bool click)
            {
                const auto transform = actor.GetActorTransform();
                const auto origin = transform.GetLocation();
                const auto start = Project(view, minimum, size, origin);
                if (!start)
                    return;
                const double scale = std::max(0.03, view.m_ViewMatrix.TransformPoint(origin).Z() * 0.145);
                std::array axes{Vector3::UnitX(), Vector3::UnitY(), Vector3::UnitZ()};
                if (m_Local)
                    for (auto& axis : axes) axis = transform.GetRotation().RotateVector(axis).Normalized();
                const std::array<ImU32, 3> colors{IM_COL32(235, 80, 74, 255), IM_COL32(117, 220, 85, 255), IM_COL32(94, 155, 255, 255)};
                int first = -1, second = -1;
                float best = 8.0f;
                for (int a = 0; a < 3; ++a)
                {
                    const auto endpoint = Project(view, minimum, size, origin + axes[a] * scale);
                    if (!endpoint)
                        continue;
                    if (m_Tool == 2)
                    {
                        const auto& u = axes[(a + 1) % 3];
                        const auto& v = axes[(a + 2) % 3];
                        std::optional<ImVec2> previous;
                        for (int i = 0; i <= 48; ++i)
                        {
                            const double angle = i * (2.0 * std::numbers::pi / 48.0);
                            const auto point = Project(view, minimum, size, origin + (u * std::cos(angle) + v * std::sin(angle)) * scale);
                            if (point && previous)
                            {
                                draw.AddLine(*previous, *point, colors[a], 2.0f);
                                const float distance = DistanceToSegment(mouse, *previous, *point);
                                if (distance < best) { best = distance; first = a; }
                            }
                            previous = point;
                        }
                        continue;
                    }
                    draw.AddLine(*start, *endpoint, colors[a], 3.0f);
                    draw.AddCircleFilled(*endpoint, 4.0f, colors[a]);
                    const float distance = DistanceToSegment(mouse, *start, *endpoint);
                    if (distance < best) { best = distance; first = a; }
                }
                if (m_Tool != 2)
                {
                    for (int a = 0; a < 3; ++a)
                    {
                        const int b = (a + 1) % 3;
                        const auto point = [&](double u, double v) {
                            return Project(view, minimum, size, origin + (axes[a] * u + axes[b] * v) * scale);
                        };
                        const auto p0 = point(0.24, 0.24), p1 = point(0.44, 0.24),
                                   p2 = point(0.44, 0.44), p3 = point(0.24, 0.44);
                        if (!p0 || !p1 || !p2 || !p3)
                            continue;
                        draw.AddQuadFilled(*p0, *p1, *p2, *p3, IM_COL32(225, 225, 200, 100));
                        const auto hit = RayPlane(ray, origin, axes[a].Cross(axes[b]));
                        if (!hit) continue;
                        const auto offset = (*hit - origin) / scale;
                        const auto u = axes[a].Dot(offset), v = axes[b].Dot(offset);
                        if (u >= 0.24 && u <= 0.44 && v >= 0.24 && v <= 0.44)
                        { first = a; second = b; }
                    }
                }
                if (!click || first < 0)
                    return;
                const auto u = axes[first];
                const auto v = second < 0 ? Vector3::Zero() : axes[second];
                const auto normal = m_Tool == 2 ? u : second >= 0 ? u.Cross(v) :
                    (ray.Direction() - u * u.Dot(ray.Direction())).Normalized();
                const auto hit = RayPlane(ray, origin, normal);
                if (!hit)
                    return;
                TransformDrag drag{{}, m_Context.GetWorld().GetMutationRevision(), actor.GetSceneObjectId(),
                    origin, *hit, normal, u, v, m_Tool, scale};
                drag.m_Originals.push_back({actor.GetSceneObjectId(), transform});
                for (auto handle : m_Context.GetSelection().GetAdditionalActors())
                    if (const auto* selected = m_Context.GetWorld().ResolveActor(handle); selected && selected->GetRootComponent())
                        drag.m_Originals.push_back({selected->GetSceneObjectId(), selected->GetActorTransform()});
                m_Drag.emplace(std::move(drag));
            }

            static std::optional<Vector3> RayPlane(const Ray& ray, Vector3 origin, Vector3 normal)
            {
                const auto distance = normal.Dot(ray.Direction());
                if (std::abs(distance) < 1e-5) return std::nullopt;
                const auto amount = (origin - ray.Origin()).Dot(normal) / distance;
                return amount >= 0 ? std::optional<Vector3>(ray.PointAt(amount)) : std::nullopt;
            }

            void DrawDragPreview(ImDrawList& draw, const Ant::Render::RenderCamera& view,
                                 ImVec2 minimum, ImVec2 size, const Ray& ray)
            {
                const auto& drag = *m_Drag;
                const auto hit = RayPlane(ray, drag.m_Origin, drag.m_Normal);
                if (!hit)
                {
                    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) m_Drag.reset();
                    return;
                }
                const auto snap = [this](double n, double unit) { return m_Snap ? std::round(n / unit) * unit : n; };
                const auto change = *hit - drag.m_Start;
                const auto first = snap(change.Dot(drag.m_First), drag.m_Tool == 3 ? drag.m_UnitScale * 0.1 : 0.25);
                const auto second = snap(change.Dot(drag.m_Second), drag.m_Tool == 3 ? drag.m_UnitScale * 0.1 : 0.25);
                const auto from = (drag.m_Start - drag.m_Origin).Normalized();
                const auto to = (*hit - drag.m_Origin).Normalized();
                const auto angle = snap(std::atan2(drag.m_First.Dot(from.Cross(to)), from.Dot(to)) * 180.0 / std::numbers::pi, 15.0);
                const auto rotation = Quaternion::FromAxisAngleDegrees(drag.m_First, angle);
                std::vector<EditorActorTransform> edits = drag.m_Originals;
                bool changed = false;
                for (auto& edit : edits)
                {
                    auto& transform = edit.m_Transform;
                    const auto location = transform.GetLocation();
                    const auto offset = location - drag.m_Origin;
                    if (drag.m_Tool == 1)
                    {
                        transform.SetLocation(location + drag.m_First * first + drag.m_Second * second);
                        changed |= first != 0 || second != 0;
                    }
                    else if (drag.m_Tool == 2)
                    {
                        transform.SetLocation(drag.m_Origin + rotation.RotateVector(offset));
                        transform.SetRotation((rotation * transform.GetRotation()).Normalized());
                        changed |= angle != 0;
                    }
                    else if (first != 0 || second != 0)
                    {
                        const auto u = std::max(-0.99, first / drag.m_UnitScale);
                        const auto v = std::max(-0.99, second / drag.m_UnitScale);
                        const auto scaleAlong = [&](Vector3 direction) {
                            return direction + drag.m_First * (direction.Dot(drag.m_First) * u) +
                                drag.m_Second * (direction.Dot(drag.m_Second) * v);
                        };
                        const auto x = scaleAlong(Vector3::UnitX()), y = scaleAlong(Vector3::UnitY()), z = scaleAlong(Vector3::UnitZ());
                        const Matrix4x4 basis(x.X(), x.Y(), x.Z(), 0, y.X(), y.Y(), y.Z(), 0, z.X(), z.Y(), z.Z(), 0, 0, 0, 0, 1);
                        transform = Transform::FromMatrix(transform.ToMatrixWithScale() * basis);
                        transform.SetLocation(drag.m_Origin + scaleAlong(offset));
                        changed = true;
                    }
                    if (const auto pointer = Project(view, minimum, size, transform.GetLocation()))
                    {
                        draw.AddCircleFilled(*pointer, 6.0f, IM_COL32(250, 225, 100, 230));
                        for (const auto axis : {Vector3::UnitX(), Vector3::UnitY(), Vector3::UnitZ()})
                            if (const auto end = Project(view, minimum, size, transform.GetLocation() +
                                transform.ToMatrixWithScale().TransformVector(axis) * drag.m_UnitScale))
                                draw.AddLine(*pointer, *end, IM_COL32(250, 225, 100, 210), 2.0f);
                    }
                }
                if (ImGui::IsMouseReleased(ImGuiMouseButton_Left) && changed)
                    m_Dialogs.Report(m_Context.GetDocument().SetTransforms(edits));
                if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) m_Drag.reset();
            }

            std::optional<TransformDrag> m_Drag;
            std::optional<Ant::Guid> m_CameraScene;
            Transform m_Camera;
            double m_Fov = 60.0;
            double m_Near = 0.1;
            double m_Far = 1000.0;
            int m_Tool = 1;
            bool m_Local = false;
            bool m_Snap = false;
            bool m_ShowAllColliders = false;
            bool m_Flying = false;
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
