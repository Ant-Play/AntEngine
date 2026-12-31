#include "EditorSceneDocumentImpl.h"

#include <algorithm>
#include <map>
#include <unordered_set>

namespace Ant::Editor
{
    namespace
    {
        using Ant::Serialization::SceneDocument;
        using Ant::Serialization::IsValidEditorFolderPath;
        using Ant::Scene::SceneObjectId;
        using FolderMap = std::map<std::string, std::uint32_t, std::less<>>;

        FolderMap AllFolders(const SceneDocument& scene)
        {
            FolderMap records;
            const auto include = [&](std::string_view path) {
                while (!path.empty())
                {
                    if (!records.try_emplace(std::string(path),0).second) break;
                    const auto slash=path.rfind('/');
                    if (slash==path.npos) break;
                    path=path.substr(0,slash);
                }
            };
            for (const auto& [path,color]:scene.m_EditorFolders)
            {
                include(path);
                records[path]=color;
            }
            for (const auto& actor:scene.m_Actors)
                include(actor.m_EditorFolder);
            return records;
        }

        bool Inside(std::string_view folder,std::string_view ancestor)
        {
            return folder==ancestor || (folder.size()>ancestor.size() &&
                   folder[ancestor.size()]=='/' && folder.starts_with(ancestor));
        }

        // Dissolving one folder promotes its immediate contents, including
        // child folders. Moving or renaming a branch keeps all its descendants.
        Ant::Status Relocate(SceneDocument& scene,std::string_view from,std::string_view to,bool dissolve,
                             const EditorSceneViewState& view)
        {
            const auto dirs=AllFolders(scene);
            if (!dirs.contains(from)) return Ant::Status::Failure("Folder not found");
            if (!dissolve)
            {
                if (from==to) return Ant::Status::Success();
                if (!IsValidEditorFolderPath(to)) return Ant::Status::Failure("Invalid destination folder");
                if (Inside(to,from)) return Ant::Status::Failure("A folder cannot be moved into itself");
                if (dirs.contains(to)) return Ant::Status::Failure("Destination already exists");
            }
            const auto destination=[&](std::string_view source) {
                const auto suffix=source.substr(from.size());
                if (to.empty()) return std::string(suffix.empty()?suffix:suffix.substr(1));
                return std::string(to)+std::string(suffix);
            };

            for (const auto& [path,rgb]:dirs)
            {
                if (!Inside(path,from) || (dissolve && path==from)) continue;
                const auto target=destination(path);
                if (!IsValidEditorFolderPath(target))
                    return Ant::Status::Failure("The resulting folder path is invalid or too long");
                if (!Inside(target,from) && dirs.contains(target))
                    return Ant::Status::Failure("A folder with the same name already exists in the parent");
            }
            decltype(scene.m_EditorFolders) next;
            for (const auto& [path,color]:scene.m_EditorFolders)
            {
                if (dissolve && path==from) continue;
                next.emplace(Inside(path,from)?destination(path):path,color);
            }
            for (auto& actor:scene.m_Actors)
            {
                if (!Inside(actor.m_EditorFolder,from)) continue;
                if (view.m_Locked.contains(actor.m_Id))
                    return Ant::Status::Failure("Unlock actors in this folder before moving them");
                actor.m_EditorFolder=destination(actor.m_EditorFolder);
            }
            scene.m_EditorFolders.swap(next);
            return Ant::Status::Success();
        }
    }

