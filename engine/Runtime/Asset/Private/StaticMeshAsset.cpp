#include "StaticMeshAsset.h"
#include "ReliefGrid.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>
#include <stdexcept>

namespace Ant::Asset
{
    namespace
    {
        using namespace Ant::Math;

        bool IsFinite(const Vector3& value)
        {
            return std::isfinite(value.X()) && std::isfinite(value.Y()) && std::isfinite(value.Z());
        }

        bool IsFinite(const Vector4& value)
        {
            return IsFinite(Vector3(value.X(), value.Y(), value.Z())) && std::isfinite(value.W());
        }

        Box IncludePoint(const Box& bounds, const Vector3& point)
        {
            const auto& minimum = bounds.Min();
            const auto& maximum = bounds.Max();
            return Box(
                Vector3(std::min(minimum.X(), point.X()), std::min(minimum.Y(), point.Y()),
                    std::min(minimum.Z(), point.Z())),
                Vector3(std::max(maximum.X(), point.X()), std::max(maximum.Y(), point.Y()),
                    std::max(maximum.Z(), point.Z())));
        }

        bool IsFiniteAffine(const Matrix4x4& matrix)
        {
            for (int row = 0; row < 4; ++row)
            {
                for (int column = 0; column < 4; ++column)
                {
                    if (!std::isfinite(matrix.At(row, column)))
                    {
                        return false;
                    }
                }
            }
            return matrix.At(0, 3) == 0 && matrix.At(1, 3) == 0 &&
                matrix.At(2, 3) == 0 && matrix.At(3, 3) == 1;
        }

        MeshValidationResult ValidateSkin(
            const std::vector<MeshSkinVertex>& vertices, const MeshSkeleton& skeleton,
            std::size_t positionCount)
        {
            const std::size_t count = skeleton.m_Joints.size();
            if (vertices.empty() && count == 0 && skeleton.m_Clips.empty())
            {
                return MeshValidationResult::Success();
            }
            if (vertices.size() != positionCount || count == 0 || count > MaxMeshJoints)
            {
                return MeshValidationResult::Failure("Skin stream and skeleton counts are inconsistent.");
            }
            for (std::size_t index = 0; index < count; ++index)
            {
                const MeshJoint& joint = skeleton.m_Joints[index];
                if (joint.m_Parent < -1 || joint.m_Parent >= static_cast<int>(index) ||
                    !IsFiniteAffine(joint.m_LocalBind.ToMatrix()) || !IsFiniteAffine(joint.m_InverseBind))
                {
                    return MeshValidationResult::Failure("Invalid joint parent or bind matrix.");
                }
            }
            for (const MeshSkinVertex& vertex : vertices)
            {
                float sum = 0;
                for (std::size_t influence = 0; influence < vertex.m_Joints.size(); ++influence)
                {
                    const float weight = vertex.m_Weights[influence];
                    if (vertex.m_Joints[influence] >= count || !std::isfinite(weight) || weight < 0)
                    {
                        return MeshValidationResult::Failure("Invalid mesh joint influence.");
                    }
                    sum += weight;
                }
                if (std::abs(sum - 1) > 0.0001f)
                {
                    return MeshValidationResult::Failure("Mesh skin weights must sum to one.");
                }
            }
            for (const MeshAnimationClip& clip : skeleton.m_Clips)
            {
                if (!std::isfinite(clip.m_Duration) || clip.m_Duration < 0 || clip.m_Tracks.empty())
                {
                    return MeshValidationResult::Failure("Invalid animation clip.");
                }
                std::array<std::array<bool, 3>, MaxMeshJoints> seen{};
                for (const MeshAnimationTrack& track : clip.m_Tracks)
                {
                    const auto path = static_cast<std::size_t>(track.m_Path);
                    if (track.m_Joint >= count || path >= 3 || track.m_Keys.empty() ||
                        seen[track.m_Joint][path] ||
                        (track.m_Interpolation != MeshAnimationInterpolation::Linear &&
                            track.m_Interpolation != MeshAnimationInterpolation::Step))
                    {
                        return MeshValidationResult::Failure("Invalid or duplicate animation track.");
                    }
                    seen[track.m_Joint][path] = true;
                    double previous = -1;
                    for (const MeshAnimationKey& key : track.m_Keys)
                    {
                        if (!std::isfinite(key.m_Time) || key.m_Time < 0 || key.m_Time <= previous ||
                            key.m_Time > clip.m_Duration || !IsFinite(key.m_Value) ||
                            (track.m_Path == MeshAnimationPath::Rotation &&
                                std::abs(key.m_Value.Length() - 1) > 0.0001))
                        {
                            return MeshValidationResult::Failure("Invalid animation key.");
                        }
                        previous = key.m_Time;
                    }
                }
            }
            return MeshValidationResult::Success();
        }

