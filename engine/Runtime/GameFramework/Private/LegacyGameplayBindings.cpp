#include "LegacyGameplayBindings.h"

#include "ManagedComponent.h"
#include "SceneDocument.h"

#include <algorithm>
#include <set>
#include <stdexcept>

namespace Ant::Game
{
    void LegacyGameplayBindings::CheckConflicts(const Ant::Serialization::SceneDocument& document,
                                               const Ant::Script::ManagedComponentSchema* schema) const
    {
        if (!UseSidecar(document.m_LegacyGameplayBindingDigest, document.m_SceneId.ToString()))
            return;

        using Id = Ant::Scene::SceneObjectId;
        std::set<std::pair<Id, std::int64_t>> colliders;
        std::set<std::pair<Id, std::string>> managed;
        for (const auto& entry : m_Colliders)
            colliders.emplace(entry.m_Actor, static_cast<std::int64_t>(entry.m_Kind));
        for (const auto& entry : m_Components)
            managed.emplace(entry.m_Actor, entry.m_Type);
        for (const auto& actor : document.m_Actors)
        {
            for (const auto& component : actor.m_Components)
            {
                bool conflict = false;
                std::string field;
                if (component.m_TypeName == "BoxColliderComponent")
                {
                    const auto kind = std::ranges::find(component.m_Properties, "Kind",
                        &Ant::Serialization::ScenePropertyRecord::m_Name);
                    if (kind != component.m_Properties.end())
                    {
                        conflict = colliders.contains({actor.m_Id, kind->m_Value.AsInt64()});
                        field = "Kind=" + std::to_string(kind->m_Value.AsInt64());
                    }
                }
                else if (component.m_TypeName == Ant::Script::ManagedComponentTypeName)
                {
                    const auto type = std::ranges::find(component.m_Properties, "TypeId",
                        &Ant::Serialization::ScenePropertyRecord::m_Name);
                    if (type != component.m_Properties.end())
                    {
                        const auto& id = type->m_Value.AsString();
                        const auto* known = schema ? schema->FindType(id) : nullptr;
                        conflict = managed.contains({actor.m_Id, id}) ||
                            (known && managed.contains({actor.m_Id, known->m_ClrType}));
                        field = "TypeId=" + id;
                    }
                }
                if (conflict)
                    throw std::runtime_error("duplicate binding in scene and Game/gameplay.json: scene " +
                        document.m_SceneId.ToString() + ", actor " + actor.m_Id.ToString() +
                        ", component " + component.m_Id.ToString() + ", " + field);
            }
        }
    }
}
