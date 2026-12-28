#include "VirtualGeometryCook.h"
#include "ReliefGrid.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <map>
#include <ranges>
#include <set>
#include <stdexcept>
#include <unordered_map>
#include <utility>

namespace Ant::Asset
{
    namespace
    {
        using Index = std::uint32_t;
        using Triangle = std::array<Index, 3>;
        using Edge = std::pair<Index, Index>;
        using Ant::Math::Vector3;
        constexpr auto InvalidIndex = std::numeric_limits<Index>::max();

        struct BuildTriangle
        {
            Triangle m_Vertices;
            std::array<double, 3> m_Center;
            Index m_SourceIndex;
        };

        struct Patch
        {
            std::vector<StaticMeshVertex> m_Vertices;
            std::vector<Index> m_SourceVertices;
            std::vector<Triangle> m_Triangles;
            std::vector<bool> m_Locked;
            std::vector<double> m_Displacement;
            double m_MaxError = 0;
        };

        struct Snapshot
        {
            std::vector<StaticMeshVertex> m_Vertices;
            std::vector<Index> m_SourceVertices;
            std::vector<Index> m_Indices;
            float m_Error = 0;
        };

        std::array<double, 3> Components(Vector3 value)
        {
            return {value.X(), value.Y(), value.Z()};
        }

        Edge OrderedEdge(Index a, Index b)
        {
            return {std::min(a, b), std::max(a, b)};
        }

        auto CountEdges(const std::vector<Triangle>& triangles)
        {
            std::map<Edge, unsigned> result;
            for (const auto& tri : triangles)
                for (unsigned i = 0; i < 3; ++i)
                    ++result[OrderedEdge(tri[i], tri[(i + 1) % 3])];
            return result;
        }

        Patch MakePatch(std::span<const BuildTriangle> triangles, const std::vector<StaticMeshVertex>& source)
        {
            Patch patch;
            std::unordered_map<Index, Index> remap;
            remap.reserve(triangles.size());
            patch.m_Triangles.reserve(triangles.size());
            for (const auto& triangle : triangles)
            {
                Triangle local{};
                for (std::size_t k = 0; k < 3; ++k)
                {
                    const auto [it, inserted] = remap.try_emplace(
                        triangle.m_Vertices[k], static_cast<Index>(patch.m_Vertices.size()));
                    if (inserted)
                    {
                        patch.m_Vertices.push_back(source[triangle.m_Vertices[k]]);
                        patch.m_SourceVertices.push_back(triangle.m_Vertices[k]);
                    }
                    local[k] = it->second;
                }
                patch.m_Triangles.push_back(local);
            }
            patch.m_Locked.resize(patch.m_Vertices.size());
            patch.m_Displacement.resize(patch.m_Vertices.size());
            // This includes open edges, split UV/normal seams and edges shared by patches or sections.
            for (const auto& [edge, count] : CountEdges(patch.m_Triangles))
                if (count != 2)
                    patch.m_Locked[edge.first] = patch.m_Locked[edge.second] = true;
            return patch;
        }

        Snapshot Compact(const Patch& patch)
        {
            Snapshot result;
            std::vector<Index> remap(patch.m_Vertices.size(), InvalidIndex);
            result.m_Indices.reserve(patch.m_Triangles.size() * 3);
            for (const auto& triangle : patch.m_Triangles)
            {
                for (auto index : triangle)
                {
                    if (remap[index] == InvalidIndex)
                    {
                        remap[index] = static_cast<Index>(result.m_Vertices.size());
                        result.m_Vertices.push_back(patch.m_Vertices[index]);
                        result.m_SourceVertices.push_back(patch.m_SourceVertices[index]);
                    }
                    result.m_Indices.push_back(remap[index]);
                }
            }
            result.m_Error = static_cast<float>(patch.m_MaxError);
            if (static_cast<double>(result.m_Error) < patch.m_MaxError)
                result.m_Error = std::nextafter(result.m_Error, std::numeric_limits<float>::infinity());
            return result;
        }

