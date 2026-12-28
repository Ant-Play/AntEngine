#include "PhysicsWorld.h"

#include <Jolt/Jolt.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Constraints/HingeConstraint.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>
#include <stdexcept>

namespace Ant::Physics
{
    namespace
    {
        using Ant::Math::Vector3;
        using Ant::Math::Quaternion;
        constexpr JPH::ObjectLayer Fixed = 0, Moving = 1;
        constexpr auto TimeStep = static_cast<float>(PhysicsWorld::FixedSeconds);

        struct Registration
        {
            Registration()
            {
                JPH::RegisterDefaultAllocator();
                JPH::Factory::sInstance = new JPH::Factory();
                JPH::RegisterTypes();
            }

            ~Registration()
            {
                JPH::UnregisterTypes();
                delete JPH::Factory::sInstance;
                JPH::Factory::sInstance = nullptr;
            }
        };

        struct Layers final : JPH::BroadPhaseLayerInterface, JPH::ObjectLayerPairFilter,
                              JPH::ObjectVsBroadPhaseLayerFilter
        {
            JPH::uint GetNumBroadPhaseLayers() const override { return 2; }
            JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer layer) const override
            {
                return JPH::BroadPhaseLayer(static_cast<JPH::uint8>(layer));
            }
            bool ShouldCollide(JPH::ObjectLayer a, JPH::ObjectLayer b) const override
            {
                return a == Moving || b == Moving;
            }
            bool ShouldCollide(JPH::ObjectLayer a, JPH::BroadPhaseLayer b) const override
            {
                return a == Moving || b == GetBroadPhaseLayer(Moving);
            }
        };

        JPH::RVec3 Position(Vector3 v)
        {
            if (!(v.LengthSquared() <= 1e18))
                throw std::invalid_argument("invalid physics position");
            return {v.X(), v.Y(), v.Z()};
        }

        JPH::Vec3 Vector(Vector3 v)
        {
            if (!(v.LengthSquared() <= 1e12))
                throw std::invalid_argument("invalid physics vector");
            return {static_cast<float>(v.X()), static_cast<float>(v.Y()), static_cast<float>(v.Z())};
        }

        JPH::Quat Rotation(Quaternion q)
        {
            if (!q.IsNormalized(1e-4))
                throw std::invalid_argument("invalid physics rotation");
            return JPH::Quat(static_cast<float>(q.X()), static_cast<float>(q.Y()), static_cast<float>(q.Z()),
                             static_cast<float>(q.W())).Normalized();
        }

