#include "AntEditorRunMode.h"
#include "EditorProjectBrowser.h"
#include "EditorContext.h"
#include "SceneTransformPreview.h"
#include "EditorSceneDocument.h"
#include "EditorSceneDialogs.h"

#include <catch_amalgamated.hpp>

#include <fstream>
#include <filesystem>
#include <initializer_list>
#include <stdexcept>
#include <string>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <imgui.h>
#include <imgui_internal.h>
#include "Actor.h"
#include "EditorPlacement.h"
#include "StaticMeshComponent.h"
#include "EditorImGuiPanels.h"
#include "EditorImGuiTrace.h"
#include <map>
#endif

namespace
{
    Ant::Editor::AntEditorRunMode Resolve(std::initializer_list<const char*> args)
    {
        return Ant::Editor::ResolveAntEditorRunMode(
            static_cast<int>(args.size()),
            const_cast<char**>(args.begin()));
    }

    std::string ReadAntEditorProgramFile(const char* fileName)
    {
        std::ifstream input(std::string(ANT_EDITOR_PROGRAM_DIR) + "/" + fileName);
        if (!input)
        {
            throw std::runtime_error(std::string("Failed to open ") + fileName);
        }

        return std::string(
            std::istreambuf_iterator<char>(input),
            std::istreambuf_iterator<char>());
    }
}

TEST_CASE("AntEditor default mode is interactive and renderer-enabled", "[Editor][RunMode]")
{
    const Ant::Editor::AntEditorRunMode mode = Resolve({ "AntEditor" });

    CHECK(mode.m_bEnableRenderer);
    CHECK(mode.m_bEnableDebugUI);
    CHECK(mode.m_RHIBackend == Ant::RHI::RHIBackendType::Default);
    CHECK(mode.m_MaxFrames == 0);
    CHECK_FALSE(mode.m_SceneCommands.has_value());
    CHECK(mode.m_ProjectFile.empty());
    CHECK(mode.m_bShowProjectBrowser);
    CHECK_FALSE(mode.m_bRenderHidden);
    CHECK(mode.ShowWindow());
    CHECK_FALSE(Resolve({"AntEditor","--smoke"}).ShowWindow());
    CHECK_FALSE(Resolve({"AntEditor","--smoke-render"}).ShowWindow());
    CHECK_FALSE(Resolve({"AntEditor","--smoke-resize"}).ShowWindow());
    CHECK_FALSE(Resolve({"AntEditor","--smoke-play-saved=Room.antscene"}).ShowWindow());
}

TEST_CASE("AntEditor keeps the project browser out of commands and hidden runs bounded", "[Editor][RunMode]")
{
    CHECK_FALSE(Resolve({"AntEditor","--scene-commands=edit.json"}).m_bShowProjectBrowser);
    CHECK_FALSE(Resolve({"AntEditor","--smoke-render"}).m_bShowProjectBrowser);
    CHECK_FALSE(Resolve({"AntEditor","--render-hidden"}).m_ErrorMessage.empty());
    CHECK_FALSE(Resolve({"AntEditor","--window-capture=editor.ppm"}).m_ErrorMessage.empty());
    const auto background=Resolve({"AntEditor","--render-hidden","--max-frames","8","--rhi=d3d12",
        "--window-capture=editor.ppm","--smoke-open-project=Hello.antproject"});
    CHECK(background.m_bRenderHidden);
    CHECK(background.m_bShowProjectBrowser);
    CHECK(background.m_ErrorMessage.empty());
    CHECK(background.m_StartupSmokeProject.value()=="Hello.antproject");
    CHECK(background.m_WindowCapture.value()=="editor.ppm");
    CHECK_FALSE(Resolve({"AntEditor","--project=Mine.antproject","--smoke-open-project=Other.antproject",
        "--render-hidden","--max-frames","8"}).m_ErrorMessage.empty());
}

TEST_CASE("The project browser creates and reopens an independent project", "[Editor][Projects]")
{
    using Browser = Ant::Editor::EditorProjectBrowser;
    namespace fs = std::filesystem;
    const auto parent = fs::temp_directory_path() / ("AntStart-" + Ant::Guid::NewGuid().ToString());
    struct Cleanup
    {
        fs::path m_Path;
        ~Cleanup() { std::error_code ec; fs::remove_all(m_Path,ec); }
    } cleanup{parent};
    REQUIRE_FALSE(fs::exists(parent));
    CHECK(Browser::NewProjectFile(parent,"../outside").empty());
    CHECK(Browser::NewProjectFile(parent,"bad/name").empty());
    CHECK(Browser::NewProjectFile(parent,"COM4").empty());
    CHECK(Browser::NewProjectFile(parent,"nul.txt").empty());
    CHECK(Browser::NewProjectFile(parent,"con.").empty());
    CHECK(Browser::NewProjectFile(parent,"..").empty());
    CHECK(Browser::NewProjectFile(parent,"").empty());
    const auto path = Browser::NewProjectFile(parent, "My First Project");
    CHECK(path == parent/"My First Project"/"My First Project.antproject");
    Ant::Editor::EditorContext first;
    REQUIRE_FALSE(first.GetDocument().IsOpen());
    CHECK_FALSE(Browser::Activate(first,{path,false}));
    CHECK_FALSE(fs::exists(path));
    const auto created = Browser::Activate(first,{path,true});
    INFO(created.GetError());
    REQUIRE(created);
    CHECK(first.GetWorld().GetActorCount() == 3);
    CHECK(first.GetDocument().GetPath().filename() == "Startup.antscene");
    const auto scene = first.GetDocument().GetSceneId();
    Ant::Editor::EditorContext second;
    CHECK_FALSE(Browser::Activate(second,{path,true}));
    REQUIRE(Browser::Activate(second,{path,false}));
    CHECK(second.GetDocument().GetSceneId() == scene);
    const auto history=parent/"prefs"/"RecentProjects.txt";
    Browser browser;
    browser.LoadRecent(history);
    for (int i=0;i<15;++i)
        browser.Remember(parent/(std::to_string(i)+".antproject"));
    browser.Remember(path);
    browser.Remember(path);
    Browser reopened;
    reopened.LoadRecent(history);
    REQUIRE(reopened.Recent().size()==12);
    CHECK(reopened.Recent().front()==path);
    CHECK(reopened.Recent()[1]==parent/"14.antproject");
    CHECK_FALSE(reopened.SetPinned("relative.antproject",true));
    CHECK_FALSE(reopened.SetPinned(parent/"other.txt",true));
    REQUIRE(reopened.SetPinned(path,true));
    Browser pins;
    pins.LoadRecent(history);
    CHECK(pins.IsPinned(path));
    CHECK(pins.Recent()==reopened.Recent());
    REQUIRE(pins.SetPinned(path,false));
    CHECK_FALSE(reopened.SetPinned(parent/"14.antproject",true));
    CHECK(reopened.IsPinned(path));
    reopened.LoadRecent(history);
    CHECK_FALSE(reopened.IsPinned(path));
    CHECK_FALSE(reopened.IsPinned(parent/"14.antproject"));
    CHECK(fs::is_regular_file(path.parent_path()/"Content/Starter/Block.antmesh"));
    CHECK_FALSE(fs::exists(path.parent_path()/"Game"));
    auto& doc=second.GetDocument();
    for (const auto* type : {"PointLightComponent","SpotLightComponent","DirectionalLightComponent",
                             "SkyLightComponent","CameraComponent"})
    {
        const auto added=doc.CreateComponentActor("New actor",type,
            Ant::Math::Transform({0,0,3},Ant::Math::Quaternion::Identity(),{1,1,1}));
        INFO(type << " " << added.GetError());
        REQUIRE(added);
        CHECK(second.GetWorld().GetActorCount()==4);
        REQUIRE(doc.Undo());
        CHECK(second.GetWorld().GetActorCount()==3);
    }
    CHECK_FALSE(second.GetDocument().IsDirty());
    using Ant::Editor::EditorSceneDialogs;
    using Ant::Editor::GameTemplate;
    EditorSceneDialogs dialogs(second);
    REQUIRE(doc.CreateActor("Unsaved"));
    dialogs.CreateProject(parent/"Cancel/Cancel.antproject",GameTemplate::ThirdPerson);
    CHECK(dialogs.GetPrompt()==EditorSceneDialogs::Prompt::Changes);
    dialogs.Cancel();
    CHECK_FALSE(fs::exists(parent/"Cancel"));
    CHECK(doc.GetSceneId()==scene);
    CHECK(doc.IsDirty());
}

