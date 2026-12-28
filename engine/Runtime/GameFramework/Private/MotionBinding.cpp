#include "GameplayData.h"
#include "Math/Transform.h"

#include <map>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace Ant::Game::Private
{
    Ant::SharedPtr<const Ant::Asset::MotionSet> MotionSource::Bind(const Ant::Asset::MeshSkeleton& target) const
    {
        using namespace Ant::Asset;
        using namespace Ant::Math;
        // Preserve the target mesh's bind matrices. Animation curves are expressed as offsets
        // from the imported rest transform, in the local frame of the target parent.
        std::map<std::string,std::size_t> names;
        std::vector<Matrix4x4> globals;
        for (std::size_t i=0; i<target.m_Joints.size(); ++i)
        {
            const auto& joint=target.m_Joints[i];
            if (!names.emplace(joint.m_Name,i).second || joint.m_Parent >= static_cast<int>(i))
                throw std::runtime_error("ambiguous or unordered target joint " + joint.m_Name);
            const auto local = joint.m_LocalBind.ToMatrix();
            globals.push_back(joint.m_Parent < 0 ? local : local * globals.at(joint.m_Parent));
        }

        std::vector<std::size_t> mapping;
        for (const auto& source : m_Rig)
        {
            const auto targetBone=names.find(source.m_Name);
            if (targetBone==names.end()) throw std::runtime_error("unmapped joint " + source.m_Name);
            const auto parent=source.m_Parent < 0 ? -1 : static_cast<int>(mapping.at(source.m_Parent));
            if (target.m_Joints[targetBone->second].m_Parent != parent)
                throw std::runtime_error("incompatible parent chain at " + source.m_Name);
            mapping.push_back(targetBone->second);
        }
        auto result=Ant::MakeShared<MotionSet>(m_Motion);
        result->m_Root=mapping.at(result->m_Root);
        if (result->m_Layer) result->m_Layer->m_Joint=mapping.at(result->m_Layer->m_Joint);
        for (auto& foot : result->m_Feet)
        {
            foot.m_Joint=mapping.at(foot.m_Joint);
            foot.m_AnkleHeight=globals[foot.m_Joint].TransformPoint({}).Z();
        }
        for (auto& clip : result->m_Clips)
        {
            for (auto& track : clip.m_Tracks)
            {
                const auto& source=m_Rig.at(track.m_Joint).m_LocalBind;
                track.m_Joint=static_cast<std::uint32_t>(mapping.at(track.m_Joint));
                const auto& bind=target.m_Joints.at(track.m_Joint).m_LocalBind;
                if (source.Equals(bind,1e-9)) continue;
                for (auto& key : track.m_Keys)
                {
                    auto& v=key.m_Value;
                    if (track.m_Path==MeshAnimationPath::Rotation)
                    {
                        const auto q=(bind.GetRotation()*source.GetRotation().Inverse()*
                            Quaternion(v.X(),v.Y(),v.Z(),v.W())).Normalized();
                        v=Vector4(q.X(),q.Y(),q.Z(),q.W());
                    }
                    else if (track.m_Path==MeshAnimationPath::Translation)
                    {
                        const auto t=bind.GetPosition() + (Vector3(v.X(),v.Y(),v.Z())-source.GetPosition());
                        v=Vector4(t.X(),t.Y(),t.Z(),0);
                    }
                    else
                    {
                        const auto a=source.GetScale();
                        const auto b=bind.GetScale();
                        if (std::min({std::abs(a.X()),std::abs(a.Y()),std::abs(a.Z())})<1e-8)
                            throw std::runtime_error("singular source joint scale");
                        v=Vector4(v.X()*b.X()/a.X(),v.Y()*b.Y()/a.Y(),v.Z()*b.Z()/a.Z(),0);
                    }
                }
            }
        }
        return result;
    }
}
