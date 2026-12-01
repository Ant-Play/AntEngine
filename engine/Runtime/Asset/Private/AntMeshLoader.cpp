#include "AntMeshLoader.h"

#include "Misc/Assert.h"

#include <charconv>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>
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
            "Expected ANTMESH 1, 2, or 3.";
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

        AntMeshLoadResult LoadProductionMesh(std::istream& input)
        {
            using namespace Ant::Math;
            auto readSection = [&input](const char* label, std::size_t& size)
            {
                std::string token;
                std::string error;
                return (input >> token) && token == label && ReadCount(input, label, size, error);
            };
            std::size_t count = 0;
            if (!readSection("vertices", count))
            {
                return Error("Invalid vertices section.");
            }
            std::vector<StaticMeshVertex> vertices;
            vertices.reserve(count);
            for (std::size_t index = 0; index < count; ++index)
            {
                double value[12];
                for (double& component : value)
                {
                    if (!(input >> component))
                    {
                        return Error("Invalid vertex stream.");
                    }
                }
                vertices.push_back({ Vector3(value[0], value[1], value[2]), Vector2(value[3], value[4]),
                    Vector3(value[5], value[6], value[7]), Vector4(value[8], value[9], value[10], value[11]) });
            }
            if (!readSection("indices", count))
            {
                return Error("Invalid indices section.");
            }
            std::vector<std::uint32_t> indices;
            indices.reserve(count);
            for (std::size_t index = 0; index < count; ++index)
            {
                std::uint32_t value = 0;
                std::string error;
                if (!ReadIndexToken(input, index, value, error))
                {
                    return Error(error);
                }
                indices.push_back(value);
            }
            if (!readSection("sections", count) || count == 0)
            {
                return Error("Invalid material sections.");
            }
            std::vector<StaticMeshSection> sections;
            sections.reserve(count);
            for (std::size_t index = 0; index < count; ++index)
            {
                StaticMeshSection section;
                std::string reference;
                if (!(input >> section.m_FirstIndex >> section.m_IndexCount >> std::quoted(reference)))
                {
                    return Error("Invalid material section.");
                }
                if (!reference.empty())
                {
                    auto parsed = AssetReference::Parse(reference);
                    if (!parsed || !parsed.GetValue().IsValid() ||
                        (parsed.GetValue().GetTypeHint() != AssetType::Unknown &&
                            parsed.GetValue().GetTypeHint() != AssetType::Material))
                    {
                        return Error("Invalid section material reference.");
                    }
                    section.m_Material = std::move(parsed.GetValue());
                }
                sections.push_back(std::move(section));
            }
            if (!readSection("skin", count) || (count != 0 && count != vertices.size()))
            {
                return Error("Invalid skin stream.");
            }
            std::vector<MeshSkinVertex> skin;
            skin.reserve(count);
            for (std::size_t index = 0; index < count; ++index)
            {
                MeshSkinVertex vertex;
                for (auto& joint : vertex.m_Joints)
                {
                    if (!(input >> joint))
                    {
                        return Error("Invalid vertex joint.");
                    }
                }
                for (float& weight : vertex.m_Weights)
                {
                    if (!(input >> weight))
                    {
                        return Error("Invalid vertex weight.");
                    }
                }
                skin.push_back(vertex);
            }
            if (!readSection("joints", count) || count > MaxMeshJoints)
            {
                return Error("Invalid joints section.");
            }
            MeshSkeleton skeleton;
            skeleton.m_Joints.reserve(count);
            for (std::size_t index = 0; index < count; ++index)
            {
                MeshJoint joint;
                double local[10];
                if (!(input >> std::quoted(joint.m_Name) >> joint.m_Parent))
                {
                    return Error("Invalid joint name or parent.");
                }
                for (double& component : local)
                {
                    if (!(input >> component) || !std::isfinite(component))
                    {
                        return Error("Invalid joint local transform.");
                    }
                }
                const Quaternion rotation(local[3], local[4], local[5], local[6]);
                if (std::abs(Vector4(local[3], local[4], local[5], local[6]).Length() - 1) > 0.0001)
                {
                    return Error("Invalid joint bind rotation.");
                }
                joint.m_LocalBind = Transform(Vector3(local[0], local[1], local[2]),
                    rotation, Vector3(local[7], local[8], local[9]));
                for (int row = 0; row < 4; ++row)
                {
                    for (int column = 0; column < 4; ++column)
                    {
                        double component = 0;
                        if (!(input >> component))
                        {
                            return Error("Invalid inverse bind matrix.");
                        }
                        joint.m_InverseBind.Set(row, column, component);
                    }
                }
                skeleton.m_Joints.push_back(std::move(joint));
            }
            if (!readSection("clips", count))
            {
                return Error("Invalid clips section.");
            }
            for (std::size_t clipIndex = 0; clipIndex < count; ++clipIndex)
            {
                MeshAnimationClip clip;
                std::size_t tracks = 0;
                std::string error;
                if (!(input >> std::quoted(clip.m_Name) >> clip.m_Duration) ||
                    !ReadCount(input, "tracks", tracks, error) || tracks > MaxMeshJoints * 3)
                {
                    return Error("Invalid animation clip header.");
                }
                for (std::size_t trackIndex = 0; trackIndex < tracks; ++trackIndex)
                {
                    MeshAnimationTrack track;
                    unsigned path = 0;
                    unsigned interpolation = 0;
                    std::size_t keys = 0;
                    if (!(input >> track.m_Joint >> path >> interpolation) || path > 2 || interpolation > 1 ||
                        !ReadCount(input, "keys", keys, error) || keys == 0)
                    {
                        return Error("Invalid animation track header.");
                    }
                    track.m_Path = static_cast<MeshAnimationPath>(path);
                    track.m_Interpolation = static_cast<MeshAnimationInterpolation>(interpolation);
                    for (std::size_t keyIndex = 0; keyIndex < keys; ++keyIndex)
                    {
                        double time = 0, x = 0, y = 0, z = 0, w = 0;
                        if (!(input >> time >> x >> y >> z >> w))
                        {
                            return Error("Invalid animation key stream.");
                        }
                        track.m_Keys.push_back({ time, Vector4(x, y, z, w) });
                    }
                    clip.m_Tracks.push_back(std::move(track));
                }
                skeleton.m_Clips.push_back(std::move(clip));
            }
            std::string token;
            if (!(input >> token) || token != "end" || (input >> token))
            {
                return Error("Invalid mesh end marker.");
            }
            StaticMeshAsset mesh(std::move(vertices), std::move(indices), std::move(sections),
                std::move(skin), std::move(skeleton));
            const auto validation = mesh.Validate();
            return validation.IsValid() ? AntMeshLoadResult::Success(std::move(mesh)) :
                Error(validation.GetErrorMessage());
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
        else if (token == "3")
        {
            input.imbue(std::locale::classic());
            return LoadProductionMesh(input);
        }
        else
        {
            return Error("Unsupported ANTMESH version '" + token + "'.");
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

    Ant::Result<std::string, std::string> SaveAntMesh(const StaticMeshAsset& mesh)
    {
        using Result = Ant::Result<std::string, std::string>;
        const auto validation = mesh.Validate();
        if (!validation.IsValid() || mesh.GetVertexCount() > MaxAntMeshSectionCount ||
            mesh.GetIndexCount() > MaxAntMeshSectionCount)
        {
            return Result::Failure(validation.IsValid() ? "Mesh exceeds native format limits." : validation.GetErrorMessage());
        }
        std::ostringstream output;
        output.imbue(std::locale::classic());
        output << std::setprecision(std::numeric_limits<double>::max_digits10);
        output << "ANTMESH 3\nvertices " << mesh.GetVertexCount() << '\n';
        const auto write3 = [&output](const auto& value)
        {
            output << value.X() << ' ' << value.Y() << ' ' << value.Z() << ' ';
        };
        for (const StaticMeshVertex& vertex : mesh.GetVertices())
        {
            write3(vertex.m_Position);
            output << vertex.m_UV.X() << ' ' << vertex.m_UV.Y() << ' ';
            write3(vertex.m_Normal);
            write3(vertex.m_Tangent);
            output << vertex.m_Tangent.W() << '\n';
        }
        output << "indices " << mesh.GetIndexCount() << '\n';
        for (const auto index : mesh.GetIndices())
        {
            output << index << '\n';
        }
        output << "sections " << mesh.GetSections().size() << '\n';
        for (const StaticMeshSection& section : mesh.GetSections())
        {
            output << section.m_FirstIndex << ' ' << section.m_IndexCount << ' ' <<
                std::quoted(section.m_Material.IsValid() ? section.m_Material.ToSerializedString() : std::string()) << '\n';
        }
        output << "skin " << mesh.GetSkinVertices().size() << '\n';
        for (const MeshSkinVertex& vertex : mesh.GetSkinVertices())
        {
            for (const auto joint : vertex.m_Joints)
            {
                output << joint << ' ';
            }
            for (std::size_t index = 0; index < vertex.m_Weights.size(); ++index)
            {
                output << vertex.m_Weights[index] << (index + 1 == vertex.m_Weights.size() ? '\n' : ' ');
            }
        }
        const MeshSkeleton* skeleton = mesh.GetSkeleton();
        output << "joints " << (skeleton == nullptr ? 0 : skeleton->m_Joints.size()) << '\n';
        if (skeleton != nullptr)
        {
            for (const MeshJoint& joint : skeleton->m_Joints)
            {
                output << std::quoted(joint.m_Name) << ' ' << joint.m_Parent << ' ';
                write3(joint.m_LocalBind.GetPosition());
                write3(joint.m_LocalBind.GetRotation());
                output << joint.m_LocalBind.GetRotation().W() << ' ';
                write3(joint.m_LocalBind.GetScale());
                for (int row = 0; row < 4; ++row)
                {
                    for (int column = 0; column < 4; ++column)
                    {
                        output << joint.m_InverseBind.At(row, column) << (row == 3 && column == 3 ? '\n' : ' ');
                    }
                }
            }
        }
        output << "clips " << (skeleton == nullptr ? 0 : skeleton->m_Clips.size()) << '\n';
        if (skeleton != nullptr)
        {
            for (const MeshAnimationClip& clip : skeleton->m_Clips)
            {
                output << std::quoted(clip.m_Name) << ' ' << clip.m_Duration << ' ' <<
                    clip.m_Tracks.size() << '\n';
                for (const MeshAnimationTrack& track : clip.m_Tracks)
                {
                    output << track.m_Joint << ' ' << static_cast<unsigned>(track.m_Path) << ' ' <<
                        static_cast<unsigned>(track.m_Interpolation) << ' ' << track.m_Keys.size() << '\n';
                    for (const MeshAnimationKey& key : track.m_Keys)
                    {
                        output << key.m_Time << ' ';
                        write3(key.m_Value);
                        output << key.m_Value.W() << '\n';
                    }
                }
            }
        }
        output << "end\n";
        return Result::Success(output.str());
    }
}
