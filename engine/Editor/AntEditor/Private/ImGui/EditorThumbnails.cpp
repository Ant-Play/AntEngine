#include "EditorThumbnails.h"

#if defined(_WIN32)
#include "AntMeshLoader.h"
#include "AssetSerializer.h"
#include "EditorAssetBrowserModel.h"
#include "EditorAssetViewer.h"
#include "TextureAsset.h"
#include "Templates/SharedPtr.h"
#include <optional>
#include "Math/Float16.h"
#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <fstream>
#include <mutex>
#include <map>
#include <thread>
#include <unordered_map>
#include <cstdio>

namespace Ant::Editor
{
    namespace
    {
        using Ant::Asset::AssetType;
        constexpr int W=144, H=104, Columns=12, Rows=12;
        using Pixels=std::array<ImU32,W*H>;

        using Files=std::map<std::string,std::filesystem::path>;
        struct Source
        {
            std::filesystem::path file;
            AssetType type;
            std::uint64_t version;
            int slot;
            Ant::SharedPtr<const Files> files;
        };
        using Details=EditorThumbnails::Details;
        struct Result { Source job; Ant::UniquePtr<Pixels> image; float aspect=float(W)/H; Details details; };

        ImU32 Encode(float r,float g,float b)
        {
            auto channel=[](float x) {
                if (!std::isfinite(x)) return 0;
                return int(255*std::sqrt(std::clamp(x,0.f,1.f))+.5f);
            };
            return IM_COL32(channel(r),channel(g),channel(b),255);
        }

        std::optional<Asset::MaterialAsset> ReadMaterial(const Source& job,const Asset::AssetReference& ref,int depth);

        std::optional<Asset::MaterialAsset> Resolve(const Source& job,const std::string& bytes,int depth)
        {
            const auto asset=Serialization::AssetSerializer::LoadMaterial(bytes);
            if(asset.m_Diagnostics.HasErrors()) return {};
            const auto& doc=asset.m_Document;
            Asset::MaterialAsset surface(doc.m_BaseColor,doc.m_AlbedoTexture,{},doc.m_DebugName,doc.m_Surface,
                                         doc.m_NormalTexture,doc.m_OrmTexture,doc.m_Parent,doc.m_Overrides);
            if(!doc.m_Parent.IsValid()) return surface;
            auto parent=ReadMaterial(job,doc.m_Parent,depth+1);
            if(!parent) return {};
            return surface.WithResolvedParent(*parent);
        }

        std::optional<Asset::MaterialAsset> ReadMaterial(const Source& job,const Asset::AssetReference& ref,int depth)
        {
            if(!ref.IsValid() || !job.files || depth>16) return {};
            const auto key=ref.IsPersistent()?ref.GetId().ToString():ref.GetAssetPath().ToString();
            const auto entry=job.files->find(key);
            if(entry==job.files->end()) return {};
            std::ifstream in(entry->second,std::ios::binary|std::ios::ate);
            const auto size=in.tellg();
            if(size<=0 || size>128*1024) return {};
            std::string text(static_cast<std::size_t>(size),'\0');
            if(!in.seekg(0).read(text.data(),size)) return {};
            return Resolve(job,text,depth);
        }

        struct PreviewMap
        {
            std::optional<Asset::TextureAsset> pixels;

            void Read(const Source& job,const Asset::AssetReference& ref)
            {
                if(!job.files || !ref.IsValid()) return;
                const auto key=ref.IsPersistent()?ref.GetId().ToString():ref.GetAssetPath().ToString();
                const auto item=job.files->find(key);
                if(item==job.files->end()) return;
                std::ifstream stream(item->second,std::ios::binary);
                auto decoded=Asset::ReadAntTexturePreview(stream,144,2*1024*1024);
                if(decoded && decoded.GetValue().GetBytesPerPixel()==4)
                    pixels=std::move(decoded.GetValue());
            }

