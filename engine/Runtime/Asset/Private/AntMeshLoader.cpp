#include "AntMeshLoader.h"

#include "Misc/Assert.h"

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstddef>
#include <type_traits>
#include <fstream>
#include <future>
#include <thread>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#if defined(_M_X64) || defined(__SSE2__)
#include <emmintrin.h>
#endif

namespace Ant::Asset
{
    namespace
    {
        constexpr const char* AntMeshFormatHint =
            "Expected ANTMESH version 1, 2, 3, 4 or 5.";
        constexpr std::uint64_t MaxAntMeshSectionCount = 1'000'000;
        constexpr std::uint32_t MaxBinaryMaterialBytes = 1024 * 1024;
        static_assert(sizeof(double) == 8 && std::numeric_limits<double>::is_iec559 &&
            std::endian::native == std::endian::little);

        class AntMeshSourceBuffer final : public std::streambuf
        {
        public:
            explicit AntMeshSourceBuffer(std::string_view source)
            {
                // The stream buffer only exposes a get area to the parser.
                if (!source.empty())
                {
                    auto* begin = const_cast<char*>(source.data());
                    setg(begin, begin, begin + source.size());
                }
            }
        };

        bool ReadToken(std::istream& input, std::string& outToken)
        {
            return static_cast<bool>(input >> outToken);
        }

        bool ParseUnsignedToken(std::string_view token, std::uint64_t& outValue)
        {
            if (token.empty() || token.front() == '-' || token.front() == '+')
            {
                return false;
            }

            const char* begin = token.data();
            const char* end = token.data() + token.size();
            const std::from_chars_result result = std::from_chars(begin, end, outValue);
            return result.ec == std::errc() && result.ptr == end;
        }

        bool ParseFiniteFloatToken(const std::string& token, double& outValue)
        {
            std::istringstream parser(token);
            parser >> outValue;
            if (!parser || !std::isfinite(outValue))
            {
                return false;
            }

            char trailing = '\0';
            return !(parser >> trailing);
        }

        AntMeshLoadResult Error(std::string message)
        {
            message += " ";
            message += AntMeshFormatHint;
            return AntMeshLoadResult::Failure(std::move(message));
        }

        bool SetSectionMaterial(StaticMeshSection& section, std::string_view reference)
        {
            if (reference.empty())
                return true;
            auto parsed = AssetReference::Parse(reference);
            if (!parsed || !parsed.GetValue().IsValid() ||
                (parsed.GetValue().GetTypeHint() != AssetType::Unknown &&
                    parsed.GetValue().GetTypeHint() != AssetType::Material))
                return false;
            section.m_Material = std::move(parsed.GetValue());
            return true;
        }

        static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559);
        static_assert(sizeof(MeshSkinVertex) == 24 && offsetof(MeshSkinVertex, m_Weights) == 8 &&
            std::is_trivially_copyable_v<MeshSkinVertex> && std::is_standard_layout_v<MeshSkinVertex>);

        template <class T>
        bool ReadRecord(std::istream& input, T& value)
        {
            static_assert(std::is_trivially_copyable_v<T>);
            return static_cast<bool>(input.read(reinterpret_cast<char*>(&value), sizeof(value)));
        }

        bool ReadBinaryName(std::istream& input, std::string& name)
        {
            std::uint32_t size = 0;
            if (!ReadRecord(input, size) || size > MaxBinaryMaterialBytes)
                return false;
            name.resize(size);
            return static_cast<bool>(input.read(name.data(), size));
        }

        // Version 5 extends the rigid prefix with one 4xuint16 + 4xfloat32
        // influence record per vertex. Transforms and keys retain full precision.
        bool ReadBinaryDeformation(std::istream& input, std::vector<MeshSkinVertex>& skin, MeshSkeleton& skeleton)
        {
            using namespace Ant::Math;
            std::uint32_t jointCount{}, clipCount{};
            if (!input.read(reinterpret_cast<char*>(skin.data()), skin.size() * sizeof(MeshSkinVertex)) ||
                !ReadRecord(input, jointCount) || jointCount == 0 || jointCount > MaxMeshJoints ||
                !ReadRecord(input, clipCount) || clipCount > MaxAntMeshSectionCount)
                return false;
            for (std::uint32_t i = 0; i < jointCount; ++i)
            {
                MeshJoint joint;
                std::int32_t parent{};
                std::array<double, 26> bind{};
                if (!ReadBinaryName(input, joint.m_Name) || !ReadRecord(input, parent) || !ReadRecord(input, bind) ||
                    !std::ranges::all_of(bind, [](double v) { return std::isfinite(v); }) ||
                    std::abs(Vector4(bind[3], bind[4], bind[5], bind[6]).Length() - 1) > .0001)
                    return false;
                joint.m_Parent = parent;
                joint.m_LocalBind = Transform(Vector3(bind[0], bind[1], bind[2]),
                    Quaternion(bind[3], bind[4], bind[5], bind[6]), Vector3(bind[7], bind[8], bind[9]));
                for (int row = 0; row < 4; ++row)
                    for (int column = 0; column < 4; ++column)
                        joint.m_InverseBind.Set(row, column, bind[10 + 4 * row + column]);
                skeleton.m_Joints.push_back(std::move(joint));
            }
            for (std::uint32_t i = 0; i < clipCount; ++i)
            {
                MeshAnimationClip clip;
                std::uint32_t tracks = 0;
                if (!ReadBinaryName(input, clip.m_Name) || !ReadRecord(input, clip.m_Duration) ||
                    !ReadRecord(input, tracks) || tracks == 0 || tracks > jointCount * 3u)
                    return false;
                for (std::uint32_t j = 0; j < tracks; ++j)
                {
                    std::array<std::uint32_t, 4> info{};
                    if (!ReadRecord(input, info) || info[0] >= jointCount || info[1] > 2 || info[2] > 1 ||
                        info[3] == 0 || info[3] > MaxAntMeshSectionCount)
                        return false;
                    MeshAnimationTrack track;
                    track.m_Joint = info[0];
                    track.m_Path = static_cast<MeshAnimationPath>(info[1]);
                    track.m_Interpolation = static_cast<MeshAnimationInterpolation>(info[2]);
                    for (std::uint32_t n = 0; n < info[3]; ++n)
                    {
                        std::array<double, 5> key{};
                        if (!ReadRecord(input, key))
                            return false;
                        track.m_Keys.push_back({key[0], Vector4(key[1], key[2], key[3], key[4])});
                    }
                    clip.m_Tracks.push_back(std::move(track));
                }
                skeleton.m_Clips.push_back(std::move(clip));
            }
            return true;
        }