        bool Contains(const Triangle& triangle, Index vertex)
        {
            return std::ranges::find(triangle, vertex) != triangle.end();
        }

        Vector3 FaceNormal(const Patch& patch, const Triangle& tri)
        {
            const auto first = patch.m_Vertices[tri[0]].m_Position;
            return (patch.m_Vertices[tri[1]].m_Position - first).Cross(patch.m_Vertices[tri[2]].m_Position - first);
        }

        Triangle SortedTriangle(Triangle triangle)
        {
            std::ranges::sort(triangle);
            return triangle;
        }

        bool CanCollapse(const Patch& patch, const std::vector<std::vector<Index>>& faces,
            const std::vector<std::vector<Index>>& neighbors, const std::set<Triangle>& live, Index from, Index to)
        {
            // The link condition prevents merging disjoint fans or changing local topology.
            // The caller has established that exactly two faces share the contracted edge.
            std::array<Index, 3> common{};
            std::size_t commonCount = 0;
            for (auto vertex : neighbors[from])
            {
                if (!std::ranges::binary_search(neighbors[to], vertex))
                    continue;
                common[commonCount++] = vertex;
                if (commonCount == common.size())
                    return false;
            }
            if (commonCount != 2)
                return false;

            std::array<bool, 2> opposite{};
            std::set<Triangle> touched;
            for (auto face : faces[from])
            {
                const auto& triangle = patch.m_Triangles[face];
                if (Contains(triangle, to))
                {
                    for (std::size_t i = 0; i < opposite.size(); ++i)
                        opposite[i] = opposite[i] || Contains(triangle, common[i]);
                    continue;
                }
                auto replacement = triangle;
                std::ranges::replace(replacement, from, to);
                const auto key = SortedTriangle(replacement);
                if (live.contains(key) || !touched.insert(key).second)
                    return false;
                const auto before = FaceNormal(patch, triangle);
                const auto after = FaceNormal(patch, replacement);
                const double alignment = before.Dot(after);
                if (alignment <= 0)
                    return false;
            }
            return opposite[0] && opposite[1];
        }

        bool Simplify(Patch& patch, std::size_t target)
        {
            struct Candidate { double m_Score; double m_Error; Index m_From; Index m_To; };
            std::vector<Candidate> candidates;
            const auto vertexCount = patch.m_Vertices.size();
            std::vector<std::vector<Index>> neighbors(vertexCount);
            for (const auto& [edge, count] : CountEdges(patch.m_Triangles))
            {
                neighbors[edge.first].push_back(edge.second);
                neighbors[edge.second].push_back(edge.first);
                if (count != 2 || edge.first == edge.second)
                    continue;
                const auto consider = [&](Index from, Index to) {
                    if (patch.m_Locked[from])
                        return;
                    const auto& a = patch.m_Vertices[from];
                    const auto& b = patch.m_Vertices[to];
                    const auto distance = (a.m_Position - b.m_Position).Length();
                    const auto normalPenalty = std::clamp(1.0 - a.m_Normal.Dot(b.m_Normal), 0.0, 2.0);
                    const double error = patch.m_Displacement[from] + distance;
                    candidates.push_back({error + distance * normalPenalty, error, from, to});
                };
                consider(edge.first, edge.second);
                consider(edge.second, edge.first);
            }
            if (candidates.empty())
                return false;

            for (auto& adjacent : neighbors)
                std::ranges::sort(adjacent);
            std::vector<std::vector<Index>> faces(vertexCount);
            std::set<Triangle> live;
            for (Index face = 0; face < patch.m_Triangles.size(); ++face)
            {
                const auto& triangle = patch.m_Triangles[face];
                for (auto vertex : triangle)
                    faces[vertex].push_back(face);
                live.insert(SortedTriangle(triangle));
            }

            std::stable_sort(candidates.begin(), candidates.end(),
                [](const Candidate& a, const Candidate& b) { return a.m_Score < b.m_Score; });
            std::vector<bool> touched(vertexCount);
            std::vector<Index> parent(vertexCount, InvalidIndex);
            auto remaining = patch.m_Triangles.size();
            for (const auto& candidate : candidates)
            {
                if (remaining <= target || remaining <= 2)
                    break;
                const auto from = candidate.m_From;
                const auto to = candidate.m_To;
                if (touched[from] || touched[to] || !CanCollapse(patch, faces, neighbors, live, from, to))
                    continue;
                parent[from] = to;
                remaining -= 2;
                patch.m_Displacement[to] = std::max(patch.m_Displacement[to], candidate.m_Error);
                patch.m_MaxError = std::max(patch.m_MaxError, candidate.m_Error);
                // Contract disjoint triangle fans against the same adjacency snapshot.
                for (auto vertex : {from, to})
                    for (auto adjacent : neighbors[vertex])
                        touched[adjacent] = true;
            }
            if (remaining == patch.m_Triangles.size())
                return false;
            auto output = patch.m_Triangles.begin();
            for (auto triangle : patch.m_Triangles)
            {
                bool replaced = false;
                for (auto& vertex : triangle)
                    if (parent[vertex] != InvalidIndex)
                    {
                        vertex = parent[vertex];
                        replaced = true;
                    }
                if (!replaced || (triangle[0] != triangle[1] && triangle[1] != triangle[2] && triangle[0] != triangle[2]))
                    *output++ = triangle;
            }
            patch.m_Triangles.erase(output, patch.m_Triangles.end());
            return true;
        }

