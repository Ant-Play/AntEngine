#pragma once

#include "ActorHandle.h"

#include <cstdint>
#include <unordered_map>

namespace Ant::Serialization
{
    class SceneObjectId final
    {
    public:
        constexpr SceneObjectId() noexcept = default;
        explicit constexpr SceneObjectId(std::uint64_t value) noexcept
            : m_Value(value)
        {
        }

        [[nodiscard]] constexpr bool IsValid() const noexcept { return m_Value != 0; }
        [[nodiscard]] constexpr std::uint64_t GetValue() const noexcept { return m_Value; }

        friend constexpr bool operator==(const SceneObjectId&, const SceneObjectId&) noexcept = default;

    private:
        std::uint64_t m_Value = 0;
    };

    struct SceneObjectIdHash
    {
        std::size_t operator()(SceneObjectId id) const noexcept
        {
            return static_cast<std::size_t>(id.GetValue());
        }
    };

    class SceneObjectIdAllocator final
    {
    public:
        [[nodiscard]] SceneObjectId Allocate() noexcept;

    private:
        std::uint64_t m_NextId = 1;
    };

    class SceneObjectRemap final
    {
    public:
        void AddActor(SceneObjectId id, Ant::Scene::ActorHandle handle);
        void ReplaceActorHandle(
            Ant::Scene::ActorHandle stagingHandle,
            Ant::Scene::ActorHandle publishedHandle) noexcept;
        [[nodiscard]] Ant::Scene::ActorHandle ResolveActor(SceneObjectId id) const noexcept;

    private:
        std::unordered_map<SceneObjectId, Ant::Scene::ActorHandle, SceneObjectIdHash> m_Actors;
    };
}
