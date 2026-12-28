#pragma once

#include "Misc/Result.h"
#include "PreparedWorldReplacement.h"
#include "SceneDocument.h"
#include "SceneMigrationContext.h"
#include "SerializationResult.h"
#include "Templates/SharedPtr.h"
#include "Templates/UniquePtr.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <string_view>

namespace Ant::Scene
{
    class Actor;
    class World;
}

namespace Ant::Serialization
{
    enum class SceneInputKind : std::uint8_t
    {
        CurrentV2,
        Legacy,
    };

    enum class SceneOperationStatus : std::uint8_t
    {
        Success,
        ParseFailed,
        UnsupportedVersion,
        MissingMigrationContext,
        InvalidMigrationContext,
        MigrationFailed,
        ValidationFailed,
        InstantiationFailed,
        ResolvedValidationFailed,
        ReplacementPrepareFailed,
        CaptureFailed,
        WriteFailed,
        AllocationFailed,
    };

    struct SceneOperationFailure final
    {
        explicit SceneOperationFailure(SceneOperationStatus status) noexcept
            : m_Status(status)
        {
        }

        SceneOperationStatus m_Status = SceneOperationStatus::ParseFailed;
        SerializationDiagnostics m_Diagnostics;
    };

    class SceneV2SerializerAccess;

    class ParsedSceneInput final
    {
    public:
        struct State;

        ParsedSceneInput(ParsedSceneInput&&) noexcept;
        ParsedSceneInput& operator=(ParsedSceneInput&&) noexcept;
        ~ParsedSceneInput();

        ParsedSceneInput(const ParsedSceneInput&) = delete;
        ParsedSceneInput& operator=(const ParsedSceneInput&) = delete;

        [[nodiscard]] SceneInputKind GetKind() const noexcept;
        [[nodiscard]] int GetSourceVersion() const noexcept;

    private:
        friend class SceneV2SerializerAccess;

        explicit ParsedSceneInput(Ant::UniquePtr<State> state) noexcept;
        Ant::UniquePtr<State> m_State;
    };

    class ValidatedSceneDocument final
    {
    public:
        struct State;

        ValidatedSceneDocument(ValidatedSceneDocument&&) noexcept;
        ValidatedSceneDocument& operator=(ValidatedSceneDocument&&) noexcept;
        ~ValidatedSceneDocument();

        ValidatedSceneDocument(const ValidatedSceneDocument&) = delete;
        ValidatedSceneDocument& operator=(const ValidatedSceneDocument&) = delete;

        [[nodiscard]] const SceneDocument& GetDocument() const noexcept;
        [[nodiscard]] Ant::SharedPtr<const SceneDocument> GetDocumentSnapshot() const noexcept;

    private:
        friend class SceneV2SerializerAccess;

        explicit ValidatedSceneDocument(Ant::UniquePtr<State> state) noexcept;
        Ant::UniquePtr<State> m_State;
    };

    using SceneParseResult =
        Ant::Result<ParsedSceneInput, SceneOperationFailure>;
    using SceneMigrationResult =
        Ant::Result<SceneDocument, SceneOperationFailure>;
    using SceneValidationResult =
        Ant::Result<ValidatedSceneDocument, SceneOperationFailure>;
    using SceneDocumentPreparationResult = SceneValidationResult;

    class ISceneStagingEnrichment
    {
    public:
        virtual ~ISceneStagingEnrichment() = default;
        [[nodiscard]] virtual Ant::Result<void, SceneOperationFailure> Enrich(
            Ant::Scene::World& stagingWorld) = 0;
    };

    class InstantiatedSceneLoad final
    {
    public:
        struct State;

        InstantiatedSceneLoad(InstantiatedSceneLoad&&) noexcept;
        InstantiatedSceneLoad& operator=(InstantiatedSceneLoad&&) noexcept;
        ~InstantiatedSceneLoad();

        InstantiatedSceneLoad(const InstantiatedSceneLoad&) = delete;
        InstantiatedSceneLoad& operator=(const InstantiatedSceneLoad&) = delete;

