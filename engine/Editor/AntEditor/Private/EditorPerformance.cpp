#include "EditorPerformance.h"
#include "FirstLightRenderer.h"
#include "IO/AtomicFileWriter.h"
#include "RHIDevice.h"
#include "SceneRenderer.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>

namespace Ant::Editor
{
    void EditorPerformance::Begin(std::size_t capacity,bool fileCapture)
    {
        m_Capacity=std::clamp<std::size_t>(capacity,1,65536);
        m_Recent.clear();
        m_Previous.reset();
        m_Frozen=m_Save=false;
        m_Pin.reset();
        m_BreakThreshold=0;
        m_FileCapture=fileCapture;
    }

    void EditorPerformance::Record(const Render::RenderFrameResult& result,std::string_view view,double pace,std::uint32_t limit)
    {
        const auto& t=result.m_Timing;
        if(!result.m_bPresented || !result.m_Status || !t.m_CPUTimeline)
        {
            m_Previous.reset();
            Match(t.m_GPU);
            return;
        }
        const auto& timeline=*t.m_CPUTimeline;
        const auto end=timeline.m_PresentReturn;
        if(!m_Recent.empty() && result.m_FrameNumber<=m_Recent.back().frame)
        {
            // Renderer recreation resets both frame counters and fence values.
            // Never match a previous project's GPU timestamps to this device.
            m_Recent.clear();
            m_Previous.reset();
            m_Pin.reset();
        }
        if(m_Recent.size()==m_Capacity) m_Recent.pop_front();
        auto& s=m_Recent.emplace_back();
        s.frame=result.m_FrameNumber;
        s.fence=t.m_SubmittedFenceValue;
        s.view=view;
        s.pace=pace;
        s.limit=limit;
        s.width=timeline.m_RenderWidth;
        s.height=timeline.m_RenderHeight;
        s.draws=result.m_SubmittedDraws;
        s.passes=result.m_ExecutedPasses;
        if(m_Previous && end>*m_Previous && m_Recent.size()>1 && m_Recent[m_Recent.size()-2].frame+1==s.frame)
            s.interval=std::chrono::duration<double,std::milli>(end-*m_Previous).count();
        m_Previous=end;
        // Present pacing runs after submission. Keep it in the interval,
        // separate from renderer work and genuine allocator or present waits.
        s.render=std::max(0.,std::chrono::duration<double,std::milli>(end-timeline.m_RenderStart).count()-pace);
        s.present=t.m_PresentMilliseconds;
        s.submit=t.m_SubmitMilliseconds;
        s.wait=t.m_WaitMilliseconds;
        s.sync=t.m_SyncMilliseconds;
        s.compile=t.m_GraphCompileMilliseconds;
        s.record=t.m_RecordMilliseconds;
        s.videoQuery=t.m_VideoMemoryQueryMilliseconds;
        s.acquire=timeline.m_Phases[static_cast<std::size_t>(Render::RenderTimingStage::AcquireCommands)].m_Milliseconds;
        s.uploadBytes=t.m_RecordingResources.m_UploadBytes;
        const auto& pool=t.m_TransientResources;
        s.transientBytes=pool.m_ReservedBytes;
        s.allocations=pool.m_Allocations;
        s.reuses=pool.m_Reuses;
        s.evictions=pool.m_Evictions;
        for(const auto& event:timeline.m_Events)
        {
            if(event.m_End<event.m_Begin) continue;
            const auto ms=std::chrono::duration<double,std::milli>(event.m_End-event.m_Begin).count();
            const std::string_view name=event.m_Name;
            if(name=="Editor.Panels") s.ui=ms;
            else if(name=="BuildRenderGraph") s.build=ms;
            else if(name.starts_with("Prepare.") && name!="Prepare.View" && ms>s.hotBuild)
            {
                s.hotBuild=ms;
                s.buildScope=name.substr(8);
            }
            else if(name.starts_with("Record.") && ms>s.hotRecord)
            {
                s.hotRecord=ms;
                s.recordScope=name.substr(7);
            }
        }
        const auto& memory=t.m_RecordedVideoMemory;
        if(memory.m_bAvailable)
        {
            s.bytes=memory.m_LocalBytes;
            s.budget=memory.m_LocalBudgetBytes;
        }
        Match(t.m_GPU);
        if(m_BreakThreshold>0 && s.interval>=m_BreakThreshold)
            FreezeAt(s.frame);
    }

