// Persistent CPU workspace checks. No Win32 backend, OS input or real desktop.
// Default CTest mode runs without frame pacing. --fps enables a normal bounded
// editor cadence for long-session checks on the same process and context.
#include "Actor.h"
#include "DebugUISystem.h"
#include "EditorAssetViewer.h"
#include "EditorContext.h"
#include "EditorCameraPilot.h"
#include "EditorInspectorModel.h"
#include "EditorImGuiTrace.h"
#include "EditorPanelRegistry.h"
#include "EditorPlacement.h"
#include "ProjectRenderSettings.h"
#include "StaticMeshAsset.h"
#include "SceneTransformPreview.h"
#include "SceneLightPreview.h"
#include "SceneComponent.h"

#include <imgui.h>
#include <imgui_internal.h>
#include <Windows.h>
#include <Psapi.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <vector>

namespace
{
    using namespace Ant::Editor;
    using Clock=std::chrono::steady_clock;
    namespace fs=std::filesystem;
    constexpr unsigned FramesPerCycle=2550;
    constexpr std::array<const char*,4> Meshes{
        "asset://Game/Starter/Kestrel.antmesh","asset://Game/Starter/Cargo.antmesh",
        "asset://Game/Starter/Scanner.antmesh","asset://Game/Starter/Viaduct.antmesh"
    };

    void Check(bool condition,std::string_view why)
    {
        if(!condition) throw std::runtime_error(std::string(why));
    }
    void Ok(const Ant::Status& status)
    {
        if(!status) throw std::runtime_error(status.GetError());
    }

    struct ImGuiSession final
    {
        ImGuiSession()
        {
            IMGUI_CHECKVERSION();
            ImGui::CreateContext();
            auto& io=ImGui::GetIO();
            io.IniFilename=io.LogFilename=nullptr;
            io.ConfigFlags|=ImGuiConfigFlags_DockingEnable;
            io.BackendFlags|=ImGuiBackendFlags_RendererHasVtxOffset;
            io.DisplaySize={1280,720};
            io.DeltaTime=1.f/30;
            Check(io.Fonts->Build(),"could not build the ImGui atlas");
        }
        ~ImGuiSession() {ImGui::DestroyContext();}
    };

    struct RunDirectory
    {
        fs::path path;
        bool transient=false;
        ~RunDirectory()
        {
            if(transient)
            {
                std::error_code ec;
                fs::remove_all(path,ec);
            }
        }
    };

    unsigned Value(std::string_view text)
    {
        unsigned value=0;
        const auto result=std::from_chars(text.data(),text.data()+text.size(),value);
        Check(result.ec==std::errc{} && result.ptr==text.data()+text.size() && value>0,"expected a positive number");
        return value;
    }

    std::string Canonical(EditorSceneDocument& doc)
    {
        auto data=doc.GetCanonicalScene();
        if(!data) throw std::runtime_error(data.GetError());
        return std::move(data.GetValue());
    }

    bool Visible(const char* name)
    {
        const auto* window=ImGui::FindWindowByName(name);
        return window && window->Active;
    }

    struct Exercise
    {
        ImGuiSession gui;
        EditorContext context;
        Ant::DebugUI::DebugUISystem ui;
        EditorPanelRegistry registry{context};
        EditorSceneDocument& document=context.GetDocument();
        EditorAssetViewer& viewer=context.AssetViewer();
        Ant::DebugUI::DebugUIViewportRect viewport{};
        std::string baseline;
        Ant::Guid first,second;
        unsigned cycle=0;
        std::uint64_t frames=0;
        struct Timing { unsigned step; const char* name; double ms; };
        std::vector<Timing> actions;

        void Timed(const char* name,const auto& operation)
        {
            const auto start=Clock::now();
            Ok(operation());
            const auto ms=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
            actions.push_back({unsigned(frames%FramesPerCycle),name,ms});
        }
        std::size_t viewportFrames=0, simulations=0, assetFrames=0, uiVertices=0;
        std::size_t peakHistory=0, maxLoaded=0;
        float width=0,height=0;
        std::size_t actorCount=0;
        std::size_t expectedAssets=0;
        bool sawAnimation=false;
        double switchMs=0,pasteMs=0,pasteUndoMs=0,createMs=0;
        EditorMaterialAppearance surface,evaluated;
        std::string sourceGraph;
        std::vector<std::pair<std::string, std::uint32_t>> retained;

        auto AssetReferences()
        {
            decltype(retained) assets;
            auto& manager=context.GetAssetManager();
            for(const auto& entry:context.GetAssetBrowserModel().GetEntries())
            {
                auto handle=manager.FindLoadedHandle(entry.m_Data.m_Path);
                if(handle.IsValid()) assets.emplace_back(entry.m_AssetPathText,manager.GetReferenceCountForTesting(handle));
            }
            std::ranges::sort(assets);
            return assets;
        }
        std::uint64_t sequenceFrames=0,graphFrames=0,graphSaves=0,sequenceEdits=0;
        std::uint64_t levelPreviews=0,comparisons=0;

        explicit Exercise(const fs::path& root)
        {
            Ok(context.CreateProject(root/"Project/Workspace.antproject",false,GameTemplate::ThirdPerson));
            (void)context.GetLightingPreview().LoadProject(context.GetProjectContext().GetProjectRoot());
            actorCount=context.GetWorld().GetActorCount();
            first=document.GetSceneId();
            const auto level=document.GetPath();
            Ok(document.SaveAs(level.parent_path()/"Second.antscene"));
            second=document.GetSceneId();
            Ok(document.OpenTab(level));
            Check(first==document.GetSceneId() && second!=first,"could not prepare level tabs");
            baseline=Canonical(document);
            registry.Register(ui);
            ImGuiTrace::current={this,[](void* instance,std::string_view panel,std::string_view item,std::string_view label){
                static_cast<Exercise*>(instance)->Observe(panel,item,label);
            }};
        }
        ~Exercise() {ImGuiTrace::current={};registry.Unregister(ui);}

        void Stable()
        {
            Check(document.GetSceneId()==first,"unexpected active document");
            Check(!document.IsDirty() && !document.HasDirtyBackgroundTab(),"clean level became dirty");
            Check(!document.IsTransactionActive() && !viewer.Active() && !context.IsPlaying(),"incomplete edit or play");
            Check(context.GetWorld().GetActorCount()==actorCount,"actor leaked into the authoring world");
            const auto current=Canonical(document);
            if(current!=baseline)
            {
                const auto mismatch=std::mismatch(current.begin(),current.end(),baseline.begin(),baseline.end());
                const auto start=static_cast<std::size_t>(mismatch.first-current.begin());
                const auto window=start>90?start-90:0;
                throw std::runtime_error("unintended authoring delta at "+std::to_string(start)+
                    " before: "+baseline.substr(window,190)+" after: "+current.substr(window,190));
            }
        }

        // Send a small range of frames for each key so modifiers, routing
        // requests and releases are processed by production ImGui shortcuts.
        void Key(unsigned step,unsigned at,ImGuiKey key,ImGuiKey modifier=ImGuiKey_None)
        {
            auto& io=ImGui::GetIO();
            if(modifier!=ImGuiKey_None && (step==at || step==at+3)) io.AddKeyEvent(modifier,step==at);
            if(step==at+1 || step==at+2) io.AddKeyEvent(key,step==at+1);
        }

