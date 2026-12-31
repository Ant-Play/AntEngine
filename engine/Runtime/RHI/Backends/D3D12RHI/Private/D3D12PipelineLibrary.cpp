#include "D3D12PipelineLibrary.h"

#include "IO/AtomicFileWriter.h"
#include "IO/NativeIoPath.h"
#include "Logging/Log.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <format>
#include <fstream>
#include <iterator>
#include <span>
#include <type_traits>
#include <utility>

ANT_DEFINE_LOG_CATEGORY_STATIC(LogD3D12PipelineLibrary, Log, VeryVerbose);

namespace Ant::D3D12
{
    namespace
    {
        using namespace std::chrono;
        using Core::ToNativeIoPath;
        constexpr GUID RootKey{0xb751adf9, 0x2ad1, 0x44b4, {0xb1,0xea,0xac,0x34,0x93,0x9d,0x1e,0x60}};
        constexpr GUID BackingKey{0x36231d35, 0xfc1f, 0x4786, {0x91,0x2b,0x4d,0x68,0x72,0x59,0xc1,0xab}};
        constexpr std::size_t MaxBytes = 128u * 1024 * 1024;
        constexpr std::uint64_t MaxEntries = 4096;
        constexpr std::string_view Magic = "ANTPSO01";

        // CreatePipelineLibrary borrows its initial bytes. Pin them on the
        // native library even if a PSO or command list outlives our wrapper.
        class LibraryData final : public IUnknown
        {
        public:
            HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override
            {
                if (!out) return E_POINTER;
                *out = nullptr;
                if (id != __uuidof(IUnknown)) return E_NOINTERFACE;
                *out = static_cast<IUnknown*>(this);
                AddRef();
                return S_OK;
            }
            ULONG STDMETHODCALLTYPE AddRef() override { return ++m_Count; }
            ULONG STDMETHODCALLTYPE Release() override
            {
                const auto left = --m_Count;
                if (!left) delete this;
                return left;
            }
            std::string bytes;

        private:
            std::atomic<ULONG> m_Count{1};
        };

        class KeyBuilder
        {
        public:
            template<class... Values>
            void Add(const Values&... values)
            {
                static_assert(((std::is_scalar_v<Values> && !std::is_pointer_v<Values>) && ...));
                (m_Hash.Update(std::as_bytes(std::span(&values, 1))), ...);
            }
            void Block(const void* data, std::size_t size)
            {
                Add(static_cast<std::uint64_t>(size));
                if (size)
                    m_Hash.Update({static_cast<const std::byte*>(data), size});
            }
            void Text(std::string_view text) { Block(text.data(), text.size()); }
            void Shader(const D3D12_SHADER_BYTECODE& code)
            {
                Block(code.pShaderBytecode, code.BytecodeLength);
            }
            Sha256Digest Finish() { return m_Hash.Finalize(); }

        private:
            Sha256Hasher m_Hash;
        };

        std::optional<Sha256Digest> Fingerprint(ID3D12RootSignature* root) noexcept
        {
            Sha256Digest digest;
            UINT size = sizeof(digest);
            if (!root || FAILED(root->GetPrivateData(RootKey, &size, digest.data())) || size != sizeof(digest))
                return std::nullopt;
            return digest;
        }

        std::wstring EntryName(const Sha256Digest& digest)
        {
            std::wstring name;
            name.reserve(64);
            constexpr auto* digits = L"0123456789abcdef";
            for (auto byte : digest)
            {
                name.push_back(digits[byte >> 4]);
                name.push_back(digits[byte & 15]);
            }
            return name;
        }

        Sha256Digest Checksum(std::string_view bytes)
        {
            return ComputeSha256(std::as_bytes(std::span(bytes.data(), bytes.size())));
        }
    }

    void IdentifyPipelineRoot(ID3D12RootSignature& root, ID3DBlob& signature) noexcept
    {
        const auto hash = ComputeSha256({static_cast<const std::byte*>(signature.GetBufferPointer()),
                                         signature.GetBufferSize()});
        // Failure only opts this root out of the optional persistent cache.
        (void)root.SetPrivateData(RootKey, static_cast<UINT>(hash.size()), hash.data());
    }

