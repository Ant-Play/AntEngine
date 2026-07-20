#pragma once

#include "Actor.h"
#include "ActorHandle.h"
#include "Level.h"
#include "SceneLifecycle.h"

#include <concepts>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace Ant::Reflection
{
    class TypeRegistry;
}

namespace Ant::Scene
{
    struct WorldActorHandleRemap
    {
        ActorHandle m_StagingHandle;
        ActorHandle m_PublishedHandle;
    };

    struct WorldReplacementResult
    {
        bool m_bPublished = false;
        std::vector<WorldActorHandleRemap> m_HandleRemaps;
        SceneLifecycleDiagnostics m_LifecycleDiagnostics;
        std::string m_ErrorMessage;
    };

    class World final
    {
    public:
        explicit World(WorldLifecycleMode lifecycleMode = WorldLifecycleMode::Immediate);
        ~World() noexcept;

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
        void BeginPlay() noexcept;
        void Tick(double deltaSeconds);
        void EndPlay() noexcept;

        [[nodiscard]] WorldReplacementResult ReplaceContents(World&& replacement) noexcept;

        const Level& GetPersistentLevel() const noexcept;
        std::size_t GetActorCount() const noexcept;
        [[nodiscard]] bool IsLifecycleDeferred() const noexcept;
        void SetTypeRegistry(const Ant::Reflection::TypeRegistry* registry) noexcept;
        [[nodiscard]] const Ant::Reflection::TypeRegistry* GetTypeRegistry() const noexcept;

    private:
        ActorHandle SpawnActorInternal(Ant::UniquePtr<Actor> actor);
        void BeginPlayInternal(SceneLifecycleDiagnostics* diagnostics) noexcept;
        void EndPlayInternal(SceneLifecycleDiagnostics* diagnostics) noexcept;

        Level m_PersistentLevel;
        const Ant::Reflection::TypeRegistry* m_TypeRegistry = nullptr;
        WorldLifecycleMode m_LifecycleMode = WorldLifecycleMode::Immediate;
        bool m_bContentsReplacementInProgress = false;
        bool m_bLifecycleDispatchSuppressed = false;
        bool m_bHasBegunPlay = false;
    };
}
