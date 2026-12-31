#include "PrefabAuthoringFixture.h"

#include "BoxColliderComponent.h"
#include "DebugUIPanel.h"
#include "EditorImGuiPanels.h"
#include "EditorSceneDialogs.h"
#include "Logging/Log.h"
#include "SceneReflection.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <iostream>
#include <limits>
#include <numbers>
#include <optional>

namespace
{
    using namespace Ant::Editor::AuthoringTest;
    using Ant::Math::Vector3;
    using Ant::Scene::ActorHandle;

    constexpr unsigned Warmup = 3;
    constexpr unsigned Samples = 30;
    constexpr ImU32 AxisColor = IM_COL32(235, 80, 74, 255);
    constexpr ImU32 PreviewColor = IM_COL32(250, 225, 100, 230);
    constexpr double WireTolerancePx = 0.03;

    struct ScopedImGui final
    {
        ScopedImGui()
        {
            IMGUI_CHECKVERSION();
            ImGui::CreateContext();
            auto& io = ImGui::GetIO();
            io.DisplaySize = {1280, 720};
            io.DeltaTime = 1.0f / 60.0f;
            io.IniFilename = nullptr;
            io.LogFilename = nullptr;
            io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset;
            Check(io.Fonts->Build(), "could not build the offscreen ImGui atlas");
        }

        ~ScopedImGui() { ImGui::DestroyContext(); }
    };

    struct VertexBounds final
    {
        ImVec2 m_Min{std::numeric_limits<float>::max(), std::numeric_limits<float>::max()};
        ImVec2 m_Max{-std::numeric_limits<float>::max(), -std::numeric_limits<float>::max()};
        std::size_t m_Count = 0;
    };

    VertexBounds FindVertices(const ImDrawList& draw, ImU32 color)
    {
        VertexBounds bounds;
        for (const auto& vertex : draw.VtxBuffer)
        {
            if (vertex.col != color)
                continue;
            ++bounds.m_Count;
            bounds.m_Min.x = std::min(bounds.m_Min.x, vertex.pos.x);
            bounds.m_Min.y = std::min(bounds.m_Min.y, vertex.pos.y);
            bounds.m_Max.x = std::max(bounds.m_Max.x, vertex.pos.x);
            bounds.m_Max.y = std::max(bounds.m_Max.y, vertex.pos.y);
        }
        return bounds;
    }

    struct TimedFrame final
    {
        double m_PanelMs;
        double m_ImGuiMs;
        VertexBounds m_Axis;
        VertexBounds m_Preview;
        Ant::DebugUI::DebugUIViewportRect m_Viewport;
    };

    double Milliseconds(Clock::duration duration)
    {
        return std::chrono::duration<double, std::milli>(duration).count();
    }

    TimedFrame Frame(Ant::DebugUI::IDebugUIPanel& panel, ImVec2 mouse,
                     std::optional<bool> button = std::nullopt)
    {
        auto& io = ImGui::GetIO();
        const auto begin = Clock::now();
        io.AddMousePosEvent(mouse.x, mouse.y);
        if (button)
            io.AddMouseButtonEvent(ImGuiMouseButton_Left, *button);
        ImGui::NewFrame();
        ImGui::SetNextWindowPos({0, 0}, ImGuiCond_Always);
        ImGui::SetNextWindowSize(io.DisplaySize, ImGuiCond_Always);
        Ant::DebugUI::DebugUIViewportRect viewport;
        const Ant::DebugUI::DebugUIFrameContext frame{
            .m_FrameIndex = static_cast<std::uint64_t>(ImGui::GetFrameCount()),
            .m_AdapterName = "ImGui CPU measurement", .m_RenderViewport = &viewport};
        const auto panelStart = Clock::now();
        panel.Draw(frame);
        const auto panelEnd = Clock::now();
        ImGui::Render();
        const auto end = Clock::now();
        const auto* window = ImGui::FindWindowByName("Viewport");
        Check(window && viewport.m_bValid, "production Viewport panel did not draw");
        return {Milliseconds(panelEnd - panelStart), Milliseconds(end - begin),
                FindVertices(*window->DrawList, AxisColor), FindVertices(*window->DrawList, PreviewColor),
                viewport};
    }

    struct WireSegment
    {
        ImVec2 m_Start;
        ImVec2 m_End;
    };