    std::optional<Sha256Digest> GraphicsLibraryKey(const D3D12_GRAPHICS_PIPELINE_STATE_DESC& d,
                                                   const Sha256Digest& root)
    {
        if (d.StreamOutput.NumEntries || d.StreamOutput.NumStrides || d.StreamOutput.RasterizedStream ||
            d.CachedPSO.CachedBlobSizeInBytes || (d.InputLayout.NumElements && !d.InputLayout.pInputElementDescs))
            return std::nullopt;
        KeyBuilder key;
        key.Text("graphics-v1");
        key.Block(root.data(), root.size());
        for (const auto& shader : {d.VS, d.PS, d.DS, d.HS, d.GS})
        {
            if (shader.BytecodeLength && !shader.pShaderBytecode) return std::nullopt;
            key.Shader(shader);
        }
        key.Add(d.BlendState.AlphaToCoverageEnable, d.BlendState.IndependentBlendEnable);
        for (const auto& blend : d.BlendState.RenderTarget)
            key.Add(blend.BlendEnable, blend.LogicOpEnable, blend.SrcBlend, blend.DestBlend, blend.BlendOp,
                blend.SrcBlendAlpha, blend.DestBlendAlpha, blend.BlendOpAlpha, blend.LogicOp, blend.RenderTargetWriteMask);
        const auto& r = d.RasterizerState;
        key.Add(d.SampleMask, r.FillMode, r.CullMode, r.FrontCounterClockwise, r.DepthBias, r.DepthBiasClamp,
            r.SlopeScaledDepthBias, r.DepthClipEnable, r.MultisampleEnable, r.AntialiasedLineEnable,
            r.ForcedSampleCount, r.ConservativeRaster);
        const auto& depth = d.DepthStencilState;
        key.Add(depth.DepthEnable, depth.DepthWriteMask, depth.DepthFunc, depth.StencilEnable,
            depth.StencilReadMask, depth.StencilWriteMask);
        for (const auto& face : {depth.FrontFace, depth.BackFace})
            key.Add(face.StencilFailOp, face.StencilDepthFailOp, face.StencilPassOp, face.StencilFunc);
        key.Add(d.InputLayout.NumElements);
        for (UINT i = 0; i < d.InputLayout.NumElements; ++i)
        {
            const auto& element = d.InputLayout.pInputElementDescs[i];
            if (!element.SemanticName) return std::nullopt;
            key.Text(element.SemanticName);
            key.Add(element.SemanticIndex, element.Format, element.InputSlot, element.AlignedByteOffset,
                element.InputSlotClass, element.InstanceDataStepRate);
        }
        key.Add(d.IBStripCutValue, d.PrimitiveTopologyType, d.NumRenderTargets);
        for (const auto format : d.RTVFormats) key.Add(format);
        key.Add(d.DSVFormat, d.SampleDesc.Count, d.SampleDesc.Quality, d.NodeMask, d.Flags);
        return key.Finish();
    }

    std::optional<Sha256Digest> ComputeLibraryKey(const D3D12_COMPUTE_PIPELINE_STATE_DESC& d,
                                                  const Sha256Digest& root)
    {
        if (d.CachedPSO.CachedBlobSizeInBytes || !d.CS.pShaderBytecode || !d.CS.BytecodeLength)
            return std::nullopt;
        KeyBuilder key;
        key.Text("compute-v1");
        key.Block(root.data(), root.size());
        key.Shader(d.CS);
        key.Add(d.NodeMask, d.Flags);
        return key.Finish();
    }

    std::shared_ptr<D3D12PipelineLibrary> D3D12PipelineLibrary::Open(
        ID3D12Device& device, const DXGI_ADAPTER_DESC1& adapter, std::string_view driver,
        const std::filesystem::path& directory) noexcept
    {
        if (directory.empty()) return {};
        if (driver.empty())
        {
            ANT_LOG(LogD3D12PipelineLibrary, Display, "No driver identity for a pipeline library");
            return {};
        }
        try
        {
            D3D12_FEATURE_DATA_SHADER_CACHE features{};
            ComPtr<ID3D12Device1> device1;
            if (FAILED(device.CheckFeatureSupport(D3D12_FEATURE_SHADER_CACHE, &features, sizeof(features))) ||
                !(features.SupportFlags & D3D12_SHADER_CACHE_SUPPORT_LIBRARY) ||
                FAILED(device.QueryInterface(IID_PPV_ARGS(&device1))))
            {
                ANT_LOG(LogD3D12PipelineLibrary, Display, "D3D12 driver has no pipeline library support");
                return {};
            }
            std::shared_ptr<D3D12PipelineLibrary> cache(new D3D12PipelineLibrary());
            if (cache->Initialize(*device1.Get(), adapter, driver, directory))
                return cache;
        }
        catch (const std::exception& error)
        {
            ANT_LOG(LogD3D12PipelineLibrary, Warning, "Skipping local pipeline library: {}", error.what());
        }
        return {};
    }