            using Sample=std::array<float,4>;
            Sample At(float u,float v,Sample fallback) const
            {
                if(!pixels) return fallback;
                const auto& mip=pixels->GetMips().front();
                const auto col=std::min(unsigned(u*mip.m_Width),mip.m_Width-1);
                const auto row=std::min(unsigned(v*mip.m_Height),mip.m_Height-1);
                const auto* rgb=mip.m_Pixels.data()+std::size_t(row)*mip.m_RowPitchInBytes+col*4;
                Sample result{rgb[0]/255.f,rgb[1]/255.f,rgb[2]/255.f,rgb[3]/255.f};
                if(pixels->GetFormat()==Asset::TexturePixelFormat::R8G8B8A8Srgb)
                    for(unsigned i=0;i<3;++i)
                        result[i]=result[i]<=.04045f?result[i]/12.92f:std::pow((result[i]+.055f)/1.055f,2.4f);
                return result;
            }
        };

        bool Material(const Source& job,const std::string& bytes,Pixels& out,Details& details)
        {
            using Slot=Asset::MaterialTextureSlot;
            const auto material=Resolve(job,bytes,0);
            if(!material) return false;
            const auto& base=material->GetBaseColor();
            const auto& s=material->GetSurfaceParameters();
            PreviewMap diffuse,normal,masks;
            diffuse.Read(job,material->GetTextureReference(Slot::Albedo));
            normal.Read(job,material->GetTextureReference(Slot::Normal));
            masks.Read(job,material->GetTextureReference(Slot::Orm));

            char summary[92];
            std::snprintf(summary,sizeof(summary),"%.2f metallic   /   %.2f roughness",s.m_Metallic,s.m_Roughness);
            details.summary=summary;

            // Preview only. Project onto a sphere, light from a large upper
            // softbox and a thin edge light, and leave alpha cutouts clear.
            for(int y=0;y<H;++y) for(int x=0;x<W;++x)
            {
                float a=(x+.5f-W*.5f)/44, b=(H*.5f-y-.5f)/44;
                float d=1-a*a-b*b;
                if(d<-.023f) continue;
                const float coverage=std::clamp(.5f+22.f*d,0.f,1.f);
                float c=std::sqrt(std::max(0.f,d));
                const float u=std::clamp(.5f+std::atan2(a,c)*.31830989f,0.f,1.f);
                const float v=std::acos(std::clamp(b,-1.f,1.f))*.31830989f;
                const auto rgb=diffuse.At(u,v,{1,1,1,1}),orm=masks.At(u,v,{1,1,1,1});
                if(s.m_bAlphaMasked && rgb[3]*base.A()<s.m_AlphaCutoff) continue;
                if(normal.pixels)
                {
                    const auto detail=normal.At(u,v,{.5f,.5f,1,1});
                    const float tx=(detail[0]*2-1)*s.m_NormalScale,ty=(detail[1]*2-1)*s.m_NormalScale;
                    const float tz=std::max(.05f,detail[2]*2-1);
                    const float t=1/std::max(.001f,std::sqrt(c*c+a*a));
                    const auto nx=a*tz+(c*tx+a*b*ty)*t,ny=b*tz-ty/t,nz=c*tz+(-a*tx+c*b*ty)*t;
                    const auto inv=1/std::max(.001f,std::sqrt(nx*nx+ny*ny+nz*nz));
                    a=nx*inv;b=ny*inv;c=std::max(0.f,nz*inv);
                }
                const float metal=std::clamp(s.m_Metallic*orm[2],0.f,1.f);
                const float rough=std::clamp(s.m_Roughness*orm[1],.04f,1.f);
                const float key=std::max(0.f,-a*.57f+b*.62f+c*.54f);
                const float strip=std::max(0.f,a*.79f+b*.29f+c*.53f);
                const float spec=std::pow(std::clamp(-a*.31f+b*.40f+c*.86f,0.f,1.f),9.f+108.f*(1-rough));
                const float reflected=std::clamp(.5f+b*c*2.f,0.f,1.f);
                const float rim=std::pow(1-c,3.f)*.32f;
                const float ambient=(.19f+key*.88f+std::max(0.f,b)*.18f)*orm[0];
                const float reflection=.15f+reflected*.78f+std::pow(strip,18.f)*.86f;
                const float highlight=spec*(1.05f-rough*.79f)+.47f*std::pow(strip,36.f)+s.m_ClearcoatFactor*spec*.4f;
                const auto light=[&](float color,float emit,float specular) {
                    const auto value=color*std::lerp(ambient,reflection,metal)+emit*.52f+
                        highlight*std::lerp(.6f*s.m_SpecularFactor*specular,color,metal)+rim;
                    return value<.72f?value:1.f-.28f/(1+(value-.72f)*3.57f);
                };
                out[y*W+x]=Encode(light(base.R()*rgb[0],s.m_Emissive.R(),s.m_SpecularColor.R()),
                                  light(base.G()*rgb[1],s.m_Emissive.G(),s.m_SpecularColor.G()),
                                  light(base.B()*rgb[2],s.m_Emissive.B(),s.m_SpecularColor.B())) &
                                  IM_COL32(255,255,255,int(255.f*coverage+.5f));
            }
            return true;
        }

