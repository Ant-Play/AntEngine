#include "EditorImGuiPanels.h"

#include "DebugUIPanel.h"
#include "EditorContext.h"
#include "EditorUI.h"
#include "EditorViewportComparison.h"
#include "EditorCameraControls.h"
#include "EditorOrthographicViews.h"
#include "EditorPlacement.h"
#include "EditorPlacementPreview.h"
#include "EditorMotionPath.h"
#include "EditorImGuiTrace.h"
#include "EditorSceneDialogs.h"
#include "Actor.h"
#include "InputEvent.h"
#include "BoxColliderComponent.h"
#include "CameraComponent.h"
#include "PointLightComponent.h"
#include "DirectionalLightComponent.h"
#include "SkyLightComponent.h"
#include "Intersection/GeometryQueries.h"
#include "SceneRenderer.h"
#include "SceneTransformPreview.h"
#include <map>
#include <unordered_map>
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

            ~EditorViewportPanel() override
            {
#if defined(_WIN32)
                EndDrag();
                m_Ortho.Cancel(m_Context);
#endif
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

                ImGuiWindowFlags flags=viewportFlags;
                if (m_Dialogs.m_FullViewport)
                {
                    // Leave the docked tab in place. The overlay is transient and never writes an ini entry.
                    ImGui::Begin("Viewport",nullptr,viewportFlags);
                    ImGui::End();
                    const auto* vp=ImGui::GetMainViewport();
                    ImGui::SetNextWindowPos({vp->WorkPos.x,vp->WorkPos.y+EditorSceneDialogs::ToolbarHeight});
                    ImGui::SetNextWindowSize({vp->WorkSize.x,std::max(1.f,vp->WorkSize.y-EditorSceneDialogs::ToolbarHeight-EditorSceneDialogs::StatusHeight)});
                    flags|=ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoDocking|
                           ImGuiWindowFlags_NoSavedSettings;
                }
                if (m_WasFull!=m_Dialogs.m_FullViewport || m_Dialogs.m_FocusActor)
                    ImGui::SetNextWindowFocus();
                m_WasFull=m_Dialogs.m_FullViewport;
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,ImVec2(5,4));
                const bool isViewportVisible=ImGui::Begin(m_Dialogs.ViewportName(),nullptr,flags);
                ImGui::PopStyleVar();
                m_Context.SetPlayInputCapture(!isViewportVisible || !ImGui::IsWindowFocused());
                if(!isViewportVisible) {EndDrag();m_Ortho.Cancel(m_Context);}
                if(!m_Dialogs.m_StampTool.empty() && (m_Dialogs.m_StampScene!=m_Context.GetDocument().GetSceneId() ||
                    !m_Dialogs.m_ShowPlace || m_Context.IsPlaying() || m_Context.Timeline().IsOpen() ||
                    m_Dialogs.m_QuadView || m_Dialogs.m_Pilot || m_Dialogs.m_Painting || m_Dialogs.m_LightingPanel ||
                    !m_Dialogs.m_PlaceRequest.empty() || m_Dialogs.m_ContentDrawer || m_Dialogs.IsBusy()))
                {
                    m_Dialogs.StopPlacement();
                    m_Drop.reset();
                }
                if(!isViewportVisible || m_Context.IsPlaying() || m_Context.Timeline().IsOpen() ||
                    m_Dialogs.m_QuadView || !m_Dialogs.m_PlaceRequest.empty())
                    m_Dialogs.m_Painting=false;
                if(!m_Dialogs.m_Painting) {m_Stroke.reset();m_HoveredSurface.reset();}
                if (isViewportVisible)
                {
                    if(!m_Context.IsPlaying() && !m_Dialogs.IsBusy() && !ImGui::GetIO().WantTextInput &&
                        !ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup) &&
                        m_Dialogs.m_Bindings.Pressed(EditorAction::FourViews))
                        ToggleQuad();
                    UpdatePilot();
                    const auto rect=m_Ortho.Layout(ImGui::GetCursorPos(),ImGui::GetContentRegionAvail(),
                        m_Dialogs.m_QuadView && !m_Dialogs.m_FullViewport && !m_Context.IsPlaying() &&
                        !m_Context.Timeline().IsOpen());
                    if(m_Ortho.Active() && m_Dialogs.m_FocusActor) m_Ortho.FrameSelected();
                    ImVec2 displayOrigin=rect.position,viewportSize=rect.size;
                    const auto pixels=ImGui::GetIO().DisplayFramebufferScale;
                    ImVec2 renderSize{std::round(viewportSize.x*pixels.x),std::round(viewportSize.y*pixels.y)};
                    // Render directly at the requested size. Only the preview fits the dock.
                    if(const auto* take=m_Context.Timeline().Output();take && !take->m_Resolution.IsViewport() &&
                        rect.size.x>1.f && rect.size.y>1.f)
                    {
                        renderSize={float(take->m_Resolution.m_Width),float(take->m_Resolution.m_Height)};
                        const float scale=std::min(rect.size.x/renderSize.x,rect.size.y/renderSize.y);
                        viewportSize={renderSize.x*scale,renderSize.y*scale};
                        displayOrigin.x+=(rect.size.x-viewportSize.x)*.5f;
                        displayOrigin.y+=(rect.size.y-viewportSize.y)*.5f;
                    }
                    if(auto& pilot=m_Dialogs.m_Pilot;pilot && viewportSize.x>1 && viewportSize.y>1)
                    {
                        const double aspect=std::clamp(pilot->Aspect(),.05,20.);
                        const ImVec2 top=ImGui::GetCursorScreenPos();
                        ImGui::GetWindowDrawList()->AddRectFilled(top,{top.x+rect.size.x,top.y+rect.size.y},IM_COL32(8,10,14,255));
                        const float above=rect.size.y>118?56.f:0.f,below=rect.size.y>180?26.f:0.f;
                        renderSize.y=std::floor((rect.size.y-above-below)*pixels.y);
                        renderSize.x=std::max(2.f,std::round(float(std::min(double(renderSize.x),renderSize.y*aspect))));
                        renderSize.y=std::max(2.f,std::round(float(std::min(double(renderSize.y),renderSize.x/aspect))));
                        viewportSize={renderSize.x/pixels.x,renderSize.y/pixels.y};
                        displayOrigin.x+=std::floor((rect.size.x-viewportSize.x)*.5f);
                        displayOrigin.y+=above+std::floor((rect.size.y-viewportSize.y-above-below)*.5f);
                    }
                    // Snap the dock-local origin to physical pixels. Sampling
                    // the viewport between texels softens the entire image.
                    const auto cursor=ImGui::GetCursorPos(),screen=ImGui::GetCursorScreenPos();
                    const auto snap=[](float point,float origin,float scale){
                        return std::round((point+origin)*scale)/scale-origin;
                    };
                    displayOrigin.x=snap(displayOrigin.x,screen.x-cursor.x,pixels.x);
                    displayOrigin.y=snap(displayOrigin.y,screen.y-cursor.y,pixels.y);
                    ImGui::SetCursorPos(displayOrigin);
                    if(const auto* take=m_Context.Timeline().Output();!take || take->m_Resolution.IsViewport())
                        viewportSize={renderSize.x/pixels.x,renderSize.y/pixels.y};
                    const auto toolsStart=displayOrigin;
                    const ImVec2 viewportMin = ImGui::GetCursorScreenPos();
                    ImVec2 itemRectMin = viewportMin;
                    ImVec2 itemRectMax = viewportMin;
                    bool bSubmittedViewportItem = false;
                    const bool bImageReady = IsViewportImageReadyForPanelSize(
                        context.m_RenderViewportImage,
                        renderSize);
                    if (context.m_RenderViewport != nullptr &&
                        viewportSize.x > 1.0f &&
                        viewportSize.y > 1.0f)
                    {
                        context.m_RenderViewport->m_X = viewportMin.x*pixels.x;
                        context.m_RenderViewport->m_Y = viewportMin.y*pixels.y;
                        context.m_RenderViewport->m_Width = renderSize.x;
                        context.m_RenderViewport->m_Height = renderSize.y;
                        context.m_RenderViewport->m_bValid = true;
                    }

                    if (viewportSize.x > 0.0f && viewportSize.y > 0.0f)
                    {
                        if(m_Context.m_Comparison.visible) ImGui::SetNextItemAllowOverlap();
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
                        const bool blocked=ComparisonInput(m_Context,context,viewportMin,viewportSize);
                        if(m_Dialogs.m_Pilot)
                        {
                            EndDrag();
                            m_Context.SetOutlineSelection(false);
                            (void)UpdateCamera(viewportSize,!blocked && ImGui::IsItemHovered());
                            m_Dialogs.m_Pilot->pose=m_Camera;
                        }
                        else if(m_Context.Timeline().Viewing())
                        {
                            EndDrag();
                            (void)UpdateCamera(renderSize,!blocked && ImGui::IsItemHovered() && !m_Context.Timeline().HasCamera());
                            if(ImGui::IsKeyPressed(ImGuiKey_Escape,false) && !ImGui::GetIO().WantTextInput &&
                               !ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup)) m_Context.Timeline().StopPreview();
                        }
                        else if (!m_Context.IsPlaying())
                        {
                            HandleViewport(itemRectMin,viewportSize,blocked);
                            if(context.m_RenderViewport && !m_GameView && m_Grid && !m_Projection &&
                               m_Context.GetLightingView()==Ant::Render::LightingDebugView::Lit)
                            {
                                context.m_RenderViewport->m_GridPixelScale=pixels.x;
                                context.m_RenderViewport->m_GridOpacity=m_GridOpacity*.01f;
                                context.m_RenderViewport->m_GridSpacing=m_Snap?float(m_GridSteps[m_SnapIndex]):0.f;
                            }
                        }
                        else if (m_Context.IsSimulating())
                        {
                            EndDrag();
                            (void)UpdateCamera(viewportSize,ImGui::IsItemHovered());
                        }
                        else
                        {
                            EndDrag();
                            if (ImGui::IsItemHovered() && ImGui::IsWindowFocused() && ImGui::IsMouseDragging(ImGuiMouseButton_Right,0.f))
                            {
                                const auto delta=ImGui::GetIO().MouseDelta;
                                Ant::Application::InputEvent event;
                                event.m_Type=Ant::Application::InputEventType::MouseDelta;
                                event.m_Mouse.m_X=static_cast<int>(delta.x);
                                event.m_Mouse.m_Y=static_cast<int>(delta.y);
                                (void)m_Context.HandlePlayInput(event);
                            }
                        }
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
                    ImVec2 textPosition(viewportMin.x + 14.0f, viewportMin.y + (m_Context.IsPlaying()?12.f:60.f));
                    if (m_Context.IsPlaying())
                    {
                        DrawOverlayLine(*drawList, textPosition, m_Context.IsPlayPaused() ? "Paused" : m_Context.IsSimulating()?"Simulating physics":"Playing");
                        if(m_Context.IsSimulating() && viewportSize.x>350)
                            DrawOverlayLine(*drawList,textPosition,"K  Review transforms     Esc  Discard");
                        const auto prompt = m_Context.GetPlayPrompt();
                        if (!prompt.empty()) DrawOverlayLineF(*drawList, textPosition, "%.*s", static_cast<int>(prompt.size()), prompt.data());
                    }
                    if (m_Stats)
                    {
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
                            const auto& stats = *context.m_SceneStats;
                            DrawOverlayLineF(*drawList, textPosition, "GI probes %u    VSM pages %u",
                                static_cast<unsigned>(stats.m_DiffuseGI.m_ProbeCount),
                                static_cast<unsigned>(stats.m_VirtualShadow.m_ResidentPages));
                            DrawOverlayLineF(*drawList, textPosition, "VT pages %llu    VG pages %llu",
                                static_cast<unsigned long long>(context.m_TexturePages),
                                static_cast<unsigned long long>(context.m_GeometryPages));
                            DrawOverlayLineF(*drawList, textPosition, "SSR %s    TAA %s    HDR sky %s    Camera %s",
                                stats.m_bScreenReflections ? "on" : "off", stats.m_bTemporalAA ? "on" : "off",
                                stats.m_bPhotographedSky ? "on" : "off", stats.m_bPhotographicCamera ? "on" : "off");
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
                    if(!bSubmittedViewportItem) EndDrag();
                    if(bSubmittedViewportItem) DrawComparison(m_Context,context,viewportMin,viewportSize);
                    if(m_Dialogs.m_Pilot)
                    {
                        DrawCameraGuides(*m_Dialogs.m_Pilot,viewportMin,viewportSize);
                        DrawCameraBar(m_Dialogs,rect.position,rect.size,renderSize);
                    }
                    else DrawTools(context,toolsStart,viewportSize);
                    if(auto expanded=m_Ortho.Draw(m_Context,m_Dialogs,m_Tool,m_Snap?m_GridSteps[m_SnapIndex]:0))
                    {
                        m_Dialogs.m_QuadView=false;
                        constexpr int projections[]={1,3,6};
                        m_OrthoHeight=m_Ortho.Span(*expanded);
                        SetProjection(projections[*expanded]);
                        m_Pivot=m_Ortho.Centre();
                        m_Camera.SetLocation(m_Pivot-m_Camera.GetRotation().RotateVector(Vector3::UnitZ())*m_OrbitDistance);
                    }
                }
                ImGui::End();
