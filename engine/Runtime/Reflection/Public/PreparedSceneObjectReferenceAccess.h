#pragma once

#include "FrozenPropertyIdentity.h"
#include "Identifiers/SceneObjectId.h"
#include "Templates/UniquePtr.h"

#include <cstdint>

namespace Ant::Reflection
{
    class PropertyInfo;

    class PreparedSceneObjectReferenceAccess final
    {
    public:
        PreparedSceneObjectReferenceAccess(
            PreparedSceneObjectReferenceAccess&&) noexcept;
        PreparedSceneObjectReferenceAccess& operator=(
            PreparedSceneObjectReferenceAccess&&) noexcept;
        PreparedSceneObjectReferenceAccess(
            const PreparedSceneObjectReferenceAccess&) = delete;
        PreparedSceneObjectReferenceAccess& operator=(
            const PreparedSceneObjectReferenceAccess&) = delete;
        ~PreparedSceneObjectReferenceAccess() noexcept;

        [[nodiscard]] bool ValidateExpected() const noexcept;
        void ApplyNull() noexcept;
        void RestoreExpected() noexcept;

    private:
        class State;
        using ValidateFn = bool (*)(
            const void*,
            Ant::Scene::SceneObjectId,
            const FrozenPropertyIdentity&,
            std::uint64_t,
            std::uint64_t) noexcept;
        using ApplyFn = void (*)(
            void*,
            Ant::Scene::SceneObjectId,
            const FrozenPropertyIdentity&,
            std::uint64_t,
            std::uint64_t) noexcept;

        explicit PreparedSceneObjectReferenceAccess(
            Ant::UniquePtr<State> state) noexcept;
        static PreparedSceneObjectReferenceAccess Create(
            void* owner,
            const FrozenPropertyIdentity& property,
            Ant::Scene::SceneObjectId expectedTarget,
            std::uint64_t authorizationIdentity,
            std::uint64_t contextStamp,
            ValidateFn validateExpected,
            ApplyFn applyNull,
            ApplyFn restoreExpected);

        Ant::UniquePtr<State> m_State;
        friend class PropertyInfo;
    };

    template <typename TObject>
    struct PreparedSceneObjectReferenceAccessRegistration final
    {
        using CaptureAuthorizationFn = bool (*)(
            const void*,
            const FrozenPropertyIdentity&,
            Ant::Scene::SceneObjectId,
            std::uint64_t&,
            std::uint64_t&);
        using ValidateFn = bool (*)(
            const void*,
            Ant::Scene::SceneObjectId,
            const FrozenPropertyIdentity&,
            std::uint64_t,
            std::uint64_t) noexcept;
        using ApplyFn = void (*)(
            void*,
            Ant::Scene::SceneObjectId,
            const FrozenPropertyIdentity&,
            std::uint64_t,
            std::uint64_t) noexcept;

        CaptureAuthorizationFn m_CaptureAuthorization = nullptr;
        ValidateFn m_ValidateExpected = nullptr;
        ApplyFn m_ApplyNull = nullptr;
        ApplyFn m_RestoreExpected = nullptr;

        [[nodiscard]] bool HasValidator() const noexcept
        {
            return m_CaptureAuthorization != nullptr
                && m_ValidateExpected != nullptr;
        }

        [[nodiscard]] bool HasCompletePatch() const noexcept
        {
            return (m_ApplyNull == nullptr) == (m_RestoreExpected == nullptr);
        }
    };
}
