#include "StaticMeshComponent.h"
#include "ScenePropertyValidation.h"
#include "StaticMeshAsset.h"

#include <cmath>
#include <chrono>
#include <algorithm>
#include <utility>

namespace Ant::Scene
{
    namespace
    {
        void AdvanceRevision(std::uint64_t& revision) noexcept
        {
            ++revision;
            if (revision == 0)
            {
                revision = 1;
            }
        }
    }

    const Ant::Asset::AssetReference& StaticMeshComponent::GetStaticMeshReference() const noexcept
    {
        return m_StaticMeshReference;
    }

    void StaticMeshComponent::SetStaticMeshReference(Ant::Asset::AssetReference staticMeshReference) noexcept
    {
        (void)SetStaticMeshReferenceConcrete(staticMeshReference, false);
    }

    bool StaticMeshComponent::SetStaticMeshReferenceConcrete(
        Ant::Asset::AssetReference& staticMeshReference,
        bool bPrepared) noexcept
    {
        if (bPrepared
                ? !IsPreparedAuthoredPropertyClaimed()
                : !CanMutateAuthoredProperty())
        {
            return false;
        }
        if (!bPrepared && m_StaticMeshReference == staticMeshReference)
        {
            return false;
        }

        using std::swap;
        swap(m_StaticMeshReference, staticMeshReference);
        AdvanceRevision(m_StaticMeshRevision);
        NotifySerializedAuthoredPropertyChanged();
        return true;
    }

    Ant::Asset::AssetHandle StaticMeshComponent::GetLoadedStaticMeshHandle() const noexcept
    {
        return m_StaticMeshHandle;
    }

    void StaticMeshComponent::SetLoadedStaticMeshHandle(Ant::Asset::AssetHandle staticMeshHandle) noexcept
    {
        if (m_StaticMeshHandle == staticMeshHandle)
        {
            return;
        }

        m_StaticMeshHandle = staticMeshHandle;
        m_SkinPlayback.reset();
        m_Motion.Reset();
        m_Interrupted.clear();
        m_MotionEvents.clear();
        m_UntilSample=0;
        m_PlayRate=1;
        m_Stride=1;
        m_Floor={};
        if (m_SkinPose)
        {
            m_SkinPose.reset();
            AdvanceRevision(m_SkinPoseRevision);
        }
        AdvanceRevision(m_StaticMeshRevision);
        NotifyDerivedComponentChanged();
    }

    std::uint64_t StaticMeshComponent::GetStaticMeshRevision() const noexcept
    {
        return m_StaticMeshRevision;
    }

    const Ant::Asset::MeshSkinPose* StaticMeshComponent::GetSkinPose() const noexcept
    {
        return m_SkinPose ? &*m_SkinPose : nullptr;
    }

    void StaticMeshComponent::PrepareForMotion() noexcept
    {
        if (!m_bMotionExpected)
        {
            m_bMotionExpected = true;
            NotifyDerivedComponentChanged();
        }
    }

    void StaticMeshComponent::SetSkinPose(Ant::Asset::MeshSkinPose pose) noexcept
    {
        m_SkinPose = std::move(pose);
        AdvanceRevision(m_SkinPoseRevision);
        NotifyDerivedComponentChanged();
    }

    void StaticMeshComponent::ClearSkinPose() noexcept
    {
        if (m_SkinPose)
        {
            m_SkinPose.reset();
            AdvanceRevision(m_SkinPoseRevision);
            NotifyDerivedComponentChanged();
        }
    }

    std::uint64_t StaticMeshComponent::GetSkinPoseRevision() const noexcept
    {
        return m_SkinPoseRevision;
    }

    const Ant::Asset::MeshSkeleton* StaticMeshComponent::GetSkinRig() const noexcept
    {
        return m_SkinPlayback ? m_SkinPlayback->m_Mesh->GetSkeleton() : nullptr;
    }

    const std::vector<Ant::Asset::MeshAnimationClip>& StaticMeshComponent::Clips() const
    {
        return m_Motion ? m_Motion->m_Clips : GetSkinRig()->m_Clips;
    }