    Ant::Status EditorSceneDocument::Impl::RecordFolders(const Document& next,std::string_view description)
    {
        const auto& before=*Snapshot();
        if(before.m_Actors.size()!=next.m_Actors.size())
            return Ant::Status::Failure("Folder edit changed the number of actors");
        auto change=Ant::MakeUnique<Change>();
        change->m_Folders=Ant::MakeUnique<FolderPatch>();
        auto& patch=*change->m_Folders;
        for(std::size_t index=0;index<before.m_Actors.size();++index)
        {
            const auto& a=before.m_Actors[index];
            const auto& b=next.m_Actors[index];
            if(a.m_Id!=b.m_Id) return Ant::Status::Failure("Folder edit changed actor order");
            if(a.m_EditorFolder!=b.m_EditorFolder)
                patch.m_Locations.push_back({index,a.m_Id,a.m_EditorFolder,b.m_EditorFolder});
        }
        for(const auto& [path,color]:before.m_EditorFolders)
        {
            const auto it=next.m_EditorFolders.find(path);
            if(it==next.m_EditorFolders.end())
                patch.m_Colors.push_back({path,color,{}});
            else if(it->second!=color)
                patch.m_Colors.push_back({path,color,it->second});
        }
        for(const auto& [path,color]:next.m_EditorFolders)
            if(!before.m_EditorFolders.contains(path)) patch.m_Colors.push_back({path,{},color});
        if(patch.m_Locations.empty() && patch.m_Colors.empty()) return Ant::Status::Success();
        change->m_Description=description;
        change->m_SelectionAfter=change->m_SelectionBefore=Selection();
        change->m_AdditionalBefore=AdditionalSelection();
        change->m_AdditionalAfter=change->m_AdditionalBefore;
        patch.m_Bytes=sizeof(FolderPatch)+patch.m_Locations.capacity()*sizeof(FolderPatch::Location)+
            patch.m_Colors.capacity()*sizeof(FolderPatch::Color);
        for(const auto& link:patch.m_Locations) patch.m_Bytes+=link.m_Before.capacity()+link.m_After.capacity();
        for(const auto& item:patch.m_Colors) patch.m_Bytes+=item.m_Path.capacity();
        if(change->Cost()>MaxHistoryBytes)
            return Ant::Status::Failure("Folder edit exceeds the undo memory budget");
        if(auto applied=ApplyFolders(patch,true);!applied) return applied;
        AppendHistory(std::move(change));
        return Ant::Status::Success();
    }

    Ant::Status EditorSceneDocument::Impl::ApplyFolders(const FolderPatch& patch,bool forward)
    {
        // The initial candidate has gone through the typed scene validator.
        // Replaying these editor-only fields cannot mutate a live component.
        // Prepare every allocation and check all the source values before the
        // first swap, including an absent color versus an explicit black one.
        const bool track=m_TracksCleanProperties || !Dirty();
        auto& scene=WorkingDocument();
        std::vector<std::string> changes;
        changes.reserve(patch.m_Locations.size());
        auto cleanPaths=m_CleanPaths;
        for(const auto& entry:patch.m_Locations)
        {
            const auto& source=forward?entry.m_Before:entry.m_After;
            const auto& target=forward?entry.m_After:entry.m_Before;
            if(entry.m_Index>=scene.m_Actors.size() || scene.m_Actors[entry.m_Index].m_Id!=entry.m_Id ||
               scene.m_Actors[entry.m_Index].m_EditorFolder!=source)
                return Ant::Status::Failure("The actor moved outside this folder edit");
            changes.push_back(target);
            if(track)
            {
                const auto [it,inserted]=cleanPaths.try_emplace(entry.m_Id,source);
                if(!inserted && it->second==target) cleanPaths.erase(it);
            }
        }
        std::optional<Palette> modified;
        auto cleanPalette=m_CleanPalette;
        if(!patch.m_Colors.empty())
        {
            modified=scene.m_EditorFolders;
            for(const auto& entry:patch.m_Colors)
            {
                const auto& source=forward?entry.m_Before:entry.m_After;
                const auto& target=forward?entry.m_After:entry.m_Before;
                const auto it=modified->find(entry.m_Path);
                if(source?(it==modified->end() || it->second!=*source):it!=modified->end())
                    return Ant::Status::Failure("Folder definitions changed outside this edit");
                if(target) modified->insert_or_assign(entry.m_Path,*target);
                else modified->erase(it);
            }
            if(track && !cleanPalette) cleanPalette=scene.m_EditorFolders;
            if(cleanPalette && *cleanPalette==*modified) cleanPalette.reset();
        }
        for(std::size_t i=0;i<changes.size();++i)
            scene.m_Actors[patch.m_Locations[i].m_Index].m_EditorFolder.swap(changes[i]);
        if(modified) scene.m_EditorFolders.swap(*modified);
        m_CleanPalette.swap(cleanPalette);
        m_CleanPaths.swap(cleanPaths);
        m_TracksCleanProperties=track;
        m_ImageInvalid=true;
        ++m_FolderRevision;
        m_Timing.m_AffectedObjects=changes.size()+patch.m_Colors.size();
        return Ant::Status::Success();
    }

