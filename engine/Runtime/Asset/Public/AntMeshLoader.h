#pragma once

#include "StaticMeshAsset.h"

#include <filesystem>
#include <istream>
#include <string>

namespace Ant::Asset
{
    class AntMeshLoadResult
    {
    public:
        static AntMeshLoadResult Success(StaticMeshAsset asset);
        static AntMeshLoadResult Failure(std::string message);

        bool IsValid() const noexcept;
        const std::string& GetErrorMessage() const noexcept;
        const StaticMeshAsset& GetAsset() const;

    private:
        StaticMeshAsset m_Asset;
        bool m_bValid = false;
        std::string m_ErrorMessage;
    };

    AntMeshLoadResult LoadAntMesh(std::istream& input);
    AntMeshLoadResult LoadAntMesh(const std::filesystem::path& path);
}
