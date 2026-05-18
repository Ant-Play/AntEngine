#pragma once

#include <algorithm>
#include <cstddef>
#include <cctype>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace Ant::Math
{
    class BigInt
    {
    public:
        BigInt() = default;

        BigInt(int64_t value)
            : m_Negative(value < 0)
        {
            uint64_t magnitude = value < 0 ? (static_cast<uint64_t>(~static_cast<uint64_t>(value)) + 1)
                                           : static_cast<uint64_t>(value);
            while (magnitude > 0)
            {
                m_Limbs.push_back(static_cast<uint32_t>(magnitude % Base));
                magnitude /= Base;
            }
            Normalize();
        }

        static BigInt FromString(std::string_view text)
        {
            if (text.empty())
            {
                throw std::invalid_argument("BigInt string is empty");
            }

            BigInt result;
            size_t index = 0;
            bool negative = false;
            if (text[index] == '+' || text[index] == '-')
            {
                negative = text[index] == '-';
                ++index;
            }
            if (index == text.size())
            {
                throw std::invalid_argument("BigInt string has no digits");
            }

            for (; index < text.size(); ++index)
            {
                const unsigned char ch = static_cast<unsigned char>(text[index]);
                if (!std::isdigit(ch))
                {
                    throw std::invalid_argument("BigInt string contains a non-digit character");
                }

                result.MultiplyMagnitudeBySmall(10);
                result.AddMagnitudeSmall(static_cast<uint32_t>(text[index] - '0'));
            }

            result.m_Negative = negative;
            result.Normalize();
            return result;
        }

        bool IsNegative() const noexcept { return m_Negative; }
        bool IsZero() const noexcept { return m_Limbs.empty(); }

        std::string ToString() const
        {
            if (IsZero())
            {
                return "0";
            }

            std::string result = m_Negative ? "-" : "";
            result += std::to_string(m_Limbs.back());
            for (size_t index = m_Limbs.size() - 1; index-- > 0;)
            {
                std::string group = std::to_string(m_Limbs[index]);
                result.append(9 - group.size(), '0');
                result += group;
            }

            return result;
        }

        BigInt operator-() const
        {
            BigInt result = *this;
            if (!result.IsZero())
            {
                result.m_Negative = !result.m_Negative;
            }
            return result;
        }

        BigInt operator+(const BigInt& other) const
        {
            if (m_Negative == other.m_Negative)
            {
                BigInt result;
                result.m_Negative = m_Negative;
                result.m_Limbs = AddMagnitudes(m_Limbs, other.m_Limbs);
                result.Normalize();
                return result;
            }

            const int comparison = CompareMagnitudes(m_Limbs, other.m_Limbs);
            if (comparison == 0)
            {
                return BigInt();
            }
            if (comparison > 0)
            {
                BigInt result;
                result.m_Negative = m_Negative;
                result.m_Limbs = SubtractMagnitudes(m_Limbs, other.m_Limbs);
                result.Normalize();
                return result;
            }

            BigInt result;
            result.m_Negative = other.m_Negative;
            result.m_Limbs = SubtractMagnitudes(other.m_Limbs, m_Limbs);
            result.Normalize();
            return result;
        }

        BigInt operator-(const BigInt& other) const
        {
            return *this + (-other);
        }

        BigInt MultiplyByInt(int32_t factor) const
        {
            if (IsZero() || factor == 0)
            {
                return BigInt();
            }

            BigInt result;
            result.m_Negative = m_Negative != (factor < 0);
            const uint64_t magnitude = factor < 0
                ? static_cast<uint64_t>(-(static_cast<int64_t>(factor)))
                : static_cast<uint64_t>(factor);
            uint64_t carry = 0;
            for (uint32_t limb : m_Limbs)
            {
                const uint64_t product = static_cast<uint64_t>(limb) * magnitude + carry;
                result.m_Limbs.push_back(static_cast<uint32_t>(product % Base));
                carry = product / Base;
            }
            while (carry > 0)
            {
                result.m_Limbs.push_back(static_cast<uint32_t>(carry % Base));
                carry /= Base;
            }

            result.Normalize();
            return result;
        }

    private:
        static constexpr uint32_t Base = 1'000'000'000;

        void Normalize()
        {
            while (!m_Limbs.empty() && m_Limbs.back() == 0)
            {
                m_Limbs.pop_back();
            }
            if (m_Limbs.empty())
            {
                m_Negative = false;
            }
        }

        void MultiplyMagnitudeBySmall(uint32_t factor)
        {
            uint64_t carry = 0;
            for (uint32_t& limb : m_Limbs)
            {
                const uint64_t product = static_cast<uint64_t>(limb) * factor + carry;
                limb = static_cast<uint32_t>(product % Base);
                carry = product / Base;
            }
            if (carry > 0)
            {
                m_Limbs.push_back(static_cast<uint32_t>(carry));
            }
        }

        void AddMagnitudeSmall(uint32_t value)
        {
            uint64_t carry = value;
            for (uint32_t& limb : m_Limbs)
            {
                const uint64_t sum = limb + carry;
                limb = static_cast<uint32_t>(sum % Base);
                carry = sum / Base;
                if (carry == 0)
                {
                    return;
                }
            }
            if (carry > 0)
            {
                m_Limbs.push_back(static_cast<uint32_t>(carry));
            }
        }

        static int CompareMagnitudes(const std::vector<uint32_t>& lhs, const std::vector<uint32_t>& rhs)
        {
            if (lhs.size() != rhs.size())
            {
                return lhs.size() < rhs.size() ? -1 : 1;
            }
            for (size_t index = lhs.size(); index-- > 0;)
            {
                if (lhs[index] != rhs[index])
                {
                    return lhs[index] < rhs[index] ? -1 : 1;
                }
            }

            return 0;
        }

        static std::vector<uint32_t> AddMagnitudes(
            const std::vector<uint32_t>& lhs,
            const std::vector<uint32_t>& rhs)
        {
            std::vector<uint32_t> result;
            result.reserve(std::max(lhs.size(), rhs.size()) + 1);
            uint64_t carry = 0;
            const size_t count = std::max(lhs.size(), rhs.size());
            for (size_t index = 0; index < count; ++index)
            {
                const uint64_t left = index < lhs.size() ? lhs[index] : 0;
                const uint64_t right = index < rhs.size() ? rhs[index] : 0;
                const uint64_t sum = left + right + carry;
                result.push_back(static_cast<uint32_t>(sum % Base));
                carry = sum / Base;
            }
            if (carry > 0)
            {
                result.push_back(static_cast<uint32_t>(carry));
            }

            return result;
        }

        static std::vector<uint32_t> SubtractMagnitudes(
            const std::vector<uint32_t>& larger,
            const std::vector<uint32_t>& smaller)
        {
            std::vector<uint32_t> result;
            result.reserve(larger.size());
            int64_t borrow = 0;
            for (size_t index = 0; index < larger.size(); ++index)
            {
                int64_t value = static_cast<int64_t>(larger[index]) - borrow;
                if (index < smaller.size())
                {
                    value -= smaller[index];
                }
                if (value < 0)
                {
                    value += Base;
                    borrow = 1;
                }
                else
                {
                    borrow = 0;
                }
                result.push_back(static_cast<uint32_t>(value));
            }

            while (!result.empty() && result.back() == 0)
            {
                result.pop_back();
            }
            return result;
        }

        bool m_Negative = false;
        std::vector<uint32_t> m_Limbs;
    };
}