        // Extend the same editor session past level and asset navigation. Exercise actual
        // ImGui shortcuts, the file-backed graph, pose sampling and independent undo.
        void Studio(unsigned step)
        {
            constexpr auto bronze="asset://Game/Starter/Bronze.antmat";
            using namespace Ant::Serialization;
            auto& timeline=context.Timeline();
            auto& io=ImGui::GetIO();
            if(step==601)
            {
                Stable();
                Ok(viewer.Open(bronze));
                Check(viewer.GraphEditable() && viewer.GraphSource().empty(),"source graph not restored");
                viewer.m_ShowGraph=true;
                viewer.m_Turntable=true;
                surface=viewer.Appearance();
            }
            Key(step,607,ImGuiKey_D,ImGuiMod_Ctrl);
            if(step==614)
            {
                Check(viewer.IsDirty() && !viewer.GraphSource().empty(),"graph duplicate was ignored");
                Check(viewer.Appearance()==surface,"an unattached node changed the material");
            }
            Key(step,616,ImGuiKey_Z,ImGuiMod_Ctrl);
            if(step==623) Check(!viewer.IsDirty() && viewer.GraphSource().empty(),"graph undo lost its baseline");
            Key(step,625,ImGuiKey_Y,ImGuiMod_Ctrl);
            if(step==632)
            {
                Check(viewer.IsDirty(),"graph redo failed");
                auto graph=viewer.ReadGraph();
                const auto mult=graph.Add(GraphOp::Multiply,322,55);
                const auto scalar=graph.Add(GraphOp::Scalar,33,-90);
                graph.Find(scalar)->m_Value[0]=.35f+float(cycle%32)*.01f;
                Ok(graph.Connect(graph.m_Pins[0],mult,0));
                Ok(graph.Connect(scalar,mult,1));
                Ok(graph.Connect(mult,0,0));
                Check(!graph.Connect(mult,mult,0),"cycle accepted");
                Ok(viewer.PreviewGraph(graph));
                evaluated=viewer.Appearance();
                Check(evaluated!=surface,"graph preview has no effect");
                sourceGraph=viewer.GraphSource();
                Timed("save-material",[&]{return viewer.SaveMaterial();});
                viewer.Request(bronze);
            }
            if(step==640)
            {
                Check(viewer.GraphSource()==sourceGraph && viewer.Appearance()==evaluated && viewer.m_ShowGraph,
                    "graph reload changed material");
                ++graphSaves;
            }
            Key(step,641,ImGuiKey_L);
            if(step==646)
            {
                Check(viewer.InLevel() && viewer.UserCount()>0,"in-level inspection did not activate");
                Check(&context.GetViewportWorld()==&context.GetWorld(),"preview rebuilt the level");
                Check(viewer.FrameUser(cycle%viewer.UserCount()),"cannot focus a material user");
                auto pending=viewer.ReadGraph();
                const auto value=pending.Add(GraphOp::Scalar,0,80);
                pending.Find(value)->m_Value[0]=.23f;
                Ok(pending.Connect(value,0,int(MaterialPin::Roughness)));
                Ok(viewer.PreviewGraph(pending));
                const auto overlay=viewer.LevelOverride();
                Check(overlay.surface && overlay.surface.Get()==viewer.Material(),"missing in-world material");
                const auto& values=context.GetViewportAssetResolver();
                (void)values.GetMutationRevision();
                Check(values.ResolveMaterial(overlay.handle)==overlay.surface,"preview did not reach renderer");
                Check(context.GetAssetManager().ResolveMaterial(overlay.handle)!=overlay.surface,"unsaved material was published");
                ++levelPreviews;
            }
            if(step==650 || step==660) io.AddKeyEvent(ImGuiKey_B,step==650);
            if(step==655)
            {
                Check(viewer.ComparingSaved() && !viewer.LevelOverride().surface,"saved comparison is not visible");
                ++comparisons;
            }
            if(step==664)
            {
                Check(!viewer.ComparingSaved() && viewer.LevelOverride().surface,"comparison lost the preview");
                viewer.RevertMaterial();
                Check(viewer.Appearance()==evaluated && !viewer.LevelOverride().surface,"level preview did not revert");
            }
            if(step==644) io.AddMousePosEvent(io.DisplaySize.x*.62f,io.DisplaySize.y*.55f);
            if(step==647 || step==663) io.AddMouseWheelEvent(0,step==647?1.f:-1.f);
            if(step==649 || step==659) io.AddMouseButtonEvent(2,step==649);
            if(step>=650 && step<657) io.AddMousePosEvent(io.DisplaySize.x*.62f+(step-649)*6.f,io.DisplaySize.y*.55f);
            Key(step,666,ImGuiKey_Home);
            if(step==672)
            {
                Ok(viewer.FlattenGraph());
                Ok(viewer.PreviewMaterial(surface));
                Timed("save-material",[&]{return viewer.SaveMaterial();});
                viewer.RequestClose();
                io.AddMousePosEvent(0,0);
            }
            if(step==681)
            {
                Stable();
                Ok(context.SelectActors(std::array{std::string("Cargo 1"),std::string("Cargo 2")}));
            }
            if(step==684 || step==876) io.AddKeyEvent(ImGuiMod_Shift,true);
            Key(step,684,ImGuiKey_T,ImGuiMod_Ctrl);
            Key(step,876,ImGuiKey_T,ImGuiMod_Ctrl);
            if(step==687 || step==879) io.AddKeyEvent(ImGuiMod_Shift,false);
            if(step==694)
            {
                Check(timeline.CanEdit() && Visible("Sequence##Timeline"),"sequence did not open");
                timeline.Seek(0,false);
                Timed("key-actors",[&]{return timeline.KeyActors(context);});
                Timed("key-camera",[&]{return timeline.KeyCamera(context);});
                auto clip=timeline.Data();
                Check(clip.m_Tracks.size()==3,"sequence bindings were lost");
                for(auto& track:clip.m_Tracks)
                {
                    auto key=track.m_Keys.front();
                    key.m_Frame=90;
                    key.m_Pose.SetLocation(key.m_Pose.GetLocation()+
                        Ant::Math::Vector3(.08*(cycle%7+1),0,track.IsCamera()?.4:1.4));
                    track.SetKey(key);
                }
                clip.m_LastFrame=90;
                Timed("sequence-commit",[&]{return timeline.Commit(std::move(clip));});
                timeline.Seek(45);
                Timed("marker",[&]{return timeline.AddMarker("Center "+std::to_string(cycle));});
                const auto serialized=timeline.Data().Serialize();
                Timed("sequence-undo",[&]{return timeline.History(false);});
                Check(timeline.Data().Serialize()!=serialized,"marker undo failed");
                Timed("sequence-redo",[&]{return timeline.History(true);});
                Timed("sequence-reload",[&]{return timeline.Reload(context);});
                Check(timeline.Data().Serialize()==serialized,"sequence changed on disk");
                timeline.Seek(0);
                timeline.m_Loop=true;
                timeline.TogglePlay();
            }
            if(step==703 || step==803)
            {
                Check(timeline.Viewing() && timeline.Running() && timeline.HasCamera(),"sequence playback failed");
                Check(timeline.Frame()>0 && timeline.Frame()<=90,"sequence time advanced outside its range");
                Stable();
            }
            if(step==830)
            {
                timeline.Seek(45);
                Check(!timeline.Running() && timeline.Viewing(),"scrub didn't pause playback");
                const auto& tracks=timeline.Data().m_Tracks;
                const auto actor=std::ranges::find_if(tracks,[](const auto& row){return !row.IsCamera();});
                Timed("sequence-apply",[&]{return timeline.ApplyPose(context,int(actor-tracks.begin()));});
                Check(document.IsDirty(),"pose application didn't edit the actor");
                Timed("undo",[&]{return document.Undo();});
                Stable();
            }
            if(step==850) {timeline.StopPreview();Stable();}
            if(step==885)
            {
                Check(!timeline.IsOpen() && !Visible("Sequence##Timeline"),"sequence did not close");
                Stable();
                ++sequenceEdits;
            }
        }

        ImVec2 draftingCentre{},draftingSize{};
        std::uint64_t layoutEdits=0;
        std::optional<Ant::Math::Transform> beforeMove;
        void Draft(unsigned step)
        {
            auto& io=ImGui::GetIO();
            if(step==901)
            {
                Stable();
                Ok(context.SelectActors(std::array{std::string("Cargo 1")}));
                beforeMove=context.GetWorld().ResolveActor(context.GetSelection().GetSelectedActor())->GetActorTransform();
            }
            Key(step,903,ImGuiKey_V,ImGuiMod_Shift);
            if(step==913)
            {
                Check(viewport.m_bValid && viewport.m_Width<width*.62f && viewport.m_Height<height*.67f,
                    "four-view layout did not split the perspective pane");
                ImGuiWindow* firstPane=nullptr;
                int total=0;
                for(auto* win:ImGui::GetCurrentContext()->Windows)
                    if(win->Active && std::string_view(win->Name).find("##orthographic")!=std::string_view::npos)
                    {
                        ++total;
                        if(!firstPane || win->Pos.y+win->Pos.x<firstPane->Pos.y+firstPane->Pos.x)
                            firstPane=win;
                    }
                Check(total==3 && firstPane,"missing orthographic views");
                draftingSize=firstPane->Size;
                draftingCentre={firstPane->Pos.x+draftingSize.x*.5f,firstPane->Pos.y+draftingSize.y*.5f};
                io.AddMousePosEvent(draftingCentre.x,draftingCentre.y);
            }
            Key(step,918,ImGuiKey_F);
            const auto current=[&]{
                return context.GetWorld().ResolveActor(context.GetSelection().GetSelectedActor())->GetActorTransform();
            };
            for(auto start:{928u,974u})
            {
                if(step==start) io.AddMousePosEvent(draftingCentre.x,draftingCentre.y);
                if(step==start+4) io.AddMouseButtonEvent(0,true);
                if(step>=start+6 && step<start+20)
                    io.AddMousePosEvent(draftingCentre.x+2.f*(step-start-5),draftingCentre.y-1.f*(step-start-5));
                if(step==start+16)
                {
                    Check(document.IsTransactionActive() && context.GetTransformPreview().size()==1,
                        "plane handle did not begin a single transform preview");
                    Check(current().HasSameMatrix(*beforeMove),"plane preview leaked into the level");
                }
                if(start==928) Key(step,start+20,ImGuiKey_Escape);
                if(step==start+26) io.AddMouseButtonEvent(0,false);
                if(step==start+32)
                {
                    Check(!document.IsTransactionActive() && context.GetTransformPreview().empty(),"unfinished plane gesture");
                    if(start==928)
                    {
                        Stable();
                        Check(current().HasSameMatrix(*beforeMove),"Escape failed to discard plane gesture");
                    }
                    else
                    {
                        const auto delta=current().GetLocation()-beforeMove->GetLocation();
                        Check(document.IsDirty() && delta.X()>0 && delta.Y()>0 && std::abs(delta.Z())<1.e-8,
                            "dragging Top did not constrain movement to XY");
                        Timed("undo",[&]{return document.Undo();});
                        Check(current().HasSameMatrix(*beforeMove),"plane movement undo did not restore transform");
                        Stable();
                        ++layoutEdits;
                    }
                }
            }
            if(step==1020 || step==1050) io.AddMouseButtonEvent(2,step==1020);
            if(step>=1022 && step<1044)
                io.AddMousePosEvent(draftingCentre.x+(step-1022)*3.f,draftingCentre.y-7);
            if(step==1056) io.AddMouseWheelEvent(0,1);
            if(step==1063 || step==1081) io.AddMouseButtonEvent(1,step==1063);
            if(step>=1066 && step<1081)
                io.AddMousePosEvent(draftingCentre.x+66.f-(step-1066)*3.f,draftingCentre.y+4);
            if(step==1089)
            {
                Stable();
                io.AddMousePosEvent(draftingCentre.x+draftingSize.x*.5f+3.f,draftingCentre.y);
            }
            if(step==1093 || step==1115) io.AddMouseButtonEvent(0,step==1093);
            if(step>=1096 && step<1111)
                io.AddMousePosEvent(draftingCentre.x+draftingSize.x*.5f+3.f+(draftingSize.x>width*.49f?-1.f:1.f)*(step-1096),draftingCentre.y);
            if(step==1121)
            {
                Check(std::abs(viewport.m_Width+draftingSize.x+6-width)>4,"panel separator did not resize the views");
                io.AddMousePosEvent(0,0);
            }
            Key(step,1125,ImGuiKey_V,ImGuiMod_Shift);
            if(step==1138)
            {
                Check(viewport.m_bValid && viewport.m_Width==width && viewport.m_Height==height,
                    "quad view did not restore the full viewport");
                Stable();
            }
            if(step==1146) Timed("reopen",[&]{return document.Reopen();});
            if(step==1164)
            {
                Stable();
                const auto& bookmark=context.SceneView().m_Bookmarks[0];
                Check(bool(bookmark),"reopening the level lost the saved camera");
            }
        }

