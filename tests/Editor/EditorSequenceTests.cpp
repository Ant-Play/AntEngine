#include "EditorContext.h"
#include "EditorSequenceKeys.h"
#include "Actor.h"
#include "CameraComponent.h"
#include <catch_amalgamated.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <fstream>
#include <stdexcept>
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace
{
    using namespace Ant;
    using namespace Ant::Editor;
    using namespace Ant::Math;
    using namespace Ant::Render;
    namespace fs=std::filesystem;

    void Ok(const Status& status)
    {
        INFO(status.GetError());
        REQUIRE(status);
    }

    struct Scratch
    {
        fs::path path=fs::temp_directory_path()/("Timeline-"+Guid::NewGuid().ToString());
        bool keep=false;
        explicit Scratch(bool acceptOutput=false)
        {
#if defined(_WIN32)
            if(acceptOutput)
            {
                wchar_t dest[2048]{};
                const auto n=GetEnvironmentVariableW(L"ANT_EDITOR_SEQUENCE_OUT",dest,2048);
                if(n>=2048) throw std::runtime_error("Sequence output path too long");
                if(n) {path=dest;keep=true;}
            }
#else
            (void)acceptOutput;
#endif
        }
        ~Scratch(){if(!keep){std::error_code ec;fs::remove_all(path,ec);}}
    };

    std::string Read(const fs::path& path)
    {
        const auto source=Asset::ReadAssetSourceFile(path);
        REQUIRE(source);
        return source.GetValue();
    }

    EditorSceneViewState::Camera Shot(Vector3 position,double yaw,double pitch,double fov)
    {
        const auto rotation=Quaternion(.5,.5,.5,.5)*Quaternion::FromAxisAngleDegrees(Vector3::UnitY(),pitch)*
                            Quaternion::FromAxisAngleDegrees(Vector3::UnitZ(),yaw);
        const Transform pose{position,rotation,{1,1,1}};
        return {pose,pose,{},5,12,fov,.05,500,0};
    }
}

