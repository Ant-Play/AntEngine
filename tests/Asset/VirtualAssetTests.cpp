#include "VirtualAssetFixture.h"

#include "AntMeshLoader.h"
#include "Misc/Guid.h"
#include "VirtualAsset.h"

#include <catch_amalgamated.hpp>

#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <span>
#include <sstream>

namespace
{
    using namespace Ant::Asset;
    using Point = std::array<float, 3>;
    using Edge = std::pair<Point, Point>;

    struct PageFile
    {
        std::filesystem::path m_Path = std::filesystem::current_path() /
            ("VirtualAssetTests-" + Ant::Guid::NewGuid().ToString() + ".antvpages");

        ~PageFile()
        {
            std::error_code ignored;
            std::filesystem::remove(m_Path, ignored);
        }

        void Write(std::string_view bytes)
        {
            std::ofstream file(m_Path, std::ios::binary);
            file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
            REQUIRE(file.good());
        }
    };

    std::set<Edge> Boundary(const VirtualGeometryLod& lod, std::string_view payload)
    {
        std::vector<Point> points(lod.m_VertexCount);
        const auto vertexBytes = VirtualVertexFloatCount * sizeof(float);
        for (std::size_t i = 0; i < points.size(); ++i)
            std::memcpy(points[i].data(), payload.data() + i * vertexBytes, sizeof(Point));
        std::map<Edge, unsigned> counts;
        for (std::size_t i = 0; i < lod.m_IndexCount; i += 3)
        {
            std::array<std::uint32_t, 3> tri{};
            std::memcpy(tri.data(), payload.data() + points.size() * vertexBytes + i * 4, sizeof(tri));
            for (std::size_t k = 0; k < 3; ++k)
            {
                const auto a = points.at(tri[k]);
                const auto b = points.at(tri[(k + 1) % 3]);
                ++counts[{std::min(a, b), std::max(a, b)}];
            }
        }
        std::set<Edge> edges;
        for (const auto& [edge, count] : counts)
            if (count == 1)
                edges.insert(edge);
        return edges;
    }

    std::set<Edge> Boundary(const StaticMeshAsset& mesh, std::span<const std::uint32_t> indices)
    {
        const auto point = [&](std::uint32_t vertex) {
            const auto& p = mesh.GetVertices().at(vertex).m_Position;
            return Point{static_cast<float>(p.X()), static_cast<float>(p.Y()), static_cast<float>(p.Z())};
        };
        std::map<Edge, unsigned> counts;
        for (std::size_t i = 0; i < indices.size(); i += 3)
            for (std::size_t k = 0; k < 3; ++k)
            {
                const auto a = point(indices[i + k]);
                const auto b = point(indices[i + (k + 1) % 3]);
                ++counts[{std::min(a, b), std::max(a, b)}];
            }
        std::set<Edge> edges;
        for (const auto& [edge, count] : counts)
            if (count == 1)
                edges.insert(edge);
        return edges;
    }
}

