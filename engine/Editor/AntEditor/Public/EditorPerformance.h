#pragma once

#include "Misc/Result.h"

#include <chrono>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace Ant::Render {struct RenderFrameResult;struct SceneRenderStats;struct SceneSyncStats;}
namespace Ant::RHI {struct GpuFrameTiming;}

namespace Ant::Editor
{
    class EditorPerformance
    {
    public:
        struct Sample
        {
            std::uint64_t frame=0,fence=0;
            std::uint32_t draws=0,passes=0,width=0,height=0;
            double interval=-1,render=-1,submit=0,present=0,wait=0,sync=0,compile=0,record=0,videoQuery=0;
            double gpu=-1,slowest=-1,pace=0;
            std::uint32_t limit=0;
            std::uint64_t bytes=0,budget=0,triangles=0,shadowTriangles=0;
            std::uint32_t localFaces=0,cachedFaces=0,vsmDrawn=0,vsmResident=0;
            std::uint64_t changedPrimitives=0,residentMeshes=0,residentTextures=0,giUpload=0;
            std::uint64_t giStaticHits=0,giMovingHits=0,giCacheBytes=0;
        double giBuildMs=0,giStaticMs=0,giMovingMs=0,giPrototypesMs=0,giScheduleMs=0;
            std::size_t ready=0,pending=0,failed=0,cacheHits=0,staged=0;
            bool stationaryDepth=false,depthReused=false;
            bool managedPending=false;
            double managedBuildMs=0;
            std::optional<bool> managedCacheHit;
            bool truncated=false;
            std::string pass,view;
            double ui=-1,build=-1,acquire=-1,hotBuild=-1,hotRecord=-1;
            double meshUpload=0,textureUpload=0;
            std::string buildScope,recordScope;
            std::uint64_t actorsVisited=0,meshBytes=0,textureBytes=0,transientBytes=0;
            std::uint64_t allocations=0,reuses=0,evictions=0,uploadBytes=0;
            bool fullScan=false;
        };
        struct Startup
        {
            double project=0, renderer=0, prepare=0, draw=0;
            bool browser=false;
            [[nodiscard]] double Total() const noexcept { return project+renderer+prepare+draw; }
        };
        // This one-time measurement survives clearing or pinning the frame history.
        std::optional<Startup> m_Startup;
        struct Distribution
        {
            std::size_t count=0;
            double p50=-1,p95=-1,p99=-1,peak=-1;
        };

        void Begin(std::size_t capacity=360,bool fileCapture=false);
        void Record(const Render::RenderFrameResult& result,std::string_view view,double pace=0,std::uint32_t limit=0);
        void Annotate(const Render::SceneRenderStats* stats,std::size_t ready,std::size_t pending,std::size_t failed,
                      const Render::SceneSyncStats* sync=nullptr,std::size_t cacheHits=0,std::size_t staged=0);
        void AnnotateManagedTypes(bool pending, double elapsedMs, std::optional<bool> cacheHit);
        void Match(std::span<const RHI::GpuFrameTiming> completed);
        [[nodiscard]] Distribution Stats(double Sample::*field,std::size_t last=0) const;
        [[nodiscard]] Status WriteCsv(const std::filesystem::path& file) const;
        [[nodiscard]] const std::deque<Sample>& Samples() const noexcept {return m_Recent;}
        [[nodiscard]] bool Collecting() const noexcept {return m_FileCapture || (m_Open && !m_Frozen);}
        [[nodiscard]] bool FileCapture() const noexcept {return m_FileCapture;}
        void ResetInterval() noexcept {m_Previous.reset();}
        // Pin by frame number. deque indices change on every presentation when the ring fills.
        void FreezeAt(std::uint64_t frame) noexcept;
        void Resume() noexcept;
        void Step(int direction) noexcept;
        void FindSlowest(double Sample::*field,std::size_t last=0) noexcept;
        void BreakOnInterval(double ms) noexcept;
        [[nodiscard]] double BreakThreshold() const noexcept {return m_BreakThreshold;}
        [[nodiscard]] std::optional<std::size_t> Pinned() const noexcept;
        std::size_t m_WindowFrames=240;
        int m_Page=0;
        bool m_ShowInterval=true,m_ShowRender=true,m_ShowGpu=true;
        bool m_Open=false,m_Frozen=false,m_Save=false;
        std::uint32_t m_FrameLimit=0; // 0 follows swap-chain VSync.

    private:
        std::deque<Sample> m_Recent;
        std::optional<std::chrono::steady_clock::time_point> m_Previous;
        std::size_t m_Capacity=360;
        bool m_FileCapture=false;
        std::optional<std::uint64_t> m_Pin;
        double m_BreakThreshold=0;
    };
}