TEST_CASE("Level sequence edits, undo, playback and tab changes stay independent of the world","[Editor][Timeline]")
{
    Scratch scratch;
    EditorContext editor;
    auto& doc=editor.GetDocument();
    auto& session=editor.Timeline();
    CHECK_FALSE(session.Open(editor));
    Ok(editor.CreateProject(scratch.path/"Test.antproject"));
    const auto path=doc.GetPath();
    const auto scene=doc.GetSceneId();
    const auto baseline=Read(path);
    const auto file=scratch.path/SequenceFile(scene);
    Ok(session.Open(editor));
    CHECK_FALSE(fs::exists(file));
    CHECK_FALSE(session.HasCamera());
    CHECK_FALSE(session.KeyCamera(editor));
    auto& state=editor.SceneView();
    state.m_LastView=Shot({0,0,2},0.,11.,55.);
    state.m_Bookmarks[2]=Shot({3,5,4},21.,5.,64.);
    Ok(session.KeyCamera(editor));
    session.Seek(120,false);
    Ok(session.KeyCamera(editor,2));
    REQUIRE(session.Data().m_Tracks.size()==1);
    CHECK(session.HasCamera());
    const auto known=Read(file);
    CHECK_FALSE(session.BeginExport(editor,35,25));
    CHECK_FALSE(session.BeginExport(editor,20,151));
    CHECK_FALSE(session.BeginExport(editor,30,32,false,{0,128}));
    CHECK_FALSE(session.BeginExport(editor,30,32,true,{641,480}));
    CHECK_FALSE(session.BeginExport(editor,30,32,true,{3840,2162}));
    REQUIRE_FALSE(session.Output());
    CHECK(session.Current()==120);
    Ok(session.BeginExport(editor,30,32,false,{641,481}));
    REQUIRE(session.Output());
    CHECK(session.Output()->m_Resolution.m_Width==641);
    CHECK_FALSE(session.NeedsCapture());
    CHECK_FALSE(session.NeedsCapture(true));
    CHECK(session.Output()->m_Warmup==EditorSequence::WarmupFrames);
    CHECK(session.Current()==30);
    for(int tick=0;tick<EditorSequence::WarmupFrames;++tick) CHECK_FALSE(session.NeedsCapture());
    const auto mismatch=session.ExportFrame(640,480,640*4,{});
    CHECK_FALSE(mismatch);
    CHECK(mismatch.GetError().find("requested sequence size")!=std::string::npos);
    CHECK(session.Output()->m_Next==30);
    session.CancelExport();
    CHECK(session.Current()==120);
    Ok(session.BeginExport(editor,30,32));
    CHECK(session.Output());
    CHECK_FALSE(session.AddMarker("Blocked"));
    for(int tick=0;tick<EditorSequence::WarmupFrames;++tick) CHECK_FALSE(session.NeedsCapture());
    CHECK(session.NeedsCapture());
    const auto take=session.Output()->m_Directory;
    CHECK_FALSE(session.ExportFrame(8,8,32,{}));
    session.CancelExport();
    CHECK(session.Current()==120);
    CHECK_FALSE(session.Viewing());
    CHECK_FALSE(fs::exists(take/"manifest.json"));
    Ok(session.AddMarker("Track"));
    CHECK(session.CanUndo());
    Ok(session.History(false));
    CHECK(Read(file)==known);
    Ok(session.History(true));
    CHECK(session.Data().m_Markers[0].m_Frame==120);
    session.Seek(149);
    session.m_Loop=false;
    session.TogglePlay();
    CHECK(session.Running());
    session.Advance(1.);
    CHECK_FALSE(session.Running());
    CHECK(session.Current()==150);
    session.TogglePlay();
    CHECK(session.Current()==0);
    session.m_Loop=true;
    session.Advance(5.02);
    CHECK(session.Frame()==150.);
    session.Advance(1.);
    CHECK(session.Frame()<30.);
    CHECK(session.Viewing());
    Ok(editor.Play(true));
    CHECK_FALSE(session.Viewing());
    editor.StopPlay();
    Ok(editor.TickPlay(0));
    CHECK_FALSE(doc.IsDirty());
    CHECK(Read(path)==baseline);
    session.Close();
    Ok(doc.SaveAs(path.parent_path()/"Spare.antscene"));
    Ok(session.Open(editor));
    CHECK_FALSE(session.HasCamera());
    Ok(doc.OpenTab(path));
    session.Synchronize(editor);
    REQUIRE(session.HasCamera());
    REQUIRE(session.Data().m_Markers.size()==1);
    CHECK_FALSE(doc.IsDirty());
    const auto other=Read(file)+" ";
    {std::ofstream out(file,std::ios::binary);out<<other;}
    CHECK_FALSE(session.AddMarker("Other"));
    CHECK_FALSE(session.CanEdit());
    CHECK(Read(file)==other);
    Ok(session.Reload(editor));
    CHECK(session.CanEdit());
    auto invalid=session.Data();
    invalid.m_LastFrame=5;
    CHECK_FALSE(session.Commit(invalid));
    CHECK(Read(file)==other);
    {std::ofstream out(file,std::ios::binary);out<<"invalid";}
    CHECK_FALSE(session.Reload(editor));
    CHECK_FALSE(session.CanEdit());
    CHECK_FALSE(session.KeyCamera(editor));
    CHECK(Read(file)=="invalid");
}

