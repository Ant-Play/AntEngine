#include "VirtualSceneRendering.h"

#include "Logging/Log.h"
#include "MeshShaderLayout.h"
#include "ResidencyBudget.h"
#include "ShaderArtifact.h"

#include <algorithm>
#include <utility>
#include <unordered_map>
#include <bit>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <fstream>
#include <future>
#include <iterator>
#include <limits>
#include <map>
#include <mutex>
#include <numeric>
#include <optional>
#include <ranges>
#include <stdexcept>
#include <thread>
#include <tuple>
#include <type_traits>

namespace Ant::Render
{
    using namespace Ant::Asset;
    using namespace Ant::RHI;
    ANT_DEFINE_LOG_CATEGORY_STATIC(LogVirtualRendering, Log, VeryVerbose);

    namespace
    {
        constexpr std::uint32_t MissingSlot = 0xffffffffu;
        constexpr std::uint64_t TextureTransferBytes = VirtualTileExtent *
            ((VirtualTileExtent * 4u + 255u) & ~255u);
        constexpr std::uint64_t VertexSlotBytes = VirtualClusterVertices * sizeof(PackedStaticMeshVertex);
        constexpr std::uint64_t IndexSlotBytes = VirtualClusterTriangles * 3 * sizeof(std::uint32_t);
        constexpr std::uint64_t DrawBytes = 20;
        constexpr std::size_t PagePoolCount = 3;
        constexpr std::size_t PendingReservePerPool = 8;
        constexpr std::uint64_t UnusedAssetAge = 90;
        constexpr std::uint64_t RequestAge = 7;
        constexpr std::size_t CaptureCount = 4;
        static_assert(sizeof(PackedStaticMeshVertex) == VirtualVertexFloatCount * sizeof(float));
        static_assert(std::endian::native == std::endian::little);

        struct GeometryLevel
        {
            float m_Error = 0;
            std::uint32_t m_StartIndex = 0;
            std::uint32_t m_BaseVertex = MissingSlot;
            std::uint32_t m_IndexCount = 0;
        };

        struct GeometryCluster
        {
            std::array<float, 3> m_Min;
            std::uint32_t m_LevelCount;
            std::array<float, 3> m_Max;
            std::uint32_t m_FallbackIndex;
            std::array<GeometryLevel, 4> m_Levels;
        };
        static_assert(sizeof(GeometryCluster) == 96);

        struct GeometryView
        {
            std::array<float, 16> m_LocalToClip;
            std::array<float, 4> m_ViewportAndError;
            std::array<std::uint32_t, 4> m_ClusterRange;
        };
        static_assert(sizeof(GeometryView) == 96);

        struct GeometryBounds
        {
            std::array<float, 3> m_Min, m_Max;

            void Include(const GeometryBounds& other)
            {
                for (std::size_t axis = 0; axis < 3; ++axis)
                {
                    m_Min[axis] = std::min(m_Min[axis], other.m_Min[axis]);
                    m_Max[axis] = std::max(m_Max[axis], other.m_Max[axis]);
                }
            }
        };

        struct GeometryNode
        {
            GeometryBounds m_Bounds;
            std::uint32_t m_First, m_Count, m_End;
            std::uint32_t m_Group = MissingSlot;
            bool m_bHasGroup = false;
            std::uint32_t m_FirstIndex = 0, m_EndIndex = 0;
        };

        struct GeometrySegment
        {
            std::uint32_t m_First, m_Count, m_Group;
        };

        std::vector<GeometrySegment> FillGeometrySegments(std::span<const GeometrySegment> groups,
            std::uint32_t start, std::uint32_t end)
        {
            std::vector<GeometrySegment> result;
            const auto appendLeaves = [&](std::uint32_t stop) {
                while (start < stop)
                {
                    const auto count = std::min(8u, stop - start);
                    result.push_back({start, count, MissingSlot});
                    start += count;
                }
            };
            for (const auto& group : groups)
            {
                appendLeaves(group.m_First);
                result.push_back(group);
                start = group.m_First + group.m_Count;
            }
            appendLeaves(end);
            return result;
        }

        std::uint32_t BuildGeometryNodes(std::vector<GeometryNode>& nodes, std::span<const GeometrySegment> segments,
            const std::vector<std::vector<GeometrySegment>>& children,
            const std::vector<VirtualGeometryCluster>& clusters, std::uint32_t first, std::uint32_t count)
        {
            const auto node = static_cast<std::uint32_t>(nodes.size());
            nodes.push_back({{clusters[first].m_Min, clusters[first].m_Max}, first, count, 0});
            if (segments.size() > 1)
            {
                const auto split = segments.size() / 2;
                const auto rightFirst = segments[split].m_First;
                const auto left = BuildGeometryNodes(nodes, segments.first(split), children, clusters, first, rightFirst - first);
                const auto right = BuildGeometryNodes(nodes, segments.subspan(split), children, clusters, rightFirst, first + count - rightFirst);
                nodes[node].m_Bounds = nodes[left].m_Bounds;
                nodes[node].m_Bounds.Include(nodes[right].m_Bounds);
                nodes[node].m_bHasGroup = nodes[left].m_bHasGroup || nodes[right].m_bHasGroup;
            }
            else
            {
                const auto group = segments.front().m_Group;
                nodes[node].m_Group = group;
                nodes[node].m_bHasGroup = group != MissingSlot;
                if (group != MissingSlot && !children[group].empty())
                {
                    const auto subtree = BuildGeometryNodes(nodes, children[group], children, clusters, first, count);
                    nodes[node].m_Bounds = nodes[subtree].m_Bounds;
                }
                else
                {
                    for (std::uint32_t i = first + 1; i < first + count; ++i)
                        nodes[node].m_Bounds.Include({clusters[i].m_Min, clusters[i].m_Max});
                }
            }
            nodes[node].m_End = static_cast<std::uint32_t>(nodes.size());
            return node;
        }

        struct GeometryFrustum
        {
            std::array<std::array<float, 4>, 6> m_Planes{};

            explicit GeometryFrustum(const std::array<float, 16>& localToClip)
            {
                for (std::size_t row = 0; row < 4; ++row)
                {
                    const auto* m = localToClip.data() + 4 * row;
                    m_Planes[0][row] = m[3] + m[0];
                    m_Planes[1][row] = m[3] - m[0];
                    m_Planes[2][row] = m[3] + m[1];
                    m_Planes[3][row] = m[3] - m[1];
                    m_Planes[4][row] = m[2];
                    m_Planes[5][row] = m[3] - m[2];
                }
            }

            enum class Intersection { Outside, Partial, Inside };

            // Nodes are visited in preorder. Once the guarded minimum is
            // inside a plane, every tighter descendant also passes it. The
            // exclusive subtree end expires that fact before the next sibling.
            std::array<std::uint32_t, 6> m_InsideUntil{};
            std::uint32_t m_AllInsideUntil = 0;

            Intersection Test(const GeometryNode& node, std::uint32_t index)
            {
                if (index < m_AllInsideUntil) return Intersection::Inside;
                const auto& bounds = node.m_Bounds;
                bool inside = true;
                for (std::size_t i = 0; i < m_Planes.size(); ++i)
                {
                    if (index < m_InsideUntil[i]) continue;
                    const auto& plane = m_Planes[i];
                    double low = plane[3], high = plane[3], scale = std::abs(plane[3]);
                    for (std::size_t axis = 0; axis < 3; ++axis)
                    {
                        const double a = static_cast<double>(plane[axis]) * bounds.m_Min[axis];
                        const double b = static_cast<double>(plane[axis]) * bounds.m_Max[axis];
                        low += std::min(a, b);
                        high += std::max(a, b);
                        scale += std::max(std::abs(a), std::abs(b));
                    }
                    const double guard = scale * (8 * std::numeric_limits<float>::epsilon());
                    if (high < -guard)
                        return Intersection::Outside;
                    if (low >= guard) m_InsideUntil[i] = node.m_End;
                    else inside = false;
                }
                if (inside) m_AllInsideUntil = node.m_End;
                return inside ? Intersection::Inside : Intersection::Partial;
            }
        };

        std::array<double, 4> ProjectionSlopes(const std::array<float, 16>& localToClip)
        {
            std::array<double, 4> slopes{};
            for (const auto component : {0, 1, 3})
            {
                double squared = 0;
                for (int axis = 0; axis < 3; ++axis)
                {
                    const double slope = localToClip[4 * axis + component];
                    squared += slope * slope;
                }
                slopes[component] = std::sqrt(squared);
            }
            return slopes;
        }

        bool GroupFitsPixelError(const GeometryBounds& bounds, const std::array<float, 16>& localToClip,
            const std::array<double, 4>& slopes, const std::array<float, 2>& viewport, float groupError, float pixelError)
        {
            if (pixelError <= 0)
                return false;
            std::array<double, 4> value{}, radius{};
            for (std::size_t component = 0; component < 4; ++component)
            {
                value[component] = localToClip[12 + component];
                for (std::size_t axis = 0; axis < 3; ++axis)
                {
                    const double min = bounds.m_Min[axis];
                    const double max = bounds.m_Max[axis];
                    const double slope = localToClip[4 * axis + component];
                    value[component] += 0.5 * (min + max) * slope;
                    radius[component] += 0.5 * (max - min) * std::abs(slope);
                }
            }
            const double minW = value[3] - radius[3];
            if (minW <= 1e-5 || value[2] <= radius[2])
                return false;
            const double slopeW = slopes[3];
            double errorSquared = 0;
            for (std::size_t axis = 0; axis < 2; ++axis)
            {
                const double maxClip = std::abs(value[axis]) + radius[axis];
                const double derivative = (slopes[axis] + maxClip * slopeW / minW) / minW;
                const double error = derivative * groupError * 0.5 * viewport[axis];
                errorSquared += error * error;
            }
            return errorSquared <= static_cast<double>(pixelError) * pixelError;
        }

        struct PageState
        {
            std::uint64_t m_LastRequest = 0;
            std::uint64_t m_WantedInCapture = 0;
            std::uint32_t m_WantIndex = MissingSlot;
            std::uint32_t m_Slot = MissingSlot;
            std::uint32_t m_DemandIndex = MissingSlot;
            bool m_bPending = false;
            bool m_bFailed = false;
        };

        struct OpenPage
        {
            std::uint64_t m_FirstRequested;
            std::uint32_t m_Page;
            int m_Priority;
        };

        struct Entry
        {
            explicit Entry(Ant::SharedPtr<const VirtualAssetIndex> asset)
                : m_Asset(std::move(asset)), m_Pages(m_Asset->m_Pages.size()) {}

            Ant::SharedPtr<const VirtualAssetIndex> m_Asset;
            std::vector<PageState> m_Pages;
            std::vector<OpenPage> m_Demand;

            // A page already has a unique slot in this asset. Keep the
            // reverse index there so repeated feedback and cancellations
            // need neither a tree search nor a weak-reference promotion.
            void Request(std::uint32_t page, std::uint64_t first, int priority)
            {
                auto& index = m_Pages[page].m_DemandIndex;
                if (index != MissingSlot)
                {
                    auto& current = m_Demand[index];
                    current.m_Priority = std::max(current.m_Priority, priority);
                    return;
                }
                m_Demand.push_back({first, page, priority});
                index = static_cast<std::uint32_t>(m_Demand.size() - 1);
            }

            void Cancel(std::uint32_t page) noexcept
            {
                auto& index = m_Pages[page].m_DemandIndex;
                if (index == MissingSlot) return;
                m_Demand[index] = m_Demand.back();
                m_Pages[m_Demand[index].m_Page].m_DemandIndex = index;
                m_Demand.pop_back();
                index = MissingSlot;
            }

            std::vector<std::uint64_t> m_GeometryOffsets;
            std::vector<std::uint32_t> m_GeometryVertexBytes;
            std::vector<GeometryNode> m_GeometryNodes;
            std::vector<std::pair<std::uint32_t, std::uint32_t>> m_GeometrySections;
            Ant::UniquePtr<IRHIBuffer> m_Table;
            Ant::UniquePtr<IRHIBuffer> m_GeometryGroupIndices;
            std::uint32_t m_Pool = 0;
            std::uint32_t m_PageTableStart = 0;
            bool m_bResolvedTextureTable = false;
            std::uint32_t m_FirstResidentSlot = MissingSlot;
            std::uint64_t m_LastVisible = 0;
            bool m_bSpeculative = false;
            std::uint64_t m_PrimedGeometryBytes = 0;
            std::uint64_t m_ShadowResidencyRevision = 0;
        };

        struct ReadCandidate
        {
            // Valid only during admission. The entry map cannot change until
            // all lanes finish. Reclaimed requests are for the next view.
            const std::shared_ptr<Entry>* m_Entry;
            OpenPage m_Key;

            bool operator<(const ReadCandidate& other) const noexcept
            {
                // Same total order as stable sorting the old asset/page map.
                if (m_Key.m_Priority != other.m_Key.m_Priority)
                    return m_Key.m_Priority < other.m_Key.m_Priority;
                if (m_Key.m_FirstRequested != other.m_Key.m_FirstRequested)
                    return m_Key.m_FirstRequested > other.m_Key.m_FirstRequested;
                if (m_Entry != other.m_Entry)
                    return std::less<>{}((*other.m_Entry)->m_Asset.Get(), (*m_Entry)->m_Asset.Get());
                return m_Key.m_Page > other.m_Key.m_Page;
            }
        };