        AntMeshLoadResult LoadBinaryMesh(std::istream& input, bool skinned)
        {
            using namespace Ant::Math;
            if (input.get() != '\n')
                return Error("Invalid binary mesh header.");
            std::array<std::uint32_t, 3> counts{};
            if (!input.read(reinterpret_cast<char*>(counts.data()), sizeof(counts)))
                return Error("Truncated binary mesh counts.");
            const auto [vertexCount, indexCount, sectionCount] = counts;
            if (vertexCount == 0 || vertexCount > MaxNativeMeshVertices || indexCount == 0 ||
                indexCount > MaxNativeMeshIndices || indexCount % 3 != 0 || sectionCount == 0 ||
                sectionCount > MaxAntMeshSectionCount || sectionCount > indexCount / 3)
                return Error("Invalid binary mesh counts.");

            using VertexValues = std::array<double, 12>;
            static_assert(sizeof(VertexValues) == AntMeshBinaryVertexBytes);
            std::array<VertexValues, 256> block;
            std::vector<StaticMeshVertex> vertices;
            vertices.reserve(vertexCount);
            while (vertices.size() < vertexCount)
            {
                const auto count = std::min(block.size(), vertexCount - vertices.size());
                if (!input.read(reinterpret_cast<char*>(block.data()), count * sizeof(VertexValues)))
                    return Error("Truncated binary vertex stream.");
                for (std::size_t row = 0; row < count; ++row)
                {
                    const auto& values = block[row];
                    vertices.push_back({Vector3(values[0], values[1], values[2]), Vector2(values[3], values[4]),
                        Vector3(values[5], values[6], values[7]), Vector4(values[8], values[9], values[10], values[11])});
                }
            }

            std::vector<std::uint32_t> indices(indexCount);
            if (!input.read(reinterpret_cast<char*>(indices.data()), sizeof(std::uint32_t) * indexCount))
                return Error("Truncated binary index stream.");

            std::vector<StaticMeshSection> sections;
            sections.reserve(sectionCount);
            for (std::uint32_t n = 0; n < sectionCount; ++n)
            {
                std::array<std::uint32_t, 3> record{};
                if (!input.read(reinterpret_cast<char*>(record.data()), sizeof(record)) || record[2] > MaxBinaryMaterialBytes)
                    return Error("Invalid binary material section.");
                StaticMeshSection section{record[0], record[1], {}};
                std::string reference(record[2], '\0');
                if (!input.read(reference.data(), reference.size()) || !SetSectionMaterial(section, reference))
                    return Error("Invalid binary section material reference.");
                sections.push_back(std::move(section));
            }
            std::vector<MeshSkinVertex> skin(skinned ? vertexCount : 0);
            MeshSkeleton skeleton;
            if (skinned && !ReadBinaryDeformation(input, skin, skeleton))
                return Error("Invalid or truncated binary deformation stream.");
            if (input.peek() != std::char_traits<char>::eof() || input.bad())
                return Error("Unexpected trailing binary mesh data.");
            StaticMeshAsset mesh(std::move(vertices), std::move(indices), std::move(sections),
                std::move(skin), std::move(skeleton));
            if (const auto validation = mesh.Validate(); !validation.IsValid())
                return Error(validation.GetErrorMessage());
            return AntMeshLoadResult::Success(std::move(mesh));
        }

        AntMeshLoadResult ReadExpectedToken(std::istream& input, const char* expected, const char* context)
        {
            std::string token;
            if (!ReadToken(input, token))
            {
                return Error(std::string("Unexpected end of file while reading ") + context + ".");
            }

            if (token != expected)
            {
                return Error(std::string("Expected '") + expected + "' while reading " + context + ", found '" + token + "'.");
            }

            return AntMeshLoadResult::Success(StaticMeshAsset());
        }

        bool ReadCount(std::istream& input, const char* label, std::size_t& outCount, std::string& outError,
            std::uint64_t limit = MaxAntMeshSectionCount)
        {
            std::string token;
            if (!ReadToken(input, token))
            {
                outError = std::string("Unexpected end of file while reading ") + label + " count.";
                return false;
            }

            std::uint64_t parsed = 0;
            if (!ParseUnsignedToken(token, parsed)
                || parsed > static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max())
                || parsed > limit)
            {
                outError = std::string("Invalid ") + label + " count '" + token + "'.";
                return false;
            }

