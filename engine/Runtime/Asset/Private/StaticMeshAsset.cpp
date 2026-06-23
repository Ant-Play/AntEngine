#include "StaticMeshAsset.h"

#include <cmath>
#include <limits>
#include <utility>

namespace Ant::Asset
{
    MeshValidationResult MeshValidationResult::Success()
    {
        return MeshValidationResult();
    }

    MeshValidationResult MeshValidationResult::Failure(std::string message)
    {
        MeshValidationResult result;
        result.m_bValid = false;
        result.m_ErrorMessage = std::move(message);
        return result;
    }

    bool MeshValidationResult::IsValid() const noexcept
    {
        return m_bValid;
    }

    const std::string& MeshValidationResult::GetErrorMessage() const noexcept
    {
        return m_ErrorMessage;
    }

    StaticMeshAsset::StaticMeshAsset(std::vector<StaticMeshVertex> vertices, std::vector<std::uint32_t> indices)
        : m_Vertices(std::move(vertices))
        , m_Indices(std::move(indices))
    {
    }

    const std::vector<StaticMeshVertex>& StaticMeshAsset::GetVertices() const noexcept
    {
        return m_Vertices;
    }

    const std::vector<std::uint32_t>& StaticMeshAsset::GetIndices() const noexcept
    {
        return m_Indices;
    }

    std::size_t StaticMeshAsset::GetVertexCount() const noexcept
    {
        return m_Vertices.size();
    }

    std::size_t StaticMeshAsset::GetIndexCount() const noexcept
    {
        return m_Indices.size();
    }

    MeshValidationResult StaticMeshAsset::Validate() const
    {
        if (m_Vertices.empty())
        {
            return MeshValidationResult::Failure("StaticMeshAsset requires at least one vertex.");
        }

        if (m_Indices.empty())
        {
            return MeshValidationResult::Failure("StaticMeshAsset requires at least one triangle index.");
        }

        if ((m_Indices.size() % 3) != 0)
        {
            return MeshValidationResult::Failure("StaticMeshAsset index buffer must describe a triangle list.");
        }

        for (std::size_t vertexIndex = 0; vertexIndex < m_Vertices.size(); ++vertexIndex)
        {
            const Ant::Math::Vector3& position = m_Vertices[vertexIndex].m_Position;
            if (!std::isfinite(position.X()) || !std::isfinite(position.Y()) || !std::isfinite(position.Z()))
            {
                return MeshValidationResult::Failure("StaticMeshAsset vertex position is not finite.");
            }
        }

        if (m_Vertices.size() > static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max()))
        {
            return MeshValidationResult::Failure("StaticMeshAsset has too many vertices for uint32 indices.");
        }

        for (std::size_t indexPosition = 0; indexPosition < m_Indices.size(); ++indexPosition)
        {
            if (m_Indices[indexPosition] >= m_Vertices.size())
            {
                return MeshValidationResult::Failure("StaticMeshAsset index is out of range for its vertices.");
            }
        }

        return MeshValidationResult::Success();
    }
}