        struct PageRequest
        {
            std::weak_ptr<Entry> m_Entry;
            std::uint32_t m_Page = 0;
            Ant::SharedPtr<const VirtualAssetIndex> m_Source;
            std::size_t m_Pool = 0;
            int m_Priority = 0;
            std::uint64_t m_FirstRequested = 0;
        };

        struct PageResponse
        {
            PageRequest m_Request;
            std::string m_Bytes;
            std::string m_Error;
        };

        // Range reads and per-page digest checks stay on the worker. The render thread
        // publishes the page table only after the queue accepts its linked upload commands.
        class PageReader final
        {
        public:
            ~PageReader()
            {
                m_Worker.request_stop();
                m_Ready.notify_all();
            }

            void Submit(std::vector<PageRequest> requests)
            {
                if (requests.empty()) return;
                if (!m_Worker.joinable())
                    m_Worker = std::jthread([this](std::stop_token token) { Run(token); });
                {
                    std::scoped_lock lock(m_Mutex);
                    m_Requests.push_back(std::move(requests));
                }
                m_Ready.notify_one();
            }

            std::deque<PageResponse> Take()
            {
                std::scoped_lock lock(m_Mutex);
                std::deque<PageResponse> result;
                result.swap(m_Completed);
                return result;
            }

        private:
            void Run(std::stop_token token)
            {
                for (;;)
                {
                    std::vector<PageRequest> batch;
                    {
                        std::unique_lock lock(m_Mutex);
                        m_Ready.wait(lock, [&] { return token.stop_requested() || !m_Requests.empty(); });
                        if (token.stop_requested())
                            return;
                        batch = std::move(m_Requests.front());
                        m_Requests.pop_front();
                    }
                    // Group range reads by payload and increasing offset. Keep the
                    // original round-robin order when publishing the responses.
                    std::vector<std::size_t> order(batch.size());
                    std::iota(order.begin(), order.end(), std::size_t{0});
                    std::ranges::sort(order, [&](auto a, auto b) {
                        const auto* left = batch[a].m_Source.Get();
                        const auto* right = batch[b].m_Source.Get();
                        if (left != right) return std::less<>{}(left,right);
                        return batch[a].m_Page < batch[b].m_Page;
                    });
                    std::vector<PageResponse> results(batch.size());
                    const VirtualAssetIndex* current = nullptr;
                    std::ifstream stream;
                    for (const auto index : order)
                    {
                        if (token.stop_requested()) return;
                        auto& response = results[index];
                        auto& request = response.m_Request = std::move(batch[index]);
                        if (request.m_Entry.expired()) continue;
                        if (current != request.m_Source.Get())
                        {
                            current = request.m_Source.Get();
                            stream = std::ifstream(current->m_PayloadFile, std::ios::binary);
                        }
                        auto page = current->ReadPage(request.m_Page, stream);
                        if (page)
                            response.m_Bytes = std::move(page.GetValue());
                        else
                            response.m_Error = std::move(page.GetError());
                    }
                    std::scoped_lock lock(m_Mutex);
                    for (auto& response : results) m_Completed.push_back(std::move(response));
                }
            }

            std::mutex m_Mutex;
            std::condition_variable m_Ready;
            std::deque<std::vector<PageRequest>> m_Requests;
            std::deque<PageResponse> m_Completed;
            std::jthread m_Worker;
        };

        struct Slot
        {
            std::weak_ptr<Entry> m_Entry;
            std::uint32_t m_Page = 0;
            std::uint32_t m_Previous = MissingSlot;
            std::uint32_t m_Next = MissingSlot;
        };

        using SlotOrder = std::vector<std::pair<std::uint64_t, std::uint32_t>>;

        struct PhysicalPool
        {
            std::vector<Slot> m_Slots;
            std::vector<std::uint64_t> m_LastUse;
            SlotOrder m_Order;
            Ant::UniquePtr<IRHITexture> m_Atlas;
            std::uint32_t m_Columns = 0;

            void CreateSlots(std::uint32_t count)
            {
                m_Slots.resize(count);
                m_LastUse.resize(count);
                m_Order.reserve(count);
            }

            // Most feedback is a touch of a resident page. Only build an eviction
            // order when there are transfers, and only for the prefix we can use.
            // The total order remains (last use, physical slot). Planning never
            // changes published ages, including when a graph is abandoned.
            void PrepareCandidates(std::uint64_t view, std::size_t limit)
            {
                m_Order.clear();
                if (!limit) return;
                for (std::uint32_t slot = 0; slot < m_LastUse.size(); ++slot)
                {
                    const auto use = m_LastUse[slot];
                    if (use && view - use <= 3) continue;
                    m_Order.emplace_back(use, slot);
                }
                if (m_Order.size() > limit)
                {
                    std::nth_element(m_Order.begin(), m_Order.begin() + limit, m_Order.end());
                    m_Order.resize(limit);
                }
                std::ranges::sort(m_Order);
            }
        };

        struct GeometryDemand
        {
            const std::shared_ptr<Entry>* m_Entry;
            std::uint32_t m_Page;
            int m_Priority;
            std::uint32_t m_Order;
        };

        struct GeometryWork
        {
            std::shared_ptr<Entry> m_Entry;
            std::array<float, 16> m_LocalToClip;
            std::array<float, 2> m_Viewport;
            std::uint32_t m_Count = 0;
            std::uint32_t m_DrawFirst = 0;
            std::uint32_t m_InputCount = 0;
            std::uint32_t m_Groups = 0;
            std::uint32_t m_GroupTriangles = 0;
            std::uint32_t m_GroupCoveredClusters = 0;
            std::array<std::uint32_t, VirtualGeometryGroupLevels> m_GroupLodTriangles{};
            std::uint32_t m_FirstGroupDraw = 0;
            std::uint32_t m_GroupDrawCount = 0;
            bool m_bShadow = false;
            bool m_bTestCoverage = false;
        };

        struct GeometryGroupDraw
        {
            std::uint32_t m_IndexCount;
            std::uint32_t m_InstanceCount = 1;
            std::uint32_t m_FirstIndex;
            std::int32_t m_BaseVertex = 0;
            std::uint32_t m_FirstInstance = 0;
        };
        static_assert(sizeof(GeometryGroupDraw) == DrawBytes);

        struct TextureFeedbackRead
        {
            std::shared_ptr<Entry> m_Entry;
            std::uint64_t m_Offset = 0;
        };

        // Only recycle this storage after the view's submission fence
        // and readback have completed. A live view never shares a writer.
        struct TextureFeedbackBlock
        {
            Ant::UniquePtr<IRHIBuffer> m_Buffer;
            std::uint32_t m_UsedWords = 0;
        };

        struct ViewBuffers
        {
            Ant::UniquePtr<IRHIBuffer> m_Args;
            Ant::UniquePtr<IRHIBuffer> m_GroupArgs;
            Ant::UniquePtr<IRHIBuffer> m_GeometryCandidates;
            Ant::UniquePtr<IRHIBuffer> m_GeometryFeedback;
            Ant::UniquePtr<IRHIBuffer> m_Host;
            std::uint64_t m_Fence = 0;
            std::uint64_t m_View = 0;
            std::uint64_t m_HostBytes = 0;
            std::vector<std::uint32_t> m_Words;
            std::uint32_t m_TextureBufferIndex = 0;
            std::vector<TextureFeedbackBlock> m_TextureBlocks;
            std::vector<std::uint32_t> m_GeometryClusterIds;
            std::vector<GeometryGroupDraw> m_GroupDraws;
            std::vector<TextureFeedbackRead> m_TextureReads;
            std::vector<GeometryWork> m_Work;
        };

        struct Upload
        {
            std::shared_ptr<PageResponse> m_Response;
            std::shared_ptr<Entry> m_Entry;
            std::shared_ptr<Entry> m_Evicted;
            std::uint32_t m_EvictedPage;
            std::uint32_t m_Slot;
            std::uint64_t m_Cost;
        };

        struct UploadPlan
        {
            std::vector<Upload> m_Uploads;
            std::map<const VirtualAssetIndex*, std::shared_ptr<Entry>> m_ChangedAssets;
            std::uint64_t m_ShadowResidencyRevision = 0;
            std::size_t m_NextUploadPool = 0;
        };

        template<class TryNext>
        void AdmitRoundRobin(std::size_t& preferred, TryNext&& tryNext)
        {
            std::size_t blocked = 0;
            while (blocked < PagePoolCount)
            {
                if (tryNext(preferred))
                    blocked = 0;
                else
                    ++blocked;
                preferred = (preferred + 1) % PagePoolCount;
            }
        }

        RenderGraphBufferHandle ImportBuffer(RenderGraphBuilder& graph, IRHIBuffer& buffer)
        {
            return graph.ImportBuffer({.m_Buffer = &buffer, .m_UploadDependency = buffer.GetUploadDependency()});
        }

        RenderGraphTextureHandle ImportTexture(RenderGraphBuilder& graph, IRHITexture& texture)
        {
            return graph.ImportTexture({.m_Texture = &texture, .m_UploadDependency = texture.GetUploadDependency()});
        }

        template<class Handle, class Uses>
        void AddUse(Uses& uses, Handle handle, ResourceAccess access)
        {
            if (std::ranges::none_of(uses, [&](const auto& use) {
                if constexpr (std::is_same_v<Handle, RenderGraphBufferHandle>)
                    return use.m_Buffer == handle && use.m_Access == access;
                else
                    return use.m_Texture == handle && use.m_Access == access;
            }))
                uses.push_back({handle, access});
        }

        template<class T>
        std::span<const std::byte> AsBytes(const T& value)
        {
            return std::as_bytes(std::span(&value, 1));
        }

        std::uint32_t ReadPageIndex(const Entry& entry, std::uint32_t page)
        {
            return entry.m_PageTableStart + page;
        }

        std::uint64_t EntryPageBytes(const Entry& entry, std::uint32_t page)
        {
            return entry.m_Asset->m_Pages[page].m_Size;
        }

        std::uint32_t AtlasColumns(std::uint32_t pages)
        {
            return static_cast<std::uint32_t>(std::ceil(std::sqrt(static_cast<double>(pages))));
        }

        std::uint64_t AtlasBytes(std::uint32_t pages)
        {
            if (pages == 0)
                return 0;
            const auto columns = AtlasColumns(pages);
            return static_cast<std::uint64_t>(columns) * ((pages + columns - 1) / columns) * VirtualTileBytes;
        }
    }

    struct VirtualSceneRendering::Impl
    {
        Impl(IRHIDevice& device, VirtualRenderingOptions options)
            : m_Device(device), m_Options(options),
              m_Budget(2 * AtlasBytes(options.m_TexturePoolPages) +
                  options.m_GeometryPoolPages * (VertexSlotBytes + IndexSlotBytes), options.m_UploadBytesPerFrame)
        {
        }

        Ant::UniquePtr<IRHIBuffer> Buffer(std::uint64_t bytes, BufferUsage usage, std::string name,
            std::span<const std::byte> initial = {})
        {
            const BufferInitialData data{initial.data(), initial.size()};
            auto buffer = m_Device.CreateBuffer({bytes, usage, std::move(name)}, initial.empty() ? nullptr : &data);
            if (!buffer)
                throw std::runtime_error("virtual rendering buffer allocation failed");
            return buffer;
        }

        void CreatePool(std::uint32_t number)
        {
            auto& pool = m_Pools[number];
            if (!pool.m_Slots.empty())
                return;
            if (number < 2)
            {
                const auto pages = m_Options.m_TexturePoolPages;
                pool.m_Columns = AtlasColumns(pages);
                const auto rows = (pages + pool.m_Columns - 1) / pool.m_Columns;
                const TextureDesc desc{
                    .m_Width = pool.m_Columns * VirtualTileExtent,
                    .m_Height = rows * VirtualTileExtent,
                    .m_Format = number ? Format::R8G8B8A8Srgb : Format::R8G8B8A8Unorm,
                    .m_Usage = TextureUsage::ShaderResource,
                    .m_DebugName = number ? "VirtualTexture.sRGB" : "VirtualTexture.Linear",
                };
                pool.m_Atlas = m_Device.CreateTexture(desc);
                if (!pool.m_Atlas)
                    throw std::runtime_error("virtual texture atlas allocation failed");
                pool.CreateSlots(pages);
                const auto bytes = AtlasBytes(pages);
                if (!m_Budget.TryReserve(bytes))
                    throw std::logic_error("virtual texture atlas exceeded the residency budget");
                m_Stats.m_TexturePoolBytes += bytes;
                return;
            }
            const auto pages = m_Options.m_GeometryPoolPages;
            m_Vertices = Buffer(pages * VertexSlotBytes, BufferUsage::Vertex, "VirtualGeometry.Vertices");
            m_Indices = Buffer(pages * IndexSlotBytes, BufferUsage::Index, "VirtualGeometry.Indices");
            const auto shader = LoadBuiltinShaderBytecode(BuiltinShader::VirtualGeometrySelectCompute);
            m_Select = m_Device.CreateComputePipeline({{std::as_bytes(std::span(shader))}, "VirtualGeometry.Select"});
            if (!m_Select)
                throw std::runtime_error("virtual geometry select pipeline creation failed");
            if (m_Options.m_bGeometryOcclusion)
            {
                const auto reduce = LoadBuiltinShaderBytecode(BuiltinShader::CoverageDepthCompute);
                const auto test = LoadBuiltinShaderBytecode(BuiltinShader::GeometryCoverageCompute);
                m_ReduceDepth = m_Device.CreateComputePipeline({{std::as_bytes(std::span(reduce))}, "VirtualGeometry.ReduceDepth"});
                m_TestCoverage = m_Device.CreateComputePipeline({{std::as_bytes(std::span(test))}, "VirtualGeometry.TestCoverage"});
                if (!m_ReduceDepth || !m_TestCoverage)
                    throw std::runtime_error("virtual geometry depth coverage pipeline creation failed");
            }
            pool.CreateSlots(pages);
            m_Stats.m_GeometryPoolBytes = pages * (VertexSlotBytes + IndexSlotBytes);
            if (!m_Budget.TryReserve(m_Stats.m_GeometryPoolBytes))
                throw std::logic_error("virtual geometry pool exceeded the residency budget");
        }

