#pragma once

#include "PropertyFlags.h"
#include "PropertyValue.h"
#include "SchemaFingerprint.h"
#include "Templates/UniquePtr.h"

#include <string>

namespace Ant::Reflection
{
    class TypeRegistry;

    class FrozenPropertyIdentity final
    {
    public:
        FrozenPropertyIdentity(const FrozenPropertyIdentity& other);
        FrozenPropertyIdentity& operator=(
            const FrozenPropertyIdentity& other);
        FrozenPropertyIdentity(FrozenPropertyIdentity&& other) noexcept;
        FrozenPropertyIdentity& operator=(
            FrozenPropertyIdentity&& other) noexcept;
        ~FrozenPropertyIdentity() noexcept;

        [[nodiscard]] const std::string& GetDeclaringTypeName() const noexcept;
        [[nodiscard]] const std::string& GetCanonicalPropertyPath() const noexcept;
        [[nodiscard]] PropertyValueType GetValueType() const noexcept;
        [[nodiscard]] PropertyTransactionPolicy GetTransactionPolicy() const noexcept;
        [[nodiscard]] SchemaFingerprint GetDeclaringTypeFingerprint() const noexcept;

    private:
        friend class TypeRegistry;

        class State;

        FrozenPropertyIdentity(
            const std::string& declaringTypeName,
            const std::string& canonicalPropertyPath,
            PropertyValueType valueType,
            PropertyTransactionPolicy transactionPolicy,
            SchemaFingerprint declaringTypeFingerprint);

        Ant::UniquePtr<State> m_State;
    };
}
