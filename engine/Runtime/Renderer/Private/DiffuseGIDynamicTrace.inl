// Included with the trace-buffer packing helpers in DiffuseGI.cpp.

        constexpr std::uint32_t EscapeMask = Asset::MeshGITraceEscapeMask;
        constexpr std::size_t RefitVertexChunk = 1024;
        constexpr std::uint32_t RefitSubtreeNodes = 512;
        constexpr std::size_t BatchedRefitMinTriangles = 4096;

        bool RefitFlag(const char* name) noexcept
        {
#if defined(_WIN32)
            char value[2]{};
            return GetEnvironmentVariableA(name, value, 2) == 1 && value[0] == '1';
#else
            const auto* value = std::getenv(name);
            return value && value[0] == '1' && value[1] == '\0';
#endif
        }

        struct RefitNodeRange { std::uint32_t m_First, m_End; };

        const MaterialRenderResource* MovingMaterial(const RenderPrimitive& primitive, std::uint32_t section)
        {
            return primitive.m_StaticMesh->GetSections().empty() ? primitive.m_MaterialResource.Get()
                : primitive.m_SectionMaterials.at(section).Get();
        }

        using MovingPrototypeKey = std::tuple<std::uintptr_t, float, std::vector<Asset::MeshGISectionPolicy>>;

        struct CachedMovingPrototype
        {
            // Keeps the source address used in the key alive across layout generations.
            Ant::SharedPtr<const Asset::StaticMeshAsset> m_Source;
            Ant::SharedPtr<const Asset::MeshGIPrototype> m_Data;
        };

        // MovingTraceTriangles stores normals followed by indexed positions.
        // MovingTraceOpacity stores faces, then masks and texels. Entry-relative
        // indices keep either stream independently movable during GPU compaction.
        struct MovingVector { float m_XYZ[3]; };
        struct MovingFace
        {
            std::uint32_t m_Indices[3], m_DoubleSided;
            float m_Albedo[3];
            std::uint32_t m_AlphaMask;
            float m_Emissive[3];
            std::uint32_t m_Padding;
        };
        static_assert(sizeof(MovingVector) == 12);
        static_assert(sizeof(MovingFace) == 48 && sizeof(MovingFace) == sizeof(TraceAlphaMask));

        struct MovingEntry
        {
            Ant::SharedPtr<const Asset::MeshGIPrototype> m_Prototype;
            RenderPrimitiveId m_Id;
            std::uint64_t m_SourceSignature = 0;
            std::vector<Vector3> m_Positions;
            std::vector<std::array<double, 2>> m_ChunkRadiusAndMotionSquared;
            std::vector<RefitNodeRange> m_RefitSubtrees;
            std::vector<std::uint32_t> m_RefitAncestors;
            Matrix4x4 m_UsedTransform;
            // The trace buffers can stay at the last fully refitted origin while
            // the actor translates. Never accumulate per-frame float offsets.
            Vector3 m_PackedCenter = Vector3::Zero();
            Vector3 m_Translation = Vector3::Zero();
            double m_PosedRadius = 0;
            double m_PoseMotionSquared = 0;
            Ant::SharedPtr<const RHI::MeshSkinPalette> m_UsedPose;
            std::uint64_t m_Transform = 0, m_Pose = 0, m_PoseFrame = 0;
            std::vector<MovingVector> m_PoseVectors;
            std::vector<MovingFace> m_Faces;
            std::vector<TraceNode> m_Nodes;
            std::vector<TraceAlphaMask> m_OpacityMasks;
            std::vector<Ant::SharedPtr<const MaterialTraceAlpha>> m_OpacityTextures;
            std::uint64_t m_OpacityBytes = 0;
            std::uint32_t m_OpacityPaddingBytes = 0;
            bool m_bPendingUpload = false;

            [[nodiscard]] std::array<std::span<const std::byte>, 2> PoseBytes() const noexcept
            {
                return {std::as_bytes(std::span(m_Nodes)), std::as_bytes(std::span(m_PoseVectors))};
            }

            [[nodiscard]] std::uint64_t PackedSize(std::size_t slot) const noexcept
            {
                return slot == 2 ? m_OpacityBytes : PoseBytes()[slot].size();
            }

            void AppendUploadParts(std::size_t slot, std::vector<std::span<const std::byte>>& parts) const
            {
                if (slot != 2)
                {
                    parts.push_back(PoseBytes()[slot]);
                    return;
                }
                parts.push_back(std::as_bytes(std::span(m_Faces)));
                if (!m_OpacityMasks.empty()) parts.push_back(std::as_bytes(std::span(m_OpacityMasks)));
                for (const auto& texture : m_OpacityTextures)
                    parts.push_back(std::as_bytes(texture->GetTexels()));
                static constexpr std::array<std::byte, 3> zero{};
                if (m_OpacityPaddingBytes) parts.push_back(std::span(zero).first(m_OpacityPaddingBytes));
            }
        };

        struct MovingLayout
        {
            static constexpr auto NoPreviousEntry = std::numeric_limits<std::size_t>::max();
            std::vector<Ant::SharedPtr<MovingEntry>> m_Entries;
            std::vector<std::array<std::uint64_t, 3>> m_Offsets;
            std::vector<std::size_t> m_PreviousEntries;
            std::vector<std::uint32_t> m_SkinSlots;
            std::uint32_t m_SkinInterval = 0;
            std::array<std::uint64_t, 3> m_Bytes{};
            std::uint32_t m_TriangleCount = 0, m_NodeCount = 0;
            std::map<MovingPrototypeKey, CachedMovingPrototype> m_Prototypes;
        };

        void ScheduleSkinSlots(MovingLayout& layout, std::span<const RenderPrimitive* const> primitives,
            std::uint32_t interval)
        {
            if (layout.m_SkinInterval == interval) return;
            // A stable largest-first assignment keeps unrelated actor IDs from synchronizing
            // large refits. Repartition only on a topology or cadence change.
            std::vector<std::pair<std::uint64_t, std::size_t>> costs;
            for (std::size_t i = 0; i < layout.m_Entries.size(); ++i)
            {
                const auto& entry = *layout.m_Entries[i];
                if (primitives[i]->m_SkinPalette && !entry.m_Nodes.empty())
                    costs.emplace_back(entry.PackedSize(0) + entry.PackedSize(1), i);
            }
            std::ranges::sort(costs, std::greater<>{});
            std::vector<std::uint64_t> load(interval);
            layout.m_SkinSlots.assign(layout.m_Entries.size(), 0);
            for (const auto& [bytes, i] : costs)
            {
                const auto lightest = std::ranges::min_element(load);
                layout.m_SkinSlots[i] = static_cast<std::uint32_t>(lightest - load.begin());
                *lightest += bytes;
            }
            layout.m_SkinInterval = interval;
        }

        TraceBounds NodeBounds(const TraceNode& node)
        {
            return {{node.m_Min[0], node.m_Min[1], node.m_Min[2]}, {node.m_Max[0], node.m_Max[1], node.m_Max[2]}};
        }

        void RefitBranch(std::vector<TraceNode>& nodes, std::uint32_t index)
        {
            auto bounds = NodeBounds(nodes[index + 1]);
            bounds.Include(NodeBounds(nodes[nodes[index + 1].m_CountAndEscape & EscapeMask]));
            SetTraceBounds(nodes[index], bounds);
        }

        void RefitMovingSerial(MovingEntry& entry, const RenderPrimitive& primitive,
                              const Matrix4x4& transform)
        {
            entry.m_PosedRadius = 0;
            entry.m_PoseMotionSquared = 0;
            for (std::size_t i = 0; i < entry.m_Prototype->m_SourceVertices.size(); ++i)
            {
                const auto local = GetSkinnedPosition(primitive, entry.m_Prototype->m_SourceVertices[i]);
                entry.m_PosedRadius = std::max(entry.m_PosedRadius, local.LengthSquared());
                const auto position = transform.TransformPoint(local);
                entry.m_PoseMotionSquared = std::max(entry.m_PoseMotionSquared, (position - entry.m_Positions[i]).LengthSquared());
                entry.m_Positions[i] = position;
                WriteVector(entry.m_PoseVectors[entry.m_Faces.size() + i].m_XYZ, position);
            }
            entry.m_PosedRadius = std::sqrt(entry.m_PosedRadius);
            for (std::size_t i = 0; i < entry.m_Prototype->m_Faces.size(); ++i)
            {
                const auto [ia, ib, ic] = entry.m_Prototype->m_Faces[i].m_Vertices;
                const auto a = entry.m_Positions[ia];
                const auto ab = entry.m_Positions[ib] - a, ac = entry.m_Positions[ic] - a;
                auto normal = ab.Cross(ac).Normalized();
                const auto authored = primitive.m_NormalToWorld.TransformVector(entry.m_Prototype->m_AuthoredNormals[i]);
                if (normal.Dot(authored) < 0) normal = -normal;
                WriteVector(entry.m_PoseVectors[i].m_XYZ, normal);
            }
            for (auto current = entry.m_Nodes.size(); current > 0;)
            {
                const auto index = static_cast<std::uint32_t>(--current);
                auto& node = entry.m_Nodes[index];
                const auto count = node.m_CountAndEscape >> 28;
                if (!count)
                {
                    RefitBranch(entry.m_Nodes, index);
                    continue;
                }
                TraceBounds box;
                for (std::uint32_t i = 0; i < count; ++i)
                    for (const auto vertex : entry.m_Prototype->m_Faces[node.m_FirstTriangle + i].m_Vertices)
                        box.Include(entry.m_Positions[vertex]);
                SetTraceBounds(node, box);
            }
        }

        void PartitionMovingRefit(MovingEntry& entry, const std::vector<TraceNode>& nodes, std::uint32_t first)
        {
            const auto last = nodes[first].m_CountAndEscape & EscapeMask;
            if (last - first <= RefitSubtreeNodes)
            {
                entry.m_RefitSubtrees.push_back({first, last});
                return;
            }
            entry.m_RefitAncestors.push_back(first);
            PartitionMovingRefit(entry, nodes, first + 1);
            PartitionMovingRefit(entry, nodes, nodes[first + 1].m_CountAndEscape & EscapeMask);
        }

        template <bool Up>
        float ExpandTraceUlp(float value) noexcept
        {
            static_assert(std::numeric_limits<float>::is_iec559 && sizeof(float) == sizeof(std::uint32_t));
            constexpr std::uint32_t sign = 0x80000000u;
            const auto bits = std::bit_cast<std::uint32_t>(value);
            const auto magnitude = bits & ~sign;
            if (!magnitude) return std::bit_cast<float>(Up ? 1u : sign | 1u);
            if (magnitude >= 0x7f800000u)
                return std::nextafter(value, Up ? std::numeric_limits<float>::infinity() : -std::numeric_limits<float>::infinity());
            return std::bit_cast<float>(((bits & sign) == 0) == Up ? bits + 1u : bits - 1u);
        }

        void StoreRefitBounds(TraceNode& node, const TraceBounds& bounds) noexcept
        {
            WriteVector(node.m_Min, bounds.m_Min);
            WriteVector(node.m_Max, bounds.m_Max);
            for (std::size_t axis = 0; axis < 3; ++axis)
            {
                // Keep the original float padding and one outward representable step exactly.
                node.m_Min[axis] = ExpandTraceUlp<false>(node.m_Min[axis] - 1e-5f);
                node.m_Max[axis] = ExpandTraceUlp<true>(node.m_Max[axis] + 1e-5f);
            }
        }

        void RefitMovingBatches(MovingEntry& entry, const RenderPrimitive& primitive,
            const Matrix4x4& transform, DiffuseGIRefitWorkers& workers)
        {
            auto skinChunk = [&](std::size_t chunk) noexcept {
                const auto first = chunk * RefitVertexChunk;
                const auto end = std::min(first + RefitVertexChunk, entry.m_Prototype->m_SourceVertices.size());
                double radius = 0, motion = 0;
                for (auto i = first; i < end; ++i)
                {
                    const auto local = GetSkinnedPosition(primitive, entry.m_Prototype->m_SourceVertices[i]);
                    radius = std::max(radius, local.LengthSquared());
                    const auto position = transform.TransformPoint(local);
                    motion = std::max(motion, (position - entry.m_Positions[i]).LengthSquared());
                    entry.m_Positions[i] = position;
                    WriteVector(entry.m_PoseVectors[entry.m_Faces.size() + i].m_XYZ, position);
                }
                entry.m_ChunkRadiusAndMotionSquared[chunk] = {radius, motion};
            };
            workers.Run(entry.m_ChunkRadiusAndMotionSquared.size(), skinChunk);
            double radius = 0, motion = 0;
            for (const auto& chunk : entry.m_ChunkRadiusAndMotionSquared)
            {
                radius = std::max(radius, chunk[0]);
                motion = std::max(motion, chunk[1]);
            }
            entry.m_PosedRadius = std::sqrt(radius);
            entry.m_PoseMotionSquared = motion;

            const auto refitBranch = [&](std::uint32_t index) noexcept {
                const auto& left = entry.m_Nodes[index + 1];
                auto bounds = NodeBounds(left);
                bounds.Include(NodeBounds(entry.m_Nodes[left.m_CountAndEscape & EscapeMask]));
                StoreRefitBounds(entry.m_Nodes[index], bounds);
            };
            auto refitSubtree = [&](std::size_t chunk) noexcept {
                const auto [first, end] = entry.m_RefitSubtrees[chunk];
                for (auto current = end; current > first;)
                {
                    const auto index = static_cast<std::uint32_t>(--current);
                    auto& node = entry.m_Nodes[index];
                    const auto count = node.m_CountAndEscape >> 28;
                    if (!count)
                    {
                        refitBranch(index);
                        continue;
                    }
                    TraceBounds box;
                    for (std::uint32_t offset = 0; offset < count; ++offset)
                    {
                        const auto triangle = node.m_FirstTriangle + offset;
                        const auto face = triangle;
                        const auto [ia, ib, ic] = entry.m_Prototype->m_Faces[face].m_Vertices;
                        const auto a = entry.m_Positions[ia], b = entry.m_Positions[ib], c = entry.m_Positions[ic];
                        const auto ab = b - a, ac = c - a;
                        auto normal = ab.Cross(ac).Normalized();
                        const auto authored = primitive.m_NormalToWorld.TransformVector(entry.m_Prototype->m_AuthoredNormals[face]);
                        if (normal.Dot(authored) < 0) normal = -normal;
                        WriteVector(entry.m_PoseVectors[triangle].m_XYZ, normal);
                        box.Include(a);
                        box.Include(b);
                        box.Include(c);
                    }
                    StoreRefitBounds(node, box);
                }
            };
            workers.Run(entry.m_RefitSubtrees.size(), refitSubtree);
            for (auto ancestor = entry.m_RefitAncestors.rbegin(); ancestor != entry.m_RefitAncestors.rend(); ++ancestor)
                refitBranch(*ancestor);
        }

        TraceBounds MovingBounds(const MovingEntry& entry)
        {
            const auto bounds = NodeBounds(entry.m_Nodes.front());
            return {bounds.m_Min + entry.m_Translation, bounds.m_Max + entry.m_Translation};
        }

        bool TranslateMovingEntry(MovingEntry& entry, const RenderPrimitive& primitive,
                                  Vector3 origin, std::uint64_t frame)
        {
            static const bool forceFullRefit = RefitFlag("ANT_GI_FORCE_RIGID_REFIT");
            if (forceFullRefit || primitive.m_SkinPalette || entry.m_UsedPose ||
                entry.m_Faces.size() < BatchedRefitMinTriangles)
                return false;
            // Exact comparison is intentional. A changed rotation, reflection,
            // scale or shear also changes the baked normals and/or inner bounds.
            const auto& transform = primitive.m_LocalToWorld;
            for (const auto axis : {Vector3(1, 0, 0), Vector3(0, 1, 0), Vector3(0, 0, 1)})
                if ((transform.TransformVector(axis) - entry.m_UsedTransform.TransformVector(axis)).LengthSquared() != 0)
                    return false;

            const auto location = transform.TransformPoint(Vector3::Zero());
            const auto delta = location - origin - entry.m_PackedCenter;
            // Re-anchor on large teleports instead of giving up submillimetre precision.
            if (!(delta.LengthSquared() <= 1024.0 * 1024.0)) return false;
            entry.m_Translation = {static_cast<float>(delta.X()), static_cast<float>(delta.Y()), static_cast<float>(delta.Z())};
            entry.m_PoseMotionSquared = (location - entry.m_UsedTransform.TransformPoint(Vector3::Zero())).LengthSquared();
            entry.m_UsedTransform = transform;
            entry.m_Transform = primitive.m_TransformRevision;
            entry.m_Pose = primitive.m_SkinPoseRevision;
            entry.m_PoseFrame = frame;
            return true;
        }

        bool RefitMovingEntry(MovingEntry& entry, const RenderPrimitive& primitive,
            Vector3 origin, std::uint64_t frame, Ant::SharedPtr<DiffuseGIRefitWorkers>& workers, DiffuseGIStats& stats)
        {
            const auto begin = std::chrono::steady_clock::now();
            const auto transform = primitive.m_LocalToWorld * Matrix4x4::Translation(-origin);
            // The motion bound compares against the last displayed pose, not
            // the potentially older position of the reusable trace geometry.
            if (entry.m_Translation.LengthSquared() != 0)
                for (auto& position : entry.m_Positions) position = position + entry.m_Translation;
            entry.m_Translation = Vector3::Zero();
            entry.m_PackedCenter = transform.TransformPoint(Vector3::Zero());
            const bool batched = !entry.m_RefitSubtrees.empty();
            if (batched)
            {
                if (!workers) workers = Ant::MakeShared<DiffuseGIRefitWorkers>();
                static const bool verify = RefitFlag("ANT_GI_VALIDATE_REFIT");
                if (verify)
                {
                    auto previousPositions = entry.m_Positions;
                    RefitMovingSerial(entry, primitive, transform);
                    const auto vectors = std::span(entry.m_PoseVectors);
                    const auto nodes = std::span(entry.m_Nodes);
                    const std::vector expectedVectors(vectors.begin(), vectors.end());
                    const std::vector expectedNodes(nodes.begin(), nodes.end());
                    const auto radius = entry.m_PosedRadius;
                    const auto motion = entry.m_PoseMotionSquared;
                    entry.m_Positions.swap(previousPositions);
                    RefitMovingBatches(entry, primitive, transform, *workers);
                    if (std::memcmp(expectedVectors.data(), vectors.data(), vectors.size_bytes()) ||
                        std::memcmp(expectedNodes.data(), nodes.data(), nodes.size_bytes()) || radius != entry.m_PosedRadius ||
                        motion != entry.m_PoseMotionSquared)
                        throw std::runtime_error("batched diffuse GI refit differed from the serial trace buffers");
                }
                else RefitMovingBatches(entry, primitive, transform, *workers);
            }
            else RefitMovingSerial(entry, primitive, transform);
            entry.m_UsedPose = primitive.m_SkinPalette;
            entry.m_UsedTransform = primitive.m_LocalToWorld;
            entry.m_Transform = primitive.m_TransformRevision;
            entry.m_Pose = primitive.m_SkinPoseRevision;
            entry.m_PoseFrame = frame;
            stats.m_MovingPoseMilliseconds += std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - begin).count();
            return batched;
        }

        // This is the full CPU identity of a packed moving surface. Matching
        // just the mesh would allow a tint, override or alpha mask from another
        // actor to leak into the trace. Never carry live RHI bindings into a job.
        struct MovingSurface
        {
            Asset::MeshGISectionPolicy m_Policy = Asset::MeshGISectionPolicy::Excluded;
            std::array<float, 4> m_Color{};
            std::array<float, 3> m_Emissive{};
            bool m_bDoubleSided = false;
            float m_Cutoff = -1;
            Ant::SharedPtr<const MaterialTraceAlpha> m_Alpha;
            bool operator==(const MovingSurface&) const = default;
        };

        MovingSurface MovingSurfaceData(const MaterialBinding& binding, const LinearColor& color,
                                         Ant::SharedPtr<const MaterialTraceAlpha> alpha)
        {
            if (binding.m_bThinGlass || (binding.m_AlphaCutoff >= 0 && color.A() < binding.m_AlphaCutoff))
                return {};
            if (alpha && alpha->GetTexels().empty()) alpha.Reset();
            using Policy = Asset::MeshGISectionPolicy;
            return {binding.m_AlphaCutoff >= 0 || alpha ? Policy::Exact : Policy::Opaque,
                {color.R(), color.G(), color.B(), color.A()},
                {binding.m_Emissive[0], binding.m_Emissive[1], binding.m_Emissive[2]},
                binding.m_bDoubleSided, binding.m_AlphaCutoff, std::move(alpha)};
        }

        std::vector<Asset::MeshGISectionPolicy> MovingPolicies(std::span<const MovingSurface> surfaces)
        {
            std::vector<Asset::MeshGISectionPolicy> policies;
            policies.reserve(surfaces.size());
            for (const auto& surface : surfaces) policies.push_back(surface.m_Policy);
            return policies;
        }

        void PackMovingEntry(MovingEntry& entry, std::span<const MovingSurface> surfaces, DiffuseGIStats& stats)
        {
            const auto packBegin = std::chrono::steady_clock::now();
            const auto& faces = entry.m_Prototype->m_Faces;
            const auto& topology = entry.m_Prototype->m_TopologyNodes;
            entry.m_Nodes.reserve(topology.size());
            for (const auto& sourceNode : topology)
            {
                auto& node = entry.m_Nodes.emplace_back();
                node.m_FirstTriangle = sourceNode.m_FirstTriangle;
                node.m_CountAndEscape = sourceNode.m_CountAndEscape;
            }
            struct SectionSurface
            {
                TraceTriangle m_Triangle{};
                TraceAlphaMask m_Mask{};
                Ant::SharedPtr<const MaterialTraceAlpha> m_Alpha;
                std::size_t m_MaskCount = 0;
            };
            std::vector<SectionSurface> sections(surfaces.size());
            for (std::size_t section = 0; section < surfaces.size(); ++section)
            {
                const auto& surface = surfaces[section];
                if (surface.m_Policy == Asset::MeshGISectionPolicy::Excluded) continue;
                auto& packed = sections[section];
                auto& triangle = packed.m_Triangle;
                triangle.m_DoubleSided = surface.m_bDoubleSided ? 1u : 0u;
                triangle.m_AlbedoR = std::clamp(surface.m_Color[0], 0.0f, 1.0f);
                triangle.m_AlbedoG = std::clamp(surface.m_Color[1], 0.0f, 1.0f);
                triangle.m_AlbedoB = std::clamp(surface.m_Color[2], 0.0f, 1.0f);
                std::ranges::copy(surface.m_Emissive, triangle.m_Emissive);
                if (surface.m_Alpha)
                {
                    packed.m_Alpha = surface.m_Alpha;
                    packed.m_Mask.m_BaseAlpha = surface.m_Color[3];
                    packed.m_Mask.m_Cutoff = surface.m_Cutoff;
                    packed.m_Mask.m_Width = surface.m_Alpha->m_Width;
                    packed.m_Mask.m_Height = surface.m_Alpha->m_Height;
                }
            }
            std::size_t maskCount = 0;
            for (const auto& face : faces)
            {
                auto& section = sections[face.m_Section];
                if (section.m_Alpha)
                {
                    ++section.m_MaskCount;
                    ++maskCount;
                }
            }
            constexpr auto MaxRawBytes = std::numeric_limits<std::uint32_t>::max() - 3ull;
            std::uint64_t opacityBytes = faces.size() * sizeof(MovingFace) + maskCount * sizeof(TraceAlphaMask);
            if (opacityBytes > MaxRawBytes)
                throw std::runtime_error("diffuse GI alpha masks exceed the trace buffer address range");
            entry.m_OpacityMasks.reserve(maskCount);
            std::unordered_map<const MaterialTraceAlpha*, std::uint32_t> textureOffsets;
            for (auto& section : sections)
            {
                if (!section.m_MaskCount) continue;
                const auto& texture = section.m_Alpha;
                const auto [offset, added] = textureOffsets.try_emplace(texture.Get(), static_cast<std::uint32_t>(opacityBytes));
                section.m_Mask.m_Offset = offset->second;
                if (added)
                {
                    opacityBytes += texture->GetTexels().size();
                    if (opacityBytes > MaxRawBytes)
                        throw std::runtime_error("diffuse GI alpha textures exceed the trace buffer address range");
                    entry.m_OpacityTextures.push_back(texture);
                    stats.m_MovingBorrowedOpacityBytes += texture->GetTexels().size();
                }
            }
            entry.m_OpacityBytes = (opacityBytes + 3) & ~std::uint64_t{3};
            entry.m_OpacityPaddingBytes = static_cast<std::uint32_t>(entry.m_OpacityBytes - opacityBytes);
            entry.m_Faces.reserve(faces.size());
            const auto vectors = faces.size() + entry.m_Prototype->m_SourceVertices.size();
            if (vectors > MaxRawBytes / sizeof(MovingVector))
                throw std::runtime_error("diffuse GI moving vectors exceed the trace buffer address range");
            entry.m_PoseVectors.resize(vectors);
            for (const auto& face : faces)
            {
                const auto& surface = sections[face.m_Section];
                auto& triangle = entry.m_Faces.emplace_back();
                for (std::size_t i = 0; i < 3; ++i)
                    triangle.m_Indices[i] = static_cast<std::uint32_t>(faces.size()) + face.m_Vertices[i];
                const auto& source = surface.m_Triangle;
                triangle.m_DoubleSided = source.m_DoubleSided;
                triangle.m_Albedo[0] = source.m_AlbedoR;
                triangle.m_Albedo[1] = source.m_AlbedoG;
                triangle.m_Albedo[2] = source.m_AlbedoB;
                triangle.m_AlphaMask = NoAlphaMask;
                std::ranges::copy(source.m_Emissive, triangle.m_Emissive);
                if (!surface.m_Alpha) continue;
                const auto& uv = entry.m_Prototype->m_MaskUVs[face.m_MaskUV];
                triangle.m_AlphaMask = static_cast<std::uint32_t>(faces.size() + entry.m_OpacityMasks.size());
                auto& mask = entry.m_OpacityMasks.emplace_back(surface.m_Mask);
                std::ranges::copy(uv.m_UvAndEdgeU, mask.m_UvAndEdgeU);
                std::ranges::copy(uv.m_EdgeV, mask.m_EdgeV);
            }
            entry.m_Positions.resize(entry.m_Prototype->m_SourceVertices.size());
            static const bool forceSerial = RefitFlag("ANT_GI_SERIAL_REFIT");
            if (!forceSerial && faces.size() >= BatchedRefitMinTriangles)
            {
                entry.m_ChunkRadiusAndMotionSquared.resize((entry.m_Positions.size() + RefitVertexChunk - 1) / RefitVertexChunk);
                PartitionMovingRefit(entry, entry.m_Nodes, 0);
            }
            stats.m_MovingEntryPackMilliseconds += std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - packBegin).count();
        }

        struct PreparedMovingEntry
        {
            Ant::SharedPtr<MovingEntry> m_Entry;
            std::uint64_t m_BorrowedOpacity = 0;
            bool m_bUsedPrepared = false;
        };

        struct MovingWarmup
        {
            struct Task
            {
                Ant::SharedPtr<const Asset::StaticMeshAsset> m_Source;
                float m_Cell = 0;
                std::vector<MovingSurface> m_Surfaces;
                std::future<PreparedMovingEntry> m_Result;
            };
            struct Batch
            {
                std::uint64_t m_LastUsed = 0;
                std::vector<Task> m_Tasks;
            };
            std::map<std::uint64_t, Batch> m_Batches;
            std::uint64_t m_Frame = 0;

            static bool Pending(const Task& task)
            {
                return task.m_Result.valid() &&
                    task.m_Result.wait_for(std::chrono::seconds(0)) != std::future_status::ready;
            }

            PreparedMovingEntry Take(const Asset::StaticMeshAsset& mesh, float cell,
                const std::vector<MovingSurface>& surfaces)
            {
                for (auto& [id, batch] : m_Batches)
                {
                    if (batch.m_LastUsed != m_Frame) continue;
                    for (auto& task : batch.m_Tasks)
                        if (task.m_Source.Get() == &mesh && task.m_Cell == cell && task.m_Result.valid() &&
                            task.m_Surfaces == surfaces && !Pending(task)) return task.m_Result.get();
                }
                return {};
            }
        };

        struct MovingDirectoryNode
        {
            float m_Min[3]{};
            std::uint32_t m_Root = 0;
            float m_Max[3]{};
            std::uint32_t m_Escape = 0;
            std::uint32_t m_TriangleStart = 0, m_OpacityStart = 0, m_NodeCount = 0, m_Padding = 0;
            float m_Translation[3]{};
            std::uint32_t m_Reserved = 0;
        };
        static_assert(sizeof(MovingDirectoryNode) == 64 && offsetof(MovingDirectoryNode, m_Translation) == 48);

        void AppendMovingDirectory(const MovingLayout& layout, std::span<std::size_t> active,
            std::vector<MovingDirectoryNode>& directory)
        {
            const auto index = directory.size();
            directory.emplace_back();
            TraceBounds bounds, centers;
            for (const auto id : active)
            {
                const auto box = MovingBounds(*layout.m_Entries[id]);
                bounds.Include(box);
                centers.Include((box.m_Min + box.m_Max) * 0.5);
            }
            if (active.size() == 1)
            {
                const auto id = active.front();
                const auto& offsets = layout.m_Offsets[id];
                directory[index].m_Root = 1 + static_cast<std::uint32_t>(offsets[0] / sizeof(TraceNode));
                directory[index].m_TriangleStart = static_cast<std::uint32_t>(offsets[1] / sizeof(MovingVector));
                directory[index].m_OpacityStart = static_cast<std::uint32_t>(offsets[2]);
                directory[index].m_NodeCount = static_cast<std::uint32_t>(layout.m_Entries[id]->m_Nodes.size());
                WriteVector(directory[index].m_Translation, layout.m_Entries[id]->m_Translation);
            }
            else
            {
                const auto box = centers.m_Max - centers.m_Min;
                const std::size_t axis = box.X() >= box.Y() ? (box.X() >= box.Z() ? 0u : 2u) : (box.Y() >= box.Z() ? 1u : 2u);
                const auto center = [&](std::size_t id) {
                    const auto bounds = MovingBounds(*layout.m_Entries[id]);
                    const auto twiceCenter = bounds.m_Min + bounds.m_Max;
                    return std::array{twiceCenter.X(), twiceCenter.Y(), twiceCenter.Z()}[axis];
                };
                const auto half = active.size() / 2;
                std::nth_element(active.begin(), active.begin() + half, active.end(), [&](auto a, auto b) {
                    return std::tuple(center(a), a) < std::tuple(center(b), b);
                });
                AppendMovingDirectory(layout, active.first(half), directory);
                AppendMovingDirectory(layout, active.subspan(half), directory);
            }
            WriteVector(directory[index].m_Min, bounds.m_Min);
            WriteVector(directory[index].m_Max, bounds.m_Max);
            // Round the translated outer bounds outward. The shader visits a
            // packed child hierarchy in its own, untranslated coordinate frame.
            for (int axis = 0; axis < 3; ++axis)
            {
                auto& node = directory[index];
                node.m_Min[axis] = std::nextafter(node.m_Min[axis], -std::numeric_limits<float>::infinity());
                node.m_Max[axis] = std::nextafter(node.m_Max[axis], std::numeric_limits<float>::infinity());
            }
            directory[index].m_Escape = static_cast<std::uint32_t>(directory.size());
        }

        std::vector<MovingDirectoryNode> BuildMovingDirectory(const MovingLayout& layout)
        {
            std::vector<std::size_t> active;
            for (std::size_t i = 0; i < layout.m_Entries.size(); ++i)
                if (!layout.m_Entries[i]->m_Nodes.empty()) active.push_back(i);
            std::vector<MovingDirectoryNode> directory;
            if (!active.empty())
            {
                directory.reserve(active.size() * 2 - 1);
                AppendMovingDirectory(layout, active, directory);
            }
            return directory;
        }

        MovingLayout BuildMovingLayout(std::span<const RenderPrimitive* const> primitives, Vector3 origin,
            float cellSize, std::uint64_t frame, Ant::SharedPtr<DiffuseGIRefitWorkers>& workers,
            std::span<const std::pair<std::size_t, std::uint64_t>> sources, const MovingLayout* previous,
            MovingWarmup* warmup, DiffuseGIStats& stats, DiffuseGIPreviewCache* preview)
        {
            MovingLayout result;
            static const bool forceRebuild = RefitFlag("ANT_GI_REBUILD_MOVING_LAYOUT");
            if (forceRebuild) previous = nullptr;
            const auto identity = [](RenderPrimitiveId id) { return std::tuple{id.m_Epoch, id.m_Index, id.m_Generation}; };
            std::map<decltype(identity(RenderPrimitiveId{})), std::size_t> oldEntries;
            if (previous)
                for (std::size_t i = 0; i < previous->m_Entries.size(); ++i)
                    oldEntries.emplace(identity(previous->m_Entries[i]->m_Id), i);
            result.m_Entries.resize(primitives.size());
            result.m_Offsets.resize(primitives.size());
            result.m_PreviousEntries.resize(primitives.size(), MovingLayout::NoPreviousEntry);
            for (std::size_t i = 0; i < primitives.size(); ++i)
            {
                const auto& primitive = *primitives[i];
                const auto& source = *primitive.m_StaticMesh;
                const float cell = primitive.m_SkinPalette ? cellSize : 0;
                std::vector<MovingSurface> surfaces;
                const auto sectionCount = std::max<std::size_t>(1, source.GetSections().size());
                surfaces.reserve(sectionCount);
                for (std::size_t section = 0; section < sectionCount; ++section)
                {
                    const auto* material = MovingMaterial(primitive, static_cast<std::uint32_t>(section));
                    surfaces.push_back(material
                        ? MovingSurfaceData(material->GetBinding(), material->GetDiffuseTraceColor(), material->ShareTraceAlpha())
                        : MovingSurfaceData({}, primitive.m_MaterialBaseColor, {}));
                }
                const auto key = MovingPrototypeKey{reinterpret_cast<std::uintptr_t>(&source), cell, MovingPolicies(surfaces)};
                const auto [found, added] = result.m_Prototypes.try_emplace(key);
                if (added && previous)
                    if (const auto old = previous->m_Prototypes.find(key); old != previous->m_Prototypes.end()) found->second = old->second;
                PreparedMovingEntry warmed;
                if (!found->second.m_Data && warmup && !forceRebuild)
                {
                    warmed = warmup->Take(source, cell, surfaces);
                    if (warmed.m_Entry)
                    {
                        found->second = {primitive.m_StaticMesh, warmed.m_Entry->m_Prototype};
                        stats.m_MovingBorrowedOpacityBytes += warmed.m_BorrowedOpacity;
                        ++stats.m_DynamicWarmedEntries;
                        if (warmed.m_bUsedPrepared) ++stats.m_DynamicPreparedPrototypes;
                        else ++stats.m_DynamicPrototypeBuilds;
                    }
                }
                std::vector<std::uint64_t> inputs;
                if (preview && !forceRebuild && !found->second.m_Data)
                {
                    inputs = DiffuseGIPreviewCache::MovingInputs(cell, std::get<2>(key));
                    if (auto data = preview->LookupMoving(primitive.m_StaticMesh, inputs))
                    {
                        found->second = {primitive.m_StaticMesh, std::move(data)};
                        ++stats.m_PreviewMovingHits;
                    }
                }
                if (!found->second.m_Data)
                {
                    const auto begin = std::chrono::steady_clock::now();
                    bool usedPrepared = false;
                    found->second = {primitive.m_StaticMesh, Asset::ResolveMeshGIPrototype(source, std::get<2>(key), cell, usedPrepared)};
                    stats.m_MovingPrototypeMilliseconds += std::chrono::duration<double, std::milli>(
                        std::chrono::steady_clock::now() - begin).count();
                    if (!inputs.empty()) preview->SaveMoving(primitive.m_StaticMesh, std::move(inputs), found->second.m_Data);
                    if (usedPrepared) ++stats.m_DynamicPreparedPrototypes;
                    else ++stats.m_DynamicPrototypeBuilds;
                }
                auto& entry = result.m_Entries[i];
                const auto old = oldEntries.find(identity(primitive.m_Id));
                if (old != oldEntries.end())
                {
                    const auto& oldEntry = previous->m_Entries[old->second];
                    if (oldEntry->m_SourceSignature == sources[i].second && oldEntry->m_Prototype == found->second.m_Data)
                    {
                        result.m_PreviousEntries[i] = old->second;
                        entry = oldEntry;
                        ++stats.m_DynamicRetainedEntries;
                        stats.m_DynamicRetainedTriangles += entry->m_Prototype->m_Faces.size();
                    }
                }
                if (!entry)
                {
                    const bool packed = warmed.m_Entry != nullptr;
                    entry = packed ? std::move(warmed.m_Entry) : Ant::MakeShared<MovingEntry>();
                    entry->m_Prototype = found->second.m_Data;
                    entry->m_Id = primitive.m_Id;
                    entry->m_SourceSignature = sources[i].second;
                    ++stats.m_DynamicEntryBuilds;
                    if (!entry->m_Prototype->m_Faces.empty())
                    {
                        if (!packed) PackMovingEntry(*entry, surfaces, stats);
                        RefitMovingEntry(*entry, primitive, origin, frame, workers, stats);
                        ++stats.m_DynamicInitialRefits;
                    }
                }
                result.m_Offsets[i] = result.m_Bytes;
                for (std::size_t slot = 0; slot < result.m_Bytes.size(); ++slot)
                {
                    result.m_Bytes[slot] += entry->PackedSize(slot);
                    if (result.m_Bytes[slot] > std::numeric_limits<std::uint32_t>::max())
                        throw std::runtime_error("diffuse GI moving geometry exceeds the trace buffer address range");
                }
                result.m_TriangleCount += static_cast<std::uint32_t>(entry->m_Faces.size());
                result.m_NodeCount += static_cast<std::uint32_t>(entry->m_Nodes.size());
            }
            return result;
        }

        double ObjectStretch(const Matrix4x4& matrix, double scale)
        {
            return scale * std::sqrt(matrix.TransformVector(Vector3(1, 0, 0)).LengthSquared() +
                matrix.TransformVector(Vector3(0, 1, 0)).LengthSquared() + matrix.TransformVector(Vector3(0, 0, 1)).LengthSquared());
        }

        double PosedError(const MovingEntry& entry, const RenderPrimitive& primitive)
        {
            if (!entry.m_UsedPose || !primitive.m_SkinPalette) return 0;
            if (entry.m_Prototype->m_BindError == 0.0 && entry.m_Pose == primitive.m_SkinPoseRevision &&
                entry.m_Transform == primitive.m_TransformRevision) return 0;
            const auto& sampled = entry.m_UsedPose->m_Matrices;
            const auto& latest = primitive.m_SkinPalette->m_Matrices;
            double stretch = 0, poseDelta = 0;
            for (std::size_t joint = 0; joint < std::size(sampled); ++joint)
            {
                double base = 0, change = 0, offset = 0;
                for (std::size_t col = 0; col < 3; ++col)
                {
                    for (std::size_t row = 0; row < 3; ++row)
                    {
                        const auto value = static_cast<double>(sampled[joint][row * 4 + col]);
                        const auto delta = static_cast<double>(latest[joint][row * 4 + col]) - value;
                        base += value * value;
                        change += delta * delta;
                    }
                    const auto delta = static_cast<double>(latest[joint][12 + col]) - sampled[joint][12 + col];
                    offset += delta * delta;
                }
                stretch = std::max(stretch, std::sqrt(base));
                poseDelta = std::max(poseDelta, std::sqrt(change) * entry.m_Prototype->m_BindRadius + std::sqrt(offset));
            }
            double objectDelta = 0;
            if (entry.m_Transform != primitive.m_TransformRevision)
            {
                const auto& recent = primitive.m_LocalToWorld;
                const auto& sampledTransform = entry.m_UsedTransform;
                double change = 0;
                for (const auto& axis : {Vector3(1, 0, 0), Vector3(0, 1, 0), Vector3(0, 0, 1)})
                    change += (recent.TransformVector(axis) - sampledTransform.TransformVector(axis)).LengthSquared();
                objectDelta = std::sqrt(change) * entry.m_PosedRadius +
                    (recent.TransformPoint(Vector3::Zero()) - sampledTransform.TransformPoint(Vector3::Zero())).Length();
            }
            return ObjectStretch(primitive.m_LocalToWorld, stretch * entry.m_Prototype->m_BindError + poseDelta) + objectDelta;
        }