    bool StaticMeshComponent::BindMotionSet(Ant::SharedPtr<const Ant::Asset::MotionSet> set)
    {
        if (!m_SkinPlayback || !set || set->m_Clips.empty() || set->m_Clips.size()!=set->m_Markers.size())
            return false;
        const auto* rig = GetSkinRig();
        if (!rig || set->m_Root >= rig->m_Joints.size()) return false;
        for (const auto& clip : set->m_Clips)
        {
            if (!(clip.m_Duration>=.001 && clip.m_Duration<=86400)) return false;
            for (const auto& track : clip.m_Tracks)
                if (track.m_Joint>=rig->m_Joints.size() || track.m_Keys.empty()) return false;
        }
        auto& current = *m_SkinPlayback;
        auto pose = current.m_Mesh->EvaluateSkinPose(0,0,0,0,0,{.m_Set=set.Get()});
        if (!pose || !SetPlaybackRate(set->m_Rate)) return false;
        m_Motion = std::move(set);
        current = SkinPlayback{current.m_Mesh,0,0};
        m_Interrupted.clear();
        m_MotionEvents.clear();
        m_UntilSample = 0;
        SetSkinPose(std::move(*pose));
        return true;
    }

    void StaticMeshComponent::SetPoseBudget(unsigned stride, std::array<std::optional<double>,2> floor) noexcept
    {
        stride=std::clamp(stride,1u,8u);
        if (stride<m_Stride) m_UntilSample=0;
        m_Stride=stride;
        m_Floor=floor;
    }

    bool StaticMeshComponent::SetPlaybackRate(double rate) noexcept
    {
        if (!(rate>=.01 && rate<=8)) return false;
        m_PlayRate=rate;
        return true;
    }

    std::vector<std::string> StaticMeshComponent::TakeMotionEvents()
    {
        return std::exchange(m_MotionEvents,{});
    }

    std::optional<StaticMeshComponent::PlaybackState> StaticMeshComponent::GetPlaybackState() const
    {
        if (!m_SkinPlayback) return {};
        const auto& p=*m_SkinPlayback;
        const auto& clips=Clips();
        if (p.m_ClipA>=clips.size() || p.m_ClipB>=clips.size()) return {};
        return PlaybackState{clips[p.m_ClipA].m_Name,clips[p.m_ClipB].m_Name,p.m_TimeA,p.m_TimeB,p.m_Blend,
                             p.m_FadeDuration,p.m_FadeElapsed,m_PlayRate,p.m_Held};
    }

    bool StaticMeshComponent::RestorePlayback(const PlaybackState& saved)
    {
        const auto a=FindSkinClip(saved.m_Source), b=FindSkinClip(saved.m_Target);
        if (!a || !b || !(saved.m_Blend>=0 && saved.m_Blend<=1 && saved.m_Elapsed>=0 &&
            saved.m_Elapsed<=saved.m_Duration && std::isfinite(saved.m_Duration) &&
            std::isfinite(saved.m_TimeA) && std::isfinite(saved.m_TimeB) && saved.m_TimeA>=0 && saved.m_TimeB>=0))
            return false;
        const auto time=[&](std::size_t i, double t) {
            const double duration=Clips()[i].m_Duration;
            return duration>0 ? std::fmod(t,duration) : 0.;
        };
        const auto ta=time(*a,saved.m_TimeA), tb=time(*b,saved.m_TimeB);
        auto pose=m_SkinPlayback->m_Mesh->EvaluateSkinPose(*a,ta,*b,tb,saved.m_Blend,
            {.m_Set=m_Motion.Get(),.m_Floor=m_Floor});
        if (!pose || !SetPlaybackRate(saved.m_Rate)) return false;
        *m_SkinPlayback=SkinPlayback{m_SkinPlayback->m_Mesh,*a,*b,saved.m_Blend,ta,tb,saved.m_Duration,
                                    saved.m_Elapsed,saved.m_bHeld};
        m_Interrupted.clear();
        m_MotionEvents.clear();
        m_UntilSample=0;
        SetSkinPose(std::move(*pose));
        return true;
    }

    bool StaticMeshComponent::PlaySkinAnimation(
        Ant::SharedPtr<const Ant::Asset::StaticMeshAsset> mesh,
        std::size_t clipA, std::size_t clipB, double blend)
    {
        if (mesh == nullptr)
        {
            return false;
        }
        if (m_SkinPlayback && m_SkinPlayback->m_Mesh == mesh &&
            m_SkinPlayback->m_ClipA == clipA && m_SkinPlayback->m_ClipB == clipB &&
            m_SkinPlayback->m_Blend == blend)
        {
            m_SkinPlayback->m_Held = false;
            return true;
        }
        const bool sameMesh = m_SkinPlayback && m_SkinPlayback->m_Mesh==mesh;
        auto pose = mesh->EvaluateSkinPose(clipA, 0, clipB, 0, blend, {.m_Set=sameMesh ? m_Motion.Get() : nullptr});
        if (!pose)
        {
            return false;
        }
        if (!sameMesh) { m_Motion.Reset(); m_PlayRate=1; m_Floor={}; }
        m_Interrupted.clear();
        m_UntilSample=0;
        m_SkinPlayback = SkinPlayback{ std::move(mesh), clipA, clipB, blend };
        SetSkinPose(std::move(*pose));
        return true;
    }