        // Drive actual hit rectangles in a private ImGui context. No desktop
        // input, guessed panel coordinates or hardcoded DPI assumptions.
        struct Target
        {
            ImVec2 point{};
            int frame=-1;
            void Remember()
            {
                const auto a=ImGui::GetItemRectMin(),b=ImGui::GetItemRectMax();
                point={(a.x+b.x)*.5f,(a.y+b.y)*.5f};
                frame=ImGui::GetFrameCount();
            }
            void Click(unsigned step,unsigned at,int button=0) const
            {
                auto& io=ImGui::GetIO();
                if(step==at)
                {
                    Check(frame==ImGui::GetFrameCount(),"control not drawn in previous frame");
                    io.AddMousePosEvent(point.x,point.y);
                }
                if(step==at+2 || step==at+3) io.AddMouseButtonEvent(button,step==at+2);
            }
        };
        Target pin,match,positionX,expression,cameraApply,cameraLens;
        double originalX=0;
        std::uint64_t formulaEdits=0,cameraEdits=0;

        void Observe(std::string_view panel,std::string_view item,std::string_view label)
        {
            if(panel=="Asset Browser") ObserveAsset(item,label);
            if(panel=="Sequence" && item=="Motion")
            {
                pathButton.Remember();
                pathVisible=label=="On";
            }
            if(panel=="Sequence" && item=="Canvas")
            {
                score.Remember();
                laneAt=ImGui::GetItemRectMin();
                laneSize=ImGui::GetItemRectSize();
            }
            if(panel=="Placement")
            {
                if(item=="Tool" && label=="Cube") toolCube.Remember();
                if(item=="Mode" && label=="Repeat") repeat.Remember();
            }
            if(panel=="Quick find")
            {
                hitKind=item;
                hitName=label;
                hitFrame=ImGui::GetFrameCount();
            }
            if(panel=="Lights")
            {
                if(item=="Page" && label=="Rig") lightPage.Remember();
                if(item=="Solo" && label=="Sky") skySolo.Remember();
                if(item=="Mute" && label=="Sun") sunMute.Remember();
                if(item=="Intensity" && label=="Sun") sunPower.Remember();
                if(item=="Mix" && label=="Apply") lightApply.Remember();
            }
            if(panel=="Studio")
            {
                if(item=="Surface" && label=="Beveled cube") bevel.Remember();
                if(item=="Surface" && label=="Cylinder") cylinder.Remember();
                if(item=="Surface" && label=="Use selected actor mesh") selectedShape.Remember();
                if(item=="Divider" && label=="Sidebar") divider.Remember();
                if(item=="Probe" && label=="Live") liveProbe.Remember();
                if(item=="Probe" && label=="Pinned") heldProbe.Remember();
            }
            if(panel=="Camera" && item=="Pilot" && label=="Apply") cameraApply.Remember();
            if(panel=="Camera" && item=="Lens" && label=="Normal") cameraLens.Remember();
            if(panel!="Inspector") return;
            if(item=="Position" && label=="X") positionX.Remember();
            if(item=="Expression") expression.Remember();
            if(item=="Transform" && label=="Pin") pin.Remember();
            if(item=="Transform" && label=="Match") match.Remember();
        }

        void Details(unsigned step)
        {
            auto& io=ImGui::GetIO();
            if(step==1195)
            {
                Ok(context.SelectActors(std::array{std::string("Cargo 1")}));
                originalX=ReadSelectionAxes(context).values[0];
            }
            pin.Click(step,1201);
            positionX.Click(step,1210,1);
            if(step==1218)
            {
                Check(expression.frame==ImGui::GetFrameCount(),"right-click missed transform input");
                io.AddInputCharactersUTF8("+=25cm");
            }
            if(step==1223)
            {
                const auto draft=context.GetTransformPreview();
                Check(draft.size()==1 && std::abs(draft.front().m_Transform.GetLocation().X()-originalX-.25)<1e-6,
                    "formula did not preview correct distance");
                Check(!document.IsDirty(),"temporary formula edited the level");
            }
            Key(step,1225,ImGuiKey_Escape);
            if(step==1232)
            {
                Check(context.GetTransformPreview().empty(),"cancel left a transform preview");
                Stable();
            }
            positionX.Click(step,1235,1);
            if(step==1243) io.AddInputCharactersUTF8("+= (30cm + 2*10cm)");
            Key(step,1248,ImGuiKey_Enter);
            if(step==1254)
            {
                Check(document.IsDirty() && std::abs(ReadSelectionAxes(context).values[0]-originalX-.5)<1e-6,
                    "formula not committed on Enter");
                Check(context.GetTransformPreview().empty(),"apply retained a transform preview");
            }
            match.Click(step,1257);
            if(step==1264)
            {
                Check(std::abs(ReadSelectionAxes(context).values[0]-originalX)<1e-6,"pinned pose not restored");
                Timed("undo",[&]{return document.Undo();});
                Check(std::abs(ReadSelectionAxes(context).values[0]-originalX-.5)<1e-6,"match was not one undo step");
                Timed("undo",[&]{return document.Undo();});
                Stable();
                ++formulaEdits;
            }
            pin.Click(step,1268);
            if(step==1277)
            {
                Check(match.frame!=ImGui::GetFrameCount(),"pose pin not dismissed");
                io.AddMousePosEvent(0,0);
                Timed("reopen",[&]{return document.Reopen();});
            }
        }

        void Camera(unsigned step)
        {
            auto& io=ImGui::GetIO();
            if(step==1290)
            {
                Ok(context.SelectActors(std::array{std::string("Camera")}));
                Stable();
            }
            const auto start=[&](unsigned at){
                if(step==at || step==at+3) io.AddKeyEvent(ImGuiMod_Shift,step==at);
                Key(step,at,ImGuiKey_P,ImGuiMod_Ctrl);
            };
            start(1294);
            start(1338);
            const auto drive=[&](unsigned at){
                if(step==at)
                {
                    Check(cameraApply.frame==ImGui::GetFrameCount(),"camera pilot shortcut did not open controls");
                    Check(std::abs(viewport.m_Width/viewport.m_Height-16.f/9.f)<.01,"camera gate aspect");
                    io.AddMousePosEvent(viewport.m_X+viewport.m_Width*.5f,viewport.m_Y+viewport.m_Height*.5f);
                }
                if(step==at+3 || step==at+15) io.AddMouseButtonEvent(1,step==at+3);
                if(step==at+4 || step==at+14) io.AddKeyEvent(ImGuiKey_W,step==at+4);
                if(step>at+4 && step<at+13)
                    io.AddMousePosEvent(viewport.m_X+viewport.m_Width*.5f+(step-at-4)*2.f,viewport.m_Y+viewport.m_Height*.5f);
                if(step==at+18)
                {
                    Check(!document.IsDirty() && !document.IsTransactionActive(),"flying authored a pilot preview");
                    const auto source=EditorCameraPilot::FromSelection(context);
                    const auto* live=context.GetEditorView();
                    Check(source && live && !live->m_WorldTransform.IsNearlyEqual(source.GetValue().pose),"pilot did not fly");
                }
            };
            drive(1302);
            drive(1346);
            Key(step,1322,ImGuiKey_Escape);
            if(step==1330)
            {
                Check(cameraApply.frame!=ImGui::GetFrameCount(),"cancel did not exit the camera");
                Check(std::abs(viewport.m_Width-width)<1 && std::abs(viewport.m_Height-height)<1,"wrong viewport on eject");
                Stable();
            }
            if(io.DisplaySize.y>=720) cameraLens.Click(step,1368);
            cameraApply.Click(step,1378);
            if(step==1387)
            {
                Check(document.IsDirty() && !document.IsTransactionActive(),"applying the pilot did not author one edit");
                const auto saved=EditorCameraPilot::FromSelection(context);
                Check(saved && (io.DisplaySize.y<720 || std::abs(saved.GetValue().fov-40.)<1e-7),"lens button did not set FOV");
                Timed("undo",[&]{return document.Undo();});
                Stable();
                ++cameraEdits;
                io.AddMousePosEvent(0,0);
                Timed("reopen",[&]{return document.Reopen();});
            }
        }

