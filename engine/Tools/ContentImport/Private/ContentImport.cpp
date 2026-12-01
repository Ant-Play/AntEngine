#include "ImportInternals.h"

#include "AntMeshLoader.h"
#include "AssetMetadata.h"
#include "AssetSerializer.h"
#include "IO/AtomicFileWriter.h"
#include "Serialization/Json.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <limits>
#include <set>
#include <system_error>
#include <utility>

namespace Ant::ContentImport::Detail
{
    namespace fs = std::filesystem;

    std::string PathText(const fs::path& path)
    {
        const auto encoded = path.generic_u8string();
        return std::string(encoded.begin(), encoded.end());
    }

    fs::path Utf8Path(std::string_view text)
    {
        return fs::path(std::u8string(text.begin(), text.end()));
    }

    std::string Digest(std::string_view bytes)
    {
        return Ant::IO::AtomicFileWriter::ComputeFingerprint(bytes).ToHexString();
    }

    std::string LowerAscii(std::string value)
    {
        for (auto& character : value)
        {
            if (character >= 'A' && character <= 'Z')
            {
                character = static_cast<char>(character - 'A' + 'a');
            }
        }
        return value;
    }

    void Fail(std::string message)
    {
        throw std::runtime_error(std::move(message));
    }

    namespace
    {
        constexpr std::size_t MaxSourceSize = 512u * 1024u * 1024u;

        bool IsWithin(const fs::path& root, const fs::path& candidate)
        {
            const auto relative = candidate.lexically_relative(root);
            return !relative.empty() && !relative.is_absolute() && *relative.begin() != "..";
        }

        std::string ReadBytes(const fs::path& path)
        {
            const auto size = fs::file_size(path);
            if (size > MaxSourceSize)
            {
                Fail("Source or metadata exceeds the import size limit: " + PathText(path));
            }
            std::ifstream input(path, std::ios::binary);
            std::string result(static_cast<std::size_t>(size), '\0');
            if (!input || !input.read(result.data(), static_cast<std::streamsize>(size)) ||
                input.peek() != std::char_traits<char>::eof() || input.bad())
            {
                Fail("Could not read a complete file snapshot: " + PathText(path));
            }
            return result;
        }

        int HexValue(char value)
        {
            if (value >= '0' && value <= '9')
                return value - '0';
            if (value >= 'a' && value <= 'f')
                return value - 'a' + 10;
            if (value >= 'A' && value <= 'F')
                return value - 'A' + 10;
            return -1;
        }

        std::string DecodeRelativeUri(std::string_view uri)
        {
            std::string decoded;
            for (std::size_t index = 0; index < uri.size(); ++index)
            {
                const char value = uri[index];
                if (value != '%')
                {
                    if (value == '#' || value == '?')
                    {
                        Fail("Query and fragment are unsupported in glTF file URI.");
                    }
                    decoded.push_back(value);
                    continue;
                }
                if (uri.size() - index < 3)
                {
                    Fail("Truncated URI escape in glTF.");
                }
                const int high = HexValue(uri[index + 1]);
                const int low = HexValue(uri[index + 2]);
                if (high < 0 || low < 0)
                {
                    Fail("Invalid URI escape in glTF.");
                }
                decoded.push_back(static_cast<char>((high << 4) | low));
                index += 2;
            }
            if (decoded.empty() || decoded.find(':') != std::string::npos ||
                decoded.find('\\') != std::string::npos ||
                std::any_of(decoded.begin(), decoded.end(),
                            [](unsigned char value) { return value < 32; }))
            {
                Fail("glTF external URI must denote a relative local file.");
            }
            return decoded;
        }

        std::string DecodeBase64(std::string_view uri)
        {
            constexpr std::string_view Prefixes[] = {"data:application/octet-stream;base64,",
                                                     "data:application/gltf-buffer;base64,",
                                                     "data:image/png;base64,"};
            for (const auto prefix : Prefixes)
            {
                if (uri.starts_with(prefix))
                {
                    uri.remove_prefix(prefix.size());
                    constexpr std::string_view alphabet =
                        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
                    if (uri.empty() || uri.size() % 4 != 0)
                    {
                        Fail("Invalid base64 length in glTF.");
                    }
                    std::string bytes;
                    bytes.reserve(uri.size() / 4 * 3);
                    for (std::size_t index = 0; index < uri.size(); index += 4)
                    {
                        unsigned value = 0;
                        unsigned padding = 0;
                        for (std::size_t digit = 0; digit < 4; ++digit)
                        {
                            const auto character = uri[index + digit];
                            value <<= 6;
                            if (character == '=' && index + 4 == uri.size() && digit >= 2)
                            {
                                ++padding;
                            }
                            else
                            {
                                const auto decoded = alphabet.find(character);
                                if (decoded == std::string_view::npos || padding > 0)
                                {
                                    Fail("Invalid base64 character or padding in glTF.");
                                }
                                value |= static_cast<unsigned>(decoded);
                            }
                        }
                        if ((padding == 1 && (value & 0xffu) != 0) ||
                            (padding == 2 && (value & 0xffffu) != 0))
                        {
                            Fail("Invalid base64 padding bits in glTF.");
                        }
                        for (unsigned byte = 0; byte < 3 - padding; ++byte)
                        {
                            bytes.push_back(static_cast<char>((value >> (16 - byte * 8)) & 0xffu));
                        }
                    }
                    return bytes;
                }
            }
            Fail("Unsupported data URI media type or encoding in glTF.");
        }
    } // namespace