    std::optional<std::size_t> StaticMeshComponent::FindSkinClip(std::string_view name) const noexcept
    {
        if (!m_SkinPlayback) return {};
        const auto& clips = Clips();
        const auto found = std::ranges::find(clips, name, &Ant::Asset::MeshAnimationClip::m_Name);
        if (found == clips.end()) return {};
        return static_cast<std::size_t>(found - clips.begin());
    }

    bool StaticMeshComponent::CrossFadeSkinAnimation(std::size_t clip, double seconds)
    {
        if (!m_SkinPlayback || !std::isfinite(seconds) || seconds < 0) return false;
        auto& current = *m_SkinPlayback;
        if (clip >= Clips().size()) return false;
        current.m_Held = false;
        if (current.m_ClipB == clip && (current.m_FadeDuration > 0 || current.m_ClipA == clip))
            return true;
        if (seconds == 0) return PlaySkinAnimation(current.m_Mesh, clip, clip, 0);
        m_UntilSample=0;
        if (current.m_FadeDuration > 0 && m_SkinPose)
            m_Interrupted=m_SkinPose->m_Locals;
        else
            m_Interrupted.clear();
        const bool fromSecond = current.m_Blend >= 0.5;
        const auto sourceClip = fromSecond ? current.m_ClipB : current.m_ClipA;
        const auto sourceTime = fromSecond ? current.m_TimeB : current.m_TimeA;
        const double targetTime = sourceClip == clip ? sourceTime : 0;
        current.m_ClipA = sourceClip;
        current.m_ClipB = clip;
        current.m_TimeA = sourceTime;
        current.m_TimeB = targetTime;
        current.m_Blend = 0;
        current.m_FadeDuration = seconds;
        current.m_FadeElapsed = 0;
        return true;
    }

    bool StaticMeshComponent::SeekSkinAnimation(std::size_t clip, double time, bool hold)
    {
        if (!m_SkinPlayback || !std::isfinite(time) || time < 0) return false;
        auto& playback = *m_SkinPlayback;
        const auto& clips = Clips();
        if (clip >= clips.size()) return false;
        const double duration = clips[clip].m_Duration;
        time = duration > 0 ? std::fmod(time, duration) : 0;
        auto pose = playback.m_Mesh->EvaluateSkinPose(clip, time, clip, time, 0,
            {.m_Set=m_Motion.Get(),.m_Floor=m_Floor});
        if (!pose) return false;
        m_Interrupted.clear();
        m_UntilSample=0;
        playback.m_ClipA = playback.m_ClipB = clip;
        playback.m_TimeA = playback.m_TimeB = time;
        playback.m_Blend = playback.m_FadeElapsed = playback.m_FadeDuration = 0;
        playback.m_Held = hold;
        SetSkinPose(std::move(*pose));
        return true;
    }

    void StaticMeshComponent::StopSkinAnimation() noexcept
    {
        m_SkinPlayback.reset();
        m_Motion.Reset();
        m_Interrupted.clear();
        m_MotionEvents.clear();
        m_UntilSample=0;
        m_PlayRate=1;
        m_Stride=1;
        m_Floor={};
        ClearSkinPose();
    }

