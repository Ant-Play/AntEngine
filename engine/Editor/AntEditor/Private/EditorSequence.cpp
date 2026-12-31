#include "EditorSequence.h"
#include "EditorMovieWriter.h"

#include "Actor.h"
#include "EditorContext.h"
#include "IO/AtomicFileWriter.h"
#include "Serialization/Json.h"

#include <algorithm>
#include <chrono>
#include <utility>
#include <cmath>
#include <fstream>
#include <stdexcept>

namespace Ant::Editor
{
    namespace
    {
        using namespace Ant::Render;
        namespace fs=std::filesystem;

        void Upsert(LevelSequence& clip,Scene::SceneObjectId id,const std::string& label,SequenceKey key)
        {
            auto it=std::ranges::find(clip.m_Tracks,id,&SequenceTrack::m_Actor);
            if(it==clip.m_Tracks.end())
            {
                SequenceTrack row{id,label.empty()?id.ToString():label,false,{}};
                if(id.IsValid()) it=clip.m_Tracks.insert(clip.m_Tracks.end(),std::move(row));
                else it=clip.m_Tracks.insert(clip.m_Tracks.begin(),std::move(row));
            }
            if(auto existing=std::ranges::find(it->m_Keys,key.m_Frame,&SequenceKey::m_Frame);existing!=it->m_Keys.end())
                key.m_Blend=existing->m_Blend;
            it->SetKey(key);
        }
    }

    void EditorSequence::Invalidate(std::string error)
    {
        StopPreview();
        m_Error=std::move(error);
    }

    bool EditorSequence::Matches(const EditorContext& context) const
    {
        return m_Project==context.GetProjectContext().GetProjectFile() &&
               m_Document==context.GetDocument().GetSceneId() && m_Level==context.GetDocument().GetPath();
    }

    Status EditorSequence::Open(const EditorContext& context)
    {
        if(Matches(context) && !m_History.empty() && m_Error.empty())
        {
            m_Open=true;
            return Status::Success();
        }
        return Reload(context);
    }

    Status EditorSequence::Reload(const EditorContext& context)
    {
        if(auto status=FlushWrites();!status) return status;
        m_DraftPath.clear();
        CancelExport();
        m_Open=true;
        StopPreview();
        ++m_Revision;
        m_Path.clear();
        m_Error.clear();
        m_History.clear();
        m_Fingerprint.clear();
        m_Clip={};
        m_Frame=0;
        m_Cursor=0;
        const auto& doc=context.GetDocument();
        m_Project=context.GetProjectContext().GetProjectFile();
        m_Document=doc.GetSceneId();
        m_Level=doc.GetPath();
        if(!doc.IsOpen() || m_Level.empty() || m_Project.empty())
        {
            Invalidate("Save this level to create a sequence.");
            return Status::Failure(m_Error);
        }
        try
        {
            const auto id=Guid::Parse(context.GetGameplaySceneKey());
            if(!id || id.GetValue().IsZero()) throw std::runtime_error("This level has no persistent ID");
            m_Clip.m_Scene=id.GetValue();
            m_Path=context.GetProjectContext().GetProjectRoot()/SequenceFile(m_Clip.m_Scene);
            std::string data;
            if(fs::exists(m_Path))
            {
                if(fs::file_size(m_Path)>Clip::MaxFileBytes) throw std::runtime_error("Sequence is too large");
                const auto bytes=Asset::ReadAssetSourceFile(m_Path);
                if(!bytes) throw std::runtime_error(bytes.GetError());
                data=bytes.GetValue();
                m_Clip=Clip::Parse(data,m_Clip.m_Scene);
                m_Fingerprint=IO::AtomicFileWriter::ComputeFingerprint(data).ToHexString();
            }
            else data=m_Clip.Serialize();
            m_History.push_back(std::move(data));
            return Status::Success();
        }
        catch(const std::exception& ex)
        {
            Invalidate(ex.what());
            return Status::Failure(m_Error);
        }
    }

