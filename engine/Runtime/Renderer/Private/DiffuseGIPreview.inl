// Included in Ant::Render. A preview renderer and its resolver go away on
// every tab switch. Retain only immutable CPU trace data, never bindings,
// pose state, scene handles, probe history, or strong references to assets.
    struct StaticPayload
    {
        std::array<std::vector<std::byte>, 3> m_Data;
        std::uint32_t m_Nodes = 0, m_Triangles = 0;
    };

    class DiffuseGIPreviewCache final
    {
        using Mesh = Ant::SharedPtr<const Asset::StaticMeshAsset>;
        using Prototype = Ant::SharedPtr<const Asset::MeshGIPrototype>;
        using Payload = std::shared_ptr<const StaticPayload>;
        using Key = std::vector<std::uint64_t>;
        const std::size_t m_MaxBytes, m_MaxEntries;
        static constexpr std::size_t MaxKeyWords = 16384;
        struct Entry
        {
            Ant::WeakPtr<const Asset::StaticMeshAsset> m_Source;
            Key m_Key;
            Payload m_Static;
            Prototype m_Moving;
            std::size_t m_Bytes;
        };
        std::list<Entry> m_Recent;
        std::size_t m_Bytes = 0;

        template<class T>
        static std::size_t Bytes(const std::vector<T>& values) { return values.capacity() * sizeof(T); }

        Entry* Find(const Mesh& mesh, const Key& key)
        {
            if (key.empty()) return nullptr;
            for (auto it = m_Recent.begin(); it != m_Recent.end();)
            {
                const auto source = it->m_Source.Lock();
                if (!source)
                {
                    m_Bytes -= it->m_Bytes;
                    it = m_Recent.erase(it);
                    continue;
                }
                if (source == mesh && it->m_Key == key)
                {
                    m_Recent.splice(m_Recent.begin(), m_Recent, it);
                    return &m_Recent.front();
                }
                ++it;
            }
            return nullptr;
        }

        void Remember(const Mesh& mesh, Key key, Payload payload, Prototype prototype, std::size_t size)
        {
            size += sizeof(Entry) + Bytes(key);
            if (key.empty() || size > m_MaxBytes) return;
            while (m_Recent.size() >= m_MaxEntries || m_Bytes + size > m_MaxBytes)
            {
                m_Bytes -= m_Recent.back().m_Bytes;
                m_Recent.pop_back();
            }
            m_Recent.push_front({Ant::WeakPtr<const Asset::StaticMeshAsset>(mesh), std::move(key),
                std::move(payload), std::move(prototype), size});
            m_Bytes += size;
        }

    public:
        explicit DiffuseGIPreviewCache(bool level)
            : m_MaxBytes((level ? 32u : 16u)*1024*1024), m_MaxEntries(level ? 192u : 24u) {}

        [[nodiscard]] std::size_t Size() const noexcept { return m_Bytes; }

        // Keep this description in sync with AppendTriangles and WriteTraceSurface.
        // Compare every input, including patch colors (a matching average or
        // a manager-local revision alone cannot identify a material across worlds).
        static Key StaticInputs(const RenderPrimitive& primitive, Vector3 origin)
        {
            if (primitive.m_SkinPalette || primitive.m_SectionMaterials.size() > 128) return {};
            Key key{0, primitive.m_StaticMeshRevision, primitive.m_MaterialRevision, CanTraceRelief(primitive)};
            for (double axis : {origin.X(), origin.Y(), origin.Z()})
                key.push_back(std::bit_cast<std::uint64_t>(axis));
            for (const auto* matrix : {&primitive.m_LocalToWorld, &primitive.m_NormalToWorld})
                for (int row = 0; row < 4; ++row)
                    for (int col = 0; col < 4; ++col)
                        key.push_back(std::bit_cast<std::uint64_t>(matrix->At(row, col)));

            const auto color = [&](const LinearColor& value) {
                const auto pair = [](float a, float b) {
                    return (std::uint64_t(std::bit_cast<std::uint32_t>(a)) << 32) | std::bit_cast<std::uint32_t>(b);
                };
                key.push_back(pair(value.R(), value.G()));
                key.push_back(pair(value.B(), value.A()));
            };
            const auto surface = [&](const MaterialRenderResource* material) {
                key.push_back(material != nullptr);
                if (!material) { color(primitive.m_MaterialBaseColor); return true; }
                const auto& binding = material->GetBinding();
                if (binding.m_bThinGlass || binding.m_AlphaCutoff >= 0 ||
                    !material->GetTraceAlpha().GetTexels().empty()) return false;
                const auto samples = material->GetTracePatchSamples();
                if (key.size() + 8 + 2 * samples.size() > MaxKeyWords) return false;
                key.push_back(material->GetRevision());
                key.push_back(binding.m_bDoubleSided);
                for (float v : binding.m_Emissive) key.push_back(std::bit_cast<std::uint32_t>(v));
                color(material->GetDiffuseTraceColor());
                key.push_back(samples.size());
                for (const auto& sample : samples) color(sample);
                return true;
            };
            if (primitive.m_StaticMesh->GetSections().empty())
            {
                if (!surface(primitive.m_MaterialResource.Get())) return {};
            }
            else
            {
                for (const auto& material : primitive.m_SectionMaterials)
                    if (!surface(material.Get())) return {};
            }
            return key;
        }

        Payload LookupStatic(const Mesh& mesh, const Key& key)
        {
            const auto* entry = Find(mesh, key);
            return entry ? entry->m_Static : Payload{};
        }
        void SaveStatic(const Mesh& mesh, Key key, const Payload& payload)
        {
            if (key.empty() || !payload) return;
            std::size_t size = sizeof(StaticPayload);
            for (const auto& data : payload->m_Data) size += Bytes(data);
            Remember(mesh, std::move(key), payload, {}, size);
        }

        // ResolveMeshGIPrototype depends only on the immutable mesh, section
        // inclusion policies and cell size. BuildMovingLayout always refits the
        // current skin and rebuilds the current material and opacity tables.
        static Key MovingInputs(float cell, std::span<const Asset::MeshGISectionPolicy> policies)
        {
            if (policies.size() + 2 > MaxKeyWords) return {};
            Key key{1, std::bit_cast<std::uint32_t>(cell)};
            for (auto policy : policies) key.push_back(static_cast<std::uint64_t>(policy));
            return key;
        }
        Prototype LookupMoving(const Mesh& mesh, const Key& key)
        {
            const auto* entry = Find(mesh, key);
            return entry ? entry->m_Moving : Prototype{};
        }
        void SaveMoving(const Mesh& mesh, Key key, const Prototype& data)
        {
            if (key.empty() || !data) return;
            const auto size = sizeof(*data) + Bytes(data->m_Faces) + Bytes(data->m_SourceVertices)
                + Bytes(data->m_AuthoredNormals) + Bytes(data->m_MaskUVs) + Bytes(data->m_TopologyNodes);
            Remember(mesh, std::move(key), {}, data, size);
        }
    };

    void DiffuseGI::EnablePreviewCache(Ant::SharedPtr<DiffuseGIPreviewCache>& cache, bool level)
    {
        if (!cache) cache = Ant::MakeShared<DiffuseGIPreviewCache>(level);
        if (m_PreviewCache != cache) m_PreviewCache = cache;
    }