#if defined(_WIN32)
TEST_CASE("Editor template cards, project picker and Play toolbar respond in an isolated ImGui context",
          "[Editor][Projects][UI]")
{
    using namespace Ant::Editor;
    namespace fs=std::filesystem;
    const auto root=fs::temp_directory_path()/("EditorUI-"+Ant::Guid::NewGuid().ToString());
    struct Workspace
    {
        fs::path path;
        ~Workspace() { std::error_code ec; fs::remove_all(path,ec); }
    } work{root};
    REQUIRE(fs::create_directory(root));
    EditorContext editor;
    auto& browser=editor.GetProjectBrowser();
    const auto history=root/"Recent.txt";
    browser.LoadRecent(history);
    browser.Remember(root/"Previous/Previous.antproject");
    browser.LoadRecent(history);
    // No platform backend or OS input. All coordinates belong to this private frame.
    struct Session
    {
        ImGuiContext* previous=ImGui::GetCurrentContext();
        ImGuiContext* context=ImGui::CreateContext();
        Session() { ImGui::SetCurrentContext(context); }
        ~Session() { ImGui::DestroyContext(context); ImGui::SetCurrentContext(previous); }
    } session;
    auto& io=ImGui::GetIO();
    io.DisplaySize={1280,720};
    io.IniFilename=nullptr;
    io.ConfigFlags|=ImGuiConfigFlags_DockingEnable;
    io.Fonts->AddFontDefault();
    unsigned char* pixels=nullptr;
    int w=0, h=0;
    io.Fonts->GetTexDataAsRGBA32(&pixels,&w,&h);
    const auto frame=[&](auto draw){
        ImGui::NewFrame();
        draw();
        ImGui::Render();
    };
    const auto start=[&]{ browser.Draw({}); };
    const auto click=[&](float x,float y,auto draw){
        io.AddMousePosEvent(x,y);
        frame(draw);
        io.AddMouseButtonEvent(0,true);
        frame(draw);
        io.AddMouseButtonEvent(0,false);
        frame(draw);
    };
    struct LauncherItems
    {
        std::map<std::string,std::pair<ImVec2,int>> items;
        ImGuiTrace::Observer saved=ImGuiTrace::current;
        LauncherItems()
        {
            ImGuiTrace::current={this,[](void* state,std::string_view panel,std::string_view item,std::string_view text){
                if(panel!="Launcher") return;
                const auto a=ImGui::GetItemRectMin(),b=ImGui::GetItemRectMax();
                static_cast<LauncherItems*>(state)->items[std::string(item)+"/"+std::string(text)]=
                    {{(a.x+b.x)*.5f,(a.y+b.y)*.5f},ImGui::GetFrameCount()};
            }};
        }
        ~LauncherItems() {ImGuiTrace::current=saved;}
    } launcher;
    const auto choose=[&](const char* id,auto draw){
        CAPTURE(id);
        frame(draw);
        const auto hit=launcher.items.find(id);
        REQUIRE(hit!=launcher.items.end());
        REQUIRE(hit->second.second==ImGui::GetFrameCount());
        const auto centre=hit->second.first;
        CHECK(centre.x>0);
        CHECK(centre.y>0);
        CHECK(centre.x<io.DisplaySize.x);
        CHECK(centre.y<io.DisplaySize.y);
        click(centre.x,centre.y,draw);
    };
    frame(start);
    choose("Template/first-person",start);
    choose("Workspace/Four views",start);
    choose("Accept/Create",start);
    const auto request=browser.TakeRequest();
    REQUIRE(request);
    CHECK(request->m_Template==GameTemplate::FirstPerson);
    CHECK(request->m_Workspace==FirstWorkspace::FourViews);
    CHECK(request->m_bCreate);
    CHECK(request->m_File==root/"MyProject/MyProject.antproject");
    const auto modal=[&]{
        ImGui::Begin("Host");
        browser.DrawPicker(std::nullopt);
        ImGui::End();
    };
    frame([&]{
        ImGui::Begin("Host");
        browser.DrawPicker(false);
        ImGui::End();
    });
    choose("Project/Previous",modal);
    choose("Project/Pin",modal);
    CHECK(browser.IsPinned(root/"Previous/Previous.antproject"));
    choose("Source/Pinned",modal);
    choose("Library/Switch view",modal);
    choose("Project/Previous",modal);
    choose("Accept/Open",modal);
    auto open=browser.TakeRequest();
    REQUIRE(open);
    CHECK_FALSE(open->m_bCreate);
    CHECK(open->m_File==root/"Previous/Previous.antproject");
    {
        EditorContext created;
        REQUIRE(EditorProjectBrowser::Activate(created,*request));
        EditorSceneDialogs tools(created);
        tools.SyncProjectTools();
        CHECK(tools.m_QuadView);
        CHECK(tools.m_StartupPreset=="Four views");
        CHECK(tools.m_PreferenceProblem.empty());
        EditorContext reopened;
        REQUIRE(reopened.OpenProject(request->m_File).IsValid());
        REQUIRE(reopened.GetDocument().OpenStartup());
        EditorSceneDialogs again(reopened);
        again.SyncProjectTools();
        CHECK(again.m_QuadView);
    }

    io.DisplaySize={960,540};
    choose("Page/New project",start);
    choose("Accept/Create",start);
    CHECK_FALSE(browser.TakeRequest());
    choose("Destination/Suggest",start);
    choose("Template/blank",start);
    choose("Accept/Create",start);
    const auto alternate=browser.TakeRequest();
    REQUIRE(alternate);
    CHECK(alternate->m_File==root/"MyProject2/MyProject2.antproject");
    CHECK(alternate->m_Template==GameTemplate::Blank);
    CHECK_FALSE(fs::exists(root/"MyProject2"));
    CHECK(fs::is_regular_file(request->m_File));

    io.DisplaySize={1600,900};
    browser.Remember(request->m_File);
    choose("Page/My projects",start);
    choose("Source/Recent",start);
    choose("Project/Previous",start);
    const auto key=[&](ImGuiKey letter){
        io.AddKeyEvent(letter,true);
        frame(start);
        io.AddKeyEvent(letter,false);
        frame(start);
    };
    key(ImGuiKey_End);
    key(ImGuiKey_Enter);
    const auto fromKeys=browser.TakeRequest();
    REQUIRE(fromKeys);
    CHECK(fromKeys->m_File==request->m_File);
    io.AddKeyEvent(ImGuiMod_Ctrl,true);
    frame(start);
    key(ImGuiKey_F);
    io.AddKeyEvent(ImGuiMod_Ctrl,false);
    frame(start);
    frame(start);
    CHECK(io.WantTextInput);
    io.AddInputCharactersUTF8("Previ");
    frame(start);
    key(ImGuiKey_DownArrow);
    key(ImGuiKey_Enter);
    const auto fromSearch=browser.TakeRequest();
    REQUIRE(fromSearch);
    CHECK(fromSearch->m_File==root/"Previous/Previous.antproject");
    io.DisplaySize={1280,720};
    io.AddMousePosEvent(0,0);
    REQUIRE(editor.CreateProject(root/"Empty/Empty.antproject"));
    EditorSceneDialogs dialogs(editor);
    auto dock=CreateEditorDockspacePanel(editor,dialogs);
    auto viewport=CreateEditorViewportPanel(editor,dialogs);
    auto assets=CreateAssetBrowserPanel(editor,dialogs);
    auto hierarchy=CreateSceneHierarchyPanel(editor,dialogs);
    auto inspector=CreateInspectorPanel(editor,dialogs);
    Ant::DebugUI::DebugUIViewportRect viewportRect{};
    Ant::DebugUI::DebugUIFrameContext viewportFrame;
    viewportFrame.m_RenderViewport=&viewportRect;
    bool popupOpen=false;
    const auto drawPanels=[&]{
        dock->Draw({});
        viewport->Draw(viewportFrame);
        hierarchy->Draw({});
        inspector->Draw({});
        assets->Draw({});
        popupOpen=ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup);
    };
    frame(drawPanels);
    frame(drawPanels);
    const auto levelWidth=viewportRect.m_Width;
    const auto levelHeight=viewportRect.m_Height;
    CHECK(dialogs.Layout()==EditorLayout::Level);
    dialogs.SetLayout(EditorLayout::Build);
    for(int i=0;i<5;++i) frame(drawPanels);
    CHECK(viewportRect.m_Width<levelWidth);
    CHECK(viewportRect.m_Height<levelHeight);
    const auto press=[&](ImGuiKey key){
        io.AddKeyEvent(key,true);
        frame(drawPanels);
        io.AddKeyEvent(key,false);
        frame(drawPanels);
    };
    auto& lighting=editor.GetLightingPreview();
    (void)lighting.LoadProject(root/"Empty");
    REQUIRE(lighting.m_Preset=="Scene");
    frame(drawPanels);
    const float lightingX=viewportRect.m_X+(viewportRect.m_Width<795?199.f:249.f);
    click(lightingX,viewportRect.m_Y+28,drawPanels);
    CHECK(popupOpen);
    // Close the lighting menu before routing keyboard input to Play.
    press(ImGuiKey_Escape);
    frame(drawPanels);
    CHECK_FALSE(popupOpen);
    click(io.DisplaySize.x-100,15,drawPanels);
    frame(drawPanels);
    REQUIRE(popupOpen);
    REQUIRE(ImGui::FindWindowByName("Project Settings"));
    press(ImGuiKey_Escape);
    frame(drawPanels);
    CHECK_FALSE(popupOpen);
    dialogs.m_ShowPlayer=true;
    frame(drawPanels);
    frame(drawPanels);
    REQUIRE(popupOpen);
    REQUIRE(ImGui::FindWindowByName("Player and Camera"));
    press(ImGuiKey_Escape);frame(drawPanels);
    CHECK_FALSE(popupOpen);
    dialogs.m_ReferenceRequest="asset://Game/Scenes/Startup.antscene";
    frame(drawPanels);
    frame(drawPanels);
    REQUIRE(popupOpen);
    REQUIRE(ImGui::FindWindowByName("Reference Viewer"));
    press(ImGuiKey_Escape);
    frame(drawPanels);
    REQUIRE_FALSE(popupOpen);
    const auto toggleLighting=[&]{
        io.AddKeyEvent(ImGuiMod_Ctrl,true);
        io.AddKeyEvent(ImGuiMod_Shift,true);
        frame(drawPanels);
        press(ImGuiKey_L);
        io.AddKeyEvent(ImGuiMod_Ctrl,false);
        io.AddKeyEvent(ImGuiMod_Shift,false);
        frame(drawPanels);
    };
    toggleLighting();
    REQUIRE(dialogs.m_LightingPanel);
    REQUIRE(lighting.SelectPreset("Dusk"));
    frame(drawPanels);
    const auto* mixer=ImGui::FindWindowByName("Scene Hierarchy");
    REQUIRE(mixer);
    const auto exposure=lighting.m_Lighting.m_ExposureEV;
    click(mixer->Pos.x+mixer->Size.x-38,mixer->Pos.y+73,drawPanels);
    CHECK(lighting.m_Lighting.m_ExposureEV!=exposure);
    CHECK_FALSE(editor.GetDocument().IsDirty());
    lighting.Restore();
    CHECK(lighting.m_Preset=="Scene");
    toggleLighting();
    CHECK_FALSE(dialogs.m_LightingPanel);
    frame(drawPanels);
    const auto toggleTimeline=[&]{
        io.AddKeyEvent(ImGuiMod_Ctrl,true);
        io.AddKeyEvent(ImGuiMod_Shift,true);
        frame(drawPanels);
        press(ImGuiKey_T);
        io.AddKeyEvent(ImGuiMod_Ctrl,false);
        io.AddKeyEvent(ImGuiMod_Shift,false);
        frame(drawPanels);frame(drawPanels);
    };
    dialogs.SetLayout(EditorLayout::Level);
    frame(drawPanels);
    toggleTimeline();
    auto& sequence=editor.Timeline();
    REQUIRE(sequence.IsOpen());
    const auto* strip=ImGui::FindWindowByName("Sequence##Timeline");
    REQUIRE(strip);
    REQUIRE(strip->Active);
    const auto low=strip->Pos.y;
    const auto actorsBefore=editor.GetWorld().GetActorCount();
    const auto historyBefore=editor.GetDocument().GetHistoryBytes();
    const auto keyX=strip->Pos.x+std::floor(strip->Size.x*.19f)+18;
    click(strip->Pos.x+253,low+24,drawPanels);
    REQUIRE(sequence.HasCamera());
    const auto keyY=low+43+38+17;
    io.AddMousePosEvent(keyX,keyY);frame(drawPanels);
    io.AddMouseButtonEvent(0,true);frame(drawPanels);
    io.AddMousePosEvent(keyX+138,keyY);frame(drawPanels);
    io.AddMouseButtonEvent(0,false);frame(drawPanels);frame(drawPanels);
    REQUIRE(sequence.Data().m_Tracks.front().m_Keys.size()==1);
    const auto movedFrame=sequence.Data().m_Tracks.front().m_Keys.front().m_Frame;
    CHECK(movedFrame>0);
    CHECK(sequence.Viewing());
    press(ImGuiKey_Delete);frame(drawPanels);
    CHECK(sequence.Data().m_Tracks.front().m_Keys.empty());
    io.AddKeyEvent(ImGuiMod_Ctrl,true);frame(drawPanels);
    press(ImGuiKey_Z);
    io.AddKeyEvent(ImGuiMod_Ctrl,false);frame(drawPanels);
    REQUIRE(sequence.Data().m_Tracks.front().m_Keys.size()==1);
    CHECK(sequence.Data().m_Tracks.front().m_Keys.front().m_Frame==movedFrame);
    CHECK(actorsBefore==editor.GetWorld().GetActorCount());
    CHECK(historyBefore==editor.GetDocument().GetHistoryBytes());
    CHECK_FALSE(editor.GetDocument().IsDirty());
    toggleTimeline();
    CHECK_FALSE(sequence.IsOpen());
    dialogs.SetLayout(EditorLayout::Build);
    for(int n=0;n<4;++n) frame(drawPanels);

    // The immersive window must not disturb the existing dock tree.
    const auto dockedWidth=viewportRect.m_Width;
    const auto dockedHeight=viewportRect.m_Height;
    press(ImGuiKey_F11);
    frame(drawPanels);
    CHECK(dialogs.m_FullViewport);
    CHECK(viewportRect.m_Width>dockedWidth);
    CHECK(viewportRect.m_Height>dockedHeight);
    press(ImGuiKey_F11);
    frame(drawPanels);
    CHECK_FALSE(dialogs.m_FullViewport);
    CHECK(viewportRect.m_Width==dockedWidth);
    CHECK(viewportRect.m_Height==dockedHeight);
    // Context click and fly navigation share the same button. A real
    // navigation gesture must never open the menu on release.
    const auto rightClick=[&](bool drag){
        const float x=viewportRect.m_X+viewportRect.m_Width*.5f,y=viewportRect.m_Y+viewportRect.m_Height*.5f;
        io.AddMousePosEvent(x,y);frame(drawPanels);
        io.AddMouseButtonEvent(1,true);frame(drawPanels);
        if(drag) {io.AddMousePosEvent(x+14,y+8);frame(drawPanels);}
        io.AddMouseButtonEvent(1,false);frame(drawPanels);frame(drawPanels);
    };
    const auto originalView=editor.SceneView().m_LastView;
    REQUIRE(originalView);
    rightClick(false);
    REQUIRE(popupOpen);
    CHECK(editor.SceneView().m_LastView->m_Pose.IsNearlyEqual(originalView->m_Pose));
    press(ImGuiKey_Escape);frame(drawPanels);
    rightClick(true);
    CHECK_FALSE(popupOpen);
    CHECK_FALSE(editor.SceneView().m_LastView->m_Pose.IsNearlyEqual(originalView->m_Pose));
    const auto xAxis=viewportRect.m_X+52,yAxis=viewportRect.m_Y+viewportRect.m_Height-52;
    click(xAxis,yAxis-28,drawPanels);
    frame(drawPanels);
    REQUIRE(editor.SceneView().m_LastView->m_Projection==1);
    io.AddKeyEvent(ImGuiMod_Ctrl,true);frame(drawPanels);
    press(ImGuiKey_1);
    io.AddKeyEvent(ImGuiMod_Ctrl,false);frame(drawPanels);
    REQUIRE(editor.SceneView().m_Bookmarks[0]);
    CHECK(editor.SceneView().m_Bookmarks[0]->m_Projection==1);
    click(xAxis,yAxis,drawPanels);
    frame(drawPanels);
    CHECK(editor.SceneView().m_LastView->m_Projection==0);
    press(ImGuiKey_1);
    frame(drawPanels);
    CHECK(editor.SceneView().m_LastView->m_Projection==1);
    click(xAxis,yAxis,drawPanels);
    frame(drawPanels);
    CHECK_FALSE(editor.GetDocument().IsDirty());

    // Draw the real placement shelf, drag a cube to the grid, cancel, then deliver.
    auto* library=[&]()->ImGuiWindow*{
        for(auto* window:ImGui::GetCurrentContext()->Windows)
            if(window->Active && std::string_view(window->Name).find("/Library_")!=std::string_view::npos) return window;
        return nullptr;
    }();
    REQUIRE(library);
    const auto dragCube=[&](bool cancel){
        io.AddMousePosEvent(library->Pos.x+44,library->Pos.y+46); frame(drawPanels);
        io.AddMouseButtonEvent(0,true); frame(drawPanels);
        io.AddMousePosEvent(library->Pos.x+55,library->Pos.y+47); frame(drawPanels);
        io.AddMousePosEvent(viewportRect.m_X+viewportRect.m_Width*.5f,viewportRect.m_Y+viewportRect.m_Height*.5f);
        frame(drawPanels);frame(drawPanels);
        CHECK(editor.GetWorld().GetActorCount()==3);
        if(cancel) {io.AddKeyEvent(ImGuiKey_Escape,true);frame(drawPanels);}
        io.AddMouseButtonEvent(0,false);frame(drawPanels);frame(drawPanels);
        if(cancel) {io.AddKeyEvent(ImGuiKey_Escape,false);frame(drawPanels);}
    };
    dragCube(true);
    REQUIRE(editor.GetWorld().GetActorCount()==3);
    for(int n=0;n<21;++n)frame(drawPanels);
    dragCube(false);
    REQUIRE(editor.GetWorld().GetActorCount()==4);
    frame(drawPanels);
    // Project the live object into the actual viewport, drag the Y handle and
    // verify motion in the render preview without mutating the document.
    // Cancel, commit and undo separately.
    auto& level=editor.GetDocument();
    const auto cubeId=level.GetSelectedActorId();
    const auto cubeLocation=[&]{
        auto* cube=editor.GetWorld().GetSceneObjectRegistry().ResolveActor(cubeId).m_Actor;
        REQUIRE(cube);
        return cube->GetActorLocation();
    };
    const auto initial=cubeLocation();
    const auto dragHandle=[&](bool cancel){
        const auto* view=editor.GetEditorView();
        REQUIRE(view);
        const auto clip=view->m_ViewProjectionMatrix.TransformPoint(initial);
        const auto y=viewportRect.m_Y+(1.f-static_cast<float>(clip.Y()))*viewportRect.m_Height*.5f;
        const auto x=viewportRect.m_X+(1.f+static_cast<float>(clip.X()))*viewportRect.m_Width*.5f;
        const auto revision=editor.GetWorld().GetMutationRevision();
        const auto livePose=[&] {
            const auto active=editor.GetTransformPreview();
            REQUIRE(active.size()==1);
            CHECK(active.front().m_Actor==editor.GetSelection().GetSelectedActor());
            return active.front().m_Transform.GetLocation();
        };
        io.AddMousePosEvent(x+32,y);frame(drawPanels);
        io.AddMouseButtonEvent(0,true);frame(drawPanels);
        REQUIRE(level.IsTransactionActive());
        io.AddMousePosEvent(x+54,y);frame(drawPanels);
        CHECK(livePose().Y()>initial.Y());
        const auto midway=livePose();
        io.AddMousePosEvent(x+88,y);frame(drawPanels);
        const auto released=livePose();
        CHECK(released.Y()>midway.Y());
        CHECK(cubeLocation().Equals(initial,1.e-7));
        CHECK(editor.GetWorld().GetMutationRevision()==revision);
        if(cancel) press(ImGuiKey_Escape);
        io.AddMouseButtonEvent(0,false);frame(drawPanels);frame(drawPanels);
        REQUIRE_FALSE(level.IsTransactionActive());
        CHECK(editor.GetTransformPreview().empty());
        if(cancel)
        {
            CHECK(cubeLocation().Equals(initial,1.e-7));
            CHECK(editor.GetWorld().GetMutationRevision()==revision);
        }
        else CHECK(cubeLocation().Equals(released,1.e-7));
    };
    io.AddKeyEvent(ImGuiMod_Ctrl,true);
    frame(drawPanels);
    press(ImGuiKey_C);
    CHECK(level.ClipboardCount()==1);
    press(ImGuiKey_V);
    REQUIRE(editor.GetWorld().GetActorCount()==5);
    press(ImGuiKey_Z);
    io.AddKeyEvent(ImGuiMod_Ctrl,false); frame(drawPanels);
    REQUIRE(editor.GetWorld().GetActorCount()==4);
    io.AddKeyEvent(ImGuiMod_Ctrl,true);frame(drawPanels);
    press(ImGuiKey_A);
    CHECK(level.GetSelectedActorIds().size()==4);
    press(ImGuiKey_I);
    CHECK(level.GetSelectedActorIds().empty());
    io.AddKeyEvent(ImGuiMod_Ctrl,false);
    REQUIRE(level.SelectActor(cubeId));
    frame(drawPanels);
    dragHandle(true);
    dragHandle(false);
    REQUIRE(level.Undo());
    CHECK(cubeLocation().Equals(initial,1.e-7));
    REQUIRE(editor.GetDocument().Undo());
    frame(drawPanels);
    CHECK(editor.GetWorld().GetActorCount()==3);

    auto& doc=editor.GetDocument();
    const auto actor=doc.GetSelectedActorId();
    const auto location=[&]{
        const auto* selected=editor.GetWorld().GetSceneObjectRegistry().ResolveActor(actor).m_Actor;
        REQUIRE(selected);
        return selected->GetActorLocation();
    };
    auto child=[](std::string_view name)->ImGuiWindow*{
        for (auto* window:ImGui::GetCurrentContext()->Windows)
            if(window->Active && std::string_view(window->Name).find(name)!=std::string_view::npos) return window;
        return nullptr;
    };
    auto* properties=child("Inspector/Properties");
    REQUIRE(properties);
    const auto startPos=location();
    const auto drag=[&](bool cancel){
        const float x=properties->Pos.x+107, y=properties->Pos.y+34;
        io.AddMousePosEvent(x,y); frame(drawPanels);
        io.AddMouseButtonEvent(0,true); frame(drawPanels);
        io.AddMousePosEvent(x+19,y); frame(drawPanels);
        io.AddMousePosEvent(x+43,y); frame(drawPanels);
        CHECK_FALSE(doc.IsDirty());
        if(cancel) press(ImGuiKey_Escape);
        io.AddMouseButtonEvent(0,false); frame(drawPanels); frame(drawPanels);
    };
    drag(true);
    CHECK_FALSE(doc.IsDirty());
    // A second press inside the double-click interval goes to numeric text entry.
    for(int i=0;i<21;++i) frame(drawPanels);
    drag(false);
    REQUIRE(doc.IsDirty());
    CHECK(location().X()>startPos.X());
    CHECK(location().Y()==startPos.Y());
    CHECK(location().Z()==startPos.Z());
    REQUIRE(doc.Undo());
    CHECK_FALSE(doc.IsDirty());
    CHECK(location().Equals(startPos,1.e-8));
    frame(drawPanels);

    io.AddKeyEvent(ImGuiMod_Ctrl,true); frame(drawPanels);
    press(ImGuiKey_K);
    io.AddKeyEvent(ImGuiMod_Ctrl,false); frame(drawPanels);
    REQUIRE(popupOpen);
    io.AddInputCharactersUTF8("add empty");
    frame(drawPanels);
    press(ImGuiKey_Enter);
    frame(drawPanels);
    CHECK_FALSE(popupOpen);
    REQUIRE(editor.GetWorld().GetActorCount()==4);
    REQUIRE(doc.Undo());
    CHECK_FALSE(doc.IsDirty());
    REQUIRE(editor.GetWorld().GetActorCount()==3);
    frame(drawPanels);
    press(ImGuiKey_F2);
    REQUIRE(popupOpen);
    press(ImGuiKey_Escape);
    frame(drawPanels);
    CHECK_FALSE(popupOpen);
    CHECK_FALSE(doc.IsDirty());

    // A search field owns text-edit shortcuts. Double-clicking the filtered mesh uses
    // the same undoable action as the asset's context menu.
    io.AddKeyEvent(ImGuiMod_Ctrl,true); frame(drawPanels);
    press(ImGuiKey_Space);
    io.AddKeyEvent(ImGuiMod_Ctrl,false); frame(drawPanels);
    frame(drawPanels);
    REQUIRE(io.WantTextInput);
    io.AddInputCharactersUTF8("Block");
    frame(drawPanels);
    press(ImGuiKey_Delete);
    CHECK_FALSE(doc.IsDirty());
    REQUIRE(dialogs.m_ContentDrawer);
    auto* content=child("Content Drawer##floating/Content");
    REQUIRE(content);
    for(int i=0;i<2;++i) click(content->Pos.x+46,content->Pos.y+32,drawPanels);
    REQUIRE(editor.GetWorld().GetActorCount()==4);
    CHECK(doc.IsDirty());
    const auto* placed=editor.GetWorld().GetSceneObjectRegistry().ResolveActor(doc.GetSelectedActorId()).m_Actor;
    REQUIRE(placed);
    CHECK(placed->GetDebugLabel()=="Block");
    REQUIRE(doc.Undo());
    CHECK_FALSE(doc.IsDirty());
    frame(drawPanels);
    press(ImGuiKey_F5);
    REQUIRE(editor.IsPlaying());
    press(ImGuiKey_F5);
    CHECK(editor.IsPlayPaused());
    press(ImGuiKey_Escape);
    CHECK_FALSE(editor.IsPlaying());
    CHECK_FALSE(editor.GetDocument().IsDirty());
    const auto ctrl=[&](ImGuiKey key){
        io.AddKeyEvent(ImGuiMod_Ctrl,true); frame(drawPanels);
        press(key);
        io.AddKeyEvent(ImGuiMod_Ctrl,false); frame(drawPanels);
        frame(drawPanels);
    };
    frame(drawPanels);
    press(ImGuiKey_H);
    CHECK(editor.SceneView().m_Hidden.contains(doc.GetSelectedActorId()));
    CHECK_FALSE(editor.CanEditSelection());
    ctrl(ImGuiKey_H);
    CHECK(editor.SceneView().m_Hidden.empty());
    CHECK(editor.CanEditSelection());
    ctrl(ImGuiKey_Space);
    REQUIRE(dialogs.m_ContentDrawer);
    REQUIRE(io.WantTextInput);
    ctrl(ImGuiKey_Space);
    CHECK_FALSE(dialogs.m_ContentDrawer);
    ctrl(ImGuiKey_Space);
    press(ImGuiKey_F11);
    CHECK_FALSE(dialogs.m_ContentDrawer);
    CHECK(dialogs.m_FullViewport);
    press(ImGuiKey_F11);
    frame(drawPanels);
    REQUIRE_FALSE(doc.IsDirty());
    ctrl(ImGuiKey_O);
    REQUIRE(dialogs.GetPrompt()==EditorSceneDialogs::Prompt::OpenPath);
    press(ImGuiKey_Escape);
    frame(drawPanels);
    CHECK_FALSE(dialogs.IsBusy());
    ctrl(ImGuiKey_N);
    REQUIRE(popupOpen);
    REQUIRE(child("New Level"));
    press(ImGuiKey_Enter);
    frame(drawPanels);
    REQUIRE(doc.GetPath().empty());
    REQUIRE(editor.GetWorld().GetActorCount()==4);
    REQUIRE(doc.IsDirty());
    ctrl(ImGuiKey_S);
    REQUIRE(dialogs.GetPrompt()==EditorSceneDialogs::Prompt::SavePath);
    REQUIRE(io.WantTextInput);
    io.AddInputCharactersUTF8("Courtyard");
    frame(drawPanels);
    press(ImGuiKey_Enter);
    frame(drawPanels);
    INFO(dialogs.GetError());
    REQUIRE_FALSE(dialogs.IsBusy());
    CHECK_FALSE(doc.IsDirty());
    CHECK(doc.GetPath().filename()=="Courtyard.antscene");
    CHECK(fs::is_regular_file(root/"Empty/Content/Scenes/Courtyard.antscene"));
    io.AddKeyEvent(ImGuiMod_Alt,true); frame(drawPanels);
    press(ImGuiKey_S);
    io.AddKeyEvent(ImGuiMod_Alt,false); frame(drawPanels);
    CHECK(editor.IsPlaying());
    press(ImGuiKey_Escape);
    CHECK_FALSE(editor.IsPlaying());
    CHECK_FALSE(doc.IsDirty());
    REQUIRE(editor.SelectActors(std::array{std::string("Floor")}));
    frame(drawPanels);
    ctrl(ImGuiKey_B);
    REQUIRE(dialogs.m_ContentDrawer);
    CHECK(dialogs.m_RevealAsset.empty());
    press(ImGuiKey_Escape);
    frame(drawPanels);
    REQUIRE_FALSE(dialogs.m_ContentDrawer);
    ctrl(ImGuiKey_G);
    REQUIRE(popupOpen);
    REQUIRE(child("Actor folder"));
    io.AddInputCharactersUTF8("Structure/Platforms");
    frame(drawPanels);
    press(ImGuiKey_Enter);
    frame(drawPanels);
    REQUIRE_FALSE(popupOpen);
    REQUIRE(doc.GetActorFolders().size()==1);
    CHECK(doc.GetActorFolders().front().m_Folder=="Structure/Platforms");
    ctrl(ImGuiKey_Z);
    CHECK_FALSE(doc.IsDirty());
    CHECK(doc.GetActorFolders().empty());
    io.AddKeyEvent(ImGuiMod_Shift,true);frame(drawPanels);
    ctrl(ImGuiKey_F);
    io.AddKeyEvent(ImGuiMod_Shift,false);frame(drawPanels);
    REQUIRE(popupOpen);
    io.AddInputCharactersUTF8("Sun");frame(drawPanels);
    press(ImGuiKey_Enter);frame(drawPanels);
    CHECK_FALSE(popupOpen);
    const auto sun=editor.GetWorld().GetSceneObjectRegistry().ResolveActor(doc.GetSelectedActorId());
    REQUIRE(sun.IsResolved());
    CHECK(sun.m_Actor->GetDebugLabel()=="Sun");
    ctrl(ImGuiKey_P);
    REQUIRE(popupOpen);
    io.AddInputCharactersUTF8("Sphere");frame(drawPanels);
    ctrl(ImGuiKey_Enter);
    REQUIRE(dialogs.m_ContentDrawer);
    press(ImGuiKey_Escape);frame(drawPanels);
    CHECK_FALSE(doc.IsDirty());
}
TEST_CASE("Material brush samples actual sections, cancels, and commits a group on mouse release",
          "[Editor][AssetViewer][MaterialBrush]")
{
    using namespace Ant::Editor;
    using namespace Ant::Math;
    namespace fs=std::filesystem;
    struct Temporary
    {
        fs::path root=fs::temp_directory_path()/("Surface-"+Ant::Guid::NewGuid().ToString());
        ~Temporary(){std::error_code ec;fs::remove_all(root,ec);}
    } temporary;
    struct FrameSession
    {
        ImGuiContext* previous=ImGui::GetCurrentContext();
        ImGuiContext* active=ImGui::CreateContext();
        FrameSession(){ImGui::SetCurrentContext(active);}
        ~FrameSession(){ImGui::DestroyContext(active);ImGui::SetCurrentContext(previous);}
    } session;
    auto& io=ImGui::GetIO();
    io.IniFilename=io.LogFilename=nullptr;
    io.ConfigFlags|=ImGuiConfigFlags_DockingEnable;
    io.BackendFlags|=ImGuiBackendFlags_RendererHasVtxOffset;
    io.DisplaySize={1280,720};
    io.DeltaTime=1.f/60;
    REQUIRE(io.Fonts->Build());
    EditorContext context;
    REQUIRE(context.CreateProject(temporary.root/"Surface.antproject",false,GameTemplate::ThirdPerson));
    auto& document=context.GetDocument();
    auto& world=context.GetWorld();
    REQUIRE(context.SelectActors(std::array{std::string("Cargo 1"),std::string("Cargo 2")}));
    const auto ids=document.GetSelectedActorIds();
    REQUIRE(ids.size()==2);
    const auto shape=[&](int i){
        const auto* owner=world.GetSceneObjectRegistry().ResolveActor(ids[i]).m_Actor;
        REQUIRE(owner);
        const auto* mesh=owner->GetComponent<Ant::Scene::StaticMeshComponent>();
        REQUIRE(mesh);
        return mesh;
    };
    std::vector<Ant::Scene::SceneObjectId> targets;
    for(int i=0;i<2;++i)
    {
        const auto* mesh=shape(i);
        auto pose=mesh->GetWorldTransform();
        pose.SetLocation({1.7,i?2.1:-1.8,1.4});
        REQUIRE(document.SetTransform(ids[i],pose));
        targets.push_back(mesh->GetSceneObjectId());
    }
    REQUIRE(document.Save());
    const auto material=Ant::Asset::AssetReference::Parse("asset://Game/Starter/Bronze.antmat");
    REQUIRE(material);
    const auto value=material.GetValue();
    const auto authored=document.GetCanonicalScene();
    REQUIRE(authored);
    context.SceneView().m_Locked.insert(ids.back());
    CHECK_FALSE(document.AssignMaterial(targets,value));
    context.SceneView().m_Locked.clear();
    const std::array invalid{targets.front(),ids.front()};
    CHECK_FALSE(document.AssignMaterial(invalid,value));
    CHECK_FALSE(document.AssignMaterial(targets,shape(0)->GetStaticMeshReference()));
    CHECK_FALSE(document.AssignMaterial(targets,{}));
    CHECK(document.GetCanonicalScene().GetValue()==authored.GetValue());
    EditorSceneDialogs dialogs(context);
    auto dock=CreateEditorDockspacePanel(context,dialogs);
    auto viewport=CreateEditorViewportPanel(context,dialogs);
    Ant::DebugUI::DebugUIViewportRect rect;
    Ant::DebugUI::DebugUIFrameContext data;
    data.m_RenderViewport=&rect;
    auto frame=[&]{
        ImGui::NewFrame();dock->Draw({});viewport->Draw(data);ImGui::Render();
    };
    for(int i=0;i<5;++i) frame();
    REQUIRE(rect.m_bValid);
    const auto* camera=context.GetEditorView();
    REQUIRE(camera);
    const auto aim=[&](int i){
        auto centre=ActorBounds(context,shape(i)->GetOwner()->GetHandle()).centre;
        auto eye=camera->m_WorldTransform.GetLocation();
        auto hit=PickEditorSurface(context,Ray(eye,centre-eye),500.);
        REQUIRE(hit.m_Component==targets[i]);
        const auto ndc=camera->m_ViewProjectionMatrix.TransformPoint(centre);
        return ImVec2{rect.m_X+float((ndc.X()+1)*.5)*rect.m_Width,rect.m_Y+float((1-ndc.Y())*.5)*rect.m_Height};
    };
    const auto left=aim(0),right=aim(1);
    const auto press=[&] {
        io.AddMousePosEvent(left.x,left.y);frame();frame();
        io.AddMouseButtonEvent(0,true);frame();frame();
        io.AddMousePosEvent(right.x,right.y);frame();frame();
        CHECK(document.GetCanonicalScene().GetValue()==authored.GetValue());
    };
    dialogs.Paint(value);
    press();
    io.AddKeyEvent(ImGuiKey_Escape,true);frame();
    io.AddKeyEvent(ImGuiKey_Escape,false);io.AddMouseButtonEvent(0,false);frame();frame();
    CHECK_FALSE(dialogs.m_Painting);
    CHECK_FALSE(document.IsDirty());
    dialogs.Paint(value);
    press();
    io.AddMouseButtonEvent(0,false);frame();frame();
    REQUIRE(document.IsDirty());
    for(int i=0;i<2;++i)
    {
        auto centre=ActorBounds(context,shape(i)->GetOwner()->GetHandle()).centre;
        auto eye=camera->m_WorldTransform.GetLocation();
        auto hit=PickEditorSurface(context,Ray(eye,centre-eye),500.);
        CHECK(PickedMaterial(context,hit).GetAssetPath()==value.GetAssetPath());
        CHECK(shape(i)->GetLoadedMaterialHandle().IsValid());
    }
    REQUIRE(document.Undo());
    CHECK(document.GetSelectedActorIds()==ids);
    CHECK(document.GetCanonicalScene().GetValue()==authored.GetValue());
    CHECK_FALSE(document.IsDirty());
    REQUIRE(document.Redo());
    REQUIRE(document.Save());
    REQUIRE(document.Reopen());
    for(int i=0;i<2;++i) CHECK(shape(i)->GetMaterialReference().GetAssetPath()==value.GetAssetPath());
}
#endif