        std::string PackPage(const Snapshot& snapshot)
        {
            std::string payload;
            payload.reserve((snapshot.m_Vertices.size() * VirtualVertexFloatCount +
                snapshot.m_Indices.size()) * 4);
            for (const auto& vertex : snapshot.m_Vertices)
            {
                const auto& p = vertex.m_Position;
                const auto& t = vertex.m_Tangent;
                const auto& uv = vertex.m_UV;
                const auto& n = vertex.m_Normal;
                for (const auto v : {p.X(), p.Y(), p.Z(), uv.X(), uv.Y(), n.X(), n.Y(), n.Z(), t.X(), t.Y(), t.Z(), t.W()})
                {
                    const auto value = static_cast<float>(v);
                    if (!std::isfinite(value))
                        throw std::runtime_error("virtual geometry vertex is outside the runtime float range");
                    WriteVirtualUInt(payload, std::bit_cast<std::uint32_t>(value));
                }
            }
            for (auto value : snapshot.m_Indices)
                WriteVirtualUInt(payload, value);
            return payload;
        }

        void AppendFallback(const Snapshot& snapshot, std::vector<StaticMeshVertex>& vertices,
            std::vector<Index>& indices, std::vector<Index>& sourceVertices)
        {
            if (snapshot.m_Vertices.size() > std::numeric_limits<Index>::max() - vertices.size() ||
                snapshot.m_Indices.size() > std::numeric_limits<Index>::max() - indices.size())
                throw std::runtime_error("virtual geometry fallback exceeds the mesh index range");
            const auto base = static_cast<Index>(vertices.size());
            vertices.insert(vertices.end(), snapshot.m_Vertices.begin(), snapshot.m_Vertices.end());
            sourceVertices.insert(sourceVertices.end(), snapshot.m_SourceVertices.begin(), snapshot.m_SourceVertices.end());
            for (auto index : snapshot.m_Indices)
                indices.push_back(base + index);
        }

