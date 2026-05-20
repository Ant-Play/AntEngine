#pragma once

#include <Ant/Math/Color.h>
#include <Ant/Math/FloatPacker.h>
#include <Ant/Math/Float16.h>
#include <Ant/Math/Vector.h>

#include <cmath>
#include <cstdint>

namespace Ant::Math
{
    namespace Detail
    {
        inline float ClampUNorm(float value) noexcept
        {
            if (!(value > 0.0f))
            {
                return 0.0f;
            }

            if (!(value < 1.0f))
            {
                return 1.0f;
            }

            return value;
        }

        inline float ClampSNorm(float value) noexcept
        {
            if (value != value)
            {
                return 0.0f;
            }

            if (value <= -1.0f)
            {
                return -1.0f;
            }

            if (value >= 1.0f)
            {
                return 1.0f;
            }

            return value;
        }

        inline std::uint32_t QuantizeUNormToBits(float value, std::uint32_t maxBits) noexcept
        {
            return static_cast<std::uint32_t>(std::round(ClampUNorm(value) * static_cast<float>(maxBits)));
        }

        constexpr float DequantizeUNormBits(std::uint32_t bits, std::uint32_t maxBits) noexcept
        {
            return static_cast<float>(bits) / static_cast<float>(maxBits);
        }

        inline std::uint32_t QuantizeSNormToBits(float value, std::uint32_t maxBits) noexcept
        {
            return static_cast<std::uint32_t>(std::round(((ClampSNorm(value) + 1.0f) * 0.5f) * static_cast<float>(maxBits)));
        }

        constexpr float DequantizeSNormBits(std::uint32_t bits, std::uint32_t maxBits) noexcept
        {
            return ((static_cast<float>(bits) / static_cast<float>(maxBits)) * 2.0f) - 1.0f;
        }

        inline std::int16_t QuantizeSNormToInt16(float value) noexcept
        {
            return static_cast<std::int16_t>(std::round(ClampSNorm(value) * 32767.0f));
        }

        inline float DequantizeSNormInt16(std::int16_t bits) noexcept
        {
            return ClampSNorm(static_cast<float>(bits) / 32767.0f);
        }
    }

    class Float16Color
    {
    public:
        constexpr Float16Color() noexcept = default;

        explicit Float16Color(const LinearColor& color) noexcept
            : m_R(color.R())
            , m_G(color.G())
            , m_B(color.B())
            , m_A(color.A())
        {
        }

        Float16Color(float r, float g, float b, float a = 1.0f) noexcept
            : Float16Color(LinearColor(r, g, b, a))
        {
        }

        constexpr const Float16& R() const noexcept { return m_R; }
        constexpr const Float16& G() const noexcept { return m_G; }
        constexpr const Float16& B() const noexcept { return m_B; }
        constexpr const Float16& A() const noexcept { return m_A; }

        LinearColor ToLinearColor() const noexcept
        {
            return LinearColor(m_R.ToFloat(), m_G.ToFloat(), m_B.ToFloat(), m_A.ToFloat());
        }

    private:
        Float16 m_R;
        Float16 m_G;
        Float16 m_B;
        Float16 m_A;
    };

    class PackedUNorm8
    {
    public:
        constexpr PackedUNorm8() noexcept = default;

        explicit PackedUNorm8(float value) noexcept
            : m_Bits(static_cast<std::uint8_t>(std::round(Detail::ClampUNorm(value) * 255.0f)))
        {
        }

        explicit constexpr PackedUNorm8(std::uint8_t bits) noexcept
            : m_Bits(bits)
        {
        }

        constexpr std::uint8_t Bits() const noexcept { return m_Bits; }

        constexpr float ToFloat() const noexcept
        {
            return static_cast<float>(m_Bits) / 255.0f;
        }

    private:
        std::uint8_t m_Bits = 0;
    };

    class PackedSNorm8
    {
    public:
        constexpr PackedSNorm8() noexcept = default;

        explicit PackedSNorm8(float value) noexcept
            : m_Bits(static_cast<std::int8_t>(std::round(Detail::ClampSNorm(value) * 127.0f)))
        {
        }

        explicit constexpr PackedSNorm8(std::int8_t bits) noexcept
            : m_Bits(bits)
        {
        }

        constexpr std::int8_t Bits() const noexcept { return m_Bits; }

        constexpr float ToFloat() const noexcept
        {
            return static_cast<float>(m_Bits) / 127.0f;
        }

    private:
        std::int8_t m_Bits = 0;
    };

    class PackedNormal8
    {
    public:
        constexpr PackedNormal8() noexcept = default;

