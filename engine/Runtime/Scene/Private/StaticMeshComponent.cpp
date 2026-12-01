#include "StaticMeshComponent.h"
#include "ScenePropertyValidation.h"
#include "StaticMeshAsset.h"

#include <cmath>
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
            return true;
        }
        auto pose = mesh->EvaluateSkinPose(clipA, 0, clipB, 0, blend);
        if (!pose)
        {
            return false;
        }
        m_SkinPlayback = SkinPlayback{ std::move(mesh), clipA, clipB, blend };
        SetSkinPose(std::move(*pose));
        return true;
    }

    void StaticMeshComponent::StopSkinAnimation() noexcept
    {
        m_SkinPlayback.reset();
        ClearSkinPose();
    }

    void StaticMeshComponent::OnOwnerTick(double deltaSeconds)
    {
        if (!m_SkinPlayback || !std::isfinite(deltaSeconds) || deltaSeconds <= 0)
        {
            return;
        }
        auto& playback = *m_SkinPlayback;
        const auto& clips = playback.m_Mesh->GetSkeleton()->m_Clips;
        const auto advance = [&clips, deltaSeconds](std::size_t clip, double time)
        {
            if (clip == Ant::Asset::BindPoseClip || clips[clip].m_Duration <= 0)
            {
                return 0.0;
            }
            const double duration = clips[clip].m_Duration;
            return std::fmod(time + std::fmod(deltaSeconds, duration), duration);
        };
        const double timeA = advance(playback.m_ClipA, playback.m_TimeA);
        const double timeB = advance(playback.m_ClipB, playback.m_TimeB);
        if (timeA == playback.m_TimeA && timeB == playback.m_TimeB)
        {
            return;
        }
        if (auto pose = playback.m_Mesh->EvaluateSkinPose(
            playback.m_ClipA, timeA, playback.m_ClipB, timeB, playback.m_Blend))
        {
            playback.m_TimeA = timeA;
            playback.m_TimeB = timeB;
            SetSkinPose(std::move(*pose));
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
