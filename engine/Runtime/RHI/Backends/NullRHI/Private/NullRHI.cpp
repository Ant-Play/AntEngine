#include "NullRHI.h"

#include "RHIBackend.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <functional>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Ant::NullRHI
{
    namespace
    {
        struct NullAccessState
        {
            Ant::RHI::ResourceAccess m_Access;
        };

        class NullBuffer final : public Ant::RHI::IRHIBuffer
        {
        public:
            NullBuffer(Ant::RHI::BufferDesc desc, const Ant::RHI::BufferInitialData* initialData)
                : m_Desc(std::move(desc))
                , m_State(std::make_shared<NullAccessState>(Ant::RHI::GetDefaultBufferAccess(m_Desc.m_Usage)))
            {
                if (initialData != nullptr && initialData->m_Data != nullptr)
                {
                    const auto* begin = static_cast<const std::uint8_t*>(initialData->m_Data);
                    m_Bytes->assign(begin, begin + initialData->m_SizeInBytes);
                }
            }

            std::shared_ptr<std::vector<std::uint8_t>> GetBytes() const noexcept { return m_Bytes; }

            const Ant::RHI::BufferDesc& GetDesc() const noexcept override
            {
                return m_Desc;
            }

            Ant::RHI::ResourceAccess GetCurrentAccess() const noexcept override
            {
                return m_State->m_Access;
            }

            void SetCurrentAccess(Ant::RHI::ResourceAccess access) noexcept override
            {
                m_State->m_Access = access;
            }

            std::shared_ptr<NullAccessState> GetAccessState() const noexcept { return m_State; }

        private:
            Ant::RHI::BufferDesc m_Desc;
            std::shared_ptr<NullAccessState> m_State;
            std::shared_ptr<std::vector<std::uint8_t>> m_Bytes =
                std::make_shared<std::vector<std::uint8_t>>();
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
                , m_State(std::make_shared<NullAccessState>(
                    Ant::RHI::HasTextureUsage(m_Desc.m_Usage, Ant::RHI::TextureUsage::ShaderResource)
                        ? Ant::RHI::ResourceAccess::ShaderResource
                        : Ant::RHI::ResourceAccess::Unknown))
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
                return m_State->m_Access;
            }

            void SetCurrentAccess(Ant::RHI::ResourceAccess access) noexcept override
            {
                m_State->m_Access = access;
            }

            std::shared_ptr<NullAccessState> GetAccessState() const noexcept { return m_State; }

        private:
            Ant::RHI::TextureDesc m_Desc;
            Ant::UniquePtr<NullShaderResourceView> m_DefaultShaderResourceView;
            std::shared_ptr<NullAccessState> m_State;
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
            ~NullCommandList() override { Abandon(); }

            void Begin() override
            {
                if (m_Phase != Phase::Idle)
                {
                    throw std::logic_error("NullRHI command list is recording or awaiting submission");
                }

                m_Phase = Phase::Recording;
                m_SwapChainStates.clear();
                m_bRecordedRenderPass = false;
                m_ActiveRenderPass = NullRenderPassKind::None;
                m_CurrentTextureRenderTarget = nullptr;
                m_CurrentMaterialBinding = {};
            }

            void Transition(const Ant::RHI::ResourceTransitionDesc& desc) override
            {
                EnsureRecording();
                EnsureNoActiveRenderPass();
                if (desc.m_Resource == nullptr)
                {
                    throw std::invalid_argument("NullRHI transition requires a resource");
                }
                if (desc.m_After == Ant::RHI::ResourceAccess::Unknown)
                {
                    throw std::invalid_argument("NullRHI transition requires a known target access");
                }
                ValidateTransitionResource(*desc.m_Resource, desc.m_After);
                if (desc.m_Before != Ant::RHI::ResourceAccess::Unknown &&
                    desc.m_Resource->GetCurrentAccess() != desc.m_Before)
                {
                    throw std::invalid_argument("NullRHI transition source does not match current access");
                }
                if (desc.m_Before == desc.m_After)
                {
                    return;
                }

                SetAccess(*desc.m_Resource, desc.m_After);
            }

            void TransitionSwapChain(
                Ant::RHI::IRHISwapChain& swapChain, Ant::RHI::ResourceAccess before,
                Ant::RHI::ResourceAccess after) override
            {
                using Ant::RHI::ResourceAccess;
                EnsureRecording();
                EnsureNoActiveRenderPass();
                ValidateSwapChain(swapChain);
                auto& current = m_SwapChainStates.try_emplace(&swapChain, ResourceAccess::Present).first->second;
                if (current != before || (after != ResourceAccess::RenderTarget && after != ResourceAccess::Present))
                {
                    throw std::invalid_argument("NullRHI invalid swap-chain transition");
                }
                current = after;
            }

            void BeginSwapChainRenderPass(
                Ant::RHI::IRHISwapChain& swapChain,
                const Ant::RHI::SwapChainRenderPassDesc& desc) override
            {
                EnsureRecording();
                EnsureNoActiveRenderPass();
                ValidateSwapChain(swapChain);
                ValidateDepthAttachment(desc.m_DepthAttachment);
                if (desc.m_bGraphManaged)
                {
                    const auto state = m_SwapChainStates.find(&swapChain);
                    if (state == m_SwapChainStates.end() || state->second != Ant::RHI::ResourceAccess::RenderTarget)
                    {
                        throw std::invalid_argument("NullRHI graph swap-chain attachment requires RenderTarget access");
                    }
                }

                ResetGraphicsBindings();
                m_CurrentMaterialBinding = {};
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
                using namespace Ant::RHI;
                EnsureRecording();
                EnsureNoActiveRenderPass();
                if (desc.m_ColorTarget == nullptr && desc.m_DepthTarget == nullptr)
                {
                    throw std::invalid_argument("NullRHI texture render pass requires an attachment");
                }
                ValidateDepthAttachment(desc.m_DepthAttachment);
                if (desc.m_ColorTarget != nullptr)
                {
                    auto& color = ValidateTexture(*desc.m_ColorTarget);
                    ValidateTransitionResource(color, ResourceAccess::RenderTarget);
                    if (desc.m_bGraphManaged && color.GetCurrentAccess() != ResourceAccess::RenderTarget)
                    {
                        throw std::invalid_argument("NullRHI graph color attachment requires RenderTarget access");
                    }
                }
                if (desc.m_DepthTarget != nullptr)
                {
                    auto& depth = ValidateTexture(*desc.m_DepthTarget);
                    ValidateTransitionResource(depth, ResourceAccess::DepthWrite);
                    if (!desc.m_DepthAttachment.m_bEnabled || desc.m_DepthAttachment.m_Format != depth.GetDesc().m_Format ||
                        (desc.m_bGraphManaged && depth.GetCurrentAccess() != ResourceAccess::DepthWrite))
                    {
                        throw std::invalid_argument("NullRHI depth target requires matching format and access");
                    }
                    if (desc.m_ColorTarget != nullptr &&
                        (depth.GetDesc().m_Width != desc.m_ColorTarget->GetDesc().m_Width ||
                         depth.GetDesc().m_Height != desc.m_ColorTarget->GetDesc().m_Height))
                    {
                        throw std::invalid_argument("NullRHI color and depth extents differ");
                    }
                    if (!desc.m_bGraphManaged)
                    {
                        SetAccess(depth, ResourceAccess::DepthWrite);
                    }
                }
                if (desc.m_ColorTarget != nullptr && !desc.m_bGraphManaged)
                {
                    SetAccess(*desc.m_ColorTarget, ResourceAccess::RenderTarget);
                }
                m_bGraphManaged = desc.m_bGraphManaged;
                m_CurrentTextureRenderTarget = static_cast<NullTexture*>(desc.m_ColorTarget);
                ResetGraphicsBindings();
                m_CurrentMaterialBinding = {};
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
                if (!m_bGraphManaged && m_CurrentTextureRenderTarget != nullptr &&
                    Ant::RHI::HasTextureUsage(
                        m_CurrentTextureRenderTarget->GetDesc().m_Usage,
                        Ant::RHI::TextureUsage::ShaderResource))
                {
                    SetAccess(*m_CurrentTextureRenderTarget, Ant::RHI::ResourceAccess::ShaderResource);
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

            void SetShadowMap(const Ant::RHI::IRHIShaderResourceView* view) override
            {
                EnsureActiveRenderPass();
                if (view != nullptr)
                {
                    const auto& texture = ValidateTexture(ValidateShaderResourceView(*view).GetTexture());
                    if (texture.GetDesc().m_Format != Ant::RHI::Format::D32Float ||
                        texture.GetCurrentAccess() != Ant::RHI::ResourceAccess::ShaderResource)
                    {
                        throw std::invalid_argument("NullRHI shadow map requires a readable D32Float texture");
                    }
                }
            }

            void CopyBuffer(Ant::RHI::IRHIBuffer& source, std::uint64_t sourceOffset,
                            Ant::RHI::IRHIBuffer& destination, std::uint64_t destinationOffset,
                            std::uint64_t size) override
            {
                using namespace Ant::RHI;
                EnsureRecording();
                EnsureNoActiveRenderPass();
                auto* src = dynamic_cast<NullBuffer*>(&source);
                auto* dst = dynamic_cast<NullBuffer*>(&destination);
                if (src == nullptr || dst == nullptr || src == dst || size == 0 ||
                    source.GetCurrentAccess() != ResourceAccess::CopySource ||
                    destination.GetCurrentAccess() != ResourceAccess::CopyDest ||
                    sourceOffset > source.GetDesc().m_SizeInBytes ||
                    size > source.GetDesc().m_SizeInBytes - sourceOffset ||
                    destinationOffset > destination.GetDesc().m_SizeInBytes ||
                    size > destination.GetDesc().m_SizeInBytes - destinationOffset)
                {
                    throw std::invalid_argument("NullRHI buffer copy requires distinct buffers in copy access and valid ranges");
                }
                const auto sourceBytes = src->GetBytes();
                const auto destinationBytes = dst->GetBytes();
                destinationBytes->resize(std::max(destinationBytes->size(),
                    static_cast<std::size_t>(destinationOffset + size)));
                m_BufferWork.emplace_back([sourceBytes, destinationBytes, sourceOffset, destinationOffset, size]()
                {
                    const auto available = sourceOffset < sourceBytes->size()
                        ? std::min<std::uint64_t>(size, sourceBytes->size() - sourceOffset) : 0;
                    auto* data = destinationBytes->data() + destinationOffset;
                    if (available != 0)
                    {
                        std::memcpy(data, sourceBytes->data() + sourceOffset, static_cast<std::size_t>(available));
                    }
                    std::memset(data + available, 0, static_cast<std::size_t>(size - available));
                });
                m_bRecordedRenderPass = true;
            }

            void FillBufferUint32(
                Ant::RHI::IRHIBuffer& buffer, std::uint32_t value,
                std::uint32_t elementCount, std::uint32_t elementOffset) override
            {
                DispatchCompute(Ant::RHI::MakeFillUint32Dispatch(buffer, value, elementCount, elementOffset));
            }

            void DispatchCompute(const Ant::RHI::ComputeDispatchDesc& desc) override
            {
                using namespace Ant::RHI;
                EnsureRecording();
                EnsureNoActiveRenderPass();
                auto* storage = dynamic_cast<NullBuffer*>(desc.m_StorageBuffer);
                if (storage == nullptr || !IsComputeDispatchValid(desc))
                {
                    throw std::invalid_argument("NullRHI compute requires valid storage, constants, and groups");
                }
                const auto bytes = storage->GetBytes();
                const auto value = desc.m_Constants[0];
                const auto start = static_cast<std::size_t>(desc.m_Constants[1]) * sizeof(value);
                const auto size = static_cast<std::size_t>(desc.m_Constants[2]) * sizeof(value);
                bytes->resize(std::max(bytes->size(), start + size));
                m_BufferWork.emplace_back([bytes, start, size, value]()
                {
                    for (std::size_t offset = start; offset < start + size; offset += sizeof(value))
                    {
                        std::memcpy(bytes->data() + offset, &value, sizeof(value));
                    }
                });
                m_bRecordedRenderPass = true;
            }

            void UnorderedAccessBarrier(Ant::RHI::IRHIBuffer& buffer) override
            {
                EnsureRecording();
                EnsureNoActiveRenderPass();
                if (dynamic_cast<NullBuffer*>(&buffer) == nullptr ||
                    buffer.GetDesc().m_Usage != Ant::RHI::BufferUsage::Storage ||
                    buffer.GetCurrentAccess() != Ant::RHI::ResourceAccess::UnorderedAccess)
                {
                    throw std::invalid_argument("NullRHI unordered access barrier requires a writable storage buffer");
                }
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

            void Abandon() noexcept override
            {
                for (auto& [key, change] : m_AccessChanges)
                {
                    (void)key;
                    change.first->m_Access = change.second;
                }
                m_AccessChanges.clear();
                m_BufferWork.clear();
                ResetGraphicsBindings();
                m_Phase = Phase::Idle;
                m_ActiveRenderPass = NullRenderPassKind::None;
            }

            void MarkSubmitted()
            {
                if (m_Phase != Phase::ReadyForSubmit)
                {
                    throw std::logic_error("NullRHI queue requires an ended, unsubmitted command list");
                }
                for (const auto& command : m_BufferWork)
                {
                    command();
                }
                m_BufferWork.clear();
                m_AccessChanges.clear();
                m_Phase = Phase::Idle;
            }

        private:
            void ValidateGraphicsPipeline(Ant::RHI::GraphicsPipeline pipeline) const override
            {
                using Ant::RHI::GraphicsPipeline;
                EnsureActiveRenderPass();
                const bool depthOnly = m_ActiveRenderPass == NullRenderPassKind::Texture &&
                    m_CurrentTextureRenderTarget == nullptr;
                if (depthOnly != (pipeline == GraphicsPipeline::DepthOnly))
                {
                    throw std::invalid_argument("NullRHI graphics pipeline does not match the active attachments");
                }
            }

            void ValidateGraphicsInput(const Ant::RHI::IRHIBuffer& buffer) const override
            {
                EnsureActiveRenderPass();
                if (dynamic_cast<const NullBuffer*>(&buffer) == nullptr ||
                    buffer.GetCurrentAccess() != Ant::RHI::ResourceAccess::VertexOrIndexBuffer)
                {
                    throw std::invalid_argument("NullRHI graphics input requires a vertex or index buffer in draw access");
                }
            }

            void SetAccess(Ant::RHI::IRHIResource& resource, Ant::RHI::ResourceAccess access)
            {
                std::shared_ptr<NullAccessState> state;
                if (auto* texture = dynamic_cast<NullTexture*>(&resource))
                {
                    state = texture->GetAccessState();
                }
                else
                {
                    state = static_cast<NullBuffer&>(resource).GetAccessState();
                }
                m_AccessChanges.try_emplace(state.get(), state, state->m_Access);
                state->m_Access = access;
            }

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
                    using namespace Ant::RHI;
                    const auto usage = buffer->GetDesc().m_Usage;
                    if ((after == ResourceAccess::VertexOrIndexBuffer && GetDefaultBufferAccess(usage) == after) ||
                        (after == ResourceAccess::ShaderResource && usage == BufferUsage::Uniform) ||
                        after == ResourceAccess::CopySource ||
                        (after == ResourceAccess::CopyDest && usage != BufferUsage::Uniform) ||
                        (after == ResourceAccess::UnorderedAccess && usage == BufferUsage::Storage))
                    {
                        return;
                    }
                    throw std::invalid_argument("NullRHI buffer transition is incompatible with usage");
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
                    indexBufferDesc.m_Usage != Ant::RHI::BufferUsage::Index ||
                    desc.m_VertexBuffer->GetCurrentAccess() != Ant::RHI::ResourceAccess::VertexOrIndexBuffer ||
                    desc.m_IndexBuffer->GetCurrentAccess() != Ant::RHI::ResourceAccess::VertexOrIndexBuffer)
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
                using namespace Ant::RHI;
                const auto validate = [&](SampledTextureBinding slot, MaterialBindingFlags flag)
                {
                    if (!HasMaterialBindingFlag(binding.m_Flags, flag))
                    {
                        if (slot.m_View != nullptr || slot.m_Sampler != nullptr)
                        {
                            throw std::invalid_argument("NullRHI material binding has an unflagged texture or sampler");
                        }
                        return;
                    }
                    if (slot.m_View == nullptr || slot.m_Sampler == nullptr)
                    {
                        throw std::invalid_argument("NullRHI textured material binding requires view and sampler");
                    }
                    const auto& texture = ValidateTexture(ValidateShaderResourceView(*slot.m_View).GetTexture());
                    (void)ValidateSampler(*slot.m_Sampler);
                    if (texture.GetCurrentAccess() != ResourceAccess::ShaderResource ||
                        texture.GetDefaultShaderResourceView() == nullptr)
                    {
                        throw std::invalid_argument("NullRHI material binding requires shader-resource access");
                    }
                };
                validate(binding.m_BaseColor, MaterialBindingFlags::HasAlbedoTexture);
                validate(binding.m_Normal, MaterialBindingFlags::HasNormalTexture);
                validate(binding.m_Orm, MaterialBindingFlags::HasOrmTexture);
            }

            std::unordered_map<Ant::RHI::IRHISwapChain*, Ant::RHI::ResourceAccess> m_SwapChainStates;
            std::vector<std::function<void()>> m_BufferWork;
            std::unordered_map<NullAccessState*, std::pair<std::shared_ptr<NullAccessState>, Ant::RHI::ResourceAccess>> m_AccessChanges;
            NullRenderPassKind m_ActiveRenderPass = NullRenderPassKind::None;
            Ant::RHI::IRHISwapChain* m_CurrentSwapChain = nullptr;
            NullTexture* m_CurrentTextureRenderTarget = nullptr;
            Ant::RHI::MaterialBinding m_CurrentMaterialBinding;
            std::uint32_t m_DrawCount = 0;
            Phase m_Phase = Phase::Idle;
            bool m_bRecordedRenderPass = false;
            bool m_bGraphManaged = false;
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
                if (m_NextFenceValue == std::numeric_limits<std::uint64_t>::max())
                {
                    throw std::overflow_error("NullRHI fence values exhausted");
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
                if (desc.m_SizeInBytes == 0 || desc.m_SizeInBytes > std::numeric_limits<std::ptrdiff_t>::max())
                {
                    throw std::invalid_argument("NullRHI buffer size is invalid");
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
                const Ant::RHI::FormatInfo formatInfo = Ant::RHI::GetFormatInfo(desc.m_Format);
                if (formatInfo.m_bIsDepthStencil != Ant::RHI::HasTextureUsage(desc.m_Usage, Ant::RHI::TextureUsage::DepthStencil) ||
                    (formatInfo.m_bIsDepthStencil && Ant::RHI::HasTextureUsage(desc.m_Usage, Ant::RHI::TextureUsage::RenderTarget)))
                {
                    throw std::invalid_argument("NullRHI depth format and usage must agree");
                }
                if (initialData == nullptr)
                {
                    return;
                }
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
