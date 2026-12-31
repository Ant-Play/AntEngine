#include "EditorContentQuery.h"
#include "Actor.h"
#include "SceneReflection.h"
#include "StaticMeshComponent.h"
#include "StaticMeshAsset.h"

#include <algorithm>
#include <utility>

namespace Ant::Editor
{
    namespace
    {
        char Fold(char value)
        {
            return value>='A' && value<='Z'?static_cast<char>(value-'A'+'a'):value;
        }

        bool Includes(std::string_view text,std::string_view part)
        {
            return part.empty() || std::search(text.begin(),text.end(),part.begin(),part.end(),
                [](char a,char b){return Fold(a)==b;})!=text.end();
        }

        bool Flag(bool value,std::string_view text)
        {
            return value?(text=="yes" || text=="true" || text=="1"):(text=="no" || text=="false" || text=="0");
        }
    }

    EditorContentQuery::EditorContentQuery(std::string_view input,Scope scope)
    {
        std::string word;
        bool quote=false;
        std::vector<Term> group;
        auto add=[&]{
            if(word.empty()) return;
            const bool negative=word[0]=='-' && word.size()>1;
            if(negative) word.erase(0,1);
            Field key=Field::Any;
            if(auto colon=word.find(':');colon!=word.npos)
            {
                const auto field=std::string_view(word).substr(0,colon);
                if(field=="type") key=Field::Type;
                else if(field=="path") key=Field::Path;
                else if(field=="name") key=Field::Name;
                else if(field=="id") key=Field::Id;
                else if(field=="uses") key=Field::Uses;
                else if(scope==Scope::Actors)
                {
                    if(field=="folder") key=Field::Path;
                    else if(field=="mesh") key=Field::Mesh;
                    else if(field=="material") key=Field::Material;
                    else if(field=="component") key=Field::Component;
                    else if(field=="hidden") key=Field::Hidden;
                    else if(field=="locked") key=Field::Locked;
                    else if(field=="selected") key=Field::Selected;
                }
                else if(field=="tag") key=Field::Tag;
                else if(field=="loaded") key=Field::Loaded;
                else if(field=="favorite") key=Field::Favorite;
                else if(field=="warning") key=Field::Warning;
                m_Details|=key==Field::Mesh || key==Field::Material || key==Field::Component || key==Field::Uses;
                m_Identity|=key==Field::Id;
                m_Visibility|=key==Field::Hidden || key==Field::Locked;
                if(key!=Field::Any) word.erase(0,colon+1);
            }
            if(!word.empty()) group.push_back({key,std::move(word),negative});
            word.clear();
        };
        for(const auto c:input)
        {
            if(c=='"') quote=!quote;
            else if(!quote && (c==' ' || c=='\t' || c==','))
            {
                add();
                if(c==',' && !group.empty()) m_Groups.push_back(std::exchange(group,{}));
            }
            else word.push_back(Fold(c));
        }
        add();
        if(!group.empty()) m_Groups.push_back(std::move(group));
    }

    bool EditorContentQuery::MatchesCommand(std::string_view label,std::string_view keys) const
    {
        const auto match=[&](const Term& term){
            switch(term.field)
            {
                case Field::Any:return Includes(label,term.word) || Includes(keys,term.word);
                case Field::Type:return Includes("command",term.word);
                case Field::Name:return Includes(label,term.word);
                default:return false;
            }
        };
        return m_Groups.empty() || std::ranges::any_of(m_Groups,[&](const auto& group){
            return std::ranges::all_of(group,[&](const auto& term){return match(term)!=term.negative;});
        });
    }

    bool EditorContentQuery::MatchesActor(const ActorRow& row) const
    {
        const auto test=[&](const Term& term){
            const auto& w=term.word;
            switch(term.field)
            {
            case Field::Any:return Includes(row.name,w) || Includes(row.type,w) || Includes(row.folder,w);
            case Field::Name:return Includes(row.name,w);
            case Field::Type:return Includes(row.type,w) || (row.light && w=="light") || (row.mesh && w=="mesh");
            case Field::Path:return Includes(row.folder,w);
            case Field::Id:return Includes(row.id,w);
            case Field::Component:return Includes(row.components,w);
            case Field::Mesh:return Includes(row.geometry,w);
            case Field::Material:return Includes(row.materials,w);
            case Field::Uses:return Includes(row.materials,w) || Includes(row.geometry,w);
            case Field::Selected:return Flag(row.selected,w);
            case Field::Hidden:return Flag(row.hidden,w);
            case Field::Locked:return Flag(row.locked,w);
            default:return false;
            }
        };
        return m_Groups.empty() || std::ranges::any_of(m_Groups,[&](const auto& group){
            return std::ranges::all_of(group,[&](const auto& term){return test(term)!=term.negative;});
        });
    }

