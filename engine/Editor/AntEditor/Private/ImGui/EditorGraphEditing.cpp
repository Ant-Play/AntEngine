#include "EditorGraphEditing.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace Ant::Editor
{
    using Graph=Serialization::MaterialGraph;

    GraphSelection InputBranch(const Graph& graph,int root)
    {
        GraphSelection branch;
        std::vector<int> work;
        if(root) work.push_back(root);
        else work.assign(graph.m_Pins.begin(),graph.m_Pins.end());
        while(!work.empty())
        {
            const auto next=work.back();
            work.pop_back();
            const auto* node=graph.Find(next);
            if(!node || !branch.insert(next).second) continue;
            work.insert(work.end(),node->m_Input.begin(),node->m_Input.end());
        }
        return branch;
    }

    void EditorGraphClipboard::Capture(const Graph& graph,const GraphSelection& selection,int active)
    {
        m_Nodes.clear();
        m_Active=0;
        for(const auto& node:graph.m_Nodes)
        {
            if(!selection.contains(node.m_Id)) continue;
            if(m_Nodes.empty() || node.m_Id==active) m_Active=node.m_Id;
            m_Left=m_Nodes.empty()?node.m_X:std::min(m_Left,node.m_X);
            m_Top=m_Nodes.empty()?node.m_Y:std::min(m_Top,node.m_Y);
            m_Nodes.push_back(node);
        }
    }

    Status EditorGraphClipboard::Paste(Graph& graph,float x,float y,GraphSelection& selection,int& active) const
    {
        return Insert(graph,x-m_Left,y-m_Top,selection,active,false);
    }

    Status EditorGraphClipboard::Duplicate(Graph& graph,float dx,float dy,GraphSelection& selection,int& active)
    {
        EditorGraphClipboard local;
        local.Capture(graph,selection,active);
        return local.Insert(graph,dx,dy,selection,active,true);
    }

    Status EditorGraphClipboard::Insert(Graph& graph,float dx,float dy,GraphSelection& selection,int& active,
                                        bool keepIncoming) const
    {
        if(Empty()) return Status::Failure("Select at least one expression");
        if(graph.m_Nodes.size()+Size()>Graph::MaxNodes)
            return Status::Failure("This would exceed the 256 node limit");
        if(!std::isfinite(dx) || !std::isfinite(dy)) return Status::Failure("Invalid graph position");
        Graph candidate=graph;
        std::map<int,int> ids;
        GraphSelection next;
        // IDs can be reused after a deletion. Allocate all IDs before remapping
        // the first wire, including forward references and shared inputs.
        for(const auto& node:m_Nodes)
        {
            const int id=candidate.Add(node.m_Op,node.m_X+dx,node.m_Y+dy);
            if(!id) return Status::Failure("Cannot insert node here");
            ids.emplace(node.m_Id,id);
            next.insert(id);
        }
        for(auto node:m_Nodes)
        {
            node.m_Id=ids.at(node.m_Id);
            node.m_X+=dx;
            node.m_Y+=dy;
            for(auto& wire:node.m_Input)
            {
                if(!wire) continue;
                if(const auto it=ids.find(wire);it!=ids.end()) wire=it->second;
                // A duplicate still belongs to the source document. A paste
                // must never pick up unrelated nodes with the same numeric ID.
                else if(!keepIncoming) wire=0;
            }
            *candidate.Find(node.m_Id)=std::move(node);
        }
        Serialization::MaterialAssetDocument output;
        if(auto valid=candidate.Evaluate(output);!valid) return valid;
        const auto primary=ids.at(m_Active);
        graph=std::move(candidate);
        selection=std::move(next);
        active=primary;
        return Status::Success();
    }
}
