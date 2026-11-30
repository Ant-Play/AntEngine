#pragma once

#include "FrozenPropertyIdentity.h"
#include "Templates/UniquePtr.h"
#include <cstdint>

namespace Ant::Reflection
{
    class PropertyValue;
    class PropertyInfo;

    class PreparedPropertyWrite final
    {
    public:
        PreparedPropertyWrite(PreparedPropertyWrite&& other) noexcept;
        PreparedPropertyWrite& operator=(PreparedPropertyWrite&& other) noexcept;
        PreparedPropertyWrite(const PreparedPropertyWrite&) = delete;
        PreparedPropertyWrite& operator=(const PreparedPropertyWrite&) = delete;
        ~PreparedPropertyWrite() noexcept;

        [[nodiscard]] bool IsNoOp() const noexcept;
        [[nodiscard]] bool Apply() && noexcept;

    private:
        class State;

        using ApplyFn = bool (*)(
            void* target,
            void* preparedValue,
            const FrozenPropertyIdentity& property,
            std::uint64_t authorizationIdentity,
            std::uint64_t candidateAssociation) noexcept;
        using DestroyFn = void (*)(void* preparedValue) noexcept;

        PreparedPropertyWrite() noexcept = default;
        explicit PreparedPropertyWrite(Ant::UniquePtr<State> state) noexcept;
        static PreparedPropertyWrite NoOp() noexcept;
        static PreparedPropertyWrite Create(
            void* target,
            const FrozenPropertyIdentity& property,
            std::uint64_t authorizationIdentity,
            std::uint64_t candidateAssociation,
            void* preparedValue,
            ApplyFn apply,
            DestroyFn destroy);

        Ant::UniquePtr<State> m_State;
        bool m_bNoOp = false;

        friend class PropertyInfo;
    };

    template <typename TObject, typename TValue>
    struct PreparedPropertyWriteAccess final
    {
        using CaptureAuthorizationFn = bool (*)(
            const void* target,
            const FrozenPropertyIdentity& property,
            const PropertyValue& currentValue,
            std::uint64_t& authorizationIdentity,
            std::uint64_t& candidateAssociation);
        using ApplyFn = bool (*)(
            void* target,
            TValue&& value,
            const FrozenPropertyIdentity& property,
            std::uint64_t authorizationIdentity,
            std::uint64_t candidateAssociation) noexcept;

        CaptureAuthorizationFn m_CaptureAuthorization = nullptr;
        ApplyFn m_Apply = nullptr;

        [[nodiscard]] bool IsValid() const noexcept
        {
            return m_CaptureAuthorization != nullptr && m_Apply != nullptr;
        }
    };
}
