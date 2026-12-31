#include "EditorSequencePanel.h"
#if defined(_WIN32)
#include "EditorContext.h"
#include "EditorSceneDialogs.h"
#include "EditorUI.h"
#include "EditorImGuiTrace.h"
#include "Actor.h"
#include <imgui_internal.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

namespace Ant::Editor
{
    namespace
    {
        using namespace UI;
        using namespace Render;
        using Blend=SequenceInterpolation;
        constexpr const char* Title="Sequence##Timeline";
        constexpr ImU32 Playhead=IM_COL32(255,101,103,255);
        constexpr ImU32 Film=IM_COL32(18,20,23,255);
        constexpr ImU32 Grid=IM_COL32(53,56,62,255);
        constexpr ImU32 TrackColor[]={IM_COL32(81,178,255,255),IM_COL32(88,207,180,255),
            IM_COL32(252,187,92,255),IM_COL32(184,153,255,255)};
        bool Valid(const LevelSequence& clip,int row)
        {
            return row>=0 && row<int(clip.m_Tracks.size());
        }
        const SequenceKey* At(const LevelSequence& clip,int row,int frame)
        {
            if(!Valid(clip,row)) return nullptr;
            const auto& keys=clip.m_Tracks[row].m_Keys;
            auto key=std::ranges::lower_bound(keys,frame,{},&SequenceKey::m_Frame);
            return key!=keys.end() && key->m_Frame==frame ? &*key : nullptr;
        }
        void Diamond(ImDrawList& draw,ImVec2 p,float w,ImU32 color)
        {
            draw.AddQuadFilled({p.x-w,p.y},{p.x,p.y-w},{p.x+w,p.y},{p.x,p.y+w},color);
        }
        void KeyShape(ImDrawList& draw,ImVec2 p,Blend type,bool selected,ImU32 color)
        {
            if(type==Blend::Hold)
            {
                draw.AddRectFilled({p.x-6,p.y-6},{p.x+6,p.y+6},Canvas,1);
                draw.AddRectFilled({p.x-4,p.y-4},{p.x+4,p.y+4},color,1);
            }
            else if(type==Blend::Linear)
            {
                draw.AddCircleFilled(p,6,Canvas,16);
                draw.AddCircleFilled(p,4.5f,color,16);
            }
            else
            {
                Diamond(draw,p,8,Canvas);
                Diamond(draw,p,6,color);
            }
            if(selected) draw.AddCircle(p,10.f,Ink,24,1.2f);
        }
        void Time(char* text,std::size_t length,int frame,int rate)
        {
            std::snprintf(text,length,"%02d:%02d:%02d",frame/rate/60,(frame/rate)%60,frame%rate);
        }
    }

    namespace
    {
        std::array<double,3> Channels(const SequenceKey& key,int channel)
        {
            const auto& pose=key.m_Pose;
            if(channel==1)
            {
                const auto rot=pose.GetRotation().ToRotator();
                return {rot.Roll(),rot.Pitch(),rot.Yaw()};
            }
            if(channel==3) return {key.m_Fov,key.m_Fov,key.m_Fov};
            const auto value=channel==0?pose.GetLocation():pose.GetScale();
            return {value.X(),value.Y(),value.Z()};
        }
    }

