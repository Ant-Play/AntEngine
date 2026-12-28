#pragma once

#include "AssetDocument.h"
#include "ContentImport.h"
#include "StaticMeshAsset.h"
#include "TextureAsset.h"

#include <map>
#include <optional>
#include <stdexcept>

namespace Ant::ContentImport::Detail
{
    using namespace Ant::Asset;

    struct SourceIdentity final
    {
        std::string m_Key;
        std::string m_Locator;
        std::string m_Name;
        std::string m_Fingerprint;
        bool m_bPersistent = false;
    };

    struct TranslatedMesh final
    {
        SourceIdentity m_Identity;
        std::vector<StaticMeshVertex> m_Vertices;
        std::vector<std::uint32_t> m_Indices;
        std::vector<StaticMeshSection> m_Sections;
        std::vector<std::optional<std::size_t>> m_SectionMaterials;
        std::vector<MeshSkinVertex> m_Skin;
        MeshSkeleton m_Skeleton;
        std::optional<bool> m_VirtualGeometry;
    };

    struct TextureBinding final
    {
        std::optional<std::size_t> m_Albedo;
        std::optional<std::size_t> m_Normal;
        std::optional<std::size_t> m_MetallicRoughness;
        std::optional<std::size_t> m_Occlusion;
        float m_OcclusionStrength = 1;
    };

    struct TranslatedMaterial final
    {
        SourceIdentity m_Identity;
        Ant::Serialization::MaterialAssetDocument m_Document;
        TextureBinding m_Textures;
    };

    struct TranslatedImage final
    {
        SourceIdentity m_Identity;
        TextureMip m_Base;
        std::optional<bool> m_VirtualTexture;
    };

    struct TranslatedContent final
    {
        std::vector<TranslatedMesh> m_Meshes;
        std::vector<TranslatedMaterial> m_Materials;
        std::map<std::size_t, TranslatedImage> m_Images;
    };

    class SourceFiles final
    {
      public:
        explicit SourceFiles(std::filesystem::path source);
        const std::string& Read(const std::filesystem::path& file);
        std::string ResolveUri(std::string_view uri);

        std::filesystem::path m_Source;
        std::vector<ImportSourceDependency> m_Dependencies;

      private:
        std::map<std::filesystem::path, std::string> m_Content;
    };

    [[nodiscard]] std::string PathText(const std::filesystem::path& path);
    [[nodiscard]] std::filesystem::path Utf8Path(std::string_view text);
    [[nodiscard]] std::string Digest(std::string_view bytes);
    [[nodiscard]] std::string LowerAscii(std::string value);
    [[noreturn]] void Fail(std::string message);

    [[nodiscard]] TranslatedContent TranslateGltf(SourceFiles& files, bool binary);
    [[nodiscard]] TextureMip DecodeSourceImage(std::string_view bytes, std::string_view mime);
    [[nodiscard]] TextureAsset BuildTexture(TextureMip base, TexturePixelFormat format,
                                            std::optional<float> coverageCutoff = {});
} // namespace Ant::ContentImport::Detail