        bool Texture(std::istream& input,Pixels& out,float& aspect,Details& details)
        {
            Asset::TexturePreviewSource info;
            auto loaded=Ant::Asset::ReadAntTexturePreview(input,std::max(W,H),8u*1024*1024,&info);
            if (!loaded) return false;
            const auto& tex=loaded.GetValue();
            const auto bpp=tex.GetBytesPerPixel();
            if (bpp!=4 && bpp!=8) return false;
            const auto& mips=tex.GetMips();
            if (!mips.empty())
            {
                const auto* mip=&mips.front();
                aspect=float(info.m_Width)/info.m_Height;
                details.summary=std::to_string(info.m_Width)+" x "+std::to_string(info.m_Height)+"   /   "+
                    std::to_string(info.m_Levels)+(info.m_Levels==1?" mip":" mips");
                for(int y=0;y<H;++y) for(int x=0;x<W;++x)
                {
                    const auto* p=mip->m_Pixels.data()+(y*mip->m_Height/H)*mip->m_RowPitchInBytes+(x*mip->m_Width/W)*bpp;
                    if (bpp==4) out[y*W+x]=IM_COL32(p[0],p[1],p[2],255);
                    else
                    {
                        const auto tone=[p](int c) {
                            const auto bits=std::uint16_t(p[c*2] | (p[c*2+1]<<8));
                            const auto v=std::max(0.f,Ant::Math::Float16::FromBits(bits).ToFloat());
                            return v/(1+v);
                        };
                        out[y*W+x]=Encode(tone(0),tone(1),tone(2));
                    }
                }
                return true;
            }
            return false;
        }

        struct PreviewColour { float red=.71f,green=.79f,blue=.94f,emission=.0f; };

        PreviewColour ReadColour(const Source& job,const Ant::Asset::AssetReference& material)
        {
            const auto result=ReadMaterial(job,material,0);
            if(!result) return {};
            const auto& base=result->GetBaseColor();
            const auto& glow=result->GetSurfaceParameters().m_Emissive;
            return {base.R(),base.G(),base.B(),std::clamp(std::max({glow.R(),glow.G(),glow.B()}),0.f,1.f)};
        }