TEST_CASE("Interactive sequence writes drain on close and retain conflicting edits for recovery",
          "[Editor][Timeline][Persistence]")
{
    Scratch scratch;
    EditorContext editor;
    const auto project=scratch.path/"Queue.antproject";
    Ok(editor.CreateProject(project));
    auto& session=editor.Timeline();
    auto& doc=editor.GetDocument();
    Ok(session.Open(editor));
    const auto file=scratch.path/SequenceFile(doc.GetSceneId());
    const auto authored=Read(doc.GetPath());
    const auto revision=session.Revision();
    {
        EditorSequence::InteractiveEdits edits(session);
        for(int i=0;i<30;++i)
        {
            session.Seek(i);
            Ok(session.AddMarker("Cue "+std::to_string(i)));
        }
        CHECK(session.Saving());
        Ok(session.History(false));
        Ok(session.History(false));
        Ok(session.History(true));
    }
    CHECK(session.Revision()==revision+33);
    session.Close();
    CHECK_FALSE(session.Saving());
    CHECK_FALSE(session.Unwritten());
    CHECK_FALSE(session.IsOpen());
    const auto saved=session.Data().Serialize();
    CHECK(Read(file)==saved);
    Ok(session.Open(editor));
    CHECK(session.Data().m_Markers.size()==29);
    auto external=session.Data();
    external.m_Markers.front().m_Name="Written outside the editor";
    const auto other=external.Serialize();
    const auto replace=[&](const std::string& data){
        std::ofstream stream(file,std::ios::binary|std::ios::trunc);
        stream.write(data.data(),std::streamsize(data.size()));
        REQUIRE(stream.good());
    };
    const auto conflict=[&]{
        {
            EditorSequence::InteractiveEdits edits(session);
            session.Seek(32);
            Ok(session.AddMarker("Private edit"));
        }
        CHECK_FALSE(session.FlushWrites());
        CHECK_FALSE(session.Saving());
        REQUIRE(session.Unwritten());
        CHECK_FALSE(session.CanEdit());
        CHECK_FALSE(session.RetryWrite());
        CHECK_FALSE(session.Reload(editor));
        CHECK_FALSE(doc.Reopen());
        CHECK_FALSE(editor.Play(true));
        CHECK_FALSE(editor.OpenProject(project).IsValid());
        CHECK(Read(file)==other);
        session.Close();
        CHECK(session.IsOpen());
    };
    replace(other);
    conflict();
    const auto draft=session.Data().Serialize();
    CHECK(draft!=other);
    Ok(session.PreserveDraft());
    const auto path=session.DraftPath();
    CHECK(path.parent_path()==scratch.path/"Saved/Editor/SequenceRecovery");
    CHECK(Read(path)==draft);
    CHECK(Read(file)==other);
    Ok(session.Reload(editor));
    CHECK(session.Data().Serialize()==other);
    replace(saved);
    Ok(session.Reload(editor));
    replace(other);
    conflict();
    Ok(session.DiscardDraft(editor));
    CHECK_FALSE(session.Unwritten());
    CHECK(session.Data().Serialize()==other);
    replace(saved);
    Ok(session.Reload(editor));
    replace(other);
    conflict();
    replace(saved);
    Ok(session.RetryWrite());
    CHECK(session.CanEdit());
    CHECK(Read(file)==draft);
    CHECK(Read(path)==draft);
    CHECK(Read(doc.GetPath())==authored);
    CHECK_FALSE(doc.IsDirty());
}