        template <class V>
        Vector3 Convert(const V& v) { return {v.GetX(), v.GetY(), v.GetZ()}; }
    }

    struct PhysicsWorld::Impl
    {
        struct Body
        {
            JPH::BodyID m_Id;
            Motion m_Motion;
            JPH::Ref<JPH::Constraint> m_Constraint;
        };

        Layers m_Layers;
        JPH::TempAllocatorImplWithMallocFallback m_Scratch{4 * 1024 * 1024};
        JPH::JobSystemSingleThreaded m_Jobs{JPH::cMaxPhysicsJobs};
        JPH::PhysicsSystem m_System;
        std::map<BodyId, Body> m_Bodies;

        Impl()
        {
            m_System.Init(8192, 0, 16384, 8192, m_Layers, m_Layers, m_Layers);
            m_System.SetGravity({0, 0, -9.81f});
        }

        JPH::BodyID Require(BodyId id, Motion motion) const
        {
            const auto& body = m_Bodies.at(id);
            if (body.m_Motion != motion)
                throw std::invalid_argument("wrong physics motion for " + id.ToString());
            return body.m_Id;
        }
    };

    PhysicsWorld::PhysicsWorld()
    {
        static Registration registration;
        m_Impl = Ant::MakeUnique<Impl>();
    }

    PhysicsWorld::~PhysicsWorld()
    {
        while (!m_Impl->m_Bodies.empty())
            Remove(m_Impl->m_Bodies.begin()->first);
    }

    void PhysicsWorld::AddBox(const BoxBody& box)
    {
        const auto half = box.m_HalfExtents;
        const auto minimum = std::min({half.X(), half.Y(), half.Z()});
        if (!box.m_Id.IsValid() || m_Impl->m_Bodies.contains(box.m_Id) || !(minimum >= 0.001) ||
            !(box.m_MassKg >= 0.001 && box.m_MassKg <= 1e6) ||
            !(box.m_Friction >= 0 && box.m_Friction <= 4 && box.m_Restitution >= 0 && box.m_Restitution <= 1))
            throw std::invalid_argument("invalid or duplicate physics box " + box.m_Id.ToString());

        JPH::HingeConstraintSettings hinge;
        if (box.m_Hinge)
        {
            const auto& h = *box.m_Hinge;
            if (box.m_Motion != Motion::Dynamic || !(h.m_Axis.LengthSquared() > 1e-10) ||
                !(h.m_LimitDegrees > 0 && h.m_LimitDegrees <= 180 &&
                  h.m_FrictionTorque >= 0 && h.m_FrictionTorque <= 1e6))
                throw std::invalid_argument("invalid world hinge " + box.m_Id.ToString());
            hinge.mPoint1 = hinge.mPoint2 = Position(h.m_Pivot);
            hinge.mHingeAxis1 = hinge.mHingeAxis2 = Vector(h.m_Axis).Normalized();
            hinge.mNormalAxis1 = hinge.mNormalAxis2 = hinge.mHingeAxis1.GetNormalizedPerpendicular();
            hinge.mLimitsMax = static_cast<float>(h.m_LimitDegrees * std::numbers::pi / 180.0);
            hinge.mLimitsMin = -hinge.mLimitsMax;
            hinge.mMaxFrictionTorque = static_cast<float>(h.m_FrictionTorque);
            // Correct the pivot after a fast stop at the angular limit without increasing
            // the iteration count on unrelated islands (loose cargo, platforms).
            hinge.mNumPositionStepsOverride = 10;
        }
        const bool fixed = box.m_Motion == Motion::Static;
        const auto motion = fixed ? JPH::EMotionType::Static : box.m_Motion == Motion::Kinematic
            ? JPH::EMotionType::Kinematic : JPH::EMotionType::Dynamic;
        const auto radius = static_cast<float>(std::min(minimum * 0.2, 0.02));
        const auto dimensions = Vector(half);
        JPH::RefConst<JPH::Shape> shape = new JPH::BoxShape(dimensions, radius);
        JPH::BodyCreationSettings settings(shape, Position(box.m_Pose.m_Position),
                                            Rotation(box.m_Pose.m_Rotation), motion, fixed ? Fixed : Moving);
        settings.mFriction = static_cast<float>(box.m_Friction);
        settings.mRestitution = static_cast<float>(box.m_Restitution);
        if (box.m_Motion == Motion::Dynamic)
        {
            settings.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
            settings.mMassPropertiesOverride.mMass = static_cast<float>(box.m_MassKg);
            settings.mMotionQuality = JPH::EMotionQuality::LinearCast;
        }
        auto& bodies = m_Impl->m_System.GetBodyInterface();
        auto& entry = m_Impl->m_Bodies.try_emplace(box.m_Id).first->second;
        entry.m_Motion = box.m_Motion;
        entry.m_Id = bodies.CreateAndAddBody(settings, fixed ? JPH::EActivation::DontActivate :
                                                               JPH::EActivation::Activate);
        if (entry.m_Id.IsInvalid())
        {
            m_Impl->m_Bodies.erase(box.m_Id);
            throw std::runtime_error("rigid body capacity exceeded");
        }
        if (box.m_Hinge)
        {
            entry.m_Constraint = bodies.CreateConstraint(&hinge, JPH::BodyID(), entry.m_Id);
            m_Impl->m_System.AddConstraint(entry.m_Constraint);
        }
    }

    void PhysicsWorld::AddSurface(BodyId id, std::span<const Triangle> triangles)
    {
        if (!id.IsValid() || m_Impl->m_Bodies.contains(id) || triangles.empty())
            throw std::invalid_argument("invalid static surface " + id.ToString());
        // Keep local vertices close to zero even for distant, translated heightfield tiles.
        const auto origin = triangles.front()[0];
        JPH::TriangleList mesh;
        mesh.reserve(triangles.size());
        for (const auto& triangle : triangles)
            mesh.emplace_back(Vector(triangle[0] - origin), Vector(triangle[1] - origin), Vector(triangle[2] - origin));
        JPH::MeshShapeSettings source(mesh);
        const auto result = source.Create();
        if (!result.IsValid())
            throw std::runtime_error("cannot build static surface " + id.ToString() + ": " + result.GetError().c_str());
        JPH::BodyCreationSettings settings(result.Get(), Position(origin), JPH::Quat::sIdentity(),
                                            JPH::EMotionType::Static, Fixed);
        settings.mFriction = 0.7f;
        auto& entry = m_Impl->m_Bodies.try_emplace(id).first->second;
        entry.m_Motion = Motion::Static;
        entry.m_Id = m_Impl->m_System.GetBodyInterface().CreateAndAddBody(settings, JPH::EActivation::DontActivate);
        if (entry.m_Id.IsInvalid())
        {
            m_Impl->m_Bodies.erase(id);
            throw std::runtime_error("static surface capacity exceeded");
        }
    }

    bool PhysicsWorld::Remove(BodyId id)
    {
        auto node = m_Impl->m_Bodies.extract(id);
        if (node.empty()) return false;
        auto& body = node.mapped();
        if (body.m_Constraint)
        {
            m_Impl->m_System.RemoveConstraint(body.m_Constraint);
            body.m_Constraint = nullptr;
        }
        auto& bodies = m_Impl->m_System.GetBodyInterface();
        bodies.RemoveBody(body.m_Id);
        bodies.DestroyBody(body.m_Id);
        return true;
    }

    std::size_t PhysicsWorld::Count() const noexcept { return m_Impl->m_Bodies.size(); }

    BodyState PhysicsWorld::Read(BodyId id) const
    {
        const auto& entry = m_Impl->m_Bodies.at(id);
        auto& bodies = m_Impl->m_System.GetBodyInterface();
        JPH::RVec3 p;
        JPH::Quat q;
        JPH::Vec3 v, w;
        bodies.GetPositionAndRotation(entry.m_Id, p, q);
        bodies.GetLinearAndAngularVelocity(entry.m_Id, v, w);
        return {{Convert(p), Quaternion(q.GetX(), q.GetY(), q.GetZ(), q.GetW()).Normalized()},
                 Convert(v), Convert(w), !bodies.IsActive(entry.m_Id)};
    }

    void PhysicsWorld::Restore(BodyId id, const BodyState& state)
    {
        auto& bodies = m_Impl->m_System.GetBodyInterface();
        const auto handle = m_Impl->Require(id, Motion::Dynamic);
        bodies.SetPositionRotationAndVelocity(handle, Position(state.m_Pose.m_Position),
            Rotation(state.m_Pose.m_Rotation), Vector(state.m_LinearVelocity), Vector(state.m_AngularVelocity));
        if (state.m_bSleeping) bodies.DeactivateBody(handle);
        else bodies.ActivateBody(handle);
    }

    void PhysicsWorld::Drive(BodyId id, const Pose& target)
    {
        m_Impl->m_System.GetBodyInterface().MoveKinematic(m_Impl->Require(id, Motion::Kinematic),
            Position(target.m_Position), Rotation(target.m_Rotation), TimeStep);
    }

    void PhysicsWorld::Impulse(BodyId id, Vector3 impulse, Vector3 worldPoint)
    {
        m_Impl->m_System.GetBodyInterface().AddImpulse(m_Impl->Require(id, Motion::Dynamic),
                                                        Vector(impulse), Position(worldPoint));
    }

    void PhysicsWorld::Step()
    {
        // Two collision solves per game tick bound the angular overshoot of fast, long levers.
        const auto status = m_Impl->m_System.Update(TimeStep, 2, &m_Impl->m_Scratch, &m_Impl->m_Jobs);
        if (status != JPH::EPhysicsUpdateError::None)
            throw std::runtime_error("rigid body step exceeded collision capacity");
    }
}