        std::shared_ptr<Entry> Get(const Ant::SharedPtr<const VirtualAssetIndex>& asset, std::uint32_t pool)
        {
            const auto found = m_Entries.find(asset.Get());
            if (found != m_Entries.end())
            {
                if (found->second->m_bSpeculative)
                {
                    found->second->m_bSpeculative = false;
                    --m_Speculative;
                    ++m_Stats.m_TextureTableWarmHits;
                }
                if (const auto bytes = std::exchange(found->second->m_PrimedGeometryBytes, 0))
                {
                    --m_PrimedGeometry;
                    m_PrimedBytes -= bytes;
                    ++m_Stats.m_GeometryTableWarmHits;
                }
                found->second->m_LastVisible = m_View;
                return found->second;
            }
            CreatePool(pool);
            const auto entry = std::make_shared<Entry>(asset);
            entry->m_LastVisible = m_View;
            entry->m_Pool = pool;
            if (pool < 2)
            {
                if (asset->m_TextureMips.empty() || asset->m_TextureMips.size() > m_Stats.m_TextureFeedbackPagesByMip.size())
                    throw std::invalid_argument("virtual texture has an unsupported number of paged mip levels");
                // For power-of-two source dimensions every child UV tile has a single parent,
                // including the rectangular mips after one axis reaches one texel.
                const auto& top = asset->m_TextureMips.front();
                entry->m_bResolvedTextureTable = m_Options.m_bResolveTexturePages &&
                    std::has_single_bit(top.m_Width) && std::has_single_bit(top.m_Height) &&
                    asset->m_Pages.size() <= 65535u * 64u && m_Pools[pool].m_Columns <= 256u;
                if (entry->m_bResolvedTextureTable && !m_ResolveTextures)
                {
                    const auto code = LoadBuiltinShaderBytecode(BuiltinShader::VirtualTextureResolveCompute);
                    m_ResolveTextures = m_Device.CreateComputePipeline({{std::as_bytes(std::span(code))}, "VirtualTexture.ResolvePages"});
                    if (!m_ResolveTextures)
                        throw std::runtime_error("could not create virtual texture indirection pipeline");
                }
                std::vector<std::uint32_t> contents;
                contents.push_back(static_cast<std::uint32_t>(asset->m_TextureMips.size()));
                contents.push_back(m_Pools[pool].m_Columns | (entry->m_bResolvedTextureTable ? 0x80000000u : 0u) |
                    (m_Options.m_bCoalesceTextureFeedback ? 0x40000000u : 0u) |
                    (m_Options.m_bPrincipalTextureAxis ? 0x20000000u : 0u));
                for (const auto& mip : asset->m_TextureMips)
                {
                    contents.insert(contents.end(), {mip.m_Width, mip.m_Height, mip.m_FirstPage,
                        (mip.m_Width + VirtualTileSize - 1) / VirtualTileSize});
                }
                if (entry->m_bResolvedTextureTable)
                    contents.resize(contents.size() + 2 * entry->m_Pages.size());
                entry->m_PageTableStart = static_cast<std::uint32_t>(contents.size());
                contents.resize(contents.size() + entry->m_Pages.size());
                const auto bytes = std::as_bytes(std::span(contents));
                entry->m_Table = Buffer(bytes.size(), BufferUsage::Storage, "VirtualTexture.PageTable", bytes);
                ++m_Stats.m_TextureTablesCreated;
            }
            else
            {
                std::vector<GeometryCluster> contents;
                contents.reserve(asset->m_GeometryClusters.size());
                std::uint32_t startIndex = 0;
                entry->m_GeometryOffsets.resize(entry->m_Pages.size());
                entry->m_GeometryVertexBytes.resize(entry->m_Pages.size());
                for (const auto& cluster : asset->m_GeometryClusters)
                {
                    GeometryCluster gpu{
                        cluster.m_Min, static_cast<std::uint32_t>(cluster.m_Lods.size()), cluster.m_Max, startIndex, {}};
                    for (std::size_t level = 0; level < cluster.m_Lods.size(); ++level)
                    {
                        const auto& lod = cluster.m_Lods[level];
                        gpu.m_Levels[level] = {lod.m_Error, 0, MissingSlot, lod.m_IndexCount};
                        entry->m_GeometryOffsets[lod.m_Page] = contents.size() * sizeof(GeometryCluster) +
                            offsetof(GeometryCluster, m_Levels) + level * sizeof(GeometryLevel) +
                            offsetof(GeometryLevel, m_StartIndex);
                        entry->m_GeometryVertexBytes[lod.m_Page] = lod.m_VertexCount * sizeof(PackedStaticMeshVertex);
                    }
                    startIndex += cluster.m_Lods.front().m_IndexCount;
                    contents.push_back(gpu);
                }
                const auto bytes = std::as_bytes(std::span(contents));
                entry->m_Table = Buffer(bytes.size(), BufferUsage::Storage, "VirtualGeometry.Clusters", bytes);
                ++m_Stats.m_GeometryTablesCreated;
                const auto& clusters = asset->m_GeometryClusters;
                const auto& groups = asset->m_GeometryGroups;
                const auto groupIndices = std::as_bytes(std::span(asset->m_GeometryGroupIndices));
                if (!groupIndices.empty())
                    entry->m_GeometryGroupIndices = Buffer(groupIndices.size(), BufferUsage::Index,
                        "VirtualGeometry.GroupIndices", groupIndices);
                std::vector<GeometrySegment> roots;
                std::vector<std::vector<GeometrySegment>> children(groups.size());
                for (std::uint32_t group = 0; group < groups.size(); ++group)
                {
                    const auto& definition = groups[group];
                    auto firstChild = roots.size();
                    while (firstChild > 0 && roots[firstChild - 1].m_First >= definition.m_FirstCluster)
                        --firstChild;
                    if (firstChild < roots.size())
                        children[group] = FillGeometrySegments(std::span(roots).subspan(firstChild),
                            definition.m_FirstCluster, definition.m_FirstCluster + definition.m_ClusterCount);
                    roots.resize(firstChild);
                    roots.push_back({definition.m_FirstCluster, definition.m_ClusterCount, group});
                }
                auto group = roots.begin();
                for (std::uint32_t first = 0; first < clusters.size();)
                {
                    const auto section = clusters[first].m_Section;
                    auto last = first + 1;
                    while (last < clusters.size() && clusters[last].m_Section == section)
                        ++last;
                    const auto begin = group;
                    while (group != roots.end() && group->m_First < last)
                        ++group;
                    const auto segments = FillGeometrySegments(std::span(begin, group), first, last);
                    const auto root = BuildGeometryNodes(entry->m_GeometryNodes, segments, children, clusters, first, last - first);
                    entry->m_GeometrySections.emplace_back(section, root);
                    first = last;
                }
                for (auto& node : entry->m_GeometryNodes)
                {
                    const auto end = node.m_First + node.m_Count;
                    node.m_FirstIndex = contents[node.m_First].m_FallbackIndex;
                    node.m_EndIndex = end == contents.size() ? startIndex : contents[end].m_FallbackIndex;
                }
            }
            // Initialized buffers are implicitly promoted from COMMON on each D3D12 submission.
            entry->m_Table->SetCurrentAccess(ResourceAccess::ShaderResource);
            m_Entries.emplace(asset.Get(), entry);
            if (entry->m_GeometryGroupIndices)
                m_Stats.m_GeometryGroupIndexBytes += entry->m_GeometryGroupIndices->GetDesc().m_SizeInBytes;
            if (entry->m_bResolvedTextureTable)
                m_Stats.m_TextureAncestorTableBytes += 2 * entry->m_Pages.size() * sizeof(std::uint32_t);
            return entry;
        }

        void Demand(const std::shared_ptr<Entry>& entry, std::uint32_t page, std::uint64_t frame, int priority)
        {
            auto& state = entry->m_Pages[page];
            state.m_LastRequest = std::max(state.m_LastRequest, frame);
            if (state.m_Slot != MissingSlot)
            {
                auto& pool = m_Pools[entry->m_Pool];
                auto& use = pool.m_LastUse[state.m_Slot];
                use = std::max(use, frame);
            }
            if (!state.m_bPending && !state.m_bFailed && state.m_Slot == MissingSlot)
                entry->Request(page, frame, priority);
        }

        void ReadCapture(ViewBuffers& capture)
        {
            if (capture.m_View < m_Stats.m_FeedbackFrame)
                return;
            using Clock = std::chrono::steady_clock;
            const auto readStart = Clock::now();
            auto& words = capture.m_Words;
            words.resize(static_cast<std::size_t>(capture.m_HostBytes / 4));
            if (!words.empty() && !capture.m_Host->ReadBytes(capture.m_Fence, 0, std::as_writable_bytes(std::span(words))))
                throw std::logic_error("virtual rendering feedback fence completed without readable bytes");
            const auto processStart = Clock::now();
            m_Stats.m_FeedbackHostBytes += capture.m_HostBytes;
            m_Stats.m_FeedbackReadMilliseconds += std::chrono::duration<double, std::milli>(processStart - readStart).count();
        }

