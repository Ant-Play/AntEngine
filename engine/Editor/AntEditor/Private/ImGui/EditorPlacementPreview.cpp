#include "EditorPlacementPreview.h"

#if defined(_WIN32)
#include "EditorUI.h"
#include "StaticMeshAsset.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

namespace Ant::Editor
{
    namespace
    {
        using namespace Math;
        using namespace UI;

        struct GhostView
        {
            ImDrawList& d;
            const Render::RenderCamera& camera;
            ImVec2 minimum,size;

            bool Project(Vector3 world,ImVec2& pixel) const
            {
                if(camera.m_ViewMatrix.TransformPoint(world).Z()<.001) return false;
                const auto q=camera.m_ViewProjectionMatrix.TransformPoint(world);
                if(!(std::abs(q.X())<4096 && std::abs(q.Y())<4096)) return false;
                pixel={minimum.x+float(1+q.X())*size.x*.5f,minimum.y+float(1-q.Y())*size.y*.5f};
                return true;
            }

            void Line(Vector3 a,Vector3 b,ImU32 color,float thickness=1) const
            {
                ImVec2 p,q;
                if(Project(a,p) && Project(b,q)) d.AddLine(p,q,color,thickness);
            }

            void Contact(Vector3 anchor,Vector3 normal,double snap) const
            {
                const auto tangent=normal.Cross(std::abs(normal.Z())<.92?Vector3::UnitZ():Vector3::UnitY()).Normalized();
                const auto bitangent=normal.Cross(tangent);
                const double spacing=snap>0?snap:.25;
                if(snap>0)
                    for(int n=-4;n<=4;++n)
                    {
                        const auto color=n==0?IM_COL32(156,223,255,195):IM_COL32(108,198,255,112);
                        const auto x=anchor+tangent*(spacing*n),y=anchor+bitangent*(spacing*n);
                        Line(x-bitangent*spacing*4,x+bitangent*spacing*4,color);
                        Line(y-tangent*spacing*4,y+tangent*spacing*4,color);
                    }
                const double radius=std::clamp(spacing*.65,.09,.3);
                Vector3 previous=anchor+tangent*radius;
                for(int i=1;i<=36;++i)
                {
                    const double angle=i*6.283185307179586/36;
                    const auto next=anchor+tangent*(std::cos(angle)*radius)+bitangent*(std::sin(angle)*radius);
                    Line(previous,next,Amber,1.7f);
                    previous=next;
                }
                Line(anchor,anchor+normal*.5,Amber,2);
                ImVec2 at;
                if(Project(anchor,at))
                {
                    d.AddCircleFilled(at,4,Canvas,16);
                    d.AddCircleFilled(at,2.7f,Amber,16);
                }
            }

            void Bounds(const EditorBounds& box,const Transform& pose) const
            {
                auto corners=box.Corners();
                for(auto& point:corners) point=pose.TransformPoint(point);
                for(int i=0;i<8;++i)
                    for(int bit:{1,2,4}) if(!(i&bit))
                    {
                        Line(corners[i],corners[i|bit],IM_COL32(8,27,41,150),2.4f);
                        Line(corners[i],corners[i|bit],IM_COL32(146,229,255,225),1.25f);
                    }
            }

            // The translucent form is an overlay. Keep the actual level
            // geometry and its temporal lighting history untouched.
            void Form(const Asset::StaticMeshAsset& mesh,const Transform& pose) const
            {
                const auto& indices=mesh.GetIndices();
                const auto& data=mesh.GetVertices();
                const auto model=pose.ToMatrixWithScale();
                const auto saved=d.Flags;
                d.Flags&=~ImDrawListFlags_AntiAliasedFill;
                for(std::size_t k=0;k+2<indices.size();k+=3)
                {
                    const auto a=model.TransformPoint(data[indices[k]].m_Position);
                    const auto b=model.TransformPoint(data[indices[k+1]].m_Position);
                    const auto c=model.TransformPoint(data[indices[k+2]].m_Position);
                    ImVec2 p,q,r;
                    if(!(Project(a,p) && Project(b,q) && Project(c,r))) continue;
                    const auto signedArea=(q.x-p.x)*(r.y-p.y)-(r.x-p.x)*(q.y-p.y);
                    if(std::abs(signedArea)<.02f) continue;
                    const auto n=(b-a).Cross(c-a).Normalized();
                    const auto light=std::clamp(std::abs(n.Dot({.33,-.49,.8})),0.,1.);
                    const auto tint=IM_COL32(26+int(70*light),141+int(80*light),252,61+int(35*light));
                    d.AddTriangleFilled(p,q,r,tint);
                }
                d.Flags=saved;
            }
        };
    }

