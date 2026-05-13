#pragma once

#include <cmath>
#include <iostream>

#define ANT_TEST_EXPECT_TRUE(condition)                                                            \
    do                                                                                             \
    {                                                                                              \
        if (!(condition))                                                                          \
        {                                                                                          \
            std::cerr << "Expectation failed: " #condition << " at " << __FILE__ << ":"           \
                      << __LINE__ << '\n';                                                         \
            return 1;                                                                              \
        }                                                                                          \
    } while (false)

#define ANT_TEST_EXPECT_EQ(actual, expected)                                                       \
    do                                                                                             \
    {                                                                                              \
        const auto antTestActualValue = (actual);                                                  \
        const auto antTestExpectedValue = (expected);                                              \
        if (!(antTestActualValue == antTestExpectedValue))                                         \
        {                                                                                          \
            std::cerr << "Expectation failed: " #actual " == " #expected << " at " << __FILE__    \
                      << ":" << __LINE__ << '\n';                                                  \
            std::cerr << "  actual: " << antTestActualValue << '\n';                               \
            std::cerr << "  expected: " << antTestExpectedValue << '\n';                           \
            return 1;                                                                              \
        }                                                                                          \
    } while (false)

#define ANT_TEST_EXPECT_NEAR(actual, expected, tolerance)                                          \
    do                                                                                             \
    {                                                                                              \
        const auto antTestActualValue = static_cast<double>(actual);                               \
        const auto antTestExpectedValue = static_cast<double>(expected);                           \
        const auto antTestToleranceValue = static_cast<double>(tolerance);                         \
        if (std::fabs(antTestActualValue - antTestExpectedValue) > antTestToleranceValue)          \
        {                                                                                          \
            std::cerr << "Expectation failed: " #actual " near " #expected << " at " << __FILE__  \
                      << ":" << __LINE__ << '\n';                                                  \
            std::cerr << "  actual: " << antTestActualValue << '\n';                               \
            std::cerr << "  expected: " << antTestExpectedValue << '\n';                           \
            std::cerr << "  tolerance: " << antTestToleranceValue << '\n';                         \
            return 1;                                                                              \
        }                                                                                          \
    } while (false)