        // Retain every edge sample at all hierarchy levels. The local Z range
        // bounds the distance between the two piecewise-linear surfaces at every XY.
        // Unlike edge travel it does not charge tangential movement as relief depth.
        StaticMeshAsset BuildRelief(const StaticMeshAsset& mesh, const Relief::Grid& g,
            VirtualAssetIndex& index, std::string& pages, std::stop_token stop)
        {
            using namespace Relief;
            static_assert(W * H * 2 == VirtualClusterTriangles);
            const auto& source = mesh.GetVertices();
            std::vector<StaticMeshVertex> vertices;
            std::vector<Index> indices, fallback(g.m_Points.size(), Missing);
            const auto triangle = [&](auto& out, Id a, Id b, Id c) {
                out.push_back(a);
                out.push_back(g.m_Reverse ? c : b);
                out.push_back(g.m_Reverse ? b : c);
            };
            const auto leaf = [&](Id x, Id y) {
                VirtualGeometryCluster cluster;
                cluster.m_Min.fill(std::numeric_limits<float>::infinity());
                cluster.m_Max.fill(-std::numeric_limits<float>::infinity());
                Snapshot detail, base;
                double low = source[g.Vertex(x,y)].m_Position.Z(), high = low;
                for (Id j = 0; j <= H; ++j)
                    for (Id i = 0; i <= W; ++i)
                    {
                        const auto& v = source[g.Vertex(x+i, y+j)];
                        detail.m_Vertices.push_back(v);
                        const auto p = Components(v.m_Position);
                        low = std::min(low, p[2]);
                        high = std::max(high, p[2]);
                        for (int k = 0; k < 3; ++k)
                        {
                            cluster.m_Min[k] = std::min(cluster.m_Min[k], static_cast<float>(p[k]));
                            cluster.m_Max[k] = std::max(cluster.m_Max[k], static_cast<float>(p[k]));
                        }
                        if (i == W || j == H) continue;
                        const Id a = j * (W+1) + i, b = a+1, d = a+W+1, c = d+1;
                        if (g.m_Diagonals[(y+j)*g.m_Width + x+i] == 6)
                        {
                            triangle(detail.m_Indices, a,b,c);
                            triangle(detail.m_Indices, a,c,d);
                        }
                        else
                        {
                            triangle(detail.m_Indices, a,b,d);
                            triangle(detail.m_Indices, b,c,d);
                        }
                    }
                const Id start = static_cast<Id>(vertices.size());
                const auto append = [&](Id u, Id v) {
                    fallback[g.At(u,v)] = static_cast<Id>(vertices.size());
                    vertices.push_back(source[g.Vertex(u,v)]);
                    base.m_Vertices.push_back(vertices.back());
                };
                append(x+W/2, y+H/2);
                Perimeter(x,y,W,H,append);
                for (Id i = 0; i < Ring; ++i)
                    triangle(base.m_Indices,0,i+1,(i+1)%Ring+1);
                for (auto local : base.m_Indices) indices.push_back(start+local);
                base.m_Error = std::nextafter(static_cast<float>(high-low), std::numeric_limits<float>::infinity());
                for (const auto* lod : {&base,&detail})
                    cluster.m_Lods.push_back({WriteVirtualPage(index, pages, PackPage(*lod)),
                        static_cast<Id>(lod->m_Vertices.size()), static_cast<Id>(lod->m_Indices.size()), lod->m_Error});
                index.m_GeometryClusters.push_back(std::move(cluster));
                return std::pair{low, high};
            };
            // Emit postorder quadtrees, using only vertex addresses within the
            // current subtree (adjacent leaves have distinct resident copies).
            const auto visit = [&](auto& self, Id x, Id y, Id size, Id level) -> std::pair<double,double> {
                if (stop.stop_requested()) throw std::runtime_error("virtual geometry build was canceled");
                if (size == 1) return leaf(x,y);
                const auto first = static_cast<Id>(index.m_GeometryClusters.size());
                auto low = std::numeric_limits<double>::infinity(), high = -low;
                for (Id j = 0; j < 2; ++j)
                    for (Id i = 0; i < 2; ++i)
                    {
                        const auto range = self(self,x+i*W*(size/2),y+j*H*(size/2),size/2,level-1);
                        low = std::min(low,range.first);
                        high = std::max(high,range.second);
                    }
                auto& out = index.m_GeometryGroupIndices;
                const auto start = static_cast<Id>(out.size());
                const auto center = fallback[g.At(x+W*size/2, y+H*size/2)];
                Id prev = fallback[g.At(x,y+1)];
                Perimeter(x,y,W*size,H*size,[&](Id u, Id v) {
                    const auto current = fallback[g.At(u,v)];
                    triangle(out,center,prev,current);
                    prev = current;
                });
                index.m_GeometryGroups.push_back({first,size*size,start,static_cast<Id>(out.size())-start,
                    std::nextafter(static_cast<float>(high-low), std::numeric_limits<float>::infinity()), level});
                return {low, high};
            };
            const Id nx = g.m_Width/W, ny = g.m_Height/H;
            const Id level = std::min<Id>(std::countr_zero(nx | ny), VirtualGeometryGroupLevels);
            const Id block = 1u << level;
            for (Id y = 0; y < ny; y += block)
                for (Id x = 0; x < nx; x += block)
                    visit(visit, x*W, y*H, block, level);
            auto sections = mesh.GetSections();
            sections.front().m_IndexCount = static_cast<Id>(indices.size());
            return StaticMeshAsset(std::move(vertices),std::move(indices),std::move(sections));
        }