    std::vector<WireSegment> ReadWireSegments(const ImDrawList& draw, ImU32 color)
    {
        std::vector<ImVec2> vertices;
        for (const auto& vertex : draw.VtxBuffer)
            if (vertex.col == color)
                vertices.push_back(vertex.pos);
        Check(vertices.size() % 4 == 0, "collider wireframe has incomplete segment quads");
        const auto centerline = [](ImVec2 a, ImVec2 b) {
            // ImGui's non-antialiased line quad straddles its centerline and
            // AddLine applies a half-pixel offset before generating vertices.
            return ImVec2((a.x + b.x) * 0.5f - 0.5f, (a.y + b.y) * 0.5f - 0.5f);
        };
        std::vector<WireSegment> segments;
        for (std::size_t index = 0; index < vertices.size(); index += 4)
            segments.push_back({centerline(vertices[index], vertices[index + 3]),
                                centerline(vertices[index + 1], vertices[index + 2])});
        return segments;
    }

    struct ColliderViewportShape
    {
        SceneObjectId m_Id;
        Ant::Scene::CollisionKind m_Kind;
        std::string_view m_Role;
        ImU32 m_Color;
        Vector3 m_Center;
        Vector3 m_HalfExtents;
        bool m_bParented;
    };

    Json CheckWireframe(const ColliderViewportShape& shape, const ImDrawList& draw,
                        const Ant::DebugUI::DebugUIViewportRect& canvas, bool visible)
    {
        const auto actual = ReadWireSegments(draw, shape.m_Color);
        Check(actual.size() == (visible ? 12u : 0u),
            std::string(shape.m_Role) + " visibility or wireframe edge count is wrong");
        Json::Array edges;
        double maxError = 0;
        if (visible)
        {
            // Independently apply the authored 30-degree parent pitch, actor scale,
            // 90-degree actor rotation and camera projection to the local corners.
            const double c = std::sqrt(3.0) * 0.5;
            const double focal = 0.5 * canvas.m_Height / std::tan(std::numbers::pi / 6.0);
            const auto project = [&](const Vector3& local) {
                auto world = local + Vector3(-2.1, 1.2, 0.5);
                if (shape.m_bParented)
                {
                    const auto x = local.X() + 0.5;
                    const auto y = local.Y() * c - local.Z() * 0.5 - 0.25;
                    const auto z = local.Y() * 0.5 + local.Z() * c + 0.25;
                    world = Vector3(0.6 - 2 * y, -0.4 + 1.5 * x, z);
                }
                const auto depth = world.Z() + 8;
                return ImVec2(
                    static_cast<float>(canvas.m_X + 0.5 * canvas.m_Width + world.X() * focal / depth),
                    static_cast<float>(canvas.m_Y + 0.5 * canvas.m_Height - world.Y() * focal / depth));
            };
            std::array<ImVec2, 8> corners;
            for (unsigned index = 0; index < corners.size(); ++index)
            {
                const auto half = shape.m_HalfExtents;
                corners[index] = project(shape.m_Center + Vector3(
                    half.X() * ((index & 1) ? 1 : -1), half.Y() * ((index & 2) ? 1 : -1),
                    half.Z() * ((index & 4) ? 1 : -1)));
            }
            const auto distance = [](ImVec2 a, ImVec2 b) {
                return std::hypot(static_cast<double>(a.x) - b.x, static_cast<double>(a.y) - b.y);
            };
            const auto point = [](ImVec2 p) {
                return Json::FromArray({Json::FromDouble(p.x), Json::FromDouble(p.y)});
            };
            std::array<bool, 12> matched{};
            for (unsigned corner = 0; corner < corners.size(); ++corner)
            {
                for (const unsigned axis : {1u, 2u, 4u})
                {
                    if (corner & axis)
                        continue;
                    const auto start = corners[corner];
                    const auto end = corners[corner | axis];
                    bool found = false;
                    for (std::size_t index = 0; index < actual.size(); ++index)
                    {
                        if (matched[index])
                            continue;
                        const auto segment = actual[index];
                        const auto forward = std::max(distance(start, segment.m_Start), distance(end, segment.m_End));
                        const auto reverse = std::max(distance(start, segment.m_End), distance(end, segment.m_Start));
                        const auto error = std::min(forward, reverse);
                        if (error > WireTolerancePx)
                            continue;
                        matched[index] = true;
                        found = true;
                        maxError = std::max(maxError, error);
                        edges.push_back(Json::FromObject({
                            {"expectedPx", Json::FromArray({point(start), point(end)})},
                            {"drawnPx", Json::FromArray({point(segment.m_Start), point(segment.m_End)})},
                        }));
                        break;
                    }
                    Check(found, std::string(shape.m_Role) + " has an incorrectly transformed wireframe edge");
                }
            }
        }
        return Json::FromObject({
            {"component", Json::FromString(shape.m_Id.ToString())},
            {"role", Json::FromString(std::string(shape.m_Role))},
            {"parented", Json::FromBool(shape.m_bParented)},
            {"color", Json::FromUInt64(shape.m_Color)},
            {"drawVertices", Json::FromUInt64(actual.size() * 4)},
            {"maxCenterlineErrorPx", Json::FromDouble(maxError)},
            {"edges", Json::FromArray(std::move(edges))},
        });
    }

