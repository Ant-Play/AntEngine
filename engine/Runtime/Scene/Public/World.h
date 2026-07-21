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
            CheckCanSpawnActor();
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

        [[nodiscard]] WorldReplacementResult ReplaceContents(World&& replacement) noexcept;

        const Level& GetPersistentLevel() const noexcept;
        std::size_t GetActorCount() const noexcept;
        [[nodiscard]] bool IsLifecycleDeferred() const noexcept;
        void SetTypeRegistry(const Ant::Reflection::TypeRegistry* registry) noexcept;
        [[nodiscard]] const Ant::Reflection::TypeRegistry* GetTypeRegistry() const noexcept;

    private:
        friend class Actor;
        friend class ActorComponent;

        class LifecycleCallbackScope final
        {
        public:
            explicit LifecycleCallbackScope(World* world) noexcept
                : m_World(world)
            {
                if (m_World != nullptr)
                {
                    ++m_World->m_LifecycleCallbackDepth;
                }
            }

            ~LifecycleCallbackScope() noexcept
            {
                if (m_World != nullptr)
                {
                    --m_World->m_LifecycleCallbackDepth;
                }
            }

        private:
            World* m_World = nullptr;
        };

        ActorHandle SpawnActorInternal(Ant::UniquePtr<Actor> actor);
        [[nodiscard]] bool CanMutateActorStructure() const noexcept;
        void CheckCanSpawnActor() const;
        void ProcessPendingDestroyInternal(SceneLifecycleDiagnostics* diagnostics);
        void BeginPlayInternal(SceneLifecycleDiagnostics* diagnostics);
        void EndPlayInternal(SceneLifecycleDiagnostics* diagnostics);

        Level m_PersistentLevel;
        const Ant::Reflection::TypeRegistry* m_TypeRegistry = nullptr;
        WorldLifecycleMode m_LifecycleMode = WorldLifecycleMode::Immediate;
        bool m_bContentsReplacementInProgress = false;
        bool m_bReplacementSourceInFlight = false;
        bool m_bContentsConsumed = false;
        bool m_bLifecycleDispatchSuppressed = false;
        std::size_t m_LifecycleCallbackDepth = 0;
        bool m_bProcessingPendingDestroy = false;
        bool m_bPendingDestroyFlushRequested = false;
        bool m_bBeginPlayPending = false;
        bool m_bBeginPlayTraversalActive = false;
        bool m_bEndPlayPending = false;
        bool m_bHasBegunPlay = false;
    };
}