        [[nodiscard]] const SceneDocument& GetDocument() const noexcept;
        void VisitStagedActors(const std::function<void(const Ant::Scene::Actor&)>& visitor) const;
        [[nodiscard]] Ant::Result<void, SceneOperationFailure> Enrich(
            ISceneStagingEnrichment& enrichment);
        [[nodiscard]] Ant::Result<Ant::Scene::ActorHandle, std::string> PublishSingleActor(
            Ant::Scene::World& destination,
            const std::function<void(Ant::Scene::Actor&)>& beforeActivation = {},
            const std::function<void(Ant::Scene::Actor&)>& validateActivation = {});
        [[nodiscard]] std::vector<Ant::Scene::ActorHandle> PublishAdditive(
            Ant::Scene::World& destination,
            const std::function<void(Ant::Scene::Actor&)>& prepare,
            const std::function<void(Ant::Scene::Actor&)>& validateActivation);

    private:
        friend class SceneV2SerializerAccess;

        explicit InstantiatedSceneLoad(Ant::UniquePtr<State> state) noexcept;
        Ant::UniquePtr<State> m_State;
    };

    using SceneInstantiationResult =
        Ant::Result<InstantiatedSceneLoad, SceneOperationFailure>;
    using SceneResolvedValidationResult =
        Ant::Result<void, SceneOperationFailure>;
    using SceneReplacementPreparationResult = Ant::Result<
        Ant::Scene::PreparedWorldReplacement,
        SceneOperationFailure>;
    using SceneCaptureResult =
        Ant::Result<ValidatedSceneDocument, SceneOperationFailure>;
    using SceneWriteResult =
        Ant::Result<std::string, SceneOperationFailure>;

    [[nodiscard]] SceneParseResult ParseSceneInput(
        std::span<const std::byte> bytes,
        std::string sourceName = {});

    [[nodiscard]] SceneMigrationResult MigrateSceneInputToV2(
        ParsedSceneInput&& parsed,
        const SceneMigrationContext* migrationContext,
        SceneValidationServices services);

    [[nodiscard]] SceneValidationResult ValidateSceneDocument(
        SceneDocument&& draft,
        SceneValidationServices services);

    [[nodiscard]] SceneDocumentPreparationResult ParseMigrateValidateSceneDocument(
        std::span<const std::byte> bytes,
        SceneValidationServices services,
        const SceneMigrationContext* migrationContext = nullptr,
        std::string sourceName = {});

    [[nodiscard]] SceneInstantiationResult InstantiateSceneDocument(
        ValidatedSceneDocument&& document,
        SceneValidationServices services);

    [[nodiscard]] SceneResolvedValidationResult ValidateResolvedStagingScene(
        const InstantiatedSceneLoad& load,
        SceneValidationServices services);

    [[nodiscard]] SceneReplacementPreparationResult PrepareSceneReplacement(
        InstantiatedSceneLoad&& load,
        Ant::Scene::World& destination);

    [[nodiscard]] SceneCaptureResult CaptureSceneDocument(
        const Ant::Scene::World& world,
        Ant::Guid sceneId,
        SceneValidationServices services);

    [[nodiscard]] SceneWriteResult WriteSceneDocument(
        const ValidatedSceneDocument& document);

    [[nodiscard]] SceneSaveResult SaveWorld(
        const Ant::Scene::World& world,
        Ant::Guid sceneId,
        SceneValidationServices services);

    class SceneSerializer final
    {
    public:
        [[nodiscard]] static SceneDocumentLoadResult ParseDocument(
            std::string_view text,
            const Ant::Reflection::TypeRegistry& registry,
            std::string sourceName = {});

        [[nodiscard]] static SceneLoadResult InstantiateDocument(
            const LegacySceneDocument& document,
            Ant::Scene::World& stagingWorld,
            const Ant::Reflection::TypeRegistry& registry);

        [[nodiscard]] static SceneSaveResult SaveLegacyWorldForTesting(
            const Ant::Scene::World& world,
            const Ant::Reflection::TypeRegistry& registry);

        [[nodiscard]] static SceneLoadResult LoadWorld(
            const std::string& text,
            Ant::Scene::World& world,
            const Ant::Reflection::TypeRegistry& registry);

        [[nodiscard]] static SceneLoadResult LoadWorld(
            const std::string& text,
            Ant::Scene::World& world,
            const Ant::Reflection::TypeRegistry& registry,
            const std::string& sourceName);
    };
}