        Quaternion ToRotation(const Vector4& value)
        {
            return Quaternion(value.X(), value.Y(), value.Z(), value.W()).Normalized();
        }

        Vector4 SampleTrack(const MeshAnimationTrack& track, double time)
        {
            const auto next = std::upper_bound(track.m_Keys.begin(), track.m_Keys.end(), time,
                [](double value, const MeshAnimationKey& key) { return value < key.m_Time; });
            if (next == track.m_Keys.begin())
            {
                return next->m_Value;
            }
            const auto& previous = *(next - 1);
            if (next == track.m_Keys.end() || track.m_Interpolation == MeshAnimationInterpolation::Step)
            {
                return previous.m_Value;
            }
            const double alpha = (time - previous.m_Time) / (next->m_Time - previous.m_Time);
            if (track.m_Path == MeshAnimationPath::Rotation)
            {
                const Quaternion rotation = Quaternion::Slerp(ToRotation(previous.m_Value), ToRotation(next->m_Value), alpha);
                return Vector4(rotation.X(), rotation.Y(), rotation.Z(), rotation.W());
            }
            return previous.m_Value * (1 - alpha) + next->m_Value * alpha;
        }

        std::vector<Transform> SampleClip(const MeshSkeleton& skeleton, std::size_t index, double time,
                                          const MotionSet* set)
        {
            std::vector<Transform> transforms;
            transforms.reserve(skeleton.m_Joints.size());
            for (const MeshJoint& joint : skeleton.m_Joints)
            {
                transforms.push_back(joint.m_LocalBind);
            }
            if (index == BindPoseClip)
            {
                return transforms;
            }
            const auto& clip = set ? set->m_Clips[index] : skeleton.m_Clips[index];
            for (const MeshAnimationTrack& track : clip.m_Tracks)
            {
                if (track.m_Joint >= transforms.size() || track.m_Keys.empty())
                    throw std::invalid_argument("motion track does not belong to this mesh");
                const Vector4 value = SampleTrack(track, std::clamp(time, 0.0, clip.m_Duration));
                auto& local = transforms[track.m_Joint];
                switch (track.m_Path)
                {
                    case MeshAnimationPath::Translation:
                        if (set && set->m_bLockPlanarRoot && set->m_Root == track.m_Joint)
                        {
                            const auto bind = local.GetPosition();
                            local.SetPosition(Vector3(bind.X(), bind.Y(), value.Z()));
                        }
                        else
                            local.SetPosition(Vector3(value.X(), value.Y(), value.Z()));
                        break;
                    case MeshAnimationPath::Scale:
                        local.SetScale(Vector3(value.X(), value.Y(), value.Z()));
                        break;
                    case MeshAnimationPath::Rotation:
                        local.SetRotation(ToRotation(value));
                        break;
                }
            }
            return transforms;
        }

        void BuildJointSpace(const MeshSkeleton& rig, std::span<const Transform> local,
                             std::vector<Matrix4x4>& global, std::vector<Quaternion>& rotations)
        {
            global.resize(local.size());
            rotations.resize(local.size());
            for (std::size_t i=0; i<local.size(); ++i)
            {
                const auto parent = rig.m_Joints[i].m_Parent;
                global[i] = local[i].ToMatrix();
                rotations[i] = local[i].GetRotation();
                if (parent >= 0)
                {
                    global[i] = global[i] * global[parent];
                    rotations[i] = (rotations[i] * rotations[parent]).Normalized();
                }
            }
        }

