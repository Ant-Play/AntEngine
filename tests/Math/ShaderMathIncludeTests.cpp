#include <catch_amalgamated.hpp>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace
{
    std::filesystem::path FindSourceRoot()
    {
        std::filesystem::path cursor = std::filesystem::absolute(__FILE__);
        while (!cursor.empty())
        {
            if (std::filesystem::exists(cursor / "engine") && std::filesystem::exists(cursor / "tests"))
            {
                return cursor;
            }

            cursor = cursor.parent_path();
        }

        return {};
    }

    std::string ReadText(const std::filesystem::path& path)
    {
        std::ifstream stream(path);
        std::ostringstream buffer;
        buffer << stream.rdbuf();
        return buffer.str();
    }
}

TEST_CASE("Shader math include seeds expose DoubleFloat and LWC operation names", "[Math][ShaderMath]")
{
    const std::filesystem::path shaderRoot = FindSourceRoot() / "engine" / "Shaders" / "Private";
    const std::filesystem::path doubleFloatPath = shaderRoot / "DoubleFloat.ash";
    const std::filesystem::path operationsPath = shaderRoot / "DoubleFloatOperations.ash";
    const std::filesystem::path lwcPath = shaderRoot / "LargeWorldCoordinates.ash";
    const std::filesystem::path lwcOperationsPath = shaderRoot / "LWCOperations.ash";
    const std::filesystem::path worldSpacePath = shaderRoot / "WorldSpaceMath.ash";

    REQUIRE(std::filesystem::exists(doubleFloatPath));
    REQUIRE(std::filesystem::exists(operationsPath));
    REQUIRE(std::filesystem::exists(lwcPath));
    REQUIRE(std::filesystem::exists(lwcOperationsPath));
    REQUIRE(std::filesystem::exists(worldSpacePath));

    const std::string doubleFloat = ReadText(doubleFloatPath);
    const std::string operations = ReadText(operationsPath);
    const std::string lwc = ReadText(lwcPath);
    const std::string lwcOperations = ReadText(lwcOperationsPath);
    const std::string worldSpace = ReadText(worldSpacePath);

    CHECK(doubleFloat.find("struct FDFScalar") != std::string::npos);
    CHECK(doubleFloat.find("struct FDFVector3") != std::string::npos);
    CHECK(operations.find("DFAdd") != std::string::npos);
    CHECK(operations.find("DFTransformPosition") != std::string::npos);
    CHECK(lwc.find("LWCPromote") != std::string::npos);
    CHECK(lwcOperations.find("LWCToRenderRelative") != std::string::npos);
    CHECK(worldSpace.find("MakeWorldSpacePosition") != std::string::npos);
}