    SourceFiles::SourceFiles(fs::path source) : m_Source(fs::canonical(source)) {}

    const std::string& SourceFiles::Read(const fs::path& file)
    {
        if (!fs::is_regular_file(file))
        {
            Fail("Import input is not a regular file: " + PathText(file));
        }
        if (const auto saved = m_Content.find(file); saved != m_Content.end())
        {
            return saved->second;
        }
        auto content = ReadBytes(file);
        m_Dependencies.push_back({file, Digest(content)});
        return m_Content.emplace(file, std::move(content)).first->second;
    }

    std::string SourceFiles::ResolveUri(std::string_view uri)
    {
        if (uri.starts_with("data:"))
        {
            return DecodeBase64(uri);
        }
        const auto relative = Utf8Path(DecodeRelativeUri(uri));
        if (relative.has_root_path() ||
            std::find(relative.begin(), relative.end(), fs::path("..")) != relative.end())
        {
            Fail("glTF URI leaves the source directory.");
        }
        const auto path = fs::canonical(m_Source.parent_path() / relative);
        if (!IsWithin(m_Source.parent_path(), path))
        {
            Fail("glTF URI resolves outside the source directory.");
        }
        return Read(path);
    }
} // namespace Ant::ContentImport::Detail

namespace Ant::ContentImport
{
    namespace
    {
        using namespace Detail;
        using namespace Ant::Asset;
        using Ant::Json::Value;
        using Ant::Json::ValueType;
        namespace fs = std::filesystem;

        constexpr const char* ManifestName = "import.antimport.json";
        constexpr std::size_t NewIdentity = std::numeric_limits<std::size_t>::max();

        struct Product final
        {
            SourceIdentity m_Identity;
            ImportedAsset m_Asset;
            std::string m_Content;
            std::vector<AssetReference> m_Dependencies;
            std::string m_Settings;
            std::map<std::string, std::string> m_UserTags;
        };

        struct MaterialProducts final
        {
            std::size_t m_Product = NewIdentity;
            std::optional<std::size_t> m_Albedo;
            std::optional<std::size_t> m_Normal;
            std::optional<std::size_t> m_Orm;
        };

        struct Plan final
        {
            std::vector<Product> m_Products;
            std::vector<MaterialProducts> m_Materials;
            std::vector<std::size_t> m_Meshes;
        };

        const char* Extension(AssetType type)
        {
            switch (type)
            {
            case AssetType::StaticMesh:
                return ".antmesh";
            case AssetType::Material:
                return ".antmat";
            case AssetType::Texture:
                return ".anttex";
            default:
                Fail("Invalid managed import asset type.");
            }
        }

        std::size_t AddProduct(Plan& plan, SourceIdentity identity, AssetType type,
                               std::string content = {}, std::string settings = {})
        {
            ImportedAsset asset;
            asset.m_Key = identity.m_Key;
            asset.m_Locator = identity.m_Locator;
            asset.m_DisplayName = identity.m_Name;
            asset.m_Type = type;
            plan.m_Products.push_back({std::move(identity),
                                       std::move(asset),
                                       std::move(content),
                                       {},
                                       std::move(settings)});
            return plan.m_Products.size() - 1;
        }

        SourceIdentity TextureIdentity(SourceIdentity source, std::string prefix)
        {
            source.m_Locator = prefix + source.m_Locator.substr(source.m_Locator.find(':') + 1);
            source.m_Key = source.m_bPersistent
                               ? prefix + source.m_Key.substr(source.m_Key.find(':') + 1)
                               : "locator:" + source.m_Locator;
            return source;
        }

        std::string EncodePixels(TextureMip base, bool bSrgb)
        {
            return SaveAntTexture(
                BuildTexture(std::move(base), bSrgb ? TexturePixelFormat::R8G8B8A8Srgb
                                                    : TexturePixelFormat::R8G8B8A8Unorm));
        }

        std::optional<std::size_t> AddTexture(
            Plan& plan, const TranslatedContent& content,
            std::map<std::pair<std::size_t, bool>, std::size_t>& textures,
            std::optional<std::size_t> index, bool bSrgb)
        {
            if (!index)
            {
                return {};
            }
            const auto key = std::pair{*index, bSrgb};
            if (const auto found = textures.find(key); found != textures.end())
            {
                return found->second;
            }
            const auto& image = content.m_Images.at(*index);
            auto identity =
                TextureIdentity(image.m_Identity, bSrgb ? "texture:srgb:" : "texture:linear:");
            const auto product =
                AddProduct(plan, std::move(identity), AssetType::Texture,
                           EncodePixels(image.m_Base, bSrgb), bSrgb ? "sRGB" : "Linear");
            textures.emplace(key, product);
            return product;
        }

