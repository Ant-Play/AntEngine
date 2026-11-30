#pragma once

#include "FunctionInfo.h"
#include "PropertyInfo.h"
#include "SchemaFingerprint.h"
#include "TypeId.h"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace Ant::Reflection
{
    class TypeRegistry;

    class TypeInfo final
    {
    public:
        TypeInfo(
            TypeId id,
            std::string name,
            std::string category,
            std::size_t size);

        [[nodiscard]] TypeId GetId() const noexcept;
        [[nodiscard]] const std::string& GetName() const noexcept;
        [[nodiscard]] const std::string& GetCategory() const noexcept;
        [[nodiscard]] std::size_t GetSize() const noexcept;
        [[nodiscard]] SchemaFingerprint GetSchemaFingerprint() const noexcept;

        void SetBaseType(TypeId baseType, std::string baseTypeName);
        [[nodiscard]] std::optional<TypeId> GetBaseType() const noexcept;
        [[nodiscard]] const std::string& GetBaseTypeName() const noexcept;

        void SetConstructible(bool bConstructible) noexcept;
        [[nodiscard]] bool IsConstructible() const noexcept;

        void AddProperty(PropertyInfo property);
        void AddFunction(FunctionInfo function);

        [[nodiscard]] const std::vector<PropertyInfo>& GetProperties() const noexcept;
        [[nodiscard]] const std::vector<FunctionInfo>& GetFunctions() const noexcept;
        [[nodiscard]] const PropertyInfo* FindProperty(const std::string& name) const noexcept;
        [[nodiscard]] const FunctionInfo* FindFunction(const std::string& name) const noexcept;
        [[nodiscard]] const PropertyInfo* FindPropertyRecursive(
            const TypeRegistry& registry,
            const std::string& name) const;
        [[nodiscard]] const FunctionInfo* FindFunctionRecursive(
            const TypeRegistry& registry,
            const std::string& name) const;

    private:
        friend class TypeRegistry;

        TypeId m_Id;
        std::string m_Name;
        std::string m_Category;
        std::size_t m_Size = 0;
        std::optional<TypeId> m_BaseType;
        std::string m_BaseTypeName;
        std::vector<PropertyInfo> m_Properties;
        std::vector<FunctionInfo> m_Functions;
        bool m_bConstructible = false;
        SchemaFingerprint m_SchemaFingerprint;
    };
}
