#include "EditorTextureInspector.h"
#include "EditorImGuiTrace.h"
#include "Math/Float16.h"
#include "EditorUI.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

namespace Ant::Editor
{
    PixelProbe ReadPixel(const Asset::TextureMip& mip,unsigned stride,unsigned x,unsigned y)
    {
        if((stride!=4 && stride!=8) || x>=mip.m_Width || y>=mip.m_Height) return {};
        const auto offset=std::uint64_t(y)*mip.m_RowPitchInBytes+std::uint64_t(x)*stride;
        if(offset>mip.m_Pixels.size() || stride>mip.m_Pixels.size()-offset) return {};
        const auto* pixel=mip.m_Pixels.data()+offset;
        PixelProbe out{x,y};
        for(int c=0;c<4;++c)
        {
            if(stride==4) out.values[c]=pixel[c]*(1.f/255.f);
            else out.values[c]=Math::Float16::FromBits(std::uint16_t(pixel[c*2]|(pixel[c*2+1]<<8))).ToFloat();
        }
        return out;
    }

    void PixelDistribution::Measure(const Asset::TextureMip& mip,unsigned stride)
    {
        histogram={};
        samples=0;
        low.fill(std::numeric_limits<float>::max());
        high.fill(std::numeric_limits<float>::lowest());
        // Stratified sample capped at 256 x 256. Read exact source pixels,
        // never the reduced preview atlas or its checkerboard background.
        const auto w=std::min(256u,mip.m_Width),h=std::min(256u,mip.m_Height);
        for(unsigned y=0;y<h;++y) for(unsigned x=0;x<w;++x)
        {
            const auto u=unsigned(std::uint64_t(x*2+1)*mip.m_Width/(2*w));
            const auto v=unsigned(std::uint64_t(y*2+1)*mip.m_Height/(2*h));
            const auto pixel=ReadPixel(mip,stride,u,v);
            ++samples;
            for(int c=0;c<4;++c)
            {
                const auto value=pixel.values[c];
                low[c]=std::min(low[c],value);
                high[c]=std::max(high[c],value);
                // HDR uses the range -8 .. +8 EV, with outliers in end bins.
                const float t=stride==8 && c!=3?(std::log2(std::max(value,1.f/256.f))+8)/16:value;
                ++histogram[c][std::min(Bins-1,unsigned(std::clamp(t,0.f,1.f)*Bins))];
            }
        }
    }

#if defined(_WIN32)
    namespace
    {
        using namespace UI;
        constexpr ImU32 Colors[]{Red,Lime,Blue,IM_COL32(200,206,220,255)};
        constexpr const char* Labels[]{"R","G","B","A"};
        ImU32 Swatch(const PixelProbe& p,bool hdr)
        {
            const auto display=[&](int i){
                const auto value=std::max(0.f,p.values[i]);
                return hdr?std::sqrt(value/(value+1.f)):std::min(1.f,value);
            };
            return ImGui::ColorConvertFloat4ToU32({display(0),display(1),display(2),1.f});
        }
    }

    void EditorTextureInspector::SetLevel(int next)
    {
        if(level==next) return;
        level=next;
        pinned=false;
        measured=-1;
        pan={};
    }

    void EditorTextureInspector::Toolbar(bool keys,bool compact)
    {
        constexpr ImGuiKey hotkeys[]{ImGuiKey_0,ImGuiKey_R,ImGuiKey_G,ImGuiKey_B,ImGuiKey_A};
        for(int c=0;c<=4;++c)
        {
            ImGui::PushID(c);
            const bool active=channel==c;
            const auto width=c==0?45.f:27.f;
            const auto a=ImGui::GetCursorScreenPos();
            if(ImGui::InvisibleButton("##channel",{width,28},ImGuiButtonFlags_EnableNav) ||
                (keys && !ImGui::GetIO().KeyMods && ImGui::IsKeyPressed(hotkeys[c],false)))
                channel=active?0:c;
            auto& d=*ImGui::GetWindowDrawList();
            d.AddRectFilled(a,{a.x+width,a.y+28},active?Selection:ImGui::IsItemHovered()?Hover:Field,4);
            Text(d,{a.x+9,a.y+5},16,c?Colors[c-1]:Ink,c?Labels[c-1]:"RGB",true);
            ImGui::SetItemTooltip("%s",c?"Isolate channel    R / G / B / A":"Color    0");
            ImGui::PopID();
            ImGui::SameLine();
        }
        if(Tool("one",Glyph::Focus,compact?nullptr:"1:1","One source pixel per screen pixel    1",
            std::abs(magnification-1)<.001f?Fill::Active:Fill::Quiet,compact?30.f:62.f,28) ||
            (keys && !ImGui::GetIO().KeyMods && ImGui::IsKeyPressed(ImGuiKey_1,false))) native=true;
        ImGui::SameLine();
        if(Action("grid",Glyph::Grid,nullptr,"Pixel grid at high zoom",grid?PrimaryText:Muted,
            grid?Fill::Active:Fill::Quiet,28,false,28)) grid=!grid;
        ImGui::SameLine();
    }