    Json RunColliderViewport(const fs::path& scratch)
    {
        using Ant::Math::Quaternion;
        using Ant::Reflection::PropertyValue;
        using Ant::Scene::CollisionKind;
        const auto root = fs::absolute(scratch) / ("ColliderViewport-" + Ant::Guid::NewGuid().ToString());
        fs::create_directories(root / "Content");
        const auto project = root / "ColliderViewport.antproject";
        WriteFile(project, R"({"FileVersion":1,"Name":"ColliderViewport","ContentRoots":[{"Name":"Game","Path":"Content"}]})");
        Ant::Editor::EditorContext context;
        const auto opened = context.OpenProject(project);
        Check(opened.IsValid(), opened.GetErrorMessage());
        auto& doc = context.GetDocument();
        const auto& objects = context.GetWorld().GetSceneObjectRegistry();
        Check(doc.New(), "create a viewport collider document");
        // Fix the projection used by CheckWireframe explicitly. Empty levels
        // open with an oblique Z-up edit view, independent of this fixture.
        Check(doc.CreateActor("Wireframe camera"),"create projection camera");
        const auto camera=doc.GetSelectedActorId();
        Check(doc.AddComponent(camera,"CameraComponent"),"add projection camera");
        Check(doc.SetTransform(camera,{{0,0,-8},Quaternion::Identity(),{1,1,1}}),"set projection camera");
        Check(doc.CreateActor("Parented colliders"), "create selected owner");
        const auto selected = doc.GetSelectedActorId();
        Check(doc.SetTransform(selected, {{0.6, -0.4, 0},
            Quaternion::FromAxisAngleDegrees(Vector3::UnitZ(), 90), {1.5, 2, 1}}),
            "rotate and scale selected owner");
        const auto add = [&](SceneObjectId owner, std::string_view type) {
            Check(doc.AddComponent(owner, type), "add collider viewport component");
            const auto* actor = objects.ResolveActor(owner).m_Actor;
            Check(actor != nullptr, "collider viewport owner could not be resolved");
            SceneObjectId newest;
            actor->ForEachComponent([&](const auto& component) {
                if (Ant::Scene::GetComponentReflectionTypeName(component) == type)
                    newest = component.GetSceneObjectId();
            });
            Check(newest.IsValid(), "new collider viewport component did not resolve");
            return newest;
        };
        const auto parent = add(selected, "SceneComponent");
        Check(doc.SetProperty(parent, "RelativeTransform", PropertyValue::FromTransform({
            {0.5, -0.25, 0.25}, Quaternion::FromAxisAngleDegrees(Vector3::UnitX(), 30), {1, 1, 1}})),
            "offset and pitch collider parent");
        Check(doc.CreateActor("Unselected collider"), "create unselected owner");
        const auto unselected = doc.GetSelectedActorId();
        Check(doc.SetTransform(unselected, {{-2.1, 1.2, 0.5}, Quaternion::Identity(), {1, 1, 1}}),
            "position unselected owner");
        std::array shapes{
            ColliderViewportShape{{}, CollisionKind::Block, "Block", IM_COL32(255, 165, 50, 225),
                                  {0.4, 0.2, 0}, {0.65, 0.27, 0.38}, true},
            ColliderViewportShape{{}, CollisionKind::Trigger, "Trigger", IM_COL32(110, 240, 120, 225),
                                  {-0.7, 0.1, 0.05}, {0.18, 0.35, 0.24}, true},
            ColliderViewportShape{{}, CollisionKind::Interact, "Interact", IM_COL32(95, 190, 255, 225),
                                  {0.2, -0.1, 0.2}, {0.3, 0.25, 0.35}, false},
        };
        for (auto& shape : shapes)
        {
            shape.m_Id = add(shape.m_bParented ? selected : unselected, "BoxColliderComponent");
            if (shape.m_bParented)
                Check(doc.ReparentComponent(shape.m_Id, parent), "attach box below the pitched component");
            Check(doc.SetProperty(shape.m_Id, "Center", PropertyValue::FromVector3(shape.m_Center)), "set box center");
            Check(doc.SetProperty(shape.m_Id, "HalfExtents", PropertyValue::FromVector3(shape.m_HalfExtents)), "set box extents");
            Check(doc.SetProperty(shape.m_Id, "Kind", PropertyValue::FromInt64(static_cast<std::int64_t>(shape.m_Kind))),
                "set box role");
        }

        Check(doc.SelectActor(selected), "select the parented boxes' owner");
        ScopedImGui imgui;
        ImGui::GetStyle().AntiAliasedLines = false;
        Ant::Editor::EditorSceneDialogs dialogs(context);
        auto panel = Ant::Editor::CreateEditorViewportPanel(context, dialogs);
        (void)Frame(*panel, {100, 100});
        auto* window = ImGui::FindWindowByName("Viewport");
        const auto toggleColliders=[&]{
            auto& io=ImGui::GetIO();
            ImGui::FocusWindow(window);
            io.AddKeyEvent(ImGuiMod_Alt,true);
            (void)Frame(*panel,{100,100});
            io.AddKeyEvent(ImGuiKey_C,true);
            (void)Frame(*panel,{100,100});
            io.AddKeyEvent(ImGuiKey_C,false);
            io.AddKeyEvent(ImGuiMod_Alt,false);
            (void)Frame(*panel,{100,100});
        };
        const auto capture = [&](std::string_view name, std::array<bool, 3> visible) {
            const auto frame = Frame(*panel, {100, 100});
            const auto* drawData = ImGui::GetDrawData();
            Check(drawData && std::find(drawData->CmdLists.begin(), drawData->CmdLists.end(), window->DrawList) != drawData->CmdLists.end(),
                "Viewport draw list was not submitted to ImGui's renderer");
            Json::Array boxes;
            for (std::size_t index = 0; index < shapes.size(); ++index)
                boxes.push_back(CheckWireframe(shapes[index], *window->DrawList, frame.m_Viewport, visible[index]));
            return Json::FromObject({{"state", Json::FromString(std::string(name))},
                {"viewportWidth", Json::FromDouble(frame.m_Viewport.m_Width)},
                {"viewportHeight", Json::FromDouble(frame.m_Viewport.m_Height)},
                {"boxes", Json::FromArray(std::move(boxes))}});
        };
        Json::Array cases;
        cases.push_back(capture("selected by default", {true, true, false}));
        toggleColliders();
        cases.push_back(capture("show all with selection", {true, true, true}));
        context.SceneView().m_Hidden.insert(unselected);
        cases.push_back(capture("hidden actor is excluded", {true, true, false}));
        context.SceneView().m_Hidden.clear();
        Check(doc.SetTransform(unselected, {{-1000,0,0},Quaternion::Identity(),{1,1,1}}),
              "move an unselected collider outside the frustum");
        cases.push_back(capture("frustum rejects off-screen box", {true,true,false}));
        Check(doc.Undo(),"restore the in-view collider");
        cases.push_back(capture("restored collider invalidates overlay", {true,true,true}));
        Check(doc.SelectActor({}), "clear selection");
        cases.push_back(capture("show all without selection", {true, true, true}));
        toggleColliders();
        cases.push_back(capture("default without selection", {false, false, false}));
        return Json::FromObject({
            {"probe", Json::FromString("Production ImGui collider wireframes")},
            {"configuration", Json::FromString(ANT_PREFAB_SCALE_CONFIGURATION)},
            {"revision", Json::FromString(ANT_PREFAB_SCALE_REVISION)},
            {"fixture", Json::FromString(root.generic_string())},
            {"selectedOwner", Json::FromString(selected.ToString())},
            {"spatialParent", Json::FromString(parent.ToString())},
            {"unselectedOwner", Json::FromString(unselected.ToString())},
            {"antiAliasedLines", Json::FromBool(false)},
            {"tolerancePx", Json::FromDouble(WireTolerancePx)},
            {"cases", Json::FromArray(std::move(cases))},
        });
    }