        bool Mesh(const Source& job,Pixels& out,Details& details)
        {
            const auto loaded=Ant::Asset::LoadAntMesh(job.file);
            if (!loaded.IsValid()) return false;
            const auto& mesh=loaded.GetAsset();
            const auto& vertices=mesh.GetVertices();
            const auto& indices=mesh.GetIndices();
            if(vertices.empty() || indices.empty() || mesh.GetSections().empty()) return false;
            details.summary=std::to_string(vertices.size())+" vertices   /   "+
                std::to_string(indices.size()/3)+" tris";
            struct Vertex { float x,y,z,light; };
            std::vector<Vertex> projected;
            projected.reserve(vertices.size());
            float x0=FLT_MAX,y0=FLT_MAX,x1=-FLT_MAX,y1=-FLT_MAX;
            for(const auto& v:vertices)
            {
                const auto& p=v.m_Position;
                const auto& n=v.m_Normal;
                const float x=float(.8*p.X()-.6*p.Y());
                const float y=float(.3*p.X()+.4*p.Y()-.866*p.Z());
                const float z=float(.52*p.X()+.693*p.Y()+.5*p.Z());
                if(!std::isfinite(x+y+z)) return false;
                const float lit=float(.54*n.Y()-.36*n.X()+.74*n.Z());
                const float brightness=.19f+.64f*std::max(lit,0.f)+.11f*float(n.Z());
                projected.push_back({x,y,z,brightness});
                x0=std::min(x0,x); x1=std::max(x1,x); y0=std::min(y0,y); y1=std::max(y1,y);
            }
            constexpr int width=W*2,height=H*2;
            const float scale=2*std::min((W-18)/std::max(.000001f,x1-x0),(H-14)/std::max(.000001f,y1-y0));
            for(auto& v:projected)
            {
                v.x=width*.5f+(v.x-(x1+x0)*.5f)*scale;
                v.y=height*.5f+(v.y-(y1+y0)*.5f)*scale;
                if(!std::isfinite(v.x+v.y)) return false;
            }
            std::vector<float> depth(std::size_t(width)*height,-FLT_MAX);
            std::vector<ImU32> image(depth.size(),0);
            auto section=mesh.GetSections().begin();
            auto tint=ReadColour(job,section->m_Material);
            for(std::size_t k=2;k<indices.size();k+=3)
            {
                // Validated sections partition the index stream. Keep only
                // the current swatch instead of one colour per triangle.
                if(k-section->m_FirstIndex>=section->m_IndexCount)
                    tint=ReadColour(job,(++section)->m_Material);
                const auto& a=projected[indices[k-2]];
                const auto& b=projected[indices[k-1]];
                const auto& c=projected[indices[k]];
                const float area=(b.x-a.x)*(c.y-a.y)-(c.x-a.x)*(b.y-a.y);
                if(std::abs(area)<.0001f) continue;
                const int l=std::max(0,int(std::min({a.x,b.x,c.x})));
                const int r=std::min(width-1,int(std::max({a.x,b.x,c.x})));
                const int t=std::max(0,int(std::min({a.y,b.y,c.y})));
                const int bottom=std::min(height-1,int(std::max({a.y,b.y,c.y})));
                for(int y=t;y<=bottom;++y) for(int x=l;x<=r;++x)
                {
                    const float sx=x+.5f-a.x,sy=y+.5f-a.y;
                    const float u=(sx*(c.y-a.y)-sy*(c.x-a.x))/area;
                    const float v=((b.x-a.x)*sy-(b.y-a.y)*sx)/area;
                    const float w=1-u-v;
                    if(u<0 || v<0 || w<0) continue;
                    const float z=w*a.z+u*b.z+v*c.z;
                    if(z<=depth[y*width+x]) continue;
                    depth[y*width+x]=z;
                    const float m=w*a.light+u*b.light+v*c.light;
                    const float light=m+.65f*tint.emission;
                    image[y*width+x]=Encode(tint.red*light+.018f,tint.green*light+.021f,tint.blue*light+.029f);
                }
            }
            // Average only covered samples for straight-alpha texture uploads.
            for(int y=0;y<H;++y) for(int x=0;x<W;++x)
            {
                unsigned r=0,g=0,b=0,count=0;
                for(int j=0;j<2;++j) for(int i=0;i<2;++i)
                {
                    const auto value=image[(y*2+j)*width+x*2+i];
                    if(!value) continue;
                    r+=(value>>IM_COL32_R_SHIFT)&255;
                    g+=(value>>IM_COL32_G_SHIFT)&255;
                    b+=(value>>IM_COL32_B_SHIFT)&255;
                    ++count;
                }
                if(count) out[y*W+x]=IM_COL32(r/count,g/count,b/count,(255*count+2)/4);
            }
            return true;
        }