TEST_CASE("The package action stays offscreen and requires a saved level","[Editor][RunMode][Package]")
{
    const auto headless=Resolve({"AntEditor","--project","Test.antproject","--package-level=Demo.antscene"});
    CHECK(headless.m_ErrorMessage.empty());
    CHECK(headless.m_bPackageLevel);
    CHECK_FALSE(headless.m_bEnableRenderer);
    CHECK_FALSE(headless.ShowWindow());
    CHECK_FALSE(Resolve({"AntEditor","--package-level=Demo.antscene"}).m_ErrorMessage.empty());
    CHECK_FALSE(Resolve({"AntEditor","--project","Test.antproject","--package-level="}).m_ErrorMessage.empty());
    CHECK_FALSE(Resolve({"AntEditor","--project","Test.antproject","--package-level=A.antscene",
                         "--smoke-play-saved=B.antscene"}).m_ErrorMessage.empty());
    const auto menu=Resolve({"AntEditor","--project","Test.antproject","--package-panel"});
    CHECK(menu.m_Workspace.m_PackagePanel);
    CHECK(menu.ShowWindow());
}

TEST_CASE("Loading capture is restricted to bounded startup activation", "[Editor][RunMode]")
{
    const auto active=Resolve({"AntEditor","--render-hidden","--rhi=d3d12","--max-frames=9",
        "--smoke-open-project=Test.antproject","--loading-capture=pending.ppm","--window-capture=ready.ppm"});
    REQUIRE(active.m_ErrorMessage.empty());
    CHECK(active.m_LoadingCapture=="pending.ppm");
    CHECK_FALSE(Resolve({"AntEditor","--render-hidden","--rhi=d3d12","--max-frames=9",
        "--loading-capture=load.ppm"}).m_ErrorMessage.empty());
    CHECK_FALSE(Resolve({"AntEditor","--render-hidden","--rhi=d3d12","--max-frames=9",
        "--smoke-open-project=P","--loading-capture=a.ppm","--window-capture=a.ppm"}).m_ErrorMessage.empty());
}