    std::optional<std::size_t> EditorPerformance::Pinned() const noexcept
    {
        if(!m_Frozen || !m_Pin) return {};
        const auto it=std::ranges::lower_bound(m_Recent,*m_Pin,{},&Sample::frame);
        if(it==m_Recent.end() || it->frame!=*m_Pin) return {};
        return static_cast<std::size_t>(it-m_Recent.begin());
    }

    void EditorPerformance::FreezeAt(std::uint64_t frame) noexcept
    {
        if(m_FileCapture) return;
        const auto it=std::ranges::lower_bound(m_Recent,frame,{},&Sample::frame);
        if(it==m_Recent.end() || it->frame!=frame) return;
        m_Frozen=true;
        m_Pin=frame;
        m_BreakThreshold=0;
        ResetInterval();
    }

    void EditorPerformance::Resume() noexcept
    {
        m_Frozen=false;
        m_Pin.reset();
        m_BreakThreshold=0;
        ResetInterval();
    }

    void EditorPerformance::Step(int direction) noexcept
    {
        if(m_FileCapture || m_Recent.empty()) return;
        auto i=Pinned().value_or(m_Recent.size()-1);
        if(direction<0 && i>0) --i;
        else if(direction>0 && i+1<m_Recent.size()) ++i;
        FreezeAt(m_Recent[i].frame);
    }

    void EditorPerformance::FindSlowest(double Sample::*field,std::size_t last) noexcept
    {
        const std::size_t n=last?std::min(last,m_Recent.size()):m_Recent.size();
        double peak=-1;
        std::uint64_t frame=0;
        for(auto i=m_Recent.size()-n;i<m_Recent.size();++i)
        {
            const auto& sample=m_Recent[i];
            const auto value=sample.*field;
            if(!std::isfinite(value) || value<0 || value<peak) continue;
            frame=sample.frame;
            peak=value;
        }
        if(peak>=0) FreezeAt(frame);
    }

    void EditorPerformance::BreakOnInterval(double ms) noexcept
    {
        if(m_FileCapture) return;
        if(m_Frozen) Resume();
        m_BreakThreshold=std::isfinite(ms) && ms>0?ms:0;
    }

    void EditorPerformance::Annotate(const Render::SceneRenderStats* stats,std::size_t ready,std::size_t pending,std::size_t failed,
                                     const Render::SceneSyncStats* sync,std::size_t cacheHits,std::size_t staged)
    {
        if(m_Recent.empty()) return;
        auto& sample=m_Recent.back();
        sample.ready=ready;sample.pending=pending;sample.failed=failed;sample.cacheHits=cacheHits;sample.staged=staged;
        if(sync)
        {
            sample.actorsVisited=sync->m_ActorsVisited;
            sample.changedPrimitives=sync->m_PrimitivesUpdated;
            sample.residentMeshes=sync->m_ResidentMeshesReused;
            sample.residentTextures=sync->m_ResidentTexturesReused;
            sample.fullScan=sync->m_FullScan;
            sample.meshUpload=sync->m_MeshUploadMilliseconds;
            sample.textureUpload=sync->m_TextureUploadMilliseconds;
            sample.meshBytes=sync->m_MeshUploadBytes;
            sample.textureBytes=sync->m_TextureUploadBytes;
        }
        if(stats)
        {
            sample.triangles=stats->m_SurfaceTriangles;
            sample.shadowTriangles=stats->m_ShadowTriangles;
            sample.localFaces=stats->m_LocalShadowFaces;
            sample.cachedFaces=stats->m_LocalShadowCached;
            sample.vsmDrawn=stats->m_VirtualShadow.m_RenderedPages;
            sample.vsmResident=stats->m_VirtualShadow.m_ResidentPages;
            const auto& gi=stats->m_DiffuseGI;
            sample.giBuildMs=gi.m_BuildMilliseconds;
            sample.giStaticMs=gi.m_StaticBuildMilliseconds;
            sample.giMovingMs=gi.m_MovingBuildMilliseconds;
            sample.giPrototypesMs=gi.m_MovingPrototypeMilliseconds;
            sample.giScheduleMs=gi.m_ProbeScheduleMilliseconds;
            sample.giUpload=gi.m_GeometryUploadBytes;
            sample.giStaticHits=gi.m_PreviewStaticHits;
            sample.giMovingHits=gi.m_PreviewMovingHits;
            sample.giCacheBytes=gi.m_PreviewCacheBytes;
            sample.stationaryDepth=stats->m_StationaryDepthEligible;
            sample.depthReused=stats->m_StationaryDepthReused;
        }
    }