    void EditorSequence::Close()
    {
        if(!FlushWrites()) return;
        StopPreview();
        m_Open=false;
    }

    void EditorSequence::Synchronize(const EditorContext& context)
    {
        if(!m_Open || !CollectWrites(false)) return;
        if(!Matches(context)) (void)Reload(context);
        if(context.IsPlaying() || context.IsInspectingAsset() || context.GetDocument().IsTransactionActive())
            StopPreview();
    }

    int EditorSequence::Current() const noexcept {return static_cast<int>(std::lround(Frame()));}

    bool EditorSequence::HasCamera() const noexcept
    {
        return std::ranges::any_of(m_Clip.m_Tracks,[](const auto& track){
            return track.IsCamera() && !track.m_Muted && !track.m_Keys.empty();
        });
    }

    void EditorSequence::Seek(double frame,bool preview) noexcept
    {
        if(m_Export) return;
        m_Frame=std::isfinite(frame)?std::clamp(frame,0.,double(m_Clip.m_LastFrame)):0.;
        m_Running=false;
        m_Preview=preview && CanEdit() && m_Clip.HasKeys();
    }

    void EditorSequence::StopPreview() noexcept
    {
        CancelExport();
        m_Preview=false;
        m_Running=false;
    }

    void EditorSequence::TogglePlay() noexcept
    {
        if(m_Export || !CanEdit() || !m_Clip.HasKeys()) return;
        m_Running=!m_Running;
        m_Preview=true;
        if(m_Running && m_Frame>=m_Clip.m_LastFrame) m_Frame=0;
    }

    void EditorSequence::Advance(double seconds) noexcept
    {
        if(!m_Running || !std::isfinite(seconds) || seconds<=0) return;
        const auto next=m_Frame+seconds*m_Rate*m_Clip.m_Rate;
        if(!m_Loop && next>=m_Clip.m_LastFrame)
        {
            m_Running=false;
            m_Frame=m_Clip.m_LastFrame;
            return;
        }
        m_Frame=m_Loop?std::fmod(next,m_Clip.m_LastFrame+1.):next;
    }

    EditorSequence::~EditorSequence()
    {
        try
        {
            if(!FlushWrites() && m_Unwritten) (void)PreserveDraft();
        }
        catch(...) {} // The listener handles failure during a normal close.
    }

    EditorSequence::WriteResult EditorSequence::Publish(const fs::path& path,
        std::string_view data,std::string_view expected)
    {
        using namespace IO;
        try
        {
            fs::create_directories(path.parent_path());
            auto pending=AtomicFileWriter::Prepare({.m_TargetPath=path,.m_Content=data,
                .m_Operation=expected.empty()?AtomicFileOperation::InstallIfAbsent:AtomicFileOperation::ReplaceExisting});
            if(!pending)
                return WriteResult::Failure("Cannot write the sequence. "+pending.GetError().m_Reason);
            if(!expected.empty() && pending.GetValue().GetEvidence().m_Baseline.m_Content.ToHexString()!=expected)
                return WriteResult::Failure("The sequence changed outside this editor. Reload before editing.");
            auto fingerprint=AtomicFileWriter::ComputeFingerprint(data).ToHexString();
            const auto saved=AtomicFileWriter::Commit(std::move(pending.GetValue()));
            if(!saved.m_Result.IsCommitted())
                return WriteResult::Failure("Could not save the sequence. "+saved.m_Result.m_Reason);
            return WriteResult::Success(std::move(fingerprint));
        }
        catch(const std::exception& error) {return WriteResult::Failure(error.what());}
    }

    void EditorSequence::BeginWrite(std::string bytes)
    {
        // No world, history, or editor object may be accessed by the writer.
        m_Writing=std::async(std::launch::async,[file=m_Path,baseline=m_Fingerprint,data=std::move(bytes)]{
            return Publish(file,data,baseline);
        });
    }