        Target asset,gridButton,listButton;
        std::string assetName;
        int assetFrame=-1,selectionFrame=-1,selectedItems=0;
        float tileWidth=0,previousWidth=0;
        std::uint64_t libraryCycles=0;

        void ObserveAsset(std::string_view item,std::string_view label)
        {
            const auto frame=ImGui::GetFrameCount();
            if(item=="View" && label=="Grid") gridButton.Remember();
            if(item=="View" && label=="List") listButton.Remember();
            if(item=="Selection")
            {
                if(frame!=selectionFrame) {selectionFrame=frame;selectedItems=0;}
                ++selectedItems;
            }
            if(item=="Primary")
            {
                assetName=label;
                assetFrame=frame;
                tileWidth=ImGui::GetItemRectSize().x;
                asset.Remember();
            }
        }

        void Library(unsigned step)
        {
            auto& io=ImGui::GetIO();
            const auto primary=[&](const char* name){
                if(assetFrame!=ImGui::GetFrameCount() || assetName!=name)
                    throw std::runtime_error("expected focused asset "+std::string(name)+", observed "+
                        assetName+" "+std::to_string(assetFrame)+" / "+std::to_string(ImGui::GetFrameCount()));
            };
            if(step==1425) Ok(context.SelectActors(std::array{std::string("Camera")}));
            Key(step,1430,ImGuiKey_Space,ImGuiMod_Ctrl);
            Key(step,1439,ImGuiKey_A,ImGuiMod_Ctrl);
            if(step==1444) io.AddInputCharactersUTF8("type:mesh");
            Key(step,1447,ImGuiKey_DownArrow);
            if(step==1453)
            {
                Check(!io.WantTextInput,"Down did not transfer focus to the browser");
                primary("Bank");
                previousWidth=tileWidth;
                io.AddMousePosEvent(asset.point.x,asset.point.y);
            }
            Key(step,1455,ImGuiKey_RightArrow);
            if(step==1461) primary("Bay");
            Key(step,1463,ImGuiKey_RightArrow,ImGuiMod_Shift);
            if(step==1469)
            {
                primary("Block");
                Check(selectedItems==2,"Shift+Right did not select a range");
            }
            if(step==1470 || step==1478) io.AddKeyEvent(ImGuiMod_Ctrl,step==1470);
            if(step==1473) io.AddMouseWheelEvent(0,5.f);
            if(step==1481)
            {
                primary("Block");
                Check(tileWidth>previousWidth+1,"Ctrl+wheel failed to grow thumbnails");
            }
            if(step==1483 || step==1490) io.AddKeyEvent(ImGuiMod_Ctrl,step==1483);
            if(step==1486) io.AddMouseWheelEvent(0,-5.f);
            Key(step,1493,ImGuiKey_End);
            Key(step,1498,ImGuiKey_Delete);
            Key(step,1503,ImGuiKey_D,ImGuiMod_Ctrl);
            Key(step,1507,ImGuiKey_H);
            if(step==1512)
            {
                Check(context.HiddenActors().empty(),"asset shortcut hid a level actor");
                Stable();
            }
            Key(step,1513,ImGuiKey_Home);
            if(step==1519) primary("Bank");
            listButton.Click(step,1521);
            if(step==1528)
            {
                primary("Bank");
                Check(tileWidth>previousWidth*2,"list view did not expand rows");
            }
            gridButton.Click(step,1531);
            if(step==1539)
            {
                primary("Bank");
                Check(std::abs(tileWidth-previousWidth)<2,"grid zoom drifted");
            }
            Key(step,1542,ImGuiKey_Escape);
            if(step==1552)
            {
                Check(!Visible("Content Drawer##floating"),"library remained open");
                io.AddMousePosEvent(0,0);
                Stable();
                ++libraryCycles;
            }
        }

        Target bevel,cylinder,selectedShape,divider,liveProbe,heldProbe;
        float studioWidth=0,lightBefore=0;
        std::uint64_t surfaceCycles=0;

        void Surface(unsigned step)
        {
            auto& io=ImGui::GetIO();
            constexpr auto material="asset://Game/Starter/Bronze.antmat";
            if(step==1564)
            {
                Stable();
                Ok(context.SelectActors(std::array{std::string("Cargo 1")}));
                viewer.Request(material);
            }
            if(step==1573)
            {
                Check(viewer.Material() && !viewer.InLevel() && !viewer.m_ShowGraph,"expected studio surface");
                Check(viewport.m_bValid && !viewer.IsDirty(),"invalid material viewport");
                Ok(viewer.SetLightPreset(StudioLight::Cool));
                studioWidth=viewport.m_Width;
            }
            bevel.Click(step,1575);
            if(step==1582) Check(viewer.Shape()==MaterialShape::Box,"could not switch to beveled box");
            cylinder.Click(step,1585);
            if(step==1592) Check(viewer.Shape()==MaterialShape::Cylinder,"could not switch to cylinder");
            selectedShape.Click(step,1595);
            if(step==1602)
            {
                Check(viewer.Shape()==MaterialShape::Selected && !viewer.IsDirty(),"preview mesh assignment failed");
                Check(divider.frame==ImGui::GetFrameCount(),"missing sidebar divider");
                io.AddMousePosEvent(divider.point.x,divider.point.y);
            }
            if(step==1605 || step==1613) io.AddMouseButtonEvent(0,step==1605);
            if(step==1609) io.AddMousePosEvent(divider.point.x-32,divider.point.y);
            if(step==1612) Check(viewport.m_Width==studioWidth,"render target resized during a drag");
            if(step==1618)
            {
                Check(viewport.m_Width<studioWidth-26,"sidebar did not resize on release");
                io.AddMousePosEvent(divider.point.x,divider.point.y);
            }
            // Reset the splitter for the next layout size.
            divider.Click(step,1620);
            divider.Click(step,1624);
            if(step==1633)
            {
                Check(std::abs(viewport.m_Width-studioWidth)<1.f,"splitter reset lost its original size");
                lightBefore=viewer.m_LightAngle;
                io.AddMousePosEvent(viewport.m_X+viewport.m_Width*.43f,viewport.m_Y+viewport.m_Height*.52f);
            }
            if(step==1635 || step==1648) io.AddKeyEvent(ImGuiMod_Ctrl,step==1635);
            if(step==1637 || step==1646) io.AddMouseButtonEvent(0,step==1637);
            if(step>=1639 && step<1645)
                io.AddMousePosEvent(viewport.m_X+viewport.m_Width*.43f+4.f*(step-1638),viewport.m_Y+viewport.m_Height*.52f);
            if(step==1651)
            {
                Check(viewer.m_LightAngle!=lightBefore && !viewer.IsDirty(),"light manipulation authored a material edit");
                lightBefore=viewer.m_LightAngle;
                viewer.Request("asset://Game/Starter/Summit.anttex");
            }
            Key(step,1657,ImGuiKey_1);
            if(step==1665)
            {
                Check(viewer.Texture() && !viewport.m_bValid,"missing texture inspector");
                Check(liveProbe.frame==ImGui::GetFrameCount(),"no live texel readout");
                io.AddMousePosEvent(viewport.m_X+viewport.m_Width*.45f,viewport.m_Y+viewport.m_Height*.55f);
            }
            if(step==1668 || step==1673) io.AddKeyEvent(ImGuiMod_Ctrl,step==1668);
            if(step==1670 || step==1671) io.AddMouseButtonEvent(0,step==1670);
            Key(step,1675,ImGuiKey_G);
            if(step==1681) io.AddMouseWheelEvent(0,2);
            if(step==1686)
            {
                Check(heldProbe.frame==ImGui::GetFrameCount(),"pixel not pinned through zoom");
                viewer.Request(material);
            }
            if(step==1695)
            {
                Check(viewer.Material() && viewer.Shape()==MaterialShape::Selected &&
                    viewer.LightPreset()==StudioLight::Cool && viewer.m_LightAngle==lightBefore,
                    "studio state lost while switching tabs");
                Check(!viewer.IsDirty(),"studio controls changed the material");
                viewer.RequestClose();
                io.AddMousePosEvent(0,0);
            }
            if(step==1708)
            {
                Stable();
                ++surfaceCycles;
            }
        }


