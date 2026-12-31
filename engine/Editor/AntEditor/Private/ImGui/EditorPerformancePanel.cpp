#include "EditorWorkbench.h"

#if defined(_WIN32)
#include "EditorContext.h"
#include "EditorSceneDialogs.h"
#include "EditorUI.h"

#include <algorithm>
#include <iterator>
#include <cmath>
#include <cstdio>

namespace Ant::Editor
{
    namespace
    {
        using namespace UI;
        using Profile=EditorPerformance;
        using Sample=Profile::Sample;
        std::string Ms(double ms)
        {
            if(ms<0 || !std::isfinite(ms)) return "--";
            char data[32]{};
            std::snprintf(data,sizeof data,ms<100?"%.2f":"%.0f",ms);
            return data;
        }

        std::string Bytes(std::uint64_t amount)
        {
            if(!amount) return "0 B";
            if(amount<1024) return std::to_string(amount)+" B";
            if(amount<1048576) return std::to_string(amount/1024)+" KiB";
            return Ms(double(amount)/1048576.)+" MiB";
        }

        std::string Duration(double ms)
        {
            if(ms<1000.) return Ms(ms)+" ms";
            char text[32]{};
            std::snprintf(text,sizeof text,"%.2f s",ms/1000.);
            return text;
        }

        void ProfileActions(Profile& profile)
        {
            const auto& rows=profile.Samples();
            ImGui::BeginDisabled(profile.FileCapture());
            ImGui::BeginDisabled(rows.empty());
            if(Action("freeze",profile.m_Frozen?Glyph::Play:Glyph::Pause,profile.m_Frozen?"Live":"Freeze",
               "Pause the view without pausing the editor",profile.m_Frozen?Lime:Caption,Fill::Raised,89,false,27))
            {
                if(profile.m_Frozen) profile.Resume();
                else profile.FreezeAt(rows.back().frame);
            }
            ImGui::SameLine();
            if(Action("slowest",Glyph::Locate,"Peak","Find the longest present interval in view",Amber,Fill::Quiet,68,false,27))
                profile.FindSlowest(&Sample::interval,profile.m_WindowFrames);
            ImGui::EndDisabled();
            ImGui::SameLine();
            const bool armed=profile.BreakThreshold()>0;
            const auto label=armed?std::to_string(int(profile.BreakThreshold()))+" ms":std::string("Trigger");
            if(Action("break",Glyph::Bolt,label.c_str(),"Freeze when the next frame exceeds the selected interval",
                armed?Amber:Caption,armed?Fill::Active:Fill::Raised,103,true,27)) ImGui::OpenPopup("trigger");
            if(ImGui::BeginPopup("trigger"))
            {
                ImGui::TextDisabled("Freeze on a long interval");
                for(int n:{0,16,25,33,50,100,250})
                {
                    const auto what=n?std::to_string(n)+" ms":std::string("Off");
                    if(ImGui::MenuItem(what.c_str(),nullptr,int(profile.BreakThreshold())==n))
                        profile.BreakOnInterval(n);
                }
                ImGui::EndPopup();
            }
            ImGui::SameLine();
            if(Action("reset",Glyph::Refresh,nullptr,"Clear measurements",Caption,Fill::Quiet,28,false,27)) profile.Begin();
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::BeginDisabled(rows.empty());
            if(Action("save",Glyph::Save,nullptr,"Export CSV to Saved/Editor/Profiles",Blue,Fill::Quiet,28,false,27))
                profile.m_Save=true;
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::SetNextItemWidth(-1);
            const auto pace=profile.m_FrameLimit?std::to_string(profile.m_FrameLimit)+" fps":std::string("VSync");
            if(ImGui::BeginCombo("##frame-limit",pace.c_str()))
            {
                for(unsigned hz:{0u,30u,60u,90u,120u,144u,165u,240u})
                {
                    const auto option=hz?std::to_string(hz)+" fps":std::string("VSync");
                    if(ImGui::Selectable(option.c_str(),hz==profile.m_FrameLimit)) profile.m_FrameLimit=hz;
                }
                ImGui::EndCombo();
            }
            ImGui::SetItemTooltip("Swap-chain VSync or a timed frame limit");
        }

