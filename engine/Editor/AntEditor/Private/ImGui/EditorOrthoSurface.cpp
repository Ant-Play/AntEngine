#include "EditorOrthoSurface.h"
#if defined(_WIN32)
#include "Actor.h"
#include "EditorPlacement.h"
#include "MaterialAsset.h"
#include "StaticMeshAsset.h"
#include "StaticMeshComponent.h"

#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>

namespace Ant::Editor
{
    namespace
    {
        using Vec=Math::Vector3;
        constexpr int Width=1152,Height=848;

        struct Sample
        {
            float z=std::numeric_limits<float>::infinity();
            ImU32 color=0;
            std::uint32_t actor=0;
            float luminance=0;
        };

        struct Vertex { float x,y,z; };
        float Min(float a,float b,float c) {return std::min(a,std::min(b,c));}
        float Max(float a,float b,float c) {return std::max(a,std::max(b,c));}

        // Barycentric depth is affine in an orthographic projection. Work in
        // cursor-space units so resizing a panel cannot change what it depicts.
        void Fill(std::vector<Sample>& image,int width,int height,Vertex a,Vertex b,Vertex c,Sample face,float plane)
        {
            const float minX=std::max(0.f,Min(a.x,b.x,c.x)),maxX=std::min(float(width-1),Max(a.x,b.x,c.x));
            const float minY=std::max(0.f,Min(a.y,b.y,c.y)),maxY=std::min(float(height-1),Max(a.y,b.y,c.y));
            if(minX>maxX || minY>maxY) return;
            const auto ux=b.x-a.x,uy=b.y-a.y,vx=c.x-a.x,vy=c.y-a.y;
            const auto determinant=ux*vy-uy*vx;
            if(!std::isfinite(determinant) || std::abs(determinant)<1.e-6f) return;
            const float inv=1/determinant;
            const auto du=vy*inv,dv=-uy*inv;
            for(int y=int(std::ceil(minY));y<=int(maxY);++y)
            {
                const auto x0=int(std::ceil(minX));
                const auto dx=x0-a.x,dy=y-a.y;
                float u=(dx*vy-dy*vx)*inv;
                float v=(ux*dy-uy*dx)*inv;
                auto* pixel=image.data()+y*width+x0;
                for(int x=x0;x<=int(maxX);++x,++pixel,u+=du,v+=dv)
                {
                    if(u<-.0001f || v<-.0001f || u+v>1.0001f) continue;
                    const float depth=a.z+u*(b.z-a.z)+v*(c.z-a.z);
                    if(depth<plane || depth>=pixel->z || !std::isfinite(depth)) continue;
                    *pixel=face;
                    pixel->z=depth;
                }
            }
        }

        ImU32 Ink(float value,Vec tint)
        {
            return IM_COL32(int(std::clamp(value*tint.X(),0.,255.)),int(std::clamp(value*tint.Y(),0.,255.)),
                int(std::clamp(value*tint.Z(),0.,255.)),243);
        }
    }

