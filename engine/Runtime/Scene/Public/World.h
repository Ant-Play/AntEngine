#pragma once

#include "Actor.h"
#include "ActorHandle.h"
#include "Level.h"

#include <concepts>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace Ant::Scene
{
    struct WorldActorHandleRemap
    {
        ActorHandle m_StagingHandle;
        ActorHandle m_PublishedHandle;
    };

    class World final
    {
    public:
        World();
        ~World();

        World(const World&) = delete;
        World& operator=(const World&) = delete;
        World(World&&) = delete;
        World& operator=(World&&) = delete;

        ActorHandle SpawnActor(std::string name);

        template <typename TActor, typename... TArgs>
            requires std::derived_from<TActor, Actor>
        ActorHandle SpawnActor(std::string name, TArgs&&... args)
        {
            return SpawnActorInternal(
                Ant::MakeUnique<TActor>(std::move(name), std::forward<TArgs>(args)...));
        }

        Actor* ResolveActor(ActorHandle handle) noexcept;
        const Actor* ResolveActor(ActorHandle handle) const noexcept;

        template <typename TVisitor>
        void ForEachActor(TVisitor&& visitor) const
        {
            m_PersistentLevel.ForEachActor(std::forward<TVisitor>(visitor));
        }

        bool DestroyActor(ActorHandle handle);
        void ProcessPendingDestroy();
        void EndFrame();
        void BeginPlay();
        void Tick(double deltaSeconds);
        void EndPlay();

        [[nodiscard]] std::vector<WorldActorHandleRemap> ReplaceContents(World&& replacement);

        const Level& GetPersistentLevel() const noexcept;
        std::size_t GetActorCount() const noexcept;

    private:
        ActorHandle SpawnActorInternal(Ant::UniquePtr<Actor> actor);

        Level m_PersistentLevel;
        bool m_bHasBegunPlay = false;
    };
}
