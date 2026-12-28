#include "ImportInternals.h"

#include "AntMeshLoader.h"
#include "AssetSerializer.h"
#include "Serialization/Json.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <functional>
#include <limits>
#include <set>

namespace Ant::ContentImport::Detail
{
    namespace
    {
        using namespace Ant::Math;
        using Ant::Json::Value;
        using Ant::Json::ValueType;
        constexpr std::size_t MaxElements = 1'000'000;
        constexpr std::size_t NoIndex = std::numeric_limits<std::size_t>::max();

        const Value* Find(const Value& object, std::string_view name)
        {
            if (object.GetType() != ValueType::Object)
            {
                Fail("Expected glTF object while reading " + std::string(name) + ".");
            }
            const auto& fields = object.GetObject();
            const auto found = fields.find(name);
            return found == fields.end() ? nullptr : &found->second;
        }

        const Value& Need(const Value& object, std::string_view name)
        {
            if (const auto* field = Find(object, name))
            {
                return *field;
            }
            Fail("Missing glTF field " + std::string(name) + ".");
        }

        const Value::Array& Array(const Value& object, std::string_view name)
        {
            static const Value::Array Empty;
            const auto* field = Find(object, name);
            if (field == nullptr)
            {
                return Empty;
            }
            if (field->GetType() != ValueType::Array || field->GetArray().size() > MaxElements)
            {
                Fail("Invalid glTF array " + std::string(name) + ".");
            }
            return field->GetArray();
        }

        std::string String(const Value& value)
        {
            if (value.GetType() != ValueType::String)
            {
                Fail("Expected glTF string.");
            }
            return value.GetString();
        }

        std::string String(const Value& object, std::string_view name, std::string fallback = {})
        {
            const auto* value = Find(object, name);
            return value == nullptr ? std::move(fallback) : String(*value);
        }

        double Number(const Value& value)
        {
            double result = 0;
            if (value.GetType() == ValueType::Number)
            {
                result = value.GetNumber();
            }
            else if (value.IsUnsignedInteger())
            {
                result = static_cast<double>(value.GetUnsignedInteger());
            }
            else if (value.GetType() == ValueType::Integer)
            {
                result = static_cast<double>(value.GetInteger());
            }
            else
            {
                Fail("Expected glTF number.");
            }
            if (!std::isfinite(result))
            {
                Fail("Non-finite glTF number.");
            }
            return result;
        }

        std::size_t Index(const Value& value)
        {
            if (value.GetType() == ValueType::Integer && value.GetInteger() >= 0 &&
                value.GetInteger() <= std::numeric_limits<std::uint32_t>::max())
            {
                return static_cast<std::size_t>(value.GetInteger());
            }
            Fail("Expected a nonnegative glTF integer.");
        }

        std::size_t Index(const Value& object, std::string_view name,
                          std::size_t fallback = NoIndex)
        {
            const auto* value = Find(object, name);
            return value == nullptr ? fallback : Index(*value);
        }

        const Value& At(const Value::Array& array, std::size_t index, std::string_view description)
        {
            if (index >= array.size())
            {
                Fail("glTF index out of range for " + std::string(description) + ".");
            }
            return array[index];
        }

        std::vector<double> Numbers(const Value& value, std::size_t size)
        {
            if (value.GetType() != ValueType::Array || value.GetArray().size() != size)
            {
                Fail("Invalid glTF vector or matrix component count.");
            }
            std::vector<double> result;
            result.reserve(size);
            for (const auto& component : value.GetArray())
            {
                result.push_back(Number(component));
            }
            return result;
        }

        std::optional<bool> ImportFlag(const Value& object, std::string_view name)
        {
            const auto* extras = Find(object, "extras");
            if (!extras || extras->GetType() != ValueType::Object) return {};
            const auto* flag = Find(*extras, name);
            if (!flag) return {};
            if (flag->GetType() != ValueType::Bool)
                Fail("extras." + std::string(name) + " must be a boolean.");
            return flag->GetBool();
        }

        std::string PersistentId(const Value& object)
        {
            const auto* extras = Find(object, "extras");
            if (extras == nullptr || extras->GetType() != ValueType::Object)
            {
                return {};
            }
            std::string result = String(*extras, "antId");
            if (Find(*extras, "antId") &&
                (result.empty() || result.find_first_of("\r\n") != std::string::npos))
            {
                Fail("extras.antId must be a nonempty single-line string.");
            }
            return result;
        }

        SourceIdentity MakeIdentity(const Value& object, std::string kind, std::size_t index,
                                    std::string fingerprint)
        {
            std::string id = PersistentId(object);
            const std::string locator = kind + ":" + std::to_string(index);
            return {id.empty() ? "locator:" + locator : kind + ":" + id, locator,
                    String(object, "name", kind), std::move(fingerprint), !id.empty()};
        }