        void Metric(const char* id,Profile& profile,const char* label,double Sample::*field,
                    bool& enabled,ImU32 tint,float w,bool small)
        {
            const auto p=ImGui::GetCursorScreenPos();
            const float h=small?54.f:63.f;
            auto& d=*ImGui::GetWindowDrawList();
            const auto stats=profile.Stats(field,profile.m_WindowFrames);
            if(ImGui::InvisibleButton(id,{w,h}))
            {
                if(ImGui::GetIO().KeyCtrl && !profile.FileCapture()) profile.FindSlowest(field,profile.m_WindowFrames);
                else enabled=!enabled;
            }
            const bool hover=ImGui::IsItemHovered();
            d.AddRectFilled(p,{p.x+w,p.y+h},hover?Layer:Field,5);
            d.AddCircleFilled({p.x+12,p.y+13},3.5f,enabled?tint:Border);
            Text(d,{p.x+23,p.y+5},15,enabled?Caption:Muted,label,true,w-30);
            Text(d,{p.x+9,p.y+(small?21:26)},small?21.f:24.f,enabled?tint:Muted,Ms(stats.p50).c_str(),true,w*.51f);
            Text(d,{p.x+w*.57f,p.y+(small?26:33)},14,Muted,("P95  "+Ms(stats.p95)).c_str(),false,w*.43f-4);
            if(hover)
            {
                ImGui::SetTooltip("%s  /  Median %s ms  /  P99 %s ms  /  Max %s ms\nClick to show or hide the curve. Ctrl + click to pin its peak.",
                    label,Ms(stats.p50).c_str(),Ms(stats.p99).c_str(),Ms(stats.peak).c_str());
            }
        }

        // Keep the inspected point in view even when stepping across the
        // left edge of a shortened graph, without moving the underlying samples.
        const Sample& Timeline(Profile& profile,float w,float height)
        {
            const auto& rows=profile.Samples();
            const auto count=std::min(profile.m_WindowFrames,rows.size());
            const auto pinned=profile.Pinned();
            std::size_t offset=rows.size()-count;
            if(pinned && *pinned<offset) offset=*pinned;
            const auto p=ImGui::GetCursorScreenPos();
            ImGui::InvisibleButton("##trace",{w,height});
            const bool hover=ImGui::IsItemHovered() || ImGui::IsItemActive();
            const double u=std::clamp((ImGui::GetMousePos().x-p.x-6.)/std::max(1.,double(w-12)),0.,1.);
            const auto at=std::size_t(std::llround(u*double(count-1)));
            if(ImGui::IsItemActive() && (ImGui::IsItemClicked() || ImGui::IsMouseDragging(ImGuiMouseButton_Left))) profile.FreezeAt(rows[offset+at].frame);
            const auto last=std::ranges::find_if(rows.rbegin(),rows.rend(),[](const auto& row){return row.gpu>=0;});
            const auto recent=last==rows.rend()?rows.size()-1:std::size_t(std::prev(last.base())-rows.begin());
            const auto index=hover?offset+at:profile.Pinned().value_or(std::clamp(recent,offset,offset+count-1));
            const auto& sample=rows[index];
            auto& d=*ImGui::GetWindowDrawList();
            d.AddRectFilled(p,{p.x+w,p.y+height},Field,5);
            const double guide=profile.m_FrameLimit?1000./profile.m_FrameLimit:1000./60;
            // Fit the main distribution. Isolated shader builds and uploads
            // stay selectable, with a triangle at the clipped value.
            double maxValue=guide*1.15;
            const auto visible=[&](double Sample::*field,bool show){
                if(!show) return;
                std::vector<double> values;
                values.reserve(count);
                for(std::size_t i=offset;i<offset+count;++i)
                    if(rows[i].*field>=0) values.push_back(rows[i].*field);
                if(values.empty()) return;
                const auto peak=values.begin()+(values.size()-1)*95/100;
                std::nth_element(values.begin(),peak,values.end());
                maxValue=std::max(maxValue,*peak*1.15);
            };
            visible(&Sample::interval,profile.m_ShowInterval);
            visible(&Sample::render,profile.m_ShowRender);
            visible(&Sample::gpu,profile.m_ShowGpu);
            const double maxMs=std::ceil(maxValue/4.)*4.;
            const auto point=[&](std::size_t i,double ms){
                return ImVec2{p.x+6+(w-12)*float(double(i)/std::max(1.,double(count)-1)),
                    p.y+height-6-(height-12)*float(std::clamp(ms/maxMs,0.,1.))};
            };
            for(double time:{guide*.5,guide,guide*2,guide*4})
            {
                if(time>=maxMs || time/maxMs<.075) continue;
                auto a=point(0,time);
                d.AddLine(a,point(count-1,time),time==guide?Border:Hairline);
                if(time==guide) Text(d,{a.x+3,std::max(p.y+1,a.y-16)},13,Muted,Ms(guide).c_str());
            }
            const auto curve=[&](double Sample::*field,ImU32 tint,bool show){
                if(!show) return;
                for(std::size_t i=1;i<count;++i)
                {
                    const auto a=rows[offset+i-1].*field,b=rows[offset+i].*field;
                    if(a<0 || b<0 || rows[offset+i-1].frame+1!=rows[offset+i].frame) continue;
                    d.AddLine(point(i-1,a),point(i,b),tint,1.5f);
                    if(b>maxMs)
                    {
                        const auto cap=point(i,b);
                        d.AddTriangleFilled({cap.x-3,cap.y+3},{cap.x+3,cap.y+3},{cap.x,cap.y-3},Amber);
                    }
                }
                if(rows[offset].*field>maxMs) d.AddCircleFilled(point(0,maxMs),3,Amber);
                if(sample.*field>=0) d.AddCircleFilled(point(index-offset,sample.*field),3.5f,tint);
            };
            d.AddLine(point(index-offset,0),point(index-offset,maxMs),hover || pinned?Caption:Border);
            curve(&Sample::interval,Blue,profile.m_ShowInterval);
            curve(&Sample::render,Violet,profile.m_ShowRender);
            curve(&Sample::gpu,Sea,profile.m_ShowGpu);
            if(hover)
                ImGui::SetTooltip("Frame %llu   /   %s\nInterval %s ms     CPU %s ms     GPU %s ms\nDrag to inspect. Double-click to return to live data.",
                    static_cast<unsigned long long>(sample.frame),sample.view.c_str(),
                    Ms(sample.interval).c_str(),Ms(sample.render).c_str(),Ms(sample.gpu).c_str());
            if(hover && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) profile.Resume();
            return sample;
        }