        Target lightPage,skySolo,sunMute,sunPower,lightApply;
        std::uint64_t lightCycles=0;
        Ant::Render::RenderPrimitiveKey sunKey,skyKey;
        float sunStart=0,skyStart=0,adjusted=0;
        void Lighting(unsigned step)
        {
            auto& io=ImGui::GetIO();
            if(step==1743)
            {
                Stable();
                Ok(context.SelectActors(std::array{std::string("Sun")}));
                const auto find=[&](const char* name){
                    Ant::Render::RenderPrimitiveKey key;
                    context.GetWorld().ForEachActor([&](const Ant::Scene::Actor& actor){
                        if(actor.GetDebugLabel()==name)
                            key={actor.GetHandle(),actor.GetRootComponent()->GetHandle()};
                    });
                    return key;
                };
                sunKey=find("Sun");
                skyKey=find("Sky");
            }
            if(step==1745 || step==1855) io.AddKeyEvent(ImGuiMod_Shift,true);
            Key(step,1745,ImGuiKey_L,ImGuiMod_Ctrl);
            Key(step,1855,ImGuiKey_L,ImGuiMod_Ctrl);
            if(step==1748 || step==1858) io.AddKeyEvent(ImGuiMod_Shift,false);
            lightPage.Click(step,1753);
            const auto values=[&]{
                auto snapshot=registry.LightPreview();
                Check(snapshot && snapshot->Find(sunKey) && snapshot->Find(skyKey),"scene lights not linked to the mixer");
                return std::pair(snapshot->Find(sunKey)->m_Intensity,snapshot->Find(skyKey)->m_Intensity);
            };
            if(step==1760)
            {
                std::tie(sunStart,skyStart)=values();
                Check(sunStart>0 && skyStart>0,"missing project lights");
            }
            sunMute.Click(step,1762);
            if(step==1769) Check(values()==std::pair(0.f,skyStart),"sun did not mute");
            skySolo.Click(step,1771);
            sunMute.Click(step,1778);
            if(step==1785) Check(values()==std::pair(0.f,skyStart),"solo did not override mute");
            skySolo.Click(step,1787);
            if(step==1794)
            {
                Check(values()==std::pair(sunStart,skyStart),"mix did not restore after solo");
                Stable();
                Check(sunPower.frame==ImGui::GetFrameCount(),"missing intensity field");
                io.AddMousePosEvent(sunPower.point.x,sunPower.point.y);
            }
            if(step==1797 || step==1808) io.AddMouseButtonEvent(0,step==1797);
            if(step>=1799 && step<=1806) io.AddMousePosEvent(sunPower.point.x+3.f*(step-1798),sunPower.point.y);
            if(step==1813)
            {
                adjusted=values().first;
                Check(adjusted>sunStart,"light scrub failed");
                Stable();
            }
            lightApply.Click(step,1816);
            if(step==1825)
            {
                Check(document.IsDirty() && Canonical(document)!=baseline,"light preview not applied");
                const auto history=document.History();
                Check(!history.empty() && history.back().m_bCurrent,"light mix missing from history");
            }
            Key(step,1830,ImGuiKey_Z,ImGuiMod_Ctrl);
            if(step==1840)
            {
                Stable();
                Check(context.GetLightingPreview().m_Preset==context.GetLightingPreview().m_StartupPreset,
                    "mixer changed the lighting preset");
                io.AddMousePosEvent(0,0);
            }
            if(step==1871)
            {
                Check(!registry.LightPreview(),"mixer leaked outside the lighting panel");
                Stable();
                ++lightCycles;
            }
        }

        unsigned findCycles=0;
        std::string hitKind,hitName;
        int hitFrame=-1;
        void Find(unsigned step)
        {
            auto& io=ImGui::GetIO();
            const char* desired=cycle%2?"Cargo 1":"Cargo 2";
            const char* prior=cycle%2?"Cargo 2":"Cargo 1";
            auto expect=[&](std::string_view mode,std::string_view label){
                Check(hitFrame==ImGui::GetFrameCount() && hitKind==mode && hitName==label,
                    ("Quick find expected "+std::string(label)+" got "+hitKind+" "+hitName).c_str());
            };
            if(step==1921) Stable();
            Key(step,1923,ImGuiKey_K,ImGuiMod_Ctrl);
            if(step==1931) io.AddInputCharactersUTF8("mesh:Cargo folder:Obstacles");
            if(step==1937) expect("Actors",prior);
            Key(step,1939,ImGuiKey_DownArrow);
            if(step==1945) expect("Actors",desired);
            Key(step,1947,ImGuiKey_Enter,ImGuiMod_Ctrl);
            if(step==1955)
            {
                Stable();
                const auto* actor=context.GetWorld().ResolveActor(context.GetSelection().GetSelectedActor());
                Check(actor && actor->GetDebugLabel()==desired,"Ctrl+Enter did not select the requested actor");
            }
            Key(step,1958,ImGuiKey_K,ImGuiMod_Ctrl);
            if(step==1965) expect("Actors",desired);
            if(step==1967) io.AddInputCharactersUTF8("type:material name:Bronze");
            if(step==1971) expect("Assets","Bronze");
            Key(step,1974,ImGuiKey_Tab,ImGuiMod_Shift);
            if(step==1981) expect("Assets","Bronze");
            Key(step,1983,ImGuiKey_Enter,ImGuiMod_Ctrl);
            if(step==1992) Check(Visible("Content Drawer##floating"),"asset location command failed");
            Key(step,1994,ImGuiKey_Escape);
            Key(step,2005,ImGuiKey_P,ImGuiMod_Ctrl);
            if(step==2012) expect("Assets","Bronze");
            Key(step,2014,ImGuiKey_PageDown);
            if(step==2020) Check(hitKind=="Assets" && hitName!="Bronze","Page Down did not navigate assets");
            Key(step,2022,ImGuiKey_Home,ImGuiMod_Ctrl);
            if(step==2029) expect("Assets","Bronze");
            Key(step,2032,ImGuiKey_Enter);
            if(step==2042)
            {
                Check(viewer.Material() && viewer.Entry().m_AssetPathText=="asset://Game/Starter/Bronze.antmat",
                    "search did not open material");
                viewer.RequestClose();
            }
            if(step==2050) Stable();
            Key(step,2052,ImGuiKey_K,ImGuiMod_Ctrl);
            if(step==2059) io.AddInputCharactersUTF8("Scene lights Mix");
            if(step==2066) expect("Commands","Mix scene lights");
            Key(step,2068,ImGuiKey_Enter);
            if(step==2076) Check(bool(registry.LightPreview()),"palette command did not open the light mixer");
            if(step==2078) io.AddKeyEvent(ImGuiMod_Shift,true);
            Key(step,2078,ImGuiKey_L,ImGuiMod_Ctrl);
            if(step==2081) io.AddKeyEvent(ImGuiMod_Shift,false);
            if(step==2092)
            {
                Stable();
                Check(!registry.LightPreview(),"lighting panel remained open after search");
                ++findCycles;
            }
        }

        Target toolCube,repeat;
        unsigned stampCycles=0;
        Ant::Scene::SceneObjectId stamped;
        void Stamp(unsigned step)
        {
            auto& io=ImGui::GetIO();
            if(step==2101 || step==2260) Stable();
            Key(step,2103,ImGuiKey_K,ImGuiMod_Ctrl);
            Key(step,2262,ImGuiKey_K,ImGuiMod_Ctrl);
            if(step==2110 || step==2269) io.AddInputCharactersUTF8("Toggle Place Actors");
            Key(step,2114,ImGuiKey_Enter);
            Key(step,2273,ImGuiKey_Enter);
            if(step==2122)
            {
                Check(repeat.frame==ImGui::GetFrameCount() && toolCube.frame==ImGui::GetFrameCount(),
                    "placement shelf has no cube");
                Stable();
                io.AddKeyEvent(ImGuiMod_Shift,true);
            }
            toolCube.Click(step,2124);
            if(step==2129) io.AddKeyEvent(ImGuiMod_Shift,false);
            if(step==2133 || step==2172)
                io.AddMousePosEvent(viewport.m_X+viewport.m_Width*(step==2133?.43f:.69f),viewport.m_Y+viewport.m_Height*.64f);
            Key(step,2137,ImGuiKey_R);
            Key(step,2143,ImGuiKey_RightBracket);
            if(step==2150) Stable();
            if(step==2152 || step==2177) io.AddMouseButtonEvent(0,true);
            if(step==2154 || step==2179) io.AddMouseButtonEvent(0,false);
            if(step==2164 || step==2185)
            {
                const auto* actor=context.GetWorld().ResolveActor(context.GetSelection().GetSelectedActor());
                Check(document.IsDirty() && actor &&
                    context.GetWorld().GetActorCount()==actorCount+(step==2164?1:2),"wrong repeated placement count");
                const auto t=actor->GetActorTransform();
                Check(t.GetScale().Equals({1.25,1.25,1.25},.0001) && std::abs(t.GetRotation().ToRotator().Yaw()-15)<.001,
                    "placement did not preserve preview rotation and scale");
                Check(stamped!=actor->GetSceneObjectId(),"second stamp reused the first ID");
                stamped=actor->GetSceneObjectId();
            }
            Key(step,2190,ImGuiKey_Escape);
            Key(step,2197,ImGuiKey_Z,ImGuiMod_Ctrl);
            if(step==2206) Check(context.GetWorld().GetActorCount()==actorCount+1,"one undo removed both stamps");
            Key(step,2210,ImGuiKey_Z,ImGuiMod_Ctrl);
            if(step==2220)
            {
                Stable();
                io.AddMousePosEvent(0,0);
            }
            repeat.Click(step,2223);
            toolCube.Click(step,2231);
            if(step==2239)
                io.AddMousePosEvent(viewport.m_X+viewport.m_Width*.56f,viewport.m_Y+viewport.m_Height*.54f);
            Key(step,2243,ImGuiKey_Escape);
            if(step==2288)
            {
                Check(repeat.frame!=ImGui::GetFrameCount(),"placement shelf still open");
                io.AddMousePosEvent(0,0);
                Stable();
                ++stampCycles;
            }
        }