        explicit PackedNormal8(const Vector3f& normal) noexcept
        {
            const Vector3f unit = normal.Normalized();
            m_X = PackedSNorm8(unit.X());
            m_Y = PackedSNorm8(unit.Y());
            m_Z = PackedSNorm8(unit.Z());
        }

        PackedNormal8(float x, float y, float z) noexcept
            : PackedNormal8(Vector3f(x, y, z))
        {
        }

        constexpr const PackedSNorm8& X() const noexcept { return m_X; }
        constexpr const PackedSNorm8& Y() const noexcept { return m_Y; }
        constexpr const PackedSNorm8& Z() const noexcept { return m_Z; }

        constexpr Vector3f ToVector3() const noexcept
        {
            return Vector3f(m_X.ToFloat(), m_Y.ToFloat(), m_Z.ToFloat());
        }

    private:
        PackedSNorm8 m_X;
        PackedSNorm8 m_Y;
        PackedSNorm8 m_Z;
    };

    class PackedRGBA16UNorm
    {
    public:
        constexpr PackedRGBA16UNorm() noexcept = default;

        explicit PackedRGBA16UNorm(const LinearColor& color) noexcept
            : m_R(QuantizeUNormFloatTo16(color.R()))
            , m_G(QuantizeUNormFloatTo16(color.G()))
            , m_B(QuantizeUNormFloatTo16(color.B()))
            , m_A(QuantizeUNormFloatTo16(color.A()))
        {
        }

        constexpr PackedRGBA16UNorm(std::uint16_t r, std::uint16_t g, std::uint16_t b, std::uint16_t a = 65535u) noexcept
            : m_R(r)
            , m_G(g)
            , m_B(b)
            , m_A(a)
        {
        }

        constexpr std::uint16_t R() const noexcept { return m_R; }
        constexpr std::uint16_t G() const noexcept { return m_G; }
        constexpr std::uint16_t B() const noexcept { return m_B; }
        constexpr std::uint16_t A() const noexcept { return m_A; }

        constexpr LinearColor ToLinearColor() const noexcept
        {
            return LinearColor(
                DequantizeUNorm16(m_R),
                DequantizeUNorm16(m_G),
                DequantizeUNorm16(m_B),
                DequantizeUNorm16(m_A));
        }

    private:
        std::uint16_t m_R = 0;
        std::uint16_t m_G = 0;
        std::uint16_t m_B = 0;
        std::uint16_t m_A = 0;
    };

    class PackedRGB10A2UNorm
    {
    public:
        constexpr PackedRGB10A2UNorm() noexcept = default;

        explicit PackedRGB10A2UNorm(const LinearColor& color) noexcept
            : m_Bits(
                (Detail::QuantizeUNormToBits(color.R(), 1023u) & 0x3ffu)
                | ((Detail::QuantizeUNormToBits(color.G(), 1023u) & 0x3ffu) << 10u)
                | ((Detail::QuantizeUNormToBits(color.B(), 1023u) & 0x3ffu) << 20u)
                | ((Detail::QuantizeUNormToBits(color.A(), 3u) & 0x3u) << 30u))
        {
        }

        explicit constexpr PackedRGB10A2UNorm(std::uint32_t bits) noexcept
            : m_Bits(bits)
        {
        }

        constexpr std::uint32_t Bits() const noexcept { return m_Bits; }
        constexpr std::uint16_t R() const noexcept { return static_cast<std::uint16_t>(m_Bits & 0x3ffu); }
        constexpr std::uint16_t G() const noexcept { return static_cast<std::uint16_t>((m_Bits >> 10u) & 0x3ffu); }
        constexpr std::uint16_t B() const noexcept { return static_cast<std::uint16_t>((m_Bits >> 20u) & 0x3ffu); }
        constexpr std::uint8_t A() const noexcept { return static_cast<std::uint8_t>((m_Bits >> 30u) & 0x3u); }

        constexpr LinearColor ToLinearColor() const noexcept
        {
            return LinearColor(
                Detail::DequantizeUNormBits(R(), 1023u),
                Detail::DequantizeUNormBits(G(), 1023u),
                Detail::DequantizeUNormBits(B(), 1023u),
                Detail::DequantizeUNormBits(A(), 3u));
        }

    private:
        std::uint32_t m_Bits = 0;
    };

    class PackedFloat3R11G11B10
    {
    public:
        using RedGreenPacker = TFloatPacker<5, 6, true>;
        using BluePacker = TFloatPacker<5, 5, true>;

        constexpr PackedFloat3R11G11B10() noexcept = default;

        explicit PackedFloat3R11G11B10(const LinearColor& color) noexcept
            : m_Bits(
                (RedGreenPacker::Encode(color.R()) & 0x7ffu)
                | ((RedGreenPacker::Encode(color.G()) & 0x7ffu) << 11u)
                | ((BluePacker::Encode(color.B()) & 0x3ffu) << 22u))
        {
        }

