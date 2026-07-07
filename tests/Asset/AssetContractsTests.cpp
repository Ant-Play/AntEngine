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
    auto texture = std::make_shared<Ant::Asset::TextureAsset>(
        1,
        1,
        Ant::Asset::TexturePixelFormat::R8G8B8A8Unorm,
        4,
        std::vector<std::uint8_t>{ 255, 128, 64, 255 },
        "Albedo");

    const Ant::Math::LinearColor baseColor(0.2f, 0.4f, 0.6f, 1.0f);
    const Ant::Asset::MaterialAsset material(baseColor, texture, "TexturedMaterial");

    CHECK(material.GetBaseColor().IsNearlyEqual(baseColor));
    CHECK(material.GetAlbedoTexture() == texture);
    CHECK(material.GetDebugName() == "TexturedMaterial");

    const Ant::Asset::MaterialAsset untextured(baseColor);
    CHECK(untextured.GetBaseColor().IsNearlyEqual(baseColor));
    CHECK(untextured.GetAlbedoTexture() == nullptr);
}