TEST_CASE("Timeline groups move as a unit and paste by binding even after track reordering",
          "[Editor][Timeline][Keys]")
{
    Scratch scratch;
    EditorContext editor;
    Ok(editor.CreateProject(scratch.path/"Group.antproject",false,GameTemplate::ThirdPerson));
    auto& session=editor.Timeline();
    Ok(session.Open(editor));
    const auto file=scratch.path/SequenceFile(editor.GetDocument().GetSceneId());
    Ok(editor.SelectActors(std::array{std::string("Cargo 1"),std::string("Cargo 2")}));
    Ok(session.KeyActors(editor));
    editor.SceneView().m_LastView=Shot({0,0,2},0.,11.,55.);
    Ok(session.KeyCamera(editor));
    auto clip=session.Data();
    REQUIRE(clip.m_Tracks.size()==3);
    clip.m_LastFrame=120;
    for(auto& track:clip.m_Tracks)
        for(int n:{10,28})
        {
            auto key=track.m_Keys.front();
            key.m_Frame=n;
            key.m_Blend=n==10?SequenceInterpolation::Hold:SequenceInterpolation::Linear;
            key.m_Fov+=n;
            key.m_Pose.SetLocation(key.m_Pose.GetLocation()+Vector3(n,0,0));
            track.SetKey(key);
        }
    Ok(session.Commit(clip));
    const auto before=Read(file);
    const auto version=session.Revision();
    EditorSequenceKeys group;
    group.All(clip);
    CHECK(group.selected.size()==9);
    group.selected={{0,0},{0,10},{1,0},{2,0},{2,10}};
    CHECK_FALSE(group.Fits(clip,18,false));
    CHECK_FALSE(group.Slide(session,18,false));
    CHECK_FALSE(group.Slide(session,10,true));
    CHECK_FALSE(group.Slide(session,-1,false));
    CHECK(Read(file)==before);
    CHECK(session.Revision()==version);
    // A destination occupied by another key in the same move is allowed.
    group.selected.emplace(1,10);
    REQUIRE(group.Fits(clip,10,false));
    Ok(group.Slide(session,10,false));
    CHECK(session.Revision()==version+1);
    CHECK(group.selected.size()==6);
    for(const auto& track:session.Data().m_Tracks)
    {
        REQUIRE(track.m_Keys.size()==3);
        CHECK(track.m_Keys[0].m_Frame==10);
        CHECK(track.m_Keys[1].m_Frame==20);
        CHECK(track.m_Keys[1].m_Blend==SequenceInterpolation::Hold);
    }
    const auto shifted=Read(file);
    Ok(session.History(false));
    CHECK(Read(file)==before);
    Ok(session.History(true));
    CHECK(Read(file)==shifted);
    group.selected.erase({1,20});
    Ok(group.Copy(session.Data()));
    const auto partial=session.Data().m_Tracks[1].m_Actor;
    auto reordered=session.Data();
    std::swap(reordered.m_Tracks[1],reordered.m_Tracks[2]);
    Ok(session.Commit(reordered));
    const auto reorderedFile=Read(file);
    CHECK_FALSE(group.Paste(session,115));
    CHECK_FALSE(group.Paste(session,28));
    CHECK(Read(file)==reorderedFile);
    Ok(group.Paste(session,60));
    for(const auto& track:session.Data().m_Tracks)
    {
        const bool missing=track.m_Actor==partial;
        CHECK(track.m_Keys.size()==(missing?4:5));
        CHECK(track.m_Keys.back().m_Frame==(missing?60:70));
    }
    Ok(group.Interpolate(session,SequenceInterpolation::Linear));
    for(const auto& track:session.Data().m_Tracks)
        CHECK(track.m_Keys.back().m_Blend==SequenceInterpolation::Linear);
    Ok(group.Remove(session));
    CHECK(group.selected.empty());
    CHECK(Read(file)==reorderedFile);
    reordered.m_Tracks.pop_back();
    Ok(session.Commit(reordered));
    CHECK_FALSE(group.Paste(session,45));
    CHECK_FALSE(editor.GetDocument().IsDirty());
}

