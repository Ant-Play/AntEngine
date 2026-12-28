#pragma once

#include "PreparedPropertyWrite.h"
#include "AssetReference.h"
#include "Math/Color.h"
#include "Math/Transform.h"

namespace Ant::Scene
{
    class Actor;
    class ActorComponent;

    class PreparedAuthoredPropertyAccess final
    {
    public:
        static bool CaptureActorAuthorization(
            const void* target,
            const Ant::Reflection::FrozenPropertyIdentity& property,
            const Ant::Reflection::PropertyValue& currentValue,
            std::uint64_t& authorizationIdentity,
            std::uint64_t& candidateAssociation);

        static bool CaptureComponentAuthorization(
            const void* target,
            const Ant::Reflection::FrozenPropertyIdentity& property,
            const Ant::Reflection::PropertyValue& currentValue,
            std::uint64_t& authorizationIdentity,
            std::uint64_t& candidateAssociation);

        static bool ApplyActorDebugLabel(
            void* target,
            std::string&& value,
            const Ant::Reflection::FrozenPropertyIdentity& property,
            std::uint64_t authorizationIdentity,
            std::uint64_t candidateAssociation) noexcept;

        static bool ApplyComponentActive(
            void* target,
            bool&& value,
            const Ant::Reflection::FrozenPropertyIdentity& property,
            std::uint64_t authorizationIdentity,
            std::uint64_t candidateAssociation) noexcept;
        static bool ApplySceneRelativeTransform(
            void* target,
            Ant::Math::Transform&& value,
            const Ant::Reflection::FrozenPropertyIdentity& property,
            std::uint64_t authorizationIdentity,
            std::uint64_t candidateAssociation) noexcept;
        static bool ApplyStaticMeshReference(
            void* target,
            Ant::Asset::AssetReference&& value,
            const Ant::Reflection::FrozenPropertyIdentity& property,
            std::uint64_t authorizationIdentity,
            std::uint64_t candidateAssociation) noexcept;
        static bool ApplyMaterialReference(
            void* target,
            Ant::Asset::AssetReference&& value,
            const Ant::Reflection::FrozenPropertyIdentity& property,
            std::uint64_t authorizationIdentity,
            std::uint64_t candidateAssociation) noexcept;
        static bool ApplyHeightfieldReference(
            void* target,
            Ant::Asset::AssetReference&& value,
            const Ant::Reflection::FrozenPropertyIdentity& property,
            std::uint64_t authorizationIdentity,
            std::uint64_t candidateAssociation) noexcept;
        static bool ApplyMaterialBaseColor(
            void* target,
            Ant::Math::LinearColor&& value,
            const Ant::Reflection::FrozenPropertyIdentity& property,
            std::uint64_t authorizationIdentity,
            std::uint64_t candidateAssociation) noexcept;
        static bool ApplyCameraFieldOfView(
            void* target,
            double&& value,
            const Ant::Reflection::FrozenPropertyIdentity& property,
            std::uint64_t authorizationIdentity,
            std::uint64_t candidateAssociation) noexcept;
        static bool ApplyCameraAspectRatio(
            void* target,
            double&& value,
            const Ant::Reflection::FrozenPropertyIdentity& property,
            std::uint64_t authorizationIdentity,
            std::uint64_t candidateAssociation) noexcept;
        static bool ApplyCameraNearClipPlane(
            void* target,
            double&& value,
            const Ant::Reflection::FrozenPropertyIdentity& property,
            std::uint64_t authorizationIdentity,
            std::uint64_t candidateAssociation) noexcept;
        static bool ApplyCameraFarClipPlane(
            void* target,
            double&& value,
            const Ant::Reflection::FrozenPropertyIdentity& property,
            std::uint64_t authorizationIdentity,
            std::uint64_t candidateAssociation) noexcept;
        static bool ApplyDirectionalLightEnabled(
            void* target,
            bool&& value,
            const Ant::Reflection::FrozenPropertyIdentity& property,
            std::uint64_t authorizationIdentity,
            std::uint64_t candidateAssociation) noexcept;
        static bool ApplyDirectionalLightColor(
            void* target,
            Ant::Math::LinearColor&& value,
            const Ant::Reflection::FrozenPropertyIdentity& property,
            std::uint64_t authorizationIdentity,
            std::uint64_t candidateAssociation) noexcept;
        static bool ApplyDirectionalLightIntensity(
            void* target,
            float&& value,
            const Ant::Reflection::FrozenPropertyIdentity& property,
            std::uint64_t authorizationIdentity,
            std::uint64_t candidateAssociation) noexcept;

        [[nodiscard]] static bool IsClaimedActor(
            const Actor& target) noexcept;
        [[nodiscard]] static Actor* ClaimActorAuthorization(
            void* target,
            const Ant::Reflection::FrozenPropertyIdentity& property,
            std::uint64_t authorizationIdentity,
            std::uint64_t candidateAssociation) noexcept;
        [[nodiscard]] static bool IsClaimedComponent(
            const ActorComponent& target) noexcept;
        [[nodiscard]] static ActorComponent* ClaimComponentAuthorization(
            void* target,
            const Ant::Reflection::FrozenPropertyIdentity& property,
            std::uint64_t authorizationIdentity,
            std::uint64_t candidateAssociation) noexcept;
    };
}