        // Analytic two-link solve in mesh space. Preserve the bend plane and the animated
        // ankle rotation. A lifted foot fades out before it would be pulled to the floor.
        double PlantFoot(const MeshSkeleton& rig, std::vector<Transform>& locals,
                         const MotionSet::Foot& foot, double floor)
        {
            if (foot.m_Joint >= locals.size() || !std::isfinite(floor)) return 0;
            const auto ankle = foot.m_Joint;
            const int knee = rig.m_Joints[ankle].m_Parent;
            if (knee < 0) return 0;
            const int hip = rig.m_Joints[knee].m_Parent;
            if (hip < 0) return 0;
            const int parent = rig.m_Joints[hip].m_Parent;
            std::vector<Matrix4x4> global;
            std::vector<Quaternion> rotations;
            BuildJointSpace(rig,locals,global,rotations);
            const auto a = global[hip].TransformPoint({});
            const auto b = global[knee].TransformPoint({});
            const auto c = global[ankle].TransformPoint({});
            const auto lift = c.Z() - foot.m_AnkleHeight;
            const auto weight = std::clamp((.09 - lift) / .06, 0., 1.);
            const auto correction = std::clamp(floor - lift, -.09, .09) * weight;
            if (std::abs(correction) < 1e-5) return 0;
            const double first = (b-a).Length(), second = (c-b).Length();
            if (std::min(first,second) < 1e-4) return 0;
            const auto offset = c + Vector3(0,0,correction) - a;
            const double reach = std::clamp(offset.Length(),std::abs(first-second)+1e-6,first+second-1e-6);
            const auto axis = offset.Normalized();
            const auto pole = ((b-a)-axis*(b-a).Dot(axis)).Normalized();
            if (pole.IsNearlyZero() || axis.IsNearlyZero()) return 0;
            const auto along = (first*first + reach*reach - second*second)/(2*reach);
            const auto targetKnee = a + axis*along + pole*std::sqrt(std::max(0.,first*first-along*along));
            const auto targetFoot = a + axis*reach;
            const auto swing = Quaternion::FindBetween(b-a,targetKnee-a);
            const auto bend = Quaternion::FindBetween(c-b,targetFoot-targetKnee);
            const auto thighWorld = (rotations[hip]*swing).Normalized();
            const auto calfWorld = (rotations[knee]*bend).Normalized();
            locals[hip].SetRotation(parent < 0 ? thighWorld : (thighWorld*rotations[parent].Inverse()).Normalized());
            locals[knee].SetRotation((calfWorld*thighWorld.Inverse()).Normalized());
            locals[ankle].SetRotation((rotations[ankle]*calfWorld.Inverse()).Normalized());
            return targetFoot.Z()-c.Z();
        }
    }

    MeshValidationResult MeshValidationResult::Success()
    {
        return MeshValidationResult();
    }

    MeshValidationResult MeshValidationResult::Failure(std::string message)
    {
        MeshValidationResult result;
        result.m_bValid = false;
        result.m_ErrorMessage = std::move(message);
        return result;
    }

    bool MeshValidationResult::IsValid() const noexcept
    {
        return m_bValid;
    }

    const std::string& MeshValidationResult::GetErrorMessage() const noexcept
    {
        return m_ErrorMessage;
    }

    StaticMeshAsset::StaticMeshAsset(
        std::vector<StaticMeshVertex> vertices, std::vector<std::uint32_t> indices,
        std::vector<StaticMeshSection> sections, std::vector<MeshSkinVertex> skinVertices,
        MeshSkeleton skeleton)
        : m_Vertices(std::move(vertices))
        , m_Indices(std::move(indices))
        , m_Sections(std::move(sections))
        , m_SkinVertices(std::move(skinVertices))
        , m_Skeleton(std::move(skeleton))
    {
        if (m_Sections.empty() && !m_Indices.empty() && std::in_range<std::uint32_t>(m_Indices.size()))
        {
            m_Sections.push_back({ 0, static_cast<std::uint32_t>(m_Indices.size()), {} });
        }
        if (!m_Skeleton.m_Joints.empty() && m_Skeleton.m_Joints.size() <= MaxMeshJoints &&
            m_SkinVertices.size() == m_Vertices.size())
        {
            using namespace Ant::Math;
            m_JointBindBounds.resize(m_Skeleton.m_Joints.size());
            for (std::size_t vertex = 0; vertex < m_Vertices.size(); ++vertex)
            {
                const auto& position = m_Vertices[vertex].m_Position;
                m_MaxBindPositionMagnitude = std::max({ m_MaxBindPositionMagnitude,
                    std::abs(position.X()), std::abs(position.Y()), std::abs(position.Z()) });
                const auto& skin = m_SkinVertices[vertex];
                double weightSum = 0;
                for (std::size_t influence = 0; influence < skin.m_Joints.size(); ++influence)
                {
                    weightSum += skin.m_Weights[influence];
                    const auto index = skin.m_Joints[influence];
                    if (index < m_JointBindBounds.size() && skin.m_Weights[influence] > 0)
                    {
                        auto& bounds = m_JointBindBounds[index];
                        bounds = bounds ? IncludePoint(*bounds, position) : Box(position, position);
                    }
                }
                m_MaxSkinWeightError = std::max(m_MaxSkinWeightError, std::abs(weightSum - 1));
            }
        }
        m_Validation = InspectGeometry();
    }

