#pragma once

#include "Math/Vector.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>

namespace Ant::Render::ShadowReceiver
{
    enum class ClipResult
    {
        Inside,
        Outside,
        Partial
    };

    // Vertex indices differ in exactly one bit along each box/frustum edge.
    // Clip against convex half-spaces, retaining points on their boundaries.
    // A partial result still needs the opposite shape's edges tested.
    template <class Distance, class Include>
    ClipResult ClipEdges(const std::array<Math::Vector3, 8>& corners, Distance distance, Include include)
    {
        using Distances = decltype(distance(corners[0]));
        static_assert(std::tuple_size_v<Distances> > 0 && std::tuple_size_v<Distances> <= 32);
        std::array<Distances, 8> distances;
        std::array<std::uint32_t, 8> outside{};
        std::uint32_t any = 0u, common = ~0u;
        for (std::size_t i = 0; i < corners.size(); ++i)
        {
            distances[i] = distance(corners[i]);
            for (std::size_t p = 0; p < distances[i].size(); ++p)
                outside[i] |= std::uint32_t(distances[i][p] < 0.0) << p;
            common &= outside[i];
            any |= outside[i];
            if (outside[i] == 0)
                include(corners[i]);
        }
        if (any == 0) return ClipResult::Inside;
        if (common != 0) return ClipResult::Outside;

        for (std::size_t i = 0; i < corners.size(); ++i)
        {
            for (const auto axis : {1u, 2u, 4u})
            {
                const auto j = i | axis;
                if (i == j || (outside[i] & outside[j]) != 0) continue;
                auto crossing = outside[i] ^ outside[j];
                if (crossing == 0) continue;
                double start = 0.0, end = 1.0;
                do
                {
                    const auto p = std::countr_zero(crossing);
                    const double a = distances[i][p], b = distances[j][p];
                    const double t = a / (a - b);
                    if (a < 0.0)
                        start = std::max(start, t);
                    else
                        end = std::min(end, t);
                    crossing &= crossing - 1;
                } while (crossing && start <= end);
                if (start > end) continue;
                const auto delta = corners[j] - corners[i];
                if (outside[i] != 0) include(corners[i] + delta * start);
                if (outside[j] != 0) include(corners[i] + delta * end);
            }
        }
        return ClipResult::Partial;
    }
}
