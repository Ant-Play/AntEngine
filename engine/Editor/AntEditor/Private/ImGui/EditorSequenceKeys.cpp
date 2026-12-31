#include "EditorSequenceKeys.h"
#include <algorithm>
#include <map>

namespace Ant::Editor
{
    namespace
    {
        using namespace Render;
        const SequenceKey* Locate(const LevelSequence& clip,int row,int frame)
        {
            if(row<0 || row>=int(clip.m_Tracks.size())) return nullptr;
            const auto& points=clip.m_Tracks[row].m_Keys;
            const auto hit=std::ranges::lower_bound(points,frame,{},&SequenceKey::m_Frame);
            return hit!=points.end() && hit->m_Frame==frame?&*hit:nullptr;
        }

        void Erase(LevelSequence& clip,const EditorSequenceKeys::Selection& selected)
        {
            for(int i=0;i<int(clip.m_Tracks.size());++i)
                std::erase_if(clip.m_Tracks[i].m_Keys,[&](const auto& key){return selected.contains({i,key.m_Frame});});
        }
    }

    void EditorSequenceKeys::All(const Clip& clip,int row)
    {
        selected.clear();
        for(int i=0;i<int(clip.m_Tracks.size());++i)
            if(row<0 || row==i)
                for(const auto& key:clip.m_Tracks[i].m_Keys)
                    selected.emplace_hint(selected.end(),i,key.m_Frame);
    }

    bool EditorSequenceKeys::Fits(const Clip& clip,int shift,bool duplicate) const
    {
        for(const auto& [i,frame]:selected)
        {
            if(!Locate(clip,i,frame) || shift< -frame || shift>clip.m_LastFrame-frame)
                return false;
            const int to=frame+shift;
            if(Locate(clip,i,to) && (duplicate || !selected.contains({i,to}))) return false;
        }
        return !selected.empty();
    }

    Status EditorSequenceKeys::Collect(const Clip& clip,std::vector<Saved>& entries) const
    {
        if(selected.empty()) return Status::Failure("Select one or more keys");
        entries.reserve(selected.size());
        for(const auto& [row,frame]:selected)
        {
            const auto* key=Locate(clip,row,frame);
            if(!key) return Status::Failure("A selected key is no longer available");
            entries.push_back({clip.m_Tracks[row].m_Actor,*key});
        }
        return Status::Success();
    }

    Status EditorSequenceKeys::Copy(const Clip& clip)
    {
        std::vector<Saved> next;
        if(auto status=Collect(clip,next);!status) return status;
        m_Clipboard=std::move(next);
        m_Source=clip.m_Scene;
        return Status::Success();
    }

    bool EditorSequenceKeys::HasClipboard(const Clip& clip) const
    {
        return !m_Clipboard.empty() && m_Source==clip.m_Scene;
    }

    Status EditorSequenceKeys::Insert(EditorSequence& session,const std::vector<Saved>& entries,
        int shift,bool replaceSelection)
    {
        auto next=session.Data();
        if(replaceSelection) Erase(next,selected);
        std::map<Scene::SceneObjectId,int> rows;
        for(int row=0;row<int(next.m_Tracks.size());++row) rows.emplace(next.m_Tracks[row].m_Actor,row);
        Selection result;
        // Check destinations while each track is still sorted. Moving onto
        // another selected key is legal when that key is also moving away.
        for(const auto& item:entries)
        {
            const auto found=rows.find(item.actor);
            if(found==rows.end()) return Status::Failure("A copied track is missing or was rebound");
            if(shift< -item.key.m_Frame || shift>next.m_LastFrame-item.key.m_Frame)
                return Status::Failure("Keep every key inside the sequence");
            const int target=item.key.m_Frame+shift;
            if(Locate(next,found->second,target) || !result.emplace(found->second,target).second)
                return Status::Failure("A destination frame already has a key");
        }
        for(const auto& item:entries)
        {
            auto& track=next.m_Tracks[rows.at(item.actor)];
            auto key=item.key;
            key.m_Frame+=shift;
            track.m_Keys.push_back(std::move(key));
        }
        for(auto& track:next.m_Tracks)
            std::ranges::sort(track.m_Keys,{},&Render::SequenceKey::m_Frame);
        auto applied=session.Commit(std::move(next));
        if(applied) selected.swap(result);
        return applied;
    }

    Status EditorSequenceKeys::Slide(EditorSequence& session,int shift,bool duplicate)
    {
        std::vector<Saved> items;
        if(auto status=Collect(session.Data(),items);!status) return status;
        return Insert(session,items,shift,!duplicate);
    }

    Status EditorSequenceKeys::Paste(EditorSequence& session,int frame)
    {
        if(!HasClipboard(session.Data())) return Status::Failure("Copy keys from this level first");
        if(frame<0 || frame>session.Data().m_LastFrame) return Status::Failure("Choose a valid frame");
        const auto first=std::ranges::min_element(m_Clipboard,{},[](const Saved& item){return item.key.m_Frame;});
        return Insert(session,m_Clipboard,frame-first->key.m_Frame,false);
    }

    Status EditorSequenceKeys::Remove(EditorSequence& session)
    {
        if(!Fits(session.Data(),0,false)) return Status::Failure("Select valid keys first");
        auto next=session.Data();
        Erase(next,selected);
        auto status=session.Commit(std::move(next));
        if(status) selected.clear();
        return status;
    }

    Status EditorSequenceKeys::Interpolate(EditorSequence& session,Render::SequenceInterpolation mode)
    {
        if(!Fits(session.Data(),0,false)) return Status::Failure("Select valid keys first");
        auto next=session.Data();
        for(const auto& [row,frame]:selected)
        {
            auto& track=next.m_Tracks[row];
            auto key=std::ranges::lower_bound(track.m_Keys,frame,{},&Render::SequenceKey::m_Frame);
            key->m_Blend=mode;
        }
        return session.Commit(std::move(next));
    }
}
