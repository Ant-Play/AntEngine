#pragma once

#include "Math/Vector.h"

#include <cstddef>
#include <cstdint>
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
    };

    class StaticMeshAsset
    {
    public:
        StaticMeshAsset() = default;
        StaticMeshAsset(std::vector<StaticMeshVertex> vertices, std::vector<std::uint32_t> indices);

        const std::vector<StaticMeshVertex>& GetVertices() const noexcept;
        const std::vector<std::uint32_t>& GetIndices() const noexcept;
        std::size_t GetVertexCount() const noexcept;
        std::size_t GetIndexCount() const noexcept;

        MeshValidationResult Validate() const;

    private:
        std::vector<StaticMeshVertex> m_Vertices;
        std::vector<std::uint32_t> m_Indices;
    };
}