        void Details(Profile& profile,const Sample& sample,float w,bool small)
        {
            auto& d=*ImGui::GetWindowDrawList();
            const auto top=ImGui::GetCursorScreenPos();
            Text(d,{top.x+1,top.y+5},16,Ink,(sample.view+"   #"+std::to_string(sample.frame)).c_str(),true,142);
            ImGui::Dummy({145,25});
            ImGui::SameLine(0,3);
            ImGui::BeginDisabled(!profile.m_Frozen || profile.FileCapture());
            if(Action("previous",Glyph::PrevKey,nullptr,"Previous frame",Caption,Fill::Quiet,24,false,24))
                profile.Step(-1);
            ImGui::SameLine(0,1);
            if(Action("next",Glyph::NextKey,nullptr,"Next frame",Caption,Fill::Quiet,24,false,24))
                profile.Step(1);
            ImGui::EndDisabled();
            ImGui::SameLine(0,6);
            const auto name=profile.m_Frozen?"Pinned":"Live";
            auto p=ImGui::GetCursorScreenPos();
            d.AddCircleFilled({p.x+5,p.y+12},3,profile.m_Frozen?Amber:Lime);
            Text(d,{p.x+15,p.y+5},15,Caption,name);
            ImGui::Dummy({64,24});
            ImGui::SameLine(0,2);
            ImGui::SetCursorScreenPos({top.x+w-112,top.y});
            ImGui::SetNextItemWidth(112);
            const auto range=std::to_string(profile.m_WindowFrames)+" frames";
            if(ImGui::BeginCombo("##history",range.c_str()))
            {
                for(std::size_t size:{60,120,240,360})
                    if(ImGui::Selectable((std::to_string(size)+" frames").c_str(),profile.m_WindowFrames==size))
                        profile.m_WindowFrames=size;
                ImGui::EndCombo();
            }

            constexpr Glyph icons[]{Glyph::Panel,Glyph::GraphNodes,Glyph::Layers,Glyph::Clock};
            constexpr const char* pages[]{"Frame","CPU detail","Resources","Loading"};
            for(int i=0;i<4;++i)
            {
                if(i) ImGui::SameLine(0,4);
                if(Action(pages[i],icons[i],pages[i],nullptr,i==profile.m_Page?Blue:Muted,
                    i==profile.m_Page?Fill::Active:Fill::Raised,std::floor((w-12)/4),false,25))
                    profile.m_Page=i;
            }
            const auto origin=ImGui::GetCursorScreenPos();
            const float rowH=small?18.f:22.f;
            const auto row=[&](int i,const char* left,const std::string& right,ImU32 color=Ink){
                const float y=origin.y+i*rowH;
                Text(d,{origin.x+2,y},15,Muted,left,false,140);
                Text(d,{origin.x+160,y},15,color,right.c_str(),true,w-164);
                if(ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect({origin.x,y},{origin.x+w,y+rowH}))
                    ImGui::SetTooltip("%s    %s",left,right.c_str());
            };
            auto count=[](auto n){return std::to_string(n);};
            if(profile.m_Page==0)
            {
                row(0,"Interval   /   CPU",Ms(sample.interval)+" ms     /     "+Ms(sample.render)+" ms");
                row(1,"GPU",sample.gpu<0?"Pending":Ms(sample.gpu)+" ms",Sea);
                row(2,"Slowest GPU range",sample.pass.empty()?"--":Ms(sample.slowest)+" ms    "+sample.pass,
                    sample.truncated?Amber:Sea);
                row(3,"Scene",count(sample.draws)+" draws     /     "+count(sample.passes)+" passes");
                row(4,"Surface   /   shadow",count(sample.triangles)+"    /    "+count(sample.shadowTriangles)+" tris");
                row(5,"Local video memory",sample.budget?Bytes(sample.bytes)+"   /   "+Bytes(sample.budget):"Unavailable");
            }
            else if(profile.m_Page==1)
            {
                row(0,"Panels   /   sync",Ms(sample.ui)+" ms     /     "+Ms(sample.sync)+" ms");
                row(1,"Graph build",Ms(sample.build)+" ms    "+sample.buildScope+"  "+Ms(sample.hotBuild)+" ms",Violet);
                row(2,"Top recording pass",Ms(sample.hotRecord)+" ms    "+sample.recordScope,Violet);
                row(3,"Compile   /   record",Ms(sample.compile)+" ms     /     "+Ms(sample.record)+" ms");
                row(4,"Acquire   /   submit",Ms(sample.acquire)+" ms     /     "+Ms(sample.submit)+" ms");
                row(5,"Pacing   /   present",Ms(sample.pace)+" ms     /     "+Ms(sample.present)+" ms");
            }
            else if(profile.m_Page==2)
            {
                const auto note=sample.failed?count(sample.failed)+" failed":
                    sample.staged?count(sample.staged)+" staged":count(sample.cacheHits)+" cached";
                row(0,"Virtual assets",count(sample.ready)+" ready   "+count(sample.pending)+" pending   "+
                    note,sample.failed?Amber:Caption);
                row(1,"World sync",count(sample.actorsVisited)+" actors    /    "+(sample.fullScan?"Full":"Incremental"));
                row(2,"Mesh uploads",Bytes(sample.meshBytes)+"     /     "+Ms(sample.meshUpload)+" ms");
                row(3,"Texture uploads",Bytes(sample.textureBytes)+"     /     "+Ms(sample.textureUpload)+" ms");
                row(4,"Commands uploaded",Bytes(sample.uploadBytes));
                row(5,"Transient pool",Bytes(sample.transientBytes)+"    /    "+count(sample.evictions)+" evictions");
            }
            else
            {
                if(const auto& opened=profile.m_Startup; opened && opened->Total()>0.)
                {
                    const auto& s=*opened;
                    row(0,"Time to first frame",Duration(s.Total())+(s.browser?"    From browser":"    From project file"));
                    const double spans[]{s.project,s.renderer+s.prepare,s.draw};
                    constexpr const char* names[]{"Project","Setup","First draw"};
                    constexpr ImU32 colors[]{Blue,Violet,Sea};
                    const float y=origin.y+rowH+4;
                    float x=origin.x;
                    for(int i=0;i<3;++i)
                    {
                        const float right=i==2?origin.x+w:x+w*float(spans[i]/s.Total());
                        if(right>x+1) d.AddRectFilled({x,y},{right-1,y+6},colors[i],2);
                        x=right;
                        const float start=origin.x+2+i*w/3;
                        d.AddCircleFilled({start+4,origin.y+rowH*2+5},3,colors[i]);
                        const auto label=std::string(names[i])+"  "+Duration(spans[i]);
                        Text(d,{start+13,origin.y+rowH*2-2},14,Caption,label.c_str(),false,w/3-14);
                    }
                    if(ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect({origin.x,y-3},{origin.x+w,origin.y+3*rowH}))
                        ImGui::SetTooltip("Project open   %.2f ms\nRenderer   %.2f ms\nBefore draw   %.2f ms\nFirst draw   %.2f ms",
                            s.project,s.renderer,s.prepare,s.draw);
                }
                else row(0,"Time to first frame","No startup sample",Muted);
                const auto managed=sample.managedPending?"Preparing...":
                    sample.managedCacheHit ? std::string(*sample.managedCacheHit?"Cached    ":"Compiled    ")+Duration(sample.managedBuildMs) :
                    sample.managedBuildMs>0?"Check build log":"No build requested";
                row(3,"C# preparation",managed,sample.managedPending?Amber:Caption);
                row(4,"Virtual previews",count(sample.ready)+" ready    "+count(sample.pending)+" pending    "+
                    (sample.failed ? count(sample.failed)+" failed" : count(sample.cacheHits)+" cached"),
                    sample.failed?Amber:Caption);
                row(5,"Reused this frame",count(sample.residentMeshes)+" meshes    "+count(sample.residentTextures)+
                    " textures    "+count(sample.giStaticHits+sample.giMovingHits)+" GI hits",Caption);
            }
            ImGui::Dummy({w,rowH*6});
        }
    }