    Json Distribution(std::vector<double> ms)
    {
        std::ranges::sort(ms);
        return Json::FromObject({{"count", Json::FromUInt64(ms.size())},
            {"p50Ms", Json::FromDouble(ms[(ms.size() + 1) / 2 - 1])},
            {"p95Ms", Json::FromDouble(ms[(ms.size() * 95 + 99) / 100 - 1])},
            {"maxMs", Json::FromDouble(ms.back())}});
    }

    Json RunSelection(Ant::Editor::EditorContext& context, std::size_t selected)
    {
        ScopedImGui imgui;
        Ant::Editor::EditorSceneDialogs dialogs(context);
        auto panel = Ant::Editor::CreateEditorViewportPanel(context, dialogs);
        auto& doc = context.GetDocument();
        auto& world = context.GetWorld();
        const auto& objects = world.GetSceneObjectRegistry();
        auto ids = objects.GetActorAuthoredOrderSnapshot();
        ids.resize(selected);
        std::vector<ActorHandle> handles;
        std::vector<Vector3> startingPositions;
        for (const auto id : ids)
        {
            const auto* actor = objects.ResolveActor(id).m_Actor;
            Check(actor && actor->GetRootComponent(), "selected actor did not resolve");
            handles.push_back(actor->GetHandle());
            startingPositions.push_back(actor->GetActorTransform().GetLocation());
        }
        const auto primaryHandle = handles.back();
        handles.pop_back();
        context.GetSelection().SetSelectedActors(primaryHandle, std::move(handles));
        const auto canonical = Require(doc.GetCanonicalScene());
        const auto disk = Require(Ant::Asset::ReadAssetSourceFile(doc.GetPath()));
        Check(!doc.IsDirty() && !doc.CanUndo(), "gesture sample requires a clean document");

        Json::Array samples;
        std::vector<double> panelMs, frameMs, undoMs, pressMs, dragMs, holdMs;
        std::size_t peakPreviewVertices=0;
        std::size_t retainedBytes = 0;
        (void)Frame(*panel, {100, 100});
        for (unsigned iteration = 0; iteration < Warmup + Samples; ++iteration)
        {
            const auto before = world.GetMutationRevision();
            const auto history = doc.GetHistoryBytes();
            const auto stationary = Frame(*panel, {100, 100});
            Check(stationary.m_Axis.m_Count && stationary.m_Axis.m_Max.x > stationary.m_Axis.m_Min.x + 30,
                  "production X gizmo axis was missing from the ImGui draw vertices");
            const ImVec2 start{stationary.m_Axis.m_Min.x + 0.65f * (stationary.m_Axis.m_Max.x - stationary.m_Axis.m_Min.x),
                               0.5f * (stationary.m_Axis.m_Min.y + stationary.m_Axis.m_Max.y)};
            (void)Frame(*panel, start);
            const auto pressed = Frame(*panel, start, true);
            Check(pressed.m_Preview.m_Count > 0, "mouse press on the drawn axis did not start a preview");
            const ImVec2 end{start.x + 35.0f + static_cast<float>(iteration % 10), start.y};
            const auto dragged = Frame(*panel, end);
            Check(dragged.m_Preview.m_Count > 0 && dragged.m_Axis.m_Count == 0 &&
                  world.GetMutationRevision() == before && doc.GetHistoryBytes() == history && !doc.IsDirty(),
                  "drag preview changed the authored world or history");

            Check(context.GetTransformPreview().size()==selected,"missing actors in the live drag");
            const auto stationaryDrag = Frame(*panel,end);
            Check(stationaryDrag.m_Preview.m_Count && context.GetTransformPreview().size()==selected &&
                world.GetMutationRevision()==before && !doc.IsDirty(),"stationary drag dropped its preview");
            const auto released = Frame(*panel, end, false);
            Check(context.GetTransformPreview().empty(),"drag preview still active after release");
            Check(!dialogs.IsBusy() && doc.CanUndo() && !doc.CanRedo() && doc.IsDirty(),
                  "mouse release did not commit the document");
            const auto timing = doc.GetLastEditTiming();
            Check(timing.m_AffectedObjects == selected, "release did not commit every selected actor");
            retainedBytes = std::max(retainedBytes, doc.GetHistoryBytes());
            double displacement = 0.0;
            for (std::size_t i = 0; i < ids.size(); ++i)
            {
                const auto* actor = objects.ResolveActor(ids[i]).m_Actor;
                Check(actor != nullptr, "release changed an authored ID");
                const auto delta = actor->GetActorTransform().GetLocation() - startingPositions[i];
                if (i == 0)
                    displacement = delta.X();
                Check(displacement > 0.1 && std::abs(delta.X() - displacement) < 1e-6 &&
                      std::abs(delta.Y()) < 1e-6 && std::abs(delta.Z()) < 1e-6,
                      "release did not apply a common X translation to the selection");
            }

            const auto undoStart = Clock::now();
            const auto undone = doc.Undo();
            const auto undo = Milliseconds(Clock::now() - undoStart);
            const auto replay = doc.GetLastEditTiming();
            Check(undone, "undo one mouse release");
            Check(!doc.CanUndo() && doc.CanRedo() && !doc.IsDirty() && doc.GetSelectedActorIds() == ids,
                  "release did not produce one undoable command or changed selection");
            if (iteration >= Warmup)
            {
                pressMs.push_back(pressed.m_PanelMs);
                dragMs.push_back(dragged.m_PanelMs);
                holdMs.push_back(stationaryDrag.m_PanelMs);
                peakPreviewVertices=std::max(peakPreviewVertices,static_cast<std::size_t>(dragged.m_Preview.m_Count));
                panelMs.push_back(released.m_PanelMs);
                frameMs.push_back(released.m_ImGuiMs);
                undoMs.push_back(undo);
                samples.push_back(Json::FromObject({
                    {"panelReleaseMs", Json::FromDouble(released.m_PanelMs)},
                    {"imguiReleaseFrameMs", Json::FromDouble(released.m_ImGuiMs)},
                    {"undoMs", Json::FromDouble(undo)},
                    {"documentCopyMs", Json::FromDouble(timing.m_DocumentCopyMs)},
                    {"indexMs", Json::FromDouble(timing.m_IndexMs)},
                    {"validateMs", Json::FromDouble(timing.m_ValidationMs)},
                    {"resolveMs", Json::FromDouble(timing.m_ResolveTargetsMs)},
                    {"checkPrefabsMs", Json::FromDouble(timing.m_CheckPrefabsMs)},
                    {"templateReadMs", Json::FromDouble(timing.m_TemplateReadMs)},
                    {"historyPrepareMs", Json::FromDouble(timing.m_HistoryPreparationMs)},
                    {"publishTransformsMs", Json::FromDouble(timing.m_PublishTransformsMs)},
                    {"undoValidateMs", Json::FromDouble(replay.m_ValidationMs)},
                    {"undoHistoryPrepareMs", Json::FromDouble(replay.m_HistoryPreparationMs)},
                    {"undoPublishTransformsMs", Json::FromDouble(replay.m_PublishTransformsMs)},
                    {"worldPublicationMs", Json::FromDouble(timing.m_WorldPublicationMs)},
                    {"historyBytes", Json::FromUInt64(doc.GetHistoryBytes())},
                }));
            }
        }
        Check(Require(doc.GetCanonicalScene()) == canonical &&
              Require(Ant::Asset::ReadAssetSourceFile(doc.GetPath())) == disk,
              "undo did not restore the canonical scene or a gesture wrote to disk");
        return Json::FromObject({{"selectedActors", Json::FromUInt64(selected)},
            {"press",Distribution(std::move(pressMs))}, {"drag",Distribution(std::move(dragMs))},
            {"hold",Distribution(std::move(holdMs))}, {"previewVertices",Json::FromUInt64(peakPreviewVertices)},
            {"panelRelease", Distribution(std::move(panelMs))}, {"imguiReleaseFrame", Distribution(std::move(frameMs))},
            {"undo", Distribution(std::move(undoMs))}, {"maxRetainedHistoryBytes", Json::FromUInt64(retainedBytes)},
            {"samples", Json::FromArray(std::move(samples))}});
    }

