#pragma once

#include "AssetReference.h"
#include "MeshSkin.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace Ant::Asset
{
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
            std::size_t clipB, double timeB, double blend) const;
        [[nodiscard]] Ant::Math::Vector3 EvaluateSkinnedPosition(
            std::size_t vertex, const MeshSkinPose& pose) const noexcept;
        std::size_t GetVertexCount() const noexcept;
        std::size_t GetIndexCount() const noexcept;

        MeshValidationResult Validate() const;

    private:
        std::vector<StaticMeshVertex> m_Vertices;
        std::vector<std::uint32_t> m_Indices;
        std::vector<StaticMeshSection> m_Sections;
        std::vector<MeshSkinVertex> m_SkinVertices;
        MeshSkeleton m_Skeleton;
        std::vector<std::optional<Ant::Math::Box>> m_JointBindBounds;
        double m_MaxBindPositionMagnitude = 1;
        double m_MaxSkinWeightError = 0;
    };
}
