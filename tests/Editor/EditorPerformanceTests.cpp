#include "EditorPerformance.h"
#include "FirstLightRenderer.h"
#include "Misc/Guid.h"
#include "SceneRenderer.h"

#include <catch_amalgamated.hpp>

#include <chrono>
#include <filesystem>
#include <fstream>

TEST_CASE("Opening a project keeps one startup measurement without enabling frame collection","[Editor][Timings]")
{
    using Profile=Ant::Editor::EditorPerformance;
    Profile events;
    CHECK_FALSE(events.Collecting());
    events.m_Startup=Profile::Startup{41,115,2,706,true};
    CHECK_FALSE(events.Collecting());
    CHECK(events.Samples().empty());
    events.m_Open=true;
    events.Begin();
    REQUIRE(events.m_Startup);
    CHECK(events.m_Startup->Total()==864);
    CHECK(events.Collecting());
    events.m_Open=false;
    CHECK_FALSE(events.Collecting());
}

TEST_CASE("Editor performance can pin, step and trigger across delayed GPU results","[Editor][Timings]")
{
    using Profile=Ant::Editor::EditorPerformance;
    using Clock=std::chrono::steady_clock;
    Profile events;
    events.Begin(6);
    events.m_Open=true;
    auto frame=[&](int id,int time){
        Ant::Render::RenderFrameResult result;
        result.m_bPresented=true;
        result.m_FrameNumber=id;
        result.m_Timing.m_SubmittedFenceValue=100+id;
        auto& trace=result.m_Timing.m_CPUTimeline.emplace();
        trace.m_PresentReturn=Clock::time_point{}+std::chrono::milliseconds(time);
        trace.m_RenderStart=trace.m_PresentReturn-std::chrono::milliseconds(8);
        events.Record(result,"Level",5,60);
    };
    events.BreakOnInterval(33);
    frame(1,5);frame(2,20);frame(3,70);
    REQUIRE_FALSE(events.Collecting());
    CHECK(events.Pinned()==2);
    CHECK(events.Samples()[2].render==3);
    CHECK(events.BreakThreshold()==0);
    events.Step(-1);
    CHECK(events.Pinned()==1);
    events.FreezeAt(7);
    CHECK(events.Pinned()==1);
    events.Step(-1);events.Step(-1);
    CHECK(events.Pinned()==0);
    events.Resume();
    frame(4,350);
    CHECK(events.Samples().back().interval<0);
    frame(5,365);frame(6,390);
    events.FindSlowest(&Profile::Sample::interval,3);
    CHECK(events.Pinned()==5);
    events.FindSlowest(&Profile::Sample::interval);
    CHECK(events.Pinned()==2);
    Ant::RHI::GpuFrameTiming sample;
    sample.m_FrameNumber=5;
    sample.m_FenceValue=105;
    sample.m_Ranges={{"Frame",3.25,0}};
    events.Match(std::span(&sample,1));
    events.FindSlowest(&Profile::Sample::gpu);
    CHECK(events.Pinned()==4);
    events.BreakOnInterval(16);
    CHECK(events.Collecting());
    frame(7,900);
    frame(8,920);
    CHECK(events.Pinned()==5);
    events.Begin(8,true);
    frame(20,1050);frame(21,1100);
    events.BreakOnInterval(1);
    events.FreezeAt(21);
    CHECK(events.Collecting());
    CHECK_FALSE(events.Pinned());
    CHECK(events.BreakThreshold()==0);
}