    bool EditorContentQuery::MatchesActor(ActorRow row,const Scene::Actor* actor,const Asset::AssetManager& manager) const
    {
        if(!NeedsComponents()) return MatchesActor(row);
        if(!actor) return false;
        std::string components,geometry,materials;
        actor->ForEachComponent([&](const Scene::ActorComponent& component){
            components+=Scene::GetComponentReflectionTypeName(component);
            components+='\n';
            const auto* mesh=dynamic_cast<const Scene::StaticMeshComponent*>(&component);
            if(!mesh) return;
            if(mesh->GetStaticMeshReference().IsValid())
                geometry+=mesh->GetStaticMeshReference().GetAssetPath().ToString()+"\n";
            if(mesh->GetMaterialReference().IsValid())
                materials+=mesh->GetMaterialReference().GetAssetPath().ToString()+"\n";
            else if(auto asset=manager.ResolveStaticMesh(mesh->GetLoadedStaticMeshHandle()))
                for(const auto& section:asset->GetSections())
                    if(section.m_Material.IsValid())
                        materials+=section.m_Material.GetAssetPath().ToString()+"\n";
        });
        row.components=components;
        row.geometry=geometry;
        row.materials=materials;
        return MatchesActor(row);
    }

    bool EditorContentQuery::Matches(const EditorAssetEntry& entry,bool favorite) const
    {
        auto test=[&](const Term& t){
            const auto& w=t.word;
            switch(t.field)
            {
            case Field::Any:return Includes(entry.m_AssetPathText,w) || Includes(entry.m_DisplayName,w);
            case Field::Name:return Includes(entry.m_DisplayName,w);
            case Field::Path:return Includes(entry.m_AssetPathText,w);
            case Field::Id:return Includes(entry.m_IdText,w);
            case Field::Type:return Includes(Asset::AssetTypeToString(entry.m_Type),w);
            case Field::Loaded:return Flag(entry.m_bLoaded,w);
            case Field::Warning:return Flag(entry.m_bHasWarning,w);
            case Field::Favorite:return Flag(favorite,w);
            case Field::Tag:
                return std::ranges::any_of(entry.m_Data.m_Tags,[&](const auto& tag){
                    return Includes(tag.first,w) || Includes(tag.second,w);
                });
            case Field::Uses:
                return std::ranges::any_of(entry.m_Data.m_Dependencies,[&](const auto& ref){
                    return Includes(ref.GetPath(),w) || (ref.IsPersistent() && Includes(ref.GetId().ToString(),w));
                });
            default:return false;
            }
            return false;
        };
        return m_Groups.empty() || std::ranges::any_of(m_Groups,[&](const auto& group){
            return std::ranges::all_of(group,[&](const auto& t){return test(t)!=t.negative;});
        });
    }

    void EditorContentSelection::Set(std::string path)
    {
        m_Paths.clear();
        if(!path.empty()) m_Paths.insert(path);
        m_Primary=m_Anchor=std::move(path);
    }

    void EditorContentSelection::Pick(Assets assets,Indices visible,std::size_t row,bool toggle,bool extend)
    {
        if(row>=visible.size() || visible[row]>=assets.size()) return;
        const auto& target=assets[visible[row]].m_AssetPathText;
        if(extend && !m_Anchor.empty())
        {
            auto anchor=std::ranges::find_if(visible,[&](auto id){
                return id<assets.size() && assets[id].m_AssetPathText==m_Anchor;
            });
            if(anchor!=visible.end())
            {
                auto first=std::size_t(anchor-visible.begin());
                if(!toggle) m_Paths.clear();
                for(auto i=std::min(first,row);i<=std::max(first,row);++i)
                    if(visible[i]<assets.size()) m_Paths.insert(assets[visible[i]].m_AssetPathText);
                m_Primary=target;
                return;
            }
        }
        if(!toggle) {Set(target);return;}
        m_Anchor=target;
        if(m_Paths.erase(target))
        {
            if(m_Primary==target) m_Primary=m_Paths.empty()?std::string{}:*m_Paths.rbegin();
        }
        else
        {
            m_Paths.insert(target);
            m_Primary=target;
        }
    }

    void EditorContentSelection::SelectAll(Assets assets,Indices visible)
    {
        Set();
        for(auto id:visible)
        {
            if(id>=assets.size()) continue;
            m_Primary=assets[id].m_AssetPathText;
            m_Paths.insert(m_Primary);
            if(m_Anchor.empty()) m_Anchor=m_Primary;
        }
    }

    void EditorContentSelection::RestrictTo(Assets assets,Indices visible)
    {
        if(m_Paths.empty()) return;
        std::set<std::string> retained;
        for(auto id:visible)
            if(id<assets.size() && m_Paths.contains(assets[id].m_AssetPathText))
                retained.insert(assets[id].m_AssetPathText);
        m_Paths=std::move(retained);
        if(!m_Paths.contains(m_Primary)) m_Primary=m_Paths.empty()?std::string{}:*m_Paths.rbegin();
        if(!m_Paths.contains(m_Anchor)) m_Anchor=m_Primary;
    }

    std::string EditorContentSelection::Key(const EditorAssetEntry& entry)
    {
        return entry.m_IdText.empty()?entry.m_AssetPathText:"id:"+entry.m_IdText;
    }

    std::vector<std::string> EditorContentSelection::Members(Assets assets,Indices visible) const
    {
        std::vector<std::string> result;
        result.reserve(m_Paths.size());
        for(auto id:visible)
            if(id<assets.size() && m_Paths.contains(assets[id].m_AssetPathText)) result.push_back(Key(assets[id]));
        return result;
    }
}
