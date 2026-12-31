#include "EditorUI.h"

#if defined(_WIN32)
#include <imgui_internal.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <type_traits>

namespace Ant::Editor::UI
{
    AccentSet AccentColors(int index)
    {
        constexpr auto col=[](unsigned rgb){return IM_COL32(rgb>>16,(rgb>>8)&255,rgb&255,255);};
        constexpr AccentSet styles[]{
            {col(0x559fff),col(0x94cbff),col(0x244e83),col(0x1a69c9),col(0x265fa4),col(0x182f4c)},
            {col(0x37d6bb),col(0x75ecd4),col(0x125c59),col(0x097568),col(0x176e68),col(0x113839)},
            {col(0xaa88ff),col(0xc7aeff),col(0x583793),col(0x7544ce),col(0x6948ab),col(0x372550)},
            {col(0xffaa57),col(0xffc385),col(0x844121),col(0xa84c12),col(0x9b5522),col(0x482a1e)},
            {col(0xf579a6),col(0xffabcd),col(0x863652),col(0xb23a67),col(0x9f3b60),col(0x4b2336)}};
        return styles[std::clamp(index,0,int(std::size(styles))-1)];
    }

    void ApplyTheme(const EditorAppearance& settings)
    {
        constexpr auto solid=[](unsigned rgb){return IM_COL32(rgb>>16,(rgb>>8)&255,rgb&255,255);};
        const bool night=settings.theme==1, contrast=settings.theme==2;
        Canvas=solid(night?0x09101a:contrast?0x050609:0x101216);
        Surface=solid(night?0x172231:contrast?0x13161a:0x22252b);
        Layer=solid(night?0x26394e:contrast?0x282e36:0x30353d);
        Field=solid(night?0x0f1825:contrast?0x070b10:0x171a1f);
        Hover=solid(night?0x344e6b:contrast?0x475769:0x3c4553);
        Border=solid(night?0x32445a:contrast?0x788799:0x383e48);
        Ink=solid(contrast?0xffffff:0xeef2f7);
        Muted=solid(contrast?0xc4cfdf:night?0x9eb4cc:0xa5b0c0);
        Caption=solid(contrast?0xf2f6ff:0xccd5e4);
        Header=solid(night?0x1d2c3e:contrast?0x20252d:0x282c33);
        Strip=solid(night?0x101b29:contrast?0x0e1117:0x191c21);
        DividerInk=solid(night?0x060b12:contrast?0x000000:0x0c0e11);
        Hairline=IM_COL32(255,255,255,contrast?62:21);
        const auto accent=AccentColors(settings.accent);
        Accent=accent.edge;
        PrimaryText=accent.text;
        Selection=accent.base;
        PrimaryButton=accent.button;
        ActiveHover=accent.hover;
        Deep=accent.well;
        auto& s=ImGui::GetStyle();
        s.FrameRounding=4; s.GrabRounding=3; s.TabRounding=5; s.PopupRounding=6;
        s.FramePadding={7,4}; s.WindowPadding={10,8}; s.ItemSpacing={6,4}; s.ItemInnerSpacing={5,4};
        s.ScrollbarRounding=4; s.GrabMinSize=10; s.DisabledAlpha=contrast?.66f:.49f;
        s.WindowMenuButtonPosition=ImGuiDir_Right;
        s.TabBarBorderSize=0; s.DockingSeparatorSize=4; s.TabBarOverlineSize=2;
        s.ScrollbarSize=9; s.TabBorderSize=0; s.WindowBorderSize=1.f; s.IndentSpacing=15;
        auto& c=s.Colors;
        auto col=[](ImU32 x){return ImGui::ColorConvertU32ToFloat4(x);};
        c[ImGuiCol_Text]=col(Ink); c[ImGuiCol_TextDisabled]=col(Muted);
        c[ImGuiCol_WindowBg]=c[ImGuiCol_ChildBg]=col(Surface);
        c[ImGuiCol_PopupBg]=col(Header);
        c[ImGuiCol_ModalWindowDimBg]=col(IM_COL32(5,7,11,156));
        c[ImGuiCol_TitleBg]=c[ImGuiCol_TitleBgActive]=c[ImGuiCol_TitleBgCollapsed]=
            c[ImGuiCol_MenuBarBg]=c[ImGuiCol_DockingEmptyBg]=col(Canvas);
        c[ImGuiCol_Border]=col(Border); c[ImGuiCol_Separator]=col(Border);
        c[ImGuiCol_FrameBg]=col(Field); c[ImGuiCol_FrameBgHovered]=col(Layer);
        c[ImGuiCol_Button]=col(Layer);
        c[ImGuiCol_ButtonHovered]=c[ImGuiCol_FrameBgActive]=c[ImGuiCol_HeaderHovered]=col(Hover);
        c[ImGuiCol_ButtonActive]=c[ImGuiCol_HeaderActive]=c[ImGuiCol_Header]=col(Selection);
        c[ImGuiCol_Tab]=c[ImGuiCol_TabDimmed]=col(Canvas);
        c[ImGuiCol_TabSelected]=c[ImGuiCol_TabDimmedSelected]=col(Surface);
        c[ImGuiCol_TabHovered]=col(Hover);
        c[ImGuiCol_TabSelectedOverline]=c[ImGuiCol_CheckMark]=c[ImGuiCol_SliderGrab]=
            c[ImGuiCol_NavCursor]=c[ImGuiCol_SeparatorActive]=c[ImGuiCol_DragDropTarget]=col(Accent);
        c[ImGuiCol_TabDimmedSelectedOverline]=col(Hover);
        c[ImGuiCol_TextSelectedBg]=c[ImGuiCol_DockingPreview]=col((Accent&~IM_COL32_A_MASK)|IM_COL32(0,0,0,98));
        c[ImGuiCol_SliderGrabActive]=c[ImGuiCol_SeparatorHovered]=col(PrimaryButton);
        c[ImGuiCol_ScrollbarBg]=col(IM_COL32(0,0,0,0));
        c[ImGuiCol_ScrollbarGrab]=col(IM_COL32(91,94,101,210));
        c[ImGuiCol_ScrollbarGrabHovered]=col(Muted);
    }

