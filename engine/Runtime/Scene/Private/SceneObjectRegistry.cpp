#include "SceneObjectRegistry.h"

#include "Actor.h"
#include "ActorComponent.h"
#include "ActorTypeCatalog.h"
#include "SceneReflection.h"
#include "TypeInfo.h"
#include "TypeRegistry.h"
#include "World.h"

#include <algorithm>
#include <typeinfo>
#include <utility>

namespace Ant::Scene
{
    namespace
    {
        const Ant::Reflection::TypeInfo* FindReflectedType(
            const World& world,
            const Ant::Reflection::TypeRegistry& registry,
            const Actor& actor) noexcept
        {
            if (const ActorTypeCatalog* catalog = world.GetActorTypeCatalog())
            {
                const std::string_view reflectedTypeName =
                    catalog->GetReflectedTypeName(actor);
                if (reflectedTypeName.empty())
                {
                    return nullptr;
                }
                for (const Ant::Reflection::TypeInfo* type : registry.GetTypes())
                {
                    if (type != nullptr && type->GetName() == reflectedTypeName)
                    {
                        return type;
                    }
                }
                return nullptr;
            }
            if (typeid(actor) != typeid(Actor))
            {
                return nullptr;
            }
            return registry.FindType(Ant::Reflection::TypeId::For<Actor>());
        }

        const Ant::Reflection::TypeInfo* FindReflectedType(
            const Ant::Reflection::TypeRegistry& registry,
            const ActorComponent& component)
        {
            const std::string typeName = GetComponentReflectionTypeName(component);
            return typeName.empty() ? nullptr : registry.FindType(typeName);
        }

        bool IsTypeCompatible(
            const Ant::Reflection::TypeRegistry& registry,
            const Ant::Reflection::TypeInfo& actual,
            Ant::Reflection::TypeId expected) noexcept
        {
            const Ant::Reflection::TypeInfo* current = &actual;
            while (current != nullptr)
            {
                if (current->GetId() == expected)
                {
                    return true;
                }
                current = current->GetBaseType().has_value()
                    ? registry.FindType(*current->GetBaseType())
                    : nullptr;
            }
            return false;
        }

        bool ValidateExpectedType(
            const World& world,
            const Actor& actor,
            Ant::Reflection::TypeId expectedType,
            SceneObjectResolveResult& result) noexcept
        {
            if (!expectedType.IsValid())
            {
                return true;
            }

            const Ant::Reflection::TypeRegistry* registry = world.GetTypeRegistry();
            if (registry == nullptr || !registry->IsFrozen())
            {
                result.m_Status = SceneObjectResolveStatus::ReflectedTypeUnavailable;
                result.m_TypeValidation = SceneObjectTypeValidation::Unavailable;
                return false;
            }

            const Ant::Reflection::TypeInfo* actual = FindReflectedType(
                world,
                *registry,
                actor);
            if (actual == nullptr)
            {
                result.m_Status = SceneObjectResolveStatus::ReflectedTypeUnavailable;
                result.m_TypeValidation = SceneObjectTypeValidation::Unavailable;
                return false;
            }

            result.m_ReflectedType = actual->GetId();
            if (!IsTypeCompatible(*registry, *actual, expectedType))
            {
                result.m_Status = SceneObjectResolveStatus::ReflectedTypeMismatch;
                result.m_TypeValidation = SceneObjectTypeValidation::Mismatched;
                return false;
            }
            result.m_TypeValidation = SceneObjectTypeValidation::Matched;
            return true;
        }

        bool ValidateExpectedType(
            const World& world,
            const ActorComponent& component,
            Ant::Reflection::TypeId expectedType,
            SceneObjectResolveResult& result)
        {
            if (!expectedType.IsValid())
            {
                return true;
            }

            const Ant::Reflection::TypeRegistry* registry = world.GetTypeRegistry();
            if (registry == nullptr || !registry->IsFrozen())
            {
                result.m_Status = SceneObjectResolveStatus::ReflectedTypeUnavailable;
                result.m_TypeValidation = SceneObjectTypeValidation::Unavailable;
                return false;
            }

            const Ant::Reflection::TypeInfo* actual = FindReflectedType(*registry, component);
            if (actual == nullptr)
            {
                result.m_Status = SceneObjectResolveStatus::ReflectedTypeUnavailable;
                result.m_TypeValidation = SceneObjectTypeValidation::Unavailable;
                return false;
            }

            result.m_ReflectedType = actual->GetId();
            if (!IsTypeCompatible(*registry, *actual, expectedType))
            {
                result.m_Status = SceneObjectResolveStatus::ReflectedTypeMismatch;
                result.m_TypeValidation = SceneObjectTypeValidation::Mismatched;
                return false;
            }
            result.m_TypeValidation = SceneObjectTypeValidation::Matched;
            return true;
        }
    }

