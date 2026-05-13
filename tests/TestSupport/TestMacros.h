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
        const auto actualValue = (actual);                                                         \
        const auto expectedValue = (expected);                                                     \
        if (!(actualValue == expectedValue))                                                       \
        {                                                                                          \
            std::cerr << "Expectation failed: " #actual " == " #expected << " at " << __FILE__    \
                      << ":" << __LINE__ << '\n';                                                  \
            std::cerr << "  actual: " << actualValue << '\n';                                      \
            std::cerr << "  expected: " << expectedValue << '\n';                                  \
            return 1;                                                                              \
        }                                                                                          \
    } while (false)

#define ANT_TEST_EXPECT_NEAR(actual, expected, tolerance)                                          \
    do                                                                                             \
    {                                                                                              \
        const auto actualValue = static_cast<double>(actual);                                      \
        const auto expectedValue = static_cast<double>(expected);                                  \
        const auto toleranceValue = static_cast<double>(tolerance);                                \
        if (std::fabs(actualValue - expectedValue) > toleranceValue)                               \
        {                                                                                          \
            std::cerr << "Expectation failed: " #actual " near " #expected << " at " << __FILE__  \
                      << ":" << __LINE__ << '\n';                                                  \
            std::cerr << "  actual: " << actualValue << '\n';                                      \
            std::cerr << "  expected: " << expectedValue << '\n';                                  \
            std::cerr << "  tolerance: " << toleranceValue << '\n';                                \
            return 1;                                                                              \
        }                                                                                          \
    } while (false)
