#include "MaterialAsset.h"
#include "TextureAsset.h"
#include "AssetReflection.h"
#include "AssetReference.h"
#include "PropertyInfo.h"
#include "PropertyValue.h"
#include "TypeRegistry.h"

#include <catch_amalgamated.hpp>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace
{
    std::string ReadSourceFile(const std::filesystem::path& path)
    {
        std::ifstream input(path, std::ios::binary);
        REQUIRE(input.is_open());
        std::ostringstream contents;
        contents << input.rdbuf();
        REQUIRE_FALSE(input.bad());
        return contents.str();
    }
}

TEST_CASE("Asset metadata delegates atomic publication to Core", "[Asset][Contracts][AtomicFile]")
{
    const std::filesystem::path source =
        std::filesystem::path(ANT_ASSET_PRIVATE_DIR) / "AssetMetadata.cpp";
    const std::string text = ReadSourceFile(source);

    CHECK(text.find("#include \"IO/AtomicFileWriter.h\"") != std::string::npos);
    CHECK(text.find("AtomicFileWriter::Write") != std::string::npos);
    CHECK(text.find("MoveFileExW") == std::string::npos);
    CHECK(text.find("PendingTemporaryFile") == std::string::npos);
    CHECK(text.find("WriteTemporaryFileExclusive") == std::string::npos);
}

TEST_CASE("TextureAsset stores immutable RGBA8 pixel data and metadata", "[Asset][Texture]")
{
    const std::vector<std::uint8_t> pixels = {
        255, 0, 0, 255,
        0, 255, 0, 255,
        0, 0, 255, 255,
        255, 255, 255, 255,
    };

    const Ant::Asset::TextureAsset texture(
        2,
        2,
        Ant::Asset::TexturePixelFormat::R8G8B8A8Unorm,
        8,
        pixels,
        "Checker");

    CHECK(texture.GetWidth() == 2u);
    CHECK(texture.GetHeight() == 2u);
    CHECK(texture.GetFormat() == Ant::Asset::TexturePixelFormat::R8G8B8A8Unorm);
    CHECK(texture.GetBytesPerPixel() == 4u);
    CHECK(texture.GetRowPitchInBytes() == 8u);
    CHECK(texture.GetPixels() == pixels);
    CHECK(texture.GetDebugName() == "Checker");
}

TEST_CASE("TextureAsset rejects invalid dimensions and pixel layout", "[Asset][Texture]")
{
    const std::vector<std::uint8_t> pixels(16, 255);

    CHECK_THROWS_AS(
        Ant::Asset::TextureAsset(
            0,
            2,
            Ant::Asset::TexturePixelFormat::R8G8B8A8Unorm,
            8,
            pixels,
            "BadWidth"),
        std::invalid_argument);

    CHECK_THROWS_AS(
        Ant::Asset::TextureAsset(
            2,
            0,
            Ant::Asset::TexturePixelFormat::R8G8B8A8Unorm,
            8,
            pixels,
            "BadHeight"),
        std::invalid_argument);

    CHECK_THROWS_AS(
        Ant::Asset::TextureAsset(
            2,
            2,
            Ant::Asset::TexturePixelFormat::Unknown,
            8,
            pixels,
            "BadFormat"),
        std::invalid_argument);

    CHECK_THROWS_AS(
        Ant::Asset::TextureAsset(
            2,
            2,
            Ant::Asset::TexturePixelFormat::R8G8B8A8Unorm,
            4,
            pixels,
            "BadPitch"),
        std::invalid_argument);

    CHECK_THROWS_AS(
        Ant::Asset::TextureAsset(
            2,
            2,
            Ant::Asset::TexturePixelFormat::R8G8B8A8Unorm,
            8,
            std::vector<std::uint8_t>(15, 255),
            "BadBytes"),
        std::invalid_argument);
}

TEST_CASE("MaterialAsset stores base color and optional albedo texture reference", "[Asset][Material]")
{
    const Ant::Math::LinearColor baseColor(0.2f, 0.4f, 0.6f, 1.0f);
    const Ant::Asset::AssetReference albedoReference("asset://Game/Textures/Albedo.anttex");
    const Ant::Asset::AssetHandle albedoHandle(0, 1);
    Ant::Asset::MaterialAsset material(baseColor, albedoReference, albedoHandle, "TexturedMaterial");

    CHECK(material.GetBaseColor().IsNearlyEqual(baseColor));
    CHECK(material.GetAlbedoTextureReference() == albedoReference);
    CHECK(material.GetLoadedAlbedoTextureHandle() == albedoHandle);
    CHECK(material.GetDebugName() == "TexturedMaterial");

    const Ant::Asset::MaterialAsset untextured(baseColor);
    CHECK(untextured.GetBaseColor().IsNearlyEqual(baseColor));
    CHECK_FALSE(untextured.GetAlbedoTextureReference().IsValid());
    CHECK_FALSE(untextured.GetLoadedAlbedoTextureHandle().IsValid());

    const Ant::Asset::AssetHandle replacementHandle(1, 1);
    material.SetLoadedAlbedoTextureHandle(replacementHandle);
    CHECK(material.GetLoadedAlbedoTextureHandle() == replacementHandle);
}

TEST_CASE(
    "AssetReference Path reflection parses before assignment",
    "[Asset][Reflection][Task4][PathPolicy]")
{
    Ant::Reflection::TypeRegistry registry;
    REQUIRE(Ant::Asset::RegisterAssetReflection(registry).m_bSuccess);
    const Ant::Reflection::TypeInfo* type = registry.FindType("AssetReference");
    REQUIRE(type != nullptr);
    const Ant::Reflection::PropertyInfo* path = type->FindProperty("Path");
    REQUIRE(path != nullptr);
    CHECK(path->GetTransactionPolicy()
        == Ant::Reflection::PropertyTransactionPolicy::AutomaticValue);

    Ant::Asset::AssetReference reference("asset://Game/Original.antasset");
    const Ant::Reflection::PropertyAccessResult invalid = path->SetValue(
        &reference,
        Ant::Reflection::PropertyValue::FromString("not-an-asset-reference"));
    CHECK_FALSE(invalid.m_bSuccess);
    CHECK(reference.GetPath() == "asset://Game/Original.antasset");

    const Ant::Reflection::PropertyAccessResult valid = path->SetValue(
        &reference,
        Ant::Reflection::PropertyValue::FromString(
            "asset://Game/Updated.antasset"));
    REQUIRE(valid.m_bSuccess);
    CHECK(reference.GetPath() == "asset://Game/Updated.antasset");
}
