#pragma once

#include <Ant/Math/RealTypes.h>
#include <Ant/Math/Vector.h>

#include <array>
#include <cmath>

namespace Ant::Math::ExactPredicates
{
    inline void Initialize() noexcept
    {
    }

    template <SupportedReal T>
    inline T Orient2(const TVector2<T>& a, const TVector2<T>& b, const TVector2<T>& c) noexcept
    {
        const long double abx = static_cast<long double>(b.X()) - static_cast<long double>(a.X());
        const long double aby = static_cast<long double>(b.Y()) - static_cast<long double>(a.Y());
        const long double acx = static_cast<long double>(c.X()) - static_cast<long double>(a.X());
        const long double acy = static_cast<long double>(c.Y()) - static_cast<long double>(a.Y());
        return static_cast<T>((abx * acy) - (aby * acx));
    }

    template <SupportedReal T>
    inline T Orient3(const TVector3<T>& a, const TVector3<T>& b, const TVector3<T>& c, const TVector3<T>& d) noexcept
    {
        const long double abx = static_cast<long double>(b.X()) - static_cast<long double>(a.X());
        const long double aby = static_cast<long double>(b.Y()) - static_cast<long double>(a.Y());
        const long double abz = static_cast<long double>(b.Z()) - static_cast<long double>(a.Z());
        const long double acx = static_cast<long double>(c.X()) - static_cast<long double>(a.X());
        const long double acy = static_cast<long double>(c.Y()) - static_cast<long double>(a.Y());
        const long double acz = static_cast<long double>(c.Z()) - static_cast<long double>(a.Z());
        const long double adx = static_cast<long double>(d.X()) - static_cast<long double>(a.X());
        const long double ady = static_cast<long double>(d.Y()) - static_cast<long double>(a.Y());
        const long double adz = static_cast<long double>(d.Z()) - static_cast<long double>(a.Z());
        const long double crossX = (aby * acz) - (abz * acy);
        const long double crossY = (abz * acx) - (abx * acz);
        const long double crossZ = (abx * acy) - (aby * acx);
        return static_cast<T>((crossX * adx) + (crossY * ady) + (crossZ * adz));
    }

    template <SupportedReal T>
    inline T InCircle2(const TVector2<T>& a, const TVector2<T>& b, const TVector2<T>& c, const TVector2<T>& d) noexcept
    {
        const long double adx = static_cast<long double>(a.X()) - static_cast<long double>(d.X());
        const long double ady = static_cast<long double>(a.Y()) - static_cast<long double>(d.Y());
        const long double bdx = static_cast<long double>(b.X()) - static_cast<long double>(d.X());
        const long double bdy = static_cast<long double>(b.Y()) - static_cast<long double>(d.Y());
        const long double cdx = static_cast<long double>(c.X()) - static_cast<long double>(d.X());
        const long double cdy = static_cast<long double>(c.Y()) - static_cast<long double>(d.Y());

        const long double alift = (adx * adx) + (ady * ady);
        const long double blift = (bdx * bdx) + (bdy * bdy);
        const long double clift = (cdx * cdx) + (cdy * cdy);
        return static_cast<T>(
            (alift * ((bdx * cdy) - (cdx * bdy)))
            - (blift * ((adx * cdy) - (cdx * ady)))
            + (clift * ((adx * bdy) - (bdx * ady))));
    }

    namespace Detail
    {
        inline long double Determinant5(std::array<std::array<long double, 5>, 5> matrix) noexcept
        {
            long double determinant = 1.0L;
            for (int pivot = 0; pivot < 5; ++pivot)
            {
                int pivotRow = pivot;
                for (int row = pivot + 1; row < 5; ++row)
                {
                    if (std::abs(matrix[row][pivot]) > std::abs(matrix[pivotRow][pivot]))
                    {
                        pivotRow = row;
                    }
                }

                if (std::abs(matrix[pivotRow][pivot]) <= 1.0e-24L)
                {
                    return 0.0L;
                }

                if (pivotRow != pivot)
                {
                    const auto temp = matrix[pivot];
                    matrix[pivot] = matrix[pivotRow];
                    matrix[pivotRow] = temp;
                    determinant = -determinant;
                }

                const long double pivotValue = matrix[pivot][pivot];
                determinant *= pivotValue;
                for (int row = pivot + 1; row < 5; ++row)
                {
                    const long double factor = matrix[row][pivot] / pivotValue;
                    for (int column = pivot; column < 5; ++column)
                    {
                        matrix[row][column] -= factor * matrix[pivot][column];
                    }
                }
            }

            return determinant;
        }

        template <SupportedReal T>
        constexpr std::array<long double, 5> SphereRow(const TVector3<T>& point) noexcept
        {
            const long double x = static_cast<long double>(point.X());
            const long double y = static_cast<long double>(point.Y());
            const long double z = static_cast<long double>(point.Z());
            return { x, y, z, (x * x) + (y * y) + (z * z), 1.0L };
        }
    }

    template <SupportedReal T>
    inline T InSphere3(
        const TVector3<T>& a,
        const TVector3<T>& b,
        const TVector3<T>& c,
        const TVector3<T>& d,
        const TVector3<T>& e) noexcept
    {
        std::array<std::array<long double, 5>, 5> matrix = {
            Detail::SphereRow(a),
            Detail::SphereRow(b),
            Detail::SphereRow(c),
            Detail::SphereRow(d),
            Detail::SphereRow(e),
        };
        return static_cast<T>(Detail::Determinant5(matrix));
    }
}