    bool D3D12PipelineLibrary::Initialize(ID3D12Device1& device, const DXGI_ADAPTER_DESC1& adapter,
        std::string_view driver, const std::filesystem::path& directory)
    {
        KeyBuilder key;
        key.Add(adapter.VendorId, adapter.DeviceId, adapter.SubSysId, adapter.Revision);
        key.Text(driver);
        m_Adapter = key.Finish();
        m_Path = directory / std::format("Device-{:04x}-{:04x}-{:08x}-{}.antpso",
            adapter.VendorId, adapter.DeviceId, adapter.SubSysId, adapter.Revision);
        const auto start = steady_clock::now();
        const bool present = std::filesystem::exists(ToNativeIoPath(m_Path));
        if (!present || !Load(device))
        {
            m_Known.clear();
            m_Library.Reset();
            if (present)
                ANT_LOG(LogD3D12PipelineLibrary, Display, "Ignoring incompatible or incomplete pipeline library");
            if (FAILED(device.CreatePipelineLibrary(nullptr, 0, IID_PPV_ARGS(&m_Library))))
                return false;
        }
        ANT_LOG(LogD3D12PipelineLibrary, Display, "Pipeline library opened entries={} ms={:.3f}",
            m_Known.size(), duration<double, std::milli>(steady_clock::now() - start).count());
        return true;
    }

    bool D3D12PipelineLibrary::Load(ID3D12Device1& device)
    {
        // Compact local cache: magic, adapter/driver identity, 64-bit count,
        // sorted keys, driver data and a checksum over all preceding bytes.
        const auto native = ToNativeIoPath(m_Path);
        if (!std::filesystem::is_regular_file(native) || std::filesystem::is_symlink(native))
            return false;
        const auto size = std::filesystem::file_size(native);
        if (size > MaxBytes) return false;
        if (!size)
        {
            m_Original = IO::AtomicFileWriter::ComputeFingerprint("").ToHexString();
            return false;
        }
        ComPtr<LibraryData> owner;
        owner.Attach(new LibraryData());
        auto& bytes = owner->bytes;
        bytes.resize(static_cast<std::size_t>(size));
        std::ifstream stream(native, std::ios::binary);
        if (!stream.read(bytes.data(), static_cast<std::streamsize>(bytes.size())) ||
            stream.peek() != std::char_traits<char>::eof())
            return false;
        m_Original = IO::AtomicFileWriter::ComputeFingerprint(bytes).ToHexString();
        constexpr auto header = Magic.size() + sizeof(Sha256Digest) + sizeof(std::uint64_t);
        if (bytes.size() <= header + sizeof(Sha256Digest) || !bytes.starts_with(Magic))
            return false;
        const std::string_view data(bytes.data(), bytes.size() - sizeof(Sha256Digest));
        if (std::memcmp(data.data() + Magic.size(), m_Adapter.data(), m_Adapter.size()) != 0 ||
            std::memcmp(bytes.data() + data.size(), Checksum(data).data(), sizeof(Sha256Digest)) != 0)
            return false;
        std::uint64_t count{};
        std::memcpy(&count, data.data() + header - sizeof(count), sizeof(count));
        if (count == 0 || count > MaxEntries || count * sizeof(Sha256Digest) >= data.size() - header)
            return false;
        auto offset = header;
        for (std::uint64_t i = 0; i < count; ++i)
        {
            Sha256Digest name;
            std::memcpy(name.data(), data.data() + offset, name.size());
            if (!m_Known.insert(name).second)
                return false;
            offset += name.size();
        }
        if (FAILED(device.CreatePipelineLibrary(data.data() + offset, data.size() - offset,
                IID_PPV_ARGS(&m_Library))))
            return false;
        if (FAILED(m_Library->SetPrivateDataInterface(BackingKey, owner.Get())))
        {
            m_Library.Reset();
            return false;
        }
        return true;
    }

    D3D12PipelineLibrary::~D3D12PipelineLibrary() noexcept
    {
        if (!m_Library) return;
        RunCleanupNoThrow([&] {
            const auto start = steady_clock::now();
            if (m_Stores.load()) Save();
            ANT_LOG(LogD3D12PipelineLibrary, Display,
                "Pipeline library closed hits={} misses={} stored={} rejected={} flushMs={:.3f}",
                m_Hits.load(), m_Misses.load(), m_Stores.load(), m_Rejected.load(),
                duration<double, std::milli>(steady_clock::now() - start).count());
        });
    }