    void DrawPlacementPreview(ImDrawList& draw,const Render::RenderCamera& camera,
        ImVec2 minimum,ImVec2 size,const EditorPlacement& tool,const Math::Transform& pose,
        const EditorSurfaceHit& hit,bool bounds,bool repeating,double snap,double degrees)
    {
        if(size.x<2 || size.y<2) return;
        using namespace UI;
        using namespace Math;
        const GhostView view{draw,camera,minimum,size};
        draw.PushClipRect(minimum,{minimum.x+size.x,minimum.y+size.y},true);
        const auto location=pose.GetLocation();
        const auto normal=hit.m_Normal.IsNearlyZero()?Vector3::UnitZ():hit.m_Normal.Normalized();
        const auto anchor=location+normal*normal.Dot(hit.m_Point-location);
        view.Contact(anchor,normal,snap);
        const auto& mesh=tool.geometry;
        // Stay under one small transient ImGui vertex budget. The oriented
        // bounds are still exact for a heavy import's local bounding box.
        const bool form=mesh && mesh->GetIndices().size()<=24576/std::max<std::size_t>(1,tool.parts.size());
        if(tool.local.valid)
        {
            if(tool.parts.empty())
            {
                if(form) view.Form(*mesh,pose);
                if(!form || bounds) view.Bounds(tool.local,pose);
            }
            else if(mesh)
            {
                const auto& native=mesh->GetLocalBounds();
                const EditorBounds box{native.Origin(),native.BoxExtent().Cast<double>(),true};
                for(const auto& part:tool.parts)
                {
                    const auto placed=pose*part;
                    if(form) view.Form(*mesh,placed);
                    if(!form || bounds) view.Bounds(box,placed);
                }
            }
        }
        else
        {
            ImVec2 marker;
            if(view.Project(location,marker))
            {
                draw.AddCircleFilled(marker,20,IM_COL32(17,36,57,208),28);
                draw.AddCircle(marker,20,Accent,28,1.5f);
                ModelIcon(draw,tool.label,marker,27);
                view.Line(anchor,location,Blue,1.5f);
                view.Line(location,location+pose.GetRotation().RotateVector(Vector3::ForwardVector())*.7,Blue,2);
            }
        }
        if(size.x>235 && size.y>154)
        {
            const auto p=ImVec2(minimum.x+13,minimum.y+58);
            const float width=std::min(332.f,size.x-26);
            const auto at=[&](float x,float y){return ImVec2(p.x+x,p.y+y);};
            draw.AddRectFilled(p,at(width,59),IM_COL32(14,20,28,239),7);
            draw.AddRect(p,at(width,59),IM_COL32(125,189,227,90),7);
            draw.AddRectFilled(at(8,8),at(50,51),Deep,5);
            if(tool.label.size()<21 && !tool.label.empty() && repeating) ModelIcon(draw,tool.label,at(29,29),30);
            else Icon(draw,Glyph::AddActor,at(29,29),22,Blue);
            const auto caption=tool.label+(mesh && !form?"    (bounds)":"");
            Text(draw,at(60,7),17,Ink,caption.c_str(),true,width-135);
            if(repeating) Text(draw,at(width-62,8),14,Sea,"REPEAT",true);
            char info[150];
            if(!mesh) std::snprintf(info,sizeof(info),"%.0f deg    /    %s",degrees,snap>0?"Grid snap":"Free");
            else if(snap>0) std::snprintf(info,sizeof(info),"%.0f deg    /    %.2fx    /    %.2f m grid",
                degrees,pose.GetScale().X(),snap);
            else std::snprintf(info,sizeof(info),"%.0f deg    /    %.2fx    /    Free",degrees,pose.GetScale().X());
            Text(draw,at(60,31),15,Caption,info,false,width-70);
            if(size.x>364 && size.y>220)
            {
                const bool roomy=size.x>610;
                const auto* hint=roomy?(mesh?"R    Rotate       [  ]    Scale       Ctrl    Snap       Esc    Cancel":
                    "R    Rotate       Ctrl    Snap       Esc    Cancel"):"R    Rotate      Esc    Cancel";
                const float length=ImGui::CalcTextSize(hint).x+26;
                const ImVec2 base{minimum.x+(size.x-length)*.5f,minimum.y+size.y-46};
                draw.AddRectFilled(base,{base.x+length,base.y+30},IM_COL32(12,17,25,232),6);
                Text(draw,{base.x+13,base.y+6},15,Ink,hint,false,length-21);
            }
        }
        draw.PopClipRect();
    }
}
#endif
