#pragma once

#include "Math/Vector.h"

#include <array>

namespace Ant::Math
{
    inline constexpr int SHOrder3CoefficientCount = 9;
    using SH3Basis = std::array<float, SHOrder3CoefficientCount>;

    namespace Detail
    {
        inline constexpr float SHY00 = 0.2820947918f;
        inline constexpr float SHY1 = 0.4886025119f;
        inline constexpr float SHY2M2 = 1.0925484306f;
        inline constexpr float SHY20 = 0.3153915653f;
        inline constexpr float SHY22 = 0.5462742153f;

        constexpr bool IsValidSH3CoefficientIndex(int index) noexcept
        {
            return index >= 0 && index < SHOrder3CoefficientCount;
        }
    }

    inline SH3Basis EvaluateSH3Basis(const Vector3& direction) noexcept
    {
        const Vector3 normalizedDirection = direction.Normalized();
        const float x = static_cast<float>(normalizedDirection.X());
        const float y = static_cast<float>(normalizedDirection.Y());
        const float z = static_cast<float>(normalizedDirection.Z());

        return SH3Basis{
            Detail::SHY00,
            Detail::SHY1 * y,
            Detail::SHY1 * z,
            Detail::SHY1 * x,
            Detail::SHY2M2 * x * y,
            Detail::SHY2M2 * y * z,
            Detail::SHY20 * ((3.0f * z * z) - 1.0f),
            Detail::SHY2M2 * x * z,
            Detail::SHY22 * ((x * x) - (y * y)),
        };
    }

    class SH3Scalar
    {
    public:
        constexpr SH3Scalar() noexcept = default;

        constexpr void Clear() noexcept
        {
            m_Coefficients.fill(0.0f);
        }

        constexpr void AddScaledBasis(const SH3Basis& basis, float scale) noexcept
        {
            for (int index = 0; index < SHOrder3CoefficientCount; ++index)
            {
                m_Coefficients[static_cast<std::size_t>(index)] += basis[static_cast<std::size_t>(index)] * scale;
            }
        }

        void AddDirectionalSample(const Vector3& direction, float value, float weight = 1.0f) noexcept
        {
            AddScaledBasis(EvaluateSH3Basis(direction), value * weight);
        }

        float Evaluate(const Vector3& direction) const noexcept
        {
            const SH3Basis basis = EvaluateSH3Basis(direction);
            float result = 0.0f;
            for (int index = 0; index < SHOrder3CoefficientCount; ++index)
            {
                result += m_Coefficients[static_cast<std::size_t>(index)] * basis[static_cast<std::size_t>(index)];
            }

            return result;
        }

        constexpr float Coefficient(int index) const noexcept
        {
            if (!Detail::IsValidSH3CoefficientIndex(index))
            {
                return 0.0f;
            }

            return m_Coefficients[static_cast<std::size_t>(index)];
        }

        constexpr void SetCoefficient(int index, float value) noexcept
        {
            if (Detail::IsValidSH3CoefficientIndex(index))
            {
                m_Coefficients[static_cast<std::size_t>(index)] = value;
            }
        }

    private:
        SH3Basis m_Coefficients{};
    };
}