    const std::vector<StaticMeshVertex>& StaticMeshAsset::GetVertices() const noexcept
    {
        return m_Vertices;
    }

    const std::vector<std::uint32_t>& StaticMeshAsset::GetIndices() const noexcept
    {
        return m_Indices;
    }

    const std::vector<StaticMeshSection>& StaticMeshAsset::GetSections() const noexcept { return m_Sections; }
    const std::vector<MeshSkinVertex>& StaticMeshAsset::GetSkinVertices() const noexcept { return m_SkinVertices; }
    const MeshSkeleton* StaticMeshAsset::GetSkeleton() const noexcept
    {
        return m_Skeleton.m_Joints.empty() ? nullptr : &m_Skeleton;
    }

    Ant::Math::Vector3 StaticMeshAsset::EvaluateSkinnedPosition(
        std::size_t vertex, const MeshSkinPose& pose) const noexcept
    {
        if (vertex >= m_Vertices.size())
        {
            return Ant::Math::Vector3::Zero();
        }
        const auto& position = m_Vertices[vertex].m_Position;
        if (vertex >= m_SkinVertices.size() || pose.m_Matrices.size() != m_Skeleton.m_Joints.size())
        {
            return position;
        }
        Ant::Math::Vector3 result = Ant::Math::Vector3::Zero();
        const auto& influences = m_SkinVertices[vertex];
        for (std::size_t index = 0; index < influences.m_Joints.size(); ++index)
        {
            if (influences.m_Joints[index] >= pose.m_Matrices.size())
            {
                return position;
            }
            result = result + pose.m_Matrices[influences.m_Joints[index]].TransformPoint(position) *
                influences.m_Weights[index];
        }
        return result;
    }

