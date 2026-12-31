#pragma once

#include "EditorProjectBrowser.h"
#include "Misc/Result.h"

#include <atomic>
#include <chrono>
#include <future>
#include <mutex>
#include <string>

namespace Ant::Editor
{
    // One activation owns the target context from Begin to Finish. The launcher
    // continues to present its own world; only Snapshot crosses to the UI.
    class EditorProjectLoad final
    {
    public:
        enum class Phase { Creating, Indexing, Opening, Ready };
        struct Snapshot
        {
            std::filesystem::path project;
            Phase phase=Phase::Indexing;
            std::string asset;
            std::size_t scanned=0,loaded=0;
            double seconds=0;
            bool canCancel=false,cancelling=false;
        };

        EditorProjectLoad()=default;
        ~EditorProjectLoad();
        EditorProjectLoad(const EditorProjectLoad&)=delete;
        EditorProjectLoad& operator=(const EditorProjectLoad&)=delete;

        [[nodiscard]] Status Begin(EditorContext& target,EditorProjectBrowser::Request request);
        [[nodiscard]] bool Active() const noexcept {return m_Result.valid();}
        [[nodiscard]] bool Ready() const;
        [[nodiscard]] bool Creating() const noexcept {return m_Request.m_bCreate;}
        [[nodiscard]] GameTemplate Template() const noexcept {return m_Request.m_Template;}
        [[nodiscard]] Snapshot Progress() const;
        [[nodiscard]] bool Cancel() noexcept;
        [[nodiscard]] Status Finish();
        [[nodiscard]] bool Cancelled() const noexcept {return m_Cancel.load();}

    private:
        friend class EditorContext;
        using Clock=std::chrono::steady_clock;
        Status Activate(EditorContext& target);
        bool Visiting(const std::string& asset);
        void Imported();

        mutable std::mutex m_Mutex;
        EditorProjectBrowser::Request m_Request;
        Clock::time_point m_Start{};
        std::atomic_bool m_Cancel=false;
        std::string m_Asset;
        std::size_t m_Loaded=0,m_Scanned=0;
        Phase m_Phase=Phase::Indexing;
        std::future<Status> m_Result;
    };
}