        struct CutRange
        {
            Index m_FirstIndex, m_IndexCount;
            bool m_bGroup;
        };

        struct GroupCut
        {
            std::vector<CutRange> m_Ranges;
            std::size_t m_IndexCount = 0;
            float m_Error = 0;
            std::uint32_t m_Level = 0;
        };

        constexpr std::size_t MaximumParentInputIndices = 8192 * 3;

        GroupCut JoinCuts(GroupCut left, GroupCut right)
        {
            left.m_IndexCount += right.m_IndexCount;
            left.m_Error = std::max(left.m_Error, right.m_Error);
            left.m_Level = std::max(left.m_Level, right.m_Level);
            if (left.m_IndexCount > MaximumParentInputIndices)
                left.m_Ranges.clear();
            else
                left.m_Ranges.insert(left.m_Ranges.end(), right.m_Ranges.begin(), right.m_Ranges.end());
            return left;
        }

        GroupCut ReduceGroup(GroupCut children, VirtualAssetIndex& index, const std::vector<StaticMeshVertex>& source,
            std::span<const Index> fallbackIndices, std::span<const Index> fallbackSourceVertices,
            Index firstCluster, Index clusterCount, std::stop_token stop)
        {
            if (clusterCount < 4 || children.m_Ranges.empty() || children.m_Level >= VirtualGeometryGroupLevels)
                return children;
            std::vector<BuildTriangle> triangles;
            triangles.reserve(children.m_IndexCount / 3);
            std::unordered_map<Index, Index> fallbackVertices;
            fallbackVertices.reserve(children.m_IndexCount / 3);
            for (const auto& range : children.m_Ranges)
            {
                const auto indices = (range.m_bGroup ? std::span<const Index>(index.m_GeometryGroupIndices) :
                    fallbackIndices).subspan(range.m_FirstIndex, range.m_IndexCount);
                for (std::size_t i = 0; i < indices.size(); i += 3)
                {
                    Triangle triangle{};
                    for (std::size_t corner = 0; corner < triangle.size(); ++corner)
                    {
                        const auto vertex = indices[i + corner];
                        triangle[corner] = fallbackSourceVertices[vertex];
                        fallbackVertices.try_emplace(triangle[corner], vertex);
                    }
                    triangles.push_back({triangle, {}, 0});
                }
            }

            auto patch = MakePatch(triangles, source);
            const auto target = (triangles.size() + 3) / 4;
            while (patch.m_Triangles.size() > target && Simplify(patch, target))
                if (stop.stop_requested())
                    throw std::runtime_error("virtual geometry build was canceled");
            if (patch.m_Triangles.size() * 4 > triangles.size() * 3)
                return children;

            const auto error = patch.m_MaxError + children.m_Error;
            auto roundedError = static_cast<float>(error);
            if (static_cast<double>(roundedError) < error)
                roundedError = std::nextafter(roundedError, std::numeric_limits<float>::infinity());
            if (!std::isfinite(roundedError))
                return children;
            const auto firstIndex = static_cast<Index>(index.m_GeometryGroupIndices.size());
            const auto count = static_cast<Index>(patch.m_Triangles.size() * 3);
            const auto level = children.m_Level + 1;
            index.m_GeometryGroups.push_back({firstCluster, clusterCount, firstIndex, count, roundedError, level});
            for (const auto& triangle : patch.m_Triangles)
                for (auto vertex : triangle)
                    index.m_GeometryGroupIndices.push_back(fallbackVertices.at(patch.m_SourceVertices[vertex]));
            return {{{firstIndex, count, true}}, count, roundedError, level};
        }