        Ant::UniquePtr<Pixels> Bake(const Source& job,float& aspect,Details& details)
        {
            std::ifstream file(job.file,std::ios::binary|std::ios::ate);
            const auto size=file.tellg();
            if(size<=0) return {};
            details.bytes=static_cast<std::uint64_t>(size);
            if(job.type==AssetType::StaticMesh)
            {
                if(size>256*1024*1024) return {};
                auto pixels=Ant::MakeUnique<Pixels>();
                pixels->fill(0);
                if(!Mesh(job,*pixels,details)) return {};
                return pixels;
            }
            if(job.type==AssetType::Texture)
            {
                auto pixels=Ant::MakeUnique<Pixels>();
                if(!Texture(file,*pixels,aspect,details)) return {};
                return pixels;
            }
            if(job.type!=AssetType::Material || size>32*1024*1024) return {};
            std::string bytes(static_cast<std::size_t>(size),'\0');
            if(!file.seekg(0).read(bytes.data(),size)) return {};
            auto pixels=Ant::MakeUnique<Pixels>();
            pixels->fill(0);
            if(!Material(job,bytes,*pixels,details)) return {};
            return pixels;
        }
    }

    struct EditorThumbnails::State
    {
        struct Record
        {
            std::filesystem::path file;
            std::uint64_t version=0;
            int touched=-1;
            bool ready=false;
            float aspect=float(W)/H;
            Details details;
        };
        std::array<Record,Columns*Rows> entries;
        std::unordered_map<std::filesystem::path,int> lookup;
        Ant::SharedPtr<const Files> files;
        std::uint64_t next=1;
        ImTextureData atlas;
        ImTextureData sheet;
        struct Inspection
        {
            std::uint64_t revision=0;
            int channel=-1;
            unsigned level=0;
            float exposure=0;
            bool alpha=false;
            bool operator==(const Inspection&) const=default;
        } inspection,detail;
        struct Tile { unsigned x=0,y=0;int touched=-1; };
        // Storage is created lazily, up to the maximum 7680 x 4320 canvas.
        std::array<Tile,160> tiles{};
        std::array<ImTextureData,10> pages;
        std::mutex mutex;
        std::condition_variable_any changed;
        std::deque<Source> queue;
        std::deque<Result> finished;
        std::jthread worker;

        void Start()
        {
            if(worker.joinable()) return;
            atlas.Create(ImTextureFormat_RGBA32,W*Columns,H*Rows);
            std::memset(atlas.Pixels,0,atlas.GetSizeInBytes());
            ImGui::RegisterUserTexture(&atlas);
            worker=std::jthread([this](std::stop_token stop){
                for(;;)
                {
                    std::unique_lock lock(mutex);
                    if(!changed.wait(lock,stop,[&]{return !queue.empty();}) || stop.stop_requested()) return;
                    Result result{std::move(queue.front()),{}};
                    queue.pop_front();
                    lock.unlock();
                    // Work only with copied paths. No editor, world or graphics services on this thread.
                    try { result.image=Bake(result.job,result.aspect,result.details); }
                    catch (const std::exception&) { result.image.Reset(); }
                    lock.lock();
                    finished.push_back(std::move(result));
                }
            });
        }
    };

    EditorThumbnails::EditorThumbnails() = default;
    EditorThumbnails::~EditorThumbnails() = default;

    void EditorThumbnails::SetSources(std::span<const EditorAssetEntry> entries)
    {
        if(!(ImGui::GetIO().BackendFlags & ImGuiBackendFlags_RendererHasTextures)) return;
        if(!m_State) m_State=Ant::MakeUnique<State>();
        // One immutable index per registry revision for the worker. Never share a live editor object.
        auto index=Ant::MakeShared<Files>();
        for(const auto& asset:entries)
            if(asset.m_Type==AssetType::Material || asset.m_Type==AssetType::Texture)
            {
                index->emplace(asset.m_AssetPathText,asset.m_Path);
                if(!asset.m_IdText.empty()) index->emplace(asset.m_IdText,asset.m_Path);
            }
        m_State->files=std::move(index);
        std::lock_guard lock(m_State->mutex);
        m_State->queue.clear();
        m_State->finished.clear();
        m_State->entries={};
        m_State->lookup.clear();
    }

