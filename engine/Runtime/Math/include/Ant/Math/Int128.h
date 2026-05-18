#pragma once

#include <algorithm>
#include <cstdint>
#include <limits>
#include <string>

namespace Ant::Math
{
    class UInt128
    {
    public:
        constexpr UInt128() noexcept = default;
        constexpr UInt128(uint64_t value) noexcept
            : m_Low(value)
        {
        }

        static constexpr UInt128 FromParts(uint64_t high, uint64_t low) noexcept
        {
            return UInt128(high, low);
        }

        constexpr uint64_t High() const noexcept { return m_High; }
        constexpr uint64_t Low() const noexcept { return m_Low; }
        constexpr bool IsZero() const noexcept { return m_High == 0 && m_Low == 0; }

        constexpr UInt128 operator+(const UInt128& other) const noexcept
        {
            const uint64_t low = m_Low + other.m_Low;
            const uint64_t carry = low < m_Low ? 1 : 0;
            return UInt128(m_High + other.m_High + carry, low);
        }

        constexpr UInt128 operator-(const UInt128& other) const noexcept
        {
            const uint64_t borrow = m_Low < other.m_Low ? 1 : 0;
            return UInt128(m_High - other.m_High - borrow, m_Low - other.m_Low);
        }

        constexpr UInt128 operator<<(uint32_t shift) const noexcept
        {
            if (shift >= 128)
            {
                return UInt128();
            }
            if (shift == 0)
            {
                return *this;
            }
            if (shift >= 64)
            {
                return UInt128(m_Low << (shift - 64), 0);
            }

            return UInt128((m_High << shift) | (m_Low >> (64 - shift)), m_Low << shift);
        }

        constexpr UInt128 operator>>(uint32_t shift) const noexcept
        {
            if (shift >= 128)
            {
                return UInt128();
            }
            if (shift == 0)
            {
                return *this;
            }
            if (shift >= 64)
            {
                return UInt128(0, m_High >> (shift - 64));
            }

            return UInt128(m_High >> shift, (m_Low >> shift) | (m_High << (64 - shift)));
        }

        std::string ToString() const
        {
            if (IsZero())
            {
                return "0";
            }

            UInt128 value = *this;
            std::string result;
            while (!value.IsZero())
            {
                uint32_t remainder = 0;
                value = value.DivideBySmall(10, remainder);
                result.push_back(static_cast<char>('0' + remainder));
            }

            std::reverse(result.begin(), result.end());
            return result;
        }

        friend constexpr bool operator==(const UInt128& lhs, const UInt128& rhs) noexcept = default;

        friend constexpr bool operator<(const UInt128& lhs, const UInt128& rhs) noexcept
        {
            return lhs.m_High < rhs.m_High || (lhs.m_High == rhs.m_High && lhs.m_Low < rhs.m_Low);
        }

        friend constexpr bool operator!=(const UInt128& lhs, const UInt128& rhs) noexcept { return !(lhs == rhs); }
        friend constexpr bool operator>(const UInt128& lhs, const UInt128& rhs) noexcept { return rhs < lhs; }
        friend constexpr bool operator<=(const UInt128& lhs, const UInt128& rhs) noexcept { return !(rhs < lhs); }
        friend constexpr bool operator>=(const UInt128& lhs, const UInt128& rhs) noexcept { return !(lhs < rhs); }

    private:
        constexpr UInt128(uint64_t high, uint64_t low) noexcept
            : m_High(high)
            , m_Low(low)
        {
        }

        UInt128 DivideBySmall(uint32_t divisor, uint32_t& remainder) const noexcept
        {
            UInt128 quotient;
            uint32_t carry = 0;
            quotient.m_High = DivideWord(m_High, divisor, carry);
            quotient.m_Low = DivideWord(m_Low, divisor, carry);
            remainder = carry;
            return quotient;
        }

        static uint64_t DivideWord(uint64_t word, uint32_t divisor, uint32_t& carry) noexcept
        {
            uint64_t quotient = 0;
            for (int bit = 63; bit >= 0; --bit)
            {
                const uint64_t current = (static_cast<uint64_t>(carry) << 1) | ((word >> bit) & 1);
                carry = static_cast<uint32_t>(current);
                if (carry >= divisor)
                {
                    carry -= divisor;
                    quotient |= uint64_t(1) << bit;
                }
            }

            return quotient;
        }

        uint64_t m_High = 0;
        uint64_t m_Low = 0;
    };

    class Int128
    {
    public:
        constexpr Int128() noexcept = default;

        constexpr Int128(int64_t value) noexcept
            : m_Negative(value < 0)
            , m_Magnitude(value < 0 ? AbsInt64(value) : UInt128(static_cast<uint64_t>(value)))
        {
            Normalize();
        }

        constexpr Int128(UInt128 magnitude, bool isNegative) noexcept
            : m_Negative(isNegative)
            , m_Magnitude(magnitude)
        {
            Normalize();
        }

        constexpr bool IsNegative() const noexcept { return m_Negative; }
        constexpr UInt128 Abs() const noexcept { return m_Magnitude; }

        constexpr Int128 operator-() const noexcept
        {
            return Int128(m_Magnitude, !m_Negative);
        }

        constexpr Int128 operator+(const Int128& other) const noexcept
        {
            if (m_Negative == other.m_Negative)
            {
                return Int128(m_Magnitude + other.m_Magnitude, m_Negative);
            }

            if (m_Magnitude >= other.m_Magnitude)
            {
                return Int128(m_Magnitude - other.m_Magnitude, m_Negative);
            }

            return Int128(other.m_Magnitude - m_Magnitude, other.m_Negative);
        }

        constexpr Int128 operator-(const Int128& other) const noexcept
        {
            return *this + (-other);
        }

        std::string ToString() const
        {
            if (!m_Negative)
            {
                return m_Magnitude.ToString();
            }

            return "-" + m_Magnitude.ToString();
        }

        friend constexpr bool operator==(const Int128& lhs, const Int128& rhs) noexcept = default;

        friend constexpr bool operator<(const Int128& lhs, const Int128& rhs) noexcept
        {
            if (lhs.m_Negative != rhs.m_Negative)
            {
                return lhs.m_Negative;
            }

            if (lhs.m_Negative)
            {
                return rhs.m_Magnitude < lhs.m_Magnitude;
            }

            return lhs.m_Magnitude < rhs.m_Magnitude;
        }

        friend constexpr bool operator!=(const Int128& lhs, const Int128& rhs) noexcept { return !(lhs == rhs); }
        friend constexpr bool operator>(const Int128& lhs, const Int128& rhs) noexcept { return rhs < lhs; }
        friend constexpr bool operator<=(const Int128& lhs, const Int128& rhs) noexcept { return !(rhs < lhs); }
        friend constexpr bool operator>=(const Int128& lhs, const Int128& rhs) noexcept { return !(lhs < rhs); }

    private:
        static constexpr UInt128 AbsInt64(int64_t value) noexcept
        {
            const uint64_t unsignedValue = static_cast<uint64_t>(value);
            return UInt128((~unsignedValue) + 1);
        }

        constexpr void Normalize() noexcept
        {
            if (m_Magnitude.IsZero())
            {
                m_Negative = false;
            }
        }

        bool m_Negative = false;
        UInt128 m_Magnitude;
    };
}