    std::optional<MeshSkinPose> StaticMeshAsset::EvaluateSkinPose(
        std::size_t clipA, double timeA, std::size_t clipB, double timeB, double blend,
        const PoseControls& controls) const
    {
        using namespace Ant::Math;
        const auto* set = controls.m_Set;
        const auto& clips = set ? set->m_Clips : m_Skeleton.m_Clips;
        if (m_JointBindBounds.empty() || !std::isfinite(timeA) || !std::isfinite(timeB) ||
            !std::isfinite(blend) || (clipA != BindPoseClip && clipA >= clips.size()) ||
            (clipB != BindPoseClip && clipB >= clips.size()) ||
            (!controls.m_Interrupted.empty() && controls.m_Interrupted.size() != m_Skeleton.m_Joints.size()))
        {
            return {};
        }
        MeshSkinPose pose;
        const double alpha = std::clamp(blend, 0.0, 1.0);
        auto a = controls.m_Interrupted.empty() ? SampleClip(m_Skeleton, clipA, timeA, set) :
                    std::vector<Transform>(controls.m_Interrupted.begin(),controls.m_Interrupted.end());
        if (alpha > 0)
        {
            const auto b = SampleClip(m_Skeleton,clipB,timeB,set);
            for (std::size_t i = 0; i < a.size(); ++i)
                a[i] = Transform::Blend(a[i],b[i],alpha);
        }
        if (set && set->m_Layer)
        {
            const auto& layer = *set->m_Layer;
            const auto weight = layer.m_Weight * ((clipA == layer.m_During && controls.m_Interrupted.empty() ?
                1-alpha : 0) + (clipB == layer.m_During ? alpha : 0));
            if (weight > 0 && layer.m_Clip < clips.size() && layer.m_Joint < a.size())
            {
                const auto duration = clips[layer.m_Clip].m_Duration;
                const auto overlay = SampleClip(m_Skeleton,layer.m_Clip,duration>0 ?
                    std::fmod(clipB == layer.m_During ? timeB : timeA,duration) : 0,set);
                std::array<bool, MaxMeshJoints> affected{};
                for (std::size_t i=0; i<a.size(); ++i)
                {
                    const auto parent = m_Skeleton.m_Joints[i].m_Parent;
                    affected[i] = i == layer.m_Joint || (parent >= 0 && affected[parent]);
                    if (affected[i]) a[i] = Transform::Blend(a[i],overlay[i],weight);
                }
            }
        }
        if (set)
            for (std::size_t i=0; i<std::min(set->m_Feet.size(),controls.m_Floor.size()); ++i)
                if (controls.m_Floor[i])
                    pose.m_FootCorrections[i] = PlantFoot(m_Skeleton,a,set->m_Feet[i],*controls.m_Floor[i]);
        std::vector<Matrix4x4> globals;
        globals.reserve(a.size());
        pose.m_Matrices.reserve(a.size());
        pose.m_JointPositions.reserve(a.size());
        for (std::size_t index = 0; index < a.size(); ++index)
        {
            const auto& joint = m_Skeleton.m_Joints[index];
            Matrix4x4 global = a[index].ToMatrix();
            if (joint.m_Parent >= 0)
            {
                if (static_cast<std::size_t>(joint.m_Parent) >= globals.size())
                {
                    return {};
                }
                global = global * globals[joint.m_Parent];
            }
            globals.push_back(global);
            pose.m_JointPositions.push_back(global.TransformPoint({}));
            pose.m_Matrices.push_back(joint.m_InverseBind * global);
            if (!IsFiniteAffine(pose.m_Matrices.back()))
            {
                return {};
            }
        }

        pose.m_Locals = std::move(a);
        // Nonnegative normalized skin weights make every result a convex combination
        // of joint-transformed vertices, each contained by its transformed influence box.
        std::optional<Box> bounds;
        double magnitude = 1;
        for (std::size_t joint = 0; joint < m_JointBindBounds.size(); ++joint)
        {
            if (!m_JointBindBounds[joint])
            {
                continue;
            }
            const auto& matrix = pose.m_Matrices[joint];
            const auto& box = *m_JointBindBounds[joint];
            for (const double x : { box.Min().X(), box.Max().X() })
            {
                for (const double y : { box.Min().Y(), box.Max().Y() })
                {
                    for (const double z : { box.Min().Z(), box.Max().Z() })
                    {
                        const auto point = matrix.TransformPoint(Vector3(x, y, z));
                        if (!IsFinite(point))
                        {
                            return {};
                        }
                        bounds = bounds ? IncludePoint(*bounds, point) : Box(point, point);
                    }
                }
            }
            for (int row = 0; row < 4; ++row)
            {
                for (int column = 0; column < 3; ++column)
                {
                    magnitude = std::max(magnitude, std::abs(matrix.At(row, column)));
                }
            }
        }
        if (!bounds)
        {
            return {};
        }
        // Account for float GPU matrix/weight casts and weighted transform rounding.
        const double margin = magnitude * m_MaxBindPositionMagnitude *
            (std::numeric_limits<float>::epsilon() * 64 + m_MaxSkinWeightError * 4);
        pose.m_Bounds = Bounds::FromBox(*bounds).Expanded(margin);
        return pose;
    }

    std::size_t StaticMeshAsset::GetVertexCount() const noexcept
    {
        return m_Vertices.size();
    }

    std::size_t StaticMeshAsset::GetIndexCount() const noexcept
    {
        return m_Indices.size();
    }

    MeshValidationResult StaticMeshAsset::Validate() const
    {
        // A default-constructed or moved-from asset has no geometry.
        if (m_Vertices.empty())
            return MeshValidationResult::Failure("StaticMeshAsset requires at least one vertex.");
        return m_Validation;
    }

