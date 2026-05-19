#pragma once

#include <array>

namespace Ant::Math
{
    struct FIndex3i
    {
        int A = 0;
        int B = 0;
        int C = 0;

        constexpr FIndex3i() noexcept = default;
        constexpr FIndex3i(int a, int b, int c) noexcept
            : A(a)
            , B(b)
            , C(c)
        {
        }

        constexpr int operator[](int index) const noexcept
        {
            return index == 0 ? A : (index == 1 ? B : C);
        }
    };

    struct FIndex4i
    {
        int A = 0;
        int B = 0;
        int C = 0;
        int D = 0;

        constexpr FIndex4i() noexcept = default;
        constexpr FIndex4i(int a, int b, int c, int d) noexcept
            : A(a)
            , B(b)
            , C(c)
            , D(d)
        {
        }

        constexpr int operator[](int index) const noexcept
        {
            return index == 0 ? A : (index == 1 ? B : (index == 2 ? C : D));
        }
    };
}