TEST_CASE("The timeline drops expired edits and replaces the redo branch on disk","[Editor][Timeline]")
{
    Scratch scratch;
    EditorContext editor;
    Ok(editor.CreateProject(scratch.path/"Test.antproject"));
    const auto& doc=editor.GetDocument();
    const auto initial=Read(doc.GetPath());
    const auto file=scratch.path/SequenceFile(doc.GetSceneId());
    auto& session=editor.Timeline();
    Ok(session.Open(editor));
    editor.SceneView().m_LastView=Shot({0,0,2},0.,11.,55.);
    Ok(session.KeyCamera(editor));
    for(int edit=0;edit<55;++edit)
    {
        Ok(session.AddMarker("Version "+std::to_string(edit)));
        const auto revision=session.Revision();
        Ok(session.AddMarker("Version "+std::to_string(edit)));
        CHECK(session.Revision()==revision);
    }
    // Up to 48 saved states, including the current one. A no-op should not consume a slot.
    for(int step=0;step<47;++step) Ok(session.History(false));
    REQUIRE_FALSE(session.CanUndo());
    REQUIRE(session.CanRedo());
    REQUIRE(session.Data().m_Markers.size()==1);
    CHECK(session.Data().m_Markers.front().m_Name=="Version 7");
    Ok(session.History(true));
    CHECK(session.Data().m_Markers.front().m_Name=="Version 8");
    Ok(session.AddMarker("Alternate"));
    CHECK_FALSE(session.CanRedo());
    CHECK_FALSE(session.History(true));
    const auto branch=session.Data().Serialize();
    CHECK(Read(file)==branch);
    Ok(session.History(false));
    CHECK(session.Data().m_Markers.front().m_Name=="Version 8");
    Ok(session.History(true));
    Ok(session.Reload(editor));
    CHECK(session.Data().Serialize()==branch);
    CHECK_FALSE(session.CanUndo());
    CHECK_FALSE(session.CanRedo());
    CHECK_FALSE(doc.IsDirty());
    CHECK(Read(doc.GetPath())==initial);
}

// Run explicitly with [SequenceTimings]. Measure each operation in the multi-edit step
// of EditorWorkspaceSession without ImGui layout or pacing in the samples.
TEST_CASE("Break down sequence edits and durable writes","[.][Editor][SequenceTimings]")
{
    using Clock=std::chrono::steady_clock;
    Scratch scratch;
    EditorContext editor;
    Ok(editor.CreateProject(scratch.path/"Test.antproject",false,GameTemplate::ThirdPerson));
    auto& session=editor.Timeline();
    Ok(session.Open(editor));
    const auto& doc=editor.GetDocument();
    const auto level=Read(doc.GetPath());
    const auto file=scratch.path/SequenceFile(doc.GetSceneId());
    Ok(editor.SelectActors(std::array{std::string("Cargo 1"),std::string("Cargo 2")}));
    for(int i=0;i<150;++i)
    {
        const auto measure=[&](const char* name,auto&& operation) {
            const auto revision=session.Revision();
            const auto begin=Clock::now();
            const auto result=operation();
            const auto elapsed=std::chrono::duration<double,std::milli>(Clock::now()-begin).count();
            Ok(result);
            std::cout<<"SequenceOperation "<<i<<','<<name<<','<<elapsed<<','<<(revision!=session.Revision())<<'\n';
        };
        session.Seek(0,false);
        editor.SceneView().m_LastView=Shot({0,0,2},0.,11.,55.);
        measure("keyActors",[&]{return session.KeyActors(editor);});
        measure("keyCamera",[&]{return session.KeyCamera(editor);});
        auto clip=session.Data();
        REQUIRE(clip.m_Tracks.size()==3);
        for(auto& track:clip.m_Tracks)
        {
            auto key=track.m_Keys.front();
            key.m_Frame=90;
            key.m_Pose.SetLocation(key.m_Pose.GetLocation()+Vector3(.08*(i%7+1),0,track.IsCamera()?.4:1.4));
            track.SetKey(key);
        }
        clip.m_LastFrame=90;
        measure("commit",[&]{return session.Commit(std::move(clip));});
        session.Seek(45);
        measure("marker",[&]{return session.AddMarker("Center "+std::to_string(i));});
        const auto expected=session.Data().Serialize();
        measure("undo",[&]{return session.History(false);});
        CHECK(session.Data().Serialize()!=expected);
        measure("redo",[&]{return session.History(true);});
        measure("reload",[&]{return session.Reload(editor);});
        REQUIRE(session.Data().Serialize()==expected);
        REQUIRE(Read(file)==expected);
    }
    CHECK_FALSE(doc.IsDirty());
    CHECK(Read(doc.GetPath())==level);
}