TEST_CASE("Viewport camera pilot requires a selected level camera and an explicit supported format", "[Editor][RunMode]")
{
    const auto film=Resolve({"AntEditor","--project","Third.antproject","--select-actor=Camera","--pilot-camera=2.39:1"});
    REQUIRE(film.m_ErrorMessage.empty());
    REQUIRE(film.m_Workspace.m_PilotFormat);
    CHECK(*film.m_Workspace.m_PilotFormat==2);
    const auto lens=Resolve({"AntEditor","--project","Third.antproject","--select-actor=Camera","--pilot-camera"});
    REQUIRE(lens.m_ErrorMessage.empty());
    REQUIRE(lens.m_Workspace.m_PilotFormat);
    CHECK(*lens.m_Workspace.m_PilotFormat==0);
    CHECK_FALSE(Resolve({"AntEditor","--project=P","--pilot-camera"}).m_ErrorMessage.empty());
    for(auto flag:{"--pilot-camera=9:16","--pilot-camera=other","--quad-view","--timeline","--select-actor=B"})
        CHECK_FALSE(Resolve({"AntEditor","--project=P","--select-actor=A","--pilot-camera",flag}).m_ErrorMessage.empty());
}

TEST_CASE("Workspace tools honor the active editor view and reject conflicting startup actions", "[Editor][RunMode]")
{
    const auto place=Resolve({"AntEditor","--project=Room","--place-preview=Arch","--show-grid"});
    REQUIRE(place.m_ErrorMessage.empty());
    CHECK(place.m_Workspace.m_StampTool=="Arch");
    CHECK(place.m_Workspace.m_Grid==true);
    for(auto conflict:{"--place-preview=Cube","--content-drawer","--hide-grid","--lighting","--timeline","--immersive"})
        CHECK_FALSE(Resolve({"AntEditor","--project=Room","--place-preview=Cube","--show-grid",conflict}).m_ErrorMessage.empty());
    CHECK_FALSE(Resolve({"AntEditor","--project=Room","--place-preview=Unknown"}).m_ErrorMessage.empty());
    const auto locate=Resolve({"AntEditor","--project=Room","--quick-find=mesh:Cargo -locked:yes"});
    REQUIRE(locate.m_ErrorMessage.empty());
    CHECK(locate.m_Workspace.m_QuickQuery=="mesh:Cargo -locked:yes");
    CHECK_FALSE(Resolve({"AntEditor","--quick-find=Camera"}).m_ErrorMessage.empty());
    CHECK_FALSE(Resolve({"AntEditor","--project=Room","--quick-find=A","--quick-find=B"}).m_ErrorMessage.empty());
    const auto path=Resolve({"AntEditor","--project=Room","--motion-path","--select-actor=Object"});
    REQUIRE(path.m_ErrorMessage.empty());
    CHECK(path.m_Timeline);
    CHECK(path.m_Workspace.m_MotionPath);
    CHECK_FALSE(Resolve({"AntEditor","--project=Room","--motion-path","--sequence-frame=30"}).m_ErrorMessage.empty());
    const auto light=Resolve({"AntEditor","--project=Room","--light-mixer","--select-actor=Sun","--solo-light"});
    REQUIRE(light.m_ErrorMessage.empty());
    CHECK(light.m_SoloLight);
    CHECK(light.m_Workspace.m_ShowLights);
    CHECK_FALSE(Resolve({"AntEditor","--project=Room","--light-mixer","--solo-light"}).m_ErrorMessage.empty());
    CHECK_FALSE(Resolve({"AntEditor","--project=Room","--lighting","--select-actor=Sun","--solo-light"}).m_ErrorMessage.empty());
    CHECK_FALSE(Resolve({"AntEditor","--project=Room","--motion-path","--light-mixer"}).m_ErrorMessage.empty());
}

