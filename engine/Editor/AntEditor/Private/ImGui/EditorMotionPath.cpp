#include "EditorMotionPath.h"

#if defined(_WIN32)
#include "EditorUI.h"
#include "EditorContext.h"
#include "Actor.h"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <span>
#include <cstdio>

namespace Ant::Editor
{
    using namespace Math;
    using namespace Render;
    using namespace UI;

    Vector3 EditorMotionPath::Position(const SequenceKey& cue) const
    {
        return cue.m_Pose.GetLocation()+cue.m_Pose.GetRotation().RotateVector(m_Probe);
    }

    void EditorMotionPath::Update(const EditorContext& context,int row)
    {
        const auto& sequence=context.Timeline();
        const auto& clip=sequence.Data();
        const auto world=context.GetWorld().GetMutationRevision();
        const auto assets=context.GetAssetManager().GetMutationRevision();
        if(m_Revision==sequence.Revision() && m_Track==row && m_Scene==clip.m_Scene &&
            m_World==world && m_Assets==assets) return;
        m_World=world;
        m_Assets=assets;
        m_Probe={};
        m_Scene=clip.m_Scene;
        m_Revision=sequence.Revision();
        m_Track=row;
        m_Bounds={};
        m_Travel.clear();
        m_Cues.clear();
        if(row<0 || row>=int(clip.m_Tracks.size())) return;
        const auto& track=clip.m_Tracks[row];
        const auto& keys=track.m_Keys;
        if(track.m_Muted || keys.empty()) return;
        // Hold keys jump directly to the next pose. Never draw an
        // interpolated trajectory across a cut, even on dense tracks.
        const auto stride=std::max<std::size_t>(1,(keys.size()+255)/256);
        for(std::size_t i=0;i<keys.size();++i)
        {
            m_Bounds.Include(keys[i].m_Pose.GetLocation());
            if(i%stride==0 || i+1==keys.size()) m_Cues.push_back(keys[i]);
        }
        if(!track.IsCamera())
        {
            // A rotating actor can have a completely stationary pivot.
            // Keep the whole object in view and follow a local unit axis
            // in that case. Only its displayed direction is extrapolated.
            double radius=.75;
            const auto bound=context.GetWorld().GetSceneObjectRegistry().ResolveActor(track.m_Actor);
            if(bound.IsResolved())
            {
                const auto object=ActorBounds(context,bound.m_Actor->GetHandle());
                if(object.valid) radius=std::max(radius,object.extent.Length());
            }
            if(m_Bounds.extent.Length()<1.e-4)
            {
                double best=1.e-6;
                for(const auto& axis:{Vector3::UnitX(),Vector3::UnitY(),Vector3::UnitZ()})
                {
                    const auto first=keys.front().m_Pose.GetRotation().RotateVector(axis);
                    double variation=0;
                    for(const auto& cue:keys)
                        variation+=(cue.m_Pose.GetRotation().RotateVector(axis)-first).LengthSquared();
                    if(variation>best) {best=variation;m_Probe=axis*radius;}
                }
            }
            const Vector3 pad(radius*.65,radius*.65,radius*.65);
            m_Bounds.extent=m_Bounds.extent+pad;
        }
        // For a dense path, sample the sequence in time. Break the line
        // whenever any of its underlying intervals is a hold.
        const auto& first=keys.front();
        const auto& last=keys.back();
        const auto steps=std::min(last.m_Frame-first.m_Frame,1024);
        auto at=Position(first);
        m_Bounds.Include(at);
        std::size_t active=0;
        for(int i=1;i<=steps;++i)
        {
            const double frame=first.m_Frame+double(last.m_Frame-first.m_Frame)*i/steps;
            const auto pose=track.Sample(frame);
            if(!pose) continue;
            const auto next=Position(*pose);
            m_Bounds.Include(next);
            bool cut=false;
            while(active+1<keys.size() && keys[active+1].m_Frame<=frame)
            {
                cut|=keys[active].m_Blend==SequenceInterpolation::Hold;
                ++active;
            }
            if(!at.Equals(next,1.e-9)) m_Travel.push_back({at,next,cut});
            at=next;
        }
    }