    MeshValidationResult StaticMeshAsset::InspectGeometry()
    {
        if (m_Vertices.empty())
        {
            return MeshValidationResult::Failure("StaticMeshAsset requires at least one vertex.");
        }

        if (m_Indices.empty())
        {
            return MeshValidationResult::Failure("StaticMeshAsset requires at least one triangle index.");
        }

        if ((m_Indices.size() % 3) != 0)
        {
            return MeshValidationResult::Failure("StaticMeshAsset index buffer must describe a triangle list.");
        }

        const auto& firstPosition = m_Vertices.front().m_Position;
        Ant::Math::Box localBox(firstPosition, firstPosition);
        bool packable = true;
        const auto fitsFloat = [](double value) noexcept {
            constexpr auto limit = static_cast<double>(std::numeric_limits<float>::max());
            return value >= -limit && value <= limit;
        };
        for (const auto& vertex : m_Vertices)
        {
            const auto& position = vertex.m_Position;
            if (!std::isfinite(position.X()) || !std::isfinite(position.Y()) || !std::isfinite(position.Z()))
            {
                return MeshValidationResult::Failure("StaticMeshAsset vertex position is not finite.");
            }

            const auto& uv = vertex.m_UV;
            if (!std::isfinite(uv.X()) || !std::isfinite(uv.Y()))
            {
                return MeshValidationResult::Failure("StaticMeshAsset vertex UV is not finite.");
            }

            const auto& normal = vertex.m_Normal;
            if (!std::isfinite(normal.X()) || !std::isfinite(normal.Y()) || !std::isfinite(normal.Z()))
            {
                return MeshValidationResult::Failure("StaticMeshAsset vertex normal is not finite.");
            }
            if (normal.Size() <= std::numeric_limits<double>::epsilon())
            {
                return MeshValidationResult::Failure("StaticMeshAsset vertex normal must be non-zero.");
            }
            const auto& tangent = vertex.m_Tangent;
            if (!std::isfinite(tangent.X()) || !std::isfinite(tangent.Y()) ||
                !std::isfinite(tangent.Z()) || (tangent.W() != -1 && tangent.W() != 0 && tangent.W() != 1))
            {
                return MeshValidationResult::Failure("StaticMeshAsset vertex tangent is invalid.");
            }
            packable = packable && fitsFloat(position.X()) && fitsFloat(position.Y()) && fitsFloat(position.Z()) &&
                fitsFloat(uv.X()) && fitsFloat(uv.Y()) && fitsFloat(normal.X()) && fitsFloat(normal.Y()) &&
                fitsFloat(normal.Z()) && fitsFloat(tangent.X()) && fitsFloat(tangent.Y()) && fitsFloat(tangent.Z());
            if (packable)
                localBox.Include(position);
        }

        if (m_Vertices.size() > static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max()))
        {
            return MeshValidationResult::Failure("StaticMeshAsset has too many vertices for uint32 indices.");
        }

        for (std::size_t indexPosition = 0; indexPosition < m_Indices.size(); ++indexPosition)
        {
            if (m_Indices[indexPosition] >= m_Vertices.size())
            {
                return MeshValidationResult::Failure("StaticMeshAsset index is out of range for its vertices.");
            }
        }

        std::size_t firstIndex = 0;
        for (const auto& section : m_Sections)
        {
            if (section.m_FirstIndex != firstIndex || section.m_IndexCount == 0 ||
                section.m_IndexCount % 3 != 0 || section.m_IndexCount > m_Indices.size() - firstIndex)
            {
                return MeshValidationResult::Failure("StaticMeshAsset sections must partition the triangle list.");
            }
            firstIndex += section.m_IndexCount;
        }
        if (firstIndex != m_Indices.size())
        {
            return MeshValidationResult::Failure("StaticMeshAsset sections do not cover the triangle list.");
        }
        auto validation = ValidateSkin(m_SkinVertices, m_Skeleton, m_Vertices.size());
        if (validation.IsValid() && packable)
        {
            m_bCanPackRenderVertices = true;
            m_LocalBounds = Ant::Math::Bounds::FromBox(localBox);
            if (const auto g = Relief::Recognize(*this, true))
                m_ReliefCorners = std::array{g->Vertex(0, 0), g->Vertex(g->m_Width, 0),
                    g->Vertex(g->m_Width, g->m_Height), g->Vertex(0, g->m_Height)};
        }
        return validation;
    }
}
