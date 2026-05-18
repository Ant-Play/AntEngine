#pragma once

#include <Ant/Math/MathCommon.h>

#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <string_view>

namespace Ant::Math
{
    struct MathExpressionResult
    {
        bool Succeeded = false;
        float Value = 0.0f;
        std::size_t ErrorOffset = 0;
    };

    namespace Detail
    {
        class BasicMathExpressionParser
        {
        public:
            explicit constexpr BasicMathExpressionParser(std::string_view expression) noexcept
                : m_Expression(expression)
            {
            }

            MathExpressionResult Evaluate() noexcept
            {
                const float value = ParseExpression();
                SkipWhitespace();

                if (!m_Failed && m_Position != m_Expression.size())
                {
                    Fail(m_Position);
                }

                if (!m_Failed && !std::isfinite(value))
                {
                    Fail(m_Position);
                }

                if (m_Failed)
                {
                    return MathExpressionResult{false, 0.0f, m_ErrorOffset};
                }

                return MathExpressionResult{true, value, 0};
            }

        private:
            float ParseExpression() noexcept
            {
                float value = ParseTerm();

                while (!m_Failed)
                {
                    SkipWhitespace();
                    if (Consume('+'))
                    {
                        value += ParseTerm();
                    }
                    else if (Consume('-'))
                    {
                        value -= ParseTerm();
                    }
                    else
                    {
                        break;
                    }
                }

                return value;
            }

            float ParseTerm() noexcept
            {
                float value = ParseUnary();

                while (!m_Failed)
                {
                    SkipWhitespace();
                    if (Consume('*'))
                    {
                        value *= ParseUnary();
                    }
                    else if (Peek() == '/')
                    {
                        const std::size_t operatorOffset = m_Position;
                        ++m_Position;
                        const float divisor = ParseUnary();
                        if (!m_Failed && IsNearlyZero(divisor, SmallNumber))
                        {
                            Fail(operatorOffset);
                            return 0.0f;
                        }

                        value /= divisor;
                    }
                    else
                    {
                        break;
                    }
                }

                return value;
            }

            float ParseUnary() noexcept
            {
                SkipWhitespace();

                if (Consume('+'))
                {
                    return ParseUnary();
                }

                if (Consume('-'))
                {
                    return -ParseUnary();
                }

                return ParsePrimary();
            }

            float ParsePrimary() noexcept
            {
                SkipWhitespace();

                if (Consume('('))
                {
                    const float value = ParseExpression();
                    SkipWhitespace();
                    if (!Consume(')'))
                    {
                        Fail(m_Position);
                    }

                    return value;
                }

                const char next = Peek();
                if (IsDigit(next) || next == '.')
                {
                    return ParseNumber();
                }

                if (IsIdentifierStart(next))
                {
                    return ParseIdentifierOrFunction();
                }

                Fail(m_Position);
                return 0.0f;
            }

            float ParseNumber() noexcept
            {
                const std::size_t start = m_Position;

                while (IsDigit(Peek()))
                {
                    ++m_Position;
                }

                if (Peek() == '.')
                {
                    ++m_Position;
                    while (IsDigit(Peek()))
                    {
                        ++m_Position;
                    }
                }

                if (m_Position == start || (m_Position == start + 1 && m_Expression[start] == '.'))
                {
                    Fail(start);
                    return 0.0f;
                }

                if (Peek() == 'e' || Peek() == 'E')
                {
                    const std::size_t exponentOffset = m_Position;
                    ++m_Position;
                    if (Peek() == '+' || Peek() == '-')
                    {
                        ++m_Position;
                    }

                    const std::size_t exponentDigitsStart = m_Position;
                    while (IsDigit(Peek()))
                    {
                        ++m_Position;
                    }

                    if (m_Position == exponentDigitsStart)
                    {
                        Fail(exponentOffset);
                        return 0.0f;
                    }
                }

                float value = 0.0f;
                const char* first = m_Expression.data() + start;
                const char* last = m_Expression.data() + m_Position;
                const std::from_chars_result result = std::from_chars(first, last, value);
                if (result.ec != std::errc{} || result.ptr != last || !std::isfinite(value))
                {
                    Fail(start);
                    return 0.0f;
                }

                return value;
            }