    void EditorTextureInspector::Crosshair(const Asset::TextureAsset& tex,ImVec2 origin,ImVec2 size,bool hover)
    {
        const auto& mip=tex.GetMips()[level];
        auto& d=*ImGui::GetWindowDrawList();
        const auto mouse=ImGui::GetMousePos();
        const float dx=size.x/mip.m_Width,dy=size.y/mip.m_Height;
        if(dx<=0 || dy<=0) return;
        const bool inside=mouse.x>=origin.x && mouse.y>=origin.y &&
            mouse.x<origin.x+size.x && mouse.y<origin.y+size.y;
        if(measured!=level && !pinned){probeX=mip.m_Width/2;probeY=mip.m_Height/2;}
        if(hover && inside)
        {
            const auto x=std::min(unsigned((mouse.x-origin.x)/dx),mip.m_Width-1);
            const auto y=std::min(unsigned((mouse.y-origin.y)/dy),mip.m_Height-1);
            const bool clicked=ImGui::GetIO().KeyCtrl && ImGui::IsMouseClicked(0);
            if(!pinned || clicked) { probeX=x;probeY=y; }
            if(clicked) pinned=true;
            if(ImGui::GetIO().KeyCtrl) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            const auto raw=ReadPixel(mip,tex.GetBytesPerPixel(),x,y);
            ImGui::SetItemTooltip("%u, %u      %.4g  %.4g  %.4g  %.4g\nCtrl+click to pin",x,y,
                raw.values[0],raw.values[1],raw.values[2],raw.values[3]);
        }
        d.PushClipRect(origin,{origin.x+size.x,origin.y+size.y},true);
        if(grid && dx>=9 && dy>=9)
        {
            const auto a=d.GetClipRectMin(),b=d.GetClipRectMax();
            for(float x=origin.x+std::ceil((a.x-origin.x)/dx)*dx;x<b.x;x+=dx)
                d.AddLine({x,a.y},{x,b.y},IM_COL32(29,39,50,91));
            for(float y=origin.y+std::ceil((a.y-origin.y)/dy)*dy;y<b.y;y+=dy)
                d.AddLine({a.x,y},{b.x,y},IM_COL32(29,39,50,91));
        }
        if(pinned)
        {
            const ImVec2 c{origin.x+(probeX+.5f)*dx,origin.y+(probeY+.5f)*dy};
            const float r=std::max(7.f,dx*.52f);
            d.AddRect({c.x-r-1,c.y-r-1},{c.x+r+1,c.y+r+1},IM_COL32_BLACK,2.f,3.f);
            d.AddRect({c.x-r,c.y-r},{c.x+r,c.y+r},Amber,2.f,1.5f);
        }
        d.PopClipRect();
    }

