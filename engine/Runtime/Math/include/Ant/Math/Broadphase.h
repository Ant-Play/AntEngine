#pragma once

#include <Ant/Math/Geometry.h>
#include <Ant/Math/RealTypes.h>
#include <Ant/Math/StaticAABBTree.h>

#include <algorithm>
#include <cstdint>
#include <vector>

namespace Ant::Math
{
    struct FBroadphasePair
    {
        std::uint64_t A = 0u;
        std::uint64_t B = 0u;

        constexpr FBroadphasePair() noexcept = default;

        constexpr FBroadphasePair(std::uint64_t first, std::uint64_t second) noexcept
            : A(first < second ? first : second)
            , B(first < second ? second : first)
        {
        }

        constexpr bool operator==(const FBroadphasePair&) const noexcept = default;

        constexpr bool operator<(const FBroadphasePair& other) const noexcept
        {
            return A < other.A || (A == other.A && B < other.B);
        }
    };

    template <SupportedReal T>
    struct TBroadphaseEntry
    {
        std::uint64_t Id = 0u;
        TBox<T> Bounds;
        std::uint32_t FilterMask = 0xffffffffu;
    };

    template <SupportedReal T>
    class TNaiveBroadphase
    {
    public:
        using EntryType = TBroadphaseEntry<T>;

        static std::vector<FBroadphasePair> FindPairs(const std::vector<EntryType>& entries, QueryFilter filter = {})
        {
            std::vector<FBroadphasePair> pairs;
            for (std::size_t left = 0u; left < entries.size(); ++left)
            {
                for (std::size_t right = left + 1u; right < entries.size(); ++right)
                {
                    const EntryType& a = entries[left];
                    const EntryType& b = entries[right];
                    if (a.Id == b.Id || !PairMayPassFilter(a.FilterMask, b.FilterMask, filter) || !a.Bounds.Intersects(b.Bounds))
                    {
                        continue;
                    }

                    pairs.emplace_back(a.Id, b.Id);
                }
            }

            std::sort(pairs.begin(), pairs.end());
            pairs.erase(std::unique(pairs.begin(), pairs.end()), pairs.end());
            return pairs;
        }

    private:
        static constexpr bool PairMayPassFilter(std::uint32_t firstMask, std::uint32_t secondMask, QueryFilter filter) noexcept
        {
            const std::uint32_t combinedMask = firstMask | secondMask;
            return (combinedMask & filter.IncludeMask) != 0u && (combinedMask & filter.ExcludeMask) == 0u;
        }
    };
}