    SceneObjectRegistry::SceneObjectRegistry(World& world)
        : m_World(&world)
        , m_LiveEntries(std::less<SceneObjectId>{})
        , m_Reservations(std::less<SceneObjectId>{})
        , m_ActorAuthoredOrder(std::size_t{0})
        , m_ComponentAuthoredOrder(std::size_t{0})
    {
    }

    SceneObjectResolveResult SceneObjectRegistry::ResolveActor(
        SceneObjectId id,
        Ant::Reflection::TypeId expectedType) const noexcept
    {
        SceneObjectResolveResult result;
        const auto found = m_LiveEntries.find(id);
        if (found == m_LiveEntries.end())
        {
            return result;
        }
        if (found->second.m_Kind != SceneObjectKind::Actor)
        {
            result.m_Status = SceneObjectResolveStatus::KindMismatch;
            return result;
        }

        const Actor* actor = static_cast<const World*>(m_World)->ResolveActor(
            found->second.m_ActorHandle);
        if (actor == nullptr)
        {
            result.m_Status = SceneObjectResolveStatus::StaleRuntimeHandle;
            return result;
        }
        if (actor->GetSceneObjectId() != id)
        {
            result.m_Status = SceneObjectResolveStatus::AuthoredIdMismatch;
            return result;
        }
        if (!ValidateExpectedType(*m_World, *actor, expectedType, result))
        {
            return result;
        }

        result.m_Status = SceneObjectResolveStatus::Resolved;
        result.m_Actor = actor;
        return result;
    }

    SceneObjectResolveResult SceneObjectRegistry::ResolveComponent(
        SceneObjectId id,
        ActorHandle expectedOwner,
        Ant::Reflection::TypeId expectedType) const noexcept
    {
        SceneObjectResolveResult result;
        const auto found = m_LiveEntries.find(id);
        if (found == m_LiveEntries.end())
        {
            return result;
        }
        if (found->second.m_Kind != SceneObjectKind::Component)
        {
            result.m_Status = SceneObjectResolveStatus::KindMismatch;
            return result;
        }
        if (expectedOwner.IsValid()
            && found->second.m_ActorHandle != expectedOwner)
        {
            result.m_Status = SceneObjectResolveStatus::OwnerMismatch;
            return result;
        }

        const Actor* owner = static_cast<const World*>(m_World)->ResolveActor(
            found->second.m_ActorHandle);
        if (owner == nullptr)
        {
            result.m_Status = SceneObjectResolveStatus::StaleRuntimeHandle;
            return result;
        }
        const ActorComponent* component = owner->ResolveComponent(
            found->second.m_ComponentHandle);
        if (component == nullptr)
        {
            result.m_Status = SceneObjectResolveStatus::StaleRuntimeHandle;
            return result;
        }
        if (component->GetOwner() != owner)
        {
            result.m_Status = SceneObjectResolveStatus::OwnerMismatch;
            return result;
        }
        if (component->GetSceneObjectId() != id)
        {
            result.m_Status = SceneObjectResolveStatus::AuthoredIdMismatch;
            return result;
        }
        try
        {
            if (!ValidateExpectedType(*m_World, *component, expectedType, result))
            {
                return result;
            }
        }
        catch (...)
        {
            result.m_Status = SceneObjectResolveStatus::ReflectedTypeUnavailable;
            result.m_TypeValidation = SceneObjectTypeValidation::Unavailable;
            return result;
        }

        result.m_Status = SceneObjectResolveStatus::Resolved;
        result.m_Actor = owner;
        result.m_Component = component;
        return result;
    }