    Status EditorSequence::CollectWrites(bool wait)
    {
        if(m_Unwritten) return Status::Failure(m_Error);
        const auto failed=[&](std::string issue){
            m_Successor.clear();
            m_Unwritten=true;
            Invalidate(std::move(issue));
            return Status::Failure(m_Error);
        };
        try
        {
            while(m_Writing.valid())
            {
                if(!wait && m_Writing.wait_for(std::chrono::seconds(0))!=std::future_status::ready) break;
                auto result=m_Writing.get();
                if(!result) return failed(result.GetError());
                m_Fingerprint=std::move(result.GetValue());
                if(!m_Successor.empty()) BeginWrite(std::exchange(m_Successor,{}));
            }
            return Status::Success();
        }
        catch(const std::exception& error) { return failed(error.what()); }
    }

    Status EditorSequence::FlushWrites()
    {
        return CollectWrites(true);
    }

    Status EditorSequence::RetryWrite()
    {
        if(!m_Unwritten || m_History.empty()) return Status::Failure("There is no pending sequence edit");
        auto result=Publish(m_Path,m_History[m_Cursor],m_Fingerprint);
        if(!result)
        {
            m_Error=result.GetError();
            return Status::Failure(m_Error);
        }
        m_Fingerprint=std::move(result.GetValue());
        m_Error.clear();
        m_Unwritten=false;
        return Status::Success();
    }

    Status EditorSequence::PreserveDraft()
    {
        if(!m_Unwritten || m_History.empty()) return Status::Failure("There is no pending sequence edit");
        const auto name=m_Clip.m_Scene.ToString()+"-"+Guid::NewGuid().ToString()+".json";
        const auto path=m_Project.parent_path()/"Saved/Editor/SequenceRecovery"/name;
        const auto saved=Publish(path,m_History[m_Cursor],{});
        if(!saved) return Status::Failure(saved.GetError());
        m_DraftPath=path;
        m_Error="Draft preserved in Saved/Editor/SequenceRecovery/"+name+". Reload to read the level sequence.";
        m_Unwritten=false;
        return Status::Success();
    }

    Status EditorSequence::DiscardDraft(const EditorContext& context)
    {
        if(!m_Unwritten) return Status::Failure("There is no pending sequence edit");
        m_Unwritten=false;
        return Reload(context);
    }

    Status EditorSequence::Write(std::string_view data)
    {
        if(auto ready=CollectWrites(!m_Interactive);!ready) return ready;
        if(m_Interactive)
        {
            if(m_Writing.valid()) m_Successor=std::string(data);
            else BeginWrite(std::string(data));
        }
        else
        {
            auto result=Publish(m_Path,data,m_Fingerprint);
            if(!result)
            {
                Invalidate(result.GetError());
                return Status::Failure(m_Error);
            }
            m_Fingerprint=std::move(result.GetValue());
        }
        ++m_Revision;
        return Status::Success();
    }

    Status EditorSequence::Commit(Clip clip)
    {
        if(!m_Interactive && Saving()) if(auto pending=FlushWrites();!pending) return pending;
        if(m_Export || !CanEdit() || clip.m_Scene!=m_Clip.m_Scene) return Status::Failure("No matching level sequence");
        try
        {
            auto data=clip.Serialize();
            if(data==m_History[m_Cursor]) return Status::Success();
            m_History.reserve(m_Cursor+2);
            if(auto status=Write(data);!status) return status;
            m_History.resize(m_Cursor+1);
            m_History.push_back(std::move(data));
            std::size_t bytes=0;
            for(const auto& h:m_History) bytes+=h.size();
            while(m_History.size()>48 || bytes>24*1024*1024)
            {
                bytes-=m_History.front().size();
                m_History.erase(m_History.begin());
            }
            m_Cursor=m_History.size()-1;
            m_Clip=std::move(clip);
            Seek(std::min(m_Frame,double(m_Clip.m_LastFrame)),m_Preview);
            return Status::Success();
        }
        catch(const std::exception& ex){return Status::Failure(ex.what());}
    }

