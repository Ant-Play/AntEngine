#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <deque>

namespace Ant::Math
{
    class RunningStatistics
    {
    public:
        void AddSample(float sample) noexcept
        {
            ++m_Count;

            if (m_Count == 1u)
            {
                m_Min = sample;
                m_Max = sample;
                m_Mean = sample;
                m_M2 = 0.0f;
                return;
            }

            m_Min = std::min(m_Min, sample);
            m_Max = std::max(m_Max, sample);

            const float delta = sample - m_Mean;
            m_Mean += delta / static_cast<float>(m_Count);
            const float deltaAfterMean = sample - m_Mean;
            m_M2 += delta * deltaAfterMean;
        }

        void Reset() noexcept
        {
            m_Count = 0u;
            m_Min = 0.0f;
            m_Max = 0.0f;
            m_Mean = 0.0f;
            m_M2 = 0.0f;
        }

        constexpr std::size_t Count() const noexcept
        {
            return m_Count;
        }

        constexpr float Min() const noexcept
        {
            return m_Count == 0u ? 0.0f : m_Min;
        }

        constexpr float Max() const noexcept
        {
            return m_Count == 0u ? 0.0f : m_Max;
        }

        constexpr float Mean() const noexcept
        {
            return m_Count == 0u ? 0.0f : m_Mean;
        }

        constexpr float Variance() const noexcept
        {
            return m_Count == 0u ? 0.0f : m_M2 / static_cast<float>(m_Count);
        }

        float StandardDeviation() const noexcept
        {
            return std::sqrt(Variance());
        }

    private:
        std::size_t m_Count = 0u;
        float m_Min = 0.0f;
        float m_Max = 0.0f;
        float m_Mean = 0.0f;
        float m_M2 = 0.0f;
    };

    class MovingAverageWindow
    {
    public:
        explicit MovingAverageWindow(std::size_t capacity)
            : m_Capacity(capacity)
        {
        }

        void AddSample(float sample)
        {
            if (m_Capacity == 0u)
            {
                return;
            }

            if (m_Samples.size() == m_Capacity)
            {
                m_Sum -= m_Samples.front();
                m_Samples.pop_front();
            }

            m_Samples.push_back(sample);
            m_Sum += sample;
        }

        void Reset()
        {
            m_Samples.clear();
            m_Sum = 0.0f;
        }

        std::size_t Count() const noexcept
        {
            return m_Samples.size();
        }

        std::size_t Capacity() const noexcept
        {
            return m_Capacity;
        }

        float Average() const noexcept
        {
            return m_Samples.empty() ? 0.0f : m_Sum / static_cast<float>(m_Samples.size());
        }

        float Min() const
        {
            if (m_Samples.empty())
            {
                return 0.0f;
            }

            return *std::min_element(m_Samples.begin(), m_Samples.end());
        }

        float Max() const
        {
            if (m_Samples.empty())
            {
                return 0.0f;
            }

            return *std::max_element(m_Samples.begin(), m_Samples.end());
        }

    private:
        std::size_t m_Capacity = 0u;
        std::deque<float> m_Samples;
        float m_Sum = 0.0f;
    };
}
