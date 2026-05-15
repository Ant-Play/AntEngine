#pragma once

#include <cstdint>

namespace Ant::RHI
{
    class IRHIResource
    {
    public:
        virtual ~IRHIResource() = default;
    };

    class IRHIFence
    {
    public:
        virtual ~IRHIFence() = default;
        virtual std::uint64_t GetCompletedValue() const = 0;
        virtual void WaitForValue(std::uint64_t value) = 0;
    };
}
