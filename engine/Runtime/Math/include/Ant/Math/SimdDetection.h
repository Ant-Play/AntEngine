#pragma once

#if defined(__SSE2__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2)
    #define ANT_MATH_SIMD_HAS_SSE2 1
#else
    #define ANT_MATH_SIMD_HAS_SSE2 0
#endif

#if defined(__ARM_NEON) || defined(__ARM_NEON__) || defined(_M_ARM64)
    #define ANT_MATH_SIMD_HAS_NEON 1
#else
    #define ANT_MATH_SIMD_HAS_NEON 0
#endif

namespace Ant::Math
{
    struct SimdDetection
    {
        static constexpr bool HasSse2 = ANT_MATH_SIMD_HAS_SSE2 != 0;
        static constexpr bool HasNeon = ANT_MATH_SIMD_HAS_NEON != 0;
    };
}
