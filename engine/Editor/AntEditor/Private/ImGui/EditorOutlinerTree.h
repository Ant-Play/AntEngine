#pragma once

#include "EditorSceneModel.h"
#include "EditorSceneDocument.h"

#include <algorithm>
#include <cstddef>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Ant::Editor
{
    // Directory membership and row order are independent from actor order in
    // the scene. Rebuild the projection on data/filter changes, clip it for
    // drawing, and keep the full ordered IDs for Shift selection.
    class EditorOutlinerTree
    {
    public:
        using Id=Ant::Scene::SceneObjectId;
        struct Group
        {
            std::string path, label;
            std::uint32_t color{};
            std::vector<std::size_t> direct, descendants;
            std::vector<Group*> children;
        };
        struct Row
        {
            const Group* group{};
            std::size_t actor{};
            int depth{};
        };
        enum class Sort { Authored, Label, Type };

        EditorOutlinerTree()=default;
        EditorOutlinerTree(const EditorOutlinerTree&)=delete;
        EditorOutlinerTree& operator=(const EditorOutlinerTree&)=delete;

        static std::string Parent(std::string_view path)
        {
            const auto split=path.rfind('/');
            return split==path.npos ? std::string{} : std::string(path.substr(0,split));
        }

        static std::string Label(std::string_view path)
        {
            const auto split=path.rfind('/');
            return std::string(split==path.npos ? path : path.substr(split+1));
        }

        static std::string Join(std::string_view parent,std::string_view name)
        {
            return parent.empty()?std::string(name):std::string(parent)+"/"+std::string(name);
        }

        void Reset()
        {
            collapsed.clear();
            query.clear();
            order.clear();
            lines.clear();
            m_Index.clear();
            groups.clear();
            m_Rows.clear();
            dirty=true;
        }

        void Refresh(const EditorSceneDocument& document,std::span<const Id> actors)
        {
            dirty=true;
            lines.clear();
            groups.clear();
            groups.emplace("",Group{});
            for (const auto& item:document.GetFolders())
            {
                auto& group=groups[item.m_Path];
                group.path=item.m_Path;
                group.label=Label(item.m_Path);
                group.color=item.m_Color;
                groups[Parent(group.path)].children.push_back(&group);
            }
            std::unordered_map<Id,std::string> assignments;
            for (auto& item:document.GetActorFolders())
                assignments.emplace(item.m_Actor,std::move(item.m_Folder));
            m_Rows.clear();
            m_Index.clear();
            m_Rows.reserve(actors.size());
            for (std::size_t i=0;i<actors.size();++i)
            {
                const auto it=assignments.find(actors[i]);
                auto path=it==assignments.end() ? std::string{} : std::move(it->second);
                m_Rows.push_back({actors[i],path});
                m_Index.emplace(actors[i],i);
                groups.at(path).direct.push_back(i);
                while (!path.empty())
                {
                    groups.at(path).descendants.push_back(i);
                    path=Parent(path);
                }
            }
            std::erase_if(collapsed,[&](const auto& name){return !groups.contains(name);});
        }

        template<class Match,class Compare>
        void Rebuild(bool filtering, Match&& match, Compare&& less)
        {
            lines.clear(); order.clear(); m_Visible.clear();
            const auto append=[&](auto& self,Group& group,int depth)->void {
                if (!group.path.empty())
                {
                    const bool any=filtering && std::ranges::any_of(group.descendants,
                        [&](std::size_t n){return match(n,m_Rows[n].path);});
                    if (filtering && !any) return;
                    lines.push_back({&group,0,depth++});
                    if (!filtering && collapsed.contains(group.path)) return;
                }
                for (auto* child:group.children) self(self,*child,depth);
                if (sort!=Sort::Authored)
                    std::ranges::sort(group.direct,[&](std::size_t a,std::size_t b){
                        return descending?less(b,a):less(a,b);
                    });
                else std::ranges::sort(group.direct);
                for (auto n:group.direct)
                {
                    if (filtering && !match(n,m_Rows[n].path)) continue;
                    const auto id=m_Rows[n].id;
                    m_Visible.emplace(id,static_cast<int>(lines.size()));
                    lines.push_back({nullptr,n,depth});
                    order.push_back(id);
                }
            };
            if (!groups.empty()) append(append,groups.at(""),0);
            dirty=false;
        }

        void Reveal(Id id)
        {
            const auto it=m_Index.find(id);
            if (it!=m_Index.end()) Expand(m_Rows[it->second].path);
        }
        void Expand(std::string path)
        {
            while (!path.empty())
            {
                if (collapsed.erase(path)) dirty=true;
                path=Parent(path);
            }
        }
        void Toggle(const std::string& path)
        {
            if (!collapsed.erase(path)) collapsed.insert(path);
            dirty=true;
        }
        [[nodiscard]] int FindRow(Id id) const
        {
            const auto row=m_Visible.find(id);
            return row==m_Visible.end() ? -1 : row->second;
        }

        std::map<std::string,Group> groups;
        std::unordered_set<std::string> collapsed;
        std::vector<Row> lines;
        std::vector<Id> order;
        std::string query;
        Sort sort=Sort::Authored;
        bool descending=false, dirty=true;
    private:
        struct Entry { Id id; std::string path; };
        std::vector<Entry> m_Rows;
        std::unordered_map<Id,std::size_t> m_Index;
        std::unordered_map<Id,int> m_Visible;
    };
}