        TextureMip PackOrm(const TextureBinding& binding, const TranslatedContent& content)
        {
            const TextureMip* metallic =
                binding.m_MetallicRoughness
                    ? &content.m_Images.at(*binding.m_MetallicRoughness).m_Base
                    : nullptr;
            const TextureMip* occlusion =
                binding.m_Occlusion ? &content.m_Images.at(*binding.m_Occlusion).m_Base : nullptr;
            if (metallic && occlusion &&
                (metallic->m_Width != occlusion->m_Width ||
                 metallic->m_Height != occlusion->m_Height))
            {
                Fail("Metallic-roughness and occlusion images must have matching dimensions for "
                     "ORM packing.");
            }
            TextureMip result = metallic ? *metallic : *occlusion;
            for (std::size_t offset = 0; offset < result.m_Pixels.size(); offset += 4)
            {
                const auto source = occlusion == nullptr ? 255 : occlusion->m_Pixels[offset];
                result.m_Pixels[offset] = static_cast<std::uint8_t>(
                    std::lround(255.0 - (255.0 - source) * binding.m_OcclusionStrength));
                if (metallic == nullptr)
                {
                    result.m_Pixels[offset + 1] = 255;
                    result.m_Pixels[offset + 2] = 255;
                }
                result.m_Pixels[offset + 3] = 255;
            }
            return result;
        }

        Plan PlanGltf(const TranslatedContent& content)
        {
            Plan plan;
            std::map<std::pair<std::size_t, bool>, std::size_t> textures;
            plan.m_Materials.resize(content.m_Materials.size());
            for (std::size_t index = 0; index < content.m_Materials.size(); ++index)
            {
                const auto& material = content.m_Materials[index];
                if (material.m_Identity.m_Locator.empty())
                {
                    continue;
                }
                const auto& texturesUsed = material.m_Textures;
                auto& outputs = plan.m_Materials[index];
                outputs.m_Product = AddProduct(plan, material.m_Identity, AssetType::Material);
                outputs.m_Albedo = AddTexture(plan, content, textures, texturesUsed.m_Albedo, true);
                outputs.m_Normal =
                    AddTexture(plan, content, textures, texturesUsed.m_Normal, false);
                if (texturesUsed.m_MetallicRoughness &&
                    texturesUsed.m_MetallicRoughness == texturesUsed.m_Occlusion &&
                    texturesUsed.m_OcclusionStrength == 1)
                {
                    outputs.m_Orm = AddTexture(plan, content, textures,
                                               texturesUsed.m_MetallicRoughness, false);
                }
                else if (texturesUsed.m_MetallicRoughness || texturesUsed.m_Occlusion)
                {
                    auto identity = TextureIdentity(material.m_Identity, "texture:orm:");
                    identity.m_Name += " ORM";
                    outputs.m_Orm = AddProduct(plan, std::move(identity), AssetType::Texture,
                                               EncodePixels(PackOrm(texturesUsed, content), false),
                                               "Linear ORM");
                }
            }
            for (const auto& mesh : content.m_Meshes)
            {
                plan.m_Meshes.push_back(AddProduct(plan, mesh.m_Identity, AssetType::StaticMesh));
            }
            return plan;
        }

        AssetReference Reference(const Product& product)
        {
            const auto& asset = product.m_Asset;
            return AssetReference::FromIdAndPath(asset.m_Id, asset.m_AssetPath, asset.m_Type);
        }

        void AddDependency(Product& product, const AssetReference& reference)
        {
            if (reference.IsValid() &&
                std::find(product.m_Dependencies.begin(), product.m_Dependencies.end(),
                          reference) == product.m_Dependencies.end())
            {
                product.m_Dependencies.push_back(reference);
            }
        }

        void EncodeGltf(Plan& plan, TranslatedContent& content)
        {
            for (std::size_t index = 0; index < content.m_Materials.size(); ++index)
            {
                const auto& output = plan.m_Materials[index];
                if (output.m_Product == NewIdentity)
                {
                    continue;
                }
                auto& product = plan.m_Products[output.m_Product];
                auto& document = content.m_Materials[index].m_Document;
                const auto assign = [&](std::optional<std::size_t> texture,
                                        AssetReference& reference) {
                    if (texture)
                    {
                        reference = Reference(plan.m_Products[*texture]);
                        AddDependency(product, reference);
                    }
                };
                assign(output.m_Albedo, document.m_AlbedoTexture);
                assign(output.m_Normal, document.m_NormalTexture);
                assign(output.m_Orm, document.m_OrmTexture);
                const auto encoded = Ant::Serialization::AssetSerializer::SaveMaterial(document);
                if (encoded.m_Diagnostics.HasErrors())
                {
                    Fail("Could not encode imported material " + product.m_Asset.m_DisplayName +
                         ".");
                }
                product.m_Content = encoded.m_Text;
            }
            for (std::size_t index = 0; index < content.m_Meshes.size(); ++index)
            {
                auto& product = plan.m_Products[plan.m_Meshes[index]];
                auto& mesh = content.m_Meshes[index];
                for (std::size_t section = 0; section < mesh.m_Sections.size(); ++section)
                {
                    if (const auto material = mesh.m_SectionMaterials[section])
                    {
                        auto& reference = mesh.m_Sections[section].m_Material;
                        reference =
                            Reference(plan.m_Products[plan.m_Materials[*material].m_Product]);
                        AddDependency(product, reference);
                    }
                }
                auto encoded = SaveAntMesh(
                    StaticMeshAsset(std::move(mesh.m_Vertices), std::move(mesh.m_Indices),
                                    std::move(mesh.m_Sections), std::move(mesh.m_Skin),
                                    std::move(mesh.m_Skeleton)));
                if (!encoded)
                {
                    Fail("Could not encode imported mesh " + product.m_Asset.m_DisplayName + ": " +
                         encoded.GetError());
                }
                product.m_Content = std::move(encoded.GetValue());
            }
        }