    void DrawPerformancePanel(EditorContext& context)
    {
        auto& profile=context.m_Performance;
        const auto* main=ImGui::GetMainViewport();
        const bool small=main->Size.y<650;
        const float width=std::min(498.f,main->Size.x-32);
        const float height=std::min(small?390.f:488.f,main->Size.y-84);
        ImGui::SetNextWindowSize({width,height},ImGuiCond_Always);
        const float y=std::max(28.f,std::min(148.f,main->Size.y-height-36));
        ImGui::SetNextWindowPos({main->Pos.x+20,main->Pos.y+y},ImGuiCond_Appearing);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{14,10});
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding,7);
        ImGui::PushStyleColor(ImGuiCol_WindowBg,IM_COL32(25,29,35,253));
        const bool visible=ImGui::Begin("Performance",&profile.m_Open,
            ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoResize|ImGuiWindowFlags_NoDocking);
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(2);
        if(visible)
        {
            ProfileActions(profile);
            if(!profile.Samples().empty())
            {
                if(profile.m_Frozen && ImGui::IsWindowFocused() && !ImGui::GetIO().WantTextInput &&
                    !ImGui::IsPopupOpen(nullptr,ImGuiPopupFlags_AnyPopup))
                {
                    if(ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) profile.Step(-1);
                    if(ImGui::IsKeyPressed(ImGuiKey_RightArrow)) profile.Step(1);
                    if(ImGui::IsKeyPressed(ImGuiKey_Space,false)) profile.Resume();
                }
                const float w=ImGui::GetContentRegionAvail().x;
                const float col=std::floor((w-12)/3);
                Metric("interval",profile,"Interval   ms",&Sample::interval,profile.m_ShowInterval,Blue,col,small);
                ImGui::SameLine(0,6);
                Metric("cpu",profile,"CPU render   ms",&Sample::render,profile.m_ShowRender,Violet,col,small);
                ImGui::SameLine(0,6);
                Metric("gpu",profile,"GPU   ms",&Sample::gpu,profile.m_ShowGpu,Sea,col,small);
                const auto& sample=Timeline(profile,w,small?68.f:130.f);
                Details(profile,sample,w,small);
            }
            else
            {
                ImGui::Spacing();
                ImGui::TextDisabled("Waiting for the first completed frame");
            }
        }
        ImGui::End();
    }
}
#endif
