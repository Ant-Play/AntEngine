#pragma once

#include "D3D12Helpers.h"
#include "Cryptography/Sha256.h"

#include <atomic>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <set>

namespace Ant::D3D12
{
    // Keys include the serialized root signature and complete PSO inputs,
    // independent of addresses, object names, padding and load order.
    [[nodiscard]] std::optional<Sha256Digest> GraphicsLibraryKey(
        const D3D12_GRAPHICS_PIPELINE_STATE_DESC&, const Sha256Digest& root);
    [[nodiscard]] std::optional<Sha256Digest> ComputeLibraryKey(
        const D3D12_COMPUTE_PIPELINE_STATE_DESC&, const Sha256Digest& root);

    class D3D12PipelineLibrary final
    {
    public:
        static std::shared_ptr<D3D12PipelineLibrary> Open(
            ID3D12Device&, const DXGI_ADAPTER_DESC1&, std::string_view driver,
            const std::filesystem::path& directory) noexcept;
        ~D3D12PipelineLibrary() noexcept;

        HRESULT Graphics(ID3D12Device&, const D3D12_GRAPHICS_PIPELINE_STATE_DESC&,
            ComPtr<ID3D12PipelineState>&);
        HRESULT Compute(ID3D12Device&, const D3D12_COMPUTE_PIPELINE_STATE_DESC&,
            ComPtr<ID3D12PipelineState>&);

    private:
        D3D12PipelineLibrary() = default;
        bool Initialize(ID3D12Device1&, const DXGI_ADAPTER_DESC1&, std::string_view driver,
                        const std::filesystem::path& directory);
        bool Load(ID3D12Device1&);
        void Save();
        template<class Load, class Create>
        HRESULT Resolve(const std::optional<Sha256Digest>&, ComPtr<ID3D12PipelineState>&, Load&&, Create&&);

        ComPtr<ID3D12PipelineLibrary> m_Library;
        std::filesystem::path m_Path;
        Sha256Digest m_Adapter{};
        std::string m_Original;
        std::mutex m_IndexMutex;
        std::set<Sha256Digest> m_Known;
        std::array<std::mutex, 64> m_Locks;
        std::atomic_uint32_t m_Hits{}, m_Stores{}, m_Misses{}, m_Rejected{};
    };
}
