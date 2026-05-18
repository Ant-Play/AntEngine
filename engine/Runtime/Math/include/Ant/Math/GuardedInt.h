#pragma once

#include <limits>
#include <type_traits>

namespace Ant::Math
{
    template <typename T>
        requires std::is_integral_v<T>
    class GuardedInt
    {
    public:
        constexpr GuardedInt() noexcept = default;

        constexpr explicit GuardedInt(T value) noexcept
            : m_Value(value)
            , m_IsValid(true)
        {
        }

        static constexpr GuardedInt Invalid() noexcept
        {
            GuardedInt result;
            result.m_IsValid = false;
            return result;
        }

        constexpr bool IsValid() const noexcept
        {
            return m_IsValid;
        }

        constexpr T Value() const noexcept
        {
            return m_Value;
        }

        constexpr T ValueOr(T fallback) const noexcept
        {
            return m_IsValid ? m_Value : fallback;
        }

        friend constexpr GuardedInt operator+(GuardedInt lhs, GuardedInt rhs) noexcept
        {
            if (!lhs.m_IsValid || !rhs.m_IsValid)
            {
                return Invalid();
            }

            T result{};
            return CheckedAdd(lhs.m_Value, rhs.m_Value, result) ? GuardedInt(result) : Invalid();
        }

        friend constexpr GuardedInt operator-(GuardedInt lhs, GuardedInt rhs) noexcept
        {
            if (!lhs.m_IsValid || !rhs.m_IsValid)
            {
                return Invalid();
            }

            T result{};
            return CheckedSubtract(lhs.m_Value, rhs.m_Value, result) ? GuardedInt(result) : Invalid();
        }

        friend constexpr GuardedInt operator*(GuardedInt lhs, GuardedInt rhs) noexcept
        {
            if (!lhs.m_IsValid || !rhs.m_IsValid)
            {
                return Invalid();
            }

            T result{};
            return CheckedMultiply(lhs.m_Value, rhs.m_Value, result) ? GuardedInt(result) : Invalid();
        }

        friend constexpr GuardedInt operator/(GuardedInt lhs, GuardedInt rhs) noexcept
        {
            if (!lhs.m_IsValid || !rhs.m_IsValid || rhs.m_Value == T{})
            {
                return Invalid();
            }

            if constexpr (std::is_signed_v<T>)
            {
                if (lhs.m_Value == std::numeric_limits<T>::lowest() && rhs.m_Value == static_cast<T>(-1))
                {
                    return Invalid();
                }
            }

            return GuardedInt(static_cast<T>(lhs.m_Value / rhs.m_Value));
        }

        friend constexpr GuardedInt operator%(GuardedInt lhs, GuardedInt rhs) noexcept
        {
            if (!lhs.m_IsValid || !rhs.m_IsValid || rhs.m_Value == T{})
            {
                return Invalid();
            }

            if constexpr (std::is_signed_v<T>)
            {
                if (lhs.m_Value == std::numeric_limits<T>::lowest() && rhs.m_Value == static_cast<T>(-1))
                {
                    return Invalid();
                }
            }

            return GuardedInt(static_cast<T>(lhs.m_Value % rhs.m_Value));
        }

        friend constexpr GuardedInt operator-(GuardedInt value) noexcept
        {
            if (!value.m_IsValid)
            {
                return Invalid();
            }

            if constexpr (std::is_unsigned_v<T>)
            {
                return value.m_Value == T{} ? GuardedInt(T{}) : Invalid();
            }
            else
            {
                if (value.m_Value == std::numeric_limits<T>::lowest())
                {
                    return Invalid();
                }

                return GuardedInt(static_cast<T>(-value.m_Value));
            }
        }

    private:
        static constexpr bool CheckedAdd(T lhs, T rhs, T& outResult) noexcept
        {
            if constexpr (std::is_unsigned_v<T>)
            {
                if (lhs > static_cast<T>(std::numeric_limits<T>::max() - rhs))
                {
                    return false;
                }
            }
            else
            {
                if ((rhs > T{} && lhs > static_cast<T>(std::numeric_limits<T>::max() - rhs))
                    || (rhs < T{} && lhs < static_cast<T>(std::numeric_limits<T>::lowest() - rhs)))
                {
                    return false;
                }
            }

            outResult = static_cast<T>(lhs + rhs);
            return true;
        }

        static constexpr bool CheckedSubtract(T lhs, T rhs, T& outResult) noexcept
        {
            if constexpr (std::is_unsigned_v<T>)
            {
                if (lhs < rhs)
                {
                    return false;
                }
            }
            else
            {
                if ((rhs > T{} && lhs < static_cast<T>(std::numeric_limits<T>::lowest() + rhs))
                    || (rhs < T{} && lhs > static_cast<T>(std::numeric_limits<T>::max() + rhs)))
                {
                    return false;
                }
            }

            outResult = static_cast<T>(lhs - rhs);
            return true;
        }

        static constexpr bool CheckedMultiply(T lhs, T rhs, T& outResult) noexcept
        {
            if (lhs == T{} || rhs == T{})
            {
                outResult = T{};
                return true;
            }

            if constexpr (std::is_unsigned_v<T>)
            {
                if (lhs > static_cast<T>(std::numeric_limits<T>::max() / rhs))
                {
                    return false;
                }
            }
            else
            {
                const T minValue = std::numeric_limits<T>::lowest();
                const T maxValue = std::numeric_limits<T>::max();

                if ((lhs == minValue && rhs == static_cast<T>(-1)) || (rhs == minValue && lhs == static_cast<T>(-1)))
                {
                    return false;
                }

                if (lhs > T{})
                {
                    if (rhs > T{} && lhs > static_cast<T>(maxValue / rhs))
                    {
                        return false;
                    }

                    if (rhs < T{} && rhs < static_cast<T>(minValue / lhs))
                    {
                        return false;
                    }
                }
                else
                {
                    if (rhs > T{} && lhs < static_cast<T>(minValue / rhs))
                    {
                        return false;
                    }

                    if (rhs < T{} && lhs < static_cast<T>(maxValue / rhs))
                    {
                        return false;
                    }
                }
            }

            outResult = static_cast<T>(lhs * rhs);
            return true;
        }

        T m_Value{};
        bool m_IsValid = false;
    };
}
