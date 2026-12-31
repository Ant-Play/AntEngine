#pragma once

#include "MaterialGraph.h"
#include <set>

namespace Ant::Editor
{
    // Node zero is the material output. It is never copied or deleted.
    using GraphSelection=std::set<int>;
    GraphSelection InputBranch(const Serialization::MaterialGraph& graph, int root);

    class EditorGraphClipboard final
    {
    public:
        void Capture(const Serialization::MaterialGraph& graph,const GraphSelection& selection,int active);
        [[nodiscard]] bool Empty() const noexcept {return m_Nodes.empty();}
        [[nodiscard]] std::size_t Size() const noexcept {return m_Nodes.size();}
        [[nodiscard]] Status Paste(Serialization::MaterialGraph& graph,float x,float y,
                                   GraphSelection& selection,int& active) const;
        [[nodiscard]] static Status Duplicate(Serialization::MaterialGraph& graph,float dx,float dy,
                                              GraphSelection& selection,int& active);
    private:
        [[nodiscard]] Status Insert(Serialization::MaterialGraph& graph,float dx,float dy,
                                    GraphSelection& selection,int& active,bool keepIncoming) const;
        std::vector<Serialization::MaterialNode> m_Nodes;
        float m_Left=0,m_Top=0;
        int m_Active=0;
    };
}