TEST_CASE("relief clusters preserve both diagonals, boundary samples and coverage", "[asset][virtual]")
{
    using Id = std::uint32_t;
    constexpr Id w = 64, h = 48;
    std::vector<StaticMeshVertex> vertices;
    std::vector<Id> indices;
    for (Id y = 0; y <= h; ++y)
        for (Id x = 0; x <= w; ++x)
        {
            vertices.push_back({{x / 64., y / 48., .0002 * ((x + y * 2) % 11)}, {x / 64., y / 48.}});
            if (x == w || y == h) continue;
            const Id a = y * (w+1) + x, b = a+1, d = a+w+1, c = d+1;
            if ((x+y) % 2) indices.insert(indices.end(), {a,b,c,a,c,d});
            else indices.insert(indices.end(), {a,b,d,b,c,d});
        }
    for (bool flip : {false,true})
    {
        if (flip)
            for (Id i = 0; i < indices.size(); i += 3) std::swap(indices[i+1],indices[i+2]);
        const StaticMeshAsset original(vertices,indices);
        REQUIRE(original.GetReliefCorners().has_value());
        const auto bytes = SaveAntMesh(original);
        REQUIRE(bytes);
        const auto cooked = BuildVirtualAsset(AssetType::StaticMesh, bytes.GetValue());
        REQUIRE(cooked);
        PageFile payload;
        payload.Write(cooked.GetValue().m_Pages);
        const auto parsed = LoadVirtualAssetIndex(AssetType::StaticMesh,cooked.GetValue().m_Index,payload.m_Path);
        REQUIRE(parsed);
        const auto& index = parsed.GetValue();
        REQUIRE(index.m_GeometryClusters.size() == 64);
        REQUIRE(index.m_GeometryGroups.size() == 21);
        CHECK(index.m_DetailTriangles == 2*w*h);
        CHECK(index.m_MaxResidentError >= .00199f);
        for (const auto& cluster : index.m_GeometryClusters)
        {
            const auto& low = cluster.m_Lods.front();
            const auto& high = cluster.m_Lods.back();
            const auto lowPage = index.ReadPage(low.m_Page), highPage = index.ReadPage(high.m_Page);
            REQUIRE(lowPage);
            REQUIRE(highPage);
            CHECK(low.m_IndexCount == 3*28);
            CHECK(high.m_IndexCount == 3*96);
            CHECK(Boundary(low,lowPage.GetValue()) == Boundary(high,highPage.GetValue()));
        }
        const auto fallback = LoadAntMeshBytes(cooked.GetValue().m_Fallback);
        REQUIRE(fallback.IsValid());
        REQUIRE(fallback.GetAsset().GetReliefCorners().has_value());
        const auto& root = index.m_GeometryGroups.back();
        const auto top = std::span(index.m_GeometryGroupIndices).subspan(root.m_FirstIndex,root.m_IndexCount);
        CHECK(Boundary(original,indices) == Boundary(fallback.GetAsset(),top));
        auto corrupt = fallback.GetAsset().GetIndices();
        corrupt[2] = corrupt[1];
        CHECK_FALSE(StaticMeshAsset(fallback.GetAsset().GetVertices(),corrupt).GetReliefCorners().has_value());
    }
    auto hole = indices;
    hole.resize(hole.size()-3);
    CHECK_FALSE(StaticMeshAsset(vertices,hole).GetReliefCorners().has_value());
    auto duplicate = indices;
    std::copy_n(indices.begin(),3,duplicate.begin()+3);
    CHECK_FALSE(StaticMeshAsset(vertices,duplicate).GetReliefCorners().has_value());
    const std::vector<StaticMeshVertex> narrow(vertices.begin(), vertices.begin() + (w+1)*25);
    const std::vector<Id> narrowIndices(indices.begin(), indices.begin() + w*24*6);
    CHECK_FALSE(StaticMeshAsset(narrow,narrowIndices).GetReliefCorners().has_value());
    vertices.front().m_Position = {0,0,.05};
    CHECK_FALSE(StaticMeshAsset(vertices,indices).GetReliefCorners().has_value());
}

TEST_CASE("virtual texture bakes wrapped borders and verifies independent ranges", "[asset][virtual]")
{
    const auto source = Ant::Tests::PatternMip(260, 130, 250, 10);
    const TextureAsset texture(TexturePixelFormat::R8G8B8A8Srgb, {source});
    auto cooked = BuildVirtualAsset(AssetType::Texture, SaveAntTexture(texture));
    REQUIRE(cooked);
    PageFile payload;
    payload.Write(cooked.GetValue().m_Pages);
    const auto read = LoadVirtualAssetIndex(AssetType::Texture, cooked.GetValue().m_Index, payload.m_Path);
    REQUIRE(read);
    const auto& index = read.GetValue();
    REQUIRE(index.m_TextureMips.size() == 3);
    const auto tail = LoadAntTexture(cooked.GetValue().m_Fallback);
    REQUIRE(tail);
    CHECK(tail.GetValue().GetWidth() == 32);
    CHECK(tail.GetValue().GetHeight() == 16);
    CHECK(tail.GetValue().GetMips().back().m_Width == 1);

    const auto first = index.ReadPage(0);
    const auto second = index.ReadPage(1);
    REQUIRE(first);
    REQUIRE(second);
    const auto texel = [](const std::string& data, std::size_t x, std::size_t y) {
        return std::string_view(data).substr((y * VirtualTileExtent + x) * 4, 4);
    };
    const auto wrapped = std::string_view(reinterpret_cast<const char*>(source.m_Pixels.data()), source.m_Pixels.size());
    CHECK(texel(first.GetValue(), 0, 0) == wrapped.substr(4ull * (126 * 260 + 256), 4));
    for (std::uint32_t x = 0; x < 2 * VirtualTileBorder; ++x)
        CHECK(texel(first.GetValue(), VirtualTileSize + x, 20) == texel(second.GetValue(), x, 20));

    auto altered = cooked.GetValue().m_Pages;
    altered[VirtualTileBytes + 1] ^= 1;
    payload.Write(altered);
    CHECK(index.ReadPage(0));
    CHECK_FALSE(index.ReadPage(1));
    CHECK(index.ReadPage(2));
    // The worker keeps a single handle for pages from this payload in one
    // batch. An invalid request or a damaged sibling must not poison it.
    std::istringstream batch(altered, std::ios::binary);
    CHECK_FALSE(index.ReadPage(1, batch));
    CHECK(index.ReadPage(2, batch));
    CHECK_FALSE(index.ReadPage(static_cast<std::uint32_t>(index.m_Pages.size()), batch));
    batch.setstate(std::ios::failbit);
    REQUIRE(index.ReadPage(0, batch));
    CHECK(index.ReadPage(0, batch).GetValue() == first.GetValue());
    CHECK_FALSE(LoadVirtualAssetIndex(AssetType::Texture,
        std::string_view(cooked.GetValue().m_Index).substr(0, 29), payload.m_Path));
}

