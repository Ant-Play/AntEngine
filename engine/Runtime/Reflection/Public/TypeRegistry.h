#pragma once

#include "FrozenPropertyIdentity.h"
#include "Templates/UniquePtr.h"
#include "TypeInfo.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Ant::Reflection
{
    struct RegistrationResult
    {
        bool m_bSuccess = false;
        std::string m_Message;

        static RegistrationResult Success()
        {
            return RegistrationResult{ .m_bSuccess = true };
        }

        static RegistrationResult Failure(std::string message)
        {
            return RegistrationResult{
                .m_bSuccess = false,
                .m_Message = std::move(message),
            };
        }
    };

    class TypeRegistry final
    {
    public:
        TypeRegistry() = default;
        TypeRegistry(const TypeRegistry&) = delete;
        TypeRegistry& operator=(const TypeRegistry&) = delete;
        TypeRegistry(TypeRegistry&&) noexcept = default;
        TypeRegistry& operator=(TypeRegistry&&) noexcept = delete;

        [[nodiscard]] RegistrationResult RegisterType(TypeInfo type);
        [[nodiscard]] RegistrationResult Freeze();
        [[nodiscard]] bool IsFrozen() const noexcept;
        [[nodiscard]] SchemaFingerprint GetSchemaFingerprint() const noexcept;
        [[nodiscard]] std::optional<FrozenPropertyIdentity>
        ResolveFrozenPropertyIdentity(
            std::string_view declaringTypeName,
            std::string_view canonicalPropertyPath) const;
        [[nodiscard]] const TypeInfo* FindType(const std::string& name) const noexcept;
        [[nodiscard]] const TypeInfo* FindType(std::string_view name) const noexcept;
        [[nodiscard]] const TypeInfo* FindType(const char* name) const noexcept
        {
            return FindType(std::string_view(name != nullptr ? name : ""));
        }
        [[nodiscard]] const TypeInfo* FindType(TypeId id) const noexcept;
        [[nodiscard]] const std::vector<const TypeInfo*>& GetTypes() const noexcept;
        void Clear();

    private:
        std::vector<Ant::UniquePtr<TypeInfo>> m_Types;
        std::vector<const TypeInfo*> m_TypeView;
        std::map<std::string, const TypeInfo*> m_ByName;
        std::map<std::uintptr_t, const TypeInfo*> m_ByRuntimeId;
        bool m_bFrozen = false;
        SchemaFingerprint m_SchemaFingerprint;
    };
}