    std::vector<SceneObjectId>
    SceneObjectRegistry::GetActorAuthoredOrderSnapshot() const
    {
        return m_ActorAuthoredOrder;
    }

    std::vector<SceneObjectId>
    SceneObjectRegistry::GetComponentAuthoredOrderSnapshot() const
    {
        return m_ComponentAuthoredOrder;
    }

    bool SceneObjectRegistry::IsReserved(SceneObjectId id) const noexcept
    {
        return m_Reservations.contains(id);
    }

    bool SceneObjectRegistry::RegisterActor(
        SceneObjectId id,
        ActorHandle handle,
        bool bRequireReservation)
    {
        if (!id.IsValid() || !handle.IsValid() || m_LiveEntries.contains(id))
        {
            return false;
        }

        const auto reservation = m_Reservations.find(id);
        if (bRequireReservation)
        {
            if (reservation == m_Reservations.end()
                || reservation->second.m_Kind != SceneObjectKind::Actor
                || !reservation->second.m_bRestoreInFlight)
            {
                return false;
            }
        }
        else if (reservation != m_Reservations.end())
        {
            return false;
        }

        const auto [entry, bInserted] = m_LiveEntries.emplace(
            id,
            Entry{
                .m_Kind = SceneObjectKind::Actor,
                .m_ActorHandle = handle,
            });
        if (!bInserted)
        {
            return false;
        }
        try
        {
            m_ActorAuthoredOrder.push_back(id);
        }
        catch (...)
        {
            m_LiveEntries.erase(entry);
            throw;
        }
        return true;
    }

    bool SceneObjectRegistry::RegisterComponent(
        SceneObjectId id,
        ActorHandle owner,
        ComponentHandle handle,
        bool bRequireReservation)
    {
        if (!id.IsValid()
            || !owner.IsValid()
            || !handle.IsValid()
            || m_LiveEntries.contains(id))
        {
            return false;
        }

        const auto reservation = m_Reservations.find(id);
        if (bRequireReservation)
        {
            if (reservation == m_Reservations.end()
                || reservation->second.m_Kind != SceneObjectKind::Component
                || !reservation->second.m_bRestoreInFlight)
            {
                return false;
            }
        }
        else if (reservation != m_Reservations.end())
        {
            return false;
        }

        const auto [entry, bInserted] = m_LiveEntries.emplace(
            id,
            Entry{
                .m_Kind = SceneObjectKind::Component,
                .m_ActorHandle = owner,
                .m_ComponentHandle = handle,
            });
        if (!bInserted)
        {
            return false;
        }
        try
        {
            m_ComponentAuthoredOrder.push_back(id);
        }
        catch (...)
        {
            m_LiveEntries.erase(entry);
            throw;
        }
        return true;
    }

    void SceneObjectRegistry::UnregisterActor(
        SceneObjectId id,
        ActorHandle expectedHandle) noexcept
    {
        const auto found = m_LiveEntries.find(id);
        if (found == m_LiveEntries.end()
            || found->second.m_Kind != SceneObjectKind::Actor
            || found->second.m_ActorHandle != expectedHandle)
        {
            return;
        }
        m_LiveEntries.erase(found);
        const auto authored = std::find(
            m_ActorAuthoredOrder.begin(),
            m_ActorAuthoredOrder.end(),
            id);
        if (authored != m_ActorAuthoredOrder.end())
        {
            m_ActorAuthoredOrder.erase(authored);
        }
    }

    void SceneObjectRegistry::UnregisterComponent(
        SceneObjectId id,
        ActorHandle expectedOwner,
        ComponentHandle expectedHandle) noexcept
    {
        const auto found = m_LiveEntries.find(id);
        if (found == m_LiveEntries.end()
            || found->second.m_Kind != SceneObjectKind::Component
            || found->second.m_ActorHandle != expectedOwner
            || found->second.m_ComponentHandle != expectedHandle)
        {
            return;
        }
        m_LiveEntries.erase(found);
        const auto authored = std::find(
            m_ComponentAuthoredOrder.begin(),
            m_ComponentAuthoredOrder.end(),
            id);
        if (authored != m_ComponentAuthoredOrder.end())
        {
            m_ComponentAuthoredOrder.erase(authored);
        }
    }

