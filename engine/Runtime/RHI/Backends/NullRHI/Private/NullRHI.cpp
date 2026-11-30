#include "NullRHI.h"

#include "RHIBackend.h"

#include <cstdint>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Ant::NullRHI
{
    namespace
    {
        class NullBuffer final : public Ant::RHI::IRHIBuffer
        {
        public:
            NullBuffer(Ant::RHI::BufferDesc desc, const Ant::RHI::BufferInitialData* initialData)
                : m_Desc(std::move(desc))
                , m_CurrentAccess(Ant::RHI::GetDefaultBufferAccess(m_Desc.m_Usage))
            {
                if (initialData != nullptr && initialData->m_Data != nullptr)
                {
                    const auto* begin = static_cast<const std::uint8_t*>(initialData->m_Data);
                    m_Bytes.assign(begin, begin + initialData->m_SizeInBytes);
                }
            }

            const Ant::RHI::BufferDesc& GetDesc() const noexcept override
            {
                return m_Desc;
            }

            Ant::RHI::ResourceAccess GetCurrentAccess() const noexcept override
            {
                return m_CurrentAccess;
            }

            void SetCurrentAccess(Ant::RHI::ResourceAccess access) noexcept override
            {
                m_CurrentAccess = access;
            }

        private:
            Ant::RHI::BufferDesc m_Desc;
            Ant::RHI::ResourceAccess m_CurrentAccess = Ant::RHI::ResourceAccess::Unknown;
            std::vector<std::uint8_t> m_Bytes;
        };

        class NullShaderResourceView final : public Ant::RHI::IRHIShaderResourceView
        {
        public:
            NullShaderResourceView(const Ant::RHI::IRHITexture& texture, std::string debugName)
                : m_Texture(texture)
                , m_DebugName(std::move(debugName))
            {
            }

            const Ant::RHI::IRHITexture& GetTexture() const noexcept override
            {
                return m_Texture;
            }

            std::string_view GetDebugName() const noexcept override
            {
                return m_DebugName;
            }

        private:
            const Ant::RHI::IRHITexture& m_Texture;
            std::string m_DebugName;
        };

        class NullTexture final : public Ant::RHI::IRHITexture
        {
        public:
            NullTexture(
                Ant::RHI::TextureDesc desc,
                const Ant::RHI::TextureInitialData* initialData)
                : m_Desc(std::move(desc))
                , m_CurrentAccess(
                    Ant::RHI::HasTextureUsage(m_Desc.m_Usage, Ant::RHI::TextureUsage::ShaderResource)
                        ? Ant::RHI::ResourceAccess::ShaderResource
                        : Ant::RHI::ResourceAccess::Unknown)
            {
                if (Ant::RHI::HasTextureUsage(m_Desc.m_Usage, Ant::RHI::TextureUsage::ShaderResource))
                {
                    m_DefaultShaderResourceView =
                        Ant::MakeUnique<NullShaderResourceView>(*this, m_Desc.m_DebugName + ".SRV");
                }

                if (initialData != nullptr && initialData->m_Data != nullptr)
                {
                    const auto* begin = static_cast<const std::uint8_t*>(initialData->m_Data);
                    m_Bytes.assign(begin, begin + initialData->m_SizeInBytes);
                }
            }

            const Ant::RHI::TextureDesc& GetDesc() const noexcept override
            {
                return m_Desc;
            }

            const Ant::RHI::IRHIShaderResourceView* GetDefaultShaderResourceView() const noexcept override
            {
                return m_DefaultShaderResourceView.get();
            }

            Ant::RHI::ResourceAccess GetCurrentAccess() const noexcept override
            {
                return m_CurrentAccess;
            }

            void SetCurrentAccess(Ant::RHI::ResourceAccess access) noexcept override
            {
                m_CurrentAccess = access;
            }

        private:
            Ant::RHI::TextureDesc m_Desc;
            Ant::UniquePtr<NullShaderResourceView> m_DefaultShaderResourceView;
            Ant::RHI::ResourceAccess m_CurrentAccess = Ant::RHI::ResourceAccess::Unknown;
            std::vector<std::uint8_t> m_Bytes;
        };

        class NullSampler final : public Ant::RHI::IRHISampler
        {
        public:
            explicit NullSampler(Ant::RHI::SamplerDesc desc)
                : m_Desc(std::move(desc))
            {
            }

            const Ant::RHI::SamplerDesc& GetDesc() const noexcept override
            {
                return m_Desc;
            }

        private:
            Ant::RHI::SamplerDesc m_Desc;
        };

        class NullSwapChain final : public Ant::RHI::IRHISwapChain
        {
        public:
            explicit NullSwapChain(Ant::RHI::SwapChainDesc desc)
                : m_Desc(std::move(desc))
            {
            }

            std::uint32_t GetCurrentBackBufferIndex() const override
            {
                return m_CurrentBackBufferIndex;
            }

            void Resize(std::uint32_t width, std::uint32_t height) override
            {
                if (width == 0 || height == 0)
                {
                    throw std::invalid_argument("NullRHI swap chain resize dimensions must be non-zero");
                }

                m_Desc.m_Width = width;
                m_Desc.m_Height = height;
                m_CurrentBackBufferIndex = 0;
            }

            void Present(bool) override
            {
                ++m_PresentCount;
                m_CurrentBackBufferIndex =
                    (m_CurrentBackBufferIndex + 1) % m_Desc.m_BackBufferCount;
            }

        private:
            Ant::RHI::SwapChainDesc m_Desc;
            std::uint64_t m_PresentCount = 0;
            std::uint32_t m_CurrentBackBufferIndex = 0;
        };

        enum class NullRenderPassKind
        {
            None,
            SwapChain,
            Texture,
        };

        class NullCommandList final : public Ant::RHI::IRHICommandList
        {
            enum class Phase
            {
                Idle,
                Recording,
                ReadyForSubmit,
            };

        public:
            void Begin() override
            {
                if (m_Phase != Phase::Idle)
                {
                    throw std::logic_error("NullRHI command list is recording or awaiting submission");
                }

                m_Phase = Phase::Recording;
                m_bRecordedRenderPass = false;
                m_ActiveRenderPass = NullRenderPassKind::None;
                m_CurrentTextureRenderTarget = nullptr;
                m_CurrentMaterialBinding = {};
            }

            void Transition(const Ant::RHI::ResourceTransitionDesc& desc) override
            {
                EnsureRecording();
                if (desc.m_Resource == nullptr)
                {
                    throw std::invalid_argument("NullRHI transition requires a resource");
                }
                if (desc.m_After == Ant::RHI::ResourceAccess::Unknown)
                {
                    throw std::invalid_argument("NullRHI transition requires a known target access");
                }
                ValidateTransitionResource(*desc.m_Resource, desc.m_After);
                if (desc.m_Before == desc.m_After)
                {
                    return;
                }

                desc.m_Resource->SetCurrentAccess(desc.m_After);
            }

            void BeginSwapChainRenderPass(
                Ant::RHI::IRHISwapChain& swapChain,
                const Ant::RHI::SwapChainRenderPassDesc& desc) override
            {
                EnsureRecording();
                EnsureNoActiveRenderPass();
                ValidateSwapChain(swapChain);
                ValidateDepthAttachment(desc.m_DepthAttachment);

                m_ActiveRenderPass = NullRenderPassKind::SwapChain;
                m_CurrentSwapChain = &swapChain;
                m_bRecordedRenderPass = true;
            }

            void EndSwapChainRenderPass(Ant::RHI::IRHISwapChain& swapChain) override
            {
                EnsureRecording();
                ValidateSwapChain(swapChain);
                if (m_ActiveRenderPass != NullRenderPassKind::SwapChain || m_CurrentSwapChain != &swapChain)
                {
                    throw std::logic_error("NullRHI render pass is not active on this swap chain");
                }

                m_CurrentSwapChain = nullptr;
                m_ActiveRenderPass = NullRenderPassKind::None;
            }

            void BeginTextureRenderPass(const Ant::RHI::TextureRenderPassDesc& desc) override
            {
                EnsureRecording();
                EnsureNoActiveRenderPass();
                if (desc.m_ColorTarget == nullptr)
                {
                    throw std::invalid_argument("NullRHI texture render pass requires a color target");
                }
                NullTexture& colorTarget = ValidateTexture(*desc.m_ColorTarget);
                if (!Ant::RHI::HasTextureUsage(
                        colorTarget.GetDesc().m_Usage,
                        Ant::RHI::TextureUsage::RenderTarget))
                {
                    throw std::invalid_argument("NullRHI texture render pass target is not a render target");
                }
                ValidateDepthAttachment(desc.m_DepthAttachment);

                desc.m_ColorTarget->SetCurrentAccess(Ant::RHI::ResourceAccess::RenderTarget);
                m_CurrentTextureRenderTarget = &colorTarget;
                m_ActiveRenderPass = NullRenderPassKind::Texture;
                m_bRecordedRenderPass = true;
            }

            void EndTextureRenderPass() override
            {
                EnsureRecording();
                if (m_ActiveRenderPass != NullRenderPassKind::Texture)
                {
                    throw std::logic_error("NullRHI texture render pass is not active");
                }

                if (m_CurrentTextureRenderTarget != nullptr &&
                    Ant::RHI::HasTextureUsage(
                        m_CurrentTextureRenderTarget->GetDesc().m_Usage,
                        Ant::RHI::TextureUsage::ShaderResource))
                {
                    m_CurrentTextureRenderTarget->SetCurrentAccess(
                        Ant::RHI::ResourceAccess::ShaderResource);
                }
                m_CurrentTextureRenderTarget = nullptr;
                m_ActiveRenderPass = NullRenderPassKind::None;
            }

            void SetMeshTransformConstants(const Ant::RHI::MeshTransformConstants&) override
            {
                EnsureActiveRenderPass();
            }

            void SetMeshUniformData(const Ant::RHI::MeshUniformData&) override
            {
                EnsureActiveRenderPass();
            }

            void SetMaterialBinding(const Ant::RHI::MaterialBinding& binding) override
            {
                EnsureActiveRenderPass();
                ValidateMaterialBinding(binding);
                m_CurrentMaterialBinding = binding;
            }

            void DrawMesh(const Ant::RHI::DrawMeshDesc& desc) override
            {
                EnsureActiveRenderPass();
                ValidateDraw(desc);
                ++m_DrawCount;
            }

            void End() override
            {
                EnsureRecording();
                if (m_ActiveRenderPass != NullRenderPassKind::None)
                {
                    throw std::logic_error("NullRHI command list ended with an active render pass");
                }
                if (!m_bRecordedRenderPass)
                {
                    throw std::logic_error("NullRHI command list ended without recording a render pass");
                }

                m_Phase = Phase::ReadyForSubmit;
            }

            void MarkSubmitted()
            {
                if (m_Phase != Phase::ReadyForSubmit)
                {
                    throw std::logic_error("NullRHI queue requires an ended, unsubmitted command list");
                }
                m_Phase = Phase::Idle;
            }

        private:
            void EnsureRecording() const
            {
                if (m_Phase != Phase::Recording)
                {
                    throw std::logic_error("NullRHI command list is not recording");
                }
            }

            void EnsureNoActiveRenderPass() const
            {
                if (m_ActiveRenderPass != NullRenderPassKind::None)
                {
                    throw std::logic_error("NullRHI render passes cannot be nested");
                }
            }

            void EnsureActiveRenderPass() const
            {
                EnsureRecording();
                if (m_ActiveRenderPass == NullRenderPassKind::None)
                {
                    throw std::logic_error("NullRHI draw commands require an active render pass");
                }
            }

            static void ValidateSwapChain(Ant::RHI::IRHISwapChain& swapChain)
            {
                if (dynamic_cast<NullSwapChain*>(&swapChain) == nullptr)
                {
                    throw std::invalid_argument("NullRHI command list received a non-NullRHI swap chain");
                }
            }

            static NullTexture& ValidateTexture(Ant::RHI::IRHITexture& texture)
            {
                auto* nullTexture = dynamic_cast<NullTexture*>(&texture);
                if (nullTexture == nullptr)
                {
                    throw std::invalid_argument("NullRHI command list received a non-NullRHI texture");
                }

                return *nullTexture;
            }

            static const NullTexture& ValidateTexture(const Ant::RHI::IRHITexture& texture)
            {
                const auto* nullTexture = dynamic_cast<const NullTexture*>(&texture);
                if (nullTexture == nullptr)
                {
                    throw std::invalid_argument("NullRHI command list received a non-NullRHI texture");
                }

                return *nullTexture;
            }

            static const NullShaderResourceView& ValidateShaderResourceView(
                const Ant::RHI::IRHIShaderResourceView& view)
            {
                const auto* nullView = dynamic_cast<const NullShaderResourceView*>(&view);
                if (nullView == nullptr)
                {
                    throw std::invalid_argument("NullRHI command list received a non-NullRHI texture view");
                }

                return *nullView;
            }

            static NullSampler& ValidateSampler(Ant::RHI::IRHISampler& sampler)
            {
                auto* nullSampler = dynamic_cast<NullSampler*>(&sampler);
                if (nullSampler == nullptr)
                {
                    throw std::invalid_argument("NullRHI command list received a non-NullRHI sampler");
                }

                return *nullSampler;
            }

            static void ValidateDepthAttachment(const Ant::RHI::DepthAttachmentDesc& desc)
            {
                if (desc.m_bEnabled && !Ant::RHI::GetFormatInfo(desc.m_Format).m_bIsDepthStencil)
                {
                    throw std::invalid_argument("NullRHI depth attachment requires a depth-stencil format");
                }
            }

            static void ValidateTransitionResource(
                Ant::RHI::IRHIResource& resource,
                Ant::RHI::ResourceAccess after)
            {
                if (auto* texture = dynamic_cast<NullTexture*>(&resource))
                {
                    const Ant::RHI::TextureUsage usage = texture->GetDesc().m_Usage;
                    switch (after)
                    {
                    case Ant::RHI::ResourceAccess::RenderTarget:
                        if (!Ant::RHI::HasTextureUsage(usage, Ant::RHI::TextureUsage::RenderTarget))
                        {
                            throw std::invalid_argument("NullRHI cannot transition texture to render target access");
                        }
                        return;
                    case Ant::RHI::ResourceAccess::ShaderResource:
                        if (!Ant::RHI::HasTextureUsage(usage, Ant::RHI::TextureUsage::ShaderResource))
                        {
                            throw std::invalid_argument("NullRHI cannot transition texture to shader resource access");
                        }
                        return;
                    case Ant::RHI::ResourceAccess::DepthWrite:
                        if (!Ant::RHI::HasTextureUsage(usage, Ant::RHI::TextureUsage::DepthStencil))
                        {
                            throw std::invalid_argument("NullRHI cannot transition texture to depth write access");
                        }
                        return;
                    case Ant::RHI::ResourceAccess::CopySource:
                    case Ant::RHI::ResourceAccess::CopyDest:
                        return;
                    default:
                        throw std::invalid_argument("NullRHI texture transition target is not supported");
                    }
                }

                if (auto* buffer = dynamic_cast<NullBuffer*>(&resource))
                {
                    if (after == Ant::RHI::ResourceAccess::VertexOrIndexBuffer)
                    {
                        const Ant::RHI::BufferUsage usage = buffer->GetDesc().m_Usage;
                        if (usage != Ant::RHI::BufferUsage::Vertex &&
                            usage != Ant::RHI::BufferUsage::Index)
                        {
                            throw std::invalid_argument("NullRHI cannot transition buffer to vertex/index access");
                        }
                    }
                    return;
                }

                throw std::invalid_argument("NullRHI transition received a resource from another backend");
            }

            static void ValidateDraw(const Ant::RHI::DrawMeshDesc& desc)
            {
                if (desc.m_VertexBuffer == nullptr || desc.m_IndexBuffer == nullptr)
                {
                    throw std::invalid_argument("NullRHI draw requires vertex and index buffers");
                }
                if (desc.m_IndexFormat != Ant::RHI::IndexFormat::Uint32)
                {
                    throw std::invalid_argument("NullRHI draw currently supports only uint32 index buffers");
                }
                if (dynamic_cast<NullBuffer*>(desc.m_VertexBuffer) == nullptr ||
                    dynamic_cast<NullBuffer*>(desc.m_IndexBuffer) == nullptr)
                {
                    throw std::invalid_argument("NullRHI draw received buffers from another backend");
                }
                if (desc.m_VertexStrideInBytes == 0 ||
                    desc.m_VertexStrideInBytes < (sizeof(float) * 3) ||
                    desc.m_VertexCount == 0 ||
                    desc.m_IndexCount == 0 ||
                    (desc.m_IndexCount % 3) != 0)
                {
                    throw std::invalid_argument("NullRHI draw received an invalid mesh draw description");
                }
                if (desc.m_BaseVertex != 0)
                {
                    throw std::invalid_argument("NullRHI draw currently requires BaseVertex 0");
                }

                const Ant::RHI::BufferDesc& vertexBufferDesc = desc.m_VertexBuffer->GetDesc();
                const Ant::RHI::BufferDesc& indexBufferDesc = desc.m_IndexBuffer->GetDesc();
                if (vertexBufferDesc.m_Usage != Ant::RHI::BufferUsage::Vertex ||
                    indexBufferDesc.m_Usage != Ant::RHI::BufferUsage::Index)
                {
                    throw std::invalid_argument("NullRHI draw received buffers with incorrect usages");
                }
                if (desc.m_VertexCount >
                    (std::numeric_limits<std::uint64_t>::max() / desc.m_VertexStrideInBytes))
                {
                    throw std::invalid_argument("NullRHI draw received vertex data that overflows size validation");
                }

                const std::uint64_t vertexBytes =
                    static_cast<std::uint64_t>(desc.m_VertexStrideInBytes) * desc.m_VertexCount;
                const std::uint64_t startIndexBytes =
                    static_cast<std::uint64_t>(desc.m_StartIndex) * sizeof(std::uint32_t);
                const std::uint64_t indexBytes =
                    static_cast<std::uint64_t>(desc.m_IndexCount) * sizeof(std::uint32_t);
                const std::uint64_t indexEndBytes = startIndexBytes + indexBytes;
                if (vertexBytes > vertexBufferDesc.m_SizeInBytes ||
                    startIndexBytes > indexEndBytes ||
                    indexEndBytes > indexBufferDesc.m_SizeInBytes)
                {
                    throw std::invalid_argument("NullRHI draw received buffer sizes that cannot contain the draw");
                }
            }

            static void ValidateMaterialBinding(const Ant::RHI::MaterialBinding& binding)
            {
                const bool bHasAlbedoTexture = Ant::RHI::HasMaterialBindingFlag(
                    binding.m_Flags,
                    Ant::RHI::MaterialBindingFlags::HasAlbedoTexture);
                if (!bHasAlbedoTexture)
                {
                    if (binding.m_BaseColor.m_View != nullptr || binding.m_BaseColor.m_Sampler != nullptr)
                    {
                        throw std::invalid_argument(
                            "NullRHI untextured material binding must not carry texture view or sampler objects");
                    }
                    return;
                }

                if (binding.m_BaseColor.m_View == nullptr || binding.m_BaseColor.m_Sampler == nullptr)
                {
                    throw std::invalid_argument("NullRHI textured material binding requires texture view and sampler");
                }

                const NullShaderResourceView& view = ValidateShaderResourceView(*binding.m_BaseColor.m_View);
                const NullTexture& texture = ValidateTexture(view.GetTexture());
                (void)ValidateSampler(*binding.m_BaseColor.m_Sampler);
                if (!Ant::RHI::HasTextureUsage(
                        texture.GetDesc().m_Usage,
                        Ant::RHI::TextureUsage::ShaderResource) ||
                    texture.GetDefaultShaderResourceView() == nullptr)
                {
                    throw std::invalid_argument(
                        "NullRHI textured material binding requires a shader-resource texture view");
                }
            }

            NullRenderPassKind m_ActiveRenderPass = NullRenderPassKind::None;
            Ant::RHI::IRHISwapChain* m_CurrentSwapChain = nullptr;
            NullTexture* m_CurrentTextureRenderTarget = nullptr;
            Ant::RHI::MaterialBinding m_CurrentMaterialBinding;
            std::uint32_t m_DrawCount = 0;
            Phase m_Phase = Phase::Idle;
            bool m_bRecordedRenderPass = false;
        };

        class NullCommandQueue final : public Ant::RHI::IRHICommandQueue
        {
        public:
            std::uint64_t Execute(Ant::RHI::IRHICommandList& commandList) override
            {
                auto* nullCommandList = dynamic_cast<NullCommandList*>(&commandList);
                if (nullCommandList == nullptr)
                {
                    throw std::invalid_argument("NullRHI queue can only execute NullRHI command lists");
                }
                nullCommandList->MarkSubmitted();
                m_LastSubmittedFenceValue = ++m_NextFenceValue;
                return m_LastSubmittedFenceValue;
            }

            std::uint64_t GetCompletedFenceValue() const override
            {
                return m_CompletedFenceValue;
            }

            void WaitForIdle() override
            {
                m_CompletedFenceValue = m_LastSubmittedFenceValue;
            }

        private:
            std::uint64_t m_NextFenceValue = 0;
            std::uint64_t m_LastSubmittedFenceValue = 0;
            std::uint64_t m_CompletedFenceValue = 0;
        };

        class NullDevice final : public Ant::RHI::IRHIDevice
        {
        public:
            explicit NullDevice(const Ant::RHI::DeviceDesc&)
            {
            }

            std::string GetAdapterName() const override
            {
                return "NullRHI";
            }

            Ant::UniquePtr<Ant::RHI::IRHISwapChain> CreateSwapChain(
                const Ant::RHI::SwapChainDesc& desc) override
            {
                ValidateSwapChainDesc(desc);
                return Ant::MakeUnique<NullSwapChain>(desc);
            }

            Ant::UniquePtr<Ant::RHI::IRHICommandList> CreateCommandList() override
            {
                return Ant::MakeUnique<NullCommandList>();
            }

            Ant::UniquePtr<Ant::RHI::IRHIBuffer> CreateBuffer(
                const Ant::RHI::BufferDesc& desc,
                const Ant::RHI::BufferInitialData* initialData = nullptr) override
            {
                ValidateBufferDesc(desc, initialData);
                return Ant::MakeUnique<NullBuffer>(desc, initialData);
            }

            Ant::UniquePtr<Ant::RHI::IRHITexture> CreateTexture(
                const Ant::RHI::TextureDesc& desc,
                const Ant::RHI::TextureInitialData* initialData = nullptr) override
            {
                ValidateTextureDesc(desc, initialData);
                return Ant::MakeUnique<NullTexture>(desc, initialData);
            }

            Ant::UniquePtr<Ant::RHI::IRHISampler> CreateSampler(
                const Ant::RHI::SamplerDesc& desc) override
            {
                return Ant::MakeUnique<NullSampler>(desc);
            }

            Ant::RHI::IRHICommandQueue& GetGraphicsQueue() override
            {
                return m_GraphicsQueue;
            }

        private:
            static void ValidateSwapChainDesc(const Ant::RHI::SwapChainDesc& desc)
            {
                if (desc.m_Width == 0 || desc.m_Height == 0 || desc.m_BackBufferCount == 0)
                {
                    throw std::invalid_argument("NullRHI swap chain dimensions must be non-zero");
                }
                if (desc.m_Format == Ant::RHI::Format::Unknown)
                {
                    throw std::invalid_argument("NullRHI swap chain format cannot be unknown");
                }
            }

            static void ValidateBufferDesc(
                const Ant::RHI::BufferDesc& desc,
                const Ant::RHI::BufferInitialData* initialData)
            {
                if (desc.m_SizeInBytes == 0)
                {
                    throw std::invalid_argument("NullRHI buffer size must be non-zero");
                }
                if (desc.m_Usage == Ant::RHI::BufferUsage::Unknown)
                {
                    throw std::invalid_argument("NullRHI buffer usage cannot be unknown");
                }
                if (initialData == nullptr)
                {
                    return;
                }
                if (initialData->m_Data == nullptr || initialData->m_SizeInBytes != desc.m_SizeInBytes)
                {
                    throw std::invalid_argument("NullRHI buffer initial data must match the buffer size");
                }
            }

            static void ValidateTextureDesc(
                const Ant::RHI::TextureDesc& desc,
                const Ant::RHI::TextureInitialData* initialData)
            {
                if (desc.m_Width == 0 || desc.m_Height == 0)
                {
                    throw std::invalid_argument("NullRHI texture dimensions must be non-zero");
                }
                if (desc.m_Format == Ant::RHI::Format::Unknown)
                {
                    throw std::invalid_argument("NullRHI texture format cannot be unknown");
                }
                if (desc.m_Usage == Ant::RHI::TextureUsage::None)
                {
                    throw std::invalid_argument("NullRHI texture usage cannot be none");
                }
                if (initialData == nullptr)
                {
                    return;
                }

                const Ant::RHI::FormatInfo formatInfo = Ant::RHI::GetFormatInfo(desc.m_Format);
                if (formatInfo.m_BytesPerPixel == 0 || formatInfo.m_bIsDepthStencil)
                {
                    throw std::invalid_argument("NullRHI texture initial data requires a color format");
                }
                const std::uint64_t minimumRowPitch =
                    static_cast<std::uint64_t>(desc.m_Width) * formatInfo.m_BytesPerPixel;
                if (initialData->m_Data == nullptr ||
                    initialData->m_RowPitchInBytes < minimumRowPitch)
                {
                    throw std::invalid_argument("NullRHI texture initial data has an invalid row pitch");
                }
                const std::uint64_t requiredBytes =
                    static_cast<std::uint64_t>(initialData->m_RowPitchInBytes) * desc.m_Height;
                if (initialData->m_SizeInBytes < requiredBytes)
                {
                    throw std::invalid_argument("NullRHI texture initial data is smaller than the texture rows");
                }
            }

            NullCommandQueue m_GraphicsQueue;
        };

        Ant::UniquePtr<Ant::RHI::IRHIDevice> CreateNullDevice(const Ant::RHI::DeviceDesc& desc)
        {
            return Ant::MakeUnique<NullDevice>(desc);
        }
    }

    void RegisterNullBackend()
    {
        Ant::RHI::RegisterBackend(Ant::RHI::RHIBackendType::Null, &CreateNullDevice);
    }
}