        Target score,pathButton;
        bool pathVisible=false;
        Ant::Math::Vector3 beforeRoute;
        ImVec2 laneAt{},laneSize{};
        std::string shotBefore;
        std::size_t keyVersion=0;
        unsigned keyCycles=0;
        void Retime(unsigned step)
        {
            auto& io=ImGui::GetIO();
            auto& session=context.Timeline();
            const auto& clip=session.Data();
            if(step==2313 || step==2506) io.AddKeyEvent(ImGuiMod_Shift,true);
            Key(step,2313,ImGuiKey_T,ImGuiMod_Ctrl);
            Key(step,2506,ImGuiKey_T,ImGuiMod_Ctrl);
            if(step==2316 || step==2509) io.AddKeyEvent(ImGuiMod_Shift,false);
            const auto move=[&](int frame,int row,float offset=0){
                Check(score.frame==ImGui::GetFrameCount(),"timeline is missing");
                const float side=std::floor(std::clamp(laneSize.x*.19f,188.f,294.f));
                const float x=laneAt.x+side+18+(laneSize.x-side-40)*frame/90.f;
                const float lower=laneAt.y+(laneSize.y<142?27.f:38.f);
                const float y=row<0?laneAt.y+9:lower+(laneSize.y<142?25.f:34.f)*(row+.5f);
                io.AddMousePosEvent(x+offset,y+(row==0?-5.f:row==2?5.f:0.f));
            };
            if(step==2323)
            {
                Check(session.CanEdit() && clip.m_LastFrame==90 && clip.m_Tracks.size()==3,"missing timeline fixture");
                for(const auto& track:clip.m_Tracks)
                    Check(track.m_Keys.size()==2 && track.m_Keys.front().m_Frame==0,"unexpected original key count");
                shotBefore=clip.Serialize();
                keyVersion=session.Revision();
                move(13,0);
            }
            if(step==2325 || step==2338) io.AddKeyEvent(ImGuiMod_Ctrl,step==2325);
            if(step==2327 || step==2336) io.AddMouseButtonEvent(0,step==2327);
            if(step==2331) move(0,2,-7);
            Key(step,2343,ImGuiKey_RightArrow,ImGuiMod_Shift);
            if(step==2350)
            {
                Check(session.Revision()==keyVersion+1,"group nudge must be committed exactly once");
                for(const auto& track:clip.m_Tracks) Check(track.m_Keys.front().m_Frame==1,"cross-track marquee missed a key");
                Stable();
            }
            Key(step,2354,ImGuiKey_C,ImGuiMod_Ctrl);
            if(step==2361) move(18,-1);
            if(step==2363 || step==2365) io.AddMouseButtonEvent(0,step==2363);
            Key(step,2371,ImGuiKey_V,ImGuiMod_Ctrl);
            if(step==2380)
            {
                Check(session.Revision()==keyVersion+2,"paste did not make one history entry");
                for(const auto& track:clip.m_Tracks)
                    Check(track.m_Keys.size()==3 && track.m_Keys[1].m_Frame==18,"paste did not preserve track bindings");
                move(18,1);
            }
            if(step==2384 || step==2397) io.AddKeyEvent(ImGuiMod_Shift,step==2384);
            if(step==2386 || step==2395) io.AddMouseButtonEvent(0,step==2386);
            if(step==2391) move(37,1);
            if(step==2402)
            {
                Check(session.Revision()==keyVersion+3,"group drag copy did not commit once");
                for(const auto& track:clip.m_Tracks)
                    Check(track.m_Keys.size()==4 && track.m_Keys[2].m_Frame==37,"copy moved a source key");
            }
            Key(step,2406,ImGuiKey_A,ImGuiMod_Ctrl);
            Key(step,2411,ImGuiKey_Delete);
            if(step==2418)
            {
                Check(!clip.HasKeys(),"Delete did not remove the key selection");
                Stable();
            }
            for(unsigned i=0;i<4;++i) Key(step,2421+10*i,ImGuiKey_Z,ImGuiMod_Ctrl);
            if(step==2464)
            {
                Check(clip.Serialize()==shotBefore,"group undo did not restore the original sequence");
                Ok(session.Reload(context));
                Check(clip.Serialize()==shotBefore,"timeline edits diverged from the file");
                Check(context.GetWorld().GetActorCount()==actorCount,"timeline keys changed the level");
                io.AddMousePosEvent(0,0);
            }
            if(step==2468)
            {
                Check(!pathVisible && context.GetEditorView(),"active path on opening a plain sequence");
                beforeRoute=context.GetEditorView()->m_WorldTransform.GetLocation();
            }
            pathButton.Click(step,2470);
            if(step==2485)
            {
                Check(pathVisible && !session.Viewing() && context.GetEditorView(),"motion path failed to enter edit view");
                Check(!context.GetEditorView()->m_WorldTransform.GetLocation().Equals(beforeRoute,1.e-5),"camera did not frame track");
                Check(clip.Serialize()==shotBefore,"displaying a path edited the keys");
            }
            pathButton.Click(step,2488);
            if(step==2497) Check(!pathVisible,"motion path did not close");
            if(step==2522)
            {
                Check(!session.IsOpen() && !session.Saving() && !session.Unwritten(),"timeline failed to close cleanly");
                Stable();
                ++keyCycles;
            }
        }

