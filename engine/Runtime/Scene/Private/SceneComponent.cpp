#include "SceneComponent.h"

#include "Actor.h"
#include "Misc/Assert.h"

#include <algorithm>

namespace Ant::Scene
{
    SceneComponent::~SceneComponent()
    {
        DetachFromParent();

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
        if (m_RelativeTransform.IsNearlyEqual(transform))
        {
            return;
        }

        m_RelativeTransform = transform;
        AdvanceTransformRevisionTree();
    }

    const Ant::Math::Vector3& SceneComponent::GetRelativeLocation() const noexcept
    {
        return m_RelativeTransform.GetLocation();
    }

    void SceneComponent::SetRelativeLocation(const Ant::Math::Vector3& location) noexcept
    {
        if (m_RelativeTransform.GetLocation().IsNearlyEqual(location))
        {
            return;
        }

        m_RelativeTransform.SetLocation(location);
        AdvanceTransformRevisionTree();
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

        if (m_Parent != nullptr)
        {
            SceneComponent* previousParent = m_Parent;
            m_Parent = nullptr;
            previousParent->RemoveAttachChild(*this);
        }

        m_Parent = &parent;
        parent.m_Children.push_back(this);
        AdvanceTransformRevisionTree();
    }

    void SceneComponent::DetachFromParent() noexcept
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