    void EditorTextureInspector::Inspect(const Asset::TextureAsset& tex,float& exposure)
    {
        const auto& mip=tex.GetMips()[level];
        const bool hdr=tex.GetBytesPerPixel()==8;
        const bool changed=measured!=level;
        if(changed)
        {
            measured=level;
            distribution.Measure(mip,tex.GetBytesPerPixel());
        }
        probeX=std::min(probeX,mip.m_Width-1);
        probeY=std::min(probeY,mip.m_Height-1);
        const auto get=[&](int x,int y){
            return ReadPixel(mip,tex.GetBytesPerPixel(),unsigned(std::clamp(x,0,int(mip.m_Width)-1)),
                unsigned(std::clamp(y,0,int(mip.m_Height)-1)));
        };
        const auto width=ImGui::GetContentRegionAvail().x;
        auto& draw=*ImGui::GetWindowDrawList();
        ImGui::SeparatorText("Pixel inspector");
        auto pixel=get(int(probeX),int(probeY));
        const auto p=ImGui::GetCursorScreenPos();
        const auto a=[&](float x,float y){return ImVec2{p.x+x,p.y+y};};
        draw.AddRectFilled(p,a(width,106),Field,5);
        constexpr int r=4;
        for(int y=-r;y<=r;++y) for(int x=-r;x<=r;++x)
        {
            const int sx=int(probeX)+x,sy=int(probeY)+y;
            if(sx<0 || sy<0 || sx>=int(mip.m_Width) || sy>=int(mip.m_Height)) continue;
            const float dx=8+(x+r)*10.f,dy=8+(y+r)*10.f;
            draw.AddRectFilled(a(dx,dy),a(dx+10,dy+10),Swatch(get(sx,sy),hdr));
        }
        draw.AddRect(a(46,46),a(60,60),IM_COL32_BLACK,1.f,2.f);
        draw.AddRect(a(47,47),a(59,59),IM_COL32_WHITE,1);
        char text[132];
        std::snprintf(text,sizeof(text),"%u , %u",probeX,probeY);
        Text(draw,a(108,8),16,Ink,text,true,width-141);
        if(pinned) Icon(draw,Glyph::Pin,a(width-16,16),15,Amber);
        for(int c=0;c<4;++c)
        {
            const float y=29+c*17.5f;
            Text(draw,a(108,y),15,Colors[c],Labels[c],true);
            std::snprintf(text,sizeof(text),"%.5g",pixel.values[c]);
            Text(draw,a(128,y),15,Ink,text,false,71);
            if(width>245)
            {
                draw.AddRectFilled(a(204,y+7),a(width-12,y+11),Layer,2);
                draw.AddRectFilled(a(204,y+7),a(204+(width-216)*std::clamp(pixel.values[c],0.f,1.f),y+11),Colors[c],2);
            }
        }
        ImGui::Dummy({width,106});
        ImGuiTrace::TraceLastItem("Studio","Probe",pinned?"Pinned":"Live");
        if(Action("pin",pinned?Glyph::PinOff:Glyph::Pin,pinned?"Unpin":"Pin","Ctrl+click in the texture to pin a pixel",
            pinned?Amber:Caption,Fill::Raised,76,false,25)) pinned=!pinned;
        ImGui::SameLine();
        if(Action("copy",Glyph::Copy,"Copy","Copy source color",Caption,Fill::Raised,78,false,25))
        {
            std::snprintf(text,sizeof(text),"Color(%.9g, %.9g, %.9g, %.9g)",
                pixel.values[0],pixel.values[1],pixel.values[2],pixel.values[3]);
            ImGui::SetClipboardText(text);
        }
        if(!hdr && width>259)
        {
            std::snprintf(text,sizeof(text),"#%02X%02X%02X%02X",unsigned(pixel.values[0]*255+.5f),
                unsigned(pixel.values[1]*255+.5f),unsigned(pixel.values[2]*255+.5f),unsigned(pixel.values[3]*255+.5f));
            ImGui::SameLine(); ImGui::TextDisabled("%s",text);
        }
        ImGui::SeparatorText("Histogram");
        const auto chart=ImGui::GetCursorScreenPos();
        const auto at=[&](float x,float y){return ImVec2{chart.x+x,chart.y+y};};
        constexpr float height=87;
        draw.AddRectFilled(chart,at(width,height),Field,5);
        for(int i=1;i<4;++i)
        {
            const auto x=width*i/4.f;
            draw.AddLine(at(x,3),at(x,height-3),Hairline);
        }
        unsigned peak=1;
        const int begin=channel?channel-1:0,limit=channel?channel:3;
        for(int c=begin;c<limit;++c)
            for(auto amount:distribution.histogram[c]) peak=std::max(peak,amount);
        const auto step=(width-12)/PixelDistribution::Bins;
        for(int c=begin;c<limit;++c)
        {
            std::array<ImVec2,PixelDistribution::Bins> points;
            for(unsigned i=0;i<points.size();++i)
            {
                const float h=std::log1p(float(distribution.histogram[c][i]))/std::log1p(float(peak));
                const float x=6+(i+.5f)*step;
                points[i]=at(x,height-5-(height-12)*h);
                draw.AddLine(at(x,height-5),points[i],(Colors[c]&~IM_COL32_A_MASK)|(54u<<IM_COL32_A_SHIFT),step);
            }
            draw.AddPolyline(points.data(),int(points.size()),Colors[c],0,1.25f);
        }
        ImGui::Dummy({width,height});
        ImGui::SetItemTooltip("Sampled range     R %.4g .. %.4g     G %.4g .. %.4g\nB %.4g .. %.4g     A %.4g .. %.4g",
            distribution.low[0],distribution.high[0],distribution.low[1],distribution.high[1],
            distribution.low[2],distribution.high[2],distribution.low[3],distribution.high[3]);
        ImGui::TextDisabled("%u samples    /    %s",distribution.samples,hdr && channel!=4?"-8 to +8 EV":"0 to 1");
        ImGui::SeparatorText("Display");
        ImGui::SetNextItemWidth(-1);
        UI::ValueSlider("##gain",&exposure,-6,6,"Exposure   %.2f EV",ImGuiSliderFlags_AlwaysClamp);
        ImGui::BeginDisabled(channel!=0);
        ImGui::Checkbox("Show transparency",&alpha);
        ImGui::EndDisabled();
        ImGui::TextDisabled("Measurements use unmodified pixels.");
    }
#endif
}