#else
                (void)context;
#endif
            }

        private:
#if defined(_WIN32)
            EditorSceneViewState::Camera ViewState() const
            {
                return {m_Camera,m_Perspective,m_Pivot,m_OrbitDistance,m_OrthoHeight,m_Fov,m_Near,m_Far,m_Projection};
            }

            void RestoreView(const EditorSceneViewState::Camera& saved)
            {
                m_FocusMotion.reset();
                m_Camera=saved.m_Pose;
                m_Perspective=saved.m_Perspective;
                m_Pivot=saved.m_Pivot;
                m_OrbitDistance=saved.m_OrbitDistance;
                m_OrthoHeight=saved.m_OrthoHeight;
                m_Fov=saved.m_Fov;
                m_Near=saved.m_Near;
                m_Far=saved.m_Far;
                m_Projection=saved.m_Projection;
            }

            void SetProjection(int mode)
            {
                m_FocusMotion.reset();
                if(!m_Projection) m_Perspective=m_Camera;
                m_Projection=mode;
                if(mode==0)
                {
                    m_Camera=m_Perspective;
                    m_Pivot=m_Camera.GetLocation()+m_Camera.GetRotation().RotateVector(Vector3::UnitZ())*m_OrbitDistance;
                    return;
                }
                const auto bounds=SelectionBounds(m_Context);
                const auto* selected=m_Context.GetWorld().GetSceneObjectRegistry().ResolveActor(
                       m_Context.GetDocument().GetSelectedActorId()).m_Actor;
                if(bounds.valid && selected && !selected->GetComponent<Ant::Scene::CameraComponent>())
                    m_Pivot=bounds.centre;
                const auto basis=Quaternion(.5,.5,.5,.5);
                constexpr double yaws[]={0,0,0,0,180,90,-90};
                const auto orientation=Quaternion::FromAxisAngleDegrees(Vector3::UnitX(),mode==1?90.:mode==2?-90.:0.)*
                    basis*Quaternion::FromAxisAngleDegrees(Vector3::UnitZ(),yaws[mode]);
                m_Camera.SetRotation(orientation);
                m_OrbitDistance=std::min(std::max(24.,m_OrthoHeight*1.5),m_Far*.5);
                m_Camera.SetLocation(m_Pivot-orientation.RotateVector(Vector3::UnitZ())*m_OrbitDistance);
            }

            void SaveViews(const std::string& feedback)
            {
                if(m_Context.GetDocument().GetPath().empty())
                {
                    m_Dialogs.m_Notification="View stored for this session";
                    return;
                }
                if(auto status=m_Context.SaveViewSettings();!status) m_Dialogs.Report(status);
                else m_Dialogs.m_Notification=feedback;
            }

            void StoreBookmark(int index)
            {
                auto& views=m_Context.SceneView();
                views.m_Bookmarks[index]=ViewState();
                if(views.m_ViewNames[index].empty()) views.m_ViewNames[index]="View "+std::to_string(index+1);
                SaveViews("Stored "+views.m_ViewNames[index]);
            }

            void DrawBookmarks()
            {
                using namespace UI;
                auto& views=m_Context.SceneView();
                ImGui::SeparatorText("Level bookmarks");
                if(!views.m_ViewIssue.empty()) ImGui::TextWrapped("%s",views.m_ViewIssue.c_str());
                for(int k=0;k<9;++k)
                {
                    ImGui::PushID(k);
                    auto& slot=views.m_Bookmarks[k];
                    auto& title=views.m_ViewNames[k];
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextDisabled("%d",k+1);
                    ImGui::SameLine(0,10);
                    if(m_EditBookmark==k && slot)
                    {
                        if(std::exchange(m_FocusName,false)) ImGui::SetKeyboardFocusHere();
                        ImGui::SetNextItemWidth(157);
                        const bool accepted=ImGui::InputText("##view",m_BookmarkText.data(),m_BookmarkText.size(),
                            ImGuiInputTextFlags_EnterReturnsTrue|ImGuiInputTextFlags_AutoSelectAll);
                        const bool cancel=ImGui::IsKeyPressed(ImGuiKey_Escape);
                        if(accepted || ImGui::IsItemDeactivated())
                        {
                            if(!cancel && m_BookmarkText.front() && title!=m_BookmarkText.data())
                            {
                                title=m_BookmarkText.data();
                                SaveViews("View renamed");
                            }
                            m_EditBookmark=-1;
                        }
                    }
                    else
                    {
                        ImGui::BeginDisabled(!slot);
                        const auto p=ImGui::GetCursorScreenPos();
                        if(ImGui::Selectable("##load",false,0,{157,24}) && slot) RestoreView(*slot);
                        Text(*ImGui::GetWindowDrawList(),{p.x+4,p.y+3},16,slot?Ink:Muted,
                            slot?title.c_str():"Empty",false,151);
                        ImGui::EndDisabled();
                    }
                    ImGui::SameLine();
                    if(Tool("store",Glyph::Save,nullptr,"Store current view   Ctrl+number",Fill::Raised,25,24)) StoreBookmark(k);
                    ImGui::SameLine();
                    ImGui::BeginDisabled(!slot);
                    if(Tool("edit",Glyph::Rename,nullptr,"Rename bookmark",Fill::Quiet,25,24))
                    {
                        m_EditBookmark=k; m_FocusName=true;
                        std::snprintf(m_BookmarkText.data(),m_BookmarkText.size(),"%s",title.c_str());
                    }
                    ImGui::SameLine();
                    if(Tool("clear",Glyph::Trash,nullptr,"Clear bookmark",Fill::Quiet,25,24))
                    {
                        slot.reset(); title.clear(); m_EditBookmark=-1;
                        SaveViews("View removed");
                    }
                    ImGui::EndDisabled();
                    ImGui::PopID();
                }
                ImGui::SeparatorText("When opening this level");
                if(ImGui::MenuItem("Use current view",nullptr,false,!m_Context.GetDocument().GetPath().empty()))
                {
                    views.m_OpeningView=ViewState();
                    SaveViews("Opening view saved");
                }
                if(ImGui::MenuItem("Use scene camera",nullptr,!views.m_OpeningView,bool(views.m_OpeningView)))
                {
                    views.m_OpeningView.reset();
                    SaveViews("Opening view reset");
                }
            }

            void ToggleQuad()
            {
                if(m_Drag || m_Context.GetDocument().IsTransactionActive()) return;
                if(m_Dialogs.m_FullViewport) m_Dialogs.m_FullViewport=false;
                m_Dialogs.m_QuadView=!m_Dialogs.m_QuadView;
                if(m_Dialogs.m_QuadView && m_Projection) SetProjection(0);
            }

            void DrawTools(const Ant::DebugUI::DebugUIFrameContext& frame,ImVec2 start,ImVec2 size)
            {
                using namespace UI;
                if(size.x<240 || size.y<90 || m_Context.IsPlaying()) return;
                if(m_Context.SceneView().Isolated() && size.y>158.f)
                {
                    ImGui::SetCursorPos({start.x+std::floor((size.x-192.f)/2),start.y+size.y-49});
                    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{4,4});
                    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding,8);
                    ImGui::PushStyleColor(ImGuiCol_ChildBg,IM_COL32(19,23,30,246));
                    if(ImGui::BeginChild("##isolation",{192,37},ImGuiChildFlags_AlwaysUseWindowPadding,
                        ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoScrollWithMouse))
                    {
                        if(Action("restore-all",Glyph::Eye,"Isolated    /    Restore","Restore previous visibility   Shift+H",
                                  Amber,Fill::Quiet,184,false,28))
                            m_Dialogs.Report(m_Context.ToggleIsolation());
                    }
                    ImGui::EndChild();
                    ImGui::PopStyleColor();
                    ImGui::PopStyleVar(2);
                }
                if(m_Context.Timeline().Viewing())
                {
                    ImGui::SetCursorPos({start.x+11,start.y+11});
                    if(Tool("sequence-return",Glyph::Camera,"Sequence   /   Esc","Return to the editor camera",Fill::Raised,158,28))
                        m_Context.Timeline().StopPreview();
                    return;
                }
                const bool small=size.x<795;
                const bool tiny=size.x<615;
                const float left=small?216.f:size.x>855?334.f:302.f;
                const float right=tiny?206.f:small?340.f:458.f;
                ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding,7.f);
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{4,4});
                ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,{3,3});
                ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{7,5});
                ImGui::PushStyleColor(ImGuiCol_ChildBg,IM_COL32(22,24,28,236));
                ImGui::PushStyleColor(ImGuiCol_FrameBg,IM_COL32(48,51,57,220));
                ImGui::PushStyleColor(ImGuiCol_Border,IM_COL32(255,255,255,25));
                auto group=[&](const char* id,float x,float y,float width){
                    ImGui::SetCursorPos({start.x+x,start.y+y});
                    ImGui::BeginChild(id,{width,37},ImGuiChildFlags_Borders|ImGuiChildFlags_AlwaysUseWindowPadding,
                        ImGuiWindowFlags_NoScrollbar|ImGuiWindowFlags_NoScrollWithMouse);
                };
                group("View tools",10,10,left);
                constexpr const char* names[]={"Perspective","Top","Bottom","Front","Back","Left","Right"};
                if(Tool("mode",Glyph::Camera,names[m_Projection],"Projection and camera speed",Fill::Quiet,
                        small?105.f:123.f)) ImGui::OpenPopup("Projection");
                if(ImGui::BeginPopup("Projection"))
                {
                    ImGui::SeparatorText("Camera");
                    for(int k=0;k<7;++k)
                        if(ImGui::MenuItem(names[k],nullptr,m_Projection==k)) SetProjection(k);
                    ImGui::SeparatorText("Layout");
                    if(ImGui::MenuItem("Four views",m_Dialogs.m_Bindings.Label(EditorAction::FourViews),m_Dialogs.m_QuadView)) ToggleQuad();
                    ImGui::SeparatorText("Navigation");
                    ImGui::SetNextItemWidth(170);
                    UI::ValueSlider("Speed",&m_Dialogs.m_CameraSpeed,.2f,42.f,"%.1f m/s",ImGuiSliderFlags_Logarithmic);
                    if(ImGui::MenuItem("Frame selection","F")) m_Dialogs.m_FocusActor=true;
                    float fov=static_cast<float>(m_Fov);
                    ImGui::BeginDisabled(m_Projection!=0);
                    ImGui::SetNextItemWidth(170);
                    if(UI::ValueSlider("Field of view",&fov,15,125,"%.1f deg")) m_Fov=fov;
                    ImGui::EndDisabled();
                    if(ImGui::MenuItem("Return to scene camera")) {m_ResetCamera=true;m_CameraScene.reset();}
                    const auto selected=m_Context.GetDocument().GetSelectedActorId();
                    const auto* actor=m_Context.GetWorld().GetSceneObjectRegistry().ResolveActor(selected).m_Actor;
                    const auto* cam=actor?actor->GetComponent<Ant::Scene::CameraComponent>():nullptr;
                    if(ImGui::MenuItem("Pilot selected camera",m_Dialogs.m_Bindings.Label(EditorAction::Pilot),false,
                        cam && m_Context.CanEditSelection() && m_Context.GetSelection().GetAdditionalActors().empty()))
                        m_Dialogs.m_StartPilot=0;
                    if(ImGui::MenuItem("Look through selected camera",nullptr,false,cam!=nullptr))
                    {
                        m_Projection=0;
                        m_Camera=cam->GetWorldTransform();
                        m_Fov=cam->GetFieldOfViewYDegrees();
                        m_Pivot=m_Camera.GetLocation()+m_Camera.GetRotation().RotateVector(Vector3::UnitZ())*m_OrbitDistance;
                        m_Near=cam->GetNearClipPlane();
                        m_Far=cam->GetFarClipPlane();
                    }
                    if(ImGui::MenuItem("Align camera to view",nullptr,false,cam && m_Context.CanEditSelection() && !m_Projection))
                    {
                        const auto local=actor->GetActorTransform().Inversed()*cam->GetWorldTransform();
                        m_Dialogs.Report(m_Context.GetDocument().SetTransform(selected,m_Camera*local.Inversed()));
                    }
                    if(ImGui::BeginMenu("Bookmarks"))
                    {
                        DrawBookmarks();
                        ImGui::EndMenu();
                    }
                    ImGui::EndPopup();
                }
                ImGui::SameLine();
                int lighting=static_cast<int>(m_Context.GetLightingView());
                constexpr const char* modes[]={"Lit","Lighting only","Shadow map","Normals","Shadow factor","Selection",
                    "Diffuse GI","Ambient occlusion","Contact shadows","Foliage coverage","Foliage overdraw"};
                if(Tool("shading",Glyph::Ball,modes[lighting],"Shading view",Fill::Quiet,small?59.f:90.f))
                    ImGui::OpenPopup("Shading");
                if(ImGui::BeginPopup("Shading"))
                {
                    for(int i=0;i<int(std::size(modes));++i)
                        if(ImGui::MenuItem(modes[i],nullptr,lighting==i))
                            m_Context.SetLightingView(static_cast<Ant::Render::LightingDebugView>(i));
                    ImGui::EndPopup();
                }
                ImGui::SameLine();
                DrawLightingPreview(frame,true);
                if(!small)
                {
                    ImGui::SameLine();
                    if(Tool("four",Glyph::Grid,nullptr,m_Dialogs.m_Bindings.Hint(EditorAction::FourViews,"Four views").c_str(),m_Dialogs.m_QuadView?Fill::Active:Fill::Quiet))
                        ToggleQuad();
                    if(size.x>855)
                    {
                        ImGui::SameLine();
                        if(Tool("bookmarks",Glyph::Star,nullptr,"Level bookmarks   Ctrl+1 to 9")) ImGui::OpenPopup("Views");
                        if(ImGui::BeginPopup("Views"))
                        {
                            DrawBookmarks();
                            ImGui::EndPopup();
                        }
                    }
                }
                ImGui::EndChild();

                const bool wrap=size.x<left+right+30;
                group("Transform tools",wrap?10:size.x-10-right,wrap?51.f:10.f,right);
                constexpr Glyph icons[]={Glyph::Select,Glyph::Move,Glyph::Rotate,Glyph::Scale};
                const char* hints[]={"Select   Q","Move   W","Rotate   E","Scale   R"};
                for(int k=0;k<4;++k)
                {
                    if(Tool(hints[k],icons[k],nullptr,hints[k],m_Tool==k?Fill::Active:Fill::Quiet,28,27)) m_Tool=k;
                    ImGui::SameLine();
                }
                if(!tiny)
                {
                    Divider();ImGui::SameLine();
                    if(Tool("space",m_Local?Glyph::Cube:Glyph::Globe,small?nullptr:m_Local?"Local":"World",
                         "Local or world space",m_Local?Fill::Active:Fill::Quiet)) m_Local=!m_Local;
                    ImGui::SameLine();
                    if(Tool("snap",Glyph::Magnet,nullptr,"Snap transforms",m_Snap?Fill::Active:Fill::Quiet)) m_Snap=!m_Snap;
                    ImGui::SameLine();
                    constexpr const char* steps[]={"0.1 m","0.25 m","0.5 m","1 m"};
                    constexpr const char* angles[]={"5 deg","15 deg","30 deg","45 deg"};
                    const auto unit=m_Tool==2?angles[m_AngleIndex]:m_Tool==3?"10%":steps[m_SnapIndex];
                    if(Tool("steps",Glyph::Chevron,unit,"Snap increments",Fill::Quiet,75)) ImGui::OpenPopup("Increments");
                    if(ImGui::BeginPopup("Increments"))
                    {
                        ImGui::SeparatorText("Translation");
                        for(int k=0;k<4;++k) if(ImGui::MenuItem(steps[k],nullptr,m_SnapIndex==k))
                            {m_SnapIndex=k;m_Snap=true;}
                        ImGui::SeparatorText("Rotation");
                        for(int k=0;k<4;++k) if(ImGui::MenuItem(angles[k],nullptr,m_AngleIndex==k))
                            {m_AngleIndex=k;m_Snap=true;}
                        ImGui::EndPopup();
                    }
                    ImGui::SameLine();
                }
                if(!small)
                {
                    if(Tool("frame",Glyph::Focus,nullptr,"Frame selected actors   F")) m_Dialogs.m_FocusActor=true;
                    ImGui::SameLine();
                }
                if(Tool("show",Glyph::Eye,small?nullptr:"Show","Viewport overlays")) ImGui::OpenPopup("Overlays");
                if(ImGui::BeginPopup("Overlays"))
                {
                    ImGui::SeparatorText("Display");
                    ImGui::MenuItem("Game view","G",&m_GameView);
                    ImGui::Checkbox("Selection outline",&m_OutlineSelection);
                    ImGui::Checkbox("Selection bounds",&m_SelectionBounds);
                    ImGui::Checkbox("Grid",&m_Grid);
                    if(m_Grid && !m_Projection && m_Context.GetLightingView()==Ant::Render::LightingDebugView::Lit)
                    {
                        ImGui::SetNextItemWidth(159);
                        UI::ValueSlider("##grid opacity",&m_GridOpacity,10,160,"Grid intensity   %d%%",ImGuiSliderFlags_AlwaysClamp);
                        ImGui::SameLine();
                        if(Tool("grid reset",Glyph::Undo,nullptr,"Reset grid intensity",Fill::Quiet,24,24)) m_GridOpacity=100;
                    }
                    if(ImGui::BeginMenu("Comparison"))
                    {
                        ComparisonMenu(m_Context);
                        ImGui::EndMenu();
                    }
                    ImGui::Checkbox("Selected mesh colliders",&m_ShowMeshColliders);
                    ImGui::MenuItem("All colliders","Alt+C",&m_ShowAllColliders);
                    ImGui::Checkbox("Orientation axes",&m_Axes);
                    ImGui::Checkbox("Camera and light icons",&m_ActorIcons);
                    ImGui::Checkbox("Stats",&m_Stats);
                    ImGui::Checkbox("Align placed shapes to surface",&m_Dialogs.m_AlignSurface);
                    ImGui::Checkbox("Local axes",&m_Local);
                    ImGui::Checkbox("Snap transforms",&m_Snap);
                    ImGui::MenuItem("Immersive viewport","F11",&m_Dialogs.m_FullViewport);
                    ImGui::EndPopup();
                }
                ImGui::EndChild();
                ImGui::PopStyleColor(3);
                ImGui::PopStyleVar(4);
            }

            void DrawLightingPreview(const Ant::DebugUI::DebugUIFrameContext& frame, bool compact)
            {
                auto& preview = m_Context.GetLightingPreview();
                auto& lighting = preview.m_Lighting;
                const auto assets = m_Context.GetVirtualPreviewStats();
                using namespace UI;
                const auto label=preview.m_Preset.empty()?std::string("Lighting"):"Lighting / "+preview.m_Preset;
                if (Tool("lighting",Glyph::Sun,compact?nullptr:label.c_str(),"Preview lighting   F6 cycles presets",
                    assets.m_Failed?Fill::Danger:Fill::Raised,compact?30.f:145.f)) ImGui::OpenPopup("Lighting preview");
                if (!ImGui::BeginPopup("Lighting preview")) return;
                ImGui::SeparatorText("Viewport preview");
                if (!preview.m_Presets.empty())
                {
                    ImGui::SetNextItemWidth(186.f);
                    if (ImGui::BeginCombo("Preset  (F6)",preview.m_Preset.c_str()))
                    {
                        for (const auto& name : preview.m_Presets)
                            if (ImGui::Selectable(name.c_str(),name==preview.m_Preset))
                            {
                                (void)preview.SelectPreset(name);
                            }
                        ImGui::EndCombo();
                    }
                }
                ImGui::SetNextItemWidth(186.f);
                preview.m_Changed |= UI::ValueSlider("Exposure EV",&lighting.m_ExposureEV,-4.f,4.f,"%.2f");
                preview.m_Changed |= ImGui::Checkbox("Diffuse GI",&lighting.m_bEnableDiffuseGI);
                preview.m_Changed |= ImGui::Checkbox("Second bounce",&lighting.m_bEnableDiffuseGISecondBounce);
                preview.m_Changed |= ImGui::Checkbox("Virtual shadow maps",&lighting.m_bEnableVirtualShadowMaps);
                preview.m_Changed |= ImGui::Checkbox("Ambient occlusion",&lighting.m_bEnableAmbientOcclusion);
                preview.m_Changed |= ImGui::Checkbox("Screen space reflections",&lighting.m_bScreenReflections);
                preview.m_Changed |= ImGui::Checkbox("Temporal antialiasing",&lighting.m_bTemporalAA);
                preview.m_Changed |= ImGui::Checkbox("Photographic camera",&lighting.m_bPhotographicCamera);
                ImGui::SeparatorText("Last frame");
                if (const auto* stats=frame.m_SceneStats)
                {
                    ImGui::Text("GI probes %u     Shadow pages %u",static_cast<unsigned>(stats->m_DiffuseGI.m_ProbeCount),
                        static_cast<unsigned>(stats->m_VirtualShadow.m_ResidentPages));
                    ImGui::Text("Reflections %s     HDR sky %s",stats->m_bScreenReflections ? "active" : "off",
                        stats->m_bPhotographedSky ? "active" : "off");
                }
                ImGui::Text("VT pages %llu     VG pages %llu",static_cast<unsigned long long>(frame.m_TexturePages),
                    static_cast<unsigned long long>(frame.m_GeometryPages));
                ImGui::TextDisabled("Virtual assets: %zu ready, %zu pending, %zu failed",
                    assets.m_Ready,assets.m_Pending,assets.m_Failed);
                if(assets.m_Ready) ImGui::TextDisabled("Preview cache    %zu reused   /   %zu built",
                    assets.m_CacheHits,assets.m_Ready-assets.m_CacheHits);
                ImGui::Separator();
                if(ImGui::Button(m_Dialogs.m_LightingPanel?"Back to Details":"Open lighting mixer"))
                {
                    m_Dialogs.ToggleLighting();
                    ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine();
                if(ImGui::Button("Reset")) preview.Restore();
                ImGui::TextDisabled("Use the mixer to save a lighting preset.");
                if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) && !ImGui::GetIO().WantTextInput)
                    ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }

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
                int m_PrimaryAxis, m_SecondaryAxis;
                std::vector<EditorActorTransform> m_Current;
                std::optional<std::array<double,2>> m_Delta;
            };

            void UpdatePilot()
            {
                using Action=EditorSceneDialogs::PilotAction;
                auto& pilot=m_Dialogs.m_Pilot;
                const auto& io=ImGui::GetIO();
                const bool keys=!m_Dialogs.IsBusy() && !io.WantTextInput && !ImGui::IsAnyItemActive() &&
                    !ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup);
                const bool shortcut=keys && m_Dialogs.m_Bindings.Pressed(EditorAction::Pilot);
                auto action=std::exchange(m_Dialogs.m_PilotAction,Action::None);
                if(pilot)
                {
                    if(!pilot->Current(m_Context) || m_Dialogs.m_QuadView || m_Dialogs.m_Painting ||
                        m_Dialogs.m_LightingPanel || !m_Dialogs.m_PlaceRequest.empty()) action=Action::Cancel;
                    else if(keys && !io.KeyMods && ImGui::IsKeyPressed(ImGuiKey_Escape,false)) action=Action::Cancel;
                    else if(shortcut || (keys && !io.KeyMods && ImGui::IsKeyPressed(ImGuiKey_Enter,false))) action=Action::Apply;
                    if(action==Action::Apply)
                    {
                        const auto status=pilot->Apply(m_Context);
                        if(!status) {m_Dialogs.Report(status);return;}
                    }
                    if(action==Action::Cancel || action==Action::Apply)
                    {
                        if(m_ReturnView && m_CameraScene==m_Context.GetDocument().GetSceneId()) RestoreView(*m_ReturnView);
                        m_ReturnView.reset();
                        pilot.reset();
                        m_Flying=m_Dollying=m_Panning=m_Orbit=false;
                    }
                    else if(action==Action::Reset)
                    {
                        pilot->Reset();
                        m_Camera=pilot->pose;
                        m_Pivot=m_Camera.GetLocation()+m_Camera.GetRotation().RotateVector(Vector3::UnitZ())*m_OrbitDistance;
                    }
                }
                else if(shortcut || m_Dialogs.m_StartPilot)
                {
                    const auto format=std::exchange(m_Dialogs.m_StartPilot,std::nullopt).value_or(0u);
                    auto next=EditorCameraPilot::FromSelection(m_Context);
                    if(!next) {m_Dialogs.Report(Ant::Status::Failure(next.GetError()));return;}
                    pilot=std::move(next.GetValue());
                    if(format<EditorCameraPilot::Formats.size()) pilot->format=format;
                    m_Dialogs.m_QuadView=m_Dialogs.m_LightingPanel=m_Dialogs.m_Painting=false;
                    m_Dialogs.m_FocusActor=false;
                    m_Dialogs.m_PlaceRequest.clear();
                    m_FocusMotion.reset();
                    m_Marquee.reset();m_Drop.reset();
                    m_Flying=m_Dollying=m_Panning=m_Orbit=false;
                    ImGui::SetWindowFocus();
                }
            }

            void AttachPilotCamera()
            {
                if(auto& pilot=m_Dialogs.m_Pilot)
                {
                    if(!m_ReturnView)
                    {
                        m_ReturnView=ViewState();
                        m_Camera=pilot->pose;
                        m_Projection=0;
                        m_Near=pilot->NearClip();
                        m_Far=pilot->FarClip();
                        m_OrbitDistance=6.;
                        m_Pivot=m_Camera.GetLocation()+m_Camera.GetRotation().RotateVector(Vector3::UnitZ())*m_OrbitDistance;
                    }
                    m_Fov=pilot->fov;
                }
            }

            Ant::Render::RenderCamera UpdateCamera(ImVec2 size, bool hovered)
            {
                const auto scene = m_Context.GetDocument().GetSceneId();
                const bool firstView=!m_CameraScene || scene!=*m_CameraScene;
                if(firstView)
                {
                    m_FocusMotion.reset();
                    m_CameraScene = scene;
                    m_Projection=0;
                    m_OrbitDistance=6.;
                    m_OrthoHeight=12.;
                    m_Fov=60.;m_Near=.1;m_Far=1000.;
                    m_Grid = m_Context.ShouldStartWithGrid();
                    m_Camera=Transform({-6,0,4},Quaternion::FromAxisAngleDegrees(Vector3::UnitX(),30.)*
                        Quaternion(.5,.5,.5,.5),{1,1,1});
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
                    m_Pivot=m_Camera.GetLocation()+m_Camera.GetRotation().RotateVector(Vector3::UnitZ())*m_OrbitDistance;
                    m_Context.LoadViewSettings();
                    m_EditBookmark=-1;
                    const auto& views=m_Context.SceneView();
                    if(!std::exchange(m_ResetCamera,false))
                    {
                        if (const auto start=std::exchange(m_Dialogs.m_InitialProjection,std::nullopt))
                        {
                            if (*start!=EditorProjection::Perspective) SetProjection(static_cast<int>(*start));
                        }
                        else if(views.m_LastView) RestoreView(*views.m_LastView);
                        else if(views.m_OpeningView) RestoreView(*views.m_OpeningView);
                    }
                }
                AttachPilotCamera();
                if(auto settings=std::exchange(m_Dialogs.m_RestoreView,std::nullopt))
                {
                    m_Dialogs.m_CameraSpeed=settings->speed*.01f;
                    m_SnapIndex=settings->translation;m_AngleIndex=settings->rotation;
                    m_Local=settings->local;m_Snap=settings->snap;
                    m_Grid=settings->grid;m_GridOpacity=settings->gridOpacity;m_ActorIcons=settings->icons;
                    m_Axes=settings->axes;m_SelectionBounds=settings->bounds;
                }
                if(auto initial=std::exchange(m_Dialogs.m_InitialGrid,std::nullopt)) m_Grid=*initial;
                m_Dialogs.m_ViewOptions={m_SnapIndex,m_AngleIndex,int(std::lround(m_Dialogs.m_CameraSpeed*100)),
                    m_Local,m_Snap,m_Grid,m_ActorIcons,m_Axes,m_SelectionBounds,m_GridOpacity};
                if(!m_Flying && !m_Orbit && !m_Projection) m_WorldUp = std::abs(m_Camera.GetRotation().RotateVector(Vector3::UnitY()).Z())>.5 ?
                    Vector3::UnitZ() : Vector3::UnitY();
                const auto& io=ImGui::GetIO();
                const bool available=!m_Drag && !m_Dialogs.IsBusy() && !ImGui::GetDragDropPayload();
                const bool keys=available && ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) &&
                    !io.WantTextInput && !ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup);
                if (keys && !m_Dialogs.m_Pilot && io.KeyAlt && !io.KeyCtrl && !io.KeyShift && !io.KeySuper &&
                    ImGui::IsKeyPressed(ImGuiKey_C,false))
                    m_ShowAllColliders=!m_ShowAllColliders;
                if(keys && !m_Dialogs.m_Pilot && !io.KeyMods && !ImGui::IsMouseDown(ImGuiMouseButton_Right))
                {
                    if(ImGui::IsKeyPressed(ImGuiKey_Q,false)) m_Tool=0;
                    if(ImGui::IsKeyPressed(ImGuiKey_W,false)) m_Tool=1;
                    if(ImGui::IsKeyPressed(ImGuiKey_E,false)) m_Tool=2;
                    if(m_Dialogs.m_StampTool.empty() && ImGui::IsKeyPressed(ImGuiKey_R,false)) m_Tool=3;
                    if(ImGui::IsKeyPressed(ImGuiKey_G,false)) m_GameView=!m_GameView;
                    if(ImGui::IsKeyPressed(ImGuiKey_F,false)) m_Dialogs.m_FocusActor=true;
                }
                if(keys && !m_Dialogs.m_Pilot && !io.KeyAlt && !io.KeyShift)
                {
                    auto& bookmarks=m_Context.SceneView().m_Bookmarks;
                    for(int k=0;k<9;++k) if(ImGui::IsKeyPressed(ImGuiKey(ImGuiKey_1+k),false))
                    {
                        if(io.KeyCtrl) StoreBookmark(k);
                        else if(bookmarks[k]) RestoreView(*bookmarks[k]);
                    }
                }
                const auto forward=[this] {return m_Camera.GetRotation().RotateVector(Vector3::UnitZ());};
                const auto& navigation=m_Context.m_Navigation;
                const bool trajectory=m_Dialogs.m_MotionPath && m_Context.Timeline().IsOpen() &&
                    !m_Context.Timeline().Viewing() && !m_Context.IsPlaying();
                if(trajectory) m_Trail.Update(m_Context,m_Dialogs.m_SequenceRow);
                const bool framePath=std::exchange(m_Dialogs.m_FramePath,false) && trajectory;
                if((std::exchange(m_Dialogs.m_FocusActor,false) || framePath) && !m_Drag && !m_Dialogs.m_Pilot)
                {
                    const auto bounds=framePath?m_Trail.Bounds():SelectionBounds(m_Context);
                    if(bounds.valid)
                    {
                        // A horizontal orbit seen exactly edge-on hides the
                        // timing. Tilt only when framing a rotation guide.
                        if(framePath && m_Trail.RotationGuide() && !m_Projection && std::abs(forward().Z())<.4)
                        {
                            const auto direction=forward();
                            const auto flat=Vector3(direction.X(),direction.Y(),0).Normalized();
                            const auto oblique=(flat-Vector3::UnitZ()*.66).Normalized();
                            const auto turn=Quaternion::FindBetween(direction,oblique);
                            m_Camera.SetRotation((m_Camera.GetRotation()*turn).Normalized());
                        }
                        const double radius=std::max(.28,bounds.extent.Length());
                        const double aspect=std::min(1.,double(size.x/size.y));
                        const double half=std::atan(std::tan(m_Fov*std::numbers::pi/360.)*aspect);
                        const double distance=std::max(1.,radius*1.16/std::max(.05,std::sin(half)));
                        const double height=2.32*radius/aspect;
                        m_FocusMotion=FocusMotion{m_Camera.GetLocation(),m_Pivot,bounds.centre,
                            m_OrbitDistance,distance,m_OrthoHeight,height,firstView || !navigation.smoothFocus?1.:0.};
                    }
                }
                if(m_FocusMotion)
                {
                    if(m_Drag || m_Flying || m_Panning || m_Orbit || m_Dollying ||
                       (hovered && (io.MouseWheel!=0 || ImGui::IsMouseClicked(1) || ImGui::IsMouseClicked(2))))
                        m_FocusMotion.reset();
                    else
                    {
                        auto& flight=*m_FocusMotion;
                        flight.progress=std::min(1.,flight.progress+std::max(.0,double(io.DeltaTime))/.21);
                        const auto t=flight.progress*flight.progress*(3.-2.*flight.progress);
                        m_Pivot=flight.fromPivot+(flight.toPivot-flight.fromPivot)*t;
                        m_OrbitDistance=std::lerp(flight.fromDistance,flight.toDistance,t);
                        m_OrthoHeight=std::lerp(flight.fromHeight,flight.toHeight,t);
                        const auto eye=flight.toPivot-forward()*flight.toDistance;
                        m_Camera.SetLocation(flight.start+(eye-flight.start)*t);
                        if(flight.progress>=1.) m_FocusMotion.reset();
                    }
                }
                if(hovered && available)
                {
                    if(ImGui::IsMouseClicked(ImGuiMouseButton_Right))
                    {
                        m_Flying=!io.KeyAlt;
                        m_Dollying=io.KeyAlt;
                    }
                    if(ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) m_Panning=true;
                    if(ImGui::IsMouseClicked(ImGuiMouseButton_Left) && io.KeyAlt)
                    {
                        const auto selection=SelectionBounds(m_Context);
                        if(selection.valid && !m_Dialogs.m_Pilot)
                        {
                            m_Pivot=selection.centre;
                            m_OrbitDistance=std::max(.15,(m_Camera.GetLocation()-m_Pivot).Length());
                        }
                        else m_Pivot=m_Camera.GetLocation()+forward()*m_OrbitDistance;
                        m_Orbit=true;
                    }
                }
                if(!ImGui::IsMouseDown(ImGuiMouseButton_Right)) m_Flying=m_Dollying=false;
                if(!ImGui::IsMouseDown(ImGuiMouseButton_Middle)) m_Panning=false;
                if(!ImGui::IsMouseDown(ImGuiMouseButton_Left)) m_Orbit=false;
                if(!available) m_Flying=m_Dollying=m_Panning=m_Orbit=false;
                if((m_Orbit || m_Flying) && keys && !m_Projection)
                {
                    const bool turning=m_Orbit || ImGui::IsMouseDragging(ImGuiMouseButton_Right,3.f);
                    const double look=navigation.sensitivity*.0018;
                    const double sign=navigation.invertLook?-1.:1.;
                    const auto pitch=Quaternion::FromAxisAngleDegrees(Vector3::UnitX(),turning?io.MouseDelta.y*look*sign:0.);
                    const auto yaw=Quaternion::FromAxisAngleDegrees(m_WorldUp,turning?io.MouseDelta.x*look:0.);
                    if(m_Orbit)
                    {
                        // Rotate the orientation and camera-to-pivot offset by the same world delta.
                        const auto right=m_Camera.GetRotation().RotateVector(Vector3::UnitX());
                        const auto arc=Quaternion::FromAxisAngleDegrees(right,io.MouseDelta.y*look*sign)*yaw;
                        m_Camera.SetRotation((m_Camera.GetRotation()*arc).Normalized());
                        m_Camera.SetLocation(m_Pivot+arc.RotateVector(m_Camera.GetLocation()-m_Pivot));
                    }
                    else
                    {
                        m_Camera.SetRotation((pitch*m_Camera.GetRotation()*yaw).Normalized());
                        const Vector3 move((ImGui::IsKeyDown(ImGuiKey_D)?1.:0.)-(ImGui::IsKeyDown(ImGuiKey_A)?1.:0.),
                            (ImGui::IsKeyDown(ImGuiKey_E)?1.:0.)-(ImGui::IsKeyDown(ImGuiKey_Q)?1.:0.),
                            (ImGui::IsKeyDown(ImGuiKey_W)?1.:0.)-(ImGui::IsKeyDown(ImGuiKey_S)?1.:0.));
                        const double speed=m_Dialogs.m_CameraSpeed*(io.KeyShift?4.:1.);
                        m_Camera.SetLocation(m_Camera.GetLocation()+m_Camera.GetRotation().RotateVector(move.Normalized())*
                            (speed*std::min(.1f,io.DeltaTime)));
                        m_Pivot=m_Camera.GetLocation()+forward()*m_OrbitDistance;
                    }
                }
                if((m_Panning || (m_Flying && m_Projection)) && keys)
                {
                    const double units=m_Projection ? m_OrthoHeight : 2*m_OrbitDistance*std::tan(m_Fov*std::numbers::pi/360.);
                    const auto move=m_Camera.GetRotation().RotateVector({-io.MouseDelta.x,io.MouseDelta.y,0.})*
                        (units/std::max(1.f,size.y));
                    m_Camera.SetLocation(m_Camera.GetLocation()+move);
                    m_Pivot=m_Pivot+move;
                }
                if(available && ((hovered && io.MouseWheel!=0) || m_Dollying))
                {
                    const auto zoom=std::exp((m_Dollying ? io.MouseDelta.y*.009 : io.MouseWheel*(navigation.invertWheel?.145:-.145)));
                    if(m_Projection) m_OrthoHeight=std::clamp(m_OrthoHeight*zoom,.1,1.e4);
                    else
                    {
                        const double next=std::clamp(m_OrbitDistance*zoom,.09,10000.);
                        m_Camera.SetLocation(m_Camera.GetLocation()+forward()*(m_OrbitDistance-next));
                        m_OrbitDistance=next;
                    }
                }
                Ant::Render::RenderCamera view;
                view.m_WorldTransform = m_Camera;
                view.m_ViewportWidth = size.x;
                view.m_ViewportHeight = size.y;
                view.m_ViewMatrix = m_Camera.ToInverseMatrixWithScale();
                view.m_ProjectionMatrix=m_Projection?
                    Matrix4x4::OrthographicLH(m_OrthoHeight*size.x/size.y,m_OrthoHeight,m_Near,m_Far):
                    Matrix4x4::PerspectiveFovLH(m_Fov,size.x/size.y,m_Near,m_Far);
                view.m_ViewProjectionMatrix = view.m_ViewMatrix * view.m_ProjectionMatrix;
                if (const auto* previous = m_Context.GetEditorView())
                    view.m_PreviousViewProjectionMatrix = previous->m_ViewProjectionMatrix;
                else
                    view.m_PreviousViewProjectionMatrix = view.m_ViewProjectionMatrix;
                if(!m_Dialogs.m_Pilot) m_Context.SceneView().m_LastView=ViewState();
                m_Context.SetEditorView(view);
                return view;
            }

            static void DrawOutline(ImDrawList& draw,const Ant::Render::RenderCamera& view,
                ImVec2 minimum,ImVec2 size,const EditorBounds& box,const Transform& pose,ImU32 color)
            {
                if(!box.valid) return;
                const auto points=box.Corners();
                std::array<std::optional<ImVec2>,8> corners;
                for(int k=0;k<8;++k)
                    corners[k]=Project(view,minimum,size,pose.TransformPoint(points[k]));
                for(int k=0;k<8;++k)
                    for(int b:{1,2,4}) if(!(k&b) && corners[k] && corners[k|b])
                    {
                        draw.AddLine(*corners[k],*corners[k|b],IM_COL32(0,0,0,125),3.5f);
                        draw.AddLine(*corners[k],*corners[k|b],color,1.5f);
                    }
            }

            EditorSurfaceHit DropHit(const Ray& ray) const
            {
                auto hit=PickEditorSurface(m_Context,ray,m_Far);
                if(!hit.m_Actor.IsValid())
                {
                    const double dz=ray.Direction().Z();
                    const double ground=std::abs(dz)>1.e-5 ? -ray.Origin().Z()/dz : -1;
                    hit.m_Point=ray.PointAt(ground>0 && ground<std::min(m_Far,120.) ? ground : 6.);
                    hit.m_Normal=Vector3::UnitZ();
                }
                return hit;
            }

            void Place(std::string_view token,const Ray& ray,const Ant::Render::RenderCamera& view,
                       ImVec2 minimum,ImVec2 size,bool deliver,bool repeated=false)
            {
                const auto scene=m_Context.GetDocument().GetSceneId();
                const auto revision=m_Context.GetAssetRegistry().GetRevision();
                if(token!=m_DropName || !m_Drop || m_DropScene!=scene || m_DropRegistry!=revision)
                {
                    auto spec=MakePlacement(m_Context,token);
                    if(!spec)
                    {
                        if(deliver || repeated) m_Dialogs.Report(Ant::Status::Failure(spec.GetError()));
                        else ImGui::SetTooltip("%s",spec.GetError().c_str());
                        if(repeated) m_Dialogs.StopPlacement();
                        m_Drop.reset();
                        return;
                    }
                    m_DropName=token;
                    m_Drop=std::move(spec.GetValue());
                    m_DropScene=scene;
                    m_DropRegistry=revision;
                    m_DropAngle=0;
                    m_DropScale=1;
                }
                const auto& io=ImGui::GetIO();
                const bool keys=!io.WantTextInput && !io.KeyAlt && !io.KeySuper &&
                    !ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup);
                if((!deliver || repeated) && keys && !io.KeyCtrl && !m_Flying)
                {
                    if(ImGui::IsKeyPressed(ImGuiKey_R,false))
                        m_DropAngle=std::fmod(m_DropAngle+360+(io.KeyShift?-1:1)*m_Angles[m_AngleIndex],360.);
                    if(m_Drop->geometry)
                    {
                        if(ImGui::IsKeyPressed(ImGuiKey_LeftBracket)) m_DropScale=std::max(.25,m_DropScale-.25);
                        if(ImGui::IsKeyPressed(ImGuiKey_RightBracket)) m_DropScale=std::min(8.,m_DropScale+.25);
                    }
                }
                const auto hit=DropHit(ray);
                const bool snap=m_Snap!=(keys && io.KeyCtrl && (repeated || ImGui::GetDragDropPayload()));
                const double increment=snap?m_GridSteps[m_SnapIndex]:0.;
                const auto pose=m_Drop->Pose(hit.m_Point,hit.m_Normal,increment,
                    m_Dialogs.m_AlignSurface,m_DropAngle,m_DropScale);
                if(deliver)
                {
                    const auto status=m_Drop->Commit(m_Context,pose);
                    if(status && !token.starts_with("asset://") && (m_Dialogs.m_RecentTools.empty() ||
                        token!=m_Dialogs.m_RecentTools.front())) m_Dialogs.RememberTool(std::string(token));
                    m_Dialogs.Report(status);
                    if(!status && repeated) m_Dialogs.StopPlacement();
                    if(!repeated || !status) m_Drop.reset();
                    return;
                }
                DrawPlacementPreview(*ImGui::GetWindowDrawList(),view,minimum,size,*m_Drop,pose,hit,
                    m_Dialogs.m_ShowBounds,repeated,increment,m_DropAngle);
            }

            bool DrawCompass(ImDrawList& draw,ImVec2 minimum,ImVec2 size,bool hovered)
            {
                const ImVec2 center{minimum.x+52,minimum.y+size.y-52};
                const auto mouse=ImGui::GetMousePos();
                const bool interactive=hovered && !m_Drag && !m_Marquee && !m_Dialogs.IsBusy() &&
                    !ImGui::GetDragDropPayload() && !ImGui::GetIO().KeyMods &&
                    std::hypot(mouse.x-center.x,mouse.y-center.y)<=43;
                draw.AddCircleFilled(center,42,IM_COL32(14,17,21,interactive?215:150),48);
                if(interactive) draw.AddCircle(center,42,IM_COL32(220,230,255,100),48);
                const ImU32 colors[]{UI::Red,UI::Lime,UI::Blue};
                const char* names[]{"X","Y","Z"};
                const char* modes[]{"Perspective","Top","Bottom","Front","Back","Left","Right"};
                const Vector3 axes[]{Vector3::UnitX(),Vector3::UnitY(),Vector3::UnitZ()};
                constexpr int toward[]={4,6,1}, away[]={3,5,2};
                struct Tip {ImVec2 end;int axis;int mode;float depth;bool positive;};
                std::array<Tip,6> tips{};
                for(int k=0;k<3;++k)
                {
                    const auto axis=m_Camera.GetRotation().UnrotateVector(axes[k]);
                    const float x=float(axis.X()*31),y=-float(axis.Y()*31);
                    tips[k]={{center.x+x,center.y+y},k,toward[k],float(axis.Z()),true};
                    tips[k+3]={{center.x-x,center.y-y},k,away[k],float(-axis.Z()),false};
                    draw.AddLine(center,tips[k+3].end,(colors[k]&0xffffffu)|IM_COL32(0,0,0,96),1.5f);
                    draw.AddLine(center,tips[k].end,colors[k],2);
                }
                std::ranges::sort(tips,[](const auto& a,const auto& b){return a.depth>b.depth;});
                int hit=-1;
                float nearest=11;
                if(interactive && m_Projection && std::hypot(mouse.x-center.x,mouse.y-center.y)<8.f)
                    hit=0;
                for(const auto& t:tips)
                {
                    if(std::abs(t.depth)>.999f) continue;
                    const float distance=std::hypot(mouse.x-t.end.x,mouse.y-t.end.y);
                    if(interactive && hit!=0 && distance<=nearest) {hit=t.mode;nearest=distance;}
                }
                for(const auto& t:tips)
                {
                    if(std::abs(t.depth)>.999f) continue;
                    const bool hot=t.mode==hit;
                    const ImU32 color=hot?UI::Ink:colors[t.axis];
                    if(t.positive)
                    {
                        draw.AddCircleFilled(t.end,hot?10.f:8.5f,color,20);
                        UI::Text(draw,{t.end.x-4,t.end.y-8},15,UI::Canvas,names[t.axis],true);
                    }
                    else
                    {
                        draw.AddCircleFilled(t.end,hot?7.f:4.f,UI::Canvas,16);
                        draw.AddCircle(t.end,hot?7.f:4.f,color,16,1.5f);
                    }
                }
                if(m_Projection)
                {
                    draw.AddCircleFilled(center,7.f,hit==0?UI::Ink:UI::Surface,16);
                    UI::Icon(draw,UI::Glyph::Camera,center,11,hit==0?UI::Canvas:UI::Ink);
                }
                if(!interactive) return false;
                if(hit>=0)
                {
                    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                    ImGui::SetTooltip("%s view",modes[hit]);
                    if(ImGui::IsMouseClicked(ImGuiMouseButton_Left))
                        SetProjection(m_Projection==hit ? 0 : hit);
                }
                else ImGui::SetTooltip("Click an axis to switch views");
                return true;
            }

            bool ContextMenu(bool hovered,const Ray& ray,const Ant::Render::RenderCamera& view,
                             ImVec2 minimum,ImVec2 size)
            {
                auto& doc=m_Context.GetDocument();
                const auto& io=ImGui::GetIO();
                if(ImGui::IsMouseClicked(ImGuiMouseButton_Right))
                {
                    m_PendingContext=hovered && !io.KeyMods && !ImGui::GetDragDropPayload();
                    m_ContextOrigin=io.MousePos;
                }
                if(m_PendingContext)
                {
                    if(!hovered || io.KeyMods || ImGui::IsMouseDragging(ImGuiMouseButton_Right,3.f) ||
                        std::hypot(io.MousePos.x-m_ContextOrigin.x,io.MousePos.y-m_ContextOrigin.y)>3.f ||
                        ImGui::IsKeyDown(ImGuiKey_A) || ImGui::IsKeyDown(ImGuiKey_D) ||
                        ImGui::IsKeyDown(ImGuiKey_W) || ImGui::IsKeyDown(ImGuiKey_S) ||
                        ImGui::IsKeyDown(ImGuiKey_Q) || ImGui::IsKeyDown(ImGuiKey_E)) m_PendingContext=false;
                    if(m_PendingContext && ImGui::IsMouseReleased(ImGuiMouseButton_Right))
                    {
                        m_PendingContext=false;
                        m_ContextRay=ray;
                        const auto hit=PickEditorSurface(m_Context,ray,m_Far,false);
                        if(hit.m_Actor.IsValid())
                        {
                            auto& selection=m_Context.GetSelection();
                            const auto others=selection.GetAdditionalActors();
                            if(hit.m_Actor!=selection.GetSelectedActor() && std::ranges::find(others,hit.m_Actor)==others.end())
                                selection.SetSelectedActor(hit.m_Actor);
                        }
                        ImGui::OpenPopup("Viewport actions");
                    }
                }
                if(!m_ContextRay || !ImGui::BeginPopup("Viewport actions")) return false;
                const auto ids=doc.GetSelectedActorIds();
                const bool editable=m_Context.CanEditSelection() && !ids.empty();
                const auto actor=doc.GetSelectedActorId();
                const auto* selected=m_Context.GetWorld().GetSceneObjectRegistry().ResolveActor(actor).m_Actor;
                if(selected)
                {
                    if(ids.size()==1) ImGui::TextUnformatted(selected->GetDebugLabel().c_str());
                    else ImGui::Text("%zu actors selected",ids.size());
                    ImGui::Separator();
                    if(ImGui::MenuItem("Frame selection","F")) m_Dialogs.m_FocusActor=true;
                    if(selected->GetComponent<Ant::Scene::CameraComponent>() && ids.size()==1 &&
                        ImGui::MenuItem("Pilot camera",m_Dialogs.m_Bindings.Label(EditorAction::Pilot),false,editable))
                        m_Dialogs.m_StartPilot=0;
                    if(selected->GetComponent<Ant::Scene::StaticMeshComponent>() &&
                       ImGui::MenuItem("Paint with surface material"))
                        m_Dialogs.Paint(PickedMaterial(m_Context,PickEditorSurface(m_Context,*m_ContextRay,m_Far)));
                    if(ImGui::MenuItem("Rename","F2",false,editable && ids.size()==1))
                        {m_Dialogs.m_FullViewport=false; m_Dialogs.m_RenameSelected=true;}
                    if(ImGui::MenuItem("Move to folder...","Ctrl+G",false,editable))
                        {m_Dialogs.m_FullViewport=false;m_Dialogs.m_RequestFolder=true;}
                    if(ImGui::MenuItem("Drop to surface","End",false,editable)) m_Dialogs.Report(SnapSelectionToFloor(m_Context));
                    if(ImGui::MenuItem("Hide in editor","H")) m_Context.SceneView().m_Hidden.insert(ids.begin(),ids.end());
                    if(ImGui::MenuItem("Copy actors","Ctrl+C")) m_Dialogs.CopyActors();
                    if(ImGui::MenuItem("Cut actors","Ctrl+X",false,editable)) m_Dialogs.CopyActors(true);
                    if(ImGui::MenuItem("Duplicate","Ctrl+D",false,editable)) m_Dialogs.Report(doc.DuplicateActors(ids));
                    if(ImGui::MenuItem("Delete","Del",false,editable)) m_Dialogs.Report(doc.DeleteActors(ids));
                }
                if(ImGui::MenuItem(m_Context.SceneView().Isolated()?"Restore visibility":"Isolate selection","Shift+H",
                    false,!ids.empty() || m_Context.SceneView().Isolated()))
                    m_Dialogs.Report(m_Context.ToggleIsolation());
                if(!m_Context.SceneView().m_Hidden.empty() && ImGui::MenuItem("Reveal all","Ctrl+H"))
                    m_Context.SceneView().RevealAll();
                ImGui::SeparatorText("At cursor");
                if(doc.ClipboardCount() && ImGui::MenuItem("Paste actors here"))
                    m_Dialogs.Report(doc.PasteActors(DropHit(*m_ContextRay).m_Point));
                if(!m_Dialogs.m_RecentTools.empty())
                {
                    const auto recent=m_Dialogs.m_RecentTools.front();
                    if(ImGui::MenuItem(("Place "+recent).c_str())) Place(recent,*m_ContextRay,view,minimum,size,true);
                }
                if(ImGui::BeginMenu("Place actor here"))
                {
                    std::string_view previous;
                    for(const auto& item:PlacementTools())
                    {
                        if(previous!=item.category){previous=item.category;ImGui::SeparatorText(item.category);}
                        if(ImGui::MenuItem(item.name)) Place(item.name,*m_ContextRay,view,minimum,size,true);
                    }
                    ImGui::EndMenu();
                }
                if(ImGui::MenuItem("Save view as bookmark"))
                {
                    auto& bookmarks=m_Context.SceneView().m_Bookmarks;
                    const auto first=std::ranges::find_if(bookmarks,[](const auto& b){return !b;});
                    if(first!=bookmarks.end()) StoreBookmark(static_cast<int>(first-bookmarks.begin()));
                    else m_Dialogs.Report(Ant::Status::Failure("All bookmark slots are in use. Replace one from the camera menu."));
                }
                ImGui::EndPopup();
                return true;
            }

            struct Stroke
            {
                Guid scene;
                std::uint64_t revision=0;
                Asset::AssetReference material;
                std::vector<SceneObjectId> targets;
            };
            std::optional<Stroke> m_Stroke;
            struct SurfaceCache
            {
                Guid scene;
                std::uint64_t revision=0;
                Vector3 eye,direction;
                EditorSurfaceHit surface;
            };
            std::optional<SurfaceCache> m_HoveredSurface;

            void DrawMaterialTool(ImDrawList& draw,const Ant::Render::RenderCamera& view,
                                  const Ray& ray,ImVec2 minimum,ImVec2 size,bool hovered)
            {
                using namespace UI;
                const auto& io=ImGui::GetIO();
                auto& doc=m_Context.GetDocument();
                const auto& world=m_Context.GetWorld();
                const auto scene=doc.GetSceneId();
                const auto revision=world.GetMutationRevision();
                auto& material=m_Dialogs.m_PaintMaterial;
                if(m_Stroke && (m_Stroke->scene!=scene || m_Stroke->revision!=revision ||
                               m_Stroke->material!=material || ImGui::GetDragDropPayload()))
                    m_Stroke.reset();
                const bool sample=!material.IsValid() || (io.KeyCtrl && !m_Stroke);
                const float w=std::min(size.x-18,468.f);
                const ImVec2 a{minimum.x+(size.x-w)*.5f,minimum.y+size.y-68};
                const bool hitBadge=io.MousePos.x>=a.x && io.MousePos.x<=a.x+w &&
                    io.MousePos.y>=a.y && io.MousePos.y<=a.y+54;
                const bool aiming=hovered && !hitBadge && !io.KeyAlt && !m_Flying &&
                    !m_Panning && !ImGui::GetDragDropPayload();
                const auto& registry=world.GetSceneObjectRegistry();
                EditorSurfaceHit hit;
                if(aiming)
                {
                    auto& cache=m_HoveredSurface;
                    if(!cache || cache->scene!=scene || cache->revision!=revision ||
                       !cache->eye.Equals(ray.Origin(),1.e-8) || !cache->direction.Equals(ray.Direction(),1.e-9) ||
                       ImGui::IsMouseClicked(0) || !m_Context.SceneView().m_Hidden.empty())
                        cache=SurfaceCache{scene,revision,ray.Origin(),ray.Direction(),PickEditorSurface(m_Context,ray,m_Far)};
                    hit=cache->surface;
                }
                const auto target=registry.ResolveComponent(hit.m_Component);
                const bool valid=target.IsResolved() && target.m_Actor;
                const bool unlocked=valid && m_Context.SceneView().Editable(target.m_Actor->GetSceneObjectId());
                if(aiming && ImGui::IsMouseClicked(0) && valid)
                {
                    if(sample)
                    {
                        auto sampled=PickedMaterial(m_Context,hit);
                        if(sampled.IsValid()) material=std::move(sampled);
                        else m_Dialogs.m_Notification="No material asset on this surface";
                    }
                    else if(unlocked) m_Stroke=Stroke{scene,revision,material,{}};
                }
                if(m_Stroke && valid && (ImGui::IsMouseDown(0) || ImGui::IsMouseReleased(0)) &&
                   std::ranges::find(m_Stroke->targets,hit.m_Component)==m_Stroke->targets.end())
                    m_Stroke->targets.push_back(hit.m_Component);

                const auto drawMesh=[&](SceneObjectId id,ImU32 color) {
                    auto resolved=registry.ResolveComponent(id);
                    const auto* mesh=dynamic_cast<const Scene::StaticMeshComponent*>(resolved.m_Component);
                    if(!mesh) return;
                    const auto data=m_Context.GetAssetManager().ResolveStaticMesh(mesh->GetLoadedStaticMeshHandle());
                    if(!data) return;
                    const auto& box=data->GetLocalBounds();
                    DrawOutline(draw,view,minimum,size,{box.Origin(),box.BoxExtent().Cast<double>(),true},
                                mesh->GetWorldTransform(),color);
                };
                if(m_Stroke)
                    for(const auto id:m_Stroke->targets) drawMesh(id,Sea);
                if(valid)
                {
                    const auto color=sample?Blue:unlocked?Amber:Red;
                    drawMesh(hit.m_Component,color);
                    draw.AddCircle(io.MousePos,12,color,24,2);
                    if(!sample && !unlocked) ImGui::SetTooltip("Locked mesh");
                }
                const auto at=[&](float x,float y){return ImVec2{a.x+x,a.y+y};};
                draw.AddRectFilled(a,at(w,54),IM_COL32(15,19,25,242),6);
                draw.AddRect(a,at(w,54),Hairline,6);
                Icon(draw,sample?Glyph::Locate:Glyph::Brush,at(23,27),21,sample?Blue:Violet);
                std::string label="Sample a material";
                if(material.IsValid() && !sample)
                {
                    const auto path=material.GetAssetPath().ToString();
                    label=path.substr(path.find_last_of('/')+1);
                    if(m_Stroke) label+="    /    "+std::to_string(m_Stroke->targets.size())+" meshes";
                }
                Text(draw,at(47,7),17,Ink,label.c_str(),true,w-101);
                const char* help=sample?"Click a mesh to pick its material":w>355?
                    "Drag to apply     Ctrl + click to sample     Release to commit":"Drag to apply     Ctrl + click to sample";
                Text(draw,at(47,28),15,Caption,help,false,w-55);
                Keycap(draw,at(w-46,7),"Esc",36);
                // No document mutation takes place until release. Cancellation,
                // focus loss and a changed world discard the pending group.
                if(m_Stroke && !ImGui::IsMouseDown(0))
                {
                    auto stroke=std::exchange(m_Stroke,std::nullopt);
                    if(aiming && ImGui::IsMouseReleased(0) && !stroke->targets.empty())
                    {
                        auto result=doc.AssignMaterial(stroke->targets,stroke->material);
                        if(!result) m_Dialogs.Report(result);
                        else m_Dialogs.m_Notification="Material applied to "+std::to_string(stroke->targets.size())+
                            (stroke->targets.size()==1?" mesh":" meshes");
                        m_HoveredSurface.reset();
                    }
                }
            }

            void HandleViewport(ImVec2 minimum, ImVec2 size,bool blocked)
            {
                const auto mouse = ImGui::GetMousePos();
                const bool hovered = !blocked && ImGui::IsItemHovered();
                const auto view = UpdateCamera(size, hovered);
                const auto& world = m_Context.GetWorld();
                auto& doc = m_Context.GetDocument();
                const auto primary = doc.GetSelectedActorId();
                auto& draw = *ImGui::GetWindowDrawList();
                draw.PushClipRect(minimum, ImVec2(minimum.x + size.x, minimum.y + size.y), true);
                m_Context.SetOutlineSelection(!m_GameView && m_OutlineSelection);
                if (!m_GameView && m_Grid && (m_Projection || m_Context.GetLightingView()!=Ant::Render::LightingDebugView::Lit))
                    DrawEditorGrid(draw,view,minimum,size,m_Projection!=0,m_Pivot,m_OrthoHeight);
                if (!m_GameView)
                {
                    DrawColliders(draw,view,minimum,size);
                    if(!m_Drag && m_SelectionBounds) for(auto id:doc.GetSelectedActorIds())
                    {
                        const auto* actor=world.GetSceneObjectRegistry().ResolveActor(id).m_Actor;
                        if(!actor || m_Context.SceneView().m_Hidden.contains(id)) continue;
                        if(m_Context.GetSelection().GetAdditionalActors().empty() && !actor->GetComponent<Ant::Scene::StaticMeshComponent>()) continue;
                        DrawOutline(draw,view,minimum,size,ActorBounds(m_Context,actor->GetHandle()),
                            Transform::Identity(),id==primary?UI::Amber:UI::Blue);
                    }
                }
                const bool onPath=!m_GameView && m_Dialogs.m_MotionPath && !m_Drag &&
                    m_Trail.Draw(m_Context.Timeline(),view,draw,minimum,size,hovered && !m_Dialogs.IsBusy() &&
                        !ImGui::GetIO().KeyMods && !ImGui::GetDragDropPayload() && !m_Panning && !m_Flying && !m_Orbit);
                const bool compass=!m_GameView && m_Axes && size.x>150 && size.y>130 &&
                    DrawCompass(draw,minimum,size,hovered);
                draw.PopClipRect();
                if(ImGui::IsKeyPressed(ImGuiKey_Escape))
                {
                    m_Marquee.reset(); m_Drop.reset();
                    if(!ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup)) m_Dialogs.StopPlacement();
                    m_Stroke.reset();m_Dialogs.m_Painting=false;
                    if(auto payload=ImGui::GetDragDropPayload();payload && (payload->IsDataType("ANT_PLACE") ||
                       payload->IsDataType("ANT_MATERIAL"))) m_CancelledDrop=true;
                }
                if (m_Dialogs.IsBusy() || (doc.IsTransactionActive() != m_Drag.has_value()) || ImGui::IsKeyPressed(ImGuiKey_Escape) ||
                    (m_Drag && (m_Drag->m_Primary != primary || m_Drag->m_Revision != world.GetMutationRevision())))
                {
                    EndDrag();
                    return;
                }
                if(compass || onPath) {if(ImGui::IsMouseReleased(0)) m_Stroke.reset();return;}
                const auto ray = MakeRay(view, minimum, size, mouse);
                if(m_Dialogs.m_Painting && !m_Drag)
                {
                    draw.PushClipRect(minimum,{minimum.x+size.x,minimum.y+size.y},true);
                    DrawMaterialTool(draw,view,ray,minimum,size,hovered);
                    draw.PopClipRect();
                    return;
                }
                if(!m_Dialogs.m_StampTool.empty() && !m_Drag && !ImGui::GetDragDropPayload())
                {
                    m_Marquee.reset();
                    m_PendingContext=false;
                    const auto& io=ImGui::GetIO();
                    if(m_Orbit || m_Panning || m_Dollying || m_Flying || io.KeyAlt || io.WantTextInput ||
                        ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup)) return;
                    if(!m_Drop || m_DropName!=m_Dialogs.m_StampTool) m_StampPosition={.6f,.63f};
                    if(hovered) m_StampPosition={(mouse.x-minimum.x)/size.x,(mouse.y-minimum.y)/size.y};
                    const auto anchor=ImVec2(minimum.x+size.x*m_StampPosition.x,minimum.y+size.y*m_StampPosition.y);
                    const auto cursor=hovered?ray:MakeRay(view,minimum,size,anchor);
                    const bool deliver=hovered && !blocked && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
                    if(hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                    Place(m_Dialogs.m_StampTool,cursor,view,minimum,size,deliver,true);
                    return;
                }
                if(!m_Drag && ContextMenu(hovered,ray,view,minimum,size)) return;
                if(m_Drag)
                {
                    draw.PushClipRect(minimum,{minimum.x+size.x,minimum.y+size.y},true);
                    DrawDragPreview(draw,view,minimum,size,ray);
                    draw.PopClipRect();
                    return;
                }
                if(!m_Dialogs.m_PlaceRequest.empty())
                {
                    const auto request=std::exchange(m_Dialogs.m_PlaceRequest,{});
                    const auto centreRay=MakeRay(view,minimum,size,{minimum.x+size.x*.5f,minimum.y+size.y*.5f});
                    Place(request,centreRay,view,minimum,size,true);
                    return;
                }
                if(!ImGui::GetDragDropPayload()) {m_Drop.reset();m_CancelledDrop=false;}
                if(m_CancelledDrop) return;
                if (ImGui::BeginDragDropTarget())
                {
                    if(const auto* payload=ImGui::AcceptDragDropPayload("ANT_PLACE",
                        ImGuiDragDropFlags_AcceptBeforeDelivery|ImGuiDragDropFlags_AcceptNoDrawDefaultRect))
                    {
                        if(payload->DataSize>1)
                            Place(std::string_view(static_cast<const char*>(payload->Data),payload->DataSize-1),
                                ray,view,minimum,size,payload->IsDelivery());
                        ImGui::EndDragDropTarget();
                        return;
                    }
                    if (const auto* payload = ImGui::AcceptDragDropPayload("ANT_MATERIAL"))
                    {
                        const auto target = PickEditorSurface(m_Context, ray, m_Far,false);
                        if (target.m_Component.IsValid() && payload->DataSize > 1)
                            m_Dialogs.Report(doc.SetProperty(target.m_Component, "Material",
                                Ant::Reflection::PropertyValue::FromAssetReference(
                                    std::string(static_cast<const char*>(payload->Data), payload->DataSize - 1))));
                    }
                    ImGui::EndDragDropTarget();
                }

                draw.PushClipRect(minimum, ImVec2(minimum.x + size.x, minimum.y + size.y), true);
                const auto* actor = world.GetSceneObjectRegistry().ResolveActor(primary).m_Actor;
                if(hovered && !m_Drag && ImGui::GetIO().KeyShift && !ImGui::GetIO().KeyAlt &&
                    ImGui::IsMouseClicked(ImGuiMouseButton_Left)) m_Marquee=mouse;
                if(m_Marquee)
                {
                    const auto a=*m_Marquee;
                    const ImVec2 lo{std::min(a.x,mouse.x),std::min(a.y,mouse.y)};
                    const ImVec2 hi{std::max(a.x,mouse.x),std::max(a.y,mouse.y)};
                    draw.AddRectFilled(lo,hi,IM_COL32(44,126,247,49));
                    draw.AddRect(lo,hi,UI::Accent);
                    if(!ImGui::IsMouseDown(ImGuiMouseButton_Left))
                    {
                        m_Marquee.reset();
                        auto& selection=m_Context.GetSelection();
                        if(hi.x-lo.x<4 && hi.y-lo.y<4)
                        {
                            auto hit=PickEditorSurface(m_Context,ray,m_Far,false);
                            if(hit.m_Actor.IsValid()) selection.ToggleSelectedActor(hit.m_Actor);
                        }
                        else
                        {
                            std::vector<Ant::Scene::ActorHandle> selected;
                            auto& state=m_Context.SceneView();
                            world.ForEachActor([&](const Ant::Scene::Actor& item) {
                                if(!state.Editable(item.GetSceneObjectId())) return;
                                const auto pivot=Project(view,minimum,size,item.GetActorLocation());
                                if(pivot && pivot->x>=lo.x && pivot->x<=hi.x && pivot->y>=lo.y && pivot->y<=hi.y)
                                    selected.push_back(item.GetHandle());
                            });
                            if(selected.empty()) selection.Clear();
                            else
                            {
                                auto last=selected.back();selected.pop_back();
                                selection.SetSelectedActors(last,std::move(selected));
                            }
                        }
                    }
                    draw.PopClipRect();
                    return;
                }
                Ant::Scene::ActorHandle iconHit;
                if(!m_GameView && m_ActorIcons)
                {
                    const auto& state=m_Context.SceneView();
                    world.ForEachActor([&](const Ant::Scene::Actor& item){
                        using namespace Ant::Scene;
                        if(!state.Editable(item.GetSceneObjectId())) return;
                        const auto pos=Project(view,minimum,size,item.GetActorLocation());
                        if(!pos || pos->x<minimum.x || pos->x>minimum.x+size.x ||
                            pos->y<minimum.y || pos->y>minimum.y+size.y) return;
                        const bool camera=item.GetComponent<CameraComponent>()!=nullptr;
                        const bool sky=item.GetComponent<SkyLightComponent>()!=nullptr;
                        const bool directional=item.GetComponent<DirectionalLightComponent>()!=nullptr;
                        if(!camera && !sky && !directional && !item.GetComponent<PointLightComponent>()) return;
                        const bool over=hovered && std::hypot(mouse.x-pos->x,mouse.y-pos->y)<14.f;
                        const bool chosen=item.GetSceneObjectId()==primary;
                        const auto tint=camera||sky?UI::Blue:UI::Amber;
                        draw.AddCircleFilled(*pos,13,over||chosen?UI::Selection:IM_COL32(13,17,22,179),20);
                        UI::Icon(draw,camera?UI::Glyph::Camera:sky?UI::Glyph::Sky:
                            directional?UI::Glyph::Sun:UI::Glyph::Bulb,*pos,16,chosen?UI::Ink:tint);
                        if(over)
                        {
                            iconHit=item.GetHandle();
                            ImGui::SetTooltip("%s",item.GetDebugLabel().c_str());
                        }
                    });
                }
                const bool click=hovered && !m_Flying && !ImGui::GetIO().KeyAlt && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
                const bool showingPath=m_Dialogs.m_MotionPath && m_Context.Timeline().IsOpen() && m_Trail.Bounds().valid;
                if (!m_GameView && !showingPath && !m_Drag && m_Tool != 0 && actor && actor->GetRootComponent() && m_Context.CanEditSelection())
                    DrawGizmo(draw, view, minimum, size, *actor, ray, mouse, click);
                if (click && !m_Drag)
                {
                    auto hit = PickEditorSurface(m_Context, ray, m_Far,false);
                    if(iconHit.IsValid()) hit.m_Actor=iconHit;
                    if(hit.m_Actor.IsValid() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) m_Dialogs.m_FocusActor=true;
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

            struct ColliderLines
            {
                Ant::Scene::WorldColliderBox box;
                ImU32 color;
                std::vector<SceneObjectId> owners;
            };
            std::vector<ColliderLines> m_ColliderBoxes;
            std::vector<std::pair<SceneObjectId,std::string>> m_ColliderErrors;
            Ant::Guid m_ColliderScene;
            std::uint64_t m_ColliderRevision=0,m_ColliderSelection=0,m_ColliderPreview=0;
            std::vector<Ant::Scene::ActorHandle> m_ColliderOwners;
            bool m_PreviousAll=false,m_PreviousMeshes=false,m_PreviewedBoxes=false;

            void UpdateColliders()
            {
                using namespace Ant::Scene;
                const auto& world=m_Context.GetWorld();
                const auto& selection=m_Context.GetSelection();
                const auto entries=m_Context.GetTransformPreview();
                const auto scene=m_Context.GetDocument().GetSceneId();
                const bool sameTargets=m_ColliderScene==scene && m_ColliderRevision==world.GetMutationRevision() &&
                    m_PreviousAll==m_ShowAllColliders && m_PreviousMeshes==m_ShowMeshColliders &&
                    (m_ShowAllColliders || m_ColliderSelection==selection.Revision());
                if(sameTargets && m_PreviewedBoxes==!entries.empty() &&
                   m_ColliderPreview==m_Context.PreviewGeneration()) return;
                if(!sameTargets)
                {
                    m_ColliderScene=scene;
                    m_ColliderRevision=world.GetMutationRevision();
                    m_ColliderSelection=selection.Revision();
                    m_PreviousAll=m_ShowAllColliders;
                    m_PreviousMeshes=m_ShowMeshColliders;
                    m_ColliderOwners.clear();
                    const auto include=[&](const Actor& actor){
                        if(!m_ShowAllColliders && !m_ShowMeshColliders && actor.GetComponent<StaticMeshComponent>()) return;
                        if(actor.GetComponent<BoxColliderComponent>()) m_ColliderOwners.push_back(actor.GetHandle());
                    };
                    if(m_ShowAllColliders) world.ForEachActor(include);
                    else
                    {
                        if(const auto* actor=world.ResolveActor(selection.GetSelectedActor())) include(*actor);
                        for(auto handle:selection.GetAdditionalActors())
                            if(const auto* actor=world.ResolveActor(handle)) include(*actor);
                    }
                }
                m_ColliderPreview=m_Context.PreviewGeneration();
                m_PreviewedBoxes=!entries.empty();
                m_ColliderBoxes.clear();
                m_ColliderErrors.clear();
                if(m_ColliderOwners.empty()) return;
                std::unordered_map<std::uint32_t,const Transform*> preview;
                preview.reserve(entries.size());
                for(const auto& entry:entries) preview.emplace(entry.m_Actor.m_Index,&entry.m_Transform);

                // Multiple actors can own precisely the same outline. Keep the
                // complete owner set so hiding any subset is still correct.
                std::map<std::array<double,13>,std::size_t> unique;
                const auto append=[&](const Actor& actor){
                    const auto pose=preview.find(actor.GetHandle().m_Index);
                    actor.ForEachComponent([&](const ActorComponent& component){
                        const auto* collider=dynamic_cast<const BoxColliderComponent*>(&component);
                        if(!collider) return;
                        const auto resolved=pose==preview.end() ? ResolveBoxCollider(*collider) :
                            ResolveBoxCollider(collider->GetSettings(),
                                Ant::Render::PreviewPose(*collider,actor.GetRootComponent(),pose->second).ToMatrixWithScale(),
                                pose->second->GetLocation());
                        if(!resolved)
                        {
                            m_ColliderErrors.emplace_back(actor.GetSceneObjectId(),FormatBoxColliderDiagnostic(
                                actor.GetSceneObjectId(),collider->GetSceneObjectId(),resolved.GetError()));
                            return;
                        }
                        const auto kind=collider->GetSettings().m_Kind;
                        const ImU32 color=!collider->IsActive()? IM_COL32(160,160,160,160) :
                            kind==CollisionKind::Trigger ? IM_COL32(110,240,120,225) :
                            kind==CollisionKind::Interact ? IM_COL32(95,190,255,225) : IM_COL32(255,165,50,225);
                        const auto& box=resolved.GetValue();
                        const auto& c=box.m_Center;
                        const auto& [u,v,w]=box.m_HalfAxes;
                        const std::array key{c.X(),c.Y(),c.Z(),u.X(),u.Y(),u.Z(),v.X(),v.Y(),v.Z(),
                                             w.X(),w.Y(),w.Z(),static_cast<double>(color)};
                        const auto [it,fresh]=unique.emplace(key,m_ColliderBoxes.size());
                        if(fresh) m_ColliderBoxes.push_back({box,color,{}});
                        m_ColliderBoxes[it->second].owners.push_back(actor.GetSceneObjectId());
                    });
                };
                for(auto handle:m_ColliderOwners)
                    if(const auto* actor=world.ResolveActor(handle)) append(*actor);
            }

            void DrawColliders(ImDrawList& draw,const Ant::Render::RenderCamera& view,ImVec2 minimum,ImVec2 size)
            {
                UpdateColliders();
                if(m_ColliderBoxes.empty() && m_ColliderErrors.empty()) return;
                const auto& hidden=m_Context.SceneView().m_Hidden;
                auto label=ImVec2(minimum.x+8,minimum.y+size.y-ImGui::GetTextLineHeightWithSpacing()-6);
                for(const auto& [actor,message]:m_ColliderErrors)
                    if(!hidden.contains(actor))
                    {
                        draw.AddText(label,IM_COL32(255,130,100,255),message.c_str());
                        label.y-=ImGui::GetTextLineHeightWithSpacing();
                    }
                std::array<Ant::Math::Plane,6> planes;
                std::size_t count=0;
                const auto& vp=view.m_ViewProjectionMatrix;
                if(vp.GetFrustumLeftPlane(planes[count])) ++count;
                if(vp.GetFrustumRightPlane(planes[count])) ++count;
                if(vp.GetFrustumTopPlane(planes[count])) ++count;
                if(vp.GetFrustumBottomPlane(planes[count])) ++count;
                if(vp.GetFrustumNearPlane(planes[count])) ++count;
                if(vp.GetFrustumFarPlane(planes[count])) ++count;
                for(const auto& item:m_ColliderBoxes)
                {
                    if(!hidden.empty() && std::ranges::all_of(item.owners,[&](auto id){return hidden.contains(id);})) continue;
                    const auto& box=item.box;
                    bool outside=false;
                    for(std::size_t n=0;n<count;++n)
                    {
                        const auto normal=planes[n].Normal();
                        const auto& [a,b,c]=box.m_HalfAxes;
                        const auto support=std::abs(normal.Dot(a))+std::abs(normal.Dot(b))+std::abs(normal.Dot(c));
                        if(planes[n].SignedDistanceTo(box.m_Center)<-support) {outside=true;break;}
                    }
                    if(outside) continue;
                    for(std::size_t corner=0;corner<8;++corner)
                        for(const auto edge:{1u,2u,4u})
                            if(!(corner&edge))
                                DrawColliderEdge(draw,view,minimum,size,box.Corner(corner),box.Corner(corner|edge),item.color);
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
                // Anchor the handle size in pixels, including in orthographic views.
                const auto depth=view.m_ViewMatrix.TransformPoint(origin).Z();
                const double frustum=m_Projection ? m_OrthoHeight : 2.*depth*std::tan(m_Fov*std::numbers::pi/360.);
                const double scale=frustum*std::clamp(size.y*.15f,42.f,86.f)/size.y;
                if(!(scale>0)) return;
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
                        if(m_Projection && std::abs(axes[a].Dot(ray.Direction()))<.0001) continue;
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
                    const auto dx=endpoint->x-start->x,dy=endpoint->y-start->y;
                    const auto length=std::hypot(dx,dy);
                    if(length<6.f) continue;
                    const float distance = DistanceToSegment(mouse, *start, *endpoint);
                    const auto color=distance<8.f?UI::Amber:colors[a];
                    const auto ux=dx/length,uy=dy/length;
                    const auto end=ImVec2(endpoint->x-ux*4,endpoint->y-uy*4);
                    draw.AddLine(*start,end,IM_COL32(10,14,18,150),5.f);
                    draw.AddLine(*start,end,color,2.6f);
                    if(m_Tool==1)
                        draw.AddTriangleFilled(*endpoint,{end.x-ux*5-uy*5,end.y-uy*5+ux*5},
                            {end.x-ux*5+uy*5,end.y-uy*5-ux*5},color);
                    else draw.AddRectFilled({endpoint->x-5,endpoint->y-5},{endpoint->x+5,endpoint->y+5},color,1);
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
                        if(std::abs((p1->x-p0->x)*(p3->y-p0->y)-(p1->y-p0->y)*(p3->x-p0->x))<6) continue;
                        draw.AddQuadFilled(*p0,*p1,*p2,*p3,IM_COL32(230,235,242,108));
                        draw.AddQuad(*p0,*p1,*p2,*p3,IM_COL32(240,246,255,200),1.f);
                        const auto hit = RayPlane(ray, origin, axes[a].Cross(axes[b]));
                        if (!hit) continue;
                        const auto offset = (*hit - origin) / scale;
                        const auto u = axes[a].Dot(offset), v = axes[b].Dot(offset);
                        if (u >= 0.24 && u <= 0.44 && v >= 0.24 && v <= 0.44)
                        { first = a; second = b; }
                    }
                }
                if(m_Tool!=2) draw.AddCircleFilled(*start,3.f,UI::Ink);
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
                    origin, *hit, normal, u, v, m_Tool, scale, first, second, {}, {}};
                drag.m_Originals.reserve(m_Context.GetSelection().GetAdditionalActors().size()+1);
                drag.m_Originals.push_back({actor.GetSceneObjectId(), transform});
                for (auto handle : m_Context.GetSelection().GetAdditionalActors())
                    if (const auto* selected = m_Context.GetWorld().ResolveActor(handle); selected && selected->GetRootComponent())
                        drag.m_Originals.push_back({selected->GetSceneObjectId(), selected->GetActorTransform()});
                const auto status=m_Context.GetDocument().BeginTransformGesture();
                if(!status) {m_Dialogs.Report(status);return;}
                m_Drag.emplace(std::move(drag));
            }

            static std::optional<Vector3> RayPlane(const Ray& ray, Vector3 origin, Vector3 normal)
            {
                const auto distance = normal.Dot(ray.Direction());
                if (std::abs(distance) < 1e-5) return std::nullopt;
                const auto amount = (origin - ray.Origin()).Dot(normal) / distance;
                return amount >= 0 ? std::optional<Vector3>(ray.PointAt(amount)) : std::nullopt;
            }

            void EndDrag()
            {
                if(!m_Drag) return;
                m_Drag.reset();
                m_Context.SetTransformPreview({});
                auto& doc=m_Context.GetDocument();
                if(doc.IsTransformGestureActive()) m_Dialogs.Report(doc.CancelTransaction());
            }

            void DrawDragPreview(ImDrawList& draw, const Ant::Render::RenderCamera& view,
                                 ImVec2 minimum, ImVec2 size, const Ray& ray)
            {
                auto& drag = *m_Drag;
                const auto hit = RayPlane(ray, drag.m_Origin, drag.m_Normal);
                if (!hit)
                {
                    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) EndDrag();
                    return;
                }
                const bool snapToGrid=m_Snap!=ImGui::GetIO().KeyCtrl;
                const auto snap=[&](double value,double step) {
                    return snapToGrid?std::round(value/step)*step:value;
                };
                const auto change=*hit-drag.m_Start;
                const double unit=drag.m_Tool==3?drag.m_UnitScale*.1:m_GridSteps[m_SnapIndex];
                const double first=snap(change.Dot(drag.m_First),unit);
                const double second=snap(change.Dot(drag.m_Second),unit);
                double angle=0;
                if(drag.m_Tool==2)
                {
                    const auto from=(drag.m_Start-drag.m_Origin).Normalized();
                    const auto to=(*hit-drag.m_Origin).Normalized();
                    angle=snap(std::atan2(drag.m_First.Dot(from.Cross(to)),from.Dot(to))*180.0/std::numbers::pi,
                        m_Angles[m_AngleIndex]);
                }
                const std::array<double,2> delta=drag.m_Tool==2?std::array{angle,0.}:std::array{first,second};
                const bool changed=delta[0]!=0 || delta[1]!=0;
                auto& edits=drag.m_Current;
                const bool rebuild=!drag.m_Delta || *drag.m_Delta!=delta;
                const double u=std::max(-.99,first/drag.m_UnitScale);
                const double v=std::max(-.99,second/drag.m_UnitScale);
                if(rebuild)
                {
                    // Rebase each gesture on its press pose. Keep the buffer
                    // and the submitted preview alive across identical snaps.
                    drag.m_Delta=delta;
                    edits=drag.m_Originals;
                    if(drag.m_Tool==1)
                    {
                        const auto translation=drag.m_First*first+drag.m_Second*second;
                        for(auto& edit:edits)
                            edit.m_Transform.SetLocation(edit.m_Transform.GetLocation()+translation);
                    }
                    else if(drag.m_Tool==2 && changed)
                    {
                        const auto rotation=Quaternion::FromAxisAngleDegrees(drag.m_First,angle);
                        for(auto& edit:edits)
                        {
                            auto& pose=edit.m_Transform;
                            pose.SetLocation(drag.m_Origin+rotation.RotateVector(pose.GetLocation()-drag.m_Origin));
                            pose.SetRotation((rotation*pose.GetRotation()).Normalized());
                        }
                    }
                    else if(drag.m_Tool==3 && changed)
                    {
                        const auto scaleAlong=[&](Vector3 d) {
                            return d+drag.m_First*(d.Dot(drag.m_First)*u)+drag.m_Second*(d.Dot(drag.m_Second)*v);
                        };
                        const auto x=scaleAlong(Vector3::UnitX()),y=scaleAlong(Vector3::UnitY()),z=scaleAlong(Vector3::UnitZ());
                        const Matrix4x4 basis(x.X(),x.Y(),x.Z(),0,y.X(),y.Y(),y.Z(),0,z.X(),z.Y(),z.Z(),0,0,0,0,1);
                        for(auto& edit:edits)
                        {
                            auto& pose=edit.m_Transform;
                            const auto offset=pose.GetLocation()-drag.m_Origin;
                            pose=Transform::FromMatrix(pose.ToMatrixWithScale()*basis);
                            pose.SetLocation(drag.m_Origin+scaleAlong(offset));
                        }
                    }
                }

                if(ImGui::IsMouseDown(ImGuiMouseButton_Left))
                {
                    if(rebuild || m_Context.GetTransformPreview().size()!=edits.size())
                        m_Context.SetTransformPreview(edits);
                    // The actual meshes preview every selected transform.
                    // A single handle and readout keep large selections legible.
                    const auto& pose=edits.front().m_Transform;
                    if(const auto pointer=Project(view,minimum,size,pose.GetLocation()))
                    {
                        constexpr auto tint=IM_COL32(250,225,100,230);
                        if(drag.m_Tool==1 && changed)
                            if(const auto start=Project(view,minimum,size,drag.m_Origin))
                            {
                                draw.AddCircle(*start,5,UI::Caption,16,1.5f);
                                draw.AddLine(*start,*pointer,IM_COL32(255,255,255,171),1.5f);
                            }
                        draw.AddCircleFilled(*pointer,6,tint);
                        const auto basis=pose.ToMatrixWithScale();
                        for(const auto axis:{Vector3::UnitX(),Vector3::UnitY(),Vector3::UnitZ()})
                            if(const auto end=Project(view,minimum,size,pose.GetLocation()+
                                basis.TransformVector(axis)*drag.m_UnitScale))
                                draw.AddLine(*pointer,*end,IM_COL32(250,225,100,210),2.f);
                    }
                    char readout[136]{};
                    const char* suffix=drag.m_Tool==1?"m":drag.m_Tool==2?"deg":"x";
                    const auto amount=drag.m_Tool==3?1.+u:delta[0];
                    if(drag.m_SecondaryAxis>=0)
                        std::snprintf(readout,sizeof readout,"%c  %.3f %s     %c  %.3f %s",
                            'X'+drag.m_PrimaryAxis,amount,suffix,'X'+drag.m_SecondaryAxis,drag.m_Tool==3?1.+v:second,suffix);
                    else std::snprintf(readout,sizeof readout,"%c  %.3f %s",'X'+drag.m_PrimaryAxis,amount,suffix);
                    const auto label=std::to_string(edits.size())+(edits.size()==1?" actor":" actors")+
                        (snapToGrid?"    /    Snap":"    /    Free");
                    const auto mouse=ImGui::GetMousePos();
                    const float w=std::min(size.x-6.f,std::max(171.f,ImGui::CalcTextSize(readout).x+37));
                    if(w>68 && size.y>64)
                    {
                        const float x=std::clamp(mouse.x+20.f,minimum.x+3,minimum.x+size.x-w-3);
                        const float y=std::clamp(mouse.y+18.f,minimum.y+3,minimum.y+size.y-59);
                        draw.AddRectFilled({x,y},{x+w,y+53},IM_COL32(15,20,27,242),6);
                        draw.AddRect({x,y},{x+w,y+53},UI::Border,6);
                        UI::Text(draw,{x+12,y+6},17,UI::Ink,readout,true,w-20);
                        UI::Text(draw,{x+12,y+28},14,UI::Blue,label.c_str(),false,w-20);
                    }
                    return;
                }
                if (!ImGui::IsMouseReleased(ImGuiMouseButton_Left) || !changed)
                {
                    EndDrag();
                    return;
                }
                const auto status=m_Context.GetDocument().CommitTransformGesture(edits);
                EndDrag();
                if (!status) m_Dialogs.Report(status);
            }

            struct FocusMotion
            {
                Vector3 start,fromPivot,toPivot;
                double fromDistance,toDistance,fromHeight,toHeight,progress;
            };
            std::optional<FocusMotion> m_FocusMotion;
            std::array<char,129> m_BookmarkText{};
            int m_EditBookmark=-1;
            bool m_FocusName=false,m_ResetCamera=false;
            int m_Projection=0;
            Transform m_Perspective;
            bool m_Panning=false,m_Dollying=false,m_Orbit=false;
            double m_OrbitDistance=6.,m_OrthoHeight=12.;
            Vector3 m_Pivot{};
            bool m_GameView=false,m_ActorIcons=false,m_CancelledDrop=false;
            bool m_OutlineSelection=true,m_SelectionBounds=false,m_ShowMeshColliders=false;
            std::optional<ImVec2> m_Marquee;
            std::optional<Ray> m_ContextRay;
            bool m_PendingContext=false;
            ImVec2 m_ContextOrigin{};
            std::optional<EditorPlacement> m_Drop;
            std::string m_DropName;
            Ant::Guid m_DropScene;
            double m_DropAngle=0,m_DropScale=1;
            std::uint64_t m_DropRegistry=0;
            ImVec2 m_StampPosition{.6f,.63f};
            std::optional<TransformDrag> m_Drag;
            EditorOrthographicViews m_Ortho;
            EditorMotionPath m_Trail;
            std::optional<Ant::Guid> m_CameraScene;
            std::optional<EditorSceneViewState::Camera> m_ReturnView;
            Transform m_Camera;
            double m_Fov = 60.0;
            double m_Near = 0.1;
            double m_Far = 1000.0;
            int m_Tool = 1;
            bool m_Local = false;
            bool m_Snap = false;
            bool m_Stats = false;
            bool m_Grid = false;
            int m_GridOpacity=100;
            bool m_WasFull=false, m_Axes=true;
            int m_AngleIndex=1;
            static constexpr double m_Angles[]={5.,15.,30.,45.};
            int m_SnapIndex = 1;
            static constexpr double m_GridSteps[]={.1,.25,.5,1.};
            Vector3 m_WorldUp=Vector3::UnitZ();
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