    bool SceneObjectRegistry::Reserve(SceneObjectId id) noexcept
    {
        if (!id.IsValid() || m_Reservations.contains(id))
        {
            return false;
        }
        const auto live = m_LiveEntries.find(id);
        if (live == m_LiveEntries.end())
        {
            return false;
        }
        try
        {
            return m_Reservations.emplace(
                id,
                Reservation{ .m_Kind = live->second.m_Kind }).second;
        }
        catch (...)
        {
            return false;
        }
    }

    bool SceneObjectRegistry::ReleaseReservation(SceneObjectId id) noexcept
    {
        const auto reservation = m_Reservations.find(id);
        if (reservation != m_Reservations.end()
            && reservation->second.m_bRestoreInFlight)
        {
            return false;
        }
        return id.IsValid() && m_Reservations.erase(id) == 1;
    }

    bool SceneObjectRegistry::BeginRestore(
        SceneObjectId id,
        SceneObjectKind kind) noexcept
    {
        const auto found = m_Reservations.find(id);
        if (found == m_Reservations.end()
            || found->second.m_Kind != kind
            || found->second.m_bRestoreInFlight
            || m_LiveEntries.contains(id))
        {
            return false;
        }
        found->second.m_bRestoreInFlight = true;
        return true;
    }

    void SceneObjectRegistry::CancelRestore(
        SceneObjectId id,
        SceneObjectKind kind) noexcept
    {
        const auto found = m_Reservations.find(id);
        if (found != m_Reservations.end()
            && found->second.m_Kind == kind)
        {
            found->second.m_bRestoreInFlight = false;
        }
    }

    bool SceneObjectRegistry::ConsumeReservation(
        SceneObjectId id,
        SceneObjectKind kind) noexcept
    {
        const auto found = m_Reservations.find(id);
        if (found == m_Reservations.end()
            || found->second.m_Kind != kind
            || !found->second.m_bRestoreInFlight)
        {
            return false;
        }
        const auto live = m_LiveEntries.find(id);
        if (live == m_LiveEntries.end()
            || live->second.m_Kind != kind)
        {
            return false;
        }
        m_Reservations.erase(found);
        return true;
    }

    void SceneObjectRegistry::ClearLiveEntries() noexcept
    {
        m_LiveEntries.clear();
        m_ActorAuthoredOrder.clear();
        m_ComponentAuthoredOrder.clear();
    }

    void SceneObjectRegistry::RemapActorHandle(
        ActorHandle oldHandle,
        ActorHandle newHandle) noexcept
    {
        for (auto& [id, entry] : m_LiveEntries)
        {
            (void)id;
            if (entry.m_ActorHandle == oldHandle)
            {
                entry.m_ActorHandle = newHandle;
            }
        }
    }

    void SceneObjectRegistry::RemapActorHandles(const WorldActorHandleRemapCollection& sortedRemaps) noexcept
    {
        // PreparedWorldReplacement supplies one remap per occupied slot in index order.
        // Each registry row belongs to exactly one actor, including component rows.
        for (auto& [id, entry] : m_LiveEntries)
        {
            const auto owner = entry.m_ActorHandle;
            const auto index = owner.m_Index;
            if (index < sortedRemaps.size() && sortedRemaps[index].m_StagingHandle == owner)
            {
                entry.m_ActorHandle = sortedRemaps[index].m_PublishedHandle;
                continue;
            }
            const auto match = std::lower_bound(sortedRemaps.begin(), sortedRemaps.end(), index,
                [](const WorldActorHandleRemap& remap, std::uint32_t slot) {
                    return remap.m_StagingHandle.m_Index < slot;
                });
            if (match != sortedRemaps.end() && match->m_StagingHandle == owner)
                entry.m_ActorHandle = match->m_PublishedHandle;
        }
    }

    void SceneObjectRegistry::SwapContents(SceneObjectRegistry& other) noexcept
    {
        using std::swap;
        swap(m_LiveEntries, other.m_LiveEntries);
        swap(m_Reservations, other.m_Reservations);
        swap(m_ActorAuthoredOrder, other.m_ActorAuthoredOrder);
        swap(m_ComponentAuthoredOrder, other.m_ComponentAuthoredOrder);
    }
}
