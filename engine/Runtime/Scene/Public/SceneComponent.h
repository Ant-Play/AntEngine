#pragma once

#include "ActorComponent.h"
#include "Math/Transform.h"

#include <cstddef>
#include <vector>

namespace Ant::Scene
{
    class SceneComponent : public ActorComponent
    {
    public:
        SceneComponent() = default;
        ~SceneComponent() override;

        const Ant::Math::Transform& GetRelativeTransform() const noexcept;
        void SetRelativeTransform(const Ant::Math::Transform& transform) noexcept;
        const Ant::Math::Vector3& GetRelativeLocation() const noexcept;
        void SetRelativeLocation(const Ant::Math::Vector3& location) noexcept;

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
        bool IsDescendantOf(const SceneComponent& ancestor) const noexcept;
        void RemoveAttachChild(SceneComponent& child) noexcept;

        Ant::Math::Transform m_RelativeTransform = Ant::Math::Transform::Identity();
        SceneComponent* m_Parent = nullptr;
        std::vector<SceneComponent*> m_Children;
    };
}
