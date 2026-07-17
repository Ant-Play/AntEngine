#include "TypeRegistry.h"

#include <algorithm>
#include <functional>
#include <utility>

namespace Ant::Reflection
{
    RegistrationResult TypeRegistry::RegisterType(TypeInfo type)
    {
        if (m_bFrozen)
        {
            return RegistrationResult::Failure(
                "type registry is frozen; cannot register type '" + type.GetName() + "'");
        }

        if (!type.GetId().IsValid())
        {
            return RegistrationResult::Failure("type '" + type.GetName() + "' has an invalid TypeId");
        }

        if (FindType(type.GetName()) != nullptr)
        {
            return RegistrationResult::Failure("type name already registered: " + type.GetName());
        }

        if (FindType(type.GetId()) != nullptr)
        {
            return RegistrationResult::Failure("type id already registered: " + type.GetName());
        }

        if (type.GetBaseType().has_value() && *type.GetBaseType() == type.GetId())
        {
            return RegistrationResult::Failure(
                "type '" + type.GetName() + "' cannot inherit from itself");
        }

        Ant::UniquePtr<TypeInfo> ownedType = Ant::MakeUnique<TypeInfo>(std::move(type));
        const TypeInfo* const registeredType = ownedType.Get();
        m_Types.emplace_back(std::move(ownedType));

        bool bNameInserted = false;
        bool bRuntimeIdInserted = false;
        try
        {
            bNameInserted = m_ByName.emplace(registeredType->GetName(), registeredType).second;
            bRuntimeIdInserted = m_ByRuntimeId.emplace(
                registeredType->GetId().GetValue(),
                registeredType).second;
            m_TypeView.push_back(registeredType);
        }
        catch (...)
        {
            if (bRuntimeIdInserted)
            {
                m_ByRuntimeId.erase(registeredType->GetId().GetValue());
            }
            if (bNameInserted)
            {
                m_ByName.erase(registeredType->GetName());
            }
            m_Types.pop_back();
            throw;
        }

        return RegistrationResult::Success();
    }

    RegistrationResult TypeRegistry::Freeze()
    {
        if (m_bFrozen)
        {
            return RegistrationResult::Success();
        }

        for (const TypeInfo* type : m_TypeView)
        {
            if (!type->GetBaseType().has_value())
            {
                continue;
            }

            if (FindType(*type->GetBaseType()) == nullptr)
            {
                const std::string baseName = type->GetBaseTypeName().empty()
                    ? std::to_string(type->GetBaseType()->GetValue())
                    : type->GetBaseTypeName();
                return RegistrationResult::Failure(
                    "type '" + type->GetName() + "' references unregistered base type '" +
                    baseName + "'");
            }
        }

        enum class VisitColor : std::uint8_t
        {
            White,
            Gray,
            Black,
        };

        std::map<const TypeInfo*, VisitColor> colors;
        for (const TypeInfo* type : m_TypeView)
        {
            colors.emplace(type, VisitColor::White);
        }

        std::vector<const TypeInfo*> path;
        std::string cycleMessage;
        const std::function<bool(const TypeInfo*)> visit =
            [&](const TypeInfo* type)
            {
                VisitColor& color = colors[type];
                if (color == VisitColor::Black)
                {
                    return true;
                }
                if (color == VisitColor::Gray)
                {
                    const auto cycleStart = std::find(path.begin(), path.end(), type);
                    cycleMessage = "inheritance cycle detected: ";
                    for (auto current = cycleStart; current != path.end(); ++current)
                    {
                        if (current != cycleStart)
                        {
                            cycleMessage += " -> ";
                        }
                        cycleMessage += (*current)->GetName();
                    }
                    cycleMessage += " -> " + type->GetName();
                    return false;
                }

                color = VisitColor::Gray;
                path.push_back(type);
                if (type->GetBaseType().has_value())
                {
                    const TypeInfo* baseType = FindType(*type->GetBaseType());
                    if (baseType != nullptr && !visit(baseType))
                    {
                        return false;
                    }
                }
                path.pop_back();
                color = VisitColor::Black;
                return true;
            };

        for (const TypeInfo* type : m_TypeView)
        {
            if (!visit(type))
            {
                return RegistrationResult::Failure(std::move(cycleMessage));
            }
        }

        m_bFrozen = true;
        return RegistrationResult::Success();
    }

    bool TypeRegistry::IsFrozen() const noexcept
    {
        return m_bFrozen;
    }

    const TypeInfo* TypeRegistry::FindType(const std::string& name) const noexcept
    {
        const auto found = m_ByName.find(name);
        return found != m_ByName.end() ? found->second : nullptr;
    }

    const TypeInfo* TypeRegistry::FindType(TypeId id) const noexcept
    {
        const auto found = m_ByRuntimeId.find(id.GetValue());
        return found != m_ByRuntimeId.end() ? found->second : nullptr;
    }

    const std::vector<const TypeInfo*>& TypeRegistry::GetTypes() const noexcept
    {
        return m_TypeView;
    }

    void TypeRegistry::Clear()
    {
        if (m_bFrozen)
        {
            return;
        }

        m_ByRuntimeId.clear();
        m_ByName.clear();
        m_TypeView.clear();
        m_Types.clear();
    }
}
