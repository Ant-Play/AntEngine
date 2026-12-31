#include "EditorSceneDocumentImpl.h"

#include "EditorPlacement.h"

#include <algorithm>
#include <unordered_set>

namespace Ant::Editor
{
    namespace
    {
        using Scene::SceneObjectId;
        using Serialization::SceneDocument;

        bool ReferencesUncopiedObject(const SceneDocument& doc)
        {
            std::unordered_set<SceneObjectId> local;
            for(const auto& actor:doc.m_Actors)
            {
                local.insert(actor.m_Id);
                for(const auto& part:actor.m_Components) local.insert(part.m_Id);
            }
            const auto external=[&](const auto& row){
                if(row.m_Value.GetType()!=Reflection::PropertyValueType::SceneObjectReference) return false;
                const auto id=row.m_Value.AsSceneObjectReference().m_Id;
                return id.IsValid() && !local.contains(id);
            };
            for(const auto& actor:doc.m_Actors)
            {
                if(std::ranges::any_of(actor.m_Properties,external)) return true;
                for(const auto& part:actor.m_Components)
                    if(std::ranges::any_of(part.m_Properties,external)) return true;
            }
            return false;
        }
    }

    std::size_t EditorSceneDocument::ClipboardCount() const noexcept
    {
        return m_Clipboard?m_Clipboard->m_Actors.size():0;
    }

    Ant::Status EditorSceneDocument::CopySelection(bool cut)
    {
        const auto& context=m_Impl->m_Context;
        if(!IsOpen() || context.IsPlaying() || IsTransactionActive() || context.IsInspectingAsset())
            return Status::Failure("Return to a level before copying actors");
        if(cut && !context.CanEditSelection()) return Status::Failure("Cannot cut a locked or hidden actor");
        if(const auto synced=m_Impl->SyncExternalChanges();!synced) return synced;
        const auto selected=GetSelectedActorIds();
        if(selected.empty()) return Status::Failure("Select the actors to copy");
        auto result=Ant::MakeUnique<Clipboard>();
        result->m_Cut=cut;
        result->m_Fragment.m_SceneId=GetSceneId();
        const auto status=SceneEdits::AppendActors(*m_Impl->Snapshot(),result->m_Fragment,selected,result->m_Actors,false);
        if(!status) return status;
        const auto bounds=SelectionBounds(context);
        if(bounds.valid)
        {
            const auto c=bounds.centre;
            result->m_GroundPoint=Math::Vector3(c.X(),c.Y(),c.Z()-bounds.extent.Z());
        }

        // Publish only after deletion succeeds. An invalid cut cannot destroy the previous clipboard.
        if(cut)
            if(auto removed=DeleteActors(selected);!removed) return removed;
        m_Clipboard=std::move(result);
        return Status::Success();
    }

    Ant::Status EditorSceneDocument::PasteActors(std::optional<Math::Vector3> groundPoint)
    {
        const auto& context=m_Impl->m_Context;
        if(!IsOpen() || context.IsPlaying() || IsTransactionActive() || context.IsInspectingAsset())
            return Status::Failure("Return to a level before pasting actors");
        if(!ClipboardCount()) return Status::Failure("Copy actors in this project first");
        const auto& fragment=m_Clipboard->m_Fragment;
        const bool sameScene=fragment.m_SceneId==GetSceneId();
        if(!sameScene && ReferencesUncopiedObject(fragment))
            return Status::Failure("The copied actors refer to another actor in the source level. Include it in the selection.");
        if(groundPoint && !m_Clipboard->m_GroundPoint)
            return Status::Failure("This selection has no spatial bounds. Paste in place instead.");

        std::vector<SceneObjectId> created;
        return m_Impl->Apply([&](SceneDocument& draft,SceneObjectId& primary){
            const auto first=draft.m_Actors.size();
            const auto appended=SceneEdits::AppendActors(fragment,draft,m_Clipboard->m_Actors,created,
                                                         sameScene && !m_Clipboard->m_Cut);
            if(!appended) return appended;
            if(groundPoint)
            {
                const auto delta=*groundPoint-*m_Clipboard->m_GroundPoint;
                for(auto i=first;i<draft.m_Actors.size();++i)
                {
                    auto& actor=draft.m_Actors[i];
                    const auto root=actor.m_RootComponentId;
                    if(!root.IsValid()) continue;
                    auto part=std::ranges::find(actor.m_Components,root,&Serialization::SceneComponentRecord::m_Id);
                    if(part==actor.m_Components.end()) return Status::Failure("Missing actor root");
                    auto field=std::ranges::find(part->m_Properties,"RelativeTransform",&Serialization::ScenePropertyRecord::m_Name);
                    if(field==part->m_Properties.end() || field->m_Value.GetType()!=Reflection::PropertyValueType::Transform)
                        return Status::Failure("The actor does not have a spatial transform");
                    auto pose=field->m_Value.AsTransform();
                    pose.SetLocation(pose.GetLocation()+delta);
                    field->m_Value=Reflection::PropertyValue::FromTransform(pose);
                    if(auto tracked=m_Impl->TrackPrefabProperty(draft,root,"RelativeTransform");!tracked) return tracked;
                }
            }
            primary=created.back();
            return Status::Success();
        },{},std::nullopt,&created,Impl::EditTarget::AppendActors,groundPoint?"Paste actors here":"Paste actors");
    }
}
