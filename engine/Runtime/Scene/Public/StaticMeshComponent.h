#pragma once

#include "SceneComponent.h"

#include "AssetHandle.h"
#include "AssetReference.h"
#include "MeshSkin.h"
#include "Math/Color.h"

#include <cstdint>
#include <optional>
#include <string_view>

namespace Ant::Scene
{
    class StaticMeshComponent : public SceneComponent
    {
    public:
        const Ant::Asset::AssetReference& GetStaticMeshReference() const noexcept;
        void SetStaticMeshReference(Ant::Asset::AssetReference staticMeshReference) noexcept;
        Ant::Asset::AssetHandle GetLoadedStaticMeshHandle() const noexcept;
        void SetLoadedStaticMeshHandle(Ant::Asset::AssetHandle staticMeshHandle) noexcept;
        std::uint64_t GetStaticMeshRevision() const noexcept;

        // Runtime hint for scenery that starts at rest. Does not mark the
        // transform dirty, synthesize motion or change the saved scene.
        void PrepareForMotion() noexcept;
        [[nodiscard]] bool IsMotionExpected() const noexcept { return m_bMotionExpected; }
        const Ant::Asset::MeshSkinPose* GetSkinPose() const noexcept;
        void SetSkinPose(Ant::Asset::MeshSkinPose pose) noexcept;
        void ClearSkinPose() noexcept;
        std::uint64_t GetSkinPoseRevision() const noexcept;
        [[nodiscard]] bool PlaySkinAnimation(
            Ant::SharedPtr<const Ant::Asset::StaticMeshAsset> mesh,
            std::size_t clipA, std::size_t clipB, double blend);
        void StopSkinAnimation() noexcept;
        [[nodiscard]] const Ant::Asset::MeshSkeleton* GetSkinRig() const noexcept;
        [[nodiscard]] const Ant::Asset::MotionSet* GetMotionSet() const noexcept { return m_Motion.Get(); }
        [[nodiscard]] bool BindMotionSet(Ant::SharedPtr<const Ant::Asset::MotionSet> set);
        void SetPoseBudget(unsigned stride, std::array<std::optional<double>,2> floor) noexcept;
        [[nodiscard]] bool SetPlaybackRate(double rate) noexcept;
        [[nodiscard]] std::vector<std::string> TakeMotionEvents();
        struct PlaybackState
        {
            std::string m_Source, m_Target;
            double m_TimeA = 0, m_TimeB = 0, m_Blend = 0, m_Duration = 0, m_Elapsed = 0, m_Rate = 1;
            bool m_bHeld = false;
        };
        [[nodiscard]] std::optional<PlaybackState> GetPlaybackState() const;
        [[nodiscard]] bool RestorePlayback(const PlaybackState& saved);
        struct PoseMeter
        {
            std::uint64_t m_Samples=0, m_Skipped=0;
            double m_SampleMilliseconds=0;
        };
        [[nodiscard]] const PoseMeter& GetPoseMeter() const noexcept { return m_Meter; }
        [[nodiscard]] unsigned GetPoseStride() const noexcept { return m_Stride; }
        [[nodiscard]] bool HasSkinPlayback() const noexcept { return m_SkinPlayback.has_value(); }
        [[nodiscard]] std::optional<std::size_t> FindSkinClip(std::string_view name) const noexcept;
        [[nodiscard]] bool CrossFadeSkinAnimation(std::size_t clip, double seconds);
        // Restore an exact phase after streaming, or hold a pose while an
        // interaction owns the animation. Ordinary playback releases the hold.
        [[nodiscard]] bool SeekSkinAnimation(std::size_t clip, double time, bool hold);
        const Ant::Asset::AssetReference& GetMaterialReference() const noexcept;
        void SetMaterialReference(Ant::Asset::AssetReference materialReference) noexcept;
        Ant::Asset::AssetHandle GetLoadedMaterialHandle() const noexcept;
        void SetLoadedMaterialHandle(Ant::Asset::AssetHandle materialHandle) noexcept;
        const Ant::Math::LinearColor& GetMaterialBaseColor() const noexcept;
        void SetMaterialBaseColor(const Ant::Math::LinearColor& baseColor) noexcept;
        std::uint64_t GetMaterialRevision() const noexcept;

    private:
        friend class PreparedAuthoredPropertyAccess;

        bool SetStaticMeshReferenceConcrete(
            Ant::Asset::AssetReference& staticMeshReference,
            bool bPrepared) noexcept;
        bool SetMaterialReferenceConcrete(
            Ant::Asset::AssetReference& materialReference,
            bool bPrepared) noexcept;
        bool SetMaterialBaseColorConcrete(
            const Ant::Math::LinearColor& baseColor,
            bool bPrepared) noexcept;
        void OnOwnerTick(double deltaSeconds) override;

        struct SkinPlayback final
        {
            Ant::SharedPtr<const Ant::Asset::StaticMeshAsset> m_Mesh;
            std::size_t m_ClipA = Ant::Asset::BindPoseClip;
            std::size_t m_ClipB = Ant::Asset::BindPoseClip;
            double m_Blend = 0;
            double m_TimeA = 0;
            double m_TimeB = 0;
            double m_FadeDuration = 0;
            double m_FadeElapsed = 0;
            bool m_Held = false;
        };

        Ant::Asset::AssetReference m_StaticMeshReference;
        Ant::Asset::AssetReference m_MaterialReference;
        Ant::Asset::AssetHandle m_StaticMeshHandle;
        Ant::Asset::AssetHandle m_MaterialHandle;
        Ant::Math::LinearColor m_MaterialBaseColor = Ant::Math::LinearColor(1.0f, 0.85f, 0.25f, 1.0f);
        std::uint64_t m_StaticMeshRevision = 0;
        bool m_bMotionExpected = false;
        std::optional<Ant::Asset::MeshSkinPose> m_SkinPose;
        std::optional<SkinPlayback> m_SkinPlayback;
        [[nodiscard]] const std::vector<Ant::Asset::MeshAnimationClip>& Clips() const;
        Ant::SharedPtr<const Ant::Asset::MotionSet> m_Motion;
        std::vector<Ant::Math::Transform> m_Interrupted;
        std::array<std::optional<double>,2> m_Floor{};
        std::vector<std::string> m_MotionEvents;
        unsigned m_Stride = 1, m_UntilSample = 0;
        PoseMeter m_Meter;
        double m_PlayRate = 1;
        std::uint64_t m_SkinPoseRevision = 0;
        std::uint64_t m_MaterialRevision = 0;
    };
}
