#include "EditorProjectLoad.h"
#include "EditorContext.h"

#include <exception>
#include <utility>

namespace Ant::Editor
{
    EditorProjectLoad::~EditorProjectLoad()
    {
        if(Active())
        {
            (void)Cancel();
            m_Result.wait();
        }
    }

    Status EditorProjectLoad::Begin(EditorContext& target,EditorProjectBrowser::Request request)
    {
        if(Active()) return Status::Failure("A project is already opening");
        if(request.m_File.empty()) return Status::Failure("Choose a project file");
        if(target.IsPlaying() || target.GetDocument().IsDirty() || target.GetDocument().HasDirtyBackgroundTab() ||
           target.GetDocument().IsTransactionActive() || target.IsInspectingAsset())
            return Status::Failure("Finish the current edit before switching projects");
        m_Request=std::move(request);
        m_Phase=m_Request.m_bCreate?Phase::Creating:Phase::Indexing;
        m_Asset.clear();
        m_Scanned=m_Loaded=0;
        m_Cancel=false;
        m_Start=Clock::now();
        try
        {
            m_Result=std::async(std::launch::async,[this,&target]{
                auto& decoder=target.m_Decoder;
                struct Detach
                {
                    EditorProjectLoad*& slot;
                    ~Detach(){slot=nullptr;}
                } detach{decoder.progress};
                decoder.progress=this;
                return Activate(target);
            });
            return Status::Success();
        }
        catch(const std::exception& e) {return Status::Failure(e.what());}
    }

    bool EditorProjectLoad::Ready() const
    {
        return Active() && m_Result.wait_for(std::chrono::seconds(0))==std::future_status::ready;
    }

    EditorProjectLoad::Snapshot EditorProjectLoad::Progress() const
    {
        const auto elapsed=std::chrono::duration<double>(Clock::now()-m_Start).count();
        std::scoped_lock lock(m_Mutex);
        return {m_Request.m_File,m_Phase,m_Asset,m_Scanned,m_Loaded,elapsed,
                Active() && !m_Request.m_bCreate && m_Phase!=Phase::Ready,Cancelled()};
    }

    bool EditorProjectLoad::Cancel() noexcept
    {
        // Project creation commits a group of files. Let it complete cleanly.
        if(!Active() || m_Request.m_bCreate) return false;
        m_Cancel=true;
        return true;
    }

    Status EditorProjectLoad::Finish()
    {
        if(!Active()) return Status::Failure("No pending project");
        try
        {
            const auto result=m_Result.get();
            if(Cancelled()) return Status::Failure("Opening cancelled");
            return result;
        }
        catch(const std::exception& e) {return Status::Failure(e.what());}
        catch(...) {return Status::Failure("Failed to prepare the project");}
    }

    Status EditorProjectLoad::Activate(EditorContext& target)
    {
        auto result=Status::Success();
        if(m_Request.m_bCreate)
            result=EditorProjectBrowser::Activate(target,m_Request);
        else
        {
            if(Cancelled()) return Status::Failure("Opening cancelled");
            const auto opened=target.OpenProject(m_Request.m_File);
            if(!opened.IsValid()) return Status::Failure(opened.GetErrorMessage());
            if(Cancelled()) return Status::Failure("Opening cancelled");
            {
                std::scoped_lock lock(m_Mutex);
                m_Scanned=target.GetAssetBrowserModel().GetEntries().size();
                m_Phase=Phase::Opening;
            }
            result=target.GetDocument().OpenStartup();
        }
        if(result)
        {
            std::scoped_lock lock(m_Mutex);
            m_Scanned=target.GetAssetBrowserModel().GetEntries().size();
            m_Asset.clear();
            m_Phase=Phase::Ready;
        }
        return result;
    }

    bool EditorProjectLoad::Visiting(const std::string& name)
    {
        if(Cancelled()) return false;
        std::scoped_lock lock(m_Mutex);
        m_Asset=name;
        m_Phase=Phase::Opening;
        return true;
    }

    void EditorProjectLoad::Imported()
    {
        std::scoped_lock lock(m_Mutex);
        ++m_Loaded;
    }
}
