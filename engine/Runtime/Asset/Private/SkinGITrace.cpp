#include "SkinGITrace.h"

#include "StaticMeshAsset.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <tuple>
#include <unordered_map>
#include <unordered_set>

namespace Ant::Asset
{
    namespace
    {
        using Ant::Math::Vector3;
        constexpr auto Unmapped = std::numeric_limits<std::uint32_t>::max();
        constexpr std::size_t MaxLeafTriangles = 4;

        struct Cell final
        {
            std::array<std::int64_t, 3> m_Position;
            std::array<std::uint64_t, 4> m_Weights{};
            friend bool operator==(const Cell&, const Cell&) = default;
        };

        struct CellHash final
        {
            static void Add(std::uint64_t& hash, std::uint64_t value) noexcept
            {
                hash = (hash ^ value) * 1099511628211ull;
            }

            template<class T>
            std::size_t operator()(const std::array<T, 3>& values) const noexcept
            {
                std::uint64_t hash = 14695981039346656037ull;
                for (const auto value : values) Add(hash, static_cast<std::uint64_t>(value));
                return static_cast<std::size_t>(hash);
            }

            std::size_t operator()(const Cell& cell) const noexcept
            {
                std::uint64_t hash = (*this)(cell.m_Position);
                for (const auto weight : cell.m_Weights) Add(hash, weight);
                return static_cast<std::size_t>(hash);
            }
        };

        Cell CellFor(Vector3 position, double size, const MeshSkinVertex* skin = nullptr)
        {
            const auto coordinate = [size](double value) {
                return static_cast<std::int64_t>(std::clamp(std::floor(value / size), -9e18, 9e18));
            };
            Cell cell{{coordinate(position.X()), coordinate(position.Y()), coordinate(position.Z())}};
            if (skin)
            {
                // Identical skin transforms make the bind weld distance a conservative posed bound.
                for (std::size_t i = 0; i < skin->m_Weights.size(); ++i)
                    if (skin->m_Weights[i] > 0)
                        cell.m_Weights[i] = (std::uint64_t{skin->m_Joints[i]} << 32) |
                            std::bit_cast<std::uint32_t>(skin->m_Weights[i]);
                std::ranges::sort(cell.m_Weights);
            }
            return cell;
        }

        struct Leaf final
        {
            MeshGITriangle m_Face;
            std::array<double, 3> m_Centroid;
            std::uint32_t m_Ordinal;
        };

        void BuildNodes(std::span<Leaf> leaves, std::uint32_t first,
            std::vector<MeshGITraceNode>& nodes, std::stop_token stop)
        {
            if (stop.stop_requested()) return;
            const auto index = nodes.size();
            nodes.emplace_back();
            if (leaves.size() <= MaxLeafTriangles)
            {
                // The split comparator is total, and leaves retain source encounter order.
                std::ranges::sort(leaves, {}, &Leaf::m_Ordinal);
                nodes[index].m_FirstTriangle = first;
                nodes[index].m_CountAndEscape = static_cast<std::uint32_t>(leaves.size()) << 28;
            }
            else
            {
                auto minimum = leaves.front().m_Centroid;
                auto maximum = minimum;
                for (std::size_t i = 1; i < leaves.size(); ++i)
                {
                    if ((i & 1023u) == 0 && stop.stop_requested()) return;
                    for (std::size_t axis = 0; axis < minimum.size(); ++axis)
                    {
                        minimum[axis] = std::min(minimum[axis], leaves[i].m_Centroid[axis]);
                        maximum[axis] = std::max(maximum[axis], leaves[i].m_Centroid[axis]);
                    }
                }
                const Vector3 extent{maximum[0] - minimum[0], maximum[1] - minimum[1], maximum[2] - minimum[2]};
                const std::size_t axis = extent.X() >= extent.Y() ? (extent.X() >= extent.Z() ? 0u : 2u)
                    : (extent.Y() >= extent.Z() ? 1u : 2u);
                const auto half = leaves.size() / 2;
                std::nth_element(leaves.begin(), leaves.begin() + half, leaves.end(), [axis](const Leaf& a, const Leaf& b) {
                    return std::tie(a.m_Centroid[axis], a.m_Ordinal) < std::tie(b.m_Centroid[axis], b.m_Ordinal);
                });
                BuildNodes(leaves.first(half), first, nodes, stop);
                BuildNodes(leaves.subspan(half), first + static_cast<std::uint32_t>(half), nodes, stop);
            }
            nodes[index].m_CountAndEscape |= static_cast<std::uint32_t>(nodes.size());
        }