    ImFont* Strong()
    {
        const auto& fonts=ImGui::GetIO().Fonts->Fonts;
        return fonts.Size>1 ? fonts.back() : ImGui::GetFont();
    }

    void Text(ImDrawList& d, ImVec2 p, float size, ImU32 color, const char* text, bool strong, float maxWidth)
    {
        if (!text || !*text) return;
        auto* font=strong ? Strong() : ImGui::GetFont();
        if (maxWidth>0 && font->CalcTextSizeA(size,FLT_MAX,0,text).x>maxWidth)
        {
            const char* end=nullptr;
            const float dots=font->CalcTextSizeA(size,FLT_MAX,0,"...").x;
            const float width=font->CalcTextSizeA(size,std::max(1.f,maxWidth-dots),0,text,nullptr,&end).x;
            if (end && end>text) d.AddText(font,size,p,color,text,end);
            d.AddText(font,size,{p.x+width,p.y},color,"...");
        }
        else d.AddText(font,size,p,color,text);
    }

    // 20-unit strokes align across all control sizes without an external icon font.
    void Icon(ImDrawList& d, Glyph g, ImVec2 o, float size, ImU32 c)
    {
        const float s=size/20.f, pen=std::max(1.3f,1.66f*s);
        auto p=[&](float x,float y){return ImVec2(o.x+(x-10)*s,o.y+(y-10)*s);};
        auto line=[&](float x,float y,float u,float v){d.AddLine(p(x,y),p(u,v),c,pen);};
        auto box=[&](float x,float y,float u,float v,float r=1.8f){d.AddRect(p(x,y),p(u,v),c,r*s,0,pen);};
        auto ring=[&](float x,float y,float r){d.AddCircle(p(x,y),r*s,c,24,pen);};
        auto dot=[&](float x,float y,float r=1.45f){d.AddCircleFilled(p(x,y),r*s,c,12);};
        auto tri=[&](float x,float y,float u,float v,float a,float b){d.AddTriangleFilled(p(x,y),p(u,v),p(a,b),c);};
        using enum Glyph;
        switch(g)
        {
        case Compare:
            box(2,3,18,17,2);line(10,1,10,19);
            tri(4.2f,10,7.2f,7,7.2f,13);tri(15.8f,10,12.8f,7,12.8f,13);break;
        case Pulse:
            line(1,11,5,11);line(5,11,8,3);line(8,3,12,17);line(12,17,15,8);
            line(15,8,16,11);line(16,11,19,11);break;
        case Package:
            line(2,6,10,2);line(10,2,18,6);line(2,6,10,10);line(10,10,18,6);
            line(2,6,2,14);line(18,6,18,14);line(2,14,10,18);line(18,14,10,18);
            line(10,10,10,18);line(6,4,14,8);line(14,8,14,12);break;
        case Preferences:
            ring(10,10,3);ring(10,10,6.55f);
            for(int i=0;i<8;++i)
            {
                const float a=i*.78539816f;
                const float x=std::cos(a),y=std::sin(a);
                d.AddLine(p(10+x*6.6f,10+y*6.6f),p(10+x*8.9f,10+y*8.9f),c,2.7f*s);
            }
            break;
        case SelectBox:
            line(2,7,2,2);line(2,2,7,2);line(13,2,18,2);line(18,2,18,7);
            line(2,13,2,18);line(2,18,7,18);line(18,13,18,18);line(18,18,13,18);
            dot(10,10,2.35f);break;
        case CameraFrame:
            box(1.5f,5,13.5f,16);line(14,9,18.5f,6);line(18.5f,6,18.5f,15);
            line(18.5f,15,14,12);line(5,2,10,2);ring(7.5f,10.5f,2.6f);break;
        case Timeline:
            box(2,3,18,17,2);line(2,7,18,7);line(7,3,7,7);line(13,3,13,7);
            tri(8,9,8,15,13,12);break;
        case Partition:
            box(2,2,18,18,2);line(11,2,11,18);line(11,10,18,10);break;
        case Stack:
            d.AddQuad(p(1,6),p(10,2),p(19,6),p(10,10),c,pen);
            for(int row:{10,14}){line(2,float(row),10,float(row+4));line(10,float(row+4),18,float(row));}
            break;
        case Orbit:
            ring(10,10,5);d.AddEllipse(p(10,10),{10*s,3.5f*s},c,-.38f,28,pen);dot(17,6);break;
        case Note:
            box(2,2,18,15,3);line(5,15,5,18);line(5,18,9,15);line(6,7,14,7);line(6,10,11,10);break;
        case FolderTree:
            box(2,2,9,7,1);box(11,12,18,17,1);line(5,8,5,14.5f);line(5,14.5f,11,14.5f);break;
        case PinOff:
            line(2,2,18,18);line(8,14,4,18);line(9,3,17,11);line(16,5,12,9);line(4,8,12,16);break;
        case Mode:
            line(3,2,3,7);line(3,2,8,2);line(17,2,12,2);line(17,2,17,7);
            line(3,12,3,17);line(3,17,8,17);
            tri(8,7,10,17,16,11);line(12,12,17,18);break;
        case AddActor:
            d.AddQuad(p(2,5),p(9,1.5f),p(16,5),p(9,8.5f),c,pen);
            line(2,5,2,13);line(2,13,9,16.5f);line(9,8.5f,9,16.5f);line(16,5,16,8);
            line(12,14,19,14);line(15.5f,10.5f,15.5f,17.5f);break;
        case Project:
            box(2,6,18,17);box(7,3,13,6,1);line(2,10,18,10);line(10,10,10,12);break;
        case Drawer:
            line(2,9,4,3);line(4,3,16,3);line(16,3,18,9);
            line(2,9,7,9);line(7,9,8,12);line(8,12,12,12);line(12,12,13,9);line(13,9,18,9);
            line(2,9,2,17);line(2,17,18,17);line(18,17,18,9);break;
        case Console:
            box(1.5f,3,18.5f,17);line(5,7,8,10);line(8,10,5,13);line(10,13,14,13);break;
        case Outliner:case Hierarchy:
            box(2,2,8,7,1);line(5,7,5,15);line(5,10,10,10);line(5,15,10,15);
            box(10,8,18,12,1);box(10,14,18,18,1);break;
        case Inspector:
            box(2,2,18,18);line(2,7,18,7);line(8,7,8,18);line(11,11,15,11);line(11,14,15,14);break;
        case Bookmark:case BookmarkFilled:
            if(g==BookmarkFilled){d.AddRectFilled(p(5,2),p(15,14),c);tri(5,13,10,13,5,18);tri(10,13,15,13,15,18);}
            line(5,2,15,2);line(5,2,5,18);line(15,2,15,18);line(5,18,10,13);line(10,13,15,18);break;
        case UserSettings:
            ring(8,6,3.8f);d.PathArcTo(p(8,18),6,3.141593f,6.283185f,16);d.PathStroke(c,0,pen);
            ring(15,13,2.2f);line(17,13,19,13);line(15,15,15,17);line(15,9,15,11);break;
        case AssetStack:
            box(2,4,10,12,1);box(8,9,18,18,1.5f);line(13,3,17,3);line(17,3,17,6);break;
        case Branch:
            line(5,4,5,14);line(5,11,14,11);line(14,11,14,6);ring(14,4,2);ring(5,16,2);break;
        case Split:
            box(2,3,18,17);line(10,3,10,17);line(2,10,18,10);break;
        case Lens:
            ring(10,10,8);ring(10,10,3);
            for(int k=0;k<6;++k){const float a=k*1.047198f;line(10+std::cos(a)*3,10+std::sin(a)*3,
                10+std::cos(a+.85f)*8,10+std::sin(a+.85f)*8);}break;
        case Ruler:
            box(1,6,19,14,.5f);for(int k=4;k<18;k+=3) line(float(k),6,float(k),k%2?9.f:11.f);break;
        case Filter:
            line(2,4,18,4);line(18,4,12,11);line(12,11,12,16);line(12,16,8,18);line(8,18,8,11);line(8,11,2,4);break;
        case Axis:
            line(6,3,6,14);line(6,14,17,14);line(6,14,2,18);tri(6,1,3,6,9,6);tri(19,14,14,11,14,17);break;
        case Anchor:case Pin:
            line(6,3,17,3);line(8,3,7,10);line(15,3,16,10);line(7,10,4,13);
            line(16,10,19,13);line(4,13,19,13);line(11,13,11,19);break;
        case Locate:
            ring(10,10,6);dot(10,10);line(10,1,10,5);line(10,15,10,19);line(1,10,5,10);line(15,10,19,10);break;
        case Brush:
            line(17,2,6,11);line(17,2,11,13);d.AddCircleFilled(p(7,14),3.6f*s,c);tri(2,18,6,13,9,17);break;
        case GraphNodes:
            box(1,2,7,7,.8f);box(1,13,7,18,.8f);box(13,6,19,14,.8f);
            line(7,4.5f,10,4.5f);line(10,4.5f,10,15.5f);line(7,15.5f,10,15.5f);line(10,10,13,10);break;
        case Sequence:
            box(1,7,19,18,1.6f);
            line(1,7,1,4);line(1,4,18,1);line(18,1,19,4);
            line(6,4,9,6);line(12,3,15,5);
            tri(8,9,8,16,14,12.5f);
            break;
        case Flag:
            line(4,2,4,18);line(4,3,17,3);line(17,3,14,7);line(14,7,17,11);line(17,11,4,11);
            break;
        case PrevKey: line(3,3,3,17);tri(16,3,16,17,6,10);break;
        case NextKey: line(17,3,17,17);tri(4,3,4,17,14,10);break;
        case Mark:
            // Folded A. The two cuts stay open at toolbar size.
            d.AddQuadFilled(p(.3f,17.8f),p(8.8f,1.4f),p(11.4f,6.2f),p(5.5f,17.8f),IM_COL32(108,186,255,255));
            d.AddQuadFilled(p(10.5f,1.4f),p(19.7f,17.8f),p(14.5f,17.8f),p(8.1f,5.4f),IM_COL32(51,126,246,255));
            d.AddTriangleFilled(p(7.4f,17.8f),p(10,12.8f),p(12.7f,17.8f),Ink);
            break;
        case Star:
            for(int k=0;k<10;++k)
            {
                const float a=k*.62831853f-1.570796f;
                const float r=(k%2 ? 4.5f:9.f)*s;
                d.PathLineTo({o.x+r*std::cos(a),o.y+r*std::sin(a)});
            }
            d.PathStroke(c,ImDrawFlags_Closed,pen);
            break;
        case Lock: case Unlock:
            box(4,9,16,18);dot(10,13.5f,1.3f);
            d.AddBezierCubic(p(6,9),p(6,-1),p(14,-1),p(14,g==Lock?9.f:5.f),c,pen,14);break;
        case EyeOff:
            line(2,2,18,18);line(2,10,6,6);line(12,6,15,7);line(15,7,18,10);
            line(18,10,16,12);line(12,15,7,15);line(7,15,2,10); break;
        case LightCone:
            line(3,7,12,2);line(3,7,7,13);line(7,13,16,8);line(12,2,16,8);line(10,12,10,18);line(10,18,18,14);line(18,14,14,10);break;
        case Ball:ring(10,10,8);d.AddEllipse(o,{4*s,8*s},c,.65f,22,pen);
            d.AddBezierCubic(p(2,9),p(7,15),p(14,14),p(18,8),c,pen,13);break;
        case Cylinder:d.AddEllipse(p(10,5),{7*s,3*s},c,0,21,pen);
            line(3,5,3,15);line(17,5,17,15);d.AddBezierCubic(p(3,15),p(3,19),p(17,19),p(17,15),c,pen,14);break;
        case Plane:d.AddQuad(p(1,12),p(8,5),p(19,8),p(12,15),c,pen);break;
        case Pointer:case Compass:ring(10,10,8);tri(5,15,9,8,15,5);line(15,5,11,12);line(11,12,5,15);break;
        case Dots:for(float x:{4.f,10.f,16.f})for(float y:{4.f,10.f,16.f})dot(x,y,1.4f);break;
        case Bolt:line(12,1,4,11);line(4,11,10,11);line(10,11,8,19);line(8,19,16,8);line(16,8,10,8);line(10,8,12,1);break;
        case Pivot:line(5,3,5,15);line(5,15,17,15);line(5,15,13,7);dot(5,15,2.5f);break;
        case Magnet:line(3,2,3,11);line(7,2,7,11);line(13,2,13,11);line(17,2,17,11);
            line(3,2,7,2);line(13,2,17,2);line(3,6,7,6);line(13,6,17,6);
            d.PathArcTo(p(10,11),7*s,0,3.141593f,12);d.PathStroke(c,0,pen);
            d.PathArcTo(p(10,11),3*s,0,3.141593f,12);d.PathStroke(c,0,pen);break;
        case History:ring(11,10,7);line(11,6,11,10);line(11,10,14,12);tri(1,4,3,10,7,6);break;
        case Cube: case Mesh:
            line(2,5.6f,10,1.5f);line(10,1.5f,18,5.6f);line(2,5.6f,2,14.6f);line(18,5.6f,18,14.6f);
            line(2,5.6f,10,10);line(18,5.6f,10,10);line(10,10,10,19);line(2,14.6f,10,19);line(18,14.6f,10,19);
            if(g==Mesh){line(2,5.6f,10,19);line(18,5.6f,10,19);} break;
        case Camera:
            box(1.5f,5,13,15);line(13,9,18,6);line(18,6,18,14);line(18,14,13,11);break;
        case Sun:
            ring(10,10,4);
            for (int i=0;i<8;++i){float a=i*.785398f,x=std::cos(a),y=std::sin(a);line(10+6.8f*x,10+6.8f*y,10+9*x,10+9*y);}break;
        case Sky: case Globe:
            ring(10,10,8);line(2,10,18,10);
            d.AddEllipse(o,{3.35f*s,8*s},c,0,22,pen);break;
        case Bulb:
            ring(10,7.8f,5.8f);line(8,15,12,15);line(9,18,11,18);break;
        case Layers:
            d.AddQuad(p(1,6),p(10,2),p(19,6),p(10,10),c,pen);
            for(float y:{10.f,14.f}){line(1,y,10,y+4);line(10,y+4,19,y);} break;
        case Folder:case FolderOpen:
            line(2,16,2,4);line(2,4,8,4);line(8,4,10,6);line(10,6,18,6);
            line(18,6,18,g==Folder?16.f:8.f);line(2,16,18,16);
            if(g==FolderOpen){line(2,16,5,9);line(5,9,19,9);line(19,9,18,16);}break;
        case Clock: ring(10,10,8);line(10,5,10,10);line(10,10,14,12);break;
        case Panel:box(2,3,18,17);line(12,3,12,17);line(12,10,18,10);break;
        case Scene: case Texture:
            box(2,3,18,17);dot(13.5f,7);line(2,14,7,8);line(7,8,15,17);line(12,13.5f,15,11);line(15,11,18,14);break;
        case Save:box(2,2,18,18);box(6,2,14,8,.5f);box(6,12,14,18,.5f);break;
        case Undo:case Redo:{
            const auto q=[g](float x){return g==Undo ? x:20-x;};
            line(q(2),7,q(7),2.5f);line(q(2),7,q(7),11.5f);line(q(2),7,q(11),7);
            d.AddBezierCubic(p(q(11),7),p(q(18),7),p(q(18),12),p(q(18),16),c,pen,12);break;}
        case Add: case Plus: if(g==Add)box(2,2,18,18,3);line(5,10,15,10);line(10,5,10,15);break;
        case More: for (float x : {4.f,10.f,16.f})dot(x,10);break;
        case Arrow:line(2,10,17,10);line(11,4,17,10);line(11,16,17,10);break;
        case Search:ring(8.5f,8.5f,6);line(13,13,18,18);break;
        case Chevron:line(5,8,10,13);line(10,13,15,8);break;
        case Next:line(8,5,13,10);line(13,10,8,15);break;
        case Grid:for (float y:{2.f,11.5f})for(float x:{2.f,11.5f})box(x,y,x+6.5f,y+6.5f,1);break;
        case List:for(float y:{4.f,10.f,16.f}){dot(3,y);line(7,y,18,y);}break;
        case Import:line(10,1,10,12);line(5,7,10,12);line(15,7,10,12);line(2,12,2,17);line(2,17,18,17);line(18,17,18,12);break;
        case Refresh:case Rotate:
            d.PathArcTo(o,7*s,-1.08f,4.1f,26);d.PathStroke(c,0,pen);tri(7,1,7,7,1,4);break;
        case Play:tri(4,1.5f,18,10,4,18.5f);break;
        case Pause:d.AddRectFilled(p(4,3),p(8,17),c,1);d.AddRectFilled(p(12,3),p(16,17),c,1);break;
        case Step:tri(3,3,14,10,3,17);line(16,3,16,17);break;
        case Stop:d.AddRectFilled(p(3,3),p(17,17),c,2);break;
        case Select:line(3,2,17,10);line(17,10,11,11);line(11,11,8,18);line(8,18,3,2);break;
        case Move:line(1,10,19,10);line(10,1,10,19);tri(10,0,7,5,13,5);tri(10,20,7,15,13,15);tri(0,10,5,7,5,13);tri(20,10,15,7,15,13);break;
        case Scale:box(2,9,11,18,1);line(8,12,18,2);line(11,2,18,2);line(18,2,18,9);break;
        case Snap:box(2,2,18,18,1);for(float n:{7.f,13.f}){line(2,n,18,n);line(n,2,n,18);}break;
        case Settings:
            for(int i=0;i<3;++i){float y=4.f+i*6, x=i%2?13.f:7.f;line(2,y,x-2,y);ring(x,y,2);line(x+2,y,18,y);}break;
        case Eye:d.AddBezierCubic(p(1,10),p(5,1),p(15,1),p(19,10),c,pen);d.AddBezierCubic(p(1,10),p(5,19),p(15,19),p(19,10),c,pen);ring(10,10,3);break;
        case Maximize:case Minimize:case Focus:
            for(int a:{-1,1})for(int b:{-1,1}){float x=10.f+a*7,y=10.f+b*7;
                if(g==Minimize){x-=a*4;y-=b*4;}
                float t=g==Minimize?-4.f:4.f;line(x,y,x-a*t,y);line(x,y,x,y-b*t);}
            if(g==Focus)dot(10,10,2.5f);break;
        case Copy:box(6,6,18,18);line(2,13,2,2);line(2,2,13,2);break;
        case Trash:box(5,5,15,18,1);line(2,5,18,5);line(8,2,12,2);line(8,8,8,15);line(12,8,12,15);break;
        case Rename:d.AddQuad(p(4,12.5f),p(14,2),p(18,6),p(8,16.5f),c,pen);tri(3,17,4,12,9,16);break;
        case Material:ring(10,10,8);d.AddCircleFilled(p(7.5f,7),3*s,c,18);break;
        case File:box(4,2,16,18);line(7,8,13,8);line(7,12,12,12);break;
        case Check:line(2,10,8,16);line(8,16,18,4);break;
        case Close:line(4,4,16,16);line(4,16,16,4);break;
        case Person:ring(10,6,3.5f);d.AddBezierCubic(p(3,18),p(3,9),p(17,9),p(17,18),c,pen);break;
        case Crosshair:ring(10,10,6);line(10,1,10,6);line(10,14,10,19);line(1,10,6,10);line(14,10,19,10);break;
        case Key:ring(6,10,4);line(10,10,19,10);line(17,10,17,14);break;
        }
    }