        explicit constexpr PackedFloat3R11G11B10(std::uint32_t bits) noexcept
            : m_Bits(bits)
        {
        }

        constexpr std::uint32_t Bits() const noexcept { return m_Bits; }
        constexpr std::uint32_t RBits() const noexcept { return m_Bits & 0x7ffu; }
        constexpr std::uint32_t GBits() const noexcept { return (m_Bits >> 11u) & 0x7ffu; }
        constexpr std::uint32_t BBits() const noexcept { return (m_Bits >> 22u) & 0x3ffu; }

        LinearColor ToLinearColor() const noexcept
        {
            return LinearColor(
                RedGreenPacker::Decode(RBits()),
                RedGreenPacker::Decode(GBits()),
                BluePacker::Decode(BBits()),
                1.0f);
        }

    private:
        std::uint32_t m_Bits = 0;
    };

    class PackedFloat3RGB9E5
    {
    public:
        constexpr PackedFloat3RGB9E5() noexcept = default;

        explicit PackedFloat3RGB9E5(const LinearColor& color) noexcept
            : m_Bits(Pack(color.R(), color.G(), color.B()))
        {
        }

        explicit constexpr PackedFloat3RGB9E5(std::uint32_t bits) noexcept
            : m_Bits(bits)
        {
        }

        constexpr std::uint32_t Bits() const noexcept { return m_Bits; }
        constexpr std::uint32_t RBits() const noexcept { return m_Bits & 0x1ffu; }
        constexpr std::uint32_t GBits() const noexcept { return (m_Bits >> 9u) & 0x1ffu; }
        constexpr std::uint32_t BBits() const noexcept { return (m_Bits >> 18u) & 0x1ffu; }
        constexpr std::uint32_t ExponentBits() const noexcept { return (m_Bits >> 27u) & 0x1fu; }

        LinearColor ToLinearColor() const noexcept
        {
            const float scale = std::ldexp(1.0f, static_cast<int>(ExponentBits()) - Bias - MantissaBits);
            return LinearColor(
                static_cast<float>(RBits()) * scale,
                static_cast<float>(GBits()) * scale,
                static_cast<float>(BBits()) * scale,
                1.0f);
        }

    private:
        static constexpr int Bias = 15;
        static constexpr int MantissaBits = 9;
        static constexpr std::uint32_t MantissaMask = 0x1ffu;

        static std::uint32_t Pack(float r, float g, float b) noexcept
        {
            r = std::isfinite(r) ? Ant::Math::Max(r, 0.0f) : 0.0f;
            g = std::isfinite(g) ? Ant::Math::Max(g, 0.0f) : 0.0f;
            b = std::isfinite(b) ? Ant::Math::Max(b, 0.0f) : 0.0f;
            const float maxComponent = Ant::Math::Max(Ant::Math::Max(r, g), b);
            if (!(maxComponent > 0.0f))
            {
                return 0u;
            }

            int exponent = static_cast<int>(std::floor(std::log2(maxComponent))) + Bias + 1;
            exponent = Clamp(exponent, 0, 31);
            float scale = std::ldexp(1.0f, exponent - Bias - MantissaBits);
            std::uint32_t rb = static_cast<std::uint32_t>(std::round(r / scale));
            std::uint32_t gb = static_cast<std::uint32_t>(std::round(g / scale));
            std::uint32_t bb = static_cast<std::uint32_t>(std::round(b / scale));
            if ((rb > MantissaMask || gb > MantissaMask || bb > MantissaMask) && exponent < 31)
            {
                ++exponent;
                scale = std::ldexp(1.0f, exponent - Bias - MantissaBits);
                rb = static_cast<std::uint32_t>(std::round(r / scale));
                gb = static_cast<std::uint32_t>(std::round(g / scale));
                bb = static_cast<std::uint32_t>(std::round(b / scale));
            }

            rb = Ant::Math::Min(rb, MantissaMask);
            gb = Ant::Math::Min(gb, MantissaMask);
            bb = Ant::Math::Min(bb, MantissaMask);
            return rb | (gb << 9u) | (bb << 18u) | (static_cast<std::uint32_t>(exponent) << 27u);
        }

        std::uint32_t m_Bits = 0;
    };

    class PackedRGBA8SNorm
    {
    public:
        constexpr PackedRGBA8SNorm() noexcept = default;

        explicit PackedRGBA8SNorm(const Vector4f& value) noexcept
            : m_X(value.X())
            , m_Y(value.Y())
            , m_Z(value.Z())
            , m_W(value.W())
        {
        }