        std::size_t SectionCount(const StaticMeshAsset& mesh)
        {
            return std::max<std::size_t>(1, mesh.GetSections().size());
        }

        double BindRadius(const StaticMeshAsset& mesh, std::stop_token stop)
        {
            if (mesh.GetSkinVertices().empty()) return 0;
            double radius = 0;
            const auto& vertices = mesh.GetVertices();
            for (std::size_t i = 0; i < vertices.size(); ++i)
            {
                if ((i & 1023u) == 0 && stop.stop_requested()) return 0;
                radius = std::max(radius, vertices[i].m_Position.LengthSquared());
            }
            return std::sqrt(radius);
        }

        Ant::SharedPtr<const MeshGIPrototype> BuildSection(const StaticMeshAsset& mesh,
            std::uint32_t section, double cellSize, double radius, std::stop_token stop)
        {
            if (stop.stop_requested()) return {};
            const auto& vertices = mesh.GetVertices();
            const auto& indices = mesh.GetIndices();
            const auto& sections = mesh.GetSections();
            const auto first = sections.empty() ? 0 : sections[section].m_FirstIndex;
            const auto count = sections.empty() ? indices.size() : sections[section].m_IndexCount;
            const auto position = [&](std::uint32_t id) { return vertices[id].m_Position; };
            auto result = Ant::MakeShared<MeshGIPrototype>();
            result->m_BindRadius = radius;
            result->m_ReferenceTriangles = count / 3;
            if (result->m_ReferenceTriangles > MeshGITraceEscapeMask)
                throw std::runtime_error("diffuse GI mesh exceeds the topology address range");
            std::vector<Leaf> leaves;
            leaves.reserve(count / 3);
            const auto add = [&](std::array<std::uint32_t, 3> face) {
                const auto center = (position(face[0]) + position(face[1]) + position(face[2])) / 3.0;
                leaves.push_back({{face, section}, {center.X(), center.Y(), center.Z()}, static_cast<std::uint32_t>(leaves.size())});
            };
            if (cellSize <= 0 || mesh.GetSkinVertices().empty())
            {
                for (std::size_t i = first; i < first + count; i += 3)
                {
                    if ((i & 1023u) == 0 && stop.stop_requested()) return {};
                    add({indices[i], indices[i + 1], indices[i + 2]});
                }
            }
            else
            {
                struct Occupancy final
                {
                    std::array<std::uint32_t, 3> m_Fallback{};
                    double m_TwiceArea = -1;
                    bool m_bCovered = false;
                };
                const auto& skins = mesh.GetSkinVertices();
                std::unordered_map<Cell, std::uint32_t, CellHash> representatives;
                std::unordered_set<std::array<std::uint32_t, 3>, CellHash> uniqueFaces;
                std::unordered_map<std::array<std::int64_t, 3>, std::size_t, CellHash> occupied;
                std::vector<Occupancy> occupancy;
                std::vector<std::uint32_t> remap(vertices.size(), Unmapped);
                const auto mapVertex = [&](std::uint32_t id) {
                    auto& mapped = remap[id];
                    if (mapped != Unmapped) return mapped;
                    mapped = representatives.try_emplace(CellFor(position(id), cellSize, &skins[id]), id).first->second;
                    result->m_BindError = std::max(result->m_BindError, (position(mapped) - position(id)).Length());
                    return mapped;
                };
                for (std::size_t i = first; i < first + count; i += 3)
                {
                    if ((i & 1023u) == 0 && stop.stop_requested()) return {};
                    const std::array original{indices[i], indices[i + 1], indices[i + 2]};
                    const auto [a, b, c] = original;
                    const auto area = (position(b) - position(a)).Cross(position(c) - position(a)).Length();
                    result->m_SourceArea += area * 0.5;
                    const auto cell = CellFor((position(a) + position(b) + position(c)) / 3.0, cellSize).m_Position;
                    const auto [areaCell, newCell] = occupied.try_emplace(cell, occupancy.size());
                    if (newCell) occupancy.emplace_back();
                    auto& patch = occupancy[areaCell->second];
                    const std::array welded{mapVertex(a), mapVertex(b), mapVertex(c)};
                    auto key = welded;
                    std::ranges::sort(key);
                    const auto weldedArea = (position(welded[1]) - position(welded[0]))
                        .Cross(position(welded[2]) - position(welded[0])).Length();
                    if (key[0] != key[1] && key[1] != key[2] && weldedArea > 1e-12)
                    {
                        if (uniqueFaces.insert(key).second)
                        {
                            add(welded);
                            result->m_RetainedArea += weldedArea * 0.5;
                        }
                        patch.m_bCovered = true;
                    }
                    else if (area > patch.m_TwiceArea)
                    {
                        patch.m_TwiceArea = area;
                        patch.m_Fallback = original;
                    }
                }
                // Keep one original triangle for a cell whose faces all collapsed.
                for (const auto& patch : occupancy)
                    if (!patch.m_bCovered && patch.m_TwiceArea > 1e-12)
                    {
                        add(patch.m_Fallback);
                        result->m_RetainedArea += patch.m_TwiceArea * 0.5;
                    }
            }
            if (leaves.empty()) return result;
            BuildNodes(leaves, 0, result->m_TopologyNodes, stop);
            if (stop.stop_requested()) return {};
            std::vector<std::uint32_t> remap(vertices.size(), Unmapped);
            result->m_Faces.reserve(leaves.size());
            result->m_AuthoredNormals.reserve(leaves.size());
            if (cellSize <= 0) result->m_MaskUVs.reserve(leaves.size());
            for (std::size_t i = 0; i < leaves.size(); ++i)
            {
                if ((i & 1023u) == 0 && stop.stop_requested()) return {};
                auto face = leaves[i].m_Face;
                const auto [a, b, c] = face.m_Vertices;
                result->m_AuthoredNormals.push_back(vertices[a].m_Normal + vertices[b].m_Normal + vertices[c].m_Normal);
                if (cellSize <= 0)
                {
                    const auto uvA = vertices[a].m_UV, uvB = vertices[b].m_UV, uvC = vertices[c].m_UV;
                    face.m_MaskUV = static_cast<std::uint32_t>(result->m_MaskUVs.size());
                    result->m_MaskUVs.push_back({{static_cast<float>(uvA.X()), static_cast<float>(uvA.Y()),
                        static_cast<float>(uvB.X() - uvA.X()), static_cast<float>(uvB.Y() - uvA.Y())},
                        {static_cast<float>(uvC.X() - uvA.X()), static_cast<float>(uvC.Y() - uvA.Y())}});
                }
                for (auto& index : face.m_Vertices)
                {
                    if (remap[index] == Unmapped)
                    {
                        remap[index] = static_cast<std::uint32_t>(result->m_SourceVertices.size());
                        result->m_SourceVertices.push_back(index);
                    }
                    index = remap[index];
                }
                result->m_Faces.push_back(face);
            }
            return result;
        }