    Status EditorSequence::History(bool redo)
    {
        if(m_Export || (redo?!CanRedo():!CanUndo())) return Status::Failure("Sequence history has no such entry");
        try
        {
            const auto target=redo?m_Cursor+1:m_Cursor-1;
            auto next=Clip::Parse(m_History[target],m_Clip.m_Scene);
            if(auto status=Write(m_History[target]);!status) return status;
            m_Clip=std::move(next);
            m_Cursor=target;
            Seek(m_Frame,m_Preview);
            return Status::Success();
        }
        catch(const std::exception& ex){return Status::Failure(ex.what());}
    }

    Status EditorSequence::KeyActors(const EditorContext& context)
    {
        if(!Matches(context) || context.IsPlaying() || context.GetDocument().IsTransactionActive())
            return Status::Failure("Finish the level edit first");
        auto next=m_Clip;
        const auto targets=context.GetDocument().GetSelectedActorIds();
        if(targets.empty()) return Status::Failure("Select at least one actor");
        const auto& objects=context.GetWorld().GetSceneObjectRegistry();
        for(auto id:targets)
        {
            const auto* actor=objects.ResolveActor(id).m_Actor;
            if(!actor || !actor->GetRootComponent() || !context.SceneView().Editable(id))
                return Status::Failure("The selection includes a locked, hidden or rootless actor");
            Upsert(next,id,actor->GetDebugLabel(),Key{Current(),actor->GetActorTransform()});
        }
        return Commit(std::move(next));
    }

    Status EditorSequence::KeyCamera(const EditorContext& context,int bookmark)
    {
        if(!Matches(context) || context.IsPlaying() || context.GetDocument().IsTransactionActive())
            return Status::Failure("Finish the level edit first");
        const auto& state=context.SceneView();
        if(bookmark<-1 || bookmark>=int(state.m_Bookmarks.size())) return Status::Failure("Invalid bookmark");
        const auto& camera=bookmark<0?state.m_LastView:state.m_Bookmarks[bookmark];
        if(!camera || camera->m_Projection) return Status::Failure("Choose a perspective camera view first");
        auto next=m_Clip;
        Upsert(next,{},"Camera",Key{Current(),camera->m_Pose,SequenceInterpolation::Smooth,
            camera->m_Fov,camera->m_Near,camera->m_Far});
        return Commit(std::move(next));
    }

    Status EditorSequence::AddMarker(std::string label)
    {
        auto next=m_Clip;
        auto it=std::ranges::lower_bound(next.m_Markers,Current(),{},&SequenceMarker::m_Frame);
        if(it==next.m_Markers.end() || it->m_Frame!=Current())
            next.m_Markers.insert(it,{Current(),std::move(label)});
        else it->m_Name=std::move(label);
        return Commit(std::move(next));
    }

    Status EditorSequence::BeginExport(const EditorContext& context,int first,int last,bool movie,
                                       SequenceOutputSize resolution)
    {
        if(auto status=FlushWrites();!status) return status;
        if(!CanEdit() || !Matches(context) || context.IsPlaying() || context.IsInspectingAsset() ||
           context.GetDocument().IsTransactionActive() || m_Export || !m_Clip.HasKeys())
            return Status::Failure("Open a sequence with at least one active track");
        if(first<0 || last<first || last>m_Clip.m_LastFrame) return Status::Failure("Invalid sequence frame range");
        if(!resolution.IsViewport() && !resolution.Supported(movie))
            return Status::Failure("Unsupported output size. Choose 128 to 3840 per side, at most 3840 x 2160 pixels in total, and even dimensions for MP4.");
        for(const auto& track:m_Clip.m_Tracks)
            if(!track.IsCamera() && !track.m_Muted && !track.m_Keys.empty())
            {
                auto* actor=context.GetWorld().GetSceneObjectRegistry().ResolveActor(track.m_Actor).m_Actor;
                if(!actor || !actor->GetRootComponent()) return Status::Failure("Missing sequence actor: "+track.m_Name);
            }
        auto directory=context.GetProjectContext().GetProjectRoot()/"Saved/Sequences"/("Take-"+Guid::NewGuid().ToString());
        std::error_code error;
        if(!fs::create_directories(directory,error)) return Status::Failure("Cannot create the take directory: "+error.message());
        Export take{first,last,first,WarmupFrames,0,0,Frame(),Viewing(),directory,{},resolution};
        if(movie) take.m_Movie=Ant::MakeShared<EditorMovieWriter>();
        Seek(first);
        m_Export=take;
        return Status::Success();
    }