TEST_CASE("Save a cinematic with camera cuts, object movement and markers","[Editor][SequenceProject]")
{
    Scratch scratch(true);
    REQUIRE_FALSE(fs::exists(scratch.path));
    const auto project=scratch.path/"Passage.antproject";
    EditorContext editor;
    Ok(editor.CreateProject(project,false,GameTemplate::ThirdPerson));
    auto& doc=editor.GetDocument();
    auto& session=editor.Timeline();
    const auto scene=doc.GetSceneId();
    const auto path=doc.GetPath();
    const auto file=scratch.path/SequenceFile(scene);
    const auto initial=Read(path);
    Ok(session.Open(editor));
    Ok(editor.SelectActors(std::array{std::string("Cargo 1"),std::string("Cargo 2")}));
    const auto selection=doc.GetSelectedActorIds();
    REQUIRE(selection.size()==2);
    const auto actor=[&](int i){
        return editor.GetWorld().GetSceneObjectRegistry().ResolveActor(selection[i]).m_Actor;
    };
    const auto original=actor(0)->GetActorTransform();
    const auto revision=editor.GetWorld().GetMutationRevision();
    Ok(session.KeyActors(editor));
    editor.SceneView().m_Locked.insert(selection[0]);
    CHECK_FALSE(session.KeyActors(editor));
    editor.SceneView().m_Locked.clear();
    auto shoot=[&](int frame,EditorSceneViewState::Camera view,const char* label){
        session.Seek(frame,false);
        editor.SceneView().m_LastView=view;
        Ok(session.KeyCamera(editor));
        if(label) Ok(session.AddMarker(label));
    };
    shoot(0,Shot({-5.4,-1.6,2.15},16,9,54),"Establish");
    shoot(40,Shot({-3.55,-.52,1.53},14,4,55),"Dolly");
    shoot(76,Shot({-2.65,1.85,1.75},2,8,61),"Cargo");
    shoot(110,Shot({.05,4.15,1.42},-21,5,56),"Pass");
    shoot(150,Shot({5.2,.48,1.65},-2,3.8,55),"Gate");
    REQUIRE(session.Data().m_Tracks.size()==3);
    auto clip=session.Data();
    for(int row=1;row<=2;++row)
    {
        auto& track=clip.m_Tracks[row];
        const auto start=track.m_Keys.front();
        for(int frame:{row==1?20:35,60,95,130,150})
        {
            auto key=start;key.m_Frame=frame;
            const bool up=frame==60 || frame==95;
            if(up)
            {
                key.m_Pose.SetLocation(key.m_Pose.GetLocation()+Vector3(0,row==1?-.32:.2,row==1?1.24:.74));
                key.m_Pose.SetRotation(start.m_Pose.GetRotation()*Quaternion::FromAxisAngleDegrees(Vector3::UnitZ(),row==1?26:-25));
            }
            track.SetKey(key);
        }
    }
    clip.m_Tracks[0].m_Keys[3].m_Blend=SequenceInterpolation::Hold;
    Ok(session.Commit(clip));
    const auto authored=Read(file);
    session.Seek(60);
    CHECK(session.Viewing());
    CHECK(editor.GetWorld().GetMutationRevision()==revision);
    CHECK(actor(0)->GetActorTransform().IsNearlyEqual(original));
    CHECK_FALSE(doc.IsDirty());
    Ok(session.ApplyPose(editor,1));
    CHECK(doc.IsDirty());
    CHECK(actor(0)->GetActorTransform().GetLocation().Z()>original.GetLocation().Z()+1.);
    Ok(doc.Undo());
    CHECK_FALSE(doc.IsDirty());
    CHECK(actor(0)->GetActorTransform().IsNearlyEqual(original));
    CHECK(Read(file)==authored);
    CHECK(Read(path)==initial);
    EditorContext opened;
    REQUIRE(opened.OpenProject(project).IsValid());
    Ok(opened.GetDocument().OpenStartup());
    Ok(opened.Timeline().Open(opened));
    CHECK(opened.Timeline().Data().Serialize()==authored);
    CHECK_FALSE(opened.GetDocument().IsDirty());
}
