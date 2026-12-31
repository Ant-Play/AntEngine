#include "EditorSurfaceIndex.h"
#include "StaticMeshAsset.h"

#include <limits>
#include <thread>
#include <future>

namespace Ant::Editor
{
    bool EditorSurfaceIndex::Overlaps(const Math::Ray& ray,double nearest,
        const Math::Vector3& centre,const Math::Vector3& extent) noexcept
    {
        double start=0,end=nearest;
        const auto slab=[&](double o,double v,double c,double e) {
            // PointInTriangle permits a small barycentric overshoot. Include
            // that fringe as well as roundoff at large world coordinates.
            const double margin=(1+e)*8*Math::DoubleKindaSmallNumber+
                (std::abs(o)+std::abs(c))*32*std::numeric_limits<double>::epsilon();
            const double offset=c-o,r=e+margin;
            if(v==0.) return std::abs(offset)<=r;
            double a=(offset-r)/v,b=(offset+r)/v;
            if(a>b) std::swap(a,b);
            start=std::max(start,a);
            end=std::min(end,b);
            return start<=end;
        };
        const auto& o=ray.Origin();
        const auto& v=ray.Direction();
        return slab(o.X(),v.X(),centre.X(),extent.X()) &&
               slab(o.Y(),v.Y(),centre.Y(),extent.Y()) &&
               slab(o.Z(),v.Z(),centre.Z(),extent.Z());
    }

    Math::Box EditorSurfaceIndex::Build(std::vector<Node>& nodes,const Mesh& mesh,
        std::size_t begin,std::size_t blocks,std::size_t slot,unsigned jobs)
    {
        Math::Box result;
        if(blocks==1)
        {
            const auto& indices=mesh.GetIndices();
            const auto& vertices=mesh.GetVertices();
            const auto first=vertices[indices[begin]].m_Position;
            result=Math::Box(first,first);
            const auto end=std::min(indices.size(),begin+Block);
            for(auto i=begin+1;i<end;++i)
                result.Include(vertices[indices[i]].m_Position);
        }
        else
        {
            const auto left=blocks/2;
            // A binary subtree with N leaves always occupies 2*N-1 slots.
            // The two branches fill disjoint ranges of the preallocated array.
            Math::Box right;
            if(jobs>1 && blocks>=2048)
            {
                auto future=std::async(std::launch::async|std::launch::deferred,[&]{
                    return Build(nodes,mesh,begin,left,slot+1,jobs/2);
                });
                right=Build(nodes,mesh,begin+left*Block,blocks-left,slot+2*left,jobs-jobs/2);
                result=future.get();
            }
            else
            {
                result=Build(nodes,mesh,begin,left,slot+1,1);
                right=Build(nodes,mesh,begin+left*Block,blocks-left,slot+2*left,1);
            }
            result.Include(right.Min());
            result.Include(right.Max());
        }
        nodes[slot]={result.Center(),result.Extents(),static_cast<std::uint32_t>(slot+2*blocks-1),static_cast<std::uint32_t>(begin)};
        return result;
    }

    const EditorSurfaceIndex::Entry* EditorSurfaceIndex::Lookup(const SharedPtr<const Mesh>& mesh,std::size_t count)
    {
        const auto forget=[&](auto it){
            m_Bytes-=it->second.nodes.capacity()*sizeof(Node);
            return m_Meshes.erase(it);
        };
        if(auto it=m_Meshes.find(mesh.Get());it!=m_Meshes.end())
        {
            if(it->second.owner.Lock()==mesh)
            {
                it->second.access=++m_Clock;
                return &it->second;
            }
            forget(it);
        }
        constexpr std::size_t budget=64*1024*1024;
        const auto blocks=(count+Block-1)/Block;
        const auto size=2*blocks-1;
        if(size*sizeof(Node)>budget) return nullptr;
        if(m_Bytes+size*sizeof(Node)>budget || !(m_Builds%64))
            for(auto it=m_Meshes.begin();it!=m_Meshes.end();)
                if(!it->second.owner.Lock()) it=forget(it);
                else ++it;
        Entry entry;
        entry.nodes.resize(size);
        const auto bytes=entry.nodes.capacity()*sizeof(Node);
        if(bytes>budget) return nullptr;
        while(m_Bytes>budget-bytes)
        {
            auto oldest=std::ranges::min_element(m_Meshes,{},[](const auto& item){return item.second.access;});
            forget(oldest);
        }
        const auto jobs=blocks>=2048?std::clamp(std::thread::hardware_concurrency()/4,1u,4u):1u;
        Build(entry.nodes,*mesh,0,blocks,0,jobs);
        entry.owner=WeakPtr<const Mesh>(mesh);
        entry.access=++m_Clock;
        const auto it=m_Meshes.emplace(mesh.Get(),std::move(entry)).first;
        m_Bytes+=bytes;
        ++m_Builds;
        return &it->second;
    }
}
