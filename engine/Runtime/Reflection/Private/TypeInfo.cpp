#include "TypeInfo.h"

#include "TypeRegistry.h"

#include <unordered_set>
#include <utility>

namespace Ant::Reflection
{
    PropertyInfo::PropertyInfo(
        std::string name,
        PropertyValueType valueType,
        PropertyFlags flags,
        Getter getter,
        Setter setter,
        PropertyEditorMetadata metadata)
        : m_Name(std::move(name))
        , m_ValueType(valueType)
        , m_Flags(flags)
        , m_Getter(std::move(getter))
        , m_Setter(std::move(setter))
        , m_Metadata(std::move(metadata))
    {
    }

    const std::string& PropertyInfo::GetName() const noexcept
    {
        return m_Name;
    }

    PropertyValueType PropertyInfo::GetValueType() const noexcept
    {
        return m_ValueType;
    }

    PropertyFlags PropertyInfo::GetFlags() const noexcept
    {
        return m_Flags;
    }

    const PropertyEditorMetadata& PropertyInfo::GetMetadata() const noexcept
    {
        return m_Metadata;
    }

    bool PropertyInfo::HasFlag(PropertyFlags flag) const noexcept
    {
        return HasAnyFlag(m_Flags, flag);
    }

    PropertyAccessResult PropertyInfo::GetValue(const void* object) const
    {
        if (m_Getter == nullptr)
        {
            return PropertyAccessResult::Failure("property '" + m_Name + "' has no getter");
        }

        return m_Getter(object);
    }

    PropertyAccessResult PropertyInfo::SetValue(void* object, const PropertyValue& value) const
    {
        if (HasFlag(PropertyFlags::ReadOnly) || m_Setter == nullptr)
        {
            return PropertyAccessResult::Failure("property '" + m_Name + "' is read-only");
        }

        if (value.GetType() != m_ValueType)
        {
            return PropertyAccessResult::Failure("property '" + m_Name + "' value type mismatch");
        }

        return m_Setter(object, value);
    }

    TypeInfo::TypeInfo(
        TypeId id,
        std::string name,
        std::string category,
        std::size_t size)
        : m_Id(id)
        , m_Name(std::move(name))
        , m_Category(std::move(category))
        , m_Size(size)
    {
    }

    TypeId TypeInfo::GetId() const noexcept
    {
        return m_Id;
    }

    const std::string& TypeInfo::GetName() const noexcept
    {
        return m_Name;
    }

    const std::string& TypeInfo::GetCategory() const noexcept
    {
        return m_Category;
    }

    std::size_t TypeInfo::GetSize() const noexcept
    {
        return m_Size;
    }

    void TypeInfo::SetBaseType(TypeId baseType, std::string baseTypeName)
    {
        m_BaseType = baseType;
        m_BaseTypeName = std::move(baseTypeName);
    }

    std::optional<TypeId> TypeInfo::GetBaseType() const noexcept
    {
        return m_BaseType;
    }

    const std::string& TypeInfo::GetBaseTypeName() const noexcept
    {
        return m_BaseTypeName;
    }

    void TypeInfo::SetConstructible(bool bConstructible) noexcept
    {
        m_bConstructible = bConstructible;
    }

    bool TypeInfo::IsConstructible() const noexcept
    {
        return m_bConstructible;
    }

    void TypeInfo::AddProperty(PropertyInfo property)
    {
        m_Properties.emplace_back(std::move(property));
    }

    void TypeInfo::AddFunction(FunctionInfo function)
    {
        m_Functions.emplace_back(std::move(function));
    }

    const std::vector<PropertyInfo>& TypeInfo::GetProperties() const noexcept
    {
        return m_Properties;
    }

    const std::vector<FunctionInfo>& TypeInfo::GetFunctions() const noexcept
    {
        return m_Functions;
    }

    const PropertyInfo* TypeInfo::FindProperty(const std::string& name) const noexcept
    {
        for (const PropertyInfo& property : m_Properties)
        {
            if (property.GetName() == name)
            {
                return &property;
            }
        }

        return nullptr;
    }

    const FunctionInfo* TypeInfo::FindFunction(const std::string& name) const noexcept
    {
        for (const FunctionInfo& function : m_Functions)
        {
            if (function.GetName() == name)
            {
                return &function;
            }
        }

        return nullptr;
    }

    const PropertyInfo* TypeInfo::FindPropertyRecursive(
        const TypeRegistry& registry,
        const std::string& name) const
    {
        std::unordered_set<const TypeInfo*> visited;
        const TypeInfo* currentType = this;
        while (currentType != nullptr && visited.insert(currentType).second)
        {
            if (const PropertyInfo* property = currentType->FindProperty(name))
            {
                return property;
            }
            currentType = currentType->m_BaseType.has_value()
                ? registry.FindType(*currentType->m_BaseType)
                : nullptr;
        }

        return nullptr;
    }

    const FunctionInfo* TypeInfo::FindFunctionRecursive(
        const TypeRegistry& registry,
        const std::string& name) const
    {
        std::unordered_set<const TypeInfo*> visited;
        const TypeInfo* currentType = this;
        while (currentType != nullptr && visited.insert(currentType).second)
        {
            if (const FunctionInfo* function = currentType->FindFunction(name))
            {
                return function;
            }
            currentType = currentType->m_BaseType.has_value()
                ? registry.FindType(*currentType->m_BaseType)
                : nullptr;
        }

        return nullptr;
    }
}