        void Step(unsigned step)
        {
            auto& io=ImGui::GetIO();
            const float dt=io.DeltaTime;
            const auto size=std::array{ImVec2{1280,720},ImVec2{1600,900},ImVec2{960,540},ImVec2{1920,1080}};
            if(!step)
            {
                io.DisplaySize=size[cycle%size.size()];
                Stable();
                Ok(context.SelectActors(std::array{std::string("Cargo 1"),std::string("Cargo 2")}));
                sawAnimation=false;
            }
            if(step==6)
            {
                Check(viewport.m_bValid,"missing level viewport");
                width=viewport.m_Width; height=viewport.m_Height;
            }
            Key(step,8,ImGuiKey_F11);
            // Level already spans the full height with the content dock closed.
            if(step==14) Check(viewport.m_Width>width && viewport.m_Height>=height &&
                viewport.m_Width>=io.DisplaySize.x-16,"immersive viewport failed to expand");
            Key(step,16,ImGuiKey_F11);
            if(step==22) Check(viewport.m_Width==width && viewport.m_Height==height,"lost dock split ratio");
            Key(step,24,ImGuiKey_H);
            if(step==30) Check(context.HiddenActors().size()==2,"hide selection failed");
            Key(step,31,ImGuiKey_H,ImGuiMod_Ctrl);
            if(step==36) Check(context.HiddenActors().empty(),"revealing hidden actors failed");
            Key(step,38,ImGuiKey_Space,ImGuiMod_Ctrl);
            if(step==46)
            {
                Check(Visible("Content Drawer##floating") && io.WantTextInput,"drawer search lost keyboard focus");
                io.AddKeyEvent(ImGuiMod_Ctrl,true);
            }
            if(step==47) io.AddKeyEvent(ImGuiKey_A,true);
            if(step==48) io.AddKeyEvent(ImGuiKey_A,false);
            if(step==49) io.AddKeyEvent(ImGuiMod_Ctrl,false);
            if(step==50) io.AddInputCharactersUTF8(cycle%2 ? "Kestrel" : "Cargo");
            Key(step,55,ImGuiKey_Delete);
            if(step==60) Check(context.GetWorld().GetActorCount()==actorCount,"text input deleted level actors");
            Key(step,61,ImGuiKey_Escape);
            if(step==67) Check(!Visible("Content Drawer##floating"),"drawer remained active");
            Key(step,70,ImGuiKey_G,ImGuiMod_Ctrl);
            if(step==77)
            {
                Check(Visible("Actor folder"),"missing grouping prompt");
                io.AddInputCharactersUTF8("Review/Crates");
            }
            Key(step,80,ImGuiKey_Enter);
            if(step==88)
            {
                Check(document.IsDirty(),"grouping was not committed");
                const auto folders=document.GetActorFolders();
                Check(std::ranges::count(folders,std::string("Review/Crates"),&EditorSceneDocument::FolderEntry::m_Folder)==2,
                      "grouped actor count changed");
                Timed("folder-move",[&]{return document.MoveFolder("Review","Lighting/Checks");});
                Timed("folder-color",[&]{return document.SetFolderColor("Lighting/Checks",0x76abcf);});
                const auto history=document.History();
                Check(history.size()>=4 && history.back().m_bCurrent,"history not at last step");
                Timed("folder-restore",[&]{return document.RestoreHistory(first,history[history.size()-3].m_Version);});
                Check(document.GetSelectedActorIds().size()==2,"folder edits changed selection");
            }
            Key(step,90,ImGuiKey_Z,ImGuiMod_Ctrl);
            if(step==97) Stable();
            if(step==103)
            {
                EditorInspectorModel model(context.GetTypeRegistry());
                const auto fields=model.BuildSharedSnapshot(context.GetWorld(),context.GetSelection());
                const auto* mass=fields.FindPropertyRow("Components[RigidBodyComponent].MassKg");
                Check(mass && mass->m_SelectionTargets.size()==2,"common rigid body property disappeared");
                Ok(document.SetCommonProperty(mass->m_SelectionTargets,"MassKg",Ant::Reflection::PropertyValue::FromFloat(7.f+cycle%20)));
            }
            if(step==109) Timed("undo",[&]{return document.Undo();});
            if(step==110) Check(!document.IsDirty(),"batch property edit did not undo");
            if(step==112)
            {
                Stable();
                Ok(WriteSelectionAxis(context,2,.75,true));
            }
            if(step==120) {Timed("undo",[&]{return document.Undo();}); Ok(document.Redo()); Timed("undo",[&]{return document.Undo();});}
            Key(step,122,ImGuiKey_C,ImGuiMod_Ctrl);
            if(step==130)
            {
                Stable();
                Check(document.ClipboardCount()==2,"copy lost a selected actor");
                auto start=Clock::now();
                const auto elapsed=[&]{
                    const auto now=Clock::now();
                    const auto t=std::chrono::duration<double,std::milli>(now-start).count();
                    start=now;
                    return t;
                };
                Ok(document.SwitchTab(second));
                switchMs=elapsed();
                Ok(document.PasteActors());
                pasteMs=elapsed();
                Check(context.GetWorld().GetActorCount()==actorCount+2,"cross-level paste lost a body");
                Timed("undo",[&]{return document.Undo();});
                pasteUndoMs=elapsed();
                Check(context.GetWorld().GetActorCount()==actorCount,"undo left pasted actors behind");
                Ok(document.CreateActor("Scratch"));
                createMs=elapsed();
            }
            if(step==136)
            {
                Ok(document.SwitchTab(first));
                Check(document.HasDirtyBackgroundTab(),"background changes lost");
                Ok(document.SwitchTab(second)); Timed("undo",[&]{return document.Undo();});
                Ok(document.SwitchTab(first));
                Stable();
            }
            if(step==144) viewer.Request(Meshes[0]);
            if(step==150)
            {
                Check(viewer.Active() && viewer.Mesh() && viewer.Mesh()->GetSkeleton(),"skeletal preview failed");
                Ok(viewer.Sample(0,0)); viewer.m_Animate=true;viewer.m_Turntable=true;
            }
            if(step==172)
            {
                viewer.SetKeyLight(float(cycle%360)-180.f,5.f);
                viewer.ShowFloor((cycle%2)==0);
            }
            if(step==193) sawAnimation=viewer.Time()>0;
            if(step==197) {Check(sawAnimation,"animation did not advance");viewer.Request(Meshes[1+cycle%3]);}
            if(step==222) {Check(viewer.Active() && viewer.Mesh(),"mesh switch failed");viewer.Request("asset://Game/Starter/Bronze.antmat");}
            if(step==231)
            {
                auto values=viewer.Appearance(); values.roughness=.12f;
                const auto& assets=context.GetAssetBrowserModel().GetEntries();
                const auto texture=std::ranges::find(assets,cycle%2?"asset://Game/Starter/CastColor.anttex":
                    "asset://Game/Starter/TreadColor.anttex",&EditorAssetEntry::m_AssetPathText);
                Check(texture!=assets.end(),"missing replacement texture");
                values.textures[0]=Ant::Asset::AssetReference::FromIdAndPath(texture->m_Data.m_Id,texture->m_Data.m_Path,
                                                                             Ant::Asset::AssetType::Texture);
                Ok(viewer.PreviewMaterial(values));
                Check(viewer.IsDirty(),"appearance missing");
                Check(registry.BeginClosePrompt(),"close request was not accepted");
            }
            if(step==237) Check(viewer.HasSavePrompt() && Visible("Save material changes?"),"dirty material exit was not intercepted");
            Key(step,239,ImGuiKey_Escape);
            if(step==247)
            {
                Check(registry.TakeCloseDecision()==std::optional(false),"canceling the editor close request failed");
                Check(viewer.IsDirty() && viewer.Active(),"cancel discarded the material");
                viewer.RevertMaterial();
                viewer.Request("asset://Game/Starter/TreadColor.anttex");
            }
            if(step==259) Check(viewer.Active() && viewer.Texture(),"texture preview failed");
            Key(step,267,ImGuiKey_Escape);
            if(step==272 || step==280) io.AddKeyEvent(ImGuiMod_Shift,true);
            Key(step,272,ImGuiKey_L,ImGuiMod_Ctrl);
            Key(step,280,ImGuiKey_L,ImGuiMod_Ctrl);
            if(step==275 || step==283) io.AddKeyEvent(ImGuiMod_Shift,false);
            if(step==276) Check(context.GetLightingPreview().SelectPreset("Dusk"),"Dusk is unavailable");
            if(step==279)
            {
                context.GetLightingPreview().Restore();
                Stable();
                Check(viewport.m_Width==width && viewport.m_Height==height,"asset editor changed the level layout");
            }
            if(step==285)
            {
                const auto crate=MakePlacement(context,"Physics Cube");
                Check(bool(crate),"physics cube placement unavailable");
                Timed("place",[&]{return crate.GetValue().Commit(context,crate.GetValue().Pose({1,1,4},{0,0,1},.25,false,0));});
            }
            Key(step,292,ImGuiKey_S,ImGuiMod_Alt);
            if(step==311)
            {
                Check(context.IsSimulating(),"Alt+S did not start simulation");
                ++simulations;
            }
            Key(step,324,ImGuiKey_F5);
            if(step==330) Check(context.IsPlayPaused(),"simulation did not pause");
            Key(step,333,ImGuiKey_F10);
            Key(step,337,ImGuiKey_K);
            if(step==342) Check(Visible("Keep simulation changes"),"physics review missing");
            Key(step,343,ImGuiKey_Escape);
            if(step==348) Check(context.IsSimulating() && context.IsPlayPaused() &&
                !Visible("Keep simulation changes"),"canceling a physics review discarded or resumed simulation");
            Key(step,349,ImGuiKey_Escape);
            if(step==361)
            {
                Check(!context.IsPlaying(),"failed to leave simulation");
                Timed("undo",[&]{return document.Undo();});
                Stable();
                Ok(context.SelectActors(std::array{std::string("Player")}));
            }
            Key(step,365,ImGuiKey_F);
            if(cycle%8==0)
            {
                Key(step,369,ImGuiKey_1,ImGuiMod_Ctrl);
                if(step==376)
                    Check(context.SceneView().m_Bookmarks[0].has_value() &&
                          !context.SceneView().m_ViewFingerprint.empty(),"missing persistent view bookmark");
            }
            Key(step,378,ImGuiKey_B,ImGuiMod_Ctrl);
            if(step==386) Check(Visible("Content Drawer##floating"),"could not locate active mesh");
            Key(step,393,ImGuiKey_Escape);
            if(step==404) Timed("reopen",[&]{return document.Reopen();});
            if(step==414) Stable();
            Key(step,420,ImGuiKey_O,ImGuiMod_Ctrl);
            if(step==427) Check(Visible("Scene document"),"open-level picker did not appear");
            Key(step,432,ImGuiKey_Escape);
            Key(step,447,ImGuiKey_N,ImGuiMod_Ctrl);
            if(step==455) Check(Visible("New Level"),"new-level picker did not appear");
            Key(step,460,ImGuiKey_Escape);
            if(step==475)
            {
                Stable();
                Ok(context.SelectActors(std::array{std::string("Player")}));
            }
            if(step>=480 && step<558)
            {
                io.AddMousePosEvent(viewport.m_X+viewport.m_Width*.48f+std::sin(step*.11f)*35,
                                    viewport.m_Y+viewport.m_Height*.52f+std::cos(step*.15f)*6);
                if(step==484) io.AddKeyEvent(ImGuiMod_Alt,true);
                if(step==488) io.AddMouseButtonEvent(0,true);
                if(step==544) io.AddMouseButtonEvent(0,false);
                if(step==549) io.AddKeyEvent(ImGuiMod_Alt,false);
            }
            Key(step,552,ImGuiKey_1);
            if(step==560)
            {
                const auto& view=context.SceneView();
                Check(view.m_LastView && view.m_Bookmarks[0] &&
                      view.m_LastView->m_Pose.IsNearlyEqual(view.m_Bookmarks[0]->m_Pose),"bookmark did not restore");
            }
            if(step==561) io.AddMousePosEvent(io.DisplaySize.x-60,14);
            if(step==562 || step==563) io.AddMouseButtonEvent(0,step==562);
            if(step==565) Check(Visible("Project Settings"),"project settings did not open");
            Key(step,565,ImGuiKey_Escape);
            if(step==569) io.AddMousePosEvent(0,0);
            Key(step,570,ImGuiKey_K,ImGuiMod_Ctrl);
            if(step==577) Check(ImGui::GetCurrentContext()->OpenPopupStack.Size>0,"missing command search");
            Key(step,580,ImGuiKey_Escape);
            Key(step,585,ImGuiKey_P,ImGuiMod_Ctrl);
            if(step==591) Check(ImGui::GetCurrentContext()->OpenPopupStack.Size>0,"missing asset search");
            Key(step,593,ImGuiKey_Escape);

            if(step>=600 && step<900) Studio(step);
            if(step>=900 && step<1195) Draft(step);
            if(step>=1195 && step<1290) Details(step);
            if(step>=1290 && step<1425) Camera(step);
            if(step>=1425 && step<1560) Library(step);
            if(step>=1560 && step<1740) Surface(step);
            if(step>=1740 && step<1920) Lighting(step);
            if(step>=1920 && step<2100) Find(step);
            if(step>=2100 && step<2310) Stamp(step);
            if(step>=2310) Retime(step);
            Ok(viewer.Advance(dt));
            context.Timeline().Synchronize(context);
            context.Timeline().Advance(dt);
            Ok(context.TickPlay(dt));
            const auto uiStart=Clock::now();
            ImGui::NewFrame();
            viewport={};
            ui.DrawPanels({.m_FrameIndex=frames+1,.m_AdapterName="Offscreen ImGui CPU exercise",.m_RenderViewport=&viewport});
            ImGui::Render();
            if(ImGui::GetCurrentContext()->ErrorCountCurrentFrame)
                throw std::runtime_error("ImGui recovered from an error at step "+std::to_string(step)+
                    "   "+ImGui::GetCurrentContext()->DebugLogBuf.c_str());
            const auto uiTime=std::chrono::duration<double,std::milli>(Clock::now()-uiStart).count();
            const bool sequenceAction=step==2344 || step==2372 || step==2395 || step==2412 ||
                step==2422 || step==2432 || step==2442 || step==2452;
            if(uiTime>8. || sequenceAction || step==1382 || step==1249 || step==1445 || step==904 || step==1001 ||
                step==1006 || step==1485 || step==1498)
                actions.push_back({step,"panels",uiTime});
            Check(ImGui::GetDrawData() && ImGui::GetDrawData()->TotalVtxCount>0,"empty ImGui frame");
            uiVertices+=ImGui::GetDrawData()->TotalVtxCount;
            ++frames;
            if(viewport.m_bValid) ++viewportFrames;
            if(viewer.Active()) ++assetFrames;
            if(viewer.Active() && viewer.m_ShowGraph) ++graphFrames;
            if(context.Timeline().Viewing()) ++sequenceFrames;
            peakHistory=std::max(peakHistory,document.GetHistoryBytes());
            maxLoaded=std::max(maxLoaded,context.GetAssetManager().GetLoadedCount());
            if(step==FramesPerCycle-1)
            {
                Stable();
                Check(ImGui::GetCurrentContext()->OpenPopupStack.Size==0,"popup left behind");
                const auto loaded=context.GetAssetManager().GetLoadedCount();
                if(cycle==0)
                {
                    expectedAssets=loaded;
                    retained=AssetReferences();
                }
                Check(loaded==expectedAssets,"asset count changed after a full workflow");
                Check(retained==AssetReferences(),"retained asset identities or reference counts drifted");
            }
        }
    };