    void DrawSequenceDetails(EditorContext& context,EditorSceneDialogs& dialogs)
    {
        auto& session=context.Timeline();
        if(ImGui::Begin("Inspector"))
        {
            using namespace UI;
            const auto& clip=session.Data();
            PaneHeading(Glyph::Sequence,"Sequence","Preview");
            if(!clip.m_Tracks.empty())
            {
                int& row=dialogs.m_SequenceRow;
                row=std::clamp(row,0,int(clip.m_Tracks.size())-1);
                const auto& track=clip.m_Tracks[row];
                const auto sample=track.Sample(session.Frame());
                const auto p=ImGui::GetCursorScreenPos();
                const auto w=ImGui::GetContentRegionAvail().x;
                auto& d=*ImGui::GetWindowDrawList();
                Icon(d,track.IsCamera()?Glyph::Camera:Glyph::Cube,{p.x+12,p.y+13},18,Violet);
                Text(d,{p.x+29,p.y+3},19,Ink,track.m_Name.c_str(),true,std::max(36.f,w-124));
                ImGui::Dummy({w,27});
                if(sample)
                {
                    ImGui::SameLine();
                    ImGui::SetCursorScreenPos({p.x+w-86,p.y});
                    const bool keyed=At(clip,row,session.Current())!=nullptr;
                    if(Tool("KeyPose",keyed?Glyph::Rename:Glyph::Plus,keyed?"Edit key":"Key",
                            "Edit the sampled transform as a key",Fill::Raised,86,26))
                        dialogs.m_EditSequencePose=true;
                    const bool shallow=ImGui::GetWindowHeight()<238.f;
                    if(dialogs.m_CurveChannel==3 && !track.IsCamera()) dialogs.m_CurveChannel=0;
                    if(dialogs.m_CurveChannel==2 && track.IsCamera()) dialogs.m_CurveChannel=0;
                    const char* groups[]={"Position","Rotation","Scale","Lens"};
                    int& channel=dialogs.m_CurveChannel;
                    if(!shallow)
                    {
                        ImGui::SetNextItemWidth(std::max(72.f,w*.5f));
                        if(ImGui::BeginCombo("##Curve",groups[channel]))
                        {
                            for(int i=0;i<4;++i)
                            {
                                if((i==2 && track.IsCamera()) || (i==3 && !track.IsCamera())) continue;
                                if(ImGui::Selectable(groups[i],i==channel)) channel=i;
                            }
                            ImGui::EndCombo();
                        }
                        ImGui::SameLine();
                        ImGui::AlignTextToFramePadding();
                        ImGui::TextDisabled("%d keys",int(track.m_Keys.size()));
                    }
                    const int n=channel==3?1:3;
                    std::array<std::array<double,3>,193> points{};
                    double lo=1.e30,hi=-1.e30;
                    for(int k=0;k<=192;++k)
                    {
                        auto& point=points[k];
                        point=Channels(*track.Sample(clip.m_LastFrame*k/192.),channel);
                        for(int i=0;i<n;++i){lo=std::min(lo,point[i]);hi=std::max(hi,point[i]);}
                    }
                    if(hi-lo<1.e-6){lo-=1;hi+=1;}
                    const auto start=ImGui::GetCursorScreenPos();
                    const float height=shallow?54.f:std::clamp(ImGui::GetContentRegionAvail().y-105,76.f,175.f);
                    const auto value=Channels(*sample,channel);
                    constexpr ImU32 colors[]={Red,Lime,Blue};
                    const auto px=[&](double frame){return start.x+6+float(frame/clip.m_LastFrame)*(w-12);};
                    const auto py=[&](double v){return start.y+8+(height-16)*float((hi-v)/(hi-lo));};
                    const auto color=[&](int axis){return n==1?Violet:colors[axis];};
                    ImGui::InvisibleButton("##curve",{std::max(1.f,w),height});
                    d.PushClipRect(start,{start.x+w,start.y+height},true);
                    d.AddRectFilled(start,{start.x+w,start.y+height},Film,4);
                    for(int k=1;k<=6;++k)
                    {
                        const float x=start.x+w*k/7;
                        d.AddLine({x,start.y},{x,start.y+height},Grid);
                    }
                    for(int k=1;k<=3;++k)
                    {
                        const float y=start.y+height*k/4;
                        d.AddLine({start.x,y},{start.x+w,y},Grid);
                    }
                    for(int i=0;i<n;++i)
                    {
                        std::array<ImVec2,193> line{};
                        for(int k=0;k<=192;++k) line[k]={px(clip.m_LastFrame*k/192.),py(points[k][i])};
                        d.AddPolyline(line.data(),int(line.size()),color(i),1.7f);
                        float last=-1.e5f;
                        for(const auto& key:track.m_Keys)
                        {
                            const float x=px(key.m_Frame);
                            if(x-last<3) continue;
                            const auto pos=Channels(key,channel);
                            Diamond(d,{x,py(pos[i])},3.5f,color(i));last=x;
                        }
                    }
                    float at=px(session.Frame());
                    d.AddLine({at,start.y},{at,start.y+height},Ink,1.5f);
                    for(int i=0;i<n;++i)
                    {
                        d.AddCircleFilled({at,py(value[i])},4,Film);
                        d.AddCircleFilled({at,py(value[i])},2.7f,color(i));
                    }
                    d.PopClipRect();
                    if(ImGui::IsItemActive() && ImGui::IsMouseDown(0))
                        session.Seek(std::round(double(ImGui::GetMousePos().x-start.x-6)/std::max(1.f,w-12)*clip.m_LastFrame));
                    if(ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
                    const char* axes[]={"X","Y","Z"};
                    for(int i=0;i<n;++i)
                    {
                        if(i) ImGui::SameLine(0,3);
                        auto pos=ImGui::GetCursorScreenPos();
                        const float cell=std::floor((w-3*(n-1))/n);
                        d.AddRectFilled(pos,{pos.x+cell,pos.y+25},Field,3);
                        Text(d,{pos.x+6,pos.y+4},15,color(i),n==1?"FOV":axes[i],true);
                        char detail[64];
                        std::snprintf(detail,sizeof(detail),"%.3f",value[i]);
                        const float indent=n==1?45.f:23.f;
                        Text(d,{pos.x+indent,pos.y+4},15,Ink,detail,false,cell-indent-4);
                        ImGui::Dummy({cell,25});
                    }
                    if(!shallow)
                    {
                        ImGui::Spacing();
                        ImGui::TextDisabled("Frame %d    /    %d",session.Current(),clip.m_LastFrame);
                        if(track.IsCamera()) ImGui::TextDisabled("Field of view   %.1f deg",sample->m_Fov);
                        else if(Tool("pose",Glyph::Check,"Apply to level","Commit this pose as one undoable level change",Fill::Raised,136))
                            dialogs.Report(session.ApplyPose(context,row));
                    }
                }
                else ImGui::TextDisabled(track.m_Muted?"Track muted":"No keys");
            }
        }
        ImGui::End();
    }

    void EditorSequencePanel::Report(Status status)
    {
        m_Issue=status?std::string{}:status.GetError();
    }

    void EditorSequencePanel::ChooseLeader()
    {
        if(m_Group.selected.empty()) {m_Key=-1;return;}
        const auto earliest=std::ranges::min_element(m_Group.selected,{},[](const auto& k){return k.second;});
        m_Row=earliest->first;
        m_Key=earliest->second;
    }

    void EditorSequencePanel::Complete(EditorSequence& session,Status status,bool seek)
    {
        if(status)
        {
            m_KeyRevision=session.Revision();
            ChooseLeader();
            if(seek && m_Key>=0) session.Seek(m_Key);
        }
        Report(std::move(status));
    }

    void EditorSequencePanel::Slide(EditorSequence& session,int distance,bool copy)
    {
        const int row=m_Row,key=m_Key;
        auto moved=m_Group.Slide(session,distance,copy);
        if(moved)
        {
            m_KeyRevision=session.Revision();
            if(key>=0 && m_Group.selected.contains({row,key+distance})) m_Key=key+distance;
            else ChooseLeader();
            if(m_Key>=0) session.Seek(m_Key);
        }
        Report(std::move(moved));
    }

    void EditorSequencePanel::SyncKeys(const EditorSequence& session)
    {
        if(session.Revision()==m_KeyRevision) return;
        m_KeyRevision=session.Revision();
        m_Key=-1;
        m_Group.selected.clear();
        m_BeforeBox.clear();
        m_Gesture=Gesture::None;
    }

    bool EditorSequencePanel::OwnsKeyboard(const EditorContext& context) const
    {
        if(!context.Timeline().IsOpen() || context.IsPlaying()) return false;
        auto* window=ImGui::FindWindowByName(Title);
        auto* focused=ImGui::GetCurrentContext()->NavWindow;
        return window && window->WasActive && focused && focused->RootWindow==window;
    }

    void EditorSequencePanel::Toggle(EditorContext& context,EditorSceneDialogs& dialogs)
    {
        auto& session=context.Timeline();
        if(session.IsOpen()) session.Close();
        else
        {
            dialogs.m_FullViewport=dialogs.m_ContentDrawer=false;
            dialogs.m_FocusPanel=Title;
            Report(session.Open(context));
            m_Gesture=Gesture::None;
        }
    }

    float EditorSequencePanel::Height(const EditorContext& context,const EditorSceneDialogs& dialogs,
                                      const ImGuiViewport& viewport) const
    {
        if(!context.Timeline().IsOpen() || dialogs.m_FullViewport || context.IsPlaying()) return 0;
        const auto h=viewport.WorkSize.y;
        return std::floor(std::clamp(m_WantedHeight>0?m_WantedHeight:h*.31f,143.f,std::max(143.f,h*.53f)));
    }

    void EditorSequencePanel::Jump(EditorSequence& session,int direction)
    {
        const auto& clip=session.Data();
        int closest=direction<0?0:clip.m_LastFrame;
        const auto offer=[&](int n){
            if(direction<0 && n<session.Frame()) closest=std::max(n,closest);
            if(direction>0 && n>session.Frame()) closest=std::min(n,closest);
        };
        for(const auto& track:clip.m_Tracks) if(!track.m_Muted)
            for(const auto& key:track.m_Keys) offer(key.m_Frame);
        for(const auto& marker:clip.m_Markers) offer(marker.m_Frame);
        session.Seek(closest);
    }

    void EditorSequencePanel::Toolbar(EditorContext& context,EditorSceneDialogs& dialogs,float width)
    {
        using namespace UI;
        auto& session=context.Timeline();
        const auto& data=session.Data();
        auto& d=*ImGui::GetWindowDrawList();
        const auto t=ImGui::GetWindowPos();
        const bool wide=width>=1200,normal=width>=980;
        d.AddRectFilled(t,{t.x+width,t.y+43},Header);
        d.AddLine({t.x,t.y+42},{t.x+width,t.y+42},DividerInk);
        Icon(d,Glyph::Sequence,{t.x+20,t.y+23},19,Violet);
        Text(d,{t.x+37,t.y+12},19,Ink,"Sequence",true);
        if(wide)
        {
            const auto file=context.GetDocument().GetPath().stem().u8string();
            Text(d,{t.x+131,t.y+15},15,Muted,reinterpret_cast<const char*>(file.c_str()),false,88);
        }
        ImGui::SetCursorPos({wide?225.f:126.f,10});
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,{3,3});
        const auto tool=[](Glyph icon,const char* label,const char* hint,Fill fill=Fill::Quiet,float w=28.f){
            bool click=Tool(hint,icon,label,hint,fill,w,26);
            ImGui::SameLine();
            return click;
        };
        ImGui::BeginDisabled(!session.CanEdit());
        if(tool(Glyph::Camera,wide?"Camera":nullptr,"Key the current editor camera",Fill::Raised,wide?94.f:30.f))
            Report(session.KeyCamera(context));
        if(tool(Glyph::Chevron,nullptr,"Key a saved bookmark",Fill::Raised,22.f)) ImGui::OpenPopup("Bookmarks");
        if(ImGui::BeginPopup("Bookmarks"))
        {
            const auto& state=context.SceneView();
            for(int i=0;i<9;++i)
            {
                const auto name=std::to_string(i+1)+"     "+(state.m_Bookmarks[i]?state.m_ViewNames[i]:"Empty");
                if(ImGui::MenuItem(name.c_str(),nullptr,false,bool(state.m_Bookmarks[i]))) Report(session.KeyCamera(context,i));
            }
            ImGui::EndPopup();
        }
        if(tool(Glyph::Key,normal?"Key actors":nullptr,"Key selected actor transforms   K",Fill::Active,normal?107.f:32.f))
            Report(session.KeyActors(context));
        if(tool(Glyph::Flag,nullptr,"Add or update a marker   M")) {m_Marker=session.Current();m_EditMarker=true;}
        ImGui::BeginDisabled(!session.CanUndo());
        if(tool(Glyph::Undo,nullptr,"Undo sequence edit   Ctrl+Z")) Report(session.History(false));
        ImGui::EndDisabled();
        ImGui::BeginDisabled(!session.CanRedo());
        if(tool(Glyph::Redo,nullptr,"Redo sequence edit   Ctrl+Y")) Report(session.History(true));
        ImGui::EndDisabled();
        ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX()+5,(width-243.f)*.5f));
        if(tool(Glyph::PrevKey,nullptr,"Previous key or marker   Left")) Jump(session,-1);
        ImGui::BeginDisabled(!data.HasKeys());
        if(tool(session.Running()?Glyph::Pause:Glyph::Play,nullptr,"Play or pause sequence   Space",Fill::Run,37))
            session.TogglePlay();
        if(tool(Glyph::Stop,nullptr,"Exit sequence preview   Esc",session.Viewing()?Fill::Raised:Fill::Quiet))
            session.StopPreview();
        ImGui::EndDisabled();
        if(tool(Glyph::NextKey,nullptr,"Next key or marker   Right")) Jump(session,1);
        if(tool(Glyph::Refresh,nullptr,"Loop playback",session.m_Loop?Fill::Active:Fill::Quiet)) session.m_Loop=!session.m_Loop;
        ImGui::SetNextItemWidth(60);
        int cursor=session.Current();
        if(ImGui::DragInt("##Frame",&cursor,.4f,0,data.m_LastFrame,"%05d",ImGuiSliderFlags_AlwaysClamp))
            session.Seek(cursor);
        ImGui::SetItemTooltip("Current frame   /   Ctrl+click to type");
        ImGui::SameLine();
        if(normal)
        {
            char stamp[32];
            Time(stamp,sizeof(stamp),session.Current(),data.m_Rate);
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("  %s   %d fps",stamp,data.m_Rate);
            ImGui::SameLine();
        }
        ImGui::EndDisabled();
        ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX()+5,width-(wide?377.f:229.f)));
        if(wide)
        {
            ImGui::AlignTextToFramePadding();
            if(session.Saving()) ImGui::TextColored({.48f,.8f,1,1},"Saving sequence...");
            else if(session.CanEdit()) ImGui::TextDisabled("%s",data.HasKeys()?"Saved to level sequence":"No keys recorded");
            ImGui::SameLine();
            ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(),width-229));
        }
        ImGui::BeginDisabled(!session.CanEdit() || !data.HasKeys());
        if(tool(Glyph::Branch,nullptr,"Show and frame the selected motion path",
            dialogs.m_MotionPath && !session.Viewing()?Fill::Active:Fill::Quiet))
        {
            dialogs.m_MotionPath=!dialogs.m_MotionPath || session.Viewing();
            dialogs.m_FramePath=dialogs.m_MotionPath;
            session.StopPreview();
        }
        ImGuiTrace::TraceLastItem("Sequence","Motion",dialogs.m_MotionPath?"On":"Off");
        if(tool(Glyph::Save,nullptr,"Export sequence")) {m_StartExport=true;m_In=0;m_Out=data.m_LastFrame;}
        ImGui::EndDisabled();
        if(tool(Glyph::Eye,nullptr,"Toggle scene preview",session.Viewing()?Fill::Active:Fill::Quiet))
            session.Seek(session.Frame(),!session.Viewing());
        if(tool(Glyph::Focus,nullptr,"Fit all frames")) {m_Zoom=1;m_Start=0;}
        if(tool(Glyph::FolderOpen,nullptr,"Reload sequence from disk")) Report(session.Reload(context));
        if(tool(Glyph::Settings,nullptr,"Timing settings"))
        {
            m_End=data.m_LastFrame;
            m_Fps=data.m_Rate;
            m_Menu=Menu::Settings;
        }
        if(Tool("CloseSequence",Glyph::Close,nullptr,"Close sequence",Fill::Quiet,28,26)) session.Close();
        ImGui::PopStyleVar();
    }
    void EditorSequencePanel::Canvas(EditorContext& context,ImVec2 size)
    {
        auto& session=context.Timeline();
        const auto& clip=session.Data();
        auto& io=ImGui::GetIO();
        const auto p=ImGui::GetCursorScreenPos();
        auto& draw=*ImGui::GetWindowDrawList();
        const bool small=size.y<142;
        const float RowH=small?25.f:34.f, RulerH=small?27.f:38.f;
        const float sidebar=std::floor(std::clamp(size.x*.19f,188.f,294.f));
        const float left=p.x+sidebar+18,right=p.x+size.x-22;
        const float lane=std::max(1.f,right-left);
        const float bottom=p.y+size.y;
        const int rows=std::max(1,int((size.y-RulerH)/RowH));
        const int total=int(clip.m_Tracks.size());
        m_Offset=std::clamp(m_Offset,0,std::max(0,total-rows));
        ImGui::InvisibleButton("##timeline",{size.x,size.y},ImGuiButtonFlags_MouseButtonLeft|
                              ImGuiButtonFlags_MouseButtonMiddle|ImGuiButtonFlags_MouseButtonRight);
        ImGuiTrace::TraceLastItem("Sequence","Canvas","Tracks");
        const bool hover=ImGui::IsItemHovered();
        const float mx=io.MousePos.x,my=io.MousePos.y;
        const bool body=mx>=left-12;
        if(hover && io.MouseWheel && m_Gesture==Gesture::None)
        {
            if(!body || io.KeyShift)
                m_Offset=std::clamp(m_Offset-(io.MouseWheel>0?1:-1),0,std::max(0,total-rows));
            else
            {
                const float x=(mx-left)/lane;
                const float center=m_Start+x*clip.m_LastFrame/m_Zoom;
                m_Zoom=std::clamp(m_Zoom*std::pow(1.25f,io.MouseWheel),1.f,std::max(1.f,clip.m_LastFrame/5.f));
                m_Start=center-x*clip.m_LastFrame/m_Zoom;
            }
        }
        const float span=clip.m_LastFrame/m_Zoom;
        const float density=lane/span;
        if(m_Gesture==Gesture::Pan) m_Start=float(m_PanStart)-ImGui::GetMouseDragDelta(2,0).x/density;
        if(session.Running() && (session.Frame()<m_Start || session.Frame()>m_Start+span))
            m_Start=std::max(0.f,float(session.Frame())-span*.06f);
        m_Start=std::clamp(m_Start,0.f,std::max(0.f,clip.m_LastFrame-span));
        auto x=[&](double frame){return left+float(frame-m_Start)*density;};
        const auto toFrame=[&](float at){
            return int(std::round(std::clamp(m_Start+(at-left)/density,0.f,float(clip.m_LastFrame))));
        };
        const int cursor=toFrame(mx);
        int step=1;
        for(int unit:{1,2,5,10,15,20,30,60,90,120,240,480,960,1920,3840,7680,15360,30720})
        {
            step=unit;
            if(density*step>=70) break;
        }
        const float lower=p.y+RulerH;
        draw.AddRectFilled(p,{p.x+size.x,bottom},Film);
        draw.AddRectFilled(p,{p.x+size.x,lower},Surface);
        draw.AddRectFilled(p,{p.x+sidebar,bottom},IM_COL32(35,37,41,255));
        Text(draw,{p.x+13,p.y+11},16,Muted,"Tracks",true);
        Text(draw,{p.x+74,p.y+11},16,Muted,std::to_string(total).c_str());
        if(!m_Group.selected.empty())
        {
            const auto count=std::to_string(m_Group.selected.size());
            const auto label=count+(m_Group.selected.size()==1?" key":" keys");
            const float w=ImGui::CalcTextSize(label.c_str()).x+19;
            const float start=p.x+sidebar-w-9;
            draw.AddRectFilled({start,p.y+4},{start+w,lower-3},Deep,4);
            Text(draw,{start+8,p.y+RulerH*.5f-8},15,PrimaryText,label.c_str(),true);
        }
        const auto offset=p.x+sidebar;
        draw.AddLine({offset,p.y},{offset,bottom},DividerInk,2);
        draw.PushClipRect({offset+1,p.y},{p.x+size.x,bottom},true);
        for(int i=int(m_Start/step)*step;i<=int(m_Start+span)+1;i+=step)
        {
            const float q=std::round(x(i));
            draw.AddLine({q,p.y+23},{q,bottom},Grid);
            for(int k=1;k<5;++k)
            {
                const float minor=std::round(q+step*density*k/5);
                draw.AddLine({minor,lower-6},{minor,lower},Border);
            }
            Text(draw,{q+4,p.y+6},15,Muted,std::to_string(i).c_str());
        }
        const int hotRow=hover && my>=lower ? int((my-lower)/RowH)+m_Offset : -1;
        int hotKey=-1,hotMarker=-1;
        float previousLabel=-1000;
        for(const auto& marker:clip.m_Markers)
        {
            const float q=x(marker.m_Frame);
            if(q<left-13 || q>right+12) continue;
            draw.AddLine({q,lower-17},{q,bottom},IM_COL32(220,151,82,96));
            draw.AddTriangleFilled({q,lower-17},{q+9,lower-13},{q,lower-9},Amber);
            if(!small && q>previousLabel+78 && q<right-60)
            {
                Text(draw,{q+12,lower-18},14,Amber,marker.m_Name.c_str(),true,90);
                previousLabel=q;
            }
            if(hover && my<lower && std::abs(mx-q)<10)
            {
                hotMarker=marker.m_Frame;
                ImGui::SetTooltip("%s    /    %d",marker.m_Name.c_str(),marker.m_Frame);
            }
        }
        draw.PopClipRect();
        const auto& registry=context.GetWorld().GetSceneObjectRegistry();
        for(int row=m_Offset;row<std::min(total,m_Offset+rows);++row)
        {
            const auto& track=clip.m_Tracks[row];
            const auto* actor=track.IsCamera()?nullptr:registry.ResolveActor(track.m_Actor).m_Actor;
            const bool missing=!track.IsCamera() && !actor;
            const auto tint=missing?Red:track.m_Muted?Muted:track.IsCamera()?Violet:TrackColor[(row+3)%4];
            const auto y=lower+RowH*(row-m_Offset),cy=y+RowH*.5f;
            if(row==m_Row || row==hotRow)
                draw.AddRectFilled({p.x,y},{p.x+size.x,y+RowH},row==m_Row?
                    IM_COL32(56,103,162,65):IM_COL32(180,196,213,12));
            draw.AddLine({p.x,y},{p.x+size.x,y},IM_COL32(29,31,34,255));
            draw.AddRectFilled({p.x+1,y+4},{p.x+4,y+RowH-4},tint,2);
            Icon(draw,track.IsCamera()?Glyph::Camera:Glyph::Cube,{p.x+21,cy},16,tint);
            const auto& name=actor?actor->GetDebugLabel():track.m_Name;
            Text(draw,{p.x+38,cy-9},16,missing?Red:track.m_Muted?Muted:Ink,name.c_str(),true,sidebar-105);
            Icon(draw,track.m_Muted?Glyph::EyeOff:Glyph::Eye,{offset-47,cy},16,track.m_Muted?Amber:Muted);
            Icon(draw,Glyph::More,{offset-17,cy},15,Muted);
            if(hotRow==row && mx<offset)
            {
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                ImGui::SetTooltip("%s",mx>offset-31?"Track actions":mx>offset-62?"Mute or unmute":
                    missing?"Actor missing from level":track.IsCamera()?"Camera view":name.c_str());
            }
            draw.PushClipRect({offset+1,y},{p.x+size.x,y+RowH},true);
            if(track.m_Keys.size()>=2)
            {
                const float start=std::max(offset+2,x(track.m_Keys.front().m_Frame));
                const float end=std::min(p.x+size.x-1,x(track.m_Keys.back().m_Frame));
                if(end>start)
                {
                    draw.AddRectFilled({start,cy-11},{end,cy+11},(tint&0xffffffu)|0x32000000u,3);
                    draw.AddRectFilled({start,cy-11},{end,cy-9},(tint&0xffffffu)|0x88000000u);
                }
            }
            const auto begin=std::ranges::lower_bound(track.m_Keys,int(m_Start-15/density),{},&SequenceKey::m_Frame);
            float last=-1.e8f;
            for(auto it=begin;it!=track.m_Keys.end();++it)
            {
                const float q=x(it->m_Frame);
                if(q>right+14) break;
                const bool chosen=m_Group.selected.contains({row,it->m_Frame});
                if(hotRow==row && std::abs(mx-q)<=9 && std::abs(my-cy)<=12 &&
                   (hotKey<0 || std::abs(mx-q)<std::abs(mx-x(hotKey)))) hotKey=it->m_Frame;
                if(q-last<1.5f && !(m_Row==row && m_Key==it->m_Frame)) continue;
                KeyShape(draw,{q,cy},it->m_Blend,chosen,chosen?Ink:tint);
                last=q;
            }
            if(m_Gesture==Gesture::Move && m_To!=m_Key)
            {
                const auto delta=m_To-m_Key;
                const auto first=m_Group.selected.lower_bound({row,int(m_Start-15/density)-delta});
                float shown=-1.e8f;
                for(auto it=first;it!=m_Group.selected.end() && it->first==row;++it)
                {
                    const auto q=x(it->second+delta);
                    if(q>right+14) break;
                    if(q-shown<2) continue;
                    if(const auto* key=At(clip,row,it->second))
                        KeyShape(draw,{q,cy},key->m_Blend,true,m_Fits?Amber:Red);
                    shown=q;
                }
            }
            draw.PopClipRect();
        }
        if(!total)
        {
            const char* help="Move the camera and add a key, or select actors and press K.";
            Text(draw,{left+12,lower+14},17,Muted,help,false,lane-26);
        }
        if(hotKey>=0)
        {
            const auto* key=At(clip,hotRow,hotKey);
            const auto pos=key->m_Pose.GetLocation();
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
            ImGui::SetTooltip("Frame %d     %.2f, %.2f, %.2f\nCtrl+click to select    Shift+drag to copy    Double-click to edit",
                              hotKey,pos.X(),pos.Y(),pos.Z());
        }
        const auto selectArea=[&](){
            const auto x1=std::clamp(std::min(mx,m_Box.x),offset+1,right+10);
            const auto x2=std::clamp(std::max(mx,m_Box.x),offset+1,right+10);
            const auto y1=std::clamp(std::min(my,m_Box.y),lower,bottom);
            const auto y2=std::clamp(std::max(my,m_Box.y),lower,bottom);
            draw.AddRectFilled({x1,y1},{x2,y2},IM_COL32(55,149,239,38),3);
            draw.AddRect({x1,y1},{x2,y2},Accent,3);
            if(ImGui::IsKeyPressed(ImGuiKey_Escape,false))
            {
                m_Group.selected=std::move(m_BeforeBox);
                m_Gesture=Gesture::None;
                return;
            }
            EditorSequenceKeys::Selection gathered;
            if(m_BoxAdd) gathered=m_BeforeBox;
            for(int row=m_Offset;row<std::min(total,m_Offset+rows);++row)
            {
                const auto y=lower+RowH*(row-m_Offset+.5f);
                if(y<y1 || y>y2) continue;
                const auto& keys=clip.m_Tracks[row].m_Keys;
                const auto first=std::ranges::lower_bound(keys,toFrame(x1),{},&SequenceKey::m_Frame);
                for(auto it=first;it!=keys.end() && x(it->m_Frame)<=x2;++it)
                    if(x(it->m_Frame)>=x1) gathered.emplace(row,it->m_Frame);
            }
            m_Group.selected.swap(gathered);
            if(!ImGui::IsMouseDown(0))
            {
                m_Gesture=Gesture::None;
                m_BeforeBox.clear();
                ChooseLeader();
            }
        };
        if(hover && m_Gesture==Gesture::None && ImGui::IsMouseClicked(2))
        {
            m_Gesture=Gesture::Pan;
            m_PanStart=m_Start;
        }
        if(hover && m_Gesture==Gesture::None && (ImGui::IsMouseClicked(0) || ImGui::IsMouseClicked(1)))
        {
            const bool action=ImGui::IsMouseClicked(1);
            if(hotMarker>=0)
            {
                session.Seek(hotMarker);m_Marker=hotMarker;
                if(action) m_Menu=Menu::Marker;
                else if(ImGui::IsMouseDoubleClicked(0)) m_EditMarker=true;
            }
            else if(!action && body && my>=lower && hotKey<0 && io.KeyCtrl)
            {
                m_Box=io.MousePos;
                m_BoxAdd=io.KeyShift;
                m_BeforeBox=m_Group.selected;
                m_Gesture=Gesture::Marquee;
            }
            else if(hotRow>=0 && hotRow<total)
            {
                m_Row=hotRow;
                m_Key=hotKey;
                const auto& track=clip.m_Tracks[hotRow];
                if(mx<offset)
                {
                    if(action || mx>offset-31) m_Menu=Menu::Row;
                    else if(mx>offset-62)
                    {
                        auto next=clip;
                        next.m_Tracks[m_Row].m_Muted=!track.m_Muted;
                        Report(session.Commit(std::move(next)));
                    }
                    else if(ImGui::IsMouseDoubleClicked(0))
                    {
                        m_Group.All(clip,hotRow);
                        ChooseLeader();
                    }
                    else if(!track.IsCamera()) Report(context.GetDocument().SelectActor(track.m_Actor));
                }
                else if(hotKey>=0)
                {
                    const auto point=std::pair(hotRow,hotKey);
                    const bool toggle=io.KeyCtrl && !action;
                    if(toggle && m_Group.selected.erase(point)) ChooseLeader();
                    else
                    {
                        if(!toggle && !m_Group.selected.contains(point)) m_Group.selected.clear();
                        m_Group.selected.insert(point);
                        session.Seek(hotKey);
                        if(action) m_Menu=Menu::Key;
                        else if(!toggle && ImGui::IsMouseDoubleClicked(0)) BeginEdit(session);
                        else if(!toggle)
                        {
                            m_Gesture=Gesture::Move;
                            m_To=hotKey;
                            m_Duplicate=io.KeyShift;
                            m_Fits=true;
                        }
                    }
                }
                else if(action) {session.Seek(cursor);m_Menu=Menu::Row;}
                else {m_Group.selected.clear();m_Gesture=Gesture::Scrub;}
            }
            else if(body && !action)
            {
                if(my>=lower) m_Group.selected.clear();
                m_Key=-1;m_Gesture=Gesture::Scrub;
            }
        }
        if(m_Gesture==Gesture::Marquee) selectArea();
        if(m_Gesture==Gesture::Pan && !ImGui::IsMouseDown(2)) m_Gesture=Gesture::None;
        if(m_Gesture==Gesture::Scrub || m_Gesture==Gesture::Move)
        {
            if(ImGui::IsKeyPressed(ImGuiKey_Escape,false)) m_Gesture=Gesture::None;
            else if(ImGui::IsMouseDown(0))
            {
                if(m_Gesture==Gesture::Scrub) session.Seek(cursor);
                else if(ImGui::IsMouseDragging(0,2))
                {
                    if(m_To!=cursor)
                    {
                        m_To=cursor;
                        m_Fits=m_Group.Fits(clip,m_To-m_Key,m_Duplicate);
                    }
                    ImGui::SetTooltip("%s %zu   ·   %+d frames%s",m_Duplicate?"Copy":"Move",
                        m_Group.selected.size(),m_To-m_Key,m_Fits?"":"   ·   Blocked");
                }
            }
            else
            {
                if(m_Gesture==Gesture::Move && ImGui::IsMouseReleased(0) && m_To!=m_Key && Valid(clip,m_Row))
                    Slide(session,m_To-m_Key,m_Duplicate);
                m_Gesture=Gesture::None;
            }
        }
        const float q=x(session.Frame());
        if(q>left-3 && q<right+3)
        {
            draw.AddLine({q,p.y+21},{q,bottom},Playhead,1.8f);
            draw.AddTriangleFilled({q-6,p.y+22},{q+6,p.y+22},{q,p.y+29},Playhead);
            const float label=std::clamp(q,left+12,right-12);
            draw.AddRectFilled({label-22,p.y+2},{label+22,p.y+22},IM_COL32(182,58,63,255),4);
            const auto number=std::to_string(session.Current());
            Text(draw,{label-ImGui::CalcTextSize(number.c_str()).x*.5f,p.y+2},16,Ink,number.c_str(),true,43);
        }
        if(total>rows)
        {
            const float h=(size.y-RulerH)/total;
            draw.AddRectFilled({p.x+size.x-6,lower+h*m_Offset},{p.x+size.x-2,lower+h*(m_Offset+rows)},Muted,2);
        }
        if(m_Zoom>1)
        {
            const float factor=lane/clip.m_LastFrame;
            draw.AddRectFilled({left+m_Start*factor,bottom-3},{left+(m_Start+span)*factor,bottom},Accent,1);
        }
    }
    void EditorSequencePanel::BeginEdit(EditorSequence& session)
    {
        if(!Valid(session.Data(),m_Row)) return;
        const auto* key=At(session.Data(),m_Row,m_Key);
        m_NewKey=!key;
        if(key) m_Draft=*key;
        else
        {
            const auto sampled=session.Data().m_Tracks[m_Row].Sample(m_Key);
            if(!sampled) return;
            m_Draft=*sampled;
            m_Draft.m_Frame=m_Key;
        }
        const auto p=key->m_Pose.GetLocation(),s=key->m_Pose.GetScale();
        const auto r=key->m_Pose.GetRotation().ToRotator();
        m_Values={p.X(),p.Y(),p.Z(),r.Roll(),r.Pitch(),r.Yaw(),s.X(),s.Y(),s.Z()};
        m_EditKey=true;
    }

    void EditorSequencePanel::EditKey(EditorContext& context)
    {
        using namespace UI;
        auto& session=context.Timeline();
        if(std::exchange(m_EditKey,false)) ImGui::OpenPopup("Edit sequence key");
        ImGui::SetNextWindowSize({422,0},ImGuiCond_Appearing);
        if(!ImGui::BeginPopupModal("Edit sequence key",nullptr,ImGuiWindowFlags_AlwaysAutoResize)) return;
        const auto& clip=session.Data();
        if(!Valid(clip,m_Row) || (!m_NewKey && !At(clip,m_Row,m_Key)))
        {
            ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
            return;
        }
        const auto& track=clip.m_Tracks[m_Row];
        ImGui::TextDisabled("%s   /   Frame %d",track.m_Name.c_str(),m_Key);
        ImGui::Separator();
        ImGui::DragInt("Frame",&m_Draft.m_Frame,.3f,0,clip.m_LastFrame,"%d",ImGuiSliderFlags_AlwaysClamp);
        int mode=int(m_Draft.m_Blend);
        const char* modes[]={"Smooth","Linear","Hold"};
        if(ImGui::Combo("To next key",&mode,modes,3)) m_Draft.m_Blend=Blend(mode);
        ImGui::SeparatorText("Transform");
        const char* labels[]={"Position","Rotation","Scale"};
        for(int i=0;i<(track.IsCamera()?2:3);++i)
        {
            ImGui::SetNextItemWidth(309);
            ImGui::DragScalarN(labels[i],ImGuiDataType_Double,m_Values.data()+3*i,3,i==1?.15f:.01f,
                nullptr,nullptr,"%.3f",ImGuiSliderFlags_NoRoundToFormat);
            ImGui::SetItemTooltip(i==1?"Roll, pitch, yaw in degrees":"X, Y, Z");
        }
        if(track.IsCamera())
        {
            double low=1.,high=175.;
            ImGui::SetNextItemWidth(309);
            ImGui::DragScalar("Lens",ImGuiDataType_Double,&m_Draft.m_Fov,.15f,&low,&high,"%.2f deg",
                              ImGuiSliderFlags_AlwaysClamp);
        }
        const bool collision=m_Draft.m_Frame!=m_Key && At(clip,m_Row,m_Draft.m_Frame);
        if(collision) ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(Amber),"A key already exists at this frame");
        ImGui::Separator();
        ImGui::BeginDisabled(collision);
        if(Tool("apply",Glyph::Check,"Apply","Save this key",Fill::Primary,110,29))
        {
            const auto& v=m_Values;
            const auto& old=m_Draft.m_Pose;
            const auto r=old.GetRotation().ToRotator();
            auto rotation=old.GetRotation();
            if(v[3]!=r.Roll() || v[4]!=r.Pitch() || v[5]!=r.Yaw())
                rotation=Math::Quaternion::FromRotator({v[4],v[5],v[3]});
            m_Draft.m_Pose=Math::Transform({v[0],v[1],v[2]},rotation,{v[6],v[7],v[8]});
            auto next=clip;
            auto& target=next.m_Tracks[m_Row];
            if(!m_NewKey) std::erase_if(target.m_Keys,[&](const auto& k){return k.m_Frame==m_Key;});
            target.SetKey(m_Draft);
            auto status=session.Commit(std::move(next));
            if(status)
            {
                m_Key=m_Draft.m_Frame;
                session.Seek(m_Key);
                ImGui::CloseCurrentPopup();
            }
            Report(status);
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if(ImGui::Button("Cancel",{94,29}) || ImGui::IsKeyPressed(ImGuiKey_Escape,false)) ImGui::CloseCurrentPopup();
        if(!m_Issue.empty()) ImGui::TextWrapped("%s",m_Issue.c_str());
        ImGui::EndPopup();
    }

    void EditorSequencePanel::Marker(EditorSequence& session)
    {
        if(std::exchange(m_EditMarker,false))
        {
            const auto& marks=session.Data().m_Markers;
            const auto existing=std::ranges::find(marks,m_Marker,&SequenceMarker::m_Frame);
            std::snprintf(m_Name.data(),m_Name.size(),"%s",existing==marks.end()?"Marker":existing->m_Name.c_str());
            session.Seek(m_Marker,session.Viewing());
            ImGui::OpenPopup("Frame marker");
        }
        if(!ImGui::BeginPopupModal("Frame marker",nullptr,ImGuiWindowFlags_AlwaysAutoResize)) return;
        ImGui::TextDisabled("Frame %d",m_Marker);
        ImGui::SetNextItemWidth(300);
        if(ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        const bool enter=ImGui::InputText("##marker",m_Name.data(),m_Name.size(),
            ImGuiInputTextFlags_AutoSelectAll|ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::BeginDisabled(!m_Name[0]);
        if((Tool("set",Glyph::Flag,"Save marker","Save at this frame",Fill::Primary,141,27) || enter) && m_Name[0])
        {
            Report(session.AddMarker(m_Name.data()));
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if(ImGui::Button("Cancel",{91,27}) || ImGui::IsKeyPressed(ImGuiKey_Escape,false)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    void EditorSequencePanel::Export(EditorContext& context)
    {
        auto& session=context.Timeline();
        if(std::exchange(m_StartExport,false)) ImGui::OpenPopup("Export sequence");
        if(ImGui::BeginPopupModal("Export sequence",nullptr,ImGuiWindowFlags_AlwaysAutoResize))
        {
            const int end=session.Data().m_LastFrame;
            if(ImGui::RadioButton("PNG sequence",!m_Movie)) m_Movie=false;
            ImGui::SameLine();
            if(ImGui::RadioButton("MP4  /  H.264",m_Movie)) m_Movie=true;
            ImGui::TextDisabled("Destination    Saved/Sequences");
            constexpr const char* presets[]={"Viewport","1920 x 1080   /   Full HD","1280 x 720","2560 x 1440",
                "3840 x 2160   /   UHD","1080 x 1920   /   Portrait","1080 x 1080   /   Square","Custom"};
            constexpr SequenceOutputSize sizes[]={{},{1920,1080},{1280,720},{2560,1440},{3840,2160},
                                                   {1080,1920},{1080,1080}};
            static_assert(IM_ARRAYSIZE(presets)==IM_ARRAYSIZE(sizes)+1);
            ImGui::SetNextItemWidth(212);
            ImGui::Combo("Resolution",&m_OutputPreset,presets,IM_ARRAYSIZE(presets));
            SequenceOutputSize size;
            if(m_OutputPreset==IM_ARRAYSIZE(sizes))
            {
                ImGui::SetNextItemWidth(212);
                ImGui::InputInt2("Width / Height",m_CustomSize);
                size={std::uint32_t(std::max(0,m_CustomSize[0])),std::uint32_t(std::max(0,m_CustomSize[1]))};
            }
            else size=sizes[m_OutputPreset];
            const bool valid=m_OutputPreset==0 || size.Supported(m_Movie);
            ImGui::SetNextItemWidth(196);
            ImGui::DragInt("First frame",&m_In,1,0,std::max(0,m_Out),"%d",ImGuiSliderFlags_AlwaysClamp);
            ImGui::SetNextItemWidth(196);
            ImGui::DragInt("Last frame",&m_Out,1,m_In,end,"%d",ImGuiSliderFlags_AlwaysClamp);
            ImGui::Text("%d frames   /   %d fps",m_Out-m_In+1,session.Data().m_Rate);
            if(!valid)
            {
                if(size.Supported(false)) ImGui::TextColored({1,.66f,.26f,1},"MP4 requires even dimensions.");
                else ImGui::TextColored({1,.66f,.26f,1},"128 to 3840 per side, up to 8,294,400 pixels.");
            }
            else if(size.IsViewport())
                ImGui::TextDisabled("Keep the viewport size unchanged during export.");
            else ImGui::TextDisabled("The camera will use the output aspect ratio.");
            if(m_Movie) ImGui::TextDisabled(size.IsViewport()?
                "Silent video. Odd dimensions are cropped to even pixels.":"Silent H.264 video");
            ImGui::BeginDisabled(!valid);
            if(Tool("render",Glyph::Save,"Export","Write a new take",Fill::Primary,120,29))
            {
                if(valid)
                {
                    Report(session.BeginExport(context,m_In,m_Out,m_Movie,size));
                    ImGui::CloseCurrentPopup();
                }
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            if(ImGui::Button("Cancel",{90,29}) || ImGui::IsKeyPressed(ImGuiKey_Escape,false)) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
        if(session.Output() && !ImGui::IsPopupOpen("Rendering sequence"))
            ImGui::OpenPopup("Rendering sequence");
        if(ImGui::BeginPopupModal("Rendering sequence",nullptr,ImGuiWindowFlags_AlwaysAutoResize))
        {
            if(const auto* take=session.Output())
            {
                const int count=take->m_Last-take->m_First+1;
                const int done=take->m_Next-take->m_First;
                if(const auto stats=context.GetVirtualPreviewStats();stats.m_Pending)
                    ImGui::Text("Preparing virtual assets    /    %llu pending",static_cast<unsigned long long>(stats.m_Pending));
                else if(take->m_Warmup>0) ImGui::TextUnformatted("Warming up...");
                else ImGui::Text("Frame %d     /     %d of %d images",take->m_Next,done,count);
                if(!take->m_Resolution.IsViewport())
                    ImGui::TextDisabled("%u x %u    /    %d fps",take->m_Resolution.m_Width,
                                        take->m_Resolution.m_Height,session.Data().m_Rate);
                ImGui::ProgressBar(float(done)/float(count),{336,14},"");
                ImGui::TextDisabled("%s",take->m_Movie?"Cancel discards the unfinished movie.":
                                    "Cancel keeps frames that were already written.");
                if(ImGui::Button("Cancel export") || ImGui::IsKeyPressed(ImGuiKey_Escape,false))
                {
                    session.CancelExport();
                    ImGui::CloseCurrentPopup();
                }
            }
            else ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
    }

    void EditorSequencePanel::Actions(EditorContext& context)
    {
        using namespace UI;
        auto& session=context.Timeline();
        const auto& clip=session.Data();
        if(m_Menu!=Menu::None)
        {
            const char* popup[]={"","Track actions","Key actions","Marker actions","Sequence settings"};
            ImGui::OpenPopup(popup[int(m_Menu)]);
            m_Menu=Menu::None;
        }
        if(ImGui::BeginPopup("Sequence settings"))
        {
            ImGui::SetNextItemWidth(137);
            ImGui::DragInt("End frame",&m_End,1,1,216000,"%d",ImGuiSliderFlags_AlwaysClamp);
            ImGui::SetNextItemWidth(137);
            ImGui::DragInt("Frames / sec",&m_Fps,.2f,1,120,"%d",ImGuiSliderFlags_AlwaysClamp);
            ImGui::SetNextItemWidth(137);
            UI::ValueSlider("Preview rate",&session.m_Rate,.1f,3.f,"%.1f x",ImGuiSliderFlags_AlwaysClamp);
            if(ImGui::Button("Apply timing"))
            {
                auto next=clip;next.m_LastFrame=m_End;next.m_Rate=m_Fps;
                Report(session.Commit(std::move(next)));
                m_Zoom=1;m_Start=0;ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
        if(ImGui::BeginPopup("Marker actions"))
        {
            if(ImGui::MenuItem("Rename marker")) m_EditMarker=true;
            if(ImGui::MenuItem("Delete marker"))
            {
                auto next=clip;
                std::erase_if(next.m_Markers,[&](auto& k){return k.m_Frame==m_Marker;});
                Report(session.Commit(std::move(next)));
            }
            ImGui::EndPopup();
        }
        if(ImGui::BeginPopup("Track actions"))
        {
            if(Valid(clip,m_Row))
            {
                const auto& track=clip.m_Tracks[m_Row];
                const bool camera=track.IsCamera();
                if(ImGui::MenuItem("Key interpolated pose",nullptr,false,track.Sample(session.Frame()).has_value()))
                {
                    auto k=*track.Sample(session.Frame());k.m_Frame=session.Current();
                    auto next=clip;
                    next.m_Tracks[m_Row].SetKey(k);
                    m_Key=k.m_Frame;
                    Report(session.Commit(std::move(next)));
                }
                if(!camera && ImGui::MenuItem("Apply pose to level"))
                    Report(session.ApplyPose(context,m_Row));
                if(!camera && ImGui::MenuItem("Rebind to selected actor",nullptr,false,context.CanEditSelection() &&
                    context.GetSelection().Count()==1))
                {
                    const auto* actor=context.GetWorld().ResolveActor(context.GetSelection().GetSelectedActor());
                    if(actor && actor->GetRootComponent())
                    {
                        auto next=clip;
                        auto& target=next.m_Tracks[m_Row];
                        target.m_Actor=actor->GetSceneObjectId();
                        target.m_Name=actor->GetDebugLabel();
                        Report(session.Commit(std::move(next)));
                    }
                    else m_Issue="Select an actor with a transform";
                }
                if(ImGui::MenuItem("Remove track"))
                {
                    auto next=clip;
                    next.m_Tracks.erase(next.m_Tracks.begin()+m_Row);
                    Report(session.Commit(std::move(next)));
                    m_Row=m_Key=-1;
                }
            }
            ImGui::EndPopup();
        }
        bool erase=false,copy=false,cut=false,paste=false;
        if(ImGui::BeginPopup("Key actions"))
        {
            if(const auto* key=At(clip,m_Row,m_Key))
            {
                const auto count=m_Group.selected.size();
                if(ImGui::MenuItem(count>1?"Edit active key...":"Edit key...")) BeginEdit(session);
                if(ImGui::MenuItem("Select track keys")) {m_Group.All(clip,m_Row);ChooseLeader();}
                ImGui::Separator();
                copy=ImGui::MenuItem("Copy","Ctrl+C");
                cut=ImGui::MenuItem("Cut","Ctrl+X");
                paste=ImGui::MenuItem("Paste at cursor","Ctrl+V",false,m_Group.HasClipboard(clip));
                const int current=int(key->m_Blend);
                const char* labels[]={"Smooth","Linear","Hold until next key"};
                ImGui::SeparatorText(count>1?"Interpolation for selection":"Interpolation");
                for(int i=0;i<3;++i)
                    if(ImGui::MenuItem(labels[i],nullptr,count==1 && current==i))
                        Complete(session,m_Group.Interpolate(session,Blend(i)),false);
                ImGui::Separator();
                erase=ImGui::MenuItem(count>1?"Delete keys":"Delete key","Del");
            }
            ImGui::EndPopup();
        }
        if(ImGui::IsWindowFocused() && !ImGui::GetIO().WantTextInput && !ImGui::IsAnyItemActive() &&
            !ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup) && session.CanEdit())
        {
            auto shortcut=[](ImGuiKeyChord chord){return ImGui::Shortcut(chord,ImGuiInputFlags_RouteFocused);};
            if(shortcut(ImGuiKey_Space)) session.TogglePlay();
            if(shortcut(ImGuiKey_LeftArrow)) Jump(session,-1);
            if(shortcut(ImGuiKey_RightArrow)) Jump(session,1);
            if(shortcut(ImGuiKey_Delete)) erase=true;
            if(shortcut(ImGuiMod_Ctrl|ImGuiKey_Z) && session.CanUndo()) Report(session.History(false));
            if(shortcut(ImGuiMod_Ctrl|ImGuiKey_Y) && session.CanRedo()) Report(session.History(true));
            if(shortcut(ImGuiMod_Ctrl|ImGuiKey_A)) {m_Group.All(clip);ChooseLeader();}
            if(shortcut(ImGuiMod_Ctrl|ImGuiKey_C)) copy=true;
            if(shortcut(ImGuiMod_Ctrl|ImGuiKey_X)) cut=true;
            if(shortcut(ImGuiMod_Ctrl|ImGuiKey_V)) paste=true;
            if(shortcut(ImGuiKey_K)) Report(session.KeyActors(context));
            if(shortcut(ImGuiKey_M)) {m_Marker=session.Current();m_EditMarker=true;}
            if(shortcut(ImGuiKey_Escape))
            {
                m_Group.selected.clear();m_Key=-1;
                m_Issue.clear();
            }
            if(!m_Group.selected.empty())
            {
                if(shortcut(ImGuiMod_Shift|ImGuiKey_LeftArrow)) Slide(session,-1,false);
                if(shortcut(ImGuiMod_Shift|ImGuiKey_RightArrow)) Slide(session,1,false);
                if(shortcut(ImGuiKey_F))
                {
                    int first=clip.m_LastFrame,last=0,top=int(clip.m_Tracks.size());
                    for(const auto& [row,frame]:m_Group.selected)
                    {
                        first=std::min(first,frame);last=std::max(last,frame);
                        top=std::min(top,row);
                    }
                    m_Zoom=std::max(1.f,clip.m_LastFrame/std::max(8.f,1.25f*(last-first)));
                    m_Start=.5f*(first+last-clip.m_LastFrame/m_Zoom);
                    m_Offset=top;
                }
            }
        }
        SyncKeys(session);
        if(paste) Complete(session,m_Group.Paste(session,session.Current()));
        else if(!m_Group.selected.empty())
        {
            if(copy || cut)
            {
                auto status=m_Group.Copy(clip);
                erase=cut && bool(status);
                Report(std::move(status));
            }
            if(erase) Complete(session,m_Group.Remove(session),false);
        }
        EditKey(context);
        Marker(session);
        Export(context);
    }

    void EditorSequencePanel::Draw(EditorContext& context,EditorSceneDialogs& dialogs,const ImGuiViewport& screen,float height)
    {
        using namespace UI;
        auto& session=context.Timeline();
        if(height<=0 || !session.IsOpen()) return;
        session.Synchronize(context);
        EditorSequence::InteractiveEdits edits(session);
        if(m_Scene!=context.GetDocument().GetSceneId())
        {
            m_Scene=context.GetDocument().GetSceneId();
            m_Key=m_Row=m_Marker=-1;
            m_Group={};m_BeforeBox.clear();
            m_Offset=0;m_Zoom=1;m_Start=0;
            m_Gesture=Gesture::None;m_Menu=Menu::None;
            m_Issue.clear();
        }
        const float width=screen.WorkSize.x;
        ImGui::SetNextWindowPos({screen.WorkPos.x,screen.WorkPos.y+screen.WorkSize.y-height-EditorSceneDialogs::StatusHeight});
        ImGui::SetNextWindowSize({width,height});
        ImGui::SetNextWindowViewport(screen.ID);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,ImVec2(0,0));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize,0);
        if(ImGui::Begin(Title,nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoDocking|
                        ImGuiWindowFlags_NoMove|ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoScrollWithMouse))
        {
            auto& d=*ImGui::GetWindowDrawList();
            const auto p=ImGui::GetWindowPos();
            ImGui::BeginDisabled(dialogs.IsBusy() || context.GetDocument().IsTransactionActive());
            Toolbar(context,dialogs,width);
            SyncKeys(session);
            ImGui::SetCursorPos({0,0});
            ImGui::InvisibleButton("##resize",{width,5});
            const bool active=ImGui::IsItemActive();
            const bool over=ImGui::IsItemHovered();
            if(active || over) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
            d.AddRectFilled(p,{p.x+width,p.y+3},active||over?Accent:DividerInk);
            if(active) m_WantedHeight=std::clamp(height-ImGui::GetIO().MouseDelta.y,143.f,std::max(143.f,screen.WorkSize.y*.53f));
            ImGui::SetCursorPos({0,43});
            const bool shortPanel=height<204;
            const float body=height-(shortPanel?44:69);
            if(session.CanEdit())
            {
                if(Valid(session.Data(),dialogs.m_SequenceRow) && m_Row!=dialogs.m_SequenceRow)
                {
                    m_Row=dialogs.m_SequenceRow;m_Key=-1;
                    m_Group.selected.clear();
                }
                if(std::exchange(dialogs.m_EditSequencePose,false))
                {
                    m_Key=session.Current();
                    BeginEdit(session);
                }
                Canvas(context,{width,body});
                if(Valid(session.Data(),m_Row)) dialogs.m_SequenceRow=m_Row;
                else dialogs.m_SequenceRow=0;
            }
            else
            {
                ImGui::SetCursorPos({16,50});
                if(session.Unwritten())
                {
                    if(Tool("retry",Glyph::Refresh,"Retry","Retry with the original file fingerprint",Fill::Primary,88))
                        Report(session.RetryWrite());
                    ImGui::SameLine();
                    if(Tool("copy",Glyph::Save,"Save draft","Save a separate copy under Saved/Editor/SequenceRecovery",Fill::Raised,126))
                        Report(session.PreserveDraft());
                    ImGui::SameLine();
                    if(Tool("discard",Glyph::Trash,"Discard...","Reload from disk and discard these changes",Fill::Danger,112))
                        ImGui::OpenPopup("Discard sequence edits?");
                    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{16,14});
                    if(ImGui::BeginPopupModal("Discard sequence edits?",nullptr,ImGuiWindowFlags_AlwaysAutoResize))
                    {
                        ImGui::TextUnformatted("Discard the unsaved sequence and reload the file on disk?");
                        if(Tool("keep",Glyph::Close,"Cancel","Keep the draft",Fill::Raised,112)) ImGui::CloseCurrentPopup();
                        ImGui::SameLine();
                        if(Tool("lose",Glyph::Trash,"Discard and reload","Discard these keys",Fill::Danger,173))
                        {
                            Report(session.DiscardDraft(context));
                            ImGui::CloseCurrentPopup();
                        }
                        ImGui::EndPopup();
                    }
                    ImGui::PopStyleVar();
                    ImGui::SetCursorPosX(16);
                }
                ImGui::TextWrapped("%s",session.Issue().c_str());
            }
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,ImVec2(12,10));
            Actions(context);
            SyncKeys(session);
            if(Valid(session.Data(),m_Row)) dialogs.m_SequenceRow=m_Row;
            ImGui::PopStyleVar();
            ImGui::EndDisabled();
            if(!shortPanel || !m_Issue.empty())
            {
                d.AddRectFilled({p.x,p.y+height-26},{p.x+width,p.y+height},Header);
                const char* message=m_Issue.empty()?(m_Group.selected.empty()?
                    "Ctrl + drag    Select keys      /      Double-click    Edit      /      Shift + drag    Copy      /      Wheel    Zoom":
                    "Ctrl + C / V    Copy and paste      /      Shift + arrows    Nudge      /      F    Frame keys      /      Del    Remove"):m_Issue.c_str();
                Text(d,{p.x+14,p.y+height-23},15,m_Issue.empty()?Muted:Amber,message,false,width-252);
                const auto state=session.Saving()?std::string("Saving sequence..."):
                    std::to_string(session.Current())+" / "+std::to_string(session.Data().m_LastFrame)+
                    (session.Viewing()?"     Preview":"     Edit view");
                Text(d,{p.x+width-186,p.y+height-23},15,session.Viewing()?Blue:Muted,state.c_str(),true,182);
            }
        }
        ImGui::End();
        ImGui::PopStyleVar(2);
    }
}
#endif
