#include "EditorViewportComparison.h"

#if defined(_WIN32)
#include "DebugUIFrame.h"
#include "EditorContext.h"
#include "EditorUI.h"

#include <algorithm>
#include <cmath>

namespace Ant::Editor
{
    namespace
    {
        using namespace UI;
        using Request=EditorComparison::Request;
        bool Enabled(EditorContext& context,const DebugUI::DebugUIFrameContext& frame,ImVec2 size)
        {
            const auto& state=context.m_Comparison;
            return state.visible && state.frame && frame.m_ReferenceFrame==state.frame &&
                !context.IsPlaying() && !context.Timeline().Output() &&
                frame.m_ReferenceImage.m_TextureView && frame.m_ImageRenderer && size.x>=140 && size.y>=96;
        }

        void Label(ImDrawList& d,ImVec2 position,const std::string& text,ImU32 tint,float space)
        {
            if(space<55) return;
            const auto width=std::min(space,Strong()->CalcTextSizeA(15.f,FLT_MAX,0,text.c_str()).x+32);
            d.AddRectFilled(position,{position.x+width,position.y+24},IM_COL32(15,19,25,233),5);
            d.AddCircleFilled({position.x+11,position.y+12},3,tint);
            Text(d,{position.x+21,position.y+4},15,Ink,text.c_str(),true,width-26);
        }
    }

    void ComparisonMenu(EditorContext& context)
    {
        auto& state=context.m_Comparison;
        if(ImGui::MenuItem(!state.frame?"Capture reference":state.visible?"Hide comparison":"Show comparison","F8"))
            state.Toggle();
        if(ImGui::MenuItem("Replace reference","Ctrl+F8",false,state.frame!=0)) state.pending=Request::Capture;
        if(ImGui::MenuItem("Discard reference","Shift+F8",false,state.frame!=0)) state.pending=Request::Discard;
    }