    void StaticMeshComponent::OnOwnerTick(double deltaSeconds)
    {
        if (!m_SkinPlayback || m_SkinPlayback->m_Held || !std::isfinite(deltaSeconds) || deltaSeconds<=0)
            return;
        auto& p=*m_SkinPlayback;
        const auto& clips=Clips();
        const auto delta = deltaSeconds*m_PlayRate;
        if (!std::isfinite(delta)) return;
        const auto advance = [&](std::size_t clip, double time) {
            if (clip==Ant::Asset::BindPoseClip || clips[clip].m_Duration<=0) return 0.;
            const double duration=clips[clip].m_Duration;
            return std::fmod(time+std::fmod(delta,duration),duration);
        };
        // Only the incoming action owns contacts during a blend. Deliver each marker in
        // (old, new] exactly once, even on skipped pose samples and multi-loop steps.
        if (m_Motion && p.m_ClipB<m_Motion->m_Markers.size())
        {
            const auto& markers=m_Motion->m_Markers[p.m_ClipB];
            const double period=clips[p.m_ClipB].m_Duration;
            const double end=p.m_TimeB+delta;
            if (!markers.empty())
                for (double start=0; start<end && m_MotionEvents.size()<128; start+=period)
                    for (const auto& marker : markers)
                        if (start+marker.m_Time>p.m_TimeB && start+marker.m_Time<=end && m_MotionEvents.size()<128)
                            m_MotionEvents.push_back(marker.m_Name);
        }
        p.m_TimeA=advance(p.m_ClipA,p.m_TimeA);
        p.m_TimeB=advance(p.m_ClipB,p.m_TimeB);
        if (p.m_FadeDuration>0)
        {
            p.m_FadeElapsed=std::min(p.m_FadeDuration,p.m_FadeElapsed+deltaSeconds);
            const auto f=p.m_FadeElapsed/p.m_FadeDuration;
            p.m_Blend=f*f*(3-2*f);
            if (f>=1)
            {
                p.m_ClipA=p.m_ClipB;
                p.m_TimeA=p.m_TimeB;
                p.m_Blend=p.m_FadeDuration=p.m_FadeElapsed=0;
                m_Interrupted.clear();
                m_UntilSample=0;
            }
        }
        if (m_UntilSample)
        {
            --m_UntilSample;
            ++m_Meter.m_Skipped;
            return;
        }
        const auto start=std::chrono::steady_clock::now();
        if (auto pose=p.m_Mesh->EvaluateSkinPose(p.m_ClipA,p.m_TimeA,p.m_ClipB,p.m_TimeB,p.m_Blend,
                {.m_Set=m_Motion.Get(),.m_Interrupted=m_Interrupted,.m_Floor=m_Floor}))
        {
            SetSkinPose(std::move(*pose));
            m_UntilSample=m_Stride-1;
            ++m_Meter.m_Samples;
            m_Meter.m_SampleMilliseconds+=std::chrono::duration<double,std::milli>(
                std::chrono::steady_clock::now()-start).count();
        }
    }

    const Ant::Asset::AssetReference& StaticMeshComponent::GetMaterialReference() const noexcept
    {
        return m_MaterialReference;
    }

    void StaticMeshComponent::SetMaterialReference(Ant::Asset::AssetReference materialReference) noexcept
    {
        (void)SetMaterialReferenceConcrete(materialReference, false);
    }

    bool StaticMeshComponent::SetMaterialReferenceConcrete(
        Ant::Asset::AssetReference& materialReference,
        bool bPrepared) noexcept
    {
        if (bPrepared
                ? !IsPreparedAuthoredPropertyClaimed()
                : !CanMutateAuthoredProperty())
        {
            return false;
        }
        if (!bPrepared && m_MaterialReference == materialReference)
        {
            return false;
        }

        using std::swap;
        swap(m_MaterialReference, materialReference);
        AdvanceRevision(m_MaterialRevision);
        NotifySerializedAuthoredPropertyChanged();
        return true;
    }

    Ant::Asset::AssetHandle StaticMeshComponent::GetLoadedMaterialHandle() const noexcept
    {
        return m_MaterialHandle;
    }

    void StaticMeshComponent::SetLoadedMaterialHandle(Ant::Asset::AssetHandle materialHandle) noexcept
    {
        if (m_MaterialHandle == materialHandle)
        {
            return;
        }

        m_MaterialHandle = materialHandle;
        AdvanceRevision(m_MaterialRevision);
        NotifyDerivedComponentChanged();
    }

    const Ant::Math::LinearColor& StaticMeshComponent::GetMaterialBaseColor() const noexcept
    {
        return m_MaterialBaseColor;
    }

    void StaticMeshComponent::SetMaterialBaseColor(const Ant::Math::LinearColor& baseColor) noexcept
    {
        (void)SetMaterialBaseColorConcrete(baseColor, false);
    }

    bool StaticMeshComponent::SetMaterialBaseColorConcrete(
        const Ant::Math::LinearColor& baseColor,
        bool bPrepared) noexcept
    {
        if (bPrepared
                ? !IsPreparedAuthoredPropertyClaimed()
                : !CanMutateAuthoredProperty())
        {
            return false;
        }
        if (!IsFiniteSceneColor(baseColor) || (!bPrepared && m_MaterialBaseColor.IsNearlyEqual(baseColor)))
        {
            return false;
        }

        m_MaterialBaseColor = baseColor;
        AdvanceRevision(m_MaterialRevision);
        NotifySerializedAuthoredPropertyChanged();
        return true;
    }

    std::uint64_t StaticMeshComponent::GetMaterialRevision() const noexcept
    {
        return m_MaterialRevision;
    }
}