TEST_CASE("Editor texture previews read a bounded mip and validate the entire layout", "[Asset][Texture]")
{
    struct Counted : std::stringbuf
    {
        using std::stringbuf::stringbuf;
        std::streamsize bytes=0;
        std::streamsize xsgetn(char* dst,std::streamsize count) override
        {
            bytes+=count;
            return std::stringbuf::xsgetn(dst,count);
        }
    };
    std::vector<TextureMip> mips;
    for(unsigned edge=1024;edge>=16;edge/=2)
    {
        const auto height=edge/2;
        const auto pitch=edge*4+4;
        mips.push_back({edge,height,pitch,std::vector<std::uint8_t>(height*pitch,std::uint8_t(mips.size()+2))});
    }
    const auto original=SaveAntTexture(TextureAsset(TexturePixelFormat::R8G8B8A8Srgb,mips));
    Counted storage(original,std::ios::in|std::ios::binary);
    std::istream stream(&storage);
    TexturePreviewSource info;
    const auto selected=ReadAntTexturePreview(stream,125,mips[3].m_Pixels.size(),&info);
    CHECK(info.m_Width==1024);
    CHECK(info.m_Height==512);
    CHECK(info.m_Levels==mips.size());
    CHECK(info.m_PreviewLevel==3);
    REQUIRE(selected);
    CHECK(selected.GetValue().GetFormat()==TexturePixelFormat::R8G8B8A8Srgb);
    CHECK(selected.GetValue().GetWidth()==128);
    CHECK(selected.GetValue().GetHeight()==64);
    REQUIRE(selected.GetValue().GetMips().size()==1);
    CHECK(selected.GetValue().GetPixels()==mips[3].m_Pixels);
    CHECK(storage.bytes<=std::streamsize(mips[3].m_Pixels.size()+128));
    CHECK_FALSE(ReadAntTexturePreview(stream,125,mips[3].m_Pixels.size()-1));
    CHECK_FALSE(ReadAntTexturePreview(stream,0,4096));
    const auto full=ReadAntTextureFile(stream,"all levels");
    REQUIRE(full);
    CHECK(SaveAntTexture(full.GetValue())==original);

    auto reject=[](const char* label,const std::string& text){
        CAPTURE(label);
        std::istringstream all(text),one(text);
        CHECK_FALSE(ReadAntTexturePreview(one,125,8192*1024));
        CHECK_FALSE(ReadAntTextureFile(all));
        CHECK_FALSE(LoadAntTexture(text));
    };
    reject("truncated",original.substr(0,original.size()-1));
    reject("trailing",original+"junk");
    auto malformed=original;
    malformed[17]=1; // The four padding bytes fit one more RGBA8 pixel.
    REQUIRE(LoadAntTexture(malformed));
    malformed[17]=2; // Now the row would overrun its pitch.
    reject("too wide",malformed);
    malformed=original;
    malformed[17+12+mips[0].m_Pixels.size()+4]=1;
    reject("wrong height",malformed);
    malformed=original;
    std::fill_n(malformed.begin()+25,4,'\xff');
    reject("pitch",malformed);
}

