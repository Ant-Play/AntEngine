#include "MaterialAsset.h"
#include "TextureAsset.h"

#include <catch_amalgamated.hpp>

#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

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