TEST_CASE("AntEditor validates startup window geometry", "[Editor][RunMode]")
{
    const auto mode=Resolve({"AntEditor","--window-size=960x540","--immersive"});
    CHECK(mode.m_ErrorMessage.empty());
    CHECK(mode.m_WindowWidth==960);
    CHECK(mode.m_WindowHeight==540);
    CHECK(mode.m_Workspace.m_Immersive);
    const auto picked=Resolve({"AntEditor","--project","Test.antproject","--select-actor=Item A","--select-actor=B","--frame-selection"});
    REQUIRE(picked.m_ErrorMessage.empty());
    REQUIRE(picked.m_SelectActors.size()==2);
    CHECK(picked.m_SelectActors[0]=="Item A");
    CHECK(picked.m_Workspace.m_FrameSelection);
    CHECK_FALSE(Resolve({"AntEditor","--select-actor=Item"}).m_ErrorMessage.empty());
    CHECK_FALSE(Resolve({"AntEditor","--project","Test.antproject","--select-actor="}).m_ErrorMessage.empty());
    CHECK(Resolve({"AntEditor","--layout=placement"}).m_Workspace.m_Layout==Ant::Editor::EditorLayout::Placement);
    CHECK_FALSE(Resolve({"AntEditor","--layout=build","--layout=level"}).m_ErrorMessage.empty());
    CHECK_FALSE(Resolve({"AntEditor","--layout=unknown"}).m_ErrorMessage.empty());
    CHECK(mode.m_bExplicitWindowSize);
    const auto view=Resolve({"AntEditor","--content-drawer","--view=top"});
    CHECK_FALSE(view.m_bExplicitWindowSize);
    CHECK(view.m_Workspace.m_ContentDrawer);
    CHECK(view.m_Workspace.m_Projection==Ant::Editor::EditorProjection::Top);
    CHECK_FALSE(Resolve({"AntEditor","--view=other"}).m_ErrorMessage.empty());
    CHECK_FALSE(Resolve({"AntEditor","--view=left","--view=top"}).m_ErrorMessage.empty());
    for(const auto* bad : {"--window-size=", "--window-size=abc", "--window-size=959x0", "--window-size=1280x720x"})
        CHECK_FALSE(Resolve({"AntEditor",bad}).m_ErrorMessage.empty());
    CHECK_FALSE(Resolve({"AntEditor","--window-size=960x540","--window-size=1280x720"}).m_ErrorMessage.empty());
}

