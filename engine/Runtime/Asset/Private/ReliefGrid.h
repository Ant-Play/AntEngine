#pragma once

#include "StaticMeshAsset.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace Ant::Asset::Relief
{
    using Id = std::uint32_t;
    inline constexpr Id W = 8, H = 6, Ring = 2 * (W + H);
    inline constexpr Id Missing = std::numeric_limits<Id>::max();

    struct Grid
    {
        Id m_Width = 0, m_Height = 0;
        bool m_Reverse = false;
        std::vector<Id> m_Points;
        std::vector<std::uint8_t> m_Diagonals;

        Id At(Id x, Id y) const { return y * (m_Width + 1) + x; }
        Id Vertex(Id x, Id y) const { return m_Points[At(x, y)]; }
    };

    // A fan has exactly the same ordered perimeter as its descendants. All corners
    // are retained, even on collinear edges shared with an adjacent, finer patch.
    template<class Visit>
    void Perimeter(Id x, Id y, Id w, Id h, Visit visit)
    {
        for (Id i = 0; i < w; ++i) visit(x + i, y);
        for (Id i = 0; i < h; ++i) visit(x + w, y + i);
        for (Id i = 0; i < w; ++i) visit(x + w - i, y + h);
        for (Id i = 0; i < h; ++i) visit(x, y + h - i);
    }

    // Only accept a complete, single-valued XY lattice. The full mesh and its
    // resident cut are checked independently. An arbitrary flat bounding box
    // (for example a perforated railing) must never become a solid GI occluder.
    inline std::optional<Grid> Recognize(const StaticMeshAsset& mesh, bool acceptFans)
    {
        const auto& vertices = mesh.GetVertices();
        const auto& indices = mesh.GetIndices();
        if (mesh.GetSections().size() != 1 || !mesh.GetSkinVertices().empty() ||
            indices.size() < 3 * Ring * 64 || indices.size() > MaxNativeMeshIndices)
            return {};
        Ant::Math::Box bounds(vertices.front().m_Position, vertices.front().m_Position);
        for (const auto& vertex : vertices)
        {
            bounds.Include(vertex.m_Position);
            if (bounds.Max().Z() - bounds.Min().Z() > .008) return {};
        }
        const auto minimum = bounds.Min(), maximum = bounds.Max();
        const auto size = maximum - minimum;
        if (!(size.X() > 0 && size.Y() > 0) || size.Z() > 0.008)
            return {};
        double stepX = size.X(), stepY = size.Y();
        for (const auto& vertex : vertices)
        {
            const auto p = vertex.m_Position;
            if (p.X() > minimum.X()) stepX = std::min(stepX, p.X() - minimum.X());
            if (p.Y() > minimum.Y()) stepY = std::min(stepY, p.Y() - minimum.Y());
        }
        const auto nx = std::round(size.X() / stepX), ny = std::round(size.Y() / stepY);
        if (!(nx >= W && ny >= H && nx <= 8192 && ny <= 8192)) return {};
        Grid g;
        const auto w = g.m_Width = static_cast<Id>(nx), h = g.m_Height = static_cast<Id>(ny);
        // Small grids are ordinary meshes. Use the same minimum footprint for
        // source and resident cuts, whose index counts differ by over 3x.
        if (w % W || h % H || w / W < 8 || h / H < 8) return {};
        const bool fans = indices.size() != std::size_t(w) * h * 6;
        const auto blocks = (w / W) * (h / H);
        if (fans && (!acceptFans || indices.size() != std::size_t(blocks) * Ring * 3 ||
                     vertices.size() != std::size_t(blocks) * (Ring + 1))) return {};
        if (!fans && vertices.size() != std::size_t(w + 1) * (h + 1)) return {};

        g.m_Points.assign((w + 1) * (h + 1), Missing);
        std::vector<Id> coordinates(vertices.size());
        std::vector<double> xs(w + 1, std::numeric_limits<double>::quiet_NaN());
        std::vector<double> ys(h + 1, std::numeric_limits<double>::quiet_NaN());
        for (Id i = 0; i < vertices.size(); ++i)
        {
            const auto& p = vertices[i].m_Position;
            const double u = (p.X() - minimum.X()) * w / size.X(), v = (p.Y() - minimum.Y()) * h / size.Y();
            const auto x = static_cast<Id>(std::round(u)), y = static_cast<Id>(std::round(v));
            if (x > w || y > h || std::abs(x - u) > .002 || std::abs(y - v) > .002 ||
                (std::isfinite(xs[x]) && xs[x] != p.X()) || (std::isfinite(ys[y]) && ys[y] != p.Y()))
                return {};
            xs[x] = p.X();
            ys[y] = p.Y();
            const auto location = coordinates[i] = g.At(x, y);
            auto& id = g.m_Points[location];
            if (id != Missing && (!fans || vertices[id].m_Position.Z() != p.Z())) return {};
            id = i;
        }
        if (fans)
        {
            std::vector<bool> seen(blocks);
            for (Id b = 0; b < blocks; ++b)
            {
                const Id base = b * (Ring + 1), center = coordinates[base];
                const Id cx = center % (w + 1), cy = center / (w + 1);
                if (cx % W != W / 2 || cy % H != H / 2) return {};
                const Id block = (cy / H) * (w / W) + cx / W;
                if (seen[block]) return {};
                seen[block] = true;
                Id k = 0;
                bool ok = true;
                Perimeter(cx - W / 2, cy - H / 2, W, H, [&](Id x, Id y) {
                    const Id offset = (b * Ring + k) * 3;
                    const Id a = base + k + 1, c = base + (k + 1) % Ring + 1;
                    if (coordinates[a] != g.At(x, y) || indices[offset] != base ||
                        !((indices[offset+1] == a && indices[offset+2] == c) ||
                          (indices[offset+1] == c && indices[offset+2] == a))) ok = false;
                    ++k;
                });
                if (!ok) return {};
            }
            return g;
        }
        // Each cell must have exactly two triangles, the two missing corners
        // being diagonally opposite. Keep each authored diagonal and winding.
        g.m_Diagonals.resize(w * h);
        for (std::size_t i = 0; i < indices.size(); i += 3)
        {
            const auto a = coordinates[indices[i]], b = coordinates[indices[i+1]], c = coordinates[indices[i+2]];
            const int stride = static_cast<int>(w + 1);
            const int ax = a % stride, ay = a / stride, bx = b % stride, by = b / stride, cx = c % stride, cy = c / stride;
            const int x = std::min({ax,bx,cx}), y = std::min({ay,by,cy});
            if (std::max({ax,bx,cx}) != x + 1 || std::max({ay,by,cy}) != y + 1) return {};
            const auto winding = (bx-ax)*(cy-ay)-(by-ay)*(cx-ax);
            if (i == 0) g.m_Reverse = winding < 0;
            if (winding == 0 || (winding < 0) != g.m_Reverse) return {};
            const auto bit = [](int dx, int dy) { return 1u << (dx + dy * 2); };
            const auto omitted = 15u ^ (bit(ax-x,ay-y) | bit(bx-x,by-y) | bit(cx-x,cy-y));
            auto& mask = g.m_Diagonals[y * w + x];
            if (mask & omitted) return {};
            mask |= static_cast<std::uint8_t>(omitted);
        }
        for (auto mask : g.m_Diagonals)
            if (mask != 6 && mask != 9) return {};
        return g;
    }
}
