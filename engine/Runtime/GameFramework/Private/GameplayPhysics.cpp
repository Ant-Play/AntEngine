#include "GameplayPhysics.h"

#include "Actor.h"
#include "GameplayClock.h"
#include "HeightfieldAsset.h"
#include "HeightfieldColliderComponent.h"
#include "RenderAssetResolver.h"
#include "StaticMeshComponent.h"
#include "World.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace Ant::Game::Private
{
    using Ant::Math::Vector3;
    using Ant::Physics::Motion;
    using Ant::Scene::Actor;
    using Ant::Scene::ActorHandle;
    using Ant::Scene::BoxColliderComponent;
    using Ant::Scene::RigidBodyComponent;
    using Ant::Scene::World;

    namespace
    {
        Vector3 TravelOffset(Vector3 travel, double phase)
        {
            return travel * (0.5 - 0.5 * std::cos(phase * 2 * std::numbers::pi));
        }
    }

    void GameplayPhysics::Reset(SavedBodies saved)
    {
        m_Solver.Reset();
        m_Live.clear();
        m_Environment.clear();
        m_Changed.clear();
        m_Dormant = std::move(saved);
        m_Cursor = {};
    }

    SavedBody GameplayPhysics::Capture(const Binding& binding) const
    {
        return {m_Solver->Read(binding.m_Box.m_Id), binding.m_Phase, binding.m_Box.m_Motion == Motion::Kinematic};
    }

    SavedBodies GameplayPhysics::Snapshot() const
    {
        auto bodies = m_Dormant;
        for (const auto& [id, binding] : m_Live)
            if (binding.m_Box.m_Motion != Motion::Static)
                bodies.insert_or_assign(id, Capture(binding));
        return bodies;
    }

    void GameplayPhysics::Prune(const World& world)
    {
        std::erase_if(m_Live, [&](const auto& item) {
            const auto& [id, binding] = item;
            const auto* actor = world.ResolveActor(binding.m_Actor);
            const auto* body = world.ResolveComponent(binding.m_Actor, binding.m_Component);
            const auto* shape = world.ResolveComponent(binding.m_Actor, binding.m_Shape);
            if (actor && !actor->IsPendingKill() && body && body->IsActive() && body->GetSceneObjectId() == id &&
                shape && shape->IsActive())
                return false;
            if (binding.m_Box.m_Motion != Motion::Static)
                m_Dormant.insert_or_assign(id, Capture(binding));
            m_Solver->Remove(id);
            return true;
        });
        if (m_Live.empty())
        {
            m_Environment.clear();
            m_Solver.Reset();
        }
        else
        {
            std::erase_if(m_Environment, [&](const auto& item) {
                const auto* actor = world.ResolveActor({item.first.first, item.first.second});
                if (actor && !actor->IsPendingKill()) return false;
                for (const auto& id : item.second) m_Solver->Remove(id);
                return true;
            });
        }
    }

    void GameplayPhysics::UpdateEnvironment(const World& world, ActorHandle handle)
    {
        const auto key = std::pair{handle.m_Index, handle.m_Generation};
        if (auto old = m_Environment.extract(key); !old.empty())
            for (const auto& id : old.mapped()) m_Solver->Remove(id);
        const auto* actor = world.ResolveActor(handle);
        if (!actor || actor->IsPendingKill() || actor->GetComponent<RigidBodyComponent>()) return;
        actor->ForEachComponent([&](const Ant::Scene::ActorComponent& component) {
            if (!component.IsActive()) return;
            const auto id = component.GetSceneObjectId();
            if (const auto* shape = dynamic_cast<const BoxColliderComponent*>(&component))
            {
                if (shape->GetSettings().m_Kind != CollisionKind::Block ||
                    !m_Queries->IsBlocking(handle, shape->GetHandle())) return;
                const auto resolved = Ant::Scene::ResolveBoxCollider(*shape);
                if (!resolved) return;
                const auto& box = resolved.GetValue();
                const auto& axes = box.m_HalfAxes;
                const auto rotation = shape->GetSettings().m_Space == Ant::Scene::BoxColliderSpace::LegacyWorldAxes
                    ? Ant::Math::Quaternion::Identity() : shape->GetWorldTransform().GetRotation().Normalized();
                // Thin solids keep their exact query geometry. The solver has a 1 mm minimum half extent.
                const Vector3 sizes(std::max(.001, axes[0].Length()), std::max(.001, axes[1].Length()),
                                    std::max(.001, axes[2].Length()));
                m_Solver->AddBox({id, Motion::Static, {box.m_Center, rotation}, sizes});
            }
            else if (const auto* surface = dynamic_cast<const Ant::Scene::HeightfieldColliderComponent*>(&component))
            {
                if (!m_Assets || !m_Queries->IsBlocking(handle, surface->GetHandle())) return;
                const auto tile = m_Assets->ResolveHeightfield(surface->GetLoadedHeightfieldHandle());
                if (!tile) return;
                const auto matrix = surface->GetWorldTransform().ToMatrixWithScale();
                const auto up = matrix.TransformVector(Vector3::UnitZ());
                std::vector<Ant::Physics::PhysicsWorld::Triangle> triangles;
                triangles.reserve(std::size_t(tile->GetCellCountX()) * tile->GetCellCountY() * 2);
                for (std::uint32_t y = 0; y < tile->GetCellCountY(); ++y)
                    for (std::uint32_t x = 0; x < tile->GetCellCountX(); ++x)
                        if (const auto cell = tile->GetCellTriangles(x,y))
                            for (const auto& local : *cell)
                            {
                                auto& t = triangles.emplace_back();
                                for (int i=0; i<3; ++i) t[i] = matrix.TransformPoint(local[i]);
                                if ((t[1]-t[0]).Cross(t[2]-t[0]).Dot(up) < 0) std::swap(t[1], t[2]);
                            }
                if (triangles.empty()) return;
                m_Solver->AddSurface(id, triangles);
            }
            else return;
            m_Environment[key].push_back(id);
        });
    }

    void GameplayPhysics::Add(Actor& actor, const RigidBodyComponent& body)
    {
        const auto id = body.GetSceneObjectId();
        const auto invalid = [id](const char* reason) {
            throw std::runtime_error("RigidBodyComponent " + id.ToString() + ": " + reason);
        };
        const BoxColliderComponent* collider = nullptr;
        actor.ForEachComponent([&](const Ant::Scene::ActorComponent& component) {
            if (!component.IsActive()) return;
            if (const auto* rigid = dynamic_cast<const RigidBodyComponent*>(&component); rigid && rigid != &body)
                invalid("only one rigid body per actor is supported");
            const auto* candidate = dynamic_cast<const BoxColliderComponent*>(&component);
            if (!candidate || candidate->GetSettings().m_Kind != CollisionKind::Block) return;
            if (collider) invalid("expected a single blocking box");
            collider = candidate;
        });
        if (!actor.GetRootComponent() || !collider ||
            collider->GetSettings().m_Space != Ant::Scene::BoxColliderSpace::ComponentLocal)
            invalid("requires an active local blocking box and a spatial root");
        const auto resolved = Ant::Scene::ResolveBoxCollider(*collider);
        if (!resolved) invalid("invalid blocking box");
        const auto& worldBox = resolved.GetValue();
        const auto rotation = actor.GetActorTransform().GetRotation().Normalized();
        const auto& axes = worldBox.m_HalfAxes;
        const std::array basis{Vector3::UnitX(), Vector3::UnitY(), Vector3::UnitZ()};
        for (std::size_t i = 0; i < axes.size(); ++i)
            if (std::abs(axes[i].Normalized().Dot(rotation.RotateVector(basis[i]))) < 1 - 1e-8)
                invalid("box axes must align with the actor, rotate the root instead");
        const auto& settings = body.GetSettings();
        const auto motion = settings.m_Motion == 2 ? Motion::Dynamic :
                            settings.m_Motion == 1 ? Motion::Kinematic : Motion::Static;
        if (settings.m_Travel.LengthSquared() > 0 && motion != Motion::Kinematic)
            invalid("travel requires a kinematic body");
        if (settings.m_Travel.Length() * std::numbers::pi / settings.m_Period > 50)
            invalid("kinematic speed exceeds 50 m/s");
        Ant::Physics::BoxBody box{id, motion, {worldBox.m_Center, rotation},
            {axes[0].Length(), axes[1].Length(), axes[2].Length()},
            settings.m_MassKg, settings.m_Friction, settings.m_Restitution};
        if (settings.m_HingeAxis.LengthSquared() > 0)
        {
            if (motion != Motion::Dynamic) invalid("hinges require a dynamic body");
            box.m_Hinge = Ant::Physics::Hinge{worldBox.m_Center + rotation.RotateVector(settings.m_HingeOffset),
                rotation.RotateVector(settings.m_HingeAxis), settings.m_HingeLimit, settings.m_HingeFriction};
        }
        Binding binding{actor.GetHandle(), body.GetHandle(), collider->GetHandle(), settings, box,
                        rotation.UnrotateVector(worldBox.m_Center - actor.GetActorLocation())};
        const auto saved = m_Dormant.find(id);
        if (saved != m_Dormant.end() && motion != Motion::Static)
        {
            if (saved->second.m_bKinematic != (motion == Motion::Kinematic))
                invalid("saved motion conflicts with the authored body");
            binding.m_Phase = saved->second.m_Phase;
            if (motion == Motion::Kinematic)
                box.m_Pose.m_Position = box.m_Pose.m_Position + TravelOffset(settings.m_Travel, binding.m_Phase);
        }
        if (!m_Solver) m_Solver = Ant::MakeUnique<Ant::Physics::PhysicsWorld>();
        m_Solver->AddBox(box);
        if (saved != m_Dormant.end())
        {
            if (motion == Motion::Dynamic) m_Solver->Restore(id, saved->second.m_State);
            m_Dormant.erase(saved);
        }
        if (motion != Motion::Static)
        {
            actor.ForEachComponent([](Ant::Scene::ActorComponent& component) {
                if (auto* mesh = dynamic_cast<Ant::Scene::StaticMeshComponent*>(&component))
                    mesh->PrepareForMotion();
            });
            Publish(actor, binding);
            binding.m_Delta = {};
        }
        m_Live.emplace(id, std::move(binding));
    }

    void GameplayPhysics::Synchronize(World& world)
    {
        const auto& journal = world.GetChangeJournal();
        const auto current = journal.GetCursor();
        if (m_Changed.empty() && current.m_World == m_Cursor.m_World && current.m_Epoch == m_Cursor.m_Epoch &&
            current.m_Sequence == m_Cursor.m_Sequence) return;
        Prune(world);
        const bool hadSolver = !!m_Solver;
        std::map<Id, ActorHandle> additions;
        const auto inspect = [&](const Actor& actor) {
            if (actor.IsPendingKill()) return;
            const auto* body = actor.GetComponent<RigidBodyComponent>();
            if (body && body->IsActive() && !m_Live.contains(body->GetSceneObjectId()))
                additions.emplace(body->GetSceneObjectId(), actor.GetHandle());
        };
        bool full = !journal.VisitSince(m_Cursor, [&](ActorHandle handle) { m_Changed.push_back(handle); });
        if (full)
        {
            m_Changed.clear();
            world.ForEachActor([&](const Actor& actor) { m_Changed.push_back(actor.GetHandle()); });
        }
        std::ranges::sort(m_Changed, {}, [](ActorHandle h) { return std::pair{h.m_Index,h.m_Generation}; });
        m_Changed.erase(std::unique(m_Changed.begin(),m_Changed.end()),m_Changed.end());
        for (const auto handle : m_Changed)
            if (auto* actor = world.ResolveActor(handle)) inspect(*actor);
        for (const auto& [id, handle] : additions)
        {
            auto& actor = *world.ResolveActor(handle);
            Add(actor, *actor.GetComponent<RigidBodyComponent>());
        }
        if (m_Solver && m_Queries)
        {
            if (!hadSolver && !full)
                world.ForEachActor([&](const Actor& actor) { UpdateEnvironment(world, actor.GetHandle()); });
            else
                for (const auto handle : m_Changed) UpdateEnvironment(world, handle);
        }
        m_Changed.clear();
        m_Cursor = current;
    }

    void GameplayPhysics::Publish(Actor& actor, Binding& binding) const
    {
        const auto pose = m_Solver->Read(binding.m_Box.m_Id).m_Pose;
        const auto position = pose.m_Position - pose.m_Rotation.RotateVector(binding.m_Offset);
        auto transform = actor.GetActorTransform();
        binding.m_Delta = position - transform.GetPosition();
        if (binding.m_Delta.LengthSquared() < 1e-20 &&
            std::abs(transform.GetRotation().Dot(pose.m_Rotation)) > 1 - 1e-14) return;
        transform.SetPosition(position);
        transform.SetRotation(pose.m_Rotation);
        actor.SetActorTransform(transform);
    }

    void GameplayPhysics::Step(World& world)
    {
        static_assert(GameplayClock::StepSeconds == Ant::Physics::PhysicsWorld::FixedSeconds);
        Synchronize(world);
        if (!m_Solver) return;
        for (auto& [id, binding] : m_Live)
        {
            if (binding.m_Box.m_Motion != Motion::Kinematic) continue;
            auto target = binding.m_Box.m_Pose;
            const auto& settings = binding.m_Settings;
            binding.m_Phase = std::fmod(binding.m_Phase + GameplayClock::StepSeconds / settings.m_Period, 1.0);
            target.m_Position = target.m_Position + TravelOffset(settings.m_Travel, binding.m_Phase);
            m_Solver->Drive(id, target);
        }
        m_Solver->Step();
        for (auto& [id, binding] : m_Live)
            if (binding.m_Box.m_Motion != Motion::Static)
                Publish(*world.ResolveActor(binding.m_Actor), binding);
    }

    Vector3 GameplayPhysics::Travel(ActorHandle support) const
    {
        for (const auto& [id, binding] : m_Live)
            if (binding.m_Actor == support && binding.m_Box.m_Motion == Motion::Kinematic)
                return binding.m_Delta;
        return {};
    }

    bool GameplayPhysics::CanPush(ActorHandle actor) const
    {
        return std::ranges::any_of(m_Live, [&](const auto& item) {
            return item.second.m_Actor == actor && item.second.m_Box.m_Motion == Motion::Dynamic;
        });
    }

    bool GameplayPhysics::Push(ActorHandle actor, Vector3 direction, Vector3 point, double speed)
    {
        for (const auto& [id, binding] : m_Live)
        {
            if (binding.m_Actor != actor || binding.m_Box.m_Motion != Motion::Dynamic) continue;
            const auto axis = Vector3(direction.X(), direction.Y(), 0).Normalized();
            if (axis.IsNearlyZero()) return false;
            const auto velocity = m_Solver->Read(id).m_LinearVelocity.Dot(axis);
            const auto change = std::clamp(speed - velocity, 0.0, speed);
            if (change <= 0) return false;
            m_Solver->Impulse(id, axis * std::min(18.0, binding.m_Settings.m_MassKg * change), point);
            return true;
        }
        return false;
    }
}