TEST_CASE("ANTTEX 2 preserves HDR half values, row padding and authored mips without building RGBA8 pages",
    "[Asset][Texture][HdrEnvironment]")
{
    const std::vector<std::uint8_t> first{0, 0x44, 0, 0x3c, 0, 0x38, 0, 0x3c};
    TextureMip finest{2, 1, 20, first};
    finest.m_Pixels.insert(finest.m_Pixels.end(), first.begin(), first.end());
    finest.m_Pixels.resize(20, 0xff);
    const TextureMip last{1, 1, 8, first};
    const TextureAsset source(TexturePixelFormat::R16G16B16A16Float, {finest, last});
    const auto encoded = SaveAntTexture(source);
    REQUIRE(encoded.starts_with("ANTTEX 2\n"));
    CHECK(static_cast<unsigned char>(encoded[9]) == 2);
    auto decoded = LoadAntTexture(encoded);
    REQUIRE(decoded);
    CHECK(decoded.GetValue().GetFormat() == TexturePixelFormat::R16G16B16A16Float);
    CHECK(decoded.GetValue().GetBytesPerPixel() == 8);
    REQUIRE(decoded.GetValue().GetMips().size() == 2);
    CHECK(decoded.GetValue().GetMips()[0].m_RowPitchInBytes == 20);
    CHECK(decoded.GetValue().GetMips()[0].m_Pixels == finest.m_Pixels);
    CHECK(decoded.GetValue().GetMips()[1].m_Pixels == last.m_Pixels);

    auto nonFinite = encoded;
    nonFinite[9 + 8 + 12 + 1] = '\x7c';
    CHECK_FALSE(LoadAntTexture(nonFinite));
    std::istringstream input(encoded),invalid(nonFinite);
    const auto small=ReadAntTexturePreview(input,1,8);
    REQUIRE(small);
    CHECK(small.GetValue().GetPixels()==last.m_Pixels);
    CHECK_FALSE(ReadAntTextureFile(invalid));
    CHECK_FALSE(ReadAntTexturePreview(invalid,2,1024));
    CHECK_FALSE(LoadAntTexture(std::string_view(encoded).substr(0, encoded.size() - 1)));
    const auto virtualPages = BuildVirtualAsset(AssetType::Texture, encoded);
    REQUIRE_FALSE(virtualPages);
    CHECK(virtualPages.GetError().find("RGBA8") != std::string::npos);
}