    void EditorThumbnails::Flush()
    {
        if (!m_State) return;
        auto& state=*m_State;
        std::deque<Result> batch;
        {
            std::lock_guard lock(state.mutex);
            batch.swap(state.finished);
            // A rapid scroll can enqueue several pages of heavy geometry.
            // Drop unseen jobs before they delay the current visible rows.
            const auto frame=ImGui::GetFrameCount();
            std::erase_if(state.queue,[&](const Source& job){
                auto& cell=state.entries[job.slot];
                if(cell.version!=job.version) return true;
                if(cell.touched+2>=frame) return false;
                state.lookup.erase(cell.file);
                cell={};
                return true;
            });
        }
        auto& tex=state.atlas;
        if(tex.Status==ImTextureStatus_OK)
        {
            tex.Updates.clear();
            tex.UpdateRect={0xffff,0xffff,0,0};
        }
        for(auto& result:batch)
        {
            auto& entry=state.entries[result.job.slot];
            if (entry.version!=result.job.version) continue;
            entry.details=std::move(result.details);
            entry.details.failed=!result.image;
            if(!result.image) continue;
            const int x=(result.job.slot%Columns)*W,y=(result.job.slot/Columns)*H;
            for(int j=0;j<H;++j)
                std::memcpy(tex.GetPixelsAt(x,y+j),result.image->data()+j*W,W*sizeof(ImU32));
            ImTextureDataQueueUpload(&tex,x,y,W,H);
            entry.aspect=result.aspect;
            entry.ready=true;
        }
    }