        constexpr PackedRGBA8SNorm(std::int8_t x, std::int8_t y, std::int8_t z, std::int8_t w) noexcept
            : m_X(x)
            , m_Y(y)
            , m_Z(z)
            , m_W(w)
        {
        }

        Vector4f ToVector4() const noexcept
        {
            return Vector4f(m_X.ToFloat(), m_Y.ToFloat(), m_Z.ToFloat(), m_W.ToFloat());
        }

    private:
        PackedSNorm8 m_X;
        PackedSNorm8 m_Y;
        PackedSNorm8 m_Z;
        PackedSNorm8 m_W;
    };

    class PackedNormal
    {
    public:
        constexpr PackedNormal() noexcept = default;

        explicit PackedNormal(const Vector3f& normal) noexcept
            : m_X(normal.X())
            , m_Y(normal.Y())
            , m_Z(normal.Z())
            , m_W(1.0f)
        {
        }

        explicit PackedNormal(const Vector4f& normal) noexcept
            : m_X(normal.X())
            , m_Y(normal.Y())
            , m_Z(normal.Z())
            , m_W(normal.W())
        {
        }

        constexpr Vector3f ToVector3() const noexcept
        {
            return Vector3f(m_X.ToFloat(), m_Y.ToFloat(), m_Z.ToFloat());
        }

        Vector4f ToVector4() const noexcept
        {
            return Vector4f(m_X.ToFloat(), m_Y.ToFloat(), m_Z.ToFloat(), m_W.ToFloat());
        }

    private:
        PackedSNorm8 m_X;
        PackedSNorm8 m_Y;
        PackedSNorm8 m_Z;
        PackedSNorm8 m_W;
    };

    class PackedRGB10A2N
    {
    public:
        constexpr PackedRGB10A2N() noexcept = default;

        PackedRGB10A2N(const Vector3f& vector, float alpha = 1.0f) noexcept
            : m_Bits(
                (Detail::QuantizeSNormToBits(vector.X(), 1023u) & 0x3ffu)
                | ((Detail::QuantizeSNormToBits(vector.Y(), 1023u) & 0x3ffu) << 10u)
                | ((Detail::QuantizeSNormToBits(vector.Z(), 1023u) & 0x3ffu) << 20u)
                | ((Detail::QuantizeUNormToBits(alpha, 3u) & 0x3u) << 30u))
        {
        }

        explicit constexpr PackedRGB10A2N(std::uint32_t bits) noexcept
            : m_Bits(bits)
        {
        }

        constexpr std::uint32_t Bits() const noexcept { return m_Bits; }
        constexpr std::uint16_t R() const noexcept { return static_cast<std::uint16_t>(m_Bits & 0x3ffu); }
        constexpr std::uint16_t G() const noexcept { return static_cast<std::uint16_t>((m_Bits >> 10u) & 0x3ffu); }
        constexpr std::uint16_t B() const noexcept { return static_cast<std::uint16_t>((m_Bits >> 20u) & 0x3ffu); }
        constexpr std::uint8_t A() const noexcept { return static_cast<std::uint8_t>((m_Bits >> 30u) & 0x3u); }

        constexpr Vector4f ToVector4() const noexcept
        {
            return Vector4f(
                Detail::DequantizeSNormBits(R(), 1023u),
                Detail::DequantizeSNormBits(G(), 1023u),
                Detail::DequantizeSNormBits(B(), 1023u),
                Detail::DequantizeUNormBits(A(), 3u));
        }

    private:
        std::uint32_t m_Bits = 0;
    };

    class PackedRGBA16N
    {
    public:
        constexpr PackedRGBA16N() noexcept = default;

        explicit PackedRGBA16N(const Vector4f& value) noexcept
            : m_R(Detail::QuantizeSNormToInt16(value.X()))
            , m_G(Detail::QuantizeSNormToInt16(value.Y()))
            , m_B(Detail::QuantizeSNormToInt16(value.Z()))
            , m_A(Detail::QuantizeSNormToInt16(value.W()))
        {
        }

        constexpr PackedRGBA16N(std::int16_t r, std::int16_t g, std::int16_t b, std::int16_t a) noexcept
            : m_R(r)
            , m_G(g)
            , m_B(b)
            , m_A(a)
        {
        }

        constexpr Vector4f ToVector4() const noexcept
        {
            return Vector4f(
                Detail::DequantizeSNormInt16(m_R),
                Detail::DequantizeSNormInt16(m_G),
                Detail::DequantizeSNormInt16(m_B),
                Detail::DequantizeSNormInt16(m_A));
        }

    private:
        std::int16_t m_R = 0;
        std::int16_t m_G = 0;
        std::int16_t m_B = 0;
        std::int16_t m_A = 0;
    };
}
