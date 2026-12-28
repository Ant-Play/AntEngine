#pragma once

#include "SceneComponent.h"

#include "Misc/Result.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace Ant::Scene
{
    enum class CollisionKind : std::uint8_t
    {
        Block = 1,
        Trigger = 2,
        Interact = 4
    };

    enum class BoxColliderSpace : std::uint8_t
    {
        ComponentLocal = 0,
        LegacyWorldAxes = 1
    };

    struct BoxColliderSettings final
    {
        Ant::Math::Vector3 m_Center{};
        Ant::Math::Vector3 m_HalfExtents{0.5, 0.5, 0.5};
        CollisionKind m_Kind = CollisionKind::Block;
        BoxColliderSpace m_Space = BoxColliderSpace::ComponentLocal;

        [[nodiscard]] std::string_view Validate() const noexcept;
    };

    class BoxColliderComponent final : public SceneComponent
    {
      public:
        [[nodiscard]] const BoxColliderSettings& GetSettings() const noexcept { return m_Settings; }
        [[nodiscard]] bool SetSettings(const BoxColliderSettings& settings) noexcept;
        [[nodiscard]] std::string GetAuthoringDiagnostic() const override;

      private:
        friend class BoxColliderPropertyAccess;
        [[nodiscard]] bool ApplySettings(const BoxColliderSettings& settings, bool prepared) noexcept;

        BoxColliderSettings m_Settings;
    };

    // A corner is the center plus or minus each independent half-axis vector.
    struct WorldColliderBox final
    {
        Ant::Math::Vector3 m_Center;
        std::array<Ant::Math::Vector3, 3> m_HalfAxes;

        [[nodiscard]] Ant::Math::Vector3 Corner(std::size_t index) const noexcept;
    };

    [[nodiscard]] Ant::Result<WorldColliderBox, std::string_view> ResolveBoxCollider(
        const BoxColliderComponent& component) noexcept;
    [[nodiscard]] Ant::Result<WorldColliderBox, std::string_view> ResolveBoxCollider(
        const BoxColliderSettings& settings, const Ant::Math::Matrix4x4& localToWorld,
        std::optional<Ant::Math::Vector3> legacyActorLocation = std::nullopt) noexcept;
    [[nodiscard]] std::string FormatBoxColliderDiagnostic(
        SceneObjectId actor, SceneObjectId component, std::string_view error);
    [[nodiscard]] std::string_view CollisionKindName(CollisionKind kind) noexcept;
} // namespace Ant::Scene