        std::size_t SplitTriangles(std::span<BuildTriangle> triangles, std::size_t capacity)
        {
            auto min = triangles.front().m_Center;
            auto max = min;
            for (const auto& triangle : triangles)
            {
                const auto& point = triangle.m_Center;
                for (unsigned axis = 0; axis < 3; ++axis)
                {
                    min[axis] = std::min(min[axis], point[axis]);
                    max[axis] = std::max(max[axis], point[axis]);
                }
            }
            unsigned axis = 0;
            for (unsigned a = 1; a < 3; ++a)
                if (max[a] - min[a] > max[axis] - min[axis])
                    axis = a;
            const auto partitions = (triangles.size() + capacity - 1) / capacity;
            const auto middle = (partitions / 2) * capacity;
            std::nth_element(triangles.begin(), triangles.begin() + middle, triangles.end(),
                [axis](const BuildTriangle& a, const BuildTriangle& b) {
                    if (a.m_Center[axis] != b.m_Center[axis])
                        return a.m_Center[axis] < b.m_Center[axis];
                    return a.m_SourceIndex < b.m_SourceIndex;
                });
            return middle;
        }

        template<class Visitor>
        void PartitionClusters(std::span<BuildTriangle> triangles, std::stop_token stop, const Visitor& visit)
        {
            if (stop.stop_requested())
                throw std::runtime_error("virtual geometry build was canceled");
            if (triangles.size() <= VirtualClusterTriangles)
            {
                std::ranges::sort(triangles, {}, &BuildTriangle::m_SourceIndex);
                visit(triangles);
                return;
            }
            const auto middle = SplitTriangles(triangles, VirtualClusterTriangles);
            PartitionClusters(triangles.first(middle), stop, visit);
            PartitionClusters(triangles.subspan(middle), stop, visit);
        }
    }