        std::uint32_t UInt(std::string_view bytes, std::size_t offset, std::size_t count)
        {
            if (offset > bytes.size() || count > bytes.size() - offset)
            {
                Fail("Truncated glTF binary data.");
            }
            std::uint32_t result = 0;
            for (std::size_t byte = 0; byte < count; ++byte)
            {
                result |=
                    static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[offset + byte]))
                    << (byte * 8);
            }
            return result;
        }

        struct SourceDocument final
        {
            std::string_view m_Json;
            std::string_view m_Bin;
        };

        SourceDocument DecodeGlb(std::string_view bytes)
        {
            if (bytes.size() < 20 || UInt(bytes, 0, 4) != 0x46546c67 || UInt(bytes, 4, 4) != 2 ||
                UInt(bytes, 8, 4) != bytes.size())
            {
                Fail("Invalid GLB 2.0 header.");
            }
            SourceDocument result;
            bool seenBin = false;
            for (std::size_t offset = 12; offset < bytes.size();)
            {
                const auto size = UInt(bytes, offset, 4);
                const auto type = UInt(bytes, offset + 4, 4);
                offset += 8;
                if (size % 4 != 0 || size > bytes.size() - offset)
                {
                    Fail("Invalid GLB chunk length.");
                }
                if (offset == 20 && type == 0x4e4f534a)
                {
                    result.m_Json = bytes.substr(offset, size);
                }
                else if (type == 0x004e4942 && !seenBin && offset == 28 + result.m_Json.size())
                {
                    result.m_Bin = bytes.substr(offset, size);
                    seenBin = true;
                }
                else if (type == 0x4e4f534a || type == 0x004e4942)
                {
                    Fail("Unexpected GLB JSON or BIN chunk.");
                }
                offset += size;
            }
            if (result.m_Json.empty())
            {
                Fail("Missing GLB JSON chunk.");
            }
            return result;
        }

        struct BufferView final
        {
            std::string_view m_Bytes;
            std::size_t m_Stride = 0;
            std::size_t m_Offset = 0;
        };

        struct Accessor final
        {
            std::string_view m_Bytes;
            std::size_t m_Count = 0;
            std::size_t m_Components = 0;
            std::size_t m_ComponentType = 0;
            std::size_t m_ComponentSize = 0;
            std::size_t m_Stride = 0;
            bool m_bNormalized = false;

            double Read(std::size_t index, std::size_t component = 0) const
            {
                const auto raw =
                    UInt(m_Bytes, index * m_Stride + component * m_ComponentSize, m_ComponentSize);
                double value = 0;
                switch (m_ComponentType)
                {
                case 5121:
                    value = m_bNormalized ? raw / 255.0 : raw;
                    break;
                case 5123:
                    value = m_bNormalized ? raw / 65535.0 : raw;
                    break;
                case 5125:
                    value = raw;
                    break;
                case 5126:
                    value = std::bit_cast<float>(raw);
                    break;
                default:
                    Fail("Unsupported glTF accessor component type.");
                }
                if (!std::isfinite(value))
                {
                    Fail("Non-finite glTF accessor component.");
                }
                return value;
            }

            Vector3 Read3(std::size_t index) const
            {
                return Vector3(Read(index, 0), Read(index, 1), Read(index, 2));
            }
            Vector4 Read4(std::size_t index) const
            {
                return Vector4(Read(index, 0), Read(index, 1), Read(index, 2), Read(index, 3));
            }
        };

        struct Node final
        {
            std::size_t m_Parent = NoIndex;
            std::vector<std::size_t> m_Children;
            Transform m_Local = Transform::Identity();
            Matrix4x4 m_Matrix = Matrix4x4::Identity();
            bool m_bMatrix = false;
        };

        constexpr Matrix4x4 Basis(0, 1, 0, 0, 0, 0, 1, 0, -1, 0, 0, 0, 0, 0, 0, 1);

        constexpr Vector3 ConvertDirection(const Vector3& source)
        {
            return Vector3(-source.Z(), source.X(), source.Y());
        }

        constexpr Vector3 ConvertScale(const Vector3& source)
        {
            return Vector3(source.Z(), source.X(), source.Y());
        }

        Quaternion ConvertRotation(const Vector4& source)
        {
            if (std::abs(source.Length() - 1) > 0.0001)
            {
                Fail("glTF rotation quaternion must have unit length.");
            }
            return Quaternion(source.Z(), -source.X(), -source.Y(), source.W()).Normalized();
        }

        Matrix4x4 NativeMatrix(const Matrix4x4& source)
        {
            return Basis.Transposed() * source * Basis;
        }

        class Translator final
        {
          public:
            Translator(SourceFiles& files, const Value& root, std::string_view binary)
                : m_Files(files), m_Root(root), m_Binary(binary)
            {
            }

            [[nodiscard]] TranslatedContent Translate()
            {
                if (String(Need(m_Root, "asset"), "version") != "2.0")
                    Fail("Only glTF 2.0 is supported.");
                for (const auto& extension : Array(m_Root, "extensionsRequired"))
                {
                    const auto name = String(extension);
                    if (name != "KHR_materials_specular" && name != "KHR_materials_clearcoat" &&
                        name != "KHR_materials_emissive_strength")
                        Fail("Unsupported glTF extensionsRequired entry '" + name + "'.");
                }
                ReadBuffers();
                ReadNodes();
                ReadScene();
                if (m_Content.m_Meshes.empty())
                {
                    Fail("glTF scene contains no supported mesh nodes.");
                }
                // Material indices retain the source index until import policy generates
                // references.
                const std::size_t materialCount = Array(m_Root, "materials").size();
                m_Content.m_Materials.resize(materialCount +
                                             (m_UsedMaterials.contains(materialCount) ? 1 : 0));
                for (const std::size_t index : m_UsedMaterials)
                {
                    m_Content.m_Materials[index] = ReadMaterial(index);
                }
                return std::move(m_Content);
            }

          private:
            void ReadBuffers()
            {
                const auto& buffers = Array(m_Root, "buffers");
                m_Buffers.reserve(buffers.size());
                for (std::size_t index = 0; index < buffers.size(); ++index)
                {
                    const auto& buffer = buffers[index];
                    const auto size = Index(buffer, "byteLength");
                    if (size == 0 || size == NoIndex)
                    {
                        Fail("Invalid glTF buffer byteLength.");
                    }
                    std::string bytes;
                    if (const auto* uri = Find(buffer, "uri"))
                    {
                        bytes = m_Files.ResolveUri(String(*uri));
                        if (bytes.size() != size)
                        {
                            Fail("External glTF buffer length differs from byteLength.");
                        }
                    }
                    else
                    {
                        if (index != 0 || m_Binary.size() < size || m_Binary.size() - size > 3)
                        {
                            Fail("Missing or incorrect GLB binary buffer.");
                        }
                        bytes.assign(m_Binary.substr(0, size));
                    }
                    m_Buffers.push_back(std::move(bytes));
                }
            }

            BufferView ReadView(std::size_t index) const
            {
                const auto& view = At(Array(m_Root, "bufferViews"), index, "bufferViews");
                const auto bufferIndex = Index(view, "buffer");
                const auto offset = Index(view, "byteOffset", 0);
                const auto count = Index(view, "byteLength");
                const auto stride = Index(view, "byteStride", 0);
                if (bufferIndex >= m_Buffers.size() || count == 0 ||
                    (stride != 0 && (stride < 4 || stride > 252 || stride % 4 != 0)))
                {
                    Fail("Invalid glTF buffer view.");
                }
                const std::string_view buffer = m_Buffers[bufferIndex];
                if (offset > buffer.size() || count > buffer.size() - offset)
                {
                    Fail("glTF buffer view lies outside its buffer.");
                }
                return {buffer.substr(offset, count), stride, offset};
            }

            Accessor ReadAccessor(std::size_t index, std::string_view type,
                                  bool bInterleaved = true, std::size_t maxCount = MaxElements) const
            {
                const auto& value = At(Array(m_Root, "accessors"), index, "accessors");
                if (String(value, "type") != type || Find(value, "sparse") != nullptr)
                {
                    Fail("Unsupported glTF accessor shape or sparse accessors.");
                }
                const auto view = ReadView(Index(value, "bufferView"));
                const std::size_t count = Index(value, "count");
                const std::size_t offset = Index(value, "byteOffset", 0);
                const std::size_t componentType = Index(value, "componentType");
                std::size_t bytes = 0;
                switch (componentType)
                {
                case 5121:
                    bytes = 1;
                    break;
                case 5123:
                    bytes = 2;
                    break;
                case 5125:
                case 5126:
                    bytes = 4;
                    break;
                default:
                    Fail("Unsupported glTF accessor component type.");
                }
                const std::size_t components =
                    type == "MAT4"
                        ? 16
                        : (type == "SCALAR" ? 1 : static_cast<std::size_t>(type.back() - '0'));
                const auto elementSize = bytes * components;
                const auto stride = view.m_Stride == 0 ? elementSize : view.m_Stride;
                bool bNormalized = false;
                if (const auto* field = Find(value, "normalized"))
                {
                    if (field->GetType() != ValueType::Bool)
                    {
                        Fail("glTF accessor normalized must be a boolean.");
                    }
                    bNormalized = field->GetBool();
                }
                if (count == 0 || count > maxCount || offset > view.m_Bytes.size() ||
                    offset % bytes != 0 || (view.m_Offset + offset) % bytes != 0 ||
                    stride < elementSize || stride % bytes != 0 ||
                    (!bInterleaved && view.m_Stride != 0) ||
                    (bNormalized && componentType != 5121 && componentType != 5123) ||
                    elementSize > view.m_Bytes.size() - offset ||
                    count - 1 > (view.m_Bytes.size() - offset - elementSize) / stride)
                {
                    Fail("Invalid glTF accessor alignment, stride or bounds.");
                }
                return {view.m_Bytes.substr(offset),
                        count,
                        components,
                        componentType,
                        bytes,
                        stride,
                        bNormalized};
            }

            static void RequireFloat(const Accessor& input)
            {
                if (input.m_ComponentType != 5126 || input.m_bNormalized)
                {
                    Fail("Expected glTF floating point accessor.");
                }
            }

            void ReadNodes()
            {
                const auto& values = Array(m_Root, "nodes");
                m_Nodes.resize(values.size());
                for (std::size_t index = 0; index < values.size(); ++index)
                {
                    const auto& source = values[index];
                    auto& node = m_Nodes[index];
                    if (const auto* matrix = Find(source, "matrix"))
                    {
                        if (Find(source, "translation") || Find(source, "rotation") ||
                            Find(source, "scale"))
                        {
                            Fail("glTF node matrix and TRS are mutually exclusive.");
                        }
                        const auto components = Numbers(*matrix, 16);
                        Matrix4x4 transform;
                        for (int row = 0; row < 4; ++row)
                        {
                            for (int column = 0; column < 4; ++column)
                            {
                                // glTF is column-vector/column-major. Ant uses row vectors.
                                transform.Set(row, column, components[row * 4 + column]);
                            }
                        }
                        if (transform.At(0, 3) != 0 || transform.At(1, 3) != 0 ||
                            transform.At(2, 3) != 0 || transform.At(3, 3) != 1)
                        {
                            Fail("glTF node matrix is not affine.");
                        }
                        node.m_Matrix = NativeMatrix(transform);
                        node.m_bMatrix = true;
                    }
                    else
                    {
                        if (const auto* translation = Find(source, "translation"))
                        {
                            const auto t = Numbers(*translation, 3);
                            node.m_Local.SetPosition(ConvertDirection(Vector3(t[0], t[1], t[2])));
                        }
                        if (const auto* rotation = Find(source, "rotation"))
                        {
                            const auto r = Numbers(*rotation, 4);
                            node.m_Local.SetRotation(
                                ConvertRotation(Vector4(r[0], r[1], r[2], r[3])));
                        }
                        if (const auto* scale = Find(source, "scale"))
                        {
                            const auto s = Numbers(*scale, 3);
                            node.m_Local.SetScale(ConvertScale(Vector3(s[0], s[1], s[2])));
                        }
                        node.m_Matrix = node.m_Local.ToMatrix();
                    }
                    for (const auto& childValue : Array(source, "children"))
                    {
                        const std::size_t child = Index(childValue);
                        if (child >= values.size() || child == index ||
                            m_Nodes[child].m_Parent != NoIndex)
                        {
                            Fail("Invalid child or multiple parents in glTF node hierarchy.");
                        }
                        m_Nodes[child].m_Parent = index;
                        node.m_Children.push_back(child);
                    }
                }
                std::vector<unsigned char> state(m_Nodes.size());
                for (std::size_t index = 0; index < m_Nodes.size(); ++index)
                {
                    std::size_t node = index;
                    while (node != NoIndex && state[node] == 0)
                    {
                        state[node] = 1;
                        node = m_Nodes[node].m_Parent;
                    }
                    if (node != NoIndex && state[node] == 1)
                    {
                        Fail("Cycle in glTF node hierarchy.");
                    }
                    node = index;
                    while (node != NoIndex && state[node] == 1)
                    {
                        state[node] = 2;
                        node = m_Nodes[node].m_Parent;
                    }
                }
            }

            void ReadScene()
            {
                std::vector<std::pair<std::size_t, Matrix4x4>> pending;
                const auto& scenes = Array(m_Root, "scenes");
                if (scenes.empty())
                {
                    for (std::size_t index = 0; index < m_Nodes.size(); ++index)
                    {
                        if (m_Nodes[index].m_Parent == NoIndex)
                        {
                            pending.emplace_back(index, Matrix4x4::Identity());
                        }
                    }
                }
                else
                {
                    const auto& scene = At(scenes, Index(m_Root, "scene", 0), "scenes");
                    for (const auto& root : Array(scene, "nodes"))
                    {
                        const std::size_t index = Index(root);
                        if (index >= m_Nodes.size() || m_Nodes[index].m_Parent != NoIndex)
                        {
                            Fail("Invalid glTF root node.");
                        }
                        pending.emplace_back(index, Matrix4x4::Identity());
                    }
                }
                std::set<std::size_t> visited;
                while (!pending.empty())
                {
                    const auto [index, parent] = pending.back();
                    pending.pop_back();
                    if (!visited.insert(index).second)
                    {
                        Fail("Duplicate node in glTF scene.");
                    }
                    const auto& node = m_Nodes[index];
                    const auto global = node.m_Matrix * parent;
                    const auto& source = At(Array(m_Root, "nodes"), index, "nodes");
                    if (const auto mesh = Index(source, "mesh"); mesh != NoIndex)
                    {
                        m_Content.m_Meshes.push_back(ReadMesh(source, index, mesh, global));
                    }
                    for (auto child = node.m_Children.rbegin(); child != node.m_Children.rend();
                         ++child)
                    {
                        pending.emplace_back(*child, global);
                    }
                }
            }

            TranslatedMesh ReadMesh(const Value& node, std::size_t nodeIndex, std::size_t meshIndex,
                                    const Matrix4x4& global);
            void ReadPrimitive(TranslatedMesh& result, const Value& primitive,
                               const Matrix4x4& global, const std::vector<std::uint16_t>& remap);
            MeshSkeleton ReadSkin(std::size_t skinIndex, std::vector<std::uint16_t>& remap);
            void ReadAnimations(MeshSkeleton& skeleton,
                                const std::map<std::size_t, std::uint16_t>& joints);
            TranslatedMaterial ReadMaterial(std::size_t index);
            std::optional<std::size_t> ReadTexture(const Value& object, std::string_view field);
            const TranslatedImage& ReadImage(std::size_t index);

            SourceFiles& m_Files;
            const Value& m_Root;
            std::string_view m_Binary;
            std::vector<std::string> m_Buffers;
            std::vector<Node> m_Nodes;
            std::set<std::size_t> m_UsedMaterials;
            TranslatedContent m_Content;
        };

        struct PrimitiveGeometry final
        {
            std::vector<StaticMeshVertex> m_Vertices;
            std::vector<std::uint32_t> m_Indices;
            std::vector<MeshSkinVertex> m_Skin;
        };

        void GenerateFlatNormals(PrimitiveGeometry& geometry)
        {
            PrimitiveGeometry unwelded;
            unwelded.m_Vertices.reserve(geometry.m_Indices.size());
            unwelded.m_Indices.reserve(geometry.m_Indices.size());
            for (std::size_t offset = 0; offset < geometry.m_Indices.size(); offset += 3)
            {
                const auto& a = geometry.m_Vertices[geometry.m_Indices[offset]].m_Position;
                const auto& b = geometry.m_Vertices[geometry.m_Indices[offset + 1]].m_Position;
                const auto& c = geometry.m_Vertices[geometry.m_Indices[offset + 2]].m_Position;
                const auto normal = (b - a).Cross(c - a).GetSafeNormal(1e-12, Vector3::UpVector());
                for (std::size_t corner = 0; corner < 3; ++corner)
                {
                    const auto index = geometry.m_Indices[offset + corner];
                    auto vertex = geometry.m_Vertices[index];
                    vertex.m_Normal = normal;
                    unwelded.m_Indices.push_back(
                        static_cast<std::uint32_t>(unwelded.m_Vertices.size()));
                    unwelded.m_Vertices.push_back(vertex);
                    if (!geometry.m_Skin.empty())
                    {
                        unwelded.m_Skin.push_back(geometry.m_Skin[index]);
                    }
                }
            }
            geometry = std::move(unwelded);
        }

        void GenerateTangents(PrimitiveGeometry& geometry)
        {
            // Split a shared vertex when adjacent UV triangles have opposite handedness.
            const std::size_t originalCount = geometry.m_Vertices.size();
            std::vector<int> orientation(originalCount, 0);
            std::vector<std::uint32_t> opposite(originalCount,
                                                std::numeric_limits<std::uint32_t>::max());
            std::vector<Vector3> tangents(originalCount);
            std::vector<Vector3> bitangents(originalCount);
            for (std::size_t offset = 0; offset < geometry.m_Indices.size(); offset += 3)
            {
                const auto a = geometry.m_Vertices[geometry.m_Indices[offset]];
                const auto b = geometry.m_Vertices[geometry.m_Indices[offset + 1]];
                const auto c = geometry.m_Vertices[geometry.m_Indices[offset + 2]];
                const auto u = b.m_UV - a.m_UV;
                const auto v = c.m_UV - a.m_UV;
                const double determinant = u.X() * v.Y() - u.Y() * v.X();
                if (std::abs(determinant) < 1e-15)
                {
                    continue;
                }
                const Vector3 tangent = ((b.m_Position - a.m_Position) * v.Y() -
                                         (c.m_Position - a.m_Position) * u.Y()) /
                                        determinant;
                // The image V coordinate grows down. glTF's tangent-space +Y is
                // up, so use -dP/dV to match an authored TANGENT and its normal map.
                const Vector3 bitangent = ((b.m_Position - a.m_Position) * v.X() -
                                           (c.m_Position - a.m_Position) * u.X()) /
                                          determinant;
                for (std::size_t corner = 0; corner < 3; ++corner)
                {
                    auto& index = geometry.m_Indices[offset + corner];
                    const auto normal = geometry.m_Vertices[index].m_Normal;
                    const int sign = normal.Cross(tangent).Dot(bitangent) < 0 ? -1 : 1;
                    if (orientation[index] == 0)
                    {
                        orientation[index] = sign;
                    }
                    if (orientation[index] != sign)
                    {
                        auto& split = opposite[index];
                        if (split == std::numeric_limits<std::uint32_t>::max())
                        {
                            split = static_cast<std::uint32_t>(geometry.m_Vertices.size());
                            auto copy = geometry.m_Vertices[index];
                            geometry.m_Vertices.push_back(copy);
                            if (!geometry.m_Skin.empty())
                            {
                                auto skin = geometry.m_Skin[index];
                                geometry.m_Skin.push_back(skin);
                            }
                            tangents.emplace_back();
                            bitangents.emplace_back();
                        }
                        index = split;
                    }
                    tangents[index] = tangents[index] + tangent;
                    bitangents[index] = bitangents[index] + bitangent;
                }
            }
            for (std::size_t index = 0; index < geometry.m_Vertices.size(); ++index)
            {
                auto& vertex = geometry.m_Vertices[index];
                const auto normal = vertex.m_Normal;
                const auto tangent =
                    (tangents[index] - normal * normal.Dot(tangents[index])).Normalized();
                if (tangent.LengthSquared() > 0)
                {
                    const double sign = normal.Cross(tangent).Dot(bitangents[index]) < 0 ? -1 : 1;
                    vertex.m_Tangent = Vector4(tangent.X(), tangent.Y(), tangent.Z(), sign);
                }
            }
        }

        TranslatedMesh Translator::ReadMesh(const Value& node, std::size_t nodeIndex,
                                            std::size_t meshIndex, const Matrix4x4& global)
        {
            const auto& mesh = At(Array(m_Root, "meshes"), meshIndex, "meshes");
            const auto& primitives = Array(mesh, "primitives");
            if (primitives.empty() || Find(mesh, "weights") || Find(node, "weights"))
            {
                Fail("Mesh has no primitives or uses unsupported morph weights.");
            }
            TranslatedMesh result;
            result.m_VirtualGeometry = ImportFlag(node, "antVirtualGeometry");
            if (!result.m_VirtualGeometry.has_value())
                result.m_VirtualGeometry = ImportFlag(mesh, "antVirtualGeometry");
            std::vector<std::uint16_t> remap;
            const auto skinIndex = Index(node, "skin");
            if (skinIndex != NoIndex)
            {
                result.m_Skeleton = ReadSkin(skinIndex, remap);
            }
            for (const auto& primitive : primitives)
            {
                ReadPrimitive(result, primitive, remap.empty() ? global : Matrix4x4::Identity(),
                              remap);
            }

            // Exclude exported names, JSON indices, and bound material payloads from geometry
            // matching.
            auto geometry = SaveAntMesh(
                StaticMeshAsset(result.m_Vertices, result.m_Indices, result.m_Sections));
            if (!geometry)
            {
                Fail(geometry.GetError());
            }
            result.m_Identity = MakeIdentity(node, "mesh", nodeIndex, Digest(geometry.GetValue()));
            if (!Find(node, "name"))
            {
                result.m_Identity.m_Name = String(mesh, "name", "Mesh");
            }
            if (!result.m_Identity.m_bPersistent)
            {
                if (const auto id = PersistentId(mesh); !id.empty())
                {
                    result.m_Identity.m_Key = "mesh:" + id;
                    result.m_Identity.m_bPersistent = true;
                }
            }
            return result;
        }

        void Translator::ReadPrimitive(TranslatedMesh& result, const Value& primitive,
                                       const Matrix4x4& global,
                                       const std::vector<std::uint16_t>& remap)
        {
            if (Index(primitive, "mode", 4) != 4 || Find(primitive, "targets"))
            {
                Fail("Only TRIANGLES without morph targets are supported.");
            }
            const auto& attributes = Need(primitive, "attributes");
            const auto vertexLimit = remap.empty() ? MaxNativeMeshVertices : MaxElements;
            const auto positions = ReadAccessor(Index(attributes, "POSITION"), "VEC3", true, vertexLimit);
            RequireFloat(positions);
            const auto findAttribute = [&](std::string_view name,
                                           std::string_view type) -> std::optional<Accessor> {
                const auto index = Index(attributes, name);
                return index == NoIndex ? std::nullopt : std::optional(ReadAccessor(index, type, true, vertexLimit));
            };
            const auto uv = findAttribute("TEXCOORD_0", "VEC2");
            const auto normals = findAttribute("NORMAL", "VEC3");
            const auto tangents = findAttribute("TANGENT", "VEC4");
            const auto joints = findAttribute("JOINTS_0", "VEC4");
            const auto weights = findAttribute("WEIGHTS_0", "VEC4");
            for (const auto* accessor : {&uv, &normals, &tangents, &joints, &weights})
            {
                if (*accessor && (*accessor)->m_Count != positions.m_Count)
                {
                    Fail("glTF primitive attribute counts differ.");
                }
            }
            if (normals)
            {
                RequireFloat(*normals);
            }
            if (tangents)
            {
                RequireFloat(*tangents);
                if (!normals)
                {
                    Fail("glTF tangent stream requires normals.");
                }
            }
            if ((uv && uv->m_ComponentType != 5126 && !uv->m_bNormalized) ||
                (joints.has_value() != weights.has_value()) ||
                (joints.has_value() != !remap.empty()) || Find(attributes, "JOINTS_1") ||
                Find(attributes, "WEIGHTS_1") ||
                (joints && (joints->m_bNormalized || (joints->m_ComponentType != 5121 &&
                                                      joints->m_ComponentType != 5123))) ||
                (weights && weights->m_ComponentType != 5126 && !weights->m_bNormalized))
            {
                Fail("Unsupported UV or skin influence attributes.");
            }

            const double determinant = global.RotDeterminant();
            if (!std::isfinite(determinant) || std::abs(determinant) < 1e-12)
            {
                Fail("A mesh node has a singular or invalid transform.");
            }
            const bool bFlip = determinant > 0;
            const Matrix4x4 normalMatrix = global.Inverse().Transposed();
            PrimitiveGeometry geometry;
            geometry.m_Vertices.reserve(positions.m_Count);
            for (std::size_t index = 0; index < positions.m_Count; ++index)
            {
                StaticMeshVertex vertex;
                vertex.m_Position = global.TransformPoint(ConvertDirection(positions.Read3(index)));
                if (uv)
                {
                    vertex.m_UV = Vector2(uv->Read(index, 0), uv->Read(index, 1));
                }
                if (normals)
                {
                    vertex.m_Normal =
                        normalMatrix.TransformVector(ConvertDirection(normals->Read3(index)))
                            .Normalized();
                }
                if (tangents)
                {
                    const Vector4 authored = tangents->Read4(index);
                    Vector3 tangent = global.TransformVector(
                        ConvertDirection(Vector3(authored.X(), authored.Y(), authored.Z())));
                    tangent =
                        (tangent - vertex.m_Normal * vertex.m_Normal.Dot(tangent)).Normalized();
                    if (tangent.LengthSquared() == 0 || (authored.W() != -1 && authored.W() != 1))
                    {
                        Fail("Invalid glTF tangent frame.");
                    }
                    vertex.m_Tangent = Vector4(tangent.X(), tangent.Y(), tangent.Z(),
                                               authored.W() * (bFlip ? -1 : 1));
                }
                geometry.m_Vertices.push_back(vertex);
                if (joints)
                {
                    MeshSkinVertex skin;
                    double sum = 0;
                    for (std::size_t influence = 0; influence < 4; ++influence)
                    {
                        const auto joint = static_cast<std::size_t>(joints->Read(index, influence));
                        const auto weight = weights->Read(index, influence);
                        if (joint >= remap.size() || weight < 0 || weight > 1)
                        {
                            Fail("Invalid glTF joint or weight.");
                        }
                        skin.m_Joints[influence] = remap[joint];
                        skin.m_Weights[influence] = static_cast<float>(weight);
                        sum += weight;
                    }
                    if (sum <= 0)
                    {
                        Fail("glTF vertex has no positive skin influence.");
                    }
                    for (auto& weight : skin.m_Weights)
                    {
                        weight = static_cast<float>(weight / sum);
                    }
                    geometry.m_Skin.push_back(skin);
                }
            }

            if (const auto index = Index(primitive, "indices"); index != NoIndex)
            {
                const auto accessor = ReadAccessor(index, "SCALAR", false, MaxNativeMeshIndices);
                if (accessor.m_ComponentType == 5126 || accessor.m_bNormalized)
                {
                    Fail("Unsupported glTF index type.");
                }
                geometry.m_Indices.reserve(accessor.m_Count);
                for (std::size_t i = 0; i < accessor.m_Count; ++i)
                {
                    const auto vertex = static_cast<std::uint32_t>(accessor.Read(i));
                    if (vertex >= positions.m_Count)
                    {
                        Fail("glTF triangle index is out of range.");
                    }
                    geometry.m_Indices.push_back(vertex);
                }
            }
            else
            {
                for (std::uint32_t i = 0; i < positions.m_Count; ++i)
                {
                    geometry.m_Indices.push_back(i);
                }
            }
            if (geometry.m_Indices.size() % 3 != 0)
            {
                Fail("glTF triangle count is invalid.");
            }
            if (bFlip)
            {
                for (std::size_t index = 0; index < geometry.m_Indices.size(); index += 3)
                {
                    std::swap(geometry.m_Indices[index + 1], geometry.m_Indices[index + 2]);
                }
            }
            if (!normals)
            {
                if (geometry.m_Indices.size() > vertexLimit - result.m_Vertices.size())
                {
                    Fail("Flat-shaded glTF mesh exceeds the generated vertex limit.");
                }
                GenerateFlatNormals(geometry);
            }
            if (!tangents && uv)
            {
                GenerateTangents(geometry);
            }
            if (geometry.m_Vertices.size() > vertexLimit - result.m_Vertices.size() ||
                geometry.m_Indices.size() > MaxNativeMeshIndices - result.m_Indices.size())
            {
                Fail("Imported mesh exceeds native vertex or index limits.");
            }
            const auto firstIndex = static_cast<std::uint32_t>(result.m_Indices.size());
            const auto vertexBase = static_cast<std::uint32_t>(result.m_Vertices.size());
            for (const auto index : geometry.m_Indices)
            {
                result.m_Indices.push_back(index + vertexBase);
            }
            result.m_Vertices.insert(result.m_Vertices.end(), geometry.m_Vertices.begin(),
                                     geometry.m_Vertices.end());
            result.m_Skin.insert(result.m_Skin.end(), geometry.m_Skin.begin(),
                                 geometry.m_Skin.end());
            result.m_Sections.push_back(
                {firstIndex, static_cast<std::uint32_t>(geometry.m_Indices.size()), {}});
            const std::size_t materialCount = Array(m_Root, "materials").size();
            const auto material = Index(primitive, "material", materialCount);
            if (Find(primitive, "material") && material >= materialCount)
            {
                Fail("glTF primitive material index is out of range.");
            }
            if (material < materialCount && !uv)
            {
                const auto& description = At(Array(m_Root, "materials"), material, "materials");
                const auto* pbr = Find(description, "pbrMetallicRoughness");
                if ((pbr &&
                     (Find(*pbr, "baseColorTexture") || Find(*pbr, "metallicRoughnessTexture"))) ||
                    Find(description, "normalTexture") || Find(description, "occlusionTexture"))
                {
                    Fail("Textured glTF material requires a TEXCOORD_0 stream.");
                }
            }
            m_UsedMaterials.insert(material);
            result.m_SectionMaterials.push_back(material);
        }

        MeshSkeleton Translator::ReadSkin(std::size_t skinIndex, std::vector<std::uint16_t>& remap)
        {
            const auto& source = At(Array(m_Root, "skins"), skinIndex, "skins");
            const auto& joints = Array(source, "joints");
            if (joints.empty() || joints.size() > MaxMeshJoints)
            {
                Fail("glTF skin has an invalid joint count.");
            }
            std::map<std::size_t, std::size_t> originalJoints;
            std::set<std::size_t> included;
            for (std::size_t index = 0; index < joints.size(); ++index)
            {
                const auto node = Index(joints[index]);
                if (node >= m_Nodes.size() || !originalJoints.emplace(node, index).second)
                {
                    Fail("glTF skin refers to an invalid or duplicate joint node.");
                }
                for (auto ancestor = node; ancestor != NoIndex && included.insert(ancestor).second;
                     ancestor = m_Nodes[ancestor].m_Parent)
                {
                    if (included.size() > MaxMeshJoints)
                    {
                        Fail("Skeleton joint and ancestor count exceeds the 64-matrix skin "
                             "palette.");
                    }
                }
            }

            std::optional<Accessor> inverseBind;
            if (const auto accessor = Index(source, "inverseBindMatrices"); accessor != NoIndex)
            {
                inverseBind = ReadAccessor(accessor, "MAT4", false);
                RequireFloat(*inverseBind);
                if (inverseBind->m_Count < joints.size())
                {
                    Fail("Not enough glTF inverse bind matrices.");
                }
            }

            MeshSkeleton result;
            std::map<std::size_t, std::uint16_t> palette;
            remap.resize(joints.size());
            for (const auto node : included)
            {
                std::vector<std::size_t> ancestors;
                for (auto current = node; current != NoIndex && !palette.contains(current);
                     current = m_Nodes[current].m_Parent)
                {
                    ancestors.push_back(current);
                }
                for (auto item = ancestors.rbegin(); item != ancestors.rend(); ++item)
                {
                    const auto index = *item;
                    const auto& entry = m_Nodes[index];
                    if (entry.m_bMatrix)
                    {
                        Fail("Skeleton nodes and ancestors must use glTF TRS transforms.");
                    }
                    MeshJoint joint;
                    joint.m_Name =
                        String(At(Array(m_Root, "nodes"), index, "nodes"), "name", "Joint");
                    joint.m_Parent = entry.m_Parent == NoIndex ? -1 : palette.at(entry.m_Parent);
                    joint.m_LocalBind = entry.m_Local;
                    const auto paletteIndex = static_cast<std::uint16_t>(result.m_Joints.size());
                    if (const auto jointIt = originalJoints.find(index);
                        jointIt != originalJoints.end())
                    {
                        remap[jointIt->second] = paletteIndex;
                        if (inverseBind)
                        {
                            Matrix4x4 sourceMatrix;
                            for (int row = 0; row < 4; ++row)
                            {
                                for (int column = 0; column < 4; ++column)
                                {
                                    sourceMatrix.Set(
                                        row, column,
                                        inverseBind->Read(jointIt->second, row * 4 + column));
                                }
                            }
                            joint.m_InverseBind = NativeMatrix(sourceMatrix);
                        }
                    }
                    palette.emplace(index, paletteIndex);
                    result.m_Joints.push_back(std::move(joint));
                }
            }
            ReadAnimations(result, palette);
            return result;
        }

        void Translator::ReadAnimations(MeshSkeleton& skeleton,
                                        const std::map<std::size_t, std::uint16_t>& joints)
        {
            const auto& animations = Array(m_Root, "animations");
            for (std::size_t index = 0; index < animations.size(); ++index)
            {
                const auto& source = animations[index];
                const auto& samplers = Array(source, "samplers");
                MeshAnimationClip clip;
                clip.m_Name = String(source, "name", "Animation " + std::to_string(index));
                for (const auto& channel : Array(source, "channels"))
                {
                    const auto& target = Need(channel, "target");
                    const auto node = Index(target, "node");
                    if (node >= m_Nodes.size())
                    {
                        Fail("Invalid glTF animation target node.");
                    }
                    const auto joint = joints.find(node);
                    if (joint == joints.end())
                    {
                        continue;
                    }
                    const auto& sampler =
                        At(samplers, Index(channel, "sampler"), "animation samplers");
                    const auto interpolation = String(sampler, "interpolation", "LINEAR");
                    const auto path = String(target, "path");
                    if ((interpolation != "STEP" && interpolation != "LINEAR") ||
                        (path != "translation" && path != "rotation" && path != "scale"))
                    {
                        Fail("Only STEP and LINEAR glTF joint TRS animation is supported.");
                    }
                    const auto input = ReadAccessor(Index(sampler, "input"), "SCALAR", false);
                    const auto output = ReadAccessor(Index(sampler, "output"),
                                                     path == "rotation" ? "VEC4" : "VEC3", false);
                    RequireFloat(input);
                    RequireFloat(output);
                    if (input.m_Count != output.m_Count)
                    {
                        Fail("glTF animation key and value counts differ.");
                    }
                    MeshAnimationTrack track;
                    track.m_Joint = joint->second;
                    track.m_Path = path == "rotation"      ? MeshAnimationPath::Rotation
                                   : path == "translation" ? MeshAnimationPath::Translation
                                                           : MeshAnimationPath::Scale;
                    track.m_Interpolation = interpolation == "STEP"
                                                ? MeshAnimationInterpolation::Step
                                                : MeshAnimationInterpolation::Linear;
                    for (std::size_t key = 0; key < input.m_Count; ++key)
                    {
                        const auto time = input.Read(key);
                        Vector4 value;
                        if (track.m_Path == MeshAnimationPath::Rotation)
                        {
                            const auto converted = ConvertRotation(output.Read4(key));
                            value =
                                Vector4(converted.X(), converted.Y(), converted.Z(), converted.W());
                        }
                        else
                        {
                            const auto converted = track.m_Path == MeshAnimationPath::Translation
                                                       ? ConvertDirection(output.Read3(key))
                                                       : ConvertScale(output.Read3(key));
                            value = Vector4(converted.X(), converted.Y(), converted.Z(), 0);
                        }
                        track.m_Keys.push_back({time, value});
                        clip.m_Duration = std::max(clip.m_Duration, time);
                    }
                    clip.m_Tracks.push_back(std::move(track));
                }
                if (!clip.m_Tracks.empty())
                {
                    skeleton.m_Clips.push_back(std::move(clip));
                }
            }
        }

        const TranslatedImage& Translator::ReadImage(std::size_t index)
        {
            if (const auto found = m_Content.m_Images.find(index);
                found != m_Content.m_Images.end())
            {
                return found->second;
            }
            const auto& source = At(Array(m_Root, "images"), index, "images");
            const auto uri = String(source, "uri");
            const auto mime = String(source, "mimeType");
            if ((!mime.empty() && mime != "image/png" && mime != "image/jpeg") ||
                (!uri.empty() && Find(source, "bufferView")))
            {
                Fail("Expected a PNG or JPEG glTF image with exactly one source.");
            }
            std::string bytes;
            std::string identity;
            if (uri.empty())
            {
                const auto view = ReadView(Index(source, "bufferView"));
                if (mime.empty() || view.m_Stride != 0)
                {
                    Fail("An embedded glTF image needs a MIME type and no byte stride.");
                }
                bytes.assign(view.m_Bytes);
            }
            else
            {
                bytes = m_Files.ResolveUri(uri);
                if (!uri.starts_with("data:"))
                {
                    identity = uri;
                }
            }
            if (identity.empty())
            {
                identity = Digest(bytes);
            }
            const auto declared = !mime.empty() ? mime : uri.starts_with("data:image/png;") ? "image/png" :
                uri.starts_with("data:image/jpeg;") ? "image/jpeg" : "";
            TextureMip image;
            try { image = DecodeSourceImage(bytes, declared); }
            catch (const std::runtime_error& error)
            {
                Fail("glTF image " + std::to_string(index) + " '" + String(source, "name") + "': " + error.what());
            }
            auto result = TranslatedImage{MakeIdentity(source, "image", index, identity),
                std::move(image), ImportFlag(source, "antVirtualTexture")};
            if (!Find(source, "name") && !uri.empty() && !uri.starts_with("data:"))
            {
                result.m_Identity.m_Name = PathText(Utf8Path(uri).stem());
            }
            return m_Content.m_Images.emplace(index, std::move(result)).first->second;
        }

        std::optional<std::size_t> Translator::ReadTexture(const Value& object,
                                                           std::string_view field)
        {
            const auto* info = Find(object, field);
            if (info == nullptr)
            {
                return {};
            }
            if (Index(*info, "texCoord", 0) != 0 || Find(*info, "extensions"))
            {
                Fail("Only untransformed TEXCOORD_0 texture bindings are supported.");
            }
            const auto& texture = At(Array(m_Root, "textures"), Index(*info, "index"), "textures");
            const auto source = Index(texture, "source");
            const auto sampler = Index(texture, "sampler");
            if (sampler != NoIndex)
            {
                // The renderer currently uses one repeat/trilinear sampler for imported textures.
                const auto& settings = At(Array(m_Root, "samplers"), sampler, "samplers");
                if (Index(settings, "wrapS", 10497) != 10497 ||
                    Index(settings, "wrapT", 10497) != 10497)
                {
                    Fail("Only REPEAT glTF texture wrapping is supported.");
                }
            }
            (void)ReadImage(source);
            return source;
        }

        float MaterialNumber(const Value& object, std::string_view field, float fallback,
                             bool bUnit = true)
        {
            if (const auto* value = Find(object, field))
            {
                const double scalar = Number(*value);
                if (scalar < 0 || scalar > (bUnit ? 1.0 : std::numeric_limits<float>::max()))
                {
                    Fail("Out-of-range glTF material factor " + std::string(field) + ".");
                }
                return static_cast<float>(scalar);
            }
            return fallback;
        }

        TranslatedMaterial Translator::ReadMaterial(std::size_t index)
        {
            using Ant::Serialization::AssetSerializer;
            TranslatedMaterial material;
            auto& document = material.m_Document;
            document.m_BaseColor = LinearColor(1, 1, 1, 1);
            document.m_Surface.m_Metallic = 1;
            document.m_Surface.m_Roughness = 1;
            if (index == Array(m_Root, "materials").size())
            {
                material.m_Identity = {"material:default", "material:default", "Default Material",
                                       "", true};
                document.m_DebugName = material.m_Identity.m_Name;
                return material;
            }
            const auto& source = At(Array(m_Root, "materials"), index, "materials");
            const auto* doubleSided = Find(source, "doubleSided");
            const auto alphaMode = String(source, "alphaMode", "OPAQUE");
            const bool thinGlass = ImportFlag(source, "antThinGlass").value_or(false);
            if (thinGlass && alphaMode != "BLEND")
                Fail("extras.antThinGlass requires glTF alphaMode BLEND.");
            if (alphaMode != "OPAQUE" && alphaMode != "MASK" && !(thinGlass && alphaMode == "BLEND"))
                Fail("Unsupported glTF alphaMode '" + alphaMode + "'. BLEND requires extras.antThinGlass.");
            if (doubleSided && doubleSided->GetType() != ValueType::Bool)
                Fail("glTF doubleSided must be a boolean.");
            const auto materialPath = "materials[" + std::to_string(index) + "]";
            if (Find(source, "emissiveTexture"))
                Fail("Unsupported glTF " + materialPath + ".emissiveTexture.");
            float emissionScale = 1.0f;
            if (const auto* extensions = Find(source, "extensions"))
            {
                const auto isNumber = [](const Value& value) {
                    return value.GetType() == ValueType::Number || value.IsUnsignedInteger() ||
                        value.GetType() == ValueType::Integer;
                };
                if (extensions->GetType() != ValueType::Object)
                    Fail("Expected object at glTF " + materialPath + ".extensions.");
                for (const auto& [name, extension] : extensions->GetObject())
                {
                    const auto path = materialPath + ".extensions." + name;
                    const bool clearcoat = name == "KHR_materials_clearcoat";
                    const bool emission = name == "KHR_materials_emissive_strength";
                    if (name != "KHR_materials_specular" && !clearcoat && !emission)
                        Fail("Unsupported glTF " + path + ".");
                    if (extension.GetType() != ValueType::Object)
                        Fail("Expected object at glTF " + path + ".");
                    if (clearcoat && thinGlass)
                        Fail("Unsupported glTF clearcoat on extras.antThinGlass at " + path + ".");
                    for (const auto& [property, value] : extension.GetObject())
                    {
                        const auto propertyPath = path + "." + property;
                        if (emission)
                        {
                            if (property == "extras")
                                continue;
                            if (property != "emissiveStrength")
                                Fail("Unsupported glTF " + propertyPath + ".");
                            if (!isNumber(value))
                                Fail("Expected glTF number at " + propertyPath + ".");
                            const double strength = Number(value);
                            if (!std::isfinite(strength) || strength < 0 || strength > std::numeric_limits<float>::max())
                                Fail("Expected finite nonnegative float32 value at glTF " + propertyPath + ".");
                            emissionScale = static_cast<float>(strength);
                            continue;
                        }
                        if ((!clearcoat && property == "specularFactor") ||
                            (clearcoat && (property == "clearcoatFactor" || property == "clearcoatRoughnessFactor")))
                        {
                            if (!isNumber(value))
                                Fail("Expected glTF number at " + propertyPath + ".");
                            const auto factor = Number(value);
                            if (factor < 0 || factor > 1)
                                Fail("Expected glTF [0, 1] at " + propertyPath + ".");
                            auto& surface = document.m_Surface;
                            auto& destination = !clearcoat ? surface.m_SpecularFactor : property == "clearcoatFactor" ?
                                surface.m_ClearcoatFactor : surface.m_ClearcoatRoughness;
                            destination = static_cast<float>(factor);
                        }
                        else if (!clearcoat && property == "specularColorFactor")
                        {
                            if (value.GetType() != ValueType::Array || value.GetArray().size() != 3 ||
                                !std::all_of(value.GetArray().begin(), value.GetArray().end(), isNumber))
                                Fail("Expected three glTF numbers at " + propertyPath + ".");
                            const auto color = Numbers(value, 3);
                            if (std::any_of(color.begin(), color.end(), [](double channel) {
                                    return channel < 0 || channel > std::numeric_limits<float>::max();
                                }))
                                Fail("Expected finite nonnegative float32 values at glTF " + propertyPath + ".");
                            document.m_Surface.m_SpecularColor = LinearColor(static_cast<float>(color[0]),
                                static_cast<float>(color[1]), static_cast<float>(color[2]), 1.0f);
                        }
                        else if (property != "extras")
                            Fail("Unsupported glTF " + propertyPath + ".");
                    }
                }
            }
            document.m_Surface.m_bAlphaMasked = alphaMode == "MASK";
            document.m_Surface.m_AlphaCutoff = MaterialNumber(source, "alphaCutoff", 0.5f, false);
            document.m_Surface.m_bDoubleSided = doubleSided && doubleSided->GetBool();
            document.m_Surface.m_bThinGlass = thinGlass;
            if (const auto* extras = Find(source, "extras"); extras && extras->GetType() == ValueType::Object)
            {
                auto& surface = document.m_Surface;
                surface.m_DiffuseWrap = MaterialNumber(*extras, "antDiffuseWrap", 0);
                surface.m_FabricSheen = MaterialNumber(*extras, "antFabricSheen", 0);
                surface.m_FiberAnisotropy = MaterialNumber(*extras, "antFiberAnisotropy", 0);
                surface.m_IrisDepth = MaterialNumber(*extras, "antIrisDepth", 0);
                surface.m_GlassThickness = MaterialNumber(*extras, "antGlassThickness", 0);
                surface.m_GlassIor = MaterialNumber(*extras, "antGlassIor", 1.5f, false);
                surface.m_SurfaceRipple = MaterialNumber(*extras, "antSurfaceRipple", 0);
                surface.m_VaporDensity = MaterialNumber(*extras, "antVaporDensity", 0);
                surface.m_PortraitResponse = MaterialNumber(*extras, "antPortraitResponse", 0);
                if (surface.m_GlassIor < 1 || surface.m_GlassIor > 2.5f)
                    Fail("antGlassIor must be in [1, 2.5].");
                if (!thinGlass && (surface.m_GlassThickness > 0 || surface.m_VaporDensity > 0 || surface.m_GlassIor != 1.5f))
                    Fail("Transmission and vapor require antThinGlass.");
                if (surface.m_VaporDensity > 0 && surface.m_GlassThickness > 0)
                    Fail("Vapor and refractive surfaces cannot share the same material.");
                if (thinGlass && surface.m_PortraitResponse > 0)
                    Fail("Portrait response requires opaque or masked material coverage.");
                if (thinGlass && (surface.m_FiberAnisotropy > 0 || surface.m_IrisDepth > 0))
                    Fail("Iris and fiber shading require an opaque or masked surface at " + materialPath + ".");
                if (thinGlass && (surface.m_DiffuseWrap > 0 || surface.m_FabricSheen > 0))
                    Fail("Diffuse wrap and fabric sheen require an opaque or masked material at " + materialPath + ".");
            }
            if (const auto* pbr = Find(source, "pbrMetallicRoughness"))
            {
                if (const auto* factor = Find(*pbr, "baseColorFactor"))
                {
                    const auto color = Numbers(*factor, 4);
                    if (std::any_of(color.begin(), color.end(),
                                    [](double value) { return value < 0 || value > 1; }))
                    {
                        Fail("glTF baseColorFactor lies outside [0, 1].");
                    }
                    document.m_BaseColor =
                        LinearColor(static_cast<float>(color[0]), static_cast<float>(color[1]),
                                    static_cast<float>(color[2]), static_cast<float>(color[3]));
                }
                document.m_Surface.m_Metallic = MaterialNumber(*pbr, "metallicFactor", 1);
                document.m_Surface.m_Roughness = MaterialNumber(*pbr, "roughnessFactor", 1);
                material.m_Textures.m_Albedo = ReadTexture(*pbr, "baseColorTexture");
                material.m_Textures.m_MetallicRoughness =
                    ReadTexture(*pbr, "metallicRoughnessTexture");
            }
            if (const auto* emissive = Find(source, "emissiveFactor"))
            {
                const auto color = Numbers(*emissive, 3);
                if (std::any_of(color.begin(), color.end(),
                                [](double value) { return value < 0 || value > 1; }))
                {
                    Fail("glTF emissiveFactor lies outside [0, 1].");
                }
                document.m_Surface.m_Emissive = LinearColor(static_cast<float>(color[0] * emissionScale),
                    static_cast<float>(color[1] * emissionScale), static_cast<float>(color[2] * emissionScale), 1);
            }
            if (const auto* normal = Find(source, "normalTexture"))
            {
                document.m_Surface.m_NormalScale = MaterialNumber(*normal, "scale", 1, false);
            }
            if (const auto* occlusion = Find(source, "occlusionTexture"))
            {
                material.m_Textures.m_OcclusionStrength = MaterialNumber(*occlusion, "strength", 1);
            }
            material.m_Textures.m_Normal = ReadTexture(source, "normalTexture");
            material.m_Textures.m_Occlusion = ReadTexture(source, "occlusionTexture");

            const auto encoded = AssetSerializer::SaveMaterial(document);
            if (encoded.m_Diagnostics.HasErrors())
            {
                Fail("Could not translate glTF material parameters.");
            }
            std::string signature =
                encoded.m_Text + std::to_string(material.m_Textures.m_OcclusionStrength);
            for (const auto& image :
                 {material.m_Textures.m_Albedo, material.m_Textures.m_Normal,
                  material.m_Textures.m_MetallicRoughness, material.m_Textures.m_Occlusion})
            {
                signature.push_back('\n');
                if (image)
                {
                    const auto& identity = m_Content.m_Images.at(*image).m_Identity;
                    signature += identity.m_bPersistent ? identity.m_Key : identity.m_Fingerprint;
                }
            }
            material.m_Identity = MakeIdentity(source, "material", index, Digest(signature));
            document.m_DebugName = material.m_Identity.m_Name;
            return material;
        }
    } // namespace

    TranslatedContent TranslateGltf(SourceFiles& files, bool binary)
    {
        const auto& bytes = files.Read(files.m_Source);
        const auto document = binary ? DecodeGlb(bytes) : SourceDocument{bytes, {}};
        const auto parsed = Ant::Json::Parse(document.m_Json, PathText(files.m_Source));
        if (!parsed)
        {
            const auto& error = parsed.GetError();
            Fail("Invalid glTF JSON at " + error.m_Path + " (" + std::to_string(error.m_Line) +
                 ":" + std::to_string(error.m_Column) + "): " + error.m_Message);
        }
        return Translator(files, parsed.GetValue(), document.m_Bin).Translate();
    }
} // namespace Ant::ContentImport::Detail
