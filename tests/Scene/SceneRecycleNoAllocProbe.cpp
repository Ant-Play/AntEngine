#include "Actor.h"
#include "ActorComponent.h"
#include "ActorHandle.h"
#include "World.h"

#include <cstdint>
#include <cstdlib>
#include <exception>
#include <new>

namespace
{
    thread_local bool g_bFailNextAllocation = false;

    struct ActivationState
    {
        Ant::Scene::World* m_OwnerWorld = nullptr;
        Ant::Scene::ActorHandle m_OwnerHandle;
        bool m_bDestroyAccepted = false;
    };

    class DestroyOnActivationComponent final : public Ant::Scene::ActorComponent
    {
    public:
        explicit DestroyOnActivationComponent(ActivationState& state) noexcept
            : m_State(state)
        {
        }

    protected:
        void OnRegister() override
        {
            Ant::Scene::Actor* owner = GetOwner();
            m_State.m_OwnerWorld = owner->GetWorld();
            m_State.m_OwnerHandle = owner->GetHandle();
            m_State.m_bDestroyAccepted =
                m_State.m_OwnerWorld->DestroyActor(m_State.m_OwnerHandle);
            m_State.m_OwnerWorld->ProcessPendingDestroy();
            g_bFailNextAllocation = true;
        }

    private:
        ActivationState& m_State;
    };
}

void* operator new(std::size_t size)
{
    // Under the supported MSVC STL, the first uint32_t recycle-index growth is
    // a 4-byte scalar allocation. Ignore Ant::Memory tracker metadata traffic.
    if (g_bFailNextAllocation && size == sizeof(std::uint32_t))
    {
        throw std::bad_alloc();
    }

    if (void* memory = std::malloc(size == 0 ? 1 : size))
    {
        return memory;
    }

    throw std::bad_alloc();
}

int main()
{
    std::set_terminate([]() noexcept { std::_Exit(1); });

    ActivationState state;
    Ant::Scene::World destination;
    Ant::Scene::World replacement(Ant::Scene::WorldLifecycleMode::Deferred);

    const Ant::Scene::ActorHandle handle = replacement.SpawnActor("PublishedActor");
    Ant::Scene::Actor* actor = replacement.ResolveActor(handle);
    if (actor == nullptr)
    {
        return 1;
    }
    actor->AddComponent<DestroyOnActivationComponent>(state);

    const Ant::Scene::WorldReplacementResult result =
        destination.ReplaceContents(std::move(replacement));
    g_bFailNextAllocation = false;

    if (!result.m_bPublished)
    {
        return 2;
    }
    if (!state.m_bDestroyAccepted)
    {
        return 3;
    }
    return destination.GetActorCount() == 0 ? 0 : 4;
}