        const Value& Field(const Value& object, std::string_view name, ValueType type)
        {
            if (object.GetType() != ValueType::Object)
            {
                Fail("Expected import metadata object.");
            }
            const auto& fields = object.GetObject();
            const auto found = fields.find(name);
            if (found == fields.end() || found->second.GetType() != type)
            {
                Fail("Invalid import metadata field " + std::string(name) + ".");
            }
            return found->second;
        }

        const std::string& FieldString(const Value& value, std::string_view name)
        {
            return Field(value, name, ValueType::String).GetString();
        }

        Value ReadJson(std::string_view bytes, const fs::path& path)
        {
            auto parsed = Ant::Json::Parse(bytes, PathText(path));
            if (!parsed)
            {
                Fail("Invalid import JSON " + PathText(path) + " at " + parsed.GetError().m_Path +
                     ": " + parsed.GetError().m_Message);
            }
            return std::move(parsed.GetValue());
        }

        Value JsonAsset(const ImportedAsset& asset, const fs::path& file)
        {
            return Value::FromObject({
                {"Key", Value::FromString(asset.m_Key)},
                {"Locator", Value::FromString(asset.m_Locator)},
                {"Id", Value::FromString(asset.m_Id.ToString())},
                {"File", Value::FromString(PathText(file))},
                {"AssetPath", Value::FromString(asset.m_AssetPath.ToString())},
                {"Type", Value::FromString(AssetTypeToString(asset.m_Type))},
                {"DisplayName", Value::FromString(asset.m_DisplayName)},
            });
        }

        fs::path Sidecar(const fs::path& path)
        {
            auto result = path;
            result.replace_extension(".antmeta");
            return result;
        }

        bool IsSafeFilename(const fs::path& path, AssetType type)
        {
            return !path.has_parent_path() && !path.has_root_path() &&
                   path.extension() == Extension(type) && !path.stem().empty() &&
                   PathText(path).find_first_of(":%\\/") == std::string::npos;
        }

        struct PriorPublication final
        {
            std::vector<Product> m_Products;
            std::set<fs::path> m_Files;
            bool m_bExists = false;
        };

        PriorPublication ReadPrior(const fs::path& destination)
        {
            PriorPublication published;
            published.m_bExists = fs::exists(destination);
            if (!published.m_bExists)
            {
                return published;
            }
            if (!fs::is_directory(destination) || fs::is_symlink(fs::symlink_status(destination)))
            {
                Fail("Import destination must be an ordinary directory.");
            }
            const auto manifest = destination / ManifestName;
            if (!fs::exists(manifest))
            {
                if (!fs::is_empty(destination))
                {
                    Fail("Import destination contains files from outside this import group.");
                }
                return published;
            }
            if (fs::symlink_status(manifest).type() != fs::file_type::regular)
            {
                Fail("Import manifest is not a regular file.");
            }
            published.m_Files.insert(ManifestName);
            const auto value = ReadJson(ReadBytes(manifest), manifest);
            if (Field(value, "FileVersion", ValueType::Integer).GetInteger() != 1)
            {
                Fail("Unsupported import manifest version.");
            }
            std::set<AssetId> usedIds;
            for (const auto& entry : Field(value, "Assets", ValueType::Array).GetArray())
            {
                Product old;
                old.m_Asset.m_Key = FieldString(entry, "Key");
                old.m_Asset.m_Locator = FieldString(entry, "Locator");
                old.m_Asset.m_DisplayName = FieldString(entry, "DisplayName");
                const auto id = AssetId::Parse(FieldString(entry, "Id"));
                const auto type = ParseAssetType(FieldString(entry, "Type"));
                const auto file = Utf8Path(FieldString(entry, "File"));
                if (!id || !id.GetValue().IsPersistent() || !type ||
                    !IsSafeFilename(file, type.GetValue()) ||
                    !usedIds.insert(id.GetValue()).second ||
                    !published.m_Files.insert(file).second ||
                    !published.m_Files.insert(Sidecar(file)).second)
                {
                    Fail("Invalid or duplicate import manifest asset identity.");
                }
                old.m_Asset.m_Id = id.GetValue();
                old.m_Asset.m_Type = type.GetValue();
                old.m_Asset.m_File = file;
                old.m_Identity = {old.m_Asset.m_Key, old.m_Asset.m_Locator,
                                  old.m_Asset.m_DisplayName, FieldString(entry, "Fingerprint"),
                                  Field(entry, "Persistent", ValueType::Bool).GetBool()};
                const auto sidecar = destination / Sidecar(file);
                if (fs::symlink_status(sidecar).type() != fs::file_type::regular)
                {
                    Fail("Missing or unsafe import sidecar " + PathText(sidecar) + ".");
                }
                const auto metadata = AssetMetadataSerializer::LoadFromFile(sidecar);
                if (!metadata.IsValid() || metadata.m_Metadata.m_Id != old.m_Asset.m_Id ||
                    metadata.m_Metadata.m_Type != old.m_Asset.m_Type)
                {
                    Fail("Managed asset sidecar no longer agrees with the import manifest: " +
                         PathText(sidecar));
                }
                old.m_UserTags = metadata.m_Metadata.m_Tags;
                published.m_Products.push_back(std::move(old));
            }
            auto remaining = published.m_Files;
            for (const auto& entry : fs::directory_iterator(destination))
            {
                if (entry.symlink_status().type() != fs::file_type::regular ||
                    remaining.erase(entry.path().filename()) != 1)
                {
                    Fail("Import group contains an unmanaged file or directory: " +
                         PathText(entry.path()));
                }
            }
            if (!remaining.empty())
            {
                Fail("Import group is incomplete: " + PathText(*remaining.begin()));
            }
            return published;
        }

