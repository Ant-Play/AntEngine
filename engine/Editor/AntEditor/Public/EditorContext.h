#pragma once

#include "EditorAssetBrowserModel.h"
#include "EditorDiagnosticsModel.h"
#include "EditorLogBuffer.h"
#include "EditorSelection.h"
#include "World.h"
#include "Templates/SharedPtr.h"

namespace Ant::Editor
{
    class EditorContext final
    {
    public:
        EditorContext();
        ~EditorContext();

        EditorContext(const EditorContext&) = delete;
        EditorContext& operator=(const EditorContext&) = delete;
        EditorContext(EditorContext&&) = delete;
        EditorContext& operator=(EditorContext&&) = delete;

        [[nodiscard]] Ant::Scene::World& GetWorld() noexcept;
        [[nodiscard]] const Ant::Scene::World& GetWorld() const noexcept;
        [[nodiscard]] EditorSelection& GetSelection() noexcept;
        [[nodiscard]] const EditorSelection& GetSelection() const noexcept;
        [[nodiscard]] EditorAssetBrowserModel& GetAssetBrowserModel() noexcept;
        [[nodiscard]] const EditorAssetBrowserModel& GetAssetBrowserModel() const noexcept;
        [[nodiscard]] EditorLogBuffer& GetLogBuffer() noexcept;
        [[nodiscard]] const EditorLogBuffer& GetLogBuffer() const noexcept;
        [[nodiscard]] Ant::SharedPtr<EditorLogBuffer> GetLogBufferSink() noexcept;
        [[nodiscard]] EditorDiagnosticsModel& GetDiagnosticsModel() noexcept;
        [[nodiscard]] const EditorDiagnosticsModel& GetDiagnosticsModel() const noexcept;

    private:
        Ant::Scene::World m_World;
        EditorSelection m_Selection;
        EditorAssetBrowserModel m_AssetBrowserModel;
        Ant::SharedPtr<EditorLogBuffer> m_LogBuffer;
        EditorDiagnosticsModel m_DiagnosticsModel;
    };
}
