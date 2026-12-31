#pragma once
#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cfloat>

namespace Ant::D3D12::ImGuiDisplay
{
    // The Win32 backend and pending OS messages always use client pixels.
    // The editor uses ImGui layout units. Keep queued (including deferred)
    // input events in native units outside ImGui::NewFrame.
    inline bool Valid(ImVec2 point) noexcept
    {
        return point.x>-FLT_MAX*.5f && point.y>-FLT_MAX*.5f;
    }

    inline float PreviousScale() noexcept
    {
        const auto& g=*ImGui::GetCurrentContext();
        // Single-viewport Win32 builds may leave the per-viewport override
        // at zero. The draw data records the effective density that was used.
        if(!g.Viewports.empty())
        {
            const auto* draw=g.Viewports[0]->DrawData;
            if(draw && draw->Valid && draw->FramebufferScale.x>0) return draw->FramebufferScale.x;
        }
        return g.IO.DisplayFramebufferScale.x>0?g.IO.DisplayFramebufferScale.x:1.f;
    }

    struct NativePointer
    {
        ImGuiIO& io=ImGui::GetIO();
        const ImVec2 position=io.MousePos;
        NativePointer()
        {
            const float scale=PreviousScale();
            if(scale!=1.f && Valid(position))
                io.MousePos={position.x*scale,position.y*scale};
        }
        ~NativePointer(){io.MousePos=position;}
    };

    inline float Fit(float requested,ImVec2 pixels) noexcept
    {
        if(!std::isfinite(requested) || requested<=0) return 1.f;
        // Keep a usable desktop even if the window is moved to a smaller
        // monitor. Quantization bounds the number of rasterizer densities.
        const float fit=std::max(1.f,std::min(pixels.x/800.f,pixels.y/480.f));
        const float limit=std::min(2.f,std::floor(fit*20.f)/20.f);
        return std::clamp(requested,.85f,limit);
    }

    inline void ConvertEvents(ImGuiContext& context,float scale,bool toNative)
    {
        if(scale==1.f) return;
        for(auto& event:context.InputEventsQueue)
        {
            if(event.Type!=ImGuiInputEventType_MousePos) continue;
            auto& p=event.MousePos;
            if(!Valid({p.PosX,p.PosY})) continue;
            if(toNative)
            {
                // ImGuiIO::AddMousePosEvent rounds the native positions to
                // integer pixels. Recover those exact coordinates on a deferred event.
                p.PosX=std::round(p.PosX*scale);
                p.PosY=std::round(p.PosY*scale);
            }
            else
            {
                p.PosX/=scale;
                p.PosY/=scale;
            }
        }
    }

    inline void NewFrame()
    {
        auto& context=*ImGui::GetCurrentContext();
        auto& io=context.IO;
        const float old=PreviousScale();
        const float scale=Fit(io.DisplayFramebufferScale.x,io.DisplaySize);
        io.DisplayFramebufferScale={scale,scale};
        io.DisplaySize={io.DisplaySize.x/scale,io.DisplaySize.y/scale};
        if(old!=scale && old>0)
        {
            const auto convert=[=](ImVec2& v){
                if(Valid(v)) v={v.x*old/scale,v.y*old/scale};
            };
            convert(io.MousePos);
            convert(io.MousePosPrev);
            for(auto& point:io.MouseClickedPos) convert(point);
        }
        ConvertEvents(context,scale,false);
        ImGui::NewFrame();
        ConvertEvents(context,scale,true);
    }
}