        std::map<std::string, std::string> ReadMapping(SourceFiles& files, const fs::path& path)
        {
            std::map<std::string, std::string> result;
            if (path.empty())
            {
                return result;
            }
            const auto canonical = fs::canonical(path);
            const auto mapping = ReadJson(files.Read(canonical), canonical);
            if (mapping.GetType() != ValueType::Object)
            {
                Fail("Import mapping must be a JSON object from locators to prior asset UUIDs or "
                     "'new'.");
            }
            for (const auto& [locator, value] : mapping.GetObject())
            {
                if (value.GetType() != ValueType::String)
                {
                    Fail("Invalid asset UUID or 'new' for mapping locator " + locator + ".");
                }
                result.emplace(locator, value.GetString());
            }
            return result;
        }

        std::string Kind(const Product& product)
        {
            const std::string& locator = product.m_Asset.m_Locator;
            return locator.substr(0, locator.rfind(':'));
        }

        void AssignExisting(Product& product, const Product& old)
        {
            product.m_Asset.m_Id = old.m_Asset.m_Id;
            product.m_Asset.m_File = old.m_Asset.m_File;
            product.m_UserTags = old.m_UserTags;
        }

        std::string OldCandidate(const Product& product)
        {
            return product.m_Asset.m_Locator + " '" + product.m_Asset.m_DisplayName + "' [" +
                   product.m_Asset.m_Id.ToString() + "]";
        }

        void MatchProducts(std::vector<Product>& products, const std::vector<Product>& prior,
                           std::map<std::string, std::string> mapping)
        {
            // Unassigned entries are matched in descending order of evidence strength.
            std::vector<bool> taken(prior.size());
            std::vector<bool> assigned(products.size());
            std::set<std::string> keys, locators;
            for (const auto& product : products)
            {
                if (!locators.insert(product.m_Asset.m_Locator).second)
                {
                    Fail("Duplicate import locator " + product.m_Asset.m_Locator + ".");
                }
                if (!keys.insert(product.m_Asset.m_Key).second && product.m_Identity.m_bPersistent)
                {
                    std::string conflict =
                        "Duplicate exporter identity " + product.m_Asset.m_Key + ". Candidates:";
                    bool everyCandidateMapped = true;
                    for (const auto& candidate : products)
                    {
                        if (candidate.m_Asset.m_Key == product.m_Asset.m_Key)
                        {
                            conflict += " " + candidate.m_Asset.m_Locator + " '" +
                                        candidate.m_Asset.m_DisplayName + "'";
                            everyCandidateMapped &= mapping.contains(candidate.m_Asset.m_Locator);
                        }
                    }
                    if (!everyCandidateMapped)
                    {
                        Fail(conflict + ". Map each candidate explicitly or supply unique "
                                        "extras.antId values.");
                    }
                }
            }
            const auto match = [&](std::size_t current, std::size_t old) {
                if (taken[old])
                {
                    Fail("Multiple new locators use the prior asset " + OldCandidate(prior[old]) +
                         ".");
                }
                AssignExisting(products[current], prior[old]);
                assigned[current] = true;
                taken[old] = true;
            };

            for (std::size_t index = 0; index < products.size(); ++index)
            {
                auto& product = products[index];
                const auto entry = mapping.find(product.m_Asset.m_Locator);
                if (entry == mapping.end())
                {
                    continue;
                }
                if (entry->second == "new")
                {
                    assigned[index] = true;
                }
                else
                {
                    const auto id = AssetId::Parse(entry->second);
                    const auto old =
                        std::find_if(prior.begin(), prior.end(), [&](const Product& candidate) {
                            return id && candidate.m_Asset.m_Id == id.GetValue() &&
                                   candidate.m_Asset.m_Type == product.m_Asset.m_Type;
                        });
                    if (old == prior.end())
                    {
                        Fail("Mapping for " + entry->first +
                             " does not identify a prior asset of the same type.");
                    }
                    match(index, static_cast<std::size_t>(old - prior.begin()));
                }
                mapping.erase(entry);
            }
            if (!mapping.empty())
            {
                Fail("Mapping locator does not identify a translated asset: " +
                     mapping.begin()->first);
            }

            for (std::size_t index = 0; index < products.size(); ++index)
            {
                auto& product = products[index];
                if (assigned[index] || !product.m_Identity.m_bPersistent)
                {
                    continue;
                }
                std::vector<std::size_t> candidates;
                std::string description;
                for (std::size_t old = 0; old < prior.size(); ++old)
                {
                    if (prior[old].m_Identity.m_bPersistent &&
                        prior[old].m_Asset.m_Key == product.m_Asset.m_Key)
                    {
                        candidates.push_back(old);
                        description += " " + OldCandidate(prior[old]);
                    }
                }
                if (candidates.size() > 1)
                {
                    Fail("Exporter key " + product.m_Asset.m_Key +
                         " has multiple prior candidates:" + description +
                         ". Supply an explicit mapping.");
                }
                if (!candidates.empty())
                {
                    match(index, candidates.front());
                }
                else
                {
                    assigned[index] = true;
                }
            }

            const auto matchUnique = [&](auto field) {
                using Key = std::pair<std::string, std::string>;
                std::map<Key, std::vector<std::size_t>> oldMatches, newMatches;
                for (std::size_t index = 0; index < prior.size(); ++index)
                {
                    if (!taken[index] && !prior[index].m_Identity.m_bPersistent)
                    {
                        oldMatches[{Kind(prior[index]), field(prior[index].m_Identity)}].push_back(
                            index);
                    }
                }
                for (std::size_t index = 0; index < products.size(); ++index)
                {
                    if (!assigned[index])
                    {
                        newMatches[{Kind(products[index]), field(products[index].m_Identity)}]
                            .push_back(index);
                    }
                }
                for (const auto& [key, indices] : newMatches)
                {
                    if (const auto matches = oldMatches.find(key);
                        !key.second.empty() && indices.size() == 1 && matches != oldMatches.end() &&
                        matches->second.size() == 1)
                    {
                        match(indices.front(), matches->second.front());
                    }
                }
            };
            matchUnique([](const SourceIdentity& identity) { return identity.m_Fingerprint; });
            matchUnique([](const SourceIdentity& identity) { return identity.m_Name; });
            std::string conflicts;
            for (std::size_t index = 0; index < products.size(); ++index)
            {
                if (assigned[index])
                {
                    continue;
                }
                const auto kind = Kind(products[index]);
                std::string candidates;
                for (std::size_t old = 0; old < prior.size(); ++old)
                {
                    if (!taken[old] && !prior[old].m_Identity.m_bPersistent &&
                        Kind(prior[old]) == kind)
                    {
                        candidates += " " + OldCandidate(prior[old]);
                    }
                }
                if (!candidates.empty())
                {
                    conflicts += "\n" + products[index].m_Asset.m_Locator + " '" +
                                 products[index].m_Asset.m_DisplayName + "' matches" + candidates;
                }
            }
            if (!conflicts.empty())
            {
                Fail("Ambiguous reimport. Supply an explicit locator-to-UUID mapping or mark new "
                     "assets 'new'." +
                     conflicts);
            }
        }

