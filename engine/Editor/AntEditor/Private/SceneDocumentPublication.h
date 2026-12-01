#pragma once

#include "PreparedAssetManagerRebind.h"
#include "PreparedWorldReplacement.h"
#include "SceneSerializer.h"

#include <optional>

namespace Ant::Editor
{
    class EditorContext;

    enum class SceneAssetPublication
    {
        InMemory,
        ExistingFile,
        NewFile
    };

    // Both permits are acquired before storage commits. The World publication
    // hook installs the matching asset ledger before gameplay activation.
    class SceneDocumentPublication final
    {
      public:
        using Result = Ant::Result<SceneDocumentPublication, std::string>;
        static Result Prepare(EditorContext& context, Ant::Asset::AssetAcquisitionLedger& ledger,
                              Ant::Serialization::ValidatedSceneDocument&& document,
                              std::string_view bytes, SceneAssetPublication mode,
                              const Ant::Asset::AssetData* asset, bool replaceWorld,
                              const Ant::Asset::PrefabContentUpdateRequest* prefabUpdate = nullptr);
        [[nodiscard]] Ant::Status Publish();
        [[nodiscard]] std::uint64_t GetAuthoredRevision() const noexcept
        {
            return m_AuthoredRevision;
        }

      private:
        EditorContext* m_Context = nullptr;
        Ant::Asset::AssetAcquisitionLedger* m_Ledger = nullptr;
        Ant::Asset::AssetStateCommitPermit m_Assets;
        std::optional<Ant::Scene::WorldReplacementCommitPermit> m_World;
        std::uint64_t m_AuthoredRevision = 0;
    };

    std::string DescribeSceneFailure(const Ant::Serialization::SceneOperationFailure& failure);
    Ant::Result<Ant::Scene::PreparedWorldReplacement, std::string> PrepareSceneInWorld(
        Ant::Serialization::ValidatedSceneDocument&& document,
        Ant::Serialization::SceneValidationServices services,
        std::span<const Ant::Asset::AssetAcquisitionRecord> dependencies,
        Ant::Scene::World& destination);
    inline std::span<const std::byte> SceneBytes(std::string_view text) noexcept
    {
        return std::as_bytes(std::span{text.data(), text.size()});
    }
} // namespace Ant::Editor
