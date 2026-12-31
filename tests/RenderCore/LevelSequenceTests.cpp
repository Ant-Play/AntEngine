#include "LevelSequence.h"
#include <catch_amalgamated.hpp>

#include <cmath>
#include <limits>

namespace
{
    using namespace Ant;
    using namespace Ant::Render;
    using namespace Ant::Math;

    LevelSequence Example()
    {
        LevelSequence clip;
        clip.m_Scene=Guid::NewGuid();
        SequenceTrack lens{{},"Camera",false,{}};
        SequenceKey a,b;
        a.m_Frame=10;
        a.m_Fov=50;
        b.m_Frame=30;
        b.m_Fov=70;
        b.m_Pose=Transform({8,4,2},Quaternion::FromAxisAngleDegrees(Vector3::UnitZ(),90),{1,1,1});
        lens.SetKey(b);
        lens.SetKey(a);
        clip.m_Tracks.push_back(lens);
        lens.m_Actor=Scene::SceneObjectId::Create(Guid::NewGuid()).GetValue();
        lens.m_Name="Hero";
        clip.m_Tracks.push_back(lens);
        clip.m_Markers.push_back({10,"Start"});
        return clip;
    }
}

TEST_CASE("Sequence interpolation has exact endpoints and distinct curves","[RenderCore][Sequence]")
{
    auto clip=Example();
    auto& track=clip.m_Tracks.front();
    REQUIRE(track.m_Keys.size()==2);
    CHECK(track.m_Keys.front().m_Frame==10);
    CHECK(track.Sample(0)->m_Pose.IsNearlyEqual(Ant::Math::Transform::Identity()));
    CHECK(track.Sample(100)->m_Pose.IsNearlyEqual(track.m_Keys.back().m_Pose));
    auto mid=track.Sample(20);
    REQUIRE(mid);
    CHECK(mid->m_Pose.GetLocation().Equals({4,2,1},1.e-8));
    CHECK(mid->m_Pose.GetRotation().IsNormalized());
    CHECK(mid->m_Fov==60);
    CHECK(track.Sample(15)->m_Fov==53.125);
    track.m_Keys[0].m_Blend=SequenceInterpolation::Linear;
    CHECK(track.Sample(15)->m_Fov==55);
    track.m_Keys[0].m_Blend=SequenceInterpolation::Hold;
    CHECK(track.Sample(29.999)->m_Fov==50);
    CHECK(track.Sample(30)->m_Fov==70);
    auto view=SequenceCamera(*mid,1280,720);
    CHECK_FALSE(view.m_ViewProjectionMatrix.ContainsNaN());
    CHECK(view.m_WorldTransform.GetLocation().Equals({4,2,1},1.e-8));
    CHECK_FALSE(track.Sample(std::numeric_limits<double>::infinity()));
    track.m_Muted=true;
    CHECK_FALSE(track.Sample(20));
    CHECK(clip.PlaybackFrame(5.,true)==150.);
    CHECK(clip.PlaybackFrame(6.,true)==29.);
    CHECK(clip.PlaybackFrame(6.,false)==150.);
    CHECK(clip.PlaybackFrame(-1.,false)==0);
}

TEST_CASE("Sequence editing round-trips, keeps stable IDs and rejects damaged input","[RenderCore][Sequence]")
{
    auto clip=Example();
    auto& track=clip.m_Tracks.back();
    CHECK_FALSE(track.MoveKey(10,30,false));
    REQUIRE(track.MoveKey(10,12,true));
    REQUIRE(track.MoveKey(30,40,false));
    CHECK(track.m_Keys.size()==3);
    CHECK_FALSE(track.MoveKey(11,42,false));
    auto replace=track.m_Keys.back();
    replace.m_Pose.SetLocation({4,9,0});
    track.SetKey(replace);
    CHECK(track.m_Keys.size()==3);
    const auto source=clip.Serialize();
    const auto opened=LevelSequence::Parse(source,clip.m_Scene);
    CHECK(opened.Serialize()==source);
    CHECK(opened.m_Tracks[1].m_Actor==track.m_Actor);
    CHECK(opened.m_Tracks[1].Sample(40)->m_Pose.GetLocation().Equals({4,9,0},1.e-6));
    CHECK_THROWS(LevelSequence::Parse(source,Guid::NewGuid()));
    CHECK_THROWS(LevelSequence::Parse("{}",clip.m_Scene));
    CHECK_THROWS(LevelSequence::Parse("{\"Version\":2}",clip.m_Scene));
    auto broken=clip;
    broken.m_Rate=0;
    CHECK_THROWS(broken.Serialize());
    broken=clip;
    broken.m_LastFrame=9;
    CHECK_THROWS(broken.Serialize());
    broken=clip;
    broken.m_Tracks[0].m_Keys[0].m_Near=1200;
    CHECK_THROWS(broken.Serialize());
    broken=clip;
    broken.m_Tracks.push_back(broken.m_Tracks[0]);
    CHECK_THROWS(broken.Serialize());
    broken=clip;
    broken.m_Tracks[1].m_Keys[1].m_Frame=10;
    CHECK_THROWS(broken.Serialize());
    broken=clip;
    broken.m_Markers.push_back({10,"Duplicate"});
    CHECK_THROWS(broken.Serialize());
    broken=clip;
    for(auto& row:broken.m_Tracks) row.m_Muted=true;
    CHECK_FALSE(broken.HasKeys());
}
