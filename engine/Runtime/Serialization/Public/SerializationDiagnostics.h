#pragma once

#include "PropertyPath.h"
#include "SceneObjectId.h"

#include <cstddef>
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

    struct SerializationDiagnostic
    {
        SerializationDiagnosticSeverity m_Severity = SerializationDiagnosticSeverity::Error;
        std::string m_FilePath;
        std::size_t m_Line = 0;
        std::size_t m_Column = 0;
        SceneObjectId m_ObjectId;
        std::string m_TypeName;
        Ant::Reflection::PropertyPath m_PropertyPath;
        std::string m_Message;
    };

    class SerializationDiagnostics final
    {
    public:
        void Add(SerializationDiagnostic diagnostic);
        void AddError(std::string message, std::size_t line = 0, SceneObjectId objectId = {});
        void AddWarning(std::string message, std::size_t line = 0, SceneObjectId objectId = {});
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
