#include "Actor.h"
#include "ActorComponent.h"
#include "ActorHandle.h"
#include "World.h"

#include <cstdint>
#include <cstdlib>
#include <exception>
#include <new>
#include <string_view>
#include <utility>

namespace
{
    thread_local std::size_t g_FailingAllocationSize = 0;

    struct ActivationState
    {
        Ant::Scene::World* m_OwnerWorld = nullptr;
        Ant::Scene::ActorHandle m_OwnerHandle;
        bool m_bDestroyAccepted = false;
        std::size_t m_FailingAllocationSize = 0;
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
            g_FailingAllocationSize = m_State.m_FailingAllocationSize;
        }

    private:
        ActivationState& m_State;
    };

    int RunAddActorRecycleProbe()
    {
        ActivationState state;
        state.m_FailingAllocationSize = sizeof(std::uint32_t);

        Ant::Scene::World world;
        const Ant::Scene::ActorHandle handle = world.SpawnActor("DoomedActor");
        Ant::Scene::Actor* actor = world.ResolveActor(handle);
        if (actor == nullptr)
        {
            return 1;
        }

        actor->AddComponent<DestroyOnActivationComponent>(state);
        world.ProcessPendingDestroy();
        g_FailingAllocationSize = 0;

        if (!state.m_bDestroyAccepted)
        {
            return 2;
        }
        return world.GetActorCount() == 0 ? 0 : 3;
    }

    int RunReplacementRecycleProbe()
    {
        Ant::Scene::World destination;
        const Ant::Scene::ActorHandle first = destination.SpawnActor("FirstOldActor");
        const Ant::Scene::ActorHandle second = destination.SpawnActor("SecondOldActor");
        if (!destination.DestroyActor(first) || !destination.DestroyActor(second))
        {
            return 1;
        }
        destination.ProcessPendingDestroy();
        if (destination.GetActorCount() != 0)
        {
            return 2;
        }

        ActivationState state;
        state.m_FailingAllocationSize = 2 * sizeof(std::uint32_t);
        Ant::Scene::World replacement(Ant::Scene::WorldLifecycleMode::Deferred);
        const Ant::Scene::ActorHandle handle = replacement.SpawnActor("PublishedActor");
        Ant::Scene::Actor* actor = replacement.ResolveActor(handle);
        if (actor == nullptr)
        {
            return 3;
        }
        actor->AddComponent<DestroyOnActivationComponent>(state);

        const Ant::Scene::WorldReplacementResult result =
            destination.ReplaceContents(std::move(replacement));
        g_FailingAllocationSize = 0;

        if (!result.m_bPublished)
        {
            return 4;
        }
        if (!state.m_bDestroyAccepted)
        {
            return 5;
        }
        return destination.GetActorCount() == 0 ? 0 : 6;
    }
}

void* operator new(std::size_t size)
{
    // These probes are allocation-signature-specific for the supported MSVC
    // STL: uint32_t vector capacities zero-to-one and one-to-two request scalar
    // allocations of 4 and 8 bytes. This intentionally does not fail every
    // allocation, and ignores Ant::Memory tracker metadata traffic.
    if (g_FailingAllocationSize != 0 && size == g_FailingAllocationSize)
    {
        throw std::bad_alloc();
    }

    if (void* memory = std::malloc(size == 0 ? 1 : size))
    {
        return memory;
    }

    throw std::bad_alloc();
}

int main(int argc, char** argv)
{
    std::set_terminate([]() noexcept { std::_Exit(1); });

    if (argc == 1)
    {
        return RunAddActorRecycleProbe();
    }
    if (argc == 2 && std::string_view(argv[1]) == "--replacement-recycle")
    {
        return RunReplacementRecycleProbe();
    }
    return 10;
}