    Json RunWorkspace(const fs::path& scratch,bool distribute)
    {
        using namespace Ant::Editor;
        Json::Array cases;
        for(const std::size_t count:{1000u,10000u})
        {
            const auto folder=fs::absolute(scratch)/("Workspace-"+Ant::Guid::NewGuid().ToString());
            fs::create_directories(folder/"Content");
            const auto project=folder/"Scale.antproject",scene=folder/"Content/Scale.antscene";
            const auto fixture=CreateFixture(project,scene,folder/"Content/Module.antprefab",count,true,true);
            EditorContext editor;
            const auto opened=editor.OpenProject(project);
            Check(opened.IsValid(),opened.GetErrorMessage());
            auto& document=editor.GetDocument();
            Check(document.Open(scene,true),"open mixed workspace");
            auto& world=editor.GetWorld();
            const auto& objects=world.GetSceneObjectRegistry();
            const auto ids=objects.GetActorAuthoredOrderSnapshot();
            Check(ids.size()==count,"incorrect number of registered actors");
            if(distribute)
            {
                std::vector<EditorActorTransform> transforms;
                const auto across=std::size_t(std::ceil(std::sqrt(double(count))));
                for(std::size_t n=0;n<ids.size();++n)
                {
                    const auto* item=objects.ResolveActor(ids[n]).m_Actor;
                    if(!item || item->GetComponent<Ant::Scene::CameraComponent>()) continue;
                    auto pose=item->GetActorTransform();
                    pose.SetLocation({(double(n%across)-across*.5)*1.5,(double(n/across)-across*.5)*1.5,0});
                    transforms.push_back({ids[n],pose});
                }
                Check(document.SetTransforms(transforms),"distribute sample actors");
                Check(document.Save(),"save grid layout");
                Check(document.Reopen(),"reload grid layout");
            }
            const auto original=Require(document.GetCanonicalScene());
            ScopedImGui imgui;
            ImGui::GetIO().ConfigFlags|=ImGuiConfigFlags_DockingEnable;
            ImGui::GetIO().DisplaySize={1600,900};
            EditorSceneDialogs dialogs(editor);
            auto dock=CreateEditorDockspacePanel(editor,dialogs);
            auto viewport=CreateEditorViewportPanel(editor,dialogs);
            auto outliner=CreateSceneHierarchyPanel(editor,dialogs);
            auto inspector=CreateInspectorPanel(editor,dialogs);
            auto assets=CreateAssetBrowserPanel(editor,dialogs);
            const std::array panels{dock.Get(),viewport.Get(),outliner.Get(),inspector.Get(),assets.Get()};
            for(const auto selected:{std::size_t{1},count})
            {
                std::vector<ActorHandle> handles;
                for(std::size_t i=0;i<selected;++i)
                {
                    const auto* actor=objects.ResolveActor(ids[i]).m_Actor;
                    Check(actor!=nullptr,"invalid authored actor");
                    handles.push_back(actor->GetHandle());
                }
                const auto primary=handles.back();
                handles.pop_back();
                editor.GetSelection().SetSelectedActors(primary,std::move(handles));
                Ant::DebugUI::DebugUIViewportRect view{};
                const Ant::DebugUI::DebugUIFrameContext frame{
                    .m_AdapterName="CPU workspace",.m_RenderViewport=&view};
                std::array<std::vector<double>,5> timings;
                std::array<double,5> startup{};
                std::vector<double> elapsed;
                std::size_t maxVertices=0;
                double cold=0;
                constexpr int warmup=5, samples=100;
                for(int sample=0;sample<warmup+samples;++sample)
                {
                    const auto begin=Clock::now();
                    ImGui::NewFrame();
                    for(std::size_t index=0;index<panels.size();++index)
                    {
                        const auto t0=Clock::now();
                        panels[index]->Draw(frame);
                        const auto panelCost=Milliseconds(Clock::now()-t0);
                        if(sample==0) startup[index]=panelCost;
                        if(sample>=warmup) timings[index].push_back(panelCost);
                    }
                    ImGui::Render();
                    const auto ms=Milliseconds(Clock::now()-begin);
                    if(!sample) cold=ms;
                    if(sample<warmup) continue;
                    elapsed.push_back(ms);
                    Check(view.m_bValid && ImGui::GetDrawData()->TotalVtxCount>0,"missing workspace");
                    maxVertices=std::max(maxVertices,static_cast<std::size_t>(ImGui::GetDrawData()->TotalVtxCount));
                }
                Check(!dialogs.IsBusy() && !document.IsDirty() &&
                    Require(document.GetCanonicalScene())==original,"measuring the UI changed authoring data");
                Json::Object stats,first;
                for(std::size_t k=0;k<panels.size();++k)
                {
                    stats.emplace(std::string(panels[k]->GetName()),Distribution(std::move(timings[k])));
                    first.emplace(std::string(panels[k]->GetName()),Json::FromDouble(startup[k]));
                }
                cases.push_back(Json::FromObject({{"actors",Json::FromUInt64(count)},
                    {"prefabs",Json::FromUInt64(fixture.m_Instances.size())},{"selected",Json::FromUInt64(selected)},
                    {"firstFrameMs",Json::FromDouble(cold)},{"firstPanels",Json::FromObject(std::move(first))},
                    {"maxVertices",Json::FromUInt64(maxVertices)},
                    {"total",Distribution(std::move(elapsed))},{"panels",Json::FromObject(std::move(stats))}}));
            }
        }
        return Json::FromObject({{"benchmark",Json::FromString("AntEditorWorkspaceCPU")},
            {"layout",Json::FromString(distribute ? "grid" : "original")},
            {"configuration",Json::FromString(ANT_PREFAB_SCALE_CONFIGURATION)},
            {"cases",Json::FromArray(std::move(cases))}});
    }