    bool Tool(const char* id, Glyph glyph, const char* label, const char* hint, Fill fill, float width, float height)
    {
        const bool hasText=label && label[0];
        const float font=ImGui::GetFontSize();
        const float iconSize=std::min(18.f,height-6);
        const float textWidth=hasText ? ImGui::CalcTextSize(label).x : 0.f;
        if(width<=0) width=hasText ? std::ceil(textWidth+iconSize+24) : height+2;
        const auto normal=fill==Fill::Run ? IM_COL32(34,65,49,255) : fill==Fill::Primary ? PrimaryButton : fill==Fill::Danger ? IM_COL32(105,43,54,255) :
                          fill==Fill::Active ? Selection : fill==Fill::Raised ? Layer : IM_COL32(0,0,0,0);
        const auto lit=fill==Fill::Run ? IM_COL32(43,91,62,255) : fill==Fill::Primary ? ActiveHover : fill==Fill::Danger ? IM_COL32(155,59,66,255) : Hover;
        const auto fg=fill==Fill::Run ? IM_COL32(128,241,156,255) :
            fill==Fill::Primary || fill==Fill::Active ? IM_COL32_WHITE : Ink;
        ImGui::PushID(id);
        ImGui::PushStyleColor(ImGuiCol_Button,normal);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered,lit);
        ImGui::PushStyleColor(ImGuiCol_ButtonActive,Selection);
        const bool action=ImGui::Button("##tool",{width,height});
        ImGui::PopStyleColor(3);
        const auto p=ImGui::GetItemRectMin();
        const auto color=ImGui::GetColorU32(fg);
        const float x=p.x+(hasText ? std::max(7.f,(width-textWidth-6-iconSize)*.5f)+iconSize*.5f : width*.5f);
        auto& d=*ImGui::GetWindowDrawList();
        Icon(d,glyph,{x,p.y+height*.5f},iconSize,color);
        if(hasText)
        {
            const float left=x+iconSize*.5f+6;
            Text(d,{left,p.y+(height-font)*.5f},font,color,label,false,std::max(1.f,p.x+width-left-5));
        }
        if(hint && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort | ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s",hint);
        ImGui::PopID();
        return action;
    }

