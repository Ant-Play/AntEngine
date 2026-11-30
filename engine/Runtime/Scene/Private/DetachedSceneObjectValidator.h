#pragma once

#include "Actor.h"
#include "ActorComponent.h"
#include "PropertyInfo.h"
#include "SceneComponent.h"
#include "TypeInfo.h"
#include "TypeRegistry.h"

namespace Ant::Scene
{
    class DetachedSceneObjectValidator final
    {
    public:
        [[nodiscard]] static bool IsCanonicalActorShell(
            const Actor& actor) noexcept
        {
            return actor.m_World == nullptr
                && !actor.m_Handle.IsValid()
                && actor.m_SceneObjectId.IsValid()
                && actor.m_ComponentSlots.empty()
                && actor.m_FreeComponentSlots.empty()
                && actor.m_ComponentAuthoredOrder.empty()
                && actor.m_ComponentCount == 0
                && actor.m_NextFreshComponentGeneration == 1
                && actor.m_RootComponent == nullptr
                && actor.m_ComponentRemovalBlockDepth == 0
                && actor.m_ComponentRemovalInProgressDepth == 0
                && !actor.m_bRootRemovalWithoutReplacementInProgress
                && !actor.m_bSceneObjectRegistered
                && !actor.m_bPendingKill
                && !actor.m_bEndPlayPending
                && !actor.m_bHasBegunPlay
                && !actor.m_bMutationBatchStructuralSeal
                && actor.m_MutationBatchGeneration == 0
                && actor.m_MutationBatchCandidateAssociation == 0
                && actor.m_MutationBatchAuthoredWriteDepth == 0;
        }

        [[nodiscard]] static bool IsCanonicalComponentShell(
            const ActorComponent& component) noexcept
        {
            if (component.m_Owner != nullptr
                || component.m_Handle.IsValid()
                || !component.m_SceneObjectId.IsValid()
                || component.m_bRegistered
                || component.m_bOwnerBegunPlay
                || component.m_bMutationBatchStructuralSeal
                || component.m_MutationBatchGeneration != 0
                || component.m_MutationBatchCandidateAssociation != 0
                || component.m_MutationBatchAuthoredWriteDepth != 0)
            {
                return false;
            }
            const auto* const sceneComponent =
                dynamic_cast<const SceneComponent*>(&component);
            return sceneComponent == nullptr
                || (sceneComponent->m_Parent == nullptr
                    && sceneComponent->m_Children.empty());
        }

        [[nodiscard]] static bool HasValidSerializableDefaults(
            const Ant::Reflection::TypeRegistry& registry,
            const Ant::Reflection::TypeInfo& reflectedType,
            const void* exactObject)
        {
            if (!registry.IsFrozen() || exactObject == nullptr)
            {
                return false;
            }

            const Ant::Reflection::TypeInfo* current = &reflectedType;
            const std::size_t maximumDepth = registry.GetTypes().size();
            for (std::size_t depth = 0; depth <= maximumDepth; ++depth)
            {
                for (const Ant::Reflection::PropertyInfo& property :
                    current->GetProperties())
                {
                    if (!property.HasFlag(
                            Ant::Reflection::PropertyFlags::Serializable))
                    {
                        continue;
                    }

                    const Ant::Reflection::PropertyAccessResult value =
                        property.GetValue(exactObject);
                    if (!value.m_bSuccess
                        || value.m_Value.GetType() != property.GetValueType())
                    {
                        return false;
                    }
                }

                if (!current->GetBaseType().has_value())
                {
                    return true;
                }
                current = registry.FindType(*current->GetBaseType());
                if (current == nullptr)
                {
                    return false;
                }
            }
            return false;
        }
    };
}