        void AppendSections(MeshGIPrototype& result, std::span<const Ant::SharedPtr<const MeshGIPrototype>> sections)
        {
            if (sections.size() > 1)
            {
                const auto branch = result.m_TopologyNodes.size();
                result.m_TopologyNodes.emplace_back();
                const auto half = sections.size() / 2;
                AppendSections(result, sections.first(half));
                AppendSections(result, sections.subspan(half));
                result.m_TopologyNodes[branch].m_CountAndEscape = static_cast<std::uint32_t>(result.m_TopologyNodes.size());
                return;
            }
            const auto& section = *sections.front();
            const auto firstNode = static_cast<std::uint32_t>(result.m_TopologyNodes.size());
            const auto firstTriangle = static_cast<std::uint32_t>(result.m_Faces.size());
            const auto firstVertex = static_cast<std::uint32_t>(result.m_SourceVertices.size());
            const auto firstMaskUV = static_cast<std::uint32_t>(result.m_MaskUVs.size());
            for (auto node : section.m_TopologyNodes)
            {
                node.m_FirstTriangle += firstTriangle;
                node.m_CountAndEscape += firstNode;
                result.m_TopologyNodes.push_back(node);
            }
            for (auto face : section.m_Faces)
            {
                for (auto& index : face.m_Vertices) index += firstVertex;
                if (face.m_MaskUV != MeshGITriangle::NoMaskUV) face.m_MaskUV += firstMaskUV;
                result.m_Faces.push_back(face);
            }
            result.m_SourceVertices.insert(result.m_SourceVertices.end(), section.m_SourceVertices.begin(), section.m_SourceVertices.end());
            result.m_AuthoredNormals.insert(result.m_AuthoredNormals.end(), section.m_AuthoredNormals.begin(), section.m_AuthoredNormals.end());
            result.m_MaskUVs.insert(result.m_MaskUVs.end(), section.m_MaskUVs.begin(), section.m_MaskUVs.end());
        }
    }