    std::uint64_t EditorSceneDocument::GetFolderRevision() const noexcept
    {
        return m_Impl->m_FolderRevision;
    }

    std::vector<EditorSceneDocument::Folder> EditorSceneDocument::GetFolders() const
    {
        std::vector<Folder> folders;
        if (const auto* snapshot=m_Impl->Snapshot())
            for (const auto& [path,rgb]:AllFolders(*snapshot))
                folders.push_back({path,rgb});
        return folders;
    }

    std::vector<EditorSceneDocument::FolderEntry> EditorSceneDocument::GetActorFolders() const
    {
        std::vector<FolderEntry> folders;
        if (const auto* snapshot=m_Impl->Snapshot())
            for (const auto& actor:snapshot->m_Actors)
                if (!actor.m_EditorFolder.empty())
                    folders.push_back({actor.m_Id,actor.m_EditorFolder});
        return folders;
    }

    Ant::Status EditorSceneDocument::CreateFolder(std::string path,std::uint32_t rgb)
    {
        if (!IsValidEditorFolderPath(path) || rgb>0xffffff)
            return Ant::Status::Failure("Invalid folder name or color");
        const auto selection=GetSelectedActorIds();
        return m_Impl->Apply([&](auto& scene,auto&) {
            if (AllFolders(scene).contains(path)) return Ant::Status::Failure("Folder already exists");
            scene.m_EditorFolders.emplace(path,rgb);
            return Ant::Status::Success();
        },{},std::nullopt,&selection,Impl::EditTarget::Folders,"Create folder");
    }

    Ant::Status EditorSceneDocument::SetFolderColor(std::string_view path,std::uint32_t rgb)
    {
        const auto selection=GetSelectedActorIds();
        return m_Impl->Apply([&](auto& scene,auto&) {
            if (!AllFolders(scene).contains(path) || rgb>0xffffff)
                return Ant::Status::Failure("Invalid folder or color");
            scene.m_EditorFolders[std::string(path)]=rgb;
            return Ant::Status::Success();
        },{},std::nullopt,&selection,Impl::EditTarget::Folders,"Change folder color");
    }

    Ant::Status EditorSceneDocument::MoveFolder(std::string_view from,std::string_view to)
    {
        const auto selection=GetSelectedActorIds();
        return m_Impl->Apply([&](auto& scene,auto&) {
            return Relocate(scene,from,to,false,m_Impl->m_Context.SceneView());
        },{},std::nullopt,&selection,Impl::EditTarget::Folders,"Move or rename folder");
    }

    Ant::Status EditorSceneDocument::DissolveFolder(std::string_view path)
    {
        const auto split=path.rfind('/');
        const auto parent=split==path.npos?std::string_view{}:path.substr(0,split);
        const auto selection=GetSelectedActorIds();
        return m_Impl->Apply([&](auto& scene,auto&) {
            return Relocate(scene,path,parent,true,m_Impl->m_Context.SceneView());
        },{},std::nullopt,&selection,Impl::EditTarget::Folders,"Remove folder");
    }

    Ant::Status EditorSceneDocument::MoveToFolder(std::span<const SceneObjectId> ids,std::string folder)
    {
        if (ids.empty()) return Ant::Status::Failure("Select actors for the folder");
        if (!folder.empty() && !IsValidEditorFolderPath(folder))
            return Ant::Status::Failure("Enter a valid slash-separated folder path");
        const auto& view=m_Impl->m_Context.SceneView();
        const auto selection=GetSelectedActorIds();
        return m_Impl->Apply([&](auto& scene,auto&) {
            std::unordered_set<SceneObjectId> pending(ids.begin(),ids.end());
            for (auto& actor:scene.m_Actors)
                if (pending.erase(actor.m_Id))
                {
                    if (view.m_Locked.contains(actor.m_Id)) return Ant::Status::Failure("Unlock the actor before moving it");
                    actor.m_EditorFolder=folder;
                }
            if (!pending.empty()) return Ant::Status::Failure("An actor is no longer in this scene");
            return Ant::Status::Success();
        },{},std::nullopt,&selection,Impl::EditTarget::Folders,"Organize actors");
    }
}
