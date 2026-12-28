#pragma once

#include "Identifiers/SceneObjectId.h"
#include "Math/Quaternion.h"
#include "Math/Vector.h"
#include "Templates/UniquePtr.h"

#include <array>
#include <optional>
#include <span>

namespace Ant::Physics
{
    using BodyId = Ant::Scene::SceneObjectId;
    enum class Motion { Static, Kinematic, Dynamic };

    // World-space SI units. The collision center may differ from the authored actor pivot.
    struct Pose
    {
        Ant::Math::Vector3 m_Position{};
        Ant::Math::Quaternion m_Rotation = Ant::Math::Quaternion::Identity();
    };

    struct BodyState
    {
        Pose m_Pose;
        Ant::Math::Vector3 m_LinearVelocity{};
        Ant::Math::Vector3 m_AngularVelocity{};
        bool m_bSleeping = false;
    };

    struct Hinge
    {
        Ant::Math::Vector3 m_Pivot{};
        Ant::Math::Vector3 m_Axis = Ant::Math::Vector3::UnitZ();
        double m_LimitDegrees = 90;
        double m_FrictionTorque = 0;
    };

    struct BoxBody
    {
        BodyId m_Id;
        Motion m_Motion = Motion::Static;
        Pose m_Pose;
        Ant::Math::Vector3 m_HalfExtents{0.5, 0.5, 0.5};
        double m_MassKg = 1;
        double m_Friction = 0.6;
        double m_Restitution = 0;
        std::optional<Hinge> m_Hinge;
    };

    // One owner per gameplay world. All mutations run between fixed steps on the simulation thread.
    class PhysicsWorld final
    {
      public:
        static constexpr double FixedSeconds = 1.0 / 60.0;
        PhysicsWorld();
        ~PhysicsWorld();
        PhysicsWorld(const PhysicsWorld&) = delete;
        PhysicsWorld& operator=(const PhysicsWorld&) = delete;

        void AddBox(const BoxBody& box);
        using Triangle = std::array<Ant::Math::Vector3, 3>;
        void AddSurface(BodyId id, std::span<const Triangle> triangles);
        bool Remove(BodyId id);
        [[nodiscard]] std::size_t Count() const noexcept;
        [[nodiscard]] BodyState Read(BodyId id) const;
        void Restore(BodyId id, const BodyState& state);
        void Drive(BodyId id, const Pose& target);
        void Impulse(BodyId id, Ant::Math::Vector3 impulse, Ant::Math::Vector3 worldPoint);
        void Step();

      private:
        struct Impl;
        Ant::UniquePtr<Impl> m_Impl;
    };
}
