#pragma once

#include "Templates/UniquePtr.h"
#include "TypeInfo.h"

#include <cstdint>
#include <map>
#include <string>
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
        TypeRegistry& operator=(TypeRegistry&&) noexcept = default;

        [[nodiscard]] RegistrationResult RegisterType(TypeInfo type);
        [[nodiscard]] RegistrationResult Freeze();
        [[nodiscard]] bool IsFrozen() const noexcept;
        [[nodiscard]] const TypeInfo* FindType(const std::string& name) const noexcept;
        [[nodiscard]] const TypeInfo* FindType(TypeId id) const noexcept;
        [[nodiscard]] const std::vector<const TypeInfo*>& GetTypes() const noexcept;
        void Clear();

    private:
        std::vector<Ant::UniquePtr<TypeInfo>> m_Types;
        std::vector<const TypeInfo*> m_TypeView;
        std::map<std::string, const TypeInfo*> m_ByName;
        std::map<std::uintptr_t, const TypeInfo*> m_ByRuntimeId;
        bool m_bFrozen = false;
    };
}