        void ProcessCapture(const ViewBuffers& capture)
        {
            if (capture.m_View < m_Stats.m_FeedbackFrame)
                return;
            using Clock = std::chrono::steady_clock;
            const auto processStart = Clock::now();
            const auto& words = capture.m_Words;
            const auto view = capture.m_View;
            m_Stats.m_TextureFeedbackPages = 0;
            m_Stats.m_TextureMissingPages = 0;
            m_Stats.m_TextureFeedbackPagesByMip.fill(0);
            m_Stats.m_TextureMissingPagesByMip.fill(0);
            m_Stats.m_ShadowTextureFeedbackPages = 0;
            m_Stats.m_ShadowTextureResidentFeedbackPages = 0;
            m_Stats.m_GeometryInputClusters = 0;
            m_Stats.m_GeometryCandidateClusters = 0;
            m_Stats.m_GeometrySelectedGroups = 0;
            m_Stats.m_GeometryGroupTriangles = 0;
            m_Stats.m_GeometryGroupCoveredClusters = 0;
            m_Stats.m_GeometryGroupLodTriangles.fill(0);
            m_Stats.m_GeometryFeedbackBytes = capture.m_GeometryClusterIds.size() * sizeof(std::uint32_t);
            m_Stats.m_GeometryWantedPages = 0;
            m_Stats.m_GeometryAdmittedPages = 0;
            m_Stats.m_GeometrySelectedClusters = 0;
            m_Stats.m_GeometryFallbackClusters = 0;
            m_Stats.m_GeometryHiddenClusters = 0;
            m_Stats.m_GeometryHiddenTriangles = 0;
            m_Stats.m_GeometryErrorHistogram.fill(0);
            m_Stats.m_GeometrySelectedTriangles = 0;
            m_Stats.m_GeometryWantedLodTriangles.fill(0);
            m_Stats.m_GeometrySelectedLodTriangles.fill(0);
            m_Stats.m_ShadowGeometryInputClusters = 0;
            m_Stats.m_ShadowGeometryCandidateClusters = 0;
            m_Stats.m_ShadowGeometrySelectedGroups = 0;
            m_Stats.m_ShadowGeometryGroupTriangles = 0;
            m_Stats.m_ShadowGeometryGroupCoveredClusters = 0;
            m_Stats.m_ShadowGeometryGroupLodTriangles.fill(0);
            m_Stats.m_ShadowGeometrySelectedClusters = 0;
            m_Stats.m_ShadowGeometryDetailedClusters = 0;
            m_Stats.m_ShadowGeometryFallbackClusters = 0;
            m_Stats.m_ShadowGeometrySelectedTriangles = 0;
            m_Stats.m_ShadowGeometrySelectedLodTriangles.fill(0);
            m_Stats.m_FeedbackFrame = view;
            for (const auto& tex : capture.m_TextureReads)
            {
                const auto& entry = tex.m_Entry;
                std::size_t mip = 0;
                const auto& mips = entry->m_Asset->m_TextureMips;
                for (std::uint32_t page = 0; page < entry->m_Pages.size(); ++page)
                {
                    if (mip + 1 < mips.size() && mips[mip + 1].m_FirstPage == page)
                        ++mip;
                    const auto feedback = words[tex.m_Offset / 4 + page];
                    if (feedback & 1u)
                    {
                        ++m_Stats.m_TextureFeedbackPages;
                        ++m_Stats.m_TextureFeedbackPagesByMip[mip];
                        m_Stats.m_TextureMissingPagesByMip[mip] += (feedback & 2u) != 0u;
                        m_Stats.m_TextureMissingPages += (feedback & 2u) != 0u;
                        m_Stats.m_ShadowTextureFeedbackPages += (feedback & 4u) != 0u;
                        m_Stats.m_ShadowTextureResidentFeedbackPages += (feedback & 8u) != 0u;
                        // Prefer filling a coarser shared ancestor before many fine pages.
                        Demand(entry, page, view, static_cast<int>(mip) + 4);
                    }
                }
            }
            auto& wants = m_GeometryDemands;
            wants.clear();
            const auto captureStamp = ++m_GeometryCaptureSerial;
            std::uint32_t order = 0;
            for (const auto& work : capture.m_Work)
            {
                (work.m_bShadow ? m_Stats.m_ShadowGeometryInputClusters : m_Stats.m_GeometryInputClusters) += work.m_InputCount;
                (work.m_bShadow ? m_Stats.m_ShadowGeometryCandidateClusters : m_Stats.m_GeometryCandidateClusters) += work.m_Count;
                (work.m_bShadow ? m_Stats.m_ShadowGeometrySelectedGroups : m_Stats.m_GeometrySelectedGroups) += work.m_Groups;
                (work.m_bShadow ? m_Stats.m_ShadowGeometryGroupTriangles : m_Stats.m_GeometryGroupTriangles) += work.m_GroupTriangles;
                (work.m_bShadow ? m_Stats.m_ShadowGeometrySelectedTriangles : m_Stats.m_GeometrySelectedTriangles) += work.m_GroupTriangles;
                (work.m_bShadow ? m_Stats.m_ShadowGeometryGroupCoveredClusters : m_Stats.m_GeometryGroupCoveredClusters) +=
                    work.m_GroupCoveredClusters;
                auto& groupLods = work.m_bShadow ? m_Stats.m_ShadowGeometryGroupLodTriangles : m_Stats.m_GeometryGroupLodTriangles;
                for (std::size_t i = 0; i < groupLods.size(); ++i)
                    groupLods[i] += work.m_GroupLodTriangles[i];
                for (std::uint32_t i = 0; i < work.m_Count; ++i)
                {
                    const auto address = work.m_DrawFirst + i;
                    const auto feedback = words[address];
                    if ((feedback & 1u) == 0)
                        continue;
                    const auto id = capture.m_GeometryClusterIds[address];
                    const auto& cluster = work.m_Entry->m_Asset->m_GeometryClusters[id];
                    const auto wanted = (feedback >> 1u) & 3u;
                    const auto selected = (feedback >> 3u) & 3u;
                    if (wanted >= cluster.m_Lods.size() || selected > wanted)
                        continue;
                    const auto triangles = cluster.m_Lods[selected].m_IndexCount / 3;
                    if (work.m_bShadow)
                    {
                        ++m_Stats.m_ShadowGeometrySelectedClusters;
                        m_Stats.m_ShadowGeometryDetailedClusters += selected > 0;
                        m_Stats.m_ShadowGeometrySelectedTriangles += triangles;
                        m_Stats.m_ShadowGeometrySelectedLodTriangles[selected] += triangles;
                        m_Stats.m_ShadowGeometryFallbackClusters += selected != wanted;
                    }
                    else
                    {
                        if (feedback & 0x80000000u)
                        {
                            ++m_Stats.m_GeometryHiddenClusters;
                            m_Stats.m_GeometryHiddenTriangles += triangles;
                            continue;
                        }
                        const auto bound = (feedback >> 21u) & 1023u;
                        const auto bucket = bound <= 4u ? 0u : std::min(7u, static_cast<unsigned>(std::bit_width((bound - 1u) / 4u)));
                        ++m_Stats.m_GeometryErrorHistogram[bucket];
                        ++m_Stats.m_GeometrySelectedClusters;
                        m_Stats.m_GeometrySelectedTriangles += triangles;
                        m_Stats.m_GeometrySelectedLodTriangles[selected] += triangles;
                        m_Stats.m_GeometryWantedLodTriangles[wanted] += cluster.m_Lods[wanted].m_IndexCount / 3;
                        m_Stats.m_GeometryFallbackClusters += selected != wanted;
                    }
                    if (selected > 0 && work.m_Entry->m_Pages[cluster.m_Lods[selected].m_Page].m_Slot != MissingSlot)
                        Demand(work.m_Entry, cluster.m_Lods[selected].m_Page, view, 0);
                    if (wanted == 0) continue;
                    const auto page = cluster.m_Lods[wanted].m_Page;
                    const int priority = static_cast<int>((feedback >> 5u) & 65535u) + (work.m_bShadow ? 0 : 65536);
                    auto& state = work.m_Entry->m_Pages[page];
                    // Preserve the first occurrence at the highest priority, even
                    // when another instance of the same page was visited earlier.
                    ++order;
                    if (state.m_WantedInCapture != captureStamp)
                    {
                        state.m_WantedInCapture = captureStamp;
                        ++m_Stats.m_GeometryWantedPages;
                        if (state.m_bFailed)
                        {
                            work.m_Entry->Cancel(page);
                            continue;
                        }
                        state.m_WantIndex = static_cast<std::uint32_t>(wants.size());
                        wants.push_back({&work.m_Entry, page, priority, order});
                    }
                    else if (!state.m_bFailed && priority > wants[state.m_WantIndex].m_Priority)
                    {
                        auto& request = wants[state.m_WantIndex];
                        request.m_Priority = priority;
                        request.m_Order = order;
                    }
                }
            }
            // Only the admission boundary matters. The read scheduler retains its
            // own per-pool priority, age and key ordering.
            const auto count = std::min<std::size_t>(m_Options.m_GeometryPoolPages, wants.size());
            if (count < wants.size())
            {
                std::nth_element(wants.begin(), wants.begin() + count, wants.end(), [](const auto& a, const auto& b) {
                    if (a.m_Priority != b.m_Priority) return a.m_Priority > b.m_Priority;
                    return a.m_Order < b.m_Order;
                });
            }
            m_Stats.m_GeometryAdmittedPages = static_cast<std::uint32_t>(count);
            for (std::size_t i = 0; i < wants.size(); ++i)
            {
                const auto& request = wants[i];
                const auto& entry = *request.m_Entry;
                if (i < count)
                    Demand(entry, request.m_Page, view, request.m_Priority);
                else
                    entry->Cancel(request.m_Page);
            }
            wants.clear();
            m_Stats.m_FeedbackProcessMilliseconds +=
                std::chrono::duration<double, std::milli>(Clock::now() - processStart).count();
        }

        void Begin()
        {
            ++m_View;
            m_Stats.m_CurrentView = m_View;
            ResetUploadStats();
            m_Stats.m_FeedbackHostBytes = 0;
            m_Stats.m_FeedbackBlocks = m_Stats.m_FeedbackTextures = 0;
            m_Stats.m_TextureTablesCreated = m_Stats.m_GeometryTablesCreated = 0;
            m_Stats.m_TextureTablesPrimed = m_Stats.m_TextureTableWarmHits = 0;
            m_Stats.m_FeedbackReadMilliseconds = m_Stats.m_FeedbackProcessMilliseconds = 0;
            const auto completed = m_Device.GetGraphicsQueue().GetCompletedFenceValue();
            while (!m_Captures.empty() && m_Captures.front()->m_Fence <= completed)
            {
                auto capture = std::move(m_Captures.front());
                m_Captures.pop_front();
                ReadCapture(*capture);
                m_ReadViews.push_back(std::move(capture));
            }
        }

        // CPU-only, exclusive cache ownership until ResolveFeedback. Keep readback
        // buffers and evicted entries alive so every RHI release stays on the caller.
        void ProcessFeedback()
        {
            for (const auto& capture : m_ReadViews)
            {
                ProcessCapture(*capture);
                if (capture->m_TextureBufferIndex < m_ViewSlots.size())
                    m_ViewSlots[capture->m_TextureBufferIndex].reset();
                capture->m_TextureReads.clear();
                capture->m_Work.clear();

            }
            for (auto& result : m_Reader.Take())
            {
                auto& pool = m_Stats.m_PagePools[result.m_Request.m_Pool];
                --pool.m_PendingReads;
                if (const auto entry = result.m_Request.m_Entry.lock())
                {
                    auto& state = entry->m_Pages[result.m_Request.m_Page];
                    if (result.m_Bytes.empty())
                    {
                        state.m_bPending = false;
                        state.m_bFailed = true;
                        ++m_Stats.m_StreamFailedPages;
                        ANT_LOG(LogVirtualRendering, Warning, "{}", result.m_Error);
                    }
                    else
                    {
                        m_Stats.m_StreamReadBytes += result.m_Bytes.size();
                        m_ReadyPages.push_back(std::make_shared<PageResponse>(std::move(result)));
                        ++pool.m_ReadyPages;
                        continue;
                    }
                }
                --m_PendingCount;
            }
            if (m_ActivePlan.expired())
            {
                std::erase_if(m_ReadyPages, [&](const auto& response) {
                    const auto entry = response->m_Request.m_Entry.lock();
                    if (!entry)
                    {
                        DropReady(response->m_Request.m_Pool);
                        return true;
                    }
                    auto& state = entry->m_Pages[response->m_Request.m_Page];
                    if (!state.m_bPending || m_View - state.m_LastRequest > RequestAge)
                    {
                        state.m_bPending = false;
                        DropReady(response->m_Request.m_Pool);
                        return true;
                    }
                    return false;
                });
                std::erase_if(m_Entries, [&](const auto& item) {
                    auto& entry = *item.second;
                    // Keep small mappings for the nearby scene through a turn. Physical
                    // pages still compete by their true use age, with no extra slots.
                    // Under pressure or after the last scene reference, use normal expiry.
                    const bool near = m_Entries.size() <= 256 && entry.m_Pool < 2 &&
                        entry.m_Pages.size() <= 4096 && !entry.m_Asset.IsUnique();
                    const auto lifetime = near ? 6 * UnusedAssetAge : UnusedAssetAge;
                    if (item.second.use_count() != 1 || m_View - entry.m_LastVisible <= lifetime)
                        return false;
                    if (entry.m_bSpeculative) --m_Speculative;
                    if (entry.m_PrimedGeometryBytes)
                    {
                        --m_PrimedGeometry;
                        m_PrimedBytes -= entry.m_PrimedGeometryBytes;
                    }
                    while (entry.m_FirstResidentSlot != MissingSlot)
                        RemoveResident(entry, entry.m_FirstResidentSlot);
                    if (entry.m_bResolvedTextureTable)
                        m_Stats.m_TextureAncestorTableBytes -= 2 * entry.m_Pages.size() * sizeof(std::uint32_t);
                    if (entry.m_GeometryGroupIndices)
                        m_Stats.m_GeometryGroupIndexBytes -= entry.m_GeometryGroupIndices->GetDesc().m_SizeInBytes;
                    m_EvictedEntries.push_back(item.second);
                    return true;
                });
            }

            // Expire stale demand once per asset. Snapshot compact keys, not
            // references into the swap-erased lists. Only rank a lane once
            // there is actual read capacity, and pop only the admitted prefix.
            std::size_t candidates = 0;
            for (auto& lane : m_ReadCandidates) lane.clear();
            for (const auto& [asset, entry] : m_Entries)
            {
                auto& lane = m_ReadCandidates[entry->m_Pool];
                for (std::size_t i = 0; i < entry->m_Demand.size();)
                {
                    const auto key = entry->m_Demand[i];
                    const auto& state = entry->m_Pages[key.m_Page];
                    if (m_View - state.m_LastRequest > RequestAge || state.m_bFailed ||
                        state.m_bPending || state.m_Slot != MissingSlot)
                    {
                        entry->Cancel(key.m_Page);
                        continue;
                    }
                    lane.push_back({&entry, key});
                    ++candidates;
                    ++i;
                }
            }
            std::array<bool, PagePoolCount> ranked{};
            std::vector<PageRequest> batch;
            batch.reserve(std::min<std::size_t>(candidates, m_Options.m_PendingPageLimit));
            AdmitRoundRobin(m_NextReadPool, [&](std::size_t pool) {
                auto& lane = m_ReadCandidates[pool];
                if (lane.empty()) return false;
                if (m_PendingCount >= m_Options.m_PendingPageLimit && !ReclaimReadyFor(pool))
                    return false;
                if (!ranked[pool])
                {
                    std::make_heap(lane.begin(), lane.end());
                    ranked[pool] = true;
                }
                std::pop_heap(lane.begin(), lane.end());
                const auto [owner, key] = lane.back();
                lane.pop_back();
                const auto& entry = *owner;
                batch.push_back({entry, key.m_Page, entry->m_Asset, pool, key.m_Priority, key.m_FirstRequested});
                entry->Cancel(key.m_Page);
                entry->m_Pages[key.m_Page].m_bPending = true;
                ++m_PendingCount;
                ++m_Stats.m_PagePools[pool].m_PendingReads;
                ++m_Stats.m_PagePools[pool].m_ReadRequests;
                return true;
            });
            for (auto& lane : m_ReadCandidates) lane.clear();
            m_Reader.Submit(std::move(batch));

            // Candidate ranking touches only the worker-owned last-use arrays.
            // Keep reservations, the upload transaction and RHI releases in
            // Resolve on the caller, after the feedback task has joined.
            if (!m_ReadyPages.empty())
            {
                std::array<std::size_t, PagePoolCount> counts{};
                for (const auto& response : m_ReadyPages)
                    ++counts[response->m_Request.m_Pool];
                for (std::size_t n = 0; n != counts.size(); ++n)
                    m_Pools[n].PrepareCandidates(m_View, counts[n]);
            }
        }