TEST_CASE("AntEditor smoke mode is bounded and renderer-free", "[Editor][RunMode]")
{
    const Ant::Editor::AntEditorRunMode mode = Resolve({ "AntEditor", "--smoke" });

    CHECK_FALSE(mode.m_bEnableRenderer);
    CHECK_FALSE(mode.m_bShowProjectBrowser);
    CHECK(mode.m_ProjectFile.find("Sample.antproject") != std::string::npos);
    CHECK(mode.m_bEnableDebugUI);
    CHECK(mode.m_RHIBackend == Ant::RHI::RHIBackendType::Default);
    CHECK(mode.m_MaxFrames == 3);
}

TEST_CASE("AntEditor render smoke mode is bounded and renderer-enabled", "[Editor][RunMode]")
{
    const Ant::Editor::AntEditorRunMode mode = Resolve({ "AntEditor", "--smoke-render" });

    CHECK(mode.m_bEnableRenderer);
    CHECK(mode.m_bEnableDebugUI);
    CHECK(mode.m_RHIBackend == Ant::RHI::RHIBackendType::Default);
    CHECK(mode.m_MaxFrames == 3);
}

TEST_CASE("AntEditor validates smoke-only renderer failure stages", "[Editor][RunMode][Failure]")
{
    const Ant::Editor::AntEditorRunMode validMode = Resolve({
        "AntEditor",
        "--smoke-render",
        "--smoke-fail-stage=submit",
    });
    REQUIRE(validMode.m_SmokeFailureStage.has_value());
    CHECK(*validMode.m_SmokeFailureStage == Ant::Render::FirstLightFrameStage::Submit);
    CHECK(validMode.m_ErrorMessage.empty());

    const Ant::Editor::AntEditorRunMode nonSmokeMode = Resolve({
        "AntEditor",
        "--smoke-fail-stage=sync-world",
    });
    CHECK_FALSE(nonSmokeMode.m_ErrorMessage.empty());

    const Ant::Editor::AntEditorRunMode missingMode = Resolve({
        "AntEditor",
        "--smoke-render",
        "--smoke-fail-stage",
    });
    CHECK_FALSE(missingMode.m_ErrorMessage.empty());

    const Ant::Editor::AntEditorRunMode emptyMode = Resolve({
        "AntEditor",
        "--smoke-render",
        "--smoke-fail-stage=",
    });
    CHECK_FALSE(emptyMode.m_ErrorMessage.empty());

    const Ant::Editor::AntEditorRunMode unknownMode = Resolve({
        "AntEditor",
        "--smoke-render",
        "--smoke-fail-stage=unknown",
    });
    CHECK_FALSE(unknownMode.m_ErrorMessage.empty());
}

TEST_CASE("AntEditor resize smoke suspends and restores across bounded frames", "[Editor][RunMode][Resize]")
{
    const Ant::Editor::AntEditorRunMode mode = Resolve({ "AntEditor", "--smoke-resize" });
    const std::string listener = ReadAntEditorProgramFile("src/AntEditorListener.h");
    const std::string cmake = ReadAntEditorProgramFile("CMakeLists.txt");

    CHECK(mode.m_bEnableRenderer);
    CHECK(mode.m_bSmokeResize);
    CHECK(mode.m_MaxFrames == 6);

    const std::size_t firstResize = listener.find("Resize(960, 540)");
    const std::size_t suspendedResize = listener.find("Resize(0, 0)");
    const std::size_t restoredResize = listener.find("Resize(1280, 720)");
    REQUIRE(firstResize != std::string::npos);
    REQUIRE(suspendedResize != std::string::npos);
    REQUIRE(restoredResize != std::string::npos);
    CHECK(firstResize < suspendedResize);
    CHECK(suspendedResize < restoredResize);
    CHECK(listener.find("m_ResizeSmokeFrame == 6") != std::string::npos);
    CHECK(listener.find("suspendedFrames == 2") != std::string::npos);
    CHECK(listener.find("appliedResizes == 2") != std::string::npos);
    CHECK(listener.find("presentedFrames == 4") != std::string::npos);
    CHECK(listener.find("ResizeRecoveryResult program=AntEditor") != std::string::npos);
    CHECK(listener.find(".m_Surface = expectedFrames * 2") != std::string::npos);
    CHECK(listener.find(".m_Shadow = 0") != std::string::npos);
    CHECK(listener.find(".m_Composite = bTonemapSupported ? expectedFrames : 0") != std::string::npos);

    const std::size_t resizeSmokeTest = cmake.find("NAME AntEditorD3D12ResizeSmoke");
    REQUIRE(resizeSmokeTest != std::string::npos);
    const std::string resizeSmokeContract = cmake.substr(resizeSmokeTest, 1200);
    CHECK(resizeSmokeContract.find("-DANT_SMOKE_MAX_FRAMES=6") != std::string::npos);
    CHECK(resizeSmokeContract.find("-DANT_SMOKE_EXPECTED_FRAMES=4") != std::string::npos);
    CHECK(resizeSmokeContract.find("-DANT_SMOKE_EXPECTED_PRESENTED=4") != std::string::npos);
    CHECK(resizeSmokeContract.find("-DANT_SMOKE_EXPECTED_DRAWS=12") != std::string::npos);
    CHECK(resizeSmokeContract.find("-DANT_SMOKE_EXPECTED_PASSES=12") != std::string::npos);
    CHECK(resizeSmokeContract.find("-DANT_SMOKE_EXPECTED_SUSPENDED=2") != std::string::npos);
    CHECK(resizeSmokeContract.find("-DANT_SMOKE_EXPECTED_APPLIED=2") != std::string::npos);
}

TEST_CASE("AntEditor render mode can select D3D12 explicitly", "[Editor][RunMode][RHI]")
{
    const Ant::Editor::AntEditorRunMode mode =
        Resolve({ "AntEditor", "--smoke-render", "--rhi=d3d12" });

    CHECK(mode.m_bEnableRenderer);
    CHECK(mode.m_bEnableDebugUI);
    CHECK(mode.m_RHIBackend == Ant::RHI::RHIBackendType::D3D12);
    CHECK(mode.m_MaxFrames == 3);
}

TEST_CASE("AntEditor render mode can select NullRHI without DebugUI", "[Editor][RunMode][RHI]")
{
    const Ant::Editor::AntEditorRunMode mode =
        Resolve({ "AntEditor", "--smoke-render", "--rhi=null" });

    CHECK(mode.m_bEnableRenderer);
    CHECK_FALSE(mode.m_bEnableDebugUI);
    CHECK(mode.m_RHIBackend == Ant::RHI::RHIBackendType::Null);
    CHECK(mode.m_MaxFrames == 3);
}

TEST_CASE("AntEditor max frames argument overrides smoke defaults", "[Editor][RunMode]")
{
    const Ant::Editor::AntEditorRunMode smokeMode = Resolve(
        { "AntEditor", "--smoke", "--max-frames", "5" });
    const Ant::Editor::AntEditorRunMode renderMode = Resolve(
        { "AntEditor", "--smoke-render", "--max-frames", "7" });

    CHECK_FALSE(smokeMode.m_bEnableRenderer);
    CHECK(smokeMode.m_MaxFrames == 5);
    CHECK(renderMode.m_bEnableRenderer);
    CHECK(renderMode.m_MaxFrames == 7);
    CHECK(Resolve({"AntEditor","--render-hidden","--max-frames=96"}).m_MaxFrames==96);
}

TEST_CASE("AntEditor captures startup log command arguments", "[Editor][RunMode][Log]")
{
    const Ant::Editor::AntEditorRunMode separatedMode =
        Resolve({ "AntEditor", "--log-cmds", "LogCore Verbose" });
    const Ant::Editor::AntEditorRunMode equalsMode =
        Resolve({ "AntEditor", "--log-cmds=LogAntEditor VeryVerbose" });

    CHECK(separatedMode.m_LogCommands == "LogCore Verbose");
    CHECK(equalsMode.m_LogCommands == "LogAntEditor VeryVerbose");
}

