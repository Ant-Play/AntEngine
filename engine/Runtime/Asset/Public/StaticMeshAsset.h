#pragma once

#include "AssetReference.h"
#include "Math/Bounds.h"
#include "MeshSkin.h"
#include "Templates/SharedPtr.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stop_token>
#include <string>
#include <vector>

namespace Ant::Game { class PackageAssetStream; }

namespace Ant::Asset
{
    struct SkinGITraceData;

    inline constexpr std::size_t MaxNativeMeshVertices = 32'000'000;
    inline constexpr std::size_t MaxNativeMeshIndices = 48'000'000;

    class MeshValidationResult
    {
    public:
        static MeshValidationResult Success();
        static MeshValidationResult Failure(std::string message);

        bool IsValid() const noexcept;
        const std::string& GetErrorMessage() const noexcept;

    private:
        bool m_bValid = true;
        std::string m_ErrorMessage;
    };

    struct StaticMeshVertex
    {
        Ant::Math::Vector3 m_Position;
        Ant::Math::Vector2 m_UV = Ant::Math::Vector2::Zero();
        Ant::Math::Vector3 m_Normal = Ant::Math::Vector3::UpVector();
        Ant::Math::Vector4 m_Tangent{1, 0, 0, 0};
    };

    struct StaticMeshSection final
    {
        std::uint32_t m_FirstIndex = 0;
        std::uint32_t m_IndexCount = 0;
        AssetReference m_Material;
    };

    class StaticMeshAsset
    {
    public:
        StaticMeshAsset() = default;
        StaticMeshAsset(
            std::vector<StaticMeshVertex> vertices,
            std::vector<std::uint32_t> indices,
            std::vector<StaticMeshSection> sections = {},
            std::vector<MeshSkinVertex> skinVertices = {},
            MeshSkeleton skeleton = {});

        const std::vector<StaticMeshVertex>& GetVertices() const noexcept;
        const std::vector<std::uint32_t>& GetIndices() const noexcept;
        const std::vector<StaticMeshSection>& GetSections() const noexcept;
        const std::vector<MeshSkinVertex>& GetSkinVertices() const noexcept;
        const MeshSkeleton* GetSkeleton() const noexcept;
        [[nodiscard]] std::optional<MeshSkinPose> EvaluateSkinPose(
            std::size_t clipA, double timeA,
            std::size_t clipB, double timeB, double blend, const PoseControls& controls = {}) const;
        [[nodiscard]] Ant::Math::Vector3 EvaluateSkinnedPosition(
            std::size_t vertex, const MeshSkinPose& pose) const noexcept;
        std::size_t GetVertexCount() const noexcept;
        std::size_t GetIndexCount() const noexcept;

        MeshValidationResult Validate() const;
        // Render bounds are prepared together with validation for float-representable vertices.
        [[nodiscard]] bool CanPackRenderVertices() const noexcept { return !m_Vertices.empty() && m_bCanPackRenderVertices; }
        [[nodiscard]] const Ant::Math::Bounds& GetLocalBounds() const noexcept { return m_LocalBounds; }
        // Only populated for a verified complete, unskinned height grid or its resident fan cut.
        [[nodiscard]] const auto& GetReliefCorners() const noexcept { return m_ReliefCorners; }
        [[nodiscard]] const Ant::SharedPtr<const SkinGITraceData>& GetPreparedSkinGITrace() const noexcept
        {
            return m_SkinGITrace;
        }

    private:
        friend class Ant::Game::PackageAssetStream;
        void PrepareVerifiedSkinGITrace(float cellSize, std::stop_token stop);
        MeshValidationResult InspectGeometry();

        std::vector<StaticMeshVertex> m_Vertices;
        std::vector<std::uint32_t> m_Indices;
        std::vector<StaticMeshSection> m_Sections;
        std::vector<MeshSkinVertex> m_SkinVertices;
        MeshSkeleton m_Skeleton;
        std::vector<std::optional<Ant::Math::Box>> m_JointBindBounds;
        double m_MaxBindPositionMagnitude = 1;
        double m_MaxSkinWeightError = 0;
        MeshValidationResult m_Validation;
        Ant::Math::Bounds m_LocalBounds;
        std::optional<std::array<std::uint32_t, 4>> m_ReliefCorners;
        bool m_bCanPackRenderVertices = false;
        Ant::SharedPtr<const SkinGITraceData> m_SkinGITrace;
    };
}