    float EffectiveSkinGICell(float cell) noexcept
    {
        return std::isfinite(cell) ? std::clamp(cell, 0.0f, 0.10f) : 0.025f;
    }

    Ant::SharedPtr<const SkinGITraceData> PrepareSkinGITrace(const StaticMeshAsset& mesh,
        float cellSize, std::stop_token stop)
    {
        if (mesh.GetSkinVertices().empty() || stop.stop_requested() || !mesh.Validate().IsValid()) return {};
        auto data = Ant::MakeShared<SkinGITraceData>();
        data->m_CellSize = EffectiveSkinGICell(cellSize);
        const auto radius = BindRadius(mesh, stop);
        const auto sections = SectionCount(mesh);
        data->m_Sections.reserve(sections);
        for (std::uint32_t i = 0; i < sections; ++i)
        {
            auto exact = BuildSection(mesh, i, 0, radius, stop);
            if (!exact) return {};
            auto opaque = data->m_CellSize > 0 ? BuildSection(mesh, i, data->m_CellSize, radius, stop) : exact;
            if (!opaque) return {};
            data->m_Sections.push_back({std::move(exact), std::move(opaque)});
        }
        if (stop.stop_requested()) return {};
        return data;
    }

    void StaticMeshAsset::PrepareVerifiedSkinGITrace(float cellSize, std::stop_token stop)
    {
        m_SkinGITrace = PrepareSkinGITrace(*this, cellSize, stop);
    }

    Ant::SharedPtr<const MeshGIPrototype> ResolveMeshGIPrototype(const StaticMeshAsset& mesh,
        std::span<const MeshGISectionPolicy> policies, float cellSize, bool& usedPrepared)
    {
        if (policies.size() != SectionCount(mesh))
            throw std::invalid_argument("diffuse GI policy must cover the mesh's material sections");
        const auto& prepared = mesh.GetPreparedSkinGITrace();
        const bool matchingCell = prepared && prepared->m_CellSize == cellSize;
        bool selectedPrepared = false, fallback = false;
        std::vector<Ant::SharedPtr<const MeshGIPrototype>> sections;
        sections.reserve(policies.size());
        auto result = Ant::MakeShared<MeshGIPrototype>();
        std::size_t faces = 0, nodes = 0, vertices = 0, maskUVs = 0;
        for (std::uint32_t i = 0; i < policies.size(); ++i)
        {
            const auto policy = policies[i];
            if (policy == MeshGISectionPolicy::Excluded) continue;
            const bool exact = policy == MeshGISectionPolicy::Exact || cellSize <= 0;
            Ant::SharedPtr<const MeshGIPrototype> section;
            if (prepared && (matchingCell || exact))
            {
                section = exact ? prepared->m_Sections[i].m_Exact : prepared->m_Sections[i].m_Opaque;
                selectedPrepared = true;
            }
            else
            {
                if (!fallback) result->m_BindRadius = BindRadius(mesh, {});
                fallback = true;
                section = BuildSection(mesh, i, exact ? 0 : cellSize, result->m_BindRadius, {});
            }
            result->m_BindRadius = std::max(result->m_BindRadius, section->m_BindRadius);
            result->m_BindError = std::max(result->m_BindError, section->m_BindError);
            result->m_SourceArea += section->m_SourceArea;
            result->m_RetainedArea += section->m_RetainedArea;
            result->m_ReferenceTriangles += section->m_ReferenceTriangles;
            if (section->m_Faces.empty()) continue;
            faces += section->m_Faces.size();
            nodes += section->m_TopologyNodes.size();
            vertices += section->m_SourceVertices.size();
            maskUVs += section->m_MaskUVs.size();
            sections.push_back(std::move(section));
        }
        usedPrepared = selectedPrepared && !fallback;
        if (sections.empty()) return result;
        if (sections.size() == 1 && result->m_ReferenceTriangles == sections[0]->m_ReferenceTriangles) return sections[0];
        nodes += sections.size() - 1;
        if (nodes > MeshGITraceEscapeMask || vertices > Unmapped || faces > Unmapped)
            throw std::runtime_error("diffuse GI mesh exceeds the combined topology address range");
        result->m_Faces.reserve(faces);
        result->m_TopologyNodes.reserve(nodes);
        result->m_SourceVertices.reserve(vertices);
        result->m_AuthoredNormals.reserve(faces);
        result->m_MaskUVs.reserve(maskUVs);
        AppendSections(*result, sections);
        return result;
    }
}
