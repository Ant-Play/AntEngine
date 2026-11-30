#pragma once

#include "Identifiers/SceneObjectId.h"
#include "PropertyPath.h"
#include "LegacySceneObjectId.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace Ant::Serialization
{
    enum class SerializationDiagnosticSeverity
    {
        Info,
        Warning,
        Error,
    };

    enum class SerializationDiagnosticCode : std::uint16_t
    {
        Unspecified,
        ParseFailed,
        UnsupportedVersion,
        MissingMigrationContext,
        InvalidMigrationContext,
        MigrationFailed,
        TypeRedirected,
        PropertyRedirected,
        DefaultedField,
        UnknownField,
        MissingField,
        InvalidId,
        DuplicateId,
        UnknownType,
        WrongDynamicType,
        UnknownProperty,
        DuplicateProperty,
        MissingProperty,
        PropertyTypeMismatch,
        InvalidValue,
        MissingOwner,
        MissingRoot,
        MissingParent,
        InvalidComponentOrder,
        InvalidSiblingOrder,
        HierarchyCycle,
        RequiredReferenceNull,
        ReferenceNotFound,
        ReferenceKindMismatch,
        ReferenceTypeMismatch,
        FactoryFailed,
        GetterFailed,
        ValidatorFailed,
        SetterFailed,
        PrepareReplacementFailed,
        CommitRejected,
        CaptureFailed,
        AllocationFailed,
        WriteFailed,
    };

    enum class SerializationDiagnosticPhase : std::uint8_t
    {
        None,
        Parse,
        Migrate,
        Validate,
        Instantiate,
        PrepareReplacement,
        CommitReplacement,
        Capture,
        Write,
    };

    struct SerializationDiagnostic
    {
        SerializationDiagnosticSeverity m_Severity = SerializationDiagnosticSeverity::Error;
        SerializationDiagnosticCode m_Code = SerializationDiagnosticCode::Unspecified;
        SerializationDiagnosticPhase m_Phase = SerializationDiagnosticPhase::None;
        std::string m_SourceName;
        std::string m_FilePath;
        std::string m_FieldPath;
        std::size_t m_Line = 0;
        std::size_t m_Column = 0;
        Ant::Scene::SceneObjectId m_CanonicalObjectId;
        std::optional<std::uint64_t> m_LegacyNumericObjectId;
        LegacySceneObjectId m_ObjectId;
        std::string m_TypeName;
        std::string m_PropertyName;
        Ant::Reflection::PropertyPath m_PropertyPath;
        std::string m_Message;
    };

    class SerializationDiagnostics final
    {
    public:
        void Add(SerializationDiagnostic diagnostic);
        void AddError(std::string message, std::size_t line = 0, LegacySceneObjectId objectId = {});
        void AddWarning(SerializationDiagnostic diagnostic);
        void AddWarning(std::string message, std::size_t line = 0, LegacySceneObjectId objectId = {});
        void AddDroppedDiagnostics(std::size_t count = 1) noexcept;
        [[nodiscard]] bool HasErrors() const noexcept;
        [[nodiscard]] std::size_t GetDroppedDiagnosticCount() const noexcept;
        [[nodiscard]] const std::vector<SerializationDiagnostic>& GetRecords() const noexcept;

        static void InjectNextWarningAddFailureForTesting() noexcept;
        static void ClearWarningAddFailureForTesting() noexcept;

    private:
        std::vector<SerializationDiagnostic> m_Records;
        std::size_t m_DroppedDiagnosticCount = 0;
    };
}