    bool ComparisonInput(EditorContext& context,const DebugUI::DebugUIFrameContext& frame,ImVec2 origin,ImVec2 size)
    {
        auto& state=context.m_Comparison;
        if(!ImGui::GetIO().WantTextInput && !context.IsPlaying() && !context.Timeline().Output() &&
           !ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup))
        {
            if(ImGui::Shortcut(ImGuiKey_F8,ImGuiInputFlags_RouteGlobal)) state.Toggle();
            if(ImGui::Shortcut(ImGuiMod_Ctrl|ImGuiKey_F8,ImGuiInputFlags_RouteGlobal)) state.pending=Request::Capture;
            if(ImGui::Shortcut(ImGuiMod_Shift|ImGuiKey_F8,ImGuiInputFlags_RouteGlobal)) state.pending=Request::Discard;
        }
        if(!Enabled(context,frame,size))
        {
            state.dragging=false;
            return false;
        }
        const auto mouse=ImGui::GetMousePos();
        const float x=mouse.x-origin.x,y=mouse.y-origin.y;
        const bool inside=x>=0 && y>=0 && x<size.x && y<size.y;
        const auto coordinate=state.horizontal?y:x;
        const auto extent=state.horizontal?size.y:size.x;
        const auto along=state.horizontal?x:y;
        const auto centre=(state.horizontal?size.x:size.y)*.5f;
        const bool over=inside && ImGui::IsWindowHovered() && !ImGui::IsAnyItemActive();
        const bool handle=std::abs(coordinate-extent*state.split)<(std::abs(along-centre)<16?15.f:5.f);
        if(!ImGui::IsMouseDown(ImGuiMouseButton_Left)) state.dragging=false;
        if(over && handle && !context.GetDocument().IsTransactionActive())
        {
            if(ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) state.split=.5f;
            else if(ImGui::IsMouseClicked(ImGuiMouseButton_Left)) state.dragging=true;
        }
        if(state.dragging)
            state.split=std::clamp(coordinate/extent,.04f,.96f);
        if((over && handle) || state.dragging)
            ImGui::SetMouseCursor(state.horizontal?ImGuiMouseCursor_ResizeNS:ImGuiMouseCursor_ResizeEW);
        const bool frozen=inside && ((coordinate<extent*state.split)!=state.swap);
        const bool buttons=inside && x>=size.x-147 && y>=size.y-44;
        return frozen || buttons || (inside && handle) || state.dragging;
    }

    void DrawComparison(EditorContext& context,const DebugUI::DebugUIFrameContext& frame,ImVec2 p,ImVec2 size)
    {
        if(!Enabled(context,frame,size)) return;
        auto& state=context.m_Comparison;
        const auto& image=frame.m_ReferenceImage;
        if(image.m_Width<=0 || image.m_Height<=0) return;
        const ImVec2 q{p.x+size.x,p.y+size.y};
        ImVec2 low=p,high=q;
        const float x=std::round(p.x+size.x*state.split);
        const float y=std::round(p.y+size.y*state.split);
        if(state.horizontal) (state.swap?low.y:high.y)=y;
        else (state.swap?low.x:high.x)=x;

        const auto restore=ImGui::GetCursorScreenPos();
        auto& draw=*ImGui::GetWindowDrawList();
        draw.PushClipRect(low,high,true);
        draw.AddRectFilled(p,q,Canvas);
        const float scale=std::min(size.x/image.m_Width,size.y/image.m_Height);
        const float width=image.m_Width*scale,height=image.m_Height*scale;
        ImGui::SetCursorScreenPos({p.x+.5f*(size.x-width),p.y+.5f*(size.y-height)});
        ImGui::SetNextItemAllowOverlap();
        const bool displayed=frame.m_ImageRenderer->DrawImage(image,width,height);
        draw.PopClipRect();
        if(!displayed)
        {
            state.visible=false;
            context.m_CaptureError="Reference is unavailable";
            ImGui::SetCursorScreenPos(restore);
            return;
        }

        draw.PushClipRect(p,q,true);
        const auto a=state.horizontal?ImVec2(p.x,y):ImVec2(x,p.y);
        const auto b=state.horizontal?ImVec2(q.x,y):ImVec2(x,q.y);
        const ImVec2 h{(a.x+b.x)*.5f,(a.y+b.y)*.5f};
        draw.AddLine(a,b,IM_COL32(0,0,0,170),4);
        draw.AddLine(a,b,Ink,1.5f);
        draw.AddCircleFilled(h,14,state.dragging?Selection:Strip);
        draw.AddCircle(h,14,Ink,28,1.2f);
        for(const auto sign:{-1.f,1.f})
        {
            const auto point=[&](float offset,float side){
                return state.horizontal ? ImVec2(h.x+side,h.y+offset*sign):ImVec2(h.x+offset*sign,h.y+side);
            };
            draw.AddTriangleFilled(point(8,0),point(3,-4),point(3,4),Ink);
        }

        const auto head=std::min(62.f,size.y*.25f);
        const std::string saved=state.label.empty()?"A   Reference":"A   "+state.label;
        const auto live=context.GetLightingPreview().m_Preset;
        const auto label=[&](bool other,ImVec2 pos,float space){
            const bool fixed=other==state.swap;
            Label(draw,pos,fixed?saved:context.IsInspectingAsset() || live.empty()?"B   Live":"B   "+live,
                  fixed?Blue:Lime,space);
        };
        if(state.horizontal)
        {
            if(y>p.y+head+28) label(false,{p.x+12,p.y+head},size.x-24);
            if(y+36<q.y) label(true,{p.x+12,y+10},size.x-24);
        }
        else
        {
            label(false,{p.x+12,p.y+head},x-p.x-23);
            label(true,{x+12,p.y+head},q.x-x-23);
        }
        draw.PopClipRect();

        ImGui::SetCursorScreenPos({q.x-140,q.y-36});
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,{3,2});
        if(Action("split-orientation",Glyph::Split,nullptr,"Change split direction",Caption,Fill::Raised,29,false,26))
        {
            state.horizontal=!state.horizontal;
            state.split=.5f;
        }
        ImGui::SameLine();
        if(Action("swap-reference",Glyph::Rotate,nullptr,"Swap sides",Caption,Fill::Raised,29,false,26))
            state.swap=!state.swap;
        ImGui::SameLine();
        if(Action("replace-reference",Glyph::Camera,nullptr,"Replace with live frame   Ctrl+F8",Blue,Fill::Raised,29,false,26))
            state.pending=Request::Capture;
        ImGui::SameLine();
        if(Action("hide-reference",Glyph::Close,nullptr,"Hide comparison   F8",Caption,Fill::Raised,29,false,26))
            state.visible=false;
        ImGui::PopStyleVar();
        ImGui::SetCursorScreenPos(restore);
    }
}
#endif
