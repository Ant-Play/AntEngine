#include "ShaderArtifact.h"

#include <catch_amalgamated.hpp>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

TEST_CASE("D3D12 shader library validates shipped bytes from any working directory",
    "[RHI][D3D12][ShaderArtifact]")
{
    using namespace Ant::Render;
    CHECK_NOTHROW(ValidateBuiltinShaderArtifact(ANT_SHADER_ARTIFACT_FILE));
    for (const auto& description : DescribeBuiltinShaders())
    {
        const auto bytecode = LoadBuiltinShaderBytecode(description.m_Shader);
        REQUIRE(bytecode.size() > 4);
        CHECK(std::string_view(reinterpret_cast<const char*>(bytecode.data()), 4) == "DXBC");
    }
}

TEST_CASE("D3D12 shader library rejects missing, corrupt, and incompatible bytecode packages",
    "[RHI][D3D12][ShaderArtifact]")
{
    using namespace Ant::Render;
    const std::filesystem::path scratch(ANT_SHADER_ARTIFACT_TEST_DIR);
    auto corrupt = scratch / "Corrupt.ashlib";
    auto incompatible = scratch / "Incompatible.ashlib";
    auto mismatchedPermutation = scratch / "WrongPermutation.ashlib";
    std::filesystem::create_directories(scratch);
    CHECK_THROWS_WITH(ValidateBuiltinShaderArtifact(scratch / "AbsentShaderArtifact.ashlib"),
        Catch::Matchers::ContainsSubstring("missing required precompiled shader artifact"));

    std::ifstream input(ANT_SHADER_ARTIFACT_FILE, std::ios::binary);
    REQUIRE(input);
    std::vector<char> bytes(std::istreambuf_iterator<char>{input}, std::istreambuf_iterator<char>{});
    REQUIRE(bytes.size() > 24);
    {
        bytes.back() ^= 1;
        std::ofstream output(corrupt, std::ios::binary);
        REQUIRE(output.write(bytes.data(), static_cast<std::streamsize>(bytes.size())));
    }
    CHECK_THROWS_WITH(ValidateBuiltinShaderArtifact(corrupt),
        Catch::Matchers::ContainsSubstring("shader artifact checksum mismatch"));

    const auto fixChecksum = [&]
    {
        constexpr auto hashSize = sizeof(std::uint64_t);
        const auto hash = HashShaderBytes(bytes.data(), bytes.size() - hashSize);
        for (std::size_t index = 0; index < hashSize; ++index)
        {
            bytes[bytes.size() - hashSize + index] = static_cast<char>(hash >> (8 * index));
        }
    };
    const auto write = [&](const std::filesystem::path& path)
    {
        fixChecksum();
        std::ofstream output(path, std::ios::binary);
        REQUIRE(output.write(bytes.data(), static_cast<std::streamsize>(bytes.size())));
    };

    constexpr std::size_t versionOffset = 8;
    bytes[versionOffset] = static_cast<char>(BuiltinShaderArtifactVersion + 1);
    write(incompatible);
    CHECK_THROWS_WITH(ValidateBuiltinShaderArtifact(incompatible),
        Catch::Matchers::ContainsSubstring("incompatible shader artifact version"));

    constexpr std::size_t firstPermutationOffset = 8 + sizeof(std::uint32_t) * 2;
    bytes[versionOffset] = static_cast<char>(BuiltinShaderArtifactVersion);
    bytes[firstPermutationOffset] ^= 1;
    write(mismatchedPermutation);
    CHECK_THROWS_WITH(ValidateBuiltinShaderArtifact(mismatchedPermutation),
        Catch::Matchers::ContainsSubstring("shader artifact permutation key mismatch"));
}
