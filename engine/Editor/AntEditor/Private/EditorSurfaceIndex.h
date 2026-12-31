#pragma once

#include "Math/Matrix.h"
#include "StaticMeshAsset.h"
#include "Math/Geometry.h"
#include "Templates/SharedPtr.h"
#include <cstdint>
#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <vector>

namespace Ant::Editor
{
    // One index per immutable mesh, shared by all its placed instances.
    // Leaves are ranges of original indices. Visiting left to right keeps
    // section boundaries and the first-triangle tie break identical.
    class EditorSurfaceIndex final
    {
        using Mesh=Asset::StaticMeshAsset;
        struct Node
        {
            Math::Vector3 centre,extent;
            std::uint32_t next=0;
            std::uint32_t begin=0;
        };
        struct Entry
        {
            WeakPtr<const Mesh> owner;
            std::vector<Node> nodes;
            std::uint64_t access=0;
        };
        static constexpr std::size_t Block=32*3;

    public:
        template<class Trace>
        void Visit(const SharedPtr<const Mesh>& mesh,const Math::Matrix4x4& matrix,
            const Math::Ray& ray,const double& nearest,Trace trace)
        {
            const auto count=mesh->GetIndices().size();
            if(count<4*Block || count>UINT32_MAX)
            {
                trace(0,count);
                return;
            }
            const auto* entry=Lookup(mesh,count);
            if(!entry)
            {
                trace(0,count);
                return;
            }
            const auto absolute=[](const Math::Vector3& v) {
                return Math::Vector3(std::abs(v.X()),std::abs(v.Y()),std::abs(v.Z()));
            };
            const auto x=absolute(matrix.TransformVector({1,0,0}));
            const auto y=absolute(matrix.TransformVector({0,1,0}));
            const auto z=absolute(matrix.TransformVector({0,0,1}));
            const auto& nodes=entry->nodes;
            for(std::size_t i=0;i<nodes.size();)
            {
                const auto& node=nodes[i++];
                // The absolute linear part maps local half extents into a
                // conservative world-space box even under reflection and
                // singular scale. Never invert or renormalize the input ray.
                const auto centre=matrix.TransformPoint(node.centre);
                const auto extent=x*node.extent.X()+y*node.extent.Y()+z*node.extent.Z();
                if(!Overlaps(ray,nearest,centre,extent)) i=node.next;
                else if(i==node.next) trace(node.begin,std::min(count,node.begin+Block));
            }
        }

        [[nodiscard]] std::size_t Storage() const noexcept { return m_Bytes; }
        [[nodiscard]] std::size_t Builds() const noexcept { return m_Builds; }

    private:
        static bool Overlaps(const Math::Ray& ray,double nearest,const Math::Vector3& centre,
                             const Math::Vector3& extent) noexcept;
        static Math::Box Build(std::vector<Node>& nodes,const Mesh& mesh,std::size_t begin,std::size_t blocks,
                               std::size_t slot,unsigned jobs);
        const Entry* Lookup(const SharedPtr<const Mesh>& mesh,std::size_t count);
        std::unordered_map<const Mesh*,Entry> m_Meshes;
        std::size_t m_Bytes=0,m_Builds=0;
        std::uint64_t m_Clock=0;
    };
}