TEST_CASE("The reference viewer uses one explicit asset in a project","[Editor][RunMode][Graph]")
{
    const auto mode=Resolve({"AntEditor","--project=P","--references=asset://Game/Thing.antmat"});
    REQUIRE(mode.m_ErrorMessage.empty());
    CHECK(mode.m_Workspace.m_References=="asset://Game/Thing.antmat");
    CHECK_FALSE(Resolve({"AntEditor","--references=asset://Game/Thing.antmat"}).m_ErrorMessage.empty());
    CHECK_FALSE(Resolve({"AntEditor","--project=P","--references=NoFile"}).m_ErrorMessage.empty());
    CHECK_FALSE(Resolve({"AntEditor","--project=P","--references=asset://Game/Thing.antmat",
                         "--inspect-asset=asset://Game/Thing.antmat"}).m_ErrorMessage.empty());
}

TEST_CASE("A cinematic needs an editor project and an unambiguous sample mode","[Editor][Sequence][RunMode]")
{
    const auto clip=Resolve({"AntEditor","--project=P","--timeline","--sequence-frame=0"});
    REQUIRE(clip.m_ErrorMessage.empty());
    CHECK(clip.m_Timeline);
    CHECK(clip.m_SequenceFrame==0);
    CHECK_FALSE(Resolve({"AntEditor","--timeline"}).m_ErrorMessage.empty());
    const auto take=Resolve({"AntEditor","--project=P","--rhi=d3d12","--render-hidden","--max-frames=24",
                              "--export-sequence=0:11","--sequence-format=mp4"});
    CHECK(take.m_ErrorMessage.empty());
    CHECK(take.m_ExportMovie.value_or(false));
    CHECK_FALSE(take.m_SequenceSize);
    CHECK_FALSE(Resolve({"AntEditor","--wait-for-previews"}).m_ErrorMessage.empty());
    CHECK_FALSE(Resolve({"AntEditor","--project=P","--render-hidden","--rhi=d3d12","--max-frames=1",
                         "--wait-for-previews"}).m_ErrorMessage.empty());
    const auto warm=Resolve({"AntEditor","--project=P","--rhi=d3d12","--render-hidden","--max-frames=240",
                             "--wait-for-previews"});
    CHECK(warm.m_ErrorMessage.empty());
    CHECK(warm.m_WaitForPreviews);
    CHECK_FALSE(Resolve({"AntEditor","--smoke-asset-once"}).m_ErrorMessage.empty());
    const auto once=Resolve({"AntEditor","--project=P","--rhi=d3d12","--render-hidden","--max-frames=180",
        "--smoke-asset=asset://Game/Starter/Bronze.antmat","--wait-for-previews","--smoke-asset-once"});
    REQUIRE(once.m_ErrorMessage.empty());
    CHECK(once.m_RetainLevel);
    CHECK(once.m_WarmVirtualPreviews);
    CHECK(once.m_PacePreviewPublication);
    CHECK(once.m_UsePipelineLibrary);
    const auto memoryOnly=Resolve({"AntEditor","--project=P","--no-pipeline-library"});
    CHECK(memoryOnly.m_bReusePipelines);
    CHECK_FALSE(memoryOnly.m_UsePipelineLibrary);
    CHECK_FALSE(Resolve({"AntEditor","--project=P","--no-pipeline-cache"}).m_UsePipelineLibrary);
    const auto autoPlay=Resolve({"AntEditor","--project=P","--rhi=d3d12","--play-in-viewport"});
    REQUIRE(autoPlay.m_ErrorMessage.empty());
    CHECK(autoPlay.m_PlayInViewport);
    const auto loading=Resolve({"AntEditor","--project=P","--performance=loading"});
    REQUIRE(loading.m_ErrorMessage.empty());
    CHECK(loading.m_bPerformance);
    CHECK(loading.m_PerformancePage==3);
    CHECK_FALSE(Resolve({"AntEditor","--project=P","--performance=other"}).m_ErrorMessage.empty());
    CHECK_FALSE(Resolve({"AntEditor","--project=P","--performance","--performance=loading"}).m_ErrorMessage.empty());
    const auto cycle=Resolve({"AntEditor","--project=P","--rhi=d3d12","--render-hidden","--editor-fps=60",
        "--editor-profile=run.csv","--max-frames=540","--smoke-play-cycle"});
    REQUIRE(cycle.m_ErrorMessage.empty());
    CHECK(cycle.m_CheckPlayCycles);
    CHECK_FALSE(cycle.m_PlayInViewport);
    CHECK_FALSE(Resolve({"AntEditor","--project=P","--smoke-play-cycle"}).m_ErrorMessage.empty());
    CHECK_FALSE(Resolve({"AntEditor","--project=P","--rhi=d3d12","--render-hidden","--editor-fps=60",
        "--editor-profile=run.csv","--max-frames=540","--smoke-play-cycle","--play-in-viewport"}).m_ErrorMessage.empty());
    CHECK_FALSE(Resolve({"AntEditor","--project=P","--rhi=d3d12","--render-hidden","--editor-fps=60",
        "--editor-profile=run.csv","--max-frames=120","--smoke-play-cycle"}).m_ErrorMessage.empty());
    CHECK_FALSE(Resolve({"AntEditor","--play-in-viewport"}).m_ErrorMessage.empty());
    CHECK_FALSE(Resolve({"AntEditor","--project=P","--play-in-viewport","--play-sequence"}).m_ErrorMessage.empty());
    CHECK_FALSE(Resolve({"AntEditor","--project=P","--play-in-viewport","--inspect-asset=asset://Game/M.antmesh"}).m_ErrorMessage.empty());
    const auto unpaced=Resolve({"AntEditor","--project=P","--rhi=d3d12","--render-hidden",
        "--max-frames=180","--no-editor-preview-pacing"});
    REQUIRE(unpaced.m_ErrorMessage.empty());
    CHECK_FALSE(unpaced.m_PacePreviewPublication);
    CHECK(unpaced.m_WarmVirtualPreviews);
    CHECK(once.m_AssetCycleOnce);
    CHECK_FALSE(Resolve({"AntEditor","--project=P","--material-in-level"}).m_ErrorMessage.empty());
    const auto materialContext=Resolve({"AntEditor","--project=P","--material-in-level","--material-graph",
        "--inspect-asset=asset://Game/Starter/Bronze.antmat"});
    REQUIRE(materialContext.m_ErrorMessage.empty());
    CHECK(materialContext.m_MaterialLevel);
    CHECK(materialContext.m_MaterialGraph);
    CHECK_FALSE(Resolve({"AntEditor","--project=P","--compare-lighting=Dusk"}).m_ErrorMessage.empty());
    const auto wipe=Resolve({"AntEditor","--project=P","--render-hidden","--rhi=d3d12","--max-frames=120",
        "--window-capture=window.ppm","--compare-lighting=Scene","--lighting-preset=Dusk"});
    REQUIRE(wipe.m_ErrorMessage.empty());
    CHECK(wipe.m_ReferenceLighting=="Scene");
    CHECK(wipe.m_LightingPreset=="Dusk");
    const auto portrait=Resolve({"AntEditor","--project=P","--rhi=d3d12","--render-hidden","--max-frames=24",
                                 "--sequence-size=1080x1920","--window-size=960x540",
                                 "--export-sequence=0:11","--sequence-format=mp4"});
    CHECK(portrait.m_ErrorMessage.empty());
    REQUIRE(portrait.m_SequenceSize);
    CHECK(portrait.m_SequenceSize->m_Width==1080);
    CHECK(portrait.m_SequenceSize->m_Height==1920);
    CHECK(portrait.m_WindowWidth==960);
    CHECK_FALSE(Resolve({"AntEditor","--project=P","--sequence-size=1920x1080"}).m_ErrorMessage.empty());
    for(const char* size:{"--sequence-size","--sequence-size=-1x512","--sequence-size=0x0",
                          "--sequence-size=1080x127","--sequence-size=1080x1920p","--sequence-size=8192x540",
                          "--sequence-size=3840x2161","--sequence-size=501x502","--sequence-size=540x801"})
        CHECK_FALSE(Resolve({"AntEditor","--project=P","--rhi=d3d12","--render-hidden","--max-frames=24",
                             "--export-sequence=0:11",size,"--sequence-format=mp4"}).m_ErrorMessage.empty());
    CHECK_FALSE(Resolve({"AntEditor","--project=P","--rhi=d3d12","--render-hidden","--max-frames=24",
                         "--sequence-size=128x128","--export-sequence=0:11","--sequence-size=1280x720"}).m_ErrorMessage.empty());
    CHECK_FALSE(Resolve({"AntEditor","--project=P","--export-sequence=0:3"}).m_ErrorMessage.empty());
    CHECK_FALSE(Resolve({"AntEditor","--project=P","--render-hidden","--rhi=d3d12","--max-frames=12",
                         "--export-sequence=0:0"}).m_ErrorMessage.empty());
    CHECK_FALSE(Resolve({"AntEditor","--project=P","--sequence-format=mp4"}).m_ErrorMessage.empty());
    CHECK_FALSE(Resolve({"AntEditor","--project=P","--sequence-frame=-1"}).m_ErrorMessage.empty());
    CHECK_FALSE(Resolve({"AntEditor","--project=P","--play-sequence","--sequence-frame=30"}).m_ErrorMessage.empty());
    CHECK_FALSE(Resolve({"AntEditor","--project=P","--timeline","--inspect-asset=asset://Game/Cube.antmesh"}).m_ErrorMessage.empty());
}

TEST_CASE("The lighting workspace requires a project and accepts one named preset","[Editor][RunMode][Lighting]")
{
    const auto mode=Resolve({"AntEditor","--project=Work.antproject","--lighting","--lighting-preset=Dusk"});
    REQUIRE(mode.m_ErrorMessage.empty());
    CHECK(mode.m_Workspace.m_LightingPanel);
    CHECK(mode.m_LightingPreset=="Dusk");
    CHECK_FALSE(Resolve({"AntEditor","--lighting"}).m_ErrorMessage.empty());
    CHECK_FALSE(Resolve({"AntEditor","--project=P","--lighting-preset="}).m_ErrorMessage.empty());
    CHECK_FALSE(Resolve({"AntEditor","--project=P","--lighting-preset=A","--lighting-preset=B"}).m_ErrorMessage.empty());
}

