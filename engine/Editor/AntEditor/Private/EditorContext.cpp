#include "EditorContext.h"

namespace Ant::Editor
{
    EditorContext::EditorContext()
        : m_LogBuffer(std::make_shared<EditorLogBuffer>())
    {
    }

    EditorContext::~EditorContext() = default;

    Ant::Scene::World& EditorContext::GetWorld() noexcept
    {
        return m_World;
    }

    const Ant::Scene::World& EditorContext::GetWorld() const noexcept
    {
        return m_World;
    }

    EditorSelection& EditorContext::GetSelection() noexcept
    {
        return m_Selection;
    }

    const EditorSelection& EditorContext::GetSelection() const noexcept
    {
        return m_Selection;
    }

    EditorAssetBrowserModel& EditorContext::GetAssetBrowserModel() noexcept
    {
        return m_AssetBrowserModel;
    }

    const EditorAssetBrowserModel& EditorContext::GetAssetBrowserModel() const noexcept
    {
        return m_AssetBrowserModel;
    }

    EditorLogBuffer& EditorContext::GetLogBuffer() noexcept
    {
        return *m_LogBuffer;
    }

    const EditorLogBuffer& EditorContext::GetLogBuffer() const noexcept
    {
        return *m_LogBuffer;
    }

    std::shared_ptr<EditorLogBuffer> EditorContext::GetLogBufferSink() noexcept
    {
        return m_LogBuffer;
    }
}
