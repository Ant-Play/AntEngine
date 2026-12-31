#include "Cryptography/Sha256.h"

#include <catch_amalgamated.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace
{
    [[nodiscard]] std::uint8_t HexNibble(char value)
    {
        if (value >= '0' && value <= '9')
        {
            return static_cast<std::uint8_t>(value - '0');
        }
        if (value >= 'a' && value <= 'f')
        {
            return static_cast<std::uint8_t>(value - 'a' + 10);
        }
        return static_cast<std::uint8_t>(value - 'A' + 10);
    }

    [[nodiscard]] std::vector<std::byte> BytesFromHex(std::string_view text)
    {
        REQUIRE((text.size() % 2u) == 0u);
        std::vector<std::byte> bytes;
        bytes.reserve(text.size() / 2u);
        for (std::size_t index = 0; index < text.size(); index += 2u)
        {
            bytes.push_back(static_cast<std::byte>(
                (HexNibble(text[index]) << 4u) | HexNibble(text[index + 1u])));
        }
        return bytes;
    }

    [[nodiscard]] std::span<const std::byte> AsBytes(std::string_view text)
    {
        return std::span<const std::byte>(
            reinterpret_cast<const std::byte*>(text.data()),
            text.size());
    }

    [[nodiscard]] std::string ToHex(const Ant::Sha256Digest& digest)
    {
        constexpr std::array<char, 16> Digits = {
            '0', '1', '2', '3', '4', '5', '6', '7',
            '8', '9', 'a', 'b', 'c', 'd', 'e', 'f',
        };
        std::string output(digest.size() * 2u, '0');
        for (std::size_t index = 0; index < digest.size(); ++index)
        {
            output[index * 2u] = Digits[digest[index] >> 4u];
            output[index * 2u + 1u] = Digits[digest[index] & 0x0fu];
        }
        return output;
    }
}

TEST_CASE(
    "SHA-256 matches the standard vectors",
    "[Core][Cryptography][Sha256]")
{
    CHECK(ToHex(Ant::ComputeSha256({})) ==
          "e3b0c44298fc1c149afbf4c8996fb924"
          "27ae41e4649b934ca495991b7852b855");
    CHECK(ToHex(Ant::ComputeSha256(AsBytes("abc"))) ==
          "ba7816bf8f01cfea414140de5dae2223"
          "b00361a396177a9cb410ff61f20015ad");
    CHECK(ToHex(Ant::ComputeSha256(AsBytes(
              "abcdbcdecdefdefgefghfghighijhijk"
              "ijkljklmklmnlmnomnopnopq"))) ==
          "248d6a61d20638b8e5c026930c3e6039"
          "a33ce45964ff2167f6ecedd419db06c1");

    const std::string millionAs(1'000'000u, 'a');
    CHECK(ToHex(Ant::ComputeSha256(AsBytes(millionAs))) ==
          "cdc76e5c9914fb9281a1c7e284d73e67"
          "f1809a48a497200e046d39ccc7112cd0");
}

TEST_CASE(
    "SHA-256 streaming and one-shot paths are identical",
    "[Core][Cryptography][Sha256]")
{
    const std::string_view text =
        "A streaming Core primitive must remain the only SHA-256 implementation.";

    Ant::Sha256Hasher hasher;
    hasher.Update(AsBytes(text.substr(0, 1)));
    hasher.Update(AsBytes(text.substr(1, 17)));
    hasher.Update(AsBytes(text.substr(18)));

    CHECK(hasher.Finalize() == Ant::ComputeSha256(AsBytes(text)));
}

TEST_CASE("Asset digest providers preserve unaligned binary input and match incremental checksums",
    "[Core][Cryptography][Sha256]")
{
    std::vector<std::byte> storage(1'048'700);
    for (std::size_t i = 0; i != storage.size(); ++i)
        storage[i] = static_cast<std::byte>((i * 71 + i / 17) & 255u);
    const auto original = storage;
    for (std::size_t n : {65535u, 65536u, 65537u, 1048681u})
    {
        const auto input = std::span<const std::byte>(storage).subspan(3, n);
        Ant::Sha256Hasher reference;
        reference.Update(input.first(999));
        reference.Update(input.subspan(999));
        CHECK(Ant::ComputeSha256(input) == reference.Finalize());
    }
    CHECK(storage == original);
}

TEST_CASE(
    "SHA-256 matches the frozen scene migration preimages",
    "[Core][Cryptography][Sha256][SceneV2]")
{
    const auto check = [](std::string_view preimage, std::string_view expected)
    {
        const std::vector<std::byte> bytes = BytesFromHex(preimage);
        CHECK(ToHex(Ant::ComputeSha256(bytes)) == expected);
    };

    check(
        "44444444555566667777888888888888000000000000000000"
        "416e745363656e654c65676163795363656e6549645631",
        "ca61da7a4e7c68faa21330a03e5a2fa1"
        "78f014bcc4efc955cce267a75ad93e7c");
    check(
        "44444444555566667777888888888888010000000000000001"
        "416e745363656e654c656761637949645631",
        "384046f675a9ccc8e5b150f564e1b897"
        "0e5b995364fe1a73371158d31c1b41a0");
    check(
        "44444444555566667777888888888888020000000000000002"
        "416e745363656e654c656761637949645631",
        "d2dbb3ff4adfd0c22ce96244f2599467"
        "2a0424164b2b6868ce9d2bb8afa1e59e");
}
