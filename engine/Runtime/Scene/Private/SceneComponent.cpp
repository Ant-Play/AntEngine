#include "SceneComponent.h"

#include "Actor.h"
#include "Misc/Assert.h"
#include "World.h"

#include <algorithm>
#include <stdexcept>

namespace Ant::Scene
{
    SceneComponent::SceneComponent()
        : m_Children(std::size_t{0})
    {
    }

    SceneComponent::~SceneComponent()
    {
        DetachFromParentUnchecked();

        for (SceneComponent* child : m_Children)
        {
            if (child != nullptr && child->m_Parent == this)
            {
                child->m_Parent = nullptr;
                child->AdvanceTransformRevisionTree();
            }
        }
        m_Children.clear();
    }

    const Ant::Math::Transform& SceneComponent::GetRelativeTransform() const noexcept
    {
        return m_RelativeTransform;
    }

    void SceneComponent::SetRelativeTransform(const Ant::Math::Transform& transform) noexcept
    {
        (void)SetRelativeTransformConcrete(transform, false);
    }

    bool SceneComponent::SetRelativeTransformConcrete(
        const Ant::Math::Transform& transform,
        bool bPrepared) noexcept
    {
        if (bPrepared
                ? !IsPreparedAuthoredPropertyClaimed()
                : !CanMutateAuthoredProperty())
        {
            return false;
        }
        if (!transform.IsValid() || (!bPrepared && m_RelativeTransform.IsNearlyEqual(transform)))
        {
            return false;
        }

        PublishRelativeTransform(transform);
        return true;
    }

    void SceneComponent::PublishRelativeTransform(const Ant::Math::Transform& transform) noexcept
    {
        m_RelativeTransform = transform;
        AdvanceTransformRevisionTree();
        NotifySerializedAuthoredPropertyChanged();
    }

    const Ant::Math::Vector3& SceneComponent::GetRelativeLocation() const noexcept
    {
        return m_RelativeTransform.GetLocation();
    }

    void SceneComponent::SetRelativeLocation(const Ant::Math::Vector3& location) noexcept
    {
        if (!CanMutateAuthoredProperty())
        {
            return;
        }
        if (location.ContainsNaN() || m_RelativeTransform.GetLocation().IsNearlyEqual(location))
        {
            return;
        }

        m_RelativeTransform.SetLocation(location);
        AdvanceTransformRevisionTree();
        NotifySerializedAuthoredPropertyChanged();
    }

    std::uint64_t SceneComponent::GetTransformRevision() const noexcept
    {
        return m_TransformRevision;
    }

    Ant::Math::Transform SceneComponent::GetWorldTransform() const noexcept
    {
        if (m_Parent == nullptr)
        {
            return m_RelativeTransform;
        }

        return m_Parent->GetWorldTransform() * m_RelativeTransform;
    }

    Ant::Math::Vector3 SceneComponent::GetWorldLocation() const noexcept
    {
        return GetWorldTransform().GetLocation();
    }

    SceneComponent* SceneComponent::GetAttachParent() noexcept
    {
        return m_Parent;
    }

    const SceneComponent* SceneComponent::GetAttachParent() const noexcept
    {
        return m_Parent;
    }

    std::size_t SceneComponent::GetAttachChildCount() const noexcept
    {
        return m_Children.size();
    }

    SceneComponent* SceneComponent::GetAttachChild(std::size_t index)
    {
        ANT_CHECKF(index < m_Children.size(), "SceneComponent attach child index {} is out of range", index);
        return m_Children[index];
    }

    const SceneComponent* SceneComponent::GetAttachChild(std::size_t index) const
    {
        ANT_CHECKF(index < m_Children.size(), "SceneComponent attach child index {} is out of range", index);
        return m_Children[index];
    }

    void SceneComponent::AttachTo(SceneComponent& parent)
    {
        if (m_bMutationBatchStructuralSeal)
        {
            throw std::logic_error(
                "cannot attach a sealed mutation batch Component candidate");
        }
        if (Actor* owner = GetOwner())
        {
            owner->CheckCanMutateStructure();
        }
        ANT_CHECKF(&parent != this, "Cannot attach SceneComponent to itself");
        ANT_CHECKF(GetOwner() != nullptr, "Cannot attach SceneComponent without an owning actor");
        ANT_CHECKF(parent.GetOwner() != nullptr, "Cannot attach to SceneComponent without an owning actor");
        ANT_CHECKF(GetOwner() == parent.GetOwner(), "Cannot attach SceneComponents owned by different actors");
        ANT_CHECKF(GetOwner()->GetRootComponent() != this, "Cannot attach the actor root SceneComponent below another component");
        ANT_CHECKF(!parent.IsDescendantOf(*this), "Cannot attach SceneComponent to one of its descendants");

        if (m_Parent == &parent)
        {
            return;
        }

        // Grow the destination first so an allocation failure preserves both sides of the old link.
        parent.m_Children.push_back(this);
        if (m_Parent != nullptr)
        {
            m_Parent->RemoveAttachChild(*this);
        }

        m_Parent = &parent;
        AdvanceTransformRevisionTree();
        GetOwner()->AdvanceWorldMutationRevisionIfPublished();
    }

    void SceneComponent::DetachFromParent() noexcept
    {
        if (m_bMutationBatchStructuralSeal)
        {
            return;
        }
        if (Actor* owner = GetOwner();
            owner != nullptr && owner->m_World != nullptr
            && !owner->m_World->CanMutateActorStructure())
        {
            return;
        }
        if (m_Parent == nullptr)
        {
            return;
        }

        DetachFromParentUnchecked();
        if (Actor* owner = GetOwner())
        {
            owner->AdvanceWorldMutationRevisionIfPublished();
        }
    }

    void SceneComponent::DetachFromParentUnchecked() noexcept
    {
        if (m_Parent == nullptr)
        {
            return;
        }

        SceneComponent* previousParent = m_Parent;
        m_Parent = nullptr;
        previousParent->RemoveAttachChild(*this);
        AdvanceTransformRevisionTree();
    }

    bool SceneComponent::IsDescendantOf(const SceneComponent& ancestor) const noexcept
    {
        for (const SceneComponent* current = m_Parent; current != nullptr; current = current->m_Parent)
        {
            if (current == &ancestor)
            {
                return true;
            }
        }

        return false;
    }

    void SceneComponent::RemoveAttachChild(SceneComponent& child) noexcept
    {
        const auto childIt = std::find(m_Children.begin(), m_Children.end(), &child);
        if (childIt != m_Children.end())
        {
            m_Children.erase(childIt);
        }
    }

    void SceneComponent::AdvanceTransformRevision() noexcept
    {
        ++m_TransformRevision;
        if (m_TransformRevision == 0)
        {
            m_TransformRevision = 1;
        }
    }

    void SceneComponent::AdvanceTransformRevisionTree() noexcept
    {
        AdvanceTransformRevision();
        for (SceneComponent* child : m_Children)
        {
            if (child != nullptr && child->m_Parent == this)
            {
                child->AdvanceTransformRevisionTree();
            }
        }
    }
}