    void D3D12PipelineLibrary::Save()
    {
        // No writer remains: both the device and all command-list jobs have
        // released their shared ownership. Do not stall a frame on serialization.
        const auto size = m_Library->GetSerializedSize();
        const std::uint64_t count = m_Known.size();
        if (!size || !count || count > MaxEntries) return;
        std::string bytes(Magic);
        const auto append = [&](const Sha256Digest& value) {
            bytes.append(reinterpret_cast<const char*>(value.data()), value.size());
        };
        append(m_Adapter);
        bytes.append(reinterpret_cast<const char*>(&count), sizeof(count));
        for (const auto& key : m_Known) append(key);
        const auto prefix = bytes.size();
        if (size > MaxBytes - prefix - sizeof(Sha256Digest)) return;
        bytes.resize(prefix + size);
        if (FAILED(m_Library->Serialize(bytes.data() + prefix, size))) return;
        append(Checksum(bytes));
        std::filesystem::create_directories(ToNativeIoPath(m_Path.parent_path()));
        using namespace IO;
        auto pending = AtomicFileWriter::Prepare({.m_TargetPath=m_Path,.m_Content=bytes,
            .m_Operation=m_Original.empty()?AtomicFileOperation::InstallIfAbsent:AtomicFileOperation::ReplaceExisting});
        if (!pending || (!m_Original.empty() &&
            pending.GetValue().GetEvidence().m_Baseline.m_Content.ToHexString() != m_Original))
        {
            ANT_LOG(LogD3D12PipelineLibrary, Display, "Local library unavailable or updated by another session");
            return;
        }
        const auto saved = AtomicFileWriter::Commit(std::move(pending.GetValue()));
        if (saved.m_Result.IsCommitted())
            ANT_LOG(LogD3D12PipelineLibrary, Display, "Pipeline library saved entries={} bytes={}", count, bytes.size());
        else
            ANT_LOG(LogD3D12PipelineLibrary, Display, "Pipeline library write skipped: {}", saved.m_Result.m_Reason);
    }

    template<class LoadFn, class CreateFn>
    HRESULT D3D12PipelineLibrary::Resolve(const std::optional<Sha256Digest>& key,
        ComPtr<ID3D12PipelineState>& pipeline, LoadFn&& load, CreateFn&& create)
    {
        if (!key) return create();
        const auto name = EntryName(*key);
        // D3D12 allows concurrent loads except for the same PSO. Serialize
        // matching keys while keeping full cold compiles outside both locks.
        auto& entryLock = m_Locks[key->front() % m_Locks.size()];
        bool known;
        {
            std::lock_guard lock(m_IndexMutex);
            known = m_Known.contains(*key);
        }
        if (known)
        {
            std::lock_guard lock(entryLock);
            const HRESULT hr = load(name.c_str());
            if (SUCCEEDED(hr))
            {
                ++m_Hits;
                return hr;
            }
            pipeline.Reset();
            ++m_Rejected;
        }
        ++m_Misses;
        const auto hr = create();
        if (FAILED(hr) || known) return hr;
        std::lock_guard guard(entryLock);
        std::lock_guard lock(m_IndexMutex);
        if (m_Known.size() == MaxEntries || m_Known.contains(*key))
            return hr;
        if (SUCCEEDED(m_Library->StorePipeline(name.c_str(), pipeline.Get())))
        {
            m_Known.insert(*key);
            ++m_Stores;
        }
        else
            ++m_Rejected;
        return hr;
    }

    HRESULT D3D12PipelineLibrary::Graphics(ID3D12Device& device, const D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc,
        ComPtr<ID3D12PipelineState>& pipeline)
    {
        const auto root = Fingerprint(desc.pRootSignature);
        return Resolve(root ? GraphicsLibraryKey(desc, *root) : std::nullopt, pipeline,
            [&](const wchar_t* name) { return m_Library->LoadGraphicsPipeline(name, &desc, IID_PPV_ARGS(&pipeline)); },
            [&] { return device.CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pipeline)); });
    }

    HRESULT D3D12PipelineLibrary::Compute(ID3D12Device& device, const D3D12_COMPUTE_PIPELINE_STATE_DESC& desc,
        ComPtr<ID3D12PipelineState>& pipeline)
    {
        const auto root = Fingerprint(desc.pRootSignature);
        return Resolve(root ? ComputeLibraryKey(desc, *root) : std::nullopt, pipeline,
            [&](const wchar_t* name) { return m_Library->LoadComputePipeline(name, &desc, IID_PPV_ARGS(&pipeline)); },
            [&] { return device.CreateComputePipelineState(&desc, IID_PPV_ARGS(&pipeline)); });
    }
}