        void DropReady(std::size_t pool)
        {
            --m_PendingCount;
            --m_Stats.m_PagePools[pool].m_ReadyPages;
        }

        bool ReclaimReadyFor(std::size_t requester)
        {
            const auto load = [&](std::size_t pool) {
                const auto& stats = m_Stats.m_PagePools[pool];
                return stats.m_PendingReads + stats.m_ReadyPages;
            };
            if (!m_ActivePlan.expired() || load(requester) >= PendingReservePerPool)
                return false;
            // A lone pool can use all slots. When another pool starts requesting pages,
            // return borrowed slots from already completed reads, without disturbing uploads.
            std::size_t donor = PagePoolCount;
            auto donorLoad = std::uint64_t{PendingReservePerPool};
            for (std::size_t pool = 0; pool < PagePoolCount; ++pool)
                if (pool != requester && m_Stats.m_PagePools[pool].m_ReadyPages && load(pool) > donorLoad)
                {
                    donor = pool;
                    donorLoad = load(pool);
                }
            if (donor == PagePoolCount)
                return false;
            const auto victim = std::find_if(m_ReadyPages.rbegin(), m_ReadyPages.rend(),
                [donor](const auto& ready) { return ready->m_Request.m_Pool == donor; });
            auto request = (*victim)->m_Request;
            if (const auto entry = request.m_Entry.lock())
            {
                entry->m_Pages[request.m_Page].m_bPending = false;
                entry->Request(request.m_Page, request.m_FirstRequested, request.m_Priority);
            }
            m_ReadyPages.erase(std::prev(victim.base()));
            DropReady(donor);
            ++m_Stats.m_PagePools[donor].m_ReclaimedReadyPages;
            return true;
        }

        std::shared_ptr<UploadPlan> Plan()
        {
            if (!m_ActivePlan.expired() || m_ReadyPages.empty())
                return {};
            m_Budget.BeginFrame();
            auto plan = std::make_shared<UploadPlan>();
            plan->m_NextUploadPool = m_NextUploadPool;
            std::array<SlotOrder::const_iterator, PagePoolCount> nextSlot;
            std::array<std::vector<const std::shared_ptr<PageResponse>*>, PagePoolCount> ready;
            for (const auto& response : m_ReadyPages)
                ready[response->m_Request.m_Pool].push_back(&response);
            for (std::size_t n = 0; n < nextSlot.size(); ++n)
                nextSlot[n] = m_Pools[n].m_Order.cbegin();
            std::array<std::size_t, PagePoolCount> next{};
            AdmitRoundRobin(plan->m_NextUploadPool, [&](std::size_t pool)
            {
                auto& lane = ready[pool];
                while (next[pool] < lane.size())
                {
                    const auto& response = *lane[next[pool]++];
                    if (PlanPage(*plan, response, nextSlot))
                        return true;
                }
                return false;
            });
            m_Stats.m_DeferredTransfers = m_Budget.GetStats().m_DeferredTransfers;
            if (plan->m_Uploads.empty())
                return {};
            plan->m_ShadowResidencyRevision = ++m_ResidencySerial;
            m_ActivePlan = plan;
            return plan;
        }

        bool PlanPage(UploadPlan& plan, const std::shared_ptr<PageResponse>& response,
            std::array<SlotOrder::const_iterator, PagePoolCount>& nextSlot)
        {
            auto entry = response->m_Request.m_Entry.lock();
            if (!entry)
                return false;
            const auto page = response->m_Request.m_Page;
            const auto& state = entry->m_Pages[page];
            if (!state.m_bPending || state.m_Slot != MissingSlot || m_View - entry->m_LastVisible > RequestAge ||
                m_View - state.m_LastRequest > RequestAge)
                return false;
            const auto pool = entry->m_Pool;
            auto& candidate = nextSlot[pool];
            const auto& physical = m_Pools[pool];
            if (candidate == physical.m_Order.end() ||
                (candidate->first != 0 && m_View - candidate->first <= 3))
                return false;
            const auto slot = candidate->second;
            const auto& previous = physical.m_Slots[slot];
            const auto evicted = previous.m_Entry.lock();
            const auto cost = (pool < 2 ? TextureTransferBytes : response->m_Bytes.size()) +
                (pool < 2 ? 4u : 8u) * (evicted ? 2u : 1u);
            if (!m_Budget.TryTransfer(cost))
                return false;
            ++candidate;
            plan.m_ChangedAssets.try_emplace(entry->m_Asset.Get(), entry);
            if (evicted)
                plan.m_ChangedAssets.try_emplace(evicted->m_Asset.Get(), evicted);
            plan.m_Uploads.push_back({response, std::move(entry), evicted, previous.m_Page, slot, cost});
            return true;
        }

        void RemoveResident(Entry& entry, std::uint32_t slotNumber)
        {
            auto& pool = m_Pools[entry.m_Pool];
            auto& slot = pool.m_Slots[slotNumber];
            if (slot.m_Previous != MissingSlot)
                pool.m_Slots[slot.m_Previous].m_Next = slot.m_Next;
            else
                entry.m_FirstResidentSlot = slot.m_Next;
            if (slot.m_Next != MissingSlot)
                pool.m_Slots[slot.m_Next].m_Previous = slot.m_Previous;
            entry.m_Pages[slot.m_Page].m_Slot = MissingSlot;
            const bool texture = entry.m_Pool < 2;
            --(texture ? m_Stats.m_TextureResidentPages : m_Stats.m_GeometryResidentPages);
            --m_Stats.m_PagePools[entry.m_Pool].m_ResidentPages;
            (texture ? m_TextureResidentBytes : m_GeometryResidentBytes) -= EntryPageBytes(entry, slot.m_Page);
            pool.m_LastUse[slotNumber] = 0;
            slot = {};
        }

        void Commit(const UploadPlan& plan)
        {
            m_NextUploadPool = plan.m_NextUploadPool;
            for (const auto& upload : plan.m_Uploads)
            {
                auto& entry = *upload.m_Entry;
                const auto page = upload.m_Response->m_Request.m_Page;
                if (upload.m_Evicted)
                {
                    RemoveResident(*upload.m_Evicted, upload.m_Slot);
                    ++(entry.m_Pool < 2 ? m_Stats.m_TextureEvictions : m_Stats.m_GeometryEvictions);
                }
                auto& pool = m_Pools[entry.m_Pool];
                auto& slot = pool.m_Slots[upload.m_Slot];
                slot = {upload.m_Entry, page, MissingSlot, entry.m_FirstResidentSlot};
                if (slot.m_Next != MissingSlot)
                    pool.m_Slots[slot.m_Next].m_Previous = upload.m_Slot;
                entry.m_FirstResidentSlot = upload.m_Slot;
                entry.m_Pages[page].m_Slot = upload.m_Slot;
                entry.m_Pages[page].m_bPending = false;
                DropReady(entry.m_Pool);
                pool.m_LastUse[upload.m_Slot] = m_View;
                const bool texture = entry.m_Pool < 2;
                ++(texture ? m_Stats.m_TextureResidentPages : m_Stats.m_GeometryResidentPages);
                ++m_Stats.m_PagePools[entry.m_Pool].m_ResidentPages;
                (texture ? m_TextureResidentBytes : m_GeometryResidentBytes) += EntryPageBytes(entry, page);
                (texture ? m_Stats.m_TextureUploadedBytes : m_Stats.m_GeometryUploadedBytes) += upload.m_Cost;
                m_Stats.m_PagePools[entry.m_Pool].m_UploadedBytes += upload.m_Cost;
            }
            std::erase_if(m_ReadyPages, [](const auto& response) {
                const auto entry = response->m_Request.m_Entry.lock();
                return entry && !entry->m_Pages[response->m_Request.m_Page].m_bPending;
            });
            for (const auto& [asset, entry] : plan.m_ChangedAssets)
                entry->m_ShadowResidencyRevision = plan.m_ShadowResidencyRevision;
            m_Stats.m_TexturePeakResidentBytes = std::max(m_Stats.m_TexturePeakResidentBytes, m_TextureResidentBytes);
            m_Stats.m_GeometryPeakResidentBytes = std::max(m_Stats.m_GeometryPeakResidentBytes, m_GeometryResidentBytes);
        }

        void ResetUploadStats()
        {
            m_Stats.m_TextureUploadedBytes = m_Stats.m_GeometryUploadedBytes = 0;
            for (auto& pool : m_Stats.m_PagePools)
                pool.m_UploadedBytes = 0;
        }

        std::uint64_t GetShadowResidencyRevision(const VirtualAssetIndex& asset) const noexcept
        {
            if (const auto pending = m_ActivePlan.lock(); pending && pending->m_ChangedAssets.contains(&asset))
                return pending->m_ShadowResidencyRevision;
            const auto current = m_Entries.find(&asset);
            return current == m_Entries.end() ? 0 : current->second->m_ShadowResidencyRevision;
        }

        IRHIDevice& m_Device;
        VirtualRenderingOptions m_Options;
        VirtualRenderingStats m_Stats;
        ResidencyBudget m_Budget;
        std::uint64_t m_View = 0;
        std::uint64_t m_ResidencySerial = 0;
        std::uint64_t m_TextureResidentBytes = 0;
        std::uint64_t m_GeometryResidentBytes = 0;
        std::size_t m_PendingCount = 0;
        std::uint64_t m_GeometryCaptureSerial = 0;
        std::size_t m_NextReadPool = 0;
        std::size_t m_NextUploadPool = 0;
        std::array<PhysicalPool, PagePoolCount> m_Pools;
        Ant::UniquePtr<IRHIBuffer> m_Vertices, m_Indices;
        Ant::UniquePtr<IRHIPipeline> m_Select, m_ReduceDepth, m_TestCoverage;
        Ant::UniquePtr<IRHIPipeline> m_ResolveTextures;
        std::size_t m_Speculative = 0;
        std::size_t m_PrimedGeometry = 0;
        std::uint64_t m_PrimedBytes = 0;
        std::map<const VirtualAssetIndex*, std::shared_ptr<Entry>> m_Entries;
        std::vector<GeometryDemand> m_GeometryDemands;
        std::array<std::vector<ReadCandidate>, PagePoolCount> m_ReadCandidates;
        std::vector<std::shared_ptr<PageResponse>> m_ReadyPages;
        std::weak_ptr<UploadPlan> m_ActivePlan;
        std::deque<std::shared_ptr<ViewBuffers>> m_Captures;
        std::vector<std::shared_ptr<ViewBuffers>> m_FreeViews;
        std::vector<std::shared_ptr<ViewBuffers>> m_ReadViews;
        std::vector<std::shared_ptr<Entry>> m_EvictedEntries;
        Ant::UniquePtr<IRHIBuffer> m_EmptyCaptureDependency;
        std::array<std::weak_ptr<ViewBuffers>, CaptureCount> m_ViewSlots;
        PageReader m_Reader;
    };

    struct VirtualSceneFrame::Impl
    {
        explicit Impl(std::shared_ptr<VirtualSceneRendering::Impl> cache, bool parallel)
            : m_Cache(std::move(cache))
        {
            m_Cache->Begin();
            if (parallel && !m_Cache->m_ReadViews.empty())
                m_FeedbackTask = std::async(std::launch::async | std::launch::deferred,
                    [state = m_Cache] { state->ProcessFeedback(); });
            else
            {
                m_Cache->ProcessFeedback();
                Resolve();
            }
        }

        ~Impl()
        {
            if (m_FeedbackTask.valid()) m_FeedbackTask.wait();
            if (!m_Buffers)
            {
                m_Cache->m_ReadViews.clear();
                m_Cache->m_EvictedEntries.clear();
            }
        }

        void Resolve()
        {
            if (m_Buffers) return;
            if (m_FeedbackTask.valid()) m_FeedbackTask.get();
            for (auto& view : m_Cache->m_ReadViews)
                if (m_Cache->m_FreeViews.size() < CaptureCount)
                    m_Cache->m_FreeViews.push_back(std::move(view));
            m_Cache->m_ReadViews.clear();
            m_Cache->m_EvictedEntries.clear();
            m_ReadyUploads = m_Cache->Plan();
            const auto available = std::ranges::find_if(m_Cache->m_FreeViews,
                [](const auto& buffers) { return buffers.use_count() == 1; });
            if (available == m_Cache->m_FreeViews.end())
                m_Buffers = std::make_shared<ViewBuffers>();
            else
            {
                m_Buffers = std::move(*available);
                m_Cache->m_FreeViews.erase(available);
            }
            m_Buffers->m_View = m_Cache->m_View;
            m_Buffers->m_Fence = 0;
            m_Buffers->m_HostBytes = 0;
            m_Buffers->m_GeometryClusterIds.clear();
            m_Buffers->m_GroupDraws.clear();
            m_Buffers->m_TextureBufferIndex = MissingSlot;
            auto& slots = m_Cache->m_ViewSlots;
            for (std::uint32_t index = 0; index < slots.size(); ++index)
            {
                if (!slots[index].expired())
                    continue;
                m_Buffers->m_TextureBufferIndex = index;
                slots[index] = m_Buffers;
                break;
            }
            if (m_Buffers->m_TextureBufferIndex == MissingSlot)
                ++m_Cache->m_Stats.m_FeedbackSkippedViews;
        }

