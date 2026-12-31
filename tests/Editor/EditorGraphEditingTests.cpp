#include "EditorGraphEditing.h"

#include <catch_amalgamated.hpp>
#include <limits>

namespace
{
    using namespace Ant::Editor;
    using namespace Ant::Serialization;
    using Op=GraphOp;
}

TEST_CASE("Copy a material branch without cross-document aliases; duplicate keeps external inputs", "[Editor][Graph]")
{
    MaterialGraph graph;
    const auto mix=graph.Add(Op::Mix,180,60);
    const auto first=graph.Add(Op::Color,10,10);
    const auto second=graph.Add(Op::Color,10,130);
    const auto scalar=graph.Add(Op::Scalar,10,240);
    const auto unused=graph.Add(Op::OneMinus,230,310);
    graph.Find(first)->m_Label="Deep blue";
    REQUIRE(graph.Connect(first,mix,0));
    REQUIRE(graph.Connect(second,mix,1));
    REQUIRE(graph.Connect(scalar,mix,2));
    REQUIRE(graph.Connect(mix,0,0));
    const GraphSelection linked{mix,first,second,scalar};
    CHECK(InputBranch(graph,0)==linked);
    CHECK(InputBranch(graph,mix)==linked);
    CHECK(InputBranch(graph,unused)==GraphSelection{unused});
    GraphSelection selection{mix,first};
    int active=mix;
    EditorGraphClipboard clip;
    clip.Capture(graph,selection,active);
    REQUIRE(clip.Size()==2);
    REQUIRE(EditorGraphClipboard::Duplicate(graph,10,20,selection,active));
    const auto* copy=graph.Find(active);
    REQUIRE(copy);
    CHECK(copy->m_X==190);
    CHECK(copy->m_Y==80);
    CHECK(selection.contains(active));
    CHECK(selection.contains(copy->m_Input[0]));
    CHECK(copy->m_Input[0]!=first);
    CHECK(graph.Find(copy->m_Input[0])->m_Label=="Deep blue");
    CHECK(copy->m_Input[1]==second);
    CHECK(copy->m_Input[2]==scalar);
    CHECK(graph.m_Pins[0]==mix);
    CHECK(graph.Find(mix)->m_Input[0]==first);

    MaterialGraph other;
    for(int i=0;i<5;++i) REQUIRE(other.Add(Op::Scalar,0,0)>0);
    REQUIRE(clip.Paste(other,100,-60,selection,active));
    const auto* pasted=other.Find(active);
    REQUIRE(pasted);
    CHECK(pasted->m_X==270);
    CHECK(pasted->m_Y==-10);
    CHECK(pasted->m_Input[0]>5);
    CHECK(pasted->m_Input[1]==0);
    CHECK(pasted->m_Input[2]==0);
    CHECK(other.Find(pasted->m_Input[0])->m_Label=="Deep blue");
    CHECK(other.m_Pins[0]==0);
    CHECK(MaterialGraph::Parse(other.Serialize()).Serialize()==other.Serialize());
}

TEST_CASE("Graph clipboard leaves document and selection unchanged on rejected pastes", "[Editor][Graph]")
{
    MaterialGraph graph;
    const auto source=graph.Add(Op::Scalar,1,2);
    const auto target=graph.Add(Op::Multiply,2,4);
    REQUIRE(graph.Connect(source,target,0));
    REQUIRE(graph.Connect(source,target,1));
    EditorGraphClipboard clip;
    GraphSelection selection{source,target};
    int active=source;
    REQUIRE_FALSE(clip.Paste(graph,0,0,selection,active));
    clip.Capture(graph,selection,active);
    const auto initial=graph.Serialize();
    CHECK_FALSE(clip.Paste(graph,std::numeric_limits<float>::infinity(),0,selection,active));
    CHECK(graph.Serialize()==initial);
    REQUIRE(clip.Paste(graph,40,70,selection,active));
    CHECK(graph.m_Nodes.back().m_Input[0]==active);
    CHECK(graph.m_Nodes.back().m_Input[1]==active);
    while(graph.m_Nodes.size()+1<MaterialGraph::MaxNodes) REQUIRE(graph.Add(Op::Scalar,1,2)>0);
    const auto data=graph.Serialize();
    const auto old=selection;
    const auto primary=active;
    CHECK_FALSE(clip.Paste(graph,0,0,selection,active));
    CHECK(selection==old);
    CHECK(active==primary);
    CHECK(graph.Serialize()==data);
}

#if defined(_WIN32)
#include "EditorContext.h"
#include "EditorMaterialGraphPanel.h"
#include "EditorAssetViewer.h"
#include <imgui_internal.h>
#include <filesystem>