        std::string FileStem(std::string_view name)
        {
            std::string stem;
            for (const char character : name)
            {
                if (stem.size() == 36)
                {
                    break;
                }
                const bool bAscii = (character >= '0' && character <= '9') ||
                                    (character >= 'A' && character <= 'Z') ||
                                    (character >= 'a' && character <= 'z');
                stem.push_back(bAscii || character == '-' ? character : '_');
            }
            return stem.empty() ? "Asset" : stem;
        }

        void SetProductPaths(std::vector<Product>& products, const fs::path& destination,
                             const AssetPath& prefix)
        {
            for (auto& product : products)
            {
                auto& asset = product.m_Asset;
                if (!asset.m_Id.IsPersistent())
                {
                    const auto id = AssetId::Persistent(Ant::Guid::NewGuid());
                    if (!id)
                    {
                        Fail("Could not allocate an asset UUID.");
                    }
                    asset.m_Id = id.GetValue();
                    asset.m_File = FileStem(asset.m_DisplayName) + "_" + asset.m_Id.ToString() +
                                   Extension(asset.m_Type);
                }
                auto logicalPath =
                    AssetPath::Parse(prefix.ToString() + "/" + PathText(asset.m_File));
                if (!logicalPath)
                {
                    Fail(logicalPath.GetError());
                }
                asset.m_AssetPath = std::move(logicalPath.GetValue());
                asset.m_File = destination / asset.m_File;
            }
        }

        std::string RelativePath(const fs::path& from, const fs::path& to)
        {
            const auto relative = to.lexically_relative(from);
            return PathText(relative.empty() ? to : relative);
        }

        std::string MakeManifest(const ImportRequest& request, const fs::path& destination,
                                 const SourceFiles& sources, const std::vector<Product>& products)
        {
            Value::Array assets, dependencies;
            for (const auto& product : products)
            {
                auto entry =
                    JsonAsset(product.m_Asset, product.m_Asset.m_File.filename()).GetObject();
                entry.emplace("Fingerprint", Value::FromString(product.m_Identity.m_Fingerprint));
                entry.emplace("Persistent", Value::FromBool(product.m_Identity.m_bPersistent));
                assets.push_back(Value::FromObject(std::move(entry)));
            }
            for (const auto& source : sources.m_Dependencies)
            {
                dependencies.push_back(Value::FromObject({
                    {"File", Value::FromString(RelativePath(destination, source.m_File))},
                    {"SHA256", Value::FromString(source.m_Digest)},
                }));
            }
            return Ant::Json::Write(Value::FromObject({
                {"FileVersion", Value::FromInt64(1)},
                {"ImporterVersion", Value::FromInt64(ImporterVersion)},
                {"Source", Value::FromString(RelativePath(destination, sources.m_Source))},
                {"AssetPrefix", Value::FromString(request.m_AssetPrefix)},
                {"LinearTexture", Value::FromBool(request.m_bLinearTexture)},
                {"InputDependencies", Value::FromArray(std::move(dependencies))},
                {"Assets", Value::FromArray(std::move(assets))},
            }));
        }

