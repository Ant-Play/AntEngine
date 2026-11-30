#pragma once

#include <cstdint>

namespace Ant::Scene
{
    class World;
    class WorldMutationBatch;
    class WorldMutationBatchTestAccess;

    enum class WorldMutationExternalPublicationOperation : std::uint8_t
    {
        Publish,
        Rollback,
    };

    class WorldMutationExternalPublicationAuthorizationToken final
    {
    public:
        WorldMutationExternalPublicationAuthorizationToken(
            const WorldMutationExternalPublicationAuthorizationToken&) noexcept =
            default;
        WorldMutationExternalPublicationAuthorizationToken& operator=(
            const WorldMutationExternalPublicationAuthorizationToken&) noexcept =
            default;
        WorldMutationExternalPublicationAuthorizationToken(
            WorldMutationExternalPublicationAuthorizationToken&&) noexcept =
            default;
        WorldMutationExternalPublicationAuthorizationToken& operator=(
            WorldMutationExternalPublicationAuthorizationToken&&) noexcept =
            default;
        ~WorldMutationExternalPublicationAuthorizationToken() = default;

    private:
        WorldMutationExternalPublicationAuthorizationToken() noexcept =
            default;

        const World* m_World = nullptr;
        std::uint64_t m_Generation = 0;
        std::uint64_t m_AuthorizationIdentity = 0;

        friend class WorldMutationExternalPublicationAuthorization;
        friend class WorldMutationBatchTestAccess;
    };

    // Runtime/Scene-private bridge for a prepared binding action. The action
    // may capture an opaque token from its exact batch and later validate it,
    // but cannot construct a scope or forge the token's World/generation/
    // process-global authorization identity.
    class WorldMutationExternalPublicationAuthorization final
    {
    public:
        [[nodiscard]] static
            WorldMutationExternalPublicationAuthorizationToken
        Capture(const WorldMutationBatch& batch) noexcept;

        [[nodiscard]] static bool IsAuthorized(
            const World& world,
            const WorldMutationExternalPublicationAuthorizationToken& token,
            WorldMutationExternalPublicationOperation operation) noexcept;
    };

    class WorldMutationExternalPublicationAuthorizationScope final
    {
    public:
        ~WorldMutationExternalPublicationAuthorizationScope() noexcept;

        WorldMutationExternalPublicationAuthorizationScope(
            const WorldMutationExternalPublicationAuthorizationScope&) =
            delete;
        WorldMutationExternalPublicationAuthorizationScope& operator=(
            const WorldMutationExternalPublicationAuthorizationScope&) =
            delete;

    private:
        WorldMutationExternalPublicationAuthorizationScope(
            World& world,
            std::uint64_t generation,
            std::uint64_t authorizationIdentity,
            WorldMutationExternalPublicationOperation operation) noexcept;

        bool m_bEntered = false;

        friend class World;
        friend class WorldMutationBatchTestAccess;
    };
}
