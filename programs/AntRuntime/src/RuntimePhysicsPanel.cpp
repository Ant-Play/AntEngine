#include "RuntimePhysicsPanel.h"

#include "Actor.h"
#include "BoxColliderComponent.h"
#include "CameraComponent.h"
#include "GameInstance.h"
#include "RigidBodyComponent.h"
#include "World.h"
#include "StaticMeshComponent.h"
#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>

namespace Ant::Game
{
    RuntimePhysicsPanel::RuntimePhysicsPanel(const GameInstance& game, bool motion) : m_Game(game), m_bMotion(motion)
    {
        (void)m_Ui.RegisterPanel(*this);
    }

    void RuntimePhysicsPanel::Draw(const DebugUI::DebugUIFrameContext&)
    {
        using Ant::Math::Vector3;
        const auto* session = m_Game.GetGameplay();
        const auto& world = m_Game.GetWorld();
        const Scene::CameraComponent* camera = nullptr;
        world.ForEachActor([&](const Scene::Actor& actor) {
            if (camera || actor.IsPendingKill()) return;
            const auto* candidate = actor.GetComponent<Scene::CameraComponent>();
            if (candidate && candidate->IsActive()) camera = candidate;
        });
        if (!camera || !session) return;
        auto& draw = *ImGui::GetForegroundDrawList();
        const auto size = ImGui::GetIO().DisplaySize;
        const auto view = camera->BuildViewMatrix();
        const auto focal = size.y * .5 / std::tan(camera->GetFieldOfViewYDegrees() * std::numbers::pi / 360);
        const auto nearPlane = std::max(0.02, camera->GetNearClipPlane());
        const auto project = [&](Vector3 v) {
            return ImVec2(float(size.x * .5 + v.X() * focal / v.Z()), float(size.y * .5 - v.Y() * focal / v.Z()));
        };
        const auto line = [&](Vector3 a, Vector3 b, ImU32 tint, float width = 1.5f) {
            a = view.TransformPoint(a);
            b = view.TransformPoint(b);
            if (std::max(a.Z(), b.Z()) <= nearPlane) return;
            if (a.Z() < nearPlane) a = a + (b-a) * ((nearPlane-a.Z()) / (b.Z()-a.Z()));
            if (b.Z() < nearPlane) b = b + (a-b) * ((nearPlane-b.Z()) / (a.Z()-b.Z()));
            draw.AddLine(project(a),project(b),tint,width);
        };
        const auto observation = session->GetLastStepObservation();
        const auto capsule = session->GetPlayerCapsule();
        const auto origin = camera->GetWorldTransform().GetPosition();
        constexpr ImU32 teal = IM_COL32(71,242,190,232), amber = IM_COL32(255,182,62,247);
        constexpr ImU32 pink = IM_COL32(253,99,137,240), blue = IM_COL32(97,187,255,220);
        if (m_bMotion)
        {
            const auto summary=session->GetAnimationSummary();
            draw.AddRectFilled({20,20},{460,104},IM_COL32(7,19,30,232),8);
            char status[256];
            std::snprintf(status,sizeof(status),"POSE   %zu rigs / %zu joints     contacts %llu\n"
                "Samples %llu    Skipped %llu    Markers %llu\nCPU %.2f ms total     Largest foot correction %.1f mm",
                summary.m_Active,summary.m_Joints,static_cast<unsigned long long>(summary.m_Contacts),
                static_cast<unsigned long long>(summary.m_PoseSamples),static_cast<unsigned long long>(summary.m_Skipped),
                static_cast<unsigned long long>(summary.m_Markers),summary.m_SampleMilliseconds,
                summary.m_MaxCorrection*1000);
            draw.AddText({38,39},teal,status);
            world.ForEachActor([&](const Scene::Actor& actor) {
                actor.ForEachComponent([&](const Scene::ActorComponent& c) {
                    const auto* mesh=dynamic_cast<const Scene::StaticMeshComponent*>(&c);
                    if (!mesh || !mesh->IsActive() || !mesh->GetSkinRig() || !mesh->GetSkinPose()) return;
                    const auto& positions=mesh->GetSkinPose()->m_JointPositions;
                    const auto& joints=mesh->GetSkinRig()->m_Joints;
                    if (positions.size()!=joints.size()) return;
                    const auto toWorld=mesh->GetWorldTransform();
                    const auto label=view.TransformPoint(toWorld.GetPosition()+Vector3(0,0,1.86));
                    if (label.Z()<nearPlane || label.Z()>42) return;
                    for (std::size_t i=0; i<positions.size(); ++i)
                    {
                        if (joints[i].m_Parent<0) continue;
                        const auto& name=joints[i].m_Name;
                        const auto color=name.ends_with("_l")?teal:name.ends_with("_r")?amber:blue;
                        const auto start=toWorld.TransformPoint(positions[joints[i].m_Parent]);
                        const auto stop=toWorld.TransformPoint(positions[i]);
                        line(start,stop,color,2.0f);
                        const auto joint=view.TransformPoint(stop);
                        if (joint.Z()>=nearPlane) draw.AddCircleFilled(project(joint),2.4f,color);
                    }
                    const auto state=mesh->GetPlaybackState();
                    if (!state) return;
                    const auto anchor=project(label);
                    const float x=std::clamp(anchor.x-115,8.f,std::max(8.f,size.x-246));
                    const float y=std::clamp(anchor.y-90,110.f,std::max(110.f,size.y-92));
                    if (anchor.x<0 || anchor.x>=size.x) return;
                    draw.AddRectFilled({x,y},{x+230,y+82},IM_COL32(7,19,30,222),6);
                    std::snprintf(status,sizeof(status),"%s   /%u   %.2fx\n%s  t %.2f   w %.2f",
                        actor.GetDebugLabel().c_str(),mesh->GetPoseStride(),state->m_Rate,
                        state->m_Target.c_str(),state->m_TimeB,state->m_Source==state->m_Target?1.:state->m_Blend);
                    draw.AddText({x+9,y+8},IM_COL32_WHITE,status);
                    for (int i=0; i<32; ++i)
                    {
                        const float u=i/32.f, v=(i+1)/32.f;
                        const auto ease=[](float t){return t*t*(3-2*t);};
                        draw.AddLine({x+10+u*115,y+70-ease(u)*25},{x+10+v*115,y+70-ease(v)*25},blue,1.5f);
                    }
                    const float phase=state->m_Duration>0?float(state->m_Elapsed/state->m_Duration):1;
                    draw.AddCircleFilled({x+10+115*phase,y+70-25*(state->m_Duration>0?float(state->m_Blend):1)},3,amber);
                    const auto& foot=mesh->GetSkinPose()->m_FootCorrections;
                    std::snprintf(status,sizeof(status),"L %+.1f mm\nR %+.1f mm",foot[0]*1000,foot[1]*1000);
                    draw.AddText({x+138,y+44},teal,status);
                });
            });
            return;
        }
        world.ForEachActor([&](const Scene::Actor& actor) {
            if (actor.IsPendingKill()) return;
            const auto* body = actor.GetComponent<Scene::RigidBodyComponent>();
            actor.ForEachComponent([&](const Scene::ActorComponent& component) {
                const auto* shape = dynamic_cast<const Scene::BoxColliderComponent*>(&component);
                if (!shape || !shape->IsActive()) return;
                const auto box = Scene::ResolveBoxCollider(*shape);
                if (!box || (box.GetValue().m_Center - origin).LengthSquared() > 100) return;
                const auto kind = shape->GetSettings().m_Kind;
                auto tint = kind == CollisionKind::Trigger ? pink : kind == CollisionKind::Interact ? amber :
                    body && body->GetSettings().m_Motion == 2 ? teal : blue;
                if (actor.GetHandle() == observation.m_Support && kind == CollisionKind::Block)
                    tint = IM_COL32(194,255,92,255);
                for (unsigned i = 0; i < 8; ++i)
                    for (unsigned bit : {1u,2u,4u})
                        if (!(i & bit))
                            line(box.GetValue().Corner(i),box.GetValue().Corner(i|bit),tint);
            });
        });

        // In first person the camera is inside the capsule. Use a side elevation in the inset.
        const auto foot = capsule.m_Feet;
        const auto up = Vector3::UnitZ();
        if ((origin-foot).Length() > capsule.m_Height + capsule.m_Radius)
        {
            for (const auto axis : {Vector3::UnitX(), Vector3::UnitY()})
            {
                const auto point = [&](int i) {
                    const auto t = i * std::numbers::pi / 16;
                    const double h = i <= 16 ? capsule.m_Height - capsule.m_Radius : capsule.m_Radius;
                    return foot + up * (h + capsule.m_Radius * std::sin(t)) + axis * (capsule.m_Radius * std::cos(t));
                };
                for (int i=0; i<32; ++i) line(point(i),point((i+1)%32),teal,2);
            }
            line(foot,foot + observation.m_Velocity * .3,amber,3);
        }
        const auto& v = observation.m_Velocity;
        const auto stats = session->GetQueries().GetStatistics();
        const auto tint = observation.m_bGrounded ? teal : amber;
        draw.AddRectFilled({22,22},{438,182},IM_COL32(7,19,30,228),9);
        draw.AddRectFilled({22,22},{26,182},tint,2);
        const float r = float(102 * capsule.m_Radius / capsule.m_Height);
        draw.AddRect({76-r,48},{76+r,150},tint,r,2.0f);
        draw.AddLine({39,154},{113,154},tint,2);
        draw.AddLine({76,99},{76+float(v.Y()*12),99-float(v.Z()*35)},amber,3);
        char label[196];
        std::snprintf(label,sizeof(label),"PHYSICS     %s    %s", observation.m_bGrounded ? "GROUNDED" : "IN AIR",
                      observation.m_bSteppedUp ? "STEP" : "");
        draw.AddText({130,42},tint,label);
        std::snprintf(label,sizeof(label),"Speed    %5.2f m/s   Z %+.2f\nFeet     %.2f   %.2f   %.2f\nQueries  %llu   Shapes %llu",
            v.Length(),v.Z(),foot.X(),foot.Y(),foot.Z(),static_cast<unsigned long long>(stats.m_IndexedQueries),
            static_cast<unsigned long long>(stats.m_VisitedShapes));
        draw.AddText({130,70},IM_COL32_WHITE,label);
        draw.AddText({130,138},blue,"Box");
        draw.AddText({178,138},teal,"Body");
        draw.AddText({231,138},pink,"Trigger");
        draw.AddText({306,138},amber,"Interact");
    }
}