    void Keycap(ImDrawList& d,ImVec2 p,const char* key,float width,ImU32 background)
    {
        d.AddRectFilled(p,{p.x+width,p.y+19},background,4);
        d.AddRect(p,{p.x+width,p.y+19},Hairline,4);
        const auto sw=ImGui::GetFont()->CalcTextSizeA(14.5f,FLT_MAX,0,key).x;
        Text(d,{p.x+(width-sw)*.5f,p.y+1},14.5f,Caption,key);
    }

    bool Action(const char* id,Glyph glyph,const char* label,const char* hint,ImU32 tint,
                Fill fill,float width,bool arrow,float height)
    {
        const bool caption=label && *label;
        const float font=ImGui::GetFontSize();
        const float labelWidth=caption?ImGui::CalcTextSize(label).x:0;
        const float suffix=arrow?17.f:0;
        if(width<=0) width=caption?labelWidth+41+suffix:height+2+suffix;
        const auto normal=fill==Fill::Run ? IM_COL32(28,76,54,255):fill==Fill::Primary ? PrimaryButton:
            fill==Fill::Danger?IM_COL32(95,41,51,255):fill==Fill::Active?Selection:fill==Fill::Raised?Layer:IM_COL32(0,0,0,0);
        const auto hot=fill==Fill::Run?IM_COL32(34,102,69,255):fill==Fill::Danger?IM_COL32(139,54,67,255):
            fill==Fill::Active || fill==Fill::Primary?ActiveHover:Hover;
        ImGui::PushID(id);
        ImGui::PushStyleColor(ImGuiCol_Button,normal);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered,hot);
        ImGui::PushStyleColor(ImGuiCol_ButtonActive,Selection);
        const bool pressed=ImGui::Button("##action",{width,height});
        ImGui::PopStyleColor(3);
        auto& d=*ImGui::GetWindowDrawList();
        const auto p=ImGui::GetItemRectMin(),q=ImGui::GetItemRectMax();
        const bool bright=fill==Fill::Active || fill==Fill::Primary;
        const bool hover=ImGui::IsItemHovered();
        const auto fg=ImGui::GetColorU32(bright || hover?IM_COL32_WHITE:Ink);
        const auto ink=ImGui::GetColorU32(bright?Ink:tint);
        const float x=p.x+(caption?std::max(15.f,(width-labelWidth-suffix-7)*.5f):(width-suffix)*.5f);
        const float y=(p.y+q.y)*.5f;
        if(fill!=Fill::Quiet || hover)
            d.AddRect(p,q,ImGui::GetColorU32(fill==Fill::Active?((Accent&~IM_COL32_A_MASK)|IM_COL32(0,0,0,125)):Hairline),4);
        Icon(d,glyph,{x,y},height<27.f?16.f:18.f,ink);
        if(caption) Text(d,{x+15,y-font*.5f},font,fg,label,fill==Fill::Run,std::max(1.f,q.x-x-19-suffix));
        if(arrow) Icon(d,Glyph::Chevron,{q.x-11,y+1},13,ImGui::GetColorU32(bright?Ink:Muted));
        if(hint && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort|ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s",hint);
        ImGui::PopID();
        return pressed;
    }

