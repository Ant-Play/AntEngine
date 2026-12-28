#pragma once

#include "ActorComponent.h"
#include "FrozenPropertyIdentity.h"
#include "Identifiers/SceneObjectId.h"

#include <cstdint>

namespace Ant::Scene
{
    class PreparedSceneObjectReferenceAccessBridge final
    {
    public:
        [[nodiscard]] static bool CaptureAuthorization(
            const void* owner,
            const Ant::Reflection::FrozenPropertyIdentity& property,
            SceneObjectId expectedTarget,
            std::uint64_t& authorizationIdentity,
            std::uint64_t& contextStamp);

        [[nodiscard]] static void* ClaimOwnerAuthorization(
            const void* owner,
            const Ant::Reflection::FrozenPropertyIdentity& property,
            SceneObjectId expectedTarget,
            std::uint64_t authorizationIdentity,
            std::uint64_t contextStamp,
            PreparedSceneObjectReferenceOperation operation) noexcept;

        [[nodiscard]] static bool ClaimContextAuthorization(
            const void* context,
            SceneObjectId ownerId,
            SceneObjectId expectedTarget,
            PreparedSceneObjectReferenceOperation operation) noexcept;

        [[nodiscard]] static bool ClaimCurrentContextAuthorization(
            const void* context,
            PreparedSceneObjectReferenceOperation operation) noexcept;
    };
}