        void WriteBytes(const fs::path& file, const std::string& content)
        {
            std::ofstream output(file, std::ios::binary);
            if (!output ||
                !output.write(content.data(), static_cast<std::streamsize>(content.size())) ||
                !output.flush())
            {
                Fail("Could not write import product " + PathText(file) + ".");
            }
            output.close();
            if (!output)
            {
                Fail("Could not close import product " + PathText(file) + ".");
            }
        }

        class OwnedDirectory final
        {
          public:
            explicit OwnedDirectory(fs::path path) : m_Path(std::move(path))
            {
                if (!fs::create_directory(m_Path))
                {
                    Fail("Could not claim import directory " + PathText(m_Path) + ".");
                }
            }
            ~OwnedDirectory()
            {
                if (m_Path.empty())
                {
                    return;
                }
                std::error_code error;
                for (const auto& file : m_Files)
                {
                    fs::remove(m_Path / file, error);
                }
                fs::remove(m_Path, error);
            }
            OwnedDirectory(const OwnedDirectory&) = delete;
            OwnedDirectory& operator=(const OwnedDirectory&) = delete;
            void Write(const fs::path& filename, const std::string& bytes)
            {
                m_Files.push_back(filename);
                WriteBytes(m_Path / filename, bytes);
            }
            const fs::path& GetPath() const
            {
                return m_Path;
            }
            void Release()
            {
                m_Path.clear();
                m_Files.clear();
            }

          private:
            fs::path m_Path;
            std::vector<fs::path> m_Files;
        };

        void VerifySourceSnapshots(const SourceFiles& sources)
        {
            for (const auto& dependency : sources.m_Dependencies)
            {
                if (Digest(ReadBytes(dependency.m_File)) != dependency.m_Digest)
                {
                    Fail("Import source changed while reading: " + PathText(dependency.m_File));
                }
            }
        }

        void Publish(const fs::path& destination, const fs::path& transactionParent,
                     const std::vector<Product>& products, const PriorPublication& prior,
                     const SourceFiles& sources, const std::string& manifest)
        {
            const auto token = Ant::Guid::NewGuid().ToString();
            OwnedDirectory staged(transactionParent / (".antimport-stage-" + token));
            const auto backup = transactionParent / (".antimport-backup-" + token);
            for (const auto& product : products)
            {
                const auto file = product.m_Asset.m_File.filename();
                staged.Write(file, product.m_Content);
                AssetMetadata metadata;
                metadata.m_Id = product.m_Asset.m_Id;
                metadata.m_Type = product.m_Asset.m_Type;
                metadata.m_Tags = product.m_UserTags;
                metadata.m_Tags["AntImportVersion"] = std::to_string(ImporterVersion);
                metadata.m_Tags["AntImportSettings"] = product.m_Settings;
                metadata.m_Tags["AntImportKey"] = product.m_Asset.m_Key;
                metadata.m_Tags["AntImportPayloadSHA256"] = Digest(product.m_Content);
                metadata.m_Tags["DisplayName"] = product.m_Asset.m_DisplayName;
                metadata.m_Dependencies = product.m_Dependencies;
                const auto text = AssetMetadataSerializer::SaveToText(metadata);
                if (text.empty())
                {
                    Fail("Could not encode metadata for imported asset " + PathText(file) + ".");
                }
                staged.Write(Sidecar(file), text);
            }
            staged.Write(ManifestName, manifest);
            VerifySourceSnapshots(sources);

            if (prior.m_bExists)
            {
                fs::rename(destination, backup);
            }
            std::error_code publishError;
            fs::rename(staged.GetPath(), destination, publishError);
            if (publishError)
            {
                if (prior.m_bExists)
                {
                    std::error_code restoreError;
                    fs::rename(backup, destination, restoreError);
                    if (restoreError)
                    {
                        Fail("Publication and rollback failed. Previous output remains at " +
                             PathText(backup) + ". Publish error: " + publishError.message() +
                             ". Rollback error: " + restoreError.message());
                    }
                }
                Fail("Could not publish import group: " + publishError.message());
            }
            staged.Release();
            if (prior.m_bExists)
            {
                std::error_code cleanupError;
                for (const auto& file : prior.m_Files)
                {
                    fs::remove(backup / file, cleanupError);
                }
                fs::remove(backup, cleanupError);
            }
        }

        fs::path ResolveContentRoot(const fs::path& destination, const AssetPath& prefix)
        {
            const auto suffix = Utf8Path(prefix.GetRelativePath());
            auto root = destination;
            for (const auto& component : suffix)
            {
                if (component.empty() || root == root.root_path())
                {
                    Fail("Import destination does not match the logical asset prefix.");
                }
                root = root.parent_path();
            }
#if defined(_WIN32)
            const bool bMatches =
                LowerAscii(PathText(root / suffix)) == LowerAscii(PathText(destination));
#else
            const bool bMatches = (root / suffix) == destination;
#endif
            if (!bMatches || !fs::is_directory(root) || root == root.root_path())
            {
                Fail("Import destination must be under an existing content root and match the "
                     "asset prefix.");
            }
            return root;
        }
    } // namespace

