#pragma once

#include "EditorAssetBrowserModel.h"
#include <set>
#include <string_view>

namespace Ant::Scene { class Actor; }

namespace Ant::Editor
{
    // Commas separate alternative groups, spaces join terms, and a leading
    // minus excludes a term. Quoting a phrase keeps embedded spaces together.
    class EditorContentQuery
    {
    public:
        enum class Scope { Content, Actors };
        struct ActorRow
        {
            std::string_view name,type,folder,id,components,geometry,materials;
            bool mesh=false,light=false,selected=false,hidden=false,locked=false;
        };
        explicit EditorContentQuery(std::string_view text,Scope scope=Scope::Content);
        [[nodiscard]] bool MatchesCommand(std::string_view label,std::string_view keys) const;
        [[nodiscard]] bool MatchesActor(const ActorRow& row) const;
        [[nodiscard]] bool MatchesActor(ActorRow row, const Scene::Actor* actor, const Asset::AssetManager& manager) const;
        [[nodiscard]] bool NeedsComponents() const noexcept {return m_Details;}
        [[nodiscard]] bool NeedsIdentity() const noexcept {return m_Identity;}
        [[nodiscard]] bool NeedsVisibility() const noexcept {return m_Visibility;}
        [[nodiscard]] bool Matches(const EditorAssetEntry& entry,bool favorite) const;

    private:
        enum class Field { Any,Name,Type,Path,Id,Tag,Favorite,Loaded,Warning,Uses,
                           Mesh,Material,Component,Hidden,Locked,Selected };
        bool m_Details=false,m_Identity=false,m_Visibility=false;
        struct Term
        {
            Field field;
            std::string word;
            bool negative=false;
        };
        std::vector<std::vector<Term>> m_Groups;
    };

    class EditorContentSelection
    {
    public:
        using Assets=std::span<const EditorAssetEntry>;
        using Indices=std::span<const std::size_t>;
        void Set(std::string path={});
        void Pick(Assets assets,Indices visible,std::size_t row,bool toggle,bool extend);
        void SelectAll(Assets assets,Indices visible);
        void RestrictTo(Assets assets,Indices visible);
        [[nodiscard]] const std::string& Primary() const {return m_Primary;}
        [[nodiscard]] const auto& Paths() const {return m_Paths;}
        [[nodiscard]] std::size_t Size() const {return m_Paths.size();}
        [[nodiscard]] bool Contains(const std::string& path) const {return m_Paths.contains(path);}
        [[nodiscard]] std::vector<std::string> Members(Assets assets,Indices visible) const;
        [[nodiscard]] static std::string Key(const EditorAssetEntry& entry);
    private:
        std::set<std::string> m_Paths;
        std::string m_Primary,m_Anchor;
    };
}
