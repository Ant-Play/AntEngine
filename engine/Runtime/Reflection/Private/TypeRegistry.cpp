#include "TypeRegistry.h"

#include <utility>

namespace Ant::Reflection
{
    RegistrationResult TypeRegistry::RegisterType(TypeInfo type)
    {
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

        m_Types.emplace_back(std::move(type));
        return RegistrationResult::Success();
    }

    const TypeInfo* TypeRegistry::FindType(const std::string& name) const noexcept
    {
        for (const TypeInfo& type : m_Types)
        {
            if (type.GetName() == name)
            {
                return &type;
            }
        }

        return nullptr;
    }

    const TypeInfo* TypeRegistry::FindType(TypeId id) const noexcept
    {
        for (const TypeInfo& type : m_Types)
        {
            if (type.GetId() == id)
            {
                return &type;
            }
        }

        return nullptr;
    }

    const std::vector<TypeInfo>& TypeRegistry::GetTypes() const noexcept
    {
        return m_Types;
    }

    void TypeRegistry::Clear()
    {
        m_Types.clear();
    }
}