    void EditorOrthoSurface::Raster(const EditorContext& context,Vec horizontal,Vec vertical)
    {
        const auto& world=context.GetWorld();
        const auto& manager=context.GetAssetManager();
        const auto axis=horizontal.Cross(vertical);
        const auto light=(-axis+vertical*.98-horizontal*.68).Normalized();
        std::vector<Sample> pixels(std::size_t(m_Width)*m_Height);
        std::vector<Vertex> points;
        std::size_t remaining=2'000'000;
        m_OverBudget=false;
        world.ForEachActor([&](const Scene::Actor& actor) {
            if(m_OverBudget || actor.IsPendingKill() || m_Hidden.contains(actor.GetSceneObjectId())) return;
            actor.ForEachComponent([&](const Scene::ActorComponent& component) {
                const auto* mesh=dynamic_cast<const Scene::StaticMeshComponent*>(&component);
                if(!mesh || !mesh->IsActive()) return;
                const auto data=manager.ResolveStaticMesh(mesh->GetLoadedStaticMeshHandle());
                if(!data) return;
                if(data->GetVertexCount()>remaining) {m_OverBudget=true;return;}
                const auto& transform=mesh->GetWorldTransform();
                const auto matrix=transform.ToMatrixWithScale();
                const auto* skin=mesh->GetSkinPose();
                const auto& vertices=data->GetVertices();
                const auto& indices=data->GetIndices();
                if(!skin)
                {
                    const auto& box=data->GetLocalBounds();
                    const auto center=matrix.TransformPoint(box.Origin());
                    const auto extent=box.BoxExtent();
                    auto radius=[&](Vec dir) {
                        return std::abs(dir.Dot(matrix.TransformVector({extent.X(),0,0})))+
                            std::abs(dir.Dot(matrix.TransformVector({0,extent.Y(),0})))+
                            std::abs(dir.Dot(matrix.TransformVector({0,0,extent.Z()})));
                    };
                    const auto rx=radius(horizontal),ry=radius(vertical);
                    const auto left=center.Dot(horizontal)-m_Left,top=m_Top-center.Dot(vertical);
                    if(left+rx<0 || top+ry<0 || (left-rx)*m_Scale>m_Width || (top-ry)*m_Scale>m_Height) return;
                }
                remaining-=vertices.size();
                points.resize(vertices.size());
                for(std::uint32_t k=0;k<vertices.size();++k)
                {
                    const auto vertex=skin?data->EvaluateSkinnedPosition(k,*skin):vertices[k].m_Position;
                    const auto v=matrix.TransformPoint(vertex);
                    points[k]={float((v.Dot(horizontal)-m_Left)*m_Scale-.5),
                               float((m_Top-v.Dot(vertical))*m_Scale-.5),float(v.Dot(axis)*m_Scale)};
                }
                const auto material=manager.ResolveMaterial(mesh->GetLoadedMaterialHandle());
                const auto& color=material?material->GetBaseColor():mesh->GetMaterialBaseColor();
                const auto tint=Vec(.63+.29*std::sqrt(std::clamp(color.R(),0.f,1.f)),
                                    .70+.29*std::sqrt(std::clamp(color.G(),0.f,1.f)),
                                    .80+.28*std::sqrt(std::clamp(color.B(),0.f,1.f)));
                for(std::size_t i=0;i+2<indices.size();i+=3)
                {
                    const auto a=points[indices[i]],b=points[indices[i+1]],c=points[indices[i+2]];
                    const Vec edgeU=horizontal*(b.x-a.x)-vertical*(b.y-a.y)+axis*(b.z-a.z);
                    const Vec edgeV=horizontal*(c.x-a.x)-vertical*(c.y-a.y)+axis*(c.z-a.z);
                    auto n=edgeU.Cross(edgeV);
                    if(n.Dot(axis)>0) n=-n;
                    if(n.LengthSquared()<1.e-9) continue;
                    n=n.Normalized();
                    const auto sh=float(79+94*std::max(0.,n.Dot(light))+10*n.Z());
                    Fill(pixels,m_Width,m_Height,a,b,c,{0,Ink(sh,tint),actor.GetHandle().m_Index+1,sh},float(m_Cut*m_Scale));
                }
            });
        });

        // Darken silhouettes, hard creases and depth breaks. The work plane
        // remains visible through unoccupied pixels.
        for(int y=0;y<m_Height;++y)
        {
            auto* out=static_cast<ImU32*>(m_Image.GetPixelsAt(0,y));
            for(int x=0;x<m_Width;++x)
            {
                const auto at=y*m_Width+x;
                const auto& f=pixels[at];
                if(!f.actor) {out[x]=0;continue;}
                bool edge=false;
                float factor=1;
                const auto neighbour=[&](int j) {
                    const auto& g=pixels[j];
                    if(f.actor!=g.actor || std::abs(f.z-g.z)>2.8f || std::abs(f.luminance-g.luminance)>40)
                        edge=true;
                    if(g.actor && f.z>g.z+1.2f) factor*=.90f;
                };
                if(y) neighbour(at-m_Width);
                if(x) neighbour(at-1);
                if(x+1<m_Width && y+1<m_Height && (pixels[at+1].actor==0 || pixels[at+m_Width].actor==0)) edge=true;
                factor*=edge?.52f:1.f;
                const auto channel=[&](int shift){return int(((f.color>>shift)&255)*factor);};
                out[x]=IM_COL32(channel(IM_COL32_R_SHIFT),channel(IM_COL32_G_SHIFT),channel(IM_COL32_B_SHIFT),238);
            }
        }
        if(m_Image.Status==ImTextureStatus_OK)
        {
            m_Image.Updates.clear();
            m_Image.UpdateRect={0xffff,0xffff,0,0};
        }
        ImTextureDataQueueUpload(&m_Image,0,0,m_Width,m_Height);
    }

    bool EditorOrthoSurface::Draw(EditorContext& context,ImVec2 origin,ImVec2 size,Vec horizontal,
        Vec vertical,Vec centre,double pixelsPerMetre,double nearPlane)
    {
        if(!(ImGui::GetIO().BackendFlags & ImGuiBackendFlags_RendererHasTextures) || size.x<1 || size.y<1) return false;
        if(!m_Image.Pixels)
        {
            m_Image.Create(ImTextureFormat_RGBA32,Width,Height);
            std::memset(m_Image.Pixels,0,m_Image.GetSizeInBytes());
        }
        if(m_Owner!=ImGui::GetCurrentContext())
        {
            m_Owner=ImGui::GetCurrentContext();
            ImGui::RegisterUserTexture(&m_Image);
            m_Width=0;
        }
        const double ratio=std::min({1.5,Width/double(size.x),Height/double(size.y)});
        const int width=std::max(1,int(std::round(size.x*ratio))),height=std::max(1,int(std::round(size.y*ratio)));
        const auto scale=pixelsPerMetre*ratio;
        const auto left=centre.Dot(horizontal)-.5*width/scale,top=centre.Dot(vertical)+.5*height/scale;
        const auto& world=context.GetWorld();
        auto& state=context.SceneView();
        if(nearPlane!=m_Cut || m_Width!=width || m_Height!=height || left!=m_Left || top!=m_Top || scale!=m_Scale ||
           m_Scene!=context.GetDocument().GetSceneId() || m_WorldRevision!=world.GetMutationRevision() ||
           m_Hidden!=state.m_Hidden || m_DocumentRevision!=context.GetAssetManager().GetMutationRevision())
        {
            m_Width=width;m_Height=height;m_Left=left;m_Top=top;m_Scale=scale;m_Cut=nearPlane;
            m_Scene=context.GetDocument().GetSceneId();
            m_WorldRevision=world.GetMutationRevision();
            m_DocumentRevision=context.GetAssetManager().GetMutationRevision();
            m_Hidden=state.m_Hidden;
            Raster(context,horizontal,vertical);
        }
        if(m_OverBudget) return false;
        ImGui::GetWindowDrawList()->AddImage(m_Image.GetTexRef(),origin,{origin.x+size.x,origin.y+size.y},
            {.5f/Width,.5f/Height},{(m_Width-.5f)/Width,(m_Height-.5f)/Height});
        return true;
    }
}
#endif