        VirtualTextureBinding BindTexture(const std::shared_ptr<Entry>& entry)
        {
            auto [where, fresh] = m_TextureBindings.try_emplace(entry.get());
            if (!fresh) return where->second;
            auto& blocks = m_Buffers->m_TextureBlocks;
            const auto words = entry->m_Pages.size();
            if (words == 0 || words > 65535ull * 64)
                throw std::length_error("Virtual texture feedback exceeds a single dispatch");
            // D3D12 raw UAV starts are 16-byte aligned. The last word of
            // each subrange is still the texture's own final virtual page.
            const auto count = static_cast<std::uint32_t>(words);
            std::uint32_t first = 0;
            if (m_BlockCount)
            {
                const auto& active = blocks[m_BlockCount-1];
                first = (active.m_UsedWords + 3u) & ~3u;
                if (first + words > active.m_Buffer->GetDesc().m_SizeInBytes / 4 ||
                    first + words > 65535ull * 64)
                    first = 0;
            }
            if (!first)
            {
                if (blocks.size() == m_BlockCount) blocks.emplace_back();
                auto& next = blocks[m_BlockCount++];
                // Reuse the same 1 MiB allocation for small requests. Large
                // textures may occupy an entire larger block by themselves.
                EnsureBuffer(next.m_Buffer, std::max<std::uint64_t>(1ull << 20, words * 4ull),
                    BufferUsage::Storage, "VirtualTexture.Feedback");
                next.m_UsedWords = 0;
            }
            auto& block = blocks[m_BlockCount-1];
            m_FeedbackBytes += 4ull * (first - block.m_UsedWords);
            m_TextureReads.push_back({entry, m_FeedbackBytes});
            m_FeedbackBytes += 4ull * words;
            block.m_UsedWords = first + count;
            where->second = {m_Cache->m_Pools[entry->m_Pool].m_Atlas->GetDefaultShaderResourceView(),
                entry->m_Table.Get(), block.m_Buffer.Get(), first, count};
            return where->second;
        }

        IRHIBuffer& EnsureBuffer(Ant::UniquePtr<IRHIBuffer>& buffer, std::uint64_t bytes,
            BufferUsage usage, std::string name)
        {
            if (!buffer || buffer->GetDesc().m_SizeInBytes < bytes)
                buffer = m_Cache->Buffer(std::bit_ceil(bytes), usage, std::move(name));
            return *buffer;
        }

        std::future<void> m_FeedbackTask;
        std::shared_ptr<VirtualSceneRendering::Impl> m_Cache;
        std::shared_ptr<ViewBuffers> m_Buffers;
        std::shared_ptr<UploadPlan> m_ReadyUploads;
        std::unordered_map<const Entry*, VirtualTextureBinding> m_TextureBindings;
        std::vector<TextureFeedbackRead> m_TextureReads;
        std::size_t m_BlockCount = 0;
        std::uint64_t m_FeedbackBytes = 0;
        std::vector<std::pair<RenderGraphBufferHandle, std::uint64_t>> m_CopySources;
        RenderGraphBufferHandle m_Args;
        RenderGraphBufferHandle m_GroupArgs;
        RenderGraphBufferHandle m_Candidates;
        RenderGraphBufferHandle m_Feedback;
    };

    VirtualSceneRendering::VirtualSceneRendering(IRHIDevice& device, VirtualRenderingOptions options)
        : m_Impl(std::make_shared<Impl>(device, options)) {}
    VirtualSceneRendering::~VirtualSceneRendering() = default;

    std::shared_ptr<VirtualSceneFrame> VirtualSceneRendering::BeginView()
    {
        return std::shared_ptr<VirtualSceneFrame>(new VirtualSceneFrame(m_Impl, false));
    }

    std::shared_ptr<VirtualSceneFrame> VirtualSceneRendering::BeginParallelView()
    {
        return std::shared_ptr<VirtualSceneFrame>(new VirtualSceneFrame(m_Impl, true));
    }

    bool VirtualSceneRendering::PrimeTexture(const Ant::SharedPtr<const VirtualAssetIndex>& asset, bool srgb)
    {
        auto& cache = *m_Impl;
        const auto pool = srgb ? 1u : 0u;
        // Do not allocate atlases, touch residency, reserve slots or renew the age
        // of an existing entry. Each speculative entry has two small GPU buffers.
        if (!asset || !cache.m_Options.m_bEnableVirtualTexture || cache.m_Pools[pool].m_Slots.empty() ||
            cache.m_Entries.contains(asset.Get()) || cache.m_Speculative >= 96 ||
            asset->m_Pages.empty() || asset->m_Pages.size() > 4096)
            return false;
        const auto entry = cache.Get(asset, pool);
        entry->m_bSpeculative = true;
        ++cache.m_Speculative;
        ++cache.m_Stats.m_TextureTablesPrimed;
        return true;
    }

    std::uint64_t VirtualSceneRendering::PrimeGeometry(
        const Ant::SharedPtr<const VirtualAssetIndex>& asset, std::uint64_t available)
    {
        auto& cache = *m_Impl;
        // Do not create the physical pool or request detail pages speculatively.
        // An unpublished region may be cancelled. Limit both the count and the
        // bytes of unused GPU tables, and let ordinary cache expiry retire them.
        constexpr std::uint64_t maxPrimed = 48ull << 20;
        constexpr std::uint64_t maxPerView = 4ull << 20;
        if (!asset || !cache.m_Options.m_bEnableVirtualGeometry || cache.m_Pools[2].m_Slots.empty() ||
            asset->m_GeometryClusters.empty() || cache.m_Entries.contains(asset.Get()) ||
            cache.m_PrimedGeometry >= 24 || cache.m_PrimedBytes >= maxPrimed)
            return 0;
        const std::uint64_t bytes = asset->m_GeometryClusters.size() * sizeof(GeometryCluster) +
            std::as_bytes(std::span(asset->m_GeometryGroupIndices)).size();
        if (bytes > std::min({maxPerView, available, maxPrimed - cache.m_PrimedBytes})) return 0;
        const auto entry = cache.Get(asset, 2);
        entry->m_PrimedGeometryBytes = bytes;
        ++cache.m_PrimedGeometry;
        cache.m_PrimedBytes += bytes;
        ++cache.m_Stats.m_GeometryTablesPrimed;
        cache.m_Stats.m_GeometryPrimeUploadBytes += bytes;
        return bytes;
    }

    const VirtualRenderingStats& VirtualSceneRendering::Stats() const noexcept { return m_Impl->m_Stats; }

    VirtualSceneFrame::VirtualSceneFrame(std::shared_ptr<VirtualSceneRendering::Impl> cache, bool parallel)
        : m_Impl(std::make_shared<Impl>(std::move(cache), parallel)) {}
    bool VirtualSceneFrame::ResidentShadowRanges(const Asset::VirtualAssetIndex& geometry, std::uint32_t section,
        std::uint32_t first, std::uint32_t count, const Ant::Math::Matrix4x4& localToRender,
        const Ant::Math::Matrix4x4& renderToClip, std::vector<IndexRange>& ranges) const
    {
        ranges.clear();
        // Never create a table, touch residency, or feed back pages for a cube face.
        if (!m_Impl->m_Buffers) return false;
        const auto& entries = m_Impl->m_Cache->m_Entries;
        const auto found = entries.find(&geometry);
        if (found == entries.end()) return false;
        const auto& sections = found->second->m_GeometrySections;
        const auto it = std::ranges::lower_bound(sections, section, {}, [](const auto& item) { return item.first; });
        if (it == sections.end() || it->first != section) return false;
        const auto& nodes = found->second->m_GeometryNodes;
        const auto& root = nodes[it->second];
        if (root.m_FirstIndex != first || root.m_EndIndex - first != count) return false;

        const auto matrix = localToRender * renderToClip;
        std::array<float, 16> clip{};
        for (int row = 0; row < 4; ++row)
            for (int col = 0; col < 4; ++col)
                clip[row*4+col] = static_cast<float>(matrix.At(row, col));
        GeometryFrustum frustum(clip);
        // Depth VS applies two float transforms. Allow for cancellation of
        // their translations in addition to the node's own roundoff guard.
        for (std::size_t plane = 0; plane < 6; ++plane)
        {
            const int axis = static_cast<int>(plane / 2);
            double padding = 0;
            for (int k = 0; k < 4; ++k)
            {
                double extent = std::abs(localToRender.At(3, k));
                for (int j = 0; j < 3; ++j)
                    extent += std::max(std::abs(root.m_Bounds.m_Min[j]), std::abs(root.m_Bounds.m_Max[j])) *
                        std::abs(localToRender.At(j, k));
                padding += (extent * 32 * std::numeric_limits<float>::epsilon() + (k < 3 ? .002 : 0)) *
                    (std::abs(renderToClip.At(k, axis)) + std::abs(renderToClip.At(k, 3)));
            }
            frustum.m_Planes[plane][3] += static_cast<float>(padding);
        }

        for (auto i = it->second; i < root.m_End;)
        {
            const auto& node = nodes[i];
            const auto visible = frustum.Test(node, i);
            if (visible == GeometryFrustum::Intersection::Partial && i + 1 < node.m_End && node.m_Count > 16)
            {
                ++i;
                continue;
            }
            i = node.m_End;
            if (visible == GeometryFrustum::Intersection::Outside) continue;
            // Keep draw order. Fill small holes and bound draw amplification
            // on interleaved assets by joining the tail, never by dropping it.
            if (ranges.empty() || (ranges.size() < 12 &&
                node.m_FirstIndex - (ranges.back().m_First + ranges.back().m_Count) > 2048u * 3u))
                ranges.push_back({node.m_FirstIndex, node.m_EndIndex - node.m_FirstIndex});
            else
                ranges.back().m_Count = node.m_EndIndex - ranges.back().m_First;
        }
        return true;
    }

    void VirtualSceneFrame::ResolveFeedback() const { m_Impl->Resolve(); }
    VirtualSceneFrame::~VirtualSceneFrame() = default;

    VirtualDraw VirtualSceneFrame::Use(const VirtualTextureSources& textures, const MaterialBinding& material,
        const Ant::SharedPtr<const VirtualAssetIndex>& geometry, std::uint32_t section,
        const Ant::Math::Matrix4x4& localToWorld, const VirtualGeometrySelection& view)
    {
        auto& frame = *m_Impl;
        auto& cache = *frame.m_Cache;
        auto& buffers = *frame.m_Buffers;
        VirtualDraw result;
        if (cache.m_Options.m_bEnableVirtualTexture && cache.m_Options.m_TexturePoolPages &&
            buffers.m_TextureBufferIndex != MissingSlot)
        {
            const std::array slots{material.m_BaseColor, material.m_Normal, material.m_Orm};
            for (std::size_t i = 0; i < textures.size(); ++i)
            {
                if (!textures[i] || !slots[i].m_View)
                    continue;
                const auto format = slots[i].m_View->GetTexture().GetDesc().m_Format;
                const auto pool = format == Format::R8G8B8A8Srgb ? 1u : 0u;
                const auto entry = cache.Get(textures[i], pool);
                result.m_Textures[i] = frame.BindTexture(entry);
            }
        }
        if (cache.m_Options.m_bEnableVirtualGeometry && cache.m_Options.m_GeometryPoolPages && geometry)
        {
            const auto entry = cache.Get(geometry, 2);
            const auto& sections = entry->m_GeometrySections;
            const auto it = std::ranges::lower_bound(sections, section, {}, [](const auto& item) { return item.first; });
            if (it != sections.end() && it->first == section)
            {
                auto& ids = buffers.m_GeometryClusterIds;
                auto& groupDraws = buffers.m_GroupDraws;
                GeometryWork work{.m_Entry = entry, .m_Viewport = {view.m_Width, view.m_Height},
                    .m_DrawFirst = static_cast<std::uint32_t>(ids.size()),
                    .m_FirstGroupDraw = static_cast<std::uint32_t>(groupDraws.size()), .m_bShadow = view.m_bShadow,
                    .m_bTestCoverage = !view.m_bShadow && material.m_AlphaCutoff < 0 && !material.m_bThinGlass};
                const auto matrix = localToWorld * view.m_RenderToClip;
                for (int row = 0; row < 4; ++row)
                    for (int column = 0; column < 4; ++column)
                        work.m_LocalToClip[row * 4 + column] = static_cast<float>(matrix.At(row, column));
                GeometryFrustum frustum(work.m_LocalToClip);
                const auto slopes = ProjectionSlopes(work.m_LocalToClip);
                const auto& nodes = entry->m_GeometryNodes;
                const auto root = it->second;
                work.m_InputCount = nodes[root].m_Count;
                const auto end = nodes[root].m_End;
                for (auto nodeIndex = root; nodeIndex != end;)
                {
                    const auto& node = nodes[nodeIndex];
                    const auto visibility = frustum.Test(node, nodeIndex);
                    if (visibility == GeometryFrustum::Intersection::Outside)
                    {
                        nodeIndex = node.m_End;
                        continue;
                    }
                    if (node.m_Group != MissingSlot)
                    {
                        const auto& group = geometry->m_GeometryGroups[node.m_Group];
                        if (GroupFitsPixelError(node.m_Bounds, work.m_LocalToClip, slopes, work.m_Viewport, group.m_Error,
                            cache.m_Options.m_GeometryPixelError))
                        {
                            if (groupDraws.size() > work.m_FirstGroupDraw &&
                                groupDraws.back().m_FirstIndex + groupDraws.back().m_IndexCount == group.m_FirstIndex)
                                groupDraws.back().m_IndexCount += group.m_IndexCount;
                            else
                                groupDraws.push_back({.m_IndexCount = group.m_IndexCount, .m_FirstIndex = group.m_FirstIndex});
                            ++work.m_Groups;
                            work.m_GroupTriangles += group.m_IndexCount / 3;
                            work.m_GroupCoveredClusters += group.m_ClusterCount;
                            work.m_GroupLodTriangles[group.m_Level - 1] += group.m_IndexCount / 3;
                            nodeIndex = node.m_End;
                            continue;
                        }
                    }
                    if ((visibility == GeometryFrustum::Intersection::Inside && !node.m_bHasGroup) ||
                        node.m_End == nodeIndex + 1)
                    {
                        if (ids.size() + node.m_Count > (1u << 20))
                        {
                            ids.resize(work.m_DrawFirst);
                            groupDraws.resize(work.m_FirstGroupDraw);
                            return result;
                        }
                        const auto first = ids.size();
                        ids.resize(first + node.m_Count);
                        std::iota(ids.begin() + first, ids.end(), node.m_First);
                        nodeIndex = node.m_End;
                    }
                    else
                        ++nodeIndex;
                }
                work.m_Count = static_cast<std::uint32_t>(ids.size()) - work.m_DrawFirst;
                work.m_GroupDrawCount = static_cast<std::uint32_t>(groupDraws.size()) - work.m_FirstGroupDraw;
                result.m_GeometryWork = static_cast<std::uint32_t>(buffers.m_Work.size());
                buffers.m_Work.push_back(std::move(work));
            }
        }
        return result;
    }