TEST_CASE("Marquee, drag, find, duplicate and undo use one document in an isolated graph canvas",
          "[Editor][Graph][UI]")
{
    namespace fs=std::filesystem;
    struct Scratch
    {
        fs::path dir=fs::temp_directory_path()/("GraphUI-"+Ant::Guid::NewGuid().ToString());
        ~Scratch(){std::error_code error;fs::remove_all(dir,error);}
    } scratch;
    struct Isolated
    {
        ImGuiContext* prior=ImGui::GetCurrentContext();
        ImGuiContext* context=ImGui::CreateContext();
        Isolated(){ImGui::SetCurrentContext(context);}
        ~Isolated(){ImGui::DestroyContext(context);ImGui::SetCurrentContext(prior);}
    } gui;
    auto& io=ImGui::GetIO();
    io.DisplaySize={960,620};
    io.IniFilename=io.LogFilename=nullptr;
    io.BackendFlags|=ImGuiBackendFlags_RendererHasVtxOffset;
    REQUIRE(io.Fonts->Build());

    EditorContext editor;
    REQUIRE(editor.CreateProject(scratch.dir/"Desk.antproject",false,GameTemplate::ThirdPerson));
    auto& view=editor.AssetViewer();
    REQUIRE(view.Open("asset://Game/Starter/Bronze.antmat"));
    MaterialGraph graph;
    graph.m_OutputX=560;
    graph.m_OutputY=0;
    const auto a=graph.Add(Op::Color,0,0);
    const auto b=graph.Add(Op::Color,0,160);
    const auto mix=graph.Add(Op::Mix,250,30);
    graph.Find(a)->m_Label="Cobalt";
    graph.Find(b)->m_Label="Jade";
    REQUIRE(graph.Connect(a,mix,0));
    REQUIRE(graph.Connect(b,mix,1));
    REQUIRE(graph.Connect(mix,0,0));
    REQUIRE(view.PreviewGraph(graph));
    EditorMaterialGraphPanel ui(editor);
    ui.Open();
    const auto frame=[&]{
        ImGui::NewFrame();
        ImGui::SetNextWindowPos({0,0});
        ImGui::SetNextWindowSize(io.DisplaySize);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{0,0});
        ImGui::Begin("Graph",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoMove);
        ui.Canvas(io.DisplaySize,!io.WantTextInput && !ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup));
        ImGui::End();
        ImGui::PopStyleVar();
        ImGui::Render();
    };
    const auto press=[&](ImGuiKey key,bool ctrl=false){
        if(ctrl){io.AddKeyEvent(ImGuiMod_Ctrl,true);frame();}
        io.AddKeyEvent(key,true);frame();
        io.AddKeyEvent(key,false);frame();
        if(ctrl){io.AddKeyEvent(ImGuiMod_Ctrl,false);frame();}
    };
    const auto drag=[&](ImVec2 from,ImVec2 to,bool cancel=false){
        io.AddMousePosEvent(from.x,from.y);frame();
        io.AddMouseButtonEvent(0,true);frame();
        io.AddMousePosEvent(to.x,to.y);frame();frame();
        if(cancel) press(ImGuiKey_Escape);
        io.AddMouseButtonEvent(0,false);frame();frame();
    };
    frame();frame();
    // Left column holds two independent color parameters. The Mix and
    // output nodes are entirely outside this marquee at the initial fit.
    drag({8,70},{252,450});
    CHECK(ui.EditingCanvas());
    const std::string initial(view.GraphSource());
    drag({85,134},{127,162},true);
    CHECK(view.GraphSource()==initial);
    drag({85,134},{127,162});
    const auto moved=view.ReadGraph();
    CHECK(moved.Find(a)->m_X>1);
    CHECK(moved.Find(b)->m_X==Catch::Approx(moved.Find(a)->m_X));
    CHECK(moved.Find(b)->m_Y==Catch::Approx(moved.Find(a)->m_Y+160));
    CHECK(moved.Find(mix)->m_X==250);
    press(ImGuiKey_Z,true);
    CHECK(view.GraphSource()==initial);
    press(ImGuiKey_C,true);
    press(ImGuiKey_D,true);
    CHECK(view.ReadGraph().m_Nodes.size()==5);
    press(ImGuiKey_Z,true);
    CHECK(view.GraphSource()==initial);
    press(ImGuiKey_V,true);
    CHECK(view.ReadGraph().m_Nodes.size()==5);
    press(ImGuiKey_Z,true);
    CHECK(view.GraphSource()==initial);
    press(ImGuiKey_F,true);
    frame();frame();
    REQUIRE(io.WantTextInput);
    io.AddInputCharactersUTF8("Jade");
    frame();
    press(ImGuiKey_Enter);
    frame();frame();
    press(ImGuiKey_D,true);
    const auto found=view.ReadGraph();
    REQUIRE(found.m_Nodes.size()==4);
    CHECK(found.m_Nodes.back().m_Label=="Jade");
    press(ImGuiKey_Z,true);
    press(ImGuiKey_A,true);
    press(ImGuiKey_X,true);
    CHECK(view.ReadGraph().m_Nodes.empty());
    press(ImGuiKey_Z,true);
    CHECK(view.GraphSource()==initial);
    CHECK_FALSE(editor.GetDocument().IsDirty());
}
#endif