    bool EditorThumbnails::DrawTexture(const EditorAssetViewer& viewer,unsigned level,int channel,ImVec2 p,ImVec2 size,bool alpha)
    {
        const auto* texture=viewer.Texture();
        if(!texture || level>=texture->GetMips().size() || channel<0 || channel>4 || size.x<=0 || size.y<=0 ||
            !(ImGui::GetIO().BackendFlags & ImGuiBackendFlags_RendererHasTextures)) return false;
        const auto& mip=texture->GetMips()[level];
        const auto bpp=texture->GetBytesPerPixel();
        if ((bpp!=4 && bpp!=8) || !mip.m_Width || !mip.m_Height) return false;
        if(!m_State) m_State=Ant::MakeUnique<State>();
        auto& state=*m_State;
        const auto gain=std::exp2(viewer.m_Exposure);
        const bool composite=alpha && !channel;
        const State::Inspection key{viewer.Revision(),channel,level,viewer.m_Exposure,composite};
        const auto upload=[&](ImTextureData& sheet,unsigned extent,unsigned dstX,unsigned dstY,
                              unsigned srcX,unsigned srcY,unsigned w,unsigned h,bool full){
            if(!sheet.Pixels)
            {
                sheet.Create(ImTextureFormat_RGBA32,extent,extent);
                std::memset(sheet.Pixels,0,sheet.GetSizeInBytes());
                ImGui::RegisterUserTexture(&sheet);
            }
            for(unsigned y=0;y<h;++y)
            {
                auto* row=static_cast<unsigned char*>(sheet.GetPixelsAt(dstX,dstY+y));
                const auto line=full?srcY+y:std::size_t(y)*mip.m_Height/h;
                const auto* source=mip.m_Pixels.data()+line*mip.m_RowPitchInBytes;
                if(full && bpp==4 && !channel && gain==1.f)
                {
                    std::memcpy(row,source+srcX*4,w*4);
                    if(!composite) for(unsigned x=0;x<w;++x) row[x*4+3]=255;
                    continue;
                }
                for(unsigned x=0;x<w;++x)
                {
                    const auto* pixel=source+(full?srcX+x:std::size_t(x)*mip.m_Width/w)*bpp;
                    const auto read=[&](int k){
                        if(bpp==4) return pixel[k]*(k==3?1.f/255:gain/255);
                        const auto bits=std::uint16_t(pixel[k*2]|(pixel[k*2+1]<<8));
                        const float value=std::max(0.f,Ant::Math::Float16::FromBits(bits).ToFloat());
                        return k==3?value:std::sqrt(value*gain/(1.f+value*gain));
                    };
                    const auto encode=[](float v){
                        return static_cast<unsigned char>(std::isfinite(v)?std::clamp(v,0.f,1.f)*255+.5f:0);
                    };
                    if(channel)
                    {
                        const auto value=encode(read(channel-1));
                        row[x*4]=row[x*4+1]=row[x*4+2]=value;
                    }
                    else for(int c=0;c<3;++c) row[x*4+c]=encode(read(c));
                    row[x*4+3]=composite?encode(read(3)):255;
                }
            }
            if(sheet.Status==ImTextureStatus_OK)
            {
                sheet.Updates.clear();
                sheet.UpdateRect={0xffff,0xffff,0,0};
            }
            ImTextureDataQueueUpload(&sheet,dstX,dstY,w,h);
        };
        auto& draw=*ImGui::GetWindowDrawList();
        const auto scale=ImGui::GetIO().DisplayFramebufferScale;
        const float dx=size.x/mip.m_Width,dy=size.y/mip.m_Height;
        const bool native=dx*scale.x>=.9999f && dy*scale.y>=.9999f;
        const auto& backend=ImGui::GetPlatformIO();
        const bool point=native && backend.DrawCallback_SetSamplerNearest && backend.DrawCallback_SetSamplerLinear;
        const auto image=[&](ImTextureData& sheet,unsigned extent,ImVec2 start,ImVec2 end,
                             unsigned x,unsigned y,unsigned w,unsigned h){
            const float inset=point?0.f:.5f;
            draw.AddImage(sheet.GetTexRef(),start,end,{(x+inset)/extent,(y+inset)/extent},
                {(x+w-inset)/extent,(y+h-inset)/extent});
        };
        constexpr unsigned overview=1024;
        if(!native || (mip.m_Width<=overview && mip.m_Height<=overview))
        {
            const unsigned w=std::min(mip.m_Width,overview),h=std::min(mip.m_Height,overview);
            if(key!=state.inspection || !state.sheet.Pixels)
            {
                upload(state.sheet,overview,0,0,0,0,w,h,w==mip.m_Width && h==mip.m_Height);
                state.inspection=key;
            }
            if(point) draw.AddCallback(backend.DrawCallback_SetSamplerNearest,nullptr);
            image(state.sheet,overview,p,{p.x+size.x,p.y+size.y},0,0,w,h);
            if(point) draw.AddCallback(backend.DrawCallback_SetSamplerLinear,nullptr);
            return true;
        }

        // At 1:1 and beyond, fetch only the visible source tiles. Each set
        // of sixteen tiles shares one ImGui descriptor. Reuse slots across
        // pans, channel changes and tabs without keeping any asset handles.
        constexpr unsigned tile=512,across=4,extent=tile*across,perSheet=across*across;
        const auto start=draw.GetClipRectMin(),end=draw.GetClipRectMax();
        const auto low=[](float at,float origin,float pitch,unsigned limit) {
            return unsigned(std::clamp(std::floor((at-origin)/(pitch*tile)),0.f,float((limit-1)/tile+1)));
        };
        const auto high=[](float at,float origin,float pitch,unsigned limit) {
            return unsigned(std::clamp(std::ceil((at-origin)/(pitch*tile)),0.f,float((limit-1)/tile+1)));
        };
        const auto x0=low(start.x,p.x,dx,mip.m_Width),y0=low(start.y,p.y,dy,mip.m_Height);
        const auto x1=high(end.x,p.x,dx,mip.m_Width),y1=high(end.y,p.y,dy,mip.m_Height);
        if(x1<=x0 || y1<=y0) return true;
        const auto needed=std::size_t(x1-x0)*(y1-y0);
        const auto capacity=std::min(state.tiles.size(),((needed+perSheet-1)/perSheet)*perSheet);
        if(state.detail!=key)
        {
            state.tiles={};
            state.detail=key;
        }
        const auto frame=ImGui::GetFrameCount();
        std::span cells(state.tiles.data(),capacity);
        for(auto& cell:cells)
            if(cell.touched>=0 && cell.x>=x0 && cell.x<x1 && cell.y>=y0 && cell.y<y1)
                cell.touched=frame;
        bool ready=true;
        unsigned issued=0;
        if(point) draw.AddCallback(backend.DrawCallback_SetSamplerNearest,nullptr);
        for(unsigned ty=y0;ty<y1;++ty) for(unsigned tx=x0;tx<x1;++tx)
        {
            auto found=std::ranges::find_if(cells,[&](auto& cell){
                return cell.touched==frame && cell.x==tx && cell.y==ty;
            });
            const bool missing=found==cells.end();
            if(missing)
            {
                found=std::ranges::min_element(cells,{},&State::Tile::touched);
                if(issued>=3 || found->touched==frame) {ready=false;continue;}
                ++issued;
            }
            const auto index=static_cast<unsigned>(found-cells.begin());
            auto& sheet=state.pages[index/perSheet];
            const auto x=tile*(index%across),y=tile*((index/across)%across);
            const auto sx=tx*tile,sy=ty*tile;
            const auto w=std::min(tile,mip.m_Width-sx),h=std::min(tile,mip.m_Height-sy);
            if(missing)
            {
                upload(sheet,extent,x,y,sx,sy,w,h,true);
                *found={tx,ty,frame};
            }
            image(sheet,extent,{p.x+sx*dx,p.y+sy*dy},{p.x+(sx+w)*dx,p.y+(sy+h)*dy},x,y,w,h);
        }
        if(point) draw.AddCallback(backend.DrawCallback_SetSamplerLinear,nullptr);
        return ready;
    }

