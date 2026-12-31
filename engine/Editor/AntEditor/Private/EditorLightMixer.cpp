#include "EditorLightMixer.h"
#include "EditorContext.h"
#include "Actor.h"
#include "DirectionalLightComponent.h"
#include "SkyLightComponent.h"
#include "SpotLightComponent.h"

#include <algorithm>
#include <cmath>

namespace Ant::Editor
{
    bool EditorLightMixer::Current(const EditorContext& context) const
    {
        return m_Revision==context.GetWorld().GetMutationRevision() && m_Scene==context.GetDocument().GetSceneId();
    }

    void EditorLightMixer::Refresh(const EditorContext& context)
    {
        if(Current(context)) return;
        const auto scene=context.GetDocument().GetSceneId();
        // A registry refresh can replace every component handle. Preserve
        // drafts only for lights with the same identity and source settings.
        std::map<Scene::SceneObjectId,std::size_t> previous;
        if(scene==m_Scene)
            for(std::size_t i=0;i<m_Rows.size();++i)
                previous.emplace(m_Rows[i].m_Component,i);
        auto old=std::move(m_Rows);
        m_Rows.clear();
        m_Layer.Reset();
        const auto solo=std::exchange(m_Solo,std::nullopt);
        context.GetWorld().ForEachActor([&](const Scene::Actor& actor){
            if(actor.IsPendingKill()) return;
            actor.ForEachComponent([&](const Scene::ActorComponent& component){
                EditorLightRow row;
                if(const auto* sun=dynamic_cast<const Scene::DirectionalLightComponent*>(&component))
                {
                    row.m_Type=EditorLightType::Sun;
                    row.m_Source={sun->GetLightColor(),sun->GetIntensity()};
                    row.m_Enabled=sun->IsLightEnabled();
                }
                else if(const auto* sky=dynamic_cast<const Scene::SkyLightComponent*>(&component))
                {
                    row.m_Type=EditorLightType::Sky;
                    const auto& rig=sky->GetLightingSettings();
                    row.m_Source={rig.m_SkyColor,rig.m_Intensity};
                }
                else if(const auto* local=dynamic_cast<const Scene::PointLightComponent*>(&component))
                {
                    row.m_Type=dynamic_cast<const Scene::SpotLightComponent*>(local)?EditorLightType::Spot:EditorLightType::Point;
                    const auto& source=local->GetLightingSettings();
                    row.m_Source={source.m_Color,source.m_Intensity,source.m_Range};
                    row.m_MinRange=source.m_SourceLength*.5f;
                    row.m_Enabled=source.m_Enabled;
                }
                else return;
                row.m_Enabled&=component.IsActive();
                row.m_Actor=actor.GetSceneObjectId();
                row.m_Key={actor.GetHandle(),component.GetHandle()};
                row.m_Component=component.GetSceneObjectId();
                row.m_Name=actor.GetDebugLabel();
                if(row.m_Name.empty()) row.m_Name="Light";
                row.m_Draft=row.m_Source;
                m_Rows.push_back(std::move(row));
            });
        });
        std::ranges::sort(m_Rows,[](const auto& a,const auto& b){
            return a.m_Type!=b.m_Type?a.m_Type<b.m_Type:a.m_Key<b.m_Key;
        });
        for(std::size_t i=0;i<m_Rows.size();++i)
        {
            auto& row=m_Rows[i];
            const auto match=previous.find(row.m_Component);
            if(!row.m_Enabled || match==previous.end()) continue;
            const auto& before=old[match->second];
            if(before.m_Actor!=row.m_Actor || before.m_Type!=row.m_Type) continue;
            if(before.m_Source==row.m_Source) (void)Adjust(i,before.m_Draft);
            row.m_Muted=before.m_Muted;
            if(solo==match->second) m_Solo=i;
        }
        m_Revision=context.GetWorld().GetMutationRevision();
        m_Scene=scene;
    }

    std::size_t EditorLightMixer::Changed() const
    {
        return std::ranges::count_if(m_Rows,&EditorLightRow::Changed);
    }

    bool EditorLightMixer::Adjust(std::size_t index,Render::SceneLightValues values)
    {
        if(index>=m_Rows.size()) return false;
        auto& row=m_Rows[index];
        const auto valid=[](float x){return std::isfinite(x) && x>=0;};
        if(!row.m_Enabled || !valid(values.m_Intensity) ||
           !valid(values.m_Color.R()) || !valid(values.m_Color.G()) || !valid(values.m_Color.B()) ||
           values.m_Color.A()!=row.m_Source.m_Color.A() || !valid(values.m_Range) ||
           (row.Local()?(values.m_Range<=0 || values.m_Range<row.m_MinRange):values.m_Range!=0))
            return false;
        if(row.m_Draft!=values)
        {
            row.m_Draft=values;
            m_Layer.Reset();
        }
        return true;
    }

    void EditorLightMixer::ToggleSolo(std::size_t index)
    {
        if(index>=m_Rows.size() || !m_Rows[index].m_Enabled) return;
        if(m_Solo==index) m_Solo.reset();
        else m_Solo=index;
        m_Layer.Reset();
    }

    void EditorLightMixer::ToggleMute(std::size_t index)
    {
        if(index>=m_Rows.size() || !m_Rows[index].m_Enabled) return;
        m_Rows[index].m_Muted=!m_Rows[index].m_Muted;
        if(m_Solo==index) m_Solo.reset();
        m_Layer.Reset();
    }

    void EditorLightMixer::Reset()
    {
        for(auto& row:m_Rows)
        {
            row.m_Draft=row.m_Source;
            row.m_Muted=false;
        }
        m_Solo.reset();
        m_Layer.Reset();
    }

    SharedPtr<const Render::SceneLightPreview> EditorLightMixer::Preview(const EditorContext& context)
    {
        if(context.IsPlaying() || context.IsInspectingAsset() || !Current(context)) return {};
        if(!m_Layer)
        {
            auto layer=MakeShared<Render::SceneLightPreview>();
            for(std::size_t i=0;i<m_Rows.size();++i)
            {
                const auto& row=m_Rows[i];
                if(!row.m_Enabled) continue;
                auto value=row.m_Draft;
                if(m_Solo?m_Solo!=i:row.m_Muted) value.m_Intensity=0;
                layer->m_Values.emplace(row.m_Key,value);
            }
            m_Layer=std::move(layer);
        }
        return m_Layer;
    }

    Status EditorLightMixer::Apply(EditorContext& context)
    {
        if(!Current(context)) return Status::Failure("The scene changed. Review the lights again.");
        auto& doc=context.GetDocument();
        if(context.IsPlaying() || context.IsInspectingAsset() || doc.IsTransactionActive() || context.Timeline().Viewing())
            return Status::Failure("Return to the level and finish the current edit first.");
        if(!Changed()) return Status::Failure("No light settings to apply.");
        for(const auto& row:m_Rows)
            if(row.Changed() && !context.SceneView().Editable(row.m_Actor))
                return Status::Failure("Unlock and show "+row.m_Name+" before applying the mix.");
        auto status=doc.WriteLightValues(m_Rows);
        if(status)
        {
            Reset();
            m_Revision.reset();
            Refresh(context);
        }
        return status;
    }
}