    StaticMeshAsset BuildVirtualGeometry(const StaticMeshAsset& mesh, VirtualAssetIndex& index,
        std::string& pages, std::stop_token stop)
    {
        const auto validation = mesh.Validate();
        if (!validation.IsValid())
            throw std::runtime_error(validation.GetErrorMessage());
        if (!mesh.GetSkinVertices().empty())
            throw std::runtime_error("virtual geometry requires a rigid static mesh");
        if (mesh.GetReliefCorners())
            if (const auto grid = Relief::Recognize(mesh, false))
                return BuildRelief(mesh, *grid, index, pages, stop);
        const auto& source = mesh.GetVertices();
        const auto& sourceIndices = mesh.GetIndices();
        std::vector<StaticMeshSection> sections = mesh.GetSections();
        const bool implicitSection = sections.empty();
        if (implicitSection)
            sections.push_back({0, static_cast<Index>(sourceIndices.size()), {}});

        std::vector<StaticMeshVertex> fallbackVertices;
        std::vector<Index> fallbackIndices;
        std::vector<Index> fallbackSourceVertices;
        for (std::size_t sectionIndex = 0; sectionIndex < sections.size(); ++sectionIndex)
        {
            auto& section = sections[sectionIndex];
            std::vector<BuildTriangle> triangles;
            triangles.reserve(section.m_IndexCount / 3);
            for (auto i = section.m_FirstIndex; i < section.m_FirstIndex + section.m_IndexCount; i += 3)
            {
                const Triangle triangle{sourceIndices[i], sourceIndices[i + 1], sourceIndices[i + 2]};
                const auto center = (source[triangle[0]].m_Position + source[triangle[1]].m_Position +
                    source[triangle[2]].m_Position) / 3.0;
                triangles.push_back({triangle, Components(center), i});
            }
            section.m_FirstIndex = static_cast<Index>(fallbackIndices.size());
            const auto buildLeaf = [&](std::span<const BuildTriangle> members) {
                auto patch = MakePatch(members, source);
                VirtualGeometryCluster cluster{.m_Section = static_cast<Index>(sectionIndex)};
                cluster.m_Min.fill(std::numeric_limits<float>::infinity());
                cluster.m_Max.fill(-std::numeric_limits<float>::infinity());
                for (const auto& vertex : patch.m_Vertices)
                {
                    const auto point = Components(vertex.m_Position);
                    for (unsigned axis = 0; axis < 3; ++axis)
                    {
                        cluster.m_Min[axis] = std::min(cluster.m_Min[axis], static_cast<float>(point[axis]));
                        cluster.m_Max[axis] = std::max(cluster.m_Max[axis], static_cast<float>(point[axis]));
                    }
                }

                std::vector<Snapshot> levels{Compact(patch)};
                for (const auto ratio : {0.70, 0.45, 0.25})
                {
                    const auto target = static_cast<std::size_t>(std::ceil(ratio * members.size()));
                    while (patch.m_Triangles.size() > target && Simplify(patch, target)) {}
                    if (patch.m_Triangles.size() * 3 < levels.back().m_Indices.size())
                        levels.push_back(Compact(patch));
                }

                for (const auto& lod : std::views::reverse(levels))
                    cluster.m_Lods.push_back({
                        WriteVirtualPage(index, pages, PackPage(lod)),
                        static_cast<Index>(lod.m_Vertices.size()),
                        static_cast<Index>(lod.m_Indices.size()),
                        lod.m_Error,
                    });
                AppendFallback(levels.back(), fallbackVertices, fallbackIndices, fallbackSourceVertices);
                index.m_GeometryClusters.push_back(std::move(cluster));
                return levels.back().m_Error;
            };
            constexpr std::size_t GroupTriangles = VirtualGeometryGroupClusters * VirtualClusterTriangles;
            const auto buildBranch = [&](auto& build, std::span<BuildTriangle> members) -> GroupCut {
                if (stop.stop_requested())
                    throw std::runtime_error("virtual geometry build was canceled");
                const auto firstCluster = static_cast<Index>(index.m_GeometryClusters.size());
                GroupCut children;
                if (members.size() <= GroupTriangles)
                {
                    const auto firstIndex = static_cast<Index>(fallbackIndices.size());
                    PartitionClusters(members, stop, [&](std::span<const BuildTriangle> leaf) {
                        children.m_Error = std::max(children.m_Error, buildLeaf(leaf));
                    });
                    const auto count = static_cast<Index>(fallbackIndices.size()) - firstIndex;
                    children.m_Ranges.push_back({firstIndex, count, false});
                    children.m_IndexCount = count;
                }
                else
                {
                    const auto middle = SplitTriangles(members, GroupTriangles);
                    auto left = build(build, members.first(middle));
                    auto right = build(build, members.subspan(middle));
                    children = JoinCuts(std::move(left), std::move(right));
                }
                const auto count = static_cast<Index>(index.m_GeometryClusters.size()) - firstCluster;
                return ReduceGroup(std::move(children), index, source, fallbackIndices, fallbackSourceVertices,
                    firstCluster, count, stop);
            };
            (void)buildBranch(buildBranch, triangles);
            section.m_IndexCount = static_cast<Index>(fallbackIndices.size()) - section.m_FirstIndex;
        }
        if (implicitSection)
            sections.clear();
        return StaticMeshAsset(std::move(fallbackVertices), std::move(fallbackIndices), std::move(sections));
    }
}