TEST_CASE("Editor timings join by frame and fence, never substitute a missing GPU result","[Editor][Timings]")
{
    using Profile=Ant::Editor::EditorPerformance;
    using Sample=Profile::Sample;
    using Clock=std::chrono::steady_clock;
    Profile profile;
    profile.Begin(4);
    profile.m_Open=true;
    CHECK(profile.Collecting());
    const auto frame=[&](std::uint64_t number,int time) {
        Ant::Render::RenderFrameResult result;
        result.m_bPresented=true;
        result.m_FrameNumber=number;
        result.m_Timing.m_SubmittedFenceValue=100+number*2;
        auto& clock=result.m_Timing.m_CPUTimeline.emplace();
        clock.m_PresentReturn=Clock::time_point{}+std::chrono::milliseconds(time);
        clock.m_RenderStart=clock.m_PresentReturn-std::chrono::milliseconds(5);
        clock.m_Events={
            {"Editor.Panels",clock.m_RenderStart,clock.m_RenderStart+std::chrono::microseconds(240)},
            {"BuildRenderGraph",clock.m_RenderStart,clock.m_RenderStart+std::chrono::microseconds(900)},
            {"Prepare.View",clock.m_RenderStart,clock.m_RenderStart+std::chrono::microseconds(850)},
            {"Prepare.Surfaces",clock.m_RenderStart,clock.m_RenderStart+std::chrono::microseconds(520)},
            {"Prepare.Other",clock.m_RenderStart,clock.m_RenderStart+std::chrono::microseconds(80)},
            {"Record.Base",clock.m_RenderStart,clock.m_RenderStart+std::chrono::microseconds(710)},
            {"Record.Overlay",clock.m_RenderStart,clock.m_RenderStart+std::chrono::microseconds(30)}};
        result.m_Timing.m_TransientResources.m_Allocations=31;
        profile.Record(result,"Level",2.,60);
        Ant::Render::SceneSyncStats sync;
        sync.m_FullScan=true;
        sync.m_ActorsVisited=22;
        sync.m_MeshUploadBytes=2088;
        profile.Annotate(nullptr,4,0,0,&sync);
        profile.AnnotateManagedTypes(number==1,number==1?0:47.125,
                                     number==1?std::nullopt:std::optional<bool>(false));
    };
    frame(1,10);frame(2,25);frame(3,48);
    CHECK(profile.Stats(&Sample::gpu).count==0);
    Ant::RHI::GpuFrameTiming gpu;
    gpu.m_FrameNumber=2;
    gpu.m_FenceValue=102;
    gpu.m_Ranges={{"Frame",4,0},{"Draw, \"Scene\"",2,1},{"Post",.4,3}};
    profile.Match(std::span(&gpu,1));
    CHECK(profile.Stats(&Sample::gpu).count==0);
    gpu.m_FenceValue=104;
    profile.Match(std::span(&gpu,1));
    CHECK(profile.Stats(&Sample::gpu).count==1);
    CHECK(profile.Stats(&Sample::gpu).p50==4);
    REQUIRE(profile.Samples().size()==3);
    CHECK(profile.Samples()[1].pass=="Draw, \"Scene\"");
    CHECK(profile.Samples()[1].slowest==2);
    const auto& cpu=profile.Samples()[1];
    CHECK(cpu.ui==.24);
    CHECK(cpu.build==.9);
    CHECK(cpu.buildScope=="Surfaces");
    CHECK(cpu.hotBuild==.52);
    CHECK(cpu.recordScope=="Base");
    CHECK(cpu.hotRecord==.71);
    CHECK(cpu.allocations==31);
    CHECK(cpu.fullScan);
    CHECK(cpu.meshBytes==2088);
    CHECK(cpu.actorsVisited==22);
    CHECK(profile.Samples().back().gpu<0);
    CHECK(profile.Stats(&Sample::interval).count==2);
    CHECK(profile.Stats(&Sample::interval).p50==15);
    CHECK(profile.Stats(&Sample::interval).p95==23);
    CHECK(profile.Stats(&Sample::render).p95==3);
    profile.m_Frozen=true;
    CHECK_FALSE(profile.Collecting());
    profile.ResetInterval();
    frame(7,99);
    CHECK(profile.Samples().back().interval<0);
    frame(8,101);
    REQUIRE(profile.Samples().size()==4);
    CHECK(profile.Samples()[0].frame==2);
    namespace fs=std::filesystem;
    const auto path=fs::temp_directory_path()/("EditorFrame-"+Ant::Guid::NewGuid().ToString()+".csv");
    struct Cleanup
    {
        fs::path file;
        ~Cleanup(){std::error_code ec;fs::remove(file,ec);}
    } cleanup{path};
    REQUIRE(profile.WriteCsv(path));
    CHECK_FALSE(profile.WriteCsv(path));
    std::ifstream file(path);
    std::string header,first;
    std::getline(file,header);
    std::getline(file,first);
    CHECK(header.starts_with("frame,fence,view,"));
    CHECK(header.ends_with("managedPending,managedBuildMs,managedCacheHit"));
    CHECK(first.ends_with(",0,47.125000,0"));
    CHECK(header.find("panelsMs,acquireMs,buildMs,topPrepareMs,topRecordMs")!=std::string::npos);
    CHECK(first.find("\"Surfaces\",\"Base\",1,22,2088,")!=std::string::npos);
    CHECK(first.starts_with("2,104,"));
    CHECK(first.find("\"Draw, \"\"Scene\"\"\"")!=std::string::npos);
    frame(1,15);
    CHECK(profile.Samples().size()==1);
    profile.Begin(12,true);
    CHECK(profile.Collecting());
    CHECK(profile.FileCapture());
    CHECK(profile.Samples().empty());
    CHECK_FALSE(profile.WriteCsv(path));
}