    bool EditorSequence::NeedsCapture(bool preparing) noexcept
    {
        if(!m_Export) return false;
        if(preparing)
        {
            m_Export->m_Warmup=WarmupFrames;
            return false;
        }
        if(m_Export->m_Warmup>0) {--m_Export->m_Warmup;return false;}
        return true;
    }

    void EditorSequence::CancelExport() noexcept
    {
        if(!m_Export) return;
        const double frame=m_Export->m_Restore;
        const bool preview=m_Export->m_Preview;
        m_Export.reset();
        Seek(frame,preview);
    }

    Status EditorSequence::ExportFrame(std::uint32_t width,std::uint32_t height,std::uint32_t pitch,
                                        std::span<const std::byte> pixels)
    {
        if(!m_Export || m_Export->m_Warmup) return Status::Failure("The sequence is not ready for export");
        auto& take=*m_Export;
        if(!take.m_Resolution.IsViewport() && (width!=take.m_Resolution.m_Width || height!=take.m_Resolution.m_Height))
            return Status::Failure("Render target did not match the requested sequence size.");
        if(take.m_Width && (width!=take.m_Width || height!=take.m_Height))
            return Status::Failure("Viewport size changed. Stopped before writing a mismatched frame.");
        take.m_Width=width;
        take.m_Height=height;
        const auto wrote=take.m_Movie?take.m_Movie->Append(take.m_Directory,m_Clip.m_Rate,width,height,pitch,pixels):
            SaveSequenceImage(take.m_Directory,take.m_Next,width,height,pitch,pixels);
        if(!wrote) return wrote;
        if(take.m_Next<take.m_Last) {m_Frame=++take.m_Next;return Status::Success();}
        if(take.m_Movie)
        {
            if(auto movie=take.m_Movie->Finish();!movie) return movie;
            width&=~1u;height&=~1u;
        }
        using Json::Value;
        const auto bytes=Json::Write(Value::FromObject({
            {"Format",Value::FromString(take.m_Movie?"H264":"PNG")},
            {"Version",Value::FromInt64(1)},{"Scene",Value::FromString(m_Clip.m_Scene.ToString())},
            {"FirstFrame",Value::FromInt64(take.m_First)},{"LastFrame",Value::FromInt64(take.m_Last)},
            {"FramesPerSecond",Value::FromInt64(m_Clip.m_Rate)},{"Width",Value::FromUInt64(width)},
            {"Height",Value::FromUInt64(height)}}),true);
        auto saved=IO::AtomicFileWriter::Write({.m_TargetPath=take.m_Directory/"manifest.json",.m_Content=bytes,
                                                .m_Operation=IO::AtomicFileOperation::InstallIfAbsent});
        if(!saved.m_Result.IsCommitted()) return Status::Failure(saved.m_Result.m_Reason);
        CancelExport();
        return Status::Success();
    }

    Status EditorSequence::ApplyPose(EditorContext& context,int track)
    {
        if(m_Export || !CanEdit() || !Matches(context) || context.IsPlaying() || context.GetDocument().IsTransactionActive() ||
           track<0 || track>=int(m_Clip.m_Tracks.size())) return Status::Failure("Select a valid track first");
        const auto& row=m_Clip.m_Tracks[track];
        const auto key=row.Sample(Frame());
        if(!key || row.IsCamera() || !context.SceneView().Editable(row.m_Actor))
            return Status::Failure("Choose an unmuted track for an editable actor");
        auto result=context.GetDocument().SetTransform(row.m_Actor,key->m_Pose);
        if(result) StopPreview();
        return result;
    }
}