    Json RunScene(const fs::path& scratch, std::size_t count, bool& withinBudget)
    {
        const auto root = fs::absolute(scratch) / ("ViewportRelease-" + Ant::Guid::NewGuid().ToString());
        fs::create_directories(root / "Content");
        std::cerr << "Fixture: " << root.string() << '\n';
        const auto project = root / "Scale.antproject";
        const auto scene = root / "Content/Scale.antscene";
        const auto fixture = CreateFixture(project, scene, root / "Content/Module.antprefab", count, true, true);
        Ant::Editor::EditorContext context;
        const auto opened = context.OpenProject(project);
        Check(opened.IsValid(), opened.GetErrorMessage());
        Json::Array cases;
        for (const auto selected : {std::size_t{1}, count})
        {
            Check(context.GetDocument().Open(scene, true), "open the saved mixed fixture");
            Check(context.GetWorld().GetActorCount() == count, "gesture fixture has the wrong actor count");
            auto result = RunSelection(context, selected);
            if (count == 1000)
                withinBudget &= result.GetObject().at("panelRelease").GetObject().at("p95Ms").GetNumber() <=
                    (selected == 1 ? 50.0 : 150.0);
            cases.push_back(std::move(result));
        }
        return Json::FromObject({{"actors", Json::FromUInt64(count)},
            {"prefabs", Json::FromUInt64(fixture.m_Instances.size())}, {"cases", Json::FromArray(std::move(cases))}});
    }
}