TEST_CASE("AntEditor captures explicit project path arguments", "[Editor][RunMode][Project]")
{
    const Ant::Editor::AntEditorRunMode equalsMode =
        Resolve({ "AntEditor", "--project=Custom.antproject" });
    const Ant::Editor::AntEditorRunMode separatedMode =
        Resolve({ "AntEditor", "--project", "Other.antproject" });

    CHECK_FALSE(equalsMode.m_bShowProjectBrowser);
    CHECK_FALSE(separatedMode.m_bShowProjectBrowser);
    CHECK(equalsMode.m_ProjectFile == "Custom.antproject");
    CHECK(separatedMode.m_ProjectFile == "Other.antproject");
}

TEST_CASE("AntEditor scene command mode accepts an explicit batch without rendering", "[Editor][RunMode][Commands]")
{
    const auto mode = Resolve({"AntEditor", "--scene-commands", "plans/scene edits.json", "--project", "Work.antproject"});
    REQUIRE(mode.m_SceneCommands.has_value());
    CHECK(*mode.m_SceneCommands == "plans/scene edits.json");
    CHECK(mode.m_ProjectFile == "Work.antproject");
    CHECK(mode.m_ErrorMessage.empty());
    CHECK_FALSE(mode.m_bEnableRenderer);
    CHECK_FALSE(mode.m_bEnableDebugUI);
    CHECK(Resolve({"AntEditor", "--scene-commands=commands.json"}).m_SceneCommands.value() == "commands.json");
    CHECK_FALSE(Resolve({"AntEditor", "--scene-commands", "--project=p"}).m_ErrorMessage.empty());
    CHECK_FALSE(Resolve({"AntEditor", "--scene-commands=a", "--scene-commands=b"}).m_ErrorMessage.empty());
    CHECK_FALSE(Resolve({"AntEditor", "--scene-commands=a", "--smoke-render"}).m_ErrorMessage.empty());
}

TEST_CASE("Scene prompts preserve dirty edits and resolve the pending close exactly once", "[Editor][RunMode][Document][Close]")
{
    namespace fs = std::filesystem;
    using Dialogs = Ant::Editor::EditorSceneDialogs;
    struct Project
    {
        fs::path m_Root = fs::current_path() / ("EditorPrompt-" + Ant::Guid::NewGuid().ToString());
        ~Project()
        {
            std::error_code error;
            fs::remove_all(m_Root, error);
        }
    } project;
    fs::create_directories(project.m_Root / "Content");
    const fs::path descriptor = project.m_Root / "Prompt.antproject";
    std::ofstream(descriptor) << R"({"FileVersion":1,"Name":"Prompt","ContentRoots":[{"Name":"Game","Path":"Content"}]})";
    Ant::Editor::EditorContext context;
    REQUIRE(context.OpenProject(descriptor).IsValid());
    auto& doc = context.GetDocument();
    REQUIRE(doc.OpenStartup().HasValue());
    REQUIRE(doc.CreateActor("Keep me").HasValue());
    Dialogs dialogs(context);

    dialogs.Request(Dialogs::Intent::New);
    REQUIRE(dialogs.GetPrompt() == Dialogs::Prompt::Changes);
    dialogs.Cancel();
    CHECK(context.GetWorld().GetActorCount() == 1);
    CHECK(doc.IsDirty());

    dialogs.Request(Dialogs::Intent::Close);
    dialogs.Cancel();
    CHECK(dialogs.TakeCloseDecision() == std::optional<bool>{false});
    CHECK_FALSE(dialogs.TakeCloseDecision().has_value());

    dialogs.Request(Dialogs::Intent::Close);
    dialogs.Save();
    REQUIRE(dialogs.GetPrompt() == Dialogs::Prompt::SavePath);
    dialogs.SaveAs(project.m_Root / "OutsideContent.antscene");
    CHECK(dialogs.GetPrompt() == Dialogs::Prompt::Error);
    CHECK_FALSE(dialogs.GetError().empty());
    CHECK(dialogs.TakeCloseDecision() == std::optional<bool>{false});
    CHECK(doc.IsDirty());
    dialogs.Cancel();

    const auto path = project.m_Root / "Content" / "Saved.antscene";
    dialogs.Request(Dialogs::Intent::Close);
    dialogs.Save();
    dialogs.SaveAs(path);
    CHECK(dialogs.TakeCloseDecision() == std::optional<bool>{true});
    CHECK_FALSE(dialogs.TakeCloseDecision().has_value());
    REQUIRE(fs::is_regular_file(path));
    CHECK_FALSE(doc.IsDirty());

    REQUIRE(doc.CreateActor("Second actor").HasValue());
    REQUIRE(doc.WriteRecovery().HasValue());
    REQUIRE(doc.HasRecoverySnapshot());
    dialogs.Request(Dialogs::Intent::Close);
    dialogs.Discard();
    CHECK(dialogs.TakeCloseDecision() == std::optional<bool>{true});
    CHECK_FALSE(doc.HasRecoverySnapshot());

    dialogs.Request(Dialogs::Intent::New);
    dialogs.Save();
    REQUIRE(dialogs.GetPrompt() == Dialogs::Prompt::None);
    CHECK(context.GetWorld().GetActorCount() == 0);
    CHECK_FALSE(doc.IsDirty());
    dialogs.Open(path);
    CHECK(context.GetWorld().GetActorCount() == 2);
}

TEST_CASE("AntEditor rejects a project flag without a value", "[Editor][RunMode][Project]")
{
    const Ant::Editor::AntEditorRunMode terminalMode =
        Resolve({ "AntEditor", "--project" });
    const Ant::Editor::AntEditorRunMode optionMode =
        Resolve({ "AntEditor", "--project", "--smoke" });

    CHECK_FALSE(terminalMode.m_bShowProjectBrowser);
    CHECK_FALSE(optionMode.m_bShowProjectBrowser);
    CHECK(terminalMode.m_ProjectFile.empty());
    CHECK(optionMode.m_ProjectFile.empty());
}

TEST_CASE("AntEditor installs diagnostics report writer during startup", "[Editor][RunMode][Diagnostics]")
{
    const std::string main = ReadAntEditorProgramFile("src/Main.cpp");
    const std::string listener = ReadAntEditorProgramFile("src/AntEditorListener.h");

    CHECK(main.find("SetDiagnosticsReportHandler") != std::string::npos);
    CHECK(main.find("WriteDiagnosticsReport") != std::string::npos);
    CHECK(main.find("Saved/Diagnostics") != std::string::npos);
    CHECK(listener.find("GetDiagnosticsModel()") != std::string::npos);
    CHECK(listener.find("AddReport(report)") != std::string::npos);
    CHECK(listener.find("GetDiagnosticsReportHandler") != std::string::npos);
}

TEST_CASE("AntEditor normal startup does not emit a deliberate error demo", "[Editor][RunMode][Log]")
{
    const std::string listener = ReadAntEditorProgramFile("src/AntEditorListener.h");

    CHECK(listener.find("EmitLogColorDemo") == std::string::npos);
    CHECK(listener.find("Log color demo") == std::string::npos);
    CHECK(listener.find("ANT_LOG(LogAntEditor, Error, \"Log color demo") == std::string::npos);
}

TEST_CASE("AntEditor required validation mode is explicit and render bounded", "[Editor][RunMode][RHI][Validation]")
{
    const Ant::Editor::AntEditorRunMode mode = Resolve({
        "AntEditor",
        "--smoke-render",
        "--rhi=d3d12",
        "--rhi-validation=required",
    });

    CHECK(mode.m_bSmokeRender);
    CHECK(mode.m_bRequireRHIValidation);
    CHECK(mode.m_RHIBackend == Ant::RHI::RHIBackendType::D3D12);
    CHECK(mode.m_MaxFrames == 3);
}

#if defined(_WIN32)
TEST_CASE("AntEditor executable embeds per-monitor DPI and UTF-8 settings", "[Editor][Windows][DPI]")
{
    struct ResourceImage
    {
        HMODULE module = ::LoadLibraryExW(std::filesystem::path(ANT_EDITOR_EXECUTABLE).c_str(),
            nullptr, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
        ~ResourceImage() { if (module) ::FreeLibrary(module); }
    } image;
    REQUIRE(image.module != nullptr);
    const HRSRC resource = ::FindResourceW(image.module, MAKEINTRESOURCEW(1), MAKEINTRESOURCEW(24));
    REQUIRE(resource != nullptr);
    const HGLOBAL loaded = ::LoadResource(image.module, resource);
    REQUIRE(loaded != nullptr);
    const auto* data = static_cast<const char*>(::LockResource(loaded));
    REQUIRE(data != nullptr);
    const std::string_view manifest(data, ::SizeofResource(image.module, resource));
    CHECK(manifest.find("dpiAwareness") != std::string_view::npos);
    CHECK(manifest.find("PerMonitorV2") != std::string::npos);
    CHECK(manifest.find("activeCodePage") != std::string_view::npos);
    CHECK(manifest.find(">UTF-8</") != std::string_view::npos);
}
#endif

TEST_CASE("AntEditor registers NullRHI and exposes a NullRHI smoke", "[Editor][RHI]")
{
    const std::string cmake = ReadAntEditorProgramFile("CMakeLists.txt");
    const std::string main = ReadAntEditorProgramFile("src/Main.cpp");

    CHECK(cmake.find("Ant::NullRHI") != std::string::npos);
    CHECK(cmake.find("AntEditorNullRHISmoke") != std::string::npos);
    CHECK(cmake.find("ANT_SMOKE_RHI=null") != std::string::npos);
    CHECK(cmake.find("VerifyRenderSmoke.cmake") != std::string::npos);
    CHECK(main.find("#include \"NullRHI.h\"") != std::string::npos);
    CHECK(main.find("Ant::NullRHI::RegisterNullBackend()") != std::string::npos);
}

TEST_CASE("AntEditor demo scene uses project asset handles with a textured foreground", "[Editor][Material]")
{
    const std::string demoScene = ReadAntEditorProgramFile("src/AntEditorDemoScene.h");

    CHECK(demoScene.find("#include \"AssetManager.h\"") != std::string::npos);
    CHECK(demoScene.find("#include \"AssetPath.h\"") != std::string::npos);
    CHECK(demoScene.find("#include \"DirectionalLightComponent.h\"") != std::string::npos);
    CHECK(demoScene.find("asset://Game/Materials/Checker.antmat") != std::string::npos);
    CHECK(demoScene.find("EditorKeyLight") != std::string::npos);
    CHECK(demoScene.find("SetLoadedStaticMeshHandle") != std::string::npos);
    CHECK(demoScene.find("SetLoadedMaterialHandle") != std::string::npos);
    CHECK(demoScene.find("SetMaterialBaseColor") != std::string::npos);
}