    const EditorThumbnails::Details* EditorThumbnails::Metadata(const EditorAssetEntry& entry) const
    {
        if(!m_State) return nullptr;
        const auto found=m_State->lookup.find(entry.m_Path);
        if(found==m_State->lookup.end()) return nullptr;
        const auto& cell=m_State->entries[found->second];
        return cell.ready || cell.details.failed?&cell.details:nullptr;
    }

    bool EditorThumbnails::Draw(const EditorAssetEntry& entry,ImVec2 pos,ImVec2 size)
    {
        if (!(ImGui::GetIO().BackendFlags & ImGuiBackendFlags_RendererHasTextures) ||
            (entry.m_Type!=AssetType::StaticMesh && entry.m_Type!=AssetType::Texture &&
             entry.m_Type!=AssetType::Material) || entry.m_Path.empty()) return false;
        if(!m_State) m_State=Ant::MakeUnique<State>();
        auto& state=*m_State;
        const int frame=ImGui::GetFrameCount();
        if(const auto found=state.lookup.find(entry.m_Path);found!=state.lookup.end())
        {
            const int i=found->second;
            auto& cell=state.entries[i];
            cell.touched=frame;
            if(!cell.ready) return false;
            const float x=float(i%Columns)*W,y=float(i/Columns)*H;
            const auto uv=[](float u,float v){return ImVec2(u/(W*Columns),v/(H*Rows));};
            const bool sphere=entry.m_Type==AssetType::Material;
            const float aspect=sphere?1.f:cell.aspect;
            const float crop=sphere?(W-H)*.5f:0.f;
            if(!(aspect>0) || size.x<=0 || size.y<=0) return false;
            const float height=std::min(size.y,size.x/aspect),width=height*aspect;
            pos.x+=(size.x-width)*.5f;
            pos.y+=(size.y-height)*.5f;
            ImGui::GetWindowDrawList()->AddImageRounded(state.atlas.GetTexRef(),pos,
                {pos.x+width,pos.y+height},uv(x+crop+.5f,y+.5f),uv(x+W-crop-.5f,y+H-.5f),IM_COL32_WHITE,3);
            return true;
        }
        state.Start();
        const auto candidate=std::ranges::min_element(state.entries,{},&State::Record::touched);
        if(candidate->touched==frame) return false;
        const int oldest=static_cast<int>(candidate-state.entries.begin());
        auto& cell=*candidate;
        if(!cell.file.empty()) state.lookup.erase(cell.file);
        state.lookup.emplace(entry.m_Path,oldest);
        cell={entry.m_Path,state.next++,frame,false};
        {
            std::lock_guard lock(state.mutex);
            std::erase_if(state.queue,[&](const Source& job){return job.slot==oldest;});
            Source job{cell.file,entry.m_Type,cell.version,oldest,state.files};
            state.queue.push_back(std::move(job));
        }
        state.changed.notify_one();
        return false;
    }
}
#endif
