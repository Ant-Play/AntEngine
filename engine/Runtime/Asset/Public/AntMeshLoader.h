#pragma once

#include "StaticMeshAsset.h"

#include <filesystem>
#include <istream>
#include <string>
#include <string_view>

namespace Ant::Asset
{
    inline constexpr int AntMeshBinaryVersion = 4;
    inline constexpr int AntMeshSkinBinaryVersion = 5;
    inline constexpr std::string_view AntMeshSkinBinaryHeader = "ANTMESH 5\n";
    inline constexpr std::string_view AntMeshBinaryHeader = "ANTMESH 4\n";
    inline constexpr std::size_t AntMeshBinaryVertexBytes = 12 * sizeof(double);

    [[nodiscard]] Ant::Result<std::string, std::string> SaveAntMesh(const StaticMeshAsset& mesh);
    [[nodiscard]] Ant::Result<std::string, std::string> SaveBinaryRigidAntMesh(const StaticMeshAsset& mesh);
    [[nodiscard]] Ant::Result<std::string, std::string> SaveCookedAntMesh(const StaticMeshAsset& mesh);
    class AntMeshLoadResult
    {
    public:
        static AntMeshLoadResult Success(StaticMeshAsset asset);
        static AntMeshLoadResult Failure(std::string message);

        bool IsValid() const noexcept;
        const std::string& GetErrorMessage() const noexcept;
        const StaticMeshAsset& GetAsset() const;
        StaticMeshAsset TakeAsset();

    private:
        StaticMeshAsset m_Asset;
        bool m_bValid = false;
        std::string m_ErrorMessage;
    };

    AntMeshLoadResult LoadAntMesh(std::istream& input);
    AntMeshLoadResult LoadAntMesh(const std::filesystem::path& path);
    AntMeshLoadResult LoadAntMeshBytes(std::string_view source);
}