    bool EditorMotionPath::Draw(EditorSequence& sequence,const RenderCamera& view,ImDrawList& draw,
                                ImVec2 minimum,ImVec2 size,bool hover) const
    {
        if(m_Cues.empty() || size.x<180 || size.y<120 || !sequence.IsOpen() || sequence.Viewing() ||
           m_Revision!=sequence.Revision() || m_Scene!=sequence.Data().m_Scene) return false;
        const auto& track=sequence.Data().m_Tracks[m_Track];
        const auto color=track.IsCamera()?Violet:Sea;
        const auto project=[&](Vector3 point,ImVec2& p){
            if(view.m_ViewMatrix.TransformPoint(point).Z()<.02) return false;
            const auto clip=view.m_ViewProjectionMatrix.TransformPoint(point);
            if(!(std::abs(clip.X())<128 && std::abs(clip.Y())<128)) return false;
            p={minimum.x+float((1+clip.X())*.5)*size.x,minimum.y+float((1-clip.Y())*.5)*size.y};
            return true;
        };
        const auto line=[&](Vector3 a,Vector3 b,ImU32 ink,float weight){
            ImVec2 p,q;
            if(project(a,p) && project(b,q)) draw.AddLine(p,q,ink,weight);
        };
        const auto mouse=ImGui::GetMousePos();
        const float scale=std::clamp(float(m_Bounds.extent.Length())*.1f,.12f,3.5f);
        for(const auto& path:m_Travel)
        {
            if(path.cut)
            {
                const auto delta=(path.b-path.a)/24.;
                for(int k=0;k<24;k+=2) line(path.a+delta*k,path.a+delta*(k+1),Amber,2);
            }
            else
            {
                line(path.a,path.b,IM_COL32(15,18,25,190),4.5f);
                line(path.a,path.b,color,2);
            }
        }
        const auto frustum=[&](const SequenceKey& cue,ImU32 tint){
            const auto eye=cue.m_Pose.GetLocation();
            const double radius=std::tan(cue.m_Fov*std::numbers::pi/360.)*scale;
            const double aspect=double(size.x)/size.y;
            std::array<Vector3,4> corners;
            for(int k=0;k<4;++k)
            {
                const auto offset=Vector3((k&1?1:-1)*radius*aspect,(k&2?1:-1)*radius,scale);
                corners[k]=eye+cue.m_Pose.GetRotation().RotateVector(offset);
                line(eye,corners[k],tint,1.4f);
            }
            for(int k=0;k<4;++k)
                for(int bit:{1,2}) if(!(k&bit)) line(corners[k],corners[k|bit],tint,1.4f);
        };
        if(track.IsCamera() && m_Cues.size()<=24)
            for(const auto& key:m_Cues) frustum(key,IM_COL32(193,155,252,191));
        std::array<ImVec2,257> labels{};
        std::size_t labelCount=0;
        double nearest=11.*11.;
        const SequenceKey* hot=nullptr;
        for(const auto& key:m_Cues)
        {
            ImVec2 p;
            if(!project(Position(key),p)) continue;
            const float dx=mouse.x-p.x,dy=mouse.y-p.y;
            if(hover && dx*dx+dy*dy<nearest) {nearest=dx*dx+dy*dy;hot=&key;}
            const auto tint=key.m_Blend==SequenceInterpolation::Hold?Amber:color;
            draw.AddCircleFilled(p,6,Canvas,12);
            draw.AddCircleFilled(p,4,tint,12);
            if(std::ranges::any_of(std::span(labels).first(labelCount),[&](ImVec2 prior){
                return std::abs(prior.x-p.x)<44 && std::abs(prior.y-p.y)<27;
            })) continue;
            auto text=std::to_string(key.m_Frame);
            if(&key==&m_Cues.front() && m_Cues.size()>1 && Position(key).Equals(Position(m_Cues.back()),1.e-4))
                text+=" / "+std::to_string(m_Cues.back().m_Frame);
            const float w=ImGui::CalcTextSize(text.c_str()).x+13;
            draw.AddRectFilled({p.x-w*.5f,p.y-31},{p.x+w*.5f,p.y-11},IM_COL32(18,22,29,235),4);
            Text(draw,{p.x-w*.5f+6,p.y-29},14,tint,text.c_str(),true);
            labels[labelCount++]=p;
        }
        if(auto pose=track.Sample(sequence.Frame()))
        {
            if(track.IsCamera()) frustum(*pose,Ink);
            ImVec2 pixel;
            if(!m_Probe.IsNearlyZero()) line(pose->m_Pose.GetLocation(),Position(*pose),Ink,1.75f);
            if(project(Position(*pose),pixel))
            {
                draw.AddCircle(pixel,10,Ink,24,1.8f);
                draw.AddCircleFilled(pixel,4,Ink,16);
            }
        }
        if(size.x>=391 && size.y>=235)
        {
            const ImVec2 p{minimum.x+13,minimum.y+59};
            const auto label=track.m_Name+"     /     "+std::to_string(track.m_Keys.size())+" keys";
            const auto w=std::clamp(ImGui::CalcTextSize(label.c_str()).x+50,236.f,size.x-27);
            draw.AddRectFilled(p,{p.x+w,p.y+53},IM_COL32(16,21,28,232),6);
            Icon(draw,track.IsCamera()?Glyph::Camera:Glyph::Branch,{p.x+18,p.y+16},17,color);
            Text(draw,{p.x+34,p.y+7},16,Ink,label.c_str(),true,w-42);
            Text(draw,{p.x+10,p.y+29},14,Caption,m_Probe.IsNearlyZero()?"Click a key to preview its frame":
                "Rotation guide     /     Click to preview");
        }
        if(!hot) return false;
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ImGui::SetTooltip("Preview frame %d    /    %s",hot->m_Frame,track.m_Name.c_str());
        if(ImGui::IsMouseClicked(0)) sequence.Seek(hot->m_Frame);
        return true;
    }
}
#endif