            float ParseIdentifierOrFunction() noexcept
            {
                const std::size_t start = m_Position;
                while (IsIdentifierPart(Peek()))
                {
                    ++m_Position;
                }

                const std::string_view identifier = m_Expression.substr(start, m_Position - start);
                SkipWhitespace();

                if (!Consume('('))
                {
                    if (identifier == "pi")
                    {
                        return Pi;
                    }

                    if (identifier == "e")
                    {
                        return 2.71828182845904523536f;
                    }

                    Fail(start);
                    return 0.0f;
                }

                std::array<float, 3> arguments{};
                std::size_t argumentCount = 0;
                SkipWhitespace();
                if (!Consume(')'))
                {
                    while (!m_Failed)
                    {
                        if (argumentCount >= arguments.size())
                        {
                            Fail(m_Position);
                            return 0.0f;
                        }

                        arguments[argumentCount] = ParseExpression();
                        ++argumentCount;
                        SkipWhitespace();

                        if (Consume(')'))
                        {
                            break;
                        }

                        if (!Consume(','))
                        {
                            Fail(m_Position);
                            return 0.0f;
                        }
                    }
                }

                return EvaluateFunction(identifier, arguments, argumentCount, start);
            }

            float EvaluateFunction(
                std::string_view identifier,
                const std::array<float, 3>& arguments,
                std::size_t argumentCount,
                std::size_t identifierOffset) noexcept
            {
                auto failWrongArity = [&]() noexcept {
                    Fail(identifierOffset);
                    return 0.0f;
                };

                float value = 0.0f;
                if (identifier == "abs")
                {
                    if (argumentCount != 1)
                    {
                        return failWrongArity();
                    }
                    value = std::fabs(arguments[0]);
                }
                else if (identifier == "sqrt")
                {
                    if (argumentCount != 1)
                    {
                        return failWrongArity();
                    }
                    value = std::sqrt(arguments[0]);
                }
                else if (identifier == "sin")
                {
                    if (argumentCount != 1)
                    {
                        return failWrongArity();
                    }
                    value = std::sin(arguments[0]);
                }
                else if (identifier == "cos")
                {
                    if (argumentCount != 1)
                    {
                        return failWrongArity();
                    }
                    value = std::cos(arguments[0]);
                }
                else if (identifier == "tan")
                {
                    if (argumentCount != 1)
                    {
                        return failWrongArity();
                    }
                    value = std::tan(arguments[0]);
                }
                else if (identifier == "min")
                {
                    if (argumentCount != 2)
                    {
                        return failWrongArity();
                    }
                    value = Min(arguments[0], arguments[1]);
                }
                else if (identifier == "max")
                {
                    if (argumentCount != 2)
                    {
                        return failWrongArity();
                    }
                    value = Max(arguments[0], arguments[1]);
                }
                else if (identifier == "clamp")
                {
                    if (argumentCount != 3)
                    {
                        return failWrongArity();
                    }
                    value = Clamp(arguments[0], arguments[1], arguments[2]);
                }
                else
                {
                    Fail(identifierOffset);
                    return 0.0f;
                }

                if (!std::isfinite(value))
                {
                    Fail(identifierOffset);
                    return 0.0f;
                }

                return value;
            }

            void SkipWhitespace() noexcept
            {
                while (m_Position < m_Expression.size())
                {
                    const char value = m_Expression[m_Position];
                    if (value != ' ' && value != '\t' && value != '\n' && value != '\r' && value != '\f' && value != '\v')
                    {
                        break;
                    }

                    ++m_Position;
                }
            }

            bool Consume(char value) noexcept
            {
                if (Peek() != value)
                {
                    return false;
                }

                ++m_Position;
                return true;
            }

            char Peek() const noexcept
            {
                return (m_Position < m_Expression.size()) ? m_Expression[m_Position] : '\0';
            }

            void Fail(std::size_t offset) noexcept
            {
                if (!m_Failed)
                {
                    m_Failed = true;
                    m_ErrorOffset = (offset <= m_Expression.size()) ? offset : m_Expression.size();
                }
            }

            static constexpr bool IsDigit(char value) noexcept
            {
                return value >= '0' && value <= '9';
            }

            static constexpr bool IsIdentifierStart(char value) noexcept
            {
                return (value >= 'a' && value <= 'z') || (value >= 'A' && value <= 'Z') || value == '_';
            }

            static constexpr bool IsIdentifierPart(char value) noexcept
            {
                return IsIdentifierStart(value) || IsDigit(value);
            }

            std::string_view m_Expression;
            std::size_t m_Position = 0;
            std::size_t m_ErrorOffset = 0;
            bool m_Failed = false;
        };
    }

    inline MathExpressionResult EvaluateMathExpression(std::string_view expression) noexcept
    {
        Detail::BasicMathExpressionParser parser(expression);
        return parser.Evaluate();
    }

    inline bool EvaluateMathExpression(std::string_view expression, float& outValue) noexcept
    {
        const MathExpressionResult result = EvaluateMathExpression(expression);
        if (!result.Succeeded)
        {
            return false;
        }

        outValue = result.Value;
        return true;
    }
}

