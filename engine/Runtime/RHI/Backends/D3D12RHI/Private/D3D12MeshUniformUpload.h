#pragma once

#include "D3D12Helpers.h"

#include "RHIDevice.h"
#include "MeshShaderLayout.h"

#include <cstdint>
#include <memory>
#include <array>
#include <vector>

namespace Ant::D3D12
{
    constexpr std::uint64_t D3D12ConstantBufferAlignment = 256u;

    constexpr std::uint64_t AlignConstantBufferSize(std::uint64_t sizeInBytes) noexcept
    {
        return (sizeInBytes + D3D12ConstantBufferAlignment - 1u) &
            ~(D3D12ConstantBufferAlignment - 1u);
    }

    using D3D12MeshPrimitiveUniformConstants = Ant::Render::MeshPrimitiveShaderConstants;
    using D3D12MeshViewUniformConstants = Ant::Render::MeshViewShaderConstants;
    using D3D12ForwardLightUniformConstants = Ant::Render::ForwardLightShaderConstants;

    struct D3D12MeshUniformGpuBindings
    {
        D3D12_GPU_VIRTUAL_ADDRESS m_PrimitiveConstantBuffer = 0;
        D3D12_GPU_VIRTUAL_ADDRESS m_ViewConstantBuffer = 0;
        D3D12_GPU_VIRTUAL_ADDRESS m_ForwardLightConstantBuffer = 0;
        D3D12_GPU_VIRTUAL_ADDRESS m_SkinConstantBuffer = 0;
    };

    D3D12MeshPrimitiveUniformConstants MakeD3D12MeshPrimitiveUniformConstants(
        const Ant::RHI::MeshPrimitiveUniformData& uniformData);
    D3D12MeshViewUniformConstants MakeD3D12MeshViewUniformConstants(
        const Ant::RHI::MeshViewUniformData& uniformData);
    D3D12ForwardLightUniformConstants MakeD3D12ForwardLightUniformConstants(
        const Ant::RHI::MeshForwardLightUniformData& uniformData);

    class D3D12FrameUploadArena final
    {
    public:
        D3D12FrameUploadArena(std::uint64_t pageBytes, std::uint64_t limitBytes, std::string_view name);
        ~D3D12FrameUploadArena();

        D3D12FrameUploadArena(const D3D12FrameUploadArena&) = delete;
        D3D12FrameUploadArena& operator=(const D3D12FrameUploadArena&) = delete;

        void Reset() noexcept;
        void ReservePages(ID3D12Device* device, std::size_t count);
        [[nodiscard]] RHI::RecordingUploadArenaUsage GetUsage() const noexcept;
        [[nodiscard]] std::size_t GetPageBytes() const noexcept { return static_cast<std::size_t>(m_PageBytes); }
        // Split a large copy at the current page boundary, respecting indivisible texture rows.
        [[nodiscard]] std::size_t TransferCapacity(std::uint64_t alignment, std::size_t unit = 1) const;
        struct Allocation
        {
            ID3D12Resource* m_Buffer;
            std::uint64_t m_Offset;
        };
        Allocation UploadRegion(ID3D12Device* device, RHI::RecordingUploadKind kind, std::span<const std::byte> data,
            std::uint64_t alignment);

        Allocation UploadTextureRows(ID3D12Device* device, std::span<const std::byte> data,
            std::uint32_t rowBytes, std::uint32_t sourcePitch, std::uint32_t targetPitch);

    private:
        friend class D3D12TransientUniformAllocator;
        Allocation ReserveRecorded(ID3D12Device* device, RHI::RecordingUploadKind kind,
            std::uint64_t bytes, std::uint64_t reservation, std::uint64_t alignment);
        struct UploadPage;
        [[nodiscard]] RHI::RecordingUploadKindUsage& CountRequest(RHI::RecordingUploadKind kind, std::size_t bytes) noexcept;
        Allocation UploadRecorded(ID3D12Device* device, RHI::RecordingUploadKind kind, std::span<const std::byte> data,
            std::uint64_t reservation, std::uint64_t alignment);
        [[noreturn]] void ThrowExhausted(RHI::RecordingUploadKind kind, std::uint64_t bytes,
            std::uint64_t reservation, std::uint64_t alignment) const;

        std::vector<std::unique_ptr<UploadPage>> m_Pages;
        const std::uint64_t m_PageBytes;
        const std::string_view m_Name;
        std::size_t m_CurrentPage = 0;
        RHI::RecordingUploadArenaUsage m_Usage;
    };

    class D3D12TransientUniformAllocator final
    {
    public:
        void Reset() noexcept;
        void ReservePages(ID3D12Device* device, std::size_t count) { m_Arena.ReservePages(device, count); }
        [[nodiscard]] RHI::RecordingUploadArenaUsage GetUsage() const noexcept { return m_Arena.GetUsage(); }
        D3D12_GPU_VIRTUAL_ADDRESS Upload(ID3D12Device* device, const void* data, std::uint64_t sizeInBytes,
            RHI::RecordingUploadKind kind = RHI::RecordingUploadKind::Programmable);

    private:
        struct CachedConstant
        {
            RHI::RecordingUploadKind m_Kind;
            std::uint32_t m_Offset = 0;
            std::uint32_t m_Size = 0;
            std::uint32_t m_Next = 0;
            std::uint64_t m_Key = 0;
            D3D12_GPU_VIRTUAL_ADDRESS m_Address = 0;
        };

        // Many CBVs can share one mapped page. A view is still limited to
        // D3D12's 64 KiB, independently of the allocation granularity.
        D3D12FrameUploadArena m_Arena{1024ull * 1024, 16ull * 1024 * 1024, "constant"};
        // One-based indices remain valid as the vectors grow. No mapped GPU
        // memory is read back to compare constants.
        std::array<std::uint32_t, 4096> m_Heads{};
        std::array<std::uint32_t, RHI::RecordingUploadKindCount> m_Last{};
        std::vector<CachedConstant> m_Cache;
        std::vector<std::byte> m_ConstantBytes;
    };

    D3D12MeshUniformGpuBindings UploadMeshUniformData(
        ID3D12Device* device,
        D3D12TransientUniformAllocator& allocator,
        const Ant::RHI::MeshUniformData& uniformData,
        const Ant::RHI::MaterialBinding* material = nullptr,
        bool uploadForwardLighting = true);
}