    void Sample(std::ostream& stream,Exercise& exercise,double seconds,std::vector<double> times)
    {
        const auto peakStep=std::ranges::max_element(times)-times.begin();
        std::ranges::sort(times);
        PROCESS_MEMORY_COUNTERS_EX mem{};
        DWORD handles=0;
        Check(GetProcessMemoryInfo(GetCurrentProcess(),reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&mem),sizeof(mem))!=FALSE,
              "memory counters unavailable");
        Check(GetProcessHandleCount(GetCurrentProcess(),&handles)!=FALSE,"process handle count unavailable");
        stream<<exercise.cycle+1<<','<<exercise.frames<<','<<seconds<<','<<mem.PrivateUsage<<','<<mem.WorkingSetSize
              <<','<<handles<<','<<exercise.context.GetAssetManager().GetLoadedCount()<<','<<exercise.document.GetHistoryBytes()
              <<','<<times[times.size()/2]<<','<<times[times.size()*95/100]<<','<<times.back()
              <<','<<exercise.assetFrames<<','<<exercise.simulations<<','<<exercise.uiVertices<<','<<peakStep<<','<<exercise.peakHistory
            <<','<<exercise.sequenceFrames<<','<<exercise.graphFrames<<','<<exercise.sequenceEdits<<','<<exercise.graphSaves
            <<','<<exercise.switchMs<<','<<exercise.pasteMs<<','<<exercise.pasteUndoMs<<','<<exercise.createMs<<','<<exercise.layoutEdits
            <<','<<exercise.levelPreviews<<','<<exercise.comparisons<<','<<exercise.formulaEdits<<','<<exercise.cameraEdits<<','<<exercise.libraryCycles<<','<<exercise.surfaceCycles<<','<<exercise.lightCycles<<','<<exercise.findCycles<<','<<exercise.stampCycles<<','<<exercise.keyCycles<<'\n'<<std::flush;
        Check(bool(stream),"cannot write exercise metrics");
    }
}

int main(int argc,char** argv)
try
{
    unsigned cycles=4,fps=0;
    fs::path output;
    for(int k=1;k<argc;++k)
    {
        const std::string_view arg(argv[k]);
        if(arg.starts_with("--cycles=")) cycles=Value(arg.substr(9));
        else if(arg.starts_with("--fps=")) fps=Value(arg.substr(6));
        else if(arg.starts_with("--output=")) output=fs::path(std::u8string_view(reinterpret_cast<const char8_t*>(arg.data()+9),arg.size()-9));
        else throw std::runtime_error("Usage: AntEditorWorkspaceSession [--cycles=N] [--fps=N] [--output=new-directory]");
    }
    Check(cycles<=10000 && fps<=120,"invalid cycle or frame rate");
    const bool transient=output.empty();
    if(transient) output=fs::temp_directory_path()/("AntEditorSession-"+Ant::Guid::NewGuid().ToString());
    Check(fs::create_directories(output),"expected an unused workspace session directory");
    RunDirectory folder{output,transient};
    std::ofstream operations(output/"actions.csv");
    operations<<"cycle,step,operation,ms\n";
    std::ofstream measurements(output/"session.csv");
    measurements<<"cycle,frames,seconds,privateBytes,workingSet,handles,loadedAssets,historyBytes,p50ms,p95ms,maxMs,previewFrames,simulations,uiVertices,peakStep,peakHistoryBytes,sequenceFrames,graphFrames,sequenceEdits,graphSaves,switchMs,pasteMs,pasteUndoMs,createMs,layoutEdits,levelPreviews,comparisons,formulaEdits,cameraEdits,libraryCycles,surfaceCycles,lightCycles,findCycles,stampCycles,keyCycles\n";
    Exercise exercise(folder.path);
    if(fps) ImGui::GetIO().DeltaTime=1.f/fps;
    const auto started=Clock::now();
    for(;exercise.cycle<cycles;++exercise.cycle)
    {
        std::vector<double> times;
        times.reserve(FramesPerCycle);
        for(unsigned step=0;step<FramesPerCycle;++step)
        {
            const auto before=Clock::now();
            try {exercise.Step(step);}
            catch(const std::exception&)
            {
                std::cerr<<"At cycle "<<exercise.cycle+1<<" step "<<step<<" frame "<<exercise.frames<<"\n";
                throw;
            }
            times.push_back(std::chrono::duration<double,std::milli>(Clock::now()-before).count());
            if(fps) std::this_thread::sleep_until(started+std::chrono::duration<double>(double(exercise.frames)/fps));
        }
        for(const auto& op:exercise.actions)
            operations<<exercise.cycle+1<<','<<op.step<<','<<op.name<<','<<op.ms<<'\n';
        for(unsigned k=0;k<times.size();++k)
            if(times[k]>8. || k==88 || k==285 || k==694) operations<<exercise.cycle+1<<','<<k<<",full-step,"<<times[k]<<'\n';
        operations.flush();
        Check(bool(operations),"cannot save operation timings");
        exercise.actions.clear();
        Sample(measurements,exercise,std::chrono::duration<double>(Clock::now()-started).count(),std::move(times));
    }
    std::ofstream assetReport(output/"references.tsv");
    for(const auto& [path,count]:exercise.retained) assetReport<<count<<'\t'<<path<<'\n';
    Check(exercise.libraryCycles==cycles,"missing Content Browser workflow");
    Check(exercise.surfaceCycles==cycles,"missing material and texture controls");
    Check(exercise.lightCycles==cycles,"missing light mixer controls");
    Check(exercise.findCycles==cycles,"missing quick search controls");
    Check(exercise.stampCycles==cycles,"missing repeated placement");
    Check(exercise.keyCycles==cycles,"missing grouped sequence edits");
    Check(exercise.cameraEdits==cycles,"missing camera pilot or lens edit");
    Check(exercise.formulaEdits==cycles,"missing unit input or pose match");
    Check(exercise.levelPreviews==cycles && exercise.comparisons==cycles,"incomplete material preview workflow");
    Check(exercise.layoutEdits==cycles,"missing orthographic edit");
    Check(exercise.graphSaves==cycles && exercise.sequenceEdits==cycles,"incomplete graph or sequence workflow");
    std::cout<<"Verified "<<cycles<<" workflows, "<<exercise.frames<<" frames, "
             <<exercise.assetFrames<<" asset frames, "<<exercise.simulations<<" physics simulations, "
             <<exercise.maxLoaded<<" maximum loaded assets, "<<exercise.peakHistory<<" peak active history bytes\n";
    return 0;
}
catch(const std::exception& failure)
{
    std::cerr<<"Workspace session failed: "<<failure.what()<<'\n';
    return 1;
}
