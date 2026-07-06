#include "RHIBackend.h"

#include <array>
#include <stdexcept>
#include <string>

namespace Ant::RHI
{
    namespace
    {
        constexpr std::size_t BackendSlotCount = 3;

        constexpr std::size_t ToBackendSlot(RHIBackendType backend)
        {
            switch (backend)
            {
            case RHIBackendType::Default:
                return 0;
            case RHIBackendType::D3D12:
                return 1;
            case RHIBackendType::Null:
                return 2;
            default:
                throw std::invalid_argument("Unknown RHI backend type");
            }
        }

        std::array<RHIDeviceFactory, BackendSlotCount>& GetBackendFactories()
        {
            static std::array<RHIDeviceFactory, BackendSlotCount> s_Factories{};
            return s_Factories;
        }
    }

    void RegisterBackend(RHIBackendType backend, RHIDeviceFactory factory)
    {
        if (backend == RHIBackendType::Default)
        {
            throw std::invalid_argument("Default is not a concrete RHI backend");
        }
        if (factory == nullptr)
        {
            throw std::invalid_argument("Cannot register a null RHI backend factory");
        }

        RHIDeviceFactory& slot = GetBackendFactories()[ToBackendSlot(backend)];
        if (slot != nullptr && slot != factory)
        {
            throw std::logic_error("RHI backend already registered with a different factory");
        }

        slot = factory;
    }

    bool IsBackendRegistered(RHIBackendType backend) noexcept
    {
        if (backend == RHIBackendType::Default)
        {
            return IsBackendRegistered(RHIBackendType::D3D12) ||
                IsBackendRegistered(RHIBackendType::Null);
        }

        return GetBackendFactories()[ToBackendSlot(backend)] != nullptr;
    }

    const char* GetBackendName(RHIBackendType backend) noexcept
    {
        switch (backend)
        {
        case RHIBackendType::Default:
            return "Default";
        case RHIBackendType::D3D12:
            return "D3D12";
        case RHIBackendType::Null:
            return "Null";
        default:
            return "Unknown";
        }
    }

    RHIBackendType ResolveBackendType(RHIBackendType requestedBackend)
    {
        if (requestedBackend != RHIBackendType::Default)
        {
            if (!IsBackendRegistered(requestedBackend))
            {
                throw std::runtime_error(
                    std::string("RHI backend is not registered: ") +
                    GetBackendName(requestedBackend));
            }

            return requestedBackend;
        }

        if (IsBackendRegistered(RHIBackendType::D3D12))
        {
            return RHIBackendType::D3D12;
        }
        if (IsBackendRegistered(RHIBackendType::Null))
        {
            return RHIBackendType::Null;
        }

        throw std::runtime_error("No RHI backend is registered");
    }

    std::unique_ptr<IRHIDevice> CreateDevice(const DeviceDesc& desc)
    {
        DeviceDesc resolvedDesc = desc;
        resolvedDesc.m_Backend = ResolveBackendType(desc.m_Backend);

        RHIDeviceFactory factory = GetBackendFactories()[ToBackendSlot(resolvedDesc.m_Backend)];
        if (factory == nullptr)
        {
            throw std::runtime_error(
                std::string("RHI backend factory is missing: ") +
                GetBackendName(resolvedDesc.m_Backend));
        }

        return factory(resolvedDesc);
    }
}
