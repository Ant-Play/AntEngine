#pragma once

#include "TypeInfo.h"

#include <string>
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
        [[nodiscard]] RegistrationResult RegisterType(TypeInfo type);
        [[nodiscard]] const TypeInfo* FindType(const std::string& name) const noexcept;
        [[nodiscard]] const TypeInfo* FindType(TypeId id) const noexcept;
        [[nodiscard]] const std::vector<TypeInfo>& GetTypes() const noexcept;
        void Clear();

    private:
        std::vector<TypeInfo> m_Types;
    };
}