    std::uint64_t VirtualSceneFrame::GetShadowResidencyRevision(const VirtualAssetIndex& asset) const noexcept
    {
        return m_Impl->m_Cache->GetShadowResidencyRevision(asset);
    }

    void VirtualSceneFrame::AddPassesBefore(RenderGraphBuilder& graph)
    {
        auto& frame = *m_Impl;
        auto& cache = *frame.m_Cache;
        auto& buffers = *frame.m_Buffers;
        if (!buffers.m_GroupDraws.empty())
        {
            const auto bytes = buffers.m_GroupDraws.size() * sizeof(GeometryGroupDraw);
            frame.m_GroupArgs = ImportBuffer(graph, frame.EnsureBuffer(buffers.m_GroupArgs, bytes,
                BufferUsage::Storage, "VirtualGeometry.GroupIndirectArguments"));
            RenderGraphComputePassDesc upload{.m_Name = "VirtualGeometry.UploadGroupArguments"};
            AddUse(upload.m_BufferUses, frame.m_GroupArgs, ResourceAccess::CopyDest);
            graph.AddComputePass(std::move(upload), [keep = m_Impl](RenderGraphComputeEncoder& encoder) {
                encoder.UploadBufferRange(keep->m_GroupArgs, 0,
                    std::as_bytes(std::span(keep->m_Buffers->m_GroupDraws)));
            });
        }
        const auto plan = frame.m_ReadyUploads;
        if (plan)
        {
            struct Copy
            {
                RenderGraphBufferHandle m_Table, m_EvictedTable;
                RenderGraphTextureHandle m_Atlas;
            };
            RenderGraphComputePassDesc pass{.m_Name = "VirtualPages.Upload"};
            std::vector<Copy> copies;
            RenderGraphBufferHandle vertices, indices;
            for (const auto& upload : plan->m_Uploads)
            {
                const auto& entry = *upload.m_Entry;
                auto& copy = copies.emplace_back();
                copy.m_Table = ImportBuffer(graph, *entry.m_Table);
                AddUse(pass.m_BufferUses, copy.m_Table, ResourceAccess::CopyDest);
                if (upload.m_Evicted)
                {
                    copy.m_EvictedTable = ImportBuffer(graph, *upload.m_Evicted->m_Table);
                    AddUse(pass.m_BufferUses, copy.m_EvictedTable, ResourceAccess::CopyDest);
                }
                if (entry.m_Pool < 2)
                {
                    copy.m_Atlas = ImportTexture(graph, *cache.m_Pools[entry.m_Pool].m_Atlas);
                    AddUse(pass.m_TextureUses, copy.m_Atlas, ResourceAccess::CopyDest);
                }
                else if (!vertices.IsValid())
                {
                    vertices = ImportBuffer(graph, *cache.m_Vertices);
                    indices = ImportBuffer(graph, *cache.m_Indices);
                    AddUse(pass.m_BufferUses, vertices, ResourceAccess::CopyDest);
                    AddUse(pass.m_BufferUses, indices, ResourceAccess::CopyDest);
                }
            }
            graph.AddComputePass(std::move(pass), [keep = frame.m_Cache, plan, copies = std::move(copies),
                vertices, indices](RenderGraphComputeEncoder& commands) {
                for (std::size_t n = 0; n < copies.size(); ++n)
                {
                    const auto& upload = plan->m_Uploads[n];
                    const auto& entry = *upload.m_Entry;
                    const auto& copy = copies[n];
                    const auto page = upload.m_Response->m_Request.m_Page;
                    const auto slot = upload.m_Slot;
                    const auto bytes = std::as_bytes(std::span(upload.m_Response->m_Bytes));
                    if (entry.m_Pool < 2)
                    {
                        const auto columns = keep->m_Pools[entry.m_Pool].m_Columns;
                        if (upload.m_Evicted)
                            commands.UploadBufferRange(copy.m_EvictedTable,
                                ReadPageIndex(*upload.m_Evicted, upload.m_EvictedPage) * 4ull, AsBytes(0u));
                        commands.UploadTextureRegion(copy.m_Atlas,
                            (slot % columns) * VirtualTileExtent, (slot / columns) * VirtualTileExtent,
                            VirtualTileExtent, VirtualTileExtent, VirtualTileExtent * 4, bytes);
                        commands.UploadBufferRange(copy.m_Table, ReadPageIndex(entry, page) * 4ull, AsBytes(slot + 1));
                    }
                    else
                    {
                        if (upload.m_Evicted)
                            commands.UploadBufferRange(copy.m_EvictedTable,
                                upload.m_Evicted->m_GeometryOffsets[upload.m_EvictedPage],
                                AsBytes(std::array{0u, MissingSlot}));
                        const auto vertexBytes = entry.m_GeometryVertexBytes[page];
                        commands.UploadBufferRange(vertices, slot * VertexSlotBytes, bytes.first(vertexBytes));
                        commands.UploadBufferRange(indices, slot * IndexSlotBytes, bytes.subspan(vertexBytes));
                        commands.UploadBufferRange(copy.m_Table, entry.m_GeometryOffsets[page],
                            AsBytes(std::array{slot * VirtualClusterTriangles * 3, slot * VirtualClusterVertices}));
                    }
                }
                commands.OnSubmitFence([keep, plan](std::uint64_t fence) {
                    keep->ResetUploadStats();
                    if (fence)
                        keep->Commit(*plan);
                    keep->m_ActivePlan.reset();
                });
            });

            RenderGraphComputePassDesc resolve{.m_Name = "VirtualTexture.ResolvePages"};
            std::vector<std::pair<RenderGraphBufferHandle, std::uint32_t>> tables;
            for (const auto& [source, entry] : plan->m_ChangedAssets)
            {
                if (!entry->m_bResolvedTextureTable)
                    continue;
                const auto table = ImportBuffer(graph, *entry->m_Table);
                AddUse(resolve.m_BufferUses, table, ResourceAccess::UnorderedAccess);
                tables.emplace_back(table, static_cast<std::uint32_t>(source->m_Pages.size()));
            }
            if (!tables.empty())
                graph.AddComputePass(std::move(resolve), [keep = frame.m_Cache, tables = std::move(tables)](RenderGraphComputeEncoder& encoder) {
                    for (const auto& [table, pages] : tables)
                    {
                        const std::array bindings{RenderGraphShaderBinding{.m_Name = "PageTable", .m_Buffer = table}};
                        encoder.DispatchProgrammable(*keep->m_ResolveTextures, bindings, (pages + 63u) / 64u);
                    }
                });
        }

        if (!buffers.m_GeometryClusterIds.empty())
        {
            const auto count = buffers.m_GeometryClusterIds.size();
            const auto indirectBytes = 2 * count * DrawBytes;
            const auto feedbackBytes = count * sizeof(std::uint32_t);
            const auto candidates = ImportBuffer(graph, frame.EnsureBuffer(buffers.m_GeometryCandidates,
                feedbackBytes, BufferUsage::Storage, "VirtualGeometry.Candidates"));
            RenderGraphComputePassDesc upload{.m_Name = "VirtualGeometry.UploadCandidates"};
            AddUse(upload.m_BufferUses, candidates, ResourceAccess::CopyDest);
            graph.AddComputePass(std::move(upload), [keep = m_Impl, candidates](RenderGraphComputeEncoder& encoder) {
                const auto& ids = keep->m_Buffers->m_GeometryClusterIds;
                encoder.UploadBufferRange(candidates, 0, std::as_bytes(std::span(ids)));
            });
            frame.m_Args = ImportBuffer(graph, frame.EnsureBuffer(buffers.m_Args, indirectBytes,
                BufferUsage::Storage, "VirtualGeometry.IndirectArguments"));
            frame.m_Feedback = ImportBuffer(graph, frame.EnsureBuffer(buffers.m_GeometryFeedback,
                feedbackBytes, BufferUsage::Storage, "VirtualGeometry.Feedback"));
            frame.m_Candidates = candidates;
            DispatchGeometry(graph, {});
        }

        cache.m_Stats.m_FeedbackBlocks = static_cast<std::uint32_t>(frame.m_BlockCount);
        cache.m_Stats.m_FeedbackTextures = static_cast<std::uint32_t>(frame.m_TextureBindings.size());
        if (frame.m_BlockCount)
        {
            RenderGraphComputePassDesc pass{.m_Name = "VirtualTexture.ClearFeedback"};
            std::vector<std::pair<RenderGraphBufferHandle, std::uint32_t>> clears;
            for (std::size_t i = 0; i < frame.m_BlockCount; ++i)
            {
                const auto& block = buffers.m_TextureBlocks[i];
                const auto feedback = ImportBuffer(graph, *block.m_Buffer);
                pass.m_WriteBuffers.push_back(feedback);
                clears.emplace_back(feedback, block.m_UsedWords);
                frame.m_CopySources.emplace_back(feedback, 4ull * block.m_UsedWords);
            }
            graph.AddComputePass(std::move(pass), [clears = std::move(clears)](RenderGraphComputeEncoder& encoder) {
                for (const auto& [handle, count] : clears)
                    encoder.DispatchFillUint32(handle, 0, count);
            });
        }
    }

    void VirtualSceneFrame::AddGeometryOcclusion(RenderGraphBuilder& graph, RenderGraphTextureHandle depth,
        std::uint32_t width, std::uint32_t height)
    {
        const auto& frame = *m_Impl;
        const auto& work = frame.m_Buffers->m_Work;
        if (!frame.m_Cache->m_Options.m_bGeometryOcclusion || !frame.m_Candidates.IsValid() ||
            !depth.IsValid() || !width || !height ||
            std::ranges::none_of(work, [](const auto& item) { return item.m_bTestCoverage && item.m_Count; }))
            return;
        // Do not reuse depth at another resolution or from a partial viewport.
        for (const auto& item : work)
            if (item.m_bTestCoverage && (item.m_Viewport[0] != static_cast<float>(width) ||
                                         item.m_Viewport[1] != static_cast<float>(height)))
                return;
        const auto groupsX = (width + 31u) / 32u;
        const auto groupsY = (height + 31u) / 32u;
        const std::uint64_t tiles = ((width + 3ull) / 4ull) * ((height + 3ull) / 4ull) +
            static_cast<std::uint64_t>(groupsX) * groupsY;
        const auto hierarchy = graph.CreateBuffer({4ull * tiles, BufferUsage::Storage, "VirtualGeometry.FarDepth"});
        RenderGraphComputePassDesc pass{.m_Name = "VirtualGeometry.ReduceDepth",
            .m_TextureUses = {{depth, ResourceAccess::ShaderResource}},
            .m_BufferUses = {{hierarchy, ResourceAccess::UnorderedAccess}}};
        graph.AddComputePass(std::move(pass), [keep = m_Impl, depth, hierarchy, groupsX, groupsY](RenderGraphComputeEncoder& encoder) {
            const std::array bindings{
                RenderGraphShaderBinding{.m_Name = "CameraDepth", .m_Texture = depth},
                RenderGraphShaderBinding{.m_Name = "FarDepth", .m_Buffer = hierarchy}};
            encoder.DispatchProgrammable(*keep->m_Cache->m_ReduceDepth, bindings, groupsX, groupsY, 1);
        });
        DispatchGeometry(graph, hierarchy);
    }

