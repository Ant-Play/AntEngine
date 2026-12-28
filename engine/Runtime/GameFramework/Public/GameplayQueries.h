#pragma once

#include "AssetHandle.h"
#include "BoxColliderComponent.h"
#include "Spatial/StaticAABBTree.h"
#include "WorldChangeJournal.h"

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Ant::Scene
{
    class World;
}

namespace Ant::Asset
{
    class IRenderAssetResolver;
}

namespace Ant::Game
{
    using Ant::Scene::CollisionKind;

    // Gameplay v1 sidecar data follows the actor's translation in world axes.
    struct GameplayCollider final
    {
        Ant::Scene::ActorHandle m_Actor;
        CollisionKind m_Kind = CollisionKind::Block;
        Ant::Math::Vector3 m_Center{};
        Ant::Math::Vector3 m_HalfExtents{};
        bool m_bEnabled = true;
    };

    struct GameplayCapsule final
    {
        Ant::Math::Vector3 m_Feet{};
        double m_Radius = 0.28;
        double m_Height = 1.8;
    };

    struct GameplayHit final
    {
        Ant::Scene::ActorHandle m_Actor;
        CollisionKind m_Kind;
        double m_Time;
        Ant::Math::Vector3 m_Point;
        Ant::Math::Vector3 m_Normal;
        double m_Penetration = 0;
        Ant::Scene::ComponentHandle m_Component;
        // Heightfield feature contacts can differ from the underlying triangle normal.
        std::optional<Ant::Math::Vector3> m_HeightfieldNormal;
    };

    class GameplayQueries final
    {
      public:
        enum class Search { Indexed, Exhaustive };
        struct Statistics
        {
            std::uint64_t m_IndexBuilds = 0;
            std::uint64_t m_IndexedQueries = 0;
            std::uint64_t m_VisitedShapes = 0;
        };

        explicit GameplayQueries(const Ant::Scene::World& world,
                                 const Ant::Asset::IRenderAssetResolver* assets = nullptr,
                                 Search search = Search::Indexed)
            : m_World(world), m_Assets(assets), m_Search(search) {}

        [[nodiscard]] Statistics GetStatistics() const noexcept { return m_Statistics; }

        // Replaces compatibility sidecar shapes and resets runtime blocking overrides.
        // Native shapes are collected from the current World on demand.
        void SetColliders(std::vector<GameplayCollider> colliders);
        [[nodiscard]] std::vector<std::string> CollectColliderDiagnostics() const;
        [[nodiscard]] bool SetBlocking(Ant::Scene::ActorHandle actor, bool enabled);
        [[nodiscard]] bool IsBlocking(Ant::Scene::ActorHandle actor, Ant::Scene::ComponentHandle component) const;
        [[nodiscard]] std::optional<GameplayHit> Raycast(
            const Ant::Math::Vector3& origin, const Ant::Math::Vector3& direction, double distance,
            std::uint8_t kinds, Ant::Scene::ActorHandle ignored = {}) const;
        [[nodiscard]] std::optional<Ant::Math::Vector3> InteractionCenter(
            Ant::Scene::ActorHandle actor, const Ant::Math::Vector3& from) const;
        [[nodiscard]] std::optional<GameplayHit> SweepCapsule(
            const GameplayCapsule& capsule, const Ant::Math::Vector3& delta,
            Ant::Scene::ActorHandle ignored = {}) const;
        // A bounded correction is committed only when the entire capsule is clear.
        [[nodiscard]] bool ResolvePenetration(GameplayCapsule& capsule, double maxDistance,
                                               Ant::Scene::ActorHandle ignored = {}) const;
        // A raised step trial may land on a rounded box-edge contact if the same
        // collider has a walkable face at that point below the maximum step elevation.
        [[nodiscard]] std::optional<GameplayHit> FindWalkableGround(
            const GameplayCapsule& capsule, double distance, double minNormalZ,
            Ant::Scene::ActorHandle ignored = {}, std::optional<double> maxStepSurfaceZ = {}) const;
        [[nodiscard]] std::vector<Ant::Scene::ActorHandle> OverlapTriggers(
            const GameplayCapsule& capsule, Ant::Scene::ActorHandle ignored = {}) const;

      private:
        using ActorKey = std::pair<std::uint32_t, std::uint32_t>;

        struct NativeHeightfield
        {
            Ant::Asset::AssetHandle m_Handle;
            Ant::Math::Matrix4x4 m_ToWorld;
        };

        struct NativeCollider
        {
            Ant::Scene::ComponentHandle m_Handle;
            Ant::Scene::SceneObjectId m_Id;
            CollisionKind m_Kind;
            bool m_bAxisAligned = false;
            std::optional<Ant::Scene::WorldColliderBox> m_Box;
            std::optional<NativeHeightfield> m_Heightfield;
            std::string_view m_Error;
            bool m_bActive;
            bool m_bBlockingEnabled = true;
        };

        // Keep buildings with many shapes separate from doors and other small moving actors.
        // IDs in an index name a position in m_Shapes, never a pointer into a component array.
        using ShapeKey = std::pair<ActorKey, std::size_t>;
        struct SpatialIndex
        {
            Ant::Math::StaticAABBTree m_Tree;
            std::vector<ShapeKey> m_Shapes;
            std::vector<ShapeKey> m_AlwaysCheck;
            bool m_bDirty = true;
        };
        static constexpr std::size_t Partition(std::size_t count) noexcept { return count >= 16 ? 1 : 0; }
        void BuildIndex(std::size_t partition) const;

        static ActorKey GetActorKey(Ant::Scene::ActorHandle actor) noexcept;
        void RefreshNative() const;
        void RefreshNativeActor(Ant::Scene::ActorHandle handle) const;
        [[nodiscard]] bool HasLegacyRole(const ActorKey& actor, CollisionKind kind) const;
        template <typename Visitor>
        void VisitColliders(std::uint8_t kinds, Ant::Scene::ActorHandle ignored,
                            std::optional<Ant::Math::Boxf> volume, Visitor&& visit) const;

        const Ant::Scene::World& m_World;
        const Ant::Asset::IRenderAssetResolver* m_Assets;
        Search m_Search;
        mutable Statistics m_Statistics;
        mutable std::array<SpatialIndex, 2> m_Indices;
        mutable std::vector<ShapeKey> m_Candidates;
        std::vector<GameplayCollider> m_Colliders;
        std::map<ActorKey, std::uint8_t> m_LegacyRoles;
        mutable Ant::Scene::WorldChangeCursor m_NativeCursor;
        mutable std::map<ActorKey, std::vector<NativeCollider>> m_NativeColliders;
        mutable std::vector<ActorKey> m_DirtyActors;
    };
} // namespace Ant::Game
