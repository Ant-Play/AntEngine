    namespace
    {
        constexpr std::uint64_t StaticUploadBudget = 4 * 1024 * 1024;
        // Choose the same size classes at bootstrap and on growth. Committed
        // buffers consume real VRAM, so bound *extra* slack across all three
        // arenas. Unknown budgets keep the original prefix reservation.
        constexpr std::uint64_t StaticPrefixCapacity(std::uint64_t bytes)
        {
            constexpr std::uint64_t maxRawBytes = 0xfffffffcu;
            const auto reserve = bytes >= 1024 * 1024 ?
                std::min<std::uint64_t>(bytes / 4u, 256 * 1024 * 1024) : 0;
            return std::min(maxRawBytes, (bytes + reserve + 3u) & ~std::uint64_t{3});
        }

        constexpr std::uint64_t StaticGrowthAllowance(const RHI::VideoMemoryUsage& usage, std::uint64_t required)
        {
            if (!usage.m_bAvailable || usage.m_LocalBudgetBytes <= usage.m_LocalBytes) return 0;
            const auto free = usage.m_LocalBudgetBytes - usage.m_LocalBytes;
            if (required >= free) return 0;
            return std::min<std::uint64_t>({(free - required) / 8u, usage.m_LocalBudgetBytes / 20u, 512ull << 20});
        }

        constexpr std::uint64_t RoundStaticCapacity(std::uint64_t capacity, std::uint64_t& allowance)
        {
            if (capacity < (1u << 20)) return capacity;
            const auto rounded = std::min<std::uint64_t>(0xfffffffcu, std::bit_ceil(capacity));
            if (rounded - capacity > allowance) return capacity;
            allowance -= rounded - capacity;
            return rounded;
        }

        static_assert([] {
            std::uint64_t allowance = 8u << 20;
            return StaticGrowthAllowance({}, 4096) == 0 && StaticPrefixCapacity(4) == 4 &&
                RoundStaticCapacity(24u << 20, allowance) == (32u << 20) && allowance == 0 &&
                RoundStaticCapacity(24u << 20, allowance) == (24u << 20);
        }());
        constexpr std::uint32_t PendingStaticRoot = std::numeric_limits<std::uint32_t>::max();
        constexpr std::array<const char*, 3> StaticBufferNames{
            "DiffuseGI.TraceNodes", "DiffuseGI.TraceTriangles", "DiffuseGI.TraceOpacity"};

        struct StaticTopNode
        {
            float m_Min[3]{};
            std::uint32_t m_Root = 0;
            float m_Max[3]{};
            std::uint32_t m_Escape = 0;
            std::uint32_t m_TriangleStart = 0, m_OpacityStart = 0, m_NodeCount = 0;
            std::uint32_t m_Padding = 0;
        };
        static_assert(sizeof(StaticTopNode) == 48);

        StaticPayload BuildStaticPayload(const RenderPrimitive& primitive, Vector3 origin, std::stop_token stop = {})
        {
            std::vector<BuildTriangle> build;
            build.reserve(CanTraceRelief(primitive) ? 2 : primitive.m_StaticMesh->GetIndexCount() / 3);
            TraceOpacityData opacity;
            AppendTriangles(primitive, origin, build, opacity, stop);
            StaticPayload result;
            if (build.empty() || stop.stop_requested())
                return result;
            std::vector<TraceNode> nodes;
            nodes.reserve(build.size());
            BuildNodes(std::span(build), 0, nodes, stop);
            if (stop.stop_requested()) return {};
            result.m_Nodes = static_cast<std::uint32_t>(nodes.size());
            result.m_Triangles = static_cast<std::uint32_t>(build.size());
            const auto nodeBytes = std::as_bytes(std::span(nodes));
            result.m_Data[0].assign(nodeBytes.begin(), nodeBytes.end());
            auto& triangles = result.m_Data[1];
            triangles.resize(build.size() * sizeof(TraceTriangle));
            for (std::size_t i = 0; i < build.size(); ++i)
                std::memcpy(triangles.data() + i * sizeof(TraceTriangle), &build[i].m_Trace, sizeof(TraceTriangle));
            const auto packed = opacity.Pack();
            const auto opacityBytes = std::as_bytes(std::span(packed));
            result.m_Data[2].assign(opacityBytes.begin(), opacityBytes.end());
            return result;
        }

        RenderPrimitive StaticBuildInput(const RenderPrimitive& primitive)
        {
            RenderPrimitive copy;
            copy.m_StaticMesh = primitive.m_StaticMesh;
            copy.m_MaterialResource = primitive.m_MaterialResource;
            copy.m_SectionMaterials = primitive.m_SectionMaterials;
            copy.m_MaterialBaseColor = primitive.m_MaterialBaseColor;
            copy.m_LocalToWorld = primitive.m_LocalToWorld;
            copy.m_NormalToWorld = primitive.m_NormalToWorld;
            return copy;
        }

        std::vector<std::uint64_t> StaticKey(const RenderPrimitive& primitive)
        {
            // Payloads can be shared by instances with identical immutable source,
            // materials and transform. Actor or region generations are not part of it.
            std::vector<std::uint64_t> key;
            key.reserve(26 + 2 * primitive.m_SectionMaterials.size());
            key.push_back(reinterpret_cast<std::uintptr_t>(primitive.m_StaticMesh.Get()));
            key.push_back(primitive.m_StaticMeshRevision);
            key.push_back(primitive.m_MaterialRevision);
            key.push_back(reinterpret_cast<std::uintptr_t>(primitive.m_MaterialResource.Get()));
            key.push_back(primitive.m_MaterialResource ? primitive.m_MaterialResource->GetRevision() : 0);
            for (const float component : {primitive.m_MaterialBaseColor.R(), primitive.m_MaterialBaseColor.G(),
                    primitive.m_MaterialBaseColor.B(), primitive.m_MaterialBaseColor.A()})
                key.push_back(std::bit_cast<std::uint32_t>(component));
            for (int row = 0; row < 4; ++row)
                for (int col = 0; col < 4; ++col)
                    key.push_back(std::bit_cast<std::uint64_t>(primitive.m_LocalToWorld.At(row, col)));
            for (const auto& material : primitive.m_SectionMaterials)
            {
                key.push_back(reinterpret_cast<std::uintptr_t>(material.Get()));
                key.push_back(material ? material->GetRevision() : 0);
            }
            return key;
        }

        struct StaticAllocation
        {
            std::array<std::uint64_t, 3> m_Offsets{}, m_Sizes{}, m_Committed{};
        };

        struct StaticChunk
        {
            Ant::WeakPtr<const Asset::StaticMeshAsset> m_Mesh;
            std::vector<Ant::WeakPtr<MaterialRenderResource>> m_Materials;
            std::shared_ptr<StaticAllocation> m_Allocation;
            std::shared_ptr<const StaticPayload> m_Payload;
            std::uint32_t m_NodeCount = 0, m_TriangleCount = 0;
            std::uint64_t m_LastUse = 0;
            bool m_bBuilt = false, m_bBuilding = false;

            bool Matches(const RenderPrimitive& primitive) const
            {
                if (m_Mesh.Lock() != primitive.m_StaticMesh || m_Materials.front().Lock() != primitive.m_MaterialResource)
                    return false;
                for (std::size_t i = 0; i < primitive.m_SectionMaterials.size(); ++i)
                    if (m_Materials[i + 1].Lock() != primitive.m_SectionMaterials[i]) return false;
                return true;
            }

            void Reuse(std::shared_ptr<const StaticPayload> payload)
            {
                m_NodeCount = payload->m_Nodes;
                m_TriangleCount = payload->m_Triangles;
                m_bBuilt = true;
                m_Payload = std::move(payload);
            }

            void SetPayload(StaticPayload payload)
            {
                m_NodeCount = payload.m_Nodes;
                m_TriangleCount = payload.m_Triangles;
                m_bBuilt = true;
                if (m_NodeCount)
                    m_Payload = std::make_shared<StaticPayload>(std::move(payload));
            }
        };

        struct StaticBuffer
        {
            Ant::UniquePtr<IRHIBuffer> m_Buffer;
        };
        using StaticBuffers = std::array<std::shared_ptr<StaticBuffer>, 3>;

        struct StaticLeaf
        {
            TraceBounds m_Bounds;
            const StaticChunk* m_Chunk = nullptr;
            bool m_bReady = false;
        };

        void BuildStaticTop(std::span<StaticLeaf> leaves, std::vector<StaticTopNode>& nodes)
        {
            TraceBounds bounds;
            for (const auto& leaf : leaves) bounds.Include(leaf.m_Bounds);
            const auto index = nodes.size();
            auto& node = nodes.emplace_back();
            for (std::size_t axis = 0; axis < 3; ++axis)
            {
                const auto lower = std::array{bounds.m_Min.X(), bounds.m_Min.Y(), bounds.m_Min.Z()};
                const auto upper = std::array{bounds.m_Max.X(), bounds.m_Max.Y(), bounds.m_Max.Z()};
                node.m_Min[axis] = std::nextafter(static_cast<float>(lower[axis] - 1e-5), -std::numeric_limits<float>::infinity());
                node.m_Max[axis] = std::nextafter(static_cast<float>(upper[axis] + 1e-5), +std::numeric_limits<float>::infinity());
            }
            if (leaves.size() == 1)
            {
                const auto& leaf = leaves.front();
                if (leaf.m_bReady)
                {
                    const auto& offsets = leaf.m_Chunk->m_Allocation->m_Offsets;
                    node.m_Root = static_cast<std::uint32_t>(offsets[0] / sizeof(TraceNode)) + 1;
                    node.m_TriangleStart = static_cast<std::uint32_t>(offsets[1] / sizeof(TraceTriangle));
                    node.m_OpacityStart = static_cast<std::uint32_t>(offsets[2]);
                    node.m_NodeCount = leaf.m_Chunk->m_NodeCount;
                }
                else
                    node.m_Root = PendingStaticRoot;
            }
            else
            {
                const auto extent = bounds.m_Max - bounds.m_Min;
                const std::size_t axis = extent.X() >= extent.Y() ? (extent.X() >= extent.Z() ? 0 : 2) :
                    (extent.Y() >= extent.Z() ? 1 : 2);
                const auto half = leaves.size() / 2;
                std::nth_element(leaves.begin(), leaves.begin() + half, leaves.end(), [axis](const StaticLeaf& a, const StaticLeaf& b) {
                    const auto center = [](const TraceBounds& box) {
                        const auto sum = box.m_Min + box.m_Max;
                        return std::array{sum.X(), sum.Y(), sum.Z()};
                    };
                    return center(a.m_Bounds)[axis] < center(b.m_Bounds)[axis];
                });
                BuildStaticTop(leaves.first(half), nodes);
                BuildStaticTop(leaves.subspan(half), nodes);
            }
            nodes[index].m_Escape = static_cast<std::uint32_t>(nodes.size());
        }
    }

    class DiffuseGIStaticUpload final
    {
      public:
        struct Range
        {
            std::shared_ptr<StaticChunk> m_Chunk;
            std::shared_ptr<const StaticPayload> m_Payload;
            std::uint64_t m_Start = 0, m_Size = 0;
            std::size_t m_Slot = 0;
        };
        StaticBuffers m_Buffers, m_CopySource;
        std::vector<Range> m_Writes;
        bool m_bSubmitted = false;
    };

    class DiffuseGIStaticCache final
    {
      public:
        ~DiffuseGIStaticCache()
        {
            for (auto& job : m_Jobs) job.m_Stop.request_stop();
        }

        struct View
        {
            StaticBuffers m_Buffers;
            std::shared_ptr<StaticBuffer> m_Top;
            std::vector<std::shared_ptr<StaticAllocation>> m_Leases;
            Ant::SharedPtr<DiffuseGIStaticUpload> m_Update;
            std::uint32_t m_TopCount = 0, m_Nodes = 0, m_Triangles = 0;
            std::uint64_t m_ActiveBytes = 0;
            std::vector<bool> m_Ready;
            std::vector<std::uint32_t> m_InstanceTriangles;
        };

        View Prepare(IRHIDevice& device, std::span<const RenderPrimitive* const> primitives,
            Vector3 origin, bool fullQuality, DiffuseGIStats& stats, DiffuseGIPreviewCache* preview)
        {
            const auto begin = std::chrono::steady_clock::now();
            ++m_Frame;
            if (m_Pending && !m_Pending->m_bSubmitted && m_Pending.IsUnique())
                m_Pending.Reset();
            if (m_Pending && m_Pending->m_bSubmitted)
            {
                for (const auto& write : m_Pending->m_Writes)
                    write.m_Chunk->m_Allocation->m_Committed[write.m_Slot] = write.m_Start + write.m_Size;
                for (const auto& write : m_Pending->m_Writes)
                    if (Uploaded(*write.m_Chunk)) write.m_Chunk->m_Payload.reset();
                m_Buffers = m_Pending->m_Buffers;
                m_Pending.Reset();
            }

            std::vector<std::shared_ptr<StaticChunk>> active;
            active.reserve(primitives.size());
            for (const auto* source : primitives)
            {
                auto& entry = m_Chunks[StaticKey(*source)];
                if (!entry || !entry->Matches(*source))
                {
                    entry = std::make_shared<StaticChunk>();
                    entry->m_Mesh = source->m_StaticMesh;
                    entry->m_Materials.emplace_back(source->m_MaterialResource);
                    for (const auto& material : source->m_SectionMaterials) entry->m_Materials.emplace_back(material);
                }
                if (entry->m_bBuilt) ++stats.m_StaticChunksReused;
                entry->m_LastUse = m_Frame;
                active.push_back(entry);
            }

            for (auto it = m_Jobs.begin(); it != m_Jobs.end();)
            {
                const auto entry = it->m_Entry.lock();
                if (!entry || entry->m_LastUse != m_Frame) it->m_Stop.request_stop();
                if (it->m_Result.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
                {
                    ++it;
                    continue;
                }
                if (entry)
                {
                    entry->m_bBuilding = false;
                    if (entry->m_LastUse == m_Frame && !it->m_Stop.stop_requested())
                    {
                        entry->SetPayload(it->m_Result.get());
                        ++stats.m_StaticChunksBuilt;
                    }
                }
                it = m_Jobs.erase(it);
            }

            const bool bootstrap = !m_Buffers.front();
            if (bootstrap)
                BuildInitialChunks(primitives, active, origin, stats, preview);
            std::size_t immediateTriangles = 0;
            for (std::size_t i = 0; i < active.size(); ++i)
            {
                auto& entry = active[i];
                if (entry->m_bBuilt || entry->m_bBuilding) continue;
                const auto& source = *primitives[i];
                if (!HasShadowCastingSurface(source))
                {
                    entry->SetPayload({});
                    continue;
                }
                const auto triangles = CanTraceRelief(source) ? 2 : source.m_StaticMesh->GetIndexCount() / 3;
                if (fullQuality || immediateTriangles + triangles <= 2048)
                {
                    immediateTriangles += triangles;
                    entry->SetPayload(BuildStaticPayload(source, origin));
                    ++stats.m_StaticChunksBuilt;
                }
                else if (m_Jobs.size() < 2)
                {
                    std::stop_source stop;
                    const auto token = stop.get_token();
                    m_Jobs.push_back({entry, std::move(stop), std::async(std::launch::async,
                        [input = StaticBuildInput(source), origin, token] { return BuildStaticPayload(input, origin, token); })});
                    entry->m_bBuilding = true;
                }
            }

            for (auto it = m_Chunks.begin(); it != m_Chunks.end();)
            {
                const auto& entry = it->second;
                // Retain only a short warm window, with active views pinning any
                // allocations they still reference. A recycled pointer cannot match an expired owner.
                if (entry->m_LastUse < m_Frame && (entry->m_LastUse + 30 < m_Frame || m_Chunks.size() > active.size() + 32))
                    it = m_Chunks.erase(it);
                else ++it;
            }
            CollectAllocations();
            if (bootstrap)
                Bootstrap(device, active, stats);
            const auto update = PrepareUploads(device, active, stats);

            View result;
            result.m_Buffers = update ? update->m_Buffers : m_Buffers;
            result.m_Update = update;
            std::vector<StaticLeaf> leaves;
            result.m_Ready.reserve(active.size());
            for (std::size_t i = 0; i < active.size(); ++i)
            {
                const auto& entry = active[i];
                const bool ready = entry->m_bBuilt && (Uploaded(*entry) || Completes(*entry, update));
                result.m_Ready.push_back(ready);
                result.m_InstanceTriangles.push_back(ready ? entry->m_TriangleCount : 0);
                if (entry->m_bBuilt && !entry->m_NodeCount)
                    continue;
                const auto box = primitives[i]->m_WorldBounds.ToBox();
                leaves.push_back({{box.Min() - origin, box.Max() - origin}, entry.get(), ready});
                if (ready)
                {
                    ++stats.m_StaticChunksReady;
                    result.m_Leases.push_back(entry->m_Allocation);
                    result.m_Nodes += entry->m_NodeCount;
                    result.m_Triangles += entry->m_TriangleCount;
                    for (const auto size : entry->m_Allocation->m_Sizes) result.m_ActiveBytes += size;
                }
                else
                    ++stats.m_StaticChunksPending;
            }
            std::vector<StaticTopNode> top;
            if (!leaves.empty())
            {
                top.reserve(2 * leaves.size() - 1);
                BuildStaticTop(leaves, top);
            }
            result.m_TopCount = static_cast<std::uint32_t>(top.size());
            if (top.empty()) top.resize(1);
            const auto bytes = std::as_bytes(std::span(top));
            if (!m_Top || m_TopBytes.size() != bytes.size() || !std::equal(m_TopBytes.begin(), m_TopBytes.end(), bytes.begin()))
            {
                m_Top = std::make_shared<StaticBuffer>();
                m_Top->m_Buffer = Upload(device, top, "DiffuseGI.StaticDirectory");
                m_TopBytes.assign(bytes.begin(), bytes.end());
                stats.m_StaticGeometryUploadBytes += bytes.size();
            }
            result.m_Top = m_Top;
            for (const auto& buffer : result.m_Buffers) stats.m_StaticArenaBytes += buffer->m_Buffer->GetDesc().m_SizeInBytes;
            stats.m_StaticBuildMilliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
            return result;
        }

      private:
        using Span = std::pair<std::uint64_t, std::uint64_t>;
        struct Job { std::weak_ptr<StaticChunk> m_Entry; std::stop_source m_Stop; std::future<StaticPayload> m_Result; };
        struct Lease { std::weak_ptr<StaticAllocation> m_Allocation; std::array<Span, 3> m_Ranges; };

        static bool Uploaded(const StaticChunk& entry)
        {
            return (entry.m_bBuilt && !entry.m_NodeCount) ||
                (entry.m_Allocation && entry.m_Allocation->m_Committed == entry.m_Allocation->m_Sizes);
        }

        static bool Completes(const StaticChunk& entry, const Ant::SharedPtr<DiffuseGIStaticUpload>& update)
        {
            if (!entry.m_Allocation || !update) return false;
            auto bytes = entry.m_Allocation->m_Committed;
            for (const auto& write : update->m_Writes)
                if (write.m_Chunk.get() == &entry) bytes[write.m_Slot] = write.m_Start + write.m_Size;
            return bytes == entry.m_Allocation->m_Sizes;
        }

        void CollectAllocations()
        {
            std::erase_if(m_Leases, [&](const Lease& lease) {
                if (!lease.m_Allocation.expired()) return false;
                for (std::size_t slot = 0; slot < 3; ++slot) m_Free[slot].push_back(lease.m_Ranges[slot]);
                return true;
            });
            for (auto& ranges : m_Free)
            {
                std::sort(ranges.begin(), ranges.end());
                std::size_t count = 0;
                for (const auto range : ranges)
                {
                    if (count && ranges[count - 1].second == range.first) ranges[count - 1].second = range.second;
                    else ranges[count++] = range;
                }
                ranges.resize(count);
            }
        }

        void Allocate(StaticChunk& entry)
        {
            entry.m_Allocation = std::make_shared<StaticAllocation>();
            auto& allocation = *entry.m_Allocation;
            Lease lease;
            lease.m_Allocation = entry.m_Allocation;
            for (std::size_t slot = 0; slot < 3; ++slot)
            {
                const auto bytes = static_cast<std::uint64_t>(entry.m_Payload->m_Data[slot].size());
                auto& ranges = m_Free[slot];
                const auto hole = std::find_if(ranges.begin(), ranges.end(), [bytes](Span range) { return range.second - range.first >= bytes; });
                auto& cursor = hole == ranges.end() ? m_Tails[slot] : hole->first;
                constexpr std::uint64_t maxRawBytes = 0xfffffffcu;
                if (bytes > maxRawBytes || cursor > maxRawBytes - bytes)
                    throw std::runtime_error("diffuse GI static storage exceeded raw shader addresses");
                allocation.m_Sizes[slot] = bytes;
                allocation.m_Offsets[slot] = cursor;
                cursor += bytes;
                lease.m_Ranges[slot] = {allocation.m_Offsets[slot], cursor};
                if (hole != ranges.end() && hole->first == hole->second) ranges.erase(hole);
            }
            m_Leases.push_back(std::move(lease));
        }

        static void BuildInitialChunks(std::span<const RenderPrimitive* const> primitives,
            const std::vector<std::shared_ptr<StaticChunk>>& active, Vector3 origin, DiffuseGIStats& stats,
            DiffuseGIPreviewCache* preview)
        {
            // Resolve duplicate instances on the owning thread. Only immutable mesh
            // and material data are borrowed, and all workers finish before we publish.
            std::vector<std::size_t> work;
            std::vector<std::vector<std::uint64_t>> inputs(preview ? active.size() : 0);
            std::set<StaticChunk*> seen;
            std::size_t triangleCount = 0;
            for (std::size_t i = 0; i < active.size(); ++i)
            {
                if (active[i]->m_bBuilt || !seen.insert(active[i].get()).second)
                    continue;
                const auto& primitive = *primitives[i];
                if (!HasShadowCastingSurface(primitive))
                {
                    active[i]->SetPayload({});
                    continue;
                }
                if (preview)
                {
                    inputs[i] = DiffuseGIPreviewCache::StaticInputs(primitive, origin);
                    if (auto payload = preview->LookupStatic(primitive.m_StaticMesh, inputs[i]))
                    {
                        active[i]->Reuse(std::move(payload));
                        ++stats.m_PreviewStaticHits;
                        continue;
                    }
                }
                work.push_back(i);
                triangleCount += CanTraceRelief(primitive) ? 2 : primitive.m_StaticMesh->GetIndexCount() / 3;
            }
            if (work.empty()) return;
            std::stable_sort(work.begin(), work.end(), [&](std::size_t a, std::size_t b) {
                return primitives[a]->m_StaticMesh->GetIndexCount() > primitives[b]->m_StaticMesh->GetIndexCount();
            });
            const auto workerCount = std::min<std::size_t>({work.size(),
                std::clamp(std::thread::hardware_concurrency() / 2u, 1u, 8u), 1 + triangleCount / 65536u});
            std::vector<StaticPayload> results(work.size());
            std::atomic_size_t cursor{0};
            const auto build = [&] {
                for (;;)
                {
                    const auto index = cursor.fetch_add(1, std::memory_order_relaxed);
                    if (index >= work.size()) return;
                    results[index] = BuildStaticPayload(*primitives[work[index]], origin);
                }
            };
            std::vector<std::future<void>> workers;
            for (std::size_t i = 1; i < workerCount; ++i)
                workers.emplace_back(std::async(std::launch::async, build));
            build();
            for (auto& worker : workers) worker.get();
            for (std::size_t i = 0; i < work.size(); ++i)
            {
                const auto index = work[i];
                active[index]->SetPayload(std::move(results[i]));
                if (preview) preview->SaveStatic(primitives[index]->m_StaticMesh,
                    std::move(inputs[index]), active[index]->m_Payload);
                ++stats.m_StaticChunksBuilt;
            }
        }

        void Bootstrap(IRHIDevice& device, const std::vector<std::shared_ptr<StaticChunk>>& active, DiffuseGIStats& stats)
        {
            std::array<std::vector<std::span<const std::byte>>, 3> packed;
            std::vector<std::shared_ptr<const StaticPayload>> owners;
            owners.reserve(active.size());
            for (const auto& chunk : active)
            {
                if (!chunk->m_Payload) continue;
                Allocate(*chunk);
                for (std::size_t slot = 0; slot < 3; ++slot)
                {
                    const auto& data = chunk->m_Payload->m_Data[slot];
                    if (!data.empty()) packed[slot].emplace_back(data);
                }
                chunk->m_Allocation->m_Committed = chunk->m_Allocation->m_Sizes;
                owners.emplace_back(std::move(chunk->m_Payload));
            }
            constexpr std::array<std::byte, 4> empty{};
            std::uint64_t required = 0;
            for (const auto bytes : m_Tails)
                required += StaticPrefixCapacity(std::max<std::uint64_t>(bytes, empty.size()));
            auto allowance = StaticGrowthAllowance(device.QueryVideoMemoryUsage(), required);
            for (std::size_t slot = 0; slot < 3; ++slot)
            {
                if (packed[slot].empty()) packed[slot].push_back(empty);
                const auto bytes = std::max<std::uint64_t>(m_Tails[slot], empty.size());
                const auto capacity = RoundStaticCapacity(StaticPrefixCapacity(bytes), allowance);
                auto buffer = std::make_shared<StaticBuffer>();
                const BufferInitialData initial{.m_SizeInBytes = bytes, .m_Parts = packed[slot],
                    .m_bStoragePrefix = capacity != bytes};
                buffer->m_Buffer = device.CreateBuffer({capacity, BufferUsage::Storage, StaticBufferNames[slot]}, &initial);
                if (!buffer->m_Buffer) throw std::runtime_error("could not bootstrap static GI storage");
                stats.m_StaticGeometryUploadBytes += bytes;
                m_Buffers[slot] = std::move(buffer);
            }
        }

        Ant::SharedPtr<DiffuseGIStaticUpload> PrepareUploads(IRHIDevice& device,
            const std::vector<std::shared_ptr<StaticChunk>>& active, DiffuseGIStats& stats)
        {
            if (m_Pending) return {};
            auto update = Ant::MakeShared<DiffuseGIStaticUpload>();
            std::uint64_t budget = StaticUploadBudget;
            std::set<const StaticChunk*> selected;
            for (const auto& chunk : active)
            {
                if (!chunk->m_Payload || budget == 0 || !selected.insert(chunk.get()).second) continue;
                if (!chunk->m_Allocation) Allocate(*chunk);
                const auto& alloc = *chunk->m_Allocation;
                for (std::size_t slot = 0; slot < 3; ++slot)
                {
                    const auto start = alloc.m_Committed[slot];
                    // Every raw transfer is DWORD-aligned, and both inputs have that alignment.
                    const auto bytes = std::min(budget, alloc.m_Sizes[slot] - start);
                    if (bytes == 0) continue;
                    update->m_Writes.push_back({chunk, chunk->m_Payload, start, bytes, slot});
                    stats.m_StaticGeometryUploadBytes += bytes;
                    budget -= bytes;
                }
            }
            if (update->m_Writes.empty()) return {};
            update->m_Buffers = m_Buffers;
            for (std::size_t slot = 0; slot < 3; ++slot)
            {
                const auto current = m_Buffers[slot]->m_Buffer->GetDesc().m_SizeInBytes;
                if (m_Tails[slot] <= current) continue;
                // Existing ranges keep their offsets. Arena growth is a GPU copy,
                // rather than unpacking old triangles or uploading them from the CPU.
                constexpr std::uint64_t maxRawBytes = 0xfffffffcu;
                const auto capacity = std::min(maxRawBytes, std::bit_ceil(m_Tails[slot]));
                auto buffer = std::make_shared<StaticBuffer>();
                buffer->m_Buffer = device.CreateBuffer({capacity, BufferUsage::Storage, StaticBufferNames[slot]});
                if (!buffer->m_Buffer) throw std::runtime_error("could not grow diffuse GI static storage");
                update->m_CopySource[slot] = m_Buffers[slot];
                update->m_Buffers[slot] = std::move(buffer);
                stats.m_StaticGpuMigrationBytes += current;
            }
            m_Pending = update;
            return update;
        }

        std::map<std::vector<std::uint64_t>, std::shared_ptr<StaticChunk>> m_Chunks;
        std::vector<Job> m_Jobs;
        std::vector<Lease> m_Leases;
        std::array<std::vector<Span>, 3> m_Free;
        std::array<std::uint64_t, 3> m_Tails{};
        StaticBuffers m_Buffers;
        std::shared_ptr<StaticBuffer> m_Top;
        std::vector<std::byte> m_TopBytes;
        Ant::SharedPtr<DiffuseGIStaticUpload> m_Pending;
        std::uint64_t m_Frame = 0;
    };