            outCount = static_cast<std::size_t>(parsed);
            return true;
        }

        bool CheckIndexToken(std::string_view token, std::size_t indexPosition, std::uint32_t& outIndex, std::string& outError)
        {
            if (token.empty())
            {
                outError = "Unexpected end of file while reading index value.";
                return false;
            }

            std::uint64_t parsed = 0;
            if (!ParseUnsignedToken(token, parsed) || parsed > static_cast<std::uint64_t>(std::numeric_limits<std::uint32_t>::max()))
            {
                outError = "Invalid index value '" + std::string(token) + "' at index position " + std::to_string(indexPosition) + ".";
                return false;
            }

            outIndex = static_cast<std::uint32_t>(parsed);
            return true;
        }

        bool ReadIndexToken(std::istream& input, std::size_t position, std::uint32_t& index, std::string& error)
        {
            std::string token;
            ReadToken(input,token);
            return CheckIndexToken(token,position,index,error);
        }

        bool ReadVector3(
            std::istream& input,
            const char* label,
            std::size_t rowIndex,
            Ant::Math::Vector3& outValue,
            std::string& outError)
        {
            std::string token;
            double x = 0.0;
            double y = 0.0;
            double z = 0.0;

            for (double* component : { &x, &y, &z })
            {
                if (!ReadToken(input, token) || !ParseFiniteFloatToken(token, *component))
                {
                    outError = std::string("Invalid ") + label + " value at row " + std::to_string(rowIndex) + ".";
                    return false;
                }
            }

            outValue = Ant::Math::Vector3(x, y, z);
            return true;
        }

        bool ReadVector2(
            std::istream& input,
            const char* label,
            std::size_t rowIndex,
            Ant::Math::Vector2& outValue,
            std::string& outError)
        {
            std::string token;
            double x = 0.0;
            double y = 0.0;

            for (double* component : { &x, &y })
            {
                if (!ReadToken(input, token) || !ParseFiniteFloatToken(token, *component))
                {
                    outError = std::string("Invalid ") + label + " value at row " + std::to_string(rowIndex) + ".";
                    return false;
                }
            }

            outValue = Ant::Math::Vector2(x, y);
            return true;
        }

        // The file/byte overloads own their input. Buffer the numeric streams
        // there, retaining std::istream for quoted materials, skin, animation
        // and the final trailing-input check. Public stream callers may share
        // a cursor and must not have any extra bytes read on failure.
        class ProductionMeshBuffer final : public std::streambuf
        {
        public:
            explicit ProductionMeshBuffer(std::streambuf& source)
                : m_Source(source), m_Block(64 * 1024)
            {
                setg(m_Block.data(),m_Block.data(),m_Block.data());
            }

            std::string_view Token()
            {
                while (true)
                {
                    if (gptr()==egptr() && underflow()==traits_type::eof()) return {};
                    auto* p=gptr();
                    while (p!=egptr() && Space(*p)) ++p;
                    setg(eback(),p,egptr());
                    if (p!=egptr()) break;
                }
                const auto* start=gptr();
                auto* next=gptr();
                while (next!=egptr() && !Space(*next)) ++next;
                setg(eback(),next,egptr());
                if (next!=egptr()) return {start,static_cast<std::size_t>(next-start)};

                // A number can straddle any block boundary, including the
                // exponent sign and the last digit of an index.
                m_Tail.assign(start,static_cast<std::size_t>(next-start));
                while (underflow()!=traits_type::eof())
                {
                    auto* p=gptr();
                    while (p!=egptr() && !Space(*p)) ++p;
                    m_Tail.append(gptr(),static_cast<std::size_t>(p-gptr()));
                    setg(eback(),p,egptr());
                    if (p!=egptr()) break;
                }
                return m_Tail;
            }

            bool Index(std::size_t position, std::uint32_t& value, std::string& error)
            {
                auto* p = gptr();
                while (p != egptr() && Space(*p)) ++p;
                if (p != egptr())
                {
                    // Parse a complete decimal token directly. Preserve the
                    // existing boundary, overflow and diagnostic paths.
                    const auto result = std::from_chars(p, egptr(), value);
                    if (result.ec == std::errc{} && result.ptr != egptr() && Space(*result.ptr))
                    {
                        gbump(static_cast<int>(result.ptr - gptr()));
                        return true;
                    }
                }
                return CheckIndexToken(Token(), position, value, error);
            }

            // Copy complete rows a block at a time. ANTMESH permits arbitrary
            // whitespace, including numbers and separators spanning blocks.
            bool Words(std::size_t left,std::string& text)
            {
                text.clear();
                text.reserve(left*20);
                bool inWord=false;
                while(left)
                {
                    if(gptr()==egptr() && underflow()==traits_type::eof()) return false;
                    auto* p=gptr();
                    const auto* end=egptr();
#if defined(_M_X64) || defined(__SSE2__)
                    // Count token ends (non-space followed by space) without
                    // splitting long decimals or assuming a line format. Keep
                    // the last byte's state across both vector and file blocks.
                    // At most eight endings fit in 16 bytes, so the final token
                    // is always consumed by the exact scalar path below.
                    while (left > 8 && end - p >= 16)
                    {
                        const auto bytes = _mm_loadu_si128(reinterpret_cast<const __m128i*>(p));
                        const auto controls = _mm_and_si128(_mm_cmpgt_epi8(bytes, _mm_set1_epi8(8)),
                            _mm_cmpgt_epi8(_mm_set1_epi8(14), bytes));
                        const auto spaces = static_cast<unsigned>(_mm_movemask_epi8(
                            _mm_or_si128(controls, _mm_cmpeq_epi8(bytes, _mm_set1_epi8(' ')))));
                        const auto endings = spaces & ((~spaces << 1) | static_cast<unsigned>(inWord));
                        left -= static_cast<std::size_t>(std::popcount(endings));
                        inWord = (spaces & 0x8000u) == 0;
                        p += 16;
                    }
#endif
                    while(p!=end)
                    {
                        if(!inWord)
                        {
                            while(p!=end && Space(*p)) ++p;
                            if(p==end) break;
                        }
                        while(p!=end && !Space(*p)) ++p;
                        inWord=p==end;
                        if(!inWord && !--left) break;
                    }
                    text.append(gptr(),static_cast<std::size_t>(p-gptr()));
                    setg(eback(),p,egptr());
                }
                return true;
            }

            static bool ReadReal(std::string_view& token,double& component)
            {
                const auto* p=token.data();
                const auto* end=p+token.size();
                while(p!=end && Space(*p)) ++p;
                if(p!=end && *p=='+')
                {
                    ++p;
                    if(p!=end && *p=='-') return false;
                }
                if(p==end) return false;
                // Single digits are frequent in normals, tangents and UVs.
                // A decimal point, exponent or suffix still needs the full
                // converter. Apply the sign in floating point to preserve -0.
                const bool negative = *p == '-';
                const auto* digit = p + negative;
                if (digit != end && *digit >= '0' && *digit <= '9' &&
                    (digit + 1 == end || Space(digit[1])))
                {
                    component = static_cast<double>(*digit - '0');
                    if (negative) component = -component;
                    token.remove_prefix(static_cast<std::size_t>(digit + 1 - token.data()));
                    return true;
                }
                const auto parsed=std::from_chars(p,end,component,std::chars_format::general);
                if(parsed.ec!=std::errc{} || (parsed.ptr!=end && !Space(*parsed.ptr)) ||
                    !std::isfinite(component)) return false;
                token.remove_prefix(static_cast<std::size_t>(parsed.ptr-token.data()));
                return true;
            }

            bool Real(double& component)
            {
                auto token=Token();
                return !token.empty() && ReadReal(token,component);
            }

        private:
            static bool Space(char c) noexcept {return c==' ' || (c>='\t' && c<='\r');}
            int_type underflow() override
            {
                if (gptr()!=egptr()) return traits_type::to_int_type(*gptr());
                const auto count=m_Source.sgetn(m_Block.data(),static_cast<std::streamsize>(m_Block.size()));
                if (count<=0) return traits_type::eof();
                setg(m_Block.data(),m_Block.data(),m_Block.data()+count);
                return traits_type::to_int_type(*gptr());
            }
            std::streambuf& m_Source;
            std::vector<char> m_Block;
            std::string m_Tail;
        };

        constexpr std::size_t ComponentsPerVertex=12;

        StaticMeshVertex MakeVertex(const double* v)
        {
            using namespace Ant::Math;
            return {Vector3(v[0],v[1],v[2]),Vector2(v[3],v[4]),Vector3(v[5],v[6],v[7]),
                    Vector4(v[8],v[9],v[10],v[11])};
        }

        // The source is consumed in one place. Workers see only private text
        // and emit contiguous rows, which the caller appends in input order.
        // No pointers into a refillable stream buffer escape to the pool.
        struct VertexBatch
        {
            std::string characters;
            std::size_t rows=0;
            std::vector<StaticMeshVertex> output;
            std::future<bool> converted; // joined before its data is released

            bool Read(ProductionMeshBuffer& source,std::size_t count)
            {
                rows=count;
                return source.Words(count*ComponentsPerVertex,characters);
            }

            bool Convert()
            {
                output.clear();
                output.reserve(rows);
                std::string_view remaining=characters;
                for(std::size_t i=0;i<rows;++i)
                {
                    double vertex[ComponentsPerVertex];
                    for(auto& component:vertex)
                        if(!ProductionMeshBuffer::ReadReal(remaining,component)) return false;
                    output.push_back(MakeVertex(vertex));
                }
                return remaining.empty();
            }

            bool Collect(std::vector<StaticMeshVertex>& vertices)
            {
                if(!converted.valid()) return true;
                if(!converted.get()) return false;
                vertices.insert(vertices.end(),output.begin(),output.end());
                return true;
            }
        };

        bool ReadVertexBatches(ProductionMeshBuffer& input,std::size_t count,std::vector<StaticMeshVertex>& vertices)
        {
            constexpr std::size_t rows=4096;
            std::array<VertexBatch,4> batches;
            std::size_t next=0;
            while(count>0)
            {
                auto& batch=batches[next];
                const auto take=std::min(count,rows);
                if(!batch.Collect(vertices) || !batch.Read(input,take)) return false;
                batch.converted=std::async(std::launch::async|std::launch::deferred,&VertexBatch::Convert,&batch);
                count-=take;
                next=(next+1)%batches.size();
            }
            for(std::size_t i=0;i<batches.size();++i)
                if(!batches[(i+next)%batches.size()].Collect(vertices)) return false;
            return true;
        }

        AntMeshLoadResult LoadProductionMesh(std::istream& input,ProductionMeshBuffer* numeric=nullptr)
        {
            using namespace Ant::Math;
            auto readSection = [&input](const char* label, std::size_t& size,
                std::uint64_t limit = MaxAntMeshSectionCount)
            {
                std::string token;
                std::string error;
                return (input >> token) && token == label && ReadCount(input, label, size, error, limit);
            };
            std::size_t count = 0;
            if (!readSection("vertices", count, MaxNativeMeshVertices))
            {
                return Error("Invalid vertices section.");
            }
            std::vector<StaticMeshVertex> vertices;
            vertices.reserve(count);
            if(numeric && count>=16'384 && std::thread::hardware_concurrency()>=6)
            {
                if(!ReadVertexBatches(*numeric,count,vertices)) return Error("Invalid vertex stream.");
            }
            else
            {
                for(std::size_t index=0; index<count; ++index)
                {
                    double value[ComponentsPerVertex];
                    for(double& component:value)
                        if(numeric ? !numeric->Real(component) : !(input >> component))
                            return Error("Invalid vertex stream.");
                    vertices.push_back(MakeVertex(value));
                }
            }
            if (!readSection("indices", count, MaxNativeMeshIndices))
            {
                return Error("Invalid indices section.");
            }
            std::vector<std::uint32_t> indices;
            indices.reserve(count);
            for (std::size_t index = 0; index < count; ++index)
            {
                std::uint32_t value = 0;
                std::string error;
                if (!(numeric ? numeric->Index(index,value,error)
                              : ReadIndexToken(input,index,value,error)))
                {
                    return Error(error);
                }
                indices.push_back(value);
            }
            if (!readSection("sections", count) || count == 0)
            {
                return Error("Invalid material sections.");
            }
            std::vector<StaticMeshSection> sections;
            sections.reserve(count);
            for (std::size_t index = 0; index < count; ++index)
            {
                StaticMeshSection section;
                std::string reference;
                if (!(input >> section.m_FirstIndex >> section.m_IndexCount >> std::quoted(reference)))
                {
                    return Error("Invalid material section.");
                }
                if (!SetSectionMaterial(section, reference))
                    return Error("Invalid section material reference.");
                sections.push_back(std::move(section));
            }
            if (!readSection("skin", count) || (count != 0 && count != vertices.size()))
            {
                return Error("Invalid skin stream.");
            }
            std::vector<MeshSkinVertex> skin;
            skin.reserve(count);
            for (std::size_t index = 0; index < count; ++index)
            {
                MeshSkinVertex vertex;
                for (auto& joint : vertex.m_Joints)
                {
                    if (!(input >> joint))
                    {
                        return Error("Invalid vertex joint.");
                    }
                }
                for (float& weight : vertex.m_Weights)
                {
                    if (!(input >> weight))
                    {
                        return Error("Invalid vertex weight.");
                    }
                }
                skin.push_back(vertex);
            }
            if (!readSection("joints", count) || count > MaxMeshJoints)
            {
                return Error("Invalid joints section.");
            }
            MeshSkeleton skeleton;
            skeleton.m_Joints.reserve(count);
            for (std::size_t index = 0; index < count; ++index)
            {
                MeshJoint joint;
                double local[10];
                if (!(input >> std::quoted(joint.m_Name) >> joint.m_Parent))
                {
                    return Error("Invalid joint name or parent.");
                }
                for (double& component : local)
                {
                    if (!(input >> component) || !std::isfinite(component))
                    {
                        return Error("Invalid joint local transform.");
                    }
                }
                const Quaternion rotation(local[3], local[4], local[5], local[6]);
                if (std::abs(Vector4(local[3], local[4], local[5], local[6]).Length() - 1) > 0.0001)
                {
                    return Error("Invalid joint bind rotation.");
                }
                joint.m_LocalBind = Transform(Vector3(local[0], local[1], local[2]),
                    rotation, Vector3(local[7], local[8], local[9]));
                for (int row = 0; row < 4; ++row)
                {
                    for (int column = 0; column < 4; ++column)
                    {
                        double component = 0;
                        if (!(input >> component))
                        {
                            return Error("Invalid inverse bind matrix.");
                        }
                        joint.m_InverseBind.Set(row, column, component);
                    }
                }
                skeleton.m_Joints.push_back(std::move(joint));
            }
            if (!readSection("clips", count))
            {
                return Error("Invalid clips section.");
            }
            for (std::size_t clipIndex = 0; clipIndex < count; ++clipIndex)
            {
                MeshAnimationClip clip;
                std::size_t tracks = 0;
                std::string error;
                if (!(input >> std::quoted(clip.m_Name) >> clip.m_Duration) ||
                    !ReadCount(input, "tracks", tracks, error) || tracks > MaxMeshJoints * 3)
                {
                    return Error("Invalid animation clip header.");
                }
                for (std::size_t trackIndex = 0; trackIndex < tracks; ++trackIndex)
                {
                    MeshAnimationTrack track;
                    unsigned path = 0;
                    unsigned interpolation = 0;
                    std::size_t keys = 0;
                    if (!(input >> track.m_Joint >> path >> interpolation) || path > 2 || interpolation > 1 ||
                        !ReadCount(input, "keys", keys, error) || keys == 0)
                    {
                        return Error("Invalid animation track header.");
                    }
                    track.m_Path = static_cast<MeshAnimationPath>(path);
                    track.m_Interpolation = static_cast<MeshAnimationInterpolation>(interpolation);
                    for (std::size_t keyIndex = 0; keyIndex < keys; ++keyIndex)
                    {
                        double time = 0, x = 0, y = 0, z = 0, w = 0;
                        if (!(input >> time >> x >> y >> z >> w))
                        {
                            return Error("Invalid animation key stream.");
                        }
                        track.m_Keys.push_back({ time, Vector4(x, y, z, w) });
                    }
                    clip.m_Tracks.push_back(std::move(track));
                }
                skeleton.m_Clips.push_back(std::move(clip));
            }
            std::string token;
            if (!(input >> token) || token != "end" || (input >> token))
            {
                return Error("Invalid mesh end marker.");
            }
            StaticMeshAsset mesh(std::move(vertices), std::move(indices), std::move(sections),
                std::move(skin), std::move(skeleton));
            const auto validation = mesh.Validate();
            return validation.IsValid() ? AntMeshLoadResult::Success(std::move(mesh)) :
                Error(validation.GetErrorMessage());
        }
    }

    AntMeshLoadResult AntMeshLoadResult::Success(StaticMeshAsset asset)
    {
        AntMeshLoadResult result;
        result.m_Asset = std::move(asset);
        result.m_bValid = true;
        return result;
    }

    AntMeshLoadResult AntMeshLoadResult::Failure(std::string message)
    {
        AntMeshLoadResult result;
        result.m_ErrorMessage = std::move(message);
        return result;
    }

    bool AntMeshLoadResult::IsValid() const noexcept
    {
        return m_bValid;
    }

    const std::string& AntMeshLoadResult::GetErrorMessage() const noexcept
    {
        return m_ErrorMessage;
    }

    const StaticMeshAsset& AntMeshLoadResult::GetAsset() const
    {
        ANT_CHECKF(m_bValid, "Cannot access asset from a failed AntMeshLoadResult: {}", m_ErrorMessage);
        return m_Asset;
    }

    StaticMeshAsset AntMeshLoadResult::TakeAsset()
    {
        ANT_CHECK(m_bValid);
        m_bValid = false;
        return std::move(m_Asset);
    }

    static AntMeshLoadResult DecodeAntMesh(std::istream& input,bool buffered)
    {
        std::string token;
        if (!ReadToken(input, token))
        {
            return Error("Missing ANTMESH 1 header.");
        }

        if (token != "ANTMESH")
        {
            return Error("Missing ANTMESH 1 header.");
        }

        if (!ReadToken(input, token))
        {
            return Error("Missing ANTMESH version.");
        }

        int version = 0;
        if (token == "1")
        {
            version = 1;
        }
        else if (token == "2")
        {
            version = 2;
        }
        else if (token == "3")
        {
            if (buffered)
            {
                ProductionMeshBuffer window(*input.rdbuf());
                std::istream source(&window);
                source.imbue(std::locale::classic());
                return LoadProductionMesh(source,&window);
            }
            input.imbue(std::locale::classic());
            return LoadProductionMesh(input);
        }
        else if (token == "4" || token == "5")
        {
            return LoadBinaryMesh(input, token == "5");
        }
        else
        {
            return Error("Unsupported ANTMESH version '" + token + "'.");
        }

        AntMeshLoadResult sectionResult = ReadExpectedToken(input, "positions", "positions section");
        if (!sectionResult.IsValid())
        {
            return sectionResult;
        }

        std::size_t positionCount = 0;
        std::string parseError;
        if (!ReadCount(input, "positions", positionCount, parseError, MaxNativeMeshVertices))
        {
            return Error(parseError);
        }

        std::vector<StaticMeshVertex> vertices;
        vertices.reserve(positionCount);
        for (std::size_t positionIndex = 0; positionIndex < positionCount; ++positionIndex)
        {
            Ant::Math::Vector3 position;
            if (!ReadVector3(input, "position", positionIndex, position, parseError))
            {
                return Error(parseError);
            }

            vertices.push_back(StaticMeshVertex{ .m_Position = position });
        }

        if (version == 2)
        {
            sectionResult = ReadExpectedToken(input, "texcoords", "texcoords section");
            if (!sectionResult.IsValid())
            {
                return sectionResult;
            }

            std::size_t texcoordCount = 0;
            if (!ReadCount(input, "texcoords", texcoordCount, parseError, MaxNativeMeshVertices))
            {
                return Error(parseError);
            }
            if (texcoordCount != vertices.size())
            {
                return Error("ANTMESH 2 texcoord count must match positions count.");
            }

            for (std::size_t texcoordIndex = 0; texcoordIndex < texcoordCount; ++texcoordIndex)
            {
                Ant::Math::Vector2 uv;
                if (!ReadVector2(input, "texcoord", texcoordIndex, uv, parseError))
                {
                    return Error(parseError);
                }
                vertices[texcoordIndex].m_UV = uv;
            }

            sectionResult = ReadExpectedToken(input, "normals", "normals section");
            if (!sectionResult.IsValid())
            {
                return sectionResult;
            }

            std::size_t normalCount = 0;
            if (!ReadCount(input, "normals", normalCount, parseError, MaxNativeMeshVertices))
            {
                return Error(parseError);
            }
            if (normalCount != vertices.size())
            {
                return Error("ANTMESH 2 normal count must match positions count.");
            }

            for (std::size_t normalIndex = 0; normalIndex < normalCount; ++normalIndex)
            {
                Ant::Math::Vector3 normal;
                if (!ReadVector3(input, "normal", normalIndex, normal, parseError))
                {
                    return Error(parseError);
                }
                vertices[normalIndex].m_Normal = normal;
            }
        }

        sectionResult = ReadExpectedToken(input, "indices", "indices section");
        if (!sectionResult.IsValid())
        {
            return sectionResult;
        }

        std::size_t indexCount = 0;
        if (!ReadCount(input, "indices", indexCount, parseError, MaxNativeMeshIndices))
        {
            return Error(parseError);
        }

        std::vector<std::uint32_t> indices;
        indices.reserve(indexCount);
        for (std::size_t indexPosition = 0; indexPosition < indexCount; ++indexPosition)
        {
            std::uint32_t index = 0;
            if (!ReadIndexToken(input, indexPosition, index, parseError))
            {
                return Error(parseError);
            }

            indices.push_back(index);
        }

        sectionResult = ReadExpectedToken(input, "end", "end marker");
        if (!sectionResult.IsValid())
        {
            return sectionResult;
        }

        if (ReadToken(input, token))
        {
            return Error("Unexpected token after end marker: '" + token + "'.");
        }

        StaticMeshAsset mesh(std::move(vertices), std::move(indices));
        const MeshValidationResult validation = mesh.Validate();
        if (!validation.IsValid())
        {
            return Error(validation.GetErrorMessage());
        }

        return AntMeshLoadResult::Success(std::move(mesh));
    }

    AntMeshLoadResult LoadAntMesh(std::istream& input)
    {
        return DecodeAntMesh(input,false);
    }

    AntMeshLoadResult LoadAntMesh(const std::filesystem::path& path)
    {
        std::ifstream input(path, std::ios::binary);
        if (!input.is_open())
        {
            return AntMeshLoadResult::Failure("Could not open .antmesh file '" + path.string() + "'.");
        }

        return DecodeAntMesh(input,true);
    }

    AntMeshLoadResult LoadAntMeshBytes(std::string_view source)
    {
        AntMeshSourceBuffer buffer(source);
        std::istream input(&buffer);
        return DecodeAntMesh(input,true);
    }

    Ant::Result<std::string, std::string> SaveBinaryRigidAntMesh(const StaticMeshAsset& mesh)
    {
        if (!mesh.GetSkinVertices().empty() || mesh.GetSkeleton())
            return Ant::Result<std::string, std::string>::Failure("Binary ANTMESH requires a rigid static mesh.");
        return SaveCookedAntMesh(mesh);
    }

    Ant::Result<std::string, std::string> SaveCookedAntMesh(const StaticMeshAsset& mesh)
    {
        using Result = Ant::Result<std::string, std::string>;
        const auto validation = mesh.Validate();
        if (!validation.IsValid())
            return Result::Failure(validation.GetErrorMessage());
        const auto* skeleton = mesh.GetSkeleton();
        if (mesh.GetVertexCount() > MaxNativeMeshVertices || mesh.GetIndexCount() > MaxNativeMeshIndices ||
            mesh.GetSections().size() > MaxAntMeshSectionCount)
            return Result::Failure("Mesh exceeds native binary format limits.");

        // The file stores counts, contiguous vertex and index records, then section records and references.
        const std::array counts{static_cast<std::uint32_t>(mesh.GetVertexCount()),
            static_cast<std::uint32_t>(mesh.GetIndexCount()), static_cast<std::uint32_t>(mesh.GetSections().size())};
        std::uint64_t bytes = AntMeshBinaryHeader.size() + sizeof(counts) +
            static_cast<std::uint64_t>(AntMeshBinaryVertexBytes) * counts[0] + sizeof(std::uint32_t) * counts[1] +
            sizeof(std::array<std::uint32_t, 3>) * counts[2];
        std::vector<std::string> references;
        references.reserve(counts[2]);
        for (const auto& section : mesh.GetSections())
        {
            auto reference = section.m_Material.IsValid() ? section.m_Material.ToSerializedString() : std::string();
            if (reference.size() > MaxBinaryMaterialBytes)
                return Result::Failure("Mesh material reference exceeds native binary format limits.");
            bytes += reference.size();
            references.push_back(std::move(reference));
        }

        if (skeleton)
        {
            if (skeleton->m_Clips.size() > MaxAntMeshSectionCount)
                return Result::Failure("Too many binary mesh clips.");
            bytes += mesh.GetSkinVertices().size() * sizeof(MeshSkinVertex) + 8;
            for (const auto& joint : skeleton->m_Joints)
            {
                if (joint.m_Name.size() > MaxBinaryMaterialBytes)
                    return Result::Failure("Binary joint name is too long.");
                bytes += 8 + joint.m_Name.size() + 26 * sizeof(double);
            }
            for (const auto& clip : skeleton->m_Clips)
            {
                if (clip.m_Name.size() > MaxBinaryMaterialBytes)
                    return Result::Failure("Binary clip name is too long.");
                bytes += 16 + clip.m_Name.size();
                for (const auto& track : clip.m_Tracks)
                {
                    if (track.m_Keys.size() > MaxAntMeshSectionCount)
                        return Result::Failure("Too many binary animation keys.");
                    bytes += 16 + track.m_Keys.size() * 5 * sizeof(double);
                }
            }
        }
        std::string output(skeleton ? AntMeshSkinBinaryHeader : AntMeshBinaryHeader);
        if (bytes > output.max_size())
            return Result::Failure("Mesh exceeds the maximum native binary file size.");
        output.reserve(static_cast<std::size_t>(bytes));
        output.append(reinterpret_cast<const char*>(counts.data()), sizeof(counts));
        for (const auto& vertex : mesh.GetVertices())
        {
            const auto& p = vertex.m_Position;
            const auto& uv = vertex.m_UV;
            const auto& n = vertex.m_Normal;
            const auto& t = vertex.m_Tangent;
            const std::array values{p.X(), p.Y(), p.Z(), uv.X(), uv.Y(), n.X(), n.Y(), n.Z(), t.X(), t.Y(), t.Z(), t.W()};
            output.append(reinterpret_cast<const char*>(values.data()), sizeof(values));
        }
        output.append(reinterpret_cast<const char*>(mesh.GetIndices().data()), sizeof(std::uint32_t) * counts[1]);
        for (std::size_t i = 0; i < references.size(); ++i)
        {
            const auto& section = mesh.GetSections()[i];
            const std::array record{section.m_FirstIndex, section.m_IndexCount, static_cast<std::uint32_t>(references[i].size())};
            output.append(reinterpret_cast<const char*>(record.data()), sizeof(record));
            output.append(references[i]);
        }
        if (skeleton)
        {
            const auto record = [&](const auto& value) {
                output.append(reinterpret_cast<const char*>(&value), sizeof(value));
            };
            const auto name = [&](const std::string& text) {
                record(static_cast<std::uint32_t>(text.size()));
                output.append(text);
            };
            output.append(reinterpret_cast<const char*>(mesh.GetSkinVertices().data()),
                mesh.GetSkinVertices().size() * sizeof(MeshSkinVertex));
            record(static_cast<std::uint32_t>(skeleton->m_Joints.size()));
            record(static_cast<std::uint32_t>(skeleton->m_Clips.size()));
            for (const auto& joint : skeleton->m_Joints)
            {
                name(joint.m_Name);
                record(static_cast<std::int32_t>(joint.m_Parent));
                const auto& p = joint.m_LocalBind.GetPosition();
                const auto& r = joint.m_LocalBind.GetRotation();
                const auto& s = joint.m_LocalBind.GetScale();
                std::array<double, 26> bind{p.X(), p.Y(), p.Z(), r.X(), r.Y(), r.Z(), r.W(), s.X(), s.Y(), s.Z()};
                for (int row = 0; row < 4; ++row)
                    for (int column = 0; column < 4; ++column)
                        bind[10 + 4 * row + column] = joint.m_InverseBind.At(row, column);
                record(bind);
            }
            for (const auto& clip : skeleton->m_Clips)
            {
                name(clip.m_Name);
                record(clip.m_Duration);
                record(static_cast<std::uint32_t>(clip.m_Tracks.size()));
                for (const auto& track : clip.m_Tracks)
                {
                    record(std::array{track.m_Joint, static_cast<std::uint32_t>(track.m_Path),
                        static_cast<std::uint32_t>(track.m_Interpolation), static_cast<std::uint32_t>(track.m_Keys.size())});
                    for (const auto& key : track.m_Keys)
                    {
                        const auto& v = key.m_Value;
                        record(std::array{key.m_Time, v.X(), v.Y(), v.Z(), v.W()});
                    }
                }
            }
        }
        if (output.size() != bytes)
            return Result::Failure("Binary mesh size disagrees with record layout.");
        return Result::Success(std::move(output));
    }

    Ant::Result<std::string, std::string> SaveAntMesh(const StaticMeshAsset& mesh)
    {
        using Result = Ant::Result<std::string, std::string>;
        const auto validation = mesh.Validate();
        if (!validation.IsValid() || mesh.GetVertexCount() > MaxNativeMeshVertices ||
            mesh.GetIndexCount() > MaxNativeMeshIndices || mesh.GetSkinVertices().size() > MaxAntMeshSectionCount)
        {
            return Result::Failure(validation.IsValid() ? "Mesh exceeds native format limits." : validation.GetErrorMessage());
        }
        std::ostringstream output;
        output.imbue(std::locale::classic());
        output << std::setprecision(std::numeric_limits<double>::max_digits10);
        output << "ANTMESH 3\nvertices " << mesh.GetVertexCount() << '\n';
        const auto write3 = [&output](const auto& value)
        {
            output << value.X() << ' ' << value.Y() << ' ' << value.Z() << ' ';
        };
        for (const StaticMeshVertex& vertex : mesh.GetVertices())
        {
            write3(vertex.m_Position);
            output << vertex.m_UV.X() << ' ' << vertex.m_UV.Y() << ' ';
            write3(vertex.m_Normal);
            write3(vertex.m_Tangent);
            output << vertex.m_Tangent.W() << '\n';
        }
        output << "indices " << mesh.GetIndexCount() << '\n';
        for (const auto index : mesh.GetIndices())
        {
            output << index << '\n';
        }
        output << "sections " << mesh.GetSections().size() << '\n';
        for (const StaticMeshSection& section : mesh.GetSections())
        {
            output << section.m_FirstIndex << ' ' << section.m_IndexCount << ' ' <<
                std::quoted(section.m_Material.IsValid() ? section.m_Material.ToSerializedString() : std::string()) << '\n';
        }
        output << "skin " << mesh.GetSkinVertices().size() << '\n';
        for (const MeshSkinVertex& vertex : mesh.GetSkinVertices())
        {
            for (const auto joint : vertex.m_Joints)
            {
                output << joint << ' ';
            }
            for (std::size_t index = 0; index < vertex.m_Weights.size(); ++index)
            {
                output << vertex.m_Weights[index] << (index + 1 == vertex.m_Weights.size() ? '\n' : ' ');
            }
        }
        const MeshSkeleton* skeleton = mesh.GetSkeleton();
        output << "joints " << (skeleton == nullptr ? 0 : skeleton->m_Joints.size()) << '\n';
        if (skeleton != nullptr)
        {
            for (const MeshJoint& joint : skeleton->m_Joints)
            {
                output << std::quoted(joint.m_Name) << ' ' << joint.m_Parent << ' ';
                write3(joint.m_LocalBind.GetPosition());
                write3(joint.m_LocalBind.GetRotation());
                output << joint.m_LocalBind.GetRotation().W() << ' ';
                write3(joint.m_LocalBind.GetScale());
                for (int row = 0; row < 4; ++row)
                {
                    for (int column = 0; column < 4; ++column)
                    {
                        output << joint.m_InverseBind.At(row, column) << (row == 3 && column == 3 ? '\n' : ' ');
                    }
                }
            }
        }
        output << "clips " << (skeleton == nullptr ? 0 : skeleton->m_Clips.size()) << '\n';
        if (skeleton != nullptr)
        {
            for (const MeshAnimationClip& clip : skeleton->m_Clips)
            {
                output << std::quoted(clip.m_Name) << ' ' << clip.m_Duration << ' ' <<
                    clip.m_Tracks.size() << '\n';
                for (const MeshAnimationTrack& track : clip.m_Tracks)
                {
                    output << track.m_Joint << ' ' << static_cast<unsigned>(track.m_Path) << ' ' <<
                        static_cast<unsigned>(track.m_Interpolation) << ' ' << track.m_Keys.size() << '\n';
                    for (const MeshAnimationKey& key : track.m_Keys)
                    {
                        output << key.m_Time << ' ';
                        write3(key.m_Value);
                        output << key.m_Value.W() << '\n';
                    }
                }
            }
        }
        output << "end\n";
        return Result::Success(std::move(output).str());
    }
}
