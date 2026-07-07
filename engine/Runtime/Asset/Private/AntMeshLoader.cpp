#include "AntMeshLoader.h"

#include "Misc/Assert.h"

#include <charconv>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <limits>
#include <sstream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace Ant::Asset
{
    namespace
    {
        constexpr const char* AntMeshFormatHint =
            "Expected .antmesh format: ANTMESH 1 positions/indices/end or ANTMESH 2 positions/texcoords/normals/indices/end.";
        constexpr std::uint64_t MaxAntMeshSectionCount = 1'000'000;

        bool ReadToken(std::istream& input, std::string& outToken)
        {
            return static_cast<bool>(input >> outToken);
        }

        bool ParseUnsignedToken(const std::string& token, std::uint64_t& outValue)
        {
            if (token.empty() || token.front() == '-' || token.front() == '+')
            {
                return false;
            }

            const char* begin = token.data();
            const char* end = token.data() + token.size();
            const std::from_chars_result result = std::from_chars(begin, end, outValue);
            return result.ec == std::errc() && result.ptr == end;
        }

        bool ParseFiniteFloatToken(const std::string& token, double& outValue)
        {
            std::istringstream parser(token);
            parser >> outValue;
            if (!parser || !std::isfinite(outValue))
            {
                return false;
            }

            char trailing = '\0';
            return !(parser >> trailing);
        }

        AntMeshLoadResult Error(std::string message)
        {
            message += " ";
            message += AntMeshFormatHint;
            return AntMeshLoadResult::Failure(std::move(message));
        }

        AntMeshLoadResult ReadExpectedToken(std::istream& input, const char* expected, const char* context)
        {
            std::string token;
            if (!ReadToken(input, token))
            {
                return Error(std::string("Unexpected end of file while reading ") + context + ".");
            }

            if (token != expected)
            {
                return Error(std::string("Expected '") + expected + "' while reading " + context + ", found '" + token + "'.");
            }

            return AntMeshLoadResult::Success(StaticMeshAsset());
        }

        bool ReadCount(std::istream& input, const char* label, std::size_t& outCount, std::string& outError)
        {
            std::string token;
            if (!ReadToken(input, token))
            {
                outError = std::string("Unexpected end of file while reading ") + label + " count.";
                return false;
            }

            std::uint64_t parsed = 0;
            if (!ParseUnsignedToken(token, parsed)
                || parsed > static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max())
                || parsed > MaxAntMeshSectionCount)
            {
                outError = std::string("Invalid ") + label + " count '" + token + "'.";
                return false;
            }

            outCount = static_cast<std::size_t>(parsed);
            return true;
        }

        bool ReadIndexToken(std::istream& input, std::size_t indexPosition, std::uint32_t& outIndex, std::string& outError)
        {
            std::string token;
            if (!ReadToken(input, token))
            {
                outError = "Unexpected end of file while reading index value.";
                return false;
            }

            std::uint64_t parsed = 0;
            if (!ParseUnsignedToken(token, parsed) || parsed > static_cast<std::uint64_t>(std::numeric_limits<std::uint32_t>::max()))
            {
                outError = "Invalid index value '" + token + "' at index position " + std::to_string(indexPosition) + ".";
                return false;
            }

            outIndex = static_cast<std::uint32_t>(parsed);
            return true;
        }

        bool ReadVector3(
            std::istream& input,
            const char* label,
            std::size_t rowIndex,
            Ant::Math::Vector3& outValue,
            std::string& outError)
        {
            std::string token;
            double x = 0.0;
            double y = 0.0;
            double z = 0.0;

            for (double* component : { &x, &y, &z })
            {
                if (!ReadToken(input, token) || !ParseFiniteFloatToken(token, *component))
                {
                    outError = std::string("Invalid ") + label + " value at row " + std::to_string(rowIndex) + ".";
                    return false;
                }
            }

            outValue = Ant::Math::Vector3(x, y, z);
            return true;
        }

        bool ReadVector2(
            std::istream& input,
            const char* label,
            std::size_t rowIndex,
            Ant::Math::Vector2& outValue,
            std::string& outError)
        {
            std::string token;
            double x = 0.0;
            double y = 0.0;

            for (double* component : { &x, &y })
            {
                if (!ReadToken(input, token) || !ParseFiniteFloatToken(token, *component))
                {
                    outError = std::string("Invalid ") + label + " value at row " + std::to_string(rowIndex) + ".";
                    return false;
                }
            }

            outValue = Ant::Math::Vector2(x, y);
            return true;
        }
    }

    AntMeshLoadResult AntMeshLoadResult::Success(StaticMeshAsset asset)
    {
        AntMeshLoadResult result;
        result.m_Asset = std::move(asset);
        result.m_bValid = true;
        return result;
    }

    AntMeshLoadResult AntMeshLoadResult::Failure(std::string message)
    {
        AntMeshLoadResult result;
        result.m_ErrorMessage = std::move(message);
        return result;
    }

    bool AntMeshLoadResult::IsValid() const noexcept
    {
        return m_bValid;
    }

    const std::string& AntMeshLoadResult::GetErrorMessage() const noexcept
    {
        return m_ErrorMessage;
    }

    const StaticMeshAsset& AntMeshLoadResult::GetAsset() const
    {
        ANT_CHECKF(m_bValid, "Cannot access asset from a failed AntMeshLoadResult: {}", m_ErrorMessage);
        return m_Asset;
    }

    AntMeshLoadResult LoadAntMesh(std::istream& input)
    {
        std::string token;
        if (!ReadToken(input, token))
        {
            return Error("Missing ANTMESH 1 header.");
        }

        if (token != "ANTMESH")
        {
            return Error("Missing ANTMESH 1 header.");
        }

        if (!ReadToken(input, token))
        {
            return Error("Missing ANTMESH version. Only version 1 is supported.");
        }

        int version = 0;
        if (token == "1")
        {
            version = 1;
        }
        else if (token == "2")
        {
            version = 2;
        }
        else
        {
            return Error("Unsupported ANTMESH version '" + token + "'. Versions 1 and 2 are supported.");
        }

        AntMeshLoadResult sectionResult = ReadExpectedToken(input, "positions", "positions section");
        if (!sectionResult.IsValid())
        {
            return sectionResult;
        }

        std::size_t positionCount = 0;
        std::string parseError;
        if (!ReadCount(input, "positions", positionCount, parseError))
        {
            return Error(parseError);
        }

        std::vector<StaticMeshVertex> vertices;
        vertices.reserve(positionCount);
        for (std::size_t positionIndex = 0; positionIndex < positionCount; ++positionIndex)
        {
            Ant::Math::Vector3 position;
            if (!ReadVector3(input, "position", positionIndex, position, parseError))
            {
                return Error(parseError);
            }

            vertices.push_back(StaticMeshVertex{ .m_Position = position });
        }

        if (version == 2)
        {
            sectionResult = ReadExpectedToken(input, "texcoords", "texcoords section");
            if (!sectionResult.IsValid())
            {
                return sectionResult;
            }

            std::size_t texcoordCount = 0;
            if (!ReadCount(input, "texcoords", texcoordCount, parseError))
            {
                return Error(parseError);
            }
            if (texcoordCount != vertices.size())
            {
                return Error("ANTMESH 2 texcoord count must match positions count.");
            }

            for (std::size_t texcoordIndex = 0; texcoordIndex < texcoordCount; ++texcoordIndex)
            {
                Ant::Math::Vector2 uv;
                if (!ReadVector2(input, "texcoord", texcoordIndex, uv, parseError))
                {
                    return Error(parseError);
                }
                vertices[texcoordIndex].m_UV = uv;
            }

            sectionResult = ReadExpectedToken(input, "normals", "normals section");
            if (!sectionResult.IsValid())
            {
                return sectionResult;
            }

            std::size_t normalCount = 0;
            if (!ReadCount(input, "normals", normalCount, parseError))
            {
                return Error(parseError);
            }
            if (normalCount != vertices.size())
            {
                return Error("ANTMESH 2 normal count must match positions count.");
            }

            for (std::size_t normalIndex = 0; normalIndex < normalCount; ++normalIndex)
            {
                Ant::Math::Vector3 normal;
                if (!ReadVector3(input, "normal", normalIndex, normal, parseError))
                {
                    return Error(parseError);
                }
                vertices[normalIndex].m_Normal = normal;
            }
        }

        sectionResult = ReadExpectedToken(input, "indices", "indices section");
        if (!sectionResult.IsValid())
        {
            return sectionResult;
        }

        std::size_t indexCount = 0;
        if (!ReadCount(input, "indices", indexCount, parseError))
        {
            return Error(parseError);
        }

        std::vector<std::uint32_t> indices;
        indices.reserve(indexCount);
        for (std::size_t indexPosition = 0; indexPosition < indexCount; ++indexPosition)
        {
            std::uint32_t index = 0;
            if (!ReadIndexToken(input, indexPosition, index, parseError))
            {
                return Error(parseError);
            }

            indices.push_back(index);
        }

        sectionResult = ReadExpectedToken(input, "end", "end marker");
        if (!sectionResult.IsValid())
        {
            return sectionResult;
        }

        if (ReadToken(input, token))
        {
            return Error("Unexpected token after end marker: '" + token + "'.");
        }

        StaticMeshAsset mesh(std::move(vertices), std::move(indices));
        const MeshValidationResult validation = mesh.Validate();
        if (!validation.IsValid())
        {
            return Error(validation.GetErrorMessage());
        }

        return AntMeshLoadResult::Success(std::move(mesh));
    }

    AntMeshLoadResult LoadAntMesh(const std::filesystem::path& path)
    {
        std::ifstream input(path);
        if (!input.is_open())
        {
            return AntMeshLoadResult::Failure("Could not open .antmesh file '" + path.string() + "'.");
        }

        return LoadAntMesh(input);
    }
}
