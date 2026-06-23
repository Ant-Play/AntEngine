#pragma once

#include <cstdint>
#include <string>

namespace Ant::RHI
{
    enum class BufferUsage
    {
        Unknown,
        Vertex,
        Index,
        Uniform,
    };

    struct BufferDesc
    {
        std::uint64_t m_SizeInBytes = 0;
        BufferUsage m_Usage = BufferUsage::Unknown;
        std::string m_DebugName;
    };

    struct BufferInitialData
    {
        const void* m_Data = nullptr;
        std::uint64_t m_SizeInBytes = 0;
    };

    class IRHIResource
    {
    public:
        virtual ~IRHIResource() = default;
    };

    class IRHIBuffer : public IRHIResource
    {
    public:
        ~IRHIBuffer() override = default;
        virtual const BufferDesc& GetDesc() const noexcept = 0;
    };

    class IRHIFence
    {
    public:
        virtual ~IRHIFence() = default;
        virtual std::uint64_t GetCompletedValue() const = 0;
        virtual void WaitForValue(std::uint64_t value) = 0;
    };
}