    void VirtualSceneFrame::DispatchGeometry(RenderGraphBuilder& graph, RenderGraphBufferHandle hierarchy)
    {
        const auto& frame = *m_Impl;
        const auto& buffers = *frame.m_Buffers;
        const auto candidates = frame.m_Candidates;
        const auto indirectBytes = 2 * buffers.m_GeometryClusterIds.size() * DrawBytes;
        const auto feedbackBytes = buffers.m_GeometryClusterIds.size() * sizeof(std::uint32_t);
        const bool cull = hierarchy.IsValid();
        RenderGraphComputePassDesc pass{.m_Name = cull ? "VirtualGeometry.TestCoverage" : "VirtualGeometry.Select"};
        if (cull) AddUse(pass.m_BufferUses, hierarchy, ResourceAccess::ShaderResource);
        AddUse(pass.m_BufferUses, candidates, ResourceAccess::ShaderResource);
        AddUse(pass.m_BufferUses, frame.m_Args, ResourceAccess::UnorderedAccess);
        AddUse(pass.m_BufferUses, frame.m_Feedback, ResourceAccess::UnorderedAccess);
        std::vector<RenderGraphBufferHandle> tables;
        for (const auto& work : buffers.m_Work)
        {
            const auto handle = ImportBuffer(graph, *work.m_Entry->m_Table);
            tables.push_back(handle);
            AddUse(pass.m_BufferUses, handle, ResourceAccess::ShaderResource);
        }
        graph.AddComputePass(std::move(pass), [keep = m_Impl, tables = std::move(tables), candidates,
            indirectBytes, feedbackBytes, hierarchy, cull](RenderGraphComputeEncoder& encoder) {
            const auto& buffers = *keep->m_Buffers;
            for (std::size_t i = 0; i < buffers.m_Work.size(); ++i)
            {
                const auto& work = buffers.m_Work[i];
                if (cull && !work.m_bTestCoverage) continue;
                // Section materials do not participate in the selection shader.
                // Keep their independent feedback slices and batch only work
                // sharing the table, clip transform, pixel metric and output range.
                const auto first = i;
                std::uint32_t span = work.m_Count;
                while (i + 1 < buffers.m_Work.size())
                {
                    const auto& next = buffers.m_Work[i + 1];
                    if (work.m_Entry != next.m_Entry || work.m_LocalToClip != next.m_LocalToClip ||
                        work.m_Viewport != next.m_Viewport || next.m_DrawFirst != work.m_DrawFirst + span ||
                        (cull && !next.m_bTestCoverage))
                        break;
                    span += next.m_Count;
                    ++i;
                }
                const auto maxClusters = MaxComputeGroupsPerDimension * 64u;
                for (std::uint32_t start = 0; start < span; start += maxClusters)
                {
                    const auto count = std::min(maxClusters, span - start);
                    GeometryView constants{};
                    constants.m_LocalToClip = work.m_LocalToClip;
                    constants.m_ViewportAndError = {work.m_Viewport[0], work.m_Viewport[1],
                        keep->m_Cache->m_Options.m_GeometryPixelError, 0};
                    constants.m_ClusterRange = {work.m_DrawFirst + start, count, 0,
                        static_cast<std::uint32_t>(buffers.m_GeometryClusterIds.size())};
                    const std::array bindings{
                        RenderGraphShaderBinding{.m_Name = "GeometryView", .m_Constants = AsBytes(constants)},
                        RenderGraphShaderBinding{.m_Name = "Clusters", .m_Buffer = tables[first]},
                        RenderGraphShaderBinding{.m_Name = "Candidates", .m_Buffer = candidates,
                            .m_BufferRange = {0, feedbackBytes}},
                        RenderGraphShaderBinding{.m_Name = "DrawArgs", .m_Buffer = keep->m_Args,
                            .m_BufferRange = {0, indirectBytes}},
                        RenderGraphShaderBinding{.m_Name = "Feedback", .m_Buffer = keep->m_Feedback,
                            .m_BufferRange = {0, feedbackBytes}},
                        RenderGraphShaderBinding{.m_Name = "FarDepth", .m_Buffer = hierarchy},
                    };
                    auto& pipeline = cull ? keep->m_Cache->m_TestCoverage : keep->m_Cache->m_Select;
                    encoder.DispatchProgrammable(*pipeline, std::span(bindings).first(cull ? 6u : 5u), (count + 63u) / 64u);
                }
            }
        });
    }

    void VirtualSceneFrame::DeclareInputs(RenderGraphBuilder& graph,
        RenderGraphRasterPassDesc& pass, const VirtualDraw& draw) const
    {
        RasterInputs(*this, graph, pass).Add(draw);
    }

    void VirtualSceneFrame::RasterInputs::Add(const VirtualDraw& draw)
    {
        auto& graph = m_Graph;
        auto& pass = m_Pass;
        auto& frame = *m_Frame.m_Impl;
        for (const auto& binding : draw.m_Textures)
        {
            if (!binding.m_Atlas)
                continue;
            // Read the actual binding, including a possible null feedback
            // UAV in the camera prepass. Camera bindings may be temporary.
            const auto key = reinterpret_cast<std::uintptr_t>(binding.m_PageTable);
            auto& seen = m_Textures[((key >> 4) ^ (key >> 12)) % m_Textures.size()];
            if (seen.m_PageTable == binding.m_PageTable && seen.m_Atlas == binding.m_Atlas &&
                seen.m_Feedback == binding.m_Feedback) continue;
            seen = binding;
            if (binding.m_Feedback)
                AddUse(pass.m_BufferUses, ImportBuffer(graph, *binding.m_Feedback), ResourceAccess::UnorderedAccess);
            AddUse(pass.m_BufferUses, ImportBuffer(graph, *const_cast<IRHIBuffer*>(binding.m_PageTable)),
                ResourceAccess::ShaderResource);
            auto& texture = const_cast<IRHITexture&>(binding.m_Atlas->GetTexture());
            AddUse(pass.m_TextureUses, ImportTexture(graph, texture), ResourceAccess::ShaderResource);
        }
        if (draw.UsesGeometry())
        {
            const auto& work = frame.m_Buffers->m_Work[draw.m_GeometryWork];
            if (work.m_GroupDrawCount)
            {
                if (!m_bGroups)
                {
                    AddUse(pass.m_BufferUses, frame.m_GroupArgs, ResourceAccess::IndirectArgument);
                    m_bGroups = true;
                }
                auto& indices = *work.m_Entry->m_GeometryGroupIndices;
                if (m_LastIndices != &indices)
                {
                    AddUse(pass.m_BufferUses, ImportBuffer(graph, indices), ResourceAccess::VertexOrIndexBuffer);
                    m_LastIndices = &indices;
                }
            }
            if (!work.m_Count || m_bDetailed) return;
            m_bDetailed = true;
            const auto& cache = *frame.m_Cache;
            AddUse(pass.m_BufferUses, frame.m_Args, ResourceAccess::IndirectArgument);
            AddUse(pass.m_BufferUses, ImportBuffer(graph, *cache.m_Vertices), ResourceAccess::VertexOrIndexBuffer);
            AddUse(pass.m_BufferUses, ImportBuffer(graph, *cache.m_Indices), ResourceAccess::VertexOrIndexBuffer);
        }
    }

    void VirtualSceneFrame::AddPassesAfter(RenderGraphBuilder& graph)
    {
        auto& frame = *m_Impl;
        auto& buffers = *frame.m_Buffers;
        if (buffers.m_TextureBufferIndex == MissingSlot && !buffers.m_GeometryClusterIds.empty())
            return;
        auto sources = frame.m_CopySources;
        std::uint64_t bytes = buffers.m_GeometryClusterIds.size() * sizeof(std::uint32_t);
        if (bytes != 0)
            sources.insert(sources.begin(), {frame.m_Feedback, bytes});
        buffers.m_TextureReads = std::move(frame.m_TextureReads);
        for (auto& read : buffers.m_TextureReads)
            read.m_Offset += bytes;
        bytes += frame.m_FeedbackBytes;
        buffers.m_HostBytes = bytes;
        RenderGraphBufferHandle host;
        RenderGraphComputePassDesc pass{.m_Name = "VirtualPages.CopyFeedback"};
        if (bytes)
        {
            host = ImportBuffer(graph, frame.EnsureBuffer(buffers.m_Host, bytes,
                BufferUsage::HostRead, "VirtualPages.HostFeedback"));
            for (auto [source, size] : sources)
                pass.m_BufferUses.push_back({source, ResourceAccess::CopySource, {0, size}});
            pass.m_BufferUses.push_back({host, ResourceAccess::CopyDest, {0, bytes}});
        }
        else
        {
            // Empty and fully coarsened cuts still publish when this view completes.
            pass.m_Name = "VirtualGeometry.CaptureSelection";
            auto& cache = *frame.m_Cache;
            if (buffers.m_Work.empty() && !cache.m_EmptyCaptureDependency)
                cache.m_EmptyCaptureDependency = cache.Buffer(sizeof(std::uint32_t), BufferUsage::Storage,
                    "VirtualGeometry.EmptyCapture");
            auto& dependency = buffers.m_Work.empty() ? *cache.m_EmptyCaptureDependency : *buffers.m_Work.front().m_Entry->m_Table;
            AddUse(pass.m_BufferUses, ImportBuffer(graph, dependency), ResourceAccess::ShaderResource);
        }
        graph.AddComputePass(std::move(pass), [keep = m_Impl, sources = std::move(sources), host]
            (RenderGraphComputeEncoder& encoder) {
            std::uint64_t offset = 0;
            for (auto [source, size] : sources)
            {
                encoder.CopyHostBuffer(source, host, size, offset);
                offset += size;
            }
            encoder.OnSubmitFence([keep](std::uint64_t fence) {
                if (fence)
                {
                    keep->m_Buffers->m_Fence = fence;
                    keep->m_Cache->m_Captures.push_back(keep->m_Buffers);
                }
            });
        });
    }

    bool VirtualSceneFrame::CanCombineDepth(const VirtualDraw& first, const VirtualDraw& next,
        std::uint32_t sections) const noexcept
    {
        if (!first.UsesGeometry() || !next.UsesGeometry() || first.m_GeometryWork + sections != next.m_GeometryWork)
            return false;
        const auto& work = m_Impl->m_Buffers->m_Work;
        const auto& a = work[first.m_GeometryWork];
        const auto& b = work[next.m_GeometryWork];
        return a.m_Entry == b.m_Entry && a.m_LocalToClip == b.m_LocalToClip && a.m_Viewport == b.m_Viewport &&
            a.m_bShadow == b.m_bShadow && a.m_bTestCoverage == b.m_bTestCoverage;
    }

    std::uint32_t VirtualSceneFrame::DrawGeometry(IRHIGraphicsEncoder& encoder,
        const VirtualDraw& draw, const RenderMesh& fallback, std::uint32_t sections) const
    {
        std::array<GeometrySubmission, 3> submissions;
        const auto count = GatherGeometry(draw, fallback, submissions, sections);
        for (std::uint32_t i = 0; i < count; ++i)
        {
            const auto& item = submissions[i];
            encoder.DrawMeshIndexedIndirect(item.m_Mesh, *item.m_Arguments, item.m_Offset, item.m_Count);
        }
        return count;
    }

    std::uint32_t VirtualSceneFrame::GatherGeometry(const VirtualDraw& draw, const RenderMesh& fallback,
        std::array<GeometrySubmission, 3>& submissions, std::uint32_t sections) const
    {
        const auto& buffers = *m_Impl->m_Buffers;
        const auto& work = buffers.m_Work[draw.m_GeometryWork];
        // Use() appends to both streams in lockstep, including empty sections.
        if (!sections || sections > buffers.m_Work.size() - draw.m_GeometryWork)
            throw std::invalid_argument("Invalid virtual geometry section range");
        const auto& last = buffers.m_Work[draw.m_GeometryWork + sections - 1];
        const auto groupCount = last.m_FirstGroupDraw + last.m_GroupDrawCount - work.m_FirstGroupDraw;
        const auto count = last.m_DrawFirst + last.m_Count - work.m_DrawFirst;
        if (groupCount)
        {
            auto group = fallback.ToDrawMeshDesc();
            group.m_IndexBuffer = work.m_Entry->m_GeometryGroupIndices.Get();
            group.m_StartIndex = 0;
            group.m_IndexCount = static_cast<std::uint32_t>(group.m_IndexBuffer->GetDesc().m_SizeInBytes / sizeof(std::uint32_t));
            submissions[0] = {group, buffers.m_GroupArgs.Get(),
                work.m_FirstGroupDraw * sizeof(GeometryGroupDraw), groupCount};
        }
        const auto groupSubmissions = static_cast<std::uint32_t>(groupCount != 0);
        if (!count)
            return groupSubmissions;
        const auto& cache = *m_Impl->m_Cache;
        auto& args = *buffers.m_Args;
        submissions[groupSubmissions] = {fallback.ToDrawMeshDesc(), &args,
            work.m_DrawFirst * DrawBytes, count};
        auto detail = fallback.ToDrawMeshDesc();
        detail.m_VertexBuffer = cache.m_Vertices.Get();
        detail.m_IndexBuffer = cache.m_Indices.Get();
        detail.m_VertexCount = cache.m_Options.m_GeometryPoolPages * VirtualClusterVertices;
        detail.m_StartIndex = 0;
        detail.m_IndexCount = cache.m_Options.m_GeometryPoolPages * VirtualClusterTriangles * 3;
        submissions[groupSubmissions + 1] = {detail, &args,
            (buffers.m_GeometryClusterIds.size() + work.m_DrawFirst) * DrawBytes, count};
        return groupSubmissions + 2;
    }
}