TEST_CASE("virtual geometry tiers retain exact partition edges and source detail", "[asset][virtual]")
{
    const auto mesh = Ant::Tests::VirtualGrid();
    const auto source = SaveAntMesh(mesh);
    REQUIRE(source);
    const auto cooked = BuildVirtualAsset(AssetType::StaticMesh, source.GetValue());
    REQUIRE(cooked);
    PageFile payload;
    payload.Write(cooked.GetValue().m_Pages);
    const auto read = LoadVirtualAssetIndex(AssetType::StaticMesh, cooked.GetValue().m_Index, payload.m_Path);
    REQUIRE(read);
    REQUIRE(read.GetValue().m_GeometryClusters.size() > 1);
    std::uint64_t fullIndices = 0;
    std::uint64_t coarseIndices = 0;
    for (const auto& cluster : read.GetValue().m_GeometryClusters)
    {
        const auto& full = cluster.m_Lods.back();
        const auto& coarse = cluster.m_Lods.front();
        fullIndices += full.m_IndexCount;
        coarseIndices += coarse.m_IndexCount;
        REQUIRE(full.m_Error == 0.0f);
        const auto fullPage = read.GetValue().ReadPage(full.m_Page);
        REQUIRE(fullPage);
        const auto boundary = Boundary(full, fullPage.GetValue());
        for (const auto& level : cluster.m_Lods)
        {
            const auto bytes = read.GetValue().ReadPage(level.m_Page);
            REQUIRE(bytes);
            CHECK(Boundary(level, bytes.GetValue()) == boundary);
        }
    }
    CHECK(fullIndices == mesh.GetIndexCount());
    CHECK(coarseIndices < fullIndices * 3 / 4);
    std::istringstream fallback(cooked.GetValue().m_Fallback);
    const auto fallbackMesh = LoadAntMesh(fallback);
    REQUIRE(fallbackMesh.IsValid());
    CHECK(fallbackMesh.GetAsset().GetIndexCount() == coarseIndices);

    const auto& geometry = read.GetValue();
    REQUIRE_FALSE(geometry.m_GeometryGroups.empty());
    std::size_t firstFallbackIndex = 0;
    std::size_t child = 0;
    for (const auto& group : geometry.m_GeometryGroups)
    {
        while (child < group.m_FirstCluster)
            firstFallbackIndex += geometry.m_GeometryClusters[child++].m_Lods.front().m_IndexCount;
        auto endFallbackIndex = firstFallbackIndex;
        while (child < group.m_FirstCluster + group.m_ClusterCount)
            endFallbackIndex += geometry.m_GeometryClusters[child++].m_Lods.front().m_IndexCount;
        const auto& fallbackAsset = fallbackMesh.GetAsset();
        const auto ordinary = std::span(fallbackAsset.GetIndices()).subspan(firstFallbackIndex,
            endFallbackIndex - firstFallbackIndex);
        const auto proxy = std::span(geometry.m_GeometryGroupIndices).subspan(group.m_FirstIndex, group.m_IndexCount);
        CHECK(proxy.size() < ordinary.size());
        CHECK(Boundary(fallbackAsset, proxy) == Boundary(fallbackAsset, ordinary));
        firstFallbackIndex = endFallbackIndex;
    }

    auto badGroup = cooked.GetValue().m_Index;
    std::fill(badGroup.end() - 4, badGroup.end(), '\xff');
    CHECK_FALSE(LoadVirtualAssetIndex(AssetType::StaticMesh, badGroup, payload.m_Path));

    auto legacyIndex = cooked.GetValue().m_Index;
    legacyIndex[10] = '2';
    const auto legacyGroups = LoadVirtualAssetIndex(AssetType::StaticMesh, legacyIndex, payload.m_Path);
    REQUIRE(legacyGroups);
    CHECK(legacyGroups.GetValue().m_GeometryGroups.size() == geometry.m_GeometryGroups.size());
    legacyIndex[10] = '1';
    legacyIndex.resize(legacyIndex.size() - 4 - 20 * geometry.m_GeometryGroups.size() -
        4 * geometry.m_GeometryGroupIndices.size());
    const auto legacyLeaves = LoadVirtualAssetIndex(AssetType::StaticMesh, legacyIndex, payload.m_Path);
    REQUIRE(legacyLeaves);
    CHECK(legacyLeaves.GetValue().m_GeometryClusters.size() == geometry.m_GeometryClusters.size());
    CHECK(legacyLeaves.GetValue().m_GeometryGroups.empty());
}

TEST_CASE("virtual geometry parents reduce the child cut and maintain each exterior boundary", "[asset][virtual]")
{
    const auto mesh = Ant::Tests::VirtualGrid(96);
    const auto source = SaveAntMesh(mesh);
    REQUIRE(source);
    const auto cooked = BuildVirtualAsset(AssetType::StaticMesh, source.GetValue());
    REQUIRE(cooked);
    REQUIRE(cooked.GetValue().m_Index.starts_with("ANTVIRTUAL3\n"));
    const auto parsed = LoadVirtualAssetIndex(AssetType::StaticMesh, cooked.GetValue().m_Index, {});
    REQUIRE(parsed);
    const auto fallback = LoadAntMeshBytes(cooked.GetValue().m_Fallback);
    REQUIRE(fallback.IsValid());
    const auto& index = parsed.GetValue();
    REQUIRE(std::ranges::any_of(index.m_GeometryGroups, [](const auto& group) { return group.m_Level > 1; }));
    std::vector<std::size_t> firstIndices{0};
    for (const auto& cluster : index.m_GeometryClusters)
        firstIndices.push_back(firstIndices.back() + cluster.m_Lods.front().m_IndexCount);
    for (const auto& group : index.m_GeometryGroups)
    {
        const auto first = firstIndices[group.m_FirstCluster];
        const auto end = firstIndices[group.m_FirstCluster + group.m_ClusterCount];
        const auto original = std::span(fallback.GetAsset().GetIndices()).subspan(first, end - first);
        const auto proxy = std::span(index.m_GeometryGroupIndices).subspan(group.m_FirstIndex, group.m_IndexCount);
        CHECK(Boundary(fallback.GetAsset(), proxy) == Boundary(fallback.GetAsset(), original));
    }
}