    void EditorPerformance::AnnotateManagedTypes(bool pending, double elapsedMs, std::optional<bool> cacheHit)
    {
        if (m_Recent.empty()) return;
        auto& sample = m_Recent.back();
        sample.managedPending = pending;
        sample.managedBuildMs = elapsedMs;
        sample.managedCacheHit = cacheHit;
    }

    void EditorPerformance::Match(std::span<const RHI::GpuFrameTiming> completed)
    {
        for(const auto& gpu:completed)
        {
            if(!gpu.m_FenceValue || m_Recent.empty()) continue;
            const auto it=std::ranges::lower_bound(m_Recent,gpu.m_FrameNumber,{},&Sample::frame);
            if(it==m_Recent.end() || it->frame!=gpu.m_FrameNumber || it->fence!=gpu.m_FenceValue) continue;
            it->truncated=gpu.m_bTruncated;
            for(const auto& range:gpu.m_Ranges)
            {
                if(!std::isfinite(range.m_Milliseconds) || range.m_Milliseconds<0) continue;
                if(range.m_Name=="Frame")
                {
                    it->gpu=range.m_Milliseconds;
                    continue;
                }
                if(range.m_Milliseconds>it->slowest)
                {
                    it->slowest=range.m_Milliseconds;
                    it->pass=range.m_Name;
                }
            }
        }
    }

    EditorPerformance::Distribution EditorPerformance::Stats(double Sample::*field,std::size_t last) const
    {
        std::vector<double> samples;
        const auto n=last?std::min(last,m_Recent.size()):m_Recent.size();
        samples.reserve(n);
        for(auto i=m_Recent.size()-n;i<m_Recent.size();++i)
        {
            const double value=m_Recent[i].*field;
            if(value>=0 && std::isfinite(value)) samples.push_back(value);
        }
        if(samples.empty()) return {};
        std::ranges::sort(samples);
        const auto at=[&](std::size_t p){return samples[(samples.size()*p+99)/100-1];};
        return {samples.size(),at(50),at(95),at(99),samples.back()};
    }