    void PaneHeading(Glyph glyph,const char* title,const char* context)
    {
        auto* window=ImGui::GetCurrentWindow();
        if (!window->DockNode || !window->DockNode->IsHiddenTabBar()) return;
        auto& d=*ImGui::GetWindowDrawList();
        const auto p=ImGui::GetCursorScreenPos();
        const float w=ImGui::GetContentRegionAvail().x;
        const auto top=window->Pos.y;
        const auto right=window->Pos.x+window->Size.x;
        const bool active=ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows);
        d.AddRectFilled({window->Pos.x,top},{right,p.y+24},Strip);
        const auto tab=std::min(Strong()->CalcTextSizeA(17,FLT_MAX,0,title).x+59,w*.65f);
        d.AddRectFilled({window->Pos.x+4,top+2},{window->Pos.x+tab, p.y+24},active?Layer:Header,4,ImDrawFlags_RoundCornersTop);
        if(active) d.AddLine({window->Pos.x+8,top+2},{window->Pos.x+tab-4,top+2},Accent,1.6f);
        d.AddLine({window->Pos.x,p.y+24},{right,p.y+24},DividerInk);
        Icon(d,glyph,{p.x+12,p.y+9},17,active?Blue:Caption);
        Text(d,{p.x+28,p.y+1},17,Ink,title,true,w-30);
        if(context && *context && w>220)
        {
            const auto maxWidth=std::min(w-149.f,140.f);
            const auto width=std::min(maxWidth,ImGui::GetFont()->CalcTextSizeA(15,FLT_MAX,0,context).x);
            Text(d,{p.x+w-width-4,p.y},15,Muted,context,false,maxWidth);
        }
        ImGui::Dummy({w,27});
    }

    void Divider(float h)
    {
        auto p=ImGui::GetCursorScreenPos();
        ImGui::GetWindowDrawList()->AddLine({p.x+2,p.y+4},{p.x+2,p.y+h+4},Border);
        ImGui::Dummy({5,h});
    }

    namespace
    {
        template<class T>
        bool ReadableSlider(const char* label,T* value,T minimum,T maximum,const char* format,ImGuiSliderFlags flags)
        {
            if(ImGui::GetCurrentWindow()->SkipItems) return false;
            const float width=ImGui::CalcItemWidth();
            ImGui::PushStyleColor(ImGuiCol_SliderGrab,ImU32(0));
            ImGui::PushStyleColor(ImGuiCol_SliderGrabActive,ImU32(0));
            const auto type=std::is_same_v<T,float>?ImGuiDataType_Float:ImGuiDataType_S32;
            const bool changed=ImGui::SliderScalar(label,type,value,&minimum,&maximum,format,flags);
            ImGui::PopStyleColor(2);
            if(!ImGui::IsItemVisible() || width<11 || maximum<=minimum) return changed;
            // Keep ImGui's drag, keyboard and direct number entry. Move the
            // position marker below the centered label, away from the digits.
            const double low=minimum, high=maximum, v=std::clamp(double(*value),low,high);
            const double ratio=(flags&ImGuiSliderFlags_Logarithmic) && low>0?
                std::log(v/low)/std::log(high/low):(v-low)/(high-low);
            if(!std::isfinite(ratio)) return changed;
            const auto p=ImGui::GetItemRectMin();
            const auto y=ImGui::GetItemRectMax().y;
            const float x=p.x+4+(width-8)*float(ratio);
            auto& draw=*ImGui::GetWindowDrawList();
            const bool hot=ImGui::IsItemActive() || ImGui::IsItemHovered();
            draw.AddRectFilled({p.x+3,y-2},{x,y},ImGui::GetColorU32(hot?Accent:Selection),1);
            draw.AddRectFilled({x-3,y-3},{x+3,y},ImGui::GetColorU32(hot?Ink:PrimaryText),1);
            return changed;
        }
    }

    bool ValueSlider(const char* label,float* value,float minimum,float maximum,const char* format,ImGuiSliderFlags flags)
    {
        return ReadableSlider(label,value,minimum,maximum,format,flags);
    }

    bool ValueSlider(const char* label,int* value,int minimum,int maximum,const char* format,ImGuiSliderFlags flags)
    {
        return ReadableSlider(label,value,minimum,maximum,format,flags);
    }

    bool Search(const char* id,char* buffer,size_t capacity,const char* hint,float width,bool focus)
    {
        ImGui::PushID(id);
        width=std::max(44.f,width);
        const auto p=ImGui::GetCursorScreenPos();
        const float left=width>70?23.f:4.f,right=width>70?22.f:3.f;
        const float height=ImGui::GetFontSize()+8;
        const ImVec2 q{p.x+width,p.y+height};
        auto& draw=*ImGui::GetWindowDrawList();
        draw.AddRectFilled(p,q,ImGui::GetColorU32(Field),5);
        const bool clicked=ImGui::IsWindowHovered() && ImGui::IsMouseClicked(0) &&
            !(ImGui::GetCurrentContext()->CurrentItemFlags & ImGuiItemFlags_Disabled);
        const ImVec2 x{q.x-right,p.y};
        const bool clear=buffer[0] && right>4 && ImGui::IsMouseHoveringRect(x,q);
        const bool erased=clear && clicked;
        if(erased)
        {
            ImGui::ClearActiveID();
            buffer[0]=0;
        }
        ImGui::BeginGroup();
        ImGui::SetCursorScreenPos({p.x+left,p.y});
        ImGui::SetNextItemWidth(width-left-right);
        if(focus || erased || (clicked && ImGui::IsMouseHoveringRect(p,{p.x+left,q.y})))
            ImGui::SetKeyboardFocusHere();
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,{2,4});
        ImGui::PushStyleColor(ImGuiCol_FrameBg,IM_COL32(0,0,0,0));
        const bool changed=ImGui::InputTextWithHint("##search",hint,buffer,capacity,
            ImGuiInputTextFlags_EscapeClearsAll) || erased;
        ImGui::PopStyleColor();
        ImGui::PopStyleVar();
        const bool active=ImGui::IsItemActive();
        if(ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal) && !active && buffer[0] &&
           ImGui::CalcTextSize(buffer).x>width-left-right-4)
            ImGui::SetTooltip("%s",buffer);
        ImGui::SameLine(0,0);
        ImGui::Dummy({right,height});
        ImGui::EndGroup();
        if(left>4) Icon(draw,Glyph::Search,{p.x+12,(p.y+q.y)*.5f},15,active?PrimaryText:Muted);
        if(buffer[0] && right>4)
            Icon(draw,Glyph::Close,{q.x-11,(p.y+q.y)*.5f},13,clear?Ink:Muted);
        draw.AddRect(p,q,active?Accent:ImGui::IsMouseHoveringRect(p,q)?Border:Hairline,5);
        ImGui::PopID();
        return changed;
    }
}
#endif
