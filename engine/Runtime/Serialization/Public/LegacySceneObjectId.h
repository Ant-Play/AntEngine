#pragma once

#include "ActorHandle.h"

#include <cstdint>
#include <unordered_map>

namespace Ant::Serialization
{
    class LegacySceneObjectId final
    {
    public:
        constexpr LegacySceneObjectId() noexcept = default;
        explicit constexpr LegacySceneObjectId(std::uint64_t value) noexcept
            : m_Value(value)
        {
        }

        [[nodiscard]] constexpr bool IsValid() const noexcept { return m_Value != 0; }
        [[nodiscard]] constexpr std::uint64_t GetValue() const noexcept { return m_Value; }

        friend constexpr bool operator==(
            const LegacySceneObjectId&,
            const LegacySceneObjectId&) noexcept = default;

    private:
        std::uint64_t m_Value = 0;
    };

    struct LegacySceneObjectIdHash
    {
        std::size_t operator()(LegacySceneObjectId id) const noexcept
        {
            return static_cast<std::size_t>(id.GetValue());
        }
    };

    class LegacySceneObjectIdAllocator final
    {
    public:
        [[nodiscard]] LegacySceneObjectId Allocate() noexcept;

    private:
        std::uint64_t m_NextId = 1;
    };

    class SceneObjectRemap final
    {
    public:
        void AddActor(LegacySceneObjectId id, Ant::Scene::ActorHandle handle);
        void ReplaceActorHandle(
            Ant::Scene::ActorHandle stagingHandle,
            Ant::Scene::ActorHandle publishedHandle) noexcept;
        [[nodiscard]] Ant::Scene::ActorHandle ResolveActor(LegacySceneObjectId id) const noexcept;

    private:
        std::unordered_map<
            LegacySceneObjectId,
            Ant::Scene::ActorHandle,
            LegacySceneObjectIdHash> m_Actors;
    };
}