    Status EditorPerformance::WriteCsv(const std::filesystem::path& file) const
    {
        if(file.empty() || m_Recent.empty()) return Status::Failure("No frames to export");
        try
        {
            // Missing asynchronous results are blank. An interval is meaningful
            // only between consecutive presents on the same renderer.
            std::ostringstream data;
            data.imbue(std::locale::classic());
            data<<"frame,fence,view,surfaceWidth,surfaceHeight,intervalMs,renderMs,recordMs,syncMs,compileMs,submitMs,"
                <<"presentMs,waitMs,memoryQueryMs,gpuMs,topPassMs,topPass,truncated,draws,passes,localBytes,budgetBytes,pacingMs,limitHz,triangles,shadowTriangles,depthEligible,depthReused,previewReady,previewPending,previewFailed,"
                <<"panelsMs,acquireMs,buildMs,topPrepareMs,topRecordMs,topPrepare,topRecord,fullScan,actorsVisited,"
                <<"meshBytes,textureBytes,meshUploadMs,textureUploadMs,transientBytes,poolAllocations,poolReuses,poolEvictions,uploadBytes,previewCacheHits,previewStaged,changedPrimitives,localShadowFaces,localShadowCached,vsmDrawn,vsmResident,residentMeshes,residentTextures,giUpload,giBuildMs,giStaticMs,giMovingMs,giPrototypesMs,giScheduleMs,giStaticHits,giMovingHits,giCacheBytes,managedPending,managedBuildMs,managedCacheHit\n";
            data<<std::fixed<<std::setprecision(6);
            const auto number=[&](double ms){if(ms>=0 && std::isfinite(ms)) data<<ms;};
            const auto quote=[&](const std::string& s){
                data<<'"';
                if(!s.empty() && std::string_view("=+-@").find(s.front())!=std::string_view::npos) data<<'\'';
                for(const char c:s)
                {
                    if(c=='"') data<<'"';
                    data<<((c=='\n' || c=='\r' || c=='\t')?' ':c);
                }
                data<<'"';
            };
            for(const auto& s:m_Recent)
            {
                data<<s.frame<<','<<s.fence<<',';quote(s.view);
                data<<','<<s.width<<','<<s.height<<',';
                for(auto ms:{s.interval,s.render,s.record,s.sync,s.compile,s.submit,s.present,s.wait,s.videoQuery,s.gpu,s.slowest})
                {
                    number(ms);
                    data<<',';
                }
                quote(s.pass);
                data<<','<<int(s.truncated)<<','<<s.draws<<','<<s.passes<<','<<s.bytes<<','<<s.budget<<','<<s.pace<<','<<s.limit
                    <<','<<s.triangles<<','<<s.shadowTriangles<<','<<int(s.stationaryDepth)<<','<<int(s.depthReused)
                    <<','<<s.ready<<','<<s.pending<<','<<s.failed;
                for(double ms:{s.ui,s.acquire,s.build,s.hotBuild,s.hotRecord}) {data<<',';number(ms);}
                data<<',';quote(s.buildScope);
                data<<',';quote(s.recordScope);
                data<<','<<int(s.fullScan)<<','<<s.actorsVisited<<','<<s.meshBytes<<','<<s.textureBytes
                    <<','<<s.meshUpload<<','<<s.textureUpload<<','<<s.transientBytes<<','<<s.allocations
                    <<','<<s.reuses<<','<<s.evictions<<','<<s.uploadBytes<<','<<s.cacheHits<<','<<s.staged
                    <<','<<s.changedPrimitives<<','<<s.localFaces<<','<<s.cachedFaces<<','<<s.vsmDrawn<<','<<s.vsmResident
                    <<','<<s.residentMeshes<<','<<s.residentTextures<<','<<s.giUpload<<','<<s.giBuildMs<<','<<s.giStaticMs
                    <<','<<s.giMovingMs<<','<<s.giPrototypesMs<<','<<s.giScheduleMs
                    <<','<<s.giStaticHits<<','<<s.giMovingHits<<','<<s.giCacheBytes
                    <<','<<int(s.managedPending)<<','<<s.managedBuildMs<<',';
                if (s.managedCacheHit) data<<int(*s.managedCacheHit);
                data<<'\n';
            }
            if(!file.parent_path().empty()) std::filesystem::create_directories(file.parent_path());
            const auto content=data.str();
            const auto result=IO::AtomicFileWriter::Write({.m_TargetPath=file,.m_Content=content,
                .m_Operation=IO::AtomicFileOperation::InstallIfAbsent});
            if(!result.m_Result.IsCommitted()) return Status::Failure(result.m_Result.m_Reason);
            return Status::Success();
        }
        catch(const std::exception& failure){return Status::Failure(failure.what());}
    }
}