    ImportResult Import(const ImportRequest& request)
    {
        ImportResult result;
        try
        {
            if (request.m_Source.empty() || request.m_Destination.empty())
            {
                Fail("Import requires a source file and destination directory.");
            }
            const auto prefix = AssetPath::Parse(request.m_AssetPrefix);
            if (!prefix)
            {
                Fail("Invalid import asset prefix: " + prefix.GetError());
            }
            auto destination = fs::absolute(request.m_Destination).lexically_normal();
            if (!destination.has_filename())
            {
                destination = destination.parent_path();
            }
            const auto contentRoot = ResolveContentRoot(destination, prefix.GetValue());
            const auto canonicalDestination = fs::weakly_canonical(destination);
            const auto expected =
                fs::canonical(contentRoot) / Utf8Path(prefix.GetValue().GetRelativePath());
#if defined(_WIN32)
            if (LowerAscii(PathText(canonicalDestination)) != LowerAscii(PathText(expected)))
#else
            if (canonicalDestination != expected)
#endif
            {
                Fail("Import destination resolves through a different content path.");
            }
            SourceFiles sources(request.m_Source);
            const auto mapping = ReadMapping(sources, request.m_MappingFile);
            const auto extension = LowerAscii(PathText(sources.m_Source.extension()));
            Plan plan;
            std::optional<TranslatedContent> translated;
            if (extension == ".png")
            {
                const auto& bytes = sources.Read(sources.m_Source);
                const std::string name = PathText(sources.m_Source.stem());
                SourceIdentity identity{"texture:source", "texture:source", name, {}, true};
                AddProduct(plan, std::move(identity), AssetType::Texture,
                           EncodePixels(DecodePng(bytes), !request.m_bLinearTexture),
                           request.m_bLinearTexture ? "Linear" : "sRGB");
            }
            else if (extension == ".gltf" || extension == ".glb")
            {
                if (request.m_bLinearTexture)
                {
                    Fail("--linear changes standalone PNG import only. glTF texture color space "
                         "follows material usage.");
                }
                translated = TranslateGltf(sources, extension == ".glb");
                plan = PlanGltf(*translated);
            }
            else
            {
                Fail("Supported external formats are glTF 2.0 (.gltf/.glb) and PNG.");
            }
            for (const auto& dependency : sources.m_Dependencies)
            {
                if (IsWithin(canonicalDestination, dependency.m_File))
                {
                    Fail("Import source and input dependencies must be outside the generated asset "
                         "directory.");
                }
            }

            const auto parent = contentRoot.parent_path();
            const auto lockSuffix =
                Digest(LowerAscii(PathText(canonicalDestination))).substr(0, 20);
            const OwnedDirectory lock(parent / (".antimport-lock-" + lockSuffix));
            const auto prior = ReadPrior(destination);
            MatchProducts(plan.m_Products, prior.m_Products, mapping);
            SetProductPaths(plan.m_Products, destination, prefix.GetValue());
            if (translated)
            {
                EncodeGltf(plan, *translated);
            }
            std::sort(plan.m_Products.begin(), plan.m_Products.end(),
                      [](const Product& left, const Product& right) {
                          return left.m_Asset.m_AssetPath < right.m_Asset.m_AssetPath;
                      });
            std::sort(
                sources.m_Dependencies.begin(), sources.m_Dependencies.end(),
                [](const auto& left, const auto& right) { return left.m_File < right.m_File; });
            fs::create_directories(destination.parent_path());
            const auto manifest = MakeManifest(request, destination, sources, plan.m_Products);
            if (manifest.empty())
            {
                Fail("Could not encode the import manifest.");
            }
            result.m_Assets.reserve(plan.m_Products.size());
            for (const auto& product : plan.m_Products)
            {
                result.m_Assets.push_back(product.m_Asset);
            }
            result.m_SourceDependencies = sources.m_Dependencies;
            Publish(destination, parent, plan.m_Products, prior, sources, manifest);
            result.m_bPublished = true;
        }
        catch (const std::exception& error)
        {
            result.m_Assets.clear();
            result.m_ErrorMessage = error.what();
        }
        return result;
    }

    std::string WriteImportResult(const ImportResult& result)
    {
        Value::Array assets, dependencies;
        for (const auto& asset : result.m_Assets)
        {
            assets.push_back(JsonAsset(asset, asset.m_File));
        }
        for (const auto& source : result.m_SourceDependencies)
        {
            dependencies.push_back(Value::FromObject({
                {"File", Value::FromString(PathText(source.m_File))},
                {"SHA256", Value::FromString(source.m_Digest)},
            }));
        }
        return Ant::Json::Write(Value::FromObject({
            {"Published", Value::FromBool(result.m_bPublished)},
            {"Error", Value::FromString(result.m_ErrorMessage)},
            {"ImporterVersion", Value::FromInt64(ImporterVersion)},
            {"Assets", Value::FromArray(std::move(assets))},
            {"InputDependencies", Value::FromArray(std::move(dependencies))},
        }));
    }
} // namespace Ant::ContentImport