int main(int argc, char** argv)
try
{
    Check(argc == 3 || argc == 4, "usage: AntViewportReleaseScale scratch-directory report.json [actors|--colliders|--workspace|--workspace-grid]");
    Ant::Core::Logger::Get().ClearSinks();
    if(argc==4 && (std::string_view(argv[3])=="--workspace" || std::string_view(argv[3])=="--workspace-grid"))
    {
        const auto report=Ant::Json::TryWrite(RunWorkspace(argv[1],std::string_view(argv[3])=="--workspace-grid"),true);
        Check(report.HasValue(),"could not encode workspace results");
        WriteFile(argv[2],report.GetValue());
        std::cout<<report.GetValue()<<'\n';
        return 0;
    }
    if (argc == 4 && std::string_view(argv[3]) == "--colliders")
    {
        const auto report = Ant::Json::TryWrite(RunColliderViewport(argv[1]), true);
        Check(report.HasValue(), "could not encode collider viewport results");
        WriteFile(argv[2], report.GetValue());
        std::cout << report.GetValue() << '\n';
        return 0;
    }
    std::vector<std::size_t> scales{1000, 10000};
    if (argc == 4)
    {
        const std::string_view text(argv[3]);
        std::size_t count = 0;
        const auto read = std::from_chars(text.data(), text.data() + text.size(), count);
        Check(read.ec == std::errc{} && read.ptr == text.data() + text.size() && count > 1,
              "actors must be an integer greater than one");
        scales.assign(1, count);
    }
    Json::Array scenes;
    bool withinBudget = true;
    for (const auto count : scales)
        scenes.push_back(RunScene(argv[1], count, withinBudget));
    const auto report = Ant::Json::TryWrite(Json::FromObject({
        {"benchmark", Json::FromString("ViewportMouseReleaseScale")},
        {"configuration", Json::FromString(ANT_PREFAB_SCALE_CONFIGURATION)},
        {"revision", Json::FromString(ANT_PREFAB_SCALE_REVISION)},
        {"gesture", Json::FromString("Production EditorViewportPanel with offscreen ImGui mouse events on the drawn X-axis gizmo")},
        {"warmupGestures", Json::FromUInt64(Warmup)}, {"measuredGestures", Json::FromUInt64(Samples)},
        {"withinBudget", Json::FromBool(withinBudget)}, {"scenes", Json::FromArray(std::move(scenes))},
    }), true);
    Check(report.HasValue(), "could not encode viewport release results");
    WriteFile(argv[2], report.GetValue());
    std::cout << report.GetValue() << '\n';
    return withinBudget ? 0 : 2;
}
catch (const std::exception& error)
{
    std::cerr << error.what() << '\n';
    return 1;
}
