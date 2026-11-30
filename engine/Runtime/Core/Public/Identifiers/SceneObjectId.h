#pragma once

#include "Misc/Guid.h"
#include "Misc/Result.h"

#include <compare>
#include <cstddef>
#include <functional>
#include <string>
#include <string_view>

namespace Ant::Scene
{
    class SceneObjectId final
    {
    public:
        constexpr SceneObjectId() noexcept = default;

        [[nodiscard]] static Ant::Result<SceneObjectId, std::string> Create(
            Ant::Guid guid)
        {
            if (guid.IsZero())
            {
                return Ant::Failure<SceneObjectId, std::string>(
                    "SceneObjectId requires a non-zero Guid");
            }
            return Ant::Success<SceneObjectId, std::string>(
                SceneObjectId(guid, ValidatedTag{}));
        }

        [[nodiscard]] static Ant::Result<SceneObjectId, std::string> Parse(
            std::string_view text)
        {
            const Ant::Result<Ant::Guid, std::string> parsed = Ant::Guid::Parse(text);
            if (!parsed.HasValue())
            {
                return Ant::Failure<SceneObjectId, std::string>(parsed.GetError());
            }
            return Create(parsed.GetValue());
        }

        [[nodiscard]] static bool TryParse(
            std::string_view text,
            SceneObjectId& value)
        {
            Ant::Result<SceneObjectId, std::string> parsed = Parse(text);
            if (!parsed.HasValue())
            {
                return false;
            }
            value = parsed.GetValue();
            return true;
        }

        [[nodiscard]] constexpr bool IsZero() const noexcept { return m_Guid.IsZero(); }
        [[nodiscard]] constexpr bool IsValid() const noexcept { return !IsZero(); }
        [[nodiscard]] constexpr const Ant::Guid& GetGuid() const noexcept { return m_Guid; }
        [[nodiscard]] std::string ToString() const { return m_Guid.ToString(); }

        friend constexpr bool operator==(
            const SceneObjectId&,
            const SceneObjectId&) noexcept = default;
        friend constexpr auto operator<=>(
            const SceneObjectId&,
            const SceneObjectId&) noexcept = default;

    private:
        struct ValidatedTag final
        {
        };

        constexpr SceneObjectId(Ant::Guid guid, ValidatedTag) noexcept
            : m_Guid(guid)
        {
        }

        Ant::Guid m_Guid;
    };
}

template <>
struct std::hash<Ant::Scene::SceneObjectId>
{
    [[nodiscard]] std::size_t operator()(
        const Ant::Scene::SceneObjectId& id) const noexcept
    {
        const Ant::Guid& guid = id.GetGuid();
        std::size_t hash = static_cast<std::size_t>(guid.m_A);
        hash = (hash * static_cast<std::size_t>(0x9e3779b1u)) ^ guid.m_B;
        hash = (hash * static_cast<std::size_t>(0x9e3779b1u)) ^ guid.m_C;
        hash = (hash * static_cast<std::size_t>(0x9e3779b1u)) ^ guid.m_D;
        return hash;
    }
};
