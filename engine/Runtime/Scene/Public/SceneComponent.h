#pragma once

#include "ActorComponent.h"
#include "Math/Transform.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace Ant::Scene
{
    class DetachedSceneObjectValidator;
    class PreparedWorldReplacementTestAccess;
    class WorldMutationBatch;
    class WorldMutationPublicationImage;
    class PreparedAuthoredPropertyAccess;
    class WorldAuthoringSnapshot;
    class WorldAuthoringSnapshotTestAccess;

    class SceneComponent : public ActorComponent
    {
    public:
        SceneComponent();
        ~SceneComponent() override;

        const Ant::Math::Transform& GetRelativeTransform() const noexcept;
        void SetRelativeTransform(const Ant::Math::Transform& transform) noexcept;
        const Ant::Math::Vector3& GetRelativeLocation() const noexcept;
        void SetRelativeLocation(const Ant::Math::Vector3& location) noexcept;
        std::uint64_t GetTransformRevision() const noexcept;

        Ant::Math::Transform GetWorldTransform() const noexcept;
        Ant::Math::Vector3 GetWorldLocation() const noexcept;

        SceneComponent* GetAttachParent() noexcept;
        const SceneComponent* GetAttachParent() const noexcept;
        std::size_t GetAttachChildCount() const noexcept;
        SceneComponent* GetAttachChild(std::size_t index);
        const SceneComponent* GetAttachChild(std::size_t index) const;

        void AttachTo(SceneComponent& parent);
        void DetachFromParent() noexcept;

    private:
        friend class Actor;
        friend class World;
        friend class PreparedWorldReplacementTestAccess;
        friend class DetachedSceneObjectValidator;
        friend class WorldMutationBatch;
        friend class WorldMutationPublicationImage;
        friend class PreparedAuthoredPropertyAccess;
        friend class WorldAuthoringSnapshot;
        friend class WorldAuthoringSnapshotTestAccess;

        bool IsDescendantOf(const SceneComponent& ancestor) const noexcept;
        bool SetRelativeTransformConcrete(
            const Ant::Math::Transform& transform,
            bool bPrepared) noexcept;
        void PublishRelativeTransform(const Ant::Math::Transform& transform) noexcept;
        void DetachFromParentUnchecked() noexcept;
        void AdvanceTransformRevision() noexcept;
        void AdvanceTransformRevisionTree() noexcept;
        void RemoveAttachChild(SceneComponent& child) noexcept;

        Ant::Math::Transform m_RelativeTransform = Ant::Math::Transform::Identity();
        SceneComponent* m_Parent = nullptr;
        std::vector<SceneComponent*> m_Children;
        std::uint64_t m_TransformRevision = 0;
    };
}
